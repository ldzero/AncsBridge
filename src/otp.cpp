#include "otp.h"
#include <cstddef>
#include <vector>

namespace {

// Keywords that make a nearby number much more likely to be a verification code.
// All lowercase; matched case-insensitively against the lowercased text.
const char* const kKeywords[] = {
    "验证码", "校验码", "动态码", "动态密码", "安全码", "确认码", "短信密码",
    "verification code", "one-time code", "security code", "otp",
};

const int kDefaultMinScore = 5;
const size_t kKeywordBonusBefore = 48;
const size_t kKeywordBonusAfter = 24;

std::string lower_ascii_only(const std::string& s) {
    std::string out = s;
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    }
    return out;
}

bool is_ascii_digit(char c) { return c >= '0' && c <= '9'; }

bool is_year_like(const std::string& code) {
    if (code.size() != 4) return false;
    int v = 0;
    for (char c : code) v = v * 10 + (c - '0');
    return v >= 1900 && v <= 2099;
}

std::vector<size_t> find_keywords(const std::string& lowerText) {
    std::vector<size_t> positions;
    for (const char* kw : kKeywords) {
        const std::string needle(kw);
        size_t from = 0;
        while (from < lowerText.size()) {
            size_t at = lowerText.find(needle, from);
            if (at == std::string::npos) break;
            positions.push_back(at);
            from = at + (needle.empty() ? 1 : needle.size());
        }
    }
    return positions;
}

int score_run(const std::string& code, size_t start, const std::vector<size_t>& keywordPositions) {
    int score = 1;
    switch (code.size()) {
        case 6: score += 4; break;
        case 4:
        case 5: score += 2; break;
        default: score += 1; break;
    }

    size_t nearestBefore = (size_t)-1;
    size_t nearestAfter = (size_t)-1;
    for (size_t pos : keywordPositions) {
        if (pos <= start) {
            size_t d = start - pos;
            if (d < nearestBefore) nearestBefore = d;
        } else {
            size_t d = pos - start;
            if (d < nearestAfter) nearestAfter = d;
        }
    }

    if (nearestBefore <= kKeywordBonusBefore) {
        score += 10; // "验证码：868740" — most common and trustworthy
    } else if (nearestAfter <= kKeywordBonusAfter) {
        score += 5; // "868740 是你的验证码"
    } else if (!keywordPositions.empty()) {
        score += 1; // text mentions a code but this number is far away — tiny bonus
    }
    return score;
}

} // namespace

std::string extract_otp(const std::string& text) {
    if (text.empty()) return "";
    const std::string lower = lower_ascii_only(text);
    const std::vector<size_t> keywordPositions = find_keywords(lower);

    std::string best;
    int bestScore = -1;
    size_t index = 0;
    while (index < text.size()) {
        if (!is_ascii_digit(text[index])) {
            index++;
            continue;
        }
        size_t start = index;
        while (index < text.size() && is_ascii_digit(text[index])) index++;
        size_t len = index - start;
        // Only 4–8 digit runs are candidates. An 11-digit phone number is skipped as a whole,
        // never sliced into a "6-digit" substring.
        if (len < 4 || len > 8) continue;
        std::string code = text.substr(start, len);
        if (is_year_like(code)) continue; // skip 1900–2099 (never a code candidate)
        int score = score_run(code, start, keywordPositions);
        if (score > bestScore) {
            bestScore = score;
            best = code;
        }
    }
    if (bestScore >= kDefaultMinScore) return best;
    return "";
}
