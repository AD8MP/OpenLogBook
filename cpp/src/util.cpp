#include "util.h"
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <algorithm>
#include <chrono>

namespace u {

Str trim(const Str& s) {
    size_t a = 0, b = s.size();
    while (a < b && (unsigned char)s[a] <= ' ') a++;
    while (b > a && (unsigned char)s[b - 1] <= ' ') b--;
    return s.substr(a, b - a);
}
Str upper(Str s) { for (auto& c : s) if (c >= 'a' && c <= 'z') c -= 32; return s; }
Str lower(Str s) { for (auto& c : s) if (c >= 'A' && c <= 'Z') c += 32; return s; }
StrVec split(const Str& s, char sep, bool skip_empty) {
    StrVec out; Str cur;
    for (char c : s) {
        if (c == sep) { if (!skip_empty || !cur.empty()) out.push_back(cur); cur.clear(); }
        else cur += c;
    }
    if (!skip_empty || !cur.empty()) out.push_back(cur);
    return out;
}
StrVec split_ws(const Str& s) {
    StrVec out; Str cur;
    for (char c : s) {
        if ((unsigned char)c <= ' ') { if (!cur.empty()) out.push_back(cur); cur.clear(); }
        else cur += c;
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}
Str join(const StrVec& v, const Str& sep) {
    Str o;
    for (size_t i = 0; i < v.size(); i++) { if (i) o += sep; o += v[i]; }
    return o;
}
bool starts(const Str& s, const Str& p) { return s.size() >= p.size() && s.compare(0, p.size(), p) == 0; }
bool ends(const Str& s, const Str& p) { return s.size() >= p.size() && s.compare(s.size() - p.size(), p.size(), p) == 0; }
bool contains(const Str& s, const Str& p) { return s.find(p) != Str::npos; }
bool icontains(const Str& s, const Str& p) { return lower(s).find(lower(p)) != Str::npos; }
bool has_wildcards(const Str& p) { return p.find_first_of("%?") != Str::npos; }
// Words end at spaces, at , ; ( ) " and at a full stop or the like with a space behind it. US-1234, W1AW/P and 14.074 are one word.
static bool word_gap(const Str& s, size_t i) {
    if (i >= s.size()) return true;
    unsigned char c = s[i];
    if (c <= ' ' || strchr(",;()\"", c)) return true;
    return strchr(".:!?", c) && (i + 1 >= s.size() || (unsigned char)s[i + 1] <= ' ');
}
static bool word_start(const Str& s, size_t i) { return i == 0 || word_gap(s, i - 1); }
static size_t next_char(const Str& s, size_t i) {   // UTF-8
    do i++; while (i < s.size() && ((unsigned char)s[i] & 0xC0) == 0x80);
    return i;
}
static size_t fit(const Str& s, size_t i, const Str& part) {   // end of `part` (may hold ?) at i, or npos
    for (char c : part) {
        if (i >= s.size()) return Str::npos;
        if (c == '?') i = next_char(s, i);
        else if (s[i] == c) i++;
        else return Str::npos;
    }
    return i;
}
bool find_wild(const Str& text, const Str& pattern, size_t from, bool match_case, size_t& at, size_t& len) {
    const Str s = match_case ? text : lower(text), p = match_case ? pattern : lower(pattern);
    StrVec parts = split(p, '%', true);
    if (parts.empty()) {   // only %: everything
        at = from; len = s.size() - std::min(from, s.size());
        return from == 0;
    }
    const bool open_l = p.front() == '%', open_r = p.back() == '%';
    for (size_t i = from; i < s.size(); i = next_char(s, i)) {
        if (!open_l && !word_start(s, i)) continue;
        size_t e = fit(s, i, parts[0]);
        if (e == Str::npos) continue;
        bool ok = parts.size() > 1 || open_r || word_gap(s, e);
        for (size_t k = 1; k < parts.size(); k++) {   // each next part at the first place it fits
            ok = false;
            for (size_t j = e; j < s.size(); j = next_char(s, j)) {
                size_t x = fit(s, j, parts[k]);
                if (x == Str::npos || (k + 1 == parts.size() && !open_r && !word_gap(s, x))) continue;
                e = x; ok = true;
                break;
            }
            if (!ok) break;
        }
        if (!ok) continue;
        if (open_l) while (i > from && !word_start(s, i)) i--;   // an outer % takes the rest of its word
        if (open_r) while (!word_gap(s, e)) e++;
        at = i; len = e - i;
        return true;
    }
    return false;
}
bool matches(const Str& s, const Str& p) {
    size_t at, len;
    return has_wildcards(p) ? find_wild(s, p, 0, false, at, len) : icontains(s, p);
}
Str like_pattern(const Str& p) {
    Str o = "%";
    for (char c : p) {
        if (c == '_' || c == '\\') o += '\\';
        o += c == '?' ? '_' : c;
    }
    return o + "%";
}
Str replace_all(Str s, const Str& from, const Str& to) {
    if (from.empty()) return s;
    size_t pos = 0;
    while ((pos = s.find(from, pos)) != Str::npos) { s.replace(pos, from.size(), to); pos += to.size(); }
    return s;
}
Str fmt(const char* f, ...) {
    va_list ap; va_start(ap, f);
    char buf[1024];
    va_list ap2; va_copy(ap2, ap);
    int n = vsnprintf(buf, sizeof buf, f, ap);
    va_end(ap);
    Str out;
    if (n >= (int)sizeof buf) {
        out.resize(n + 1);
        vsnprintf(&out[0], n + 1, f, ap2);
        out.resize(n);
    } else if (n > 0) out.assign(buf, n);
    va_end(ap2);
    return out;
}
std::optional<double> to_double(const Str& s0) {
    Str s = trim(s0);
    if (s.empty()) return std::nullopt;
    char* end = nullptr;
    double v = strtod(s.c_str(), &end);
    if (end == s.c_str() || *end) return std::nullopt;
    if (!std::isfinite(v)) return std::nullopt;
    return v;
}
std::optional<long long> to_int(const Str& s0) {
    Str s = trim(s0);
    if (s.empty()) return std::nullopt;
    char* end = nullptr;
    long long v = strtoll(s.c_str(), &end, 10);
    if (end == s.c_str() || *end) return std::nullopt;
    return v;
}
bool is_digits(const Str& s) {
    if (s.empty()) return false;
    for (char c : s) if (c < '0' || c > '9') return false;
    return true;
}
Str get(const Row& r, const Str& k, const Str& def) {
    auto it = r.find(k);
    return it == r.end() ? def : it->second;
}
Str commas(long long v) {
    Str s = std::to_string(v < 0 ? -v : v), o;
    int n = 0;
    for (int i = (int)s.size() - 1; i >= 0; i--) {
        o.insert(o.begin(), s[i]);
        if (++n % 3 == 0 && i) o.insert(o.begin(), ',');
    }
    return (v < 0 ? "-" : "") + o;
}
std::wstring W(const Str& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}
Str N(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    Str s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}
Str latin1_to_utf8(const Str& s) {
    Str o;
    for (unsigned char c : s) {
        if (c < 0x80) o += (char)c;
        else { o += (char)(0xC0 | (c >> 6)); o += (char)(0x80 | (c & 0x3F)); }
    }
    return o;
}
bool valid_utf8(const Str& s) {
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), (int)s.size(), nullptr, 0) > 0 || s.empty();
}
Str csv_escape(const Str& s) {
    if (s.find_first_of(",\"\r\n") == Str::npos) return s;
    return "\"" + replace_all(s, "\"", "\"\"") + "\"";
}
StrVec csv_parse_line(const Str& line, char sep) {
    StrVec out; Str cur; bool q = false;
    for (size_t i = 0; i < line.size(); i++) {
        char c = line[i];
        if (q) {
            if (c == '"') { if (i + 1 < line.size() && line[i + 1] == '"') { cur += '"'; i++; } else q = false; }
            else cur += c;
        } else if (c == '"') q = true;
        else if (c == sep) { out.push_back(cur); cur.clear(); }
        else if (c != '\r' && c != '\n') cur += c;
    }
    out.push_back(cur);
    return out;
}
Str url_encode(const Str& s) {
    Str o;
    for (unsigned char c : s) {
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') o += (char)c;
        else o += fmt("%%%02X", c);
    }
    return o;
}
Str xml_unescape(const Str& s) {
    Str o = replace_all(s, "&lt;", "<");
    o = replace_all(o, "&gt;", ">");
    o = replace_all(o, "&quot;", "\"");
    o = replace_all(o, "&apos;", "'");
    o = replace_all(o, "&#39;", "'");
    return replace_all(o, "&amp;", "&");
}

Str url_decode(const Str& s, bool plus) {
    Str o;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '+' && plus) o += ' ';
        else if (s[i] == '%' && i + 2 < s.size() && isxdigit((unsigned char)s[i + 1]) && isxdigit((unsigned char)s[i + 2])) {
            o += (char)strtol(s.substr(i + 1, 2).c_str(), nullptr, 16); i += 2;
        } else o += s[i];
    }
    return o;
}
Str title(const Str& s) {
    Str o; bool start = true;
    for (size_t i = 0; i < s.size(); i++) {
        unsigned char c = s[i];
        if (c >= 0x80) { o += (char)c; start = false; continue; }
        if (isalpha(c)) { o += start ? (char)toupper(c) : (char)tolower(c); start = false; }
        else { o += (char)c; start = true; }
    }
    return o;
}

// ---------- time ----------
static DT from_st(const SYSTEMTIME& st) {
    return DT{st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond};
}
DT utc_now() { SYSTEMTIME st; GetSystemTime(&st); return from_st(st); }
DT local_now() { SYSTEMTIME st; GetLocalTime(&st); return from_st(st); }
static const char* MON[] = {"Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"};
static const char* DAY[] = {"Sun","Mon","Tue","Wed","Thu","Fri","Sat"};
Shown shown;
Str one_dot(const Str& s) {
    const size_t a = s.find('.');
    if (a == Str::npos || s.find('.', a + 1) == Str::npos || s.find_first_not_of("0123456789.") != Str::npos) return s;
    Str out = s.substr(0, a + 1);
    for (size_t i = a + 1; i < s.size(); i++) if (s[i] != '.') out += s[i];
    return out;
}
Str strftime_dt(const DT& d, const char* f) {
    Str o;
    for (const char* p = f; *p; p++) {
        if (*p != '%' || !p[1]) { o += *p; continue; }
        p++;
        switch (*p) {
            case 'Y': o += fmt("%04d", d.year); break;
            case 'y': o += fmt("%02d", d.year % 100); break;
            case 'm': o += fmt("%02d", d.mon); break;
            case 'd': o += fmt("%02d", d.day); break;
            case 'H': o += fmt("%02d", d.hour); break;
            case 'M': o += fmt("%02d", d.min); break;
            case 'S': o += fmt("%02d", d.sec); break;
            case 'x': o += strftime_dt(d, shown.date == 'M' ? "%m/%d/%Y" : shown.date == 'D' ? "%d/%m/%Y" : "%Y-%m-%d"); break;
            case 'X': o += strftime_dt(d, shown.date == 'M' ? "%m/%d" : shown.date == 'D' ? "%d/%m" : "%m-%d"); break;
            case 'b': o += MON[(d.mon + 11) % 12]; break;
            case 'a': { int64_t e = to_epoch(d); int wd = (int)(((e / 86400) % 7 + 11) % 7); o += DAY[wd]; break; }
            case 'I': o += fmt("%02d", d.hour % 12 ? d.hour % 12 : 12); break;
            case 'p': o += d.hour < 12 ? "AM" : "PM"; break;
            case '%': o += '%'; break;
            default: o += '%'; o += *p;
        }
    }
    return o;
}
Str utc_str(const char* f) { return strftime_dt(utc_now(), f); }
static int64_t days_from_civil(int y, int m, int d) {
    y -= m <= 2;
    int64_t era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = (unsigned)(y - era * 400);
    unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (int64_t)doe - 719468;
}
int64_t to_epoch(const DT& d) {
    return days_from_civil(d.year, d.mon, d.day) * 86400 + d.hour * 3600 + d.min * 60 + d.sec;
}
DT from_epoch(int64_t t) {
    int64_t z = (t >= 0 ? t : t - 86399) / 86400;
    int64_t secs = t - z * 86400;
    z += 719468;
    int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    unsigned doe = (unsigned)(z - era * 146097);
    unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int y = (int)(yoe + era * 400);
    unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    unsigned mp = (5 * doy + 2) / 153;
    unsigned dd = doy - (153 * mp + 2) / 5 + 1;
    unsigned mm = mp < 10 ? mp + 3 : mp - 9;
    DT d; d.year = y + (mm <= 2); d.mon = mm; d.day = dd;
    d.hour = (int)(secs / 3600); d.min = (int)(secs % 3600 / 60); d.sec = (int)(secs % 60);
    return d;
}
double mono_seconds() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

// ---------- paths / files ----------
Str app_dir() {
    wchar_t buf[MAX_PATH * 2];
    DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH * 2);
    return dirname(N(std::wstring(buf, n)));
}
Str data_dir() {
    Str d = env("HAMLOG_DATA");
    if (d.empty()) d = path_join(app_dir(), "data");
    make_dirs(d);
    return d;
}
Str path_join(const Str& a, const Str& b) {
    if (a.empty()) return b;
    if (a.back() == '\\' || a.back() == '/') return a + b;
    return a + "\\" + b;
}
Str dirname(const Str& p) {
    size_t i = p.find_last_of("\\/");
    return i == Str::npos ? "" : p.substr(0, i);
}
Str basename(const Str& p) {
    size_t i = p.find_last_of("\\/");
    return i == Str::npos ? p : p.substr(i + 1);
}
Str stem(const Str& p) {
    Str b = basename(p);
    size_t i = b.rfind('.');
    return i == Str::npos ? b : b.substr(0, i);
}
bool file_exists(const Str& p) {
    DWORD a = GetFileAttributesW(W(p).c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
bool dir_exists(const Str& p) {
    DWORD a = GetFileAttributesW(W(p).c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}
bool make_dirs(const Str& p) {
    if (p.empty() || dir_exists(p)) return true;
    return SHCreateDirectoryExW(nullptr, W(p).c_str(), nullptr) == ERROR_SUCCESS || dir_exists(p);
}
int64_t file_mtime(const Str& p) {
    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (!GetFileAttributesExW(W(p).c_str(), GetFileExInfoStandard, &fa)) return 0;
    int64_t t = ((int64_t)fa.ftLastWriteTime.dwHighDateTime << 32) | fa.ftLastWriteTime.dwLowDateTime;
    return t / 10000000LL - 11644473600LL;
}
bool read_file(const Str& p, Str& out) {
    FILE* f = _wfopen(W(p).c_str(), L"rb");
    if (!f) return false;
    out.clear();
    char buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
    fclose(f);
    return true;
}
bool write_file(const Str& p, const Str& data) {
    make_dirs(dirname(p));
    FILE* f = _wfopen(W(p).c_str(), L"wb");
    if (!f) return false;
    bool ok = fwrite(data.data(), 1, data.size(), f) == data.size();
    ok = fclose(f) == 0 && ok;
    return ok;
}
bool remove_file(const Str& p) { return DeleteFileW(W(p).c_str()) != 0; }
bool rename_file(const Str& a, const Str& b) {
    return MoveFileExW(W(a).c_str(), W(b).c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED) != 0;
}
StrVec list_dir(const Str& dir, const Str& pattern) {
    StrVec out;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(W(path_join(dir, pattern)).c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return out;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) out.push_back(N(fd.cFileName));
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    std::sort(out.begin(), out.end());
    return out;
}
Str env(const Str& name) {
    wchar_t buf[4096];
    DWORD n = GetEnvironmentVariableW(W(name).c_str(), buf, 4096);
    return n && n < 4096 ? N(std::wstring(buf, n)) : "";
}
Str temp_dir() {
    wchar_t buf[MAX_PATH + 1];
    DWORD n = GetTempPathW(MAX_PATH + 1, buf);
    return N(std::wstring(buf, n));
}
bool run_hidden(const Str& cmdline, const Str& cwd, unsigned timeout_ms) {
    STARTUPINFOW si{}; si.cb = sizeof si; si.dwFlags = STARTF_USESHOWWINDOW; si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    std::wstring cmd = W(cmdline);
    std::wstring wd = W(cwd);
    if (!CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                        cwd.empty() ? nullptr : wd.c_str(), &si, &pi)) return false;
    DWORD r = WaitForSingleObject(pi.hProcess, timeout_ms);
    DWORD code = 1;
    if (r == WAIT_OBJECT_0) GetExitCodeProcess(pi.hProcess, &code);
    else TerminateProcess(pi.hProcess, 1);
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    return code == 0;
}
void open_shell(const Str& target) {
    ShellExecuteW(nullptr, L"open", W(target).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}
}  // namespace u

// ---------- JSON ----------
namespace {
struct JP {
    const Str& s; size_t i = 0; bool ok = true;
    explicit JP(const Str& t) : s(t) {}
    void ws() { while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) i++; }
    Json val() {
        ws();
        if (i >= s.size()) { ok = false; return {}; }
        char c = s[i];
        if (c == '{') {
            i++; Json j = Json::object(); ws();
            if (i < s.size() && s[i] == '}') { i++; return j; }
            while (ok) {
                ws(); if (i >= s.size() || s[i] != '"') { ok = false; break; }
                Str k = str(); ws();
                if (i >= s.size() || s[i] != ':') { ok = false; break; }
                i++; j.o[k] = val(); ws();
                if (i < s.size() && s[i] == ',') { i++; continue; }
                if (i < s.size() && s[i] == '}') { i++; break; }
                ok = false;
            }
            return j;
        }
        if (c == '[') {
            i++; Json j = Json::array(); ws();
            if (i < s.size() && s[i] == ']') { i++; return j; }
            while (ok) {
                j.a.push_back(val()); ws();
                if (i < s.size() && s[i] == ',') { i++; continue; }
                if (i < s.size() && s[i] == ']') { i++; break; }
                ok = false;
            }
            return j;
        }
        if (c == '"') return Json(str());
        if (s.compare(i, 4, "true") == 0) { i += 4; return Json(true); }
        if (s.compare(i, 5, "false") == 0) { i += 5; return Json(false); }
        if (s.compare(i, 4, "null") == 0) { i += 4; return Json(); }
        char* end = nullptr;
        double v = strtod(s.c_str() + i, &end);
        if (end == s.c_str() + i) { ok = false; return {}; }
        i = end - s.c_str();
        return Json(v);
    }
    static void put_utf8(Str& o, unsigned cp) {
        if (cp < 0x80) o += (char)cp;
        else if (cp < 0x800) { o += (char)(0xC0 | (cp >> 6)); o += (char)(0x80 | (cp & 0x3F)); }
        else if (cp < 0x10000) { o += (char)(0xE0 | (cp >> 12)); o += (char)(0x80 | ((cp >> 6) & 0x3F)); o += (char)(0x80 | (cp & 0x3F)); }
        else { o += (char)(0xF0 | (cp >> 18)); o += (char)(0x80 | ((cp >> 12) & 0x3F)); o += (char)(0x80 | ((cp >> 6) & 0x3F)); o += (char)(0x80 | (cp & 0x3F)); }
    }
    Str str() {
        Str o; i++;
        while (i < s.size() && s[i] != '"') {
            char c = s[i++];
            if (c != '\\') { o += c; continue; }
            if (i >= s.size()) break;
            char e = s[i++];
            switch (e) {
                case 'n': o += '\n'; break; case 't': o += '\t'; break; case 'r': o += '\r'; break;
                case 'b': o += '\b'; break; case 'f': o += '\f'; break;
                case 'u': {
                    unsigned cp = (unsigned)strtoul(s.substr(i, 4).c_str(), nullptr, 16); i += 4;
                    if (cp >= 0xD800 && cp < 0xDC00 && i + 6 <= s.size() && s[i] == '\\' && s[i + 1] == 'u') {
                        unsigned lo = (unsigned)strtoul(s.substr(i + 2, 4).c_str(), nullptr, 16);
                        if (lo >= 0xDC00 && lo < 0xE000) { cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00); i += 6; }
                    }
                    put_utf8(o, cp); break;
                }
                default: o += e;
            }
        }
        if (i < s.size()) i++; else ok = false;
        return o;
    }
};
void dump_str(Str& o, const Str& s) {
    o += '"';
    for (unsigned char c : s) {
        switch (c) {
            case '"': o += "\\\""; break; case '\\': o += "\\\\"; break;
            case '\n': o += "\\n"; break; case '\r': o += "\\r"; break; case '\t': o += "\\t"; break;
            default: if (c < 0x20) o += u::fmt("\\u%04x", c); else o += (char)c;
        }
    }
    o += '"';
}
void dump(Str& o, const Json& j) {
    switch (j.t) {
        case Json::Null: o += "null"; break;
        case Json::Bool: o += j.b ? "true" : "false"; break;
        case Json::Num:
            if (j.n == std::floor(j.n) && std::fabs(j.n) < 1e15) o += u::fmt("%lld", (long long)j.n);
            else o += u::fmt("%.10g", j.n);
            break;
        case Json::String: dump_str(o, j.s); break;
        case Json::Array:
            o += '[';
            for (size_t i = 0; i < j.a.size(); i++) { if (i) o += ", "; dump(o, j.a[i]); }
            o += ']'; break;
        case Json::Object: {
            o += '{'; bool first = true;
            for (auto& kv : j.o) { if (!first) o += ", "; first = false; dump_str(o, kv.first); o += ": "; dump(o, kv.second); }
            o += '}'; break;
        }
    }
}
}  // namespace

Json Json::parse(const Str& text, bool* ok) {
    JP p(text);
    Json j = p.val();
    p.ws();
    if (p.i != text.size()) p.ok = false;
    if (ok) *ok = p.ok;
    return p.ok ? j : Json();
}
Str Json::dump() const { Str o; ::dump(o, *this); return o; }
const Json& Json::operator[](const Str& k) const {
    static const Json null;
    if (t != Object) return null;
    auto it = o.find(k);
    return it == o.end() ? null : it->second;
}
Str Json::str(const Str& def) const {
    if (t == String) return s;
    if (t == Num) {
        if (n == std::floor(n) && std::fabs(n) < 1e15) return u::fmt("%lld", (long long)n);
        return u::fmt("%.10g", n);
    }
    if (t == Bool) return b ? "true" : "false";
    return def;
}
double Json::num(double def) const {
    if (t == Num) return n;
    if (t == String) { auto v = u::to_double(s); return v ? *v : def; }
    if (t == Bool) return b ? 1 : 0;
    return def;
}
StrVec Json::strings() const {
    StrVec v;
    if (t == Array) for (auto& x : a) v.push_back(x.str());
    return v;
}
Json Json::from(const StrVec& v) { Json j = array(); for (auto& s : v) j.a.push_back(Json(s)); return j; }
