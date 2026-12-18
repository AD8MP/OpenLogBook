#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include "lan.h"
#include "adif.h"   // APP_VERSION
#include "ui.h"
#include "database.h"
#include <thread>
#include <random>
#include <list>
#include <algorithm>

namespace lan {
namespace {
const char* HELLO = "OpenLogBook";
const char* DISCOVER = "OPENLOGBOOK-DISCOVER 1";

bool wsa() {
    static bool ok = [] { WSADATA w; return WSAStartup(MAKEWORD(2, 2), &w) == 0; }();
    return ok;
}
int64_t now_s() { return (int64_t)time(nullptr); }

// "..." with JSON escapes (UTF-8 passes through)
void jstr(Str& o, const Str& s) {
    o += '"';
    for (unsigned char c : s) {
        if (c == '"') o += "\\\"";
        else if (c == '\\') o += "\\\\";
        else if (c == '\n') o += "\\n";
        else if (c == '\r') o += "\\r";
        else if (c == '\t') o += "\\t";
        else if (c < 0x20) o += u::fmt("\\u%04x", c);
        else o += (char)c;
    }
    o += '"';
}

// Private, loopback and link-local IPv4 only: the server never talks to the internet.
bool private_ip(const sockaddr_in& a) {
    uint32_t ip = ntohl(a.sin_addr.s_addr);
    return (ip >> 24) == 10 || (ip >> 24) == 127 || (ip >> 20) == (172u << 4 | 1) || (ip >> 16) == (192u << 8 | 168) ||
           (ip >> 16) == (169u << 8 | 254);
}
Str ip_text(const sockaddr_in& a) {
    char b[64] = "";
    inet_ntop(AF_INET, &a.sin_addr, b, sizeof b);
    return b;
}

// A socket carrying one line of JSON per message.
struct Line {
    SOCKET s = INVALID_SOCKET;
    Str buf;
    std::mutex wm;   // writers
    bool open() const { return s != INVALID_SOCKET; }
    void close() {
        if (s != INVALID_SOCKET) { shutdown(s, SD_BOTH); closesocket(s); }
        s = INVALID_SOCKET;
        buf.clear();
    }
    bool send(const Str& line) {
        std::lock_guard<std::mutex> g(wm);
        if (s == INVALID_SOCKET) return false;
        Str d = line + "\n";
        size_t off = 0;
        while (off < d.size()) {
            int n = ::send(s, d.data() + off, (int)std::min<size_t>(d.size() - off, 1 << 20), 0);
            if (n <= 0) return false;
            off += n;
        }
        return true;
    }
    // 1 = got a line, 0 = timed out, -1 = closed or error
    int read(Str& out, int timeout_ms) {
        ULONGLONG end = GetTickCount64() + timeout_ms;
        for (;;) {
            size_t nl = buf.find('\n');
            if (nl != Str::npos) {
                out = buf.substr(0, nl);
                buf.erase(0, nl + 1);
                return 1;
            }
            if (s == INVALID_SOCKET) return -1;
            ULONGLONG now = GetTickCount64();
            if (now >= end) return 0;
            int left = (int)(end - now);
            fd_set r; FD_ZERO(&r); FD_SET(s, &r);
            timeval tv{left / 1000, (left % 1000) * 1000};
            int k = select(0, &r, nullptr, nullptr, &tv);
            if (k < 0) return -1;
            if (k == 0) return 0;
            char tmp[65536];
            int n = recv(s, tmp, sizeof tmp, 0);
            if (n <= 0) return -1;
            buf.append(tmp, (size_t)n);
            if (buf.size() > (64u << 20)) return -1;   // nobody sends lines this long
        }
    }
};

SOCKET tcp_connect(const Str& host, int port, int timeout_ms, Str* err) {
    if (!wsa()) { if (err) *err = "Winsock unavailable"; return INVALID_SOCKET; }
    addrinfo hints{}, *res = nullptr;
    hints.ai_family = AF_INET; hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &res) != 0 || !res) {
        if (err) *err = "cannot find " + host;
        return INVALID_SOCKET;
    }
    SOCKET out = INVALID_SOCKET;
    for (addrinfo* a = res; a && out == INVALID_SOCKET; a = a->ai_next) {
        SOCKET s = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
        if (s == INVALID_SOCKET) continue;
        u_long nb = 1; ioctlsocket(s, FIONBIO, &nb);
        ::connect(s, a->ai_addr, (int)a->ai_addrlen);
        fd_set w; FD_ZERO(&w); FD_SET(s, &w);
        fd_set e; FD_ZERO(&e); FD_SET(s, &e);
        timeval tv{timeout_ms / 1000, (timeout_ms % 1000) * 1000};
        if (select(0, nullptr, &w, &e, &tv) > 0 && FD_ISSET(s, &w)) {
            nb = 0; ioctlsocket(s, FIONBIO, &nb);
            BOOL one = TRUE;
            setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char*)&one, sizeof one);
            out = s;
        } else closesocket(s);
    }
    freeaddrinfo(res);
    if (out == INVALID_SOCKET && err) *err = u::fmt("no answer from %s port %d", host.c_str(), port);
    return out;
}

Str encode_param(const Param& p) {
    switch (p.k) {
        case Param::Text: return "t" + p.s;
        case Param::Int: return "i" + std::to_string(p.i);
        case Param::Real: return u::fmt("r%.17g", p.d);
        default: return "n";
    }
}
Param decode_param(const Str& s) {
    if (s.empty()) return Param();
    Str v = s.substr(1);
    switch (s[0]) {
        case 't': return Param(v);
        case 'i': return Param(u::to_int(v).value_or(0));
        case 'r': return Param(u::to_double(v).value_or(0));
        default: return Param();
    }
}

// ================================================================ server
struct Sess {
    Line ln;
    Str name, op, addr, kind;
    int64_t since = 0;
};
struct Server {
    std::mutex m;
    bool running = false;
    int port = PORT;
    Str path, code, callsign;
    ServerHooks hooks;
    SOCKET listen_s = INVALID_SOCKET, udp_s = INVALID_SOCKET;
    std::list<std::shared_ptr<Sess>> sessions;
    std::map<Str, std::pair<int, int64_t>> fails;   // address -> wrong codes, time of the first one in this run
    std::atomic<int> gen{0};                         // bumped on stop: old threads end
    std::set<Str> watch_names;                       // contest logs to watch (besides the main log)
};
Server& srv() { static Server* s = new Server; return *s; }

void drop_session(const std::shared_ptr<Sess>& s) {
    Server& S = srv();
    bool was_peer = false;
    {
        std::lock_guard<std::mutex> g(S.m);
        for (auto it = S.sessions.begin(); it != S.sessions.end(); ++it)
            if (*it == s) { was_peer = s->kind == "events"; S.sessions.erase(it); break; }
    }
    s->ln.close();
    if (was_peer && S.hooks.peers_changed) S.hooks.peers_changed();
}

Str reply_err(const Str& e) { Str o = "{\"ok\": false, \"error\": "; jstr(o, e); return o + "}"; }

Str run_request(Db& db, const Json& rq, const std::shared_ptr<Sess>&) {
    Str op = rq["op"].str(), sql = rq["sql"].str();
    Params p;
    for (auto& x : rq["p"].a) p.push_back(decode_param(x.str()));
    try {
        if (op == "exec") { db.exec(sql); return "{\"ok\": true}"; }
        if (op == "run") {
            db.run(sql, p);
            return u::fmt("{\"ok\": true, \"last_id\": %lld, \"changes\": %d}", db.last_id(), db.changes());
        }
        if (op == "logged") {
            long long id = u::to_int(sql).value_or(0);
            if (id > 0 && srv().hooks.logged) srv().hooks.logged(id);
            return "{\"ok\": true}";
        }
        if (op == "query") {
            Stmt st(db, sql);
            st.bind(p);
            Str o = "{\"ok\": true, \"cols\": [";
            bool first = true, named = false;
            Str rows;
            while (st.step()) {
                if (!named) {
                    for (int i = 0; i < st.cols(); i++) { if (i) o += ","; jstr(o, st.name(i)); }
                    named = true;
                }
                rows += first ? "[" : ",[";
                first = false;
                for (int i = 0; i < st.cols(); i++) {
                    if (i) rows += ',';
                    if (st.null(i)) rows += "null";
                    else jstr(rows, st.text(i));
                }
                rows += ']';
            }
            if (!named) {   // no rows: still name the columns
                for (int i = 0; i < st.cols(); i++) { if (i) o += ","; jstr(o, st.name(i)); }
            }
            return o + "], \"rows\": [" + rows + "]}";
        }
        return reply_err("unknown request " + op);
    } catch (std::exception& e) {
        return reply_err(e.what());
    }
}

void session_thread(std::shared_ptr<Sess> s, int gen) {
    Server& S = srv();
    Str line;
    // the first line says who it is
    if (s->ln.read(line, 10000) != 1) { s->ln.close(); return; }
    bool ok = false;
    Json h = Json::parse(line, &ok);
    Str why;
    {
        std::lock_guard<std::mutex> g(S.m);
        auto& f = S.fails[s->addr];
        if (f.first >= 5 && now_s() - f.second < 600) why = "too many wrong codes from this computer: try again in 10 minutes";
        else if (!ok || h["hello"].str() != HELLO) why = "not an OpenLogBook client";
        else if (h["ver"].str() != APP_VERSION) why = "this server runs OpenLogBook " + Str(APP_VERSION) + ", the client " + h["ver"].str() + ": use the same version on both";
        else if (h["code"].str() != S.code) {
            if (now_s() - f.second >= 600) f = {0, now_s()};
            f.first++;
            why = "wrong code";
        } else S.fails.erase(s->addr);
    }
    if (!why.empty()) { s->ln.send(reply_err(why)); s->ln.close(); return; }
    Str dbname = h["db"].str(), dbpath = S.path;
    if (!dbname.empty()) {
        dbpath = contest_path(dbname);
        if (dbpath.empty()) { s->ln.send(reply_err("no such log")); s->ln.close(); return; }
    }
    s->kind = h["kind"].str() == "events" ? "events" : h["kind"].str() == "test" ? "test" : "db";
    s->name = h["name"].str().substr(0, 40);
    s->op = h["op"].str().substr(0, 8);
    s->since = now_s();
    {
        std::lock_guard<std::mutex> g(S.m);
        if (S.gen != gen || !S.running) { s->ln.close(); return; }
        S.sessions.push_back(s);
    }
    Str hi = "{\"ok\": true, \"server\": ";
    jstr(hi, computer_name());
    hi += ", \"call\": ";
    jstr(hi, S.callsign);
    s->ln.send(hi + "}");
    if (s->kind == "test") { drop_session(s); return; }
    if (s->kind == "events") {
        if (S.hooks.peers_changed) S.hooks.peers_changed();
        // nothing comes from the client on this connection; just notice when it goes
        while (S.gen == gen) {
            int r = s->ln.read(line, 1000);
            if (r < 0) break;
        }
        drop_session(s);
        return;
    }
    std::unique_ptr<Db> db;
    try {
        if (!dbname.empty()) {
            { LogDB make(dbpath, u::path_join(u::data_dir(), "config.db")); }   // creates the contest log if new
            server_watch(dbname);
        }
        db = std::make_unique<Db>(dbpath, 30000);
        db->exec("PRAGMA journal_mode=WAL");
    } catch (std::exception& e) {
        s->ln.send(reply_err(e.what()));
        drop_session(s);
        return;
    }
    while (S.gen == gen) {
        int r = s->ln.read(line, 1000);
        if (r < 0) break;
        if (r == 0) continue;
        bool pok = false;
        Json rq = Json::parse(line, &pok);
        Str out = pok ? run_request(*db, rq, s) : reply_err("bad request");
        if (!s->ln.send(out)) break;
    }
    try { db->exec("ROLLBACK"); } catch (...) {}   // a transaction left open by a client that went away
    drop_session(s);
}

void broadcast_events(const Str& line) {
    Server& S = srv();
    std::vector<std::shared_ptr<Sess>> ev;
    {
        std::lock_guard<std::mutex> g(S.m);
        for (auto& s : S.sessions) if (s->kind == "events") ev.push_back(s);
    }
    for (auto& s : ev) s->ln.send(line);
}

// Notices every commit to log.db, by this program or a client, and tells the clients.
void watch_thread(std::shared_ptr<Db> w, Str last, int gen) {
    Server& S = srv();
    int tick = 0;
    struct W { std::shared_ptr<Db> db; Str last; };
    std::map<Str, W> logs = {{"", {w, last}}};
    while (S.gen == gen) {
        Sleep(500);
        std::set<Str> names;
        { std::lock_guard<std::mutex> g(S.m); names = S.watch_names; }
        for (auto& n : names)
            if (!logs.count(n)) {
                try {
                    auto d = std::make_shared<Db>(contest_path(n), 5000);
                    logs[n] = {d, d->scalar("PRAGMA data_version")};
                } catch (...) {}
            }
        for (auto& [name, x] : logs) {
            Str v;
            try { v = x.db->scalar("PRAGMA data_version"); } catch (...) { continue; }
            if (v.empty()) continue;
            if (v != x.last) {
                Str ev = "{\"ev\": \"changed\", \"db\": ";
                jstr(ev, name);
                broadcast_events(ev + "}");
                if (S.hooks.changed) S.hooks.changed(name);
            }
            x.last = v;
        }
        if (++tick % 30 == 0) broadcast_events("{\"ev\": \"ping\"}");
    }
}

void accept_thread(SOCKET ls, int gen) {
    Server& S = srv();
    while (S.gen == gen) {
        sockaddr_in a{};
        int al = sizeof a;
        SOCKET c = accept(ls, (sockaddr*)&a, &al);
        if (c == INVALID_SOCKET) { if (S.gen != gen) break; Sleep(200); continue; }
        if (!private_ip(a)) { closesocket(c); continue; }
        BOOL one = TRUE;
        setsockopt(c, IPPROTO_TCP, TCP_NODELAY, (const char*)&one, sizeof one);
        auto s = std::make_shared<Sess>();
        s->ln.s = c;
        s->addr = ip_text(a);
        std::thread(session_thread, s, gen).detach();
    }
}

void udp_thread(SOCKET us, int gen) {
    Server& S = srv();
    char buf[512];
    while (S.gen == gen) {
        sockaddr_in a{};
        int al = sizeof a;
        int n = recvfrom(us, buf, sizeof buf - 1, 0, (sockaddr*)&a, &al);
        if (n <= 0) { if (S.gen != gen) break; continue; }
        if (!private_ip(a) || Str(buf, (size_t)n) != DISCOVER) continue;
        Str o = "{\"app\": ";
        jstr(o, HELLO);
        o += ", \"name\": "; jstr(o, computer_name());
        o += ", \"call\": "; jstr(o, S.callsign);
        o += ", \"ver\": "; jstr(o, APP_VERSION);
        o += u::fmt(", \"port\": %d}", S.port);
        sendto(us, o.data(), (int)o.size(), 0, (sockaddr*)&a, al);
    }
}
}  // namespace

Str computer_name() {
    wchar_t b[MAX_COMPUTERNAME_LENGTH + 2] = L"";
    DWORD n = MAX_COMPUTERNAME_LENGTH + 1;
    GetComputerNameW(b, &n);
    return u::N(b);
}
StrVec local_addresses() {
    StrVec out;
    if (!wsa()) return out;
    char host[256] = "";
    if (gethostname(host, sizeof host) != 0) return out;
    addrinfo hints{}, *res = nullptr;
    hints.ai_family = AF_INET;
    if (getaddrinfo(host, nullptr, &hints, &res) != 0) return out;
    for (addrinfo* a = res; a; a = a->ai_next) {
        Str ip = ip_text(*(sockaddr_in*)a->ai_addr);
        if (std::find(out.begin(), out.end(), ip) == out.end() && !u::starts(ip, "127.")) out.push_back(ip);
    }
    freeaddrinfo(res);
    return out;
}
Str random_code() {
    std::random_device rd;
    return u::fmt("%04u", (unsigned)(rd() % 10000));
}

Str server_start(const Str& log_path, int port, const Str& code, const Str& callsign, ServerHooks hooks) {
    server_stop();
    if (!wsa()) return "Winsock unavailable";
    Server& S = srv();
    SOCKET ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    Str only = u::env("HAMLOG_NET_BIND");   // testing: listen on one address only (127.0.0.1 needs no firewall rule)
    if (!only.empty()) inet_pton(AF_INET, only.c_str(), &a.sin_addr);
    a.sin_port = htons((u_short)port);
    BOOL excl = TRUE;
    setsockopt(ls, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char*)&excl, sizeof excl);
    if (ls == INVALID_SOCKET || bind(ls, (sockaddr*)&a, sizeof a) != 0 || listen(ls, 16) != 0) {
        int e = WSAGetLastError();
        if (ls != INVALID_SOCKET) closesocket(ls);
        return e == WSAEADDRINUSE ? u::fmt("port %d is already in use (is OpenLogBook already a server on this computer?)", port)
                                  : u::fmt("cannot listen on port %d (error %d)", port, e);
    }
    SOCKET us = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    sockaddr_in ua = a;
    ua.sin_port = htons((u_short)(port + 1));
    if (us != INVALID_SOCKET && bind(us, (sockaddr*)&ua, sizeof ua) != 0) { closesocket(us); us = INVALID_SOCKET; }
    int gen;
    {
        std::lock_guard<std::mutex> g(S.m);
        S.running = true;
        S.port = port;
        S.path = log_path;
        S.code = code;
        S.callsign = callsign;
        S.hooks = std::move(hooks);
        S.listen_s = ls;
        S.udp_s = us;
        S.fails.clear();
        gen = ++S.gen;
    }
    std::thread(accept_thread, ls, gen).detach();
    if (us != INVALID_SOCKET) std::thread(udp_thread, us, gen).detach();
    // read the log's version now, before any client can change it
    std::shared_ptr<Db> w;
    Str v0;
    try { w = std::make_shared<Db>(log_path, 5000); v0 = w->scalar("PRAGMA data_version"); } catch (...) {}
    if (w) std::thread(watch_thread, w, v0, gen).detach();
    return "";
}
void server_stop() {
    Server& S = srv();
    std::list<std::shared_ptr<Sess>> old;
    {
        std::lock_guard<std::mutex> g(S.m);
        if (!S.running) return;
        S.running = false;
        S.gen++;
        if (S.listen_s != INVALID_SOCKET) closesocket(S.listen_s);
        if (S.udp_s != INVALID_SOCKET) closesocket(S.udp_s);
        S.listen_s = S.udp_s = INVALID_SOCKET;
        old.swap(S.sessions);
    }
    for (auto& s : old) s->ln.close();
    if (S.hooks.peers_changed) S.hooks.peers_changed();
}
void server_watch(const Str& db) {
    if (db.empty() || contest_path(db).empty()) return;
    std::lock_guard<std::mutex> g(srv().m);
    srv().watch_names.insert(db);
}
Str contest_path(const Str& db) {
    if (db.empty() || db.size() > 40) return "";
    for (char c : db) if (!isalnum((unsigned char)c) && c != '-') return "";
    Str dir = u::path_join(u::data_dir(), "contests");
    CreateDirectoryW(u::W(dir).c_str(), nullptr);
    return u::path_join(dir, db + ".db");
}
bool server_running() { std::lock_guard<std::mutex> g(srv().m); return srv().running; }
int server_port() { return srv().port; }
void server_set_code(const Str& code) {
    Server& S = srv();
    std::list<std::shared_ptr<Sess>> old;
    {
        std::lock_guard<std::mutex> g(S.m);
        S.code = code;
        old.swap(S.sessions);
    }
    for (auto& s : old) s->ln.close();
    if (S.hooks.peers_changed) S.hooks.peers_changed();
}
std::vector<Peer> server_peers() {
    Server& S = srv();
    std::vector<Peer> v;
    std::lock_guard<std::mutex> g(S.m);
    for (auto& s : S.sessions) if (s->kind == "events") v.push_back({s->name, s->op, s->addr, s->since});
    return v;
}

// ================================================================ client
namespace {
struct Client {
    std::mutex m;
    Str host, code, op, server_name;
    int port = PORT;
    ClientHooks hooks;
    std::atomic<bool> online{false};
    bool started = false;
};
Client& cli() { static Client* c = new Client; return *c; }

Str hello_line(const Str& code, const Str& kind, const Str& op, const Str& db = "") {
    Str o = "{\"hello\": ";
    jstr(o, HELLO);
    o += ", \"ver\": "; jstr(o, APP_VERSION);
    o += ", \"code\": "; jstr(o, code);
    o += ", \"kind\": "; jstr(o, kind);
    o += ", \"name\": "; jstr(o, computer_name());
    o += ", \"op\": "; jstr(o, op);
    o += ", \"db\": "; jstr(o, db);
    return o + "}";
}
// Connect and say hello. "" if accepted.
Str open_session(Line& ln, const Str& host, int port, const Str& code, const Str& kind, const Str& op, Str* server = nullptr,
                 const Str& db = "") {
    Str err;
    ln.close();
    ln.s = tcp_connect(host, port, 3000, &err);
    if (!ln.open()) return err;
    Str line;
    if (!ln.send(hello_line(code, kind, op, db)) || ln.read(line, 8000) != 1) { ln.close(); return "the server did not answer"; }
    bool ok = false;
    Json r = Json::parse(line, &ok);
    if (!ok || !r["ok"].b) { ln.close(); return ok ? r["error"].str() : "unexpected answer"; }
    if (server) *server = r["server"].str();
    return "";
}

class Link : public DbRemote {
public:
    explicit Link(const Str& db) : db_(db) {}
    RemoteResult call(const Str& op, const Str& sql, const Params& p) override {
        std::lock_guard<std::mutex> g(m_);
        Client& C = cli();
        RemoteResult r;
        if (!C.online) { ln_.close(); r.offline = true; return r; }
        Str rq = "{\"op\": ";
        jstr(rq, op);
        rq += ", \"sql\": "; jstr(rq, sql);
        rq += ", \"p\": [";
        for (size_t i = 0; i < p.size(); i++) { if (i) rq += ","; jstr(rq, encode_param(p[i])); }
        rq += "]}";
        Str host, code, opi;
        int port;
        { std::lock_guard<std::mutex> g2(C.m); host = C.host; code = C.code; opi = C.op; port = C.port; }
        bool sent = false;
        for (int attempt = 0; attempt < 2 && !sent; attempt++) {
            if (!ln_.open() && !open_session(ln_, host, port, code, "db", opi, nullptr, db_).empty()) break;
            sent = ln_.send(rq);
            if (!sent) ln_.close();   // a connection the server dropped: one more try on a new one
        }
        Str line;
        if (!sent || ln_.read(line, 180000) != 1) {
            ln_.close();
            C.online = false;
            r.offline = true;
            return r;
        }
        bool ok = false;
        Json j = Json::parse(line, &ok);
        if (!ok) { r.error = "unexpected answer from the server"; return r; }
        r.ok = j["ok"].b;
        r.error = j["error"].str();
        r.last_id = (long long)j["last_id"].num();
        r.changes = (int)j["changes"].num();
        for (auto& c : j["cols"].a) r.cols.push_back(c.s);
        const auto& rows = j["rows"].a;
        r.rows.reserve(rows.size());
        r.nulls.reserve(rows.size());
        for (auto& row : rows) {
            StrVec v;
            std::vector<char> nl;
            v.reserve(row.a.size());
            nl.reserve(row.a.size());
            for (auto& x : row.a) { v.push_back(x.t == Json::String ? x.s : x.str()); nl.push_back(x.t == Json::Null); }
            r.rows.push_back(std::move(v));
            r.nulls.push_back(std::move(nl));
        }
        return r;
    }
    ~Link() { ln_.close(); }
private:
    std::mutex m_;
    Line ln_;
    Str db_;
};

// Keeps the events connection: "changed" from the server, and noticing when it goes away or comes back.
void events_thread(std::shared_ptr<Line> ln) {
    Client& C = cli();
    ULONGLONG last_rx = GetTickCount64();
    auto set_state = [&](bool on) {
        C.online = on;
        if (auto f = C.hooks.state) ui::post([f, on]() { f(on); });
    };
    for (;;) {
        if (!ln->open()) {
            Str host, code, op;
            int port;
            { std::lock_guard<std::mutex> g(C.m); host = C.host; code = C.code; op = C.op; port = C.port; }
            Str name;
            if (open_session(*ln, host, port, code, "events", op, &name).empty()) {
                { std::lock_guard<std::mutex> g(C.m); C.server_name = name; }
                last_rx = GetTickCount64();
                set_state(true);
            } else {
                for (int i = 0; i < 20; i++) Sleep(250);   // try again in 5 s
                continue;
            }
        }
        if (!C.online) { ln->close(); set_state(false); continue; }   // a request found the server gone
        Str line;
        int r = ln->read(line, 1000);
        if (r == 1) {
            last_rx = GetTickCount64();
            bool ok = false;
            Json j = Json::parse(line, &ok);
            if (ok && j["ev"].str() == "changed")
                if (auto f = C.hooks.changed) { Str db = j["db"].str(); ui::post([f, db]() { f(db); }); }
        }
        if (r < 0 || GetTickCount64() - last_rx > 45000) { ln->close(); set_state(false); }
    }
}

// ---- pending.db
std::mutex pend_m;
Db& pend() {
    static Db* d = [] {
        Db* x = new Db(u::path_join(u::data_dir(), "pending.db"));
        x->exec("CREATE TABLE IF NOT EXISTS pending (id INTEGER PRIMARY KEY AUTOINCREMENT, saved TEXT, qso TEXT)");
        return x;
    }();
    return *d;
}
}  // namespace

std::vector<Found> discover(int wait_ms) {
    std::vector<Found> out;
    if (!wsa()) return out;
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) return out;
    BOOL yes = TRUE;
    setsockopt(s, SOL_SOCKET, SO_BROADCAST, (const char*)&yes, sizeof yes);
    sockaddr_in me{};
    me.sin_family = AF_INET;
    bind(s, (sockaddr*)&me, sizeof me);
    auto send_to = [&](uint32_t ip, int port) {
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(ip);
        a.sin_port = htons((u_short)port);
        sendto(s, DISCOVER, (int)strlen(DISCOVER), 0, (sockaddr*)&a, sizeof a);
    };
    for (int port : {PORT + 1}) {
        send_to(INADDR_BROADCAST, port);
        send_to(INADDR_LOOPBACK, port);
        // the broadcast address of each network this computer is on (assuming the usual 255.255.255.0)
        for (auto& ip : local_addresses()) {
            in_addr x{};
            if (inet_pton(AF_INET, ip.c_str(), &x) == 1) send_to((ntohl(x.s_addr) & 0xFFFFFF00u) | 0xFF, port);
        }
    }
    ULONGLONG end = GetTickCount64() + wait_ms;
    char buf[1024];
    while (GetTickCount64() < end) {
        int left = (int)(end - GetTickCount64());
        fd_set r; FD_ZERO(&r); FD_SET(s, &r);
        timeval tv{left / 1000, (left % 1000) * 1000};
        if (select(0, &r, nullptr, nullptr, &tv) <= 0) break;
        sockaddr_in a{};
        int al = sizeof a;
        int n = recvfrom(s, buf, sizeof buf, 0, (sockaddr*)&a, &al);
        if (n <= 0) continue;
        bool ok = false;
        Json j = Json::parse(Str(buf, (size_t)n), &ok);
        if (!ok || j["app"].str() != HELLO) continue;
        Found f{j["name"].str(), j["call"].str(), ip_text(a), j["ver"].str(), (int)j["port"].num(PORT)};
        // the same server seen twice (loopback and the network): keep the network address
        bool dup = false;
        for (auto& o : out)
            if (o.name == f.name && o.port == f.port) {
                dup = true;
                if (u::starts(o.addr, "127.") && !u::starts(f.addr, "127.")) o.addr = f.addr;
            }
        if (!dup) out.push_back(f);
    }
    closesocket(s);
    return out;
}
Str try_server(const Str& host, int port, const Str& code, Str* server_name) {
    Line ln;
    Str e = open_session(ln, host, port, code, "test", "", server_name);
    ln.close();
    return e;
}
void client_start(const Str& host, int port, const Str& code, const Str& op, ClientHooks hooks) {
    Client& C = cli();
    {
        std::lock_guard<std::mutex> g(C.m);
        C.host = host; C.port = port; C.code = code; C.op = op;
        C.hooks = std::move(hooks);
        if (C.started) return;
        C.started = true;
    }
    auto ln = std::make_shared<Line>();
    Str name;
    if (open_session(*ln, host, port, code, "events", op, &name).empty()) {
        std::lock_guard<std::mutex> g(C.m);
        C.server_name = name;
        C.online = true;
    }
    std::thread(events_thread, ln).detach();
}
bool client_online() { return cli().online; }
Str client_server() {
    Client& C = cli();
    std::lock_guard<std::mutex> g(C.m);
    Str n = C.server_name.empty() ? C.host : C.server_name + " (" + C.host + ")";
    return n;
}
std::shared_ptr<DbRemote> client_link(const Str& db) { return std::make_shared<Link>(db); }
void client_note_logged(long long id) {
    if (id <= 0) return;
    auto l = client_link();
    l->call("logged", std::to_string(id), {});
}

void pending_add(const Row& q) {
    std::lock_guard<std::mutex> g(pend_m);
    Json j = Json::object();
    for (auto& [k, v] : q) j[k] = Json(v);
    pend().run("INSERT INTO pending (saved, qso) VALUES (?, ?)", {u::utc_str("%Y-%m-%d %H:%M:%S"), j.dump()});
}
std::vector<std::pair<long long, Row>> pending_all() {
    std::lock_guard<std::mutex> g(pend_m);
    std::vector<std::pair<long long, Row>> v;
    for (auto& r : pend().query("SELECT id, qso FROM pending ORDER BY id")) {
        Json j = Json::parse(r["qso"]);
        Row q;
        for (auto& [k, x] : j.o) q[k] = x.str();
        v.push_back({u::to_int(r["id"]).value_or(0), q});
    }
    return v;
}
void pending_remove(long long id) {
    std::lock_guard<std::mutex> g(pend_m);
    pend().run("DELETE FROM pending WHERE id=?", {id});
}
int pending_count() {
    std::lock_guard<std::mutex> g(pend_m);
    return (int)u::to_int(pend().scalar("SELECT COUNT(*) FROM pending", {}, "0")).value_or(0);
}
}  // namespace lan
