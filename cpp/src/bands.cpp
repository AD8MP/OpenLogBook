#include "bands.h"
#ifndef _USE_MATH_DEFINES
#define _USE_MATH_DEFINES
#endif
#include <cmath>
#include <regex>

const std::vector<BandDef> BANDS = {
    {"2190m", 0.1357, 0.1378}, {"630m", 0.472, 0.479}, {"560m", 0.501, 0.504},
    {"160m", 1.8, 2.0}, {"80m", 3.5, 4.0}, {"60m", 5.06, 5.45},
    {"40m", 7.0, 7.3}, {"30m", 10.1, 10.15}, {"20m", 14.0, 14.35},
    {"17m", 18.068, 18.168}, {"15m", 21.0, 21.45}, {"12m", 24.89, 24.99},
    {"10m", 28.0, 29.7}, {"8m", 40.0, 45.0}, {"6m", 50.0, 54.0},
    {"5m", 54.000001, 69.9}, {"4m", 70.0, 71.0}, {"2m", 144.0, 148.0},
    {"1.25m", 222.0, 225.0}, {"70cm", 420.0, 450.0}, {"33cm", 902.0, 928.0},
    {"23cm", 1240.0, 1300.0}, {"13cm", 2300.0, 2450.0}, {"9cm", 3300.0, 3500.0},
    {"6cm", 5650.0, 5925.0}, {"3cm", 10000.0, 10500.0}, {"1.25cm", 24000.0, 24250.0},
    {"6mm", 47000.0, 47200.0}, {"4mm", 75500.0, 81000.0},
};
const StrVec& BAND_NAMES() {
    static StrVec v = [] { StrVec r; for (auto& b : BANDS) r.push_back(b.name); return r; }();
    return v;
}
std::optional<double> band_default_freq(const Str& band) {
    static const std::map<Str, double> m = {
        {"160m", 1.840}, {"80m", 3.573}, {"60m", 5.357}, {"40m", 7.074}, {"30m", 10.136},
        {"20m", 14.074}, {"17m", 18.100}, {"15m", 21.074}, {"12m", 24.915}, {"10m", 28.074},
        {"6m", 50.313}, {"2m", 146.520}, {"1.25m", 223.500}, {"70cm", 446.000}};
    auto it = m.find(band);
    if (it == m.end()) return std::nullopt;
    return it->second;
}
const std::vector<std::pair<Str, ModePair>>& MODE_MAP() {
    static const std::vector<std::pair<Str, ModePair>> m = {
        {"SSB", {"SSB", ""}}, {"USB", {"SSB", "USB"}}, {"LSB", {"SSB", "LSB"}},
        {"CW", {"CW", ""}}, {"AM", {"AM", ""}}, {"FM", {"FM", ""}},
        {"FT8", {"FT8", ""}}, {"FT4", {"MFSK", "FT4"}}, {"JS8", {"MFSK", "JS8"}},
        {"Q65", {"MFSK", "Q65"}}, {"FST4", {"MFSK", "FST4"}}, {"JT65", {"JT65", ""}},
        {"JT9", {"JT9", ""}}, {"MSK144", {"MSK144", ""}}, {"WSPR", {"WSPR", ""}},
        {"RTTY", {"RTTY", ""}}, {"PSK31", {"PSK", "PSK31"}}, {"PSK63", {"PSK", "PSK63"}},
        {"OLIVIA", {"OLIVIA", ""}}, {"CONTESTI", {"CONTESTI", ""}}, {"HELL", {"HELL", ""}},
        {"SSTV", {"SSTV", ""}}, {"PKT", {"PKT", ""}}, {"VARA", {"DYNAMIC", "VARA HF"}},
        {"DSTAR", {"DIGITALVOICE", "DSTAR"}}, {"DMR", {"DIGITALVOICE", "DMR"}},
        {"C4FM", {"DIGITALVOICE", "C4FM"}}, {"FREEDV", {"DIGITALVOICE", "FREEDV"}},
        {"M17", {"DIGITALVOICE", "M17"}}, {"ATV", {"ATV", ""}}};
    return m;
}
const StrVec& MODES() {
    static StrVec v = [] { StrVec r; for (auto& m : MODE_MAP()) r.push_back(m.first); return r; }();
    return v;
}
static const std::set<Str> PHONE_MODES = {"SSB", "USB", "LSB", "AM", "FM", "DSTAR", "DMR", "C4FM", "FREEDV", "M17", "ATV", "SSTV"};
static const std::set<Str> WSJT_MODES = {"FT8", "FT4", "JS8", "Q65", "FST4", "JT65", "JT9", "MSK144", "WSPR"};

Str freq_to_band(double f) {
    for (auto& b : BANDS) if (b.lo <= f && f <= b.hi) return b.name;
    return "";
}
Str freq_to_band(const Str& s) {
    auto f = u::to_double(s);
    return f ? freq_to_band(*f) : "";
}
ModePair mode_to_adif(const Str& d) {
    Str m = u::upper(u::trim(d));
    for (auto& kv : MODE_MAP()) if (kv.first == m) return kv.second;
    return {m, ""};
}
Str adif_to_display_mode(const Str& mode0, const Str& sub0) {
    Str mode = u::upper(mode0), sub = u::upper(sub0);
    if (!sub.empty()) {
        for (auto& kv : MODE_MAP()) if (kv.second.submode == sub) return kv.first;
        return sub;
    }
    return mode;
}
Str default_rst(const Str& d) {
    Str m = u::upper(d);
    if (PHONE_MODES.count(m)) return "59";
    if (WSJT_MODES.count(m)) return "-10";
    return "599";
}
Str rig_mode_to_display(const Str& r) {
    Str m = u::upper(r);
    if (m == "USB" || m == "LSB") return "SSB";
    if (u::starts(m, "CW")) return "CW";
    if (u::starts(m, "RTTY") || m == "FSK" || m == "FSK-R") return "RTTY";
    static const std::set<Str> data = {"PKTUSB", "PKTLSB", "USB-D", "LSB-D", "DATA-U", "DATA-L", "DIG", "D-USB",
                                       "DATA", "DATA-R", "PKT", "PSK", "PSK-R", "AM-D"};
    if (data.count(m)) return "FT8";
    if (m == "DV") return "DSTAR";
    if (m == "C4FM") return "C4FM";
    if (u::starts(m, "FM") || m == "PKTFM" || m == "WFM") return "FM";
    if (u::starts(m, "AM")) return "AM";
    for (auto& kv : MODE_MAP()) if (kv.first == m) return m;
    return "";
}

// ---------- geo ----------
static double rad(double d) { return d * M_PI / 180.0; }
static double deg(double r) { return r * 180.0 / M_PI; }

std::optional<LatLon> grid_to_latlon(const Str& grid) {
    Str g = u::upper(u::trim(grid));
    if (g.size() < 4 || g.size() % 2) return std::nullopt;
    if (!(g[0] >= 'A' && g[0] <= 'R' && g[1] >= 'A' && g[1] <= 'R' && isdigit((unsigned char)g[2]) && isdigit((unsigned char)g[3])))
        return std::nullopt;
    double lon = (g[0] - 65) * 20 - 180, lat = (g[1] - 65) * 10 - 90;
    lon += (g[2] - '0') * 2;
    lat += (g[3] - '0');
    double lon_size = 2.0, lat_size = 1.0;
    if (g.size() >= 6) {
        if (!(g[4] >= 'A' && g[4] <= 'X' && g[5] >= 'A' && g[5] <= 'X')) return std::nullopt;
        lon_size = 2.0 / 24; lat_size = 1.0 / 24;
        lon += (g[4] - 65) * lon_size;
        lat += (g[5] - 65) * lat_size;
    }
    if (g.size() >= 8) {
        if (!isdigit((unsigned char)g[6]) || !isdigit((unsigned char)g[7])) return std::nullopt;
        lon_size /= 10; lat_size /= 10;
        lon += (g[6] - '0') * lon_size;
        lat += (g[7] - '0') * lat_size;
    }
    return LatLon{lat + lat_size / 2, lon + lon_size / 2};
}
std::optional<LatLon> parse_latlon(const Str& text) {
    double v[2];
    int n = 0;
    const char* p = text.c_str();
    while (*p && n < 2) {
        while (*p && !(isdigit((unsigned char)*p) || *p == '-' || *p == '+' || *p == '.')) p++;
        if (!*p) break;
        char* end = nullptr;
        double x = std::strtod(p, &end);
        if (end == p) { p++; continue; }
        p = end;
        while (*p == ' ' || (unsigned char)*p >= 0x80) p++;   // spaces or a degree sign (UTF-8) before the letter
        char c = (char)toupper((unsigned char)*p);
        if (c == 'S' || c == 'W') { x = -std::fabs(x); p++; }
        else if (c == 'N' || c == 'E') p++;
        v[n++] = x;
    }
    if (n != 2 || std::fabs(v[0]) > 90 || std::fabs(v[1]) > 180 || (v[0] == 0 && v[1] == 0)) return std::nullopt;
    return LatLon{v[0], v[1]};
}
Str latlon_to_grid(double lat, double lon, int precision) {
    lat += 90.0; lon += 180.0;
    if (!(lat >= 0 && lat <= 180 && lon >= 0 && lon <= 360)) return "";
    lat = std::min(lat, 179.9999); lon = std::min(lon, 359.9999);
    Str g;
    g += (char)(65 + (int)(lon / 20)); g += (char)(65 + (int)(lat / 10));
    lon = std::fmod(lon, 20); lat = std::fmod(lat, 10);
    g += (char)('0' + (int)(lon / 2)); g += (char)('0' + (int)lat);
    if (precision >= 6) {
        lon = std::fmod(lon, 2); lat = std::fmod(lat, 1);
        g += (char)(97 + (int)(lon * 12)); g += (char)(97 + (int)(lat * 24));
    }
    return g;
}
void distance_bearing(double lat1, double lon1, double lat2, double lon2, double& dist, double& brg) {
    double p1 = rad(lat1), p2 = rad(lat2), dl = rad(lon2 - lon1);
    double a = std::pow(std::sin((p2 - p1) / 2), 2) + std::cos(p1) * std::cos(p2) * std::pow(std::sin(dl / 2), 2);
    dist = 2 * EARTH_RADIUS_KM * std::asin(std::min(1.0, std::sqrt(a)));
    double y = std::sin(dl) * std::cos(p2);
    double x = std::cos(p1) * std::sin(p2) - std::sin(p1) * std::cos(p2) * std::cos(dl);
    brg = std::fmod(deg(std::atan2(y, x)) + 360, 360);
}
LatLon destination_point(double lat, double lon, double bearing, double dist_km) {
    double d = dist_km / EARTH_RADIUS_KM, b = rad(bearing), p1 = rad(lat), l1 = rad(lon);
    double p2 = std::asin(std::sin(p1) * std::cos(d) + std::cos(p1) * std::sin(d) * std::cos(b));
    double l2 = l1 + std::atan2(std::sin(b) * std::sin(d) * std::cos(p1), std::cos(d) - std::sin(p1) * std::sin(p2));
    return {deg(p2), deg(l2)};
}
std::vector<LatLon> path_points(double lat, double lon, double bearing, double dist_km, int steps) {
    std::vector<LatLon> pts;
    bool have = false; double prev = 0;
    for (int i = 0; i <= steps; i++) {
        LatLon p = destination_point(lat, lon, bearing, dist_km * i / steps);
        double lo = std::fmod(std::fmod(p.lon + 180, 360) + 360, 360) - 180;
        if (have) { while (lo - prev > 180) lo -= 360; while (lo - prev < -180) lo += 360; }
        pts.push_back({p.lat, lo});
        prev = lo; have = true;
    }
    return pts;
}
PathInfo path_info(double my_lat, double my_lon, double lat, double lon) {
    double d, b;
    distance_bearing(my_lat, my_lon, lat, lon, d, b);
    return {d, b, std::fmod(b + 180, 360), EARTH_CIRCUMFERENCE_KM - d};
}
Str compass(double bearing) {
    static const char* pts[] = {"N", "NNE", "NE", "ENE", "E", "ESE", "SE", "SSE",
                                "S", "SSW", "SW", "WSW", "W", "WNW", "NW", "NNW"};
    double b = std::fmod(std::fmod(bearing, 360) + 360, 360);
    return pts[(int)(b / 22.5 + 0.5) % 16];
}
Str fmt_dist(double km, const Str& units) {
    if (units == "km") return u::commas(std::llround(km)) + " km";
    return u::commas(std::llround(km / KM_PER_MI)) + " mi";
}
Str adif_latlon(const Str& value, bool is_lat) {
    auto v0 = u::to_double(value);
    if (!v0) return "";
    double v = *v0;
    char hemi = is_lat ? (v >= 0 ? 'N' : 'S') : (v >= 0 ? 'E' : 'W');
    v = std::fabs(v);
    int d = (int)v;
    double minutes = (v - d) * 60;
    return u::fmt("%c%03d %06.3f", hemi, d, minutes);
}
Str parse_adif_latlon(const Str& text) {
    Str t = u::upper(u::trim(text));
    if (t.empty()) return "";
    double v;
    if (t[0] == 'N' || t[0] == 'S' || t[0] == 'E' || t[0] == 'W') {
        auto parts = u::split_ws(t.substr(1));
        if (parts.size() != 2) return "";
        auto d = u::to_int(parts[0]); auto m = u::to_double(parts[1]);
        if (!d || !m) return "";
        v = *d + *m / 60;
        if (t[0] == 'S' || t[0] == 'W') v = -v;
    } else {
        auto d = u::to_double(t);
        if (!d) return "";
        v = *d;
    }
    v = std::round(v * 100000) / 100000;
    Str s = u::fmt("%.5f", v);
    while (s.size() > 1 && s.back() == '0') s.pop_back();
    if (s.back() == '.') s += '0';
    return s;
}

// ---------- callsigns, dates and times ----------
const std::set<Str> PORTABLE_SUFFIXES = {"P", "M", "MM", "AM", "QRP", "QRPP", "R", "A", "B", "LH", "J", "T", "N", "LGT", "SAT", "BCN"};
static bool has_digit(const Str& s) { for (char c : s) if (isdigit((unsigned char)c)) return true; return false; }
static bool has_alpha(const Str& s) { for (char c : s) if (isalpha((unsigned char)c)) return true; return false; }
Str base_call(const Str& call) {
    StrVec parts = u::split(u::upper(call), '/', true);
    if (parts.empty()) return "";
    Str best;
    for (auto& p : parts)
        if (!PORTABLE_SUFFIXES.count(p) && has_digit(p) && has_alpha(p) && p.size() > best.size()) best = p;
    return best.empty() ? parts[0] : best;
}
Str without_portable(const Str& call) {   // /P portable and /M mobile say nothing about who it is. M/W1ABC is in England
    StrVec p = u::split(u::upper(u::trim(call)), '/', true), out;
    for (size_t i = 0; i < p.size(); i++) if (i == 0 || (p[i] != "P" && p[i] != "M")) out.push_back(p[i]);
    return u::join(out, "/");
}
bool split_prefix(const Str& call, Str& prefix, Str& home) {
    static const std::regex full(R"(^[A-Z0-9]+\d[A-Z]+$)"), island("^VP2[EMV]$");
    StrVec p = u::split(u::upper(u::trim(call)), '/', true);
    if (p.size() < 2 || p[0].size() > 4 || p[0].size() >= p[1].size() || p[0] == "QRP" || !has_alpha(p[0])) return false;
    if (!std::regex_match(p[1], full) || std::regex_match(p[1], island)) return false;   // W1A/VP2V: the prefix is behind
    prefix = p[0];
    home = p[1];
    return true;
}
bool call_valid(const Str& call) {
    static const std::regex re(R"(^[A-Z0-9]{1,4}/?[A-Z0-9]*\d[A-Z0-9]*[A-Z](/[A-Z0-9]+)*$|^[A-Z0-9]+(/[A-Z0-9]+)+$)");
    return std::regex_match(call, re);
}
Str fmt_date(const Str& d) {
    if (d.size() != 8 || !u::is_digits(d)) return d;
    const Str y = d.substr(0, 4), m = d.substr(4, 2), dd = d.substr(6, 2);
    return u::shown.date == 'M' ? m + "/" + dd + "/" + y : u::shown.date == 'D' ? dd + "/" + m + "/" + y : y + "-" + m + "-" + dd;
}
Str fmt_stamp(const Str& s) {
    if (s.size() < 10 || s[4] != '-' || s[7] != '-') return s;
    const Str d = s.substr(0, 4) + s.substr(5, 2) + s.substr(8, 2);
    return u::is_digits(d) ? fmt_date(d) + s.substr(10) : s;
}
Str date_hint() { return u::shown.date == 'M' ? "MM/DD/YYYY" : u::shown.date == 'D' ? "DD/MM/YYYY" : "YYYY-MM-DD"; }
Str date_example() { return fmt_date("20260131"); }
Str fmt_time(const Str& t) { return t.size() >= 4 ? t.substr(0, 2) + ":" + t.substr(2, 2) : t; }
static Str digits_only(const Str& s) {
    Str o;
    for (char c : s) if (c >= '0' && c <= '9') o += c;
    return o;
}
Str parse_date(const Str& s) {
    Str d = digits_only(s);
    StrVec part{""};   // 1/5/2026: the zeros may be left out between separators
    for (char c : u::trim(s)) {
        if (c >= '0' && c <= '9') part.back() += c;
        else if (!part.back().empty()) part.push_back("");
    }
    if (part.back().empty()) part.pop_back();
    if (part.size() == 3 && part[0].size() <= 4 && part[1].size() <= 2) {
        auto two = [](const Str& x) { return x.size() == 1 ? "0" + x : x; };
        if (part[0].size() == 4 && part[2].size() <= 2) d = part[0] + two(part[1]) + two(part[2]);
        else if (part[0].size() <= 2 && part[2].size() == 4) d = two(part[0]) + two(part[1]) + part[2];
    }
    if (d.size() != 8) return "";
    // the year is last when the middle is a century (19, 20): no month is that high, so the two never mix
    if (d.substr(4, 2) == "19" || d.substr(4, 2) == "20") {
        if (u::shown.date == 'Y') return "";   // month or day first? Not known
        d = d.substr(4) + (u::shown.date == 'M' ? d.substr(0, 4) : d.substr(2, 2) + d.substr(0, 2));
    }
    int y = std::stoi(d.substr(0, 4)), m = std::stoi(d.substr(4, 2)), dd = std::stoi(d.substr(6, 2));
    static const int ml[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (y < 1 || m < 1 || m > 12 || dd < 1) return "";
    int lim = ml[m - 1] + (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0) ? 1 : 0);
    if (dd > lim) return "";
    return d;
}
Str parse_time(const Str& s) {
    Str d = digits_only(s);
    if (d.size() == 4) d += "00";
    if (d.size() != 6) return "";
    if (std::stoi(d.substr(0, 2)) > 23 || std::stoi(d.substr(2, 2)) > 59 || std::stoi(d.substr(4, 2)) > 59) return "";
    return d;
}

// ---------- frequencies as shown ----------
Str freq_unit() { return u::shown.khz ? "kHz" : "MHz"; }
// 1 to 6 decimal places in MHz; in kHz the third is already one hertz
static int freq_places() { return u::shown.khz ? std::min(u::shown.dec, 3) : u::shown.dec; }
static Str freq_number(double mhz, int places) { return u::fmt("%.*f", places, u::shown.khz ? mhz * 1000 : mhz); }
static Str freq_dots(Str s) {   // MHz.kHz.Hz: 14.074000 -> 14.074.000
    const size_t a = s.find('.');
    if (!u::shown.khz && a != Str::npos && s.size() > a + 4) s.insert(a + 4, ".");
    return s;
}
Str freq_text(double mhz) { return freq_dots(freq_number(mhz, freq_places())); }
Str freq_plain(const Str& f) {
    auto v = u::to_double(u::trim(f));
    return v ? freq_number(*v, freq_places()) : f;
}
Str mhz_text(double mhz) {
    Str s = u::fmt("%.6f", mhz);
    while (s.size() > 4 && s.back() == '0' && s[s.size() - 4] != '.') s.pop_back();
    return s;
}
Str fmt_freq(const Str& f) {
    if (u::trim(f).empty()) return "";
    auto v = u::to_double(u::trim(f));
    return v ? freq_text(*v) : f;
}
Str freq_typed(const Str& text, const Str& was) {
    const Str t = u::trim(text);
    if (t.empty()) return "";
    if (!was.empty() && t == fmt_freq(was)) return was;
    auto v = u::to_double(u::one_dot(t));
    if (!v) return t;
    if (u::one_dot(t) != t) return mhz_text(*v);   // 14.074.000 is always MHz.kHz.Hz
    // the other unit is understood too, when only that gives an amateur band: 14074 with MHz chosen, 14.074 with kHz
    const double own = u::shown.khz ? *v / 1000 : *v, other = u::shown.khz ? *v : *v / 1000;
    return mhz_text(freq_to_band(own).empty() && !freq_to_band(other).empty() ? other : own);
}
Str freq_kept(const Str& mhz) {
    auto v = u::to_double(u::trim(mhz));
    return v ? mhz_text(u::to_double(u::fmt("%.*f", u::shown.khz ? 3 + freq_places() : std::max(3, freq_places()), *v)).value_or(*v)) : mhz;
}
Str freq_whole(const Str& mhz) {
    auto v = u::to_double(u::trim(mhz));
    if (!v) return mhz;
    Str s = freq_number(*v, u::shown.khz ? 3 : 6);
    const size_t least = s.find('.') + 1 + (size_t)freq_places();   // at least the places that are shown
    while (s.size() > least && s.back() == '0') s.pop_back();
    return freq_dots(s);
}
bool is_date_field(const Str& c) {
    static const std::set<Str> v = {"qso_date", "qso_date_off", "qslsdate", "qslrdate", "qrzcom_qso_upload_date"};
    return v.count(c) > 0;
}
bool is_freq_field(const Str& c) { return c == "freq" || c == "freq_rx"; }
Str field_label(const Str& col, const Str& label) { return is_freq_field(col) ? u::replace_all(label, "(MHz)", "(" + freq_unit() + ")") : label; }
Str field_shown(const Str& col, const Str& v) { return is_date_field(col) ? fmt_date(v) : is_freq_field(col) ? fmt_freq(v) : v; }
