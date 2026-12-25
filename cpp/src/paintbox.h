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
    std::function<void(int, int)> dblclick;          // none: a double click is a second click
    std::function<void(int delta, bool ctrl)> wheel; // mouse wheel
    std::function<void(int code)> vscroll;           // WM_VSCROLL request (with WS_VSCROLL in extra_style)
    std::function<void()> up;                        // the button was let go (after click, the box has the mouse until then)
    std::function<void(int vk)> key;                 // arrows and other keys: the box can have the focus (with WS_TABSTOP)
    HWND create(ui::Window* parent, DWORD extra_style = 0) {
        static bool reg = false;
        if (!reg) {
            WNDCLASSW wc{};
            wc.lpfnWndProc = proc;
            wc.style = CS_DBLCLKS;
            wc.hInstance = ui::hinst;
            wc.lpszClassName = L"OpenLogBookPaintBox";
            wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
            RegisterClassW(&wc);
            reg = true;
        }
        hwnd = CreateWindowExW(0, L"OpenLogBookPaintBox", L"", WS_CHILD | WS_VISIBLE | extra_style, 0, 0, 10, 10, parent->hwnd, nullptr, ui::hinst, nullptr);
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
            case WM_LBUTTONUP:
                if (b && b->up) { if (GetCapture() == h) ReleaseCapture(); b->up(); }
                return 0;
            case WM_GETDLGCODE:
                if (b && b->key) return DLGC_WANTARROWS;
                break;
            case WM_KEYDOWN:
                if (b && b->key) { b->key((int)wp); return 0; }
                break;
            case WM_SETFOCUS:
            case WM_KILLFOCUS:
                if (b && b->key) InvalidateRect(h, nullptr, FALSE);
                break;
            case WM_LBUTTONDOWN:
                if (b && b->key) SetFocus(h);
                if (b && b->up) SetCapture(h);
                if (b && b->click) b->click((short)LOWORD(lp), (short)HIWORD(lp));
                return 0;
            case WM_LBUTTONDBLCLK:
                if (b && b->dblclick) b->dblclick((short)LOWORD(lp), (short)HIWORD(lp));
                else if (b && b->click) b->click((short)LOWORD(lp), (short)HIWORD(lp));
                return 0;
            case WM_MOUSEWHEEL:
                if (b && b->wheel) { b->wheel(GET_WHEEL_DELTA_WPARAM(wp), (GET_KEYSTATE_WPARAM(wp) & MK_CONTROL) != 0); return 0; }
                break;
            case WM_VSCROLL:
                if (b && b->vscroll) { b->vscroll(LOWORD(wp)); return 0; }
                break;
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
