// Tray icon + context menu.
#pragma once
#include <windows.h>

enum : UINT {
    IDM_TRAY_OPEN = 40001,
    IDM_TRAY_TOGGLE_POPUP = 40002,
    IDM_TRAY_RECONNECT = 40003,
    IDM_TRAY_EXIT = 40004,
};

void tray_init(HWND host);
// (Re)register the tray icon; safe to call repeatedly (e.g. after TaskbarCreated).
bool tray_ensure();
bool tray_ready();
UINT tray_taskbar_created_msg();
void tray_update();
void tray_remove();
void tray_show_menu(HWND host);
HICON app_big_icon();
