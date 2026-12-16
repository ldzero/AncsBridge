// Custom-drawn lightweight controls (toggle switch, segmented selector, button).
#pragma once
#include <windows.h>
#include <string>
#include <vector>

enum : UINT {
    WM_APP_WIDGET_CHANGED = WM_APP + 100, // wParam = id, lParam = new state (toggle: 0/1, segmented: index)
    WM_APP_WIDGET_CLICKED = WM_APP + 101, // wParam = id
};

bool widgets_register(HINSTANCE hInst);

HWND widget_toggle(HWND parent, int id, bool on, int x, int y, int w, int h);
HWND widget_segmented(HWND parent, int id, const std::vector<std::wstring>& options, int selected, int x, int y, int w,
                      int h);
HWND widget_button(HWND parent, int id, const std::wstring& text, bool primary, int x, int y, int w, int h);

void widget_toggle_set(HWND h, bool on);
void widget_segmented_set(HWND h, int selected);
