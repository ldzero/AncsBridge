#pragma once
#include "winrt_base.h"
#include <string>
#include <vector>

std::wstring app_data_dir();      // %LOCALAPPDATA%\AncsBridge (created on demand)
void log_line(const char* tag, const std::string& msg);
std::string fmt(const char* fmt, ...);

// IBuffer <-> bytes via Windows.Storage.Streams.Buffer
HRESULT make_buffer(const uint8_t* data, uint32_t len, void** outBuffer);
HRESULT buffer_bytes(void* buffer, std::vector<uint8_t>& out);

std::string guid_to_string(const GUID& g);
