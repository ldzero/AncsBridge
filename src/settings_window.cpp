// Custom-drawn settings window: sidebar navigation (连接 / 通知 / 通用) + card pages.
#include "app.h"
#include "ui_theme.h"
#include "widgets.h"
#include "tray.h"
#include "version.h"
#include "winrt_base.h"
#include <shellapi.h>
#include <windowsx.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

const wchar_t* kSettingsClass = L"AncsBridgeSettings";

enum Page { PAGE_CONN = 0, PAGE_NOTIFY = 1, PAGE_GENERAL = 2 };

enum CtrlId : int {
    IDC_AUTO_RECONNECT = 2001,
    IDC_BTN_RECONNECT,
    IDC_BTN_OPEN_DIR,
    IDC_BTN_RELOAD_CFG,
    IDC_POPUP_ENABLED,
    IDC_POPUP_SHOWAPP,
    IDC_POPUP_POS,
    IDC_OTP_ENABLED,
    IDC_OTP_AUTOCOPY,
    IDC_COPY_CONTENT,
    IDC_APP_MODE,
    IDC_KEYWORD_MODE,
    IDC_THEME,
    IDC_CLOSE_TRAY,
    IDC_AUTOSTART,
    IDC_BTN_OPEN_LOG,
    IDC_BTN_RESET,
    IDC_EDIT_RECONNECT_DELAY = 2101,
    IDC_EDIT_DURATION,
    IDC_EDIT_WIDTH,
    IDC_EDIT_MAXVIS,
    IDC_EDIT_APP_LIST,
    IDC_EDIT_KEYWORD_LIST,
    IDC_EDIT_DEDUP,
};

struct LabelItem {
    RECT r;
    std::wstring text;
    int px;
    bool bold;
    COLORREF color;
    int hAlign;
    int vAlign;
    unsigned opt;
};
struct CardItem {
    RECT r;
    std::wstring title;
};
struct EditItem {
    RECT r;
    int id;
    HWND hwnd;
    bool multiline;
};
struct WidgetRef {
    RECT r;
    HWND hwnd;
};

struct SettingsWin {
    HWND hwnd = nullptr;
    int page = PAGE_CONN;
    int W = 900, H = 800; // logical size
    std::vector<CardItem> cards;
    std::vector<LabelItem> labels;
    std::vector<EditItem> edits;
    std::vector<WidgetRef> widgets;
    std::vector<HWND> allControls;
    RECT navRects[3]{};
    RECT closeRect{}, minRect{};
    RECT statusCardRect{}, statusSideRect{};
    int hoverNav = -1;
    bool hoverClose = false, hoverMin = false;
    bool tracking = false;
    bool updating = false;
    HFONT editFont = nullptr;
    HBRUSH editBrush = nullptr;
    COLORREF editBrushColor = CLR_INVALID;

    HWND hAutoReconnect = nullptr, hPopupEnabled = nullptr, hPopupShowApp = nullptr;
    HWND hOtpEnabled = nullptr, hOtpAutoCopy = nullptr, hCopyContent = nullptr;
    HWND hSegPos = nullptr, hSegAppMode = nullptr, hSegKeywordMode = nullptr, hSegTheme = nullptr;
    HWND hCloseTray = nullptr, hAutoStart = nullptr;
    HWND hBtnReconnect = nullptr, hBtnOpenDir = nullptr, hBtnReload = nullptr, hBtnOpenLog = nullptr,
         hBtnReset = nullptr;
    HWND hEditDelay = nullptr, hEditDuration = nullptr, hEditWidth = nullptr, hEditMax = nullptr,
         hEditApps = nullptr, hEditKw = nullptr, hEditDedup = nullptr;
};

SettingsWin g_win;

// ---------------------------------------------------------------------------
// small helpers
// ---------------------------------------------------------------------------
std::wstring W(const std::string& s) { return utf8_to_wstr(s); }

HBRUSH brush_for(COLORREF c) {
    if (g_win.editBrushColor != c) {
        if (g_win.editBrush) DeleteObject(g_win.editBrush);
        g_win.editBrush = CreateSolidBrush(c);
        g_win.editBrushColor = c;
    }
    return g_win.editBrush;
}

COLORREF state_color(LinkState s) {
    switch (s) {
        case LinkState::Subscribed: return g_ui.dark ? RGB(52, 211, 153) : RGB(22, 163, 74);
        case LinkState::Error: return g_ui.danger;
        case LinkState::Stopped: return g_ui.textMuted;
        default: return g_ui.dark ? RGB(251, 191, 36) : RGB(245, 158, 11);
    }
}

std::wstring state_detail_default(LinkState s) {
    switch (s) {
        case LinkState::Starting: return L"正在启动蓝牙链路…";
        case LinkState::Advertising: return L"正在准备广播，等待 iPhone 连接…";
        case LinkState::WaitingForDevice: return L"正在广播，等待 iPhone 连接…";
        case LinkState::Connecting: return L"正在连接 iPhone…";
        case LinkState::Subscribing: return L"正在订阅 ANCS 通知…";
        case LinkState::Subscribed: return L"正在接收通知";
        case LinkState::Reconnecting: return L"连接中断，正在重连…";
        case LinkState::Error: return L"出现错误";
        case LinkState::Stopped: return L"已停止";
    }
    return L"";
}

std::wstring status_detail_text() {
    AppStatus& st = app().status;
    if (st.state == LinkState::Subscribed) {
        std::wstring dev = st.deviceName.empty() ? L"iPhone" : W(st.deviceName);
        return dev + L" · 正在接收通知";
    }
    if (!st.detail.empty()) return W(st.detail);
    return state_detail_default(st.state);
}

std::string format_seconds(int ms) {
    if (ms % 1000 == 0) return std::to_string(ms / 1000);
    char buf[32];
    snprintf(buf, sizeof(buf), "%.1f", ms / 1000.0);
    return buf;
}

std::string get_edit_utf8(HWND h) {
    int n = GetWindowTextLengthW(h);
    if (n <= 0) return "";
    std::wstring s((size_t)n + 1, L'\0');
    int got = GetWindowTextW(h, &s[0], n + 1);
    s.resize(got > 0 ? (size_t)got : 0);
    return wstr_to_utf8(s);
}

// ---------------------------------------------------------------------------
// controls creation / value sync
// ---------------------------------------------------------------------------
HWND create_edit(HWND parent, int id, bool multiline) {
    DWORD style = WS_CHILD | ES_LEFT | (multiline ? (ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN | WS_VSCROLL)
                                                   : ES_AUTOHSCROLL);
    HWND h = CreateWindowExW(0, L"EDIT", L"", style, 0, 0, 10, 10, parent, (HMENU)(INT_PTR)id, app().hInst, nullptr);
    if (h) {
        SendMessageW(h, WM_SETFONT, (WPARAM)g_win.editFont, TRUE);
        SendMessageW(h, EM_SETLIMITTEXT, (WPARAM)8192, 0);
        SendMessageW(h, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(S(8), S(8)));
    }
    return h;
}

void create_controls(HWND hwnd) {
    SettingsWin& w = g_win;
    LOGBRUSH lb{};
    (void)lb;
    w.editFont = CreateFontW(-S(13), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                             CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
                             L"Microsoft YaHei UI");

    w.hAutoReconnect = widget_toggle(hwnd, IDC_AUTO_RECONNECT, false, 0, 0, 10, 10);
    w.hPopupEnabled = widget_toggle(hwnd, IDC_POPUP_ENABLED, false, 0, 0, 10, 10);
    w.hPopupShowApp = widget_toggle(hwnd, IDC_POPUP_SHOWAPP, false, 0, 0, 10, 10);
    w.hOtpEnabled = widget_toggle(hwnd, IDC_OTP_ENABLED, false, 0, 0, 10, 10);
    w.hOtpAutoCopy = widget_toggle(hwnd, IDC_OTP_AUTOCOPY, false, 0, 0, 10, 10);
    w.hCopyContent = widget_toggle(hwnd, IDC_COPY_CONTENT, false, 0, 0, 10, 10);
    w.hCloseTray = widget_toggle(hwnd, IDC_CLOSE_TRAY, false, 0, 0, 10, 10);
    w.hAutoStart = widget_toggle(hwnd, IDC_AUTOSTART, false, 0, 0, 10, 10);

    w.hSegPos = widget_segmented(hwnd, IDC_POPUP_POS, {L"右下", L"左下", L"右上", L"左上"}, 0, 0, 0, 10, 10);
    w.hSegAppMode = widget_segmented(hwnd, IDC_APP_MODE, {L"关闭", L"黑名单", L"白名单"}, 0, 0, 0, 10, 10);
    w.hSegKeywordMode = widget_segmented(hwnd, IDC_KEYWORD_MODE, {L"关闭", L"仅显示命中", L"隐藏命中"}, 0, 0, 0, 10, 10);
    w.hSegTheme = widget_segmented(hwnd, IDC_THEME, {L"跟随系统", L"浅色", L"深色"}, 0, 0, 0, 10, 10);

    w.hBtnReconnect = widget_button(hwnd, IDC_BTN_RECONNECT, L"重新连接", false, 0, 0, 10, 10);
    w.hBtnOpenDir = widget_button(hwnd, IDC_BTN_OPEN_DIR, L"打开数据目录", false, 0, 0, 10, 10);
    w.hBtnReload = widget_button(hwnd, IDC_BTN_RELOAD_CFG, L"重新加载配置", false, 0, 0, 10, 10);
    w.hBtnOpenLog = widget_button(hwnd, IDC_BTN_OPEN_LOG, L"打开日志文件", false, 0, 0, 10, 10);
    w.hBtnReset = widget_button(hwnd, IDC_BTN_RESET, L"恢复默认设置", false, 0, 0, 10, 10);

    w.hEditDelay = create_edit(hwnd, IDC_EDIT_RECONNECT_DELAY, false);
    w.hEditDuration = create_edit(hwnd, IDC_EDIT_DURATION, false);
    w.hEditWidth = create_edit(hwnd, IDC_EDIT_WIDTH, false);
    w.hEditMax = create_edit(hwnd, IDC_EDIT_MAXVIS, false);
    w.hEditApps = create_edit(hwnd, IDC_EDIT_APP_LIST, true);
    w.hEditKw = create_edit(hwnd, IDC_EDIT_KEYWORD_LIST, true);
    w.hEditDedup = create_edit(hwnd, IDC_EDIT_DEDUP, false);

    w.allControls = {w.hAutoReconnect, w.hPopupEnabled, w.hPopupShowApp, w.hOtpEnabled, w.hOtpAutoCopy, w.hCopyContent,
                     w.hCloseTray, w.hAutoStart,
                     w.hSegPos, w.hSegAppMode, w.hSegKeywordMode, w.hSegTheme,
                     w.hBtnReconnect, w.hBtnOpenDir, w.hBtnReload, w.hBtnOpenLog, w.hBtnReset,
                     w.hEditDelay, w.hEditDuration, w.hEditWidth, w.hEditMax, w.hEditApps, w.hEditKw, w.hEditDedup};
}

int pos_to_index(const std::string& pos) {
    if (pos == "bottom-left") return 1;
    if (pos == "top-right") return 2;
    if (pos == "top-left") return 3;
    return 0;
}
std::string index_to_pos(int i) {
    switch (i) {
        case 1: return "bottom-left";
        case 2: return "top-right";
        case 3: return "top-left";
        default: return "bottom-right";
    }
}
int tri_index(const std::string& v) { return v == "blacklist" || v == "include" ? 1 : (v == "whitelist" || v == "exclude" ? 2 : 0); }

void sync_single_edit(int id) {
    SettingsWin& w = g_win;
    const Config& c = app().cfg;
    w.updating = true;
    switch (id) {
        case IDC_EDIT_RECONNECT_DELAY: SetWindowTextW(w.hEditDelay, std::to_wstring(c.reconnectDelaySec).c_str()); break;
        case IDC_EDIT_DURATION: SetWindowTextW(w.hEditDuration, W(format_seconds(c.popupDurationMs)).c_str()); break;
        case IDC_EDIT_WIDTH: SetWindowTextW(w.hEditWidth, std::to_wstring(c.popupWidth).c_str()); break;
        case IDC_EDIT_MAXVIS: SetWindowTextW(w.hEditMax, std::to_wstring(c.popupMaxVisible).c_str()); break;
        case IDC_EDIT_DEDUP: SetWindowTextW(w.hEditDedup, std::to_wstring(c.dedupSec).c_str()); break;
        case IDC_EDIT_APP_LIST: SetWindowTextW(w.hEditApps, W(join_lines(c.appFilterList)).c_str()); break;
        case IDC_EDIT_KEYWORD_LIST: SetWindowTextW(w.hEditKw, W(join_lines(c.keywordList)).c_str()); break;
    }
    w.updating = false;
}

void sync_all_controls() {
    SettingsWin& w = g_win;
    const Config& c = app().cfg;
    w.updating = true;
    widget_toggle_set(w.hAutoReconnect, c.autoReconnect);
    widget_toggle_set(w.hPopupEnabled, c.popupEnabled);
    widget_toggle_set(w.hPopupShowApp, c.popupShowApp);
    widget_toggle_set(w.hOtpEnabled, c.otpEnabled);
    widget_toggle_set(w.hOtpAutoCopy, c.otpAutoCopy);
    widget_toggle_set(w.hCopyContent, c.copyContentEnabled);
    widget_toggle_set(w.hCloseTray, c.closeToTray);
    widget_toggle_set(w.hAutoStart, c.autoStart);
    widget_segmented_set(w.hSegPos, pos_to_index(c.popupPosition));
    widget_segmented_set(w.hSegAppMode, tri_index(c.appFilterMode));
    widget_segmented_set(w.hSegKeywordMode, tri_index(c.keywordMode));
    widget_segmented_set(w.hSegTheme, c.theme == "light" ? 1 : (c.theme == "dark" ? 2 : 0));
    w.updating = false;
    sync_single_edit(IDC_EDIT_RECONNECT_DELAY);
    sync_single_edit(IDC_EDIT_DURATION);
    sync_single_edit(IDC_EDIT_WIDTH);
    sync_single_edit(IDC_EDIT_MAXVIS);
    sync_single_edit(IDC_EDIT_DEDUP);
    sync_single_edit(IDC_EDIT_APP_LIST);
    sync_single_edit(IDC_EDIT_KEYWORD_LIST);
}

// ---------------------------------------------------------------------------
// layout
// ---------------------------------------------------------------------------
void rebuild_layout() {
    SettingsWin& w = g_win;
    w.cards.clear();
    w.labels.clear();
    w.edits.clear();
    w.widgets.clear();

    auto R = [](int x, int y, int ww, int hh) -> RECT { return RECT{S(x), S(y), S(x + ww), S(y + hh)}; };

    for (int i = 0; i < 3; i++) w.navRects[i] = R(12, 92 + i * 46, 176, 40);
    w.statusSideRect = R(12, w.H - 12 - 58, 176, 58);
    w.closeRect = R(w.W - 44, 8, 32, 28);
    w.minRect = R(w.W - 84, 8, 32, 28);

    auto add_label = [&](int x, int y, int ww, int hh, const std::wstring& t, int px, bool bold, COLORREF col,
                         int ha = 0, unsigned opt = TEXT_SINGLE | TEXT_ELLIPSIS, int va = 0) {
        w.labels.push_back(LabelItem{R(x, y, ww, hh), t, px, bold, col, ha, va, opt});
    };
    auto add_card = [&](int x, int y, int ww, int hh, const std::wstring& title) {
        w.cards.push_back(CardItem{R(x, y, ww, hh), title});
        add_label(x + 20, y + 14, ww - 40, 18, title, 13, true, g_ui.textSecondary);
    };
    auto add_edit = [&](HWND h, int id, int x, int y, int ww, int hh, bool multiline) {
        w.edits.push_back(EditItem{R(x, y, ww, hh), id, h, multiline});
    };
    auto add_widget = [&](HWND h, int x, int y, int ww, int hh) {
        w.widgets.push_back(WidgetRef{R(x, y, ww, hh), h});
    };
    auto row_label = [&](int x, int rowY, const std::wstring& t) {
        add_label(x + 20, rowY, 320, 34, t, 13, false, g_ui.text, 0, TEXT_SINGLE | TEXT_ELLIPSIS, 1);
    };

    const int x = 224, cw = 648;

    if (w.page == PAGE_CONN) {
        w.statusCardRect = R(x, 88, cw, 108);
        add_widget(w.hBtnReconnect, x + cw - 20 - 100, 88 + 24, 100, 34);

        int y = 208;
        add_card(x, y, cw, 140, L"连接选项");
        add_label(x + 20, y + 42, 420, 24, L"自动重连", 13, false, g_ui.text, 0, TEXT_SINGLE);
        add_label(x + 20, y + 64, 420, 18, L"断线后自动重新广播并连接 iPhone", 11, false, g_ui.textMuted, 0,
                  TEXT_SINGLE | TEXT_ELLIPSIS);
        add_widget(w.hAutoReconnect, x + cw - 20 - 46, y + 44, 46, 28);
        add_label(x + 20, y + 104, 300, 24, L"重连间隔（秒）", 13, false, g_ui.text, 0, TEXT_SINGLE);
        add_edit(w.hEditDelay, IDC_EDIT_RECONNECT_DELAY, x + cw - 20 - 88, y + 100, 88, 32, false);

        y = 360;
        add_card(x, y, cw, 176, L"数据与配置");
        add_label(x + 20, y + 42, cw - 40, 20, W(config_file_utf8()), 12, false, g_ui.textSecondary, 0,
                  TEXT_SINGLE | TEXT_ELLIPSIS);
        add_widget(w.hBtnOpenDir, x + 20, y + 72, 120, 34);
        add_widget(w.hBtnReload, x + 152, y + 72, 120, 34);
        add_label(x + 20, y + 120, cw - 40, 40,
                  L"配置文件为 config.json：界面中的修改会立即生效并自动保存；手动编辑后点击「重新加载配置」即可生效。",
                  11, false, g_ui.textMuted, 0, TEXT_WRAP);
    } else if (w.page == PAGE_NOTIFY) {
        int y = 88;
        add_card(x, y, cw, 288, L"通知弹窗");
        int iy = y + 38;
        row_label(x, iy, L"显示通知弹窗");
        add_widget(w.hPopupEnabled, x + cw - 20 - 46, iy + 3, 46, 28);
        iy += 38;
        row_label(x, iy, L"停留时长（秒）");
        add_edit(w.hEditDuration, IDC_EDIT_DURATION, x + cw - 20 - 88, iy + 1, 88, 32, false);
        iy += 38;
        row_label(x, iy, L"弹窗宽度（像素）");
        add_edit(w.hEditWidth, IDC_EDIT_WIDTH, x + cw - 20 - 88, iy + 1, 88, 32, false);
        iy += 38;
        row_label(x, iy, L"同时最多显示（条）");
        add_edit(w.hEditMax, IDC_EDIT_MAXVIS, x + cw - 20 - 88, iy + 1, 88, 32, false);
        iy += 38;
        row_label(x, iy, L"显示应用名称");
        add_widget(w.hPopupShowApp, x + cw - 20 - 46, iy + 3, 46, 28);
        iy += 38;
        row_label(x, iy, L"弹出位置");
        add_widget(w.hSegPos, x + cw - 20 - 280, iy, 280, 34);
        iy += 44;

        y = 388;
        add_card(x, y, cw, 148, L"验证码与一键复制");
        iy = y + 38;
        row_label(x, iy, L"自动识别验证码并显示复制按钮");
        add_widget(w.hOtpEnabled, x + cw - 20 - 46, iy + 3, 46, 28);
        iy += 38;
        row_label(x, iy, L"收到验证码时自动复制到剪贴板");
        add_widget(w.hOtpAutoCopy, x + cw - 20 - 46, iy + 3, 46, 28);
        iy += 38;
        row_label(x, iy, L"其他通知也显示一键复制按钮");
        add_widget(w.hCopyContent, x + cw - 20 - 46, iy + 3, 46, 28);
        iy += 38;

        y = 544;
        add_card(x, y, cw, 250, L"过滤规则");
        iy = y + 36;
        row_label(x, iy, L"应用过滤 · 每行一个 App 标识");
        add_widget(w.hSegAppMode, x + cw - 20 - 280, iy, 280, 34);
        iy += 36;
        add_edit(w.hEditApps, IDC_EDIT_APP_LIST, x + 20, iy, cw - 40, 46, true);
        iy += 50;
        row_label(x, iy, L"关键词过滤 · 每行一个关键词");
        add_widget(w.hSegKeywordMode, x + cw - 20 - 320, iy, 320, 34);
        iy += 36;
        add_edit(w.hEditKw, IDC_EDIT_KEYWORD_LIST, x + 20, iy, cw - 40, 44, true);
        iy += 48;
        row_label(x, iy, L"去重间隔（秒）");
        add_edit(w.hEditDedup, IDC_EDIT_DEDUP, x + cw - 20 - 88, iy + 1, 88, 32, false);
        iy += 38;
    } else {
        int y = 88;
        add_card(x, y, cw, 92, L"外观");
        int iy = y + 38;
        row_label(x, iy, L"主题");
        add_widget(w.hSegTheme, x + cw - 20 - 240, iy, 240, 34);
        iy += 44;

        y = 194;
        add_card(x, y, cw, 156, L"行为");
        iy = y + 38;
        row_label(x, iy, L"关闭窗口时最小化到托盘");
        add_widget(w.hCloseTray, x + cw - 20 - 46, iy + 3, 46, 28);
        iy += 40;
        row_label(x, iy, L"开机自动启动");
        add_widget(w.hAutoStart, x + cw - 20 - 46, iy + 3, 46, 28);
        add_label(x + 20, y + 112, cw - 40, 34,
                  L"通过任务计划程序创建登录任务：登录即启动（不经过资源管理器启动项延迟），进程优先级高于普通启动项；不可用时自动回退注册表 Run。",
                  11, false, g_ui.textMuted, 0, TEXT_WRAP);

        y = 364;
        add_card(x, y, cw, 146, L"数据与关于");
        add_label(x + 20, y + 42, cw - 40, 20, W(config_file_utf8()), 12, false, g_ui.textSecondary, 0,
                  TEXT_SINGLE | TEXT_ELLIPSIS);
        add_widget(w.hBtnOpenLog, x + 20, y + 70, 124, 34);
        add_widget(w.hBtnOpenDir, x + 156, y + 70, 124, 34);
        add_widget(w.hBtnReset, x + 292, y + 70, 124, 34);
        add_label(x + 20, y + 116, cw - 40, 18,
                  L"AncsBridge v" ANCSBRIDGE_VERSION_W L" · 原生 Win32 + WinRT 实现 · 通知仅在本机处理，不会上传任何数据",
                  11, false, g_ui.textMuted, 0, TEXT_SINGLE | TEXT_ELLIPSIS);
    }

    // hide everything, then position + show the ones on this page
    for (HWND h : w.allControls) ShowWindow(h, SW_HIDE);
    for (auto& e : w.edits) {
        int insetX = S(10), insetY = e.multiline ? S(6) : S(7);
        MoveWindow(e.hwnd, e.r.left + insetX, e.r.top + insetY,
                   std::max(20L, (e.r.right - e.r.left) - 2 * insetX),
                   std::max(16L, (e.r.bottom - e.r.top) - 2 * insetY), TRUE);
        ShowWindow(e.hwnd, SW_SHOWNA);
    }
    for (auto& g : w.widgets) {
        MoveWindow(g.hwnd, g.r.left, g.r.top, g.r.right - g.r.left, g.r.bottom - g.r.top, TRUE);
        ShowWindow(g.hwnd, SW_SHOWNA);
    }
}

// ---------------------------------------------------------------------------
// painting
// ---------------------------------------------------------------------------
struct BufCanvas {
    HDC dc = nullptr;
    HDC mem = nullptr;
    HBITMAP bmp = nullptr;
    HBITMAP old = nullptr;
    int w = 0, h = 0;
    Gdiplus::Graphics* g = nullptr;
    BufCanvas(HDC target, int width, int height) : dc(target), w(width), h(height) {
        mem = CreateCompatibleDC(dc);
        bmp = CreateCompatibleBitmap(dc, std::max(1, w), std::max(1, h));
        old = (HBITMAP)SelectObject(mem, bmp);
        g = new Gdiplus::Graphics(mem);
        g->SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g->SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
        g->SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
    }
    ~BufCanvas() {
        delete g;
        SelectObject(mem, old);
        DeleteObject(bmp);
        DeleteDC(mem);
    }
    void blit() { BitBlt(dc, 0, 0, w, h, mem, 0, 0, SRCCOPY); }
};

void draw_nav_icon(Gdiplus::Graphics& g, int idx, float cx, float cy, COLORREF color) {
    Gdiplus::SolidBrush br(gc(color));
    Gdiplus::Pen pen(gc(color), (Gdiplus::REAL)std::max(1.0f, (float)S(2) * 0.8f));
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    if (idx == 0) {
        // wifi / signal arcs
        for (float rr : {(float)S(8), (float)S(4.5f)}) {
            g.DrawArc(&pen, cx - rr, cy + S(5) - rr, rr * 2, rr * 2, 205.0f, 130.0f);
        }
        g.FillEllipse(&br, (Gdiplus::REAL)(cx - S(1.6f)), (Gdiplus::REAL)(cy + S(5) - S(1.6f)), (Gdiplus::REAL)S(3.2f), (Gdiplus::REAL)S(3.2f));
    } else if (idx == 1) {
        // bell
        Gdiplus::GraphicsPath bell;
        float lx = cx - S(6.5f), rx = cx + S(6.5f);
        bell.StartFigure();
        bell.AddLine(Gdiplus::PointF(lx, cy + S(4)), Gdiplus::PointF(lx, cy - S(1)));
        bell.AddBezier(Gdiplus::PointF(lx, cy - S(1)), Gdiplus::PointF(lx, cy - S(8)), Gdiplus::PointF(rx, cy - S(8)),
                       Gdiplus::PointF(rx, cy - S(1)));
        bell.AddLine(Gdiplus::PointF(rx, cy - S(1)), Gdiplus::PointF(rx, cy + S(4)));
        bell.AddLine(Gdiplus::PointF(rx, cy + S(4)), Gdiplus::PointF(cx + S(8.5f), cy + S(5.5f)));
        bell.AddLine(Gdiplus::PointF(cx + S(8.5f), cy + S(5.5f)), Gdiplus::PointF(cx - S(8.5f), cy + S(5.5f)));
        bell.CloseFigure();
        g.FillPath(&br, &bell);
        g.FillEllipse(&br, (Gdiplus::REAL)(cx - S(2.2f)), (Gdiplus::REAL)(cy + S(6.2f)), (Gdiplus::REAL)S(4.4f), (Gdiplus::REAL)S(2.8f));
    } else {
        // sliders
        for (int i = 0; i < 3; i++) {
            float yy = cy + (i - 1) * S(5);
            g.DrawLine(&pen, cx - S(8), yy, cx + S(8), yy);
            float kx = cx + (i == 0 ? -S(3) : (i == 1 ? S(4) : -S(1)));
            Gdiplus::SolidBrush bg(gc(g_ui.sidebarActive));
            g.FillEllipse(&bg, (Gdiplus::REAL)(kx - S(3)), (Gdiplus::REAL)(yy - S(3)), (Gdiplus::REAL)S(6), (Gdiplus::REAL)S(6));
            g.FillEllipse(&br, (Gdiplus::REAL)(kx - S(2.2f)), (Gdiplus::REAL)(yy - S(2.2f)), (Gdiplus::REAL)S(4.4f), (Gdiplus::REAL)S(4.4f));
        }
    }
}

void paint_settings(HWND hwnd, HDC hdc) {
    SettingsWin& w = g_win;
    RECT rc;
    GetClientRect(hwnd, &rc);
    int cw = rc.right, ch = rc.bottom;
    if (cw <= 0 || ch <= 0) return;

    BufCanvas mc(hdc, cw, ch);
    Gdiplus::Graphics& g = *mc.g;
    g.Clear(gc(g_ui.windowBg));

    // ---- sidebar ----
    int sideW = S(200);
    {
        Gdiplus::SolidBrush sb(gc(g_ui.sidebarBg));
        g.FillRectangle(&sb, 0, 0, sideW, ch);
        Gdiplus::Pen div(gc(g_ui.cardBorder), 1.0f);
        g.DrawLine(&div, sideW - 1, 0, sideW - 1, ch);
    }
    draw_text(g, L"AncsBridge", rectf(S(22), S(20), S(160), S(26)), S(17), true, g_ui.text, 0, 0, TEXT_SINGLE);
    draw_text(g, L"iPhone 通知桥接", rectf(S(22), S(46), S(160), S(18)), S(11), false, g_ui.textMuted, 0, 0, TEXT_SINGLE);

    static const wchar_t* kNav[3] = {L"连接", L"通知", L"通用"};
    for (int i = 0; i < 3; i++) {
        RECT r = w.navRects[i];
        Gdiplus::RectF rf((Gdiplus::REAL)r.left, (Gdiplus::REAL)r.top, (Gdiplus::REAL)(r.right - r.left),
                          (Gdiplus::REAL)(r.bottom - r.top));
        if (i == w.page) {
            fill_round(g, rf, S(10), gc(g_ui.sidebarActive));
            stroke_round(g, rf, S(10), gc(g_ui.cardBorder, g_ui.dark ? 140 : 200));
        } else if (i == w.hoverNav) {
            fill_round(g, rf, S(10), gc(g_ui.sidebarHover));
        }
        COLORREF ic = i == w.page ? g_ui.accent : g_ui.textSecondary;
        float cx = (float)(r.left + S(24));
        float cy = (float)(r.top + (r.bottom - r.top) / 2);
        draw_nav_icon(g, i, cx, cy, ic);
        COLORREF tc = i == w.page ? g_ui.sidebarActiveText : g_ui.textSecondary;
        draw_text(g, kNav[i], rectf(r.left + S(46), r.top, r.right - r.left - S(54), r.bottom - r.top), S(14),
                  i == w.page, tc, 0, 1, TEXT_SINGLE);
    }

    // sidebar status card
    {
        RECT r = w.statusSideRect;
        Gdiplus::RectF rf((Gdiplus::REAL)r.left, (Gdiplus::REAL)r.top, (Gdiplus::REAL)(r.right - r.left),
                          (Gdiplus::REAL)(r.bottom - r.top));
        fill_round(g, rf, S(10), gc(g_ui.cardBg));
        stroke_round(g, rf, S(10), gc(g_ui.cardBorder));
        AppStatus& st = app().status;
        Gdiplus::SolidBrush dot(gc(state_color(st.state)));
        g.FillEllipse(&dot, (Gdiplus::REAL)(r.left + S(14)), (Gdiplus::REAL)(r.top + S(14)), (Gdiplus::REAL)S(8),
                      (Gdiplus::REAL)S(8));
        draw_text(g, link_state_name(st.state), rectf(r.left + S(28), r.top + S(8), r.right - r.left - S(36), S(20)),
                  S(13), true, g_ui.text, 0, 1, TEXT_SINGLE | TEXT_ELLIPSIS);
        std::wstring line2;
        if (st.state == LinkState::Subscribed) line2 = st.deviceName.empty() ? L"iPhone" : W(st.deviceName);
        else if (!st.detail.empty()) line2 = W(st.detail);
        else line2 = state_detail_default(st.state);
        draw_text(g, line2, rectf(r.left + S(12), r.top + S(32), r.right - r.left - S(24), S(18)), S(11), false,
                  g_ui.textMuted, 0, 1, TEXT_SINGLE | TEXT_ELLIPSIS);
    }

    // ---- title bar buttons (close / minimize) ----
    {
        auto draw_btn_bg = [&](RECT r, bool hover) {
            if (hover) {
                float rad = (float)(r.bottom - r.top) / 2.0f;
                fill_round(g, rectf((int)((r.left + r.right) / 2 - rad), r.top, (int)(rad * 2), r.bottom - r.top), rad,
                           gc(g_ui.sidebarHover));
            }
        };
        draw_btn_bg(w.closeRect, w.hoverClose);
        draw_btn_bg(w.minRect, w.hoverMin);
        Gdiplus::Pen pen(gc(g_ui.textSecondary), (Gdiplus::REAL)std::max(1.0f, (float)S(2) * 0.7f));
        pen.SetStartCap(Gdiplus::LineCapRound);
        pen.SetEndCap(Gdiplus::LineCapRound);
        {
            float cx = (w.closeRect.left + w.closeRect.right) / 2.0f;
            float cy = (w.closeRect.top + w.closeRect.bottom) / 2.0f;
            float rr = S(5);
            g.DrawLine(&pen, cx - rr, cy - rr, cx + rr, cy + rr);
            g.DrawLine(&pen, cx + rr, cy - rr, cx - rr, cy + rr);
        }
        {
            float cx = (w.minRect.left + w.minRect.right) / 2.0f;
            float cy = (w.minRect.top + w.minRect.bottom) / 2.0f;
            float rr = S(5);
            g.DrawLine(&pen, cx - rr, cy, cx + rr, cy);
        }
    }

    // ---- page header ----
    struct PageInfo {
        const wchar_t* title;
        const wchar_t* sub;
    };
    static const PageInfo kPages[3] = {
        {L"连接", L"管理 iPhone 的蓝牙连接与 ANCS 通知会话"},
        {L"通知", L"弹窗显示、停留时长与通知过滤规则"},
        {L"通用", L"外观主题、启动行为与数据目录"},
    };
    draw_text(g, kPages[w.page].title, rectf(S(224), S(20), S(400), S(28)), S(20), true, g_ui.text, 0, 0, TEXT_SINGLE);
    draw_text(g, kPages[w.page].sub, rectf(S(224), S(54), S(560), S(18)), S(12), false, g_ui.textSecondary, 0, 0,
              TEXT_SINGLE);

    // ---- cards ----
    for (const auto& c : w.cards) {
        Gdiplus::RectF rf((Gdiplus::REAL)c.r.left, (Gdiplus::REAL)c.r.top, (Gdiplus::REAL)(c.r.right - c.r.left),
                          (Gdiplus::REAL)(c.r.bottom - c.r.top));
        fill_round(g, rf, S(12), gc(g_ui.cardBg));
        stroke_round(g, rf, S(12), gc(g_ui.cardBorder));
    }

    // ---- labels ----
    for (const auto& l : w.labels) {
        Gdiplus::RectF rf((Gdiplus::REAL)l.r.left, (Gdiplus::REAL)l.r.top, (Gdiplus::REAL)(l.r.right - l.r.left),
                          (Gdiplus::REAL)(l.r.bottom - l.r.top));
        draw_text(g, l.text, rf, S(l.px), l.bold, l.color, l.hAlign, l.vAlign, l.opt);
    }

    // ---- input backgrounds ----
    for (const auto& e : w.edits) {
        Gdiplus::RectF rf((Gdiplus::REAL)e.r.left, (Gdiplus::REAL)e.r.top, (Gdiplus::REAL)(e.r.right - e.r.left),
                          (Gdiplus::REAL)(e.r.bottom - e.r.top));
        fill_round(g, rf, S(8), gc(g_ui.inputBg));
        stroke_round(g, rf, S(8), gc(g_ui.inputBorder));
    }

    // ---- connection status card content ----
    if (w.page == PAGE_CONN) {
        RECT r = w.statusCardRect;
        Gdiplus::RectF rf((Gdiplus::REAL)r.left, (Gdiplus::REAL)r.top, (Gdiplus::REAL)(r.right - r.left),
                          (Gdiplus::REAL)(r.bottom - r.top));
        fill_round(g, rf, S(12), gc(g_ui.cardBg));
        stroke_round(g, rf, S(12), gc(g_ui.cardBorder));
        AppStatus& st = app().status;
        COLORREF col = state_color(st.state);
        Gdiplus::SolidBrush dot(gc(col));
        g.FillEllipse(&dot, (Gdiplus::REAL)(r.left + S(20)), (Gdiplus::REAL)(r.top + S(22)), (Gdiplus::REAL)S(11),
                      (Gdiplus::REAL)S(11));
        draw_text(g, link_state_name(st.state), rectf(r.left + S(40), r.top + S(15), r.right - r.left - S(160), S(28)),
                  S(16), true, g_ui.text, 0, 0, TEXT_SINGLE | TEXT_ELLIPSIS);
        draw_text(g, status_detail_text(), rectf(r.left + S(20), r.top + S(50), r.right - r.left - S(140), S(20)),
                  S(12), false, g_ui.textSecondary, 0, 0, TEXT_SINGLE | TEXT_ELLIPSIS);
        std::wstring stats = L"本次运行：接收 " + std::to_wstring(st.total) + L" 条 · 弹出 " + std::to_wstring(st.shown) +
                             L" 条 · 过滤 " + std::to_wstring(st.filtered) + L" 条";
        draw_text(g, stats, rectf(r.left + S(20), r.top + S(76), r.right - r.left - S(40), S(18)), S(11), false,
                  g_ui.textMuted, 0, 0, TEXT_SINGLE | TEXT_ELLIPSIS);
    }

    // window border
    stroke_round(g, rectf(0, 0, cw, ch), S(10), gc(g_ui.cardBorder), 1.0f);

    mc.blit();
}

// ---------------------------------------------------------------------------
// config change handlers
// ---------------------------------------------------------------------------
void after_config_change(bool themeMayChange = false) {
    app_save_config();
    const Config& c = app().cfg;
    app().link.set_options(c.reconnectDelaySec * 1000, c.autoReconnect);
    if (themeMayChange) app_apply_theme();
}

void apply_edit_change(int id) {
    SettingsWin& w = g_win;
    Config& c = app().cfg;
    bool changed = false;
    switch (id) {
        case IDC_EDIT_RECONNECT_DELAY: {
            std::string s = trim_str(get_edit_utf8(w.hEditDelay));
            if (s.empty()) return;
            char* e = nullptr;
            long v = strtol(s.c_str(), &e, 10);
            if (!e || *e || v < 3 || v > 60) return;
            if (c.reconnectDelaySec != (int)v) { c.reconnectDelaySec = (int)v; changed = true; }
            break;
        }
        case IDC_EDIT_DURATION: {
            std::string s = trim_str(get_edit_utf8(w.hEditDuration));
            if (s.empty()) return;
            char* e = nullptr;
            double v = strtod(s.c_str(), &e);
            if (!e || *e) return;
            int ms = (int)std::lround(v * 1000.0);
            if (ms < 1500 || ms > 30000) return;
            if (c.popupDurationMs != ms) { c.popupDurationMs = ms; changed = true; }
            break;
        }
        case IDC_EDIT_WIDTH: {
            std::string s = trim_str(get_edit_utf8(w.hEditWidth));
            if (s.empty()) return;
            char* e = nullptr;
            long v = strtol(s.c_str(), &e, 10);
            if (!e || *e || v < 280 || v > 640) return;
            if (c.popupWidth != (int)v) { c.popupWidth = (int)v; changed = true; }
            break;
        }
        case IDC_EDIT_MAXVIS: {
            std::string s = trim_str(get_edit_utf8(w.hEditMax));
            if (s.empty()) return;
            char* e = nullptr;
            long v = strtol(s.c_str(), &e, 10);
            if (!e || *e || v < 1 || v > 8) return;
            if (c.popupMaxVisible != (int)v) { c.popupMaxVisible = (int)v; changed = true; }
            break;
        }
        case IDC_EDIT_DEDUP: {
            std::string s = trim_str(get_edit_utf8(w.hEditDedup));
            if (s.empty()) return;
            char* e = nullptr;
            long v = strtol(s.c_str(), &e, 10);
            if (!e || *e || v < 0 || v > 60) return;
            if (c.dedupSec != (int)v) { c.dedupSec = (int)v; changed = true; }
            break;
        }
        case IDC_EDIT_APP_LIST: {
            auto v = split_lines(get_edit_utf8(w.hEditApps));
            if (v != c.appFilterList) { c.appFilterList = v; changed = true; }
            break;
        }
        case IDC_EDIT_KEYWORD_LIST: {
            auto v = split_lines(get_edit_utf8(w.hEditKw));
            if (v != c.keywordList) { c.keywordList = v; changed = true; }
            break;
        }
    }
    if (changed) after_config_change();
}

void on_widget_changed(int id, LPARAM state) {
    Config& c = app().cfg;
    switch (id) {
        case IDC_AUTO_RECONNECT:
            c.autoReconnect = state != 0;
            after_config_change();
            break;
        case IDC_POPUP_ENABLED:
            c.popupEnabled = state != 0;
            after_config_change();
            break;
        case IDC_POPUP_SHOWAPP:
            c.popupShowApp = state != 0;
            after_config_change();
            break;
        case IDC_OTP_ENABLED:
            c.otpEnabled = state != 0;
            after_config_change();
            break;
        case IDC_OTP_AUTOCOPY:
            c.otpAutoCopy = state != 0;
            after_config_change();
            break;
        case IDC_COPY_CONTENT:
            c.copyContentEnabled = state != 0;
            after_config_change();
            break;
        case IDC_CLOSE_TRAY:
            c.closeToTray = state != 0;
            after_config_change();
            break;
        case IDC_AUTOSTART:
            c.autoStart = state != 0;
            app_set_autostart(c.autoStart);
            after_config_change();
            break;
        case IDC_POPUP_POS:
            c.popupPosition = index_to_pos((int)state);
            after_config_change();
            break;
        case IDC_APP_MODE:
            c.appFilterMode = (int)state == 1 ? "blacklist" : ((int)state == 2 ? "whitelist" : "off");
            after_config_change();
            break;
        case IDC_KEYWORD_MODE:
            c.keywordMode = (int)state == 1 ? "include" : ((int)state == 2 ? "exclude" : "off");
            after_config_change();
            break;
        case IDC_THEME:
            c.theme = (int)state == 1 ? "light" : ((int)state == 2 ? "dark" : "system");
            after_config_change(true);
            break;
    }
}

void on_button(int id) {
    switch (id) {
        case IDC_BTN_RECONNECT:
            app_link_restart();
            app_refresh_status_ui();
            break;
        case IDC_BTN_OPEN_DIR:
            ShellExecuteW(nullptr, L"open", app_data_dir().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            break;
        case IDC_BTN_OPEN_LOG: {
            std::wstring logPath = app_data_dir() + L"\\ancsbridge.log";
            if (GetFileAttributesW(logPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
                MessageBoxW(g_win.hwnd, L"还没有日志文件。", L"AncsBridge", MB_OK | MB_ICONINFORMATION);
            } else {
                ShellExecuteW(nullptr, L"open", logPath.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            }
            break;
        }
        case IDC_BTN_RELOAD_CFG: {
            std::string err;
            bool ok = app().cfg.load(config_path(), &err);
            app().cfg.normalize();
            app().filter.reset();
            if (!ok && !err.empty()) {
                std::wstring msg = L"配置文件读取失败，已使用默认配置：\n" + W(err);
                MessageBoxW(g_win.hwnd, msg.c_str(), L"AncsBridge", MB_OK | MB_ICONWARNING);
            }
            app_save_config();
            sync_all_controls();
            app_apply_theme();
            app_link_restart();
            InvalidateRect(g_win.hwnd, nullptr, TRUE);
            break;
        }
        case IDC_BTN_RESET: {
            if (MessageBoxW(g_win.hwnd, L"确定要将所有设置恢复为默认值吗？", L"AncsBridge",
                            MB_YESNO | MB_ICONQUESTION) == IDYES) {
                app().cfg = Config();
                app().cfg.normalize();
                app_save_config();
                app_set_autostart(app().cfg.autoStart);
                sync_all_controls();
                app_apply_theme();
                app_link_restart();
                InvalidateRect(g_win.hwnd, nullptr, TRUE);
            }
            break;
        }
    }
}

void switch_page(int page) {
    if (page == g_win.page) return;
    g_win.page = page;
    rebuild_layout();
    InvalidateRect(g_win.hwnd, nullptr, TRUE);
}

// ---------------------------------------------------------------------------
// window proc
// ---------------------------------------------------------------------------
LRESULT CALLBACK settings_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    SettingsWin& w = g_win;
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            paint_settings(hwnd, hdc);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_NCHITTEST: {
            POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            ScreenToClient(hwnd, &pt);
            RECT rc;
            GetClientRect(hwnd, &rc);
            bool inClose = PtInRect(&w.closeRect, pt) != FALSE;
            bool inMin = PtInRect(&w.minRect, pt) != FALSE;
            if (!inClose && !inMin) {
                if (pt.y < S(44)) return HTCAPTION;
                if (pt.y < S(82) && pt.x < S(200)) return HTCAPTION;
            }
            return HTCLIENT;
        }
        case WM_NCLBUTTONDBLCLK:
            return 0;
        case WM_LBUTTONDOWN: {
            POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            for (int i = 0; i < 3; i++) {
                if (PtInRect(&w.navRects[i], pt)) {
                    switch_page(i);
                    return 0;
                }
            }
            if (PtInRect(&w.closeRect, pt)) {
                PostMessageW(hwnd, WM_CLOSE, 0, 0);
                return 0;
            }
            if (PtInRect(&w.minRect, pt)) {
                ShowWindow(hwnd, SW_MINIMIZE);
                return 0;
            }
            return 0;
        }
        case WM_MOUSEMOVE: {
            POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            int hn = -1;
            for (int i = 0; i < 3; i++) {
                if (PtInRect(&w.navRects[i], pt)) hn = i;
            }
            bool hc = PtInRect(&w.closeRect, pt) != FALSE;
            bool hm = PtInRect(&w.minRect, pt) != FALSE;
            if (hn != w.hoverNav || hc != w.hoverClose || hm != w.hoverMin) {
                w.hoverNav = hn;
                w.hoverClose = hc;
                w.hoverMin = hm;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            if (!w.tracking) {
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
                TrackMouseEvent(&tme);
                w.tracking = true;
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            w.tracking = false;
            w.hoverNav = -1;
            w.hoverClose = w.hoverMin = false;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT) {
                SetCursor(LoadCursorW(nullptr, IDC_ARROW));
                return TRUE;
            }
            break;
        case WM_CTLCOLOREDIT: {
            HDC hdc = (HDC)wp;
            SetTextColor(hdc, g_ui.text);
            SetBkColor(hdc, g_ui.inputBg);
            return (LRESULT)brush_for(g_ui.inputBg);
        }
        case WM_COMMAND: {
            int id = LOWORD(wp);
            int code = HIWORD(wp);
            if (id >= IDC_EDIT_RECONNECT_DELAY && id <= IDC_EDIT_DEDUP) {
                if (code == EN_CHANGE) {
                    if (!w.updating) apply_edit_change(id);
                } else if (code == EN_KILLFOCUS) {
                    if (id == IDC_EDIT_APP_LIST || id == IDC_EDIT_KEYWORD_LIST) {
                        apply_edit_change(id);
                    } else {
                        sync_single_edit(id);
                    }
                }
            }
            return 0;
        }
        case WM_APP_WIDGET_CHANGED:
            if (!w.updating) on_widget_changed((int)wp, lp);
            return 0;
        case WM_APP_WIDGET_CLICKED:
            on_button((int)wp);
            return 0;
        case WM_APP_THEME_REFRESH: {
            apply_window_chrome(hwnd, g_ui.dark, true);
            if (w.editBrush) {
                DeleteObject(w.editBrush);
                w.editBrush = nullptr;
                w.editBrushColor = CLR_INVALID;
            }
            // labels cache their color at layout time, so rebuild them with the new palette
            rebuild_layout();
            // re-color every control (widgets paint with g_ui on WM_PAINT)
            InvalidateRect(hwnd, nullptr, TRUE);
            for (HWND h : w.allControls) InvalidateRect(h, nullptr, TRUE);
            return 0;
        }
        case WM_TIMER:
            if (wp == 1 && IsWindowVisible(hwnd)) {
                RECT r = w.statusCardRect;
                if (w.page == PAGE_CONN) InvalidateRect(hwnd, &r, FALSE);
                InvalidateRect(hwnd, &w.statusSideRect, FALSE);
            }
            return 0;
        case WM_CLOSE:
            if (app().cfg.closeToTray) {
                ShowWindow(hwnd, SW_HIDE);
            } else {
                DestroyWindow(hwnd);
            }
            return 0;
        case WM_DESTROY:
            KillTimer(hwnd, 1);
            if (w.editFont) {
                DeleteObject(w.editFont);
                w.editFont = nullptr;
            }
            if (w.editBrush) {
                DeleteObject(w.editBrush);
                w.editBrush = nullptr;
                w.editBrushColor = CLR_INVALID;
            }
            app().settingsWnd = nullptr;
            w.hwnd = nullptr;
            w.allControls.clear();
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void register_settings_class() {
    static bool done = false;
    if (done) return;
    done = true;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = settings_proc;
    wc.hInstance = app().hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = app_big_icon();
    wc.lpszClassName = kSettingsClass;
    RegisterClassExW(&wc);
}

} // namespace

// ---------------------------------------------------------------------------
// public API
// ---------------------------------------------------------------------------
void settings_open() {
    if (g_win.hwnd) {
        ShowWindow(g_win.hwnd, SW_SHOWNORMAL);
        if (IsIconic(g_win.hwnd)) ShowWindow(g_win.hwnd, SW_RESTORE);
        SetForegroundWindow(g_win.hwnd);
        return;
    }
    register_settings_class();
    g_win = SettingsWin();
    g_win.page = PAGE_CONN;

    int W = S(g_win.W), H = S(g_win.H);
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int x = work.left + ((work.right - work.left) - W) / 2;
    int y = work.top + ((work.bottom - work.top) - H) / 2;

    HWND hwnd = CreateWindowExW(WS_EX_APPWINDOW, kSettingsClass, L"AncsBridge 设置", WS_POPUP, x, y, W, H, nullptr,
                                nullptr, app().hInst, nullptr);
    if (!hwnd) return;
    g_win.hwnd = hwnd;
    app().settingsWnd = hwnd;
    SendMessageW(hwnd, WM_SETICON, ICON_BIG, (LPARAM)app_big_icon());
    SendMessageW(hwnd, WM_SETICON, ICON_SMALL, (LPARAM)app_big_icon());
    apply_window_chrome(hwnd, g_ui.dark, true);

    create_controls(hwnd);
    sync_all_controls();
    rebuild_layout();
    SetTimer(hwnd, 1, 1000, nullptr);
    ShowWindow(hwnd, SW_SHOWNORMAL);
    UpdateWindow(hwnd);
    SetForegroundWindow(hwnd);
}

void settings_close() {
    if (g_win.hwnd) DestroyWindow(g_win.hwnd);
}

void settings_notify_state() {
    if (!g_win.hwnd) return;
    InvalidateRect(g_win.hwnd, nullptr, FALSE);
}

void settings_notify_theme() {
    if (g_win.hwnd) SendMessageW(g_win.hwnd, WM_APP_THEME_REFRESH, 0, 0);
}

void settings_sync_from_config() {
    if (!g_win.hwnd) return;
    sync_all_controls();
    rebuild_layout();
    InvalidateRect(g_win.hwnd, nullptr, TRUE);
}
