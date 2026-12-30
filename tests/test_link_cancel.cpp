// Unit test: await_op honours stop cancellation promptly (v1.1.3 UI responsiveness fix).
#include "../src/winrt_base.h"
#include <atomic>
#include <cstdio>
#include <cstring>
#include <thread>

namespace {

struct SharedFake {
    std::atomic<bool> cancelCalled{false};
    std::atomic<int32_t> status{0};
    std::atomic<bool>* cancelFlag = nullptr;
};

struct FakeAsyncInfo : RtAsyncInfo {
    SharedFake* s = nullptr;
    std::atomic<ULONG> refs{1};

    HRESULT STDMETHODCALLTYPE QueryInterface(const GUID* riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (memcmp(riid, &IID_RtAsyncInfo, sizeof(GUID)) == 0 ||
            memcmp(riid, &IID_RtIUnknown, sizeof(GUID)) == 0) {
            *ppv = static_cast<RtAsyncInfo*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG r = --refs;
        if (r == 0) delete this;
        return r;
    }
    HRESULT STDMETHODCALLTYPE GetIids(ULONG*, GUID**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetRuntimeClassName(HSTRING*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetTrustLevel(int32_t*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Id(uint32_t* v) override { if (v) *v = 0; return S_OK; }
    HRESULT STDMETHODCALLTYPE Status(int32_t* v) override { if (v) *v = s->status.load(); return S_OK; }
    HRESULT STDMETHODCALLTYPE ErrorCode(HRESULT* v) override { if (v) *v = S_OK; return S_OK; }
    HRESULT STDMETHODCALLTYPE Cancel() override {
        s->cancelCalled = true;
        s->status = 3; // Cancelled
        if (s->cancelFlag) *s->cancelFlag = true;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Close() override { return S_OK; }
};

struct FakeAsyncOp : RtAsyncOp {
    SharedFake* s = nullptr;
    std::atomic<ULONG> refs{1};

    HRESULT STDMETHODCALLTYPE QueryInterface(const GUID* riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (memcmp(riid, &IID_RtAsyncInfo, sizeof(GUID)) == 0) {
            auto* info = new FakeAsyncInfo();
            info->s = s;
            *ppv = static_cast<RtAsyncInfo*>(info);
            return S_OK;
        }
        if (memcmp(riid, &IID_RtIUnknown, sizeof(GUID)) == 0) {
            *ppv = static_cast<RtUnknown*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG r = --refs;
        if (r == 0) delete this;
        return r;
    }
    HRESULT STDMETHODCALLTYPE GetIids(ULONG*, GUID**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetRuntimeClassName(HSTRING*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetTrustLevel(int32_t*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetCompleted(void*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Completed(void**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetResults(void*) override { return E_NOTIMPL; }
};

} // namespace

int wmain() {
    int fail = 0;
    auto expect = [&](const char* name, bool got) {
        printf("%-32s %s\n", name, got ? "OK" : "FAIL");
        if (!got) fail++;
    };

    // 1. stop cancels a long-running operation well before its 10 s timeout.
    {
        SharedFake shared;
        std::atomic<bool> stop{false};
        shared.cancelFlag = &stop;
        auto* op = new FakeAsyncOp();
        op->s = &shared;
        HRESULT hr = S_OK;
        DWORD t0 = GetTickCount();
        std::thread th([&] { hr = await_op(op, 10000, (void*)nullptr, &stop); });
        Sleep(60);
        stop = true;
        th.join();
        DWORD elapsed = GetTickCount() - t0;
        expect("stop returns abort HRESULT", hr == HRESULT_FROM_WIN32(ERROR_OPERATION_ABORTED));
        expect("stop cancels IAsyncInfo", shared.cancelCalled.load());
        expect("stop responds under 1s", elapsed < 1000);
        printf("  elapsed=%lums\n", (unsigned long)elapsed);
    }

    // 2. timeout still cancels the operation as before.
    {
        SharedFake shared;
        auto* op = new FakeAsyncOp();
        op->s = &shared;
        DWORD t0 = GetTickCount();
        HRESULT hr = await_op(op, 100, (void*)nullptr);
        DWORD elapsed = GetTickCount() - t0;
        expect("timeout returns timeout HRESULT", hr == HRESULT_FROM_WIN32(ERROR_TIMEOUT));
        expect("timeout cancels IAsyncInfo", shared.cancelCalled.load());
        expect("timeout respects 100ms", elapsed < 1000);
    }

    printf(fail ? "FAILED (%d)\n" : "All tests passed.\n", fail);
    return fail ? 1 : 0;
}
