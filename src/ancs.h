// Pure ANCS protocol layer (no Bluetooth API here). Mirrors smspop-core::ancs.
#pragma once
#include <guiddef.h>
#include <cstdint>
#include <cstddef>
#include <string>
#include <vector>

static const GUID GUID_ANCS_SERVICE = {0x7905F431, 0xB5CE, 0x4E99, {0xA4, 0x0F, 0x4B, 0x1E, 0x12, 0x2D, 0x00, 0xD0}};
static const GUID GUID_ANCS_NOTIFICATION_SOURCE = {0x9FBF120D, 0x6301, 0x42D9, {0x8C, 0x58, 0x25, 0xE6, 0x99, 0xA2, 0x1D, 0xBD}};
static const GUID GUID_ANCS_CONTROL_POINT = {0x69D1D8F3, 0x45E1, 0x49A8, {0x98, 0x21, 0x9B, 0xBD, 0xFD, 0xAA, 0xD9, 0xD9}};
static const GUID GUID_ANCS_DATA_SOURCE = {0x22EAC6E9, 0x24D6, 0x4BB5, {0xBE, 0x44, 0xB3, 0x6A, 0xCE, 0x7C, 0x7B, 0xFB}};
static const GUID GUID_PRESENCE_SERVICE = {0x0000FFF0, 0x0000, 0x1000, {0x80, 0x00, 0x00, 0x80, 0x5F, 0x9B, 0x34, 0xFB}};
static const GUID GUID_PRESENCE_CHAR = {0x0000FFF1, 0x0000, 0x1000, {0x80, 0x00, 0x00, 0x80, 0x5F, 0x9B, 0x34, 0xFB}};

enum : uint8_t {
    ANCS_AD_TYPE_SERVICE_SOLICITATION_128 = 0x15,
    ANCS_EVENT_ADDED = 0,
    ANCS_EVENT_MODIFIED = 1,
    ANCS_EVENT_REMOVED = 2,
    ANCS_CMD_GET_NOTIFICATION_ATTRIBUTES = 0x00,
    ANCS_ATTR_APP_IDENTIFIER = 0,
    ANCS_ATTR_TITLE = 1,
    ANCS_ATTR_SUBTITLE = 2,
    ANCS_ATTR_MESSAGE = 3,
    ANCS_MAX_ATTR_LEN = 255,
    ANCS_REQUESTED_ATTR_COUNT = 4,
};

struct NsEvent {
    uint8_t eventId = 0;
    uint8_t flags = 0;
    uint8_t category = 0;
    uint32_t uid = 0;
    bool isPreExisting() const { return (flags & 0x04) != 0; }
    bool shouldFetchAttributes() const {
        return (eventId == ANCS_EVENT_ADDED || eventId == ANCS_EVENT_MODIFIED) && !isPreExisting();
    }
};

bool parse_ns_event(const uint8_t* data, size_t len, NsEvent& out);
std::vector<uint8_t> build_get_attributes_request(const uint8_t rawUid[4]);

struct AncsAttributes {
    uint32_t uid = 0;
    bool hasApp = false, hasTitle = false, hasSubtitle = false, hasMessage = false;
    std::string app, title, subtitle, message;
    std::string fullText() const; // title/subtitle/message joined by \n, skipping blanks
};

enum class ParseStatus { Incomplete, Complete, Invalid };
ParseStatus parse_ds_response(const std::vector<uint8_t>& data, int expectedTuples, AncsAttributes& out, size_t& consumed);

const wchar_t* ancs_event_name(uint8_t id);
