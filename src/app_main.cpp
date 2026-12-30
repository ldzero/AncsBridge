// AncsBridge entry point: single instance, hidden message host, tray, link glue, message loop.
#include "app.h"
#include "autostart.h"
#include "otp.h"
#include "tray.h"
#include "ui_theme.h"
#include "version.h"
#include "widgets.h"
#include "winrt_base.h"
#include <shellapi.h>
#include <psapi.h>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {
enum : UINT_PTR { TRAY_RETRY_TIMER = 3 };
const UINT kTaskbarCreatedMsg = RegisterWindowMessageW(L"TaskbarCreated");
ULONGLONG g_trayRetryUntil = 0;
} // namespace

AppContext& app() {
    static AppContext ctx;
    return ctx;
}

std::wstring exe_path() {
    wchar_t buf[MAX_PATH * 2] = {};
    DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH * 2);
    return std::wstring(buf, n);
}

// Write UTF-8 text to the Windows clipboard (used for automatic OTP copy).
static bool copy_text_to_clipboard(const std::string& utf8) {
    std::wstring w = utf8_to_wstr(utf8);
    if (!OpenClipboard(nullptr)) return false;
    EmptyClipboard();
    SIZE_T bytes = (w.size() + 1) * sizeof(wchar_t);
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, bytes);
    bool ok = false;
    if (h) {
        void* dst = GlobalLock(h);
        if (dst) {
            memcpy(dst, w.c_str(), bytes);
            GlobalUnlock(h);
            if (SetClipboardData(CF_UNICODETEXT, h)) {
                ok = true;
                h = nullptr; // clipboard now owns the memory
            }
        }
        if (h) GlobalFree(h);
    }
    CloseClipboard();
    return ok;
}

void app_save_config() {
    Config& c = app().cfg;
    c.normalize();
    if (!c.save(config_path())) {
        log_line("CFG", "保存配置失败：" + config_file_utf8());
    }
}

void app_apply_theme() {
    const std::string& t = app().cfg.theme;
    refresh_theme(t == "light" ? 0 : (t == "dark" ? 1 : -1));
    // existing popups were rendered with the old palette: drop them
    app().popups.dismiss_all(false);
    settings_notify_theme();
}

void app_link_start() {
    if (app().linkStarted) return;
    app().link.set_options(app().cfg.reconnectDelaySec * 1000, app().cfg.autoReconnect);
    app().link.start(
        [](LinkState s, const std::string& detail) {
            HWND h = app().hostWnd;
            if (h) PostMessageW(h, WM_APP_STATE, (WPARAM)s, (LPARAM)new std::string(detail));
        },
        [](const PhoneNotification& n) {
            HWND h = app().hostWnd;
            if (h) PostMessageW(h, WM_APP_NOTIFY, 0, (LPARAM)new PhoneNotification(n));
        });
    app().linkStarted = true;
}

void app_link_stop() {
    if (!app().linkStarted) return;
    // Non-blocking: never join the BLE thread from the UI message loop.
    app().link.request_stop();
    app().linkStarted = false;
}

void app_link_restart() {
    if (!app().linkStarted) {
        app_link_start();
        return;
    }
    // Non-blocking: the supervisor thread finishes teardown and starts a fresh round.
    app().link.request_restart();
}

bool app_get_autostart() {
    return autostart_is_enabled();
}

void app_set_autostart(bool on) {
    if (on) {
        autostart_enable(exe_path(), L"--autostart");
    } else {
        autostart_disable();
    }
}

void app_refresh_status_ui() {
    settings_notify_state();
}

namespace {

const wchar_t* kHostClass = L"AncsBridgeHost";

void handle_notify(PhoneNotification n) {
    AppStatus& st = app().status;
    st.total++;
    st.lastNotifyTick = GetTickCount64();
    FilterResult fr = app().filter.check(app().cfg, n);
    if (!fr.accept) {
        st.filtered++;
        log_line("FILTER", fmt("已过滤 uid=%u app=%s：%s", n.uid, n.app.c_str(), fr.reason.c_str()));
        app_refresh_status_ui();
        return;
    }
    st.shown++;
    // OTP detection over the same text the popup shows (title/subtitle/message).
    std::string otpText = n.title;
    if (!n.subtitle.empty()) { if (!otpText.empty()) otpText += "\n"; otpText += n.subtitle; }
    if (!n.message.empty()) { if (!otpText.empty()) otpText += "\n"; otpText += n.message; }
    std::string code = app().cfg.otpEnabled ? extract_otp(otpText) : std::string();
    if (!code.empty() && app().cfg.otpAutoCopy) {
        bool copied = copy_text_to_clipboard(code);
        log_line("OTP", fmt("自动复制验证码 %s（%s）", code.c_str(), copied ? "成功" : "剪贴板写入失败"));
    }

    PopupContent pc;
    pc.appId = n.app;
    pc.appName = app().cfg.popupShowApp ? friendly_app_name(n.app) : "";
    std::string appName = friendly_app_name(n.app);
    pc.code = code;
    // One-click copy payload: the popup body only (subtitle / message), without the title line.
    pc.copyText = build_popup_copy_text(n.title, n.subtitle, n.message);
    if (!n.title.empty()) {
        pc.title = n.title;
        std::string body;
        if (!n.subtitle.empty()) body = n.subtitle;
        if (!n.message.empty()) {
            if (!body.empty()) body += "\n";
            body += n.message;
        }
        pc.body = body;
    } else if (!n.subtitle.empty()) {
        pc.title = n.subtitle;
        pc.body = n.message;
    } else {
        pc.title = appName;
        pc.body = n.message;
    }
    app().popups.show(pc, app().cfg);
    log_line("UI", fmt("弹出通知 uid=%u app=%s", n.uid, n.app.c_str()));
    app_refresh_status_ui();
}

namespace {

LONG WINAPI crash_filter(EXCEPTION_POINTERS* ep) {
    // Best-effort crash report: exception code + faulting address + stack trace (module-relative).
    char mod[MAX_PATH * 2];
    DWORD n = GetModuleFileNameA(nullptr, mod, MAX_PATH * 2);
    char* slash = strrchr(mod, '\\');
    if (slash) *slash = 0;
    HMODULE base = GetModuleHandleW(nullptr);
    HMODULE mods[256];
    DWORD mb = sizeof(mods);
    DWORD modCount = 0;
    {
        typedef BOOL(WINAPI * Fn)(HANDLE, HMODULE*, DWORD, LPDWORD);
        if (HMODULE k32 = GetModuleHandleW(L"kernel32.dll"))
            if (auto f = (Fn)(void*)GetProcAddress(k32, "K32EnumProcessModules"))
                if (f(GetCurrentProcess(), mods, mb, &modCount)) modCount /= sizeof(HMODULE);
    }
    static char dump[16384];
    int pos = 0;
    auto add = [&](const char* fmt, ...) {
        va_list ap;
        va_start(ap, fmt);
        int r = vsnprintf(dump + pos, sizeof(dump) - (size_t)pos, fmt, ap);
        va_end(ap);
        if (r > 0 && pos + r < (int)sizeof(dump)) pos += r;
    };
    DWORD code = ep && ep->ExceptionRecord ? ep->ExceptionRecord->ExceptionCode : 0;
    void* addr = ep && ep->ExceptionRecord ? ep->ExceptionRecord->ExceptionAddress : nullptr;
    add("未处理异常 code=0x%08lX addr=%p offset=+0x%llX 模块=%s", (unsigned long)code, addr,
        (unsigned long long)((char*)addr - (char*)base), mod);
    if (ep && ep->ContextRecord) {
        add(" rip=%p rsp=%p rbp=%p", (void*)ep->ContextRecord->Rip, (void*)ep->ContextRecord->Rsp,
            (void*)ep->ContextRecord->Rbp);
    }
    void* frames[64];
    USHORT cnt = RtlCaptureStackBackTrace(0, 64, frames, nullptr);
    add("\n调用栈（相对模块基址）：");
    for (USHORT i = 0; i < cnt; i++) {
        add("\n  #%02u %p +0x%llX", i, frames[i], (unsigned long long)((char*)frames[i] - (char*)base));
    }
    if (ep && ep->ContextRecord && (ULONG_PTR)addr != (ULONG_PTR)ep->ContextRecord->Rip) {
        add("\n异常地址=%p rip=%p", addr, (void*)ep->ContextRecord->Rip);
    }
    // module where rip lives
    if (ep && ep->ContextRecord) {
        for (DWORD i = 0; i < modCount; i++) {
            char name[MAX_PATH];
            if (GetModuleFileNameA(mods[i], name, MAX_PATH) == 0) continue;
            HMODULE owner = nullptr;
            typedef BOOL(WINAPI * Fn2)(HANDLE, LPCVOID, LPMODULEINFO, DWORD);
            static Fn2 f2 = nullptr;
            if (!f2) {
                if (HMODULE k32 = GetModuleHandleW(L"kernel32.dll"))
                    f2 = (Fn2)(void*)GetProcAddress(k32, "K32GetModuleInformation");
            }
            MODULEINFO mi{};
            if (!f2 || !f2(GetCurrentProcess(), mods[i], &mi, sizeof(mi))) break;
            char* p = (char*)mi.lpBaseOfDll;
            if ((char*)ep->ContextRecord->Rip >= p && (char*)ep->ContextRecord->Rip < p + mi.SizeOfImage) {
                add("\nrip 位于模块：%s +0x%llX", name,
                    (unsigned long long)((char*)ep->ContextRecord->Rip - p));
                break;
            }
        }
        // also module for exception address
        for (DWORD i = 0; i < modCount; i++) {
            char name[MAX_PATH];
            if (GetModuleFileNameA(mods[i], name, MAX_PATH) == 0) continue;
            MODULEINFO mi{};
            typedef BOOL(WINAPI * Fn2)(HANDLE, LPCVOID, LPMODULEINFO, DWORD);
            static Fn2 f2 = nullptr;
            if (!f2) {
                if (HMODULE k32 = GetModuleHandleW(L"kernel32.dll"))
                    f2 = (Fn2)(void*)GetProcAddress(k32, "K32GetModuleInformation");
            }
            if (!f2 || !f2(GetCurrentProcess(), mods[i], &mi, sizeof(mi))) break;
            char* p = (char*)mi.lpBaseOfDll;
            if ((char*)addr >= p && (char*)addr < p + mi.SizeOfImage) {
                add("\n异常地址位于模块：%s +0x%llX", name,
                    (unsigned long long)((char*)addr - p));
                break;
            }
        }
    }
    log_line("CRASH", dump);
    // Show a message box so the user can report it instead of vanishing silently.
    {
        wchar_t buf[512];
        _snwprintf(buf, 512, L"AncsBridge 遇到未处理的异常（0x%08lX），已记录到日志。\n程序将退出。", (unsigned long)code);
        MessageBoxW(nullptr, buf, L"AncsBridge", MB_OK | MB_ICONERROR);
    }
    return EXCEPTION_EXECUTE_HANDLER;
}

} // namespace

LRESULT CALLBACK host_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    // Explorer broadcasts this after the taskbar/tray is (re)created. Autostart can beat Explorer
    // by a couple of seconds, so the initial NIM_ADD may fail; re-register whenever it appears.
    if (msg == kTaskbarCreatedMsg) {
        if (!tray_ensure()) {
            g_trayRetryUntil = GetTickCount64() + 60000;
            SetTimer(hwnd, TRAY_RETRY_TIMER, 2000, nullptr);
        }
        return 0;
    }
    switch (msg) {
        case WM_TIMER:
            if (wp == TRAY_RETRY_TIMER) {
                if (tray_ensure() || GetTickCount64() > g_trayRetryUntil) {
                    KillTimer(hwnd, TRAY_RETRY_TIMER);
                    if (!tray_ready()) log_line("TRAY", "托盘图标注册最终失败，请重启资源管理器或重启程序");
                }
                return 0;
            }
            break;
        case WM_APP_TRAY: {
            UINT ev = (UINT)lp;
            if (ev == WM_LBUTTONUP || ev == WM_LBUTTONDBLCLK) {
                settings_open();
            } else if (ev == WM_RBUTTONUP || ev == WM_CONTEXTMENU) {
                tray_show_menu(hwnd);
            }
            return 0;
        }
        case WM_APP_STATE: {
            std::string* detail = (std::string*)lp;
            AppStatus& st = app().status;
            LinkState ns = (LinkState)wp;
            st.state = ns;
            if (detail) {
                st.detail = *detail;
                if (ns == LinkState::Connecting && !detail->empty()) st.deviceName = *detail;
                delete detail;
            } else {
                st.detail.clear();
            }
            if (ns == LinkState::WaitingForDevice || ns == LinkState::Stopped) st.deviceName.clear();
            tray_update();
            app_refresh_status_ui();
            return 0;
        }
        case WM_APP_NOTIFY: {
            PhoneNotification* np = (PhoneNotification*)lp;
            if (np) {
                PhoneNotification n = *np;
                delete np;
                handle_notify(std::move(n));
            }
            return 0;
        }
        case WM_APP_SHOW_SETTINGS:
            settings_open();
            return 0;
        case WM_COMMAND: {
            UINT id = LOWORD(wp);
            switch (id) {
                case IDM_TRAY_OPEN:
                    settings_open();
                    break;
                case IDM_TRAY_TOGGLE_POPUP:
                    app().cfg.popupEnabled = !app().cfg.popupEnabled;
                    app_save_config();
                    settings_sync_from_config();
                    app_refresh_status_ui();
                    break;
                case IDM_TRAY_RECONNECT:
                    app_link_restart();
                    app_refresh_status_ui();
                    break;
                case IDM_TRAY_EXIT:
                    DestroyWindow(hwnd);
                    break;
            }
            return 0;
        }
        case WM_DESTROY:
            KillTimer(hwnd, TRAY_RETRY_TIMER);
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int) {
    SetUnhandledExceptionFilter(crash_filter);
    // per-monitor v2 DPI awareness (dynamic so it also loads on older Win10)
    if (HMODULE u32 = GetModuleHandleW(L"user32.dll")) {
        typedef BOOL(WINAPI * Fn)(HANDLE);
        auto f = (Fn)(void*)GetProcAddress(u32, "SetProcessDpiAwarenessContext");
        if (f) f((HANDLE)-4);
        else SetProcessDPIAware();
    }
    {
        HDC hdc = GetDC(nullptr);
        g_dpi = GetDeviceCaps(hdc, LOGPIXELSX);
        ReleaseDC(nullptr, hdc);
        // The settings window is laid out for 900x800 logical pixels. On small screens with high
        // display scaling, cap the effective scale so the window always fits inside the work area.
        RECT work{};
        if (SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0)) {
            int workW = work.right - work.left, workH = work.bottom - work.top;
            int byW = (workW - 24) * 96 / 900;
            int byH = (workH - 24) * 96 / 800;
            if (g_dpi > byW) g_dpi = byW;
            if (g_dpi > byH) g_dpi = byH;
            if (g_dpi < 72) g_dpi = 72;
        }
    }

    Gdiplus::GdiplusStartupInput gsi;
    ULONG_PTR gdiTok = 0;
    Gdiplus::GdiplusStartup(&gdiTok, &gsi, nullptr);

    HANDLE mtx = CreateMutexW(nullptr, TRUE, L"Local\\AncsBridge.SingleInstance");
    if (mtx && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existing = FindWindowW(kHostClass, nullptr);
        if (existing) PostMessageW(existing, WM_APP_SHOW_SETTINGS, 0, 0);
        Gdiplus::GdiplusShutdown(gdiTok);
        return 0;
    }

    // Launched by the Task Scheduler logon task: raise CPU priority so the BLE link is ready early.
    bool launchedByAutostart = false;
    {
        int argc = 0;
        if (LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc)) {
            for (int i = 1; i < argc; i++) {
                if (wcscmp(argv[i], L"--autostart") == 0) launchedByAutostart = true;
            }
            LocalFree(argv);
        }
    }
    if (launchedByAutostart) {
        SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS);
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    }

    AppContext& a = app();
    a.hInst = hInst;

    // load config (create default file on first run)
    std::string cfgErr;
    if (!a.cfg.load(config_path(), &cfgErr)) {
        if (!cfgErr.empty()) log_line("CFG", "配置读取失败，使用默认值：" + cfgErr);
        a.cfg.normalize();
        a.cfg.save(config_path());
    } else {
        a.cfg.normalize();
    }
    refresh_theme(a.cfg.theme == "light" ? 0 : (a.cfg.theme == "dark" ? 1 : -1));

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = host_proc;
    wc.hInstance = hInst;
    wc.lpszClassName = kHostClass;
    RegisterClassExW(&wc);
    a.hostWnd = CreateWindowExW(0, kHostClass, L"AncsBridgeHost", WS_OVERLAPPED, 0, 0, 0, 0, nullptr, nullptr, hInst,
                                nullptr);

    widgets_register(hInst);
    a.popups.init(hInst);
    tray_init(a.hostWnd);
    // Belt-and-braces: even if TaskbarCreated is missed, retry for up to 60 s after startup.
    if (!tray_ready()) {
        g_trayRetryUntil = GetTickCount64() + 60000;
        SetTimer(a.hostWnd, TRAY_RETRY_TIMER, 2000, nullptr);
    }

    if (a.cfg.autoStart) app_set_autostart(true);

    log_line("APP", fmt("AncsBridge v" ANCSBRIDGE_VERSION " 启动（DPI=%d，主题=%s）", g_dpi,
                        g_ui.dark ? "dark" : "light"));
    if (launchedByAutostart) log_line("APP", "开机自启启动：进程优先级已提升为 ABOVE_NORMAL");
    app_link_start();

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    // cleanup (order matters: GDI+ objects before GdiplusShutdown)
    app().link.shutdown();
    settings_close();
    tray_remove();
    a.popups.shutdown();
    ui_fonts_clear();
    Gdiplus::GdiplusShutdown(gdiTok);
    if (mtx) CloseHandle(mtx);
    return 0;
}
