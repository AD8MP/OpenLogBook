#include "ui.h"
#include "bands.h"
#include <windowsx.h>
#include <commdlg.h>
#include <shobjidl.h>
#include <algorithm>
#include <cmath>
#include <mutex>
#include <commctrl.h>

namespace ui {
HINSTANCE hinst;
HFONT f_normal, f_bold, f_small, f_small_bold, f_mono, f_mono_bold, f_mono_big, f_call, f_call_low, f_hdr, f_mono_small;
static int g_dpi = 96;
static HWND g_msgwnd = nullptr;
static const UINT WM_APP_RUN = WM_APP + 1;
static std::set<HWND> g_tops;           // top-level OpenLogBook windows (for theme changes)
static std::map<COLORREF, HBRUSH> g_brushes;
static std::mutex g_brush_mx;
Theme theme;

int S(int px) { return MulDiv(px, g_dpi, 96); }
static HFONT mkfont(const wchar_t* face, int pt, bool bold) {
    int px = MulDiv(pt, g_dpi, 72);
    auto make = [&](int h) {
        return CreateFontW(-h, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                           OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, face);
    };
    HFONT f = make(px);
    if (wcscmp(face, L"Consolas")) return f;
    // Under Wine another font stands in for Consolas and may be wider (Liberation Mono, DejaVu Sans Mono):
    // make it smaller until it takes the room the layouts allow. Consolas itself is 0.55 em wide and never changed.
    HDC dc = GetDC(nullptr);
    for (int h = px - 1, low = px * 3 / 4; h >= low; h--) {
        HGDIOBJ old = SelectObject(dc, f);
        SIZE s{};
        GetTextExtentPoint32W(dc, L"0000000000", 10, &s);
        SelectObject(dc, old);
        if (s.cx <= (px * 11 + 1) / 2 + 5) break;   // ten digits, each rounded to a whole pixel
        DeleteObject(f);
        f = make(h);
    }
    ReleaseDC(nullptr, dc);
    return f;
}
static TEXTMETRICW metrics(HFONT f) {
    HDC dc = GetDC(nullptr);
    HGDIOBJ old = SelectObject(dc, f ? f : f_normal);
    TEXTMETRICW tm;
    GetTextMetricsW(dc, &tm);
    SelectObject(dc, old);
    ReleaseDC(nullptr, dc);
    return tm;
}
int char_w(HFONT f) { return metrics(f).tmAveCharWidth; }
int line_h(HFONT f) { return metrics(f).tmHeight; }
int text_w(const Str& s, HFONT f) {
    HDC dc = GetDC(nullptr);
    HGDIOBJ old = SelectObject(dc, f ? f : f_normal);
    std::wstring w = u::W(s);
    SIZE sz{0, 0};
    GetTextExtentPoint32W(dc, w.c_str(), (int)w.size(), &sz);
    SelectObject(dc, old);
    ReleaseDC(nullptr, dc);
    return sz.cx;
}
int edit_w(int chars, HFONT f) { return chars * char_w(f) + S(10); }
int edit_h(HFONT f) { return line_h(f) + S(8); }
int button_w(const Str& s) { return std::max(S(70), text_w(s) + S(24)); }
int button_h() { return line_h(f_normal) + S(12); }

// ---------- colours ----------
COLORREF hex(const Str& s) {
    if (s.size() < 7 || s[0] != '#') return RGB(0, 0, 0);
    unsigned v = (unsigned)strtoul(s.c_str() + 1, nullptr, 16);
    if (s.size() == 4) {  // #rgb
        unsigned r = (v >> 8) & 0xF, g = (v >> 4) & 0xF, b = v & 0xF;
        return RGB(r * 17, g * 17, b * 17);
    }
    return RGB((v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF);
}
COLORREF mix(COLORREF a, COLORREF b, double t) {
    auto m = [t](int x, int y) { return (int)std::lround(x + (y - x) * t); };
    return RGB(m(GetRValue(a), GetRValue(b)), m(GetGValue(a), GetGValue(b)), m(GetBValue(a), GetBValue(b)));
}
HBRUSH brush(COLORREF c) {
    std::lock_guard<std::mutex> g(g_brush_mx);
    auto it = g_brushes.find(c);
    if (it != g_brushes.end()) return it->second;
    HBRUSH b = CreateSolidBrush(c);
    g_brushes[c] = b;
    return b;
}
const std::vector<std::pair<Str, std::pair<Str, Str>>>& color_schemes() {
    static const std::vector<std::pair<Str, std::pair<Str, Str>>> v = {
        {"Standard", {"#dcdad5", "#4a6984"}}, {"Light red", {"#f6dede", "#b23b3b"}}, {"Green", {"#dcefdc", "#2e7d32"}},
        {"Violet", {"#ebe3f6", "#7b52c4"}}, {"Purple", {"#e6d5ec", "#6a1b9a"}}, {"Blue", {"#dde8f6", "#1f5fae"}},
        {"Grey", {"#e2e2e2", "#55636b"}}};
    return v;
}
static void compute_theme(const Str& name, bool night = false) {
    auto& cs = color_schemes();
    auto it = std::find_if(cs.begin(), cs.end(), [&](auto& p) { return p.first == name; });
    if (it == cs.end()) it = cs.begin();
    theme.name = it->first;
    theme.bg = hex(it->second.first);
    theme.acc = hex(it->second.second);
    theme.dark = mix(theme.bg, RGB(0, 0, 0), 0.14);
    theme.light = mix(theme.bg, RGB(255, 255, 255), 0.45);
    theme.btn = mix(theme.bg, RGB(255, 255, 255), 0.25);
    theme.odd = mix(theme.bg, RGB(255, 255, 255), 0.6);
    theme.head = mix(theme.bg, RGB(0, 0, 0), 0.08);
    theme.text = RGB(0, 0, 0);
    theme.box = RGB(255, 255, 255);
    theme.night = night;
    if (!night) return;
    const COLORREF white = RGB(255, 255, 255), black = RGB(0, 0, 0);
    theme.bg = mix(RGB(0x22, 0x24, 0x26), theme.acc, 0.16);
    theme.box = mix(theme.bg, black, 0.38);
    theme.text = RGB(0xe4, 0xe6, 0xe8);
    theme.dark = mix(theme.bg, black, 0.22);
    theme.light = mix(theme.bg, white, 0.08);
    theme.btn = mix(theme.bg, white, 0.12);
    theme.odd = mix(theme.box, white, 0.055);
    theme.head = mix(theme.bg, white, 0.07);
}
static BOOL CALLBACK redraw_child(HWND h, LPARAM) { InvalidateRect(h, nullptr, TRUE); return TRUE; }
static bool is_edit_combo(HWND h);
static void unhighlight_combo(HWND h);
static BOOL CALLBACK night_child(HWND h, LPARAM) {
    night_control(h);
    if (is_edit_combo(h)) unhighlight_combo(h);
    return TRUE;
}
void set_theme(const Str& name, bool night) {
    const bool turn = night != theme.night;
    compute_theme(name, night);
    if (night || turn) night_menus(night);
    const std::set<HWND> tops = g_tops;
    for (HWND h : tops) {
        if (night || turn) { night_title(h); EnumChildWindows(h, night_child, 0); }
        if (auto* w = Window::from(h)) if (w->on_theme) w->on_theme();
        RedrawWindow(h, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_FRAME);
        EnumChildWindows(h, redraw_child, 0);
        if (night || turn) RedrawWindow(h, nullptr, nullptr, RDW_UPDATENOW | RDW_ALLCHILDREN);
    }
}

// ---------- threads ----------
static LRESULT CALLBACK msg_proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    if (m == WM_APP_RUN) {
        auto* fn = reinterpret_cast<std::function<void()>*>(lp);
        try { (*fn)(); } catch (std::exception& e) { error(nullptr, e.what()); }
        delete fn;
        return 0;
    }
    return DefWindowProcW(h, m, wp, lp);
}
void post(std::function<void()> fn) {
    auto* p = new std::function<void()>(std::move(fn));
    if (!PostMessageW(g_msgwnd, WM_APP_RUN, 0, (LPARAM)p)) delete p;
}

void init(HINSTANCE h) {
    hinst = h;
    INITCOMMONCONTROLSEX ic{sizeof ic, ICC_WIN95_CLASSES | ICC_STANDARD_CLASSES | ICC_TAB_CLASSES | ICC_PROGRESS_CLASS |
                                           ICC_LISTVIEW_CLASSES | ICC_BAR_CLASSES};
    InitCommonControlsEx(&ic);
    LoadLibraryW(L"Msftedit.dll");
    HDC dc = GetDC(nullptr);
    g_dpi = GetDeviceCaps(dc, LOGPIXELSY);
    ReleaseDC(nullptr, dc);
    f_normal = mkfont(L"Segoe UI", 10, false);
    f_bold = mkfont(L"Segoe UI", 10, true);
    f_small = mkfont(L"Segoe UI", 9, false);
    f_small_bold = mkfont(L"Segoe UI", 9, true);
    f_hdr = f_small;
    f_mono = mkfont(L"Consolas", 10, false);
    f_mono_small = mkfont(L"Consolas", 9, false);
    f_mono_bold = mkfont(L"Consolas", 10, true);
    f_mono_big = mkfont(L"Consolas", 12, true);
    f_call = mkfont(L"Consolas", 18, true);
    for (int pt = 18; pt >= 9; pt--) {   // the largest one that fits a box of the usual height, frame included
        f_call_low = mkfont(L"Consolas", pt, true);
        if (line_h(f_call_low) <= edit_h() - S(6)) break;
        if (pt > 9) DeleteObject(f_call_low);
    }
    compute_theme("Standard");
    WNDCLASSEXW wc{sizeof wc};
    wc.lpfnWndProc = msg_proc;
    wc.hInstance = h;
    wc.lpszClassName = L"OpenLogBookMsg";
    RegisterClassExW(&wc);
    g_msgwnd = CreateWindowExW(0, L"OpenLogBookMsg", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, h, nullptr);
    WNDCLASSEXW w2{sizeof w2};
    w2.style = CS_DBLCLKS;
    w2.lpfnWndProc = Window::proc;
    w2.hInstance = h;
    w2.hCursor = LoadCursor(nullptr, IDC_ARROW);
    HINSTANCE exe = GetModuleHandleW(nullptr);   // also for a contest module: the program's icon
    w2.hIcon = LoadIconW(exe, MAKEINTRESOURCEW(1));
    w2.hIconSm = (HICON)LoadImageW(exe, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                   GetSystemMetrics(SM_CYSMICON), 0);
    w2.lpszClassName = L"OpenLogBookWnd";
    RegisterClassExW(&w2);
}

std::function<bool(MSG&)> first_look, other_windows;
bool translate(MSG& m) {
    HWND root = m.hwnd ? GetAncestor(m.hwnd, GA_ROOT) : nullptr;
    if (!root) return false;
    if (first_look && first_look(m)) return true;
    Window* w = Window::from(root);
    if (!w) return other_windows && other_windows(m);
    return w->pre_translate(m) || IsDialogMessageW(root, &m);
}
int message_loop() {
    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        if (translate(m)) continue;
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    return (int)m.wParam;
}

// ---------- grid ----------
Grid::~Grid() { clear(); }
void Grid::clear() {
    for (auto& it : items) delete it.sub;
    items.clear();
    cw_.clear(); rw_.clear();
    equal = equal_w = 0;
}
static bool is_combo(HWND h) {
    wchar_t cls[32];
    GetClassNameW(h, cls, 32);
    return _wcsicmp(cls, L"ComboBox") == 0;
}
Item& Grid::add(HWND h, int r, int c, int pw, int ph, int sticky, int cs, int rs, Pad pad) {
    Item it;
    it.hwnd = h; it.r = r; it.c = c; it.pw = pw; it.ph = ph; it.sticky = sticky; it.cs = cs; it.rs = rs; it.pad = pad;
    items.push_back(it);
    return items.back();
}
Grid* Grid::add_grid(int r, int c, int sticky, int cs, int rs, Pad pad) {
    Item it;
    it.sub = new Grid(); it.r = r; it.c = c; it.sticky = sticky; it.cs = cs; it.rs = rs; it.pad = pad;
    items.push_back(it);
    return items.back().sub;
}
Grid* Grid::add_group(HWND frame, int r, int c, int sticky, int cs, int rs, Pad pad) {
    Grid* g = add_grid(r, c, sticky, cs, rs, pad);
    items.back().hwnd = frame;
    items.back().group = true;
    g->margin = S(8);
    return g;
}
static SIZE item_size(Item& it) {
    if (it.sub) {
        SIZE s = it.sub->measure();
        if (it.group) s.cy += line_h(f_small_bold) / 2 + S(4);
        return {std::max<LONG>(s.cx, it.pw), std::max<LONG>(s.cy, it.ph)};
    }
    return {it.pw, it.ph};
}
void Grid::sizes(std::vector<int>& cols, std::vector<int>& rows) {
    int nc = 0, nr = 0;
    for (auto& it : items) { nc = std::max(nc, it.c + it.cs); nr = std::max(nr, it.r + it.rs); }
    if (equal) nc = std::max(nc, equal);
    cols.assign(nc, 0); rows.assign(nr, 0);
    // single-span items first, then spread spanning items over their columns
    for (int pass = 0; pass < 2; pass++) {
        for (auto& it : items) {
            if (!it.hwnd && !it.sub) continue;
            if (it.hwnd && !it.group && !IsWindowVisible(it.hwnd) && GetParent(it.hwnd) && IsWindowVisible(GetParent(it.hwnd))) {
                // hidden controls still reserve no space only if explicitly hidden
            }
            SIZE s = item_size(it);
            int w = s.cx + it.pad.l + it.pad.r, h = s.cy + it.pad.t + it.pad.b;
            if ((it.cs == 1) == (pass == 0) && !(halves && it.cs == 1) && !equal) {
                int have = 0; for (int c = it.c; c < it.c + it.cs; c++) have += cols[c];
                have += hgap * (it.cs - 1);
                if (w > have) {
                    int wsum = 0; for (int c = it.c; c < it.c + it.cs; c++) wsum += cw_.count(c) ? cw_[c] : 0;
                    int extra = w - have;
                    for (int c = it.c; c < it.c + it.cs; c++) {
                        int share = wsum ? extra * (cw_.count(c) ? cw_[c] : 0) / wsum : extra / it.cs;
                        cols[c] += share;
                    }
                    int now = 0; for (int c = it.c; c < it.c + it.cs; c++) now += cols[c];
                    cols[it.c + it.cs - 1] += w - (now + hgap * (it.cs - 1));
                }
            }
            if ((it.rs == 1) == (pass == 0)) {
                int have = 0; for (int r = it.r; r < it.r + it.rs; r++) have += rows[r];
                have += vgap * (it.rs - 1);
                if (h > have) rows[it.r + it.rs - 1] += h - have;
            }
        }
    }
    if (equal) cols[0] = equal_w;
}
SIZE Grid::measure() {
    std::vector<int> cols, rows;
    sizes(cols, rows);
    int w = 2 * margin, h = 2 * margin;
    for (int c : cols) w += c;
    for (int r : rows) h += r;
    if (!cols.empty()) w += hgap * ((int)cols.size() - 1);
    if (!rows.empty()) h += vgap * ((int)rows.size() - 1);
    return {w, h};
}
// A control that moves or changes size is drawn anew: its old pixels, copied along, could hold pieces of its neighbours.
static UINT place_flags(HWND h, int x, int y, int w, int hh) {
    RECT r;
    GetWindowRect(h, &r);
    MapWindowPoints(nullptr, GetParent(h), (POINT*)&r, 2);
    bool same = r.left == x && r.top == y && r.right - r.left == w && (r.bottom - r.top == hh || is_combo(h));
    return SWP_NOZORDER | SWP_NOACTIVATE | (same ? 0 : SWP_NOCOPYBITS);
}
void Grid::place(RECT rc, HDWP& dwp) {
    if (before_place) before_place(rc.bottom - rc.top);
    std::vector<int> cols, rows;
    sizes(cols, rows);
    int W = rc.right - rc.left - 2 * margin, H = rc.bottom - rc.top - 2 * margin;
    int nw = 0, nh = 0;
    for (int c : cols) nw += c;
    for (int r : rows) nh += r;
    nw += hgap * std::max(0, (int)cols.size() - 1);
    nh += vgap * std::max(0, (int)rows.size() - 1);
    auto spread = [](std::vector<int>& v, std::map<int, int>& wt, int extra) {
        int sum = 0; for (auto& kv : wt) if (kv.first < (int)v.size()) sum += kv.second;
        if (!sum || extra == 0) return;
        int given = 0, last = -1;
        for (auto& kv : wt) {
            if (kv.first >= (int)v.size() || !kv.second) continue;
            int s = extra * kv.second / sum;
            v[kv.first] += s; given += s; last = kv.first;
        }
        if (last >= 0) v[last] += extra - given;
        for (auto& x : v) x = std::max(0, x);
    };
    if (give && W < nw) {
        std::vector<int> can;
        for (int i = 0; i < (int)cols.size(); i++) if (cols[i] > give && !(cw_.count(i) && cw_[i])) can.push_back(i);
        for (size_t k = 0; k < can.size() && W < nw; k++) {
            const int off = std::min<int>(give, (nw - W + (int)(can.size() - k) - 1) / (int)(can.size() - k));
            cols[can[k]] -= off;
            nw -= off;
        }
    }
    if (W > nw) spread(cols, cw_, W - nw);
    else if (W < nw) spread(cols, cw_, W - nw);
    if (halves && cols.size() >= 2) {
        int usable = W - hgap * ((int)cols.size() - 1);
        std::fill(cols.begin(), cols.end(), 0);
        cols[0] = usable / 2;
        cols[1] = usable - cols[0];
    }
    if (equal) {
        const int n = (int)cols.size();
        for (int i = 0; i < n; i++) cols[i] = W * (i + 1) / n - W * i / n;
    }
    if (H > nh) spread(rows, rw_, H - nh);
    std::vector<int> cx(cols.size() + 1), ry(rows.size() + 1);
    cx[0] = rc.left + margin;
    for (size_t i = 0; i < cols.size(); i++) cx[i + 1] = cx[i] + cols[i] + hgap;
    ry[0] = rc.top + margin;
    for (size_t i = 0; i < rows.size(); i++) ry[i + 1] = ry[i] + rows[i] + vgap;
    for (auto& it : items) {
        int x0 = cx[it.c] + it.pad.l, x1 = cx[it.c + it.cs] - hgap - it.pad.r;
        int y0 = ry[it.r] + it.pad.t, y1 = ry[it.r + it.rs] - vgap - it.pad.b;
        SIZE s = item_size(it);
        int w = (it.sticky & EW) == EW ? x1 - x0 : std::min<int>(s.cx, x1 - x0);
        int h = (it.sticky & NS) == NS ? y1 - y0 : std::min<int>(s.cy, y1 - y0);
        int x = (it.sticky & EW) == E_ ? x1 - w : x0;
        int y = (it.sticky & NS) == NS ? y0 : (it.sticky & N_) ? y0 : (it.sticky & S_) ? y1 - h : y0 + (y1 - y0 - h) / 2;
        if (it.sub) {
            RECT r{x, y, x + w, y + h};
            if (it.group && it.hwnd) {
                dwp = DeferWindowPos(dwp, it.hwnd, nullptr, x, y, w, h, place_flags(it.hwnd, x, y, w, h));
                r.top += line_h(f_small_bold) / 2 + S(4);
            }
            it.sub->place(r, dwp);
        } else if (it.hwnd) {
            int hh = is_combo(it.hwnd) ? std::max(h, S(320)) : h;
            dwp = DeferWindowPos(dwp, it.hwnd, nullptr, x, y, std::max(0, w), std::max(0, hh), place_flags(it.hwnd, x, y, std::max(0, w), std::max(0, hh)));
        }
    }
}
void Grid::show(bool on) {
    for (auto& it : items) {
        if (it.hwnd) ShowWindow(it.hwnd, on ? SW_SHOW : SW_HIDE);
        if (it.sub) it.sub->show(on);
    }
}
void Grid::enable(bool on) {
    for (auto& it : items) {
        if (it.hwnd && !it.group) EnableWindow(it.hwnd, on);
        if (it.sub) it.sub->enable(on);
    }
}
void Grid::controls(std::vector<HWND>& out) const {
    for (auto& it : items) {
        if (it.hwnd) out.push_back(it.hwnd);
        if (it.sub) it.sub->controls(out);
    }
}

// ---------- Window ----------
Window::~Window() {
    for (auto& kv : timers_) if (hwnd) KillTimer(hwnd, kv.first);
    if (hwnd) {
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        g_tops.erase(hwnd);
        DestroyWindow(hwnd);
    }
}
Window* Window::from(HWND h) {   // null for a window that is not ours (a message box, a contest module's window)
    if ((HINSTANCE)GetWindowLongPtrW(h, GWLP_HINSTANCE) != hinst) return nullptr;
    return reinterpret_cast<Window*>(GetWindowLongPtrW(h, GWLP_USERDATA));
}
void Window::create(const Str& title, int w, int h, Window* owner, bool resizable, bool dialog, int minw, int minh) {
    owner_ = owner;
    minw_ = minw; minh_ = minh;
    DWORD style = dialog ? (WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN | (resizable ? WS_THICKFRAME | WS_MAXIMIZEBOX : 0))
                         : (WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN);
    DWORD ex = WS_EX_CONTROLPARENT | (dialog ? WS_EX_DLGMODALFRAME : 0);
    RECT r{0, 0, S(w), S(h)};
    AdjustWindowRectEx(&r, style, FALSE, ex);
    int x = CW_USEDEFAULT, y = CW_USEDEFAULT;
    if (owner && owner->hwnd) {
        RECT o; GetWindowRect(owner->hwnd, &o);
        x = o.left + std::max<LONG>(20, ((o.right - o.left) - (r.right - r.left)) / 2);
        y = o.top + std::max<LONG>(20, ((o.bottom - o.top) - (r.bottom - r.top)) / 3);
    }
    hwnd = CreateWindowExW(ex, L"OpenLogBookWnd", u::W(title).c_str(), style, x, y, r.right - r.left, r.bottom - r.top,
                           owner ? owner->hwnd : nullptr, nullptr, hinst, this);
    g_tops.insert(hwnd);
    night_title(hwnd);
}
// Every window opens wholly on its screen, with the taskbar's room left free at the bottom even when the taskbar hides
// itself, so the status line and the buttons at the bottom of a window are never off the screen.
RECT usable_area(HWND h) {
    MONITORINFO mi{sizeof mi};
    GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi);
    RECT wa = mi.rcWork;
    if (EqualRect(&mi.rcWork, &mi.rcMonitor)) wa.bottom -= S(48);
    return wa;
}
void Window::fit_on_screen() {
    if (!hwnd || IsZoomed(hwnd) || IsIconic(hwnd)) return;
    RECT wa = usable_area(hwnd), r;
    GetWindowRect(hwnd, &r);
    int w = std::min<int>(r.right - r.left, wa.right - wa.left), h = std::min<int>(r.bottom - r.top, wa.bottom - wa.top);
    int x = r.left, y = r.top;
    if (x + w > wa.right) x = wa.right - w;
    if (x < wa.left) x = wa.left;
    if (y + h > wa.bottom) y = wa.bottom - h;
    if (y < wa.top) y = wa.top;
    if (x != r.left || y != r.top || w != r.right - r.left || h != r.bottom - r.top)
        SetWindowPos(hwnd, nullptr, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
}
void Window::show(int cmd) {
    if (!fitted_ && cmd != SW_HIDE && cmd != SW_SHOWMAXIMIZED && cmd != SW_MAXIMIZE && cmd != SW_SHOWMINIMIZED) {
        fitted_ = true;
        fit_on_screen();
    }
    ShowWindow(hwnd, cmd);
    relayout();
    UpdateWindow(hwnd);
}
void Window::center_on(Window* other) {
    if (!other || !other->hwnd) return;
    RECT o, me; GetWindowRect(other->hwnd, &o); GetWindowRect(hwnd, &me);
    SetWindowPos(hwnd, nullptr, o.left + ((o.right - o.left) - (me.right - me.left)) / 2,
                 o.top + ((o.bottom - o.top) - (me.bottom - me.top)) / 2, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
}
void Window::set_title(const Str& t) { SetWindowTextW(hwnd, u::W(t).c_str()); }
int Window::run_modal() {
    HWND own = owner_ ? owner_->hwnd : nullptr;
    if (own) EnableWindow(own, FALSE);
    show();
    MSG m;
    modal_done = false;
    while (!modal_done && GetMessageW(&m, nullptr, 0, 0) > 0) {
        if (translate(m)) continue;
        TranslateMessage(&m);
        DispatchMessageW(&m);
        if (m.message == WM_QUIT) { PostQuitMessage((int)m.wParam); break; }
    }
    if (own) { EnableWindow(own, TRUE); SetActiveWindow(own); }
    return result;
}
void Window::close(int r) {
    result = r;
    modal_done = true;
    if (owner_ && owner_->hwnd) EnableWindow(owner_->hwnd, TRUE);
    if (hwnd) DestroyWindow(hwnd);
}
void Window::destroy_later() { delete_on_destroy_ = true; }
static bool is_edit_combo(HWND h);
static void unhighlight_combo(HWND h);
void Window::relayout() {
    if (!hwnd) return;
    RECT rc; GetClientRect(hwnd, &rc);
    int n = 0;
    std::vector<HWND> all; root.controls(all); n = (int)all.size() + 4;
    // Group boxes must sit below every other control (new controls are created at the bottom of the z-order,
    // so do this at layout time); a nested (later) group stays above the one that contains it.
    for (auto it = groups_.rbegin(); it != groups_.rend(); ++it)
        if (IsWindow(*it)) SetWindowPos(*it, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    HDWP dwp = BeginDeferWindowPos(n);
    root.place(rc, dwp);
    if (dwp) EndDeferWindowPos(dwp);
    for (HWND h : all) if (is_edit_combo(h)) unhighlight_combo(h);
    InvalidateRect(hwnd, nullptr, TRUE);
}
HWND Window::make(const wchar_t* cls, const Str& t, DWORD style, DWORD ex, HFONT f) {
    HWND h = CreateWindowExW(ex, cls, u::W(t).c_str(), style | WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, hwnd,
                             (HMENU)(INT_PTR)next_id_++, hinst, nullptr);
    SendMessageW(h, WM_SETFONT, (WPARAM)(f ? f : f_normal), TRUE);
    if (theme.night) { night_control(h); EnumChildWindows(h, night_child, 0); }
    return h;
}
HWND Window::label(const Str& t, HFONT f, DWORD extra) { return make(L"STATIC", t, SS_LEFT | SS_NOPREFIX | extra, 0, f); }
HWND Window::edit(const Str& t, DWORD extra, HFONT f) {
    return make(L"EDIT", t, WS_TABSTOP | ES_AUTOHSCROLL | extra, WS_EX_CLIENTEDGE, f);
}
HWND Window::memo(const Str& t, bool ro, HFONT f) {
    HWND h = make(L"EDIT", "", WS_TABSTOP | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN | WS_VSCROLL | (ro ? ES_READONLY : 0),
                  WS_EX_CLIENTEDGE, f);
    set_text(h, u::replace_all(u::replace_all(t, "\r\n", "\n"), "\n", "\r\n"));
    return h;
}
HWND Window::rich() {
    HWND h = make(MSFTEDIT_CLASS, "", ES_MULTILINE | ES_READONLY | WS_VSCROLL | ES_AUTOVSCROLL, 0, f_mono);
    rich_paper(h, RGB(0xf7, 0xf7, 0xf2));
    SendMessageW(h, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(S(4), S(4)));
    return h;
}
HWND Window::button(const Str& t, std::function<void()> fn, bool big) {
    HWND h = make(L"BUTTON", t, WS_TABSTOP | BS_OWNERDRAW, 0, big ? f_bold : f_normal);
    if (big) big_buttons.insert(h);
    if (fn) cmd_[GetDlgCtrlID(h)] = [fn](int code) { if (code == BN_CLICKED || code == BN_DOUBLECLICKED) fn(); };
    return h;
}
HWND Window::check(const Str& t, bool on, std::function<void()> fn) {
    HWND h = make(L"BUTTON", t, WS_TABSTOP | BS_AUTOCHECKBOX);
    set_check(h, on);
    if (fn) cmd_[GetDlgCtrlID(h)] = [fn](int code) { if (code == BN_CLICKED) fn(); };
    return h;
}
HWND Window::combo(const StrVec& values, bool editable, const Str& value, std::function<void()> on_change) {
    HWND h = make(L"COMBOBOX", "", WS_TABSTOP | WS_VSCROLL | (editable ? CBS_DROPDOWN | CBS_AUTOHSCROLL : CBS_DROPDOWNLIST));
    set_combo_values(h, values);
    set_combo(h, value);
    if (on_change) cmd_[GetDlgCtrlID(h)] = [on_change, editable](int code) {
        if (code == CBN_SELCHANGE || (editable && code == CBN_EDITCHANGE)) on_change();
    };
    return h;
}
// A group box paints only its frame and caption, and the parent (WS_CLIPCHILDREN) skips the area under it,
// so nobody would repaint its interior (e.g. after a colour-scheme change). Let it fill its own interior,
// clipped to the controls stacked above it.
static LRESULT CALLBACK group_proc(HWND h, UINT m, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR) {
    if (m == WM_ERASEBKGND) {
        RECT r; GetClientRect(h, &r);
        if (!theme.night) FillRect((HDC)wp, &r, brush(theme.bg));   // the dark one is filled together with its frame
        return 1;
    }
    if (m == WM_PAINT) {
        // make sure the interior is filled even when the paint didn't erase
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT r; GetClientRect(h, &r);
        FillRect(dc, &r, brush(theme.bg));
        if (theme.night) night_group(h, dc);
        else DefSubclassProc(h, WM_PRINTCLIENT, (WPARAM)dc, PRF_CLIENT);
        EndPaint(h, &ps);
        return 0;
    }
    if (m == WM_NCDESTROY) RemoveWindowSubclass(h, group_proc, 1);
    return DefSubclassProc(h, m, wp, lp);
}
HWND Window::group(const Str& t) {
    HWND h = make(L"BUTTON", t, BS_GROUPBOX | WS_CLIPSIBLINGS, 0, f_small_bold);
    SetWindowSubclass(h, group_proc, 1, 0);
    groups_.push_back(h);   // moved below the other controls in relayout()
    return h;
}
HWND Window::progress() { return make(PROGRESS_CLASSW, "", 0); }
HWND Window::listview(DWORD extra) {
    HWND h = make(WC_LISTVIEWW, "", WS_TABSTOP | LVS_REPORT | LVS_SHOWSELALWAYS | LVS_OWNERDATA | extra, WS_EX_CLIENTEDGE);
    ListView_SetExtendedListViewStyle(h, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_HEADERDRAGDROP);
    return h;
}
HWND Window::listbox(HFONT f) {
    HWND h = make(L"LISTBOX", "", WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS,
                  WS_EX_CLIENTEDGE, f);
    HDC dc = GetDC(h);
    HGDIOBJ was = SelectObject(dc, (HFONT)SendMessageW(h, WM_GETFONT, 0, 0));
    TEXTMETRICW tm{};
    GetTextMetricsW(dc, &tm);
    SelectObject(dc, was);
    ReleaseDC(h, dc);
    SendMessageW(h, LB_SETITEMHEIGHT, 0, tm.tmHeight);
    SetPropW(h, L"OpenLogBookList", (HANDLE)1);
    return h;
}
HWND Window::tabs(const StrVec& names, std::function<void(int)> on_change) {
    HWND h = make(WC_TABCONTROLW, "", WS_TABSTOP | WS_CLIPSIBLINGS);
    for (size_t i = 0; i < names.size(); i++) {
        std::wstring w = u::W(names[i]);
        TCITEMW ti{}; ti.mask = TCIF_TEXT; ti.pszText = &w[0];
        TabCtrl_InsertItem(h, (int)i, &ti);
    }
    notify_[GetDlgCtrlID(h)] = [h, on_change](NMHDR* n) -> LRESULT {
        if (n->code == TCN_SELCHANGE && on_change) on_change(TabCtrl_GetCurSel(h));
        return 0;
    };
    return h;
}
HWND Window::separator() { return make(L"STATIC", "", SS_ETCHEDHORZ); }
void Window::color(HWND ctl, COLORREF fg, std::optional<COLORREF> bg) {
    colors_[ctl] = {bg.value_or(0), fg, bg.has_value()};
    InvalidateRect(ctl, nullptr, TRUE);
}
int Window::set_timer(int ms, std::function<void()> fn) {
    int id = next_timer_++;
    timers_[id] = {true, fn};
    SetTimer(hwnd, id, ms, nullptr);
    return id;
}
int Window::after(int ms, std::function<void()> fn) {
    int id = next_timer_++;
    timers_[id] = {false, fn};
    SetTimer(hwnd, id, std::max(1, ms), nullptr);
    return id;
}
void Window::kill_timer(int id) { KillTimer(hwnd, id); timers_.erase(id); }

static void draw_button(Window* w, DRAWITEMSTRUCT* d) {
    bool big = w->big_buttons.count(d->hwndItem) > 0;
    bool pressed = d->itemState & ODS_SELECTED, disabled = d->itemState & ODS_DISABLED, focus = d->itemState & ODS_FOCUS;
    COLORREF face = big ? theme.acc : theme.btn;
    if (pressed) face = big ? mix(theme.acc, RGB(0, 0, 0), 0.25) : theme.dark;
    COLORREF border = theme.night ? mix(theme.bg, RGB(255, 255, 255), 0.28) : mix(theme.bg, RGB(0, 0, 0), 0.35);
    HDC dc = d->hDC;
    RECT r = d->rcItem;
    FillRect(dc, &r, brush(theme.bg));
    HPEN pen = CreatePen(PS_SOLID, 1, big ? mix(theme.acc, RGB(0, 0, 0), 0.3) : border);
    HGDIOBJ op = SelectObject(dc, pen), ob = SelectObject(dc, brush(face));
    RoundRect(dc, r.left, r.top, r.right, r.bottom, S(6), S(6));
    SelectObject(dc, op); SelectObject(dc, ob); DeleteObject(pen);
    wchar_t buf[256];
    int n = GetWindowTextW(d->hwndItem, buf, 256);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, disabled ? (theme.night ? mix(theme.bg, RGB(255, 255, 255), 0.4) : RGB(150, 150, 150)) : big ? RGB(255, 255, 255) : theme.night ? theme.text : RGB(20, 20, 20));
    HGDIOBJ of = SelectObject(dc, (HFONT)SendMessageW(d->hwndItem, WM_GETFONT, 0, 0));
    RECT tr = r;
    if (pressed) OffsetRect(&tr, 1, 1);
    DrawTextW(dc, buf, n, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(dc, of);
    if (focus && !(d->itemState & ODS_NOFOCUSRECT)) { InflateRect(&r, -S(3), -S(3)); DrawFocusRect(dc, &r); }
}

// A line of a simple list. Drawn here because the dark scroll bar of Windows brings white lines along.
static void draw_line(DRAWITEMSTRUCT* d) {
    const bool on = d->itemState & ODS_SELECTED;
    FillRect(d->hDC, &d->rcItem, on ? GetSysColorBrush(COLOR_HIGHLIGHT) : theme.night ? brush(theme.box) : GetSysColorBrush(COLOR_WINDOW));
    if ((int)d->itemID < 0) return;
    const int n = (int)SendMessageW(d->hwndItem, LB_GETTEXTLEN, d->itemID, 0);
    if (n > 0) {
        std::wstring t(n + 1, 0);
        SendMessageW(d->hwndItem, LB_GETTEXT, d->itemID, (LPARAM)&t[0]);
        HGDIOBJ was = SelectObject(d->hDC, (HFONT)SendMessageW(d->hwndItem, WM_GETFONT, 0, 0));
        SetBkMode(d->hDC, TRANSPARENT);
        SetTextColor(d->hDC, on ? GetSysColor(COLOR_HIGHLIGHTTEXT) : theme.night ? theme.text : GetSysColor(COLOR_WINDOWTEXT));
        TextOutW(d->hDC, d->rcItem.left + 2, d->rcItem.top, t.c_str(), n);
        SelectObject(d->hDC, was);
    }
    if ((d->itemState & ODS_FOCUS) && !(d->itemState & ODS_NOFOCUSRECT)) DrawFocusRect(d->hDC, &d->rcItem);
}

// Dark text on a pale ground turns into pale text on a dark one; white on a strong color stays.
static ColorOverride for_theme(ColorOverride c) {
    if (!theme.night) return c;
    const bool pale = GetRValue(c.bg) * 3 + GetGValue(c.bg) * 6 + GetBValue(c.bg) > 1800;
    if (c.has_bg && !pale) return c;
    return {c.has_bg ? paper(c.bg) : c.bg, ink(c.fg), c.has_bg};
}

LRESULT Window::handle(UINT msg, WPARAM wp, LPARAM lp) {
    LRESULT done = 0;
    if (theme.night && night_message(hwnd, msg, wp, lp, done)) return done;
    switch (msg) {
        case WM_SIZE: relayout(); return 0;
        case WM_GETMINMAXINFO: {
            auto* mm = (MINMAXINFO*)lp;
            RECT wa = usable_area(hwnd);   // a minimum size never larger than the screen
            if (minw_) mm->ptMinTrackSize.x = std::min<LONG>(S(minw_), wa.right - wa.left);
            if (minh_) mm->ptMinTrackSize.y = std::min<LONG>(S(minh_), wa.bottom - wa.top);
            return 0;
        }
        case WM_ERASEBKGND: {
            RECT r; GetClientRect(hwnd, &r);
            FillRect((HDC)wp, &r, brush(theme.bg));
            return 1;
        }
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN: {
            HDC dc = (HDC)wp; HWND c = (HWND)lp;
            auto it = colors_.find(c);
            SetBkMode(dc, TRANSPARENT);
            if (theme.night) SetTextColor(dc, theme.text);
            if (it != colors_.end()) {
                const ColorOverride o = for_theme(it->second);
                SetTextColor(dc, o.fg);
                if (o.has_bg) { SetBkColor(dc, o.bg); SetBkMode(dc, OPAQUE); return (LRESULT)brush(o.bg); }
            }
            wchar_t cls[16]; GetClassNameW(c, cls, 16);
            if (_wcsicmp(cls, L"Edit") == 0) { SetBkColor(dc, theme.box); return (LRESULT)brush(theme.box); }
            return (LRESULT)brush(theme.bg);
        }
        case WM_CTLCOLORLISTBOX:
        case WM_CTLCOLOREDIT: {
            auto it = colors_.find((HWND)lp);
            if (theme.night) { SetTextColor((HDC)wp, theme.text); SetBkColor((HDC)wp, theme.box); }
            if (it != colors_.end()) {
                const ColorOverride o = for_theme(it->second);
                SetTextColor((HDC)wp, o.fg);
                if (o.has_bg) { SetBkColor((HDC)wp, o.bg); return (LRESULT)brush(o.bg); }
            }
            if (theme.night) return (LRESULT)brush(theme.box);
            break;
        }
        case WM_DRAWITEM: {
            auto* d = (DRAWITEMSTRUCT*)lp;
            if (d->CtlType == ODT_BUTTON) { draw_button(this, d); return TRUE; }
            if (d->CtlType == ODT_LISTBOX && GetPropW(d->hwndItem, L"OpenLogBookList")) { draw_line(d); return TRUE; }
            break;
        }
        case WM_COMMAND: {
            int id = LOWORD(wp), code = HIWORD(wp);
            if (lp) {
                auto it = cmd_.find(id);
                if (it != cmd_.end()) { auto fn = it->second; fn(code); return 0; }
                if (id == IDOK && on_enter) { on_enter(); return 0; }
                if (id == IDCANCEL) { PostMessageW(hwnd, WM_CLOSE, 0, 0); return 0; }
            } else {
                if (id == IDOK) { if (on_enter) on_enter(); return 0; }
                if (id == IDCANCEL) { PostMessageW(hwnd, WM_CLOSE, 0, 0); return 0; }
                auto it = menu_.find(id);
                if (it != menu_.end()) { auto fn = it->second; fn(); return 0; }
            }
            break;
        }
        case WM_NOTIFY: {
            auto* n = (NMHDR*)lp;
            auto it = notify_.find((int)n->idFrom);
            if (it != notify_.end()) return it->second(n);
            break;
        }
        case WM_TIMER: {
            auto it = timers_.find((int)wp);
            if (it != timers_.end()) {
                auto fn = it->second.second;
                if (!it->second.first) { KillTimer(hwnd, wp); timers_.erase(it); }
                fn();
            }
            return 0;
        }
        case WM_CLOSE:
            if (on_close && !on_close()) return 0;
            close(result);
            return 0;
        case WM_DESTROY:
            if (on_destroy) on_destroy();
            break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
LRESULT CALLBACK Window::proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    Window* w;
    if (m == WM_NCCREATE) {
        w = (Window*)((CREATESTRUCTW*)lp)->lpCreateParams;
        w->hwnd = h;
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)w);
    } else w = from(h);
    if (!w) return DefWindowProcW(h, m, wp, lp);
    if (m == WM_NCDESTROY) {
        g_tops.erase(h);
        SetWindowLongPtrW(h, GWLP_USERDATA, 0);
        w->hwnd = nullptr;
        w->modal_done = true;
        if (w->delete_on_destroy_) post([w]() { delete w; });
        return DefWindowProcW(h, m, wp, lp);
    }
    try {
        return w->handle(m, wp, lp);
    } catch (std::exception& e) {   // e.g. the shared log's server went away in the middle of something
        Str msg = e.what();
        post([msg]() { error(nullptr, msg); });
        return DefWindowProcW(h, m, wp, lp);
    }
}

// ---------- control helpers ----------
Str text(HWND h) {
    int n = GetWindowTextLengthW(h);
    std::wstring w(n + 1, 0);
    GetWindowTextW(h, &w[0], n + 1);
    w.resize(n);
    return u::N(w);
}
// An editable combo box selects (highlights) all its text when the text is set or the box is moved/resized,
// even without focus. Drop that selection unless the user is actually in the box.
static bool is_edit_combo(HWND h) {
    wchar_t cls[16];
    GetClassNameW(h, cls, 16);
    return _wcsicmp(cls, L"ComboBox") == 0 && (GetWindowLongW(h, GWL_STYLE) & 3) == CBS_DROPDOWN;
}
static void unhighlight_combo(HWND h) {
    HWND f = GetFocus();
    if (f == h || (f && GetParent(f) == h)) return;
    SendMessageW(h, CB_SETEDITSEL, 0, MAKELPARAM(-1, 0));
}
void set_text(HWND h, const Str& s) {
    if (text(h) == s) return;
    SetWindowTextW(h, u::W(s).c_str());
    if (is_edit_combo(h)) unhighlight_combo(h);
}
bool checked(HWND h) { return SendMessageW(h, BM_GETCHECK, 0, 0) == BST_CHECKED; }
void set_check(HWND h, bool on) { SendMessageW(h, BM_SETCHECK, on ? BST_CHECKED : BST_UNCHECKED, 0); }
void set_combo_values(HWND cb, const StrVec& v) {
    Str cur = combo_text(cb);
    SendMessageW(cb, CB_RESETCONTENT, 0, 0);
    for (auto& s : v) SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)u::W(s).c_str());
    set_combo(cb, cur);
}
Str combo_text(HWND cb) {
    if ((GetWindowLongW(cb, GWL_STYLE) & 3) == CBS_DROPDOWNLIST) {
        int i = (int)SendMessageW(cb, CB_GETCURSEL, 0, 0);
        if (i < 0) return "";
        int n = (int)SendMessageW(cb, CB_GETLBTEXTLEN, i, 0);
        std::wstring w(n + 1, 0);
        SendMessageW(cb, CB_GETLBTEXT, i, (LPARAM)&w[0]);
        w.resize(n);
        return u::N(w);
    }
    return text(cb);
}
void set_combo(HWND cb, const Str& v) {
    if ((GetWindowLongW(cb, GWL_STYLE) & 3) == CBS_DROPDOWNLIST) {
        int i = (int)SendMessageW(cb, CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)u::W(v).c_str());
        SendMessageW(cb, CB_SETCURSEL, i, 0);
    } else set_text(cb, v);
}
void enable(HWND h, bool on) { EnableWindow(h, on); }

// ---------- ListView ----------
void ListView::attach(Window* parent, HWND lv) {
    hwnd = lv;
    parent->on_notify(lv, [this](NMHDR* h) { return notify(h); });
}
void ListView::columns(const StrVec& heads, const std::vector<int>& widths) {
    while (ListView_DeleteColumn(hwnd, 0)) {}
    for (size_t i = 0; i < heads.size(); i++) {
        std::wstring w = u::W(heads[i]);
        LVCOLUMNW c{}; c.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
        c.pszText = &w[0]; c.cx = S(i < widths.size() ? widths[i] : 80); c.iSubItem = (int)i;
        ListView_InsertColumn(hwnd, (int)i, &c);
    }
}
void ListView::set_rows(std::vector<StrVec> rows, std::vector<long long> ids) {
    rows_ = std::move(rows);
    ids_ = std::move(ids);
    ListView_SetItemCountEx(hwnd, (int)rows_.size(), LVSICF_NOSCROLL);
    InvalidateRect(hwnd, nullptr, FALSE);
}
void ListView::set_cell(int row, int col, const Str& s) {
    if (row < 0 || row >= count() || col >= (int)rows_[row].size()) return;
    rows_[row][col] = s;
    ListView_RedrawItems(hwnd, row, row);
}
std::vector<int> ListView::selected() const {
    std::vector<int> out;
    // only ever forward: a list that is gone answers 0 every time
    for (int i = -1, n; (n = ListView_GetNextItem(hwnd, i, LVNI_SELECTED)) > i; i = n) out.push_back(n);
    return out;
}
std::vector<long long> ListView::selected_ids() const {
    std::vector<long long> out;
    for (int i : selected()) out.push_back(id(i));
    return out;
}
void ListView::select(const std::vector<int>& idx, bool ensure) {
    ListView_SetItemState(hwnd, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
    for (int i : idx) if (i >= 0 && i < count()) ListView_SetItemState(hwnd, i, LVIS_SELECTED, LVIS_SELECTED);
    if (!idx.empty() && ensure) {
        ListView_SetItemState(hwnd, idx.back(), LVIS_FOCUSED, LVIS_FOCUSED);
        ListView_EnsureVisible(hwnd, idx.back(), FALSE);
    }
}
void ListView::select_ids(const std::set<long long>& want) {
    std::vector<int> idx;
    for (int i = 0; i < count(); i++) if (want.count(id(i))) idx.push_back(i);
    select(idx, false);
}
void ListView::resort() {
    if (sort_col_ < 0) return;
    rev_[sort_col_] = !rev_[sort_col_];
    sort_by(sort_col_);
}
void ListView::sort_by(int col) {
    bool rev = rev_[col];
    // numbers ("1,234 mi" sorts as 1234) before text; each row's key is worked out once
    struct Key { bool text; double num; Str low, tie; };
    auto tb = then_by.find(col);
    const int tie = tb == then_by.end() ? -1 : tb->second;
    std::vector<Key> keys(rows_.size());
    std::vector<int> order(rows_.size());
    for (size_t i = 0; i < rows_.size(); i++) {
        order[i] = (int)i;
        const Str empty;
        const Str& v = col < (int)rows_[i].size() ? rows_[i][col] : empty;
        Str first = v.substr(0, v.find(' '));
        first.erase(std::remove(first.begin(), first.end(), ','), first.end());
        auto d = u::to_double(u::one_dot(first));   // also 14.074.000
        Str low = u::lower(v);
        if (first.size() == 10 && first[2] == '/' && first[5] == '/') {   // 12/26/2026: by year, month and day
            const Str day = parse_date(first);
            if (!day.empty()) low = day + low.substr(10);
        }
        keys[i] = {!d, d.value_or(0), low, tie >= 0 && tie < (int)rows_[i].size() ? rows_[i][tie] : Str()};
    }
    auto less = [&](int a, int b) {
        const Key &x = keys[a], &y = keys[b];
        if (x.text != y.text) return x.text < y.text;
        if (x.num != y.num) return x.num < y.num;
        if (x.low != y.low) return x.low < y.low;
        return x.tie < y.tie;
    };
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return rev ? less(b, a) : less(a, b); });
    std::vector<StrVec> nr; std::vector<long long> ni;
    nr.reserve(order.size()); ni.reserve(order.size());
    std::set<long long> sel;
    for (auto s : selected_ids()) sel.insert(s);
    for (int i : order) { nr.push_back(std::move(rows_[i])); ni.push_back(id(i)); }
    rows_ = std::move(nr); ids_ = std::move(ni);
    rev_[col] = !rev;
    sort_col_ = col;
    InvalidateRect(hwnd, nullptr, FALSE);
    select_ids(sel);
}
LRESULT ListView::notify(NMHDR* h) {
    switch (h->code) {
        case LVN_GETDISPINFOW: {
            auto* d = (NMLVDISPINFOW*)h;
            if ((d->item.mask & LVIF_TEXT) && d->item.iItem < count()) {
                static std::wstring buf;
                auto& r = rows_[d->item.iItem];
                buf = d->item.iSubItem < (int)r.size() ? u::W(r[d->item.iSubItem]) : L"";
                lstrcpynW(d->item.pszText, buf.c_str(), d->item.cchTextMax);
            }
            return 0;
        }
        case NM_CUSTOMDRAW: {
            auto* cd = (NMLVCUSTOMDRAW*)h;
            if (cd->nmcd.dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
            if (cd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) {
                int i = (int)cd->nmcd.dwItemSpec;
                if (zebra && i % 2) cd->clrTextBk = theme.odd;
                const COLORREF fg = row_color ? row_color(i) : CLR_DEFAULT, bg = row_bg ? row_bg(i) : CLR_DEFAULT;
                if (fg != CLR_DEFAULT) cd->clrText = bg == CLR_DEFAULT ? ink(fg) : fg;   // both: they belong together
                if (bg != CLR_DEFAULT) cd->clrTextBk = fg == CLR_DEFAULT ? paper(bg) : bg;
                return CDRF_NEWFONT;
            }
            return CDRF_DODEFAULT;
        }
        case LVN_COLUMNCLICK:
            if (sortable) sort_by(((NMLISTVIEW*)h)->iSubItem);
            return 0;
        case NM_CLICK:
            click_pt = ((NMITEMACTIVATE*)h)->ptAction;
            if (on_click && ((NMITEMACTIVATE*)h)->iItem >= 0) on_click(((NMITEMACTIVATE*)h)->iItem);
            return 0;
        case NM_DBLCLK:
            click_pt = ((NMITEMACTIVATE*)h)->ptAction;
            if (on_dblclick) on_dblclick();
            return 0;
        case NM_RCLICK: {
            if (on_rclick) { POINT p; GetCursorPos(&p); on_rclick(p.x, p.y); }
            return 0;
        }
        case LVN_KEYDOWN:
            if (on_key) on_key(((NMLVKEYDOWN*)h)->wVKey);
            return 0;
    }
    return 0;
}

// ---------- dialogs ----------
static HWND owner_of(Window* p) { return p && p->hwnd ? p->hwnd : GetActiveWindow(); }
void info(Window* p, const Str& m, const Str& t) { MessageBoxW(owner_of(p), u::W(m).c_str(), u::W(t).c_str(), MB_OK | MB_ICONINFORMATION); }
void warn(Window* p, const Str& m, const Str& t) { MessageBoxW(owner_of(p), u::W(m).c_str(), u::W(t).c_str(), MB_OK | MB_ICONWARNING); }
void error(Window* p, const Str& m, const Str& t) { MessageBoxW(owner_of(p), u::W(m).c_str(), u::W(t).c_str(), MB_OK | MB_ICONERROR); }
bool ask(Window* p, const Str& m, const Str& t) {
    return MessageBoxW(owner_of(p), u::W(m).c_str(), u::W(t).c_str(), MB_YESNO | MB_ICONQUESTION) == IDYES;
}
static std::wstring make_filter(const Str& f) {
    std::wstring w = u::W(f);
    for (auto& c : w) if (c == L'|') c = 0;
    w.push_back(0); w.push_back(0);
    return w;
}
Str open_file(Window* p, const Str& title, const Str& filter, const Str& initdir) {
    wchar_t buf[MAX_PATH * 4] = {0};
    std::wstring flt = make_filter(filter), t = u::W(title), dir = u::W(initdir);
    OPENFILENAMEW o{sizeof o};
    o.hwndOwner = owner_of(p); o.lpstrFilter = flt.c_str(); o.lpstrFile = buf; o.nMaxFile = MAX_PATH * 4;
    o.lpstrTitle = t.c_str(); o.lpstrInitialDir = initdir.empty() ? nullptr : dir.c_str();
    o.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER | OFN_NOCHANGEDIR;
    return GetOpenFileNameW(&o) ? u::N(buf) : "";
}
Str save_file(Window* p, const Str& title, const Str& filter, const Str& def_ext, const Str& name, const Str& initdir) {
    wchar_t buf[MAX_PATH * 4] = {0};
    std::wstring wn = u::W(name);
    lstrcpynW(buf, wn.c_str(), MAX_PATH * 4);
    std::wstring flt = make_filter(filter), t = u::W(title), ext = u::W(def_ext), dir = u::W(initdir);
    OPENFILENAMEW o{sizeof o};
    o.hwndOwner = owner_of(p); o.lpstrFilter = flt.c_str(); o.lpstrFile = buf; o.nMaxFile = MAX_PATH * 4;
    o.lpstrTitle = t.c_str(); o.lpstrDefExt = ext.empty() ? nullptr : ext.c_str() + (ext[0] == L'.' ? 1 : 0);
    o.lpstrInitialDir = initdir.empty() ? nullptr : dir.c_str();
    o.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_EXPLORER | OFN_NOCHANGEDIR;
    return GetSaveFileNameW(&o) ? u::N(buf) : "";
}
Str pick_folder(Window* p, const Str& title, const Str& initdir) {
    Str out;
    IFileOpenDialog* d = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_IFileOpenDialog, (void**)&d))) return "";
    DWORD opts; d->GetOptions(&opts);
    d->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
    d->SetTitle(u::W(title).c_str());
    if (!initdir.empty()) {
        IShellItem* si = nullptr;
        if (SUCCEEDED(SHCreateItemFromParsingName(u::W(initdir).c_str(), nullptr, IID_IShellItem, (void**)&si))) {
            d->SetFolder(si); si->Release();
        }
    }
    if (SUCCEEDED(d->Show(owner_of(p)))) {
        IShellItem* r = nullptr;
        if (SUCCEEDED(d->GetResult(&r))) {
            PWSTR path = nullptr;
            if (SUCCEEDED(r->GetDisplayName(SIGDN_FILESYSPATH, &path))) { out = u::N(path); CoTaskMemFree(path); }
            r->Release();
        }
    }
    d->Release();
    return out;
}

ProgressDialog::ProgressDialog(Window* parent, const Str& title, bool cancellable) {
    create(title, 470, cancellable ? 140 : 100, parent, false, true);
    msg_ = label("Starting...");
    bar_ = progress();
    SetWindowLongW(bar_, GWL_STYLE, GetWindowLongW(bar_, GWL_STYLE) | PBS_MARQUEE);
    SendMessageW(bar_, PBM_SETMARQUEE, TRUE, 30);
    root.margin = S(16);
    root.vgap = S(8);
    root.col_weight(0, 1);
    root.add(msg_, 0, 0, S(430), line_h(), EW);
    root.add(bar_, 1, 0, S(430), S(18), EW);
    if (cancellable) {
        HWND b = button("Cancel", [this]() { cancel = true; set_status("Cancelling..."); });
        root.add(b, 2, 0, button_w("Cancel"), button_h(), 0);
    }
    on_close = [this]() { cancel = true; set_status("Cancelling..."); return false; };
    if (parent && parent->hwnd) EnableWindow(parent->hwnd, FALSE);
    show();
}
void ProgressDialog::set_status(const Str& s) { if (hwnd) set_text(msg_, s); }
void ProgressDialog::set_progress(int64_t done, int64_t total) {
    if (!hwnd || !total) return;
    if (marquee_) {
        SendMessageW(bar_, PBM_SETMARQUEE, FALSE, 0);
        SetWindowLongW(bar_, GWL_STYLE, GetWindowLongW(bar_, GWL_STYLE) & ~PBS_MARQUEE);
        SendMessageW(bar_, PBM_SETRANGE32, 0, 1000);
        marquee_ = false;
    }
    SendMessageW(bar_, PBM_SETPOS, (WPARAM)(done * 1000 / std::max<int64_t>(1, total)), 0);
    if (total > 1000000) set_status(u::fmt("Downloading... %.1f of %.1f MB", done / 1e6, total / 1e6));
    else set_status(u::commas(done) + " of " + u::commas(total));
}
void ProgressDialog::finish() {
    if (owner_ && owner_->hwnd) EnableWindow(owner_->hwnd, TRUE);
    on_close = nullptr;
    destroy_later();
    if (hwnd) DestroyWindow(hwnd);
    else post([this]() { delete this; });
}
}  // namespace ui
