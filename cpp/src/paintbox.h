#pragma once
#include "ui.h"
#include <objidl.h>
#include <gdiplus.h>

// A child window painted with GDI+ (double-buffered). The owner fills in the callbacks.
class PaintBox {
public:
    HWND hwnd = nullptr;
    std::function<void(Gdiplus::Graphics&, int, int)> paint;
    std::function<void(int, int)> click, move;
    std::function<void()> leave;   // the mouse left the box
    HWND create(ui::Window* parent) {
        static bool reg = false;
        if (!reg) {
            WNDCLASSW wc{};
            wc.lpfnWndProc = proc;
            wc.hInstance = ui::hinst;
            wc.lpszClassName = L"OpenLogBookPaintBox";
            wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
            RegisterClassW(&wc);
            reg = true;
        }
        hwnd = CreateWindowExW(0, L"OpenLogBookPaintBox", L"", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, parent->hwnd, nullptr, ui::hinst, nullptr);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)this);
        return hwnd;
    }
    void redraw() { if (hwnd) InvalidateRect(hwnd, nullptr, FALSE); }
    HCURSOR cursor = LoadCursor(nullptr, IDC_ARROW);
private:
    static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
        auto* b = (PaintBox*)GetWindowLongPtrW(h, GWLP_USERDATA);
        switch (m) {
            case WM_ERASEBKGND: return 1;
            case WM_SIZE: InvalidateRect(h, nullptr, FALSE); return 0;
            case WM_PAINT: {
                PAINTSTRUCT ps;
                HDC dc = BeginPaint(h, &ps);
                RECT r;
                GetClientRect(h, &r);
                int w = std::max(1L, r.right), hh = std::max(1L, r.bottom);
                HDC mem = CreateCompatibleDC(dc);
                HBITMAP bmp = CreateCompatibleBitmap(dc, w, hh);
                HGDIOBJ old = SelectObject(mem, bmp);
                {
                    Gdiplus::Graphics g(mem);
                    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                    g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
                    if (b && b->paint) b->paint(g, w, hh);
                }
                BitBlt(dc, 0, 0, w, hh, mem, 0, 0, SRCCOPY);
                SelectObject(mem, old);
                DeleteObject(bmp);
                DeleteDC(mem);
                EndPaint(h, &ps);
                return 0;
            }
            case WM_LBUTTONDOWN:
                if (b && b->click) b->click((short)LOWORD(lp), (short)HIWORD(lp));
                return 0;
            case WM_MOUSEMOVE:
                if (b && b->leave) {
                    TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, h, 0};
                    TrackMouseEvent(&t);
                }
                if (b && b->move) b->move((short)LOWORD(lp), (short)HIWORD(lp));
                return 0;
            case WM_MOUSELEAVE:
                if (b && b->leave) b->leave();
                return 0;
            case WM_SETCURSOR:
                if (b && LOWORD(lp) == HTCLIENT) { SetCursor(b->cursor); return TRUE; }
                break;
        }
        return DefWindowProcW(h, m, wp, lp);
    }
};
