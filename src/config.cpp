#include "config.h"
#include "json.h"
#include "util.h"
#include <algorithm>
#include <cstdio>
#include <set>

std::string trim_str(const std::string& s) {
    size_t a = 0, b = s.size();
    auto isWs = [](unsigned char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    while (a < b && isWs((unsigned char)s[a])) a++;
    while (b > a && isWs((unsigned char)s[b - 1])) b--;
    return s.substr(a, b - a);
}

std::string lower_ascii(const std::string& s) {
    std::string r = s;
    for (char& c : r) {
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    }
    return r;
}

std::vector<std::string> split_lines(const std::string& text) {
    std::vector<std::string> out;
    std::string cur;
    for (size_t i = 0; i < text.size(); i++) {
        char c = text[i];
        if (c == '\r') continue;
        if (c == '\n') {
            std::string t = trim_str(cur);
            if (!t.empty()) out.push_back(t);
            cur.clear();
        } else {
            cur += c;
        }
    }
    std::string t = trim_str(cur);
    if (!t.empty()) out.push_back(t);
    return out;
}

std::string join_lines(const std::vector<std::string>& items) {
    std::string out;
    for (size_t i = 0; i < items.size(); i++) {
        if (i) out += "\r\n";
        out += items[i];
    }
    return out;
}

std::wstring config_path() {
    return app_data_dir() + L"\\config.json";
}

std::string config_file_utf8() {
    return wstr_to_utf8(config_path());
}

void Config::normalize() {
    if (reconnectDelaySec < 3) reconnectDelaySec = 3;
    if (reconnectDelaySec > 60) reconnectDelaySec = 60;

    if (popupDurationMs < 1500) popupDurationMs = 1500;
    if (popupDurationMs > 30000) popupDurationMs = 30000;
    if (popupWidth < 280) popupWidth = 280;
    if (popupWidth > 640) popupWidth = 640;
    if (popupMaxVisible < 1) popupMaxVisible = 1;
    if (popupMaxVisible > 8) popupMaxVisible = 8;
    if (popupPosition != "bottom-right" && popupPosition != "bottom-left" &&
        popupPosition != "top-right" && popupPosition != "top-left")
        popupPosition = "bottom-right";

    if (appFilterMode != "off" && appFilterMode != "blacklist" && appFilterMode != "whitelist")
        appFilterMode = "off";
    if (keywordMode != "off" && keywordMode != "include" && keywordMode != "exclude")
        keywordMode = "off";

    auto cleanList = [](std::vector<std::string>& v) {
        std::vector<std::string> out;
        std::set<std::string> seen;
        for (const auto& s : v) {
            std::string t = trim_str(s);
            if (t.empty()) continue;
            std::string k = lower_ascii(t);
            if (seen.insert(k).second) out.push_back(t);
        }
        v.swap(out);
    };
    cleanList(appFilterList);
    cleanList(keywordList);

    if (dedupSec < 0) dedupSec = 0;
    if (dedupSec > 60) dedupSec = 60;

    if (theme != "system" && theme != "light" && theme != "dark") theme = "system";
}

bool Config::load(const std::wstring& path, std::string* err) {
    *this = Config();
    FILE* fp = nullptr;
    if (_wfopen_s(&fp, path.c_str(), L"rb") != 0 || !fp) {
        normalize(); // defaults
        return false;
    }
    std::string text;
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), fp)) > 0) text.append(buf, n);
    fclose(fp);

    // strip UTF-8 BOM
    if (text.size() >= 3 && (unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB &&
        (unsigned char)text[2] == 0xBF)
        text.erase(0, 3);

    Json root;
    std::string perr;
    if (!Json::parse(text, root, &perr)) {
        if (err) *err = perr;
        normalize();
        return false;
    }

    if (const Json* c = root.find("connection")) {
        autoReconnect = c->getBool("autoReconnect", autoReconnect);
        reconnectDelaySec = c->getInt("reconnectDelaySec", reconnectDelaySec);
    }
    if (const Json* p = root.find("popup")) {
        popupEnabled = p->getBool("enabled", popupEnabled);
        popupDurationMs = p->getInt("durationMs", popupDurationMs);
        popupWidth = p->getInt("width", popupWidth);
        popupMaxVisible = p->getInt("maxVisible", popupMaxVisible);
        popupPosition = p->getStr("position", popupPosition);
        popupShowApp = p->getBool("showAppName", popupShowApp);
        copyContentEnabled = p->getBool("copyContent", copyContentEnabled);
    }
    if (const Json* o = root.find("otp")) {
        otpEnabled = o->getBool("enabled", otpEnabled);
        otpAutoCopy = o->getBool("autoCopy", otpAutoCopy);
    }
    if (const Json* f = root.find("filter")) {
        appFilterMode = f->getStr("appMode", appFilterMode);
        appFilterList = f->getStringArray("apps");
        keywordMode = f->getStr("keywordMode", keywordMode);
        keywordList = f->getStringArray("keywords");
        dedupSec = f->getInt("dedupSec", dedupSec);
    }
    if (const Json* g = root.find("general")) {
        theme = g->getStr("theme", theme);
        closeToTray = g->getBool("closeToTray", closeToTray);
        autoStart = g->getBool("autoStart", autoStart);
    }
    normalize();
    return true;
}

bool Config::save(const std::wstring& path) const {
    Json root = Json::object();
    root.set("version", Json::num(1));

    Json conn = Json::object();
    conn.set("autoReconnect", Json::boolean(autoReconnect));
    conn.set("reconnectDelaySec", Json::num(reconnectDelaySec));
    root.set("connection", std::move(conn));

    Json popup = Json::object();
    popup.set("enabled", Json::boolean(popupEnabled));
    popup.set("durationMs", Json::num(popupDurationMs));
    popup.set("width", Json::num(popupWidth));
    popup.set("maxVisible", Json::num(popupMaxVisible));
    popup.set("position", Json::str(popupPosition));
    popup.set("showAppName", Json::boolean(popupShowApp));
    popup.set("copyContent", Json::boolean(copyContentEnabled));
    root.set("popup", std::move(popup));

    Json otp = Json::object();
    otp.set("enabled", Json::boolean(otpEnabled));
    otp.set("autoCopy", Json::boolean(otpAutoCopy));
    root.set("otp", std::move(otp));

    Json filter = Json::object();
    filter.set("appMode", Json::str(appFilterMode));
    Json apps = Json::array();
    for (const auto& a : appFilterList) apps.arrVal.push_back(Json::str(a));
    filter.set("apps", std::move(apps));
    filter.set("keywordMode", Json::str(keywordMode));
    Json kws = Json::array();
    for (const auto& k : keywordList) kws.arrVal.push_back(Json::str(k));
    filter.set("keywords", std::move(kws));
    filter.set("dedupSec", Json::num(dedupSec));
    root.set("filter", std::move(filter));

    Json gen = Json::object();
    gen.set("theme", Json::str(theme));
    gen.set("closeToTray", Json::boolean(closeToTray));
    gen.set("autoStart", Json::boolean(autoStart));
    root.set("general", std::move(gen));

    std::string text = root.dump(2) + "\n";
    FILE* fp = nullptr;
    if (_wfopen_s(&fp, path.c_str(), L"wb") != 0 || !fp) return false;
    fwrite(text.data(), 1, text.size(), fp);
    fclose(fp);
    return true;
}
