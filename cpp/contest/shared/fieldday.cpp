// See fieldday.h. Each event has its own log for each year, a contact box with only the exchange fields, dupe refusal, the
// score, a section map, Cabrillo and ADIF export.
#include "fieldday.h"
#include "sectmap.h"
#include <regex>
#include <algorithm>
using namespace ui;

namespace {
Rules K;   // this module's contest
// filled from the callsign lookup (callbook / QRZ) and the station's last contact in the main log, as in the main window
const StrVec FILL = {"name", "qth", "state", "cnty", "country", "gridsquare", "dxcc", "cqz", "ituz", "cont", "iota", "qsl_via", "email"};
// ---------------------------------------------------------------- rules
const StrVec& sections() {   // ARRL + RAC sections (contests.arrl.org multiplier list; YT valid since July 2025), MX, DX
    static const StrVec v = {
        "AB", "AK", "AL", "AR", "AZ", "BC", "CO", "CT", "DE", "DX", "EB", "EMA", "ENY", "EPA", "EWA", "GA", "GH", "IA", "ID",
        "IL", "IN", "KS", "KY", "LA", "LAX", "MB", "MDC", "ME", "MI", "MN", "MO", "MS", "MT", "MX", "NB", "NC", "ND", "NE",
        "NFL", "NH", "NL", "NLI", "NM", "NNJ", "NNY", "NS", "NTX", "NV", "OH", "OK", "ONE", "ONN", "ONS", "OR", "ORG", "PAC",
        "PE", "PR", "QC", "RI", "SB", "SC", "SCV", "SD", "SDG", "SF", "SFL", "SJV", "SK", "SNJ", "STX", "SV", "TER", "TN",
        "UT", "VA", "VI", "VT", "WCF", "WI", "WMA", "WNY", "WPA", "WTX", "WV", "WWA", "WY", "YT"};
    return v;
}
bool valid_section(const Str& s) {
    if (!K.mx && s == "MX") return false;
    return std::find(sections().begin(), sections().end(), s) != sections().end();
}
bool valid_class(const Str& c) {
    static const std::regex re("^[1-9][0-9]?[" + K.letters + "]$");
    return std::regex_match(c, re);
}

// all bands except 12, 17, 30 and 60 m (both events)
StrVec contest_bands() {
    StrVec v;
    for (auto& b : BAND_NAMES())
        if (b != "12m" && b != "17m" && b != "30m" && b != "60m" && b != "2190m" && b != "630m" && b != "560m" && b != "8m" && b != "5m")
            v.push_back(b);
    return v;
}
bool band_ok(const Str& b) { auto v = contest_bands(); return std::find(v.begin(), v.end(), b) != v.end(); }
const StrVec& contest_modes() {
    static const StrVec v = {"SSB", "CW", "FM", "AM", "RTTY", "PSK31", "PSK63", "OLIVIA", "JS8", "SSTV", "PKT", "VARA", "HELL",
                             "CONTESTI", "DMR", "C4FM", "DSTAR", "FREEDV", "M17", "ATV"};
    return v;
}
// "CW", "PH", "DG", or "" for the WSJT modes when the rules exclude them
Str mode_group(const Str& display) {
    Str m = u::upper(u::trim(display));
    static const std::set<Str> wsjt = {"FT8", "FT4", "FT2", "FST4", "FST4W", "JT4", "JT9", "JT65", "Q65", "MSK144", "WSPR", "ECHO"};
    static const std::set<Str> phone = {"SSB", "USB", "LSB", "AM", "FM", "DMR", "C4FM", "DSTAR", "FREEDV", "M17", "DIGITALVOICE"};
    if (m.empty()) return "";
    if (wsjt.count(m)) return K.wsjt ? "DG" : "";
    if (m == "CW" || m == "MCW") return "CW";
    if (phone.count(m)) return "PH";
    return "DG";
}
Str group_name(const Str& g) { return g == "CW" ? "CW" : g == "PH" ? "Phone" : "Digital"; }
int points(const Str& g) { return g == "PH" ? 1 : g.empty() ? 0 : 2; }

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
        u::DT a = u::from_epoch(start), b = u::from_epoch(end);
        static const char* mon[] = {"", "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
        return u::fmt("%s %d %02d00Z to %s %d %02d%02dZ", mon[a.mon], a.day, a.hour, mon[b.mon], b.day, b.hour, b.min);
    }
};
// the 4th full weekend of the month
Event event_for(int year) {
    Event e;
    e.year = year;
    int month = K.month, full = 0;
    for (int d = 1; d <= 29; d++) {
        int64_t t = epoch(year, month, d, 12, 0, 0);
        int wd = (int)(((t / 86400) + 4) % 7);   // 0 = Sunday (1970-01-01 was a Thursday)
        if (wd == 6 && ++full == 4) {
            e.start = epoch(year, month, d, K.start_hour, 0, 0);
            e.end = epoch(year, month, d + 1, K.end_hour, 59, 59);
            break;
        }
    }
    return e;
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

// Cabrillo frequency: kHz below 30 MHz, band designators above
Str cab_freq(const Row& q) {
    static const std::map<Str, Str> vhf = {{"6m", "50"}, {"4m", "70"}, {"2m", "144"}, {"1.25m", "222"}, {"70cm", "432"},
                                           {"33cm", "902"}, {"23cm", "1.2G"}, {"13cm", "2.3G"}, {"9cm", "3.4G"}, {"6cm", "5.7G"},
                                           {"3cm", "10G"}, {"1.25cm", "24G"}, {"6mm", "47G"}, {"4mm", "75G"}};
    Str band = u::get(q, "band");
    auto it = vhf.find(band);
    if (it != vhf.end()) return it->second;
    auto f = u::to_double(u::get(q, "freq"));
    if (f) return std::to_string((long long)(*f * 1000 + 0.5));
    for (auto& b : BANDS) if (b.name == band) return std::to_string((long long)(b.lo * 1000));
    return "0";
}

// approximate centre of each section, so contacts without a grid square still land in the right area on the map
const std::map<Str, std::pair<double, double>>& section_centres() {
    static const std::map<Str, std::pair<double, double>> m = {
        {"AB", {54.5, -115.0}}, {"AK", {61.4, -152.3}}, {"AL", {32.8, -86.8}}, {"AR", {34.9, -92.4}}, {"AZ", {34.2, -111.7}},
        {"BC", {53.7, -124.5}}, {"CO", {39.0, -105.5}}, {"CT", {41.6, -72.7}}, {"DE", {39.0, -75.5}}, {"EB", {37.8, -122.1}},
        {"EMA", {42.3, -71.3}}, {"ENY", {42.5, -73.9}}, {"EPA", {40.6, -75.8}}, {"EWA", {47.4, -118.5}}, {"GA", {32.7, -83.4}},
        {"GH", {43.4, -79.9}}, {"IA", {42.0, -93.5}}, {"ID", {44.2, -114.6}}, {"IL", {40.0, -89.2}}, {"IN", {39.9, -86.3}},
        {"KS", {38.5, -98.4}}, {"KY", {37.5, -85.3}}, {"LA", {31.1, -92.0}}, {"LAX", {34.2, -118.3}}, {"MB", {54.0, -97.5}},
        {"MDC", {39.0, -76.9}}, {"ME", {45.4, -69.2}}, {"MI", {44.3, -85.4}}, {"MN", {46.3, -94.3}}, {"MO", {38.4, -92.5}},
        {"MS", {32.7, -89.7}}, {"MT", {47.0, -109.6}}, {"NB", {46.5, -66.2}}, {"NC", {35.6, -79.4}}, {"ND", {47.5, -100.5}},
        {"NE", {41.5, -99.8}}, {"NFL", {29.8, -82.6}}, {"NH", {43.7, -71.6}}, {"NL", {48.9, -56.0}}, {"NLI", {40.8, -73.3}},
        {"NM", {34.4, -106.1}}, {"NNJ", {40.9, -74.4}}, {"NNY", {44.2, -75.0}}, {"NS", {45.0, -63.0}}, {"NTX", {33.0, -97.0}},
        {"NV", {39.3, -116.6}}, {"OH", {40.3, -82.8}}, {"OK", {35.6, -97.5}}, {"ONE", {45.2, -75.8}}, {"ONN", {49.5, -86.0}},
        {"ONS", {43.3, -80.8}}, {"OR", {43.9, -120.6}}, {"ORG", {33.7, -117.8}}, {"PAC", {21.3, -157.8}}, {"PE", {46.3, -63.2}},
        {"PR", {18.2, -66.5}}, {"QC", {47.0, -72.0}}, {"RI", {41.7, -71.5}}, {"SB", {34.6, -120.0}}, {"SC", {33.9, -80.9}},
        {"SCV", {37.3, -121.9}}, {"SD", {44.4, -100.2}}, {"SDG", {32.9, -116.8}}, {"SF", {38.9, -122.8}}, {"SFL", {26.5, -80.6}},
        {"SJV", {36.6, -119.6}}, {"SK", {53.5, -106.0}}, {"SNJ", {39.6, -74.9}}, {"STX", {29.5, -98.0}}, {"SV", {39.0, -121.0}},
        {"TER", {62.4, -114.4}}, {"TN", {35.9, -86.4}}, {"UT", {39.3, -111.7}}, {"VA", {37.5, -78.8}}, {"VI", {18.3, -64.9}},
        {"VT", {44.0, -72.7}}, {"WCF", {28.0, -82.0}}, {"WI", {44.6, -89.9}}, {"WMA", {42.3, -72.6}}, {"WNY", {42.8, -77.8}},
        {"WPA", {40.8, -79.5}}, {"WTX", {32.0, -102.0}}, {"WV", {38.6, -80.6}}, {"WWA", {47.5, -122.0}}, {"WY", {43.0, -107.5}},
        {"YT", {63.0, -135.5}}};
    return m;
}
// MX and DX are placed by the callsign's country
std::vector<Row> for_map(const std::vector<Row>& rows) {
    std::vector<Row> v;
    for (Row q : rows) {
        auto it = section_centres().find(u::get(q, "arrl_sect"));
        if (u::get(q, "gridsquare").empty() && u::get(q, "lat").empty() && it != section_centres().end()) {
            q["lat"] = u::fmt("%.4f", it->second.first);
            q["lon"] = u::fmt("%.4f", it->second.second);
        }
        v.push_back(std::move(q));
    }
    return v;
}

// "" when the contact can be logged, otherwise what to fix
Str contact_problem(const Str& call, const Str& cls, const Str& sect, const Str& band, const Str& f, const Str& mode, const Str& mine) {
    if (!call_valid(call)) return "Enter the station's callsign.";
    if (call == mine) return "That is your own callsign.";
    if (!valid_class(cls))
        return K.class_help;
    if (!valid_section(sect))
        return K.section_help;
    if (!band_ok(band)) return K.title + " uses every band except 12, 17, 30 and 60 m.";
    if (!f.empty() && freq_to_band(f) != band) return "The frequency is not in the " + band + " band.";
    if (mode_group(mode).empty()) return "WSJT modes (FT8, FT4 and the like) are not allowed in " + K.title + ".";
    return "";
}

// ---------------------------------------------------------------- score
Score score(const std::vector<Row>& rows, const Event& ev) {
    Score r;
    std::map<Str, int> per_band;
    std::set<Str> seen;
    for (auto& q : rows) {
        int64_t t = qso_time(q);
        if (t < ev.start || t > ev.end) { r.practice++; continue; }
        Str g = mode_group(adif_to_display_mode(u::get(q, "mode"), u::get(q, "submode")));
        Str key = u::upper(u::get(q, "call")) + "|" + u::get(q, "band") + "|" + g;
        if (g.empty() || !seen.insert(key).second) continue;   // dupes (two computers at once) score nothing
        (g == "PH" ? r.ph : g == "CW" ? r.cw : r.dg)++;
        r.pts += points(g);
        per_band[u::get(q, "band")]++;
        r.groups.insert(g);
    }
    for (auto& [b, n] : per_band) if (n >= 3) r.bands3++;
    K.finish(r, u::split(u::get(host::settings, K.key("objectives")), ',', true));
    return r;
}

Str my_call() {
    const Settings& s = host::settings;
    Str c = u::upper(u::trim(u::get(s, K.key("call"))));
    return c.empty() ? u::upper(u::trim(u::get(s, "station_callsign"))) : c;
}
Str my_exchange() {
    const Settings& s = host::settings;
    return u::trim(u::get(s, K.key("class_n"), "1")) + u::get(s, K.key("cat"), K.letter) + " " + u::get(s, K.key("sect"));
}

// ---------------------------------------------------------------- event settings
class EventSettings : public Window {
public:
    EventSettings(Window* owner, std::set<Str> auto_done, std::function<void()> done) : done_(std::move(done)) {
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
        cls_ = edit(u::get(s, K.key("class_n"), "1"), ES_NUMBER);
        SendMessageW(cls_, EM_LIMITTEXT, 2, 0);
        row("Class (transmitters)", cls_, edit_w(4), "stations able to transmit at the same time");
        cat_ = combo(K.cats, false);
        Str c = u::get(s, K.key("cat"), K.letter);
        for (auto& v : K.cats) if (v.substr(0, 1) == c) set_combo(cat_, v);
        row(K.cat_label, cat_, edit_w(K.cat_w) + S(18), K.cat_hint);
        StrVec sects;
        for (auto& x : sections()) if (valid_section(x)) sects.push_back(x);
        sect_ = combo(sects, false, u::get(s, K.key("sect"), u::upper(u::get(s, "my_state"))));
        row("Section", sect_, edit_w(5) + S(18), K.section_hint);
        const StrVec& pw = K.powers;
        Str pk = u::get(s, K.key("power"), "LOW");
        Str pv = pw[0];
        for (auto& v : pw) if (u::starts(v, pk)) pv = v;
        pwr_ = combo(pw, false, pv);
        row("Power", pwr_, edit_w(K.power_w) + S(18));
        club_ = edit(u::get(s, K.key("club")));
        row("Club", club_, S(300));
        ops_ = edit(u::get(s, K.key("ops")));
        row("Operators", ops_, S(300), "callsigns, for the log file");
        name_ = edit(u::get(s, K.key("name"), u::get(s, "my_name")));
        row("Contact name", name_, S(300));
        email_ = edit(u::get(s, K.key("email")));
        row("Email", email_, S(300), "goes in the Cabrillo file only");
        ini_ = edit(u::get(s, "op_initials"));
        SendMessageW(ini_, EM_LIMITTEXT, 6, 0);
        row("Operator initials", ini_, edit_w(6), "who is using this computer (also Settings > Station)");
        HWND oh = label(K.objectives_head, f_bold);
        root.add(oh, r++, 0, S(560), line_h(f_bold) + S(4), W_, 2, 1, {0, S(10), 0, S(4)});
        StrVec ticked = u::split(u::get(s, K.key("objectives")), ',', true);
        Grid* og = root.add_grid(r++, 0, EW, 2, 1);
        og->hgap = S(6);
        int i = 0;
        for (auto& o : K.objectives) {
            if (o.unit) {   // a counted bonus: how many
                Str t = o.text;
                HWND n = edit(u::get(s, K.key("n_") + o.key), ES_NUMBER);
                SendMessageW(n, EM_LIMITTEXT, 2, 0);
                num_[o.key] = n;
                og->add(n, i, 0, edit_w(3), edit_h() - S(2), W_, 1, 1, {S(2), S(1), 0, S(1)});
                og->add(label(t, nullptr, SS_CENTERIMAGE), i++, 1, text_w(t) + S(8), edit_h() - S(2), W_);
                continue;
            }
            Str t = Str(o.text) + "  (" + K.worth(o) + ")";
            bool on = o.automatic ? auto_done.count(o.key) > 0 : std::find(ticked.begin(), ticked.end(), o.key) != ticked.end();
            HWND h = check(t, on);
            if (o.automatic) enable(h, false);
            obj_[o.key] = h;
            og->add(h, i++, 0, text_w(t) + S(28), edit_h() - S(2), W_, 2);
        }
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
    HWND year_, call_, cls_, cat_, sect_, pwr_, club_, ops_, name_, email_, ini_;
    std::map<Str, HWND> obj_, num_;
    void save() {
        Str call = u::upper(u::trim(text(call_))), ini = u::upper(u::trim(text(ini_)));
        int n = (int)u::to_int(u::trim(text(cls_))).value_or(0);
        if (!call_valid(call)) { warn(this, "Enter the callsign used for the event."); return; }
        if (n < 1) { warn(this, "Class is the number of transmitters, 1 or more."); return; }
        if (combo_text(sect_).empty()) { warn(this, "Choose your section."); return; }
        for (char ch : ini) if (!isalnum((unsigned char)ch)) { warn(this, "Operator initials: letters or digits, for example DMP."); return; }
        StrVec ticked;
        for (auto& o : K.objectives) if (!o.automatic && !o.unit && checked(obj_[o.key])) ticked.push_back(o.key);
        Str pw = combo_text(pwr_);
        Settings v = {{K.key("year"), combo_text(year_)},
                      {K.key("call"), call == u::upper(u::trim(u::get(host::settings, "station_callsign"))) ? Str() : call},
                      {K.key("class_n"), std::to_string(n)},
                      {K.key("cat"), combo_text(cat_).substr(0, 1)},
                      {K.key("sect"), combo_text(sect_)},
                      {K.key("power"), u::starts(pw, "QRP") ? "QRP" : u::starts(pw, "HIGH") ? "HIGH" : "LOW"},
                      {K.key("club"), u::trim(text(club_))},
                      {K.key("ops"), u::upper(u::trim(text(ops_)))},
                      {K.key("name"), u::trim(text(name_))},
                      {K.key("email"), u::trim(text(email_))},
                      {"op_initials", ini},
                      {K.key("objectives"), u::join(ticked, ",")}};
        for (auto& [key, h] : num_) v[K.key("n_") + key] = u::trim(text(h));
        host::save(v);
        auto d = done_;
        close();
        if (d) d();
    }
};

// ---------------------------------------------------------------- editing one contact
class EditContact : public Window {
public:
    // dupe(id, call, band, group, time) says why the changed contact would be a dupe, or ""
    EditContact(Window* owner, host::Log* log, Row q,
            std::function<Str(long long, const Str&, const Str&, const Str&, int64_t)> dupe, std::function<void()> saved)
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
        cls_ = edit(u::get(q_, "class"), ES_UPPERCASE);
        SendMessageW(cls_, EM_LIMITTEXT, 3, 0);
        row("Class", cls_, edit_w(4));
        StrVec sects;
        for (auto& x : sections()) if (valid_section(x)) sects.push_back(x);
        sect_ = combo(sects, true, u::get(q_, "arrl_sect"));
        row("Section", sect_, edit_w(5) + S(18));
        band_ = combo(contest_bands(), false, u::get(q_, "band"));
        row("Band", band_, edit_w(6) + S(18));
        freq_ = edit(u::get(q_, "freq"));
        row("Freq (MHz)", freq_, edit_w(10));
        StrVec modes = contest_modes();
        Str m = adif_to_display_mode(u::get(q_, "mode"), u::get(q_, "submode"));
        if (std::find(modes.begin(), modes.end(), m) == modes.end()) modes.insert(modes.begin(), m);
        mode_ = combo(modes, true, m);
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
    std::function<Str(long long, const Str&, const Str&, const Str&, int64_t)> dupe_;
    std::function<void()> saved_;
    HWND date_, time_, call_, cls_, sect_, band_, freq_, mode_, rsts_, rstr_, pwr_, op_, notes_;
    void save() {
        Str d = parse_date(text(date_)), t = parse_time(text(time_));
        Str call = u::upper(u::trim(text(call_))), cls = u::upper(u::trim(text(cls_))), sect = u::upper(u::trim(combo_text(sect_)));
        Str band = combo_text(band_), mode = u::upper(u::trim(combo_text(mode_))), f = u::trim(text(freq_));
        if (d.empty()) { warn(this, "Date: for example 2027-01-23."); SetFocus(date_); return; }
        if (t.empty()) { warn(this, "Time: UTC, for example 16:05."); SetFocus(time_); return; }
        Str p = contact_problem(call, cls, sect, band, f, mode, my_call());
        if (!p.empty()) { warn(this, p); return; }
        for (char ch : u::trim(text(op_))) if (!isalnum((unsigned char)ch)) { warn(this, "Operator initials: letters or digits."); return; }
        Row x = q_;
        x["qso_date"] = d;
        x["time_on"] = t;
        Str dup = dupe_(id_, call, band, mode_group(mode), qso_time(x));
        if (!dup.empty()) { warn(this, dup + ".\n\nA station counts once per band and mode group."); return; }
        auto mp = mode_to_adif(mode);
        Row v = {{"qso_date", d}, {"time_on", t}, {"call", call}, {"class", cls}, {"arrl_sect", sect}, {"srx_string", cls + " " + sect},
                 {"band", band}, {"freq", f}, {"mode", mp.mode}, {"submode", mp.submode}, {"rst_sent", u::trim(text(rsts_))},
                 {"rst_rcvd", u::trim(text(rstr_))}, {"tx_pwr", u::trim(text(pwr_))}, {"n3fjp_initials", u::upper(u::trim(text(op_)))},
                 {"notes", u::trim(text(notes_))}};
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
class FieldDayWindow;
FieldDayWindow* g_window = nullptr;   // while open
void open_window();
class FieldDayWindow : public Window {
public:
    FieldDayWindow() {
        // View > Small screen: a layout that fits a 1366 x 768 screen
        small_ = u::get(host::settings, K.key("small")) == "1";
        const int RW = small_ ? S(480) : S(560);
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
        cls_ = edit("", ES_UPPERCASE);
        SendMessageW(cls_, EM_LIMITTEXT, 3, 0);
        field("Class", cls_, edit_w(4));
        StrVec sects;
        for (auto& x : sections()) if (valid_section(x)) sects.push_back(x);
        sect_ = combo(sects, true);
        field("Section", sect_, edit_w(5) + S(18));
        band_ = combo(contest_bands(), false, "20m", [this]() { band_picked(); });
        field("Band", band_, edit_w(6) + S(18));
        freq_ = edit("");
        field("Freq (MHz)", freq_, edit_w(9));
        mode_ = combo(contest_modes(), true, "SSB", [this]() { mode_picked(); });
        field("Mode", mode_, edit_w(8) + S(18));
        rsts_ = edit("59");
        field("Sent", rsts_, edit_w(4));
        rstr_ = edit("59");
        field("Rcvd", rstr_, edit_w(4));
        pwr_ = edit(u::get(host::settings, K.key("power"), "LOW") == "QRP" ? "5" : u::get(host::settings, "tx_pwr", "100"), ES_NUMBER);
        field("Power (W)", pwr_, edit_w(5));
        op_ = edit(u::get(host::settings, "op_initials"), ES_UPPERCASE);
        SendMessageW(op_, EM_LIMITTEXT, 6, 0);
        field("Op", op_, edit_w(5));
        e->col_weight(c, 1);
        // Notes on its own line under the callsign
        Grid* nl = L->add_grid(1, 0, EW, 1, 1, {0, S(6), 0, 0});
        nl->col_weight(0, 1);
        nl->add(label("Notes (temperature, county, traffic...)", f_small), 0, 0, S(300), line_h(f_small), W_);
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
        list_.columns({"Date", "UTC", "Call", "Class", "Section", "Band", "Mode", "Freq", "Sent", "Rcvd", "W", "Op", "Points", "Notes"},
                      {84, 48, 96, 52, 62, 54, 64, 74, 44, 44, 40, 46, 60, 200});
        L->add(list_.hwnd, 5, 0, S(500), small_ ? S(120) : S(200), NSEW);
        // menus in place of the buttons that were under the list
        {
            HMENU bar = CreateMenu(), fm = CreatePopupMenu(), em = CreatePopupMenu(), mm = CreatePopupMenu();
            ops_menu_ = CreatePopupMenu();
            auto item = [&](HMENU m, int id, const char* t, std::function<void()> fn) {
                AppendMenuW(m, MF_STRING, id, u::W(t).c_str());
                on_menu(id, fn);
            };
            item(fm, 101, "Event settings...", [this]() { new EventSettings(this, score(rows_, ev_).done, [this]() { open_log(); }); });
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
                really_close_ = true;
                close();
                ui::post([]() { open_window(); });
            });
            CheckMenuItem(vm, 131, MF_BYCOMMAND | (small_ ? MF_CHECKED : MF_UNCHECKED));
            AppendMenuW(bar, MF_POPUP, (UINT_PTR)vm, L"View");
            SetMenu(hwnd, bar);
        }

        // ---- right: section map with its filters, then the section checklist
        Grid* R = root.add_grid(1, 1, NSEW, 1, 1, {0, S(8), 0, 0});
        R->col_weight(0, 1);
        R->row_weight(1, 1);
        Grid* fr = R->add_grid(0, 0, EW);
        fr->hgap = S(6);
        fr->add(label("Section map", f_bold, SS_CENTERIMAGE), 0, 0, text_w("Section map", f_bold) + S(8), edit_h(), W_);
        fr->col_weight(1, 1);
        fr->add(label("Band", nullptr, SS_CENTERIMAGE), 0, 2, text_w("Band") + S(2), edit_h(), E_);
        StrVec bands = {"All bands"};
        for (auto& x : contest_bands()) bands.push_back(x);
        map_band_ = combo(bands, false, "All bands", [this]() { update_sections(); });
        fr->add(map_band_, 0, 3, edit_w(8) + S(18), edit_h(), E_);
        fr->add(label("Op", nullptr, SS_CENTERIMAGE), 0, 4, text_w("Op") + S(2), edit_h(), E_, 1, 1, {S(6), 0, 0, 0});
        map_op_ = combo({"All operators"}, false, "All operators", [this]() { update_sections(); });
        fr->add(map_op_, 0, 5, edit_w(11) + S(18), edit_h(), E_);
        map_.create(this);
        map_.on_pick = [this](const Str& code) { pick(code.empty() || valid_section(code) ? code : Str()); };
        R->add(map_.hwnd, 1, 0, RW, small_ ? S(280) : S(330), NSEW, 1, 1, {0, S(4), 0, 0});
        detail_ = label("Click a section for the stations worked there.", nullptr, SS_NOPREFIX | SS_ENDELLIPSIS);
        R->add(detail_, 2, 0, RW, line_h() + S(4), EW, 1, 1, {0, S(4), 0, 0});
        worked_lbl_ = label("", f_bold, SS_NOPREFIX | SS_ENDELLIPSIS);
        R->add(worked_lbl_, 3, 0, RW, line_h(f_bold) + S(4), EW, 1, 1, {0, S(6), 0, S(2)});
        block_.create(this);
        block_.on_pick = [this](const Str& code) { pick(code); };
        block_.compact = small_;
        if (!K.mx) block_.skip = map_.skip = {"MX"};
        R->add(block_.hwnd, 4, 0, RW, block_.height_for(RW), EW);

        // as tall as the map column needs (the bottom ends at the MX / DX row); Window::show then keeps it on the screen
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
        on_command(cls_, [this](int code) { if (code == EN_CHANGE) hop(cls_, sect_); });
        // only sections on the approved list: flagged as soon as no section starts with what is typed, and when leaving the box
        on_command(sect_, [this](int code) {
            if (code == CBN_EDITCHANGE || code == CBN_SELCHANGE) {
                check_dupe();
                Str v = u::upper(u::trim(code == CBN_SELCHANGE ? Str() : combo_text(sect_)));
                if (code == CBN_SELCHANGE) {
                    int i = (int)SendMessageW(sect_, CB_GETCURSEL, 0, 0);
                    if (i >= 0 && i < (int)sections().size()) v = sections()[i];
                }
                if (valid_section(v) && v != sel_sect_) pick(v);
            }
            if (code == CBN_KILLFOCUS) {
                Str v = u::upper(u::trim(combo_text(sect_)));
                if (v != combo_text(sect_)) set_text(sect_, v);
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
    Str auto_call_, auto_cls_, auto_sect_;   // the exchange filled in from this log, and for whom
    bool call_red_ = false;              // the Callsign box is red: a dupe, or possibly one
    HWND found_lbl_ = nullptr, map_band_ = nullptr, map_op_ = nullptr, detail_ = nullptr, worked_lbl_ = nullptr;
    sectmap::MapView map_;
    sectmap::ListBlock block_;
    Str sel_sect_;
    Row found_;          // what the lookup found for found_call_
    Str found_call_;
    int lk_seq_ = 0;
    HWND head_, call_, cls_, sect_, band_, freq_, mode_, rsts_, rstr_, pwr_, op_, notes_, info_, log_btn_, score_;
    Str main_freq_, main_mode_;
    bool really_close_ = false;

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
        if (u::get(s, K.key("sect")).empty())
            after(300, [this]() {
                info(this, "Set up your " + K.title + " exchange first: class, " + u::lower(K.cat_label) + " and section.");
                new EventSettings(this, score(rows_, ev_).done, [this]() { open_log(); });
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
        else when = "over - " + K.due;
        set_text(head_, my_call() + "   sends  " + my_exchange() + "      " + ev_.when() + "      " + when);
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
            if (!m.empty() && GetFocus() != mode_ && !mode_group(m).empty()) { set_combo(mode_, u::upper(m)); mode_picked(); }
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
        hop(call_, cls_);
        Str call = u::upper(u::trim(text(call_)));
        // an exchange filled in for another callsign goes away with it, unless it was changed by hand
        if (!auto_call_.empty() && call != auto_call_) {
            if (text(cls_) == auto_cls_ && combo_text(sect_) == auto_sect_) { set_text(cls_, ""); set_text(sect_, ""); }
            auto_call_.clear();
        }
        // worked before (another band or mode): their exchange is the same all weekend
        if (call.size() >= 3 && u::trim(text(cls_)).empty())
            for (auto& q : rows_)
                if (u::upper(u::get(q, "call")) == call) {
                    set_text(cls_, u::get(q, "class"));
                    set_text(sect_, u::get(q, "arrl_sect"));
                    auto_call_ = call; auto_cls_ = text(cls_); auto_sect_ = combo_text(sect_);
                    break;
                }
        check_dupe();
        if (call != found_call_) { found_.clear(); found_call_.clear(); set_text(found_lbl_, ""); }
        int seq = ++lk_seq_;
        if (call.size() >= 3 && call_valid(call)) after(500, [this, seq, call]() { if (seq == lk_seq_) look_up(call); });
    }
    // the station in the main log (name, location) and the callbook / QRZ; class and section always come from this year
    void look_up(const Str& call) {
        if (u::upper(u::trim(text(call_))) != call) return;
        Row base;
        Str last_time;
        try {
            for (auto& p : host::previous(call)) {
                for (auto& k : FILL) if (base[k].empty()) base[k] = u::get(p, k);
                if (last_time.empty() && u::upper(u::get(p, "contest_id")) == K.id)   // shown only; class and section are not copied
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
        if (!u::get(found_, "gridsquare").empty()) parts.push_back(u::get(found_, "gridsquare"));
        if (!last_time.empty()) parts.push_back("last " + K.brief + " " + last_time);
        if (!sources.empty()) parts.push_back("(" + sources + ")");
        set_text(found_lbl_, u::join(parts, "  -  "));
    }
    bool in_event(int64_t t) const { return t >= ev_.start && t <= ev_.end; }
    // "" or why this contact would be a dupe
    Str dupe_of(const Str& call, const Str& band, const Str& g, long long skip_id = -1, int64_t when = 0) {
        if (!in_event(when ? when : u::to_epoch(u::utc_now()))) return "";   // practice: no dupe check
        for (auto& q : rows_) {
            if (!in_event(qso_time(q))) continue;
            if (skip_id >= 0 && u::to_int(u::get(q, "id")).value_or(0) == skip_id) continue;
            if (u::upper(u::get(q, "call")) == call && u::get(q, "band") == band &&
                mode_group(adif_to_display_mode(u::get(q, "mode"), u::get(q, "submode"))) == g)
                return "DUPE: " + call + " was worked on " + band + " " + group_name(g) + " at " + fmt_time(u::get(q, "time_on")) + "Z";
        }
        return "";
    }
    // W1AW/4, VE3/W1AW -> W1AW: the longest part
    // "" or why this may be a dupe although it can be logged: the same station with another prefix or suffix, or,
    // while practicing, a practice contact on the same band and mode
    Str possible_dupe(const Str& call, const Str& band, const Str& g) {
        if (g.empty()) return "";
        bool practice = !in_event(u::to_epoch(u::utc_now()));
        for (auto& q : rows_) {
            Str c = u::upper(u::get(q, "call"));
            if (in_event(qso_time(q)) == practice || base_call(c) != base_call(call) || u::get(q, "band") != band ||
                mode_group(adif_to_display_mode(u::get(q, "mode"), u::get(q, "submode"))) != g) continue;
            return "Possible dupe: " + c + " on " + band + " " + group_name(g) + (practice ? " (practice)" : "") + " - OK to log";
        }
        return "";
    }
    void check_dupe() {
        Str call = u::upper(u::trim(text(call_)));
        Str g = mode_group(combo_text(mode_));
        Str msg;
        bool bad = false;
        Str sect = u::upper(u::trim(combo_text(sect_)));
        Str maybe = call.size() >= 3 ? possible_dupe(call, combo_text(band_), g) : Str();
        bool red = !maybe.empty() || (call.size() >= 3 && !dupe_of(call, combo_text(band_), g).empty());
        if (red != call_red_) {
            call_red_ = red;
            if (red) color(call_, RGB(0xFF, 0xFF, 0xFF), RGB(0xC0, 0x30, 0x30));
            else { uncolor(call_); InvalidateRect(call_, nullptr, TRUE); }
        }
        if (g.empty() && !combo_text(mode_).empty()) { msg = combo_text(mode_) + " is a WSJT mode: not allowed in " + K.title; bad = true; }
        else if (!sect.empty() && !valid_section(sect) &&
                 !(GetFocus() == sect_ || GetParent(GetFocus()) == sect_) ) { msg = sect + " is not a " + K.title + " section (ARRL/RAC section, " + (K.mx ? "MX " : "") + "or DX)"; bad = true; }
        else if (!sect.empty() && !valid_section(sect) && !std::any_of(sections().begin(), sections().end(), [&](const Str& v) { return u::starts(v, sect); })) {
            msg = sect + " is not a " + K.title + " section (ARRL/RAC section, " + (K.mx ? "MX " : "") + "or DX)"; bad = true;
        }
        else if (call.size() >= 3) {
            msg = dupe_of(call, combo_text(band_), g);
            bad = !msg.empty();
            if (!bad && !maybe.empty()) msg = maybe;
            else if (!bad) {
                StrVec worked;
                for (auto& q : rows_)
                    if (u::upper(u::get(q, "call")) == call && in_event(qso_time(q)))
                        worked.push_back(u::get(q, "band") + " " + group_name(mode_group(adif_to_display_mode(u::get(q, "mode"), u::get(q, "submode")))));
                msg = worked.empty() ? "New station" : "Worked on " + u::join(worked, ", ") + " - new band/mode, OK to log";
            }
        }
        set_text(info_, msg);
        if (bad) color(info_, RGB(0xFF, 0xFF, 0xFF), RGB(0xC0, 0x30, 0x30));
        else uncolor(info_);
        enable(log_btn_, !bad);
    }
    void clear() {
        for (HWND h : {call_, cls_, notes_}) set_text(h, "");
        found_.clear();
        found_call_.clear();
        set_text(found_lbl_, "");
        set_text(sect_, "");
        mode_picked();
        SetFocus(call_);
    }
    void log_it() {
        Str call = u::upper(u::trim(text(call_))), cls = u::upper(u::trim(text(cls_))), sect = u::upper(u::trim(combo_text(sect_)));
        Str band = combo_text(band_), mode = u::upper(u::trim(combo_text(mode_))), f = u::trim(text(freq_));
        Str g = mode_group(mode);
        auto fail = [&](const Str& m, HWND h) { warn(this, m); SetFocus(h); };
        Str prob = contact_problem(call, cls, sect, band, f, mode, my_call());
        if (!prob.empty()) {
            HWND h = u::starts(prob, "Class") ? cls_ : u::starts(prob, "Section") ? sect_ : u::starts(prob, K.title) ? band_
                   : u::starts(prob, "The freq") ? freq_ : u::starts(prob, "WSJT") ? mode_ : call_;
            return fail(prob, h);
        }
        refresh();   // another computer may have just logged it
        Str d = dupe_of(call, band, g);
        if (!d.empty()) { check_dupe(); return fail(d + ".\n\nA station counts once per band and mode group.", call_); }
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
        q["class"] = cls;
        q["arrl_sect"] = sect;
        q["srx_string"] = cls + " " + sect;
        q["stx_string"] = my_exchange();
        q["contest_id"] = K.id;
        q["station_callsign"] = my_call();
        q["my_gridsquare"] = u::get(host::settings, "my_gridsquare");
        q["n3fjp_initials"] = u::upper(u::trim(text(op_)));
        q["notes"] = u::trim(text(notes_));
        if (found_call_ == call)
            for (auto& k : FILL) if (!u::get(found_, k).empty()) q[k] = u::get(found_, k);
        try {
            log_->add(q);
        } catch (host::Offline&) {
            warn(this, "The server computer cannot be reached, so " + call + " was not logged. Write it down and log it when the "
                       "server is back.");
            return;
        }
        host::status(K.brief + ": logged " + call + " " + cls + " " + sect + " on " + band + " " + group_name(g) +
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
        std::set<Str> seen;
        std::vector<Row> oldest_first(rows_.rbegin(), rows_.rend());
        std::map<long long, Str> pts;
        for (auto& q : oldest_first) {
            long long id = u::to_int(u::get(q, "id")).value_or(0);
            if (!in_event(qso_time(q))) { pts[id] = "practice"; continue; }
            Str g = mode_group(adif_to_display_mode(u::get(q, "mode"), u::get(q, "submode")));
            bool first = seen.insert(u::upper(u::get(q, "call")) + "|" + u::get(q, "band") + "|" + g).second;
            pts[id] = first ? std::to_string(points(g)) : "dupe 0";
        }
        for (auto& q : rows_) {
            long long id = u::to_int(u::get(q, "id")).value_or(0);
            ids.push_back(id);
            out.push_back({fmt_date(u::get(q, "qso_date")), fmt_time(u::get(q, "time_on")), u::get(q, "call"), u::get(q, "class"),
                           u::get(q, "arrl_sect"), u::get(q, "band"), adif_to_display_mode(u::get(q, "mode"), u::get(q, "submode")),
                           u::get(q, "freq"), u::get(q, "rst_sent"), u::get(q, "rst_rcvd"), u::get(q, "tx_pwr"),
                           u::get(q, "n3fjp_initials"), pts[id], u::get(q, "notes")});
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
        update_sections();
        Score sc = score(rows_, ev_);
        set_text(score_, K.score_text(sc) + (sc.practice ? "      Practice contacts: " + std::to_string(sc.practice) : Str()) +
                             (host::server_lost() ? "      SERVER NOT REACHABLE" : Str()));
        check_dupe();
    }
    // contacts that count towards sections: the event's, or before the event the practice ones
    bool counts_now(const Row& q) const {
        int64_t t = qso_time(q);
        return in_event(t) || u::to_epoch(u::utc_now()) < ev_.start;
    }
    void update_sections() {
        Str band = combo_text(map_band_), op = combo_text(map_op_);
        bool all_b = band.empty() || band == "All bands", all_o = op.empty() || op == "All operators";
        std::map<Str, int> n;
        for (auto& q : rows_) {
            if (!counts_now(q)) continue;
            if (!all_b && u::get(q, "band") != band) continue;
            Str i = u::upper(u::get(q, "n3fjp_initials"));
            if (!all_o && !(i == op || (i.empty() && op == "(none)"))) continue;
            n[u::upper(u::get(q, "arrl_sect"))]++;
        }
        int done = 0;
        int total = 0;
        for (auto& sct : sections()) if (valid_section(sct)) { total++; if (n.count(sct)) done++; }
        map_.set(n, sel_sect_);
        block_.set(n, sel_sect_);
        Str which = (all_b ? Str("all bands") : band) + ", " + (all_o ? Str("all operators") : "operator " + op);
        set_text(worked_lbl_, u::fmt("Sections worked: %d of %d", done, total) + "   (" + which + ")");
        if (!sel_sect_.empty()) show_detail();
    }
    void pick(const Str& code) {
        sel_sect_ = code;
        update_sections();
        if (code.empty()) set_text(detail_, "Click a section for the stations worked there.");
    }
    void show_detail() {
        Str band = combo_text(map_band_), op = combo_text(map_op_);
        bool all_b = band.empty() || band == "All bands", all_o = op.empty() || op == "All operators";
        StrVec who;
        for (auto& q : rows_) {
            if (!counts_now(q) || u::upper(u::get(q, "arrl_sect")) != sel_sect_) continue;
            if (!all_b && u::get(q, "band") != band) continue;
            Str i = u::upper(u::get(q, "n3fjp_initials"));
            if (!all_o && !(i == op || (i.empty() && op == "(none)"))) continue;
            who.push_back(u::get(q, "call") + " " + u::get(q, "band") + " " +
                          group_name(mode_group(adif_to_display_mode(u::get(q, "mode"), u::get(q, "submode")))));
        }
        Str t = sel_sect_ + " - " + sectmap::name(sel_sect_) + ":  ";
        t += who.empty() ? Str("not worked yet") + (all_b ? "" : " on " + band) : u::join(who, ", ");
        set_text(detail_, t);
    }
    void edit_sel() {
        auto sel = list_.selected();
        if (sel.empty()) { info(this, "Highlight a contact in the list first (or double-click it)."); return; }
        long long id = list_.id(sel[0]);
        std::optional<Row> q;
        try { q = log_->get(id); } catch (std::exception&) {}
        if (!q) { warn(this, "That contact is no longer in the log (another computer may have deleted it)."); refresh(); return; }
        new EditContact(this, log_.get(), *q,
                    [this](long long skip, const Str& c, const Str& b, const Str& g, int64_t t) {
                        refresh();
                        return dupe_of(c, b, g, skip, t);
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
        for (auto it = rows_.rbegin(); it != rows_.rend(); ++it) if (in_event(qso_time(*it))) v.push_back(*it);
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
                Score sc = score(rows_, ev_);
                Str ex = u::trim(u::get(s, K.key("class_n"), "1")) + u::get(s, K.key("cat"), K.letter), sect = u::get(s, K.key("sect"));
                Str o = "START-OF-LOG: 3.0\r\n";
                o += "LOCATION: " + sect + "\r\n";
                o += "CALLSIGN: " + call + "\r\n";
                if (!u::get(s, K.key("club")).empty()) o += "CLUB: " + u::get(s, K.key("club")) + "\r\n";
                o += "CONTEST: " + K.id + "\r\n";
                Str pw = u::get(s, K.key("power"), "LOW");
                o += "CATEGORY-POWER: " + Str(pw == "QRP" ? "QRP" : pw == "HIGH" ? "HIGH" : "LOW") + "\r\n";
                o += "CLAIMED-SCORE: " + std::to_string(sc.claimed) + "\r\n";
                Str ops = u::get(s, K.key("ops"));
                o += "OPERATORS: " + (ops.empty() ? call : ops) + "\r\n";
                Str nm = u::get(s, K.key("name"), u::get(s, "my_name"));
                if (nm.empty()) nm = u::get(s, "my_name");
                if (!nm.empty()) o += "NAME: " + nm + "\r\n";
                o += "X-EXCHANGE: " + ex + "\r\n";
                if (!u::get(s, K.key("email")).empty()) o += "EMAIL: " + u::get(s, K.key("email")) + "\r\n";
                o += "CREATED-BY: " + host::program() + "\r\n";
                for (auto& q : rows) {
                    Str d = u::get(q, "qso_date"), t = u::get(q, "time_on");
                    Str g = mode_group(adif_to_display_mode(u::get(q, "mode"), u::get(q, "submode")));
                    o += u::fmt("QSO: %5s %s %s-%s-%s %s %-13s %-3s %-4s %-13s %-3s %s\r\n", cab_freq(q).c_str(), g.c_str(),
                                d.substr(0, 4).c_str(), d.substr(4, 2).c_str(), d.substr(6, 2).c_str(), t.substr(0, 4).c_str(),
                                call.c_str(), ex.c_str(), sect.c_str(), u::upper(u::get(q, "call")).c_str(),
                                u::get(q, "class").c_str(), u::get(q, "arrl_sect").c_str());
                }
                o += "END-OF-LOG: \r\n";
                if (!u::write_file(path, o)) throw std::runtime_error("Cannot write " + path);
            }
        } catch (std::exception& e) { error(this, e.what()); return; }
        info(this, "Saved " + std::to_string(rows.size()) + " contact(s) to\n" + path +
                       "\n\n" + K.after_export(fname));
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
    g_window = new FieldDayWindow();
}
}  // namespace

ContestModule fieldday_module(Rules rules) {
    K = std::move(rules);
    ContestModule m;
    m.prefix = K.prefix;
    m.open = open_window;
    m.settings_changed = []() { if (g_window && g_window->hwnd) g_window->settings_changed(); };
    m.log_changed = [](const Str& log) { if (g_window && g_window->hwnd) g_window->changed(log); };
    m.dates = [](int year) {
        Event e = event_for(year);
        return std::vector<ContestModule::When>{{K.title, e.start, e.end, K.due_day}};
    };
    return m;
}
