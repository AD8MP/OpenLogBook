// Help > User guide. The text is res\guide.txt, built into the exe:
//   = group of topics     # topic     ## heading     - bullet     1. step     @term | explanation     **bold**
#include "app.h"
#include "mapview.h"   // load_resource
#include "cat.h"
#include <algorithm>
#include <set>
using namespace ui;

namespace {
struct Topic { Str title; StrVec lines; Str plain; bool group = false; };

void add_topics(std::vector<Topic>& v, const Str& text) {
    for (auto& l : u::split(u::replace_all(text, "\r", ""), '\n')) {
        if (u::starts(l, "= ")) { v.push_back({l.substr(2), {}, "", true}); continue; }
        if (u::starts(l, "# ")) { v.push_back({l.substr(2), {}, l.substr(2) + "\n"}); continue; }
        if (v.empty()) continue;
        v.back().lines.push_back(l);
        v.back().plain += u::replace_all(l, "**", "") + "\n";
    }
}
std::vector<Topic> load_topics() {
    std::vector<Topic> v;
    add_topics(v, load_resource(L"GUIDE"));
    // the contest modules' own topics, after the one about them; those of a submenu (the state QSO parties) as a group of their own
    std::vector<Topic> c;
    std::map<Str, std::vector<Topic>> groups;
    for (auto& [group, t] : contest_guides()) add_topics(group.empty() ? c : groups[group], t);
    auto at = std::find_if(v.begin(), v.end(), [](const Topic& t) { return t.title == "Contest modules"; });
    if (at != v.end()) ++at;
    at = v.insert(at, c.begin(), c.end());
    at = std::find_if(at, v.end(), [](const Topic& t) { return t.group; });
    for (auto& [name, topics] : groups) {
        at = v.insert(at, {name, {}, "", true}) + 1;
        at = v.insert(at, topics.begin(), topics.end()) + (long)topics.size();
    }
    return v;
}

App* g_app = nullptr;
// The Radio setup tab: res\\radiosetup.txt, whose topics name the kinds of radio they are for in [ ]. Shown is what concerns the radio
// in the settings; with none chosen, everything.
std::vector<Topic> radio_topics(const std::vector<Topic>& guide) {
    Str kind, model;
    int power = 0;
    const bool have = g_app && rig_chosen(g_app, kind, model, power);
    const Str real = kind;
    if (u::contains(model, "Elecraft")) kind = "elecraft";
    std::vector<Topic> v, all, other;
    auto set = [](const char* k) { return u::trim(u::get(g_app->settings, k)); };
    v.push_back({have ? "Your radio" : "Radio setup", {}, "", true});
    Str t;
    if (!have) t = "# No radio is chosen yet\nChoose your radio in **Settings > Rig control**. This page then shows only what concerns that radio. Until then it shows all makes.\n";
    else if (real == "flrig" || real == "rigctld") {
        const Str host = set("rig_host"), port = set("rig_port");
        t = "# Your radio: through " + real + "\n## What OpenLogBook is set to\n@Interface | " + real + "\n@Host | " + (host.empty() ? Str("this computer") : host) + "\n@Port | " + (port.empty() ? Str("the usual one") : port) + "\n";
    } else {
        const RadioDef* d = radio_by_name(model);
        const Str port = set("cat_port"), baud = set("cat_baud"), civ = set("cat_civ");
        t = "# " + model + "\n## What OpenLogBook is set to\n@Interface | Direct CAT\n@COM port | " + (port.empty() ? Str("none chosen yet") : port) + "\n@Baud rate | " +
            (baud.empty() ? d ? std::to_string(d->baud) : Str("not set") : baud) + (d && !baud.empty() && baud != std::to_string(d->baud) ? u::fmt(". The usual one for this radio is %d", d->baud) : Str()) + "\n";
        if (real == "icom") t += "@CI-V address | " + (civ.empty() ? Str("not set") : civ + "h") + (d && !d->civ.empty() && !civ.empty() && u::upper(civ) != u::upper(d->civ) ? ". This model leaves the factory with " + d->civ + "h" : Str()) + "\n";
        if (d && !d->note.empty()) t += "## For this radio\n" + d->note + (u::ends(d->note, ".") ? "\n" : ".\n");
        t += "## If you change the radio\nChoose the new one in **Settings > Rig control**, then open this page again.\n";
    }
    add_topics(v, t);
    for (auto& g : guide) if (g.title == "Connecting your radio" && !g.group) v.push_back(g);
    add_topics(all, load_resource(L"RADIOSETUP"));
    for (auto& x : all) {
        const size_t a = x.title.rfind(" [");
        StrVec for_;
        if (a != Str::npos && u::ends(x.title, "]")) { for_ = u::split_ws(x.title.substr(a + 2, x.title.size() - a - 3)); x.title.resize(a); x.plain = x.title + x.plain.substr(x.plain.find('\n')); }
        const bool cat = kind != "flrig" && kind != "rigctld";
        const bool mine = for_.empty() ? !(have && x.title == "No radio connected to OpenLogBook") : std::find(for_.begin(), for_.end(), kind) != for_.end() || (cat && for_[0] == "cat");
        if (!have || mine) v.push_back(x);
    }
    return v;
}

Str rtf_text(const Str& s) {   // escapes, and **bold**
    Str o;
    bool bold = false;
    std::wstring w = u::W(s);
    for (size_t i = 0; i < w.size(); i++) {
        wchar_t c = w[i];
        if (c == L'*' && i + 1 < w.size() && w[i + 1] == L'*') { bold = !bold; o += bold ? "\\b " : "\\b0 "; i++; }
        else if (c == L'\\' || c == L'{' || c == L'}') { o += '\\'; o += (char)c; }
        else if (c < 128) o += (char)c;
        else o += "\\u" + std::to_string((int)(short)c) + "?";
    }
    return o + (bold ? "\\b0 " : "");
}
Str topic_rtf(const Topic& t) {
    auto col = [](COLORREF c) {
        return "\\red" + std::to_string(GetRValue(c)) + "\\green" + std::to_string(GetGValue(c)) + "\\blue" + std::to_string(GetBValue(c)) + ";";
    };
    Str o = "{\\rtf1\\ansi\\deff0{\\fonttbl{\\f0 Segoe UI;}}{\\colortbl;" + col(RGB(0x20, 0x20, 0x20)) + col(mix(theme.acc, RGB(0, 0, 0), 0.25)) +
            "}\\uc1\\f0\\cf1\n";
    o += "\\pard\\sa120\\b\\fs34\\cf2 " + rtf_text(t.title) + "\\b0\\cf1\\par\n";
    for (auto& l : t.lines) {
        if (l.empty()) continue;
        size_t dot = l.find(". "), bar = l.find(" | ");
        if (u::starts(l, "## ")) o += "\\pard\\keepn\\sb200\\sa80\\b\\fs25\\cf2 " + rtf_text(l.substr(3)) + "\\b0\\cf1";
        else if (u::starts(l, "- ")) o += "\\pard\\li360\\fi-220\\tx360\\sa70\\fs21 \\u8226?\\tab " + rtf_text(l.substr(2));
        else if (dot != Str::npos && dot < 3 && u::is_digits(l.substr(0, dot)))
            o += "\\pard\\li400\\fi-320\\tx400\\sa70\\fs21 " + l.substr(0, dot + 1) + "\\tab " + rtf_text(l.substr(dot + 2));
        else if (l[0] == '@' && bar != Str::npos)   // the term on its own line, so any length fits
            o += "\\pard\\li80\\sb70\\fs21\\b " + rtf_text(l.substr(1, bar - 1)) + "\\b0\\par\n\\pard\\li400\\sa70\\fs21 " + rtf_text(l.substr(bar + 3));
        else o += "\\pard\\sa120\\fs21 " + rtf_text(l);
        o += "\\par\n";
    }
    return o + "}";
}

class GuideWindow;
GuideWindow* g_guide = nullptr;

class GuideWindow : public Window {
public:
    GuideWindow() : topics_(load_topics()) {
        create("OpenLogBook - User guide", 980, 720, nullptr, true, false, 640, 400);
        root.margin = S(10);
        root.hgap = S(10);
        root.col_weight(1, 1);
        root.row_weight(1, 1);
        root.vgap = S(6);
        tab_ = tabs({"All topics", "Radio setup"}, [this](int i) { show_tab(i); });
        root.add(tab_, 0, 0, S(400), line_h() + S(9), EW, 2);
        Grid* left = root.add_grid(1, 0, NS);
        left->row_weight(2, 1);
        left->add(label("Find"), 0, 0, S(265), line_h(), EW);
        find_ = edit();
        left->add(find_, 1, 0, S(265), edit_h(), EW, 1, 1, {0, S(2), 0, S(8)});
        list_ = listbox(f_normal);
        SendMessageW(list_, LB_SETITEMHEIGHT, 0, line_h() + S(4));
        left->add(list_, 2, 0, S(265), S(300), NSEW);
        text_ = rich();
        SendMessageW(text_, EM_SETBKGNDCOLOR, 0, RGB(255, 255, 255));
        SendMessageW(text_, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(S(16), S(16)));
        root.add(text_, 1, 1, S(560), S(400), NSEW);
        on_command(find_, [this](int code) { if (code == EN_CHANGE) search(); });
        on_command(list_, [this](int code) { if (code == LBN_SELCHANGE) show_topic(); });
        on_destroy = []() { g_guide = nullptr; };
        fill();
        destroy_later();
        show();
        SendMessageW(list_, LB_SETTOPINDEX, 0, 0);   // start at the top, group heading included
        SetFocus(list_);
    }
    void show_tab(int i) {
        if (i == at_ && !i) return;
        if (i != at_) { std::swap(kept_, cur_); topics_.swap(other_); std::swap(open_, kept_open_); }
        at_ = i;
        if (i) { topics_ = radio_topics(other_); open_ = {0}; cur_ = 1; }   // made again each time: another radio may have been chosen
        shut_.clear();
        set_text(find_, "");
        searched_ = false;
        fill();
        SendMessageW(list_, LB_SETTOPINDEX, 0, 0);
    }
    void refresh() { if (at_) show_tab(1); }
    void search() {
        shut_.clear();
        if (wanted().empty() && searched_ && cur_ >= 0) open_.insert(group_of((size_t)cur_));   // the topic found stays in view
        searched_ = !wanted().empty();
        fill();
    }
    bool pre_translate(MSG& m) override {
        if (m.hwnd == list_ && (m.message == WM_LBUTTONDOWN || m.message == WM_LBUTTONDBLCLK)) {   // a click on a heading opens or closes it
            const LRESULT at = SendMessageW(list_, LB_ITEMFROMPOINT, 0, m.lParam);
            if (HIWORD(at) || !toggle(LOWORD(at))) return false;
            SetFocus(list_);
            return true;
        }
        if (m.message != WM_KEYDOWN) return false;
        if (m.wParam == VK_ESCAPE) { close(); return true; }
        if (m.hwnd == list_) {   // as in the folder list of Explorer
            int row = (int)SendMessageW(list_, LB_GETCURSEL, 0, 0);
            if ((m.wParam == VK_RETURN || m.wParam == VK_SPACE) && toggle(row)) return true;
            if ((m.wParam == VK_LEFT || m.wParam == VK_RIGHT) && row >= 0 && row < (int)shown_.size()) {
                if (topics_[shown_[row]].group) set_open(row, m.wParam == VK_RIGHT);
                else if (m.wParam == VK_LEFT) {
                    while (row > 0 && !topics_[shown_[row]].group) row--;
                    SendMessageW(list_, LB_SETCURSEL, row, 0);
                }
                return true;
            }
        }
        if (m.hwnd == find_ && m.wParam == VK_DOWN) { SetFocus(list_); return true; }
        return false;
    }

private:
    std::vector<Topic> topics_, other_;   // of the tab that is shown, and of the other one
    std::vector<size_t> shown_;
    HWND find_, list_, text_, tab_ = nullptr;
    int at_ = 0, kept_ = 1;
    std::set<size_t> kept_open_;
    int cur_ = -1;                    // the topic shown
    std::set<size_t> open_, shut_;    // groups opened, and those closed while searching
    bool searched_ = false;

    Str wanted() { return u::trim(text(find_)); }
    static bool in_lines(const Str& t, const Str& f) {   // a % does not run on into the next paragraph
        for (auto& l : u::split(t, '\n', true)) if (u::matches(l, f)) return true;
        return false;
    }
    std::vector<CHARRANGE> found(const Str& f) {   // where the text shown matches
        std::vector<CHARRANGE> v;
        if (f.empty()) return v;
        if (!u::has_wildcards(f)) {
            std::wstring w = u::W(f);
            FINDTEXTEXW ft{};
            ft.chrg = {0, -1};
            ft.lpstrText = w.c_str();
            while (SendMessageW(text_, EM_FINDTEXTEXW, FR_DOWN, (LPARAM)&ft) >= 0) {
                v.push_back(ft.chrgText);
                ft.chrg.cpMin = ft.chrgText.cpMax;
            }
            return v;
        }
        if (u::split(f, '%', true).empty()) return v;   // only %: nothing to mark
        GETTEXTLENGTHEX gl{GTL_NUMCHARS, 1200};
        std::wstring all((size_t)SendMessageW(text_, EM_GETTEXTLENGTHEX, (WPARAM)&gl, 0) + 1, 0);
        GETTEXTEX gt{};
        gt.cb = (DWORD)(all.size() * sizeof(wchar_t));
        gt.codepage = 1200;
        all.resize((size_t)SendMessageW(text_, EM_GETTEXTEX, (WPARAM)&gt, (LPARAM)all.data()));
        for (size_t a = 0; a <= all.size();) {   // paragraph by paragraph
            size_t b = std::min(all.find(L'\r', a), all.size());
            Str l = u::N(all.substr(a, b - a));
            size_t at, len;
            for (size_t p = 0; p < l.size() && u::find_wild(l, f, p, false, at, len); p = at + len) {
                long from = (long)(a + u::W(l.substr(0, at)).size());
                v.push_back({from, from + (long)u::W(l.substr(at, len)).size()});
            }
            a = b + 1;
        }
        return v;
    }
    int row_named_ = -1, row_pick_ = -1, row_first_ = -1;
    void fill_rows() {   // the headings, and the topics of the open groups that contain the word
        const Str f = wanted();
        shown_.clear();
        SendMessageW(list_, WM_SETREDRAW, FALSE, 0);
        SendMessageW(list_, LB_RESETCONTENT, 0, 0);
        int pick = -1, named = -1, first = -1;   // a topic called that comes first
        int group = -1;                           // its heading is shown above the first topic found in it
        bool open = true;
        for (size_t i = 0; i < topics_.size(); i++) {
            if (topics_[i].group) { group = (int)i; open = is_open(i); continue; }
            if (!f.empty() && !in_lines(topics_[i].plain, f)) continue;
            if (group >= 0) {
                shown_.push_back(group);
                SendMessageW(list_, LB_ADDSTRING, 0, (LPARAM)u::W((open ? "\xE2\x96\xBC  " : "\xE2\x96\xBA  ") + u::upper(topics_[group].title)).c_str());
                group = -1;
            }
            if (!open) continue;
            if (first < 0) first = (int)shown_.size();
            if (named < 0 && !f.empty() && u::matches(topics_[i].title, f)) named = (int)shown_.size();
            if ((int)i == cur_) pick = (int)shown_.size();
            shown_.push_back(i);
            SendMessageW(list_, LB_ADDSTRING, 0, (LPARAM)u::W("        " + topics_[i].title).c_str());
        }
        SendMessageW(list_, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(list_, nullptr, TRUE);
        row_named_ = named; row_pick_ = pick; row_first_ = first;
    }
    void fill() {   // stay on the topic that is open, if it is among them
        const Str f = wanted();
        fill_rows();
        const int named = row_named_, pick = row_pick_, first = row_first_;
        if (shown_.empty()) {
            set_rtf(topic_rtf({"Nothing found", {"No topic contains \"" + f + "\". Try a shorter word."}, ""}));
            return;
        }
        const int row = f.empty() ? pick : named >= 0 ? named : pick >= 0 ? pick : first;
        SendMessageW(list_, LB_SETCURSEL, std::max(row, 0), 0);
        if (row >= 0) show_topic();
        else show_text((size_t)std::max(cur_, 1));   // its group is closed; the first time: Welcome
    }
    // groups are closed at first. While searching all are open, except those closed by hand
    bool is_open(size_t g) { return wanted().empty() ? open_.count(g) > 0 : !shut_.count(g); }
    size_t group_of(size_t t) { while (t > 0 && !topics_[t].group) t--; return t; }
    void set_open(int row, bool on) {   // row: a heading in the list
        const size_t g = shown_[row];
        if (is_open(g) == on) return;
        std::set<size_t>& v = wanted().empty() ? open_ : shut_;
        if (on == wanted().empty()) v.insert(g); else v.erase(g);
        const int top = (int)SendMessageW(list_, LB_GETTOPINDEX, 0, 0), topic = cur_;
        fill_rows();
        cur_ = topic;
        SendMessageW(list_, LB_SETCURSEL, row, 0);
        RECT r;
        GetClientRect(list_, &r);
        const int fit = std::max(2, (int)(r.bottom / std::max(1, (int)SendMessageW(list_, LB_GETITEMHEIGHT, 0, 0))));
        int last = row;
        while (last + 1 < (int)shown_.size() && !topics_[shown_[last + 1]].group) last++;
        SendMessageW(list_, LB_SETTOPINDEX, std::max(top, std::min(row, last - fit + 1)), 0);   // the topics just opened come into view
    }
    bool toggle(int row) {
        if (row < 0 || row >= (int)shown_.size() || !topics_[shown_[row]].group) return false;
        set_open(row, !is_open(shown_[row]));
        return true;
    }
    void set_rtf(const Str& r) {
        SETTEXTEX st{ST_DEFAULT, CP_ACP};
        SendMessageW(text_, EM_SETTEXTEX, (WPARAM)&st, (LPARAM)r.c_str());
    }
    void show_topic() {
        int i = (int)SendMessageW(list_, LB_GETCURSEL, 0, 0);
        if (i < 0 || i >= (int)shown_.size()) return;
        if (!topics_[shown_[i]].group) show_text(shown_[i]);
    }
    void show_text(size_t topic) {
        if (topic >= topics_.size()) return;
        cur_ = (int)topic;
        SendMessageW(text_, WM_SETREDRAW, FALSE, 0);
        set_rtf(topic_rtf(topics_[cur_]));
        long first = 0;
        auto marks = found(wanted());
        for (auto& m : marks) {
            SendMessageW(text_, EM_EXSETSEL, 0, (LPARAM)&m);
            CHARFORMAT2W cf{};
            cf.cbSize = sizeof cf;
            cf.dwMask = CFM_BACKCOLOR;
            cf.crBackColor = RGB(0xff, 0xe6, 0x80);
            SendMessageW(text_, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
        }
        if (!marks.empty()) first = marks[0].cpMin;
        CHARRANGE at{first, first};
        SendMessageW(text_, EM_EXSETSEL, 0, (LPARAM)&at);
        SendMessageW(text_, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(text_, nullptr, TRUE);
        SendMessageW(text_, WM_VSCROLL, SB_TOP, 0);
        if (first) {   // bring the first match into view, a few lines from the top
            int line = (int)SendMessageW(text_, EM_EXLINEFROMCHAR, 0, first);
            int top = (int)SendMessageW(text_, EM_GETFIRSTVISIBLELINE, 0, 0);
            if (line > 12) SendMessageW(text_, EM_LINESCROLL, 0, line - 4 - top);
        }
    }
};
}  // namespace

void open_guide(App* app) {
    if (app) g_app = app;
    if (!g_guide) { g_guide = new GuideWindow(); return; }
    if (IsIconic(g_guide->hwnd)) ShowWindow(g_guide->hwnd, SW_RESTORE);
    g_guide->refresh();
    SetForegroundWindow(g_guide->hwnd);
}
