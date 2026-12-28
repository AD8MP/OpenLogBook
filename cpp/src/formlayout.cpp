// View > New Contact layout: saved arrangements of the New Contact boxes, and the window to design them in.
#include "app.h"
#include "formlayout.h"
#include "paintbox.h"
#include "bands.h"
#include <windowsx.h>
#include <algorithm>
#include <cmath>
using namespace ui;

FormLayout default_form_layout() {
    static const FormLayout d = {"Default",
        {{"call", 0, 0, 8}, {"time_on", 0, 8, 4}, {"date", 0, 12, 4}, {"time_off", 0, 16, 4}, {BOX_REALTIME, 0, 20, 4}, {BOX_CLOCK, 0, 24, 12},
         {"freq", 1, 0, 4}, {"band", 1, 4, 4}, {"mode", 1, 8, 4}, {"rst_sent", 1, 12, 4}, {"rst_rcvd", 1, 16, 4}, {"tx_pwr", 1, 20, 4},
         {"contest_id", 1, 24, 4}, {"stx_string", 1, 28, 4}, {"srx_string", 1, 32, 4},
         {"name", 2, 0, 8}, {"qth", 2, 8, 8}, {"state", 2, 16, 4}, {"cnty", 2, 20, 8}, {"gridsquare", 2, 28, 4}, {"qsl_via", 2, 32, 4},
         {"country", 3, 0, 8}, {"dxcc", 3, 8, 4}, {"cqz", 3, 12, 4}, {"ituz", 3, 16, 4}, {"prop_mode", 3, 20, 4}, {"sat_name", 3, 24, 4},
         {"iota", 3, 28, 4}, {"cont", 3, 32, 4},
         {"comment", 4, 0, 24}, {"stx", 4, 24, 4}, {"srx", 4, 28, 4}, {"n3fjp_initials", 4, 32, 4},
         {"pota_ref", 5, 0, 6}, {"my_pota_ref", 5, 6, 6}, {"sota_ref", 5, 12, 6}, {"my_sota_ref", 5, 18, 6}, {"wwff_ref", 5, 24, 6}, {"my_wwff_ref", 5, 30, 6},
         {BOX_PARKS_TODAY, 6, 0, 36}, {"notes", 7, 0, 36}},
        {{"call", 0, 0, 12}, {"time_on", 0, 12, 5}, {"date", 0, 17, 7}, {"time_off", 0, 24, 5}, {BOX_REALTIME, 0, 29, 7},
         {"freq", 1, 0, 6}, {"band", 1, 6, 6}, {"mode", 1, 12, 6}, {"rst_sent", 1, 18, 6}, {"rst_rcvd", 1, 24, 6}, {"tx_pwr", 1, 30, 6},
         {"contest_id", 2, 0, 12}, {"stx_string", 2, 12, 6}, {"srx_string", 2, 18, 6}, {"stx", 2, 24, 6}, {"srx", 2, 30, 6},
         {"name", 3, 0, 12}, {"qth", 3, 12, 12}, {"state", 3, 24, 6}, {"cnty", 3, 30, 6},
         {"gridsquare", 4, 0, 6}, {"qsl_via", 4, 6, 6}, {"country", 4, 12, 12}, {"dxcc", 4, 24, 6}, {"cqz", 4, 30, 6},
         {"ituz", 5, 0, 6}, {"prop_mode", 5, 6, 6}, {"sat_name", 5, 12, 12}, {"iota", 5, 24, 6}, {"cont", 5, 30, 6},
         {"comment", 6, 0, 18}, {"notes", 6, 18, 12}, {"n3fjp_initials", 6, 30, 6},
         {"pota_ref", 7, 0, 6}, {"my_pota_ref", 7, 6, 6}, {"sota_ref", 7, 12, 6}, {"my_sota_ref", 7, 18, 6}, {"wwff_ref", 7, 24, 6}, {"my_wwff_ref", 7, 30, 6},
         {BOX_PARKS_TODAY, 8, 0, 36}}};
    return d;
}
const StrVec& form_extra_fields() {
    static const StrVec v = [] {
        // the program itself fills these in, from the other boxes or when it uploads
        const std::set<Str> own = {"qso_date", "qso_date_off", "submode", "distance", "lat", "lon", "qrz_logid", "qrzcom_qso_upload_status", "qrzcom_qso_upload_date"};
        const FormLayout d = default_form_layout();
        StrVec o;
        for (auto& f : QSO_FIELDS) if (!own.count(f.col) && !form_box(d.full, f.col)) o.push_back(f.col);
        return o;
    }();
    return v;
}
Str form_box_title(const Str& key) {
    if (key == BOX_REALTIME) return "Real-time";
    if (key == BOX_CLOCK) return "Clocks and weather";
    if (key == BOX_PARKS_TODAY) return "Park count today";
    auto it = App::FIELD_TITLES().find(key);
    if (it != App::FIELD_TITLES().end()) return it->second;
    for (auto& f : QSO_FIELDS) if (key == f.col) return field_label(f.col, f.label);
    return key;
}
const FormBox* form_box(const FormBoxes& v, const Str& key) {
    for (auto& b : v) if (b.key == key) return &b;
    return nullptr;
}
int form_min_w(const Str& key, bool dock) {
    if (key == "call") return dock ? 9 : 5;
    if (key == BOX_CLOCK) return 11;
    if (key == BOX_REALTIME) return dock ? 7 : 4;
    if (key == BOX_PARKS_TODAY) return 8;
    if (key == "date" || key == "band" || key == "mode" || key == "prop_mode") return dock ? 5 : 3;
    return dock ? 3 : 2;
}
static int usual_w(const Str& key, bool dock) {
    const FormLayout d = default_form_layout();
    if (auto* b = form_box(dock ? d.dock : d.full, key)) return key == BOX_PARKS_TODAY || (key == "notes" && !dock) ? 18 : b->w;
    return key == "email" || key == "address" ? (dock ? 12 : 8) : dock ? 6 : 4;
}
static bool known_box(const Str& key, bool dock) {
    if (key == BOX_CLOCK) return !dock;   // beside the DX spots the clocks are above the spots
    static const std::set<Str> extra(form_extra_fields().begin(), form_extra_fields().end());
    const FormLayout d = default_form_layout();
    return form_box(d.full, key) || extra.count(key);
}

// One row: the boxes that overlap move aside, in the order of their middles. What is several rows high stays where it is.
static bool settle_row(FormBoxes& v, int row, const Str& key, bool dock) {
    std::vector<std::pair<int, int>> walls;   // from, to
    std::vector<FormBox*> in;
    for (auto& b : v) {
        if (row < b.row || row >= b.row + b.h) continue;
        if (b.h > 1) walls.push_back({b.x, b.x + b.w});
        else in.push_back(&b);
    }
    std::sort(walls.begin(), walls.end());
    for (size_t i = 1; i < walls.size(); i++) if (walls[i].first < walls[i - 1].second) return false;
    std::vector<std::pair<int, int>> gaps;
    int from = 0;
    for (auto& w : walls) { gaps.push_back({from, w.first}); from = w.second; }
    gaps.push_back({from, FORM_UNITS});
    std::vector<std::vector<FormBox*>> to(gaps.size());
    for (auto* b : in) {
        const double mid = b->x + b->w / 2.0;
        size_t best = 0;
        double dist = 1e9;
        for (size_t i = 0; i < gaps.size(); i++) {
            const double d = mid < gaps[i].first ? gaps[i].first - mid : mid > gaps[i].second ? mid - gaps[i].second : 0;
            if (d < dist) { dist = d; best = i; }
        }
        to[best].push_back(b);
    }
    for (size_t i = 0; i < gaps.size(); i++) {
        auto& g = to[i];
        std::stable_sort(g.begin(), g.end(), [](FormBox* a, FormBox* b) { return 2 * a->x + a->w < 2 * b->x + b->w; });
        int sum = 0;
        for (auto* b : g) sum += b->w;
        const int over = sum - (gaps[i].second - gaps[i].first);
        if (over > 0) {   // the one being placed gives way, down to its least width
            FormBox* me = nullptr;
            for (auto* b : g) if (b->key == key) me = b;
            if (!me || me->w - over < form_min_w(key, dock)) return false;
            me->w -= over;
        }
        int at = gaps[i].first;
        for (auto* b : g) { b->x = std::max(b->x, at); at = b->x + b->w; }
        at = gaps[i].second;
        for (auto it = g.rbegin(); it != g.rend(); ++it) { (*it)->x = std::min((*it)->x, at - (*it)->w); at = (*it)->x; }
    }
    return true;
}
bool form_settle(FormBoxes& v, const Str& key, bool dock) {
    FormBoxes t = v;
    const FormBox* b = form_box(t, key);
    if (!b) return false;
    const int r0 = b->row, r1 = b->row + b->h;
    for (int r = r0; r < r1; r++) if (!settle_row(t, r, key, dock)) return false;
    v = t;
    return true;
}
static int rows_of(const FormBoxes& v) {
    int n = 0;
    for (auto& b : v) n = std::max(n, b.row + b.h);
    return n;
}
bool form_add(FormBoxes& v, const Str& key, bool dock, int rows) {
    FormBox b{key, 0, 0, usual_w(key, dock), 1};
    for (int r = 0; r < rows; r++) {
        bool used[FORM_UNITS + 1] = {};
        for (auto& o : v) if (r >= o.row && r < o.row + o.h) for (int i = o.x; i < o.x + o.w; i++) used[i] = true;
        int run = 0;
        for (int i = 0; i < FORM_UNITS; i++) {
            run = used[i] ? 0 : run + 1;
            if (run == b.w) { b.row = r; b.x = i - run + 1; v.push_back(b); return true; }
        }
    }
    return false;
}
void form_compact(FormBoxes& v) {
    for (int r = rows_of(v) - 1; r >= 0; r--) {
        bool used = false;
        for (auto& b : v) used |= r >= b.row && r < b.row + b.h;
        if (!used) for (auto& b : v) if (b.row > r) b.row--;
    }
}
static FormBoxes read_boxes(const Json& j, bool dock) {
    FormBoxes v;
    std::set<Str> had;
    for (auto& e : j.a) {
        if (e.a.size() < 4) continue;
        FormBox b{e.a[0].str(), (int)e.a[1].num(), (int)e.a[2].num(), (int)e.a[3].num(), e.a.size() > 4 ? (int)e.a[4].num(1) : 1};
        if (!known_box(b.key, dock) || !had.insert(b.key).second) continue;
        b.h = b.key == "notes" ? std::clamp(b.h, 1, 6) : 1;
        b.row = std::clamp(b.row, 0, FORM_ROWS - b.h);
        b.w = std::clamp(b.w, form_min_w(b.key, dock), FORM_UNITS);
        b.x = std::clamp(b.x, 0, FORM_UNITS - b.w);
        v.push_back(b);
        if (!form_settle(v, b.key, dock)) { v.pop_back(); form_add(v, b.key, dock, FORM_ROWS); }
    }
    if (!form_box(v, "call")) {   // always there
        for (auto& b : v) b.row++;
        v.insert(v.begin(), {"call", 0, 0, usual_w("call", dock), 1});
    }
    form_compact(v);
    return v;
}
std::vector<FormLayout> read_form_layouts(const Str& json) {
    std::vector<FormLayout> v;
    bool ok = true;
    const Json j = Json::parse(json.empty() ? Str("[]") : json, &ok);
    if (!ok || j.t != Json::Array) return v;
    for (auto& e : j.a) {
        FormLayout l{u::trim(e["name"].str()), {}, {}};
        bool twice = u::lower(l.name) == "default" || l.name.empty();
        for (auto& o : v) twice |= u::lower(o.name) == u::lower(l.name);
        if (twice || v.size() >= FORM_LAYOUTS) continue;
        const FormLayout d = default_form_layout();
        l.full = e["full"].size() ? read_boxes(e["full"], false) : d.full;
        l.dock = e["dock"].size() ? read_boxes(e["dock"], true) : d.dock;
        v.push_back(l);
    }
    return v;
}
Str write_form_layouts(const std::vector<FormLayout>& v) {
    Json out = Json::array();
    for (auto& l : v) {
        Json o = Json::object();
        o["name"] = Json(l.name);
        for (int d = 0; d < 2; d++) {
            Json a = Json::array();
            for (auto& b : d ? l.dock : l.full) {
                Json e = Json::array();
                e.push(Json(b.key)); e.push(Json(b.row)); e.push(Json(b.x)); e.push(Json(b.w)); e.push(Json(b.h));
                a.push(e);
            }
            o[d ? "dock" : "full"] = a;
        }
        out.push(o);
    }
    return out.dump();
}

// ====================================================================== the window
namespace {
Gdiplus::Color gc(COLORREF c, int a = 255) { return Gdiplus::Color((BYTE)a, GetRValue(c), GetGValue(c), GetBValue(c)); }

std::optional<Str> ask_name(Window* parent, const Str& title, const Str& now) {
    Window w;
    w.create(title, 380, 110, parent, false, true);
    w.root.margin = S(12);
    w.root.vgap = S(6);
    w.root.col_weight(0, 1);
    std::optional<Str> out;
    w.root.add(w.label("Name of the layout:"), 0, 0, S(350), line_h(), EW);
    HWND e = w.edit(now);
    SendMessageW(e, EM_LIMITTEXT, 40, 0);
    w.root.add(e, 1, 0, S(350), edit_h(), EW);
    Grid* b = w.root.add_grid(2, 0, E_);
    b->hgap = S(6);
    auto ok = [&]() { out = u::trim(text(e)); w.close(1); };
    b->add(w.button("OK", ok), 0, 0, S(90), button_h());
    b->add(w.button("Cancel", [&]() { w.close(0); }), 0, 1, S(90), button_h());
    w.on_enter = ok;
    w.center_on(parent);
    SetFocus(e);
    w.after(20, [e]() { SendMessageW(e, EM_SETSEL, 0, -1); });
    w.run_modal();
    return out && !out->empty() ? out : std::nullopt;
}

class LayoutWindow : public Window {
    enum { L_NEW = 100, L_SAVEAS, L_RENAME, L_DELETE, E_UNDO, E_HIDE, E_ROW, E_SAME, E_RESET };
public:
    explicit LayoutWindow(App* app) : app_(app) {
        create("New Contact layout", 1160, 640, app, true, true, 900, 520);
        HMENU m = CreateMenu(), l = CreatePopupMenu(), e = CreatePopupMenu();
        auto add = [this](HMENU h, int id, const wchar_t* t, std::function<void()> fn) { AppendMenuW(h, MF_STRING, id, t); on_menu(id, fn); };
        add(l, L_NEW, L"New, from the default...", [this]() { make_new(); });
        add(l, L_SAVEAS, L"Save as...", [this]() { save_as(); });
        AppendMenuW(l, MF_SEPARATOR, 0, nullptr);
        add(l, L_RENAME, L"Rename...", [this]() { rename(); });
        add(l, L_DELETE, L"Delete...", [this]() { remove(); });
        add(e, E_UNDO, L"Undo\tCtrl+Z", [this]() { undo(); });
        AppendMenuW(e, MF_SEPARATOR, 0, nullptr);
        add(e, E_HIDE, L"Turn off the highlighted box\tDel", [this]() { hide(sel_); });
        add(e, E_ROW, L"Insert an empty row above it", [this]() { insert_row(); });
        AppendMenuW(e, MF_SEPARATOR, 0, nullptr);
        add(e, E_SAME, L"Show the same boxes in the other arrangement", [this]() { same_boxes(); });
        add(e, E_RESET, L"Put this arrangement back to the default", [this]() { change([this]() { boxes() = view_ ? default_form_layout().dock : default_form_layout().full; }); });
        AppendMenuW(m, MF_POPUP, (UINT_PTR)l, L"Layout");
        AppendMenuW(m, MF_POPUP, (UINT_PTR)e, L"Edit");
        SetMenu(hwnd, m);
        edit_menu_ = e;

        root.margin = S(10);
        root.vgap = S(6);
        root.hgap = S(8);
        root.col_weight(0, 1);
        root.row_weight(1, 1);
        Grid* t = root.add_grid(0, 0, EW, 2);
        t->hgap = S(6);
        t->add(label("Layout:"), 0, 0, text_w("Layout:") + S(4), line_h());
        name_ = combo({}, false, "", [this]() { picked(); });
        t->add(name_, 0, 1, edit_w(24), edit_h());
        t->add(label("Arrangement for:"), 0, 2, text_w("Arrangement for:") + S(4), line_h(), W_, 1, 1, {S(14), 0, 0, 0});
        const StrVec views = {"New Contact alone", "New Contact beside the DX spots"};
        view_cb_ = combo(views, false, views[0], [this]() { view_ = combo_text(view_cb_) != "New Contact alone"; sel_.clear(); undo_.clear(); shown(); });
        t->add(view_cb_, 0, 3, edit_w(30), edit_h());
        t->col_weight(4, 1);

        pic_.create(this, WS_TABSTOP);
        root.add(pic_.hwnd, 1, 0, S(700), S(300), NSEW);
        pic_.paint = [this](Gdiplus::Graphics& g, int w, int h) { paint(g, w, h); };
        pic_.click = [this](int x, int y) { down(x, y); };
        pic_.move = [this](int x, int y) { moved(x, y); };
        pic_.up = [this]() { up(); };
        pic_.dblclick = [this](int x, int y) { down(x, y); };
        pic_.key = [this](int vk) { key(vk); };
        Grid* r = root.add_grid(1, 1, NSEW);
        r->vgap = S(4);
        r->col_weight(0, 1);
        r->row_weight(2, 1);
        r->add(label("Turned off", f_bold), 0, 0, S(220), line_h(f_bold), EW);
        find_ = edit();
        SendMessageW(find_, EM_SETCUEBANNER, TRUE, (LPARAM)L"Find a box");
        r->add(find_, 1, 0, S(220), edit_h(), EW);
        on_command(find_, [this](int code) { if (code == EN_CHANGE) fill_list(); });
        list_ = listbox();
        r->add(list_, 2, 0, S(220), S(200), NSEW);
        on_command(list_, [this](int code) { if (code == LBN_DBLCLK) put_in(); });

        note_ = label("", f_small);
        root.add(note_, 2, 0, S(600), line_h(f_small) * 3, EW, 2);
        Grid* b = root.add_grid(3, 0, E_, 2);
        b->hgap = S(8);
        use_ = button("Save and use", [this]() { use(); }, true);
        b->add(use_, 0, 0, button_w("Save and use") + S(16), button_h());
        b->add(button("Close", [this]() { try_close(); }), 0, 1, button_w("Close") + S(10), button_h());
        on_close = [this]() { try_close(); return false; };

        saved_ = app->form_layouts();
        load(app->form_layout_name());
        view_ = app->form_docked();
        set_combo(view_cb_, views[view_]);
        shown();
    }
    bool pre_translate(MSG& m) override {
        if (m.message == WM_KEYDOWN) {
            if (m.wParam == VK_ESCAPE) {
                if (SendMessageW(name_, CB_GETDROPPEDSTATE, 0, 0) || SendMessageW(view_cb_, CB_GETDROPPEDSTATE, 0, 0)) return false;
                if (drag_ != None) { boxes() = before_; drag_ = None; ReleaseCapture(); shown(); return true; }
                try_close();
                return true;
            }
            if (m.wParam == 'Z' && GetKeyState(VK_CONTROL) < 0 && m.hwnd != find_) { undo(); return true; }
            if (m.wParam == VK_RETURN && (m.hwnd == list_ || m.hwnd == find_)) { put_in(); return true; }
        }
        if (m.message == WM_RBUTTONUP && m.hwnd == pic_.hwnd) {
            const Str k = hit(GET_X_LPARAM(m.lParam), GET_Y_LPARAM(m.lParam));
            if (k.empty()) return true;
            sel_ = k;
            shown();
            POINT p;
            GetCursorPos(&p);
            TrackPopupMenu(edit_menu_, TPM_RIGHTBUTTON, p.x, p.y, 0, hwnd, nullptr);
            return true;
        }
        // from the list onto the picture
        const POINT at{GET_X_LPARAM(m.lParam), GET_Y_LPARAM(m.lParam)};
        if (m.hwnd == list_ && m.message == WM_LBUTTONDOWN) { from_ = at; pulling_ = true; }
        if (m.message == WM_LBUTTONUP) pulling_ = false;
        if (pulling_ && m.hwnd == list_ && m.message == WM_MOUSEMOVE && (m.wParam & MK_LBUTTON) && std::abs(at.x - from_.x) + std::abs(at.y - from_.y) > S(6)) {
            pulling_ = false;
            const Str k = listed();
            SendMessageW(list_, WM_LBUTTONUP, 0, m.lParam);
            if (k.empty()) return true;
            begin(k, Move);
            fresh_ = {k, 0, 0, usual_w(k, view_), 1};
            off_x_ = fresh_.w / 2.0;
            off_row_ = 0.5;
            SetCapture(pic_.hwnd);
            return true;
        }
        return false;
    }
private:
    enum Drag { None, Move, Wide, High };
    App* app_;
    HMENU edit_menu_;
    HWND name_, view_cb_, find_, list_, note_, use_;
    PaintBox pic_;
    std::vector<FormLayout> saved_;
    FormLayout cur_;
    FormBoxes was_[2];                  // as they were loaded
    StrVec keys_;                       // of the lines in the list
    bool view_ = false;                 // true: beside the DX spots
    Str sel_;
    std::vector<FormBoxes> undo_;
    Drag drag_ = None;
    Str drag_key_;
    FormBoxes before_;
    FormBox fresh_, want_;              // the box as it was picked up; where it is wanted
    bool no_room_ = false, out_ = false, dragged_ = false, pulling_ = false;
    double off_x_ = 0, off_row_ = 0;
    POINT from_{};

    FormBoxes& boxes() { return view_ ? cur_.dock : cur_.full; }
    bool dirty() { return !(cur_.full == was_[0] && cur_.dock == was_[1]); }
    bool is_default() { return cur_.name == "Default"; }
    int rows() { return std::max(rows_of(boxes()), app_->form_rows_fit(view_)); }

    // ---------------------------------------------------------------- the picture
    double cw() { RECT r; GetClientRect(pic_.hwnd, &r); return std::max(1.0, (r.right - 2.0 * S(6)) / FORM_UNITS); }
    double rh() { RECT r; GetClientRect(pic_.hwnd, &r); return std::min<double>(S(54), std::max(1.0, (r.bottom - 2.0 * S(6)) / rows())); }
    Gdiplus::RectF rect(const FormBox& b) {
        return Gdiplus::RectF((float)(S(6) + b.x * cw() + S(2)), (float)(S(6) + b.row * rh() + S(1)), (float)(b.w * cw() - S(4)), (float)(b.h * rh() - S(4)));
    }
    Str hit(int x, int y) {
        for (auto& b : boxes()) if (rect(b).Contains((float)x, (float)y)) return b.key;
        return "";
    }
    static Str sample(const Str& k) {
        static const std::map<Str, Str> m = {{"call", "K1ABC"}, {"time_on", "18:47"}, {"date", "2026-12-27"}, {"time_off", "18:49"}, {"freq", "14.260"}, {"band", "20m"},
            {"mode", "SSB"}, {"rst_sent", "59"}, {"rst_rcvd", "59"}, {"tx_pwr", "100"}, {"name", "Alex"}, {"state", "NH"}, {"country", "United States"},
            {"gridsquare", "FN43"}, {"dxcc", "291"}, {"cqz", "5"}, {"ituz", "8"}, {"cont", "NA"}, {"stx", "012"}, {"n3fjp_initials", "PE"}, {"pota_ref", "US-5678"}};
        auto it = m.find(k);
        return it == m.end() ? Str() : it->second;
    }
    void paint(Gdiplus::Graphics& g, int w, int h) {
        using namespace Gdiplus;
        g.Clear(gc(theme.bg));
        g.SetSmoothingMode(SmoothingModeNone);
        Pen faint(gc(mix(theme.bg, theme.text, .10)));
        for (int r = 0; r <= rows(); r++) { const int y = (int)(S(6) + r * rh()) - S(1); g.DrawLine(&faint, S(6), y, w - S(6), y); }
        FontFamily ff(L"Segoe UI");
        Font small(&ff, (float)S(11), FontStyleRegular, UnitPixel), normal(&ff, (float)S(13), FontStyleRegular, UnitPixel), big(&ff, (float)S(16), FontStyleBold, UnitPixel);
        SolidBrush ink(gc(ui::ink(RGB(0x20, 0x20, 0x20)))), dim(gc(ui::ink(RGB(0x60, 0x60, 0x60)))), paper(gc(theme.box));
        StringFormat one(StringFormatFlagsNoWrap);
        one.SetTrimming(StringTrimmingEllipsisCharacter);
        one.SetLineAlignment(StringAlignmentCenter);
        for (auto& b : boxes()) {
            const RectF r = rect(b);
            const bool picked = b.key == sel_, plain = b.key[0] == '_';
            const Str title = form_box_title(b.key);
            if (picked) { SolidBrush glow(gc(RGB(0x1f, 0x6f, 0xc9), 46)); g.FillRectangle(&glow, r.X - S(2), r.Y - S(1), r.Width + S(4), r.Height + S(3)); }
            const float lh = std::min<float>((float)S(15), r.Height * .42f);
            const RectF top(r.X, r.Y, r.Width, lh), in(r.X, plain ? r.Y : r.Y + lh, r.Width, plain ? r.Height : r.Height - lh);
            Pen edge(gc(picked ? RGB(0x1f, 0x6f, 0xc9) : (theme.night ? RGB(0x60, 0x60, 0x60) : RGB(0xa0, 0xa0, 0xa0))));
            if (plain) {
                edge.SetDashStyle(DashStyleDash);
                g.DrawRectangle(&edge, in);
                g.DrawString(u::W(title).c_str(), -1, &small, in, &one, &ink);
            } else {
                g.DrawString(u::W(title).c_str(), -1, &small, top, &one, &ink);
                g.FillRectangle(&paper, in);
                g.DrawRectangle(&edge, in);
                const RectF val(in.X + S(3), in.Y, in.Width - S(4), in.Height);
                g.DrawString(u::W(sample(b.key)).c_str(), -1, b.key == "call" ? &big : &normal, val, &one, &dim);
            }
            if (picked) {   // where to pull to change its size
                SolidBrush grip(gc(RGB(0x1f, 0x6f, 0xc9)));
                g.FillRectangle(&grip, r.X + r.Width - S(4), in.Y, (float)S(4), in.Height);
                if (b.key == "notes") g.FillRectangle(&grip, r.X, r.Y + r.Height - S(4), r.Width, (float)S(4));
            }
        }
        if (drag_ != None && dragged_ && no_room_ && !out_) {
            Pen red(gc(RGB(0xc6, 0x28, 0x28)), (float)S(2));
            g.DrawRectangle(&red, rect(want_));
        }
        if (GetFocus() == pic_.hwnd) { Pen f(gc(RGB(0x1f, 0x6f, 0xc9))); g.DrawRectangle(&f, 0, 0, w - 1, h - 1); }
    }

    // ---------------------------------------------------------------- the mouse
    void begin(const Str& k, Drag d) {
        drag_ = d;
        drag_key_ = k;
        before_ = boxes();
        dragged_ = no_room_ = false;
        out_ = !form_box(before_, k);
    }
    Drag grip(const Str& k, int x, int y) {
        const FormBox* b = form_box(boxes(), k);
        if (!b) return None;
        const Gdiplus::RectF r = rect(*b);
        if (k == "notes" && y >= r.Y + r.Height - S(6)) return High;
        return x >= r.X + r.Width - S(7) ? Wide : Move;
    }
    void down(int x, int y) {
        sel_ = hit(x, y);
        if (!sel_.empty()) {
            begin(sel_, grip(sel_, x, y));
            fresh_ = *form_box(boxes(), sel_);
            off_x_ = (x - S(6)) / cw() - fresh_.x;
            off_row_ = (y - S(6)) / rh() - fresh_.row;
            from_ = {x, y};
        }
        shown();
    }
    void moved(int x, int y) {
        if (drag_ == None) {
            const Drag d = grip(hit(x, y), x, y);
            pic_.cursor = LoadCursor(nullptr, d == Wide ? IDC_SIZEWE : d == High ? IDC_SIZENS : d == Move ? IDC_SIZEALL : IDC_ARROW);
            SetCursor(pic_.cursor);
            return;
        }
        if (!dragged_ && form_box(before_, drag_key_) && std::abs(x - from_.x) + std::abs(y - from_.y) < S(4)) return;
        dragged_ = true;
        RECT r;
        GetClientRect(pic_.hwnd, &r);
        want_ = fresh_;
        out_ = false;
        const double ux = (x - S(6)) / cw(), uy = (y - S(6)) / rh();
        if (drag_ == Move) {
            out_ = drag_key_ != "call" && (x < -S(8) || y < -S(8) || x > r.right + S(8) || y > r.bottom + S(8));
            want_.x = std::clamp((int)std::lround(ux - off_x_), 0, FORM_UNITS - want_.w);
            want_.row = std::clamp((int)std::floor(uy - off_row_ + .5), 0, rows() - want_.h);
        } else if (drag_ == Wide) want_.w = std::clamp((int)std::lround(ux) - want_.x, form_min_w(drag_key_, view_), FORM_UNITS - want_.x);
        else want_.h = std::clamp((int)std::lround(uy) - want_.row, 1, std::min(6, rows() - want_.row));
        FormBoxes t;
        for (auto& b : before_) if (b.key != drag_key_) t.push_back(b);
        no_room_ = false;
        if (!out_) {
            t.push_back(want_);
            no_room_ = !form_settle(t, drag_key_, view_);
        }
        boxes() = no_room_ ? before_ : t;
        sel_ = out_ ? "" : drag_key_;
        SetCursor(LoadCursor(nullptr, out_ || no_room_ ? IDC_NO : drag_ == Wide ? IDC_SIZEWE : drag_ == High ? IDC_SIZENS : IDC_SIZEALL));
        pic_.redraw();
    }
    void up() {
        if (drag_ == None) return;
        drag_ = None;
        const FormBoxes now = boxes();
        boxes() = before_;
        change([&]() { boxes() = now; });
    }

    // ---------------------------------------------------------------- changes
    static bool same(FormBoxes a, FormBoxes b) {   // in whatever order
        auto by = [](const FormBox& x, const FormBox& y) { return x.key < y.key; };
        std::sort(a.begin(), a.end(), by);
        std::sort(b.begin(), b.end(), by);
        return a == b;
    }
    void change(std::function<void()> fn) {
        const FormBoxes old = boxes();
        fn();
        if (same(old, boxes())) boxes() = old;
        else undo_.push_back(old);
        if (!form_box(boxes(), sel_)) sel_.clear();
        shown();
    }
    void undo() {
        if (undo_.empty()) return;
        boxes() = undo_.back();
        undo_.pop_back();
        if (!form_box(boxes(), sel_)) sel_.clear();
        shown();
    }
    void hide(const Str& k) {
        if (k.empty()) return;
        if (k == "call") { info(this, "The Callsign box is always shown."); return; }
        change([&]() { auto& v = boxes(); v.erase(std::remove_if(v.begin(), v.end(), [&](const FormBox& b) { return b.key == k; }), v.end()); });
    }
    void put_in() {
        const Str k = listed();
        if (k.empty()) return;
        bool ok = true;
        change([&]() { ok = form_add(boxes(), k, view_, rows()); if (ok) sel_ = k; });
        if (!ok) info(this, "There is no gap wide enough for " + form_box_title(k) + ". Turn off a box or make one narrower first.");
    }
    void insert_row() {
        const FormBox* b = form_box(boxes(), sel_);
        if (!b) return;
        const int at = b->row;
        if (rows_of(boxes()) >= rows()) { info(this, "All " + std::to_string(rows()) + " rows are in use. That is as many as fit on this screen."); return; }
        change([&]() { for (auto& x : boxes()) if (x.row >= at) x.row++; });
    }
    void same_boxes() {   // the other arrangement gets what this one has, and nothing else
        FormBoxes& me = boxes();
        FormBoxes& it = view_ ? cur_.full : cur_.dock;
        it.erase(std::remove_if(it.begin(), it.end(), [&](const FormBox& b) { return b.key != BOX_CLOCK && !form_box(me, b.key); }), it.end());
        StrVec no;
        for (auto& b : me) if (known_box(b.key, !view_) && !form_box(it, b.key) && !form_add(it, b.key, !view_, app_->form_rows_fit(!view_))) no.push_back(form_box_title(b.key));
        shown();
        if (!no.empty()) info(this, "There was no room in the other arrangement for: " + u::join(no, ", ") + ".");
    }
    void key(int vk) {
        const FormBox* b = form_box(boxes(), sel_);
        if (vk == VK_SPACE) {   // the next box, in reading order
            FormBoxes v = boxes();
            std::sort(v.begin(), v.end(), [](const FormBox& x, const FormBox& y) { return std::make_pair(x.row, x.x) < std::make_pair(y.row, y.x); });
            size_t i = 0;
            while (i < v.size() && v[i].key != sel_) i++;
            sel_ = v[i + 1 < v.size() ? i + 1 : 0].key;
            shown();
            return;
        }
        if (!b) return;
        if (vk == VK_DELETE) { hide(sel_); return; }
        const int dx = vk == VK_RIGHT ? 1 : vk == VK_LEFT ? -1 : 0, dy = vk == VK_DOWN ? 1 : vk == VK_UP ? -1 : 0;
        if (!dx && !dy) return;
        const bool size = GetKeyState(VK_SHIFT) < 0;
        const FormBox was = *b;
        for (int n = 1; n <= FORM_UNITS; n++) {   // past a neighbor in one go
            FormBoxes t = boxes();
            for (auto& x : t) if (x.key == sel_) {
                if (size) { x.w += dx; if (sel_ == "notes") x.h += dy; }
                else { x.x += dx * n; x.row += dy * n; }
                if (x.w < form_min_w(sel_, view_) || x.h < 1 || x.h > 6 || x.x < 0 || x.x + x.w > FORM_UNITS || x.row < 0 || x.row + x.h > rows()) return;
            }
            if (form_settle(t, sel_, view_)) {
                const FormBox* now = form_box(t, sel_);
                if (size || (dx > 0 && now->x > was.x) || (dx < 0 && now->x < was.x) || dy) { change([&]() { boxes() = t; }); return; }
            }
            if (size) return;
        }
    }

    // ---------------------------------------------------------------- the list and the notes below
    Str listed() {
        const int i = (int)SendMessageW(list_, LB_GETCURSEL, 0, 0);
        return i >= 0 && i < (int)keys_.size() ? keys_[i] : "";
    }
    void fill_list() {
        const Str had = listed(), f = u::lower(u::trim(text(find_)));
        const int top = (int)SendMessageW(list_, LB_GETTOPINDEX, 0, 0);
        SendMessageW(list_, WM_SETREDRAW, FALSE, 0);
        SendMessageW(list_, LB_RESETCONTENT, 0, 0);
        keys_.clear();
        auto put = [&](const Str& k) {
            if (!known_box(k, view_) || form_box(boxes(), k)) return;
            const Str t = form_box_title(k);
            if (!f.empty() && u::lower(t).find(f) == Str::npos) return;
            keys_.push_back(k);
            SendMessageW(list_, LB_ADDSTRING, 0, (LPARAM)u::W(t).c_str());
            if (k == had) SendMessageW(list_, LB_SETCURSEL, keys_.size() - 1, 0);
        };
        const FormLayout d = default_form_layout();
        for (auto& b : d.full) put(b.key);
        for (auto& k : form_extra_fields()) put(k);
        if (listed().empty() && !keys_.empty() && !f.empty()) SendMessageW(list_, LB_SETCURSEL, 0, 0);
        SendMessageW(list_, LB_SETTOPINDEX, top, 0);
        SendMessageW(list_, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(list_, nullptr, TRUE);
    }
    void shown() {
        StrVec names = {"Default"};
        for (auto& l : saved_) names.push_back(l.name);
        set_combo_values(name_, names);
        set_combo(name_, cur_.name);
        fill_list();
        pic_.redraw();
        set_title(Str("New Contact layout - ") + cur_.name + (dirty() ? " (changed)" : ""));
        set_text(use_, dirty() ? "Save and use" : "Use");
        for (int id : {L_RENAME, L_DELETE}) EnableMenuItem(GetMenu(hwnd), id, is_default() ? MF_GRAYED : MF_ENABLED);
        EnableMenuItem(GetMenu(hwnd), E_UNDO, undo_.empty() ? MF_GRAYED : MF_ENABLED);
        for (int id : {E_HIDE, E_ROW}) EnableMenuItem(GetMenu(hwnd), id, sel_.empty() ? MF_GRAYED : MF_ENABLED);
        Str t = "Drag a box to move it, its right edge to make it wider or narrower, and off the picture to turn it off. Drag a box from the list to turn it on.";
        t += "\n" + Str(is_default() ? "The default itself never changes: you are asked for a name when you save. " : "") + std::to_string(rows()) + " rows fit on this screen.";
        auto has = [this](const char* k) { return form_box(boxes(), k) != nullptr; };
        StrVec no;
        if (!has("freq") && !has("band")) no.push_back("Freq or Band");
        if (!has("mode")) no.push_back("Mode");
        if (!no.empty()) t += "\nWithout a radio connected you cannot change " + u::join(no, " or ") + ": the last one used is logged.";
        else {
            StrVec d;
            for (auto& b : boxes()) if (known_box(b.key, !view_) && !form_box(view_ ? cur_.full : cur_.dock, b.key)) d.push_back("+" + form_box_title(b.key));
            for (auto& b : view_ ? cur_.full : cur_.dock) if (known_box(b.key, view_) && !form_box(boxes(), b.key)) d.push_back("-" + form_box_title(b.key));
            if (!d.empty()) t += "\nUnlike the other arrangement: " + (d.size() > 6 ? std::to_string(d.size()) + " boxes" : u::join(d, ", ")) + ". Edit > Show the same boxes makes them alike.";
        }
        set_text(note_, t);
    }

    // ---------------------------------------------------------------- layouts
    void load(const Str& name) {
        cur_ = default_form_layout();
        for (auto& l : saved_) if (l.name == name) cur_ = l;
        was_[0] = cur_.full;
        was_[1] = cur_.dock;
        undo_.clear();
        sel_.clear();
    }
    bool may_drop() { return !dirty() || ask(this, "The changes to \"" + cur_.name + "\" are not saved.\n\nGo on without them?"); }
    void picked() {
        const Str n = combo_text(name_);
        if (n == cur_.name) return;
        if (may_drop()) load(n);
        shown();
    }
    std::optional<Str> new_name(const Str& title, const Str& now) {
        if (saved_.size() >= FORM_LAYOUTS && title != "Rename layout") { info(this, "There are " + std::to_string(FORM_LAYOUTS) + " layouts already. Delete one first."); return std::nullopt; }
        Str n = now;
        for (;;) {
            auto t = ask_name(this, title, n);
            if (!t) return std::nullopt;
            n = *t;
            bool used = u::lower(n) == "default";
            for (auto& l : saved_) used |= u::lower(l.name) == u::lower(n) && !(title == "Rename layout" && l.name == cur_.name);
            if (!used) return n;
            info(this, "There is already a layout named \"" + n + "\". Choose another name.");
        }
    }
    void store() {
        for (FormBoxes* v : {&cur_.full, &cur_.dock}) form_compact(*v);
        bool have = false;
        for (auto& l : saved_) if (l.name == cur_.name) { l = cur_; have = true; }
        if (!have) saved_.push_back(cur_);
        was_[0] = cur_.full;
        was_[1] = cur_.dock;
        app_->save_form_layouts(saved_);
    }
    void make_new() {
        if (!may_drop()) return;
        auto n = new_name("New layout", "");
        if (!n) return;
        load("Default");
        cur_.name = *n;
        store();
        shown();
    }
    bool save_as() {
        auto n = new_name("Save layout as", "");
        if (!n) return false;
        cur_.name = *n;
        store();
        shown();
        return true;
    }
    void rename() {
        if (is_default()) return;
        auto n = new_name("Rename layout", cur_.name);
        if (!n || *n == cur_.name) return;
        const Str old = cur_.name;
        for (auto& l : saved_) if (l.name == old) l.name = *n;
        cur_.name = *n;
        const bool used = app_->form_layout_name() == old;
        app_->save_form_layouts(saved_);
        if (used) app_->use_form_layout(*n);
        shown();
    }
    void remove() {
        if (is_default() || !ask(this, "Delete the layout \"" + cur_.name + "\"?\n\nThis cannot be undone. Your contacts are not touched.")) return;
        const Str old = cur_.name;
        saved_.erase(std::remove_if(saved_.begin(), saved_.end(), [&](const FormLayout& l) { return l.name == old; }), saved_.end());
        const bool used = app_->form_layout_name() == old;
        app_->save_form_layouts(saved_);
        if (used) app_->use_form_layout("Default");
        load("Default");
        shown();
    }
    void use() {
        if (dirty()) {
            if (is_default()) { if (!save_as()) return; }
            else store();
        }
        App* app = app_;
        const Str n = cur_.name;
        close();
        app->use_form_layout(n);
    }
    void try_close() { if (may_drop()) close(); }
};
}  // namespace

void open_form_layouts(App* app) {
    LayoutWindow w(app);
    w.run_modal();
}
