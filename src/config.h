// Application configuration (persisted as %LOCALAPPDATA%\AncsBridge\config.json).
#pragma once
#include <string>
#include <vector>

struct Config {
    // ---- 连接 ----
    bool autoReconnect = true;
    int reconnectDelaySec = 5;

    // ---- 弹窗 ----
    bool popupEnabled = true;
    int popupDurationMs = 6000;
    int popupWidth = 380;
    int popupMaxVisible = 4;
    std::string popupPosition = "bottom-right"; // bottom-right | bottom-left | top-right | top-left
    bool popupShowApp = true;
    bool copyContentEnabled = true; // show a one-click "copy notification text" button on every popup

    // ---- 验证码 ----
    bool otpEnabled = true;   // detect codes in notification text, show "copy code" button on popup
    bool otpAutoCopy = true;  // copy the detected code to the clipboard as soon as the notification arrives

    // ---- 过滤 ----
    std::string appFilterMode = "off";  // off | blacklist | whitelist
    std::vector<std::string> appFilterList;
    std::string keywordMode = "off";    // off | include | exclude
    std::vector<std::string> keywordList;
    int dedupSec = 3;

    // ---- 通用 ----
    std::string theme = "system"; // system | light | dark
    bool closeToTray = true;
    bool autoStart = false;

    void normalize();
    bool load(const std::wstring& path, std::string* err = nullptr);
    bool save(const std::wstring& path) const;
};

std::wstring config_path();
std::string config_file_utf8();

std::vector<std::string> split_lines(const std::string& text);
std::string join_lines(const std::vector<std::string>& items);
std::string trim_str(const std::string& s);
std::string lower_ascii(const std::string& s);
