#include "filter.h"
#include <windows.h>
#include <map>

namespace {

bool contains_ci(const std::string& hay, const std::string& needleLower) {
    if (needleLower.empty()) return true;
    return lower_ascii(hay).find(needleLower) != std::string::npos;
}

} // namespace

void NotificationFilter::reset() {
    lastUidTick_.clear();
    lastContentTick_.clear();
}

FilterResult NotificationFilter::check(const Config& cfg, const PhoneNotification& n) {
    FilterResult r;
    if (!cfg.popupEnabled) {
        r.accept = false;
        r.reason = "通知弹窗已关闭";
        return r;
    }

    const uint64_t now = GetTickCount64();

    // prune stale dedup entries occasionally
    if (lastUidTick_.size() > 512) {
        uint64_t cutoff = now > 600000 ? now - 600000 : 0;
        for (auto it = lastUidTick_.begin(); it != lastUidTick_.end();) {
            if (it->second < cutoff) it = lastUidTick_.erase(it);
            else ++it;
        }
    }

    // 1) duplicate suppression (same notification uid inside the dedup window)
    if (cfg.dedupSec > 0) {
        uint64_t win = (uint64_t)cfg.dedupSec * 1000;
        auto it = lastUidTick_.find(n.uid);
        if (it != lastUidTick_.end() && now - it->second < win) {
            r.accept = false;
            r.reason = "重复通知（同 uid，去重窗口内）";
            return r;
        }
        std::string key = n.app + "\x1f" + n.title + "\x1f" + n.message;
        auto it2 = lastContentTick_.find(key);
        if (it2 != lastContentTick_.end() && now - it2->second < win) {
            r.accept = false;
            r.reason = "重复通知（内容相同，去重窗口内）";
            return r;
        }
    }

    // 2) app rules
    std::string appId = lower_ascii(trim_str(n.app));
    if (cfg.appFilterMode == "whitelist") {
        if (!cfg.appFilterList.empty()) {
            bool hit = false;
            for (const auto& entry : cfg.appFilterList) {
                std::string e = lower_ascii(entry);
                if (!e.empty() && (appId == e || appId.find(e) != std::string::npos)) { hit = true; break; }
            }
            if (!hit) {
                r.accept = false;
                r.reason = "不在应用白名单内";
                return r;
            }
        }
    } else if (cfg.appFilterMode == "blacklist") {
        for (const auto& entry : cfg.appFilterList) {
            std::string e = lower_ascii(entry);
            if (!e.empty() && (appId == e || appId.find(e) != std::string::npos)) {
                r.accept = false;
                r.reason = "命中应用黑名单";
                return r;
            }
        }
    }

    // 3) keyword rules (match against title / subtitle / message / app id)
    if (cfg.keywordMode != "off" && !cfg.keywordList.empty()) {
        std::string hay = n.title + "\n" + n.subtitle + "\n" + n.message + "\n" + n.app;
        bool hit = false;
        for (const auto& kw : cfg.keywordList) {
            if (contains_ci(hay, lower_ascii(kw))) { hit = true; break; }
        }
        if (cfg.keywordMode == "include" && !hit) {
            r.accept = false;
            r.reason = "未包含关键词";
            return r;
        }
        if (cfg.keywordMode == "exclude" && hit) {
            r.accept = false;
            r.reason = "命中排除关键词";
            return r;
        }
    }

    // accepted: record timestamps for dedup
    lastUidTick_[n.uid] = now;
    if (cfg.dedupSec > 0) {
        std::string key = n.app + "\x1f" + n.title + "\x1f" + n.message;
        lastContentTick_[key] = now;
    }
    return r;
}

std::string friendly_app_name(const std::string& appId) {
    static const std::map<std::string, const char*> kNames = {
        {"com.tencent.xin", "微信"},
        {"com.tencent.mqq", "QQ"},
        {"com.tencent.ww", "企业微信"},
        {"com.apple.mobilesms", "信息"},
        {"com.apple.mobilemail", "邮件"},
        {"com.apple.mobilephone", "电话"},
        {"com.apple.mobilecal", "日历"},
        {"com.apple.reminders", "提醒事项"},
        {"com.apple.mobilenotes", "备忘录"},
        {"com.apple.health", "健康"},
        {"com.apple.appstore", "App Store"},
        {"com.alipay.iphoneclient", "支付宝"},
        {"com.taobao.taobao4iphone", "淘宝"},
        {"com.ss.iphone.ugc.aweme", "抖音"},
        {"com.xingin.discover", "小红书"},
        {"com.bilibili.freedom", "哔哩哔哩"},
        {"com.zhihu.ios", "知乎"},
        {"com.netease.cloudmusic", "网易云音乐"},
        {"com.tencent.qqmusic", "QQ音乐"},
        {"com.atebits.tweetie2", "X"},
        {"com.burbn.instagram", "Instagram"},
        {"com.facebook.facebook", "Facebook"},
    };
    std::string lowered = lower_ascii(trim_str(appId));
    auto it = kNames.find(lowered);
    if (it != kNames.end()) return it->second;
    if (lowered.empty()) return "未知应用";
    // com.vendor.AppName -> AppName (readable fallback)
    size_t pos = appId.find_last_of('.');
    std::string tail = pos == std::string::npos ? appId : appId.substr(pos + 1);
    return tail.empty() ? appId : tail;
}
