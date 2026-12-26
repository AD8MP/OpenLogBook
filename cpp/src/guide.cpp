// Help > User guide. The text is res\guide.txt, built into the exe:
//   = group of topics     # topic     ## heading     - bullet     1. step     @term | explanation     **bold**
// Each folder in help\ beside the program is a tab: its help.txt, written the same way, with !picture.png | caption, and before the first
// topic lines of  version: 1.0  and  link: name | https://...  for the maker's manuals. Its PDF files get a button.
#include "app.h"
#include "mapview.h"   // load_resource
#include "cat.h"
#include <objidl.h>
#include <gdiplus.h>
#include <shlwapi.h>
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

// ---------- the radio help folders ----------
struct Help {
    Str name, dir;
    StrVec pdfs;
    std::vector<std::pair<Str, Str>> links;   // the maker's pages
    Str text;
    bool operator==(const Help& o) const { return name == o.name && dir == o.dir && pdfs == o.pdfs && links == o.links && text == o.text; }
};
const char* HELP_WEB = "https://github.com/AD8MP/OpenLogBook/releases";
Str help_dir() { return u::path_join(u::app_dir(), "help"); }
StrVec sorted(StrVec v) {
    std::sort(v.begin(), v.end(), [](const Str& a, const Str& b) { return u::lower(a) < u::lower(b); });
    return v;
}
StrVec folders_in(const Str& dir) {
    StrVec v;
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileW(u::W(u::path_join(dir, "*")).c_str(), &d);
    if (h == INVALID_HANDLE_VALUE) return v;
    do if ((d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && d.cFileName[0] != L'.') v.push_back(u::N(d.cFileName)); while (FindNextFileW(h, &d));
    FindClose(h);
    return sorted(v);
}
bool read_help(const Str& name, const Str& dir, Help& h) {   // false: nothing for the guide in it
    h = {name, dir, {}, {}, ""};
    for (auto& f : u::list_dir(dir, "*.pdf")) if (u::ends(u::lower(f), ".pdf")) h.pdfs.push_back(f);
    h.pdfs = sorted(h.pdfs);
    const Str file = u::path_join(dir, "help.txt");
    Str t;
    if (u::file_exists(file)) u::read_file(file, t);
    if (u::starts(t, "\xEF\xBB\xBF")) t.erase(0, 3);
    bool head = true;
    for (auto& l : u::split(u::replace_all(t, "\r", ""), '\n')) {
        if (u::starts(l, "= ") || u::starts(l, "# ")) head = false;
        if (!head) { h.text += l + "\n"; continue; }
        const size_t bar = l.find(" | ");
        if (u::starts(l, "link: ") && bar != Str::npos && u::starts(l.substr(bar + 3), "https://")) h.links.push_back({l.substr(6, bar - 6), u::trim(l.substr(bar + 3))});
    }
    return !h.pdfs.empty() || !h.text.empty();
}
std::vector<Help> scan_help() {
    std::vector<Help> v;
    Help h;
    for (auto& f : folders_in(help_dir())) {
        const Str dir = u::path_join(help_dir(), f);
        if (read_help(f, dir, h)) { v.push_back(h); continue; }
        for (auto& g : folders_in(dir)) if (read_help(g, u::path_join(dir, g), h)) v.push_back(h);   // a download unpacked into a folder of its own
    }
    h = {"Other manuals", help_dir(), {}, {}, ""};   // PDF files that are in no radio's folder
    for (auto& f : u::list_dir(help_dir(), "*.pdf")) if (u::ends(u::lower(f), ".pdf")) h.pdfs.push_back(f);
    h.pdfs = sorted(h.pdfs);
    if (!h.pdfs.empty()) v.push_back(h);
    return v;
}
std::vector<Topic> help_topics(const Help& h) {
    std::vector<Topic> v;
    add_topics(v, h.text);
    if (!v.empty()) return v;
    Str t = "= " + h.name + "\n# Manuals\nThis folder has manuals, but no help text for the guide. Use the buttons above to open them:\n";
    for (auto& f : h.pdfs) t += "- " + f + "\n";
    t += "\nHelp written for the guide is on the OpenLogBook download page, one file for each radio. **Get radio help** opens it.\n";
    add_topics(v, t);
    return v;
}
Str picture_rtf(const Str& file, int room, int dpi) {   // scaled here, so it stays sharp. The RichEdit of Windows takes only PNG, the one of Wine only metafiles
    Str bytes;
    if (!u::read_file(file, bytes) || bytes.empty()) return "";
    IStream* st = SHCreateMemStream((const BYTE*)bytes.data(), (UINT)bytes.size());
    if (!st) return "";
    std::unique_ptr<Gdiplus::Bitmap> img(Gdiplus::Bitmap::FromStream(st));
    st->Release();
    if (!img || img->GetLastStatus() != Gdiplus::Ok || !img->GetWidth() || !img->GetHeight()) return "";
    const int w = std::max(1, std::min({room, S(900), (int)img->GetWidth()})), h = std::max(1, (int)((double)w * img->GetHeight() / img->GetWidth() + 0.5));
    if (h > 8000) return "";
    Gdiplus::Bitmap to(w, h, PixelFormat24bppRGB);
    {
        Gdiplus::Graphics g(&to);
        g.Clear(Gdiplus::Color(255, 255, 255));
        g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
        Gdiplus::ImageAttributes edge;
        edge.SetWrapMode(Gdiplus::WrapModeTileFlipXY);
        g.DrawImage(img.get(), Gdiplus::Rect(0, 0, w, h), 0, 0, (int)img->GetWidth(), (int)img->GetHeight(), Gdiplus::UnitPixel, &edge);
    }
    auto pict = [&](const char* kind, long pw, long ph, const BYTE* b, size_t n) {
        Str o = u::fmt("{\\pict\\%s\\picw%ld\\pich%ld\\picwgoal%d\\pichgoal%d ", kind, pw, ph, MulDiv(w, 1440, dpi), MulDiv(h, 1440, dpi));
        o.reserve(o.size() + n * 2 + 2);
        for (size_t i = 0; i < n; i++) { o += "0123456789abcdef"[b[i] >> 4]; o += "0123456789abcdef"[b[i] & 15]; }
        return o + "}";
    };
    static const bool wine = GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version") != nullptr;
    if (!wine) {
        static const CLSID png = {0x557cf406, 0x1a04, 0x11d3, {0x9a, 0x73, 0x00, 0x00, 0xf8, 0x1e, 0xf3, 0x2e}};
        IStream* out = SHCreateMemStream(nullptr, 0);
        if (!out) return "";
        Str o;
        STATSTG s{};
        if (to.Save(out, &png, nullptr) == Gdiplus::Ok && out->Stat(&s, STATFLAG_NONAME) == S_OK) {
            std::vector<BYTE> b((size_t)s.cbSize.QuadPart);
            LARGE_INTEGER zero{};
            ULONG got = 0;
            out->Seek(zero, STREAM_SEEK_SET, nullptr);
            if (out->Read(b.data(), (ULONG)b.size(), &got) == S_OK && got == b.size()) o = pict("pngblip", w, h, b.data(), b.size());
        }
        out->Release();
        return o;
    }
    Gdiplus::BitmapData d;
    Gdiplus::Rect all(0, 0, w, h);
    if (to.LockBits(&all, Gdiplus::ImageLockModeRead, PixelFormat24bppRGB, &d) != Gdiplus::Ok) return "";
    HDC dc = GetDC(nullptr);
    RECT frame{0, 0, MulDiv(w, GetDeviceCaps(dc, HORZSIZE) * 100, GetDeviceCaps(dc, HORZRES)), MulDiv(h, GetDeviceCaps(dc, VERTSIZE) * 100, GetDeviceCaps(dc, VERTRES))};
    HDC m = CreateEnhMetaFileW(dc, nullptr, &frame, nullptr);
    if (m) {
        BITMAPINFO bi{};
        bi.bmiHeader = {sizeof(BITMAPINFOHEADER), w, -h, 1, 24, BI_RGB, 0, 0, 0, 0, 0};
        SetStretchBltMode(m, COLORONCOLOR);
        StretchDIBits(m, 0, 0, w, h, 0, 0, w, h, d.Scan0, &bi, DIB_RGB_COLORS, SRCCOPY);
    }
    HENHMETAFILE mf = m ? CloseEnhMetaFile(m) : nullptr;
    ReleaseDC(nullptr, dc);
    to.UnlockBits(&d);
    if (!mf) return "";
    std::vector<BYTE> b(GetEnhMetaFileBits(mf, 0, nullptr));
    GetEnhMetaFileBits(mf, (UINT)b.size(), b.data());
    DeleteEnhMetaFile(mf);
    return pict("emfblip", frame.right, frame.bottom, b.data(), b.size());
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
Str topic_rtf(const Topic& t, const Str& dir = "", int room = 0, int dpi = 96) {   // dir: where its pictures are
    auto col = [](COLORREF c) {
        return "\\red" + std::to_string(GetRValue(c)) + "\\green" + std::to_string(GetGValue(c)) + "\\blue" + std::to_string(GetBValue(c)) + ";";
    };
    Str o = "{\\rtf1\\ansi\\deff0{\\fonttbl{\\f0 Segoe UI;}}{\\colortbl;" + col(RGB(0x20, 0x20, 0x20)) + col(mix(theme.acc, RGB(0, 0, 0), 0.25)) +
            "}\\uc1\\f0\\cf1\n";
    o += "\\pard\\sa120\\b\\fs34\\cf2 " + rtf_text(t.title) + "\\b0\\cf1\\par\n";
    for (auto& l : t.lines) {
        if (l.empty()) continue;
        size_t dot = l.find(". "), bar = l.find(" | ");
        if (l[0] == '!' && !dir.empty()) {
            const Str file = u::trim(l.substr(1, bar == Str::npos ? Str::npos : bar - 1)), cap = bar == Str::npos ? Str() : l.substr(bar + 3);
            const Str pic = file.find_first_of("\\/:") == Str::npos ? picture_rtf(u::path_join(dir, file), room, dpi) : Str();
            o += "\\pard\\keepn\\sb80\\sa40 " + (pic.empty() ? rtf_text("(The picture " + file + " is missing from the help folder.)") : pic) + "\\par\n";
            if (!cap.empty()) o += "\\pard\\sa140\\i\\fs19 " + rtf_text(cap) + "\\i0\\par\n";
            continue;
        }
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
        root.row_weight(2, 1);
        root.vgap = S(6);
        helps_ = scan_help();
        tab_ = tabs(names(), [this](int i) { show_tab(i); });
        root.add(tab_, 0, 0, S(400), line_h() + S(9), EW, 2);
        bar_ = root.add_grid(1, 0, W_, 2);
        Grid* left = root.add_grid(2, 0, NS);
        left->row_weight(2, 1);
        left->add(label("Find"), 0, 0, S(265), line_h(), EW);
        find_ = edit();
        left->add(find_, 1, 0, S(265), edit_h(), EW, 1, 1, {0, S(2), 0, S(8)});
        list_ = listbox(f_normal);
        SendMessageW(list_, LB_SETITEMHEIGHT, 0, line_h() + S(4));
        left->add(list_, 2, 0, S(265), S(300), NSEW);
        text_ = rich();
        SendMessageW(text_, EM_EXLIMITTEXT, 0, 0x7ffffffe);
        SendMessageW(text_, EM_SETBKGNDCOLOR, 0, RGB(255, 255, 255));
        SendMessageW(text_, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(S(16), S(16)));
        root.add(text_, 2, 1, S(560), S(400), NSEW);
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
        keep();
        load(i);
    }
    void refresh() { if (!rescan() && at_) show_tab(at_); }
    LRESULT handle(UINT msg, WPARAM wp, LPARAM lp) override {
        const LRESULT r = Window::handle(msg, wp, lp);
        if (msg == WM_ACTIVATE && LOWORD(wp) != WA_INACTIVE && text_) after(1, [this]() { rescan(); });   // back from the folder, perhaps with a new file in it
        if (msg == WM_SIZE && text_ && at_ > 1 && wp != SIZE_MINIMIZED) {   // the pictures fit the new width
            if (sizing_) kill_timer(sizing_);
            sizing_ = after(150, [this]() { sizing_ = 0; if (room() != room_) redraw(); });
        }
        return r;
    }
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
    struct Page { std::vector<Topic> topics; std::set<size_t> open; int cur = -1; };
    std::vector<Topic> topics_;           // of the tab that is shown
    std::map<Str, Page> kept_;            // the other tabs, by name, as they were left
    std::vector<Help> helps_;             // the tabs after the first two
    Grid* bar_ = nullptr;                 // the buttons of a radio tab
    std::vector<HWND> buttons_;
    int room_ = 0, sizing_ = 0;           // the width the pictures were made for
    std::vector<size_t> shown_;
    HWND find_ = nullptr, list_ = nullptr, text_ = nullptr, tab_ = nullptr;
    int at_ = 0;
    int cur_ = -1;                    // the topic shown
    std::set<size_t> open_, shut_;    // groups opened, and those closed while searching
    bool searched_ = false;

    StrVec names() const {
        StrVec v = {"All topics", "Radio setup"};
        for (auto& h : helps_) v.push_back(u::replace_all(h.name, "&", "&&"));
        return v;
    }
    Str key(int i) const { return i < 2 ? Str(i ? "1" : "0") : "help:" + helps_[i - 2].dir; }
    void keep() { kept_[key(at_)] = {std::move(topics_), open_, cur_}; topics_.clear(); }
    void load(int i) {
        at_ = i;
        Page& p = kept_[key(i)];
        if (i) {   // made again each time: another radio may have been chosen, or a file changed
            const size_t had = p.topics.size();
            p.topics = i == 1 ? radio_topics(kept_["0"].topics) : help_topics(helps_[i - 2]);
            if (i == 1 || had != p.topics.size()) {
                p.open = {0};
                p.cur = 0;
                while (p.cur + 1 < (int)p.topics.size() && p.topics[p.cur].group) p.cur++;
            }
        }
        topics_ = std::move(p.topics);
        open_ = p.open;
        cur_ = p.cur;
        shut_.clear();
        set_text(find_, "");
        searched_ = false;
        make_buttons();
        fill();
        SendMessageW(list_, LB_SETTOPINDEX, 0, 0);
    }
    bool rescan() {   // true: the help folder has changed, and the tabs with it
        std::vector<Help> now = scan_help();
        if (now == helps_) return false;
        const Str was = key(at_);
        keep();
        helps_ = std::move(now);
        SendMessageW(tab_, WM_SETREDRAW, FALSE, 0);
        TabCtrl_DeleteAllItems(tab_);
        int at = 0, n = 0;
        for (auto& s : names()) {
            std::wstring w = u::W(s);
            TCITEMW ti{};
            ti.mask = TCIF_TEXT;
            ti.pszText = &w[0];
            TabCtrl_InsertItem(tab_, n, &ti);
            if (key(n) == was) at = n;
            n++;
        }
        TabCtrl_SetCurSel(tab_, at);
        SendMessageW(tab_, WM_SETREDRAW, TRUE, 0);
        load(at);
        return true;
    }
    void menu_under(HWND b, const StrVec& items, std::function<void(int)> chosen) {
        HMENU m = CreatePopupMenu();
        for (size_t i = 0; i < items.size(); i++) AppendMenuW(m, MF_STRING, i + 1, u::W(u::replace_all(items[i], "&", "&&")).c_str());
        RECT r;
        GetWindowRect(b, &r);
        const int k = TrackPopupMenu(m, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, r.left, r.bottom, 0, hwnd, nullptr);
        DestroyMenu(m);
        if (k > 0) chosen(k - 1);
    }
    void make_buttons() {   // the manuals of the radio, its folder, and where to get more
        for (HWND b : buttons_) { cmd_.erase(GetDlgCtrlID(b)); DestroyWindow(b); }
        buttons_.clear();
        bar_->clear();
        bar_->hgap = S(6);
        auto add = [this](const Str& name, std::function<void()> fn) {
            HWND b = button(u::replace_all(name, "&", "&&"), fn);
            bar_->add(b, 0, (int)buttons_.size(), button_w(name), button_h());
            buttons_.push_back(b);
            return b;
        };
        if (at_ > 1) {
            const Help h = helps_[at_ - 2];
            auto name = [](const Str& f) {   // the file's name; a long one is cut
                std::wstring w = u::W(u::stem(f));
                if (w.size() > 26) w = w.substr(0, 25) + L"\u2026";
                return u::N(w) + " (PDF)";
            };
            if (h.pdfs.size() < 3) for (auto& f : h.pdfs) add(name(f), [h, f]() { u::open_shell(u::path_join(h.dir, f)); });
            else {
                HWND* b = &more_;
                more_ = add("Manuals (PDF)...", [this, h, b]() { menu_under(*b, h.pdfs, [h](int i) { u::open_shell(u::path_join(h.dir, h.pdfs[i])); }); });
            }
            if (h.pdfs.empty() && h.links.size() == 1) add("Maker's manual (web)", [h]() { u::open_shell(h.links[0].second); });
            else if (h.pdfs.empty() && !h.links.empty()) {
                StrVec v;
                for (auto& l : h.links) v.push_back(l.first);
                HWND* b = &more_;
                more_ = add("Maker's manuals (web)...", [this, h, v, b]() { menu_under(*b, v, [h](int i) { u::open_shell(h.links[i].second); }); });
            }
            add("Open the folder", [h]() { u::open_shell(h.dir); });
        } else if (at_ == 1) add("Open the help folder", [this]() {
            if (!u::make_dirs(help_dir())) { ui::error(this, "The folder cannot be made:\n" + help_dir()); return; }
            u::open_shell(help_dir());
        });
        if (at_) add("Get radio help (web page)", []() { u::open_shell(HELP_WEB); });
        relayout();
    }
    HWND more_ = nullptr;
    int room() {   // the width for a picture
        RECT r;
        GetClientRect(text_, &r);
        return std::max(S(200), (int)r.right - S(32) - S(8) - (GetWindowLongW(text_, GWL_STYLE) & WS_VSCROLL ? 0 : GetSystemMetrics(SM_CXVSCROLL)));
    }
    void redraw() {   // the same topic again, at the same place
        const int line = (int)SendMessageW(text_, EM_GETFIRSTVISIBLELINE, 0, 0), ch = (int)SendMessageW(text_, EM_LINEINDEX, line, 0);
        show_text((size_t)std::max(cur_, 0));
        const int now = (int)SendMessageW(text_, EM_EXLINEFROMCHAR, 0, ch), top = (int)SendMessageW(text_, EM_GETFIRSTVISIBLELINE, 0, 0);
        SendMessageW(text_, EM_LINESCROLL, 0, now - top);
    }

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
        else show_text((size_t)(cur_ >= 0 ? cur_ : 1));   // its group is closed; the first time: Welcome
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
        SendMessageW(text_, EM_SETREADONLY, FALSE, 0);   // while read-only it leaves pictures out
        SendMessageW(text_, EM_SETTEXTEX, (WPARAM)&st, (LPARAM)r.c_str());
        SendMessageW(text_, EM_SETREADONLY, TRUE, 0);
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
        room_ = room();
        HDC dc = GetDC(text_);
        const int dpi = GetDeviceCaps(dc, LOGPIXELSX);
        ReleaseDC(text_, dc);
        set_rtf(topic_rtf(topics_[cur_], at_ > 1 ? helps_[at_ - 2].dir : Str(), room_, dpi));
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
