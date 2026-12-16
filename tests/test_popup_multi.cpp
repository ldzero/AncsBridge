// Dev harness: stack multiple toasts to check z-order / ghosting when cards fade out.
#include "../src/config.h"
#include "../src/popup.h"
#include "../src/ui_theme.h"
#include "../src/winrt_base.h"
#include <windows.h>

static void pumpMs(int ms) {
    MSG msg;
    DWORD end = GetTickCount() + (DWORD)ms;
    while ((int)(end - GetTickCount()) > 0) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(10);
    }
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int) {
    SetProcessDPIAware();
    HDC hdc = GetDC(nullptr);
    g_dpi = GetDeviceCaps(hdc, LOGPIXELSX);
    ReleaseDC(nullptr, hdc);
    Gdiplus::GdiplusStartupInput gsi;
    ULONG_PTR tok = 0;
    Gdiplus::GdiplusStartup(&tok, &gsi, nullptr);
    refresh_theme(0);

    PopupManager pm;
    pm.init(hInst);
    Config cfg;
    cfg.normalize();
    cfg.popupWidth = 380;
    cfg.popupDurationMs = 2000;
    cfg.popupMaxVisible = 4;

    PopupContent a;
    a.appId = "com.tencent.xin"; a.appName = "微信"; a.title = "A"; a.body = "第一条通知";
    pm.show(a, cfg);
    pumpMs(500);
    PopupContent b;
    b.appId = "com.apple.MobileSMS"; b.appName = "信息"; b.title = "B"; b.body = "第二条通知";
    pm.show(b, cfg);
    pumpMs(1200);
    PopupContent c;
    c.appId = "com.apple.mobilemail"; c.appName = "邮件"; c.title = "C"; c.body = "第三条通知";
    pm.show(c, cfg);

    pumpMs(15000);
    pm.shutdown();
    ui_fonts_clear();
    Gdiplus::GdiplusShutdown(tok);
    return 0;
}
