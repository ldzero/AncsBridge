// Unit test: tray icon (re)registration, including the TaskbarCreated / autostart-before-Explorer path.
#include "../src/app.h"
#include "../src/tray.h"
#include "../src/ui_theme.h"
#include <gdiplus.h>
#include <windows.h>
#include <cstdio>
#include <cstdlib>

AppContext& app() {
    static AppContext* ctx = new AppContext(); // avoid linking AncsLink destructor in this test
    return *ctx;
}

const wchar_t* link_state_name(LinkState s) {
    return s == LinkState::Subscribed ? L"已连接" : L"等待连接";
}

namespace {

LRESULT CALLBACK host_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == tray_taskbar_created_msg()) {
        tray_ensure();
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void check(bool cond, const char* what) {
    if (!cond) {
        fprintf(stderr, "FAIL: %s\n", what);
        exit(1);
    }
    printf("ok: %s\n", what);
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int) {
    Gdiplus::GdiplusStartupInput gsi;
    ULONG_PTR gdiTok = 0;
    Gdiplus::GdiplusStartup(&gdiTok, &gsi, nullptr);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = host_proc;
    wc.hInstance = hInst;
    wc.lpszClassName = L"AncsBridgeTrayTest";
    check(RegisterClassExW(&wc) != 0, "register host window class");

    HWND host = CreateWindowExW(0, wc.lpszClassName, L"TrayTest", WS_OVERLAPPED, 0, 0, 0, 0,
                                nullptr, nullptr, hInst, nullptr);
    check(host != nullptr, "create hidden host window");

    UINT taskbarCreated = tray_taskbar_created_msg();
    check(taskbarCreated != 0, "TaskbarCreated message registered");

    tray_init(host);
    check(tray_ready(), "initial tray registration succeeded");

    // Simulate Explorer recreating the taskbar: the old icon is invalidated and must be re-added.
    check(tray_ensure(), "idempotent tray rebuild after TaskbarCreated");
    SendNotifyMessageW(HWND_BROADCAST, taskbarCreated, 0, 0);
    Sleep(100);
    check(tray_ready(), "tray stays registered after TaskbarCreated broadcast");

    tray_update();
    tray_remove();
    check(!tray_ready(), "tray removal clears state");
    DestroyWindow(host);
    UnregisterClassW(wc.lpszClassName, hInst);
    Gdiplus::GdiplusShutdown(gdiTok);
    printf("All tray tests passed.\n");
    return 0;
}
