// OpenLogBook - native Windows (Win32) build.
#include "app.h"
#include "adif.h"
#include "splash.h"
#include <objbase.h>
#include <shobjidl.h>
#include <gdiplus.h>

int WINAPI wWinMain(HINSTANCE hinst, HINSTANCE, PWSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_SYSTEM_AWARE);
    SetCurrentProcessExplicitAppUserModelID(L"AD8MP.OpenLogBook");   // own taskbar button / icon
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    Gdiplus::GdiplusStartupInput gsi;
    ULONG_PTR gtoken = 0;
    Gdiplus::GdiplusStartup(&gtoken, &gsi, nullptr);
    ui::init(hinst);
    if (u::env("HAMLOG_OPEN_LOG").empty()) show_splash(5000);   // 5 s, or until clicked
    int rc = 0;
    try {
        App* app = new App();
        app->start();
        splash_activate_after(app->hwnd);
        rc = ui::message_loop();
        // the window is gone; keep the App object (worker threads may still hold pointers into it) until exit
    } catch (std::exception& e) {
        MessageBoxW(nullptr, u::W(Str("OpenLogBook could not start:\n\n") + e.what()).c_str(), L"OpenLogBook", MB_OK | MB_ICONERROR);
        rc = 1;
    }
    Gdiplus::GdiplusShutdown(gtoken);
    CoUninitialize();
    ExitProcess(rc);
}
