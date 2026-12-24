// Toast-style notification popups (layered per-pixel alpha windows, bottom-right stack, auto dismiss).
#pragma once
#include "config.h"
#include <windows.h>
#include <string>
#include <vector>

struct PopupContent {
    std::string appId;
    std::string appName;
    std::string title;
    std::string body;
    std::string code;     // one-time verification code, empty when none detected
    std::string copyText; // one-click copy payload: popup body only (no title line)
};

// Text placed on the clipboard by the one-click copy button: the popup body (subtitle + message),
// never the title line. Falls back to the title/subtitle only when the notification has no body text.
std::string build_popup_copy_text(const std::string& title, const std::string& subtitle, const std::string& message);

class PopupManager {
public:
    void init(HINSTANCE hInst);
    void shutdown();
    void show(const PopupContent& content, const Config& cfg);
    void dismiss_all(bool animated);
    void reposition_all();
    int active_count() const;

private:
    struct Impl;
    Impl* d_ = nullptr;
};
