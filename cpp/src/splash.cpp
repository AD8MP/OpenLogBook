#include "splash.h"
#include "ui.h"
#include "util.h"
#include "mapview.h"
#include <objidl.h>
#include <shlwapi.h>
#include <gdiplus.h>
#include <memory>

static HWND g_splash = nullptr, g_after = nullptr;

static void close_splash() {
    if (!g_splash) return;
    HWND h = g_splash;
    g_splash = nullptr;
    DestroyWindow(h);
    if (g_after && IsWindow(g_after)) SetForegroundWindow(g_after);
}

static LRESULT CALLBACK splash_proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
        case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_MBUTTONDOWN: case WM_TIMER:
            close_splash();
            return 0;
        case WM_KEYDOWN:
            if (wp == VK_ESCAPE || wp == VK_RETURN || wp == VK_SPACE) close_splash();
            return 0;
        case WM_SETCURSOR:
            SetCursor(LoadCursorW(nullptr, IDC_HAND));
            return TRUE;
    }
    return DefWindowProcW(h, m, wp, lp);
}

void splash_activate_after(HWND h) {
    g_after = h;
    if (!g_splash && h) SetForegroundWindow(h);
}

void show_splash(int ms) {
    // the picture: <exe>\icons\hamlog.png if present (so it can be replaced), else the copy built into the exe
    Str bytes;
    Str file = u::path_join(u::path_join(u::app_dir(), "icons"), "hamlog.png");
    if (!u::file_exists(file) || !u::read_file(file, bytes) || bytes.empty()) bytes = load_resource(L"SPLASH");
    if (bytes.empty()) return;
    IStream* st = SHCreateMemStream((const BYTE*)bytes.data(), (UINT)bytes.size());
    if (!st) return;
    std::unique_ptr<Gdiplus::Bitmap> img(Gdiplus::Bitmap::FromStream(st));
    st->Release();
    if (!img || img->GetLastStatus() != Gdiplus::Ok) return;

    // about 40% of the screen height, centred on the monitor under the cursor
    POINT pt; GetCursorPos(&pt);
    MONITORINFO mi{sizeof mi};
    GetMonitorInfoW(MonitorFromPoint(pt, MONITOR_DEFAULTTOPRIMARY), &mi);
    RECT wa = mi.rcWork;
    int side = std::min<int>((wa.bottom - wa.top) * 45 / 100, (int)img->GetHeight());
    int w = side * (int)img->GetWidth() / (int)img->GetHeight(), h = side;
    int x = wa.left + ((wa.right - wa.left) - w) / 2, y = wa.top + ((wa.bottom - wa.top) - h) / 2;

    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{sizeof wc};
        wc.lpfnWndProc = splash_proc;
        wc.hInstance = ui::hinst;
        wc.lpszClassName = L"OpenLogBookSplash";
        wc.hCursor = LoadCursorW(nullptr, IDC_HAND);
        RegisterClassExW(&wc);
        registered = true;
    }
    g_splash = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"OpenLogBookSplash", L"OpenLogBook", WS_POPUP,
                               x, y, w, h, nullptr, nullptr, ui::hinst, nullptr);
    if (!g_splash) return;

    // draw the scaled image into a premultiplied 32-bit DIB and hand it to the layered window
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    void* bits = nullptr;
    HDC screen = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(screen);
    HBITMAP dib = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    HGDIOBJ old = SelectObject(mem, dib);
    {
        Gdiplus::Bitmap target(w, h, w * 4, PixelFormat32bppPARGB, (BYTE*)bits);
        Gdiplus::Graphics g(&target);
        g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
        g.Clear(Gdiplus::Color(0, 0, 0, 0));
        g.DrawImage(img.get(), 0, 0, w, h);
    }
    POINT src{0, 0}, dst{x, y};
    SIZE sz{w, h};
    BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    UpdateLayeredWindow(g_splash, screen, &dst, &sz, mem, &src, 0, &bf, ULW_ALPHA);
    SelectObject(mem, old);
    DeleteObject(dib);
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);

    ShowWindow(g_splash, SW_SHOWNORMAL);
    UpdateWindow(g_splash);
    SetTimer(g_splash, 1, ms, nullptr);
}
