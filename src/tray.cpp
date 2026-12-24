#include "tray.h"
#include "app.h"
#include "ui_theme.h"
#include "util.h"
#include "winrt_base.h"
#include <shellapi.h>
#include <algorithm>
#include <cmath>

namespace {

NOTIFYICONDATAW g_nid{};
bool g_added = false;
bool g_lastAddFailed = false;
HICON g_icon = nullptr;
HWND g_host = nullptr;

// Draw the app icon: blue rounded square + white bell + red badge.
HICON make_app_icon(int size) {
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = size;
    bi.bmiHeader.biHeight = -size;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP dib = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!dib || !bits) return nullptr;
    memset(bits, 0, (size_t)size * size * 4);

    {
        Gdiplus::Bitmap bmp(size, size, size * 4, PixelFormat32bppPARGB, (BYTE*)bits);
        Gdiplus::Graphics g(&bmp);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
        g.Clear(Gdiplus::Color(0, 0, 0, 0));
        float s = (float)size;
        float inset = s * 0.05f;
        Gdiplus::RectF rc(inset, inset, s - 2 * inset, s - 2 * inset);
        Gdiplus::GraphicsPath* path = make_round_rect(rc, s * 0.24f);
        Gdiplus::LinearGradientBrush bg(Gdiplus::PointF(0, 0), Gdiplus::PointF(s, s), Gdiplus::Color(255, 88, 152, 255),
                                        Gdiplus::Color(255, 33, 86, 222));
        g.FillPath(&bg, path);
        delete path;

        float cx = s * 0.5f;
        Gdiplus::SolidBrush white(Gdiplus::Color(255, 255, 255, 255));
        Gdiplus::GraphicsPath bell;
        float lx = cx - s * 0.23f, rx = cx + s * 0.23f;
        float topY = s * 0.22f, midY = s * 0.43f, botY = s * 0.60f;
        bell.StartFigure();
        bell.AddLine(Gdiplus::PointF(lx, botY), Gdiplus::PointF(lx, midY));
        bell.AddBezier(Gdiplus::PointF(lx, midY), Gdiplus::PointF(lx, topY), Gdiplus::PointF(rx, topY),
                       Gdiplus::PointF(rx, midY));
        bell.AddLine(Gdiplus::PointF(rx, midY), Gdiplus::PointF(rx, botY));
        bell.AddLine(Gdiplus::PointF(rx, botY), Gdiplus::PointF(cx + s * 0.31f, s * 0.655f));
        bell.AddLine(Gdiplus::PointF(cx + s * 0.31f, s * 0.655f), Gdiplus::PointF(cx - s * 0.31f, s * 0.655f));
        bell.CloseFigure();
        g.FillPath(&white, &bell);
        // top nub + clapper
        g.FillEllipse(&white, cx - s * 0.055f, s * 0.175f, s * 0.11f, s * 0.09f);
        g.FillEllipse(&white, cx - s * 0.085f, s * 0.675f, s * 0.17f, s * 0.105f);

        // red badge
        Gdiplus::SolidBrush red(Gdiplus::Color(255, 255, 84, 84));
        g.FillEllipse(&red, s * 0.635f, s * 0.13f, s * 0.27f, s * 0.27f);
        Gdiplus::Pen redBorder(Gdiplus::Color(255, 47, 108, 240), s * 0.045f);
        g.DrawEllipse(&redBorder, s * 0.65f, s * 0.145f, s * 0.24f, s * 0.24f);
    }

    HBITMAP mask = CreateBitmap(size, size, 1, 1, nullptr);
    ICONINFO ii{};
    ii.fIcon = TRUE;
    ii.hbmMask = mask;
    ii.hbmColor = dib;
    HICON icon = CreateIconIndirect(&ii);
    DeleteObject(mask);
    DeleteObject(dib);
    return icon;
}

HICON app_icon(int size) {
    if (!g_icon) g_icon = make_app_icon(size);
    return g_icon;
}

} // namespace

HICON app_big_icon() {
    // 32px scaled for the settings window title bar / taskbar
    static HICON big = nullptr;
    if (!big) big = make_app_icon(MulDiv(48, g_dpi, 96));
    return big;
}

UINT tray_taskbar_created_msg() {
    static const UINT msg = RegisterWindowMessageW(L"TaskbarCreated");
    return msg;
}

bool tray_ready() { return g_added; }

bool tray_ensure() {
    if (!g_host) return false;
    if (g_added) {
        // After an Explorer restart the old icon no longer exists even though g_added is true.
        Shell_NotifyIconW(NIM_DELETE, &g_nid);
        g_added = false;
    }
    g_nid.hWnd = g_host;
    g_nid.uID = 1;
    g_nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    g_nid.uCallbackMessage = WM_APP_TRAY;
    g_nid.hIcon = g_icon;
    if (Shell_NotifyIconW(NIM_ADD, &g_nid) != FALSE) {
        g_added = true;
        if (g_lastAddFailed) {
            log_line("TRAY", "托盘图标已恢复注册");
            g_lastAddFailed = false;
        } else {
            log_line("TRAY", "托盘图标已注册");
        }
        tray_update();
        return true;
    }
    if (!g_lastAddFailed) {
        log_line("TRAY", "托盘图标注册失败（任务栏可能尚未就绪），等待自动重试 / TaskbarCreated");
        g_lastAddFailed = true;
    }
    return false;
}

void tray_init(HWND host) {
    HICON icon = make_app_icon(MulDiv(32, g_dpi, 96));
    if (!icon) icon = LoadIconW(nullptr, IDI_APPLICATION);
    g_icon = icon;
    g_host = host;
    g_nid = {};
    g_nid.cbSize = sizeof(g_nid);
    g_nid.hWnd = host;
    g_nid.uID = 1;
    wcscpy(g_nid.szTip, L"AncsBridge");
    tray_ensure();
}

void tray_update() {
    if (!g_added) return;
    AppStatus& st = app().status;
    std::wstring tip = L"AncsBridge · ";
    tip += link_state_name(st.state);
    if (st.state == LinkState::Subscribed && !st.deviceName.empty()) {
        tip += L"（" + utf8_to_wstr(st.deviceName) + L"）";
    } else if (!st.detail.empty() && st.state == LinkState::Error) {
        tip += L" · " + utf8_to_wstr(st.detail);
    }
    if (tip.size() > 120) tip.resize(120);
    wcscpy(g_nid.szTip, tip.c_str());
    Shell_NotifyIconW(NIM_MODIFY, &g_nid);
}

void tray_remove() {
    if (g_added) {
        Shell_NotifyIconW(NIM_DELETE, &g_nid);
        g_added = false;
    }
}

void tray_show_menu(HWND host) {
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, IDM_TRAY_OPEN, L"打开设置");
    SetMenuDefaultItem(m, IDM_TRAY_OPEN, FALSE);
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING | (app().cfg.popupEnabled ? MF_CHECKED : 0), IDM_TRAY_TOGGLE_POPUP, L"启用通知弹窗");
    AppendMenuW(m, MF_STRING, IDM_TRAY_RECONNECT, L"重新连接 iPhone");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, IDM_TRAY_EXIT, L"退出");
    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(host);
    int cmd = (int)TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, pt.x, pt.y, 0, host, nullptr);
    PostMessageW(host, WM_NULL, 0, 0); // dismiss the popup reliably on Windows 11
    DestroyMenu(m);
    if (cmd) PostMessageW(host, WM_COMMAND, (WPARAM)cmd, 0);
}
