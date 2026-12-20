#include "net.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <future>
#include <memory>
#include <thread>
#include <winhttp.h>

Str user_agent() { return "OpenLogBook/1.0 (amateur radio logger)"; }

namespace {
struct HInet {
    HINTERNET h = nullptr;
    HInet(HINTERNET x = nullptr) : h(x) {}
    ~HInet() { if (h) WinHttpCloseHandle(h); }
    operator HINTERNET() const { return h; }
};
struct UrlParts { bool https = false; std::wstring host, path; INTERNET_PORT port = 0; };
bool crack(const Str& url, UrlParts& p) {
    std::wstring w = u::W(url);
    URL_COMPONENTS uc{}; uc.dwStructSize = sizeof uc;
    wchar_t host[512], path[8192], extra[8192];
    uc.lpszHostName = host; uc.dwHostNameLength = 512;
    uc.lpszUrlPath = path; uc.dwUrlPathLength = 8192;
    uc.lpszExtraInfo = extra; uc.dwExtraInfoLength = 8192;
    if (!WinHttpCrackUrl(w.c_str(), 0, 0, &uc)) return false;
    p.https = uc.nScheme == INTERNET_SCHEME_HTTPS;
    p.host.assign(host, uc.dwHostNameLength);
    p.path.assign(path, uc.dwUrlPathLength);
    p.path.append(extra, uc.dwExtraInfoLength);
    if (p.path.empty()) p.path = L"/";
    p.port = uc.nPort;
    return true;
}
Str last_err(const char* what) { return u::fmt("%s failed (error %lu)", what, GetLastError()); }

bool under_wine() {
    static const bool w = GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version") != nullptr;
    return w;
}
// Connect, send, and wait for the first answer. Returns the Windows error, 0 if it went well.
DWORD send_and_wait(HINTERNET req, const std::wstring& hdr, const Str& body) {
    bool ok = WinHttpSendRequest(req, hdr.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : hdr.c_str(), hdr.empty() ? 0 : (DWORD)-1L,
                                 body.empty() ? WINHTTP_NO_REQUEST_DATA : (LPVOID)body.data(), (DWORD)body.size(),
                                 (DWORD)body.size(), 0) &&
              WinHttpReceiveResponse(req, nullptr);
    return ok ? 0 : GetLastError();
}

// Core request; sink receives body chunks. Returns status or 0 with err.
int do_request(const Str& method, const Str& url, const Str& body, const StrVec& headers, int timeout_ms,
               const std::function<bool(const char*, size_t, int64_t)>& sink, Str& err, bool gzip = true) {
    UrlParts p;
    if (!crack(url, p)) { err = "Bad URL: " + url; return 0; }
    HInet ses(WinHttpOpen(u::W(user_agent()).c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                          WINHTTP_NO_PROXY_BYPASS, 0));
    if (!ses) {
        ses.h = WinHttpOpen(u::W(user_agent()).c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                            WINHTTP_NO_PROXY_BYPASS, 0);
        if (!ses) { err = last_err("WinHttpOpen"); return 0; }
    }
    WinHttpSetTimeouts(ses, timeout_ms, timeout_ms, timeout_ms, timeout_ms);
    DWORD redir = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(ses, WINHTTP_OPTION_REDIRECT_POLICY, &redir, sizeof redir);
    HInet con(WinHttpConnect(ses, p.host.c_str(), p.port, 0));
    if (!con) { err = last_err("Connect"); return 0; }
    HInet req(WinHttpOpenRequest(con, u::W(method).c_str(), p.path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                 WINHTTP_DEFAULT_ACCEPT_TYPES, p.https ? WINHTTP_FLAG_SECURE : 0));
    if (!req) { err = last_err("OpenRequest"); return 0; }
    if (gzip) {   // web pages only: data.fcc.gov refuses a file download (HTTP 403) that offers gzip
        DWORD decomp = WINHTTP_DECOMPRESSION_FLAG_GZIP;   // not deflate: WinHTTP cannot read the raw form some servers send
        WinHttpSetOption(req, WINHTTP_OPTION_DECOMPRESSION, &decomp, sizeof decomp);
    }
    std::wstring hdr;
    for (auto& h : headers) hdr += u::W(h) + L"\r\n";
    DWORD e;
    if (under_wine()) {   // Wine can wait forever for a server that connects and then says nothing: keep the time here
        struct Job { HINTERNET ses, con, req; std::wstring hdr; Str body; std::promise<DWORD> done; };
        auto job = std::make_shared<Job>();
        job->ses = ses; job->con = con; job->req = req; job->hdr = hdr; job->body = body;
        auto done = job->done.get_future();
        std::thread([job] { job->done.set_value(send_and_wait(job->req, job->hdr, job->body)); }).detach();
        if (done.wait_for(std::chrono::milliseconds((int64_t)timeout_ms * 2)) == std::future_status::ready) e = done.get();
        else {   // the thread still uses the handles, so they are left open
            ses.h = con.h = req.h = nullptr;
            e = ERROR_WINHTTP_TIMEOUT;
        }
    } else e = send_and_wait(req, hdr, body);
    if (e) {
        err = e == ERROR_WINHTTP_TIMEOUT ? "Timed out" : e == ERROR_WINHTTP_NAME_NOT_RESOLVED ? "Cannot resolve " + u::N(p.host)
              : e == ERROR_WINHTTP_CANNOT_CONNECT ? "Cannot connect to " + u::N(p.host) : u::fmt("Network error %lu", e);
        return 0;
    }
    DWORD status = 0, sz = sizeof status;
    WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                        &status, &sz, WINHTTP_NO_HEADER_INDEX);
    int64_t total = 0;
    wchar_t clen[64]; DWORD cl = sizeof clen;
    if (WinHttpQueryHeaders(req, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX, clen, &cl, WINHTTP_NO_HEADER_INDEX))
        total = _wtoi64(clen);
    std::vector<char> buf(65536);
    for (;;) {
        DWORD got = 0;
        if (!WinHttpReadData(req, buf.data(), (DWORD)buf.size(), &got)) { err = last_err("Read"); return 0; }
        if (got == 0) break;
        if (!sink(buf.data(), got, total)) { err = "Write failed"; return 0; }
    }
    return (int)status;
}
}  // namespace

HttpResult http_request(const Str& method, const Str& url, const Str& body, const StrVec& headers, int timeout_ms) {
    HttpResult r;
    r.status = do_request(method, url, body, headers, timeout_ms,
                          [&](const char* d, size_t n, int64_t) { r.body.append(d, n); return true; }, r.error);
    if (r.status && !r.ok() && r.error.empty()) r.error = u::fmt("HTTP %d", r.status);
    return r;
}
HttpResult http_post_form(const Str& url, const std::vector<std::pair<Str, Str>>& fields, int timeout_ms) {
    Str body;
    for (auto& kv : fields) {
        if (!body.empty()) body += '&';
        body += u::url_encode(kv.first) + "=" + u::url_encode(kv.second);
    }
    return http_request("POST", url, body, {"Content-Type: application/x-www-form-urlencoded"}, timeout_ms);
}
Str http_download(const Str& url, const Str& path, std::function<void(int64_t, int64_t)> progress, int timeout_ms) {
    u::make_dirs(u::dirname(path));
    Str tmp = path + ".part";
    FILE* f = _wfopen(u::W(tmp).c_str(), L"wb");
    if (!f) return "Cannot write " + tmp;
    int64_t done = 0;
    Str err;
    int st;
    try {
        st = do_request("GET", url, "", {}, timeout_ms, [&](const char* d, size_t n, int64_t total) {
            if (fwrite(d, 1, n, f) != n) return false;
            done += n;
            if (progress) progress(done, total);   // may throw to cancel
            return true;
        }, err, false);
    } catch (...) {
        fclose(f);
        u::remove_file(tmp);
        throw;
    }
    fclose(f);
    if (st < 200 || st >= 300) {
        u::remove_file(tmp);
        return err.empty() ? u::fmt("HTTP %d downloading %s", st, url.c_str()) : err;
    }
    if (!u::rename_file(tmp, path)) return "Cannot rename " + tmp;
    return "";
}

// ---------- TCP ----------
static bool wsa_init() {
    static bool ok = [] { WSADATA w; return WSAStartup(MAKEWORD(2, 2), &w) == 0; }();
    return ok;
}
bool TcpClient::connect(const Str& host, int port, int timeout_ms, Str* err) {
    close();
    if (!wsa_init()) { if (err) *err = "Winsock unavailable"; return false; }
    addrinfo hints{}, *res = nullptr;
    hints.ai_family = AF_UNSPEC; hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &res) != 0 || !res) {
        if (err) *err = "Cannot resolve " + host;
        return false;
    }
    bool ok = false;
    for (addrinfo* a = res; a && !ok; a = a->ai_next) {
        SOCKET s = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
        if (s == INVALID_SOCKET) continue;
        u_long nb = 1; ioctlsocket(s, FIONBIO, &nb);
        ::connect(s, a->ai_addr, (int)a->ai_addrlen);
        fd_set w; FD_ZERO(&w); FD_SET(s, &w);
        fd_set e; FD_ZERO(&e); FD_SET(s, &e);
        timeval tv{timeout_ms / 1000, (timeout_ms % 1000) * 1000};
        if (select(0, nullptr, &w, &e, &tv) > 0 && FD_ISSET(s, &w)) {
            nb = 0; ioctlsocket(s, FIONBIO, &nb);
            sock_ = (uintptr_t)s; ok = true;
        } else closesocket(s);
    }
    freeaddrinfo(res);
    if (!ok && err) *err = u::fmt("Cannot connect to %s:%d", host.c_str(), port);
    return ok;
}
bool TcpClient::send_all(const Str& data) {
    if (!is_open()) return false;
    size_t off = 0;
    while (off < data.size()) {
        int n = send((SOCKET)sock_, data.data() + off, (int)(data.size() - off), 0);
        if (n <= 0) return false;
        off += n;
    }
    return true;
}
int TcpClient::recv_some(char* buf, int n, int timeout_ms) {
    if (!is_open()) return -1;
    fd_set r; FD_ZERO(&r); FD_SET((SOCKET)sock_, &r);
    timeval tv{timeout_ms / 1000, (timeout_ms % 1000) * 1000};
    if (select(0, &r, nullptr, nullptr, &tv) <= 0) return -1;
    int got = recv((SOCKET)sock_, buf, n, 0);
    return got < 0 ? -1 : got;
}
void TcpClient::close() {
    if (is_open()) { closesocket((SOCKET)sock_); sock_ = ~(uintptr_t)0; }
}
