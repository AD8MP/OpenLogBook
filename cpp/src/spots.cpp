#include "spots.h"
#include "app.h"
#include "net.h"
#include "clusters.h"
#include "mapview.h"
#include "qrz.h"
#include "database.h"
#include <algorithm>
#include <cmath>
using namespace ui;

// Spots come from Spothole (https://spothole.app), which gathers the DX cluster network, POTA, SOTA and Tiles on
// the Air and offers them to other programs. Its conditions: name the program in the user agent (net.cpp does), ask
// at a sensible rate, and only for spots not seen yet (received_since). The DX clusters the user turned on in
// Settings > Spotting (clusters.cpp) feed the same list; a station both report is shown once.
static const char* FEED = "https://spothole.app/api/v3/spots?source=Cluster,POTA,SOTA,Tiles"
                          "&fields=dx_call,dx_name,dx_country,dx_grid,dx_latitude,dx_longitude,de_call,mode,mode_source,freq,comment,"
                          "qrt,activities,activity_refs,time,received_time,source";
static const int POLL_S = 60, MIN_GAP_S = 10, MAX_AGE_S = 3600;

Str spot_mode(const Str& mode0, const Str& comment) {
    Str m = u::upper(u::trim(mode0));
    static const std::map<Str, Str> same = {{"PHONE", "SSB"}, {"FSK", "RTTY"}, {"PSK", "PSK31"}, {"MFSK", ""}, {"CWR", "CW"}};
    auto it = same.find(m);
    if (it != same.end()) m = it->second;
    if (std::find(MODES().begin(), MODES().end(), m) != MODES().end()) return m;
    // "DATA", "DV" or nothing: the comment often names the mode
    Str c = " " + u::upper(comment) + " ";
    for (char& ch : c) if (!isalnum((unsigned char)ch)) ch = ' ';
    static const std::set<Str> plain = {"SSB", "USB", "LSB", "CW", "FM"};
    for (auto& k : MODES()) {
        if (k == "AM" || (!m.empty() && plain.count(k))) continue;   // "9 AM" is no mode; DATA is never SSB
        if (u::contains(c, " " + k + " ")) return k;
    }
    return "";
}
double spot_dial_freq(double mhz, const Str& mode) {
    static const double ft8[] = {1.840, 3.573, 5.357, 7.074, 10.136, 14.074, 18.100, 21.074, 24.915, 28.074, 50.313, 144.174};
    static const double ft4[] = {3.575, 7.0475, 10.140, 14.080, 18.104, 21.140, 24.919, 28.180, 50.318, 144.170};
    auto snap = [&](const double* a, size_t n) {
        for (size_t i = 0; i < n; i++) if (mhz > a[i] - 0.00005 && mhz <= a[i] + 0.0031) return a[i];
        return mhz;
    };
    if (mode == "FT8") return snap(ft8, sizeof ft8 / sizeof *ft8);
    if (mode == "FT4") return snap(ft4, sizeof ft4 / sizeof *ft4);
    return mhz;
}
// Phone starts where the US rules allow it; CW and data, which share the rest, are split by custom (ARRL's band plan).
Str us_plan_mode(double mhz) {
    const double f = mhz + 1e-6;   // the dial frequency itself counts
    if (f < 7.0486 || f > 7.0510)   // up to 7.0506 could be FT4, but 7.050 is mostly CW
        for (auto m : {"FT8", "FT4"}) if (spot_dial_freq(f, m) != f) return m;
    struct Part { double lo, hi; const char* mode; };
    static const Part parts[] = {
        {1.800, 1.838, "CW"}, {1.838, 1.843, "DATA"}, {1.843, 2.000, "SSB"},
        {3.500, 3.570, "CW"}, {3.570, 3.600, "DATA"}, {3.600, 4.000, "SSB"},
        {5.330, 5.410, "SSB"},
        {7.000, 7.070, "CW"}, {7.070, 7.125, "DATA"}, {7.125, 7.300, "SSB"},
        {10.100, 10.130, "CW"}, {10.130, 10.150, "DATA"},
        {14.000, 14.070, "CW"}, {14.070, 14.112, "DATA"}, {14.112, 14.150, "CW"}, {14.150, 14.350, "SSB"},
        {18.068, 18.095, "CW"}, {18.095, 18.110, "DATA"}, {18.110, 18.168, "SSB"},
        {21.000, 21.070, "CW"}, {21.070, 21.110, "DATA"}, {21.110, 21.200, "CW"}, {21.200, 21.450, "SSB"},
        {24.890, 24.915, "CW"}, {24.915, 24.930, "DATA"}, {24.930, 24.990, "SSB"},
        {28.000, 28.070, "CW"}, {28.070, 28.189, "DATA"}, {28.189, 28.300, "CW"}, {28.300, 29.500, "SSB"}, {29.500, 29.700, "FM"},
        {50.000, 50.100, "CW"}, {50.100, 51.000, "SSB"}, {51.000, 54.000, "FM"},
        {144.000, 144.100, "CW"}, {144.100, 144.300, "SSB"}, {144.300, 148.000, "FM"}};
    for (auto& p : parts) if (f >= p.lo && f < p.hi) return p.mode;
    return "";
}
Str spot_freq_text(double mhz) {
    return mhz_text(mhz);
}
static Str one_line(Str s) {
    for (char& c : s) if ((unsigned char)c < 32) c = ' ';
    return u::trim(s);
}
static Str clean_grid(Str g) {   // "" unless it is a real grid square of 4 or 6 characters
    g = g.substr(0, 6);
    if (g.size() < 4) return "";
    g = u::upper(g.substr(0, 4)) + u::lower(g.substr(4));
    return grid_to_latlon(g) ? g : "";
}
bool parse_spots(const Str& text, std::vector<Spot>& out) {
    bool ok = false;
    Json j = Json::parse(text, &ok);
    if (!ok || j.t != Json::Array) return false;
    for (auto& x : j.a) {
        Spot s;
        s.call = u::upper(u::replace_all(one_line(x["dx_call"].str()), " ", ""));
        s.received = x["received_time"].num();
        s.time = (int64_t)x["time"].num();
        if (s.call.empty() || !s.time) continue;
        s.name = one_line(x["dx_name"].str());
        s.country = one_line(x["dx_country"].str());
        if (s.country == "United States of America") s.country = "United States";
        s.de = u::upper(one_line(x["de_call"].str()));
        s.comment = one_line(x["comment"].str());
        s.qrt = x["qrt"].t == Json::Bool && x["qrt"].b;
        s.raw_mode = u::upper(one_line(x["mode"].str()));
        // a mode only guessed from the band plan gives way to one named in the comment
        const bool named = !s.raw_mode.empty() && x["mode_source"].str() != "BANDPLAN";
        if (!named) s.mode = spot_mode("", s.comment);
        s.guessed = !named && s.mode.empty();
        if (s.mode.empty()) s.mode = spot_mode(s.raw_mode, s.comment);
        s.mhz = x["freq"].num() / 1e6;
        if (x["dx_latitude"].t == Json::Num && x["dx_longitude"].t == Json::Num) {
            s.lat = x["dx_latitude"].n; s.lon = x["dx_longitude"].n; s.has_pos = true;
        }
        Str src = x["source"].str();
        s.type = src == "POTA" || src == "SOTA" || src == "Tiles" ? src : "DX";
        // a cluster spot that names a park, summit or tile belongs with those
        if (s.type == "DX")
            for (auto& r : x["activity_refs"].a) {
                Str a = r["activity"].str();
                if (a == "POTA" || a == "SOTA" || a == "Tiles") { s.type = a; break; }
            }
        for (Str t : {"POTA", "SOTA", "Tiles", "WWFF"}) {   // WWFF is never the spot's type, but is kept with it
            StrVec refs, names, named;
            Str grid;
            for (auto& r : x["activity_refs"].a) {
                if (r["activity"].str() != t) continue;
                Str id = u::upper(one_line(r["id"].str())), nm = one_line(r["name"].str());
                if (id.empty() || std::find(refs.begin(), refs.end(), id) != refs.end()) continue;
                refs.push_back(id);
                named.push_back(nm.empty() || nm == id ? id : id + " " + nm);
                if (!nm.empty() && nm != id) names.push_back(nm);
                if (grid.empty()) grid = one_line(r["grid"].str());
            }
            if (t == s.type) {
                s.ref = u::join(refs, ",");
                s.place = u::join(names, ", ");
                if (grid.empty()) grid = one_line(x["dx_grid"].str());
                s.grid = grid = clean_grid(grid);
            }
            if (!refs.empty()) s.refs.push_back({t, u::join(refs, ","), clean_grid(grid), u::join(named, ", ")});
        }
        out.push_back(s);
    }
    return true;
}

// ------------------------------------------------------------------ one station, several programs
// The newest POTA, SOTA and Tiles references heard for each station (W1ABC and W1ABC/P are the same one), kept apart
// from the list, which hides and replaces spots.
struct Heard {
    Str refs, grid;
    int64_t time = 0;    // newest report
    int64_t moved = 0;   // when it changed to the references it has now; 0 = it has had them all along
    bool gone = false;   // reported QRT
};
static std::map<Str, std::map<Str, Heard>> g_heard;   // base call -> type -> references
static bool share_ref(const Str& a, const Str& b) {
    for (auto& x : u::split(a, ',', true)) for (auto& y : u::split(b, ',', true)) if (x == y) return true;
    return false;
}
static void note_refs(const Spot& s) {
    for (auto& r : s.refs) {
        Heard& h = g_heard[base_call(s.call)][r.type];
        if (s.time < h.time) continue;
        h.time = s.time;
        h.gone = s.qrt;
        if (s.qrt && !h.refs.empty()) continue;
        if (!h.refs.empty() && !share_ref(h.refs, r.refs)) h.moved = s.time;
        h.refs = r.refs;
        if (!r.grid.empty() || h.moved == s.time) h.grid = r.grid;
    }
}
static void forget_refs(int64_t before) {
    for (auto it = g_heard.begin(); it != g_heard.end();) {
        for (auto t = it->second.begin(); t != it->second.end();) t = t->second.time < before ? it->second.erase(t) : std::next(t);
        it = it->second.empty() ? g_heard.erase(it) : std::next(it);
    }
}
std::vector<SpotRef> spot_also(const Spot& s) {
    std::vector<SpotRef> out;
    if (s.type == "DX") return out;
    auto st = g_heard.find(base_call(s.call));
    const Heard* own = nullptr;
    if (st != g_heard.end()) {
        auto o = st->second.find(s.type);
        if (o != st->second.end()) own = &o->second;
    }
    bool old = own && !share_ref(own->refs, s.ref);   // it has gone to another park since this spot
    auto here = grid_to_latlon(s.grid);
    for (Str t : {"POTA", "SOTA", "Tiles"}) {
        if (t == s.type) continue;
        SpotRef r;
        for (auto& x : s.refs) if (x.type == t) r = x;   // named in this very spot
        if (st != g_heard.end() && !old) {
            auto i = st->second.find(t);
            if (i != st->second.end()) {
                const Heard& h = i->second;
                if (h.gone) r = SpotRef();
                else if (h.moved <= s.time && (!own || h.time >= own->moved)) {   // not from before or after a move
                    auto there = grid_to_latlon(h.grid);
                    bool apart = here && there && path_info(here->lat, here->lon, there->lat, there->lon).dist_km > 200;   // one call, two stations
                    if (!apart) r = {t, h.refs, h.grid, ""};
                }
            }
        }
        if (!r.refs.empty()) out.push_back(r);
    }
    return out;
}

// ------------------------------------------------------------------ spot map
// Where a spotted station is: the grid sent with the spot, else the newest grid (or lat/lon) for that call in the log,
// else its state from the offline callbook (FCC / ISED), else the feed's or cty.dat's position (country). No lookups
// on the Internet. Kept per call for the session.
struct SpotPlace { double lat = 0, lon = 0; bool ok = false, approx = true; Str from; };
static SpotPlace spot_place(App* app, const Spot& s) {
    SpotPlace r;
    if (auto ll = grid_to_latlon(s.grid)) {
        r.lat = ll->lat; r.lon = ll->lon; r.ok = true; r.approx = false; r.from = "grid " + s.grid + " from the spot";
        return r;
    }
    static std::map<Str, SpotPlace> cache;
    static std::unique_ptr<Db> cbconn;
    if (cache.size() > 20000) cache.clear();
    auto it = cache.find(s.call);
    if (it == cache.end()) {
        SpotPlace p;
        Str base = base_call(s.call);
        try {
            for (auto& c : base == s.call ? StrVec{s.call} : StrVec{s.call, base}) {
                auto rows = app->log->conn.query(
                    "SELECT gridsquare, lat, lon FROM qso WHERE call=? AND (COALESCE(gridsquare,'')<>'' OR COALESCE(lat,'')<>'') "
                    "ORDER BY qso_date DESC, time_on DESC LIMIT 1", {c});
                if (rows.empty()) continue;
                Row& q = rows[0];
                auto a = u::to_double(u::get(q, "lat")), b = u::to_double(u::get(q, "lon"));
                Str g = u::get(q, "gridsquare");
                if (a && b) { p.lat = *a; p.lon = *b; p.ok = true; p.approx = false; p.from = "from your log"; }
                else if (auto ll = grid_to_latlon(g)) { p.lat = ll->lat; p.lon = ll->lon; p.ok = true; p.approx = false; p.from = "grid " + g + " from your log"; }
                if (p.ok) break;
            }
        } catch (...) {}
        if (!p.ok && app->cb) {
            try {
                if (!cbconn) cbconn = app->cb->connect();
                auto rows = cbconn->query("SELECT state, source FROM callbook WHERE call=?", {base});
                double la, lo;
                if (!rows.empty() && region_centroid(u::get(rows[0], "state"), la, lo)) {
                    p.lat = la; p.lon = lo; p.ok = true; p.approx = true;
                    p.from = "middle of " + u::get(rows[0], "state") + " (" + (u::get(rows[0], "source") == "ISED" ? "ISED" : "FCC") + " callbook)";
                }
            } catch (...) { cbconn.reset(); }
        }
        it = cache.emplace(s.call, p).first;
    }
    if (it->second.ok) return it->second;
    if (s.has_pos) { r.lat = s.lat; r.lon = s.lon; r.ok = true; r.approx = true; r.from = "middle of " + (s.country.empty() ? Str("the country") : s.country); return r; }
    if (auto c = app->resolver->resolve(s.call)) {
        if (c->lat != 0 || c->lon != 0) { r.lat = c->lat; r.lon = c->lon; r.ok = true; r.approx = true; r.from = "middle of " + c->country; }
    }
    return r;
}
static std::vector<Spot> g_map_spots;          // what the spot map shows, by point index
static std::vector<MapPoint> g_map_points;
class SpotPanel;
static SpotPanel* g_live = nullptr;             // the spotter on screen, if any
static std::vector<Spot> g_shown;               // its list, for the band plan

// The filters, the list and the polling, inside any window.
class SpotPanel {
public:
    SpotPanel(App* app, Window* host, Grid* g, int row, bool compact) : app_(app), host_(host), compact_(compact) {
        Settings& st = app->settings;
        Pad side{compact ? S(10) : 0, 0, 0, S(compact ? 2 : 6)};
        // Line 1: type boxes, Find, Refresh. Line 2: Band, Mode, Max age, and Map under Refresh.
        Grid* top = g->add_grid(row, 0, EW, 1, 1, side);
        top->hgap = S(compact ? 6 : 8);
        top->vgap = S(compact ? 4 : 6);
        int c = 0;
        Str off = "," + u::get(st, "spot_hide") + ",";
        struct T { const char* k; const char* t; const char* brief; };
        for (auto& t : {T{"DX", "DX cluster", "DX"}, T{"POTA", "POTA", "POTA"}, T{"SOTA", "SOTA", "SOTA"},
                        T{"Tiles", "Tiles on the Air", "Tiles"}}) {
            Str name = compact ? t.brief : t.t;
            HWND h = own(host->check(name, !u::contains(off, Str(",") + t.k + ","), [this]() { remember(); fill(); }));
            type_[t.k] = h;
            top->add(h, 0, c++, text_w(name) + S(24), edit_h(), W_);
        }
        top->add(own(host->label("Find", nullptr, SS_CENTERIMAGE)), 0, c++, text_w("Find") + S(2), edit_h(), W_, 1, 1,
                 {S(compact ? 2 : 8), 0, 0, 0});
        find_ = own(host->edit());
        host->on_command(find_, [this](int code) { if (code == EN_CHANGE) fill(); });
        top->add(find_, 0, c++, edit_w(compact ? 12 : 30), edit_h(), W_);
        int span = c;
        top->col_weight(c++, 1);   // spare room goes here, not into Find
        refresh_ = own(host->button("Refresh", [this]() { fetch(true); }));
        top->add(refresh_, 0, c, button_w("Refresh"), button_h(), EW);
        HWND map = own(host->button("Map", [this]() { open_spot_map(app_); }));
        top->add(map, 1, c, button_w("Refresh"), button_h(), EW);

        Grid* line2 = top->add_grid(1, 0, W_, span);
        line2->hgap = top->hgap;
        c = 0;
        auto lab = [&](const Str& t) {
            line2->add(own(host->label(t, nullptr, SS_CENTERIMAGE)), 0, c, text_w(t) + S(2), edit_h(), W_, 1, 1, {c ? S(compact ? 5 : 8) : 0, 0, 0, 0});
            c++;
        };
        auto pick = [&](const StrVec& v, const char* key, int chars) {
            Str cur = u::get(st, key);
            HWND h = own(host->combo(v, false, std::find(v.begin(), v.end(), cur) == v.end() ? v[0] : cur, [this]() { remember(); fill(); }));
            line2->add(h, 0, c++, edit_w(chars) + S(18), edit_h(), W_);
            return h;
        };
        StrVec bands = {"All"};
        for (auto& b : BAND_NAMES()) bands.push_back(b);
        lab("Band");
        band_ = pick(bands, "spot_band", 6);
        lab("Mode");
        mode_ = pick({"All", "Phone", "CW", "Digital"}, "spot_mode", 7);
        lab("Max age");
        {
            StrVec ages = {"5 min", "10 min", "15 min", "30 min", "60 min"};
            Str cur = u::get(st, "spot_max_age", "10 min");
            age_ = own(host->combo(ages, false, std::find(ages.begin(), ages.end(), cur) == ages.end() ? Str("10 min") : cur,
                                   [this]() { remember(); fill(); }));
            line2->add(age_, 0, c++, edit_w(compact ? 5 : 6) + S(18), edit_h(), W_);
        }

        int lr = row + 1;
        list_.attach(host, own(host->listview(LVS_SINGLESEL)));
        if (compact)   // what matters first; the rest is a scroll to the right
            list_.columns({"Callsign", "Freq " + freq_unit(), "Mode", "Type", "Reference", "Age min", "Distance", "Country", "Place / name",
                           "Band", "UTC", "Spotter", "Comment", "Via"},
                          {84, 82, 56, 48, 90, 64, 66, 110, 180, 46, 46, 80, 240, 130});
        else
            list_.columns({"UTC", "Age min", "Type", "Callsign", "Freq " + freq_unit(), "Band", "Mode", "Reference", "Place / name", "Country",
                           "Distance", "Spotter", "Comment", "Via"},
                          {46, 66, 46, 92, 84, 46, 50, 92, 190, 120, 72, 80, 240, 130});
        list_.on_click = [this](int r) { use(r); };
        g->add(list_.hwnd, lr, 0, S(compact ? 200 : 700), S(compact ? 120 : 300), NSEW, 1, 1, {side.l, 0, 0, 0});
        g->col_weight(0, 1);
        g->row_weight(lr, 1);
        Grid* bot = g->add_grid(lr + 1, 0, EW, 1, 1, {side.l, S(compact ? 2 : 6), 0, 0});
        bot->col_weight(0, 1);
        status_ = own(host->label("Getting spots...", compact ? f_small : nullptr, SS_ENDELLIPSIS | SS_NOPREFIX));
        bot->add(status_, 0, 0, S(compact ? 120 : 400), line_h(), EW);
        // The mode of spots that name none. In the main window the lines above are full, so it goes under the list.
        const Str plan = compact ? "US band plan for mode" : "Use US band plan for mode";
        plan_ = own(host->check(plan, u::get(st, "spot_us_plan") == "1", [this]() { remember(); fill(); }));
        if (compact) bot->add(plan_, 0, 1, text_w(plan) + S(24), line_h(), W_, 1, 1, {S(6), 0, 0, 0});
        else line2->add(plan_, 0, c, text_w(plan) + S(24), edit_h(), W_, 1, 1, {S(8), 0, 0, 0});
        g_live = this;
        clusters_run(true, app->settings);   // the clusters turned on in Settings > Spotting
        timer_ = host->set_timer(1000, [this]() { tick(); });
        fetch(false);
    }
    void units_changed() {   // View > Frequency
        std::wstring t = u::W("Freq " + freq_unit());
        LVCOLUMNW c{};
        c.mask = LVCF_TEXT;
        c.pszText = &t[0];
        ListView_SetColumn(list_.hwnd, compact_ ? 1 : 4, &c);
        fill();
    }
    ~SpotPanel() {
        *alive_ = false;
        if (g_live == this) {
            g_live = nullptr;
            if (MapWindow* mw = app_->spot_map) {
                mw->update_points(g_map_points, "The DX spotter is off, so this map is not updating. Turn it on in Tools > DX spots.", true);
                mw->set_title("OpenLogBook - DX spot map (not updating)");
            }
        }
        clusters_run(false, app_->settings);
        if (!host_->hwnd || !IsWindow(host_->hwnd)) return;   // the window took them along
        host_->kill_timer(timer_);
        for (HWND h : ctl_) if (IsWindow(h)) DestroyWindow(h);
    }
    void focus() { SetFocus(list_.hwnd); }
    StrVec together(const Spot& s) const {
        std::vector<std::pair<int64_t, Str>> found;
        Str me = base_call(s.call), band = freq_to_band(s.mhz);
        for (auto& [k, e] : spots_) {
            if (e.qrt || e.mhz <= 0 || std::fabs(e.mhz - s.mhz) > 0.0011 || freq_to_band(e.mhz) != band) continue;
            if (std::llabs(e.time - s.time) > 1800 || base_call(e.call) == me) continue;
            bool same = false;
            for (auto& a : s.refs)
                for (auto& b : e.refs)
                    if (a.type == b.type && share_ref(a.refs, b.refs)) same = true;
            if (!same) continue;
            bool have = false;
            for (auto& f : found) if (base_call(f.second) == base_call(e.call)) { have = true; if (e.time > f.first) f = {e.time, e.call}; }
            if (!have) found.push_back({e.time, e.call});
        }
        std::sort(found.begin(), found.end(), [](auto& a, auto& b) { return a.first > b.first; });
        StrVec out;
        for (auto& f : found) out.push_back(f.second);
        return out;
    }
    void reports_of(const Str& base, std::vector<Spot>& out) const {
        for (auto& kv : spots_) if (base_call(kv.second.call) == base) out.push_back(kv.second);
    }
    void feed_map() {   // the stations in the list, on the map
        MapWindow* mw = app_->spot_map;
        if (!mw) return;
        mw->home = grid_to_latlon(app_->my_grid());
        mw->home_call = u::get(app_->settings, "station_callsign");
        mw->units = u::get(app_->settings, "units", "mi");
        int64_t now = u::to_epoch(u::utc_now());
        double max_age = 60.0 * std::max(1, std::atoi(combo_text(age_).c_str()));
        g_map_spots.clear();
        g_map_points.clear();
        int approx = 0, missing = 0;
        for (auto& s : shown_) {   // newest first
            SpotPlace pl = spot_place(app_, s);
            if (!pl.ok) { missing++; continue; }
            MapPoint p;
            p.call = s.call;
            p.lat = pl.lat; p.lon = pl.lon; p.approx = pl.approx;
            approx += pl.approx;
            p.group = s.type == "Tiles" ? "Tiles on the Air" : s.type == "DX" ? "DX cluster" : s.type;
            p.color = spot_type_color(p.group);
            p.name = s.name;
            p.country = s.country;
            p.band = freq_to_band(s.mhz);
            int64_t age = std::max<int64_t>(0, now - s.time);
            p.alpha = (BYTE)std::lround(255 - 165 * std::min(1.0, age / max_age));
            Str mode = s.mode.empty() ? s.raw_mode : s.mode;
            p.lines.push_back(u::trim((s.mhz > 0 ? freq_text(s.mhz) + " " + freq_unit() : Str("?")) + " " + mode));
            Str what = s.type == "DX" ? s.comment : u::trim(s.type + " " + s.ref + " " + s.place);
            if (!what.empty()) p.lines.push_back(what);
            p.lines.push_back(u::fmt("%d min ago", (int)(age / 60)) + (s.de.empty() ? "" : " by " + s.de) + (s.via.empty() ? "" : " via " + s.via));
            p.lines.push_back((pl.approx ? "approx.: " : "") + pl.from);
            g_map_points.push_back(p);
            g_map_spots.push_back(s);
        }
        Str st = u::commas((long long)g_map_points.size()) + " stations";
        if (approx) st += " (" + u::commas((long long)approx) + " at approximate places)";
        if (missing) st += ", " + u::commas((long long)missing) + " not placed";
        st += ".  Click one to put it in New contact.  Scroll to zoom, drag to move.";
        mw->update_points(g_map_points, st);
        mw->set_title(u::fmt("OpenLogBook - DX spot map (%d stations)", (int)g_map_points.size()));
    }
    bool enter(HWND f) {   // the arrow keys move through the list, Enter picks
        auto sel = list_.selected();
        if (f != list_.hwnd || sel.empty()) return false;
        use(sel[0]);
        return true;
    }

private:
    App* app_;
    Window* host_;
    bool compact_;
    int timer_ = 0;
    std::vector<HWND> ctl_;
    HWND own(HWND h) { ctl_.push_back(h); return h; }
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
    std::map<Str, HWND> type_;
    HWND band_ = nullptr, mode_ = nullptr, age_ = nullptr, find_ = nullptr, plan_ = nullptr, status_;
public:
    HWND refresh_ = nullptr;
private:
    ListView list_;
    std::map<Str, Spot> spots_;      // newest report of each station, per type, band and mode
    std::vector<Spot> shown_;        // list row id -> spot
    double newest_ = 0;              // received_time of the newest spot so far
    double last_try_ = -1000, next_ = 0, last_fill_ = 0;
    bool busy_ = false, pending_ = false, cluster_news_ = false;
    uint64_t cluster_seq_ = 0;
    Str cluster_text_;               // "2 of 3 clusters connected"
    Str error_;

    void tick() {
        double now = u::mono_seconds();
        if (!busy_ && now >= next_ && !IsIconic(host_->hwnd)) fetch(false);
        for (auto& s : clusters_new(cluster_seq_)) { from_cluster(s); cluster_news_ = true; }
        if (cluster_news_ && now - last_fill_ >= 3) { pending_ = true; cluster_news_ = false; }   // they may come several a second
        int up = 0, on = 0;
        clusters_count(up, on);
        Str ct = !on ? Str() : compact_ ? u::fmt("clusters %d/%d", up, on) : u::fmt("%d of %d clusters connected", up, on);
        if (ct != cluster_text_) { cluster_text_ = ct; show_status(); }
        if (!pending_ && now - last_fill_ >= 30) pending_ = true;   // ages
        if (pending_ && !pointing()) fill();
    }
    static void add_via(Str& via, const Str& name) {
        for (auto& v : u::split(via, ',', true)) if (u::trim(v) == name) return;
        via += (via.empty() ? "" : ", ") + name;
    }
    // Calls fn for the reports of the same station on the same frequency, whatever type or mode they were filed under;
    // fn returns true to drop the entry.
    template <class F> void same_station(const Spot& s, F fn) {
        Str pre = s.call + "|";
        for (auto it = spots_.lower_bound(pre); it != spots_.end() && u::starts(it->first, pre);) {
            if (std::fabs(it->second.mhz - s.mhz) <= 0.0011 && fn(it->second)) it = spots_.erase(it);
            else ++it;
        }
    }
    static Str key_of(const Spot& s) { return s.call + "|" + s.type + "|" + freq_to_band(s.mhz) + "|" + s.mode; }
    void from_cluster(Spot s) {
        if (s.type != "DX" && !s.ref.empty()) s.refs = {{s.type, s.ref, "", s.ref}};
        note_refs(s);
        bool known = false;
        same_station(s, [&](Spot& e) {   // keep the fuller entry, refresh its time
            known = true;
            add_via(e.via, s.via);
            if (s.time >= e.time) {
                e.time = s.time;
                e.de = s.de;
                e.qrt = s.qrt;
                if (!s.comment.empty()) e.comment = s.comment;
            }
            if (e.guessed && !s.guessed) { e.mode = s.mode; e.raw_mode = s.raw_mode; e.guessed = false; }   // now somebody named it
            if (e.type == "DX" && s.type != "DX") { e.type = s.type; e.ref = s.ref; e.refs = s.refs; }
            return false;
        });
        if (known) return;
        if (auto c = app_->resolver->resolve(s.call)) {
            s.country = c->country;
            s.lat = c->lat; s.lon = c->lon;
            s.has_pos = c->lat != 0 || c->lon != 0;
        }
        Spot& e = spots_[key_of(s)];
        if (e.call.empty() || e.time <= s.time) e = s;
    }
    void from_spothole(Spot s) {
        s.via = "Spothole";
        note_refs(s);
        same_station(s, [&](Spot& e) {   // a cluster was first: this report has the name and park as well
            if (u::contains(e.via, "Spothole")) return false;
            s.via += ", " + e.via;
            if (e.time > s.time) { s.time = e.time; s.qrt = e.qrt; }
            if (s.guessed && !e.guessed) { s.mode = e.mode; s.raw_mode = e.raw_mode; s.guessed = false; }
            return true;
        });
        Spot& e = spots_[key_of(s)];
        if (!e.call.empty()) {
            if (e.time > s.time) return;
            if (std::fabs(e.mhz - s.mhz) <= 0.0011) for (auto& v : u::split(e.via, ',', true)) add_via(s.via, u::trim(v));
        }
        e = s;
    }
    // Is the user about to click a row? New spots wait, so the list does not move under the mouse.
    bool pointing() {
        POINT p;
        GetCursorPos(&p);
        if (WindowFromPoint(p) != list_.hwnd) return false;
        if (GetAsyncKeyState(VK_LBUTTON) & 0x8000) return true;
        LASTINPUTINFO li{sizeof li, 0};
        return GetLastInputInfo(&li) && GetTickCount() - li.dwTime < 2000;
    }
    void fetch(bool asked) {
        double now = u::mono_seconds();
        if (busy_ || (asked && now - last_try_ < MIN_GAP_S)) return;
        busy_ = true;
        last_try_ = now;
        ui::enable(refresh_, false);
        Str url = u::env("HAMLOG_SPOT_URL").empty() ? Str(FEED) : u::env("HAMLOG_SPOT_URL");   // a local server in tests
        if (newest_ > 0) url += u::fmt("&received_since=%.6f", newest_);
        else url += u::fmt("&max_age=%d", MAX_AGE_S);
        using R = std::pair<Str, std::vector<Spot>>;   // error, spots
        auto alive = alive_;
        run_bg<R>(
            [url]() {
                R r;
                HttpResult h = http_get(url, 25000);
                if (!h.ok()) r.first = h.error.empty() ? "no answer" : h.error;
                else if (!parse_spots(h.body, r.second)) r.first = "unexpected answer from the spot server";
                return r;
            },
            [this, alive](R r) { if (*alive) got(r.first, r.second); },
            [this, alive](const Str& e) { if (*alive) got(e, {}); });
    }
    void got(const Str& err, std::vector<Spot> in) {
        if (!IsWindow(list_.hwnd)) return;   // closed while the answer was on its way
        std::stable_sort(in.begin(), in.end(), [](const Spot& a, const Spot& b) { return a.time < b.time; });   // as they happened
        busy_ = false;
        error_ = err;
        next_ = u::mono_seconds() + (err.empty() ? POLL_S : 2 * POLL_S);
        auto alive = alive_;
        host_->after(MIN_GAP_S * 1000, [this, alive]() { if (*alive) ui::enable(refresh_, true); });
        for (auto& s : in) {
            newest_ = std::max(newest_, s.received);
            from_spothole(s);
        }
        pending_ = true;
        if (!pointing()) fill();
        else show_status();
    }
    static bool phone(const Str& m) {
        static const std::set<Str> p = {"SSB", "USB", "LSB", "AM", "FM", "DSTAR", "DMR", "C4FM", "FREEDV", "M17", "PHONE", "DV"};
        return p.count(m) > 0;
    }
    bool wanted(const Spot& s) {
        if (s.qrt || !checked(type_[s.type])) return false;
        Str b = combo_text(band_), m = combo_text(mode_), k = s.mode.empty() ? s.raw_mode : s.mode;
        if (b != "All" && freq_to_band(s.mhz) != b) return false;
        if (m == "Phone" && !phone(k)) return false;
        if (m == "CW" && k != "CW") return false;
        if (m == "Digital" && (k.empty() || k == "CW" || phone(k))) return false;
        int64_t max_age = 60LL * std::max(1, std::atoi(combo_text(age_).c_str()));
        if (u::to_epoch(u::utc_now()) - s.time > max_age) return false;
        Str f = u::trim(text(find_));
        if (f.empty()) return true;
        for (auto* v : {&s.call, &s.ref, &s.place, &s.country, &s.de, &s.comment, &s.name, &s.via}) if (u::matches(*v, f)) return true;
        return false;
    }
    void fill() {
        pending_ = false;
        last_fill_ = u::mono_seconds();
        int64_t now = u::to_epoch(u::utc_now());
        for (auto it = spots_.begin(); it != spots_.end();) {
            if (now - it->second.time > MAX_AGE_S) it = spots_.erase(it);
            else ++it;
        }
        forget_refs(now - MAX_AGE_S);
        // keep the highlighted station highlighted
        Str sel_call;
        auto sel = list_.selected();
        if (!sel.empty()) {
            const Spot& s = shown_[(size_t)list_.id(sel[0])];
            sel_call = s.call;
        }
        shown_.clear();
        const bool plan = checked(plan_);
        for (auto& kv : spots_) {
            Spot s = kv.second;
            if (plan && s.guessed)
                if (Str m = us_plan_mode(s.mhz); !m.empty()) { s.raw_mode = m; s.mode = m == "DATA" ? Str() : m; }
            if (wanted(s)) shown_.push_back(std::move(s));
        }
        std::stable_sort(shown_.begin(), shown_.end(), [](const Spot& a, const Spot& b) { return a.time > b.time; });
        {   // each callsign once: its newest spot, whatever kind it is (POTA, SOTA, Tiles or DX)
            std::set<Str> seen;
            std::vector<Spot> one;
            for (auto& s : shown_) if (seen.insert(u::upper(s.call)).second) one.push_back(std::move(s));
            shown_ = std::move(one);
        }
        g_shown = shown_;
        auto home = grid_to_latlon(app_->my_grid());
        Str units = u::get(app_->settings, "units", "mi");
        std::vector<StrVec> rows;
        std::vector<long long> ids;
        std::set<long long> keep;
        for (size_t i = 0; i < shown_.size(); i++) {
            const Spot& s = shown_[i];
            Str dist;
            if (home && s.has_pos) dist = fmt_dist(path_info(home->lat, home->lon, s.lat, s.lon).dist_km, units);
            Str utc = u::strftime_dt(u::from_epoch(s.time), "%H:%M"), age = std::to_string(std::max<int64_t>(0, (now - s.time) / 60));
            Str khz = s.mhz > 0 ? freq_text(s.mhz) : "", band = freq_to_band(s.mhz);
            Str mode = s.mode.empty() ? s.raw_mode : s.mode, place = s.place.empty() ? s.name : s.place;
            if (compact_) rows.push_back({s.call, khz, mode, s.type, s.ref, age, dist, s.country, place, band, utc, s.de, s.comment, s.via});
            else rows.push_back({utc, age, s.type, s.call, khz, band, mode, s.ref, place, s.country, dist, s.de, s.comment, s.via});
            ids.push_back((long long)i);
            if (keep.empty() && !sel_call.empty() && s.call == sel_call) keep.insert((long long)i);
        }
        list_.set_rows(std::move(rows), std::move(ids));
        list_.select_ids(keep);
        list_.resort();
        show_status();
        feed_map();
    }
    void show_status() {
        if (spots_.empty() && !error_.empty()) {
            set_text(status_, "Could not get spots: " + error_ + " - trying again in 2 minutes");
            return;
        }
        Str s = u::commas((long long)shown_.size()) +
                (compact_ ? " stations - click one to use it"
                          : " stations spotted in the last " + combo_text(age_) + ".  Click one to put it in New contact.");
        if (!cluster_text_.empty()) s += (compact_ ? "  -  " : "   ") + cluster_text_ + (compact_ ? "" : ".");
        if (!error_.empty()) s += "   (No update: " + error_ + ")";
        set_text(status_, s);
    }
    void use(int row) {
        if (row < 0 || row >= list_.count()) return;
        const Spot& s = shown_[(size_t)list_.id(row)];
        app_->use_spot(s);
        if (MapWindow* mw = app_->spot_map)   // the map shows it too
            for (size_t i = 0; i < g_map_spots.size(); i++) {
                const Spot& m = g_map_spots[i];
                if (m.call == s.call && m.type == s.type && m.mhz == s.mhz) { mw->show_point((int)i); break; }
            }
    }
    void remember() {
        StrVec hide;
        for (auto& [k, h] : type_) if (!checked(h)) hide.push_back(k);
        if (!age_ || !plan_) return;
        Settings v = {{"spot_hide", u::join(hide, ",")}, {"spot_band", combo_text(band_)}, {"spot_mode", combo_text(mode_)}, {"spot_max_age", combo_text(age_)},
                      {"spot_us_plan", checked(plan_) ? "1" : "0"}};
        for (auto& [k, x] : v) app_->settings[k] = x;
        app_->log->set_settings(v);
    }
};

class SpotWindow : public Window, public SpotView {
public:
    explicit SpotWindow(App* app) {
        create("OpenLogBook - DX spotter", 1220, 620, nullptr, true, false, 760, 320);
        root.margin = S(8);
        panel_ = std::make_unique<SpotPanel>(app, this, &root, 0, false);
        on_enter = [this]() { panel_->enter(GetFocus()); };
        on_close = [app]() {   // closed by the user, not by a change of view
            app->spot_win = nullptr;
            app->spot_view_changed("off");
            return true;
        };
        destroy_later();
        show();
        panel_->focus();
    }
    void front() override {
        if (IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE);
        SetForegroundWindow(hwnd);
    }
    bool enter(HWND f) override { return panel_->enter(f); }
    void close_view() override { DestroyWindow(hwnd); }   // deletes this
    void units_changed() override { panel_->units_changed(); }
private:
    std::unique_ptr<SpotPanel> panel_;
};
class SpotDock : public SpotView {
public:
    SpotDock(App* app, Grid* g) : panel_(app, app, g, 1, true) {}
    void front() override { panel_.focus(); }
    bool enter(HWND f) override { return panel_.enter(f); }
    void units_changed() override { panel_.units_changed(); }
private:
    SpotPanel panel_;
};
SpotView* new_spot_window(App* app) { return new SpotWindow(app); }
StrVec spot_together(const Spot& s) {
    if (!g_live || s.mhz <= 0 || s.refs.empty()) return {};
    return g_live->together(s);
}
bool fetch_spots_of(const Str& call, std::vector<Spot>& out) {
    Str url = u::env("HAMLOG_SPOT_URL").empty() ? u::replace_all(FEED, "SOTA,Tiles", "SOTA,WWFF,Tiles") : u::env("HAMLOG_SPOT_URL");
    HttpResult h = http_get(url + u::fmt("&max_age=%d&dx_call_includes=", MAX_AGE_S) + u::url_encode(base_call(call)), 10000);
    return h.ok() && parse_spots(h.body, out);
}
std::vector<SpotFound> spots_found(const Str& call, std::vector<Spot> in) {
    Str base = base_call(call);
    if (g_live) g_live->reports_of(base, in);
    int64_t now = u::to_epoch(u::utc_now());
    std::map<Str, std::pair<const Spot*, const SpotRef*>> newest;
    for (auto& s : in) {
        if (base_call(s.call) != base || now - s.time > MAX_AGE_S) continue;
        for (auto& r : s.refs) {
            auto& n = newest[r.type];
            // the same report may be there twice, once without the names
            if (!n.first || s.time > n.first->time || (s.time == n.first->time && r.named.size() > n.second->named.size())) n = {&s, &r};
        }
    }
    const Spot* lead = nullptr;   // the newest report of all says where the station is
    const SpotRef* at = nullptr;
    for (auto& [t, n] : newest) if (!n.first->qrt && (!lead || n.first->time > lead->time)) { lead = n.first; at = n.second; }
    std::vector<SpotFound> out;
    for (Str t : {"POTA", "SOTA", "WWFF", "Tiles"}) {
        auto i = newest.find(t);
        if (i == newest.end() || i->second.first->qrt) continue;
        const SpotRef& r = *i->second.second;
        auto here = grid_to_latlon(at->grid), there = grid_to_latlon(r.grid);
        if (here && there && path_info(here->lat, here->lon, there->lat, there->lon).dist_km > 200) continue;   // one call, two stations
        out.push_back({r, i->second.first->time, i->second.first->de});
    }
    return out;
}
std::vector<Spot> spots_shown() { return g_live ? g_shown : std::vector<Spot>(); }
SpotView* new_spot_dock(App* app, Grid* g) { return new SpotDock(app, g); }

// The map of the spots in the list, in its own window; opened from the spotter's Map button or Map > Map of spots.
void open_spot_map(App* app) {
    if (!app->spot_map) {
        auto* mw = new MapWindow(app, true);
        app->spot_map = mw;
        mw->home = grid_to_latlon(app->my_grid());
        mw->home_call = u::get(app->settings, "station_callsign");
        mw->units = u::get(app->settings, "units", "mi");
        mw->on_pick = [app](int i) { if (i >= 0 && i < (int)g_map_spots.size()) app->use_spot(g_map_spots[(size_t)i]); };
        mw->on_gone = [app]() { app->spot_map = nullptr; };
        if (g_live) g_live->feed_map();
        else mw->update_points({}, "The DX spotter is off. Turn it on in Tools > DX spots.");
    }
    app->spot_map->raise();
}
