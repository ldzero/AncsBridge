// Dev harness: render sample toast popups to verify visuals and stacking (not part of the app).
#include "../src/config.h"
#include "../src/popup.h"
#include "../src/ui_theme.h"
#include <windows.h>

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int) {
    SetProcessDPIAware();
    HDC hdc = GetDC(nullptr);
    g_dpi = GetDeviceCaps(hdc, LOGPIXELSX);
    ReleaseDC(nullptr, hdc);
    Gdiplus::GdiplusStartupInput gsi;
    ULONG_PTR tok = 0;
    Gdiplus::GdiplusStartup(&tok, &gsi, nullptr);
    refresh_theme(GetEnvironmentVariableW(L"POPUP_DARK", nullptr, 0) ? 1 : 0);

    PopupManager pm;
    pm.init(hInst);
    Config cfg;
    cfg.normalize();
    cfg.popupWidth = 380;
    cfg.popupDurationMs = 5000;
    cfg.popupMaxVisible = 5;
    cfg.popupShowApp = true;

    PopupContent c;
    c.appId = "com.tencent.xin";
    c.appName = "微信";
    c.title = "张三";
    c.body = "晚上一起吃饭吗？我七点左右到，记得带上那份资料。";
    c.copyText = c.title + "\n" + c.body;
    pm.show(c, cfg);

    c.appId = "com.apple.MobileSMS";
    c.appName = "信息";
    c.title = "李四";
    c.body = "验证码 482913，5 分钟内有效。";
    c.code = "482913";
    c.copyText = c.title + "\n" + c.body;
    pm.show(c, cfg);

    c.code.clear();
    c.appId = "com.tencent.mqq";
    c.appName = "QQ";
    c.title = "";
    c.body = "王五：收到，明天上午十点开会。";
    c.copyText = c.body;
    pm.show(c, cfg);

    c.code.clear();
    c.appId = "com.apple.mobilemail";
    c.appName = "邮件";
    c.title = "AncsBridge 每周摘要";
    c.body = "本周共有 12 条新通知，其中 3 条被过滤规则隐藏。这里是一段比较长的正文，用来验证多行截断和省略号是否正确显示。";
    c.copyText = c.title + "\n" + c.body;
    pm.show(c, cfg);

    c.code.clear();
    c.appId = "com.ss.iphone.ugc.Aweme";
    c.appName = "抖音";
    c.title = "新的点赞";
    c.body = "有人赞了你的视频";
    c.copyText = c.title + "\n" + c.body;
    pm.show(c, cfg);

    DWORD start = GetTickCount();
    MSG msg;
    while (GetTickCount() - start < 9000) {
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
