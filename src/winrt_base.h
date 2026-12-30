// Minimal hand-written WinRT ABI plumbing for MinGW-w64 C++17.
// Only what this app needs: RtInspectable/RtUnknown, RtAsyncInfo/RtAsyncOp,
// IVector/IVectorView, HSTRING helpers, IBuffer <-> bytes, delegates.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <roapi.h>
#include <winstring.h>

#include <atomic>
#include <cstdint>
#include <cstring>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

// Named with Rt* prefix to avoid clashes with COM interfaces in windows.h (IUnknown etc).
struct RtUnknown {
    virtual HRESULT STDMETHODCALLTYPE QueryInterface(const GUID* riid, void** ppv) = 0;
    virtual ULONG STDMETHODCALLTYPE AddRef() = 0;
    virtual ULONG STDMETHODCALLTYPE Release() = 0;
};

struct RtInspectable : RtUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetIids(ULONG* count, GUID** iids) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetRuntimeClassName(HSTRING* name) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetTrustLevel(int32_t* level) = 0;
};

// IAsyncInfo: {00000036-0000-0000-C000-000000000046}
static const GUID IID_RtAsyncInfo = {0x00000036, 0x0000, 0x0000, {0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};
struct RtAsyncInfo : RtInspectable {
    virtual HRESULT STDMETHODCALLTYPE Id(uint32_t*) = 0;
    virtual HRESULT STDMETHODCALLTYPE Status(int32_t*) = 0;
    virtual HRESULT STDMETHODCALLTYPE ErrorCode(HRESULT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE Cancel() = 0;
    virtual HRESULT STDMETHODCALLTYPE Close() = 0;
};

// Non-generic layout of IAsyncOperation<T> (base RtInspectable + SetCompleted/Completed/GetResults).
struct RtAsyncOp : RtInspectable {
    virtual HRESULT STDMETHODCALLTYPE SetCompleted(void*) = 0;
    virtual HRESULT STDMETHODCALLTYPE Completed(void**) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetResults(void*) = 0;
};

// IClosable: {30d5a829-7fa4-4026-83bb-d75bae4ea99e}
static const GUID IID_RtClosable = {0x30d5a829, 0x7fa4, 0x4026, {0x83, 0xbb, 0xd7, 0x5b, 0xae, 0x4e, 0xa9, 0x9e}};
struct RtClosable : RtInspectable {
    virtual HRESULT STDMETHODCALLTYPE Close() = 0;
};

// IVectorView<T>: base RtInspectable + GetAt, Size, IndexOf, GetMany
template <typename T>
struct IVectorView : RtInspectable {
    virtual HRESULT STDMETHODCALLTYPE GetAt(uint32_t index, T* out) = 0;
    virtual HRESULT STDMETHODCALLTYPE Size(uint32_t* out) = 0;
    virtual HRESULT STDMETHODCALLTYPE IndexOf(T value, uint32_t* index, bool* found) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetMany(uint32_t start, uint32_t count, T* items, uint32_t* actual) = 0;
};

// IVector<T>: base RtInspectable + GetAt, Size, GetView, IndexOf, SetAt, InsertAt, RemoveAt,
// Append, RemoveAtEnd, Clear, GetMany, ReplaceAll
template <typename T>
struct IVector : RtInspectable {
    virtual HRESULT STDMETHODCALLTYPE GetAt(uint32_t index, T* out) = 0;
    virtual HRESULT STDMETHODCALLTYPE Size(uint32_t* out) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetView(void** out) = 0;
    virtual HRESULT STDMETHODCALLTYPE IndexOf(T value, uint32_t* index, bool* found) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetAt(uint32_t index, T value) = 0;
    virtual HRESULT STDMETHODCALLTYPE InsertAt(uint32_t index, T value) = 0;
    virtual HRESULT STDMETHODCALLTYPE RemoveAt(uint32_t index) = 0;
    virtual HRESULT STDMETHODCALLTYPE Append(T value) = 0;
    virtual HRESULT STDMETHODCALLTYPE RemoveAtEnd() = 0;
    virtual HRESULT STDMETHODCALLTYPE Clear() = 0;
    virtual HRESULT STDMETHODCALLTYPE GetMany(uint32_t start, uint32_t count, T* items, uint32_t* actual) = 0;
    virtual HRESULT STDMETHODCALLTYPE ReplaceAll(uint32_t count, const T* items) = 0;
};

// TypedEventHandler<TSender, TArgs>: IUnknown + Invoke(sender, args).
// Per the WinRT ABI (and windows-rs' TypedEventHandler_Vtbl) delegates are IUnknown-based,
// NOT IInspectable-based: vtable = [QueryInterface, AddRef, Release, Invoke].
struct ITypedEventHandler : RtUnknown {
    virtual HRESULT STDMETHODCALLTYPE Invoke(void* sender, void* args) = 0;
};

// Tiny intrusive COM pointer. Adopts the raw pointer (does not AddRef).
template <typename T>
class ComPtr {
public:
    ComPtr() = default;
    explicit ComPtr(T* p) : p_(p) {}
    ~ComPtr() { reset(); }
    ComPtr(const ComPtr& o) : p_(o.p_) { if (p_) ((RtUnknown*)p_)->AddRef(); }
    ComPtr(ComPtr&& o) noexcept : p_(o.p_) { o.p_ = nullptr; }
    ComPtr& operator=(const ComPtr& o) {
        if (this != &o) { reset(); p_ = o.p_; if (p_) ((RtUnknown*)p_)->AddRef(); }
        return *this;
    }
    ComPtr& operator=(ComPtr&& o) noexcept {
        if (this != &o) { reset(); p_ = o.p_; o.p_ = nullptr; }
        return *this;
    }
    ComPtr& operator=(T* p) { reset(); p_ = p; return *this; }
    void reset() { if (p_) { ((RtUnknown*)p_)->Release(); p_ = nullptr; } }
    T* get() const { return p_; }
    T* operator->() const { return p_; }
    explicit operator bool() const { return p_ != nullptr; }
    void** put_void() { reset(); return (void**)&p_; }
    T** put() { reset(); return &p_; }
    T* detach() { T* t = p_; p_ = nullptr; return t; }
    template <typename U>
    HRESULT as(const GUID& iid, ComPtr<U>& out) const {
        out.reset();
        if (!p_) return E_POINTER;
        void* pp = nullptr;
        HRESULT hr = ((RtUnknown*)p_)->QueryInterface(&iid, &pp);
        if (SUCCEEDED(hr)) out = (U*)pp;
        return hr;
    }
private:
    T* p_ = nullptr;
};

// ------------------------- HSTRING helpers -------------------------
class HStr {
public:
    HStr() = default;
    explicit HStr(const wchar_t* s) {
        if (s) WindowsCreateString(s, (UINT32)wcslen(s), &h_);
    }
    explicit HStr(const std::wstring& s) {
        WindowsCreateString(s.c_str(), (UINT32)s.size(), &h_);
    }
    ~HStr() { reset(); }
    HStr(const HStr&) = delete;
    HStr& operator=(const HStr&) = delete;
    HStr(HStr&& o) noexcept : h_(o.h_) { o.h_ = nullptr; }
    HStr& operator=(HStr&& o) noexcept { if (this != &o) { reset(); h_ = o.h_; o.h_ = nullptr; } return *this; }
    void reset() { if (h_) { WindowsDeleteString(h_); h_ = nullptr; } }
    HSTRING get() const { return h_; }
    operator HSTRING() const { return h_; }
    void* v() const { return (void*)h_; }
    std::wstring str() const {
        if (!h_) return L"";
        UINT32 len = 0;
        const wchar_t* p = WindowsGetStringRawBuffer(h_, &len);
        return std::wstring(p ? p : L"", len);
    }
    static HStr adopt(HSTRING h) { HStr s; s.h_ = h; return s; }
private:
    HSTRING h_ = nullptr;
};

inline std::wstring utf8_to_wstr(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}
inline std::string wstr_to_utf8(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr);
    return s;
}
inline std::string hstring_to_utf8(HSTRING h) {
    if (!h) return "";
    UINT32 len = 0;
    const wchar_t* p = WindowsGetStringRawBuffer(h, &len);
    return wstr_to_utf8(std::wstring(p ? p : L"", len));
}

// ------------------------- activation / async -------------------------
template <typename T>
HRESULT act_factory(const wchar_t* cls, const GUID& iid, T** out) {
    HSTRING hs = nullptr;
    HRESULT hr = WindowsCreateString(cls, (UINT32)wcslen(cls), &hs);
    if (FAILED(hr)) return hr;
    hr = RoGetActivationFactory(hs, iid, (void**)out);
    WindowsDeleteString(hs);
    return hr;
}

inline HRESULT act_instance(const wchar_t* cls, const GUID& iid, void** out) {
    HSTRING hs = nullptr;
    HRESULT hr = WindowsCreateString(cls, (UINT32)wcslen(cls), &hs);
    if (FAILED(hr)) return hr;
    void* inst = nullptr;
    hr = RoActivateInstance(hs, (IInspectable**)&inst);
    WindowsDeleteString(hs);
    if (SUCCEEDED(hr) && inst) {
        hr = ((RtUnknown*)inst)->QueryInterface(&iid, out);
        ((RtUnknown*)inst)->Release();
    }
    return hr;
}

// Await an IAsyncOperation: poll IAsyncInfo::Status, then GetResults.
// Consumes (releases) rawOp. When stop is signalled, cancel the operation and return promptly
// instead of waiting out the full timeout (critical for keeping the UI responsive on restart).
template <typename T>
HRESULT await_op(void* rawOp, DWORD timeoutMs, T* outResult, const std::atomic<bool>* stop = nullptr) {
    if (!rawOp) return E_POINTER;
    RtUnknown* unk = (RtUnknown*)rawOp;
    RtAsyncInfo* info = nullptr;
    HRESULT hr = unk->QueryInterface(&IID_RtAsyncInfo, (void**)&info);
    if (SUCCEEDED(hr) && info) {
        DWORD start = GetTickCount();
        int32_t status = 0;
        for (;;) {
            hr = info->Status(&status);
            if (FAILED(hr) || status != 0) break; // 0 = Started
            if (stop && stop->load()) {
                info->Cancel();
                hr = HRESULT_FROM_WIN32(ERROR_OPERATION_ABORTED);
                break;
            }
            if (GetTickCount() - start > timeoutMs) {
                info->Cancel();
                hr = HRESULT_FROM_WIN32(ERROR_TIMEOUT);
                break;
            }
            Sleep(5);
        }
        info->Release();
        if (SUCCEEDED(hr) && status != 1) hr = E_FAIL; // 1 = Completed
        if (SUCCEEDED(hr)) hr = ((RtAsyncOp*)rawOp)->GetResults(outResult);
    }
    unk->Release();
    return hr;
}

// ------------------------- IBuffer access -------------------------
// IBufferByteAccess: native COM interop interface {905a0fef-bc53-11df-8c49-001e4fc686da}
static const GUID IID_IBufferByteAccess = {0x905a0fef, 0xbc53, 0x11df, {0x8c, 0x49, 0x00, 0x1e, 0x4f, 0xc6, 0x86, 0xda}};
struct IBufferByteAccess : RtUnknown {
    virtual HRESULT STDMETHODCALLTYPE Buffer(uint8_t** out) = 0;
};
// ------------------------- delegate base -------------------------
static const GUID IID_RtIUnknown = {0x00000000, 0x0000, 0x0000, {0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};
static const GUID IID_RtIInspectable = {0xaf86e2e0, 0xb12d, 0x4c6a, {0x9c, 0x5a, 0xd7, 0xaa, 0x65, 0x10, 0x1e, 0x90}};
static const GUID IID_RtIAgileObject = {0x94ea2b94, 0xe9cc, 0x49e0, {0xc0, 0xff, 0xee, 0x64, 0xca, 0x8f, 0x5b, 0x90}};
static const GUID IID_RtINoMarshal = {0xecc8691b, 0xc1db, 0x4dc0, {0x85, 0x5e, 0x65, 0xf6, 0xc5, 0x51, 0xaf, 0x49}};
static const GUID IID_RtIMarshal = {0x00000003, 0x0000, 0x0000, {0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};

#include <cstdio>
static bool g_delegateTrace = false;

// Well-known parameterized delegate IIDs (observed via QI from the OS event sources):
//   TypedEventHandler<GattLocalCharacteristic, GattReadRequestedEventArgs>
static const GUID IID_TypedEventHandler_ReadRequested = {0x218a3e4a, 0xaa9d, 0x500e, {0xbc, 0xa7, 0x04, 0x77, 0x51, 0xbb, 0x10, 0xa3}};

// Implements IInspectable + ITypedEventHandler::Invoke (agile, inline object).
// QI policy: S_OK for IUnknown / IInspectable / IAgileObject / the requested delegate IID (or any
// non-blocklisted IID when no explicit delegate IID was given); E_NOINTERFACE for INoMarshal and
// IMarshal - WinRT treats objects that claim INoMarshal as non-marshalable and rejects the event
// registration with CO_E_NOT_SUPPORTED (0x80004021).
class DelegateBase : public ITypedEventHandler {
public:
    explicit DelegateBase(std::function<HRESULT(void*, void*)> fn, const GUID* delegateIid = nullptr)
        : fn_(std::move(fn)), delegateIid_(delegateIid) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(const GUID* riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (!riid) return E_INVALIDARG;
        if (memcmp(riid, &IID_RtINoMarshal, sizeof(GUID)) == 0 ||
            memcmp(riid, &IID_RtIMarshal, sizeof(GUID)) == 0)
            return E_NOINTERFACE;
        bool accept = memcmp(riid, &IID_RtIUnknown, sizeof(GUID)) == 0 ||
                      memcmp(riid, &IID_RtIInspectable, sizeof(GUID)) == 0 ||
                      memcmp(riid, &IID_RtIAgileObject, sizeof(GUID)) == 0 ||
                      memcmp(riid, &IID_TypedEventHandler_ReadRequested, sizeof(GUID)) == 0;
        if (delegateIid_ && memcmp(riid, delegateIid_, sizeof(GUID)) == 0) accept = true;
        // Fallback for unknown parameterized WinRT delegate IIDs: they are SHA-1 derived
        // (GUID version nibble 5). Only used when no explicit delegate IID was given.
        bool fallback = false;
        if (!accept && !delegateIid_ && ((riid->Data3 >> 12) & 0xF) == 5) { accept = true; fallback = true; }
        if (!accept) return E_NOINTERFACE;
        if (fallback) {
            // The OS may probe the object with more than one type: once the first query succeeded
            // (we handed out a pointer for it), refuse a *different* delegate-looking IID.
            // Accepting several distinct interface identities for one object confuses the
            // Bluetooth stack on re-subscription (crash inside Windows.Devices.Bluetooth.dll).
            std::lock_guard<std::mutex> lk(mu_);
            if (acceptedIid_ == nullptr) {
                acceptedIid_ = riid;
            } else if (memcmp(acceptedIid_, riid, sizeof(GUID)) != 0) {
                return E_NOINTERFACE;
            }
        }
        *ppv = static_cast<RtUnknown*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs_; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG r = --refs_;
        if (r == 0) delete this;
        return r;
    }
    HRESULT STDMETHODCALLTYPE Invoke(void* sender, void* args) override {
        if (!fn_) return S_OK;
        HRESULT hr = S_OK;
        try { hr = fn_(sender, args); } catch (...) { hr = E_FAIL; }
        return hr;
    }
private:
    mutable std::mutex mu_;
    const GUID* acceptedIid_ = nullptr;
    std::atomic<ULONG> refs_{1};
    std::function<HRESULT(void*, void*)> fn_;
    const GUID* delegateIid_ = nullptr;
};
