// Help > User's Guide and Help > Start Up Guide. The texts are res\guide.txt and res\startup.txt, built into the exe:
//   = group of topics     # topic     ## heading     - bullet     1. step     @term | explanation     **bold**
//   !note | text     !tip | text     !warning | text     ![picture|caption]     (picture: res\startup\picture.png)
#include "app.h"
#include "mapview.h"   // load_resource
#include <algorithm>
#include <set>
#include <shlwapi.h>
#include <gdiplus.h>
#include <richole.h>
using namespace ui;

namespace {
struct Topic { Str title; StrVec lines; Str plain; bool group = false; };

void add_topics(std::vector<Topic>& v, const Str& text) {
    for (auto& l : u::split(u::replace_all(text, "\r", ""), '\n')) {
        if (u::starts(l, "= ")) { v.push_back({l.substr(2), {}, "", true}); continue; }
        if (u::starts(l, "# ")) { v.push_back({l.substr(2), {}, l.substr(2) + "\n"}); continue; }
        if (v.empty()) continue;
        v.back().lines.push_back(l);
        Str p = u::replace_all(l, "**", "");   // what Find looks through: without the marks and the name of a picture
        if (u::starts(p, "![")) { p = p.substr(p.find('|') + 1); p = p.substr(0, p.rfind(']')); }
        else if (p[0] == '!') p = p.substr(1);
        v.back().plain += p + "\n";
    }
}
std::vector<Topic> load_topics(bool startup) {
    std::vector<Topic> v;
    if (startup) {
        add_topics(v, u::replace_all(load_resource(L"STARTUP"), "{VERSION}", APP_VERSION));
        return v;
    }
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
// The text control shows a picture only when it is given somewhere to keep it. Lives as long as the program.
struct PictureStore : IRichEditOleCallback {
    STDMETHODIMP QueryInterface(REFIID id, void** p) override {
        static const GUID callback = {0x00020D03, 0, 0, {0xC0, 0, 0, 0, 0, 0, 0, 0x46}};   // IID_IRichEditOleCallback
        const bool ok = IsEqualGUID(id, IID_IUnknown) || IsEqualGUID(id, callback);
        *p = ok ? this : nullptr;
        return ok ? S_OK : E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP GetNewStorage(LPSTORAGE* s) override {
        ILockBytes* b = nullptr;
        HRESULT r = CreateILockBytesOnHGlobal(nullptr, TRUE, &b);
        if (FAILED(r)) return r;
        r = StgCreateDocfileOnILockBytes(b, STGM_SHARE_EXCLUSIVE | STGM_CREATE | STGM_READWRITE, 0, s);
        b->Release();
        return r;
    }
    STDMETHODIMP GetInPlaceContext(LPOLEINPLACEFRAME*, LPOLEINPLACEUIWINDOW*, LPOLEINPLACEFRAMEINFO) override { return E_NOTIMPL; }
    STDMETHODIMP ShowContainerUI(BOOL) override { return E_NOTIMPL; }
    STDMETHODIMP QueryInsertObject(LPCLSID, LPSTORAGE, LONG) override { return S_OK; }
    STDMETHODIMP DeleteObject(LPOLEOBJECT) override { return S_OK; }
    STDMETHODIMP QueryAcceptData(LPDATAOBJECT, CLIPFORMAT*, DWORD, BOOL, HGLOBAL) override { return S_OK; }
    STDMETHODIMP ContextSensitiveHelp(BOOL) override { return E_NOTIMPL; }
    STDMETHODIMP GetClipboardData(CHARRANGE*, DWORD, LPDATAOBJECT*) override { return E_NOTIMPL; }
    STDMETHODIMP GetDragDropEffect(BOOL, DWORD, LPDWORD) override { return E_NOTIMPL; }
    STDMETHODIMP GetContextMenu(WORD, LPOLEOBJECT, CHARRANGE*, HMENU*) override { return E_NOTIMPL; }
} g_store;
// A picture as RTF, no wider than the text. As a Windows metafile, which every version of the text control and Wine can show.
Str picture_rtf(const Str& name, int room) {
    using namespace Gdiplus;
    const Str bytes = load_resource(u::W("STARTUP_" + u::upper(name)).c_str());
    IStream* st = SHCreateMemStream((const BYTE*)bytes.data(), (UINT)bytes.size());
    if (!st) return "";
    std::unique_ptr<Bitmap> src(Bitmap::FromStream(st));
    st->Release();
    if (!src || src->GetLastStatus() != Ok) return "";
    const int sw = (int)src->GetWidth(), sh = (int)src->GetHeight();
    const int w = std::max(100, std::min(room, S(sw))), h = std::max(1, MulDiv(sh, w, sw));
    Bitmap pic(w, h, PixelFormat24bppRGB);
    {
        Graphics g(&pic);
        g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
        g.SetPixelOffsetMode(PixelOffsetModeHighQuality);
        ImageAttributes edge;
        edge.SetWrapMode(WrapModeTileFlipXY);
        g.DrawImage(src.get(), Rect(0, 0, w, h), 0, 0, sw, sh, UnitPixel, &edge);
        Pen line(Color(0xc5, 0xcc, 0xd2));
        g.DrawRectangle(&line, 0, 0, w - 1, h - 1);
    }
    BitmapData d;
    Rect all(0, 0, w, h);
    if (pic.LockBits(&all, ImageLockModeRead, PixelFormat24bppRGB, &d) != Ok) return "";
    const size_t row = ((size_t)w * 3 + 3) / 4 * 4;
    Str px(row * h, 0);
    for (int y = 0; y < h; y++) memcpy(&px[row * (h - 1 - y)], (const BYTE*)d.Scan0 + (ptrdiff_t)d.Stride * y, (size_t)w * 3);   // bottom row first
    pic.UnlockBits(&d);
    BITMAPINFO bi{};
    bi.bmiHeader = {sizeof(BITMAPINFOHEADER), w, h, 1, 24, BI_RGB, 0, 0, 0, 0, 0};
    HDC dc = CreateMetaFileW(nullptr);
    if (!dc) return "";
    SetMapMode(dc, MM_ANISOTROPIC);
    SetWindowOrgEx(dc, 0, 0, nullptr);
    SetWindowExtEx(dc, w, h, nullptr);
    StretchDIBits(dc, 0, 0, w, h, 0, 0, w, h, px.data(), &bi, DIB_RGB_COLORS, SRCCOPY);
    HMETAFILE mf = CloseMetaFile(dc);
    if (!mf) return "";
    Str bits(GetMetaFileBitsEx(mf, 0, nullptr), 0);
    GetMetaFileBitsEx(mf, (UINT)bits.size(), bits.data());
    DeleteMetaFile(mf);
    const int dpi = S(96);
    Str o = u::fmt("{\\pict\\wmetafile8\\picw%d\\pich%d\\picwgoal%d\\pichgoal%d ", MulDiv(w, 2540, dpi), MulDiv(h, 2540, dpi), MulDiv(w, 1440, dpi), MulDiv(h, 1440, dpi));
    o.reserve(o.size() + bits.size() * 2 + 1);
    for (unsigned char c : bits) { o += "0123456789abcdef"[c >> 4]; o += "0123456789abcdef"[c & 15]; }
    return o + "}";
}
Str topic_rtf(const Topic& t, int room = 600) {
    auto col = [](COLORREF c) {
        return "\\red" + std::to_string(GetRValue(c)) + "\\green" + std::to_string(GetGValue(c)) + "\\blue" + std::to_string(GetBValue(c)) + ";";
    };
    Str o = "{\\rtf1\\ansi\\deff0{\\fonttbl{\\f0 Segoe UI;}}{\\colortbl;" + col(RGB(0x20, 0x20, 0x20)) + col(mix(theme.acc, RGB(0, 0, 0), 0.25)) +
            col(RGB(0xa3, 0x15, 0x15)) + col(RGB(0x1b, 0x6b, 0x2f)) + col(RGB(0x55, 0x60, 0x6a)) + "}\\uc1\\f0\\cf1\n";
    o += "\\pard\\sa120\\b\\fs34\\cf2 " + rtf_text(t.title) + "\\b0\\cf1\\par\n";
    for (auto& l : t.lines) {
        if (l.empty()) continue;
        size_t dot = l.find(". "), bar = l.find(" | ");
        if (u::starts(l, "![") && l.find('|') != Str::npos) {
            const size_t cut = l.find('|');
            o += "\\pard\\keepn\\sb100\\sa40 " + picture_rtf(l.substr(2, cut - 2), room) + "\\par\n\\pard\\sa160\\fs19\\cf5 " +
                 rtf_text(l.substr(cut + 1, l.rfind(']') - cut - 1)) + "\\cf1";
        } else if (l[0] == '!' && bar != Str::npos) {
            const Str kind = l.substr(1, bar - 1);
            o += "\\pard\\li240\\ri240\\sb100\\sa140\\fs21\\b\\cf" + Str(kind == "warning" ? "3 " : kind == "tip" ? "4 " : "2 ") + u::title(kind) +
                 ":\\b0\\cf1  " + rtf_text(l.substr(bar + 3));
        } else if (u::starts(l, "## ")) o += "\\pard\\keepn\\sb200\\sa80\\b\\fs25\\cf2 " + rtf_text(l.substr(3)) + "\\b0\\cf1";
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
GuideWindow* g_guide[2] = {};   // the User's Guide, the Start Up Guide

class GuideWindow : public Window {
public:
    explicit GuideWindow(bool startup) : topics_(load_topics(startup)) {
        create(startup ? "OpenLogBook - Start Up Guide" : "OpenLogBook - User's Guide", startup ? 1220 : 980, startup ? 780 : 720, nullptr, true, false, 640, 400);
        root.margin = S(10);
        root.hgap = S(10);
        root.col_weight(1, 1);
        root.row_weight(0, 1);
        Grid* left = root.add_grid(0, 0, NS);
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
        SendMessageW(text_, EM_SETOLECALLBACK, 0, (LPARAM)&g_store);
        SendMessageW(text_, EM_EXLIMITTEXT, 0, 64 << 20);   // room for the pictures
        root.add(text_, 0, 1, S(560), S(400), NSEW);
        on_command(find_, [this](int code) { if (code == EN_CHANGE) search(); });
        on_command(list_, [this](int code) { if (code == LBN_SELCHANGE) show_topic(); });
        on_destroy = [startup]() { g_guide[startup] = nullptr; };
        if (startup) set_timer(300, [this]() { fit_pictures(); });
        fill();
        destroy_later();
        show();
        SendMessageW(list_, LB_SETTOPINDEX, 0, 0);   // start at the top, group heading included
        SetFocus(list_);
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
    std::vector<Topic> topics_;
    std::vector<size_t> shown_;
    HWND find_, list_, text_;
    int cur_ = -1;                    // the topic shown
    std::set<size_t> open_, shut_;    // groups opened, and those closed while searching
    bool searched_ = false;
    int room_ = 0;                    // the width the pictures were made for

    int room() {   // the width there is for a picture
        RECT r;
        GetClientRect(text_, &r);
        return (int)r.right - S(40);
    }
    void fit_pictures() {   // the window was made wider or narrower: the pictures follow, and the text stays where it was
        if (cur_ < 0 || room() == room_ || IsIconic(hwnd) || GetKeyState(VK_LBUTTON) < 0) return;
        const Topic& t = topics_[cur_];
        if (std::none_of(t.lines.begin(), t.lines.end(), [](const Str& l) { return u::starts(l, "!["); })) return;
        const int line = (int)SendMessageW(text_, EM_GETFIRSTVISIBLELINE, 0, 0);
        show_text((size_t)cur_);
        SendMessageW(text_, EM_LINESCROLL, 0, line - (int)SendMessageW(text_, EM_GETFIRSTVISIBLELINE, 0, 0));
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
        room_ = room();
        set_rtf(topic_rtf(topics_[cur_], room_));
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

static void open_guide_window(bool startup) {
    GuideWindow*& g = g_guide[startup];
    if (!g) { g = new GuideWindow(startup); return; }
    if (IsIconic(g->hwnd)) ShowWindow(g->hwnd, SW_RESTORE);
    SetForegroundWindow(g->hwnd);
}
void open_guide() { open_guide_window(false); }
void open_startup_guide() { open_guide_window(true); }
