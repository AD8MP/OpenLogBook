// Tools > Solar flux & band conditions (N0NBH's hamqsl.com solar XML) and Tools > Band plan (US amateur privileges by
// licence class and mode, drawn with GDI+, with the radio's frequency, click to tune, and the DX spots on it).
#include "app.h"
#include "datasources.h"
#include "net.h"
#include "spots.h"
#include "mapview.h"
#include "paintbox.h"
#include <objidl.h>
#include <gdiplus.h>
#include <regex>
#include <cmath>
#include <algorithm>
#include <set>

using namespace ui;
using namespace Gdiplus;

namespace {
Color C(COLORREF c, BYTE a = 255) { return Color(a, GetRValue(c), GetGValue(c), GetBValue(c)); }

// ====================================================================== solar flux and band conditions
struct Solar {
    std::map<Str, Str> v;                       // solarflux, aindex, kindex, xray, sunspots, solarwind, magneticfield, ...
    std::map<Str, std::pair<Str, Str>> bands;   // "80m-40m" -> (day, night)
    StrVec band_order;
    std::vector<std::pair<Str, Str>> vhf;       // "Aurora (northern hemisphere)" -> "Band Closed"
};
Str tag(const Str& xml, const Str& t) {
    size_t a = xml.find("<" + t + ">");
    if (a == Str::npos) return "";
    a += t.size() + 2;
    size_t b = xml.find("</" + t + ">", a);
    return b == Str::npos ? "" : u::trim(u::xml_unescape(xml.substr(a, b - a)));
}
std::optional<Solar> parse_solar(const Str& xml) {
    if (xml.find("<solardata>") == Str::npos) return std::nullopt;
    Solar s;
    for (auto t : {"updated", "solarflux", "aindex", "kindex", "kindexnt", "xray", "sunspots", "heliumline", "protonflux",
                   "electonflux", "aurora", "latdegree", "solarwind", "magneticfield", "geomagfield", "signalnoise", "fof2",
                   "muffactor", "muf"})
        s.v[t] = tag(xml, t);
    static const std::regex band(R"re(<band name="([^"]+)" time="(day|night)">([^<]*)</band>)re");
    for (auto it = std::sregex_iterator(xml.begin(), xml.end(), band); it != std::sregex_iterator(); ++it) {
        Str n = (*it)[1], t = (*it)[2], c = u::trim((*it)[3]);
        if (!s.bands.count(n)) s.band_order.push_back(n);
        (t == "day" ? s.bands[n].first : s.bands[n].second) = c;
    }
    static const std::regex ph(R"re(<phenomenon name="([^"]+)" location="([^"]+)">([^<]*)</phenomenon>)re");
    for (auto it = std::sregex_iterator(xml.begin(), xml.end(), ph); it != std::sregex_iterator(); ++it) {
        Str n = (*it)[1], loc = (*it)[2];
        n = n == "vhf-aurora" ? "Aurora" : n == "E-Skip" ? "Sporadic E" : n;
        loc = u::replace_all(u::replace_all(loc, "_", " "), "hemi", "hemisphere");
        s.vhf.push_back({n + " (" + loc + ")", u::trim((*it)[3])});
    }
    return s;
}
// the last fetch, shared by every time the window is opened (the feed changes every few hours)
std::optional<Solar> g_solar;
double g_solar_at = -1e9;
Str solar_url() { return u::env("HAMLOG_SOLAR_URL").empty() ? download_url("solar") : u::env("HAMLOG_SOLAR_URL"); }
Str solar_line() {
    StrVec v;
    for (auto& [k, name] : std::vector<std::pair<Str, Str>>{{"solarflux", "SFI"}, {"sunspots", "SN"}, {"aindex", "A"}, {"kindex", "K"}, {"xray", "X-ray"}})
        if (!g_solar->v[k].empty()) v.push_back(name + " " + g_solar->v[k]);
    Str f = u::lower(g_solar->v["geomagfield"]);
    static const std::map<Str, Str> LONG = {{"vr quiet", "very quiet"}, {"unsettld", "unsettled"}, {"min strm", "minor storm"}, {"maj strm", "major storm"},
                                            {"sev strm", "severe storm"}, {"ext strm", "extreme storm"}};
    if (LONG.count(f)) f = LONG.at(f);
    if (!f.empty() && f != "no report") v.push_back("field " + f);
    return u::join(v, ", ");
}

class SolarWindow : public Window {
public:
    explicit SolarWindow(App* app) : app_(app) {
        create("Solar flux & band conditions", 640, 560, app, true, false, 520, 420);
        root.margin = S(10);
        root.col_weight(0, 1);
        root.row_weight(0, 1);
        box_.create(this);
        box_.paint = [this](Graphics& g, int w, int h) { draw(g, w, h); };
        root.add(box_.hwnd, 0, 0, S(600), S(500), NSEW);
        HMENU bar = CreateMenu(), fm = CreatePopupMenu();
        AppendMenuW(fm, MF_STRING, 101, L"Refresh now\tF5");
        AppendMenuW(fm, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(fm, MF_STRING, 102, L"Close");
        AppendMenuW(bar, MF_POPUP, (UINT_PTR)fm, L"File");
        SetMenu(hwnd, bar);
        on_menu(101, [this]() { fetch(true); });
        on_menu(102, [this]() { close(); });
        on_destroy = [this]() { g_win = nullptr; };
        set_timer(60 * 60 * 1000, [this]() { fetch(true); });   // the feed is updated every 3 hours
        destroy_later();
        show();
        fetch(false);
    }
    bool pre_translate(MSG& m) override {
        if (m.message == WM_KEYDOWN && m.wParam == VK_F5) { fetch(true); return true; }
        return false;
    }
    static SolarWindow* g_win;
private:
    App* app_;
    PaintBox box_;
    Str msg_;
    bool busy_ = false;
    void fetch(bool force) {
        if (busy_) return;
        if (!force && g_solar && u::mono_seconds() - g_solar_at < 15 * 60) { box_.redraw(); return; }
        busy_ = true;
        msg_ = "Getting the solar data from hamqsl.com...";
        box_.redraw();
        HWND me = hwnd;
        const Str url = solar_url();
        run_bg<HttpResult>([url]() { return http_get(url, 20000); }, [this, me](HttpResult r) {
            if (!IsWindow(me) || Window::from(me) != this) return;
            busy_ = false;
            auto s = r.ok() ? parse_solar(r.body) : std::nullopt;
            if (s) { g_solar = s; g_solar_at = u::mono_seconds(); msg_.clear(); }
            else msg_ = "Could not get the solar data" + Str(r.status ? u::fmt(" (HTTP %d)", r.status) : r.error.empty() ? "" : " (" + r.error + ")") +
                        (g_solar ? ". Showing the last data." : ". Try File > Refresh later.");
            box_.redraw();
        });
    }
    static COLORREF cond_color(const Str& c) {
        Str l = u::lower(c);
        if (l == "good") return RGB(0x2e, 0x7d, 0x32);
        if (l == "fair") return RGB(0xf9, 0xa8, 0x25);
        if (l == "poor") return RGB(0xc6, 0x28, 0x28);
        return RGB(0x88, 0x88, 0x88);
    }
    void draw(Graphics& g, int w, int h) {
        g.Clear(C(theme.bg));
        FontFamily ff(L"Segoe UI");
        Font big(&ff, (REAL)S(20), FontStyleBold, UnitPixel), bold(&ff, (REAL)S(13), FontStyleBold, UnitPixel),
            norm(&ff, (REAL)S(13), FontStyleRegular, UnitPixel), small(&ff, (REAL)S(11), FontStyleRegular, UnitPixel);
        SolidBrush ink(C(ui::ink(RGB(0x20, 0x20, 0x20)))), grey(C(ui::ink(RGB(0x77, 0x77, 0x77)))), white(Color(255, 255, 255, 255));
        auto txt = [&](const Str& s, Font& f, Brush& b, REAL x, REAL y) { g.DrawString(u::W(s).c_str(), -1, &f, PointF(x, y), &b); };
        REAL y = 0;
        if (!msg_.empty()) { txt(msg_, bold, ink, 0, y); y += S(24); }
        if (!g_solar) return;
        const Solar& s = *g_solar;
        auto v = [&](const Str& k) { Str x = u::get(s.v, k); return x.empty() ? Str("-") : x; };
        // the three numbers that matter most, large
        struct Big { const char* t; Str val; Str note; };
        int sfi = (int)u::to_int(v("solarflux")).value_or(0), k = (int)u::to_int(v("kindex")).value_or(0), a = (int)u::to_int(v("aindex")).value_or(0);
        std::vector<Big> bigs = {{"Solar flux", v("solarflux"), sfi >= 150 ? "high: upper HF open" : sfi >= 100 ? "good" : sfi >= 80 ? "fair" : "low"},
                                 {"K index", v("kindex"), k <= 2 ? "quiet" : k <= 4 ? "unsettled" : "storm"},
                                 {"A index", v("aindex"), a <= 7 ? "quiet" : a <= 20 ? "unsettled" : "disturbed"},
                                 {"Sunspots", v("sunspots"), ""}};
        REAL bw = (REAL)w / bigs.size();
        for (size_t i = 0; i < bigs.size(); i++) {
            REAL x = bw * i;
            txt(bigs[i].t, small, grey, x, y);
            txt(bigs[i].val, big, ink, x, y + S(14));
            txt(bigs[i].note, small, grey, x, y + S(42));
        }
        y += S(64);
        // the rest of the numbers, two columns
        std::vector<std::pair<Str, Str>> rest = {{"X-ray", v("xray")}, {"Solar wind", v("solarwind") + " km/s"},
                                                 {"Bz (magnetic field)", v("magneticfield") + " nT"}, {"Proton flux", v("protonflux")},
                                                 {"Aurora", v("aurora") + "  (lat " + v("latdegree") + ")"}, {"Geomagnetic field", v("geomagfield")},
                                                 {"Signal noise", v("signalnoise")}, {"MUF", v("muf")}};
        REAL col = (REAL)w / 2;
        for (size_t i = 0; i < rest.size(); i++) {
            REAL x = (i % 2) * col, yy = y + (REAL)(i / 2) * S(20);
            txt(rest[i].first + ":", norm, grey, x, yy);
            txt(rest[i].second, bold, ink, x + S(130), yy);
        }
        y += (REAL)((rest.size() + 1) / 2) * S(20) + S(10);
        // HF band conditions: day / night
        txt("HF band conditions", bold, ink, 0, y);
        y += S(22);
        REAL c0 = 0, cw = std::min<REAL>(S(130), (REAL)(w - S(110)) / 2), rh = S(24);
        txt("Day", bold, grey, c0 + S(100), y);
        txt("Night", bold, grey, c0 + S(100) + cw + S(6), y);
        y += S(20);
        StringFormat ctr;
        ctr.SetAlignment(StringAlignmentCenter);
        ctr.SetLineAlignment(StringAlignmentCenter);
        for (auto& b : s.band_order) {
            auto& dn = s.bands.at(b);
            txt(b, bold, ink, c0, y + S(4));
            int i = 0;
            for (const Str& c : {dn.first, dn.second}) {
                RectF r(c0 + S(100) + i * (cw + S(6)), y, cw, rh - S(4));
                SolidBrush br(C(cond_color(c)));
                g.FillRectangle(&br, r);
                g.DrawString(u::W(c.empty() ? "-" : c).c_str(), -1, &bold, r, &ctr, &white);
                i++;
            }
            y += rh;
        }
        y += S(8);
        if (!s.vhf.empty() && y < h - S(40)) {
            txt("VHF", bold, ink, 0, y);
            y += S(20);
            for (auto& [n, c] : s.vhf) {
                if (y > h - S(34)) break;
                txt(n + ":", norm, grey, 0, y);
                txt(c, bold, ink, S(260), y);
                y += S(18);
            }
        }
        txt("Updated " + v("updated") + ".  Data: N0NBH, www.hamqsl.com.  Refreshed every hour while open (F5 now).", small, grey, 0, (REAL)h - S(16));
    }
};
SolarWindow* SolarWindow::g_win = nullptr;

// ====================================================================== band plan
// US amateur privileges (FCC Part 97.301 / 97.305) for Extra, General and Technician.
enum Kind { CW_ONLY, CW_DATA, PHONE, ALL, CHANNEL };
struct Seg { double lo, hi; char cls; Kind kind; };
struct Band { Str name; double lo, hi; std::vector<Seg> segs; Str note; };
const std::vector<Band>& plan() {
    static const std::vector<Band> v = {
        {"160m", 1.800, 2.000, {{1.800, 2.000, 'E', ALL}, {1.800, 2.000, 'G', ALL}}, "1500 W PEP"},
        {"80m", 3.500, 4.000, {{3.500, 3.600, 'E', CW_DATA}, {3.600, 4.000, 'E', PHONE}, {3.525, 3.600, 'G', CW_DATA}, {3.800, 4.000, 'G', PHONE},
                               {3.525, 3.600, 'T', CW_ONLY}}, "Technician: CW, 200 W"},
        {"60m", 5.330, 5.410, {{5.3305, 5.3335, 'E', CHANNEL}, {5.3465, 5.3495, 'E', CHANNEL}, {5.3570, 5.3600, 'E', CHANNEL},
                               {5.3715, 5.3745, 'E', CHANNEL}, {5.4035, 5.4065, 'E', CHANNEL},
                               {5.3305, 5.3335, 'G', CHANNEL}, {5.3465, 5.3495, 'G', CHANNEL}, {5.3570, 5.3600, 'G', CHANNEL},
                               {5.3715, 5.3745, 'G', CHANNEL}, {5.4035, 5.4065, 'G', CHANNEL}},
         "5 channels: USB, CW, data; 100 W ERP"},
        {"40m", 7.000, 7.300, {{7.000, 7.125, 'E', CW_DATA}, {7.125, 7.300, 'E', PHONE}, {7.025, 7.125, 'G', CW_DATA}, {7.175, 7.300, 'G', PHONE},
                               {7.025, 7.125, 'T', CW_ONLY}}, "Technician: CW, 200 W"},
        {"30m", 10.100, 10.150, {{10.100, 10.150, 'E', CW_DATA}, {10.100, 10.150, 'G', CW_DATA}}, "CW and data only, 200 W"},
        {"20m", 14.000, 14.350, {{14.000, 14.150, 'E', CW_DATA}, {14.150, 14.350, 'E', PHONE}, {14.025, 14.150, 'G', CW_DATA}, {14.225, 14.350, 'G', PHONE}}, ""},
        {"17m", 18.068, 18.168, {{18.068, 18.110, 'E', CW_DATA}, {18.110, 18.168, 'E', PHONE}, {18.068, 18.110, 'G', CW_DATA}, {18.110, 18.168, 'G', PHONE}}, ""},
        {"15m", 21.000, 21.450, {{21.000, 21.200, 'E', CW_DATA}, {21.200, 21.450, 'E', PHONE}, {21.025, 21.200, 'G', CW_DATA}, {21.275, 21.450, 'G', PHONE},
                                 {21.025, 21.200, 'T', CW_ONLY}}, "Technician: CW, 200 W"},
        {"12m", 24.890, 24.990, {{24.890, 24.930, 'E', CW_DATA}, {24.930, 24.990, 'E', PHONE}, {24.890, 24.930, 'G', CW_DATA}, {24.930, 24.990, 'G', PHONE}}, ""},
        {"10m", 28.000, 29.700, {{28.000, 28.300, 'E', CW_DATA}, {28.300, 29.700, 'E', PHONE}, {28.000, 28.300, 'G', CW_DATA}, {28.300, 29.700, 'G', PHONE},
                                 {28.000, 28.300, 'T', CW_DATA}, {28.300, 28.500, 'T', PHONE}}, "Technician: 200 W"},
        {"6m", 50.000, 54.000, {{50.0, 50.1, 'E', CW_ONLY}, {50.1, 54.0, 'E', ALL}, {50.0, 50.1, 'G', CW_ONLY}, {50.1, 54.0, 'G', ALL},
                                {50.0, 50.1, 'T', CW_ONLY}, {50.1, 54.0, 'T', ALL}}, ""},
        {"2m", 144.000, 148.000, {{144.0, 144.1, 'E', CW_ONLY}, {144.1, 148.0, 'E', ALL}, {144.0, 144.1, 'G', CW_ONLY}, {144.1, 148.0, 'G', ALL},
                                  {144.0, 144.1, 'T', CW_ONLY}, {144.1, 148.0, 'T', ALL}}, ""},
        {"1.25m", 222.000, 225.000, {{222.0, 225.0, 'E', ALL}, {222.0, 225.0, 'G', ALL}, {222.0, 225.0, 'T', ALL}}, ""},
        {"70cm", 420.000, 450.000, {{420.0, 450.0, 'E', ALL}, {420.0, 450.0, 'G', ALL}, {420.0, 450.0, 'T', ALL}}, ""}};
    return v;
}
COLORREF kind_color(Kind k) {
    switch (k) {
        case CW_ONLY: return RGB(0x6a, 0x1b, 0x9a);
        case CW_DATA: return RGB(0x15, 0x65, 0xc0);
        case PHONE: return RGB(0xe6, 0x51, 0x00);
        case ALL: return RGB(0x2e, 0x7d, 0x32);
        case CHANNEL: return RGB(0x00, 0x83, 0x8f);
    }
    return 0;
}
const char* kind_name(Kind k) {
    switch (k) {
        case CW_ONLY: return "CW only";
        case CW_DATA: return "CW, RTTY, data";
        case PHONE: return "Phone, image, CW";
        case ALL: return "All modes";
        case CHANNEL: return "Channel: USB, CW, data";
    }
    return "";
}
const char CLASSES[] = {'E', 'G', 'T'};
const char* class_name(char c) { return c == 'E' ? "Extra" : c == 'G' ? "General" : "Technician"; }

class BandPlanWindow : public Window {
public:
    explicit BandPlanWindow(App* app) : app_(app) {
        create("Band plan (US privileges)", 1100, 700, app, true, false, 700, 420);
        root.margin = S(8);
        root.col_weight(0, 1);
        root.row_weight(1, 1);
        Grid* top = root.add_grid(0, 0, EW);
        top->hgap = S(6);
        StrVec views = {"All HF bands", "VHF / UHF"};
        for (auto& b : plan()) views.push_back(b.name);
        top->add(label("Show", nullptr, SS_CENTERIMAGE), 0, 0, text_w("Show") + S(4), edit_h(), W_);
        view_ = combo(views, false, u::get(app->settings, "bandplan_view", "All HF bands"), [this]() { view_changed(); });
        top->add(view_, 0, 1, edit_w(14) + S(18), edit_h(), W_);
        follow_ = check("Follow the radio's band", u::get(app->settings, "bandplan_follow", "1") == "1", [this]() { save_opts(); box_.redraw(); });
        top->add(follow_, 0, 2, text_w("Follow the radio's band") + S(28), edit_h(), W_, 1, 1, {S(10), 0, 0, 0});
        top->add(label("My licence", nullptr, SS_CENTERIMAGE), 0, 3, text_w("My licence") + S(4), edit_h(), W_, 1, 1, {S(10), 0, 0, 0});
        cls_ = combo({"Extra", "General", "Technician"}, false, u::get(app->settings, "license_class", "Extra"), [this]() { save_opts(); box_.redraw(); });
        top->add(cls_, 0, 4, edit_w(10) + S(18), edit_h(), W_);
        top->col_weight(5, 1);
        info_ = label("", nullptr, SS_CENTERIMAGE | SS_NOPREFIX | SS_ENDELLIPSIS);
        top->add(info_, 0, 5, S(200), edit_h(), EW, 1, 1, {S(10), 0, 0, 0});
        box_.create(this);
        box_.cursor = LoadCursor(nullptr, IDC_HAND);
        box_.paint = [this](Graphics& g, int w, int h) { draw(g, w, h); };
        box_.click = [this](int x, int y) { clicked(x, y); };
        box_.move = [this](int x, int y) { hover(x, y); };
        root.add(box_.hwnd, 1, 0, S(800), S(500), NSEW, 1, 1, {0, S(6), 0, 0});
        HMENU bar = CreateMenu(), fm = CreatePopupMenu();
        AppendMenuW(fm, MF_STRING, 101, L"Close");
        AppendMenuW(bar, MF_POPUP, (UINT_PTR)fm, L"File");
        SetMenu(hwnd, bar);
        on_menu(101, [this]() { close(); });
        on_destroy = [this]() { g_win = nullptr; };
        set_timer(700, [this]() { tick(); });
        destroy_later();
        show();
        tick();
    }
    static BandPlanWindow* g_win;
private:
    App* app_;
    PaintBox box_;
    HWND view_, follow_, cls_, info_;
    double radio_ = 0;
    std::vector<Spot> spots_;
    double spots_at_ = -1e9;
    struct Strip { const Band* b; REAL x0, x1, y0, y1; };   // where each band was drawn
    std::vector<Strip> strips_;
    std::vector<std::pair<RectF, size_t>> spot_hits_;       // spot marks: where, index into spots_

    void save_opts() {
        Settings v = {{"bandplan_view", combo_text(view_)}, {"bandplan_follow", checked(follow_) ? "1" : "0"}, {"license_class", combo_text(cls_)}};
        for (auto& [k, x] : v) app_->settings[k] = x;
        app_->log->set_settings(v);
    }
    void view_changed() {
        // choosing a band by hand stops following the radio, unless it is the radio's band
        Str v = combo_text(view_), rb = freq_to_band(radio_);
        if (checked(follow_) && v != rb && v.find("All") == Str::npos && v != "VHF / UHF") set_check(follow_, false);
        save_opts();
        box_.redraw();
    }
    void set_check(HWND h, bool on) { SendMessageW(h, BM_SETCHECK, on ? BST_CHECKED : BST_UNCHECKED, 0); }
    void tick() {
        double f = u::to_double(app_->form_value("freq")).value_or(0);
        bool changed = std::fabs(f - radio_) > 1e-7;
        radio_ = f;
        if (u::mono_seconds() - spots_at_ > 5) {
            spots_ = spots_shown();
            spots_at_ = u::mono_seconds();
            changed = true;
        }
        if (checked(follow_) && f > 0) {   // follow the radio when it changes band (single-band views)
            Str b = freq_to_band(f), v = combo_text(view_);
            bool shown = false;
            for (auto& s : bands_shown()) if (s->name == b) shown = true;
            if (!b.empty() && !shown) {
                for (auto& x : plan()) if (x.name == b) { set_combo(view_, b); changed = true; }
            }
        }
        if (changed) { box_.redraw(); update_info(); }
    }
    std::vector<const Band*> bands_shown() {
        Str v = combo_text(view_);
        std::vector<const Band*> out;
        for (auto& b : plan()) {
            bool hf = b.hi < 30;
            if ((v == "All HF bands" && hf) || (v == "VHF / UHF" && !hf) || v == b.name) out.push_back(&b);
        }
        return out;
    }
    char my_class() { Str c = combo_text(cls_); return c.empty() ? 'E' : c[0]; }
    // what my licence allows at f: the segment's kind, or none
    std::optional<Kind> allowed(double f) {
        for (auto& b : plan())
            if (f >= b.lo && f <= b.hi)
                for (auto& s : b.segs) if (s.cls == my_class() && f >= s.lo - 1e-9 && f <= s.hi + 1e-9) return s.kind;
        return std::nullopt;
    }
    void update_info() {
        if (radio_ <= 0) { set_text(info_, "Click a band to tune the radio."); return; }
        auto k = allowed(radio_);
        Str b = freq_to_band(radio_);
        Str t = "Radio " + freq_text(radio_) + " " + freq_unit() + (b.empty() ? "" : " (" + b + ")") + "  -  ";
        t += k ? Str(class_name(my_class())) + ": " + kind_name(*k) : "outside " + Str(class_name(my_class())) + " privileges";
        set_text(info_, t);
        if (k) uncolor(info_);
        else color(info_, RGB(0xc6, 0x28, 0x28));
    }
    void draw(Graphics& g, int w, int h) {
        g.Clear(C(theme.bg));
        strips_.clear();
        spot_hits_.clear();
        auto bands = bands_shown();
        if (bands.empty()) return;
        bool single = bands.size() == 1;
        FontFamily ff(L"Segoe UI");
        Font bold(&ff, (REAL)S(13), FontStyleBold, UnitPixel), small(&ff, (REAL)S(10), FontStyleRegular, UnitPixel),
            smallb(&ff, (REAL)S(10), FontStyleBold, UnitPixel), spotf(&ff, (REAL)S(single ? 11 : 9), FontStyleRegular, UnitPixel);
        SolidBrush ink(C(ui::ink(RGB(0x20, 0x20, 0x20)))), grey(C(ui::ink(RGB(0x77, 0x77, 0x77)))), white(Color(255, 255, 255, 255));
        Pen tick(C(ui::ink(RGB(0x99, 0x99, 0x99))), 1.0f), edge(C(ui::ink(RGB(0x55, 0x55, 0x55))), 1.0f);
        // legend at the bottom
        REAL legend_h = S(22);
        REAL lx = 0;
        for (Kind k : {CW_ONLY, CW_DATA, PHONE, ALL, CHANNEL}) {
            SolidBrush br(C(kind_color(k)));
            g.FillRectangle(&br, lx, (REAL)h - legend_h + S(4), (REAL)S(14), (REAL)S(12));
            std::wstring t = u::W(kind_name(k));
            g.DrawString(t.c_str(), -1, &small, PointF(lx + S(18), (REAL)h - legend_h + S(3)), &ink);
            RectF bb;
            g.MeasureString(t.c_str(), -1, &small, PointF(0, 0), &bb);
            lx += S(18) + bb.Width + S(14);
        }
        g.DrawString(L"Red line: the radio.  Click to tune.  Triangles: DX spots (click one to use it).", -1, &small,
                     PointF(lx + S(10), (REAL)h - legend_h + S(3)), &grey);
        REAL label_w = S(single ? 150 : 70);
        REAL avail = (REAL)h - legend_h - S(4);
        REAL per = avail / bands.size();
        REAL spot_h = single ? std::min<REAL>(S(360), per * 0.55f) : std::min<REAL>(S(16), per * 0.22f);
        REAL lane_h = std::max<REAL>(S(5), std::min<REAL>(S(single ? 70 : 14), (per - spot_h - S(single ? 50 : 16)) / 3));
        REAL x0 = label_w, x1 = (REAL)w - S(26);
        char mine = my_class();
        StringFormat ctr;
        ctr.SetAlignment(StringAlignmentCenter);
        ctr.SetLineAlignment(StringAlignmentCenter);
        for (size_t bi = 0; bi < bands.size(); bi++) {
            const Band& b = *bands[bi];
            REAL top = per * bi + S(2);
            auto fx = [&](double f) { return x0 + (REAL)((f - b.lo) / (b.hi - b.lo)) * (x1 - x0); };
            REAL lanes_top = top + spot_h;
            // band name and the lanes' class letters
            g.DrawString(u::W(b.name).c_str(), -1, &bold, PointF(0, lanes_top + (lane_h * 3 - S(14)) / 2 - (single ? S(10) : 0)), &ink);
            if (single && !b.note.empty()) {
                RectF nr(0, lanes_top + lane_h * 3 + S(16), (REAL)w, (REAL)S(16));
                g.DrawString(u::W(b.note).c_str(), -1, &small, nr, nullptr, &grey);
            }
            for (int c = 0; c < 3; c++) {
                REAL ly = lanes_top + lane_h * c;
                RectF lane(x0, ly, x1 - x0, lane_h - 1);
                SolidBrush bg(C(ui::paper(RGB(0xe4, 0xe4, 0xe4))));
                g.FillRectangle(&bg, lane);
                for (auto& s : b.segs) {
                    if (s.cls != CLASSES[c]) continue;
                    REAL a = fx(s.lo), z = std::max(fx(s.hi), a + 2);
                    SolidBrush br(C(kind_color(s.kind), CLASSES[c] == mine ? 255 : 150));
                    g.FillRectangle(&br, a, ly, z - a, lane_h - 1);
                }
                if (lane_h >= S(9)) {   // the class, left of its lane
                    Str t = single ? class_name(CLASSES[c]) : Str(1, CLASSES[c]);
                    if (CLASSES[c] == mine && single) t += " (you)";
                    RectF tr(x0 - S(single ? 100 : 22), ly, S(single ? 96 : 18), lane_h - 1);
                    StringFormat lf;
                    lf.SetAlignment(StringAlignmentFar);
                    lf.SetLineAlignment(StringAlignmentCenter);
                    g.DrawString(u::W(t).c_str(), -1, CLASSES[c] == mine ? &smallb : &small, tr, &lf, CLASSES[c] == mine ? &ink : &grey);
                }
            }
            g.DrawRectangle(&edge, x0, lanes_top, x1 - x0, lane_h * 3 - 1);
            // frequency marks
            REAL ty = lanes_top + lane_h * 3 + S(1);
            double span = b.hi - b.lo;
            double step = span <= 0.06 ? 0.01 : span <= 0.12 ? 0.01 : span <= 0.3 ? 0.025 : span <= 0.5 ? 0.05 : span <= 2 ? 0.1 : span <= 5 ? 0.5 : 5;
            if (!single && span > 0.3 && span <= 0.5) step = 0.1;
            int nt = 0;
            for (double f = std::ceil(b.lo / step - 1e-9) * step; f <= b.hi + 1e-9; f += step) {
                REAL x = fx(f);
                g.DrawLine(&tick, x, ty - S(1), x, ty + S(3));
                if (single || nt % 2 == 0) {
                    Str t = u::shown.khz ? u::fmt("%.0f", f * 1000) : step < 0.1 ? u::fmt("%.3f", f) : step < 1 ? u::fmt("%.1f", f) : u::fmt("%.0f", f);
                    RectF tr(x - S(30), ty + S(2), (REAL)S(60), (REAL)S(12));
                    g.DrawString(u::W(t).c_str(), -1, &small, tr, &ctr, &grey);
                }
                nt++;
            }
            // spots above the lanes
            std::vector<REAL> row_end(single ? std::max(1, (int)((spot_h - S(16)) / S(15))) : 1, -1e9);
            std::set<Str> drawn;   // a station spotted by several clusters or spotters is shown once (the newest)
            for (size_t i = 0; i < spots_.size(); i++) {
                const Spot& s = spots_[i];
                if (s.mhz < b.lo || s.mhz > b.hi) continue;
                if (!drawn.insert(s.call + u::fmt("|%.0f", s.mhz * 1000)).second) continue;
                REAL x = fx(s.mhz);
                PointF tri[3] = {PointF(x, lanes_top - 1), PointF(x - S(4), lanes_top - S(8)), PointF(x + S(4), lanes_top - S(8))};
                SolidBrush sb(C(spot_type_color(s.type == "DX" ? "DX cluster" : s.type == "Tiles" ? "Tiles on the Air" : s.type)));
                g.FillPolygon(&sb, tri, 3);
                RectF hit(x - S(5), lanes_top - S(10), (REAL)S(10), (REAL)S(10));
                if (single) {   // callsigns stacked up so they do not overlap
                    std::wstring t = u::W(s.call);
                    RectF bb;
                    g.MeasureString(t.c_str(), -1, &spotf, PointF(0, 0), &bb);
                    for (size_t r = 0; r < row_end.size(); r++) {
                        if (x - bb.Width / 2 <= row_end[r]) continue;
                        REAL yy = lanes_top - S(12) - (REAL)(r + 1) * (bb.Height + 1);
                        if (yy < top) break;
                        g.DrawLine(&tick, x, yy + bb.Height, x, lanes_top - S(8));
                        g.DrawString(t.c_str(), -1, &spotf, PointF(x - bb.Width / 2, yy), &ink);
                        row_end[r] = x + bb.Width / 2 + S(3);
                        hit = RectF(x - bb.Width / 2, yy, bb.Width, lanes_top - yy);
                        break;
                    }
                }
                spot_hits_.push_back({hit, i});
            }
            // the radio
            if (radio_ >= b.lo && radio_ <= b.hi) {
                REAL x = fx(radio_);
                Pen rp(C(RGB(0xd3, 0x2f, 0x2f)), (REAL)S(2));
                g.DrawLine(&rp, x, lanes_top - S(4), x, lanes_top + lane_h * 3 + S(3));
            }
            strips_.push_back({&b, x0, x1, top, lanes_top + lane_h * 3 + S(14)});
        }
    }
    const Spot* spot_at(int x, int y) {
        for (auto it = spot_hits_.rbegin(); it != spot_hits_.rend(); ++it)
            if (it->first.Contains((REAL)x, (REAL)y) && it->second < spots_.size()) return &spots_[it->second];
        return nullptr;
    }
    std::optional<double> freq_at(int x, int y) {
        for (auto& s : strips_)
            if (y >= s.y0 && y <= s.y1 && x >= s.x0 - 2 && x <= s.x1 + 2) {
                double f = s.b->lo + (x - s.x0) / (s.x1 - s.x0) * (s.b->hi - s.b->lo);
                f = std::clamp(f, s.b->lo, s.b->hi);
                double step = s.b->hi < 30 ? 0.0005 : 0.005;   // 500 Hz on HF, 5 kHz above
                return std::round(f / step) * step;
            }
        return std::nullopt;
    }
    void hover(int x, int y) {
        if (const Spot* s = spot_at(x, y)) {
            set_text(info_, s->call + "  " + freq_text(s->mhz) + " " + freq_unit() + " " + (s->mode.empty() ? s->raw_mode : s->mode) + "  " +
                                (s->type == "DX" ? s->comment : s->type + " " + s->ref));
            uncolor(info_);
            return;
        }
        if (auto f = freq_at(x, y)) {
            auto k = allowed(*f);
            set_text(info_, freq_text(*f) + " " + freq_unit() + "  -  " + (k ? Str(class_name(my_class())) + ": " + kind_name(*k) : "outside your privileges") +
                                "  (click to tune)");
            if (k) uncolor(info_);
            else color(info_, RGB(0xc6, 0x28, 0x28));
            return;
        }
        update_info();
    }
    void clicked(int x, int y) {
        if (const Spot* s = spot_at(x, y)) { Spot copy = *s; app_->use_spot(copy); return; }
        if (auto f = freq_at(x, y)) {
            if (!allowed(*f)) app_->status(freq_text(*f) + " " + freq_unit() + " is outside " + class_name(my_class()) + " privileges");
            app_->tune_to(*f);
            radio_ = *f;
            box_.redraw();
        }
    }
};
BandPlanWindow* BandPlanWindow::g_win = nullptr;
}  // namespace

void solar_now(std::function<void(const Str&)> got) {
    if (g_solar && u::mono_seconds() - g_solar_at < 15 * 60) { got(solar_line()); return; }
    const Str url = solar_url();
    run_bg<HttpResult>([url]() { return http_get(url, 20000); }, [got](HttpResult r) {
        auto s = r.ok() ? parse_solar(r.body) : std::nullopt;
        if (s) { g_solar = s; g_solar_at = u::mono_seconds(); }
        got(s ? solar_line() : Str());
    }, [got](const Str&) { got(""); });
}
void open_solar(App* app) {
    if (SolarWindow::g_win && SolarWindow::g_win->hwnd) { ShowWindow(SolarWindow::g_win->hwnd, SW_RESTORE); SetForegroundWindow(SolarWindow::g_win->hwnd); return; }
    SolarWindow::g_win = new SolarWindow(app);
}
void open_bandplan(App* app) {
    if (BandPlanWindow::g_win && BandPlanWindow::g_win->hwnd) { ShowWindow(BandPlanWindow::g_win->hwnd, SW_RESTORE); SetForegroundWindow(BandPlanWindow::g_win->hwnd); return; }
    BandPlanWindow::g_win = new BandPlanWindow(app);
}
