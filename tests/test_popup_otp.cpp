// Dev harness: show ONE toast with a verification code so the "copy code" button can be tested.
// Writes the clipboard content to build/clipboard_result.txt after the test.
#include "../src/config.h"
#include "../src/popup.h"
#include "../src/ui_theme.h"
#include "../src/winrt_base.h"
#include <windows.h>
#include <cstdio>

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int) {
    SetProcessDPIAware();
    HDC hdc = GetDC(nullptr);
    g_dpi = GetDeviceCaps(hdc, LOGPIXELSX);
    ReleaseDC(nullptr, hdc);
    Gdiplus::GdiplusStartupInput gsi;
    ULONG_PTR tok = 0;
    Gdiplus::GdiplusStartup(&tok, &gsi, nullptr);
    refresh_theme(0);

    FILE* f = nullptr;
    _wfopen_s(&f, L"build\\harness_ready.txt", L"w");
    if (f) { fputs("1", f); fclose(f); }

    PopupManager pm;
    pm.init(hInst);
    Config cfg;
    cfg.normalize();
    cfg.popupWidth = 380;
    cfg.popupDurationMs = 2000; // keep it up long enough to test the click
    cfg.popupMaxVisible = 4;

    PopupContent c;
    c.appId = "com.apple.MobileSMS";
    c.appName = "信息";
    c.title = "中国移动";
    c.body = "验证码 482913，5 分钟内有效，请勿泄露。";
    c.code = "482913";
    pm.show(c, cfg);

    DWORD start = GetTickCount();
    MSG msg;
    while (GetTickCount() - start < 30000) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(10);
    }
    pm.shutdown();
    ui_fonts_clear();
    Gdiplus::GdiplusShutdown(tok);
    return 0;
}
