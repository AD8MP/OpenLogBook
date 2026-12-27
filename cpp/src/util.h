// Common helpers: strings (UTF-8), time, paths, files, a small JSON value type.
#pragma once
#include <string>
#include <vector>
#include <map>
#include <set>
#include <memory>
#include <optional>
#include <functional>
#include <cstdint>
#include <ctime>

using Str = std::string;
using StrVec = std::vector<std::string>;
using Row = std::map<std::string, std::string>;   // a QSO / record: column -> text value

namespace u {
// ---------- strings ----------
Str trim(const Str& s);
Str upper(Str s);
Str lower(Str s);
StrVec split(const Str& s, char sep, bool skip_empty = false);
StrVec split_ws(const Str& s);
Str join(const StrVec& v, const Str& sep);
bool starts(const Str& s, const Str& p);
bool ends(const Str& s, const Str& p);
bool contains(const Str& s, const Str& p);
bool icontains(const Str& s, const Str& p);
// What every search box understands: plain text is found anywhere, upper or lower case. With % (zero or more characters)
// or ? (one character) in it, the pattern fits whole words: W1% = words starting with W1, %son = ending with son.
bool has_wildcards(const Str& p);
bool find_wild(const Str& s, const Str& p, size_t from, bool match_case, size_t& at, size_t& len);   // the next match
bool matches(const Str& s, const Str& p);
Str like_pattern(const Str& p);          // for SQL "LIKE ? ESCAPE '\\'": finds all that matches() does; with wildcards also more
Str replace_all(Str s, const Str& from, const Str& to);
Str fmt(const char* f, ...);
std::optional<double> to_double(const Str& s);
std::optional<long long> to_int(const Str& s);
bool is_digits(const Str& s);
Str get(const Row& r, const Str& k, const Str& def = "");
Str commas(long long v);                 // 12,345
std::wstring W(const Str& s);            // UTF-8 -> UTF-16
Str N(const std::wstring& w);            // UTF-16 -> UTF-8
Str latin1_to_utf8(const Str& s);
bool valid_utf8(const Str& s);
Str csv_escape(const Str& s);
StrVec csv_parse_line(const Str& line, char sep = ',');
Str url_encode(const Str& s);
Str xml_unescape(const Str& s);
Str url_decode(const Str& s, bool plus = true);
Str title(const Str& s);              // Python str.title()

// ---------- time ----------
struct DT {                              // broken-down UTC or local time
    int year = 1970, mon = 1, day = 1, hour = 0, min = 0, sec = 0;
};
DT utc_now();
DT local_now();
Str strftime_dt(const DT& d, const char* f);   // %Y %m %d %H %M %S %y %b; %x the date as the user wants it, %X without its year
// How dates and frequencies are shown and typed (View > Date pattern, View > Frequency). The log itself always keeps
// YYYYMMDD and MHz, and so do the files and uploads other programs read (ADIF, POTA, SOTA, QRZ, eQSL).
Str one_dot(const Str& s);        // 14.074.000 -> 14.074000: only the first dot of a number stays
struct Shown { char date = 'Y'; bool khz = false; int dec = 3; };   // date: 'Y' YMD, 'M' MDY, 'D' DMY
extern Shown shown;
Str utc_str(const char* f);                    // utc_now formatted
int64_t to_epoch(const DT& d);                 // UTC epoch seconds
DT from_epoch(int64_t t);
double mono_seconds();                          // monotonic clock

// ---------- paths / files ----------
Str app_dir();
Str data_dir();                     // HAMLOG_DATA or <exe>/data, created if missing
Str path_join(const Str& a, const Str& b);
Str dirname(const Str& p);
Str basename(const Str& p);
Str stem(const Str& p);
bool file_exists(const Str& p);
bool dir_exists(const Str& p);
bool make_dirs(const Str& p);
int64_t file_mtime(const Str& p);   // epoch seconds
bool read_file(const Str& p, Str& out);
bool write_file(const Str& p, const Str& data);
bool remove_file(const Str& p);
bool rename_file(const Str& a, const Str& b);
StrVec list_dir(const Str& dir, const Str& pattern = "*");   // file names only
Str env(const Str& name);
Str temp_dir();
bool run_hidden(const Str& cmdline, const Str& cwd = "", unsigned timeout_ms = 600000);
void open_shell(const Str& target);  // ShellExecute "open"
}

// ---------- JSON ----------
struct Json {
    enum T { Null, Bool, Num, String, Array, Object } t = Null;
    bool b = false;
    double n = 0;
    Str s;
    std::vector<Json> a;
    std::map<Str, Json> o;
    Json() {}
    Json(bool v) : t(Bool), b(v) {}
    Json(double v) : t(Num), n(v) {}
    Json(int v) : t(Num), n(v) {}
    Json(long long v) : t(Num), n((double)v) {}
    Json(const Str& v) : t(String), s(v) {}
    Json(const char* v) : t(String), s(v) {}
    static Json array() { Json j; j.t = Array; return j; }
    static Json object() { Json j; j.t = Object; return j; }
    static Json parse(const Str& text, bool* ok = nullptr);
    Str dump() const;
    const Json& operator[](const Str& k) const;
    Json& operator[](const Str& k) { t = Object; return o[k]; }
    bool has(const Str& k) const { return t == Object && o.count(k); }
    Str str(const Str& def = "") const;     // string or number as text
    double num(double def = 0) const;
    void push(const Json& v) { t = Array; a.push_back(v); }
    size_t size() const { return t == Array ? a.size() : t == Object ? o.size() : 0; }
    StrVec strings() const;                  // array of strings
    static Json from(const StrVec& v);
};
