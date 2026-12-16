// Notification filter (app / keyword rules) + duplicate suppression + app-name prettifier.
#pragma once
#include "config.h"
#include "link.h"
#include <map>
#include <string>

struct FilterResult {
    bool accept = true;
    std::string reason;
};

class NotificationFilter {
public:
    FilterResult check(const Config& cfg, const PhoneNotification& n);
    void reset();
private:
    std::map<uint32_t, uint64_t> lastUidTick_;
    std::map<std::string, uint64_t> lastContentTick_;
};

// Best-effort friendly name for common iOS bundle identifiers (falls back to the raw id).
std::string friendly_app_name(const std::string& appId);
