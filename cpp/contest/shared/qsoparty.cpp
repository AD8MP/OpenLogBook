// See qsoparty.h. Each year has its own log, a contact box with only the exchange fields, dupe refusal, the score, a county
// map with a checklist of the multipliers, Cabrillo and ADIF export. The window is laid out like the one in fieldday.cpp.
#include "qsoparty.h"
#include "sectmap.h"
#include <gdiplus.h>
#include <algorithm>
#include <cmath>
using namespace ui;

namespace {
QsoPartyRules K;   // this module's contest
// filled from the callsign lookup (callbook / QRZ) and the station's last contact in the main log, as in the main window
const StrVec FILL = {"name", "qth", "state", "cnty", "country", "gridsquare", "dxcc", "cqz", "ituz", "cont", "iota", "qsl_via", "email"};

// ---------------------------------------------------------------- places: counties, states, provinces, DX
struct Place { Str code, name; char kind; };   // kind: C county, S state, P province, D DX
const std::vector<Place>& places() {
    static std::vector<Place> v;
    if (!v.empty()) return v;
    for (auto& c : K.counties) v.push_back({c.code, c.name, 'C'});
    static const char* st[][2] = {
        {"AK", "Alaska"}, {"AL", "Alabama"}, {"AR", "Arkansas"}, {"AZ", "Arizona"}, {"CA", "California"}, {"CO", "Colorado"},
        {"CT", "Connecticut"}, {"DC", "District of Columbia"}, {"DE", "Delaware"}, {"FL", "Florida"}, {"GA", "Georgia"}, {"HI", "Hawaii"},
        {"IA", "Iowa"}, {"ID", "Idaho"}, {"IL", "Illinois"}, {"IN", "Indiana"}, {"KS", "Kansas"}, {"KY", "Kentucky"}, {"LA", "Louisiana"},
        {"MA", "Massachusetts"}, {"MD", "Maryland"}, {"ME", "Maine"}, {"MI", "Michigan"}, {"MN", "Minnesota"}, {"MO", "Missouri"},
        {"MS", "Mississippi"}, {"MT", "Montana"}, {"NC", "North Carolina"}, {"ND", "North Dakota"}, {"NE", "Nebraska"},
        {"NH", "New Hampshire"}, {"NJ", "New Jersey"}, {"NM", "New Mexico"}, {"NV", "Nevada"}, {"NY", "New York"}, {"OH", "Ohio"},
        {"OK", "Oklahoma"}, {"OR", "Oregon"}, {"PA", "Pennsylvania"}, {"RI", "Rhode Island"}, {"SC", "South Carolina"},
        {"SD", "South Dakota"}, {"TN", "Tennessee"}, {"TX", "Texas"}, {"UT", "Utah"}, {"VA", "Virginia"}, {"VT", "Vermont"},
        {"WA", "Washington"}, {"WI", "Wisconsin"}, {"WV", "West Virginia"}, {"WY", "Wyoming"}};
    for (auto& s : st) if (s[0] != K.state) v.push_back({s[0], s[1], 'S'});
    static const char* pr[][2] = {
        {"AB", "Alberta"}, {"BC", "British Columbia"}, {"MB", "Manitoba"}, {"NB", "New Brunswick"}, {"NL", "Newfoundland and Labrador"},
        {"NS", "Nova Scotia"}, {"NT", "Northwest Territories"}, {"NU", "Nunavut"}, {"ON", "Ontario"}, {"PE", "Prince Edward Island"},
        {"QC", "Quebec"}, {"SK", "Saskatchewan"}, {"YT", "Yukon"}};
    for (auto& p : pr) v.push_back({p[0], p[1], 'P'});
    v.push_back({"DX", "outside the US and Canada", 'D'});
    return v;
}
const Place* place(const Str& code) {
    for (auto& p : places()) if (p.code == code) return &p;
    return nullptr;
}
bool is_county(const Str& code) { auto* p = place(code); return p && p->kind == 'C'; }
Str my_loc() { return u::get(host::settings, K.key("loc")); }          // the county, state... the station is in now
bool inside_state() { return my_loc().empty() ? u::upper(u::get(host::settings, "my_state")) == K.state : is_county(my_loc()); }
const Category& category() {
    Str k = u::get(host::settings, K.key("cat"));
    for (auto& c : K.categories) if (k == c.key) return c;
    return K.categories[0];
}
bool moving() { return category().moves; }
// where the station was for this contact: a mobile's or rover's contact keeps it, otherwise it is the one in Event settings
Str loc_of(const Row& q) { Str s = u::upper(u::get(q, "stx_string")); return moving() && !s.empty() ? s : my_loc(); }
Str qth_of(const Row& q) { return u::upper(u::trim(u::get(q, "srx_string"))); }
// stations in the state work everyone, the others only stations in the state
bool workable(const Str& code) { auto* p = place(code); return p && (p->kind == 'C' || inside_state()); }
StrVec workable_codes() { StrVec v; for (auto& p : places()) if (workable(p.code)) v.push_back(p.code); return v; }
StrVec own_places(bool in) { StrVec v; for (auto& p : places()) if ((p.kind == 'C') == in) v.push_back(p.code); return v; }

Str county_key(Str n) {   // "MI,Saint Clair", "St. Clair" -> "stclair"
    n = u::lower(n);
    size_t c = n.find(',');
    if (c != Str::npos) n = n.substr(c + 1);
    n = u::trim(n);
    if (u::starts(n, "saint ")) n = "st" + n.substr(6);
    Str o;
    for (char ch : n) if (isalpha((unsigned char)ch)) o += ch;
    return o;
}
Str county_code(const Str& state, const Str& cnty) {
    if (u::upper(state) != K.state || cnty.empty()) return "";
    for (auto& c : K.counties) if (county_key(c.name) == county_key(cnty)) return c.code;
    return "";
}
Str adif_county(const Str& code) {   // "STCL" -> "MI,Saint Clair", as in the main log
    Str n = place(code)->name;
    return K.state + "," + (u::starts(n, "St. ") ? "Saint " + n.substr(4) : n);
}
// state and county as sent; what the callbook says about another place (a station away from home) is left out
void set_place(Row& q, const Str& code) {
    auto* p = place(code);
    if (!p || p->kind == 'D') return;
    Str st = p->kind == 'C' ? K.state : code, was = u::upper(u::get(q, "state")), cn = u::get(q, "cnty");
    bool same = was == st && (p->kind != 'C' || cn.empty() || county_code(was, cn) == code);
    if (!same) for (auto k : {"qth", "gridsquare", "cnty", "lat", "lon"}) q[k] = "";
    q["state"] = st;
    if (p->kind == 'C') q["cnty"] = adif_county(code);
}

bool band_ok(const Str& b) { return std::find(K.bands.begin(), K.bands.end(), b) != K.bands.end(); }
// "CW", "PH", or "" for what the contest does not use
Str mode_group(const Str& display) {
    Str m = u::upper(u::trim(display));
    return m == "CW" ? "CW" : m == "SSB" || m == "USB" || m == "LSB" ? "PH" : "";
}
Str group_of(const Row& q) { return mode_group(adif_to_display_mode(u::get(q, "mode"), u::get(q, "submode"))); }
Str group_name(const Str& g) { return g == "CW" ? "CW" : g == "PH" ? "SSB" : "?"; }
int points(const Str& g) { return g == "PH" ? 1 : g == "CW" ? 2 : 0; }

int64_t epoch(int y, int mo, int d, int h, int mi, int s) {
    u::DT x;
    x.year = y; x.mon = mo; x.day = d; x.hour = h; x.min = mi; x.sec = s;
    return u::to_epoch(x);
}
struct Event {
    int year = 0;
    int64_t start = 0, end = 0;
    Str name() const { return K.log + "-" + std::to_string(year); }
    Str when() const {
        u::DT a = u::from_epoch(start), b = u::from_epoch(end + 1);
        static const char* mon[] = {"", "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
        return u::fmt("%s %d %02d00Z to %s %d %02d%02dZ", mon[a.mon], a.day, a.hour, mon[b.mon], b.day, b.hour, b.min);
    }
};
Event event_for(int year) {
    Event e;
    e.year = year;
    for (int d = 1, full = 0; d <= 28; d++) {
        int64_t t = epoch(year, K.month, d, K.start_hour, 0, 0);
        if ((t / 86400 + 4) % 7 == 6 && ++full == K.week) {   // Saturday (1970-01-01 was a Thursday)
            e.start = t;
            e.end = t + K.hours * 3600 - 1;
            break;
        }
    }
    return e;
}
Str due(const Event& e) {
    u::DT d = u::from_epoch(e.end + 1 + K.days * 86400);
    static const char* mon[] = {"", "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    return u::fmt("%s %d %02d00Z", mon[d.mon], d.day, d.hour);
}
int default_year() {   // this year's event until its logs are in, then next year's
    u::DT n = u::utc_now();
    return n.mon <= K.last_month ? n.year : n.year + 1;
}
int64_t qso_time(const Row& q) {
    Str d = u::get(q, "qso_date"), t = u::get(q, "time_on") + "000000";
    if (d.size() != 8) return 0;
    return epoch(std::stoi(d.substr(0, 4)), std::stoi(d.substr(4, 2)), std::stoi(d.substr(6, 2)), std::stoi(t.substr(0, 2)),
                 std::stoi(t.substr(2, 2)), std::stoi(t.substr(4, 2)));
}

Str cab_freq(const Row& q) {   // kHz
    auto f = u::to_double(u::get(q, "freq"));
    if (f) return std::to_string((long long)(*f * 1000 + 0.5));
    for (auto& b : BANDS) if (b.name == u::get(q, "band")) return std::to_string((long long)(b.lo * 1000));
    return "0";
}

// ---------------------------------------------------------------- the county map and the checklist
typedef std::vector<Gdiplus::PointF> Ring;
struct Area { Str code; std::vector<Ring> rings; Gdiplus::PointF label{0, 0}; double lat = 0, lon = 0; };
struct Geo { std::vector<Area> areas; Gdiplus::RectF frame{0, 0, 0, 0}; double x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9; };
double ring_centre(const Ring& r, Gdiplus::PointF& c) {   // its area
    double a = 0, cx = 0, cy = 0, ox = r[0].X, oy = r[0].Y;
    for (size_t i = 0; i < r.size(); i++) {
        auto &p = r[i], &q = r[(i + 1) % r.size()];
        double k = (p.X - ox) * (q.Y - oy) - (q.X - ox) * (p.Y - oy);
        a += k; cx += (p.X + q.X - 2 * ox) * k; cy += (p.Y + q.Y - 2 * oy) * k;
    }
    if (std::fabs(a) > 1e-12) c = Gdiplus::PointF((Gdiplus::REAL)(ox + cx / (3 * a)), (Gdiplus::REAL)(oy + cy / (3 * a)));
    return std::fabs(a / 2);
}
const Geo& geo() {   // map units: degrees of latitude, y up
    static Geo g;
    if (!g.areas.empty()) return g;
    double mid = 0; int n = 0;
    for (auto& c : K.counties) { const char* s = strchr(c.outline, ' '); mid += atof(s) / 1000; n++; }
    const double kx = std::cos(mid / n * 3.14159265358979 / 180);
    double fx0 = 1e9, fy0 = 1e9, fx1 = -1e9, fy1 = -1e9;
    for (auto& c : K.counties) {
        Area a;
        a.code = c.code;
        double best = 0;
        for (auto& part : u::split(c.outline, ';', true)) {
            StrVec v = u::split(part, ' ', true);
            Ring r;
            double low = 90;
            for (size_t i = 0; i + 1 < v.size(); i += 2) low = std::min(low, atof(v[i + 1].c_str()) / 1000);
            bool moved = K.inset_above > 0 && low > K.inset_above;
            for (size_t i = 0; i + 1 < v.size(); i += 2) {
                double lon = -atof(v[i].c_str()) / 1000, lat = atof(v[i + 1].c_str()) / 1000;
                if (moved) { lon += K.inset_dlon; lat += K.inset_dlat; }
                double x = lon * kx;
                r.push_back(Gdiplus::PointF((Gdiplus::REAL)x, (Gdiplus::REAL)lat));
                g.x0 = std::min(g.x0, x); g.x1 = std::max(g.x1, x); g.y0 = std::min(g.y0, lat); g.y1 = std::max(g.y1, lat);
                if (moved) { fx0 = std::min(fx0, x); fx1 = std::max(fx1, x); fy0 = std::min(fy0, lat); fy1 = std::max(fy1, lat); }
            }
            Gdiplus::PointF ctr;
            double ar = r.size() < 3 ? 0 : ring_centre(r, ctr);
            if (ar > best) { best = ar; a.label = ctr; a.lat = ctr.Y; a.lon = ctr.X / kx; }
            if (ar > 0) a.rings.push_back(std::move(r));
        }
        g.areas.push_back(std::move(a));
    }
    if (fx1 > fx0) {
        const double pad = 0.05;
        g.frame = Gdiplus::RectF((Gdiplus::REAL)(fx0 - pad), (Gdiplus::REAL)(fy0 - pad), (Gdiplus::REAL)(fx1 - fx0 + 2 * pad), (Gdiplus::REAL)(fy1 - fy0 + 2 * pad));
        g.x0 = std::min(g.x0, fx0 - pad); g.y1 = std::max(g.y1, fy1 + pad);
    }
    return g;
}
Gdiplus::Color rgb(COLORREF c) { return Gdiplus::Color(255, GetRValue(c), GetGValue(c), GetBValue(c)); }

class CountyMap : public sectmap::Canvas {
public:
    void paint(void* gp, int w, int h) override {
        using namespace Gdiplus;
        Graphics& g = *(Graphics*)gp;
        const Geo& G = geo();
        g.Clear(rgb(ui::theme.bg));
        const double m = 4, gw = G.x1 - G.x0, gh = G.y1 - G.y0;
        s_ = std::min((w - 2 * m) / gw, (h - 2 * m) / gh);
        ox_ = (w - gw * s_) / 2 - G.x0 * s_;
        oy_ = (h - gh * s_) / 2 + G.y1 * s_;
        auto px = [&](const Ring& r) {
            Ring o;
            o.reserve(r.size());
            for (auto& p : r) o.push_back(PointF((REAL)(ox_ + p.X * s_), (REAL)(oy_ - p.Y * s_)));
            return o;
        };
        Pen edge(rgb(RGB(0x55, 0x55, 0x55)), 0.8f), hl(rgb(RGB(0x0d, 0x47, 0xa1)), 2.5f), frame(rgb(RGB(0x8a, 0x9b, 0xad)), 1);
        SolidBrush worked(rgb(RGB(0x66, 0xbb, 0x6a))), needed(rgb(RGB(0xef, 0x9a, 0x9a))), ink(rgb(RGB(0x1a, 0x1a, 0x1a)));
        if (G.frame.Width > 0)
            g.DrawRectangle(&frame, (REAL)(ox_ + G.frame.X * s_), (REAL)(oy_ - (G.frame.Y + G.frame.Height) * s_), (REAL)(G.frame.Width * s_), (REAL)(G.frame.Height * s_));
        const Area* selected = nullptr;
        for (auto& a : G.areas) {
            if (a.code == sel_) selected = &a;
            for (auto& r : a.rings) {
                Ring p = px(r);
                g.FillPolygon(counts_.count(a.code) ? &worked : &needed, p.data(), (INT)p.size());
                g.DrawPolygon(&edge, p.data(), (INT)p.size());
            }
        }
        if (selected) for (auto& r : selected->rings) { Ring p = px(r); g.DrawPolygon(&hl, p.data(), (INT)p.size()); }
        // names, unless the counties are too small for them
        REAL fs = (REAL)std::min(14.0, 0.35 * s_ / 3.1);
        if (fs < 6.5) return;
        g.SetTextRenderingHint(TextRenderingHintAntiAlias);   // the narrow counties need exact widths
        Font font(L"Segoe UI", fs, FontStyleBold, UnitPixel);
        StringFormat sf(StringFormatFlagsNoWrap | StringFormatFlagsNoClip);
        sf.SetAlignment(StringAlignmentCenter);
        sf.SetLineAlignment(StringAlignmentCenter);
        for (auto& a : G.areas) {
            std::wstring t = u::W(a.code);
            g.DrawString(t.c_str(), -1, &font, PointF((REAL)(ox_ + a.label.X * s_), (REAL)(oy_ - a.label.Y * s_)), &sf, &ink);
        }
    }
    Str hit(int x, int y) override {
        if (s_ <= 0) return "";
        double mx = (x - ox_) / s_, my = (oy_ - y) / s_;
        for (auto& a : geo().areas)
            for (auto& r : a.rings) {
                bool in = false;
                for (size_t i = 0, j = r.size() - 1; i < r.size(); j = i++)
                    if ((r[i].Y > my) != (r[j].Y > my) && mx < (r[j].X - r[i].X) * (my - r[i].Y) / (r[j].Y - r[i].Y) + r[i].X) in = !in;
                if (in) return a.code;
            }
        return "";
    }
private:
    double s_ = 0, ox_ = 0, oy_ = 0;
};

class CheckList : public sectmap::Canvas {
public:
    bool compact = false;
    int height_for(int w) { int lines = 0; for (auto& [t, c] : groups()) lines += ((int)c.size() + per(w) - 1) / per(w); return lines * S(bh() + gap()) + S(4); }
    void paint(void* gp, int w, int) override {
        using namespace Gdiplus;
        Graphics& g = *(Graphics*)gp;
        g.Clear(rgb(ui::theme.bg));
        boxes_.clear();
        int y = S(2);
        Font lf(L"Segoe UI", (REAL)S(compact ? 11 : 12), FontStyleBold, UnitPixel), bf(L"Segoe UI", (REAL)S(compact ? 10 : 11), FontStyleBold, UnitPixel);
        SolidBrush ink(rgb(RGB(0x20, 0x20, 0x20))), white(Color(255, 255, 255, 255)), on(rgb(RGB(0x2e, 0x7d, 0x32))), off(rgb(RGB(0xc6, 0x28, 0x28)));
        Pen sel(rgb(RGB(0x0d, 0x47, 0xa1)), 3);
        StringFormat c(StringFormatFlagsNoWrap), l(StringFormatFlagsNoWrap);
        c.SetAlignment(StringAlignmentCenter);
        c.SetLineAlignment(StringAlignmentCenter);
        l.SetLineAlignment(StringAlignmentCenter);
        for (auto& [title, codes] : groups()) {
            g.DrawString(u::W(title).c_str(), -1, &lf, RectF(0, (REAL)y, (REAL)S(LBL), (REAL)S(bh())), &l, &ink);
            for (size_t i = 0; i < codes.size(); i++) {
                int col = (int)i % per(w);
                if (i && !col) y += S(bh() + gap());
                int x = S(LBL) + col * S(bw() + gap());
                RectF r((REAL)x, (REAL)y, (REAL)S(bw()), (REAL)S(bh()));
                g.FillRectangle(counts_.count(codes[i]) ? &on : &off, r);
                if (codes[i] == sel_) g.DrawRectangle(&sel, r);
                g.DrawString(u::W(codes[i]).c_str(), -1, &bf, PointF(r.X + r.Width / 2, r.Y + r.Height / 2), &c, &white);
                boxes_.push_back({RECT{x, y, x + S(bw()), y + S(bh())}, codes[i]});
            }
            y += S(bh() + gap());
        }
    }
    Str hit(int x, int y) override {
        for (auto& [r, code] : boxes_) if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) return code;
        return "";
    }
private:
    static constexpr int LBL = 62;
    int bw() const { return compact ? 34 : 41; }
    int bh() const { return compact ? 15 : 17; }
    int gap() const { return compact ? 2 : 3; }
    int per(int w) const { return std::max(1, (w - S(LBL)) / S(bw() + gap())); }
    static std::vector<std::pair<Str, StrVec>> groups() {
        std::vector<std::pair<Str, StrVec>> v = {{"Counties", {}}, {"States", {}}, {"Canada", {}}, {"DX", {}}};
        for (auto& p : places()) if (workable(p.code)) v[p.kind == 'C' ? 0 : p.kind == 'S' ? 1 : p.kind == 'P' ? 2 : 3].second.push_back(p.code);
        if (!v[3].second.empty()) { v[2].second.push_back("DX"); v[2].first = "VE / DX"; }
        v.pop_back();
        while (!v.empty() && v.back().second.empty()) v.pop_back();
        return v;
    }
    std::vector<std::pair<RECT, Str>> boxes_;
};

// contacts without a grid square are placed in the middle of their county, state or province; DX by the callsign's country
std::vector<Row> for_map(const std::vector<Row>& rows) {
    static std::map<Str, std::pair<double, double>> mid;
    std::vector<Row> v;
    for (Row q : rows) {
        auto* p = place(qth_of(q));
        if (p && p->kind != 'D' && u::get(q, "gridsquare").empty() && u::get(q, "lat").empty()) {
            if (!mid.count(p->code)) {
                std::pair<double, double> c{0, 0};
                if (p->kind == 'C') { for (auto& a : geo().areas) if (a.code == p->code) c = {a.lat, a.lon}; }
                else {
                    double best = 0;
                    for (auto& ring : map_feature_rings(p->code == "QC" ? "Qu\u00e9bec" : p->name)) {   // as the map spells it
                        Ring r;
                        for (auto& [x, y] : ring) r.push_back(Gdiplus::PointF(x, y));
                        Gdiplus::PointF ctr;
                        double ar = r.size() < 3 ? 0 : ring_centre(r, ctr);
                        if (ar > best) { best = ar; c = {ctr.Y, ctr.X}; }
                    }
                }
                mid[p->code] = c;
            }
            auto& c = mid[p->code];
            if (c.first != 0) { q["lat"] = u::fmt("%.4f", c.first); q["lon"] = u::fmt("%.4f", c.second); }
        }
        v.push_back(std::move(q));
    }
    return v;
}

Str qth_help() {
    return inside_state() ? "QTH is their " + K.state_name + " county (for example " + K.counties[0].code + "), state, province, or DX."
                          : "QTH is their " + K.state_name + " county, for example " + K.counties[0].code + ". Stations outside " + K.state_name +
                                " work only " + K.state_name + " stations.";
}
Str bad_qth(const Str& q) {   // why it is refused, for the bar
    if (q == K.state) return K.state + " alone is not enough: which county?";
    if (place(q)) return q + ": outside " + K.state_name + " you can work only " + K.state_name + " stations";
    return q + " is not on the " + K.brief + " list";
}
// "" when the contact can be logged, otherwise what to fix
Str contact_problem(const Str& call, const Str& qth, const Str& band, const Str& f, const Str& mode, const Str& mine) {
    if (!call_valid(call)) return "Enter the station's callsign.";
    if (call == mine) return "That is your own callsign.";
    if (!workable(qth)) return qth_help();
    if (!band_ok(band)) return K.title + " uses " + u::join(K.bands, ", ") + ".";
    if (!f.empty() && freq_to_band(f) != band) return "The frequency is not in the " + band + " band.";
    if (mode_group(mode).empty()) return "The modes are SSB and CW.";
    return "";
}

// ---------------------------------------------------------------- score
struct Score { int ph = 0, cw = 0, practice = 0, pts = 0, mph = 0, mcw = 0; long long claimed = 0; };
struct Tally { Score s; std::map<long long, Str> pts, mult; };   // for the list, by contact id
Tally tally(const std::vector<Row>& rows, const Event& ev) {
    Tally t;
    std::vector<const Row*> v;
    for (auto& q : rows) v.push_back(&q);
    std::stable_sort(v.begin(), v.end(), [](const Row* a, const Row* b) { return qso_time(*a) < qso_time(*b); });
    std::set<Str> seen, mults;
    for (auto* p : v) {
        const Row& q = *p;
        long long id = u::to_int(u::get(q, "id")).value_or(0);
        int64_t when = qso_time(q);
        if (when < ev.start || when > ev.end) { t.s.practice++; t.pts[id] = "practice"; continue; }
        Str g = group_of(q), qth = qth_of(q);
        if (g.empty() || !workable(qth) || !band_ok(u::get(q, "band"))) { t.pts[id] = "0"; continue; }
        // a station counts once per band and mode, again from each county (theirs or yours)
        if (!seen.insert(u::upper(u::get(q, "call")) + "|" + u::get(q, "band") + "|" + g + "|" + qth + "|" + loc_of(q)).second) { t.pts[id] = "dupe 0"; continue; }
        (g == "PH" ? t.s.ph : t.s.cw)++;
        t.s.pts += points(g);
        t.pts[id] = std::to_string(points(g));
        if (mults.insert(g + qth).second) { (g == "PH" ? t.s.mph : t.s.mcw)++; t.mult[id] = "new"; }
    }
    t.s.claimed = (long long)t.s.pts * (t.s.mph + t.s.mcw);
    return t;
}

Str my_call() {
    const Settings& s = host::settings;
    Str c = u::upper(u::trim(u::get(s, K.key("call"))));
    return c.empty() ? u::upper(u::trim(u::get(s, "station_callsign"))) : c;
}

// ---------------------------------------------------------------- event settings
class EventSettings : public Window {
public:
    EventSettings(Window* owner, std::function<void()> done) : done_(std::move(done)) {
        create(K.title + " settings", 700, 640, owner, true, true);
        root.margin = S(12);
        root.col_weight(1, 1);
        const Settings& s = host::settings;
        int r = 0;
        auto lab = [&](const Str& t) { root.add(label(t, nullptr, SS_CENTERIMAGE), r, 0, text_w(t) + S(10), edit_h(), W_); };
        auto row = [&](const Str& t, HWND h, int w, const Str& hint = "") {
            lab(t);
            Grid* g = root.add_grid(r++, 1, EW, 1, 1, {0, S(3), 0, S(3)});
            g->hgap = S(8);
            g->add(h, 0, 0, w, edit_h(), W_);
            if (!hint.empty()) {
                HWND hl = label(hint, f_small, SS_CENTERIMAGE);
                color(hl, RGB(0x66, 0x66, 0x66));
                g->add(hl, 0, 1, S(320), edit_h(), EW);
                g->col_weight(1, 1);
            }
        };
        int y = default_year();
        year_ = combo({std::to_string(y - 1), std::to_string(y), std::to_string(y + 1)}, false, u::get(s, K.key("year"), std::to_string(y)));
        row("Event year", year_, edit_w(6) + S(18), "each year has its own " + K.title + " log");
        call_ = edit(my_call());
        row("Callsign used", call_, edit_w(12), "the call you use for the event (yours or the club's)");
        bool in = inside_state();
        side_ = combo({"in " + K.state_name, "outside " + K.state_name}, false, (in ? "in " : "outside ") + K.state_name, [this]() { fill_places(); });
        row("Your station is", side_, edit_w(18) + S(18));
        loc_ = combo({}, false);
        row("Your QTH", loc_, S(300), "sent in your exchange");
        fill_places();
        StrVec cats;
        for (auto& c : K.categories) cats.push_back(c.text);
        cat_ = combo(cats, false, category().text);
        row("Category", cat_, S(300));
        club_ = edit(u::get(s, K.key("club")));
        row("Club", club_, S(300));
        ops_ = edit(u::get(s, K.key("ops")));
        row("Operators", ops_, S(300), "callsigns, for the log file");
        soap_ = edit(u::get(s, K.key("soapbox")));
        row("Soapbox", soap_, S(300), "a comment for the results, if you like");
        ini_ = edit(u::get(s, "op_initials"));
        SendMessageW(ini_, EM_LIMITTEXT, 6, 0);
        row("Operator initials", ini_, edit_w(6), "who is using this computer (also Settings > Station)");
        Grid* b = root.add_grid(r++, 0, EW, 2, 1, {0, S(12), 0, 0});
        b->hgap = S(6);
        b->col_weight(0, 1);
        b->add(button("Cancel", [this]() { close(); }), 0, 1, button_w("Cancel"), button_h(), E_);
        b->add(button("Save", [this]() { save(); }, true), 0, 2, button_w("Save") + S(24), button_h() + S(4), E_);
        on_enter = [this]() { save(); };
        destroy_later();
        SIZE need = root.measure();
        RECT wr{0, 0, need.cx, need.cy};
        AdjustWindowRectEx(&wr, GetWindowLongW(hwnd, GWL_STYLE), FALSE, GetWindowLongW(hwnd, GWL_EXSTYLE));
        SetWindowPos(hwnd, nullptr, 0, 0, wr.right - wr.left, wr.bottom - wr.top, SWP_NOMOVE | SWP_NOZORDER);
        center_on(owner);
        show();
    }

private:
    std::function<void()> done_;
    HWND year_, call_, side_, loc_, cat_, club_, ops_, soap_, ini_;
    bool in_state() { return u::starts(combo_text(side_), "in "); }
    void fill_places() {
        Str st = u::upper(u::get(host::settings, "my_state")), now = my_loc();
        if (now.empty() && !in_state()) now = st;
        StrVec v;
        Str pick;
        for (auto& c : own_places(in_state())) { v.push_back(c + " - " + place(c)->name); if (c == now) pick = v.back(); }
        set_combo_values(loc_, v);
        if (!pick.empty()) set_combo(loc_, pick);
        else SendMessageW(loc_, CB_SETCURSEL, (WPARAM)-1, 0);
    }
    void save() {
        Str call = u::upper(u::trim(text(call_))), ini = u::upper(u::trim(text(ini_))), loc = combo_text(loc_), cat;
        if (!call_valid(call)) { warn(this, "Enter the callsign used for the event."); return; }
        loc = loc.substr(0, loc.find(' '));
        if (!place(loc)) { warn(this, in_state() ? "Choose your county." : "Choose your state or province, or DX."); return; }
        for (char ch : ini) if (!isalnum((unsigned char)ch)) { warn(this, "Operator initials: letters or digits, for example DMP."); return; }
        for (auto& c : K.categories) if (combo_text(cat_) == c.text) cat = c.key;
        host::save({{K.key("year"), combo_text(year_)},
                    {K.key("call"), call == u::upper(u::trim(u::get(host::settings, "station_callsign"))) ? Str() : call},
                    {K.key("loc"), loc},
                    {K.key("cat"), cat},
                    {K.key("club"), u::trim(text(club_))},
                    {K.key("ops"), u::upper(u::trim(text(ops_)))},
                    {K.key("soapbox"), u::trim(text(soap_))},
                    {"op_initials", ini}});
        auto d = done_;
        close();
        if (d) d();
    }
};

// ---------------------------------------------------------------- editing one contact
class EditContact : public Window {
public:
    // dupe(id, the changed contact) says why the changed contact would be a dupe, or ""
    EditContact(Window* owner, host::Log* log, Row q,
            std::function<Str(long long, const Row&)> dupe, std::function<void()> saved)
        : log_(log), q_(std::move(q)), dupe_(std::move(dupe)), saved_(std::move(saved)) {
        create("Edit " + K.title + " contact", 520, 560, owner, false, true);
        root.margin = S(12);
        root.col_weight(1, 1);
        int r = 0;
        auto row = [&](const Str& t, HWND h, int w) {
            root.add(label(t, nullptr, SS_CENTERIMAGE), r, 0, text_w(t) + S(12), edit_h(), W_);
            root.add(h, r++, 1, w, edit_h(), W_, 1, 1, {0, S(3), 0, S(3)});
        };
        id_ = u::to_int(u::get(q_, "id")).value_or(0);
        date_ = edit(fmt_date(u::get(q_, "qso_date")));
        row("Date (UTC)", date_, edit_w(11));
        time_ = edit(fmt_time(u::get(q_, "time_on")));
        row("Time (UTC)", time_, edit_w(7));
        call_ = edit(u::get(q_, "call"), ES_UPPERCASE);
        row("Callsign", call_, edit_w(12));
        qth_ = combo(workable_codes(), true, qth_of(q_));
        row("Their QTH", qth_, edit_w(6) + S(18));
        if (moving()) {
            mine_ = combo(own_places(inside_state()), false, loc_of(q_));
            row("My QTH", mine_, edit_w(6) + S(18));
        }
        band_ = combo(K.bands, false, u::get(q_, "band"));
        row("Band", band_, edit_w(6) + S(18));
        freq_ = edit(u::get(q_, "freq"));
        row("Freq (MHz)", freq_, edit_w(10));
        mode_ = combo({"SSB", "CW"}, false, group_name(group_of(q_)));
        row("Mode", mode_, edit_w(8) + S(18));
        rsts_ = edit(u::get(q_, "rst_sent"));
        row("RST sent", rsts_, edit_w(5));
        rstr_ = edit(u::get(q_, "rst_rcvd"));
        row("RST rcvd", rstr_, edit_w(5));
        pwr_ = edit(u::get(q_, "tx_pwr"));
        row("Power (W)", pwr_, edit_w(5));
        op_ = edit(u::get(q_, "n3fjp_initials"), ES_UPPERCASE);
        SendMessageW(op_, EM_LIMITTEXT, 6, 0);
        row("Operator initials", op_, edit_w(6));
        notes_ = edit(u::get(q_, "notes"));
        row("Notes", notes_, S(300));
        Grid* b = root.add_grid(r++, 0, EW, 2, 1, {0, S(12), 0, 0});
        b->hgap = S(6);
        b->col_weight(0, 1);
        b->add(button("Cancel", [this]() { close(); }), 0, 1, button_w("Cancel"), button_h(), E_);
        b->add(button("Save", [this]() { save(); }, true), 0, 2, button_w("Save") + S(24), button_h() + S(4), E_);
        on_enter = [this]() { save(); };
        destroy_later();
        SIZE need = root.measure();
        RECT wr{0, 0, need.cx, need.cy};
        AdjustWindowRectEx(&wr, GetWindowLongW(hwnd, GWL_STYLE), FALSE, GetWindowLongW(hwnd, GWL_EXSTYLE));
        SetWindowPos(hwnd, nullptr, 0, 0, wr.right - wr.left, wr.bottom - wr.top, SWP_NOMOVE | SWP_NOZORDER);
        center_on(owner);
        show();
        SetFocus(call_);
    }

private:
    host::Log* log_;
    Row q_;
    long long id_ = 0;
    std::function<Str(long long, const Row&)> dupe_;
    std::function<void()> saved_;
    HWND date_, time_, call_, qth_, mine_ = nullptr, band_, freq_, mode_, rsts_, rstr_, pwr_, op_, notes_;
    void save() {
        Str d = parse_date(text(date_)), t = parse_time(text(time_));
        Str call = u::upper(u::trim(text(call_))), qth = u::upper(u::trim(combo_text(qth_)));
        Str band = combo_text(band_), mode = u::upper(u::trim(combo_text(mode_))), f = u::trim(text(freq_));
        if (d.empty()) { warn(this, "Date: for example 2027-04-17."); SetFocus(date_); return; }
        if (t.empty()) { warn(this, "Time: UTC, for example 16:05."); SetFocus(time_); return; }
        Str p = contact_problem(call, qth, band, f, mode, my_call());
        if (!p.empty()) { warn(this, p); return; }
        for (char ch : u::trim(text(op_))) if (!isalnum((unsigned char)ch)) { warn(this, "Operator initials: letters or digits."); return; }
        auto mp = mode_to_adif(mode);
        Row v = {{"qso_date", d}, {"time_on", t}, {"call", call}, {"srx_string", qth},
                 {"band", band}, {"freq", f}, {"mode", mp.mode}, {"submode", mp.submode}, {"rst_sent", u::trim(text(rsts_))},
                 {"rst_rcvd", u::trim(text(rstr_))}, {"tx_pwr", u::trim(text(pwr_))}, {"n3fjp_initials", u::upper(u::trim(text(op_)))},
                 {"notes", u::trim(text(notes_))}};
        if (mine_) { v["stx_string"] = combo_text(mine_); if (is_county(v["stx_string"])) v["my_cnty"] = adif_county(v["stx_string"]); }
        Row x = q_;
        for (auto& [k, val] : v) x[k] = val;
        if (qth != qth_of(q_)) {
            set_place(x, qth);
            for (auto k : {"state", "cnty", "qth", "gridsquare", "lat", "lon"}) if (u::get(x, k) != u::get(q_, k)) v[k] = u::get(x, k);
        }
        Str dup = dupe_(id_, x);
        if (!dup.empty()) { warn(this, dup + ".\n\nA station counts once per band and mode, and again after moving to another county."); return; }
        try {
            log_->update(id_, v, "edit of " + u::get(q_, "call"));
        } catch (host::Offline&) {
            warn(this, "The server computer cannot be reached, so the change was not saved.");
            return;
        } catch (std::exception& e) { error(this, e.what()); return; }
        auto done = saved_;
        close();
        if (done) done();
    }
};

// ---------------------------------------------------------------- the logging window
class PartyWindow;
PartyWindow* g_window = nullptr;   // while open
void open_window();
class PartyWindow : public Window {
public:
    PartyWindow() {
        // View > Small screen: a layout that fits a 1366 x 768 screen
        small_ = u::get(host::settings, K.key("small")) == "1";
        const int RW = small_ ? S(480) : S(600);
        create(K.title, small_ ? 1250 : 1500, small_ ? 640 : 760, nullptr, true, true, small_ ? 1000 : 1100, 520);
        root.margin = S(10);
        root.hgap = S(12);
        root.col_weight(0, 1);
        root.row_weight(1, 1);
        head_ = label("", f_bold, SS_NOPREFIX | SS_ENDELLIPSIS);
        root.add(head_, 0, 0, small_ ? S(600) : S(900), line_h(f_bold) + S(4), EW, 2);

        // ---- left: the contact box, the score and the contact list
        Grid* L = root.add_grid(1, 0, NSEW, 1, 1, {0, S(8), 0, 0});
        L->col_weight(0, 1);
        L->row_weight(5, 1);
        Grid* e = L->add_grid(0, 0, EW);
        e->hgap = S(6);
        int c = 0;
        auto field = [&](const Str& t, HWND h, int w) {
            e->add(label(t, f_small), 0, c, w, line_h(f_small), W_);
            e->add(h, 1, c, w, edit_h() + (c == 0 ? S(6) : 0), W_);
            c++;
        };
        call_ = edit("", ES_UPPERCASE, f_call);
        field("Callsign", call_, edit_w(10) + S(20));
        codes_ = workable_codes();
        qth_ = combo(codes_, true);
        field(inside_state() ? "QTH" : "County", qth_, edit_w(6) + S(18));
        band_ = combo(K.bands, false, "20m", [this]() { band_picked(); });
        field("Band", band_, edit_w(6) + S(18));
        freq_ = edit("");
        field("Freq (MHz)", freq_, edit_w(9));
        mode_ = combo({"SSB", "CW"}, false, "SSB", [this]() { mode_picked(); });
        field("Mode", mode_, edit_w(5) + S(18));
        rsts_ = edit("59");
        field("Sent", rsts_, edit_w(4));
        rstr_ = edit("59");
        field("Rcvd", rstr_, edit_w(4));
        pwr_ = edit(Str(category().key) == "SO-QRP" ? "5" : u::get(host::settings, "tx_pwr", "100"), ES_NUMBER);
        field("Power (W)", pwr_, edit_w(5));
        op_ = edit(u::get(host::settings, "op_initials"), ES_UPPERCASE);
        SendMessageW(op_, EM_LIMITTEXT, 6, 0);
        field("Op", op_, edit_w(5));
        moving_ = moving();
        inside_ = inside_state();
        if (moving_) {   // mobile or rover: where you are now, sent and saved with each contact
            here_ = combo(own_places(inside_), false, my_loc(), [this]() {
                host::save({{K.key("loc"), combo_text(here_)}});
                refresh();
                tick();
            });
            field(inside_ ? "My county" : "My QTH", here_, edit_w(6) + S(18));
        }
        e->col_weight(c, 1);
        // Notes on its own line under the callsign
        Grid* nl = L->add_grid(1, 0, EW, 1, 1, {0, S(6), 0, 0});
        nl->col_weight(0, 1);
        nl->add(label("Notes", f_small), 0, 0, S(300), line_h(f_small), W_);
        notes_ = edit("");
        nl->add(notes_, 1, 0, S(400), edit_h(), EW);
        // Clear and Log under Notes, then what the callsign is
        Grid* lb = L->add_grid(2, 0, EW, 1, 1, {0, S(6), 0, 0});
        lb->hgap = S(6);
        lb->add(button("Clear (Esc)", [this]() { clear(); }), 0, 0, button_w("Clear (Esc)"), button_h(), W_);
        log_btn_ = button("Log (Enter)", [this]() { log_it(); }, true);
        lb->add(log_btn_, 0, 1, button_w("Log (Enter)") + S(24), button_h() + S(4), W_);
        lb->col_weight(2, 1);
        // what the callsign is: new / worked / dupe, and what the lookup found
        Grid* fl = L->add_grid(3, 0, EW, 1, 1, {0, S(4), 0, 0});
        fl->hgap = S(10);
        info_ = label("", f_bold, SS_NOPREFIX | SS_ENDELLIPSIS | SS_CENTERIMAGE);
        fl->add(info_, 0, 0, S(260), line_h() + S(6), EW);
        fl->col_weight(0, 2);
        found_lbl_ = label("", nullptr, SS_NOPREFIX | SS_ENDELLIPSIS | SS_CENTERIMAGE);
        fl->add(found_lbl_, 0, 1, S(300), line_h() + S(6), EW);
        fl->col_weight(1, 3);
        score_ = label("", nullptr, SS_NOPREFIX | SS_ENDELLIPSIS);
        L->add(score_, 4, 0, S(500), line_h() + S(6), EW, 1, 1, {0, S(6), 0, S(2)});
        list_.attach(this, listview());
        list_.then_by[0] = 1;   // by date and time
        list_.columns({"Date", "UTC", "Call", "QTH", "Band", "Mode", "Freq", "Sent", "Rcvd", "My QTH", "W", "Op", "Points", "Mult", "Notes"},
                      {84, 48, 96, 56, 54, 52, 74, 44, 44, 62, 40, 46, 60, 44, 180});
        L->add(list_.hwnd, 5, 0, S(500), small_ ? S(120) : S(200), NSEW);
        // menus in place of the buttons that were under the list
        {
            HMENU bar = CreateMenu(), fm = CreatePopupMenu(), em = CreatePopupMenu(), mm = CreatePopupMenu();
            ops_menu_ = CreatePopupMenu();
            auto item = [&](HMENU m, int id, const char* t, std::function<void()> fn) {
                AppendMenuW(m, MF_STRING, id, u::W(t).c_str());
                on_menu(id, fn);
            };
            item(fm, 101, "Event settings...", [this]() { new EventSettings(this, [this]() { settings_saved(); }); });
            AppendMenuW(fm, MF_SEPARATOR, 0, nullptr);
            item(fm, 102, "Export Cabrillo...", [this]() { export_file(true); });
            item(fm, 103, "Export ADIF...", [this]() { export_file(false); });
            item(fm, 104, "Copy to main log...", [this]() { copy_main(); });
            AppendMenuW(fm, MF_SEPARATOR, 0, nullptr);
            item(fm, 105, "Close", [this]() { really_close_ = true; close(); });
            item(em, 113, "Undo\tCtrl+Z", [this]() { undo(); });
            AppendMenuW(em, MF_SEPARATOR, 0, nullptr);
            edit_menu_ = em;
            item(em, 111, "Edit highlighted contact\tdouble-click", [this]() { edit_sel(); });
            item(em, 112, "Delete highlighted contacts", [this]() { delete_sel(); });
            item(mm, 121, "World map - all contacts", [this]() { map_rows("all"); });
            item(mm, 122, "World map - highlighted contacts", [this]() { map_rows("selected"); });
            AppendMenuW(mm, MF_POPUP, (UINT_PTR)ops_menu_, L"World map - operator");
            AppendMenuW(bar, MF_POPUP, (UINT_PTR)fm, L"File");
            AppendMenuW(bar, MF_POPUP, (UINT_PTR)em, L"Edit");
            AppendMenuW(bar, MF_POPUP, (UINT_PTR)mm, L"Map");
            HMENU vm = CreatePopupMenu();
            item(vm, 131, "Small screen (1366 x 768)", [this]() {
                // the layout is built when the window opens: save the choice and open the window again
                Str v = small_ ? "0" : "1";
                host::save({{K.key("small"), v}});
                reopen();
            });
            CheckMenuItem(vm, 131, MF_BYCOMMAND | (small_ ? MF_CHECKED : MF_UNCHECKED));
            AppendMenuW(bar, MF_POPUP, (UINT_PTR)vm, L"View");
            SetMenu(hwnd, bar);
        }

        // ---- right: county map with its filters, then the checklist of multipliers
        Grid* R = root.add_grid(1, 1, NSEW, 1, 1, {0, S(8), 0, 0});
        R->col_weight(0, 1);
        R->row_weight(1, 1);
        Grid* fr = R->add_grid(0, 0, EW);
        fr->hgap = S(6);
        fr->add(label("County map", f_bold, SS_CENTERIMAGE), 0, 0, text_w("County map", f_bold) + S(8), edit_h(), W_);
        fr->col_weight(1, 1);
        fr->add(label("Mode", nullptr, SS_CENTERIMAGE), 0, 6, text_w("Mode") + S(2), edit_h(), E_, 1, 1, {S(6), 0, 0, 0});
        map_mode_ = combo({"Both modes", "CW", "SSB"}, false, "Both modes", [this]() { update_map(); });
        fr->add(map_mode_, 0, 7, edit_w(11) + S(18), edit_h(), E_);
        fr->add(label("Band", nullptr, SS_CENTERIMAGE), 0, 2, text_w("Band") + S(2), edit_h(), E_);
        StrVec bands = {"All bands"};
        for (auto& x : K.bands) bands.push_back(x);
        map_band_ = combo(bands, false, "All bands", [this]() { update_map(); });
        fr->add(map_band_, 0, 3, edit_w(8) + S(18), edit_h(), E_);
        fr->add(label("Op", nullptr, SS_CENTERIMAGE), 0, 4, text_w("Op") + S(2), edit_h(), E_, 1, 1, {S(6), 0, 0, 0});
        map_op_ = combo({"All operators"}, false, "All operators", [this]() { update_map(); });
        fr->add(map_op_, 0, 5, edit_w(11) + S(18), edit_h(), E_);
        map_.create(this);
        map_.on_pick = [this](const Str& code) { pick(code); };
        R->add(map_.hwnd, 1, 0, RW, small_ ? S(250) : S(430), NSEW, 1, 1, {0, S(4), 0, 0});
        detail_ = label("Click a county for the stations worked there.", nullptr, SS_NOPREFIX | SS_ENDELLIPSIS);
        R->add(detail_, 2, 0, RW, line_h() + S(4), EW, 1, 1, {0, S(4), 0, 0});
        worked_lbl_ = label("", f_bold, SS_NOPREFIX | SS_ENDELLIPSIS);
        R->add(worked_lbl_, 3, 0, RW, line_h(f_bold) + S(4), EW, 1, 1, {0, S(6), 0, S(2)});
        block_.create(this);
        block_.on_pick = [this](const Str& code) { pick(code); };
        block_.compact = small_;
        R->add(block_.hwnd, 4, 0, RW, block_.height_for(RW), EW);

        // as tall as the map column needs (the checklist is at the bottom); Window::show then keeps it on the screen
        {
            SIZE need = root.measure();
            RECT fr{0, 0, need.cx, need.cy};
            AdjustWindowRectEx(&fr, GetWindowLongW(hwnd, GWL_STYLE), TRUE, GetWindowLongW(hwnd, GWL_EXSTYLE));
            int w = std::max((int)(fr.right - fr.left), small_ ? S(1250) : S(1500)), h = fr.bottom - fr.top;
            MONITORINFO mi{sizeof mi};
            GetMonitorInfoW(MonitorFromWindow(host::window(), MONITOR_DEFAULTTONEAREST), &mi);
            RECT wa = mi.rcWork;
            SetWindowPos(hwnd, nullptr, wa.left + std::max(0L, (wa.right - wa.left - w) / 2), wa.top, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
        }
        list_.on_dblclick = [this]() { edit_sel(); };

        on_command(call_, [this](int code) { if (code == EN_CHANGE) call_changed(); });
        // only places on the official list: flagged as soon as none starts with what is typed, and when leaving the box
        on_command(qth_, [this](int code) {
            if (code == CBN_EDITCHANGE || code == CBN_SELCHANGE) {
                Str v = u::upper(u::trim(combo_text(qth_)));
                if (code == CBN_SELCHANGE) {
                    int i = (int)SendMessageW(qth_, CB_GETCURSEL, 0, 0);
                    if (i >= 0 && i < (int)codes_.size()) v = codes_[i];
                }
                check_dupe(&v);
                if (workable(v) && v != sel_) pick(v);
            }
            if (code == CBN_KILLFOCUS) {
                Str v = u::upper(u::trim(combo_text(qth_)));
                if (v != combo_text(qth_)) set_text(qth_, v);
                check_dupe();
            }
        });
        on_command(freq_, [this](int code) {
            if (code == EN_CHANGE && GetFocus() == freq_) {
                Str b = freq_to_band(u::trim(text(freq_)));
                if (!b.empty() && band_ok(b)) set_combo(band_, b);
                check_dupe();
            }
        });
        on_enter = [this]() { log_it(); };
        on_close = [this]() {   // Esc clears what is typed; with nothing typed (or Close) the window closes
            if (!really_close_ && !u::trim(text(call_)).empty()) { clear(); return false; }
            return true;
        };
        on_destroy = []() { g_window = nullptr; };
        follow_main(true);
        set_timer(1000, [this]() { tick(); });
        destroy_later();
        open_log();
        show();
        SetFocus(call_);
    }
    void changed(const Str& db) { if (db == ev_.name()) refresh(); }
    void settings_changed() {   // new operator initials: fill the Op box again
        Str now = u::get(host::settings, "op_initials");
        if (now != initials_) set_text(op_, u::upper(u::trim(now)));
        initials_ = now;
    }

    bool pre_translate(MSG& m) override {   // Ctrl+Z outside a text box: Edit > Undo
        if (m.message == WM_KEYDOWN && m.wParam == 'Z' && GetKeyState(VK_CONTROL) < 0) {
            wchar_t cls[32] = L"";
            GetClassNameW(m.hwnd, cls, 32);
            if (_wcsicmp(cls, L"Edit")) { undo(); return true; }
        }
        return false;
    }

private:
    Event ev_;
    std::unique_ptr<host::Log> log_;
    Str initials_ = u::get(host::settings, "op_initials");
    std::vector<Row> rows_;
    ListView list_;
    HMENU ops_menu_ = nullptr;
    bool small_ = false;
    StrVec ops_list_;
    Str auto_call_, auto_qth_;           // the exchange filled in from this log, and for whom
    bool call_red_ = false;              // the Callsign box is red: a dupe, or possibly one
    HWND found_lbl_ = nullptr, map_band_ = nullptr, map_op_ = nullptr, map_mode_ = nullptr, here_ = nullptr, detail_ = nullptr, worked_lbl_ = nullptr;
    CountyMap map_;
    CheckList block_;
    Str sel_;                            // the place picked on the map
    StrVec codes_;                       // in the QTH box
    bool moving_ = false, inside_ = false;   // how the window was laid out
    Row found_;          // what the lookup found for found_call_
    Str found_call_;
    int lk_seq_ = 0;
    HWND head_, call_, qth_, band_, freq_, mode_, rsts_, rstr_, pwr_, op_, notes_, info_, log_btn_, score_;
    Str main_freq_, main_mode_;
    bool really_close_ = false;

    void reopen() {   // the layout is made when the window opens
        really_close_ = true;
        close();
        ui::post([]() { open_window(); });
    }
    void settings_saved() {
        if (moving() != moving_ || inside_state() != inside_) reopen();
        else { if (here_) set_combo(here_, my_loc()); open_log(); }
    }
    void open_log() {
        const Settings& s = host::settings;
        int y = (int)u::to_int(u::get(s, K.key("year"), std::to_string(default_year()))).value_or(default_year());
        ev_ = event_for(y);
        if (!u::env("HAMLOG_WFD_TEST").empty()) {   // testing only: pretend the event is on now
            int64_t now = u::to_epoch(u::utc_now());
            ev_.start = now - 3600;
            ev_.end = now + 86400;
        }
        log_.reset();
        log_ = std::make_unique<host::Log>(ev_.name());
        set_title(K.title + " " + std::to_string(y) + " - " + my_call() + " - module " + host::version());
        undo_menu();
        refresh();
        tick();
        if (my_loc().empty())
            after(300, [this]() {
                info(this, "Set up the " + K.title + " first: where you are, and your category.");
                new EventSettings(this, [this]() { settings_saved(); });
            });
    }
    void tick() {
        int64_t now = u::to_epoch(u::utc_now());
        Str when;
        auto span = [](int64_t s) {
            int64_t m = s / 60;
            return m >= 1440 ? u::fmt("%lld d %lld h", m / 1440, (m % 1440) / 60) : u::fmt("%lld h %02lld min", m / 60, m % 60);
        };
        if (now < ev_.start) when = "starts in " + span(ev_.start - now) + " - contacts now are practice";
        else if (now <= ev_.end) when = "ON THE AIR - " + span(ev_.end - now) + " left";
        else when = "over - logs are due by " + due(ev_);
        set_text(head_, my_call() + "   sends  " + (mode_group(combo_text(mode_)) == "CW" ? "599 " : "59 ") + my_loc() + "      " + ev_.when() + "      " + when);
        follow_main(false);
    }
    // the main window's frequency and mode follow the radio: use them here too, unless typed over
    void follow_main(bool first) {
        Str f = host::form("freq"), m = host::form("mode");
        if (first || f != main_freq_) {
            main_freq_ = f;
            if (GetFocus() != freq_ && !f.empty()) {
                set_text(freq_, f);
                Str b = freq_to_band(f);
                if (!b.empty() && band_ok(b)) set_combo(band_, b);
            }
        }
        if (first || m != main_mode_) {
            main_mode_ = m;
            if (!mode_group(m).empty() && GetFocus() != mode_) { set_combo(mode_, group_name(mode_group(m))); mode_picked(); }
        }
        if (!first) check_dupe();
    }
    void band_picked() {
        Str f = u::trim(text(freq_));
        if (freq_to_band(f) != combo_text(band_)) set_text(freq_, "");   // a frequency on another band no longer fits
        check_dupe();
    }
    void mode_picked() {
        Str g = mode_group(combo_text(mode_));
        Str rst = g == "PH" ? "59" : "599";
        set_text(rsts_, rst);
        set_text(rstr_, rst);
        check_dupe();
    }
    // Space moves on, as in other contest loggers
    void hop(HWND from, HWND to) {
        Str t = text(from);
        if (t.find(' ') == Str::npos) return;
        set_text(from, u::replace_all(t, " ", ""));
        SetFocus(to);
    }
    void call_changed() {
        hop(call_, qth_);
        Str call = u::upper(u::trim(text(call_)));
        // an exchange filled in for another callsign goes away with it, unless it was changed by hand
        if (!auto_call_.empty() && call != auto_call_) {
            if (combo_text(qth_) == auto_qth_) set_text(qth_, "");
            auto_call_.clear();
        }
        // worked before (another band or mode): the same county all day, unless the station is on the move
        if (call.size() >= 3 && u::trim(combo_text(qth_)).empty()) {
            Str at = usual_qth(call);
            if (!at.empty()) { set_text(qth_, at); auto_call_ = call; auto_qth_ = at; }
        }
        check_dupe();
        if (call != found_call_) { found_.clear(); found_call_.clear(); set_text(found_lbl_, ""); }
        int seq = ++lk_seq_;
        if (call.size() >= 3 && call_valid(call)) after(500, [this, seq, call]() { if (seq == lk_seq_) look_up(call); });
    }
    // where a station was worked from in this log; "" when not worked, or when it moves (a mobile or rover)
    Str usual_qth(const Str& call) {
        if (u::ends(call, "/M") || u::ends(call, "/R")) return "";
        Str at;
        for (auto& q : rows_) {
            if (u::upper(u::get(q, "call")) != call) continue;
            if (!at.empty() && qth_of(q) != at) return "";
            at = qth_of(q);
        }
        return at;
    }
    // the station in the main log (name, location) and the callbook / QRZ; the QTH box is never filled from these
    void look_up(const Str& call) {
        if (u::upper(u::trim(text(call_))) != call) return;
        Row base;
        Str last_time;
        try {
            for (auto& p : host::previous(call)) {
                for (auto& k : FILL) if (base[k].empty()) base[k] = u::get(p, k);
                if (last_time.empty() && u::upper(u::get(p, "contest_id")) == K.id)   // shown only
                    last_time = u::get(p, "qso_date").substr(0, 4);
            }
        } catch (std::exception&) {}
        found_ = base;
        found_call_ = call;
        show_found(last_time, "");
        int seq = lk_seq_;
        HWND me = hwnd;
        host::lookup(call, [this, me, seq, call, last_time](const Row& res) {
            if (!IsWindow(me) || Window::from(me) != this || seq != lk_seq_ || found_call_ != call) return;
            for (auto& k : FILL) {   // the callbook / QRZ is newer; the main log fills what they lack
                Str v = u::get(res, k);
                if (!v.empty()) found_[k] = v;
            }
            StrVec srcs;
            for (auto& x : u::split(u::get(res, "sources"), ',', true)) if (x != "cty") srcs.push_back(x);
            show_found(last_time, u::join(srcs, ", "));
        });
    }
    void show_found(const Str& last_time, const Str& sources) {
        StrVec parts;
        if (!u::get(found_, "name").empty()) parts.push_back(u::get(found_, "name"));
        Str where = u::get(found_, "qth");
        if (!u::get(found_, "state").empty()) where += (where.empty() ? "" : ", ") + u::get(found_, "state");
        if (where.empty()) where = u::get(found_, "country");
        if (!where.empty()) parts.push_back(where);
        Str cc = county_code(u::get(found_, "state"), u::get(found_, "cnty"));
        if (!cc.empty()) parts.push_back("home county " + cc);
        if (!u::get(found_, "gridsquare").empty()) parts.push_back(u::get(found_, "gridsquare"));
        if (!last_time.empty()) parts.push_back("last " + K.brief + " " + last_time);
        if (!sources.empty()) parts.push_back("(" + sources + ")");
        set_text(found_lbl_, u::join(parts, "  -  "));
    }
    bool in_event(int64_t t) const { return t >= ev_.start && t <= ev_.end; }
    // "" or why this contact would be a dupe. A station that moved to another county counts again, and so do all when you move.
    Str dupe_of(const Str& call, const Str& band, const Str& g, const Str& qth, const Str& mine, long long skip_id = -1, int64_t when = 0) {
        if (!in_event(when ? when : u::to_epoch(u::utc_now()))) return "";   // practice: no dupe check
        for (auto& q : rows_) {
            if (!in_event(qso_time(q)) || (skip_id >= 0 && u::to_int(u::get(q, "id")).value_or(0) == skip_id)) continue;
            if (u::upper(u::get(q, "call")) == call && u::get(q, "band") == band && group_of(q) == g && qth_of(q) == qth && loc_of(q) == mine)
                return "DUPE: " + call + " (" + qth + ") was worked on " + band + " " + group_name(g) + " at " + fmt_time(u::get(q, "time_on")) + "Z";
        }
        return "";
    }
    // "" or why this may be a dupe although it can be logged: the same station in another county or with another prefix or
    // suffix, or, while practicing, a practice contact on the same band and mode
    Str possible_dupe(const Str& call, const Str& band, const Str& g, const Str& qth) {
        bool practice = !in_event(u::to_epoch(u::utc_now()));
        for (auto& q : rows_) {
            Str c = u::upper(u::get(q, "call"));
            if (in_event(qso_time(q)) == practice || base_call(c) != base_call(call) || u::get(q, "band") != band || group_of(q) != g ||
                loc_of(q) != my_loc()) continue;
            Str t = "Possible dupe: " + c + " (" + qth_of(q) + ") on " + band + " " + group_name(g);
            if (practice) return t + " (practice) - OK to log";
            return t + (qth == qth_of(q) ? " - OK to log" : " - OK only from a new county");
        }
        return "";
    }
    void check_dupe(const Str* typed = nullptr) {   // typed: what the QTH box is about to hold
        Str call = u::upper(u::trim(text(call_))), band = combo_text(band_), g = mode_group(combo_text(mode_));
        Str qth = typed ? *typed : u::upper(u::trim(combo_text(qth_)));
        Str msg, f = u::trim(text(freq_)), fb = freq_to_band(f);
        bool bad = false;
        Str dupe = call.size() >= 3 ? dupe_of(call, band, g, qth, my_loc()) : Str();
        Str maybe = call.size() >= 3 && dupe.empty() ? possible_dupe(call, band, g, qth) : Str();
        bool red = !maybe.empty() || !dupe.empty();
        if (red != call_red_) {
            call_red_ = red;
            if (red) color(call_, RGB(0xFF, 0xFF, 0xFF), RGB(0xC0, 0x30, 0x30));
            else { uncolor(call_); InvalidateRect(call_, nullptr, TRUE); }
        }
        bool at_qth = GetFocus() == qth_ || GetParent(GetFocus()) == qth_;
        bool more = std::any_of(codes_.begin(), codes_.end(), [&](const Str& v) { return u::starts(v, qth); });   // still being typed
        if (!qth.empty() && !workable(qth) && !(at_qth && more)) { msg = bad_qth(qth); bad = true; }
        else if (!f.empty() && fb != band) {
            msg = fb.empty() || band_ok(fb) ? "The frequency is not in the " + band + " band" : fb + " is not used in the " + K.title;
            bad = true;
        }
        else if (!dupe.empty()) { msg = dupe; bad = true; }
        else if (!maybe.empty()) msg = maybe;
        else if (call.size() >= 3) {
            StrVec worked;
            for (auto& q : rows_)
                if (u::upper(u::get(q, "call")) == call && in_event(qso_time(q))) worked.push_back(u::get(q, "band") + " " + group_name(group_of(q)));
            msg = worked.empty() ? "New station" : "Worked on " + u::join(worked, ", ") + " - OK to log";
        }
        if (!bad && workable(qth)) {
            bool have = false;
            for (auto& q : rows_) if (counts_now(q) && qth_of(q) == qth && group_of(q) == g) have = true;
            if (!have) msg += (msg.empty() ? "" : "  -  ") + Str("NEW MULTIPLIER on ") + group_name(g) + ": " + place(qth)->name;
        }
        set_text(info_, msg);
        if (bad) color(info_, RGB(0xFF, 0xFF, 0xFF), RGB(0xC0, 0x30, 0x30));
        else uncolor(info_);
        enable(log_btn_, !bad);
    }
    void clear() {
        for (HWND h : {call_, notes_}) set_text(h, "");
        auto_call_.clear();
        found_.clear();
        found_call_.clear();
        set_text(found_lbl_, "");
        set_text(qth_, "");
        mode_picked();
        SetFocus(call_);
    }
    void log_it() {
        Str call = u::upper(u::trim(text(call_))), qth = u::upper(u::trim(combo_text(qth_)));
        Str band = combo_text(band_), mode = u::upper(u::trim(combo_text(mode_))), f = u::trim(text(freq_));
        Str g = mode_group(mode);
        auto fail = [&](const Str& m, HWND h) { warn(this, m); SetFocus(h); };
        Str prob = contact_problem(call, qth, band, f, mode, my_call());
        if (!prob.empty()) {
            HWND h = u::starts(prob, "QTH") ? qth_ : u::starts(prob, K.title) ? band_ : u::starts(prob, "The freq") ? freq_
                   : u::starts(prob, "The modes") ? mode_ : call_;
            return fail(prob, h);
        }
        if (my_loc().empty()) return fail("Choose where you are first: File > Event settings.", call_);
        refresh();   // another computer may have just logged it
        Str d = dupe_of(call, band, g, qth, my_loc());
        if (!d.empty()) { check_dupe(); return fail(d + ".\n\nA station counts once per band and mode, and again after moving to another county.", call_); }
        auto mp = mode_to_adif(mode);
        Row q;
        q["call"] = call;
        q["qso_date"] = u::utc_str("%Y%m%d");
        q["time_on"] = u::utc_str("%H%M%S");
        q["band"] = band;
        q["freq"] = f;
        q["mode"] = mp.mode;
        q["submode"] = mp.submode;
        q["rst_sent"] = u::trim(text(rsts_));
        q["rst_rcvd"] = u::trim(text(rstr_));
        q["tx_pwr"] = u::trim(text(pwr_));
        q["srx_string"] = qth;
        q["stx_string"] = my_loc();
        q["contest_id"] = K.id;
        q["station_callsign"] = my_call();
        if (!moving()) q["my_gridsquare"] = u::get(host::settings, "my_gridsquare");
        if (is_county(my_loc())) { q["my_state"] = K.state; q["my_cnty"] = adif_county(my_loc()); }
        else if (my_loc() != "DX") q["my_state"] = my_loc();
        q["n3fjp_initials"] = u::upper(u::trim(text(op_)));
        q["notes"] = u::trim(text(notes_));
        if (found_call_ == call)
            for (auto& k : FILL) if (!u::get(found_, k).empty()) q[k] = u::get(found_, k);
        set_place(q, qth);
        try {
            log_->add(q);
        } catch (host::Offline&) {
            warn(this, "The server computer cannot be reached, so " + call + " was not logged. Write it down and log it when the "
                       "server is back.");
            return;
        }
        host::status(K.brief + ": logged " + call + " " + qth + " on " + band + " " + group_name(g) +
                     (in_event(u::to_epoch(u::utc_now())) ? Str() : " (practice)"));
        clear();
        refresh();
    }
    void refresh() {
        try {
            rows_ = log_->rows();
        } catch (std::exception&) { rows_.clear(); }
        std::vector<StrVec> out;
        std::vector<long long> ids;
        Tally t = tally(rows_, ev_);
        for (auto& q : rows_) {
            long long id = u::to_int(u::get(q, "id")).value_or(0);
            ids.push_back(id);
            out.push_back({fmt_date(u::get(q, "qso_date")), fmt_time(u::get(q, "time_on")), u::get(q, "call"), qth_of(q), u::get(q, "band"),
                           adif_to_display_mode(u::get(q, "mode"), u::get(q, "submode")), u::get(q, "freq"), u::get(q, "rst_sent"),
                           u::get(q, "rst_rcvd"), loc_of(q), u::get(q, "tx_pwr"), u::get(q, "n3fjp_initials"), t.pts[id], t.mult[id],
                           u::get(q, "notes")});
        }
        list_.set_rows(out, ids);
        std::set<Str> ini;
        for (auto& q : rows_) ini.insert(u::get(q, "n3fjp_initials").empty() ? "(none)" : u::upper(u::get(q, "n3fjp_initials")));
        StrVec iv(ini.begin(), ini.end());
        if (iv != ops_list_ || GetMenuItemCount(ops_menu_) == 0) {   // Map > World map - operator: one item per initials
            ops_list_ = iv;
            while (GetMenuItemCount(ops_menu_) > 0) DeleteMenu(ops_menu_, 0, MF_BYPOSITION);
            for (size_t i = 0; i < iv.size(); i++) {
                AppendMenuW(ops_menu_, MF_STRING, 200 + i, u::W(iv[i]).c_str());
                Str op = iv[i];
                on_menu(200 + (int)i, [this, op]() { map_rows("op", op); });
            }
            if (iv.empty()) AppendMenuW(ops_menu_, MF_STRING | MF_GRAYED, 199, L"(no contacts yet)");
        }
        Str mop = combo_text(map_op_);
        StrVec mv = {"All operators"};
        for (auto& x : iv) mv.push_back(x);
        set_combo_values(map_op_, mv);
        set_combo(map_op_, ini.count(mop) ? mop : Str("All operators"));
        update_map();
        const Score& sc = t.s;
        set_text(score_, u::fmt("CW %d  -  SSB %d   =   %d QSO points   x   %d multipliers (CW %d, SSB %d)   =   claimed score %s", sc.cw, sc.ph,
                                sc.pts, sc.mcw + sc.mph, sc.mcw, sc.mph, u::commas(sc.claimed).c_str()) + (sc.practice ? "      Practice contacts: " + std::to_string(sc.practice) : Str()) +
                             (host::server_lost() ? "      SERVER NOT REACHABLE" : Str()));
        check_dupe();
    }
    // contacts that count towards the map: the event's, or before the event the practice ones
    bool counts_now(const Row& q) const {
        int64_t t = qso_time(q);
        return in_event(t) || u::to_epoch(u::utc_now()) < ev_.start;
    }
    // does the contact pass the Mode, Band and Op boxes above the map?
    bool on_map(const Row& q) {
        Str band = combo_text(map_band_), op = combo_text(map_op_), mode = combo_text(map_mode_);
        Str i = u::upper(u::get(q, "n3fjp_initials"));
        return counts_now(q) && (u::starts(band, "All") || band.empty() || u::get(q, "band") == band) &&
               (u::starts(mode, "Both") || mode.empty() || group_name(group_of(q)) == mode) &&
               (u::starts(op, "All") || op.empty() || i == op || (i.empty() && op == "(none)"));
    }
    void update_map() {
        std::map<Str, int> n;
        for (auto& q : rows_) if (on_map(q) && !group_of(q).empty()) n[qth_of(q)]++;
        map_.set(n, sel_);
        block_.set(n, sel_);
        int have[4] = {0, 0, 0, 0}, all[4] = {0, 0, 0, 0};
        for (auto& c : codes_) {
            int k = (int)Str("CSPD").find(place(c)->kind);
            all[k]++;
            if (n.count(c)) have[k]++;
        }
        Str t = u::fmt("Worked: %d of %d counties", have[0], all[0]);
        if (all[1]) t += u::fmt(", %d of %d states and DC, %d of %d provinces, DX %s", have[1], all[1], have[2], all[2], have[3] ? "yes" : "no");
        set_text(worked_lbl_, t);
        if (!sel_.empty()) show_detail();
    }
    void pick(const Str& code) {
        sel_ = code;
        update_map();
        if (code.empty()) set_text(detail_, "Click a county for the stations worked there.");
    }
    void show_detail() {
        StrVec who;
        for (auto& q : rows_)
            if (on_map(q) && qth_of(q) == sel_) who.push_back(u::get(q, "call") + " " + u::get(q, "band") + " " + group_name(group_of(q)));
        set_text(detail_, sel_ + " - " + place(sel_)->name + ":  " + (who.empty() ? Str("not worked yet") : u::join(who, ", ")));
    }
    void edit_sel() {
        auto sel = list_.selected();
        if (sel.empty()) { info(this, "Highlight a contact in the list first (or double-click it)."); return; }
        long long id = list_.id(sel[0]);
        std::optional<Row> q;
        try { q = log_->get(id); } catch (std::exception&) {}
        if (!q) { warn(this, "That contact is no longer in the log (another computer may have deleted it)."); refresh(); return; }
        new EditContact(this, log_.get(), *q,
                    [this](long long skip, const Row& x) {
                        refresh();
                        return dupe_of(u::get(x, "call"), u::get(x, "band"), group_of(x), qth_of(x), loc_of(x), skip, qso_time(x));
                    },
                    [this]() { undo_menu(); refresh(); });
    }
    void map_rows(const Str& which, const Str& op = "") {
        refresh();
        std::vector<Row> v;
        Str title = K.title + " " + std::to_string(ev_.year);
        if (which == "all") { v = rows_; title += " - all contacts"; }
        else if (which == "selected") {
            std::set<long long> want;
            for (int r : list_.selected()) want.insert(list_.id(r));
            if (want.empty()) { info(this, "Highlight contacts in the list first."); return; }
            for (auto& q : rows_) if (want.count(u::to_int(u::get(q, "id")).value_or(0))) v.push_back(q);
            title += " - highlighted";
        } else {
            if (op.empty()) { info(this, "No contacts logged yet."); return; }
            for (auto& q : rows_) {
                Str i = u::upper(u::get(q, "n3fjp_initials"));
                if (i == op || (i.empty() && op == "(none)")) v.push_back(q);
            }
            title += " - operator " + op;
        }
        if (v.empty()) { info(this, "There are no contacts to map."); return; }
        host::map(for_map(v), title);
    }
    void delete_sel() {
        auto sel = list_.selected();
        if (sel.empty()) { info(this, "Highlight a contact in the list first."); return; }
        std::vector<long long> ids;
        for (int r : sel) ids.push_back(list_.id(r));
        if (!ask(this, "Delete " + std::to_string(ids.size()) + " contact(s) from the " + K.title + " log?\n\nEdit > Undo brings them back.")) return;
        try {
            log_->remove(ids, "delete " + std::to_string(ids.size()) + (ids.size() == 1 ? " contact" : " contacts"));
        } catch (std::exception& e) { error(this, Str("Nothing was deleted: ") + e.what()); return; }
        undo_menu();
        refresh();
    }
    HMENU edit_menu_ = nullptr;
    void undo_menu() {   // Edit > Undo says what it would undo
        Str what;
        try { what = log_->undo_label(); } catch (std::exception&) {}
        if (!edit_menu_) return;
        Str t = what.empty() ? "Undo\tCtrl+Z" : "Undo " + what + "\tCtrl+Z";
        ModifyMenuW(edit_menu_, 113, MF_BYCOMMAND | MF_STRING | (what.empty() ? MF_GRAYED : MF_ENABLED), 113, u::W(t).c_str());
    }
    void undo() {
        Str what;
        try {
            what = log_->undo();
        } catch (std::exception& e) { error(this, Str("Undo failed: ") + e.what()); return; }
        undo_menu();
        refresh();
        host::status(what.empty() ? K.title + ": nothing to undo." : K.title + ": undone " + what + ".");
    }
    std::vector<Row> event_rows() {   // oldest first, practice left out
        std::vector<Row> v;
        for (auto it = rows_.rbegin(); it != rows_.rend(); ++it) if (in_event(qso_time(*it))) { v.push_back(*it); v.back()["stx_string"] = loc_of(*it); }
        std::stable_sort(v.begin(), v.end(), [](const Row& a, const Row& b) { return qso_time(a) < qso_time(b); });
        return v;
    }
    void export_file(bool cabrillo) {
        refresh();
        auto rows = event_rows();
        const Settings& s = host::settings;
        Str call = my_call();
        if (rows.empty() && !ask(this, "There are no contacts from the event period (practice contacts are left out). Export anyway?")) return;
        Str fname = u::replace_all(call, "/", "-") + (cabrillo ? ".log" : ".adi");
        Str path = save_file(this, (cabrillo ? "Export Cabrillo for " : "Export ADIF for ") + K.site,
                             cabrillo ? "Cabrillo|*.log;*.txt|All|*.*" : "ADIF|*.adi|All|*.*", cabrillo ? "log" : "adi", fname);
        if (path.empty()) return;
        try {
            if (!cabrillo) {
                for (auto& q : rows) q["station_callsign"] = call;
                host::export_adif(rows, path);
            } else {
                Score sc = tally(rows_, ev_).s;
                Str o = "START-OF-LOG: 3.0\r\n";
                o += "CONTEST: " + K.id + "\r\n";
                o += "CALLSIGN: " + call + "\r\n";
                o += "LOCATION: " + (inside_state() ? K.state : my_loc()) + "\r\n";
                for (auto& x : u::split(category().cabrillo, '|', true)) o += x + "\r\n";
                o += "CLAIMED-SCORE: " + std::to_string(sc.claimed) + "\r\n";
                if (!u::get(s, K.key("club")).empty()) o += "CLUB: " + u::get(s, K.key("club")) + "\r\n";
                Str ops = u::get(s, K.key("ops"));
                o += "OPERATORS: " + (ops.empty() ? call : ops) + "\r\n";
                if (!u::get(s, K.key("soapbox")).empty()) o += "SOAPBOX: " + u::get(s, K.key("soapbox")) + "\r\n";
                o += "CREATED-BY: " + host::program() + "\r\n";
                for (auto& q : rows) {   // freq, mode, date, time, then call, report and QTH of both
                    Str d = u::get(q, "qso_date"), t = u::get(q, "time_on"), g = group_of(q), rst = g == "CW" ? "599" : "59";
                    Str rs = u::get(q, "rst_sent"), rr = u::get(q, "rst_rcvd");
                    if (g.empty()) continue;
                    o += u::fmt("QSO: %5s %s %s-%s-%s %s %-13s %-3s %-4s %-13s %-3s %s\r\n", cab_freq(q).c_str(), g.c_str(),
                                d.substr(0, 4).c_str(), d.substr(4, 2).c_str(), d.substr(6, 2).c_str(), t.substr(0, 4).c_str(),
                                call.c_str(), (rs.empty() ? rst : rs).c_str(), u::get(q, "stx_string").c_str(),
                                u::upper(u::get(q, "call")).c_str(), (rr.empty() ? rst : rr).c_str(), qth_of(q).c_str());
                }
                o += "END-OF-LOG:\r\n";
                if (!u::write_file(path, o)) throw std::runtime_error("Cannot write " + path);
            }
        } catch (std::exception& e) { error(this, e.what()); return; }
        info(this, "Saved " + std::to_string(rows.size()) + " contact(s) to\n" + path +
                       "\n\n" + (cabrillo ? "Upload it at " + K.site + " (Submit Log) by " + due(ev_) + ". Choose there:\nCategory: " + category().text +
                                      "\nLocation: " + (moving() ? Str("Mobile or Rover") : place(my_loc())->name) + "\nand your club, if any." : Str("The practice contacts are left out.")));
    }
    void copy_main() {
        refresh();
        auto rows = event_rows();
        if (rows.empty()) { info(this, "There are no contacts from the event period to copy (practice contacts are left out)."); return; }
        if (!ask(this, "Copy " + std::to_string(rows.size()) + " " + K.title + " contact(s) into your main log?\n\n"
                       "Contacts already there (same call, date, time, band and mode) are skipped.")) return;
        HWND me = hwnd;
        host::copy_main(rows, [this, me](int added, int dupes) {
            if (!IsWindow(me) || Window::from(me) != this) return;
            info(this, std::to_string(added) + " contact(s) copied to the main log" +
                           (dupes ? ", " + std::to_string(dupes) + " already there" : Str()) + ".");
        });
    }
};
void open_window() {
    if (g_window && g_window->hwnd) { ShowWindow(g_window->hwnd, SW_RESTORE); SetForegroundWindow(g_window->hwnd); return; }
    g_window = new PartyWindow();
}
}  // namespace

ContestModule qsoparty_module(QsoPartyRules rules) {
    K = std::move(rules);
    ContestModule m;
    m.prefix = K.prefix;
    m.open = open_window;
    m.settings_changed = []() { if (g_window && g_window->hwnd) g_window->settings_changed(); };
    m.log_changed = [](const Str& log) { if (g_window && g_window->hwnd) g_window->changed(log); };
    return m;
}
