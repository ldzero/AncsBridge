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
    std::string copyText; // full notification text (title/body) for the one-click copy button
};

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
