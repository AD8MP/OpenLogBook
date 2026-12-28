// The dark version of the color schemes. Windows has no dark mode for programs of this kind, so what it always draws
// light is drawn here: the title and menu bars, frames, list headings, tabs, group boxes and ticks. The background and
// text colors of the controls come from Window::handle and from ui::ink and ui::paper.
#include "ui.h"
#include <windowsx.h>
#include <uxtheme.h>
#include <algorithm>
#include <cmath>

namespace ui {
static bool on_wine() {
    static const bool w = GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version") != nullptr;
    return w;
}
static bool g_used = false;   // the dark version was on at some time: the light one must be put back

// ---------- colors ----------
// The same hue with the lightness turned round, kept between low and high.
static COLORREF turned(COLORREF c, double low, double high) {
    double r = GetRValue(c) / 255.0, g = GetGValue(c) / 255.0, b = GetBValue(c) / 255.0;
    const double mx = std::max({r, g, b}), mn = std::min({r, g, b}), l = (mx + mn) / 2, d = mx - mn;
    const double s = d < 1e-6 ? 0 : d / (1 - std::fabs(2 * l - 1)), to = std::clamp(1 - l, low, high);
    const double chroma = (1 - std::fabs(2 * to - 1)) * std::min(s, 0.85);
    double k = d < 1e-6 ? 0 : mx == r ? std::fmod((g - b) / d + 6, 6.0) : mx == g ? (b - r) / d + 2 : (r - g) / d + 4;
    const double x = chroma * (1 - std::fabs(std::fmod(k, 2.0) - 1)), m = to - chroma / 2;
    const double t[6][3] = {{chroma, x, 0}, {x, chroma, 0}, {0, chroma, x}, {0, x, chroma}, {x, 0, chroma}, {chroma, 0, x}};
    const double* p = t[std::min(5, (int)k)];
    auto v = [&](double q) { return (int)std::lround(std::clamp(q + m, 0.0, 1.0) * 255); };
    return RGB(v(p[0]), v(p[1]), v(p[2]));
}
COLORREF ink(COLORREF c) { return theme.night ? turned(c, 0.70, 0.90) : c; }
COLORREF paper(COLORREF c) {
    if (!theme.night) return c;
    const int spread = std::max({GetRValue(c), GetGValue(c), GetBValue(c)}) - std::min({GetRValue(c), GetGValue(c), GetBValue(c)});
    return spread < 12 ? mix(theme.bg, RGB(255, 255, 255), (255 - GetRValue(c)) / 255.0 * 0.6) : turned(c, 0.20, 0.30);
}
static COLORREF frame_color() { return mix(theme.bg, RGB(255, 255, 255), 0.24); }

// ---------- what Windows can do itself ----------
static void allow(HWND h, bool on) {
    if (on_wine()) return;
    using Fn = BOOL(WINAPI*)(HWND, BOOL);
    static const Fn fn = (Fn)(void*)GetProcAddress(GetModuleHandleW(L"uxtheme.dll"), MAKEINTRESOURCEA(133));
    if (fn) fn(h, on);
}
void night_menus(bool on) {   // menus that drop down, and the scroll bars
    if (on) g_used = true;
    if (!g_used) return;
    if (on_wine()) {   // there is one set of colors for the programs of this Wine folder
        static const int what[] = {COLOR_MENU, COLOR_MENUBAR, COLOR_MENUTEXT, COLOR_MENUHILIGHT};
        static COLORREF day[4];
        static bool kept = false;
        if (!kept) { for (int i = 0; i < 4; i++) day[i] = GetSysColor(what[i]); kept = true; }
        const COLORREF dark[] = {theme.bg, theme.bg, theme.text, mix(theme.acc, RGB(255, 255, 255), 0.1)};
        SetSysColors(4, what, on ? dark : day);
        return;
    }
    HMODULE ux = GetModuleHandleW(L"uxtheme.dll");
    using Mode = int(WINAPI*)(int);
    using Flush = void(WINAPI*)();
    static const Mode mode = (Mode)(void*)GetProcAddress(ux, MAKEINTRESOURCEA(135));
    static const Flush flush = (Flush)(void*)GetProcAddress(ux, MAKEINTRESOURCEA(136));
    if (mode) mode(on ? 2 : 0);
    if (flush) flush();
}
void night_title(HWND h) {
    if (!g_used || on_wine()) return;
    using Fn = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
    static const Fn fn = (Fn)(void*)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmSetWindowAttribute");
    BOOL on = theme.night;
    allow(h, on);
    if (fn && FAILED(fn(h, 20, &on, sizeof on))) fn(h, 19, &on, sizeof on);   // 19: Windows 10 before 2004
}

// ---------- painting ----------
static Str kind_of(HWND h) {
    wchar_t c[40];
    GetClassNameW(h, c, 40);
    return u::lower(u::N(c));
}
static HFONT font_of(HWND h) { return (HFONT)SendMessageW(h, WM_GETFONT, 0, 0); }
struct Paint {   // painted aside and copied, so nothing flickers
    HWND h; PAINTSTRUCT ps; RECT r; HDC to, dc; HBITMAP bm; HGDIOBJ was, font;
    Paint(HWND w) : h(w) {
        to = BeginPaint(h, &ps);
        GetClientRect(h, &r);
        dc = CreateCompatibleDC(to);
        bm = CreateCompatibleBitmap(to, std::max<LONG>(1, r.right), std::max<LONG>(1, r.bottom));
        was = SelectObject(dc, bm);
        HFONT f = font_of(h);
        font = SelectObject(dc, f ? f : f_normal);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, theme.text);
    }
    ~Paint() {
        BitBlt(to, 0, 0, r.right, r.bottom, dc, 0, 0, SRCCOPY);
        SelectObject(dc, font); SelectObject(dc, was);
        DeleteObject(bm); DeleteDC(dc);
        EndPaint(h, &ps);
    }
};
static void line(HDC dc, int x0, int y0, int x1, int y1, COLORREF c) {
    RECT r{std::min(x0, x1), std::min(y0, y1), std::max(x0, x1) + 1, std::max(y0, y1) + 1};
    FillRect(dc, &r, brush(c));
}
static void paint_tick(HWND h) {   // a check box or a round button
    Paint p(h);
    const LONG st = GetWindowLongW(h, GWL_STYLE);
    const bool round = (st & BS_TYPEMASK) == BS_AUTORADIOBUTTON || (st & BS_TYPEMASK) == BS_RADIOBUTTON;
    const bool on = SendMessageW(h, BM_GETCHECK, 0, 0) == BST_CHECKED, live = IsWindowEnabled(h);
    HBRUSH back = (HBRUSH)SendMessageW(GetParent(h), WM_CTLCOLORBTN, (WPARAM)p.dc, (LPARAM)h);
    FillRect(p.dc, &p.r, back ? back : brush(theme.bg));
    SetBkMode(p.dc, TRANSPARENT);
    const int n = S(13), y = (p.r.bottom - n) / 2;
    const COLORREF fill = !on ? theme.box : live ? mix(theme.acc, RGB(255, 255, 255), 0.25) : mix(theme.bg, RGB(255, 255, 255), 0.2);
    HPEN pen = CreatePen(PS_SOLID, 1, on ? fill : mix(theme.bg, RGB(255, 255, 255), live ? 0.5 : 0.25));
    HGDIOBJ op = SelectObject(p.dc, pen), ob = SelectObject(p.dc, brush(round ? theme.box : fill));
    if (round) Ellipse(p.dc, 0, y, n, y + n); else RoundRect(p.dc, 0, y, n, y + n, S(4), S(4));
    if (on && round) {
        SelectObject(p.dc, brush(mix(theme.acc, RGB(255, 255, 255), 0.45)));
        Ellipse(p.dc, S(3), y + S(3), n - S(3), y + n - S(3));
    }
    SelectObject(p.dc, op); SelectObject(p.dc, ob); DeleteObject(pen);
    if (on && !round) {
        HPEN w = CreatePen(PS_SOLID, std::max(1, S(2)), live ? RGB(255, 255, 255) : RGB(160, 160, 160));
        op = SelectObject(p.dc, w);
        MoveToEx(p.dc, S(3), y + S(6), nullptr); LineTo(p.dc, S(5), y + S(9)); LineTo(p.dc, S(10), y + S(3));
        SelectObject(p.dc, op); DeleteObject(w);
    }
    if (!live) SetTextColor(p.dc, mix(theme.bg, RGB(255, 255, 255), 0.4));
    std::wstring t = u::W(text(h));
    RECT r = p.r;
    r.left = n + S(4);
    DrawTextW(p.dc, t.c_str(), -1, &r, DT_SINGLELINE | DT_VCENTER);
    if (GetFocus() == h && !(SendMessageW(h, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS)) {
        RECT f = r;
        DrawTextW(p.dc, t.c_str(), -1, &f, DT_SINGLELINE | DT_CALCRECT);
        const int m = (r.bottom - (f.bottom - f.top)) / 2;
        RECT q{r.left - 1, m, std::min<LONG>(f.right + 1, p.r.right), r.bottom - m};
        FrameRect(p.dc, &q, brush(frame_color()));
    }
}
static void paint_head(HWND h) {   // the headings of a list
    Paint p(h);
    FillRect(p.dc, &p.r, brush(theme.head));
    const int n = Header_GetItemCount(h);
    for (int i = 0; i < n; i++) {
        RECT r;
        if (!Header_GetItemRect(h, i, &r)) continue;
        wchar_t b[128] = {0};
        HDITEMW it{};
        it.mask = HDI_TEXT | HDI_FORMAT; it.pszText = b; it.cchTextMax = 127;
        SendMessageW(h, HDM_GETITEMW, i, (LPARAM)&it);
        line(p.dc, r.right - 1, r.top + S(3), r.right - 1, r.bottom - S(4), frame_color());
        RECT t{r.left + S(6), r.top, r.right - S(4), r.bottom};
        DrawTextW(p.dc, b, -1, &t, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS |
                                       ((it.fmt & HDF_JUSTIFYMASK) == HDF_RIGHT ? DT_RIGHT : (it.fmt & HDF_JUSTIFYMASK) == HDF_CENTER ? DT_CENTER : DT_LEFT));
    }
    line(p.dc, 0, p.r.bottom - 1, p.r.right, p.r.bottom - 1, frame_color());
}
static void paint_tabs(HWND h) {
    Paint p(h);
    FillRect(p.dc, &p.r, brush(theme.bg));
    const int n = TabCtrl_GetItemCount(h), cur = TabCtrl_GetCurSel(h);
    int low = 0;
    for (int i = 0; i < n; i++) {
        RECT r;
        TabCtrl_GetItemRect(h, i, &r);
        low = std::max<int>(low, r.bottom);
        wchar_t b[128] = {0};
        TCITEMW it{};
        it.mask = TCIF_TEXT; it.pszText = b; it.cchTextMax = 127;
        TabCtrl_GetItem(h, i, &it);
        FillRect(p.dc, &r, brush(i == cur ? theme.btn : theme.dark));
        if (i == cur) { RECT top{r.left, r.top, r.right, r.top + S(2)}; FillRect(p.dc, &top, brush(mix(theme.acc, RGB(255, 255, 255), 0.3))); }
        line(p.dc, r.right - 1, r.top, r.right - 1, r.bottom, theme.bg);
        SetTextColor(p.dc, i == cur ? theme.text : mix(theme.bg, theme.text, 0.75));
        DrawTextW(p.dc, b, -1, &r, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
        if (i == cur && GetFocus() == h) { RECT f = r; InflateRect(&f, -S(3), -S(3)); FrameRect(p.dc, &f, brush(frame_color())); }
    }
    line(p.dc, 0, low, p.r.right, low, frame_color());
}
void night_group(HWND h, HDC dc) {   // the frame and caption of a group box
    RECT r;
    GetClientRect(h, &r);
    HGDIOBJ of = SelectObject(dc, font_of(h));
    std::wstring t = u::W(text(h));
    SIZE s{};
    GetTextExtentPoint32W(dc, t.c_str(), (int)t.size(), &s);
    RECT f{0, t.empty() ? 0 : s.cy / 2, r.right, r.bottom};
    FrameRect(dc, &f, brush(frame_color()));
    if (!t.empty()) {
        RECT c{S(8), 0, S(12) + s.cx, s.cy};
        FillRect(dc, &c, brush(theme.bg));
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, theme.text);
        TextOutW(dc, S(10), 0, t.c_str(), (int)t.size());
    }
    SelectObject(dc, of);
}
static void paint_label(HWND h) {   // a label that is off: Windows draws it twice, for a light ground
    Paint p(h);
    const LONG st = GetWindowLongW(h, GWL_STYLE), k = st & SS_TYPEMASK;
    HBRUSH back = (HBRUSH)SendMessageW(GetParent(h), WM_CTLCOLORSTATIC, (WPARAM)p.dc, (LPARAM)h);
    FillRect(p.dc, &p.r, back ? back : brush(theme.bg));
    SetBkMode(p.dc, TRANSPARENT);
    SetTextColor(p.dc, mix(theme.bg, RGB(255, 255, 255), 0.45));
    UINT f = k == SS_CENTER ? DT_CENTER : k == SS_RIGHT ? DT_RIGHT : DT_LEFT;
    f |= st & SS_CENTERIMAGE ? DT_SINGLELINE | DT_VCENTER : k == SS_LEFTNOWORDWRAP ? 0 : DT_WORDBREAK;
    if (st & SS_NOPREFIX) f |= DT_NOPREFIX;
    if (st & SS_ENDELLIPSIS) f |= DT_END_ELLIPSIS;
    std::wstring t = u::W(text(h));
    RECT r = p.r;
    DrawTextW(p.dc, t.c_str(), -1, &r, f | DT_EXPANDTABS);
}
static void paint_spin(HWND h) {
    Paint p(h);
    FillRect(p.dc, &p.r, brush(theme.btn));
    const int mid = p.r.bottom / 2, x = p.r.right / 2, n = S(3);
    FrameRect(p.dc, &p.r, brush(frame_color()));
    line(p.dc, 0, mid, p.r.right, mid, frame_color());
    HGDIOBJ ob = SelectObject(p.dc, brush(theme.text)), op = SelectObject(p.dc, GetStockObject(NULL_PEN));
    POINT up[] = {{x - n, mid / 2 + n / 2 + 1}, {x + n + 1, mid / 2 + n / 2 + 1}, {x, mid / 2 - n / 2 - 1}};
    const int low = mid + (p.r.bottom - mid) / 2;
    POINT dn[] = {{x - n, low - n / 2}, {x + n + 1, low - n / 2}, {x, low + n / 2 + 2}};
    Polygon(p.dc, up, 3); Polygon(p.dc, dn, 3);
    SelectObject(p.dc, ob); SelectObject(p.dc, op);
}
static LRESULT CALLBACK night_proc(HWND h, UINT m, WPARAM wp, LPARAM lp, UINT_PTR kind, DWORD_PTR) {
    enum { BOX = 1, TICK, HEAD, TABS, LINE, LABEL, SPIN, DROP };
    if (m == WM_NCDESTROY) { RemoveWindowSubclass(h, night_proc, kind); return DefSubclassProc(h, m, wp, lp); }
    if (!theme.night) return DefSubclassProc(h, m, wp, lp);
    if (kind == BOX) {
        if (m == WM_NCPAINT) {
            LRESULT r = DefSubclassProc(h, m, wp, lp);
            if (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_CLIENTEDGE) {
                HDC dc = GetWindowDC(h);
                RECT a;
                GetWindowRect(h, &a);
                OffsetRect(&a, -a.left, -a.top);
                FrameRect(dc, &a, brush(GetFocus() == h ? mix(theme.acc, RGB(255, 255, 255), 0.4) : frame_color()));
                InflateRect(&a, -1, -1);
                FrameRect(dc, &a, brush(theme.box));
                ReleaseDC(h, dc);
            }
            return r;
        }
        if (m == WM_PAINT && on_wine() && kind_of(h) == "listbox") {   // Wine leaves the room below the last line white
            LRESULT r = DefSubclassProc(h, m, wp, lp);
            RECT a, last;
            GetClientRect(h, &a);
            const int n = (int)SendMessageW(h, LB_GETCOUNT, 0, 0);
            if (n > 0 && SendMessageW(h, LB_GETITEMRECT, n - 1, (LPARAM)&last) != LB_ERR) a.top = std::max(a.top, last.bottom);
            if (a.top < a.bottom) {
                HDC dc = GetDC(h);
                FillRect(dc, &a, brush(theme.box));
                ReleaseDC(h, dc);
            }
            return r;
        }
        if (m == WM_SETFOCUS || m == WM_KILLFOCUS) {
            LRESULT r = DefSubclassProc(h, m, wp, lp);
            RedrawWindow(h, nullptr, nullptr, RDW_FRAME | RDW_INVALIDATE | RDW_NOERASE);
            return r;
        }
        return DefSubclassProc(h, m, wp, lp);
    }
    if (kind == DROP) {   // the frame Wine draws round a drop-down box
        LRESULT r = DefSubclassProc(h, m, wp, lp);
        if (m == WM_PAINT || m == WM_SETFOCUS || m == WM_KILLFOCUS || m == WM_MOUSEMOVE || m == WM_MOUSELEAVE) {
            HDC dc = GetDC(h);
            RECT a;
            GetClientRect(h, &a);
            FrameRect(dc, &a, brush(frame_color()));
            InflateRect(&a, -1, -1);
            FrameRect(dc, &a, brush(theme.box));
            InflateRect(&a, -1, -1);   // the line inside it, as far as the arrow
            const int end = a.right - GetSystemMetrics(SM_CXVSCROLL) - 1;
            line(dc, a.left, a.top, a.left, a.bottom - 1, theme.box);
            line(dc, a.left, a.top, end, a.top, theme.box);
            line(dc, a.left, a.bottom - 1, end, a.bottom - 1, theme.box);
            ReleaseDC(h, dc);
        }
        return r;
    }
    if (kind == LABEL) {
        if (m == WM_ENABLE) {
            LRESULT r = DefSubclassProc(h, m, wp, lp);
            InvalidateRect(h, nullptr, TRUE);
            return r;
        }
        if (IsWindowEnabled(h)) return DefSubclassProc(h, m, wp, lp);
        if (m == WM_SETTEXT) {
            LRESULT r = DefSubclassProc(h, m, wp, lp);
            InvalidateRect(h, nullptr, FALSE);
            return r;
        }
    }
    if (kind == LINE && m == WM_NCPAINT) {
        HDC dc = GetWindowDC(h);
        RECT a;
        GetWindowRect(h, &a);
        OffsetRect(&a, -a.left, -a.top);
        FillRect(dc, &a, brush(theme.bg));
        line(dc, 0, 0, a.right, 0, frame_color());
        ReleaseDC(h, dc);
        return 0;
    }
    if (m == WM_ERASEBKGND) return 1;
    if (m == WM_PAINT) {
        if (kind == LABEL) { paint_label(h); return 0; }
        if (kind == SPIN) { paint_spin(h); return 0; }
        if (kind == TICK) paint_tick(h);
        else if (kind == HEAD) paint_head(h);
        else if (kind == TABS) paint_tabs(h);
        else {
            Paint p(h);
            FillRect(p.dc, &p.r, brush(theme.bg));
            line(p.dc, 0, p.r.bottom / 2, p.r.right, p.r.bottom / 2, frame_color());
        }
        return 0;
    }
    if (kind == TICK) {   // these make it draw itself at once
        switch (m) {
            case BM_SETCHECK: case BM_SETSTATE: case WM_ENABLE: case WM_SETTEXT: case WM_SETFOCUS: case WM_KILLFOCUS:
            case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_MOUSEMOVE: case WM_KEYUP: case WM_UPDATEUISTATE: {
                LRESULT r = DefSubclassProc(h, m, wp, lp);
                if (IsWindow(h) && m != WM_MOUSEMOVE) InvalidateRect(h, nullptr, FALSE);
                return r;
            }
        }
    }
    return DefSubclassProc(h, m, wp, lp);
}
// A control for the present version, dark or light.
void night_control(HWND h) {
    if (theme.night) g_used = true;
    if (!g_used) return;
    const bool on = theme.night;
    const Str k = kind_of(h);
    const LONG st = GetWindowLongW(h, GWL_STYLE);
    auto look = [&](const wchar_t* dark) {
        allow(h, on);
        if (!on_wine()) SetWindowTheme(h, on ? dark : nullptr, nullptr);
    };
    auto mine = [&](UINT_PTR kind) { SetWindowSubclass(h, night_proc, kind, 0); };
    if (k == "edit") { look(st & ES_MULTILINE ? L"DarkMode_Explorer" : L"DarkMode_CFD"); mine(1); }
    else if (k == "listbox" || k == "combolbox") {
        if (k == "listbox" && (st & LBS_OWNERDRAWFIXED)) look(L"DarkMode_Explorer");   // otherwise the chosen line would be white on white
        mine(1);
    }
    else if (k == "syslistview32") {
        look(L"DarkMode_Explorer");
        mine(1);
        const COLORREF b = on ? theme.box : GetSysColor(COLOR_WINDOW);
        ListView_SetBkColor(h, b);
        ListView_SetTextBkColor(h, b);
        ListView_SetTextColor(h, on ? theme.text : GetSysColor(COLOR_WINDOWTEXT));
    } else if (k == "combobox") {
        look(L"DarkMode_CFD");
        if (on_wine()) mine(8);
        COMBOBOXINFO ci{sizeof ci};
        if (GetComboBoxInfo(h, &ci) && ci.hwndList) night_control(ci.hwndList);
    } else if (k == "sysheader32") mine(3);
    else if (k == "systabcontrol32") mine(4);
    else if (k == "button") {
        const int t = st & BS_TYPEMASK;
        if (t == BS_AUTOCHECKBOX || t == BS_CHECKBOX || t == BS_AUTORADIOBUTTON || t == BS_RADIOBUTTON) {
            if (on) SetWindowTheme(h, L" ", L" "); else SetWindowTheme(h, nullptr, nullptr);   // no fading over what is drawn here
            mine(2);
        }
    } else if (k == "static" && (st & SS_TYPEMASK) == SS_ETCHEDHORZ) mine(5);
    else if (k == "static" && (st & SS_TYPEMASK) <= SS_RIGHT) mine(6);
    else if (k == "msctls_updown32") mine(7);
    else if (k == "richedit50w") {
        look(L"DarkMode_Explorer");
        const COLORREF day = (COLORREF)(INT_PTR)GetPropW(h, L"OpenLogBookPaper");
        SendMessageW(h, EM_SETBKGNDCOLOR, 0, on ? theme.box : day);
    } else if (k == "msctls_trackbar32") look(L"DarkMode_Explorer");
}
void rich_paper(HWND h, COLORREF day) {
    SetPropW(h, L"OpenLogBookPaper", (HANDLE)(INT_PTR)day);
    SendMessageW(h, EM_SETBKGNDCOLOR, 0, theme.night ? theme.box : day);
}

// ---------- the menu bar ----------
// Windows sends these messages for the menu bar of every window; they are not in its documentation.
namespace {
const UINT DRAW_BAR = 0x91, DRAW_ITEM = 0x92;
struct BarMenu { HMENU menu; HDC dc; DWORD flags; };
struct BarItem { int at; DWORD sizes[8]; DWORD popup[5]; };
struct BarDraw { DRAWITEMSTRUCT dis; BarMenu um; BarItem item; };
}
bool night_message(HWND h, UINT m, WPARAM wp, LPARAM lp, LRESULT& out) {
    if (!theme.night || on_wine() || !GetMenu(h)) return false;
    if (m == DRAW_BAR && lp) {
        auto* b = (BarMenu*)lp;
        MENUBARINFO mi{sizeof mi};
        if (!GetMenuBarInfo(h, OBJID_MENU, 0, &mi)) return false;
        RECT w;
        GetWindowRect(h, &w);
        RECT r = mi.rcBar;
        OffsetRect(&r, -w.left, -w.top);
        FillRect(b->dc, &r, brush(theme.bg));
        out = 0;
        return true;
    }
    if (m == DRAW_ITEM && lp) {
        auto* d = (BarDraw*)lp;
        wchar_t t[128] = {0};
        MENUITEMINFOW mi{sizeof mi};
        mi.fMask = MIIM_STRING; mi.dwTypeData = t; mi.cch = 127;
        GetMenuItemInfoW(d->um.menu, d->item.at, TRUE, &mi);
        const UINT s = d->dis.itemState;
        FillRect(d->um.dc, &d->dis.rcItem, brush(s & (ODS_SELECTED | ODS_HOTLIGHT) ? mix(theme.bg, RGB(255, 255, 255), 0.16) : theme.bg));
        SetBkMode(d->um.dc, TRANSPARENT);
        SetTextColor(d->um.dc, s & (ODS_GRAYED | ODS_DISABLED | ODS_INACTIVE) ? mix(theme.bg, theme.text, 0.6) : theme.text);
        DrawTextW(d->um.dc, t, -1, &d->dis.rcItem, DT_CENTER | DT_VCENTER | DT_SINGLELINE | (s & ODS_NOACCEL ? DT_HIDEPREFIX : 0));
        out = 0;
        return true;
    }
    if (m == WM_NCPAINT || m == WM_NCACTIVATE) {   // Windows leaves a light line under the bar
        out = DefWindowProcW(h, m, wp, lp);
        RECT c, w;
        GetClientRect(h, &c);
        MapWindowPoints(h, nullptr, (POINT*)&c, 2);
        GetWindowRect(h, &w);
        RECT l{c.left - w.left, c.top - w.top - 1, c.right - w.left, c.top - w.top};
        HDC dc = GetWindowDC(h);
        FillRect(dc, &l, brush(theme.bg));
        ReleaseDC(h, dc);
        return true;
    }
    return false;
}
}  // namespace ui
