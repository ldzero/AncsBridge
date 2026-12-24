// Unit test: popup one-click copy buttons (notification text / verification code) and
// the copyContentEnabled toggle. Drives real popup windows by sending mouse clicks.
#include "../src/config.h"
#include "../src/popup.h"
#include "../src/ui_theme.h"
#include "../src/winrt_base.h"
#include <windows.h>
#include <cstdio>
#include <string>

namespace {

void pump(int ms) {
    DWORD start = GetTickCount();
    MSG msg;
    while (GetTickCount() - start < (DWORD)ms) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(5);
    }
}

bool wait_gone(HWND h, int ms) {
    DWORD start = GetTickCount();
    while (GetTickCount() - start < (DWORD)ms) {
        pump(20);
        if (!IsWindow(h)) return true;
    }
    return !IsWindow(h);
}

void set_clipboard(const std::string& utf8) {
    std::wstring w = utf8_to_wstr(utf8);
    if (!OpenClipboard(nullptr)) return;
    EmptyClipboard();
    SIZE_T bytes = (w.size() + 1) * sizeof(wchar_t);
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (h) {
        void* dst = GlobalLock(h);
        if (dst) {
            memcpy(dst, w.c_str(), bytes);
            GlobalUnlock(h);
            if (!SetClipboardData(CF_UNICODETEXT, h)) GlobalFree(h);
        } else {
            GlobalFree(h);
        }
    }
    CloseClipboard();
}

std::string get_clipboard() {
    if (!OpenClipboard(nullptr)) return "";
    std::string out;
    if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
        if (auto* p = (wchar_t*)GlobalLock(h)) {
            out = wstr_to_utf8(std::wstring(p));
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
    return out;
}

HWND show_popup(PopupManager& pm, const PopupContent& c, const Config& cfg) {
    pm.show(c, cfg);
    pump(100);
    return FindWindowW(L"AncsPopup", nullptr);
}

void click_at(HWND h, int x, int y) {
    SendMessageW(h, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y));
}

} // namespace

int wmain() {
    SetProcessDPIAware();
    HDC hdc = GetDC(nullptr);
    g_dpi = GetDeviceCaps(hdc, LOGPIXELSX);
    ReleaseDC(nullptr, hdc);
    Gdiplus::GdiplusStartupInput gsi;
    ULONG_PTR tok = 0;
    Gdiplus::GdiplusStartup(&tok, &gsi, nullptr);
    refresh_theme(0);

    int fail = 0;
    auto expect = [&](const char* name, bool got, bool want) {
        printf("%-34s %s\n", name, got == want ? "OK" : "FAIL");
        if (got != want) fail++;
    };

    // 0) One-click copy text never carries the title line.
    expect("copy: title+message skips title",
           build_popup_copy_text("张三", "", "晚上一起吃饭吗") == "晚上一起吃饭吗", true);
    expect("copy: title+subtitle+message",
           build_popup_copy_text("张三", "群聊", "今晚开会") == "群聊\n今晚开会", true);
    expect("copy: title-only falls back to title",
           build_popup_copy_text("张三", "", "") == "张三", true);
    expect("copy: subtitle-as-title copies message only",
           build_popup_copy_text("", "群聊", "今晚开会") == "今晚开会", true);
    expect("copy: subtitle-only falls back",
           build_popup_copy_text("", "群聊", "") == "群聊", true);
    expect("copy: message-only",
           build_popup_copy_text("", "", "你好") == "你好", true);
    expect("copy: all empty", build_popup_copy_text("", "", "").empty(), true);

    PopupManager pm;
    pm.init(GetModuleHandleW(nullptr));
    Config cfg;
    cfg.normalize();
    cfg.popupWidth = 380;
    cfg.popupDurationMs = 5000;
    cfg.popupMaxVisible = 4;

    const int M = S(10), pad = S(14), rowH = S(30), textW = S(96), gap = S(8);

    // 1) Plain notification: one full-width "点击复制通知内容" button.
    {
        cfg.copyContentEnabled = true;
        PopupContent c;
        c.appId = "com.tencent.xin";
        c.appName = "微信";
        c.title = "张三";
        c.body = "晚上一起吃饭吗？我七点左右到，记得带上那份资料。";
        c.copyText = "晚上一起吃饭吗？我七点左右到，记得带上那份资料。";
        set_clipboard("SENTINEL");
        HWND h = show_popup(pm, c, cfg);
        expect("text-only popup created", h != nullptr, true);
        if (h) {
            RECT r{};
            GetWindowRect(h, &r);
            int y = (r.bottom - r.top) - M - pad - rowH / 2;
            click_at(h, S(380) / 2, y);
            pump(120);
            expect("text-only button copies body text", get_clipboard() == c.copyText, true);
            expect("text-only popup closes", wait_gone(h, 2500), true);
        }
    }

    // 2) Notification with OTP: two buttons, the right one copies the whole text.
    {
        cfg.copyContentEnabled = true;
        PopupContent c;
        c.appId = "com.apple.MobileSMS";
        c.appName = "信息";
        c.title = "中国移动";
        c.body = "验证码 482913，5 分钟内有效，请勿泄露。";
        c.code = "482913";
        c.copyText = "验证码 482913，5 分钟内有效，请勿泄露。";
        set_clipboard("SENTINEL");
        HWND h = show_popup(pm, c, cfg);
        expect("otp+text popup created", h != nullptr, true);
        if (h) {
            RECT r{};
            GetWindowRect(h, &r);
            int w = r.right - r.left;
            int y = (r.bottom - r.top) - M - pad - rowH / 2;
            int rowRight = w - M - pad;
            click_at(h, rowRight - textW / 2, y);
            pump(120);
            expect("right button copies body text", get_clipboard() == c.copyText, true);
            expect("otp+text popup closes", wait_gone(h, 2500), true);
        }
    }

    // 3) Same notification: the left button copies only the verification code.
    {
        cfg.copyContentEnabled = true;
        PopupContent c;
        c.appId = "com.apple.MobileSMS";
        c.appName = "信息";
        c.title = "中国移动";
        c.body = "验证码 482913，5 分钟内有效，请勿泄露。";
        c.code = "482913";
        c.copyText = "验证码 482913，5 分钟内有效，请勿泄露。";
        set_clipboard("SENTINEL");
        HWND h = show_popup(pm, c, cfg);
        expect("otp popup recreated", h != nullptr, true);
        if (h) {
            RECT r{};
            GetWindowRect(h, &r);
            int w = r.right - r.left;
            int y = (r.bottom - r.top) - M - pad - rowH / 2;
            int rowLeft = M + pad;
            int rowRight = w - M - pad;
            click_at(h, (rowLeft + (rowRight - textW - gap)) / 2, y);
            pump(120);
            expect("left button copies code", get_clipboard() == c.code, true);
            expect("otp code popup closes", wait_gone(h, 2500), true);
        }
    }

    // 4) copyContentEnabled = false: no button at all for plain notifications (click closes card).
    {
        cfg.copyContentEnabled = false;
        PopupContent c;
        c.appId = "com.tencent.xin";
        c.appName = "微信";
        c.title = "李四";
        c.body = "收到，明天见。";
        c.copyText = "收到，明天见。";
        set_clipboard("SENTINEL");
        HWND h = show_popup(pm, c, cfg);
        expect("disabled popup created", h != nullptr, true);
        if (h) {
            RECT r{};
            GetWindowRect(h, &r);
            int y = (r.bottom - r.top) - M - pad - rowH / 2;
            click_at(h, S(380) / 2, y);
            pump(120);
            expect("disabled keeps clipboard", get_clipboard() == "SENTINEL", true);
            expect("card click still closes", wait_gone(h, 1500), true);
        }
    }

    // 5) copyContentEnabled = false with OTP: code button still works.
    {
        cfg.copyContentEnabled = false;
        PopupContent c;
        c.appId = "com.apple.MobileSMS";
        c.appName = "信息";
        c.title = "中国移动";
        c.body = "验证码 482913，5 分钟内有效。";
        c.code = "482913";
        c.copyText = "验证码 482913，5 分钟内有效。";
        set_clipboard("SENTINEL");
        HWND h = show_popup(pm, c, cfg);
        expect("otp-only popup created", h != nullptr, true);
        if (h) {
            RECT r{};
            GetWindowRect(h, &r);
            int y = (r.bottom - r.top) - M - pad - rowH / 2;
            click_at(h, S(380) / 2, y);
            pump(120);
            expect("otp-only copies code", get_clipboard() == c.code, true);
            expect("otp-only popup closes", wait_gone(h, 2500), true);
        }
    }

    pm.shutdown();
    ui_fonts_clear();
    Gdiplus::GdiplusShutdown(tok);
    printf("%s (%d failures)\n", fail ? "FAILED" : "ALL PASS", fail);
    return fail;
}
