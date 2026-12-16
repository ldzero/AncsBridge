#include "ancs.h"
#include <cstring>

bool parse_ns_event(const uint8_t* data, size_t len, NsEvent& out) {
    if (!data || len < 8) return false;
    out.eventId = data[0];
    out.flags = data[1];
    out.category = data[2];
    out.uid = (uint32_t)data[4] | ((uint32_t)data[5] << 8) | ((uint32_t)data[6] << 16) | ((uint32_t)data[7] << 24);
    return true;
}

std::vector<uint8_t> build_get_attributes_request(const uint8_t rawUid[4]) {
    std::vector<uint8_t> pdu;
    pdu.reserve(16);
    pdu.push_back(ANCS_CMD_GET_NOTIFICATION_ATTRIBUTES);
    pdu.insert(pdu.end(), rawUid, rawUid + 4);
    const uint8_t attrs[4] = {ANCS_ATTR_APP_IDENTIFIER, ANCS_ATTR_TITLE, ANCS_ATTR_SUBTITLE, ANCS_ATTR_MESSAGE};
    for (uint8_t attr : attrs) {
        pdu.push_back(attr);
        if (attr != ANCS_ATTR_APP_IDENTIFIER) {
            pdu.push_back((uint8_t)(ANCS_MAX_ATTR_LEN & 0xFF));
            pdu.push_back((uint8_t)(ANCS_MAX_ATTR_LEN >> 8));
        }
    }
    return pdu;
}

static bool is_blank(const std::string& s) {
    for (unsigned char c : s) {
        if (!(c == ' ' || c == '\t' || c == '\r' || c == '\n')) return false;
    }
    return true;
}

std::string AncsAttributes::fullText() const {
    std::string out;
    auto add = [&](const std::string& s) {
        if (s.empty() || is_blank(s)) return;
        if (!out.empty()) out += "\n";
        out += s;
    };
    add(title);
    add(subtitle);
    add(message);
    return out;
}

ParseStatus parse_ds_response(const std::vector<uint8_t>& data, int expectedTuples, AncsAttributes& out, size_t& consumed) {
    if (expectedTuples <= 0) return ParseStatus::Invalid;
    if (data.size() < 5) return ParseStatus::Incomplete;

    AncsAttributes a;
    a.uid = (uint32_t)data[1] | ((uint32_t)data[2] << 8) | ((uint32_t)data[3] << 16) | ((uint32_t)data[4] << 24);
    size_t index = 5;
    for (int i = 0; i < expectedTuples; i++) {
        if (index + 3 > data.size()) return ParseStatus::Incomplete;
        uint8_t attrId = data[index];
        uint16_t len = (uint16_t)(data[index + 1] | (data[index + 2] << 8));
        if (index + 3 + (size_t)len > data.size()) return ParseStatus::Incomplete;
        std::string value((const char*)&data[index + 3], len);
        switch (attrId) {
            case ANCS_ATTR_APP_IDENTIFIER: a.app = value; a.hasApp = true; break;
            case ANCS_ATTR_TITLE: a.title = value; a.hasTitle = true; break;
            case ANCS_ATTR_SUBTITLE: a.subtitle = value; a.hasSubtitle = true; break;
            case ANCS_ATTR_MESSAGE: a.message = value; a.hasMessage = true; break;
            default: break;
        }
        index += 3 + (size_t)len;
    }
    out = a;
    consumed = index;
    return ParseStatus::Complete;
}

const wchar_t* ancs_event_name(uint8_t id) {
    switch (id) {
        case ANCS_EVENT_ADDED: return L"Added";
        case ANCS_EVENT_MODIFIED: return L"Modified";
        case ANCS_EVENT_REMOVED: return L"Removed";
        default: return L"Unknown";
    }
}
