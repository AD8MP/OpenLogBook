// Tools > Reports > Contacts by time of day: how many contacts in each UTC (or local) hour, by band, month or day of the week. A
// colour grid and a table of the same numbers, with filters; a click lists the contacts in the main window. Two periods
// can be compared: the grid then shows the change.
#include "app.h"
#include "paintbox.h"
#include "datasources.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <set>
#include <commdlg.h>

using namespace ui;
using namespace Gdiplus;

namespace {
Color C(COLORREF c) { return Color(255, GetRValue(c), GetGValue(c), GetBValue(c)); }
const char* MONTHS[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
const char* DAYS[] = {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};
const std::vector<std::pair<Str, Str>> CONTS = {{"NA", "North America"}, {"SA", "South America"}, {"EU", "Europe"}, {"AF", "Africa"},
                                                {"AS", "Asia"}, {"OC", "Oceania"}, {"AN", "Antarctica"}};
struct Ink { COLORREF day; operator COLORREF() const { return ink(day); } };   // for the present color scheme
const Ink INK{RGB(0x20, 0x20, 0x20)}, GREY{RGB(0x60, 0x60, 0x60)};

// one hue, light to dark: t = 0 (hardly any) to 1 (the most)
COLORREF heat(double t, bool red = false) {   // red: fewer contacts than in the first period
    static const COLORREF reds[] = {RGB(0xfb, 0xd9, 0xd7), RGB(0xf6, 0xb5, 0xb2), RGB(0xef, 0x8a, 0x87), RGB(0xe5, 0x60, 0x5d),
                                    RGB(0xc9, 0x3c, 0x3a), RGB(0xa6, 0x28, 0x27), RGB(0x7a, 0x1a, 0x1a)};
    static const COLORREF ramp[] = {RGB(0xcc, 0xe3, 0xfd), RGB(0x9d, 0xc8, 0xf7), RGB(0x6a, 0xab, 0xf1), RGB(0x33, 0x8c, 0xed),
                                    RGB(0x23, 0x70, 0xcd), RGB(0x17, 0x57, 0xac), RGB(0x0e, 0x3d, 0x7e)};
    double x = std::min(1.0, std::max(0.0, t)) * 6;
    int i = std::min(5, (int)x);
    return red ? mix(reds[i], reds[i + 1], x - i) : mix(ramp[i], ramp[i + 1], x - i);
}
Str mode_kind(const Str& m) {
    if (m == "SSB" || m == "USB" || m == "LSB" || m == "AM" || m == "FM" || m == "DIGITALVOICE") return "Phone";
    return m == "CW" ? "CW" : "Data";
}
bool png_clsid(CLSID& out) {
    UINT n = 0, sz = 0;
    GetImageEncodersSize(&n, &sz);
    if (!sz) return false;
    std::vector<BYTE> buf(sz);
    auto* info = (ImageCodecInfo*)buf.data();
    GetImageEncoders(n, sz, info);
    for (UINT i = 0; i < n; i++) if (!wcscmp(info[i].MimeType, L"image/png")) { out = info[i].Clsid; return true; }
    return false;
}
Str hh(int h) { return u::fmt("%02d", (h % 24 + 24) % 24); }
Str signed_n(int n) { return (n > 0 ? "+" : "") + std::to_string(n); }
int weekday(int y, int m, int d) {   // 0 = Monday
    static const int t[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    if (m < 3) y--;
    return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d + 6) % 7;
}
// from a real park, summit or area: numbers left in the field by other programs do not count
bool portable(const Row& r) {
    return !first_pota_park(u::get(r, "my_pota_ref")).empty() || u::contains(u::get(r, "my_sota_ref"), "/") ||
           u::contains(u::upper(u::get(r, "my_wwff_ref")), "FF-");
}
Str contacts(long long n) { return u::commas(n) + (n == 1 ? " contact" : " contacts"); }

class TimeStatsWindow : public Window {
public:
    explicit TimeStatsWindow(App* app) : app_(app) {
        create("Contacts by time of day", 1160, 650, app, true, false, 900, 480);
        root.margin = S(10);
        root.vgap = S(6);
        root.col_weight(0, 1);
        const int eh = edit_h();
        auto later = [this](int code) {   // dates: wait until the typing stops
            if (code != EN_CHANGE) return;
            if (typing_) kill_timer(typing_);
            typing_ = after(400, [this]() { typing_ = 0; count(); });
        };
        auto again = [this]() { count(); };
        Grid* f = root.add_grid(0, 0, W_);
        f->hgap = S(8);
        int c = 0;
        auto put = [&](const Str& name, HWND h, int w) {
            f->add(label(name, f_small), 0, c, text_w(name, f_small), line_h(f_small), W_);
            f->add(h, 1, c++, w, eh, W_);
            return h;
        };
        rows_ = put("Show", combo({"Hours by band", "Hours by month", "Hours by weekday"}, false, "Hours by band", again), edit_w(18));
        from_ = put("From (" + date_hint() + ")", edit(), edit_w(12));
        to_ = put("To (" + date_hint() + ")", edit(), edit_w(12));
        band_ = put("Band", combo({"All"}, false, "All", again), edit_w(9));
        mode_ = put("Mode", combo({"All"}, false, "All", again), edit_w(13));
        cont_ = put("Continent", combo({"All"}, false, "All", again), edit_w(16));
        country_ = put("Country", combo({"All"}, false, "All", again), edit_w(22));
        where_ = put("Home / portable", combo({"All", "Home", "Portable"}, false, "All", again), edit_w(12));
        local_ = check("Local time", u::get(app_->settings, "timestats_local") == "1", [this]() {
            Str v = checked(local_) ? "1" : "0";
            app_->log->set_settings({{"timestats_local", v}});
            app_->settings["timestats_local"] = v;
            count();
        });
        f->add(local_, 1, c, text_w("Local time") + S(26), eh, W_);
        Grid* f2 = root.add_grid(1, 0, W_);
        f2->hgap = S(8);
        cmp_ = check("Compare with a second period:", false, [this]() { compare_ticked(); });
        f2->add(cmp_, 0, 0, text_w("Compare with a second period:") + S(26), eh, W_);
        f2->add(label("From"), 0, 1, text_w("From"), line_h(), W_);
        from2_ = edit();
        f2->add(from2_, 0, 2, edit_w(12), eh, W_);
        f2->add(label("To"), 0, 3, text_w("To"), line_h(), W_);
        to2_ = edit();
        f2->add(to2_, 0, 4, edit_w(12), eh, W_);
        Str hint = "The grid then shows the change from the first period to the second.";
        f2->add(label(hint), 0, 5, text_w(hint) + S(8), line_h(), W_);
        ui::enable(from2_, false);
        ui::enable(to2_, false);
        for (HWND h : {from_, to_, from2_, to2_}) on_command(h, later);
        tabs_ = tabs({"Color grid", "Table"}, [this](int i) { show_tab(i); });
        root.add(tabs_, 2, 0, S(600), S(26), EW);
        box_.create(this);
        box_.paint = [this](Graphics& g, int w, int h) { draw(g, w, h, S(100) / 100.0, true); };
        box_.move = [this](int x, int y) { hover(hit(x, y)); };
        box_.leave = [this]() { hover({-2, -2}); };
        box_.click = [this](int x, int y) { list(hit(x, y)); };
        root.add(box_.hwnd, 3, 0, S(800), S(300), NSEW);
        root.row_weight(3, 1);
        lv_.attach(this, listview(LVS_SINGLESEL));
        lv_.sortable = false;
        lv_.on_click = [this](int row) {
            LVHITTESTINFO h{};
            h.pt = lv_.click_pt;
            ListView_SubItemHitTest(lv_.hwnd, &h);
            if (two_) row /= 3;   // first period, second period, change
            if (h.iSubItem > 0) list({row < (int)keys_.size() ? row : -1, h.iSubItem <= 24 ? h.iSubItem - 1 : -1});
        };
        root.add(lv_.hwnd, 3, 0, S(800), S(300), NSEW);
        status_ = label("");
        root.add(status_, 4, 0, S(600), line_h(), EW);

        HMENU bar = CreateMenu(), fm = CreatePopupMenu(), vm = CreatePopupMenu();
        AppendMenuW(fm, MF_STRING, 101, L"Save table as CSV...");
        AppendMenuW(fm, MF_STRING, 102, L"Save picture as PNG...");
        AppendMenuW(fm, MF_STRING, 103, L"Print...\tCtrl+P");
        AppendMenuW(fm, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(fm, MF_STRING, 104, L"Close");
        AppendMenuW(vm, MF_STRING, 105, L"Clear filters");
        AppendMenuW(vm, MF_STRING, 106, L"Refresh\tF5");
        AppendMenuW(bar, MF_POPUP, (UINT_PTR)fm, L"File");
        AppendMenuW(bar, MF_POPUP, (UINT_PTR)vm, L"View");
        SetMenu(hwnd, bar);
        on_menu(101, [this]() { save_csv(); });
        on_menu(102, [this]() { save_png(); });
        on_menu(103, [this]() { print(); });
        on_menu(104, [this]() { close(); });
        on_menu(105, [this]() {
            for (HWND h : {band_, mode_, cont_, country_, where_}) set_combo(h, "All");
            for (HWND h : {from_, to_, from2_, to2_}) set_text(h, "");
            set_check(cmp_, false);
            ui::enable(from2_, false);
            ui::enable(to2_, false);
            count();
        });
        on_menu(106, [this]() { load(); });
        on_destroy = [this]() { g_win = nullptr; };
        destroy_later();
        // at the top of the main window, so the log list below it shows what a click lists
        RECT o, r;
        GetWindowRect(app->hwnd, &o);
        GetWindowRect(hwnd, &r);
        SetWindowPos(hwnd, nullptr, r.left, o.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        show_tab(0);
        load();
        show();
    }
    bool pre_translate(MSG& m) override {
        if (m.message != WM_KEYDOWN) return false;
        if (m.wParam == VK_F5) { load(); return true; }
        if (m.wParam == 'P' && GetKeyState(VK_CONTROL) < 0) { print(); return true; }
        return false;
    }
    LRESULT handle(UINT msg, WPARAM wp, LPARAM lp) override {
        if (msg == WM_ACTIVATE && LOWORD(wp) != WA_INACTIVE && loaded_ && stamp() != stamp_) load();   // the log changed meanwhile
        return Window::handle(msg, wp, lp);
    }
    static TimeStatsWindow* g_win;
private:
    struct Rec { long long id; Str band, mode, cont, country; Str date[2]; signed char hour[2], day[2]; bool away; };   // [0] UTC, [1] local
    struct Counted { const Rec* r; int row, per; };
    struct Cell { int row, hour; };       // -1 = total, -2 = nothing
    App* app_;
    HWND rows_, from_, to_, band_, mode_, cont_, country_, where_, local_, cmp_, from2_, to2_, tabs_, status_;
    PaintBox box_;
    ListView lv_;
    std::vector<Rec> recs_;
    std::vector<Counted> in_;                             // the contacts counted, their row and period (0, 1)
    bool two_ = false;                                    // comparing two periods
    StrVec keys_;                                         // row names
    std::vector<std::array<int, 24>> n_[2];               // per period
    StrVec best_;                                         // the "busiest" lines
    Str stamp_, error_;
    bool loaded_ = false;
    int typing_ = 0, no_time_ = 0;
    Cell hov_{-2, -2};
    double x0_ = 0, y0_ = 0, cw_ = 1, ch_ = 1, tw_ = 1;    // where the grid was drawn
    int zone() { return checked(local_) ? 1 : 0; }
    Str zone_name() { return zone() ? "local time" : "UTC"; }
    Str row_word() { Str s = combo_text(rows_); return s.substr(s.rfind(' ') + 1); }   // "band", "month" or "weekday"

    Str stamp() {
        auto r = app_->log->conn.query("SELECT COUNT(*) AS n, MAX(id) AS i, MAX(updated) AS u FROM qso");
        return r.empty() ? Str() : u::get(r[0], "n") + "/" + u::get(r[0], "i") + "/" + u::get(r[0], "u");
    }
    void load() {
        stamp_ = stamp();
        in_.clear();
        recs_.clear();
        no_time_ = 0;
        std::set<Str> bands, modes, conts, countries;
        for (auto& r : app_->log->conn.query("SELECT id, qso_date, time_on, band, mode, submode, cont, country, "
                                           "my_pota_ref, my_sota_ref, my_wwff_ref FROM qso")) {
            const Str &d = r["qso_date"], &t = r["time_on"];
            auto num = [](const Str& s, size_t at, size_t n) { return s.size() >= at + n ? (int)u::to_int(s.substr(at, n)).value_or(-1) : -1; };
            int y = num(d, 0, 4), mo = num(d, 4, 2), da = num(d, 6, 2), ho = num(t, 0, 2), mi = num(t, 2, 2);
            if (y < 1601 || mo < 1 || mo > 12 || da < 1 || ho < 0 || ho > 23) { no_time_++; continue; }
            Rec x;
            x.id = u::to_int(r["id"]).value_or(0);
            x.band = u::lower(r["band"]);
            x.mode = adif_to_display_mode(r["mode"], r["submode"]);
            x.cont = u::upper(r["cont"]);
            x.country = r["country"];
            x.date[0] = x.date[1] = d.substr(0, 8);
            x.hour[0] = x.hour[1] = (signed char)ho;
            x.day[0] = x.day[1] = (signed char)weekday(y, mo, da);
            x.away = portable(r);
            SYSTEMTIME st{}, lt{};   // with the summer-time rule of that date
            st.wYear = (WORD)y; st.wMonth = (WORD)mo; st.wDay = (WORD)da; st.wHour = (WORD)ho; st.wMinute = (WORD)std::max(0, mi);
            if (SystemTimeToTzSpecificLocalTimeEx(nullptr, &st, &lt)) {
                x.date[1] = u::fmt("%04d%02d%02d", lt.wYear, lt.wMonth, lt.wDay);
                x.hour[1] = (signed char)lt.wHour;
                x.day[1] = (signed char)weekday(lt.wYear, lt.wMonth, lt.wDay);
            }
            bands.insert(x.band); modes.insert(x.mode); conts.insert(x.cont); countries.insert(x.country);
            recs_.push_back(std::move(x));
        }
        auto fill = [](HWND h, StrVec v) {
            v.insert(v.begin(), "All");
            set_combo_values(h, v);
            if (combo_text(h).empty()) set_combo(h, "All");
        };
        StrVec v;
        for (auto& b : band_order(bands)) if (!b.empty()) v.push_back(b);
        fill(band_, v);
        v = {"Phone (any)", "Data (any)"};
        for (auto& m : modes) if (!m.empty()) v.push_back(m);
        fill(mode_, v);
        v.clear();
        for (auto& [k, name] : CONTS) if (conts.count(k)) v.push_back(name);
        fill(cont_, v);
        v.clear();
        for (auto& k : countries) if (!k.empty()) v.push_back(k);
        fill(country_, v);
        loaded_ = true;
        count();
    }
    static StrVec band_order(const std::set<Str>& have) {   // low bands first; names not in the band plan last
        StrVec v;
        for (auto& b : BAND_NAMES()) if (have.count(b)) v.push_back(b);
        for (auto& b : have) if (std::find(v.begin(), v.end(), b) == v.end()) v.push_back(b);
        return v;
    }
    // Ticked with no dates yet: this year so far against the same days of last year; with a first period given, the
    // second is the same days a year later.
    void compare_ticked() {
        bool on = checked(cmp_);
        ui::enable(from2_, on);
        ui::enable(to2_, on);
        auto add_year = [](Str d, int n) {
            d = u::fmt("%04d", (int)u::to_int(d.substr(0, 4)).value_or(2000) + n) + d.substr(4);
            return fmt_date(parse_date(d).empty() ? d.substr(0, 6) + "28" : d);   // 29 February
        };
        if (on && u::trim(text(from2_)).empty() && u::trim(text(to2_)).empty()) {
            Str a = parse_date(text(from_)), b = parse_date(text(to_));
            if (!a.empty() && !b.empty()) {
                set_text(from2_, add_year(a, 1));
                set_text(to2_, add_year(b, 1));
            } else if (u::trim(text(from_)).empty() && u::trim(text(to_)).empty()) {
                Str today = u::utc_str("%Y%m%d"), first = today.substr(0, 4) + "0101";
                set_text(from_, add_year(first, -1));
                set_text(to_, add_year(today, -1));
                set_text(from2_, fmt_date(first));
                set_text(to2_, fmt_date(today));
            }
        }
        count();
    }
    void count() {
        if (!loaded_) return;
        error_.clear();
        Str d[4];
        const bool want = checked(cmp_);
        HWND boxes[] = {from_, to_, from2_, to2_};
        bool full = true;
        for (int i = 0; i < (want ? 4 : 2); i++) {
            Str t = u::trim(text(boxes[i]));
            d[i] = parse_date(t);
            if (d[i].empty()) full = false;
            if (!t.empty() && d[i].empty()) error_ = Str(i % 2 ? "To" : "From") + " is not a full date yet. Type it as " + date_example() + ".";
        }
        two_ = want && full;
        if (want && !full && error_.empty()) error_ = "To compare, fill in both dates of both periods.";
        const int z = zone();
        const Str kind = row_word();
        Str band = combo_text(band_), mode = combo_text(mode_), cont, country = combo_text(country_), where = combo_text(where_);
        for (auto& [k, name] : CONTS) if (name == combo_text(cont_)) cont = k;
        in_.clear();
        std::set<Str> bands;
        for (auto& r : recs_) {   // a date that is not complete yet is left out of the filter
            if (band != "All" && r.band != band) continue;
            if (mode == "Phone (any)" || mode == "Data (any)") { if (mode_kind(r.mode) + " (any)" != mode) continue; }
            else if (mode != "All" && r.mode != mode) continue;
            if (!cont.empty() && r.cont != cont) continue;
            if (country != "All" && r.country != country) continue;
            if (where != "All" && r.away != (where == "Portable")) continue;
            for (int p = 0; p < (two_ ? 2 : 1); p++) {   // periods that overlap both count it
                if (!d[2 * p].empty() && r.date[z] < d[2 * p]) continue;
                if (!d[2 * p + 1].empty() && r.date[z] > d[2 * p + 1]) continue;
                in_.push_back({&r, 0, p});
                bands.insert(r.band);
            }
        }
        keys_ = kind == "month" ? StrVec(MONTHS, MONTHS + 12) : kind == "weekday" ? StrVec(DAYS, DAYS + 7) : band_order(bands);
        std::map<Str, int> at;
        for (size_t k = 0; k < keys_.size(); k++) at[keys_[k]] = (int)k;
        for (auto& n : n_) n.assign(keys_.size(), {});
        for (auto& c : in_) {
            c.row = kind == "month" ? (int)u::to_int(c.r->date[z].substr(4, 2)).value_or(1) - 1 : kind == "weekday" ? c.r->day[z] : at[c.r->band];
            n_[c.per][c.row][c.r->hour[z]]++;
        }
        for (auto& k : keys_) if (k.empty()) k = "(none)";
        find_best();
        StrVec hd = heads();
        hd[0] = zone() ? "Local" : "UTC";
        auto rows = table();
        std::vector<int> w = {two_ ? 96 : 58};
        for (size_t c = 1; c < hd.size(); c++) {   // wide enough for the longest number
            size_t len = c == 25 ? 5 : 3;
            for (auto& r : rows) len = std::max(len, r[c].size());
            w.push_back((two_ ? 19 : 13) + 7 * (int)len);   // a plus sign is wider than a digit
        }
        lv_.columns(hd, w);
        lv_.set_rows(rows);
        hov_ = {-2, -2};
        say();
        box_.redraw();
    }
    int value(Cell c, int p) const {   // contacts in period p
        int t = 0;
        for (int r = 0; r < (int)keys_.size(); r++)
            if (c.row < 0 || r == c.row)
                for (int h = 0; h < 24; h++) if (c.hour < 0 || h == c.hour) t += n_[p][r][h];
        return t;
    }
    int both(Cell c) const { return value(c, 0) + (two_ ? value(c, 1) : 0); }
    int change(Cell c) const { return value(c, 1) - value(c, 0); }
    // the three hours in a row with the most contacts, as "18-21"
    static Str window3(const std::array<int, 24>& a) {
        int b = 0, most = -1;
        for (int h = 0; h < 24; h++) {
            int t = a[h] + a[(h + 1) % 24] + a[(h + 2) % 24];
            if (t > most) { most = t; b = h; }
        }
        return hh(b) + "\xE2\x80\x93" + hh(b + 3);
    }
    void find_best() {
        best_.clear();
        if (in_.empty()) return;
        if (two_) { find_changes(); return; }
        const int z = zone(), rows = (int)keys_.size();
        int top = 0;
        for (int h = 1; h < 24; h++) if (value({-1, h}, 0) > value({-1, top}, 0)) top = h;
        Cell c{0, 0};
        for (int r = 0; r < rows; r++) for (int h = 0; h < 24; h++) if (n_[0][r][h] > n_[0][c.row][c.hour]) c = {r, h};
        best_.push_back("Busiest hour: " + hh(top) + ":00 " + zone_name() + " (" + contacts(value({-1, top}, 0)) + ").  Most in one square: " +
                        keys_[c.row] + " at " + hh(c.hour) + ":00 (" + u::commas(value(c, 0)) + ").");
        const int least = 10;   // fewer says nothing about the time of day
        StrVec v;
        for (int r = 0; r < rows; r++) if (value({r, -1}, 0) >= least) v.push_back(keys_[r] + " " + window3(n_[0][r]));
        if (!v.empty()) best_.push_back("Busiest 3 hours by " + row_word() + ":  " + u::join(v, ",  "));
        v.clear();
        for (auto& [k, name] : CONTS) {
            std::map<Str, int> by;
            std::array<int, 24> all{};
            int total = 0;
            for (auto& c2 : in_) if (c2.r->cont == k) { all[c2.r->hour[z]]++; by[c2.r->band]++; total++; }
            if (total < least) continue;
            Str band;
            int most = 0;
            for (auto& [b, t] : by) if (t > most) { most = t; band = b; }
            v.push_back(name + " " + window3(all) + (combo_text(band_) == "All" ? " (mostly " + band + ")" : Str()));
        }
        if (!v.empty()) best_.push_back("Busiest 3 hours by continent:  " + u::join(v, ",  "));
    }
    void find_changes() {
        const Cell all{-1, -1};
        const int a = value(all, 0), b = value(all, 1);
        best_.push_back("First period: " + contacts(a) + ".  Second period: " + contacts(b) + ".  Change: " + signed_n(b - a) +
                        (a ? u::fmt(" (%+.0f%%).", 100.0 * (b - a) / a) : Str(".")));
        std::vector<std::pair<int, Cell>> v;
        for (int r = 0; r < (int)keys_.size(); r++) for (int h = 0; h < 24; h++) if (int n = change({r, h})) v.push_back({n, {r, h}});
        std::stable_sort(v.begin(), v.end(), [](auto& x, auto& y) { return x.first > y.first; });
        auto name = [&](const std::pair<int, Cell>& x) { return keys_[x.second.row] + " " + hh(x.second.hour) + ":00 (" + signed_n(x.first) + ")"; };
        StrVec up, down;
        for (size_t i = 0; i < v.size() && i < 5 && v[i].first > 0; i++) up.push_back(name(v[i]));
        for (size_t i = v.size(); i-- > 0 && down.size() < 5 && v[i].first < 0;) down.push_back(name(v[i]));
        if (!up.empty()) best_.push_back("Most gained:  " + u::join(up, ",  "));
        if (!down.empty()) best_.push_back("Most lost:  " + u::join(down, ",  "));
    }
    Str filters() {   // for the picture and the printout
        StrVec v;
        Str a = parse_date(text(from_)), b = parse_date(text(to_));
        if (two_)
            v.push_back(fmt_date(a) + " to " + fmt_date(b) + " compared with " + fmt_date(parse_date(text(from2_))) + " to " + fmt_date(parse_date(text(to2_))));
        else {
            if (!a.empty()) v.push_back("from " + fmt_date(a));
            if (!b.empty()) v.push_back("to " + fmt_date(b));
        }
        for (HWND h : {band_, mode_, cont_, country_, where_}) if (combo_text(h) != "All") v.push_back(combo_text(h));
        return v.empty() ? "All contacts" : u::join(v, ", ");
    }
    void say() {
        Str s = error_;
        if (s.empty() && hov_.row > -2) {
            int n = value(hov_, 0);
            s = (hov_.row >= 0 ? keys_[hov_.row] : "All " + row_word() + "s") + ", " +
                (hov_.hour >= 0 ? hh(hov_.hour) + ":00\xE2\x80\x93" + hh(hov_.hour) + ":59 " + zone_name() : Str("all hours")) + ":  ";
            if (two_) s += "first period " + u::commas(n) + ", second " + u::commas(value(hov_, 1)) + "  (" + signed_n(change(hov_)) + ")";
            else {
                s += contacts(n);
                if (hov_.row >= 0 && hov_.hour >= 0 && n) s += u::fmt("  (%.0f%% of ", 100.0 * n / value({hov_.row, -1}, 0)) + keys_[hov_.row] + ")";
            }
            if (both(hov_)) s += two_ ? ".  Click to list both periods' contacts." : ".  Click to list.";
        } else if (s.empty()) {
            s = contacts((long long)in_.size()) + " counted.";
            if (no_time_) s += "  " + u::commas(no_time_) + " without a date or time left out.";
            if (!in_.empty()) s += "  Click a number to list its contacts in the log.";
        }
        set_text(status_, s);
    }
    void hover(Cell c) {
        if (c.row == hov_.row && c.hour == hov_.hour) return;
        hov_ = c;
        box_.cursor = LoadCursor(nullptr, c.row > -2 && both(c) ? IDC_HAND : IDC_ARROW);
        say();
        box_.redraw();
    }
    Cell hit(int x, int y) const {
        if (in_.empty() || x < x0_ || y < y0_) return {-2, -2};
        int c = (int)((x - x0_) / cw_), r = (int)((y - y0_) / ch_);
        if (c >= 24) { if (x > x0_ + 24 * cw_ + tw_) return {-2, -2}; c = -1; }
        if (r > (int)keys_.size()) return {-2, -2};
        return {r == (int)keys_.size() ? -1 : r, c};
    }
    void list(Cell c) {
        if (c.row < -1 || !both(c)) return;
        const int z = zone();
        std::vector<long long> ids;
        for (auto& x : in_)
            if ((c.row < 0 || x.row == c.row) && (c.hour < 0 || x.r->hour[z] == c.hour)) ids.push_back(x.r->id);
        std::sort(ids.begin(), ids.end());
        ids.erase(std::unique(ids.begin(), ids.end()), ids.end());   // in both periods
        Str what = (c.row >= 0 ? keys_[c.row] : Str("all")) + (c.hour >= 0 ? " " + hh(c.hour) + ":00 " + (z ? "local" : "UTC") : Str());
        app_->list_contacts(ids, what);
        set_text(status_, contacts((long long)ids.size()) + " listed in the log. Choose All QSOs there to see the whole log again.");
    }
    void show_tab(int i) {
        ShowWindow(box_.hwnd, i == 0 ? SW_SHOW : SW_HIDE);
        ShowWindow(lv_.hwnd, i == 1 ? SW_SHOW : SW_HIDE);
    }
    std::vector<StrVec> table() {   // when comparing, three lines each: first period, second period, change
        std::vector<StrVec> out;
        for (int r = 0; r <= (int)keys_.size(); r++)
            for (int p = 0; p < (two_ ? 3 : 1); p++) {
                static const char* which[] = {" 1st", " 2nd", " change"};
                Cell c{r < (int)keys_.size() ? r : -1, 0};
                auto num = [&]() { return p == 2 ? signed_n(change(c)) : std::to_string(value(c, p)); };
                StrVec line = {(c.row >= 0 ? keys_[r] : Str("Total")) + (two_ ? which[p] : "")};
                for (c.hour = 0; c.hour < 24; c.hour++) line.push_back(num());
                c.hour = -1;
                line.push_back(num());
                out.push_back(line);
            }
        return out;
    }
    StrVec heads() {
        Str w = row_word();
        w[0] = (char)toupper(w[0]);
        StrVec h = {w + " / " + (zone() ? "local" : "UTC")};
        for (int i = 0; i < 24; i++) h.push_back(hh(i));
        h.push_back("Total");
        return h;
    }

    // ---------- drawing: k = pixels per 96-dpi pixel; on screen the title is left out, as the filters say it
    void draw(Graphics& g, int w, int h, double k, bool screen) {
        DayColors printed(!screen);
        g.Clear(screen ? C(theme.bg) : Color(255, 255, 255, 255));
        auto P = [k](double v) { return (REAL)(v * k); };
        FontFamily ff(L"Segoe UI");
        Font title(&ff, P(18), FontStyleBold, UnitPixel), bold(&ff, P(12), FontStyleBold, UnitPixel), norm(&ff, P(12), FontStyleRegular, UnitPixel);
        SolidBrush ink(C(INK)), grey(C(GREY)), white(Color(255, 255, 255, 255)), dark(Color(255, 0x20, 0x20, 0x20));
        StringFormat ctr, left;
        ctr.SetAlignment(StringAlignmentCenter);
        ctr.SetLineAlignment(StringAlignmentCenter);
        ctr.SetFormatFlags(StringFormatFlagsNoWrap);
        auto mid = [&](const Str& s, Font& f, const RectF& r, Brush& b) { g.DrawString(u::W(s).c_str(), -1, &f, r, &ctr, &b); };
        REAL y = 0;
        if (!screen) {
            g.DrawString(u::W(Str(two_ ? "Change in contacts" : "Contacts") + " by time of day and " + row_word() + ", " + zone_name()).c_str(), -1, &title, PointF(0, y), &ink);
            y += P(26);
            Str call = u::get(app_->settings, "station_callsign");
            g.DrawString(u::W((call.empty() ? Str() : call + ":  ") + filters() + (two_ ? Str(".") : ".  " + contacts((long long)in_.size()) + ".")).c_str(), -1, &norm, PointF(0, y), &grey);
            y += P(24);
        }
        if (in_.empty()) {
            g.DrawString(recs_.empty() ? L"The log has no contacts with a time." : L"No contacts match these filters.", -1, &bold, PointF(0, y + P(10)), &ink);
            return;
        }
        // the busiest times go below the grid, wrapped to the width: measure them first
        REAL text_h = P(6);
        std::vector<REAL> hs;
        for (auto& s : best_) {
            RectF box;
            g.MeasureString(u::W(s).c_str(), -1, &norm, RectF(0, 0, (REAL)w, P(400)), &left, &box);
            hs.push_back(box.Height + P(3));
            text_h += hs.back();
        }
        const int rows = (int)keys_.size();
        const REAL head = P(20), legend = P(26);
        const double x0 = P(52), tw = P(56), cw = (w - x0 - tw) / 24.0, y0 = y + head;
        const double ch = std::min<double>(P(34), std::max<double>(P(14), (h - y0 - legend - text_h) / (rows + 1.0)));
        if (screen) { x0_ = x0; y0_ = y0; cw_ = cw; ch_ = ch; tw_ = tw; }
        int most = 1;
        for (int r = 0; r < rows; r++) for (int c = 0; c < 24; c++) most = std::max(most, two_ ? std::abs(change({r, c})) : n_[0][r][c]);
        mid(zone() ? "Local" : "UTC", bold, RectF(0, y, (REAL)x0, head), grey);
        for (int c = 0; c < 24; c++) mid(hh(c), bold, RectF((REAL)(x0 + c * cw), y, (REAL)cw, head), grey);
        mid("Total", bold, RectF((REAL)(x0 + 24 * cw), y, (REAL)tw, head), grey);
        const REAL gap = std::max<REAL>(1, P(2));
        g.SetSmoothingMode(SmoothingModeNone);
        for (int r = 0; r <= rows; r++) {
            const REAL yy = (REAL)(y0 + r * ch);
            const bool tot = r == rows;
            mid(tot ? Str("Total") : keys_[r], bold, RectF(0, yy, (REAL)x0, (REAL)ch), ink);
            for (int c = 0; c <= 24; c++) {
                Cell cell{tot ? -1 : r, c == 24 ? -1 : c};
                const int v = two_ ? change(cell) : value(cell, 0);
                const bool any = both(cell) > 0;   // no change is not the same as no contacts
                const bool sum = tot || c == 24;
                RectF in((REAL)(x0 + c * cw), yy, (REAL)(c == 24 ? tw : cw) - gap, (REAL)ch - gap);
                double t = 0;
                if (!sum) {
                    t = std::sqrt(std::abs((double)v) / most);   // square root: one very busy square doesn't wash out the rest
                    SolidBrush br(v ? C(heat(t, v < 0)) : any ? C(paper(RGB(0xe2, 0xe2, 0xe2))) : C(paper(RGB(246, 247, 249))));
                    g.FillRectangle(&br, in);
                }
                if (any || sum) mid(two_ ? signed_n(v) : std::to_string(v), sum ? bold : norm, in, t >= 0.55 ? white : v && !sum ? dark : ink);
                if (screen && cell.row == hov_.row && cell.hour == hov_.hour) {
                    Pen p(C(INK), P(2));
                    g.DrawRectangle(&p, in);
                }
            }
        }
        // the colour scale, with the numbers it stands for
        const REAL ly = (REAL)(y0 + (rows + 1) * ch) + P(7);
        REAL lx = (REAL)x0 + P(10);
        mid(two_ ? "Change" : "Contacts", norm, RectF(0, ly, lx, P(14)), grey);
        std::vector<int> steps;
        if (two_) for (double f : {-1.0, -0.5, 0.0, 0.5, 1.0}) steps.push_back((int)std::lround(most * f * std::fabs(f)));
        else for (int i = 1; i <= 5; i++) steps.push_back(i == 5 ? most : (int)std::lround(most * (i / 5.0) * (i / 5.0)));
        for (size_t i = 0; i < steps.size(); i++) {
            const int v = steps[i];
            if ((i && v == steps[i - 1]) || (!v && !two_)) continue;
            SolidBrush br(v ? C(heat(std::sqrt(std::abs((double)v) / most), v < 0)) : C(paper(RGB(0xe2, 0xe2, 0xe2))));
            g.FillRectangle(&br, lx, ly, P(22), P(14));
            g.DrawString(u::W((two_ && v > 0 ? "+" : "") + u::commas(v)).c_str(), -1, &norm, PointF(lx + P(25), ly - P(2)), &grey);
            lx += P(72);
        }
        if (two_) g.DrawString(L"Blue: more in the second period.  Red: fewer.", -1, &norm, PointF(lx + P(8), ly - P(2)), &grey);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        REAL ty = ly + P(22);
        for (size_t i = 0; i < best_.size(); i++) {
            g.DrawString(u::W(best_[i]).c_str(), -1, &norm, RectF(0, ty, (REAL)w, hs[i] + P(4)), &left, &ink);
            ty += hs[i];
        }
    }
    std::unique_ptr<Bitmap> picture() {   // the grid with its title, sharp enough to print
        const double k = 2.5;
        const int wide = 1060, high = 130 + 30 * ((int)keys_.size() + 1) + 110, m = 16;
        Bitmap inner((INT)((wide - 2 * m) * k), (INT)((high - 2 * m) * k), PixelFormat32bppARGB);
        {
            Graphics g(&inner);
            g.SetSmoothingMode(SmoothingModeAntiAlias);
            g.SetTextRenderingHint(TextRenderingHintAntiAlias);
            draw(g, (int)inner.GetWidth(), (int)inner.GetHeight(), k, false);
        }
        auto b = std::make_unique<Bitmap>((INT)(wide * k), (INT)(high * k), PixelFormat32bppARGB);
        Graphics g(b.get());
        g.Clear(Color(255, 255, 255, 255));
        g.DrawImage(&inner, (INT)(m * k), (INT)(m * k), (INT)inner.GetWidth(), (INT)inner.GetHeight());
        return b;
    }
    bool nothing() {
        if (in_.empty()) info(this, "No contacts match these filters.");
        return in_.empty();
    }
    void save_csv() {
        if (nothing()) return;
        Str path = save_file(this, "Save table", "CSV file|*.csv", ".csv", "contacts_by_time.csv");
        if (path.empty()) return;
        Str s;
        auto rows = table();
        rows.insert(rows.begin(), heads());
        for (auto& r : rows) {
            for (size_t i = 0; i < r.size(); i++) s += (i ? "," : "") + u::csv_escape(r[i]);
            s += "\r\n";
        }
        if (u::write_file(path, s)) set_text(status_, "Saved " + path);
        else error(this, "Could not save " + path);
    }
    void save_png() {
        if (nothing()) return;
        Str path = save_file(this, "Save picture", "PNG image|*.png", ".png", "contacts_by_time.png");
        if (path.empty()) return;
        CLSID cl;
        if (png_clsid(cl) && picture()->Save(u::W(path).c_str(), &cl, nullptr) == Ok) set_text(status_, "Saved " + path);
        else error(this, "Could not save " + path);
    }
    void print() {
        if (nothing()) return;
        std::wstring pdf = u::W(u::env("HAMLOG_PRINT_PDF"));   // for tests: straight to this PDF file, no printer
        PRINTDLGW pd{};
        pd.lStructSize = sizeof pd;
        pd.hwndOwner = hwnd;
        if (!pdf.empty()) {
            DEVMODEW dm{};
            dm.dmSize = sizeof dm;
            dm.dmFields = DM_ORIENTATION;
            dm.dmOrientation = DMORIENT_LANDSCAPE;
            pd.hDC = CreateDCW(L"WINSPOOL", L"Microsoft Print to PDF", nullptr, &dm);
        } else {
            pd.Flags = PD_RETURNDEFAULT;   // the default printer's settings, turned to landscape
            if (PrintDlgW(&pd) && pd.hDevMode)
                if (auto* dm = (DEVMODEW*)GlobalLock(pd.hDevMode)) {
                    dm->dmFields |= DM_ORIENTATION;
                    dm->dmOrientation = DMORIENT_LANDSCAPE;
                    GlobalUnlock(pd.hDevMode);
                }
            pd.Flags = PD_RETURNDC | PD_NOSELECTION | PD_NOPAGENUMS | PD_USEDEVMODECOPIESANDCOLLATE;
            BOOL ok = PrintDlgW(&pd);
            DWORD why = ok ? 0 : CommDlgExtendedError();
            if (pd.hDevMode) GlobalFree(pd.hDevMode);
            if (pd.hDevNames) GlobalFree(pd.hDevNames);
            if (!ok) {
                if (why) error(this, "No printer is available.");
                return;
            }
        }
        if (!pd.hDC) { error(this, "No printer is available."); return; }
        DOCINFOW di{sizeof di};
        di.lpszDocName = L"OpenLogBook contacts by time of day";
        if (!pdf.empty()) di.lpszOutput = pdf.c_str();
        bool done = false;
        if (StartDocW(pd.hDC, &di) > 0) {
            if (StartPage(pd.hDC) > 0) {
                auto b = picture();
                const double pw = GetDeviceCaps(pd.hDC, HORZRES), ph = GetDeviceCaps(pd.hDC, VERTRES);
                const double s = std::min(pw / b->GetWidth(), ph / b->GetHeight());
                {
                    Graphics g(pd.hDC);
                    g.SetPageUnit(UnitPixel);
                    g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
                    done = g.DrawImage(b.get(), RectF((REAL)((pw - b->GetWidth() * s) / 2), 0, (REAL)(b->GetWidth() * s), (REAL)(b->GetHeight() * s))) == Ok;
                }
                done = EndPage(pd.hDC) > 0 && done;
            }
            if (done) EndDoc(pd.hDC); else AbortDoc(pd.hDC);
        }
        DeleteDC(pd.hDC);
        if (done) set_text(status_, "Sent to the printer.");
        else error(this, "Could not print.");
    }
};
TimeStatsWindow* TimeStatsWindow::g_win = nullptr;
}  // namespace

void open_time_stats(App* app) {
    if (auto* w = TimeStatsWindow::g_win) {
        if (IsIconic(w->hwnd)) ShowWindow(w->hwnd, SW_RESTORE);
        SetForegroundWindow(w->hwnd);
        return;
    }
    TimeStatsWindow::g_win = new TimeStatsWindow(app);
}
