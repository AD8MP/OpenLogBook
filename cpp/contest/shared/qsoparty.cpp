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
struct Place { Str code, name; char kind; Str state; };   // kind: C county, S state, P province, R other, D DX, G grid square
const std::vector<PlaceName>& default_states() {
    static const std::vector<PlaceName> v = {
        {"AK", "Alaska"}, {"AL", "Alabama"}, {"AR", "Arkansas"}, {"AZ", "Arizona"}, {"CA", "California"}, {"CO", "Colorado"},
        {"CT", "Connecticut"}, {"DC", "District of Columbia"}, {"DE", "Delaware"}, {"FL", "Florida"}, {"GA", "Georgia"}, {"HI", "Hawaii"},
        {"IA", "Iowa"}, {"ID", "Idaho"}, {"IL", "Illinois"}, {"IN", "Indiana"}, {"KS", "Kansas"}, {"KY", "Kentucky"}, {"LA", "Louisiana"},
        {"MA", "Massachusetts"}, {"MD", "Maryland"}, {"ME", "Maine"}, {"MI", "Michigan"}, {"MN", "Minnesota"}, {"MO", "Missouri"},
        {"MS", "Mississippi"}, {"MT", "Montana"}, {"NC", "North Carolina"}, {"ND", "North Dakota"}, {"NE", "Nebraska"},
        {"NH", "New Hampshire"}, {"NJ", "New Jersey"}, {"NM", "New Mexico"}, {"NV", "Nevada"}, {"NY", "New York"}, {"OH", "Ohio"},
        {"OK", "Oklahoma"}, {"OR", "Oregon"}, {"PA", "Pennsylvania"}, {"RI", "Rhode Island"}, {"SC", "South Carolina"},
        {"SD", "South Dakota"}, {"TN", "Tennessee"}, {"TX", "Texas"}, {"UT", "Utah"}, {"VA", "Virginia"}, {"VT", "Vermont"},
        {"WA", "Washington"}, {"WI", "Wisconsin"}, {"WV", "West Virginia"}, {"WY", "Wyoming"}};
    return v;
}
const std::vector<PlaceName>& default_provinces() {
    static const std::vector<PlaceName> v = {
        {"AB", "Alberta"}, {"BC", "British Columbia"}, {"MB", "Manitoba"}, {"NB", "New Brunswick"}, {"NL", "Newfoundland and Labrador"},
        {"NS", "Nova Scotia"}, {"NT", "Northwest Territories"}, {"NU", "Nunavut"}, {"ON", "Ontario"}, {"PE", "Prince Edward Island"},
        {"QC", "Quebec"}, {"SK", "Saskatchewan"}, {"YT", "Yukon"}};
    return v;
}
bool has(const StrVec& v, const Str& x) { return std::find(v.begin(), v.end(), x) != v.end(); }
const StrVec& own_states() {   // the state of the party, or its states
    static StrVec v;
    if (v.empty()) {
        for (auto& c : K.counties) { Str s = c.state ? c.state : K.state; if (!has(v, s)) v.push_back(s); }
        std::sort(v.begin(), v.end());
    }
    return v;
}
bool own_state(const Str& s) { return has(own_states(), s); }
const std::vector<Place>& places() {
    static std::vector<Place> v;
    if (!v.empty()) return v;
    for (auto& c : K.counties) v.push_back({c.code, c.name, 'C', c.state ? c.state : K.state});
    if (K.regions) {   // the states are only for the own QTH, unless they are inside
        std::set<Str> in;
        for (auto& p : v) in.insert(p.code);
        for (auto& p : K.others) in.insert(p.code);
        for (auto& s : default_states()) if (!in.count(s.code)) v.push_back({s.code, s.name, 'S', s.code});
        for (auto& p : K.others) v.push_back({p.code, p.name, 'R', ""});
        v.push_back({"DX", "outside " + K.state_name, 'D', ""});
        return v;
    }
    for (auto& s : K.states.empty() ? default_states() : K.states) v.push_back({s.code, s.name, 'S', s.code});
    for (auto& p : K.provinces.empty() && K.states.empty() ? default_provinces() : K.provinces) v.push_back({p.code, p.name, 'P', p.code});
    for (auto& p : K.others) v.push_back({p.code, p.name, 'R', ""});
    v.push_back({"DX", "outside the US and Canada", 'D', ""});
    return v;
}
bool is_grid(const Str& c) { return c.size() == 4 && c[0] >= 'A' && c[0] <= 'R' && c[1] >= 'A' && c[1] <= 'R' && isdigit((unsigned char)c[2]) && isdigit((unsigned char)c[3]); }
const Place* place(const Str& code) {
    static std::map<Str, Place> all, grids;
    if (all.empty()) for (auto& p : places()) all.insert({p.code, p});
    auto it = all.find(code);
    if (it != all.end()) return &it->second;
    if (!K.grid_modes.empty() && is_grid(code)) return &grids.insert({code, {code, "grid square " + code, 'G', ""}}).first->second;
    return nullptr;
}
StrVec parts_of(const Str& s) { return u::split(s, '/', true); }   // ADA/BOI, from a county line
bool us_entity(const Str& code) { return code == "AK" || code == "HI"; }   // where they are not among the states
bool two_radios() { return has(K.two_radios, u::get(host::settings, K.key("cat"))); }
bool is_county(const Str& code) { auto* p = place(code); return p && p->kind == 'C'; }
bool kind_inside(char k) { return k == 'C' || (K.others_in && k == 'R'); }
Str as_sent(const Str& code) { auto i = K.sent_as.find(code); return i == K.sent_as.end() ? code : i->second; }
Str my_loc() { return u::get(host::settings, K.key("loc")); }          // the county, state... the station is in now
bool inside_state() {
    StrVec v = parts_of(my_loc());
    return v.empty() ? own_state(u::upper(u::get(host::settings, "my_state"))) : place(v[0]) && kind_inside(place(v[0])->kind);
}
bool sends_number() { return K.serial && !(K.nr_outside && inside_state()); }
bool gives_number(const Str& qth) { auto* p = place(qth); return K.serial && !(K.nr_outside && p && p->kind == 'C'); }
const Category& category() {
    Str k = u::get(host::settings, K.key("cat"));
    for (auto& c : K.categories) if (k == c.key) return c;
    return K.categories[0];
}
bool moving() { return category().moves; }
const Power* power() {
    if (K.powers.empty()) return nullptr;
    Str k = u::get(host::settings, K.key("pwr"));
    for (auto& p : K.powers) if (k == Str(1, p.key)) return &p;
    for (auto& p : K.powers) if (p.key == 'L') return &p;
    return &K.powers[0];
}
Station my_station() {
    Station s;
    s.inside = inside_state();
    s.moving = moving();
    s.category = category().key;
    if (!parts_of(my_loc()).empty()) s.at = parts_of(my_loc())[0];
    if (auto* p = power()) s.power = p->key;
    return s;
}
// where the station was for this contact: a mobile's or rover's contact keeps it, otherwise it is the one in Event settings
Str loc_of(const Row& q) { Str s = u::upper(u::get(q, "stx_string")); return moving() && !s.empty() ? s : my_loc(); }
Str qth_of(const Row& q) { return u::upper(u::trim(u::get(q, "srx_string"))); }
// stations in the state work everyone, the others only stations in the state. A state of the party alone is not enough.
bool workable(const Str& code) {
    auto* p = place(code);
    if (K.regions) return p && (p->kind == 'C' || p->kind == 'R' || (p->kind == 'D' && (inside_state() || K.all_work)));
    if (!p || (p->kind == 'S' && (own_state(code) || has(K.with_county, code)))) return false;
    if (p->kind == 'G') return inside_state() || K.grids_out.empty() || has(K.grids_out, code);
    return p->kind == 'C' || inside_state() || K.all_work;
}
StrVec workable_codes() { StrVec v; for (auto& p : places()) if (workable(p.code)) v.push_back(p.code); return v; }
StrVec own_places(bool in) {
    StrVec v;
    for (auto& p : places()) if (kind_inside(p.kind) == in && !(p.kind == 'S' && (own_state(p.code) || has(K.with_county, p.code)))) v.push_back(p.code);
    return v;
}
bool counts_in(char kind) { return K.count_in.find(kind) != Str::npos; }
bool all_places() { return inside_state() || K.all_work; }   // more than the counties count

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
Str county_code(const Str& state0, const Str& cnty) {
    const Str state = u::upper(state0);
    if (!own_state(state) || cnty.empty() || K.unit == "district" || K.regions) return "";
    for (auto& c : K.counties) if ((c.state ? Str(c.state) : K.state) == state && county_key(c.name) == county_key(cnty)) return c.code;
    return "";
}
Str adif_county(const Str& code) {   // "STCL" -> "MI,Saint Clair", as in the main log
    auto* p = place(code);
    Str n = p->name;
    if (K.unit == "district" || K.regions) return "";   // Hawaii: not counties
    if (p->state == "DC") return "DC," + n;
    return p->state + "," + (u::starts(n, "St. ") ? "Saint " + n.substr(4) : n);
}
// state and county as sent; what the callbook says about another place (a station away from home) is left out
void set_place(Row& q, const Str& code) {
    auto* p = place(code);
    if (!p || p->kind == 'D' || (p->kind == 'R' && !us_entity(code))) return;
    if (p->kind == 'G') { if (!u::starts(u::upper(u::get(q, "gridsquare")), code)) q["gridsquare"] = code; return; }
    if (p->kind == 'S' && !K.states.empty()) return;   // sections
    Str st = p->kind == 'C' ? p->state : p->code == "NF" || p->code == "LB" ? Str("NL") : code, was = u::upper(u::get(q, "state")), cn = u::get(q, "cnty");
    if (K.regions && was == "DC" && st == "MD" && !place("DC")) return;   // counts as Maryland
    bool same = was == st && (p->kind != 'C' || K.regions || cn.empty() || county_code(was, cn) == code);
    if (!same) for (auto k : {"qth", "gridsquare", "cnty", "lat", "lon"}) q[k] = "";
    q["state"] = st;
    if (p->kind == 'C' && !K.regions) q["cnty"] = adif_county(code);
}

bool band_ok(const Str& b) { return std::find(K.bands.begin(), K.bands.end(), b) != K.bands.end(); }
// the name of the mode group, or "" for what the contest does not use
const Group* group_for(const Str& display) {
    Str m = u::upper(u::trim(display));
    for (auto& g : K.groups) if (has(g.modes, m)) return &g;
    return nullptr;
}
Str mode_group(const Str& display) { auto* g = group_for(display); return g ? g->name : Str(); }
Str mode_of(const Row& q) { return adif_to_display_mode(u::get(q, "mode"), u::get(q, "submode")); }
Str group_of(const Row& q) { return mode_group(mode_of(q)); }
Str shown_mode(const Str& mode) {   // as in the Mode box: USB is SSB
    Str m = u::upper(mode);
    if (has(K.modes, m)) return m;
    if (auto* g = group_for(m)) for (auto& x : K.modes) if (has(g->modes, x)) return x;
    return K.modes[0];
}

int64_t epoch(int y, int mo, int d, int h, int mi, int s) {
    u::DT x;
    x.year = y; x.mon = mo; x.day = d; x.hour = h; x.min = mi; x.sec = s;
    return u::to_epoch(x);
}
const char* MONTHS[] = {"", "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
struct Event {
    int year = 0;
    int64_t start = 0, end = 0;
    std::vector<std::pair<int64_t, int64_t>> on;   // first and last second of each part
    Str name() const { return K.log + "-" + std::to_string(year); }
    bool in(int64_t t) const { for (auto& p : on) if (t >= p.first && t <= p.second) return true; return false; }
    Str when() const {
        Str o;
        for (auto& p : on) {
            u::DT a = u::from_epoch(p.first), b = u::from_epoch(p.second + 1);
            if (!o.empty()) o += " and ";
            o += u::fmt("%s %d %02d%02dZ to ", MONTHS[a.mon], a.day, a.hour, a.min);
            if (b.day != a.day && b.hour == 0 && b.min == 0 && p.second + 1 - p.first <= 86400) o += "2400Z";
            else if (b.hour == 0 && b.min == 0) { u::DT l = u::from_epoch(p.second); o += u::fmt("%s %d 2400Z", MONTHS[l.mon], l.day); }
            else o += u::fmt("%s %d %02d%02dZ", MONTHS[b.mon], b.day, b.hour, b.min);
        }
        return o;
    }
};
Event event_at(int year, int month, int week) {   // start 0: that year's date is not known
    Event e;
    e.year = year;
    const int days = month == 2 ? (year % 4 == 0 && (year % 100 != 0 || year % 400 == 0) ? 29 : 28) : month == 4 || month == 6 || month == 9 || month == 11 ? 30 : 31;
    std::vector<int64_t> sat;
    for (int d = 1; d <= days; d++) {
        int64_t t = epoch(year, month, d, 0, 0, 0);
        if ((t / 86400 + 4) % 7 == K.weekday && (week != -2 || d < days)) sat.push_back(t);   // Saturday or the weekday of the rules (1970-01-01 was a Thursday)
    }
    int64_t s = week > 0 ? sat[week - 1] : sat.back();
    if (K.never_first && s == epoch(year, month, 1, 0, 0, 0)) s += 7 * 86400;
    if (!K.dates.empty()) {
        auto d = K.dates.find(year);
        if (d == K.dates.end()) return e;
        s = epoch(year, d->second / 100, d->second % 100, 0, 0, 0);
    }
    for (auto& p : K.periods) e.on.push_back({s + (int64_t)(p.start * 3600), s + (int64_t)((p.start + p.hours) * 3600) - 1});
    e.start = e.on.front().first;
    e.end = e.on.back().second;
    return e;
}
int64_t day_of(int date) { return epoch(date / 10000, date / 100 % 100, date % 100, 0, 0, 0); }   // 20270101
int date_of(int64_t t) { u::DT d = u::from_epoch(t); return d.year * 10000 + d.mon * 100 + d.day; }
Str dashed(int date) { return u::fmt("%04d-%02d-%02d", date / 10000, date / 100 % 100, date % 100); }
int g_session = 0;   // weekly contests: another session than the current one, chosen in Event settings; not kept
Event session_at(int date) {   // its date takes the place of the year
    Event e;
    e.year = date;
    for (auto& p : K.periods) e.on.push_back({day_of(date) + (int64_t)(p.start * 3600), day_of(date) + (int64_t)((p.start + p.hours) * 3600) - 1});
    e.start = e.on.front().first;
    e.end = e.on.back().second;
    return e;
}
int next_session(int64_t after) {   // the first that ends after this time
    const int64_t first = day_of(K.weekly), week = 7 * 86400;
    int64_t t = first + std::max((int64_t)0, (after - first) / week - 1) * week;
    while (session_at(date_of(t)).end < after) t += week;
    return date_of(t);
}
Event event_for(int year) { if (K.weekly) return session_at(year); return event_at(year, K.month, K.week); }
Str due(const Event& e) {
    u::DT d = u::from_epoch(e.end + (K.due_hour ? 1 : 0) + (int64_t)K.days * 86400);
    Str t = u::fmt("%s %d", MONTHS[d.mon], d.day);
    return K.due_hour ? t + u::fmt(" %02d%02dZ", d.hour, d.min) : t;
}
int default_year() {   // this year's event until its logs are in, then next year's
    int64_t now = u::to_epoch(u::utc_now());
    if (K.weekly) return next_session(now - 2 * 86400);   // stays for two days, to report the score
    int y = u::utc_now().year;
    if (!K.dates.empty()) {   // only the years announced
        for (auto& [year, day] : K.dates) if (now <= event_for(year).end + (int64_t)(K.days + 7) * 86400) return year;
        return K.dates.rbegin()->first;
    }
    return now <= event_for(y).end + (int64_t)(K.days + 7) * 86400 ? y : y + 1;
}
// contests with several events a year: which one the window is for
int g_meeting = 0, g_meeting_year = 0;   // year 0: not chosen since the program started
void use_meeting(int i) {
    const Meeting& m = K.meetings[i];
    static const Str log = K.log;
    g_meeting = i;
    K.month = m.month; K.week = m.week; K.id = m.id;
    if (!m.bands.empty()) K.bands = m.bands;
    if (!m.group.modes.empty()) { K.groups = {m.group}; K.modes = {m.group.modes[0]}; }
    K.log = log + "-" + m.key;
}
Str meeting_id(int year, int i) { return std::to_string(year) + " " + K.meetings[i].key; }
Str meeting_text(int year, int i) {
    const Meeting& m = K.meetings[i];
    u::DT d = u::from_epoch(event_at(year, m.month, m.week).start);
    return std::to_string(year) + " " + m.name + " - " + MONTHS[d.mon] + " " + std::to_string(d.day);
}
// the one chosen; until then the one in the settings, or the next when its logs are in
void choose_meeting() {
    if (K.meetings.empty()) return;
    if (!g_meeting_year) {
        const int64_t now = u::to_epoch(u::utc_now());
        const Str saved = u::get(host::settings, K.key("event"));
        int64_t best = 0;
        for (int y = u::utc_now().year; y <= u::utc_now().year + 1; y++)
            for (int i = 0; i < (int)K.meetings.size(); i++) {
                Event e = event_at(y, K.meetings[i].month, K.meetings[i].week);
                if (now > e.end + (int64_t)K.days * 86400) continue;
                const bool is_saved = saved == meeting_id(y, i);
                if (!is_saved && best && e.start >= best) continue;
                best = is_saved ? 1 : e.start;   // nothing is before 1
                g_meeting = i; g_meeting_year = y;
            }
    }
    use_meeting(g_meeting);
}
Str event_title(int year) { if (K.weekly) return K.title + " " + dashed(year); return K.title + " " + std::to_string(year) + (K.meetings.empty() ? Str() : Str(" ") + K.meetings[g_meeting].name); }
int64_t qso_time(const Row& q) {
    Str d = u::get(q, "qso_date"), t = u::get(q, "time_on") + "000000";
    if (d.size() != 8) return 0;
    return epoch(std::stoi(d.substr(0, 4)), std::stoi(d.substr(4, 2)), std::stoi(d.substr(6, 2)), std::stoi(t.substr(0, 2)),
                 std::stoi(t.substr(2, 2)), std::stoi(t.substr(4, 2)));
}

Str cab_freq(const Row& q) {   // kHz; above 30 MHz the band
    static const std::map<Str, Str> vhf = {{"6m", "50"}, {"2m", "144"}, {"1.25m", "222"}, {"70cm", "432"}, {"33cm", "902"}, {"23cm", "1.2G"}};
    auto v = vhf.find(u::get(q, "band"));
    if (v != vhf.end() && !K.vhf_khz) return v->second;
    auto f = u::to_double(u::get(q, "freq"));
    if (f) return std::to_string((long long)(*f * 1000 + 0.5));
    for (auto& b : BANDS) if (b.name == u::get(q, "band")) return std::to_string((long long)(b.lo * 1000));
    return "0";
}

// ---------------------------------------------------------------- the county map and the checklist
typedef std::vector<Gdiplus::PointF> Ring;
struct Area { Str code; std::vector<Ring> rings; Gdiplus::PointF label{0, 0}; double lat = 0, lon = 0, wide = 0, size = 0; };
struct Geo { std::vector<Area> areas; Gdiplus::RectF frame{0, 0, 0, 0}; double x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9, wide = 0.35; };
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
    std::vector<double> widths;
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
            if (ar > 0 && ar == best) {
                double l = 1e9, m = -1e9;
                for (auto& p : r) { l = std::min(l, (double)p.X); m = std::max(m, (double)p.X); }
                a.wide = m - l;
            }
            if (ar > 0) a.rings.push_back(std::move(r));
        }
        a.size = best;
        widths.push_back(a.wide);
        g.areas.push_back(std::move(a));
    }
    std::stable_sort(g.areas.begin(), g.areas.end(), [](const Area& a, const Area& b) { return a.size > b.size; });
    std::sort(widths.begin(), widths.end());
    g.wide = 0.7 * widths[widths.size() / 2];   // room for a name in a county of middling width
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
        REAL fs = (REAL)std::min(14.0, G.wide * s_ / (0.78 * (double)G.areas[0].code.size()));
        if (fs < 6.5) return;
        g.SetTextRenderingHint(TextRenderingHintAntiAlias);   // the narrow counties need exact widths
        Font font(L"Segoe UI", fs, FontStyleBold, UnitPixel);
        StringFormat sf(StringFormatFlagsNoWrap | StringFormatFlagsNoClip);
        sf.SetAlignment(StringAlignmentCenter);
        sf.SetLineAlignment(StringAlignmentCenter);
        std::vector<RectF> used;   // in a crowd of small counties the larger ones get their names; a click shows the others
        for (auto& a : G.areas) {
            std::wstring t = u::W(a.code);
            const REAL tw = fs * 0.66f * (REAL)t.size(), cx = (REAL)(ox_ + a.label.X * s_), cy = (REAL)(oy_ - a.label.Y * s_);
            const RectF box(cx - tw / 2, cy - fs * 0.42f, tw, fs * 0.84f);
            if (std::any_of(used.begin(), used.end(), [&](const RectF& r) { return r.IntersectsWith(box); })) continue;
            used.push_back(box);
            g.DrawString(t.c_str(), -1, &font, PointF((REAL)(ox_ + a.label.X * s_), (REAL)(oy_ - a.label.Y * s_)), &sf, &ink);
        }
    }
    Str hit(int x, int y) override {
        if (s_ <= 0) return "";
        double mx = (x - ox_) / s_, my = (oy_ - y) / s_;
        const auto& areas = geo().areas;
        for (auto it = areas.rbegin(); it != areas.rend(); ++it)
            for (auto& r : it->rings) {
                bool in = false;
                for (size_t i = 0, j = r.size() - 1; i < r.size(); j = i++)
                    if ((r[i].Y > my) != (r[j].Y > my) && mx < (r[j].X - r[i].X) * (my - r[i].Y) / (r[j].Y - r[i].Y) + r[i].X) in = !in;
                if (in) return it->code;
            }
        return "";
    }
private:
    double s_ = 0, ox_ = 0, oy_ = 0;
};

class CheckList : public sectmap::Canvas {
public:
    bool compact = false;
    int top = 0;            // scrolled so far; a long list has a scroll bar
    void scroll(int y) {
        RECT r;
        GetClientRect(hwnd, &r);
        const int full = height_for(r.right), page = r.bottom;
        y = std::max(0, std::min(y, full - page));
        SCROLLINFO si{sizeof si, SIF_RANGE | SIF_PAGE | SIF_POS, 0, full - 1, (UINT)page, y, 0};
        SetScrollInfo(hwnd, SB_VERT, &si, TRUE);
        if (y != top) { top = y; InvalidateRect(hwnd, nullptr, FALSE); }
    }
    bool message(UINT m, WPARAM wp, LPARAM) override {
        if (m == WM_SIZE) { scroll(top); return false; }
        if (m == WM_MOUSEWHEEL) { scroll(top - GET_WHEEL_DELTA_WPARAM(wp) * S(60) / WHEEL_DELTA); return true; }
        if (m != WM_VSCROLL) return false;
        SCROLLINFO si{sizeof si, SIF_ALL, 0, 0, 0, 0, 0};
        GetScrollInfo(hwnd, SB_VERT, &si);
        switch (LOWORD(wp)) {
            case SB_LINEUP: scroll(top - S(20)); break;
            case SB_LINEDOWN: scroll(top + S(20)); break;
            case SB_PAGEUP: scroll(top - (int)si.nPage); break;
            case SB_PAGEDOWN: scroll(top + (int)si.nPage); break;
            case SB_THUMBTRACK: case SB_THUMBPOSITION: scroll(si.nTrackPos); break;
        }
        return true;
    }
    int height_for(int w) { int lines = 0; for (auto& [t, c] : groups()) lines += ((int)c.size() + per(w) - 1) / per(w); return lines * S(bh() + gap()) + S(4); }
    void paint(void* gp, int w, int) override {
        using namespace Gdiplus;
        Graphics& g = *(Graphics*)gp;
        g.Clear(rgb(ui::theme.bg));
        boxes_.clear();
        int y = S(2) - top;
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
    static int extra() { return strlen(K.counties[0].code) > 3 && K.counties[0].code[3] && K.counties[0].code[4] ? 7 : 0; }   // five letters
    int bw() const { return (compact ? 34 : 41) + extra(); }
    int bh() const { return compact ? 15 : 17; }
    int gap() const { return compact ? 2 : 3; }
    int per(int w) const { return std::max(1, (w - S(LBL)) / S(bw() + gap())); }
    static const std::vector<std::pair<Str, StrVec>>& groups() {   // what counts as a multiplier for this station
        static std::vector<std::pair<Str, StrVec>> v;
        static int made = -1;
        const bool all = all_places();
        if (made == (int)all) return v;
        made = (int)all;
        v.clear();
        std::map<Str, StrVec> own;   // counties by state
        StrVec st, pr, ot;
        for (auto& p : places()) {
            if (K.regions) {
                if (p.kind == 'C') { auto& pv = default_provinces(); (std::any_of(pv.begin(), pv.end(), [&](const PlaceName& x) { return x.code == p.code; }) || p.code == "NF" || p.code == "LB" ? pr : st).push_back(p.code); }
                else if (p.kind == 'R' && counts_in('R')) ot.push_back(p.code);
                continue;
            }
            if (p.kind == 'C') { if (!all || counts_in('C')) own[p.state].push_back(p.code); }
            else if (!all || has(K.no_mult, p.code)) continue;
            else if (p.kind == 'S' && counts_in('S') && (K.own_state || !own_state(p.code)) && !(K.dc_is_md && p.code == "DC")) st.push_back(p.code);
            else if (p.kind == 'P' && counts_in('P')) pr.push_back(p.code);
            else if (p.kind == 'R' && counts_in('R')) ot.push_back(p.code);
        }
        if (K.regions) {
            if (!st.empty()) v.push_back({"States", st});
            if (!pr.empty()) v.push_back({"Canada", pr});
            if (!ot.empty()) v.push_back({"Others", ot});
            return v;
        }
        if (own_states().size() < 3 && !own.empty()) {   // one list (Maryland and DC)
            StrVec c;
            for (auto& p : places()) if (p.kind == 'C') c.push_back(p.code);
            v.push_back({K.units.size() <= 9 ? (char)toupper(K.units[0]) + K.units.substr(1) : K.units.substr(0, 8) == "counties" ? Str("Counties") : Str("Places"), c});
        } else for (auto& [s, c] : own) v.push_back({s, c});
        if (!st.empty()) v.push_back({K.states.empty() ? "States" : "Sections", st});
        for (auto& x : ot) pr.push_back(x);
        const bool dx = all && K.dx;
        if (dx) pr.push_back("DX");
        if (!pr.empty()) v.push_back({dx ? "VE / DX" : "Canada", pr});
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
        if (p && p->kind != 'D' && (p->kind != 'R' || us_entity(p->code)) && p->kind != 'G' && u::get(q, "gridsquare").empty() && u::get(q, "lat").empty()) {
            if (!mid.count(p->code)) {
                std::pair<double, double> c{0, 0};
                if (p->kind == 'C' && !K.regions) { for (auto& a : geo().areas) if (a.code == p->code) c = {a.lat, a.lon}; }
                else {
                    double best = 0;
                    for (auto& ring : map_feature_rings(p->code == "QC" ? "Qu\u00e9bec" : p->code == "NF" || p->code == "LB" ? "Newfoundland and Labrador" : p->name)) {   // as the map spells it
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
    if (K.regions) return "QTH is " + K.qth_text + ".";
    const Str eg = K.counties[K.counties.size() / 2].code, what = K.state_name + " " + K.unit;
    if (all_places()) return "QTH is their " + what + " (for example " + eg + "), " + (K.states.empty() ? "state, province" : "ARRL or RAC section") + ", or DX" +
                             (K.grid_modes.empty() ? Str(".") : ", or on " + u::join(K.grid_modes, " and ") + " a grid square.");
    return "QTH is their " + what + ", for example " + eg + (K.grid_modes.empty() ? Str() : ", or on " + u::join(K.grid_modes, " and ") + " their grid square") +
           ". Stations outside " + K.state_name + " work only " + K.state_name + " stations.";
}
Str bad_qth(const Str& q) {   // why it is refused, for the bar
    for (auto& x : parts_of(q)) {
        if (workable(x)) continue;
        if (K.regions) return x + " is not on the list: " + K.qth_text;
        if ((own_state(x) || has(K.with_county, x)) && !is_county(x)) return x + " alone is not enough: which " + K.unit + "?";
        if (place(x)) return x + ": outside " + K.state_name + " you can work only " + K.state_name + " stations";
        return x + " is not on the " + K.brief + " list";
    }
    return "At most " + std::to_string(K.line_max) + (K.line_max == 1 ? " " + K.unit : " " + K.units) + " in one contact";
}
bool good_qth(const Str& q) {   // one place, or several counties of a county line
    StrVec v = parts_of(q);
    if (v.empty() || (int)v.size() > std::max(1, K.line_max)) return false;
    for (auto& x : v) if (!workable(x) || (v.size() > 1 && !is_county(x))) return false;
    return true;
}
Str prefix_of(const Str& call) { Str p = u::upper(u::get(host::country(call), "prefix")); p = p.substr(0, p.find('/')); return p.empty() ? Str("DX") : p; }
Str shown_qth(const Row& q) { const Str at = qth_of(q); return K.prefix_sent && at == "DX" ? prefix_of(u::upper(u::get(q, "call"))) : at; }
Str country_of(const Row& q) {   // for contacts with DX
    Str c = u::get(q, "country");
    if (c.empty()) c = u::get(host::country(u::upper(u::get(q, "call"))), "country");
    if (c.empty()) { for (char ch : base_call(u::upper(u::get(q, "call")))) { if (isdigit((unsigned char)ch) && !c.empty()) break; c += ch; } }
    return c;
}
// what was typed, as on the list: MRN is INMRN, a prefix sent by a DX station is DX
Str as_listed(const Str& call, const Str& typed) {
    StrVec v = parts_of(u::upper(u::trim(typed)));
    if (K.regions && v.size() == 1 && call.size() >= 3) {
        const Str at = K.from_call ? K.from_call(call) : Str();   // HI from HI8A is not Hawaii
        if (auto a = K.also.find(v[0]); a != K.also.end() && (!place(v[0]) || (K.regions && !workable(v[0])))) return is_county(at) ? at : a->second;
        if (!at.empty() && (v[0] == as_sent(at) || v[0] == u::upper(u::get(host::country(call), "prefix")))) return at;
        if (K.nr_outside && place(v[0]) && place(v[0])->kind == 'S') return "DX";
    }
    for (auto& x : v) {
        if (place(x)) continue;
        if (!K.short_code.empty() && place(K.short_code + x)) x = K.short_code + x;
        else if (all_places() && call.size() >= 3 && v.size() == 1 && x == u::upper(u::get(host::country(call), "prefix"))) x = "DX";
    }
    return u::join(v, "/");
}
// "" when the contact can be logged, otherwise what to fix
Str contact_problem(const Str& call, const Str& qth, const Str& band, const Str& f, const Str& mode, const Str& mine) {
    if (!call_valid(call)) return "Enter the station's callsign.";
    if (call == mine) return "That is your own callsign.";
    if (!good_qth(qth)) return qth_help();
    if (!band_ok(band)) return K.title + " uses " + u::join(K.bands, ", ") + ".";
    if (!f.empty() && freq_to_band(f) != band) return "The frequency is not in the " + band + " band.";
    if (mode_group(mode).empty()) return "The modes are " + u::join(K.modes, ", ") + ".";
    if (auto* p = place(qth)) if (p->kind == 'G' && !has(K.grid_modes, u::upper(mode))) return "QTH: a grid square is sent only on " + u::join(K.grid_modes, " and ") + ".";
    return "";
}

// ---------------------------------------------------------------- score
struct Score {
    std::map<Str, int> qsos;              // by mode group
    std::map<Str, int> per;               // multipliers by mode group, when they count again on each mode
    std::map<char, int> kinds;            // multipliers by kind; X: anything else
    int practice = 0, mults = 0, late = 0;   // late: after the operating time
    double pts = 0, factor = 1, bonus = 0;
    std::map<Str, int> weighted;          // "School" -> how many
    Extras more, bonuses;                 // extra multipliers and bonus points
    long long claimed = 0;
    int all() const { int n = 0; for (auto& x : qsos) n += x.second; return n; }
};
struct Tally { Score s; std::map<long long, Str> pts, mult; std::set<Str> have; Str note; };   // for the list, by contact id
char per_what(bool in) { return in || K.all_work ? K.per_in : K.per_out; }
// the multipliers a contact brings: a place code, a country or something of the party's own, and where it counts again
StrVec mult_keys(const Contact& c, const Station& st) {
    StrVec v;
    auto put = [&](const Str& code) { if (!has(K.no_mult, code)) v.push_back(code); };
    if (!st.inside && !K.all_work) { if (kind_inside(c.kind)) put(c.qth); }
    else if (c.kind == 'C') {
        if (counts_in('C')) put(c.qth);
        if (K.own_state && counts_in('S')) put(place(c.qth)->state);
        for (auto& x : K.with_county) put(x);
    } else if (c.kind == 'D') {
        if (K.dx == 1) put("DX");
        if (K.dx == 2) put("country:" + c.country);
    } else if (c.kind != 'G' && counts_in(c.kind)) put(K.dc_is_md && c.qth == "DC" ? Str("MD") : c.qth);
    if (K.mults) K.mults(c, st, v);
    const char how = per_what(st.inside);
    const Str again = how == 'M' ? "|" + c.group : how == 'B' ? "|" + c.band : how == 'X' ? "|" + c.band + " " + c.group : Str();
    for (auto& x : v) if (x.find('|') == Str::npos) x += again;
    return v;
}
Str mult_name(const Str& key) {   // "MACO|CW" -> "Macomb on CW"
    size_t bar = key.find('|');
    Str code = key.substr(0, bar);
    auto* p = place(code);
    if (K.weight && K.weight(key) != 1) return u::lower(code.substr(0, code.find(':'))) + " " + code.substr(code.find(':') + 1) + " (x" + std::to_string(K.weight(key)) + ")";
    Str n = p ? p->name : code.substr(code.find(':') == Str::npos ? 0 : code.find(':') + 1);
    return bar == Str::npos || bar + 1 == key.size() ? n : n + " on " + key.substr(bar + 1);
}
Contact contact_of(const Row& q) {
    Contact c;
    c.call = u::upper(u::get(q, "call"));
    c.qth = qth_of(q);
    c.mine = loc_of(q);
    c.band = u::get(q, "band");
    c.mode = mode_of(q);
    c.group = mode_group(c.mode);
    if (auto* p = place(c.qth)) c.kind = p->kind;
    if (c.kind == 'D') c.country = country_of(q);
    c.cls = u::upper(u::get(q, "class"));
    c.when = qso_time(q);
    return c;
}
// what is scored by itself and then added: each county of a mobile, or a part the party makes; usually ""
Str part_of(const Contact& c, const Station& st) { return K.by_county && st.inside && st.moving ? c.mine : K.part ? K.part(c) : Str(); }
Tally tally(const std::vector<Row>& rows, const Event& ev) {
    Tally t;
    const Station st = my_station();
    std::vector<const Row*> v;
    for (auto& q : rows) v.push_back(&q);
    std::stable_sort(v.begin(), v.end(), [](const Row* a, const Row* b) { return qso_time(*a) < qso_time(*b); });
    std::set<Str> seen, dx;
    Contacts good;
    Limit limit;
    if (K.limit) {
        std::vector<int64_t> times;
        for (auto* p : v) if (ev.in(qso_time(*p))) times.push_back(qso_time(*p));
        limit = K.limit(times, st);
        t.note = limit.note;
    }
    std::map<Str, std::pair<double, int>> part;   // points and multipliers of each county, when they are scored apart
    for (auto* p : v) {
        const Row& q = *p;
        long long id = u::to_int(u::get(q, "id")).value_or(0);
        if (!ev.in(qso_time(q))) { t.s.practice++; t.pts[id] = "practice"; continue; }
        if (qso_time(q) > limit.last) { t.s.late++; t.pts[id] = "late 0"; continue; }
        Contact c = contact_of(q);
        if (c.group.empty() || !workable(c.qth) || !band_ok(c.band)) { t.pts[id] = "0"; continue; }
        // a station counts once per band and mode, again from each county (theirs or yours)
        if (!seen.insert(c.call + "|" + c.band + "|" + c.group + (K.once ? Str() : "|" + c.qth + "|" + c.mine)).second) { t.pts[id] = "dupe 0"; continue; }
        double pts = 0;
        for (auto& g : K.groups) if (g.name == c.group) pts = g.points;
        if (K.points) pts = K.points(c, st, pts);
        t.s.qsos[c.group]++;
        t.s.pts += pts;
        t.pts[id] = u::fmt("%g", pts);
        const Str label = part_of(c, st);
        auto& here = part[label];
        here.first += pts;
        for (auto& k : mult_keys(c, st)) {
            const Str key = label.empty() ? k : label + ">" + k;
            if (t.have.count(key) || (K.max_in && st.inside && here.second >= K.max_in)) continue;
            if (K.dx_max && u::starts(k, "country:")) {
                if ((int)dx.size() >= K.dx_max && !dx.count(k)) continue;
                dx.insert(k);
            }
            t.have.insert(key);
            t.mult[id] = "new";
            const int w = K.weight ? K.weight(k) : 1;
            t.s.mults += w;
            here.second += w;
            if (w != 1) { t.s.weighted[k.substr(0, k.find(':'))]++; continue; }
            if (per_what(st.inside) == 'M') t.s.per[c.group]++;
            auto* pl = place(k.substr(0, k.find('|')));
            t.s.kinds[pl ? pl->kind : u::starts(k, "country:") ? 'D' : 'X']++;
        }
        good.push_back(std::move(c));
    }
    if (K.note) t.note += K.note(good);   // after the one of the limit
    if (K.more_mults) K.more_mults(good, st, t.s.more);
    for (auto& x : t.s.more) { t.s.mults += (int)x.points; part[Str()].second += (int)x.points; }
    if (K.bonus) K.bonus(good, st, t.s.bonuses);
    for (auto& x : t.s.bonuses) t.s.bonus += x.points;
    if (auto* p = power()) t.s.factor *= p->factor;
    t.s.factor *= category().factor;
    double sum = 0;
    for (auto& [k, x] : part) sum += x.second || !K.points_alone ? x.first * x.second : x.first;
    t.s.claimed = (long long)(sum * t.s.factor + t.s.bonus + 0.5);
    return t;
}

Str my_call() {
    const Settings& s = host::settings;
    Str c = u::upper(u::trim(u::get(s, K.key("call"))));
    return c.empty() ? u::upper(u::trim(u::get(s, "station_callsign"))) : c;
}

int g_next = -1;   // the meeting just chosen: the window opens again for it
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
        if (!K.meetings.empty()) {
            StrVec v;
            for (int i = g_meeting_year - 1; i <= std::max(g_meeting_year, u::utc_now().year) + 1; i++)
                for (int m = 0; m < (int)K.meetings.size(); m++) { v.push_back(meeting_text(i, m)); events_.push_back({i, m}); }
            year_ = combo(v, false, meeting_text(g_meeting_year, g_meeting));
            row("Event", year_, S(300), "each event has its own log");
        } else if (K.weekly) {
            const int now = g_session ? g_session : y;
            StrVec v;
            for (int i = 4; i > -30; i--) {
                const int64_t t = day_of(y) + (int64_t)i * 7 * 86400;
                if (t >= day_of(K.weekly)) v.push_back(dashed(date_of(t)));
            }
            year_ = combo(v, false, dashed(now));
            row("Session (UTC date)", year_, edit_w(11) + S(18), "each week has its own log; the next one is chosen for you");
        } else {
            StrVec v = {std::to_string(y - 1), std::to_string(y), std::to_string(y + 1)};
            if (!K.dates.empty()) { v.clear(); for (auto& d : K.dates) v.push_back(std::to_string(d.first)); }
            Str now = u::get(s, K.key("year"), std::to_string(y));
            if (!K.dates.empty() && !has(v, now)) now = std::to_string(y);
            year_ = combo(v, false, now);
            row("Event year", year_, edit_w(6) + S(18), "each year has its own " + K.title + " log");
        }
        call_ = edit(my_call());
        row("Callsign used", call_, edit_w(12), "the call you use for the event (yours or the club's)");
        bool in = inside_state();
        side_ = combo({"in " + K.state_name, "outside " + K.state_name}, false, (in ? "in " : "outside ") + K.state_name, [this]() { fill_places(); });
        row("Your station is", side_, std::max(edit_w(18), text_w("outside " + K.state_name) + S(12)) + S(18));
        loc_ = combo({}, false, "", [this]() { fill_sections(); });
        row("Your QTH", loc_, S(300), "sent in your exchange");
        if (K.sections) {
            sect_ = combo({}, false);
            row("ARRL/RAC section", sect_, S(300), "for the log file; not sent");
        }
        if (K.name) {
            Str n = u::upper(u::trim(u::get(s, "my_name")));
            name_ = edit(u::get(s, K.key("name"), n.substr(0, n.find(' '))), ES_UPPERCASE);
            row("Your name", name_, edit_w(12), "sent in your exchange");
        }
        fill_places();
        StrVec cats;
        for (auto& c : K.categories) cats.push_back(c.text);
        cat_ = combo(cats, false, category().text);
        row("Category", cat_, S(300));
        if (!K.powers.empty()) {
            StrVec pw;
            for (auto& p : K.powers) pw.push_back(p.text);
            pwr_ = combo(pw, false, power()->text);
            row("Power", pwr_, S(300));
        }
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
    std::vector<std::pair<int, int>> events_;   // in the Event box: year and meeting
    HWND year_, call_, side_, loc_, sect_ = nullptr, name_ = nullptr, cat_, pwr_ = nullptr, club_, ops_, soap_, ini_;
    bool in_state() { return u::starts(combo_text(side_), "in "); }
    void fill_places() {
        StrVec mine = parts_of(my_loc());
        Str st = u::upper(u::get(host::settings, "my_state")), now = mine.empty() ? Str() : mine[0];
        if (now.empty() && !in_state()) now = st;
        StrVec v;
        Str pick;
        for (auto& c : own_places(in_state())) { v.push_back(c + " - " + place(c)->name); if (c == now) pick = v.back(); }
        set_combo_values(loc_, v);
        if (!pick.empty()) set_combo(loc_, pick);
        else SendMessageW(loc_, CB_SETCURSEL, (WPARAM)-1, 0);
        fill_sections();
    }
    void fill_sections() {
        if (!sect_) return;
        const Str loc = combo_text(loc_), at = loc.substr(0, loc.find(' ')), saved = u::get(host::settings, K.key("sect"));
        StrVec v;
        Str pick;
        if (place(at)) for (auto& x : K.sections(at)) { v.push_back(x + " - " + (x == "DX" ? place(x)->name : sectmap::name(x))); if (x == saved) pick = v.back(); }
        if (v.size() == 1) pick = v[0];
        set_combo_values(sect_, v);
        if (!pick.empty()) set_combo(sect_, pick);
        else SendMessageW(sect_, CB_SETCURSEL, (WPARAM)-1, 0);
    }
    void save() {
        Str call = u::upper(u::trim(text(call_))), ini = u::upper(u::trim(text(ini_))), loc = combo_text(loc_), cat;
        if (!call_valid(call)) { warn(this, "Enter the callsign used for the event."); return; }
        loc = loc.substr(0, loc.find(' '));
        if (!place(loc)) { warn(this, in_state() ? "Choose your " + K.unit + "." : K.states.empty() ? Str("Choose your state or province, or DX.") : Str("Choose your section, or DX.")); return; }
        StrVec was = parts_of(my_loc());
        if (!was.empty() && was[0] == loc) loc = my_loc();   // still on the county line
        Str sect = sect_ ? combo_text(sect_) : Str();
        sect = sect.substr(0, sect.find(' '));
        if (sect_ && sect.empty()) { warn(this, "Choose your ARRL/RAC section."); return; }
        if (name_ && u::trim(text(name_)).empty()) { warn(this, "Enter the name you send."); return; }
        for (char ch : ini) if (!isalnum((unsigned char)ch)) { warn(this, "Operator initials: letters or digits, for example DMP."); return; }
        for (auto& c : K.categories) if (combo_text(cat_) == c.text) cat = c.key;
        Settings v = {{K.key("year"), combo_text(year_)},
                    {K.key("call"), call == u::upper(u::trim(u::get(host::settings, "station_callsign"))) ? Str() : call},
                    {K.key("loc"), loc},
                    {K.key("cat"), cat},
                    {K.key("club"), u::trim(text(club_))},
                    {K.key("ops"), u::upper(u::trim(text(ops_)))},
                    {K.key("soapbox"), u::trim(text(soap_))},
                    {"op_initials", ini}};
        if (name_) v[K.key("name")] = u::upper(u::trim(text(name_)));
        if (sect_) v[K.key("sect")] = sect;
        if (K.weekly) {
            v.erase(K.key("year"));
            const int is = (int)u::to_int(u::replace_all(combo_text(year_), "-", "")).value_or(0);
            g_session = is == default_year() ? 0 : is;
        }
        if (!events_.empty()) {
            int i = (int)SendMessageW(year_, CB_GETCURSEL, 0, 0);
            if (i < 0) i = 0;
            v.erase(K.key("year"));
            v[K.key("event")] = meeting_id(events_[i].first, events_[i].second);
            g_meeting_year = events_[i].first;
            g_next = events_[i].second;
        }
        if (pwr_) for (auto& p : K.powers) if (combo_text(pwr_) == p.text) v[K.key("pwr")] = Str(1, p.key);
        host::save(v);
        auto d = done_;
        close();
        if (d) d();
    }
};

bool county_state(const Str& code) { for (auto& s : default_states()) if (s.code == code) return true; return false; }   // not a province
const Str TX = "Transmitter ";   // in My Rig: the 0 or 1 of the log file
Str tx_of(const Row& q) { return u::get(q, "my_rig") == TX + "1" ? "1" : "0"; }
Str dupe_rule() {
    if (K.once) return K.groups.size() == 1 ? "A station counts once on each band." : "A station counts once per band and mode.";
    return "A station counts once per band and mode, and again after moving to another " + K.unit + ".";
}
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
        if (!K.classes.empty()) {
            cls_ = combo(K.classes, false, u::get(q_, "class"));
            row("Class", cls_, edit_w(4) + S(18));
        }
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
        mode_ = combo(K.modes, false, shown_mode(mode_of(q_)));
        row("Mode", mode_, edit_w(8) + S(18));
        if (K.rst) {
            rsts_ = edit(u::get(q_, "rst_sent"));
            row("RST sent", rsts_, edit_w(5));
            rstr_ = edit(u::get(q_, "rst_rcvd"));
            row("RST rcvd", rstr_, edit_w(5));
        }
        if (sends_number()) {
            nrs_ = edit(u::get(q_, "stx"), ES_NUMBER);
            row("Number sent", nrs_, edit_w(6));
        }
        if (K.serial) {
            nrr_ = edit(u::get(q_, "srx"), ES_NUMBER);
            row("Number rcvd", nrr_, edit_w(6));
        }
        if (K.name) {
            name_ = edit(u::get(q_, "name"), ES_UPPERCASE);
            row("Name", name_, edit_w(14));
        }
        if (two_radios()) {
            tx_ = combo({"0", "1"}, false, tx_of(q_));
            row("Transmitter", tx_, edit_w(4) + S(18));
        }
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
    HWND date_, time_, call_, qth_, mine_ = nullptr, tx_ = nullptr, cls_ = nullptr, band_, freq_, mode_, rsts_ = nullptr, rstr_ = nullptr, nrs_ = nullptr, nrr_ = nullptr, name_ = nullptr, pwr_, op_, notes_;
    void save() {
        Str d = parse_date(text(date_)), t = parse_time(text(time_));
        Str call = u::upper(u::trim(text(call_))), qth = as_listed(call, combo_text(qth_));
        Str band = combo_text(band_), mode = u::upper(u::trim(combo_text(mode_))), f = u::trim(text(freq_));
        if (d.empty()) { warn(this, "Date: for example 2027-04-17."); SetFocus(date_); return; }
        if (t.empty()) { warn(this, "Time: UTC, for example 16:05."); SetFocus(time_); return; }
        Str p = contact_problem(call, qth, band, f, mode, my_call());
        if (p.empty() && parts_of(qth).size() > 1) p = "One " + K.unit + " in each contact of the list.";
        if (!p.empty()) { warn(this, p); return; }
        for (char ch : u::trim(text(op_))) if (!isalnum((unsigned char)ch)) { warn(this, "Operator initials: letters or digits."); return; }
        auto mp = mode_to_adif(mode);
        Row v = {{"qso_date", d}, {"time_on", t}, {"call", call}, {"srx_string", qth},
                 {"band", band}, {"freq", f}, {"mode", mp.mode}, {"submode", mp.submode}, {"tx_pwr", u::trim(text(pwr_))}, {"n3fjp_initials", u::upper(u::trim(text(op_)))},
                 {"notes", u::trim(text(notes_))}};
        if (rsts_) { v["rst_sent"] = u::trim(text(rsts_)); v["rst_rcvd"] = u::trim(text(rstr_)); }
        if (tx_) v["my_rig"] = TX + combo_text(tx_);
        if (cls_) v["class"] = combo_text(cls_);
        if (nrs_) v["stx"] = u::trim(text(nrs_));
        if (nrr_) v["srx"] = gives_number(qth) ? u::trim(text(nrr_)) : Str();
        if (name_) v["name"] = u::trim(text(name_));
        if (mine_) { v["stx_string"] = combo_text(mine_); if (is_county(v["stx_string"])) v["my_cnty"] = adif_county(v["stx_string"]); }
        Row x = q_;
        for (auto& [k, val] : v) x[k] = val;
        if (qth != qth_of(q_)) {
            set_place(x, qth);
            for (auto k : {"state", "cnty", "qth", "gridsquare", "lat", "lon"}) if (u::get(x, k) != u::get(q_, k)) v[k] = u::get(x, k);
        }
        Str dup = dupe_(id_, x);
        if (!dup.empty()) { warn(this, dup + ".\n\n" + dupe_rule()); return; }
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
void open_window(bool again = false);   // again: the same session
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
        if (!K.classes.empty()) {
            cls_ = combo(K.classes, false, "", [this]() { check_dupe(); });
            SendMessageW(cls_, CB_SETCURSEL, (WPARAM)-1, 0);
            field("Class", cls_, edit_w(3) + S(18));
        }
        codes_ = workable_codes();
        qth_ = combo(codes_, true);
        const int code_w = edit_w(K.line_max > 1 ? 9 : 6) + S(18);
        const Str unit = Str(1, (char)toupper(K.unit[0])) + K.unit.substr(1);
        field(all_places() ? "QTH" : unit.size() > 8 ? Str("QTH") : unit, qth_, code_w);
        if (K.name) { name_ = edit("", ES_UPPERCASE); field("Name", name_, edit_w(9)); }
        if (K.serial) { nrr_ = edit("", ES_NUMBER); field("Nr rcvd", nrr_, edit_w(5)); }
        band_ = combo(K.bands, false, "20m", [this]() { band_picked(); });
        field("Band", band_, edit_w(6) + S(18));
        freq_ = edit("");
        field("Freq (MHz)", freq_, edit_w(9));
        mode_ = combo(K.modes, false, K.modes[0], [this]() { mode_picked(); });
        field("Mode", mode_, edit_w(K.modes.size() > 2 ? 6 : 5) + S(18));
        if (K.rst) {
            rsts_ = edit(default_rst(K.modes[0]));
            field("Sent", rsts_, edit_w(4));
            rstr_ = edit(default_rst(K.modes[0]));
            field("Rcvd", rstr_, edit_w(4));
        }
        if (sends_number()) { nrs_ = edit("", ES_NUMBER); field("Nr sent", nrs_, edit_w(5)); }
        pwr_ = edit(Str(category().key) == "SO-QRP" || (power() && power()->key == 'Q') ? "5" : u::get(host::settings, "tx_pwr", "100"), ES_NUMBER);
        field("Power (W)", pwr_, edit_w(5));
        op_ = edit(u::get(host::settings, "op_initials"), ES_UPPERCASE);
        SendMessageW(op_, EM_LIMITTEXT, 6, 0);
        field("Op", op_, edit_w(5));
        two_ = two_radios();
        if (two_) {   // which of the two transmitters this computer logs for
            tx_ = combo({"0", "1"}, false, u::get(host::settings, K.key("tx"), "0"), [this]() { host::save({{K.key("tx"), combo_text(tx_)}}); });
            field("TX", tx_, edit_w(2) + S(18));
        }
        moving_ = moving();
        inside_ = inside_state();
        if (moving_) {   // mobile or rover: where you are now, sent and saved with each contact
            here_ = combo(own_places(inside_), inside_ && K.line_max > 1, my_loc());
            on_command(here_, [this](int code) {
                if (code == CBN_SELCHANGE) after(1, [this]() { here_changed(); });
                if (code == CBN_KILLFOCUS) here_changed();
            });
            field(inside_ && K.unit.size() <= 8 ? "My " + K.unit : Str("My QTH"), here_, code_w);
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
        {
            StrVec t = {"Date", "UTC", "Call", "QTH", "Band", "Mode", "Freq"};
            std::vector<int> w = {84, 48, 96, 56, 54, 52, 74};
            if (cls_) { t.insert(t.begin() + 3, "Class"); w.insert(w.begin() + 3, 50); }
            auto col = [&](const char* n, int px) { t.push_back(n); w.push_back(px); };
            if (K.rst) { col("Sent", 44); col("Rcvd", 44); }
            if (sends_number()) col("Nr sent", 56);
            if (K.serial) col("Nr rcvd", 56);
            if (K.name) col("Name", 80);
            col("My QTH", 62); col("W", 40); col("Op", 46); col("Points", 60); col("Mult", 44); col("Notes", 180);
            list_.columns(t, w);
        }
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
            item(fm, 106, "Score details...", [this]() { score_details(); });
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
        const Str map_name = unit + " map";
        fr->add(label(map_name, f_bold, SS_CENTERIMAGE), 0, 0, text_w(map_name, f_bold) + S(8), edit_h(), W_);
        fr->col_weight(1, 1);
        fr->add(label("Mode", nullptr, SS_CENTERIMAGE), 0, 6, text_w("Mode") + S(2), edit_h(), E_, 1, 1, {S(6), 0, 0, 0});
        StrVec by_mode = {K.groups.size() == 2 ? "Both modes" : "All modes"};
        for (auto& g : K.groups) by_mode.push_back(g.name);
        map_mode_ = combo(by_mode, false, by_mode[0], [this]() { update_map(); });
        fr->add(map_mode_, 0, 7, edit_w(11) + S(18), edit_h(), E_);
        fr->add(label("Band", nullptr, SS_CENTERIMAGE), 0, 2, text_w("Band") + S(2), edit_h(), E_);
        StrVec bands = {"All bands"};
        for (auto& x : K.bands) bands.push_back(x);
        map_band_ = combo(bands, false, "All bands", [this]() { update_map(); });
        fr->add(map_band_, 0, 3, edit_w(8) + S(18), edit_h(), E_);
        fr->add(label("Op", nullptr, SS_CENTERIMAGE), 0, 4, text_w("Op") + S(2), edit_h(), E_, 1, 1, {S(6), 0, 0, 0});
        map_op_ = combo({"All operators"}, false, "All operators", [this]() { update_map(); });
        fr->add(map_op_, 0, 5, edit_w(11) + S(18), edit_h(), E_);
        if (K.regions) {
            std::vector<std::pair<Str, StrVec>> areas;
            bool states = false;
            for (auto& c : K.counties) { areas.push_back({c.code, {c.name}}); states |= Str(c.code) == "MI"; }
            for (auto& p : K.others) if (us_entity(p.code)) areas.push_back({p.code, {p.name}});
            sectmap::use_areas(areas, !states);
            map_ptr_ = std::make_unique<sectmap::MapView>();
        } else map_ptr_ = std::make_unique<CountyMap>();
        sectmap::Canvas& map_ = *map_ptr_;
        map_.create(this);
        map_.on_pick = [this](const Str& code) { pick(code); };
        R->add(map_.hwnd, 1, 0, RW, small_ ? S(250) : S(430), NSEW, 1, 1, {0, S(4), 0, 0});
        detail_ = label("Click a " + K.unit + " for the stations worked there.", nullptr, SS_NOPREFIX | SS_ENDELLIPSIS);
        R->add(detail_, 2, 0, RW, line_h() + S(4), EW, 1, 1, {0, S(4), 0, 0});
        worked_lbl_ = label("", f_bold, SS_NOPREFIX | SS_ENDELLIPSIS);
        R->add(worked_lbl_, 3, 0, RW, line_h(f_bold) + S(4), EW, 1, 1, {0, S(6), 0, S(2)});
        block_.create(this);
        block_.on_pick = [this](const Str& code) { pick(code); };
        block_.compact = small_;
        const int tall = block_.height_for(RW), room = small_ ? S(170) : S(230);   // a longer list scrolls
        if (tall > room) SetWindowLongPtrW(block_.hwnd, GWL_STYLE, GetWindowLongPtrW(block_.hwnd, GWL_STYLE) | WS_VSCROLL);
        R->add(block_.hwnd, 4, 0, RW, std::min(tall, room), EW);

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
                v = as_listed(u::upper(u::trim(text(call_))), v);
                if (place(v) && workable(v) && place(v)->kind != 'G' && v != sel_) pick(v);
            }
            if (code == CBN_KILLFOCUS) {
                Str v = as_listed(u::upper(u::trim(text(call_))), combo_text(qth_));
                if (take_number(v)) v = u::upper(u::trim(combo_text(qth_)));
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
    Str cls_for_;                        // the class was filled in for this callsign
    Str auto_call_, auto_qth_;           // the exchange filled in from this log, and for whom
    bool call_red_ = false;              // the Callsign box is red: a dupe, or possibly one
    HWND found_lbl_ = nullptr, map_band_ = nullptr, map_op_ = nullptr, map_mode_ = nullptr, here_ = nullptr, detail_ = nullptr, worked_lbl_ = nullptr;
    std::unique_ptr<sectmap::Canvas> map_ptr_;
    CheckList block_;
    Str sel_;                            // the place picked on the map
    StrVec codes_;                       // in the QTH box
    bool moving_ = false, inside_ = false, two_ = false;   // how the window was laid out
    Row found_;          // what the lookup found for found_call_
    Str found_call_;
    int lk_seq_ = 0;
    HWND head_, call_, qth_, band_, freq_, mode_, pwr_, op_, notes_, info_, log_btn_, score_;
    HWND rsts_ = nullptr, rstr_ = nullptr, nrs_ = nullptr, nrr_ = nullptr, name_ = nullptr, tx_ = nullptr, cls_ = nullptr;   // those the exchange has
    std::set<Str> have_;                 // the multipliers so far
    Tally tally_;
    Str main_freq_, main_mode_;
    bool really_close_ = false;

    void reopen() {   // the layout is made when the window opens
        really_close_ = true;
        close();
        ui::post([]() { open_window(true); });
    }
    void settings_saved() {
        const bool other = g_next >= 0 && g_next != g_meeting;
        if (g_next >= 0) g_meeting = g_next;
        g_next = -1;
        if (moving() != moving_ || inside_state() != inside_ || two_radios() != two_ || other) reopen();
        else { if (here_) set_combo(here_, my_loc()); open_log(); }
    }
    void open_log() {
        const Settings& s = host::settings;
        int y = (int)u::to_int(u::get(s, K.key("year"), std::to_string(default_year()))).value_or(default_year());
        if (!K.meetings.empty()) y = g_meeting_year;
        if (K.weekly) y = g_session ? g_session : default_year();
        if (!K.dates.empty() && !K.dates.count(y)) y = default_year();
        ev_ = event_for(y);
        if (!u::env("HAMLOG_WFD_TEST").empty()) {   // testing only: pretend the event is on now
            int64_t now = u::to_epoch(u::utc_now());
            ev_.start = now - 3600;
            ev_.end = now + 86400;
            ev_.on = {{ev_.start, ev_.end}};
        }
        log_.reset();
        log_ = std::make_unique<host::Log>(ev_.name());
        set_title(event_title(y) + " - " + my_call() + " - module " + host::version());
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
        if (K.weekly && !g_session && default_year() != ev_.year) { open_log(); return; }   // left open until the next week
        Str when;
        auto span = [](int64_t s) {
            int64_t m = s / 60;
            return m >= 1440 ? u::fmt("%lld d %lld h", m / 1440, (m % 1440) / 60) : u::fmt("%lld h %02lld min", m / 60, m % 60);
        };
        if (now < ev_.start) when = "starts in " + span(ev_.start - now) + " - contacts now are practice";
        else if (now <= ev_.end) {
            for (auto& p : ev_.on) {
                if (now > p.second) continue;
                when = now >= p.first ? "ON THE AIR - " + span(p.second - now) + " left" : "break - starts again in " + span(p.first - now);
                break;
            }
        }
        else when = K.days ? "over - logs are due by " + due(ev_) : Str("over - ") + (char)tolower(K.send[0]) + K.send.substr(1);
        set_text(head_, my_call() + "   sends  " + exchange(combo_text(mode_), nrs_ ? u::trim(text(nrs_)) : Str(), my_loc(), " ") + "      " + ev_.when() + "      " + when);
        follow_main(false);
    }
    // what the station sends: report, number, name and place, as far as the party asks for them
    Str exchange(const Str& mode, const Str& nr, const Str& loc, const Str& gap) {
        StrVec v;
        if (K.rst) v.push_back(default_rst(mode));
        if (!K.classes.empty()) v.push_back(Str(category().key).substr(0, 1));
        if (sends_number()) v.push_back(nr.empty() ? "nr" : nr);
        if (K.name) v.push_back(my_name());
        if (K.regions) { if (inside_state()) v.push_back(as_sent(loc)); else if (K.prefix_sent) v.push_back(prefix_of(my_call())); }   // outside: the number or the name alone
        else v.push_back(has(K.grid_modes, u::upper(mode)) ? u::upper(u::get(host::settings, "my_gridsquare")).substr(0, 4) : loc);
        return u::join(v, gap);
    }
    static Str my_name() {
        Str n = u::upper(u::trim(u::get(host::settings, "my_name")));
        return u::get(host::settings, K.key("name"), n.substr(0, n.find(' ')));
    }
    void here_changed() {   // a station on the move is somewhere else now, or on a county line
        Str v = u::upper(u::trim(combo_text(here_)));
        if (v == my_loc()) return;
        StrVec p = parts_of(v), all = own_places(inside_);
        if (inside_ && !K.short_code.empty()) for (auto& x : p) if (!place(x) && place(K.short_code + x)) x = K.short_code + x;
        bool ok = !p.empty() && (int)p.size() <= std::max(1, K.line_max);
        for (auto& x : p) if (!has(all, x)) ok = false;
        if (!ok) {
            set_combo(here_, my_loc());
            host::status(K.brief + ": " + v + " is not on the list; you are still in " + my_loc() + ".");
            return;
        }
        host::save({{K.key("loc"), u::join(p, "/")}});
        set_combo(here_, my_loc());
        refresh();
        tick();
    }
    // a number typed in the QTH box is theirs: it moves to Nr rcvd, and the callsign tells the place
    bool take_number(const Str& v) {
        if (!K.nr_outside || v.empty() || v.find_first_not_of("0123456789") != Str::npos) return false;
        set_text(nrr_, v);
        const Str at = K.from_call ? K.from_call(u::upper(u::trim(text(call_)))) : Str();
        const auto* ak = place("AK");   // where Alaska and Hawaii send numbers, a US callsign does not tell which it is
        set_text(qth_, !at.empty() && !is_county(at) ? at : ak && ak->kind == 'R' ? Str() : Str("DX"));
        return true;
    }
    int next_number() {   // after the highest sent; practice contacts have their own count
        const bool now = ev_.in(u::to_epoch(u::utc_now()));
        long long n = 0;
        for (auto& q : rows_) if (ev_.in(qso_time(q)) == now) n = std::max(n, u::to_int(u::get(q, "stx")).value_or(0));
        return (int)n + 1;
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
            if (!mode_group(m).empty() && GetFocus() != mode_) { set_combo(mode_, shown_mode(m)); mode_picked(); }
        }
        if (!first) check_dupe();
    }
    void band_picked() {
        Str f = u::trim(text(freq_));
        if (freq_to_band(f) != combo_text(band_)) set_text(freq_, "");   // a frequency on another band no longer fits
        check_dupe();
    }
    void mode_picked() {
        if (rsts_) for (HWND h : {rsts_, rstr_}) set_text(h, default_rst(combo_text(mode_)));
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
        hop(call_, cls_ ? cls_ : qth_);
        Str call = u::upper(u::trim(text(call_)));
        // an exchange filled in for another callsign goes away with it, unless it was changed by hand
        if (!auto_call_.empty() && call != auto_call_) {
            if (combo_text(qth_) == auto_qth_) set_text(qth_, "");
            auto_call_.clear();
        }
        if (cls_ && call.size() >= 3)   // the class goes with the station
            for (auto& q : rows_) if (u::upper(u::get(q, "call")) == call) { set_combo(cls_, u::get(q, "class")); cls_for_ = call; break; }
        if (cls_ && !cls_for_.empty() && call != cls_for_) { SendMessageW(cls_, CB_SETCURSEL, (WPARAM)-1, 0); cls_for_.clear(); }
        // worked before (another band or mode): the same county all day, unless the station is on the move
        if (call.size() >= 3 && u::trim(combo_text(qth_)).empty()) {
            Str at = usual_qth(call);
            if (at.empty() && K.from_call) at = K.from_call(call);
            if (!at.empty()) { set_text(qth_, at); auto_call_ = call; auto_qth_ = at; }
            if (name_ && u::trim(text(name_)).empty())
                for (auto& q : rows_) if (u::upper(u::get(q, "call")) == call) { set_text(name_, u::upper(u::get(q, "name"))); break; }
        }
        check_dupe();
        if (call != found_call_) { found_.clear(); found_call_.clear(); set_text(found_lbl_, ""); }
        int seq = ++lk_seq_;
        if (call.size() >= 3 && call_valid(call)) after(500, [this, seq, call]() { if (seq == lk_seq_) look_up(call); });
    }
    // where a station was worked from in this log; "" when not worked, or when it moves (a mobile or rover)
    Str usual_qth(const Str& call) {
        if (on_the_move(call)) return "";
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
    bool in_event(int64_t t) const { return ev_.in(t); }
    // "" or why this contact would be a dupe. A station that moved to another county counts again, and so do all when you move.
    Str dupe_of(const Str& call, const Str& band, const Str& g, const Str& qth, const Str& mine, long long skip_id = -1, int64_t when = 0) {
        if (!in_event(when ? when : u::to_epoch(u::utc_now()))) return "";   // practice: no dupe check
        for (auto& q : rows_) {
            if (!in_event(qso_time(q)) || (skip_id >= 0 && u::to_int(u::get(q, "id")).value_or(0) == skip_id)) continue;
            if (u::upper(u::get(q, "call")) == call && u::get(q, "band") == band && group_of(q) == g && (K.once || (qth_of(q) == qth && loc_of(q) == mine)))
                return "DUPE: " + call + " (" + qth_of(q) + ") was worked on " + band + " " + g + " at " + fmt_time(u::get(q, "time_on")) + "Z";
        }
        return "";
    }
    // the same for contacts across a county line: a dupe only when every pair of counties is one
    Str all_dupes(const Str& call, const Str& band, const Str& g, const Str& qth) {
        Str first;
        for (auto& a : parts_of(qth)) for (auto& b : parts_of(my_loc())) {
            Str d = dupe_of(call, band, g, a, b);
            if (d.empty()) return "";
            if (first.empty()) first = d;
        }
        return first;
    }
    // "" or why this may be a dupe although it can be logged: the same station in another county or with another prefix or
    // suffix, or, while practicing, a practice contact on the same band and mode
    Str possible_dupe(const Str& call, const Str& band, const Str& g, const Str& qth) {
        bool practice = !in_event(u::to_epoch(u::utc_now()));
        for (auto& q : rows_) {
            Str c = u::upper(u::get(q, "call"));
            if (in_event(qso_time(q)) == practice || base_call(c) != base_call(call) || u::get(q, "band") != band || group_of(q) != g ||
                !has(parts_of(my_loc()), loc_of(q))) continue;
            Str t = "Possible dupe: " + c + " (" + qth_of(q) + ") on " + band + " " + g;
            if (practice) return t + " (practice) - OK to log";
            return t + (K.once || qth == qth_of(q) ? " - OK to log" : " - OK only from a new " + K.unit);
        }
        return "";
    }
    void check_dupe(const Str* typed = nullptr) {   // typed: what the QTH box is about to hold
        Str call = u::upper(u::trim(text(call_))), band = combo_text(band_), g = mode_group(combo_text(mode_));
        Str qth = as_listed(call, typed ? *typed : combo_text(qth_));
        Str msg, f = u::trim(text(freq_)), fb = freq_to_band(f);
        bool bad = false;
        Str dupe = call.size() >= 3 ? all_dupes(call, band, g, qth) : Str();
        Str maybe = call.size() >= 3 && dupe.empty() ? possible_dupe(call, band, g, qth) : Str();
        bool red = !maybe.empty() || !dupe.empty();
        if (red != call_red_) {
            call_red_ = red;
            if (red) color(call_, RGB(0xFF, 0xFF, 0xFF), RGB(0xC0, 0x30, 0x30));
            else { uncolor(call_); InvalidateRect(call_, nullptr, TRUE); }
        }
        bool at_qth = GetFocus() == qth_ || GetParent(GetFocus()) == qth_;
        Str last = qth.substr(qth.rfind('/') == Str::npos ? 0 : qth.rfind('/') + 1);   // still being typed?
        bool more = last.empty() ? true : std::any_of(codes_.begin(), codes_.end(), [&](const Str& v) { return u::starts(v, last) || (!K.short_code.empty() && u::starts(v, K.short_code + last)); }) ||
                    (K.nr_outside && isdigit((unsigned char)last[0])) || (K.regions && last.size() < 3) ||
                    (!K.grid_modes.empty() && last.size() < 4 && !last.empty() && isalpha((unsigned char)last[0])) || (all_places() && last.size() == 1);
        if (!qth.empty() && !good_qth(qth) && !(at_qth && more)) { msg = bad_qth(qth); bad = true; }
        else if (!f.empty() && fb != band) {
            msg = fb.empty() || band_ok(fb) ? "The frequency is not in the " + band + " band" : fb + " is not used in the " + K.title;
            bad = true;
        }
        else if (!dupe.empty()) { msg = dupe; bad = true; }
        else if (!maybe.empty()) msg = maybe;
        else if (call.size() >= 3) {
            StrVec worked;
            for (auto& q : rows_)
                if (u::upper(u::get(q, "call")) == call && in_event(qso_time(q))) worked.push_back(u::get(q, "band") + " " + group_of(q));
            msg = worked.empty() ? "New station" : "Worked on " + u::join(worked, ", ") + " - OK to log";
        }
        if (!bad && good_qth(qth) && call.size() >= 3) {
            StrVec fresh;
            const Station st = my_station();
            for (auto& x : parts_of(qth)) {
                Contact c;
                c.call = call; c.qth = x; c.band = band; c.group = g; c.mode = combo_text(mode_);
                c.mine = parts_of(my_loc()).empty() ? Str() : parts_of(my_loc())[0];
                c.kind = place(x)->kind;
                if (c.kind == 'D') c.country = country_of({{"call", call}});
                if (cls_) c.cls = combo_text(cls_);
                c.when = u::to_epoch(u::utc_now());
                const Str label = part_of(c, st);
                for (auto& k : mult_keys(c, st)) {
                    if (have_.count(label.empty() ? k : label + ">" + k)) continue;
                    if (K.max_in && st.inside && tally_.s.mults >= K.max_in) continue;
                    if (K.dx_max && c.kind == 'D' && tally_.s.kinds['D'] >= K.dx_max && per_what(st.inside) == '1') continue;
                    fresh.push_back(mult_name(k));
                }
            }
            if (!fresh.empty()) msg += (msg.empty() ? "" : "  -  ") + Str("NEW MULTIPLIER: ") + u::join(fresh, ", ");
        }
        set_text(info_, msg);
        if (bad) color(info_, RGB(0xFF, 0xFF, 0xFF), RGB(0xC0, 0x30, 0x30));
        else uncolor(info_);
        enable(log_btn_, !bad);
    }
    void clear() {
        for (HWND h : {call_, notes_, nrr_, name_}) if (h) set_text(h, "");
        auto_call_.clear();
        found_.clear();
        found_call_.clear();
        set_text(found_lbl_, "");
        set_text(qth_, "");
        if (cls_) SendMessageW(cls_, CB_SETCURSEL, (WPARAM)-1, 0);
        mode_picked();
        SetFocus(call_);
    }
    void log_it() {
        take_number(u::trim(combo_text(qth_)));
        Str call = u::upper(u::trim(text(call_))), qth = as_listed(call, combo_text(qth_));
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
        if (cls_ && combo_text(cls_).empty()) return fail("Choose the class they send: " + u::join(K.classes, ", ") + ".", cls_);
        if (nrr_ && gives_number(qth) && u::trim(text(nrr_)).empty()) return fail("Enter the number they send.", nrr_);
        if (name_ && u::trim(text(name_)).empty()) return fail("Enter the name they send.", name_);
        refresh();   // another computer may have just logged it
        Str d = all_dupes(call, band, g, qth);
        if (!d.empty()) { check_dupe(); return fail(d + ".\n\n" + dupe_rule(), call_); }
        auto mp = mode_to_adif(mode);
        Row q;
        q["call"] = call;
        q["qso_date"] = u::utc_str("%Y%m%d");
        q["time_on"] = u::utc_str("%H%M%S");
        q["band"] = band;
        q["freq"] = f;
        q["mode"] = mp.mode;
        q["submode"] = mp.submode;
        if (rsts_) { q["rst_sent"] = u::trim(text(rsts_)); q["rst_rcvd"] = u::trim(text(rstr_)); }
        if (tx_) q["my_rig"] = TX + combo_text(tx_);
        if (cls_) q["class"] = combo_text(cls_);
        if (nrs_) q["stx"] = u::trim(text(nrs_));
        if (nrr_ && gives_number(qth)) q["srx"] = u::trim(text(nrr_));
        q["tx_pwr"] = u::trim(text(pwr_));
        q["contest_id"] = K.id;
        q["station_callsign"] = my_call();
        if (!moving()) q["my_gridsquare"] = u::get(host::settings, "my_gridsquare");
        q["n3fjp_initials"] = u::upper(u::trim(text(op_)));
        q["notes"] = u::trim(text(notes_));
        if (found_call_ == call)
            for (auto& k : FILL) if (!u::get(found_, k).empty()) q[k] = u::get(found_, k);
        if (name_) q["name"] = u::trim(text(name_));
        int added = 0;
        try {
            for (auto& theirs : parts_of(qth)) for (auto& mine : parts_of(my_loc())) {   // several from a county line, one line each
                if (!dupe_of(call, band, g, theirs, mine).empty()) continue;
                Row x = q;
                x["srx_string"] = theirs;
                x["stx_string"] = mine;
                auto* p = place(mine);
                if (p->kind == 'C') { x["my_state"] = p->state; x["my_cnty"] = adif_county(mine); }
                else if (us_entity(mine)) x["my_state"] = mine;
                else if (p->kind == 'P' || (p->kind == 'S' && K.states.empty())) x["my_state"] = mine == "NF" || mine == "LB" ? Str("NL") : mine;
                set_place(x, theirs);
                if (place(theirs)->kind == 'D' || K.regions) for (auto& [k, v] : host::country(call)) if (k != "prefix" && u::get(x, k).empty()) x[k] = v;
                if (const auto* ak = place("AK"); K.regions && ak && ak->kind == 'R') {   // an Alaska callsign in Ohio, or the other way
                    const Str is = u::get(x, "dxcc");
                    const bool us = is_county(theirs) && county_state(theirs);
                    const Str now = theirs == "AK" ? "6" : theirs == "HI" ? "110" : us && (is == "6" || is == "110") ? "291" : is;
                    if (now != is) {
                        x["dxcc"] = now;
                        x["country"] = now == "6" ? "Alaska" : now == "110" ? "Hawaii" : "United States";
                        x["cont"] = now == "110" ? "OC" : "NA";
                        x["cqz"] = x["ituz"] = "";
                    }
                }
                log_->add(x);
                added++;
            }
        } catch (host::Offline&) {
            warn(this, "The server computer cannot be reached, so " + call + " was not logged. Write it down and log it when the "
                       "server is back.");
            return;
        }
        host::status(K.brief + ": logged " + call + " " + qth + " on " + band + " " + g + (added > 1 ? " (" + std::to_string(added) + " contacts)" : Str()) +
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
        have_ = t.have;
        for (auto& q : rows_) {
            long long id = u::to_int(u::get(q, "id")).value_or(0);
            ids.push_back(id);
            StrVec r = {fmt_date(u::get(q, "qso_date")), fmt_time(u::get(q, "time_on")), u::get(q, "call"), shown_qth(q), u::get(q, "band"), mode_of(q), u::get(q, "freq")};
            if (cls_) r.insert(r.begin() + 3, u::get(q, "class"));
            if (K.rst) for (auto k : {"rst_sent", "rst_rcvd"}) r.push_back(u::get(q, k));
            if (sends_number()) r.push_back(u::get(q, "stx"));
            if (K.serial) r.push_back(u::get(q, "srx"));
            if (K.name) r.push_back(u::get(q, "name"));
            for (auto& x : {loc_of(q), u::get(q, "tx_pwr"), u::get(q, "n3fjp_initials"), t.pts[id], t.mult[id], u::get(q, "notes")}) r.push_back(x);
            out.push_back(r);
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
        StrVec n, m;
        for (auto& g : K.groups) {
            auto count = [&](const std::map<Str, int>& x) { auto i = x.find(g.name); return g.name + " " + std::to_string(i == x.end() ? 0 : i->second); };
            n.push_back(count(sc.qsos));
            m.push_back(count(sc.per));
        }
        Str line = u::join(n, "  -  ") + "   =   " + u::fmt("%g", sc.pts) + " QSO points   x   " + std::to_string(sc.mults) + " multipliers";
        if (per_what(inside_state()) == 'M' && sc.more.empty()) line += " (" + u::join(m, ", ") + ")";
        if (sc.factor != 1) line += "   x   " + u::fmt("%g", sc.factor);
        if (sc.bonus > 0) line += "   +   " + u::commas((long long)sc.bonus) + " bonus";
        if (K.by_county && inside_state() && moving()) line = u::join(n, "  -  ") + "   =   " + u::fmt("%g", sc.pts) + " QSO points, scored by " + K.unit;
        line += "   =   claimed score " + u::commas(sc.claimed);
        if (sc.late) line += "      After the operating time: " + std::to_string(sc.late);
        if (sc.practice) line += "      Practice contacts: " + std::to_string(sc.practice);
        if (host::server_lost()) line += "      SERVER NOT REACHABLE";
        set_text(score_, line);
        if (nrs_ && GetFocus() != nrs_) set_text(nrs_, std::to_string(next_number()));
        tally_ = std::move(t);
        check_dupe();
    }
    void score_details() {
        refresh();
        const Score& sc = tally_.s;
        const Str Units = Str(1, (char)toupper(K.units[0])) + K.units.substr(1);
        Str o = "Contacts that count: " + std::to_string(sc.all()) + "\n";
        for (auto& g : K.groups) if (sc.qsos.count(g.name)) o += "    " + g.name + ": " + std::to_string(sc.qsos.at(g.name)) + "\n";
        o += "QSO points: " + u::fmt("%g", sc.pts) + "\n\nMultipliers: " + std::to_string(sc.mults) + "\n";
        for (auto& [k, n] : sc.kinds)
            o += "    " + (k == 'C' ? Units : k == 'S' ? (K.states.empty() ? Str("States") : Str("Sections")) : k == 'P' ? Str("Provinces and territories") : k == 'D' ? Str(K.regions && K.dx == 2 ? "DX countries" : "DX") : k == 'R' && K.regions && K.dx == 2 ? Str("Alaska and Hawaii") : k == 'X' && !K.special.empty() ? K.special : Str("Others")) + ": " + std::to_string(n) + "\n";
        for (auto& [k, n] : sc.weighted) o += "    " + k + "s: " + std::to_string(n) + ", x " + std::to_string(K.weight(k + ":")) + "\n";
        for (auto& x : sc.more) o += "    " + x.text + ": " + u::fmt("%g", x.points) + "\n";
        const char how = per_what(inside_state());
        o += how == 'M' ? "    (counted again on each mode)\n" : how == 'B' ? "    (counted again on each band)\n" : how == 'X' ? "    (counted again on each band and mode)\n" : "    (each counted once)\n";
        if (auto* p = power()) if (p->factor != 1) o += "Power, " + Str(p->text) + ": x " + u::fmt("%g", p->factor) + "\n";
        if (category().factor != 1) o += "Category, " + Str(category().text) + ": x " + u::fmt("%g", category().factor) + "\n";
        if (!sc.bonuses.empty()) o += "\nBonus points: " + u::commas((long long)sc.bonus) + "\n";
        for (auto& x : sc.bonuses) o += "    " + x.text + ": " + u::fmt("%g", x.points) + "\n";
        if (K.by_county && inside_state() && moving()) o += "\nEach " + K.unit + " is scored by itself, and the scores are added.\n";
        if (!tally_.note.empty()) o += "\n" + tally_.note + "\n";
        o += "\nClaimed score: " + u::commas(sc.claimed);
        info(this, o);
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
               (u::starts(mode, "Both") || u::starts(mode, "All") || mode.empty() || group_of(q) == mode) &&
               (u::starts(op, "All") || op.empty() || i == op || (i.empty() && op == "(none)"));
    }
    void update_map() {
        std::map<Str, int> n;
        for (auto& q : rows_) {
            if (!on_map(q) || group_of(q).empty()) continue;
            Str at = qth_of(q);
            auto* p = place(at);
            if (!p) continue;
            n[K.dc_is_md && at == "DC" ? Str("MD") : at]++;
            if (p->kind == 'C' && K.own_state) n[p->state]++;
            if (p->kind == 'C') for (auto& x : K.with_county) n[x]++;
        }
        map_ptr_->set(n, sel_);
        block_.set(n, sel_);
        StrVec said;
        std::map<char, std::pair<int, int>> have;
        for (auto& p : places()) {
            if (p.kind == 'S' && ((own_state(p.code) && !K.own_state) || (K.dc_is_md && p.code == "DC"))) continue;
            if (has(K.no_mult, p.code)) continue;
            have[p.kind].second++;
            if (n.count(p.code)) have[p.kind].first++;
        }
        auto of = [&](char k, const Str& what) { said.push_back(std::to_string(have[k].first) + " of " + std::to_string(have[k].second) + " " + what); };
        of('C', K.units);
        if (K.regions) {
            if (counts_in('R')) of('R', K.others_name);
            if (K.dx == 2) {   // the countries among the contacts shown
                std::set<Str> got;
                const Station st = my_station();
                for (auto& q : rows_) if (on_map(q) && !group_of(q).empty()) for (auto& k : mult_keys(contact_of(q), st)) if (u::starts(k, "country:")) got.insert(k.substr(0, k.find('|')));
                said.push_back(std::to_string(got.size()) + (got.size() == 1 ? " DX country" : " DX countries"));
            }
        }
        else if (all_places()) {
            if (counts_in('S')) of('S', K.states.empty() ? (K.dc_is_md ? "states" : "states and DC") : "sections");
            if (counts_in('P')) of('P', "provinces");
            if (have.count('R')) of('R', "regions");
            if (K.dx) said.push_back(Str("DX ") + (have['D'].first ? "yes" : "no"));
        }
        set_text(worked_lbl_, "Worked: " + u::join(said, ", "));
        if (!sel_.empty()) show_detail();
    }
    void pick(const Str& code) {
        sel_ = code;
        update_map();
        if (code.empty()) set_text(detail_, "Click a " + K.unit + " for the stations worked there.");
    }
    void show_detail() {
        StrVec who;
        for (auto& q : rows_)
            if (on_map(q) && qth_of(q) == sel_) who.push_back(u::get(q, "call") + " " + u::get(q, "band") + " " + group_of(q));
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
        Str title = event_title(ev_.year);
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
        Str path = save_file(this, (cabrillo ? "Export Cabrillo for the " : "Export ADIF for the ") + K.title,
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
                const Str at = parts_of(my_loc()).empty() ? Str() : parts_of(my_loc())[0];
                const Str sect = K.sections ? u::get(s, K.key("sect")) : Str();
                if (!sect.empty()) o += "LOCATION: " + sect + "\r\n";
                else if (K.country_location && at == "DX") o += "LOCATION: " + u::upper(u::get(host::country(call), "country")) + "\r\n";
                else o += "LOCATION: " + as_sent(is_county(at) && !K.county_location ? place(at)->state : at) + "\r\n";
                std::set<Str> used;
                for (auto& q : rows) used.insert(group_of(q));
                used.erase("");
                if (used.empty() && K.groups.size() == 1) used.insert(K.groups[0].name);
                std::set<Str> on;
                for (auto& q : rows) on.insert(u::get(q, "band"));
                Station me = my_station();
                if (on.size() == 1) me.bands = u::upper(*on.begin());
                const Str cat_mode = used.size() != 1 ? Str("MIXED") : *used.begin() == "CW" ? Str("CW") : *used.begin() == "Phone" || *used.begin() == "SSB" ? Str("SSB") : Str("DIGI");
                if (K.header) for (auto& x : K.header(me, cat_mode)) o += x + "\r\n";
                else {
                    for (auto& x : u::split(category().cabrillo, '|', true)) o += x + "\r\n";
                    if (auto* p = power()) o += Str(p->cabrillo) + "\r\n";
                    if (K.mode_line) o += "CATEGORY-MODE: " + cat_mode + "\r\nCATEGORY-BAND: ALL\r\n";
                }
                o += "CLAIMED-SCORE: " + std::to_string(sc.claimed) + "\r\n";
                if (!u::get(s, K.key("club")).empty()) o += "CLUB: " + u::get(s, K.key("club")) + "\r\n";
                Str ops = u::get(s, K.key("ops"));
                o += "OPERATORS: " + (ops.empty() ? call : ops) + "\r\n";
                if (!u::get(s, K.key("soapbox")).empty()) o += "SOAPBOX: " + u::get(s, K.key("soapbox")) + "\r\n";
                o += "CREATED-BY: " + host::program() + "\r\n";
                for (auto& q : rows) {   // freq, mode, date, time, then call and exchange of both
                    Str d = u::get(q, "qso_date"), t = u::get(q, "time_on"), m = mode_of(q), g = group_of(q), sent, got;
                    if (g.empty()) continue;
                    const Str cab = m == "CW" ? Str("CW") : m == "RTTY" ? K.rtty : default_rst(m) == "59" ? Str("PH") : K.digital;
                    const auto* p = place(qth_of(q));
                    if (K.rst) {
                        Str a = u::get(q, "rst_sent"), b = u::get(q, "rst_rcvd"), rst = default_rst(m);
                        sent += u::fmt("%-3s ", (a.empty() ? rst : a).c_str());
                        got += u::fmt("%-3s ", (b.empty() ? rst : b).c_str());
                    }
                    if (!K.classes.empty()) {
                        const Str c = u::get(q, "class");
                        sent += Str(category().key).substr(0, 1) + " ";
                        got += (c.empty() ? Str("I") : c) + " ";
                    }
                    if (K.nr_outside) {   // a place or a number
                        auto one = [](const Str& at, const Str& nr) { return is_county(at) ? at : nr.empty() ? Str("0") : nr; };
                        sent += u::fmt("%-4s", (sends_number() ? one("", u::get(q, "stx")) : at).c_str());
                        got += one(qth_of(q), u::get(q, "srx"));
                        if (two_radios()) got = u::fmt("%-8s ", got.c_str()) + tx_of(q);
                    } else if (K.serial) {
                        Str a = u::get(q, "stx"), b = u::get(q, "srx");
                        sent += u::fmt("%4s ", (a.empty() ? "0" : a).c_str());
                        got += u::fmt("%4s ", (b.empty() ? "0" : b).c_str());
                    }
                    if (K.name) {
                        auto one = [](Str n) { n = u::upper(u::trim(n)); n = n.substr(0, n.find(' ')); return n.empty() ? Str("NIL") : n; };
                        sent += u::fmt("%-10s ", one(my_name()).c_str());
                        got += u::fmt("%-10s ", one(u::get(q, "name")).c_str());
                    }
                    const Str grid = u::upper(u::get(s, "my_gridsquare")).substr(0, 4);
                    if (!K.nr_outside) sent += u::fmt("%-4s", (p && p->kind == 'G' && !grid.empty() ? grid : K.prefix_sent && u::get(q, "stx_string") == "DX" ? prefix_of(call) : as_sent(u::get(q, "stx_string"))).c_str());
                    o += u::fmt(cab_freq(q).size() > 5 ? "QSO:%s %s %s-%s-%s %s %-13s %s %-13s %s%s\r\n" : "QSO: %5s %s %s-%s-%s %s %-13s %s %-13s %s%s\r\n", cab_freq(q).c_str(), cab.c_str(),
                                d.substr(0, 4).c_str(), d.substr(4, 2).c_str(), d.substr(6, 2).c_str(), t.substr(0, 4).c_str(),
                                call.c_str(), sent.c_str(), u::upper(u::get(q, "call")).c_str(), got.c_str(), K.nr_outside ? "" : as_sent(shown_qth(q)).c_str());
                }
                o += "END-OF-LOG:\r\n";
                if (!u::write_file(path, o)) throw std::runtime_error("Cannot write " + path);
            }
        } catch (std::exception& e) { error(this, e.what()); return; }
        info(this, "Saved " + std::to_string(rows.size()) + " contact(s) to\n" + path +
                       "\n\n" + (cabrillo ? K.send + (K.days ? " by " + due(ev_) : Str()) + ". If it asks:\nCategory: " + category().text + (power() ? "\nPower: " + Str(power()->text) : Str()) +
                                      "\nLocation: " + (moving() ? Str("on the move") : my_loc().empty() ? Str() : place(parts_of(my_loc())[0])->name) + "\nand your club, if any." : Str("The practice contacts are left out.")));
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
void open_window(bool again) {
    if (g_window && g_window->hwnd) { ShowWindow(g_window->hwnd, SW_RESTORE); SetForegroundWindow(g_window->hwnd); return; }
    if (!again) g_session = 0;
    choose_meeting();
    g_window = new PartyWindow();
}
}  // namespace

// ---------------------------------------------------------------- for the contests' own files
bool is_station(const Str& call, const Str& station) { return call == station || (station.find('/') == Str::npos && base_call(call) == station); }
bool on_the_move(const Str& call) {
    for (auto x : {"/M", "/P", "/R", "/MM", "/PM", "/RM", "/E"}) if (u::ends(call, x)) return true;
    size_t bar = call.find('/');   // K5CM/MUS: the county after the call
    return bar != Str::npos && is_county(call.substr(bar + 1));
}
void bonus_stations(const Contacts& v, Extras& out, const StrVec& calls, double pts, int how) {
    for (auto& s : calls) {
        std::set<Str> n;
        for (auto& c : v)
            if (is_station(c.call, s))
                n.insert(how == ONCE ? Str() : how == PER_MODE ? c.group : how == PER_BAND_MODE ? c.band + c.group : std::to_string(n.size()));
        if (!n.empty()) out.push_back({s, pts * (double)n.size()});
    }
}
void bonus_activated(const Contacts& v, const Station& s, Extras& out, int min, double pts) {
    if (!s.inside || !s.moving) return;
    std::map<Str, int> n;
    for (auto& c : v) n[c.mine]++;
    int k = 0;
    for (auto& x : n) k += x.second >= min && is_county(x.first);
    if (k) out.push_back({std::to_string(k) + " " + (k == 1 ? K.unit : K.units) + " with " + std::to_string(min) + " or more contacts", k * pts});
}
int counties_worked(const Contacts& v) {
    std::set<Str> n;
    for (auto& c : v) if (c.kind == 'C') n.insert(c.qth);
    return (int)n.size();
}

static std::vector<County> as_counties(const std::vector<PlaceName>& v) {
    std::vector<County> o;
    for (auto& p : v) o.push_back({p.code.c_str(), p.name.c_str(), nullptr, p.code.c_str()});
    return o;
}
std::vector<County> province_list() { return as_counties(default_provinces()); }
std::vector<County> state_list() { return as_counties(default_states()); }

ContestModule qsoparty_module(QsoPartyRules rules) {
    K = std::move(rules);
    ContestModule m;
    if (K.modes.empty()) for (auto& g : K.groups) K.modes.push_back(g.modes[0]);
    m.prefix = K.prefix;
    m.open = []() { open_window(); };
    m.dates = [](int year) {
        std::vector<ContestModule::When> v;
        auto add = [&](const Str& name, const Event& e) {
            for (size_t i = 0; i < e.on.size(); i++)
                v.push_back({name + (e.on.size() > 1 ? u::fmt(" (part %d of %d)", (int)i + 1, (int)e.on.size()) : Str()), e.on[i].first, e.on[i].second, due(e)});
        };
        if (K.weekly) {   // the next four, so that they do not fill the calendar
            int64_t t = u::to_epoch(u::utc_now());
            for (int i = 0; i < 4; i++) {
                Event e = session_at(next_session(t));
                if (e.year / 10000 == year) v.push_back({K.title, e.start, e.end, K.days ? due(e) : Str("no log needed")});
                t = e.end + 1;
            }
            return v;
        }
        if (K.meetings.empty()) add(K.title, event_for(year));
        for (auto& x : K.meetings) add(K.title + ", " + x.name, event_at(year, x.month, x.week));
        return v;
    };
    m.settings_changed = []() { if (g_window && g_window->hwnd) g_window->settings_changed(); };
    m.log_changed = [](const Str& log) { if (g_window && g_window->hwnd) g_window->changed(log); };
    return m;
}
