// Settings > Lookup methods, View > Log columns, and Edit > Bulk update (change one field in many contacts at once).
#include "app.h"
#include "undo.h"
#include <algorithm>
#include <unordered_map>

using namespace ui;

namespace {
const COLORREF GREY = RGB(0x66, 0x66, 0x66);

// ====================================================================== lookup methods
class LookupMethodsDialog : public Window {
public:
    LookupMethodsDialog(App* app, Window* owner) : app_(app), m_(lookup_methods(app->settings)) {
        create("Lookup methods", 640, 420, owner ? owner : app, false, true);
        root.margin = S(12);
        root.vgap = S(6);
        root.hgap = S(8);
        root.col_weight(0, 1);
        root.row_weight(1, 1);
        HWND top = label("When you type a callsign, these are tried from the top down. Each fills in only what the ones above it "
                         "left empty. Of QRZ, HamQTH and the offline callbook, only the first one that knows the station is asked.");
        root.add(top, 0, 0, S(600), line_h() * 3, EW, 2);
        list_ = listbox();
        SendMessageW(list_, LB_SETITEMHEIGHT, 0, line_h() + S(6));
        root.add(list_, 1, 0, S(440), S(170), NSEW);
        Grid* b = root.add_grid(1, 1, N_);
        b->vgap = S(6);
        int bw = button_w("Turn on / off");
        b->add(button("Turn on / off", [this]() { toggle(); }), 0, 0, bw, button_h(), EW);
        b->add(button("Move up", [this]() { move(-1); }), 1, 0, bw, button_h(), EW);
        b->add(button("Move down", [this]() { move(1); }), 2, 0, bw, button_h(), EW);
        note_ = label("", f_small);
        color(note_, GREY);
        root.add(note_, 2, 0, S(600), line_h(f_small) * 2 + S(4), EW, 2);
        Grid* ok = root.add_grid(3, 0, E_, 2);
        ok->hgap = S(8);
        ok->add(button("Save", [this]() { save(); }), 0, 0, button_w("Cancel"), button_h(), E_);
        ok->add(button("Cancel", [this]() { close(); }), 0, 1, button_w("Cancel"), button_h(), E_);
        on_command(list_, [this](int code) {
            if (code == LBN_SELCHANGE) describe();
            if (code == LBN_DBLCLK) toggle();
        });
        on_enter = [this]() { save(); };
        fill(0);
    }
    bool pre_translate(MSG& m) override {
        if (m.message == WM_KEYDOWN && m.hwnd == list_ && m.wParam == VK_SPACE) { toggle(); return true; }
        if (m.message == WM_KEYDOWN && m.wParam == VK_ESCAPE) { close(); return true; }
        return false;
    }
private:
    App* app_;
    std::vector<LookupMethod> m_;
    HWND list_, note_;

    Str missing(const Str& key) {   // why a method cannot work yet
        auto& s = app_->settings;
        if (key == "qrz" && (u::get(s, "qrz_user").empty() || u::get(s, "qrz_password").empty()))
            return "needs your QRZ username and password";
        if (key == "hamqth" && (u::get(s, "hamqth_user").empty() || u::get(s, "hamqth_password").empty()))
            return "needs your HamQTH username and password";
        if (key == "callbook" && u::get(app_->cb->get_meta(), "fcc_count").empty() && u::get(app_->cb->get_meta(), "ised_count").empty())
            return "not downloaded yet (Data menu)";
        if (key == "cty" && !app_->resolver->loaded()) return "not downloaded yet (Data menu)";
        return "";
    }
    void fill(int sel) {
        SendMessageW(list_, LB_RESETCONTENT, 0, 0);
        for (size_t i = 0; i < m_.size(); i++) {
            Str t = std::to_string(i + 1) + ".  " + lookup_method_title(m_[i].key) + (m_[i].on ? "  -  ON" : "  -  off");
            Str why = m_[i].on ? missing(m_[i].key) : "";
            if (!why.empty()) t += " (" + why + ")";
            SendMessageW(list_, LB_ADDSTRING, 0, (LPARAM)u::W(t).c_str());
        }
        SendMessageW(list_, LB_SETCURSEL, sel, 0);
        describe();
    }
    int cur() { return (int)SendMessageW(list_, LB_GETCURSEL, 0, 0); }
    void describe() {
        int i = cur();
        if (i < 0) return;
        static const std::map<Str, Str> about = {
            {"qrz", "Name, address, grid and more from QRZ.com. Full details need a QRZ XML subscription. Account: Settings > QRZ / HamQTH."},
            {"hamqth", "Name, address, grid and more from HamQTH.com, free with a HamQTH account. Account: Settings > QRZ / HamQTH."},
            {"callbook", "Names and addresses of USA and Canada stations, from the FCC and ISED lists on this computer. Works offline."},
            {"log", "Name, town, state, grid and so on from your own earlier contacts with the station. Works offline."},
            {"cty", "Country, DXCC number, zones and continent from the callsign prefix. Works offline."}};
        set_text(note_, u::get(about, m_[i].key));
    }
    void toggle() {
        int i = cur();
        if (i < 0) return;
        m_[i].on = !m_[i].on;
        fill(i);
    }
    void move(int d) {
        int i = cur(), j = i + d;
        if (i < 0 || j < 0 || j >= (int)m_.size()) return;
        std::swap(m_[i], m_[j]);
        fill(j);
    }
    void save() {
        Str v = lookup_methods_text(m_);
        App* app = app_;
        close();
        app->set_lookup_methods(v);
    }
};

// ====================================================================== log columns
class LogColumnsDialog : public Window {
public:
    explicit LogColumnsDialog(App* app) : app_(app) {
        create("Log columns", 560, 560, app, false, true);
        root.margin = S(12);
        root.vgap = S(6);
        root.hgap = S(8);
        root.col_weight(0, 1);
        root.row_weight(1, 1);
        HWND top = label("Tick the columns to show in the log list, in order from left to right. When they don't fit, the list "
                         "scrolls left and right. Drag a column's edge in the list to change its width.");
        root.add(top, 0, 0, S(520), line_h() * 3, EW, 2);
        list_ = listbox();
        SendMessageW(list_, LB_SETITEMHEIGHT, 0, line_h() + S(4));
        root.add(list_, 1, 0, S(330), S(380), NSEW);
        Grid* b = root.add_grid(1, 1, N_);
        b->vgap = S(6);
        int bw = button_w("Show / hide");
        b->add(button("Show / hide", [this]() { toggle(); }), 0, 0, bw, button_h(), EW);
        b->add(button("Move up", [this]() { move(-1); }), 1, 0, bw, button_h(), EW);
        b->add(button("Move down", [this]() { move(1); }), 2, 0, bw, button_h(), EW);
        b->add(button("Default", [this]() { load(DEFAULT_LOG_COLUMNS); fill(0); }), 3, 0, bw, button_h(), EW, 1, 1, {0, S(12), 0, 0});
        count_ = label("", f_small);
        color(count_, GREY);
        root.add(count_, 2, 0, S(520), line_h(f_small) + S(4), EW, 2);
        Grid* ok = root.add_grid(3, 0, E_, 2);
        ok->hgap = S(8);
        ok->add(button("Save", [this]() { save(); }), 0, 0, button_w("Cancel"), button_h(), E_);
        ok->add(button("Cancel", [this]() { close(); }), 0, 1, button_w("Cancel"), button_h(), E_);
        on_command(list_, [this](int code) { if (code == LBN_DBLCLK) toggle(); });
        on_enter = [this]() { save(); };
        load(u::join(app->log_columns(), ","));
        fill(0);
        destroy_later();
        show();
        SetFocus(list_);
    }
    bool pre_translate(MSG& m) override {
        if (m.message == WM_KEYDOWN && m.hwnd == list_ && m.wParam == VK_SPACE) { toggle(); return true; }
        if (m.message == WM_KEYDOWN && m.wParam == VK_ESCAPE) { close(); return true; }
        return false;
    }
private:
    App* app_;
    std::vector<std::pair<const LogColumn*, bool>> cols_;   // every column: shown or not, in list order
    HWND list_, count_;

    void load(const Str& keys) {   // the chosen ones in their order, then the rest as listed in the catalog
        cols_.clear();
        auto& cat = log_column_catalog();
        for (auto& k : u::split(keys, ','))
            for (auto& c : cat) if (c.key == u::trim(k)) cols_.push_back({&c, true});
        for (auto& c : cat) {
            bool have = false;
            for (auto& x : cols_) have |= x.first == &c;
            if (!have) cols_.push_back({&c, false});
        }
    }
    void fill(int sel) {
        SendMessageW(list_, LB_RESETCONTENT, 0, 0);
        int n = 0;
        for (auto& [c, on] : cols_) {
            n += on;
            Str t = Str(on ? "[X]   " : "[  ]   ") + c->title + (c->head != c->title ? "   (" + c->head + ")" : "");
            SendMessageW(list_, LB_ADDSTRING, 0, (LPARAM)u::W(t).c_str());
        }
        SendMessageW(list_, LB_SETCURSEL, sel, 0);
        set_text(count_, u::commas((long long)n) + " column" + (n == 1 ? "" : "s") +
                             " shown. Space or a double click shows or hides the highlighted one.");
    }
    int cur() { return (int)SendMessageW(list_, LB_GETCURSEL, 0, 0); }
    void toggle() {
        int i = cur();
        if (i < 0) return;
        cols_[i].second = !cols_[i].second;
        fill(i);
    }
    void move(int d) {
        int i = cur(), j = i + d;
        if (i < 0 || j < 0 || j >= (int)cols_.size()) return;
        std::swap(cols_[i], cols_[j]);
        fill(j);
    }
    void save() {
        StrVec keys;
        for (auto& [c, on] : cols_) if (on) keys.push_back(c->key);
        if (keys.empty()) { warn(this, "Choose at least one column."); return; }
        App* app = app_;
        close();
        app->set_log_columns(u::join(keys, ","));
    }
};

// ====================================================================== bulk update
// Replaces every copy of `find` in `s` with `rep`. Without match_case, letters match either way (A-Z only).
// A blank `find` fills an empty field with `rep` and leaves the rest alone.
// With `wild`, % and ? in `find` stand for any text and any one character (u::find_wild).
Str replace_text(const Str& s, const Str& find, const Str& rep, bool match_case, bool wild) {
    if (find.empty()) return u::trim(s).empty() ? rep : s;
    if (wild && u::has_wildcards(find)) {
        Str o;
        size_t p = 0, at, len;
        for (; p < s.size() && u::find_wild(s, find, p, match_case, at, len); p = at + len) o += s.substr(p, at - p) + rep;
        return o + s.substr(p);
    }
    Str hay = match_case ? s : u::lower(s), key = match_case ? find : u::lower(find), out;
    size_t pos = 0;
    for (size_t at; (at = hay.find(key, pos)) != Str::npos; pos = at + key.size()) out += s.substr(pos, at - pos) + rep;
    return out + s.substr(pos);
}

class BulkUpdateDialog : public Window {
public:
    enum Mode { REPLACE, APPEND, FIND };
    explicit BulkUpdateDialog(App* app) : app_(app), sel_(app->selected_ids()) {
        create("Bulk update of contacts", 640, 490, app, false, true);
        root.margin = S(12);
        root.vgap = S(6);
        root.hgap = S(8);
        root.col_weight(1, 1);
        int r = 0;
        lab(r, "Contacts");
        long long total = app->log->count();
        StrVec which;
        if (!sel_.empty()) which.push_back("Highlighted in the log (" + u::commas((long long)sel_.size()) + ")");
        which.push_back("Shown in the log list (" + u::commas((long long)app->shown_ids.size()) + ")");
        which.push_back("Entire log (" + u::commas(total) + ")");
        which_ = combo(which, false, which[0], [this]() { preview(); });
        root.add(which_, r++, 1, edit_w(40) + S(18), edit_h(), W_);
        lab(r, "Dates from");
        Grid* dt = root.add_grid(r++, 1, W_);
        dt->hgap = S(8);
        from_ = edit();
        dt->add(from_, 0, 0, edit_w(11), edit_h(), W_);
        dt->add(label("to", nullptr, SS_CENTERIMAGE), 0, 1, text_w("to") + S(2), edit_h(), W_);
        to_ = edit();
        dt->add(to_, 0, 2, edit_w(11), edit_h(), W_);
        HWND dh = label(date_hint() + ", UTC; leave empty for no limit", f_small, SS_CENTERIMAGE);
        color(dh, GREY);
        dt->add(dh, 0, 3, text_w(date_hint() + ", UTC; leave empty for no limit", f_small) + S(4), edit_h(), W_);
        for (HWND h : {from_, to_}) on_command(h, [this](int code) { if (code == EN_CHANGE) preview(); });
        lab(r, "Field");
        for (auto& f : QSO_FIELDS) fields_.push_back({field_label(f.col, f.label) + "  (" + f.col + ")", f.col});
        std::stable_sort(fields_.begin(), fields_.end(), [](auto& a, auto& b) { return u::lower(a.first) < u::lower(b.first); });
        StrVec names;
        for (auto& f : fields_) names.push_back(f.first);
        Str start;
        for (auto& f : fields_) if (f.second == "comment") start = f.first;
        field_ = combo(names, false, start, [this]() { preview(); });
        SendMessageW(field_, CB_SETMINVISIBLE, 20, 0);
        root.add(field_, r++, 1, edit_w(48) + S(18), edit_h(), EW);
        lab(r, "Change");
        Grid* how = root.add_grid(r++, 1, W_);
        how->hgap = S(16);
        replace_ = make(L"BUTTON", "Replace with", WS_TABSTOP | WS_GROUP | BS_AUTORADIOBUTTON);
        append_ = make(L"BUTTON", "Add to the end", BS_AUTORADIOBUTTON);
        find_r_ = make(L"BUTTON", "Find and replace", BS_AUTORADIOBUTTON);
        SendMessageW(append_, BM_SETCHECK, BST_CHECKED, 0);
        how->add(replace_, 0, 0, text_w("Replace with") + S(26), edit_h(), W_);
        how->add(append_, 0, 1, text_w("Add to the end") + S(26), edit_h(), W_);
        how->add(find_r_, 0, 2, text_w("Find and replace") + S(26), edit_h(), W_);
        for (HWND h : {replace_, append_, find_r_}) on_command(h, [this](int) { preview(); });
        find_lab_ = lab(r, "Find");
        Grid* fg = root.add_grid(r++, 1, EW);
        fg->hgap = S(12);
        fg->col_weight(0, 1);
        find_ = edit();
        fg->add(find_, 0, 0, edit_w(30), edit_h(), EW);
        case_ = check("Match case", false, [this]() { preview(); });
        fg->add(case_, 0, 1, text_w("Match case") + S(26), edit_h(), W_);
        wild_ = check("% and ? match any", false, [this]() { preview(); });
        fg->add(wild_, 0, 2, text_w("% and ? match any") + S(26), edit_h(), W_);
        on_command(find_, [this](int code) { if (code == EN_CHANGE) preview(); });
        value_lab_ = lab(r, "New text");
        Grid* vg = root.add_grid(r++, 1, EW);
        vg->hgap = S(12);
        vg->col_weight(0, 1);
        value_ = edit();
        vg->add(value_, 0, 0, edit_w(30), edit_h(), EW);
        space_ = check("with a space between", true, [this]() { preview(); });
        vg->add(space_, 0, 1, text_w("with a space between") + S(26), edit_h(), W_);
        on_command(value_, [this](int code) { if (code == EN_CHANGE) preview(); });
        note_ = label("", f_small);
        color(note_, GREY);
        root.add(note_, r++, 1, S(460), line_h(f_small) * 2 + S(4), EW);
        prev_ = label("", nullptr);
        root.add(prev_, r++, 0, S(610), line_h() * 4, EW, 2, 1, {0, S(6), 0, 0});
        Grid* b = root.add_grid(r++, 0, E_, 2);
        b->hgap = S(8);
        go_ = button("Update", [this]() { apply(); });
        b->add(go_, 0, 0, button_w("Update"), button_h(), E_);
        b->add(button("Cancel", [this]() { close(); }), 0, 1, button_w("Cancel"), button_h(), E_);
        preview();
        destroy_later();
        show();
        SetFocus(value_);
    }
    bool pre_translate(MSG& m) override {
        if (m.message == WM_KEYDOWN && m.wParam == VK_ESCAPE) { close(); return true; }
        return false;
    }
private:
    App* app_;
    std::vector<long long> sel_;
    std::vector<std::pair<Str, Str>> fields_;   // shown name, column
    HWND from_, to_;
    std::unordered_map<long long, Str> dates_;    // qso_date of every contact, loaded when a date limit is first used
    HWND which_, field_, replace_, append_, find_r_, find_lab_, find_, case_, wild_, value_lab_, value_, space_, note_, prev_, go_;
    Str cache_col_;                               // values of one column for every contact, for find counts
    std::unordered_map<long long, Str> cache_;

    HWND lab(int r, const Str& t) {
        HWND h = label(t, nullptr, SS_CENTERIMAGE | SS_RIGHT);
        root.add(h, r, 0, text_w("Replace with") + S(4), edit_h(), E_);
        return h;
    }
    Str col() {
        Str n = combo_text(field_);
        for (auto& f : fields_) if (f.first == n) return f.second;
        return "";
    }
    Str col_label() {
        for (auto& f : QSO_FIELDS) if (f.col == col()) return field_label(f.col, f.label);
        return col();
    }
    static bool is_time_col(const Str& c) { return is_date_field(c) || c == "time_on" || c == "time_off"; }
    Mode mode() {
        if (SendMessageW(find_r_, BM_GETCHECK, 0, 0) == BST_CHECKED) return FIND;
        return SendMessageW(append_, BM_GETCHECK, 0, 0) == BST_CHECKED ? APPEND : REPLACE;
    }
    // Dates from / to: "" = no limit, "bad" = not a date, else YYYYMMDD
    Str date_box(HWND h) {
        Str t = u::trim(text(h));
        if (t.empty()) return "";
        Str d = parse_date(t);
        return d.empty() ? "bad" : d;
    }
    bool dates_bad() { return date_box(from_) == "bad" || date_box(to_) == "bad"; }
    std::vector<long long> ids() {
        Str w = combo_text(which_);
        std::vector<long long> list;
        if (u::starts(w, "Highlighted")) list = sel_;
        else if (u::starts(w, "Shown")) list = app_->shown_ids;
        else
            for (auto& r : app_->log->conn.query("SELECT id FROM qso")) list.push_back(u::to_int(r["id"]).value_or(0));
        Str a = date_box(from_), b = date_box(to_);
        if (a == "bad" || b == "bad") return {};
        if (a.empty() && b.empty()) return list;
        if (dates_.empty())
            for (auto& r : app_->log->conn.query("SELECT id, qso_date FROM qso")) dates_[u::to_int(r["id"]).value_or(0)] = r["qso_date"];
        std::vector<long long> in;
        for (auto id : list) {
            auto it = dates_.find(id);
            if (it == dates_.end()) continue;
            if ((!a.empty() && it->second < a) || (!b.empty() && it->second > b)) continue;
            in.push_back(id);
        }
        return in;
    }
    const std::unordered_map<long long, Str>& values(const Str& c) {
        if (c != cache_col_) {
            cache_.clear();
            for (auto& r : app_->log->conn.query("SELECT id, " + sql_quote_ident(c) + " AS v FROM qso"))
                cache_[u::to_int(r["id"]).value_or(0)] = is_freq_field(c) ? freq_whole(r["v"]) : r["v"];
            cache_col_ = c;
        }
        return cache_;
    }
    // The contacts that will really change: in find mode only those holding the text.
    std::vector<long long> targets() {
        auto list = ids();
        if (mode() != FIND) return list;
        Str f = text(find_);
        bool mc = checked(case_), wild = checked(wild_) && u::has_wildcards(f);
        size_t at, len;
        Str key = mc ? f : u::lower(f);
        auto& vals = values(col());
        std::vector<long long> hit;
        for (auto id : list) {
            auto it = vals.find(id);
            Str v = it == vals.end() ? Str() : it->second;
            if (f.empty() ? u::trim(v).empty() : wild ? !v.empty() && u::find_wild(v, f, 0, mc, at, len) : (mc ? v : u::lower(v)).find(key) != Str::npos) hit.push_back(id);
        }
        return hit;
    }
    Str result(const Str& old) {
        Str v = text(value_);
        switch (mode()) {
        case FIND: return replace_text(old, text(find_), v, checked(case_), checked(wild_));
        case APPEND: return old.empty() ? v : old + (checked(space_) && !v.empty() ? " " : "") + v;
        default: return v;
        }
    }
    void preview() {
        Mode m = mode();
        Str c = col(), v = text(value_);
        enable(space_, m == APPEND);
        enable(find_, m == FIND);
        enable(case_, m == FIND);
        enable(wild_, m == FIND);
        enable(find_lab_, m == FIND);
        set_text(value_lab_, m == FIND ? "Replace with" : "New text");
        set_text(note_, m == FIND ? "Every copy of the Find text is replaced; an empty Replace with removes it. An empty Find fills only "
                                    "the blank fields."
                                  : "Replace with nothing empties the field. Upper and lower case are kept as typed (the callsign is put "
                                    "in capitals).");
        Str msg;
        bool ok = false;
        if (dates_bad()) msg = "Type the dates as " + date_hint() + " (or YYYYMMDD), or leave them empty.";
        else if (ids().empty()) msg = date_box(from_).empty() && date_box(to_).empty() ? "No contacts are chosen." : "No chosen contact is between those dates.";
        else if (m == APPEND && (is_time_col(c) || is_freq_field(c))) msg = "Text can't be added to dates, times and frequencies. Use Replace with.";
        else if (m == APPEND && v.empty()) msg = "Type the text to add.";
        else if (m == FIND && is_time_col(c)) msg = "Find and replace can't be used on dates and times. Use Replace with.";
        else if (m == FIND && text(find_).empty() && v.empty()) msg = "Type what to put in the empty fields.";
        else {
            auto list = targets();
            if (list.empty())
                msg = text(find_).empty() ? "No chosen contact has an empty " + col_label() + "."
                                          : "No chosen contact has \"" + text(find_) + "\" in " + col_label() + "." +
                                                (u::has_wildcards(text(find_)) && !checked(wild_) ? " Tick \"% and ? match any\" to use them as wildcards." : "");
            else {
                ok = true;
                msg = u::commas((long long)list.size()) + " contact" + (list.size() == 1 ? "" : "s") + " will have " + col_label() +
                      (m == APPEND ? " added to." : m == FIND ? (text(find_).empty() ? " filled in." : " changed.") : v.empty() ? " emptied." : " replaced.");
                if (auto q = app_->log->get_qso(list[0])) {
                    Str old = u::get(*q, c);
                    if (is_freq_field(c)) old = freq_whole(old);
                    if (is_date_field(c)) old = fmt_date(old);
                    Str now = result(old);
                    if (is_date_field(c) && !parse_date(now).empty()) now = fmt_date(parse_date(now));
                    if (c == "call") now = u::upper(now);
                    msg += "\nFor example " + u::get(*q, "call") + " " + fmt_date(u::get(*q, "qso_date")) + ":  \"" + old +
                           "\"  becomes  \"" + now + "\"";
                }
                msg += "\nEdit > Undo puts them back.";
            }
        }
        set_text(prev_, msg);
        enable(go_, ok);
    }
    void apply() {
        Mode m = mode();
        auto list = targets();
        Str c = col(), v = text(value_), f = text(find_);
        if (list.empty() || c.empty()) return;
        if (m == FIND && is_time_col(c)) return;
        if (m == APPEND && (is_time_col(c) || is_freq_field(c))) return;
        if (is_freq_field(c) && m == REPLACE && !v.empty() && !u::to_double(u::one_dot(v))) { warn(this, "Type a frequency in " + freq_unit() + ", for example " + freq_text(14.25) + "."); return; }
        if (is_date_field(c) && m == REPLACE && parse_date(v).empty() && (c == "qso_date" || !v.empty())) { warn(this, "Type a date as YYYYMMDD or " + date_hint() + "."); return; }
        if ((c == "time_on" || c == "time_off") && m == REPLACE && !v.empty() && parse_time(v).empty()) {
            warn(this, "Type a time as HHMM or HH:MM (UTC).");
            return;
        }
        if (is_date_field(c) && m == REPLACE && !parse_date(v).empty()) v = parse_date(v);
        if (is_freq_field(c) && m == REPLACE) v = freq_typed(v);
        if ((c == "time_on" || c == "time_off") && !v.empty() && m == REPLACE) v = parse_time(v);
        Str what = m != FIND      ? "Change " + col_label()
                   : f.empty()    ? "Put \"" + v + "\" in the empty " + col_label()
                                  : "Replace \"" + f + "\" with \"" + v + "\" in " + col_label();
        if (!ask(this, what + " in " + u::commas((long long)list.size()) + " contact" + (list.size() == 1 ? "" : "s") +
                           "?\n\nYou can undo this with Edit > Undo."))
            return;
        Str label = (m == FIND ? "find and replace in " : "bulk update of ") + col_label() + " (" +
                    u::commas((long long)list.size()) + " contacts)";
        App* app = app_;
        bool sp = checked(space_), mc = checked(case_), wild = checked(wild_);
        HWND me = hwnd;
        enable(go_, false);
        set_text(prev_, "Updating...");
        try {
            undo::save(app->log->cfg->conn(), *app->log, "log", label, list, false, {c});
        } catch (std::exception& e) {
            warn(this, Str("The contacts could not be kept for Undo, so nothing was changed.\n\n") + e.what());
            preview();
            return;
        }
        auto* dlg = new ProgressDialog(this, "Bulk update", false);
        static const std::set<Str> qrz_cols = {"qrzcom_qso_upload_status", "qrzcom_qso_upload_date", "qrz_logid"};
        run_bg<long long>(
            [app, list, c, v, f, m, sp, mc, wild, dlg]() -> long long {
                auto conn = app->log->new_connection();
                long long n = 0;
                Tx tx(*conn);
                for (size_t i = 0; i < list.size(); i++) {
                    if (i % 200 == 0) { size_t d = i, t = list.size(); post([dlg, d, t]() { dlg->set_progress((int64_t)d, (int64_t)t); }); }
                    auto q = conn->one("SELECT " + sql_quote_ident(c) + " AS v, qrzcom_qso_upload_status AS up FROM qso WHERE id=?", {list[i]});
                    if (!q) continue;
                    Str old = (*q)["v"], now;
                    const bool mhz = is_freq_field(c) && m != REPLACE;   // changed as it is shown, kept in MHz
                    if (mhz) old = freq_whole(old);
                    if (m == FIND) now = replace_text(old, f, v, mc, wild);
                    else if (m == APPEND) now = old.empty() ? v : old + (sp && !v.empty() ? " " : "") + v;
                    else now = v;
                    if (now == old) continue;
                    if (mhz && !now.empty() && !u::to_double(u::one_dot(now))) continue;   // no longer a number
                    if (mhz) now = freq_typed(now);
                    Row upd = {{c, now}};
                    if ((*q)["up"] == "Y" && !qrz_cols.count(c)) upd["qrzcom_qso_upload_status"] = "M";   // changed since upload
                    app->log->update_qso(list[i], upd, conn.get());
                    n++;
                }
                tx.commit();
                return n;
            },
            [app, me, dlg](long long n) {
                dlg->finish();
                app->undo_changed();
                app->refresh_log();
                app->status("Bulk update: " + u::commas(n) + " contact" + (n == 1 ? "" : "s") + " changed.");
                if (Window* w = Window::from(me)) w->close();
            },
            [this, me, dlg](const Str& e) {
                dlg->finish();
                if (!IsWindow(me)) return;
                error(this, "The update failed: " + e + "\n\nNothing was changed.");
                enable(go_, true);
                preview();
            });
    }
};
}  // namespace

void open_lookup_methods(App* app, Window* owner) {
    LookupMethodsDialog d(app, owner);
    d.run_modal();
}
void open_log_columns(App* app) { new LogColumnsDialog(app); }
void open_bulk_update(App* app) {
    if (app->log->count() == 0) { info(app, "The log is empty."); return; }
    new BulkUpdateDialog(app);
}
