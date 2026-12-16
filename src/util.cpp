#include "util.h"
#include "winrt_gen.h"
#include <cstdarg>
#include <cstdio>
#include <mutex>

static std::mutex g_logMutex;

static std::wstring get_local_appdata() {
    wchar_t buf[MAX_PATH * 2] = {};
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", buf, MAX_PATH * 2);
    if (n == 0 || n >= MAX_PATH * 2) return L".";
    return std::wstring(buf, n);
}

std::wstring app_data_dir() {
    static std::wstring dir;
    if (dir.empty()) {
        dir = get_local_appdata() + L"\\AncsBridge";
        CreateDirectoryW(dir.c_str(), nullptr);
    }
    return dir;
}

std::string fmt(const char* f, ...) {
    char buf[2048];
    va_list ap;
    va_start(ap, f);
    vsnprintf(buf, sizeof(buf), f, ap);
    va_end(ap);
    return std::string(buf);
}

void log_line(const char* tag, const std::string& msg) {
    SYSTEMTIME st;
    GetLocalTime(&st);
    std::string line = fmt("[%02d:%02d:%02d.%03d][%s] ", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, tag) + msg;
    {
        std::lock_guard<std::mutex> lock(g_logMutex);
        FILE* fp = nullptr;
        std::wstring path = app_data_dir() + L"\\ancsbridge.log";
        if (_wfopen_s(&fp, path.c_str(), L"ab") == 0 && fp) {
            // rotate if too big
            // (kept simple: a fresh log per run would be nicer, but append is fine for now)
            fwrite(line.data(), 1, line.size(), fp);
            fputc('\n', fp);
            fclose(fp);
        }
    }
    OutputDebugStringA((line + "\n").c_str());
    // also print to console if attached
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    if (hOut && hOut != INVALID_HANDLE_VALUE) {
        DWORD written = 0;
        DWORD mode = 0;
        if (GetConsoleMode(hOut, &mode)) {
            WriteFile(hOut, line.data(), (DWORD)line.size(), &written, nullptr);
            WriteFile(hOut, "\n", 1, &written, nullptr);
        }
    }
}

HRESULT make_buffer(const uint8_t* data, uint32_t len, void** outBuffer) {
    if (!outBuffer) return E_POINTER;
    *outBuffer = nullptr;
    ComPtr<IBufferFactory> factory;
    HRESULT hr = act_factory(L"Windows.Storage.Streams.Buffer", IID_IBufferFactory, factory.put());
    if (FAILED(hr)) return hr;
    ComPtr<IBuffer> buf;
    hr = factory->Create(len == 0 ? 1 : len, buf.put_void());
    if (FAILED(hr) || !buf) return FAILED(hr) ? hr : E_FAIL;
    if (len > 0 && data) {
        ComPtr<IBufferByteAccess> ba;
        hr = buf.as(IID_IBufferByteAccess, ba);
        if (FAILED(hr)) return hr;
        uint8_t* p = nullptr;
        hr = ba->Buffer(&p);
        if (FAILED(hr) || !p) return FAILED(hr) ? hr : E_FAIL;
        memcpy(p, data, len);
    }
    hr = buf->SetLength(len);
    if (FAILED(hr)) return hr;
    *outBuffer = buf.detach();
    return S_OK;
}

HRESULT buffer_bytes(void* buffer, std::vector<uint8_t>& out) {
    out.clear();
    if (!buffer) return E_POINTER;
    IBuffer* buf = (IBuffer*)buffer;
    uint32_t len = 0;
    HRESULT hr = buf->Length(&len);
    if (FAILED(hr)) return hr;
    if (len == 0) return S_OK;
    ComPtr<IBufferByteAccess> ba;
    hr = ((RtUnknown*)buffer)->QueryInterface(&IID_IBufferByteAccess, (void**)ba.put());
    if (FAILED(hr) || !ba) return FAILED(hr) ? hr : E_FAIL;
    uint8_t* p = nullptr;
    hr = ba->Buffer(&p);
    if (FAILED(hr) || !p) return FAILED(hr) ? hr : E_FAIL;
    out.assign(p, p + len);
    return S_OK;
}

std::string guid_to_string(const GUID& g) {
    return fmt("%08lX-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X",
               (unsigned long)g.Data1, g.Data2, g.Data3,
               g.Data4[0], g.Data4[1], g.Data4[2], g.Data4[3], g.Data4[4], g.Data4[5], g.Data4[6], g.Data4[7]);
}
