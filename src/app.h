// Shared application context (UI thread only) and cross-thread message IDs.
#pragma once
#include "config.h"
#include "filter.h"
#include "link.h"
#include "popup.h"
#include <windows.h>
#include <string>

enum : UINT {
    WM_APP_STATE = WM_APP + 1,          // wParam = LinkState, lParam = new std::string*(detail)
    WM_APP_NOTIFY = WM_APP + 2,         // lParam = new PhoneNotification*
    WM_APP_TRAY = WM_APP + 3,           // tray callback (uCallbackMessage), wParam = id, lParam = mouse msg
    WM_APP_SHOW_SETTINGS = WM_APP + 4,  // from a second instance
    WM_APP_THEME_REFRESH = WM_APP + 5,  // re-read colors + repaint
    WM_APP_RELAYOUT = WM_APP + 6,       // DPI / work area changed
};

struct AppStatus {
    LinkState state = LinkState::Stopped;
    std::string detail;
    std::string deviceName;
    uint64_t total = 0;
    uint64_t shown = 0;
    uint64_t filtered = 0;
    uint64_t lastNotifyTick = 0;
};

struct AppContext {
    HINSTANCE hInst = nullptr;
    HWND hostWnd = nullptr;      // hidden window: tray owner + message target
    HWND settingsWnd = nullptr;  // nullptr when closed
    Config cfg;
    AncsLink link;
    NotificationFilter filter;
    PopupManager popups;
    AppStatus status;
    bool linkStarted = false;
};

AppContext& app();

// Persist cfg to %LOCALAPPDATA%\AncsBridge\config.json (normalizes first).
void app_save_config();
// Recompute g_ui from cfg.theme, notify windows, reposition popups.
void app_apply_theme();
// (Re)start or stop the BLE/ANCS link thread according to current config.
void app_link_start();
void app_link_stop();
void app_link_restart();
// Autostart: Task Scheduler logon task (fallback: HKCU Run key), see autostart.h
bool app_get_autostart();
void app_set_autostart(bool on);
std::wstring exe_path();
// Repaint status surfaces in the settings window (if open).
void app_refresh_status_ui();

// settings_window.cpp
void settings_open();
void settings_notify_state();
void settings_notify_theme();
void settings_sync_from_config();
void settings_close();
// tray.cpp
void tray_init(HWND host);
bool tray_ensure();
bool tray_ready();
UINT tray_taskbar_created_msg();
void tray_update();
void tray_remove();
void tray_show_menu(HWND host);
