#include "mapview.h"
#include "unzip.h"
#include "app.h"
#include "backup.h"
#include "qrz.h"
#include <objidl.h>
#include <shlwapi.h>
#include <gdiplus.h>
#include <cmath>
#include <algorithm>

using namespace Gdiplus;
static const double PI = 3.14159265358979323846;
static double rad(double d) { return d * PI / 180; }
static double deg(double r) { return r * 180 / PI; }
static void free_proj(void* p);

// ------------------------------------------------------------------ styles
struct MapStyle {
    const char* name;
    const char* ocean; const char* land; const char* border; const char* state; const char* grat;
    const char* text; const char* rim; const char* bg; const wchar_t* image;
};
static const MapStyle STYLES[] = {
    {"Classic", "#cfe2f3", "#f4f1e8", "#9b9888", "#c9c5b5", "#a9bfd4", "#202020", "#7a99b8", "#e9eef3", nullptr},
    {"Political (colored countries)", "#d6ebf7", "political", "#6f6f6f", "#a5a5a5", "#a9bfd4", "#202020", "#7a99b8", "#e9eef3", nullptr},
    {"Atlas", "#9cc9e8", "#fbf7e4", "#8a7f63", "#cbbf9a", "#7fb0d6", "#1f2a36", "#4f86b5", "#dfe9f2", nullptr},
    {"Dark", "#0e1a2b", "#243650", "#56769e", "#3b5476", "#1f3552", "#e8eef7", "#3d5f88", "#08111d", nullptr},
    {"Print / monochrome", "#ffffff", "#eeeeee", "#555555", "#aaaaaa", "#cccccc", "#000000", "#555555", "#ffffff", nullptr},
    {"Natural Earth relief", "", "", "#8d8670", "#b3ad97", "#9fb8cf", "#1a1a1a", "#5f7f9f", "#e9eef3", L"MAP_NATURAL"},
    {"Elevation (hypsometric)", "", "", "#6e6a5c", "#a09a86", "#9fb8cf", "#1a1a1a", "#5f7f9f", "#e9eef3", L"MAP_HYPSO"},
    {"Gray relief", "", "", "#3a3a3a", "#6a6a6a", "#8a8a8a", "#000000", "#444444", "#cfcfcf", L"MAP_GRAY"},
    {"Satellite (Blue Marble)", "", "", "#d7d7c0", "#9a9a88", "#5577aa", "#ffffff", "#334466", "#050a18", L"MAP_SAT"},
    {"Night lights (Black Marble)", "", "", "#4d6488", "#34465f", "#1f3552", "#ffffff", "#334466", "#02050d", L"MAP_NIGHT"},
};
static const MapStyle& style_by(Str n) {
    for (auto& s : STYLES) if (n == s.name) return s;
    return STYLES[0];
}
static const char* POLITICAL[] = {"#f6d3a6", "#cfe5b0", "#f3c2c2", "#c9d7f0", "#efe3a1", "#d9c6ec", "#bfe3df", "#f2cfe3",
                                  "#e4d5b7", "#c6e0c0"};
static const std::vector<std::pair<Str, Str>> MAP_BAND_COLORS = {
    {"160m", "#7f3c8d"}, {"80m", "#11a579"}, {"60m", "#3969ac"}, {"40m", "#d69e00"}, {"30m", "#e73f74"},
    {"20m", "#2e7d32"}, {"17m", "#e68310"}, {"15m", "#008695"}, {"12m", "#cf1c90"}, {"10m", "#e5534b"},
    {"6m", "#4b4b8f"}, {"4m", "#8d6e63"}, {"2m", "#6d6d6d"}, {"1.25m", "#455a64"}, {"70cm", "#222222"}};
static const std::vector<std::pair<Str, Str>> SPOT_TYPE_COLORS = {
    {"DX cluster", "#1565c0"}, {"POTA", "#2e7d32"}, {"SOTA", "#e65100"}, {"Tiles on the Air", "#8e24aa"}};
COLORREF spot_type_color(const Str& group) {
    for (auto& [k, c] : SPOT_TYPE_COLORS) if (k == group) return ui::hex(c);
    return ui::hex(SPOT_TYPE_COLORS[0].second);
}
COLORREF map_band_color(const Str& band) {
    for (auto& [b, c] : MAP_BAND_COLORS) if (b == band) return ui::hex(c);
    return RGB(0x55, 0x55, 0x55);
}
static const char* PALETTE[] = {"#1565c0", "#e65100", "#2e7d32", "#c2185b", "#6a1b9a", "#00838f", "#f9a825", "#5d4037",
                                "#d32f2f", "#558b2f", "#283593", "#ad1457", "#00695c", "#ef6c00", "#4e342e", "#37474f"};
static Color C(const Str& hex, BYTE a = 255) {
    COLORREF c = ui::hex(hex);
    return Color(a, GetRValue(c), GetGValue(c), GetBValue(c));
}
static Color C(COLORREF c, BYTE a = 255) { return Color(a, GetRValue(c), GetGValue(c), GetBValue(c)); }

// ------------------------------------------------------------------ resources / world data
Str load_resource(const wchar_t* name) {
    HRSRC r = FindResourceW(ui::hinst, name, MAKEINTRESOURCEW(10));   // RT_RCDATA
    if (!r) return "";
    HGLOBAL g = LoadResource(ui::hinst, r);
    if (!g) return "";
    DWORD n = SizeofResource(ui::hinst, r);
    const char* p = (const char*)LockResource(g);
    return p ? Str(p, n) : Str();
}
struct Box { float lon0, lon1, lat0, lat1; };
struct Feature {
    Str name;
    std::vector<std::vector<std::pair<float, float>>> rings;   // (lon, lat)
    std::vector<Box> boxes;                                     // each ring's extent, to skip what is out of view
};
struct World { std::vector<Feature> countries, states; bool ok = false; };
static World& world() {
    static World w;
    static bool tried = false;
    if (tried) return w;
    tried = true;
    Str text;   // built in packed (raw deflate of worldmap.json), or a worldmap.json beside the exe
    try { text = inflate_bytes(load_resource(L"WORLDMAP")); } catch (std::exception&) {}
    if (text.empty()) u::read_file(u::path_join(u::app_dir(), "worldmap.json"), text);
    bool ok = false;
    Json j = Json::parse(text, &ok);
    if (!ok) return w;
    auto conv = [](const Json& feats, std::vector<Feature>& out) {
        for (auto& f : feats.a) {
            if (f.a.size() < 2) continue;
            Feature ft;
            ft.name = f.a[0].s;
            for (auto& ring : f.a[1].a) {
                std::vector<std::pair<float, float>> pts;
                pts.reserve(ring.a.size() / 2);
                for (size_t i = 0; i + 1 < ring.a.size(); i += 2)
                    pts.push_back({(float)(ring.a[i].n / 100.0), (float)(ring.a[i + 1].n / 100.0)});
                Box b{1e9f, -1e9f, 1e9f, -1e9f};
                for (auto& [lon, lat] : pts) {
                    b.lon0 = std::min(b.lon0, lon); b.lon1 = std::max(b.lon1, lon);
                    b.lat0 = std::min(b.lat0, lat); b.lat1 = std::max(b.lat1, lat);
                }
                ft.boxes.push_back(b);
                ft.rings.push_back(std::move(pts));
            }
            out.push_back(std::move(ft));
        }
    };
    conv(j["countries"], w.countries);
    conv(j["states"], w.states);
    w.ok = true;
    return w;
}
std::vector<std::vector<std::pair<float, float>>> map_feature_rings(const Str& name) {
    World& w = world();
    for (auto* v : {&w.states, &w.countries})
        for (auto& f : *v) {
            bool same = f.name == name;
            // the data spells Quebec with an accented e
            if (!same && name == "Quebec") same = f.name.rfind("Qu", 0) == 0 && f.name.size() >= 6 && f.name.size() <= 8 &&
                                                  f.name.compare(f.name.size() - 3, 3, "bec") == 0;
            if (same) return f.rings;
        }
    return {};
}
static Bitmap* load_image(const wchar_t* res) {
    static std::map<std::wstring, Bitmap*> cache;
    auto it = cache.find(res);
    if (it != cache.end()) return it->second;
    Str data = load_resource(res);
    Bitmap* bmp = nullptr;
    if (!data.empty()) {
        IStream* st = SHCreateMemStream((const BYTE*)data.data(), (UINT)data.size());
        if (st) {
            Bitmap* b = Bitmap::FromStream(st);
            st->Release();
            if (b && b->GetLastStatus() == Ok) {
                // keep a 32-bit copy (decoded once; fast to sample and draw)
                bmp = new Bitmap(b->GetWidth(), b->GetHeight(), PixelFormat32bppRGB);
                Graphics g(bmp);
                g.DrawImage(b, 0, 0, b->GetWidth(), b->GetHeight());
            }
            delete b;
        }
    }
    cache[res] = bmp;
    return bmp;
}
// 2048x1024 pixel array for azimuthal sampling
struct Pix { std::vector<uint32_t> px; int w = 0, h = 0; };
static Pix* image_pixels(const wchar_t* res) {
    static std::map<std::wstring, Pix*> cache;
    auto it = cache.find(res);
    if (it != cache.end()) return it->second;
    Pix* p = nullptr;
    if (Bitmap* src = load_image(res)) {
        p = new Pix;
        p->w = std::min<int>(2048, src->GetWidth());
        p->h = std::max(1, (int)(p->w * src->GetHeight() / src->GetWidth()));
        Bitmap small(p->w, p->h, PixelFormat32bppRGB);
        {
            Graphics g(&small);
            g.SetInterpolationMode(InterpolationModeHighQualityBilinear);
            g.DrawImage(src, 0, 0, p->w, p->h);
        }
        BitmapData bd;
        Rect r(0, 0, p->w, p->h);
        small.LockBits(&r, ImageLockModeRead, PixelFormat32bppRGB, &bd);
        p->px.resize((size_t)p->w * p->h);
        for (int y = 0; y < p->h; y++) memcpy(&p->px[(size_t)y * p->w], (BYTE*)bd.Scan0 + (size_t)y * bd.Stride, p->w * 4);
        small.UnlockBits(&bd);
    }
    cache[res] = p;
    return p;
}

static void subsolar_point(double& decl, double& lon) {
    SYSTEMTIME st;
    GetSystemTime(&st);
    u::DT d = u::utc_now();
    u::DT jan1; jan1.year = d.year;
    int doy = (int)((u::to_epoch(d) - u::to_epoch(jan1)) / 86400) + 1;
    double hours = d.hour + d.min / 60.0 + d.sec / 3600.0;
    double g = 2 * PI / 365 * (doy - 1 + (hours - 12) / 24);
    decl = deg(0.006918 - 0.399912 * cos(g) + 0.070257 * sin(g) - 0.006758 * cos(2 * g) + 0.000907 * sin(2 * g) -
               0.002697 * cos(3 * g) + 0.00148 * sin(3 * g));
    double eqtime = 229.18 * (0.000075 + 0.001868 * cos(g) - 0.032077 * sin(g) - 0.014615 * cos(2 * g) - 0.040849 * sin(2 * g));
    lon = -15 * (hours - 12 + eqtime / 60);
    lon = fmod(fmod(lon + 180, 360) + 360, 360) - 180;
}

// ------------------------------------------------------------------ QSOs -> points
bool qso_location(const Row& q, CountryResolver* resolver, double& lat, double& lon, bool& approx) {
    auto a = u::to_double(u::get(q, "lat")), b = u::to_double(u::get(q, "lon"));
    if (a && b) { lat = *a; lon = *b; approx = false; return true; }
    Str grid = u::get(q, "gridsquare");
    if (auto ll = grid_to_latlon(grid)) { lat = ll->lat; lon = ll->lon; approx = grid.size() < 6; return true; }
    if (resolver) {
        auto ent = resolver->resolve(u::get(q, "call"));
        double rl, ro;
        if (ent && region_centroid(u::get(q, "state"), rl, ro) &&
            (ent->dxcc == "291" || ent->dxcc == "1" || ent->dxcc == "6" || ent->dxcc == "110" || ent->dxcc == "202")) {
            lat = rl; lon = ro; approx = true; return true;
        }
        if (ent) { lat = ent->lat; lon = ent->lon; approx = true; return true; }
    }
    return false;
}
static std::pair<Str, COLORREF> color_for(const Row& q, const Str& by, std::map<Str, COLORREF>& cache) {
    Str key;
    auto pal = [&](const Str& k) {
        auto it = cache.find(k);
        if (it != cache.end()) return it->second;
        COLORREF c = ui::hex(PALETTE[cache.size() % 16]);
        cache[k] = c;
        return c;
    };
    if (by == "Band") {
        key = u::get(q, "band");
        if (key.empty()) key = "?";
        for (auto& [b, c] : MAP_BAND_COLORS) if (b == key) return {key, ui::hex(c)};
        return {key, pal(key)};
    }
    if (by == "Mode") { key = adif_to_display_mode(u::get(q, "mode"), u::get(q, "submode")); if (key.empty()) key = "?"; }
    else if (by == "Year") { key = u::get(q, "qso_date"); key = key.size() >= 4 ? key.substr(0, 4) : "????"; }
    else if (by == "QSL status") return is_confirmed(q) ? std::make_pair(Str("Confirmed"), RGB(0x2e, 0x7d, 0x32))
                                                        : std::make_pair(Str("Not confirmed"), RGB(0xd3, 0x2f, 0x2f));
    else if (by == "Continent") { key = u::get(q, "cont"); if (key.empty()) key = "?"; }
    else return {"QSO", RGB(0x15, 0x65, 0xc0)};
    return {key, pal(key)};
}
Str valid_grid(const Str& g) {
    Str v = u::upper(u::trim(g));
    return grid_to_latlon(v) ? v : "";
}
std::vector<MapPoint> qsos_to_points(const std::vector<Row>& qsos, CountryResolver* resolver, const Str& color_by, int& skipped) {
    std::vector<const Row*> sorted;
    for (auto& q : qsos) sorted.push_back(&q);
    std::stable_sort(sorted.begin(), sorted.end(), [](const Row* a, const Row* b) {
        return std::make_pair(u::get(*a, "qso_date"), u::get(*a, "time_on")) > std::make_pair(u::get(*b, "qso_date"), u::get(*b, "time_on"));
    });
    std::vector<MapPoint> out;
    std::map<Str, size_t> by_call;
    std::map<Str, COLORREF> cache;
    std::map<Str, Str> grids;   // as logged -> checked
    skipped = 0;
    for (auto* qp : sorted) {
        const Row& q = *qp;
        Str call = u::get(q, "call");
        Str line = fmt_date(u::get(q, "qso_date")) + " " + u::get(q, "band") + " " + adif_to_display_mode(u::get(q, "mode"), u::get(q, "submode"));
        Str logged = u::get(q, "my_gridsquare");
        auto gi = grids.find(logged);
        if (gi == grids.end()) gi = grids.emplace(logged, valid_grid(logged)).first;
        const Str& mine = gi->second;
        auto it = by_call.find(call);
        if (it != by_call.end()) {
            auto& mg = out[it->second].my_grids;
            if (std::find(mg.begin(), mg.end(), mine) == mg.end()) mg.push_back(mine);
            out[it->second].lines.push_back(line);
            out[it->second].count++;
            continue;
        }
        double lat, lon;
        bool approx;
        if (!qso_location(q, resolver, lat, lon, approx)) { skipped++; continue; }
        auto [group, color] = color_for(q, color_by, cache);
        MapPoint p;
        p.call = call; p.lat = lat; p.lon = lon; p.approx = approx; p.color = color; p.group = group;
        p.name = u::get(q, "name"); p.qth = u::get(q, "qth"); p.state = u::get(q, "state");
        p.country = u::get(q, "country"); p.band = u::get(q, "band"); p.lines = {line};
        p.my_grids = {mine};
        by_call[call] = out.size();
        out.push_back(p);
    }
    return out;
}

// ------------------------------------------------------------------ window
static LRESULT CALLBACK canvas_wndproc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    auto* mw = (MapWindow*)GetWindowLongPtrW(h, GWLP_USERDATA);
    if (mw) return mw->canvas_proc(h, m, wp, lp);
    return DefWindowProcW(h, m, wp, lp);
}

MapWindow::MapWindow(App* app, bool spots) : app_(app), spots_(spots) {
    static bool reg = false;
    if (!reg) {
        WNDCLASSEXW wc{sizeof wc};
        wc.style = CS_DBLCLKS;
        wc.lpfnWndProc = canvas_wndproc;
        wc.hInstance = ui::hinst;
        wc.hCursor = LoadCursor(nullptr, IDC_SIZEALL);
        wc.lpszClassName = L"OpenLogBookMapCanvas";
        RegisterClassExW(&wc);
        reg = true;
    }
    using namespace ui;
    create(spots ? "OpenLogBook - DX spot map" : "OpenLogBook - Map", 1320, 780, nullptr, true, false, 760, 480);
    root.margin = S(6);
    root.vgap = S(4);
    root.col_weight(0, 1);
    root.row_weight(2, 1);
    // toolbar
    Grid* bar = root.add_grid(0, 0, EW);
    bar->hgap = S(4);
    int eh = edit_h(), bh = button_h();
    HWND l1 = label("Map style:", nullptr, SS_CENTERIMAGE);
    bar->add(l1, 0, 0, text_w("Map style:") + S(4), eh, W_);
    StrVec snames;
    for (auto& s : STYLES) snames.push_back(s.name);
    Str st = u::get(app->settings, "map_style", "Classic");
    if (std::find(snames.begin(), snames.end(), st) == snames.end()) st = "Classic";
    style_cb_ = combo(snames, false, st, [this]() { style_changed(); });
    bar->add(style_cb_, 0, 1, edit_w(28), eh, W_, 1, 1, {0, 0, S(10), 0});
    HWND l2 = label("Projection:", nullptr, SS_CENTERIMAGE);
    bar->add(l2, 0, 2, text_w("Projection:") + S(4), eh, W_);
    proj_cb_ = combo({"Flat world", "Azimuthal (centred on me)"}, false, u::get(app->settings, "map_projection", "Flat world"),
                     [this]() { proj_changed(); });
    if (combo_text(proj_cb_).empty()) set_combo(proj_cb_, "Flat world");
    bar->add(proj_cb_, 0, 3, edit_w(24), eh, W_);
    bar->col_weight(4, 1);
    int c = 5;
    auto btn = [&](const Str& t, std::function<void()> fn, int w = 0) {
        HWND b = button(t, fn);
        bar->add(b, 0, c++, w ? w : button_w(t), bh, E_);
    };
    btn("+", [this]() { zoom(1.5, -1, -1); }, S(34));
    btn("\xE2\x88\x92", [this]() { zoom(1 / 1.5, -1, -1); }, S(34));
    btn("Center", [this]() { center_contacts(); });
    btn("Reset view", [this]() { reset_view(); });
    btn("Save image...", [this]() { save_image(); });
    if (!spots) btn("Online map", [this]() { open_online(); });
    // options
    Grid* b2 = root.add_grid(1, 0, EW);
    b2->hgap = S(10);
    struct O { const char* k; const char* t; bool v; };
    const O opts[] = {{"paths", "Paths", true}, {"long", "Long path", true}, {"gray", "Gray line", true},
                      {"borders", "Borders", true}, {"states", "States/provinces", true}, {"grat", "Lat/lon lines", true},
                      {"grid", "Grid squares", false}, {"labels", "Callsigns", true}};
    const O spot_opts[] = {{"paths", "Path to station", true}, {"gray", "Gray line", true}, {"borders", "Borders", true},
                           {"states", "States/provinces", true}, {"grat", "Lat/lon lines", true}, {"grid", "Grid squares", false},
                           {"labels", "Callsigns", true}, {"fade", "Fade older spots", true}};
    int i = 0;
    for (auto& o : spots ? spot_opts : opts) {
        HWND h = check(o.t, o.v, [this]() { redraw(); });
        opt_[o.k] = h;
        b2->add(h, 0, i++, text_w(o.t) + S(24), eh, W_);
    }
    // body
    Grid* body = root.add_grid(2, 0, NSEW);
    body->col_weight(0, 1);
    body->row_weight(0, 1);
    body->hgap = S(6);
    canvas_ = CreateWindowExW(0, L"OpenLogBookMapCanvas", L"", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, hwnd, nullptr, hinst, nullptr);
    SetWindowLongPtrW(canvas_, GWLP_USERDATA, (LONG_PTR)this);
    body->add(canvas_, 0, 0, S(400), S(300), NSEW);
    if (!spots) {
        HWND pbox = group(" Plot contacts from log ");
        Grid* pg = body->add_group(pbox, 0, 1, NS);
        build_plot_panel(pg);
    }
    info_ = label(spots ? "Waiting for spots..." : "Scroll to zoom, drag to pan, double-click to zoom in, click a station for details.",
                  f_mono, SS_ENDELLIPSIS | SS_NOPREFIX);
    root.add(info_, 3, 0, S(400), line_h(f_mono) + S(6), EW, 1, 1, {S(2), 0, 0, 0});
    set_timer(60 * 1000, [this]() { if (ui::checked(opt_["gray"])) redraw(); });
    on_destroy = [this]() {
        if (app_->map_win == this) app_->map_win = nullptr;
        if (on_gone) on_gone();
    };
    destroy_later();
    show();
}
MapWindow::~MapWindow() {
    free_proj(proj_);
    delete (Bitmap*)bmp_;
    delete (Bitmap*)az_cache_;
}
void MapWindow::raise() {
    if (IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE);
    SetForegroundWindow(hwnd);
}
void MapWindow::build_plot_panel(ui::Grid* p) {
    using namespace ui;
    p->vgap = S(2);
    p->col_weight(0, 1);
    int r = 0, w = S(190), eh = edit_h();
    auto lab = [&](const Str& t) {
        HWND l = label(t);
        p->add(l, r++, 0, w, line_h(), EW, 1, 1, {0, S(6), 0, 0});
    };
    StrVec modes, bands = {"All"};
    std::set<Str> ms;
    for (auto& row : app_->log->conn.query("SELECT DISTINCT mode, submode FROM qso"))
        if (!u::get(row, "mode").empty()) ms.insert(adif_to_display_mode(row["mode"], u::get(row, "submode")));
    modes.push_back("All");
    modes.insert(modes.end(), ms.begin(), ms.end());
    std::set<Str> have;
    for (auto& row : app_->log->conn.query("SELECT DISTINCT band FROM qso")) have.insert(u::get(row, "band"));
    for (auto& b : BAND_NAMES()) if (have.count(b)) bands.push_back(b);
    lab("Band");
    f_["band"] = combo(bands, false, "All");
    p->add(f_["band"], r++, 0, w, eh, EW);
    lab("Mode");
    f_["mode"] = combo(modes, false, "All");
    p->add(f_["mode"], r++, 0, w, eh, EW);
    for (auto& [k, t] : std::vector<std::pair<Str, Str>>{{"date_from", "From date (" + date_hint() + ")"}, {"date_to", "To date (" + date_hint() + ")"},
                                                         {"country", "Country contains"}, {"text", "Call / name / notes contains"}}) {
        lab(t);
        f_[k] = edit();
        p->add(f_[k], r++, 0, w, eh, EW);
    }
    lab("QSL");
    f_["confirmed"] = combo({"All QSOs", "Confirmed only", "Unconfirmed only", "Uploaded to QRZ", "Not uploaded to QRZ"}, false, "All QSOs");
    p->add(f_["confirmed"], r++, 0, w, eh, EW);
    lab("Colour markers by");
    f_["color_by"] = combo({"Band", "Mode", "Year", "QSL status", "Continent", "Single colour"}, false, "Band");
    p->add(f_["color_by"], r++, 0, w, eh, EW);
    int bh = button_h();
    auto btn = [&](const Str& t, std::function<void()> fn, int top) {
        HWND b = button(t, fn);
        p->add(b, r++, 0, w, bh, EW, 1, 1, {0, top, 0, 0});
    };
    btn("Plot contacts", [this]() { plot_qsos(query(), "Filtered log"); }, S(12));
    btn("Plot log's current search/filter", [this]() {
        std::vector<Row> rows;
        for (auto id : app_->shown_ids) if (auto q = app_->log->get_qso(id)) rows.push_back(*q);
        plot_qsos(rows, "Log view");
    }, S(2));
    btn("Plot today's QSOs", [this]() {
        Str today = u::utc_str("%x");
        ui::set_text(f_["date_from"], today);
        ui::set_text(f_["date_to"], today);
        plot_qsos(query(), "Filtered log");
    }, S(2));
    btn("Clear filters", [this]() {
        ui::set_combo(f_["band"], "All");
        ui::set_combo(f_["mode"], "All");
        ui::set_combo(f_["confirmed"], "All QSOs");
        for (auto k : {"date_from", "date_to", "country", "text"}) ui::set_text(f_[k], "");
    }, S(2));
    count_lbl_ = label("", f_small);
    color(count_lbl_, RGB(0x55, 0x55, 0x55));
    p->add(count_lbl_, r++, 0, w, line_h(f_small) * 3, EW, 1, 1, {0, S(8), 0, 0});
    p->row_weight(r, 1);
}
std::vector<Row> MapWindow::query() {
    StrVec where;
    Params params;
    auto f = [this](const char* k) { return u::trim(ui::combo_text(f_[k])); };
    Str band = f("band"), mode = f("mode"), df = f("date_from"), dt = f("date_to"), country = f("country"), text = f("text"),
        conf = f("confirmed");
    if (!band.empty() && band != "All") { where.push_back("band=?"); params.push_back(band); }
    auto day = [](const Str& t) { const Str d = parse_date(t); return d.empty() ? u::replace_all(t, "-", "") : d; };
    if (!df.empty()) { where.push_back("qso_date>=?"); params.push_back(day(df)); }
    if (!dt.empty()) { where.push_back("qso_date<=?"); params.push_back(day(dt)); }
    if (!country.empty()) { where.push_back("country LIKE ? ESCAPE '\\'"); params.push_back(u::like_pattern(country)); }
    if (!text.empty()) {
        StrVec any;
        for (Str c : {"call", "name", "notes", "comment", "qth"}) { any.push_back(c + " LIKE ? ESCAPE '\\'"); params.push_back(u::like_pattern(text)); }
        where.push_back("(" + u::join(any, " OR ") + ")");
    }
    Str cf = "(qsl_rcvd='Y' OR lotw_qsl_rcvd='Y' OR eqsl_qsl_rcvd='Y')";
    if (conf == "Confirmed only") where.push_back(cf);
    else if (conf == "Unconfirmed only") where.push_back("NOT " + cf);
    else if (conf == "Uploaded to QRZ") where.push_back("qrzcom_qso_upload_status IN ('Y','M')");
    else if (conf == "Not uploaded to QRZ") where.push_back("COALESCE(qrzcom_qso_upload_status,'') NOT IN ('Y','M')");
    Str sql = "SELECT * FROM qso" + (where.empty() ? Str() : " WHERE " + u::join(where, " AND "));
    auto rows = app_->log->conn.query(sql, params);
    if (u::has_wildcards(country + text))
        rows.erase(std::remove_if(rows.begin(), rows.end(), [&](const Row& r) {
            if (!country.empty() && !u::matches(u::get(r, "country"), country)) return true;
            if (text.empty()) return false;
            for (auto c : {"call", "name", "notes", "comment", "qth"}) if (u::matches(u::get(r, c), text)) return false;
            return true;
        }), rows.end());
    if (!mode.empty() && mode != "All") {
        std::vector<Row> out;
        for (auto& r : rows) if (adif_to_display_mode(u::get(r, "mode"), u::get(r, "submode")) == mode) out.push_back(r);
        rows.swap(out);
    }
    return rows;
}
void MapWindow::plot_qsos(const std::vector<Row>& qsos, const Str& title, std::optional<bool> paths) {
    int skipped = 0;
    auto pts = qsos_to_points(qsos, app_->resolver.get(), ui::combo_text(f_["color_by"]), skipped);
    if (!paths) paths = pts.size() <= 300;
    set_data(pts, home, home_call, -1, units, title, paths);
    ui::set_text(count_lbl_, u::commas((long long)qsos.size()) + " QSOs \xE2\x86\x92 " + u::commas((long long)pts.size()) +
                                 " stations plotted" + (skipped ? ", " + std::to_string(skipped) + " without location" : ""));
}
void MapWindow::set_data(const std::vector<MapPoint>& pts, std::optional<LatLon> h, const Str& hc, int focus, const Str& un,
                         const Str& title, std::optional<bool> paths) {
    points_ = pts;
    home = h;
    home_call = hc;
    focus_ = focus;
    units = un;
    if (!title.empty()) set_title("OpenLogBook Map - " + title);
    if (paths) ui::set_check(opt_["paths"], *paths);
    ui::set_check(opt_["long"], focus_ >= 0);
    if (!home && u::starts(ui::combo_text(proj_cb_), "Azimuthal")) ui::set_combo(proj_cb_, "Flat world");
    center_contacts();
    raise();
    if (focus_ >= 0) show_point_info(focus_);
    else ui::set_text(info_, u::commas((long long)points_.size()) + " station(s) plotted. Click a station for details.");
}
void MapWindow::update_points(const std::vector<MapPoint>& pts, const Str& status, bool notice) {
    Str fcall, fband;
    if (focus_ >= 0 && focus_ < (int)points_.size()) { fcall = points_[focus_].call; fband = points_[focus_].band; }
    points_ = pts;
    focus_ = -1;
    for (size_t i = 0; i < points_.size() && !fcall.empty(); i++)
        if (points_[i].call == fcall && points_[i].band == fband) { focus_ = (int)i; break; }
    hover_ = -2;
    status_ = status;
    if (focus_ >= 0 && !notice) show_point_info(focus_);
    else ui::set_text(info_, status_);
    redraw();
}
void MapWindow::show_point(int idx) {
    if (idx < 0 || idx >= (int)points_.size()) return;
    focus_ = idx;
    show_point_info(idx);
    if (spots_ && home) fit_home_and(idx);   // the station and the spot, with the middle of the path in the centre
    else redraw();
}
void MapWindow::pick(int idx) {
    if (idx < 0 || idx >= (int)points_.size()) return;
    show_point(idx);
    if (on_pick) on_pick(idx);
}
std::vector<int> MapWindow::hits_at(int x, int y) {   // stations under the mouse, top one first
    std::vector<int> out;
    for (auto it = hits_.rbegin(); it != hits_.rend(); ++it) {
        auto [hx, hy, hr, idx] = *it;
        if (idx >= 0 && (x - hx) * (x - hx) + (y - hy) * (y - hy) <= hr * hr) out.push_back(idx);
    }
    return out;
}
void MapWindow::style_changed() {
    Str s = ui::combo_text(style_cb_);
    app_->log->set_settings({{"map_style", s}});
    app_->settings["map_style"] = s;
    delete (Bitmap*)az_cache_;
    az_cache_ = nullptr;
    redraw();
}
void MapWindow::proj_changed() {
    if (u::starts(ui::combo_text(proj_cb_), "Azimuthal") && !home) {
        ui::info(this, "Set your grid square in Settings to use the azimuthal map.", "Map");
        ui::set_combo(proj_cb_, "Flat world");
    }
    app_->log->set_settings({{"map_projection", ui::combo_text(proj_cb_)}});
    app_->settings["map_projection"] = ui::combo_text(proj_cb_);
    if (spots_) reset_view();
    else center_contacts();
}
void MapWindow::open_online() {
    Str grid = u::get(app_->settings, "my_gridsquare");
    if (focus_ >= 0 && focus_ < (int)points_.size()) {
        auto& p = points_[focus_];
        Row info = {{"call", p.call}, {"lat", u::fmt("%.6f", p.lat)}, {"lon", u::fmt("%.6f", p.lon)}, {"name", p.name},
                    {"qth", p.qth}, {"state", p.state}, {"country", p.country}};
        if (!p.my_grids.empty() && !p.my_grids[0].empty()) grid = p.my_grids[0];
        show_contact_web(info, grid, home_call, units);
    } else {
        std::vector<Row> rows;
        for (auto& p : points_)
            rows.push_back({{"call", p.call}, {"lat", u::fmt("%.6f", p.lat)}, {"lon", u::fmt("%.6f", p.lon)},
                            {"band", p.band}, {"name", p.name}, {"country", p.country}, {"my_grids", u::join(p.my_grids, "|")}});
        show_log_web(rows, grid, home_call, units, ui::checked(opt_["paths"]));
    }
}
static bool png_clsid(CLSID& out) {
    UINT n = 0, sz = 0;
    GetImageEncodersSize(&n, &sz);
    if (!sz) return false;
    std::vector<BYTE> buf(sz);
    auto* info = (ImageCodecInfo*)buf.data();
    GetImageEncoders(n, sz, info);
    for (UINT i = 0; i < n; i++)
        if (wcscmp(info[i].MimeType, L"image/png") == 0) { out = info[i].Clsid; return true; }
    return false;
}
void MapWindow::save_image() {
    if (!bmp_) return;
    Str path = ui::save_file(this, "Save map image", "PNG image|*.png", ".png", "openlogbook_map.png");
    if (path.empty()) return;
    CLSID cl;
    if (png_clsid(cl) && ((Bitmap*)bmp_)->Save(u::W(path).c_str(), &cl, nullptr) == Ok) ui::set_text(info_, "Saved " + path);
    else ui::error(this, "Could not save " + path);
}

// ------------------------------------------------------------------ view control
static const double AZ_MAX_ZOOM = 170;   // about as close as the flat map goes
bool MapWindow::is_az() { return u::starts(ui::combo_text(proj_cb_), "Azimuthal") && home.has_value(); }
double MapWindow::base_scale() {
    RECT r; GetClientRect(canvas_, &r);
    return std::max(r.bottom / 170.0, 0.5);   // fill the height; the world repeats sideways
}
std::vector<LatLon> MapWindow::origins(const MapPoint& p) {
    std::vector<LatLon> out;
    for (auto& g : p.my_grids) {
        auto ll = g.empty() ? home : grid_to_latlon(g);
        if (ll) out.push_back(*ll);
    }
    if (p.my_grids.empty() && home) out.push_back(*home);
    return out;
}
std::optional<LatLon> MapWindow::origin(const MapPoint& p) {
    auto v = origins(p);
    return v.empty() ? std::nullopt : std::optional<LatLon>(v[0]);
}
void MapWindow::reset_view() {
    az_zoom_ = 1; az_offx_ = az_offy_ = 0;
    flat_scale_ = 0;
    clon_ = clat_ = 0;
    if (home && std::fabs(home->lon) > 120) clon_ = home->lon > 0 ? 150.0 : -30.0;
    redraw();
}
// North and south stop at the map's edge. While dragging, the map can be pulled past it (until a pole is in the
// middle); on letting go it glides back (snap_back).
double MapWindow::edge_lat(double lat) {
    RECT r; GetClientRect(canvas_, &r);
    double s = flat_scale_ ? flat_scale_ : base_scale(), lim = std::max(0.0, 90 - r.bottom / 2.0 / s);
    return std::max(-lim, std::min(lim, lat));
}
void MapWindow::clamp(bool dragging) {
    clat_ = dragging ? std::max(-90.0, std::min(90.0, clat_)) : edge_lat(clat_);
    clon_ = std::fmod(std::fmod(clon_ + 180, 360) + 360, 360) - 180;   // the map wraps around
}
// Moves the view by the mouse movement since the last render, and renders again.
void MapWindow::apply_drag() {
    int dx = dragl_.x - drag0_.x, dy = dragl_.y - drag0_.y;
    drag0_ = dragl_;
    if (!dx && !dy) return;
    if (is_az()) { az_offx_ += dx; az_offy_ += dy; }
    else {
        double s = flat_scale_ ? flat_scale_ : base_scale();
        clon_ -= dx / s;
        clat_ += dy / s;
        clamp(true);
    }
    redraw();
    last_drag_render_ = GetTickCount();
}
void MapWindow::zoom(double factor, double mx, double my) {
    RECT r; GetClientRect(canvas_, &r);
    double w = r.right, h = r.bottom;
    if (mx < 0) { mx = w / 2; my = h / 2; }
    if (is_az()) {
        double nz = std::min(std::max(az_zoom_ * factor, 0.7), AZ_MAX_ZOOM);
        double ux = (mx - w / 2 - az_offx_) / az_zoom_, uy = (my - h / 2 - az_offy_) / az_zoom_;
        az_offx_ = mx - w / 2 - ux * nz;
        az_offy_ = my - h / 2 - uy * nz;
        az_zoom_ = nz;
    } else {
        double s = flat_scale_ ? flat_scale_ : base_scale();
        double ns = std::min(std::max(s * factor, base_scale() * 0.5), base_scale() * 80);
        double lon = clon_ + (mx - w / 2) / s, lat = clat_ - (my - h / 2) / s;
        clon_ = lon - (mx - w / 2) / ns;
        clat_ = lat + (my - h / 2) / ns;
        flat_scale_ = ns;
        clamp();
    }
    redraw();
}

// ------------------------------------------------------------------ projection
namespace {
struct Proj {
    bool az = false;
    double w = 0, h = 0;
    double s = 1, clon = 0, clat = 0;                         // flat
    double cx = 0, cy = 0, k = 1, s0 = 0, c0 = 1, lon0 = 0;   // azimuthal
    double jump = 1e9;
    PointF operator()(double lat, double lon) const {
        if (!az) return PointF((REAL)(w / 2 + (lon - clon) * s), (REAL)(h / 2 - (lat - clat) * s));
        double p = rad(lat), l = rad(lon) - lon0;
        double sp = sin(p), cp = cos(p), cl = cos(l);
        double c = acos(std::max(-1.0, std::min(1.0, s0 * sp + c0 * cp * cl)));
        c = std::min(c, PI - 1e-3);
        double f = c > 1e-9 ? c / sin(c) : 1.0;
        return PointF((REAL)(cx + f * cp * sin(l) * k), (REAL)(cy - f * (c0 * sp - s0 * cp * cl) * k));
    }
};
std::vector<std::vector<PointF>> split(const std::vector<PointF>& pts, double jump) {
    std::vector<std::vector<PointF>> segs;
    std::vector<PointF> cur;
    for (size_t i = 0; i < pts.size(); i++) {
        if (i && (std::fabs(pts[i].X - pts[i - 1].X) > jump || std::fabs(pts[i].Y - pts[i - 1].Y) > jump)) {
            if (cur.size() >= 2) segs.push_back(cur);
            cur.clear();
        }
        cur.push_back(pts[i]);
    }
    if (cur.size() >= 2) segs.push_back(cur);
    return segs;
}
std::vector<PointF> gc_path(const Proj& pr, const LatLon& a, double lat, double lon, int min_steps) {   // great circle from a
    double d, b;
    distance_bearing(a.lat, a.lon, lat, lon, d, b);
    std::vector<PointF> pts;
    for (auto& q : path_points(a.lat, a.lon, b, d, std::max(min_steps, (int)(d / 150)))) pts.push_back(pr(q.lat, q.lon));
    return pts;
}
void lines(Graphics& g, Pen& pen, const std::vector<PointF>& pts, double jump) {
    for (auto& seg : split(pts, jump)) g.DrawLines(&pen, seg.data(), (INT)seg.size());
}
// Only the part of a line that is in view. Wine works out every dot of a dotted line, also thousands of pixels outside
// the window, and Wine 6 (Ubuntu 22.04) runs out of stack at the outline of a circle about 10000 pixels away.
void in_view(Graphics& g, Pen& pen, const std::vector<PointF>& pts, int w, int h) {
    const double lo = -10, xm = w + 10.0, ym = h + 10.0;
    std::vector<PointF> run;
    auto flush = [&] { if (run.size() >= 2) g.DrawLines(&pen, run.data(), (INT)run.size()); run.clear(); };
    for (size_t i = 1; i < pts.size(); i++) {
        const double x = pts[i - 1].X, y = pts[i - 1].Y, dx = pts[i].X - x, dy = pts[i].Y - y;
        double t0 = 0, t1 = 1;
        auto cut = [&](double d, double room) {   // keeps the part where d * t <= room
            if (d == 0) return room >= 0;
            if (d < 0) t0 = std::max(t0, room / d); else t1 = std::min(t1, room / d);
            return t0 < t1;
        };
        if (!(cut(-dx, x - lo) && cut(dx, xm - x) && cut(-dy, y - lo) && cut(dy, ym - y))) { flush(); continue; }
        if (t0 > 0) flush();
        if (run.empty()) run.push_back(PointF((REAL)(x + t0 * dx), (REAL)(y + t0 * dy)));
        run.push_back(PointF((REAL)(x + t1 * dx), (REAL)(y + t1 * dy)));
        if (t1 < 1) flush();
    }
    flush();
}
void circle(Graphics& g, Pen& pen, double cx, double cy, double r, int w, int h) {
    std::vector<PointF> pts;
    const int n = std::min(1440, std::max(72, (int)(r / 2)));
    for (int i = 0; i <= n; i++) pts.push_back(PointF((REAL)(cx + r * cos(2 * PI * i / n)), (REAL)(cy + r * sin(2 * PI * i / n))));
    in_view(g, pen, pts, w, h);
}
Font& map_font(REAL px, bool bold) {   // made once per size; a map can have thousands of labels
    static FontFamily* ff = new FontFamily(L"Segoe UI");
    static std::map<int, Font*> fonts;
    Font*& f = fonts[(int)(px * 4) * 2 + bold];
    if (!f) f = new Font(ff, px, bold ? FontStyleBold : FontStyleRegular, UnitPixel);
    return *f;
}
void text(Graphics& g, const Str& t, REAL x, REAL y, REAL px, bool bold, Color col, int anchor = 0) {   // 0=w, 1=center, 2=sw
    Font& font = map_font(px, bold);
    SolidBrush br(col);
    std::wstring w = u::W(t);
    RectF box;
    g.MeasureString(w.c_str(), (INT)w.size(), &font, PointF(0, 0), &box);
    REAL tx = x, ty = y - box.Height / 2;
    if (anchor == 1) tx = x - box.Width / 2;
    if (anchor == 2) ty = y - box.Height;
    g.DrawString(w.c_str(), (INT)w.size(), &font, PointF(tx, ty), &br);
}
}  // namespace
static void free_proj(void* p) { delete (Proj*)p; }

// All contacts and my station in view, with 10% of the map free at each edge. The bends of the paths stay in view too,
// but may use that free edge.
void MapWindow::center_contacts() {
    if (points_.empty()) { reset_view(); return; }
    relayout();
    RECT r; GetClientRect(canvas_, &r);
    const double w = std::max<double>(r.right, 200), h = std::max<double>(r.bottom, 150);
    std::vector<LatLon> dots, bends;
    for (auto& p : points_) dots.push_back({p.lat, p.lon});
    if (home) dots.push_back(*home);
    if (!spots_ && ui::checked(opt_["paths"]))
        for (auto& p : points_)
            for (auto& o : origins(p)) {
                dots.push_back(o);
                double d, b;
                distance_bearing(o.lat, o.lon, p.lat, p.lon, d, b);
                for (auto& q : path_points(o.lat, o.lon, b, d, 48)) bends.push_back(q);
            }
    const bool az = is_az();
    Proj pr;   // at scale 1: pixels per radian (azimuthal); the flat map counts in degrees
    if (az) {
        pr.az = true;
        pr.s0 = sin(rad(home->lat)); pr.c0 = cos(rad(home->lat)); pr.lon0 = rad(home->lon);
    }
    // The world is round: the flat map is cut in the widest stretch of longitude with nothing in it.
    auto wrap = [](double l) { return std::fmod(std::fmod(l, 360) + 360, 360); };
    double cut = 0;
    if (!az) {
        std::vector<double> lons;
        for (auto* v : {&dots, &bends}) for (auto& q : *v) lons.push_back(wrap(q.lon));
        std::sort(lons.begin(), lons.end());
        double gap = lons.front() + 360 - lons.back();
        cut = lons.front();
        for (size_t i = 1; i < lons.size(); i++)
            if (lons[i] - lons[i - 1] > gap) { gap = lons[i] - lons[i - 1]; cut = lons[i]; }
    }
    struct Box { double x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9; };
    auto box = [&](const std::vector<LatLon>& v) {
        Box b;
        for (auto& q : v) {
            double x, y;
            if (az) { PointF t = pr(q.lat, q.lon); x = t.X; y = t.Y; }
            else { x = wrap(q.lon); if (x < cut) x += 360; y = -q.lat; }
            b.x0 = std::min(b.x0, x); b.x1 = std::max(b.x1, x);
            b.y0 = std::min(b.y0, y); b.y1 = std::max(b.y1, y);
        }
        return b;
    };
    const Box at = box(dots), way = bends.empty() ? at : box(bends);
    const bool one_place = at.x1 - at.x0 < 1e-3 && at.y1 - at.y0 < 1e-3;
    Box b = at;
    for (int i = 0; i < 25; i++) {   // the free edge is a part of the view, which grows with it
        const double vw = b.x1 - b.x0, vh = b.y1 - b.y0;
        b.x0 = std::min(at.x0 - 0.10 * vw, way.x0 - 0.02 * vw); b.x1 = std::max(at.x1 + 0.10 * vw, way.x1 + 0.02 * vw);
        b.y0 = std::min(at.y0 - 0.10 * vh, way.y0 - 0.02 * vh); b.y1 = std::max(at.y1 + 0.10 * vh, way.y1 + 0.02 * vh);
    }
    const double s = std::min(w / std::max(b.x1 - b.x0, 1e-6), h / std::max(b.y1 - b.y0, 1e-6));
    const double mx = (b.x0 + b.x1) / 2, my = (b.y0 + b.y1) / 2;
    if (az) {
        const double unit = (std::min(w, h) / 2.0 - 16) / PI;
        az_zoom_ = std::min(std::max(s / unit, 0.7), one_place ? 6.0 : AZ_MAX_ZOOM);
        az_offx_ = -mx * unit * az_zoom_;
        az_offy_ = -my * unit * az_zoom_;
    } else {
        flat_scale_ = std::min(std::max(s, base_scale() * 0.5), base_scale() * (one_place ? 12 : 80));
        clon_ = mx;
        clat_ = -my;
        clamp();
    }
    redraw();
}

// Zooms so that my station and point idx both show, centred between them.
void MapWindow::fit_home_and(int idx) {
    const MapPoint& p = points_[idx];
    RECT r; GetClientRect(canvas_, &r);
    double w = std::max<double>(r.right, 200), h = std::max<double>(r.bottom, 150);
    if (is_az()) {   // where the point lies at zoom 1, relative to me in the middle
        Proj pr;
        pr.az = true;
        pr.k = (std::min(w, h) / 2.0 - 16) / PI;
        pr.s0 = sin(rad(home->lat)); pr.c0 = cos(rad(home->lat)); pr.lon0 = rad(home->lon);
        PointF q = pr(p.lat, p.lon);
        double dx = q.X, dy = q.Y;
        double z = std::min(0.7 * w / std::max(std::fabs(dx), 1.0), 0.7 * h / std::max(std::fabs(dy), 1.0));
        az_zoom_ = std::min(std::max(z, 0.7), AZ_MAX_ZOOM);
        az_offx_ = -dx / 2 * az_zoom_;
        az_offy_ = -dy / 2 * az_zoom_;
    } else {
        double dlon = std::fmod(std::fmod(p.lon - home->lon + 180, 360) + 360, 360) - 180;   // the short way round
        double dlat = p.lat - home->lat;
        double sc = std::min(w / std::max(std::fabs(dlon) * 1.6, 20.0), h / std::max(std::fabs(dlat) * 1.6, 12.0));
        flat_scale_ = std::min(std::max(sc, base_scale() * 0.5), base_scale() * 80);
        clon_ = home->lon + dlon / 2;
        clat_ = (home->lat + p.lat) / 2;
        clamp();
    }
    redraw();
}

void MapWindow::redraw() {
    RECT r; GetClientRect(canvas_, &r);
    if (r.right < 50 || r.bottom < 50) return;
    render(r.right, r.bottom);
    InvalidateRect(canvas_, nullptr, FALSE);
}

void MapWindow::render(int w, int h) {
    const MapStyle st = style_by(ui::combo_text(style_cb_));
    delete (Bitmap*)bmp_;
    auto* bmp = new Bitmap(w, h, PixelFormat32bppARGB);
    bmp_ = bmp;
    hits_.clear();
    Graphics g(bmp);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
    g.Clear(C(st.bg));
    Proj pr;
    pr.w = w; pr.h = h;
    bool az = is_az();
    if (az) {
        pr.az = true;
        double R = std::min(w, h) / 2.0 - 16;
        pr.k = R / PI * az_zoom_;
        pr.cx = w / 2.0 + az_offx_;
        pr.cy = h / 2.0 + az_offy_;
        pr.s0 = sin(rad(home->lat)); pr.c0 = cos(rad(home->lat)); pr.lon0 = rad(home->lon);
        pr.jump = R * az_zoom_ * 0.35;
    } else {
        pr.s = flat_scale_ ? flat_scale_ : base_scale();
        pr.clon = clon_; pr.clat = clat_;
        pr.jump = 180 * pr.s;
    }
    free_proj(proj_);
    proj_ = new Proj(pr);
    World& wd = world();
    bool raster = st.image != nullptr;
    // The flat map wraps around: one copy of the world for every 360 degrees in view, so there is no edge to drag
    // past and a station can be clicked on any copy. The azimuthal map is drawn once.
    std::vector<RectF> label_used;   // callsign labels already placed (spot map), over all copies
    auto draw_world = [&]() {
        // ---- background
        if (raster) {
            bool okr = false;
            if (az) {
                Pix* px = image_pixels(st.image);
                if (px) {
                    Str key = u::fmt("%ls|%d|%d|%.1f|%.1f|%.4f|%.4f|%.4f", st.image, w, h, pr.cx, pr.cy, pr.k, home->lat, home->lon);
                    if (!az_cache_ || az_key_ != key) {
                        delete (Bitmap*)az_cache_;
                        auto* out = new Bitmap(w, h, PixelFormat32bppRGB);
                        BitmapData bd;
                        Rect rr(0, 0, w, h);
                        out->LockBits(&rr, ImageLockModeWrite, PixelFormat32bppRGB, &bd);
                        uint32_t bgc = 0xFF000000 | ((uint32_t)GetRValue(ui::hex(st.bg)) << 16) |
                                       ((uint32_t)GetGValue(ui::hex(st.bg)) << 8) | GetBValue(ui::hex(st.bg));
                        double lat0 = rad(home->lat), lon0 = rad(home->lon), s0 = sin(lat0), c0 = cos(lat0);
                        double rmax = PI * pr.k;
                        for (int y = 0; y < h; y++) {
                            auto* row = (uint32_t*)((BYTE*)bd.Scan0 + (size_t)y * bd.Stride);
                            for (int x = 0; x < w; x++) {
                                double uu = (x - pr.cx) / pr.k, vv = -(y - pr.cy) / pr.k;
                                double rho = std::hypot(uu, vv);
                                if (rho * pr.k > rmax) { row[x] = bgc; continue; }
                                double lat, lon;
                                if (rho < 1e-9) { lat = lat0; lon = lon0; }
                                else {
                                    double sc = sin(rho), cc = cos(rho);
                                    lat = asin(std::max(-1.0, std::min(1.0, cc * s0 + vv * sc * c0 / rho)));
                                    lon = lon0 + atan2(uu * sc, rho * c0 * cc - vv * s0 * sc);
                                }
                                double ld = fmod(deg(lon) + 180, 360);
                                if (ld < 0) ld += 360;
                                int sx = std::min(px->w - 1, (int)(ld / 360 * px->w));
                                int sy = std::min(px->h - 1, std::max(0, (int)((90 - deg(lat)) / 180 * px->h)));
                                row[x] = px->px[(size_t)sy * px->w + sx] | 0xFF000000;
                            }
                        }
                        out->UnlockBits(&bd);
                        az_cache_ = out;
                        az_key_ = key;
                    }
                    g.DrawImage((Bitmap*)az_cache_, 0, 0, w, h);
                    okr = true;
                }
            } else if (Bitmap* img = load_image(st.image)) {
                double iw = img->GetWidth(), ih = img->GetHeight();
                double lon_l = pr.clon - w / 2.0 / pr.s, lat_t = pr.clat + h / 2.0 / pr.s;
                double lon_r = pr.clon + w / 2.0 / pr.s, lat_b = pr.clat - h / 2.0 / pr.s;
                double vl = std::max(lon_l, -180.0), vr = std::min(lon_r, 180.0), vt = std::min(lat_t, 90.0), vb = std::max(lat_b, -90.0);
                if (vr > vl && vt > vb) {
                    g.SetInterpolationMode(InterpolationModeBilinear);
                    RectF dst((REAL)((vl - lon_l) * pr.s), (REAL)((lat_t - vt) * pr.s), (REAL)((vr - vl) * pr.s), (REAL)((vt - vb) * pr.s));
                    g.DrawImage(img, dst, (REAL)((vl + 180) / 360 * iw), (REAL)((90 - vt) / 180 * ih),
                                (REAL)((vr - vl) / 360 * iw), (REAL)((vt - vb) / 180 * ih), UnitPixel);
                }
                okr = true;
            }
            if (!okr) {
                raster = false;
                ui::set_text(info_, "Map image unavailable; using drawn map");
            }
        }
        const char* ocean = (st.ocean && *st.ocean) ? st.ocean : "#cfe2f3";
        if (!raster) {
            SolidBrush ob(C(ocean));
            Pen rim(C(st.rim), az ? 2.0f : 1.0f);
            if (az) {
                REAL rr = (REAL)(PI * pr.k);
                g.FillEllipse(&ob, (REAL)pr.cx - rr, (REAL)pr.cy - rr, 2 * rr, 2 * rr);
                circle(g, rim, pr.cx, pr.cy, rr, w, h);
            } else {
                PointF a = pr(90, -180), b = pr(-90, 180);
                g.FillRectangle(&ob, a.X, a.Y, b.X - a.X, b.Y - a.Y);
                g.DrawRectangle(&rim, a.X, a.Y, b.X - a.X, b.Y - a.Y);
            }
        } else if (az) {
            Pen rim(C(st.rim), 2.0f);
            REAL rr = (REAL)(PI * pr.k);
            circle(g, rim, pr.cx, pr.cy, rr, w, h);
        }
        // ---- countries / states
        auto draw_rings = [&](const std::vector<Feature>& feats, const char* fill, const char* outline) {
            Pen pen(outline ? C(outline) : Color(0, 0, 0, 0), 1.0f);
            // flat map: what longitudes and latitudes are in view (for this copy of the world)
            double vl = pr.clon - w / 2.0 / pr.s, vr = pr.clon + w / 2.0 / pr.s, vb = pr.clat - h / 2.0 / pr.s, vt = pr.clat + h / 2.0 / pr.s;
            for (size_t idx = 0; idx < feats.size(); idx++) {
                auto& f = feats[idx];
                Color fc;
                bool do_fill = fill && *fill;
                if (do_fill) {
                    if (strcmp(fill, "political") == 0) {
                        int sum = 0;
                        for (unsigned char ch : f.name) sum += ch;
                        fc = C(POLITICAL[(sum + idx) % 10]);
                    } else fc = C(fill);
                }
                for (size_t ri = 0; ri < f.rings.size(); ri++) {
                    auto& ring = f.rings[ri];
                    const Box& bx = f.boxes[ri];
                    if (!pr.az && (bx.lon1 < vl || bx.lon0 > vr || bx.lat1 < vb || bx.lat0 > vt)) continue;
                    std::vector<PointF> pts;
                    pts.reserve(ring.size());
                    for (auto& [lon, lat] : ring) {
                        PointF p = pr(lat, lon);
                        if (!pts.empty() && std::fabs(p.X - pts.back().X) < 1.2 && std::fabs(p.Y - pts.back().Y) < 1.2) continue;
                        pts.push_back(p);
                    }
                    if (pts.size() < 3) continue;
                    REAL x0 = pts[0].X, x1 = x0, y0 = pts[0].Y, y1 = y0;
                    for (auto& p : pts) { x0 = std::min(x0, p.X); x1 = std::max(x1, p.X); y0 = std::min(y0, p.Y); y1 = std::max(y1, p.Y); }
                    if (x1 < 0 || x0 > w || y1 < 0 || y0 > h) continue;
                    auto segs = split(pts, pr.jump);
                    if (do_fill && segs.size() == 1 && segs[0].size() == pts.size()) {
                        SolidBrush br(fc);
                        g.FillPolygon(&br, pts.data(), (INT)pts.size());
                        if (outline) g.DrawPolygon(&pen, pts.data(), (INT)pts.size());
                    } else if (outline) {
                        for (auto& sgm : segs) g.DrawLines(&pen, sgm.data(), (INT)sgm.size());
                    }
                }
            }
        };
        bool borders = ui::checked(opt_["borders"]);
        if (wd.ok) {
            if (raster) { if (borders) draw_rings(wd.countries, nullptr, st.border); }
            else draw_rings(wd.countries, st.land, borders ? st.border : nullptr);
            if (ui::checked(opt_["states"]) && borders) draw_rings(wd.states, nullptr, st.state);
        }
        // ---- graticule
        Color txtc = C(st.text);
        if (ui::checked(opt_["grat"]) || az) {
            Pen gp(C(st.grat), 1.0f);
            if (az) {
                gp.SetDashStyle(DashStyleDot);
                double step_km = units == "mi" ? 2000 * KM_PER_MI : 2500;
                if (az_zoom_ > 4) step_km /= 5;
                if (az_zoom_ > 25) step_km /= 5;
                for (int n = 1; n * step_km < EARTH_CIRCUMFERENCE_KM / 2; n++) {
                    REAL rr = (REAL)((n * step_km / 6371.0) * pr.k);
                    circle(g, gp, pr.cx, pr.cy, rr, w, h);
                    Str lab = units == "mi" ? u::commas((long long)std::lround(n * step_km / KM_PER_MI)) + " mi"
                                            : u::commas((long long)std::lround(n * step_km)) + " km";
                    text(g, lab, (REAL)pr.cx + 3, (REAL)pr.cy - rr - 1, 10, false, txtc, 2);
                }
                REAL R = (REAL)(PI * pr.k);
                Str bgs = st.bg;
                Color bl = (bgs == "#ffffff" || bgs == "#e9eef3" || bgs == "#dfe9f2" || bgs == "#cfcfcf") ? C("#3d5f80") : txtc;
                for (int b = 0; b < 360; b += 30) {
                    double br = rad(b);
                    in_view(g, gp, {PointF((REAL)pr.cx, (REAL)pr.cy), PointF((REAL)(pr.cx + R * sin(br)), (REAL)(pr.cy - R * cos(br)))}, w, h);
                    text(g, std::to_string(b) + "\xC2\xB0", (REAL)(pr.cx + (R + 11) * sin(br)), (REAL)(pr.cy - (R + 11) * cos(br)), 11,
                         true, bl, 1);
                }
            } else {
                int step = pr.s < 6 ? 30 : pr.s < 20 ? 10 : 5;
                Pen dash(C(st.grat), 1.0f);
                dash.SetDashStyle(DashStyleDot);
                for (int lat = -90; lat <= 90; lat += step) {
                    PointF a = pr(lat, -180), b = pr(lat, 180);
                    in_view(g, lat ? dash : gp, {a, b}, w, h);
                }
                for (int lon = -180; lon <= 180; lon += step) {
                    PointF a = pr(90, lon), b = pr(-90, lon);
                    in_view(g, lon ? dash : gp, {a, b}, w, h);
                }
            }
        }
        // ---- Maidenhead grid
        if (ui::checked(opt_["grid"]) && !az) {
            double s = pr.s;
            Pen fp(C("#b06c6c"), 1.0f), sp(C("#d8a8a8"), 1.0f);
            for (int lon = -180; lon <= 180; lon += 20) g.DrawLine(&fp, pr(90, lon), pr(-90, lon));
            for (int lat = -90; lat <= 90; lat += 10) g.DrawLine(&fp, pr(lat, -180), pr(lat, 180));
            if (s * 20 > 36) {
                for (int fi = 0; fi < 18; fi++)
                    for (int fj = 0; fj < 18; fj++) {
                        PointF p = pr(fj * 10 - 85, fi * 20 - 170);
                        if (p.X > 0 && p.X < w && p.Y > 0 && p.Y < h)
                            text(g, Str(1, (char)('A' + fi)) + (char)('A' + fj), p.X, p.Y, s * 20 < 120 ? 12.0f : 16.0f, true,
                                 C("#9c4a4a"), 1);
                    }
            }
            if (s * 2 > 22) {
                double lon_min = pr.clon - w / 2.0 / s, lon_max = pr.clon + w / 2.0 / s;
                double lat_min = pr.clat - h / 2.0 / s, lat_max = pr.clat + h / 2.0 / s;
                std::vector<int> lons, lats;
                for (int lon = (int)(std::floor(lon_min / 2) * 2); lon <= (int)lon_max + 1; lon += 2) if (lon >= -180 && lon <= 180) lons.push_back(lon);
                for (int lat = (int)std::floor(lat_min); lat <= (int)lat_max; lat++) if (lat >= -90 && lat <= 90) lats.push_back(lat);
                for (int lon : lons) g.DrawLine(&sp, pr(std::min(90.0, lat_max), lon), pr(std::max(-90.0, lat_min), lon));
                for (int lat : lats) g.DrawLine(&sp, pr(lat, std::max(-180.0, lon_min)), pr(lat, std::min(180.0, lon_max)));
                if (s * 2 > 40)
                    for (int lon : lons)
                        for (int lat : lats)
                            if (lon < 180 && lat < 90) {
                                PointF p = pr(lat + 0.5, lon + 1);
                                int fi = (lon + 180) / 20, fj = (lat + 90) / 10;
                                Str sq = Str(1, (char)('A' + fi)) + (char)('A' + fj) + std::to_string(((lon + 180) % 20) / 2) +
                                         std::to_string((lat + 90) % 10);
                                text(g, sq, p.X, p.Y, 11, false, C("#a86a6a"), 1);
                            }
            }
        }
        // ---- gray line
        if (ui::checked(opt_["gray"])) {
            double decl, slon;
            subsolar_point(decl, slon);
            if (!az && !u::starts(style_by(ui::combo_text(style_cb_)).name, "Night")) {
                double d = rad(std::fabs(decl) > 0.1 ? decl : 0.1);
                std::vector<PointF> pts;
                for (int lon = -180; lon <= 180; lon += 2) pts.push_back(pr(deg(atan(-cos(rad(lon - slon)) / tan(d))), lon));
                double edge = decl > 0 ? -90 : 90;
                pts.push_back(pr(edge, 180));
                pts.push_back(pr(edge, -180));
                SolidBrush night(Color(70, 0x14, 0x21, 0x3d));
                g.FillPolygon(&night, pts.data(), (INT)pts.size());
            }
            double quarter = EARTH_CIRCUMFERENCE_KM / 4;
            std::vector<PointF> term;
            for (int b = 0; b <= 360; b += 2) {
                LatLon p = destination_point(decl, slon, b, quarter);
                double lo = fmod(fmod(p.lon + 180, 360) + 360, 360) - 180;
                term.push_back(pr(p.lat, lo));
            }
            Pen tp(C("#e0b400"), 2.0f);
            lines(g, tp, term, pr.jump);
            PointF sp = pr(decl, slon);
            SolidBrush sun(C("#ffd600"));
            Pen sunp(C("#c79100"), 2.0f);
            if (sp.X > -10 && sp.X < w + 10 && sp.Y > -10 && sp.Y < h + 10) {
                g.FillEllipse(&sun, sp.X - 7, sp.Y - 7, 14.0f, 14.0f);
                g.DrawEllipse(&sunp, sp.X - 7, sp.Y - 7, 14.0f, 14.0f);
            }
        }
        // ---- paths
        std::map<std::pair<double, double>, LatLon> starts;   // my other grids, marked below
        if (spots_) {
            if (home && focus_ >= 0 && focus_ < (int)points_.size() && ui::checked(opt_["paths"])) {
                auto& p = points_[focus_];
                Pen pen(C(p.color), 2.0f);
                lines(g, pen, gc_path(pr, *home, p.lat, p.lon, 24), pr.jump);
            }
        } else if (ui::checked(opt_["paths"])) {   // from the My Grid of each contact
            bool many = points_.size() > 150;
            for (size_t i = 0; i < points_.size(); i++) {
                auto& p = points_[i];
                Pen pen(C(p.color), (int)i == focus_ ? 2.0f : 1.0f);
                for (auto& o : origins(p)) {
                    double d, b;
                    distance_bearing(o.lat, o.lon, p.lat, p.lon, d, b);
                    int steps = many ? 24 : std::max(16, (int)(d / 150));
                    std::vector<PointF> pts;
                    for (auto& q : path_points(o.lat, o.lon, b, d, steps)) pts.push_back(pr(q.lat, q.lon));
                    lines(g, pen, pts, pr.jump);
                    if (!home || o.lat != home->lat || o.lon != home->lon) starts[{o.lat, o.lon}] = o;
                }
            }
        }
        auto lp0 = !spots_ && focus_ >= 0 && focus_ < (int)points_.size() ? origin(points_[focus_]) : std::nullopt;
        if (lp0 && ui::checked(opt_["long"])) {
            auto& f = points_[focus_];
            double d, b;
            distance_bearing(lp0->lat, lp0->lon, f.lat, f.lon, d, b);
            std::vector<PointF> pts;
            for (auto& q : path_points(lp0->lat, lp0->lon, fmod(b + 180, 360), EARTH_CIRCUMFERENCE_KM - d, 220)) pts.push_back(pr(q.lat, q.lon));
            Pen pen(Str(st.text) != "#ffffff" ? C("#777777") : C("#cccccc"), 1.0f);
            REAL dashes[] = {6, 4};
            pen.SetDashPattern(dashes, 2);
            for (auto& seg : split(pts, pr.jump)) in_view(g, pen, seg, w, h);
        }
        // ---- markers
        bool labels = ui::checked(opt_["labels"]) && points_.size() <= 150;
        Str stt = st.text;
        bool dark = stt == "#ffffff" || stt == "#e8eef7";
        if (spots_) {
            // oldest first, so the newest lie on top; hollow = approximate place
            bool fade = ui::checked(opt_["fade"]);
            std::vector<std::pair<PointF, size_t>> seen;
            for (size_t n = points_.size(); n-- > 0;) {
                auto& p = points_[n];
                PointF q = pr(p.lat, p.lon);
                if (!(q.X > -10 && q.X < w + 10 && q.Y > -10 && q.Y < h + 10)) continue;
                BYTE a = fade ? p.alpha : 255;
                REAL rr = (int)n == focus_ ? 7.0f : 5.0f;
                if (p.approx) {
                    SolidBrush in(Color(a / 2, 255, 255, 255));
                    Pen ring(C(p.color, a), 2.5f);
                    g.FillEllipse(&in, q.X - rr, q.Y - rr, 2 * rr, 2 * rr);
                    g.DrawEllipse(&ring, q.X - rr, q.Y - rr, 2 * rr, 2 * rr);
                } else {
                    SolidBrush br(C(p.color, a));
                    Pen out(Color(a, 255, 255, 255), 1.0f);
                    g.FillEllipse(&br, q.X - rr, q.Y - rr, 2 * rr, 2 * rr);
                    g.DrawEllipse(&out, q.X - rr, q.Y - rr, 2 * rr, 2 * rr);
                }
                if ((int)n == focus_) {
                    Pen sel(dark ? Color(255, 255, 255, 255) : Color(255, 0, 0, 0), 1.5f);
                    g.DrawEllipse(&sel, q.X - rr - 3, q.Y - rr - 3, 2 * rr + 6, 2 * rr + 6);
                }
                hits_.push_back({(int)q.X, (int)q.Y, (int)rr + 3, (int)n});
                seen.push_back({q, n});
            }
            // callsigns: newest first get the room; a label that would overlap another is left out until you zoom in
            if (ui::checked(opt_["labels"])) {
                std::vector<RectF>& used = label_used;
                if (home) {   // my own label stays clear
                    PointF q = pr(home->lat, home->lon);
                    used.push_back(RectF(q.X - 6, q.Y - 18, (REAL)(8 * std::max<size_t>(2, home_call.size()) + 16), 26));
                }
                std::sort(seen.begin(), seen.end(), [&](auto& a, auto& b) {
                    if ((int)a.second == focus_ || (int)b.second == focus_) return (int)a.second == focus_;
                    return a.second < b.second;
                });
                for (auto& [q, n] : seen) {
                    auto& p = points_[n];
                    RectF r(q.X + 8, q.Y - 8, (REAL)(7 * p.call.size() + 4), 16);
                    bool clash = false;
                    for (auto& u2 : used)
                        if (r.X < u2.X + u2.Width && u2.X < r.X + r.Width && r.Y < u2.Y + u2.Height && u2.Y < r.Y + r.Height) { clash = true; break; }
                    if (clash) continue;
                    used.push_back(r);
                    BYTE a = ui::checked(opt_["fade"]) ? std::max<BYTE>(p.alpha, 150) : 255;
                    Color tc = txtc;
                    text(g, p.call, q.X + 8, q.Y, 11, true, Color(a, tc.GetR(), tc.GetG(), tc.GetB()));
                }
            }
        }
        for (size_t i = 0; i < points_.size() && !spots_; i++) {
            auto& p = points_[i];
            PointF q = pr(p.lat, p.lon);
            if (!(q.X > -10 && q.X < w + 10 && q.Y > -10 && q.Y < h + 10)) continue;
            REAL rr = (int)i == focus_ ? 6.0f : (points_.size() > 800 ? 3.0f : 4.0f);
            SolidBrush br(C(p.color));
            Pen out(p.approx ? Color(255, 0, 0, 0) : Color(255, 255, 255, 255), 1.0f);
            g.FillEllipse(&br, q.X - rr, q.Y - rr, 2 * rr, 2 * rr);
            g.DrawEllipse(&out, q.X - rr, q.Y - rr, 2 * rr, 2 * rr);
            hits_.push_back({(int)q.X, (int)q.Y, (int)rr + 3, (int)i});
            if (labels || (int)i == focus_) text(g, p.call, q.X + rr + 3, q.Y, 11, true, txtc);
        }
        for (auto& [k, o] : starts) {   // a small square at each other grid I operated from
            PointF q = pr(o.lat, o.lon);
            SolidBrush br(C("#d50000"));
            Pen out(Color(255, 255, 255, 255), 1.0f);
            g.FillRectangle(&br, q.X - 3, q.Y - 3, 6.0f, 6.0f);
            g.DrawRectangle(&out, q.X - 3, q.Y - 3, 6.0f, 6.0f);
        }
        if (home) {
            PointF q = pr(home->lat, home->lon);
            SolidBrush br(C("#d50000"));
            Pen out(Color(255, 255, 255, 255), 1.0f);
            g.FillRectangle(&br, q.X - 5, q.Y - 5, 10.0f, 10.0f);
            g.DrawRectangle(&out, q.X - 5, q.Y - 5, 10.0f, 10.0f);
            hits_.push_back({(int)q.X, (int)q.Y, 8, -1});
            text(g, home_call.empty() ? "Me" : home_call, q.X + 8, q.Y - 9, 12, true, dark ? C("#ff5252") : C("#a00000"));
        }
    };
    copies_.clear();
    if (az) draw_world();
    else {
        double lmin = clon_ - w / 2.0 / pr.s, lmax = clon_ + w / 2.0 / pr.s;
        for (int k = (int)std::floor((lmin + 180) / 360); k <= (int)std::floor((lmax + 180) / 360); k++) {
            copies_.push_back(360.0 * k);
            pr.clon = clon_ - 360.0 * k;
            draw_world();
        }
        pr.clon = clon_;
    }
    // ---- legend
    std::vector<std::pair<Str, COLORREF>> groups;
    if (spots_ && !group_legend) {
        for (auto& [k, c] : SPOT_TYPE_COLORS) groups.push_back({k, ui::hex(c)});
        groups.push_back({"Hollow: approximate place", RGB(255, 255, 255)});
    }
    for (auto& p : points_)
        if (!spots_ || group_legend)
        if (!p.group.empty() && std::find_if(groups.begin(), groups.end(), [&](auto& x) { return x.first == p.group; }) == groups.end())
            groups.push_back({p.group, p.color});
    if (!groups.empty() && (points_.size() >= 2 || spots_) && groups.size() <= 24) {
        auto order = [](const Str& gname) {
            for (size_t i = 0; i < MAP_BAND_COLORS.size(); i++) if (MAP_BAND_COLORS[i].first == gname) return (int)i;
            return 99;
        };
        if (!spots_ || group_legend) std::sort(groups.begin(), groups.end(), [&](auto& a, auto& b) {
            return std::make_pair(order(a.first), a.first) < std::make_pair(order(b.first), b.first);
        });
        size_t maxlen = 0;
        for (auto& gr : groups) maxlen = std::max(maxlen, gr.first.size());
        REAL x = 10, y = (REAL)(h - 12 - 16 * (int)groups.size());
        REAL width = (REAL)std::max<size_t>(70, 30 + 7 * maxlen);
        SolidBrush wb(Color(255, 255, 255, 255));
        Pen gp(C("#999999"), 1.0f), dp(C("#555555"), 1.0f);
        g.FillRectangle(&wb, x - 4, y - 8, width + 4, (REAL)h - 6 - (y - 8));
        g.DrawRectangle(&gp, x - 4, y - 8, width + 4, (REAL)h - 6 - (y - 8));
        for (auto& gr : groups) {
            SolidBrush cb(C(gr.second));
            g.FillEllipse(&cb, x, y - 4, 9.0f, 9.0f);
            g.DrawEllipse(&dp, x, y - 4, 9.0f, 9.0f);
            text(g, gr.first, x + 16, y, 11, false, Color(255, 0, 0, 0));
            y += 16;
        }
    }
}

void MapWindow::show_point_info(int idx) {
    if (idx < 0 || idx >= (int)points_.size()) {
        ui::set_text(info_, (home_call.empty() ? Str("My station") : home_call) + "  " + u::get(app_->settings, "my_gridsquare"));
        return;
    }
    auto& p = points_[idx];
    StrVec parts = {p.call};
    for (auto* s : {&p.name, &p.qth, &p.state, &p.country}) if (!s->empty()) parts.push_back(*s);
    if (auto from = origin(p)) {
        double d, b;
        distance_bearing(from->lat, from->lon, p.lat, p.lon, d, b);
        if (!p.my_grids.empty() && !p.my_grids[0].empty())
            parts.push_back("from " + p.my_grids[0] + (p.my_grids.size() > 1 ? " (+" + std::to_string(p.my_grids.size() - 1) + " more)" : ""));
        parts.push_back(fmt_dist(d, units) + u::fmt("  SP %.0f\xC2\xB0 ", b) + compass(b) + u::fmt("  LP %.0f\xC2\xB0", fmod(b + 180, 360)));
    }
    if (p.approx && !spots_) parts.push_back("(approx. location)");
    if (spots_) parts.push_back(u::join(p.lines, " | "));
    else if (!p.lines.empty()) {
        StrVec l(p.lines.begin(), p.lines.begin() + std::min<size_t>(4, p.lines.size()));
        parts.push_back(u::join(l, " | ") + (p.lines.size() > 4 ? " ..." : ""));
    }
    ui::set_text(info_, u::join(parts, "   "));
}

void MapWindow::paint(HDC dc) {
    RECT r; GetClientRect(canvas_, &r);
    HDC mem = CreateCompatibleDC(dc);
    HBITMAP hb = CreateCompatibleBitmap(dc, r.right, r.bottom);
    HGDIOBJ old = SelectObject(mem, hb);
    {
        Graphics g(mem);
        const MapStyle st = style_by(ui::combo_text(style_cb_));
        g.Clear(C(st.bg));
        if (bmp_) {
            int dx = dragging_ ? dragl_.x - drag0_.x : 0, dy = dragging_ ? dragl_.y - drag0_.y : 0;
            g.DrawImage((Bitmap*)bmp_, dx, dy);
        }
        if (spots_ && hover_ >= 0 && hover_ < (int)points_.size() && hover_ != focus_ && !dragging_ && home && proj_ &&
            ui::checked(opt_["paths"])) {   // the path to the station under the mouse
            g.SetSmoothingMode(SmoothingModeAntiAlias);
            auto& p = points_[hover_];
            Pen pen(C(p.color, 200), 1.5f);
            Proj pr = *(Proj*)proj_;
            auto path = [&]() { lines(g, pen, gc_path(pr, *home, p.lat, p.lon, 24), pr.jump); };
            if (copies_.empty()) path();
            for (double off : copies_) { pr.clon = clon_ - off; path(); }
        }
        if (hover_ != -2 && !dragging_) {
            Str t;
            if (spots_ && hover_ >= 0 && hover_ < (int)points_.size()) {
                auto& p = points_[hover_];
                size_t more = hits_at(hover_pt_.x, hover_pt_.y).size();
                t = p.call + (p.lines.empty() ? "" : "  " + p.lines[0]) +
                    (more > 1 ? "  (+" + std::to_string(more - 1) + " more - click for a list)" : "");
            } else if (hover_ >= 0 && hover_ < (int)points_.size()) {
                auto& p = points_[hover_];
                t = p.call + (p.name.empty() ? "" : " - " + p.name) + (p.count > 1 ? "  (" + std::to_string(p.count) + " QSOs)" : "");
            } else t = home_call.empty() ? "My station" : home_call;
            g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
            Font& font = map_font(12, true);
            std::wstring w = u::W(t);
            RectF box;
            g.MeasureString(w.c_str(), (INT)w.size(), &font, PointF(0, 0), &box);
            REAL x = (REAL)hover_pt_.x + 12, y = (REAL)hover_pt_.y - 12 - box.Height / 2;
            SolidBrush bg(C("#fffbe0"));
            Pen bp(C("#999999"), 1.0f);
            g.FillRectangle(&bg, x - 3, y - 2, box.Width + 6, box.Height + 4);
            g.DrawRectangle(&bp, x - 3, y - 2, box.Width + 6, box.Height + 4);
            SolidBrush tb(Color(255, 0, 0, 0));
            g.DrawString(w.c_str(), (INT)w.size(), &font, PointF(x, y), &tb);
        }
    }
    BitBlt(dc, 0, 0, r.right, r.bottom, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old);
    DeleteObject(hb);
    DeleteDC(mem);
}

LRESULT MapWindow::canvas_proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(h, &ps);
            paint(dc);
            EndPaint(h, &ps);
            return 0;
        }
        case WM_SIZE: {
            if (LOWORD(lp) > 50 && HIWORD(lp) > 50) {
                KillTimer(h, 1);
                SetTimer(h, 1, 60, nullptr);
            }
            return 0;
        }
        case WM_TIMER:
            if (wp == 1) { KillTimer(h, 1); redraw(); }
            if (wp == 2) {   // snap back, a little at a time
                double target = edge_lat(clat_), s = flat_scale_ ? flat_scale_ : base_scale();
                if (dragging_ || std::fabs(target - clat_) * s < 1.5) { KillTimer(h, 2); if (!dragging_) clat_ = target; }
                else clat_ += (target - clat_) * 0.35;
                redraw();
            }
            return 0;
        case WM_LBUTTONDOWN: {
            SetFocus(h);
            int x = (short)LOWORD(lp), y = (short)HIWORD(lp);
            if (spots_) {
                auto at = hits_at(x, y);
                if (at.size() == 1) { pick(at[0]); return 0; }
                if (at.size() > 1) {   // several stations here: choose one
                    std::sort(at.begin(), at.end());   // newest first
                    std::vector<std::pair<Str, Str>> keys;   // new spots may arrive while the menu is open
                    for (int i : at) keys.push_back({points_[i].call, points_[i].lines.empty() ? Str() : points_[i].lines[0]});
                    HMENU m = CreatePopupMenu();
                    for (size_t i = 0; i < at.size() && i < 40; i++) {
                        auto& p = points_[at[i]];
                        Str t = p.call + (p.lines.empty() ? "" : "\t" + p.lines[0]) + (p.lines.size() > 1 ? "  " + p.lines[1] : "");
                        AppendMenuW(m, MF_STRING, i + 1, u::W(u::replace_all(t, "&", "&&")).c_str());
                    }
                    POINT sp{x, y};
                    ClientToScreen(h, &sp);
                    hover_ = -2;
                    InvalidateRect(h, nullptr, FALSE);
                    int c = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, sp.x, sp.y, 0, hwnd, nullptr);
                    DestroyMenu(m);
                    if (c > 0)
                        for (size_t i = 0; i < points_.size(); i++)
                            if (points_[i].call == keys[c - 1].first && (points_[i].lines.empty() ? Str() : points_[i].lines[0]) == keys[c - 1].second) {
                                pick((int)i);
                                break;
                            }
                    return 0;
                }
            }
            for (auto it = hits_.rbegin(); it != hits_.rend(); ++it) {
                auto [hx, hy, hr, idx] = *it;
                if ((x - hx) * (x - hx) + (y - hy) * (y - hy) <= hr * hr) { show_point_info(idx); return 0; }
            }
            dragging_ = true;
            drag_moved_ = false;
            drag0_ = dragl_ = {x, y};
            SetCapture(h);
            return 0;
        }
        case WM_MOUSEMOVE: {
            int x = (short)LOWORD(lp), y = (short)HIWORD(lp);
            if (dragging_) {
                dragl_ = {x, y};
                if (std::abs(x - drag0_.x) + std::abs(y - drag0_.y) >= 2) drag_moved_ = true;
                if (drag_moved_ && GetTickCount() - last_drag_render_ >= 30) apply_drag();   // the map follows the mouse
                else InvalidateRect(h, nullptr, FALSE);
                return 0;
            }
            int nh = -2;
            for (auto it = hits_.rbegin(); it != hits_.rend(); ++it) {
                auto [hx, hy, hr, idx] = *it;
                if ((x - hx) * (x - hx) + (y - hy) * (y - hy) <= hr * hr) { nh = idx; break; }
            }
            if (nh != hover_ || (nh != -2 && (hover_pt_.x != x || hover_pt_.y != y))) {
                hover_ = nh;
                hover_pt_ = {x, y};
                InvalidateRect(h, nullptr, FALSE);
            }
            SetCursor(LoadCursor(nullptr, nh != -2 ? IDC_HAND : IDC_SIZEALL));
            TRACKMOUSEEVENT tme{sizeof tme, TME_LEAVE, h, 0};
            TrackMouseEvent(&tme);
            return 0;
        }
        case WM_MOUSELEAVE:
            if (hover_ != -2) { hover_ = -2; InvalidateRect(h, nullptr, FALSE); }
            return 0;
        case WM_LBUTTONUP: {
            if (!dragging_) return 0;
            ReleaseCapture();
            dragging_ = false;
            if (drag_moved_) apply_drag();
            else InvalidateRect(h, nullptr, FALSE);
            if (!is_az() && edge_lat(clat_) != clat_) SetTimer(h, 2, 15, nullptr);   // pulled past the edge: glide back
            return 0;
        }
        case WM_LBUTTONDBLCLK:
            if (spots_ && !hits_at((short)LOWORD(lp), (short)HIWORD(lp)).empty()) return 0;   // a station, not the map
            zoom(2.0, (short)LOWORD(lp), (short)HIWORD(lp));
            return 0;
        case WM_MOUSEWHEEL: {
            POINT p{(short)LOWORD(lp), (short)HIWORD(lp)};
            ScreenToClient(h, &p);
            zoom(GET_WHEEL_DELTA_WPARAM(wp) > 0 ? 1.25 : 0.8, p.x, p.y);
            return 0;
        }
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT) return TRUE;
            break;
    }
    return DefWindowProcW(h, m, wp, lp);
}
