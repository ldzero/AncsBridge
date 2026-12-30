// BLE peripheral + ANCS central-session logic, ported from smspop-ble (Rust).
#include "link.h"
#include "ancs.h"
#include "winrt_gen.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>

namespace {

const int32_t ENUM_STATUS_SUCCESS = 0;
const int32_t GATT_ADVERTISEMENT_STARTED = 2;
const int32_t GATT_PROP_READ = 2;
const int32_t GATT_PROTECTION_ENCRYPTION_REQUIRED = 2;
const int32_t CCCD_NOTIFY = 1;
const int32_t CCCD_NONE = 0;
const int32_t WRITE_WITH_RESPONSE = 0;
const int32_t SESSION_STATUS_ACTIVE = 1;
const int32_t CONNECTION_CONNECTED = 1;

std::string hr_str(HRESULT hr) {
    return fmt("0x%08lX", (unsigned long)hr);
}

bool sleep_stop(DWORD ms, const std::atomic<bool>& stop) {
    DWORD end = GetTickCount() + ms;
    for (;;) {
        if (stop.load()) return false;
        DWORD now = GetTickCount();
        if ((int)(end - now) <= 0) return true;
        DWORD rem = end - now;
        Sleep(rem < 50 ? rem : 50);
    }
}

// Tracks WinRT callbacks currently executing inside our delegates. Before a delegate object is
// destroyed we must wait for in-flight invocations to leave: the Bluetooth stack may otherwise
// call into a freed object (0xC0000005 inside Windows.Devices.Bluetooth.dll).
struct InFlight {
    std::mutex m;
    std::condition_variable cv;
    std::atomic<int> count{0};
    void enter() { ++count; }
    void leave() {
        if (--count == 0) {
            std::lock_guard<std::mutex> lk(m);
            cv.notify_all();
        }
    }
    void drain() {
        std::unique_lock<std::mutex> lk(m);
        cv.wait(lk, [&] { return count.load() == 0; });
    }
};

struct InFlightGuard {
    std::shared_ptr<InFlight> f;
    explicit InFlightGuard(std::shared_ptr<InFlight> p) : f(std::move(p)) { if (f) f->enter(); }
    ~InFlightGuard() { if (f) f->leave(); }
};

struct Discovered {
    ComPtr<IBluetoothLEDevice> device;
    std::string id;
    std::string name;
    bool connected = false;
};

bool is_connected(const ComPtr<IBluetoothLEDevice>& device) {
    if (!device) return false;
    int32_t st = 0;
    if (FAILED(device->ConnectionStatus(&st))) return false;
    return st == CONNECTION_CONNECTED;
}

// --------------------------- discovery ---------------------------
bool find_devices(const std::atomic<bool>& stop, std::vector<Discovered>& out, DWORD timeoutMs) {
    out.clear();
    ComPtr<IGattDeviceServiceStatics> svcStatics;
    HRESULT hr = act_factory(L"Windows.Devices.Bluetooth.GenericAttributeProfile.GattDeviceService",
                             IID_IGattDeviceServiceStatics, svcStatics.put());
    if (FAILED(hr) || !svcStatics) {
        log_line("BLE", "取 GattDeviceService statics 失败 " + hr_str(hr));
        return false;
    }
    HSTRING sel = nullptr;
    hr = svcStatics->GetDeviceSelectorFromUuid(GUID_ANCS_SERVICE, (void**)&sel);
    if (FAILED(hr) || !sel) {
        log_line("BLE", "取 ANCS 设备选择器失败 " + hr_str(hr));
        return false;
    }

    DWORD start = GetTickCount();
    for (;;) {
        if (stop.load()) { WindowsDeleteString(sel); return false; }

        ComPtr<IDeviceInformationStatics> diStatics;
        hr = act_factory(L"Windows.Devices.Enumeration.DeviceInformation",
                         IID_IDeviceInformationStatics, diStatics.put());
        if (SUCCEEDED(hr) && diStatics) {
            void* op = nullptr;
            hr = diStatics->FindAllAsyncAqsFilter((void*)sel, &op);
            void* vecRaw = nullptr;
            if (SUCCEEDED(hr) && op) hr = await_op(op, 8000, &vecRaw, &stop);

            if (SUCCEEDED(hr) && vecRaw) {
                auto* vec = (IVectorView<void*>*)vecRaw;
                uint32_t count = 0;
                vec->Size(&count);
                ComPtr<IBluetoothLEDeviceStatics> devStatics;
                act_factory(L"Windows.Devices.Bluetooth.BluetoothLEDevice",
                            IID_IBluetoothLEDeviceStatics, devStatics.put());
                for (uint32_t i = 0; i < count && devStatics && !stop.load(); i++) {
                    void* diRaw = nullptr;
                    if (FAILED(vec->GetAt(i, &diRaw)) || !diRaw) continue;
                    HSTRING idH = nullptr;
                    HRESULT h2 = ((IDeviceInformation*)diRaw)->Id((void**)&idH);
                    if (SUCCEEDED(h2) && idH) {
                        void* op2 = nullptr;
                        h2 = devStatics->FromIdAsync((void*)idH, &op2);
                        WindowsDeleteString(idH);
                        void* devRaw = nullptr;
                        if (SUCCEEDED(h2) && op2) h2 = await_op(op2, 8000, &devRaw, &stop);
                        if (SUCCEEDED(h2) && devRaw) {
                            ComPtr<IBluetoothLEDevice> dev;
                            ((RtUnknown*)devRaw)->QueryInterface(&IID_IBluetoothLEDevice, (void**)dev.put());
                            ((RtUnknown*)devRaw)->Release();
                            if (dev) {
                                Discovered d;
                                d.device = dev;
                                uint64_t addr = 0;
                                if (SUCCEEDED(dev->BluetoothAddress(&addr))) d.id = fmt("%012llX", (unsigned long long)addr);
                                HSTRING nameH = nullptr;
                                if (SUCCEEDED(dev->Name((void**)&nameH)) && nameH) {
                                    d.name = hstring_to_utf8(nameH);
                                    WindowsDeleteString(nameH);
                                }
                                d.connected = is_connected(dev);
                                log_line("BLE", fmt("发现 ANCS 候选 [%u] name=%s address=%s connected=%d",
                                                    i, d.name.c_str(), d.id.c_str(), (int)d.connected));
                                out.push_back(std::move(d));
                            }
                        }
                    }
                    ((RtUnknown*)diRaw)->Release();
                }
                ((RtUnknown*)vecRaw)->Release();
            } else {
                log_line("BLE", "FindAllAsyncAqsFilter 失败 " + hr_str(hr));
            }
        } else {
            log_line("BLE", "取 DeviceInformation statics 失败 " + hr_str(hr));
        }

        if (!out.empty()) { WindowsDeleteString(sel); return true; }
        if ((DWORD)(GetTickCount() - start) > timeoutMs) {
            WindowsDeleteString(sel);
            return false;
        }
        if (!sleep_stop(5000, stop)) { WindowsDeleteString(sel); return false; }
    }
}

void wait_for_connection(const ComPtr<IBluetoothLEDevice>& device, DWORD timeoutMs, const std::atomic<bool>& stop) {
    if (is_connected(device)) return;
    DWORD start = GetTickCount();
    while ((DWORD)(GetTickCount() - start) < timeoutMs) {
        if (stop.load()) return;
        if (is_connected(device)) { log_line("BLE", "链路已连上"); return; }
        Sleep(300);
    }
    log_line("BLE", "链路状态未报告已连接（等待链路超时），直接尝试打开 ANCS 会话");
}

bool first_characteristic(const ComPtr<IGattDeviceService>& service, const GUID& uuid, ComPtr<IGattCharacteristic>& out) {
    void* vecRaw = nullptr;
    HRESULT hr = service->GetCharacteristics(uuid, &vecRaw);
    if (FAILED(hr) || !vecRaw) {
        log_line("BLE", "GetCharacteristics 失败 " + hr_str(hr));
        return false;
    }
    auto* vec = (IVectorView<void*>*)vecRaw;
    uint32_t n = 0;
    vec->Size(&n);
    bool ok = false;
    if (n > 0) {
        void* cRaw = nullptr;
        if (SUCCEEDED(vec->GetAt(0, &cRaw)) && cRaw) {
            ((RtUnknown*)cRaw)->QueryInterface(&IID_IGattCharacteristic, (void**)out.put());
            ((RtUnknown*)cRaw)->Release();
            ok = (bool)out;
        }
    } else {
        log_line("BLE", "ANCS 服务里找不到特征 " + guid_to_string(uuid));
    }
    ((RtUnknown*)vecRaw)->Release();
    return ok;
}

bool get_ancs_service(const std::atomic<bool>& abort, bool linkUp,
                      const ComPtr<IBluetoothLEDevice3>& dev3, ComPtr<IGattDeviceService>& out) {
    std::string lastError = "（还没试过）";
    // When the BLE link itself reports disconnected, polling GATT repeatedly cannot succeed;
    // fail fast and let the outer loop re-advertise instead of wasting ~100 s per round.
    int maxAttempts = linkUp ? 8 : 2;
    for (int attempt = 1; attempt <= maxAttempts; attempt++) {
        if (abort.load()) { log_line("BLE", "中止取 ANCS 服务重试"); return false; }
        void* op = nullptr;
        HRESULT hr = dev3->GetGattServicesForUuidWithCacheModeAsync(GUID_ANCS_SERVICE, /*Uncached*/1, &op);
        void* resRaw = nullptr;
        if (SUCCEEDED(hr) && op) hr = await_op(op, 8000, &resRaw, &abort);
        else lastError = "调用失败 " + hr_str(hr);

        if (SUCCEEDED(hr) && resRaw) {
            ComPtr<IGattDeviceServicesResult> res;
            ((RtUnknown*)resRaw)->QueryInterface(&IID_IGattDeviceServicesResult, (void**)res.put());
            ((RtUnknown*)resRaw)->Release();
            if (res) {
                int32_t st = -1;
                if (SUCCEEDED(res->Status(&st))) {
                    if (st == ENUM_STATUS_SUCCESS) {
                        void* svcVecRaw = nullptr;
                        if (SUCCEEDED(res->Services(&svcVecRaw)) && svcVecRaw) {
                            auto* vec = (IVectorView<void*>*)svcVecRaw;
                            uint32_t n = 0;
                            vec->Size(&n);
                            if (n > 0) {
                                void* svcRaw = nullptr;
                                if (SUCCEEDED(vec->GetAt(0, &svcRaw)) && svcRaw) {
                                    ((RtUnknown*)svcRaw)->QueryInterface(&IID_IGattDeviceService, (void**)out.put());
                                    ((RtUnknown*)svcRaw)->Release();
                                    ((RtUnknown*)svcVecRaw)->Release();
                                    if (out) {
                                        log_line("BLE", fmt("取到 ANCS 服务（第 %d 次尝试）", attempt));
                                        return true;
                                    }
                                    lastError = "QueryInterface 失败";
                                } else {
                                    ((RtUnknown*)svcVecRaw)->Release();
                                }
                            } else {
                                ((RtUnknown*)svcVecRaw)->Release();
                                lastError = "服务列表是空的";
                            }
                        } else {
                            lastError = "读 Services 失败";
                        }
                    } else {
                        lastError = fmt("状态 GattCommunicationStatus(%d)", st);
                    }
                } else {
                    lastError = "读 Status 失败";
                }
            }
        } else if (lastError == "（还没试过）" || lastError.find("调用失败") == std::string::npos) {
            lastError = "异步超时或失败 " + hr_str(hr);
        }
        if (abort.load()) { log_line("BLE", "中止取 ANCS 服务重试"); return false; }
        if (attempt < maxAttempts) {
            log_line("BLE", fmt("第 %d 次取 ANCS 服务失败：%s；5s 后重试", attempt, lastError.c_str()));
            if (!sleep_stop(5000, abort)) { log_line("BLE", "中止取 ANCS 服务重试"); return false; }
        } else {
            log_line("BLE", fmt("第 %d 次取 ANCS 服务失败：%s", attempt, lastError.c_str()));
        }
    }
    return false;
}

// --------------------------- write / subscribe ---------------------------
int32_t write_cccd(const ComPtr<IGattCharacteristic>& ch, int32_t value, DWORD timeoutMs,
                   const std::atomic<bool>* stop = nullptr) {
    if (stop && stop->load()) return -1002;
    if (!ch) return -1000;
    void* op = nullptr;
    HRESULT hr = ch->WriteClientCharacteristicConfigurationDescriptorAsync(value, &op);
    if (FAILED(hr) || !op) return -1000;
    int32_t status = -1001;
    hr = await_op(op, timeoutMs, &status, stop);
    return SUCCEEDED(hr) ? status : -1001;
}

// --------------------------- GATT server (presence service) ---------------------------
struct GattServerHost {
    ComPtr<IGattServiceProvider> provider;
    ComPtr<IGattServiceProviderAdvertisingParameters> advParams;
    ComPtr<IGattLocalCharacteristic> characteristic;
    ComPtr<DelegateBase> readHandler;
    std::shared_ptr<InFlight> readInFlight = std::make_shared<InFlight>();
    int64_t readToken = 0;

    bool start(const std::atomic<bool>& abort) {
        log_line("GATT", "开始创建 presence GATT 服务…");
        ComPtr<IGattServiceProviderStatics> statics;
        HRESULT hr = act_factory(L"Windows.Devices.Bluetooth.GenericAttributeProfile.GattServiceProvider",
                                 IID_IGattServiceProviderStatics, statics.put());
        if (FAILED(hr) || !statics) {
            log_line("GATT", "取 GattServiceProvider statics 失败 " + hr_str(hr));
            return false;
        }
        void* op = nullptr;
        hr = statics->CreateAsync(GUID_PRESENCE_SERVICE, &op);
        if (FAILED(hr) || !op) { log_line("GATT", "CreateAsync 失败 " + hr_str(hr)); return false; }
        void* resRaw = nullptr;
        hr = await_op(op, 8000, &resRaw);
        if (FAILED(hr) || !resRaw) { log_line("GATT", "CreateAsync 超时/失败 " + hr_str(hr)); return false; }

        ComPtr<IGattServiceProviderResult> res;
        ((RtUnknown*)resRaw)->QueryInterface(&IID_IGattServiceProviderResult, (void**)res.put());
        ((RtUnknown*)resRaw)->Release();
        if (!res) { log_line("GATT", "QI IGattServiceProviderResult 失败"); return false; }
        int32_t err = -1;
        res->Error(&err);
        void* provRaw = nullptr;
        res->ServiceProvider(&provRaw);
        if (err != 0 || !provRaw) {
            log_line("GATT", fmt("GattServiceProvider.Create 失败 BluetoothError(%d)", err));
            if (provRaw) ((RtUnknown*)provRaw)->Release();
            return false;
        }
        ((RtUnknown*)provRaw)->QueryInterface(&IID_IGattServiceProvider, (void**)provider.put());
        ((RtUnknown*)provRaw)->Release();
        if (!provider) { log_line("GATT", "QI IGattServiceProvider 失败"); return false; }

        void* paramsRaw = nullptr;
        hr = act_instance(L"Windows.Devices.Bluetooth.GenericAttributeProfile.GattLocalCharacteristicParameters",
                          IID_IGattLocalCharacteristicParameters, &paramsRaw);
        if (FAILED(hr) || !paramsRaw) { log_line("GATT", "创建特征参数失败 " + hr_str(hr)); return false; }
        auto* params = (IGattLocalCharacteristicParameters*)paramsRaw;
        params->SetCharacteristicProperties(GATT_PROP_READ);
        params->SetReadProtectionLevel(GATT_PROTECTION_ENCRYPTION_REQUIRED);
        HStr desc(L"AncsBridge presence");
        params->SetUserDescription(desc.v());

        void* svcRaw = nullptr;
        hr = provider->Service(&svcRaw);
        ComPtr<IGattLocalService> localService;
        if (SUCCEEDED(hr) && svcRaw) {
            ((RtUnknown*)svcRaw)->QueryInterface(&IID_IGattLocalService, (void**)localService.put());
            ((RtUnknown*)svcRaw)->Release();
        }
        if (!localService) { ((RtUnknown*)paramsRaw)->Release(); log_line("GATT", "取 GattLocalService 失败"); return false; }

        void* op2 = nullptr;
        hr = localService->CreateCharacteristicAsync(GUID_PRESENCE_CHAR, paramsRaw, &op2);
        ((RtUnknown*)paramsRaw)->Release();
        if (FAILED(hr) || !op2) { log_line("GATT", "CreateCharacteristicAsync 失败 " + hr_str(hr)); return false; }
        void* cResRaw = nullptr;
        hr = await_op(op2, 8000, &cResRaw, &abort);
        if (FAILED(hr) || !cResRaw) { log_line("GATT", "CreateCharacteristicAsync 超时/失败 " + hr_str(hr)); return false; }
        ComPtr<IGattLocalCharacteristicResult> cres;
        ((RtUnknown*)cResRaw)->QueryInterface(&IID_IGattLocalCharacteristicResult, (void**)cres.put());
        ((RtUnknown*)cResRaw)->Release();
        if (!cres) { log_line("GATT", "QI IGattLocalCharacteristicResult 失败"); return false; }
        int32_t cerr = -1;
        cres->Error(&cerr);
        void* cRaw = nullptr;
        cres->Characteristic(&cRaw);
        if (cerr != 0 || !cRaw) {
            log_line("GATT", fmt("创建 presence 特征失败 BluetoothError(%d)", cerr));
            if (cRaw) ((RtUnknown*)cRaw)->Release();
            return false;
        }
        ((RtUnknown*)cRaw)->QueryInterface(&IID_IGattLocalCharacteristic, (void**)characteristic.put());
        ((RtUnknown*)cRaw)->Release();
        if (!characteristic) { log_line("GATT", "QI IGattLocalCharacteristic 失败"); return false; }

        // read handler
        static const char kPresenceValue[] = "AncsBridge";
        auto readInFlight = this->readInFlight;
        readHandler = ComPtr<DelegateBase>(new DelegateBase([readInFlight](void*, void* argsRaw) -> HRESULT {
            InFlightGuard guard(readInFlight);
            auto* args = (IGattReadRequestedEventArgs*)argsRaw;
            if (!args) return S_OK;
            void* defRaw = nullptr;
            HRESULT hr = args->GetDeferral(&defRaw);
            ComPtr<RtClosable> deferral;
            if (SUCCEEDED(hr) && defRaw) {
                ((RtUnknown*)defRaw)->QueryInterface(&IID_RtClosable, (void**)deferral.put());
                ((RtUnknown*)defRaw)->Release();
            }
            void* rop = nullptr;
            if (SUCCEEDED(args->GetRequestAsync(&rop)) && rop) {
                void* reqRaw = nullptr;
                if (SUCCEEDED(await_op(rop, 5000, &reqRaw)) && reqRaw) {
                    ComPtr<IGattReadRequest> req;
                    ((RtUnknown*)reqRaw)->QueryInterface(&IID_IGattReadRequest, (void**)req.put());
                    ((RtUnknown*)reqRaw)->Release();
                    if (req) {
                        void* buf = nullptr;
                        if (SUCCEEDED(make_buffer((const uint8_t*)kPresenceValue, (uint32_t)(sizeof(kPresenceValue) - 1), &buf))) {
                            req->RespondWithValue(buf);
                            ((RtUnknown*)buf)->Release();
                        }
                        log_line("GATT", "iPhone 读取了受保护特征，配对链路已触发");
                    }
                }
            }
            if (deferral) deferral->Close();
            return S_OK;
        }));
        hr = characteristic->ReadRequested((void*)readHandler.get(), &readToken);
        if (FAILED(hr)) { log_line("GATT", "注册 ReadRequested 失败 " + hr_str(hr)); return false; }

        // advertising parameters
        void* pRaw = nullptr;
        hr = act_instance(L"Windows.Devices.Bluetooth.GenericAttributeProfile.GattServiceProviderAdvertisingParameters",
                          IID_IGattServiceProviderAdvertisingParameters, &pRaw);
        if (FAILED(hr) || !pRaw) { log_line("GATT", "创建广播参数失败 " + hr_str(hr)); return false; }
        ((RtUnknown*)pRaw)->QueryInterface(&IID_IGattServiceProviderAdvertisingParameters, (void**)advParams.put());
        ((RtUnknown*)pRaw)->Release();
        advParams->SetIsConnectable(true);
        advParams->SetIsDiscoverable(true);
        hr = provider->StartAdvertisingWithParameters((void*)advParams.get());
        if (FAILED(hr)) { log_line("GATT", "StartAdvertisingWithParameters 失败 " + hr_str(hr)); return false; }
        log_line("GATT", "GATT 服务端已启动（可连接 / 可发现）");
        return true;
    }

    bool ensure_advertising(const std::atomic<bool>& abort) {
        for (int attempt = 1; attempt <= 5 && !abort.load(); attempt++) {
            int32_t st = -1;
            provider->AdvertisementStatus(&st);
            if (st == GATT_ADVERTISEMENT_STARTED) {
                log_line("GATT", fmt("GATT 广播已确认在运行（第 %d 次检查）", attempt));
                return true;
            }
            log_line("GATT", fmt("GATT 广播当前为 GattServiceProviderAdvertisementStatus(%d)，第 %d 次重试…", st, attempt));
            provider->StopAdvertising();
            provider->StartAdvertisingWithParameters((void*)advParams.get());
            if (!sleep_stop(700, abort)) return false;
        }
        if (abort.load()) return false;
        int32_t st = -1;
        provider->AdvertisementStatus(&st);
        return st == GATT_ADVERTISEMENT_STARTED;
    }

    // Stop advertising without tearing down the service/characteristic. Once the iPhone has
    // connected and subscribed, periodic BLE advertising is no longer needed and wastes radio
    // time that other BLE devices (e.g. BLE HID mice) share on the same controller.
    void stop_advertising() {
        if (provider) provider->StopAdvertising();
    }

    void stop() {
        if (characteristic && readToken) {
            characteristic->RemoveReadRequested(readToken);
            readToken = 0;
        }
        if (provider) provider->StopAdvertising();
        // Wait for any callback already dispatched into our delegate before releasing it.
        readInFlight->drain();
        readHandler.reset();
        characteristic.reset();
        advParams.reset();
        provider.reset();
    }
};

// --------------------------- ANCS service request advertiser ---------------------------
struct AncsAdvertiser {
    ComPtr<IBluetoothLEAdvertisementPublisher> publisher;

    bool start() {
        static const uint8_t ancsLe[16] = {0xD0, 0x00, 0x2D, 0x12, 0x1E, 0x4B, 0x0F, 0xA4,
                                           0x99, 0x4E, 0xCE, 0xB5, 0x31, 0xF4, 0x05, 0x79};
        void* advRaw = nullptr;
        HRESULT hr = act_instance(L"Windows.Devices.Bluetooth.Advertisement.BluetoothLEAdvertisement",
                                  IID_IBluetoothLEAdvertisement, &advRaw);
        if (FAILED(hr) || !advRaw) { log_line("ADV", "创建 BluetoothLEAdvertisement 失败 " + hr_str(hr)); return false; }
        auto* adv = (IBluetoothLEAdvertisement*)advRaw;

        ComPtr<IBluetoothLEAdvertisementDataSectionFactory> secFac;
        hr = act_factory(L"Windows.Devices.Bluetooth.Advertisement.BluetoothLEAdvertisementDataSection",
                         IID_IBluetoothLEAdvertisementDataSectionFactory, secFac.put());
        if (FAILED(hr) || !secFac) { ((RtUnknown*)advRaw)->Release(); log_line("ADV", "取 DataSection 工厂失败 " + hr_str(hr)); return false; }

        void* dataBuf = nullptr;
        make_buffer(ancsLe, sizeof(ancsLe), &dataBuf);
        void* secRaw = nullptr;
        hr = secFac->Create(0x15 /*128-bit service solicitation*/, dataBuf, &secRaw);
        if (dataBuf) ((RtUnknown*)dataBuf)->Release();
        if (FAILED(hr) || !secRaw) { ((RtUnknown*)advRaw)->Release(); log_line("ADV", "创建 solicitation 段失败 " + hr_str(hr)); return false; }
        void* sectionsRaw = nullptr;
        hr = adv->DataSections(&sectionsRaw);
        if (SUCCEEDED(hr) && sectionsRaw) {
            ((IVector<void*>*)sectionsRaw)->Append(secRaw);
            ((RtUnknown*)sectionsRaw)->Release();
        }
        ((RtUnknown*)secRaw)->Release();
        if (FAILED(hr) || !sectionsRaw) { ((RtUnknown*)advRaw)->Release(); log_line("ADV", "追加 DataSections 失败 " + hr_str(hr)); return false; }

        // filler manufacturer data (0x010E, 01 00)
        ComPtr<IBluetoothLEManufacturerDataFactory> mfFac;
        hr = act_factory(L"Windows.Devices.Bluetooth.Advertisement.BluetoothLEManufacturerData",
                         IID_IBluetoothLEManufacturerDataFactory, mfFac.put());
        if (SUCCEEDED(hr) && mfFac) {
            static const uint8_t mfData[2] = {0x01, 0x00};
            void* mBuf = nullptr;
            make_buffer(mfData, sizeof(mfData), &mBuf);
            void* mRaw = nullptr;
            hr = mfFac->Create(0x010E, mBuf, &mRaw);
            if (mBuf) ((RtUnknown*)mBuf)->Release();
            if (SUCCEEDED(hr) && mRaw) {
                void* mfsRaw = nullptr;
                if (SUCCEEDED(adv->ManufacturerData(&mfsRaw)) && mfsRaw) {
                    ((IVector<void*>*)mfsRaw)->Append(mRaw);
                    ((RtUnknown*)mfsRaw)->Release();
                }
                ((RtUnknown*)mRaw)->Release();
            }
        }

        ComPtr<IBluetoothLEAdvertisementPublisherFactory> pf;
        hr = act_factory(L"Windows.Devices.Bluetooth.Advertisement.BluetoothLEAdvertisementPublisher",
                         IID_IBluetoothLEAdvertisementPublisherFactory, pf.put());
        if (FAILED(hr) || !pf) { ((RtUnknown*)advRaw)->Release(); log_line("ADV", "取 Publisher 工厂失败 " + hr_str(hr)); return false; }
        void* pubRaw = nullptr;
        hr = pf->Create(advRaw, &pubRaw);
        ((RtUnknown*)advRaw)->Release();
        if (FAILED(hr) || !pubRaw) { log_line("ADV", "创建 Publisher 失败 " + hr_str(hr)); return false; }
        ((RtUnknown*)pubRaw)->QueryInterface(&IID_IBluetoothLEAdvertisementPublisher, (void**)publisher.put());
        ((RtUnknown*)pubRaw)->Release();
        if (!publisher) return false;

        hr = publisher->Start();
        if (FAILED(hr)) { log_line("ADV", "ANCS 广播 Start 失败 " + hr_str(hr)); return false; }
        log_line("ADV", "ANCS 服务请求广播已启动");
        return true;
    }

    void stop() {
        if (publisher) publisher->Stop();
        publisher.reset();
    }
};

// --------------------------- shared session state ---------------------------
struct SharedState {
    std::mutex m;
    std::condition_variable cv;
    std::deque<std::array<uint8_t, 4>> queue;
    bool stopping = false;
    std::atomic<bool> failed{false};
    std::vector<uint8_t> data;
    int expected = 0;
    bool hasPending = false;
    uint32_t pendingUid = 0;
    bool responseReady = false;
    std::atomic<bool> abort{false};
    std::atomic<uint64_t> events{0};
    std::atomic<DWORD> lastActivity{0};
};

void writer_main(std::shared_ptr<SharedState> sh, ComPtr<IGattCharacteristic> cp) {
    RoInitialize(RO_INIT_MULTITHREADED);
    ComPtr<IGattCharacteristic3> cp3;
    cp.as(IID_IGattCharacteristic3, cp3);
    bool quit = false;
    while (!quit) {
        std::array<uint8_t, 4> rawUid{};
        {
            std::unique_lock<std::mutex> lk(sh->m);
            sh->cv.wait(lk, [&] { return sh->stopping || !sh->queue.empty(); });
            if (sh->stopping) break;
            rawUid = sh->queue.front();
            sh->queue.pop_front();
            sh->hasPending = true;
            sh->pendingUid = (uint32_t)rawUid[0] | ((uint32_t)rawUid[1] << 8) | ((uint32_t)rawUid[2] << 16) | ((uint32_t)rawUid[3] << 24);
            sh->responseReady = false;
        }

        bool ok = false;
        for (int attempt = 1; attempt <= 3 && !quit; attempt++) {
            DWORD delay = (attempt == 1) ? 120 : 300;
            DWORD end = GetTickCount() + delay;
            while ((int)(end - GetTickCount()) > 0) {
                if (sh->stopping || sh->failed.load()) { quit = true; break; }
                Sleep(5);
            }
            if (quit) break;

            {
                std::lock_guard<std::mutex> lk(sh->m);
                sh->expected = ANCS_REQUESTED_ATTR_COUNT;
                sh->data.clear();
            }
            std::vector<uint8_t> req = build_get_attributes_request(rawUid.data());
            void* ibuf = nullptr;
            make_buffer(req.data(), (uint32_t)req.size(), &ibuf);
            void* op = nullptr;
            HRESULT hr = E_FAIL;
            if (cp3) hr = cp3->WriteValueWithResultAndOptionAsync(ibuf, WRITE_WITH_RESPONSE, &op);
            if (ibuf) ((RtUnknown*)ibuf)->Release();
            if (FAILED(hr) || !op) {
                log_line("ANCS", "Control Point 写入调用失败 " + hr_str(hr));
                continue;
            }
            void* resRaw = nullptr;
            hr = await_op(op, 5000, &resRaw, &sh->abort);
            if (FAILED(hr)) {
                log_line("ANCS", "Control Point 写入超时/异常 " + hr_str(hr));
                if (hr == HRESULT_FROM_WIN32(ERROR_TIMEOUT)) { sh->failed = true; quit = true; }
                break;
            }
            int32_t status = -1;
            if (resRaw) {
                ComPtr<IGattWriteResult> wr;
                ((RtUnknown*)resRaw)->QueryInterface(&IID_IGattWriteResult, (void**)wr.put());
                ((RtUnknown*)resRaw)->Release();
                if (wr) wr->Status(&status);
            }
            if (status == 0) {
                ok = true;
                break;
            }
            log_line("ANCS", fmt("Control Point 写入未成功（第 %d 次）：状态 %d", attempt, status));
        }
        if (quit) break;
        if (!ok) {
            log_line("ANCS", "Control Point 三次都没写成功，放弃这条通知");
            sh->failed = true;
            break;
        }

        std::unique_lock<std::mutex> lk(sh->m);
        bool got = sh->cv.wait_for(lk, std::chrono::seconds(8), [&] {
            return sh->stopping || sh->failed.load() || sh->responseReady;
        });
        if (sh->stopping || sh->failed.load()) break;
        if (!got || !sh->responseReady) {
            log_line("ANCS", "ANCS 属性响应超时，要求重建会话");
            sh->failed = true;
            break;
        }
        sh->responseReady = false;
    }
    if (!sh->stopping) sh->failed = true;
    RoUninitialize();
}

// --------------------------- one connection round ---------------------------
enum class RoundResult { Stopped, Disconnected, Failed };

RoundResult run_round(const std::atomic<bool>& stop, const std::atomic<bool>& abort,
                      const AncsLink::StateCb& onState,
                      const AncsLink::NotifCb& onNotif) {
    RoundResult result = RoundResult::Failed;
    std::string errMsg;
    auto fail = [&](const std::string& msg) {
        errMsg = msg;
        result = RoundResult::Failed;
    };

    GattServerHost gatt;
    AncsAdvertiser adv;
    ComPtr<DelegateBase> dsHandler, nsHandler;
    ComPtr<IGattCharacteristic> nsChar, cpChar, dsChar;
    ComPtr<IGattSession> session;
    std::shared_ptr<SharedState> shared;
    std::shared_ptr<InFlight> inFlight = std::make_shared<InFlight>();
    int64_t dsToken = 0, nsToken = 0;
    std::thread writer;
    // Only call back into the iPhone's GATT objects during teardown while the link is still
    // healthy. After a disconnect / Unreachable / timeout those COM proxies can be dead and
    // even a void Close-CCCD write or RemoveValueChanged can fault inside the Bluetooth stack.
    bool teardownComSafe = false;

    do {
        onState(LinkState::Advertising, "");
        if (!gatt.start(abort)) { fail("GATT 服务端启动失败"); break; }
        if (!adv.start()) { fail("ANCS 广播启动失败"); break; }
        if (!gatt.ensure_advertising(abort)) { fail("GATT 广播未能启动（本机不可连接）"); break; }

        onState(LinkState::WaitingForDevice, "");
        std::vector<Discovered> devices;
        if (!find_devices(abort, devices, 180000)) {
            if (abort.load()) { result = RoundResult::Stopped; break; }
            fail("找不到暴露 ANCS 服务的设备（请先在 iPhone 蓝牙里配对这台电脑）");
            break;
        }
        if (abort.load()) { result = RoundResult::Stopped; break; }

        Discovered dev = std::move(devices[0]);
        log_line("BLE", fmt("选定设备：%s（%s）", dev.name.c_str(), dev.id.c_str()));
        onState(LinkState::Connecting, dev.name);

        wait_for_connection(dev.device, 5000, abort);
        if (!sleep_stop(1500, abort)) { result = RoundResult::Stopped; break; }

        onState(LinkState::Subscribing, "正在打开 ANCS 会话");
        ComPtr<IBluetoothLEDevice3> dev3;
        dev.device.as(IID_IBluetoothLEDevice3, dev3);
        if (!dev3) {
            log_line("BLE", "QI IBluetoothLEDevice3 失败");
            fail("打开 ANCS 设备失败");
            break;
        }
        ComPtr<IGattDeviceService> service;
        if (!get_ancs_service(abort, is_connected(dev.device), dev3, service)) {
            if (abort.load()) { result = RoundResult::Stopped; break; }
            fail("取不到 ANCS 服务（请检查 iPhone 蓝牙连接）");
            break;
        }

        if (!first_characteristic(service, GUID_ANCS_NOTIFICATION_SOURCE, nsChar) ||
            !first_characteristic(service, GUID_ANCS_CONTROL_POINT, cpChar) ||
            !first_characteristic(service, GUID_ANCS_DATA_SOURCE, dsChar)) {
            fail("ANCS 特征不完整");
            break;
        }

    {
        ComPtr<IGattDeviceService3> svc3;
        service.as(IID_IGattDeviceService3, svc3);
        if (svc3) {
            void* sRaw = nullptr;
            if (SUCCEEDED(svc3->Session(&sRaw)) && sRaw) {
                ((RtUnknown*)sRaw)->QueryInterface(&IID_IGattSession, (void**)session.put());
                ((RtUnknown*)sRaw)->Release();
                if (session) session->SetMaintainConnection(true);
            }
        }
    }

        shared = std::make_shared<SharedState>();
        shared->lastActivity = GetTickCount();

        dsHandler = ComPtr<DelegateBase>(new DelegateBase([shared, onNotif, inFlight, &abort](void*, void* argsRaw) -> HRESULT {
        InFlightGuard guard(inFlight);
        if (abort.load()) return S_OK;
        auto* args = (IGattValueChangedEventArgs*)argsRaw;
        if (!args) return S_OK;
        void* valRaw = nullptr;
        if (FAILED(args->CharacteristicValue(&valRaw)) || !valRaw) return S_OK;
        std::vector<uint8_t> chunk;
        buffer_bytes(valRaw, chunk);
        ((RtUnknown*)valRaw)->Release();
        if (chunk.empty()) return S_OK;

        std::vector<uint8_t> snapshot;
        int expected = 0;
        {
            std::lock_guard<std::mutex> lk(shared->m);
            shared->data.insert(shared->data.end(), chunk.begin(), chunk.end());
            expected = shared->expected;
            snapshot = shared->data;
        }
        AncsAttributes attrs;
        size_t consumed = 0;
        ParseStatus ps = parse_ds_response(snapshot, expected, attrs, consumed);
        if (ps != ParseStatus::Complete) return S_OK;

        bool deliver = false;
        {
            std::lock_guard<std::mutex> lk(shared->m);
            if (shared->data.size() >= consumed) shared->data.erase(shared->data.begin(), shared->data.begin() + consumed);
            if (shared->hasPending && shared->pendingUid == attrs.uid) {
                shared->hasPending = false;
                shared->responseReady = true;
                shared->lastActivity = GetTickCount();
                deliver = true;
            }
            shared->cv.notify_all();
        }
        if (!deliver) {
            log_line("ANCS", fmt("忽略不属于当前请求的 ANCS 响应 uid=%u", attrs.uid));
            return S_OK;
        }
        log_line("ANCS", fmt("回读到通知 uid=%u 正文长度=%u", attrs.uid, (unsigned)attrs.message.size()));
        PhoneNotification n;
        n.uid = attrs.uid;
        n.app = attrs.app;
        n.title = attrs.title;
        n.subtitle = attrs.subtitle;
        n.message = attrs.message;
        if (onNotif) onNotif(n);
        return S_OK;
    }));

        nsHandler = ComPtr<DelegateBase>(new DelegateBase([shared, inFlight, &abort](void*, void* argsRaw) -> HRESULT {
        InFlightGuard guard(inFlight);
        if (abort.load()) return S_OK;
        auto* args = (IGattValueChangedEventArgs*)argsRaw;
        if (!args) return S_OK;
        void* valRaw = nullptr;
        if (FAILED(args->CharacteristicValue(&valRaw)) || !valRaw) return S_OK;
        std::vector<uint8_t> bytes;
        buffer_bytes(valRaw, bytes);
        ((RtUnknown*)valRaw)->Release();
        shared->events++;
        shared->lastActivity = GetTickCount();
        NsEvent ev;
        if (!parse_ns_event(bytes.data(), bytes.size(), ev)) {
            log_line("ANCS", fmt("Notification Source 载荷长度异常：%u", (unsigned)bytes.size()));
            return S_OK;
        }
        if (!ev.shouldFetchAttributes()) {
            return S_OK;
        }
        log_line("ANCS", fmt("通知事件 %s category=%u uid=%u", wstr_to_utf8(ancs_event_name(ev.eventId)).c_str(), ev.category, ev.uid));
        std::array<uint8_t, 4> raw{bytes[4], bytes[5], bytes[6], bytes[7]};
        {
            std::lock_guard<std::mutex> lk(shared->m);
            shared->queue.push_back(raw);
            shared->cv.notify_all();
        }
        return S_OK;
    }));

        HRESULT hrDsReg = dsChar->ValueChanged((void*)dsHandler.get(), &dsToken);
        HRESULT hrNsReg = nsChar->ValueChanged((void*)nsHandler.get(), &nsToken);
        if (FAILED(hrDsReg) || FAILED(hrNsReg)) {
            log_line("ANCS", fmt("注册 ValueChanged 失败：DS=%s NS=%s", hr_str(hrDsReg).c_str(), hr_str(hrNsReg).c_str()));
            fail("注册 ANCS 事件失败");
            break;
        }

        // subscribe order matters: Data Source first, then Notification Source
        int32_t dsStatus = write_cccd(dsChar, CCCD_NOTIFY, 8000, &abort);
        int32_t nsStatus = write_cccd(nsChar, CCCD_NOTIFY, 8000, &abort);
        log_line("ANCS", fmt("订阅结果：NotificationSource=%d DataSource=%d", nsStatus, dsStatus));
        if (abort.load()) { result = RoundResult::Stopped; break; }
        if (dsStatus != 0 || nsStatus != 0) {
            fail(fmt("订阅 ANCS 失败（NS=%d DS=%d）", nsStatus, dsStatus));
            break;
        }

        writer = std::thread(writer_main, shared, cpChar);
        onState(LinkState::Subscribed, "");
        log_line("ANCS", "ANCS 已订阅，开始收通知");
        // The iPhone is connected now: tear down the ANCS advertiser and the presence GATT
        // service provider entirely. Keeping them alive for the whole session competes with other
        // BLE devices (BLE mice/keyboards) on the shared 2.4 GHz radio and can cause input lag.
        adv.stop();
        gatt.stop();
        teardownComSafe = true;

        int misses = 0;
        while (!abort.load() && !stop.load()) {
            if (!sleep_stop(3000, abort)) { result = RoundResult::Stopped; break; }
            if (shared->failed.load()) { teardownComSafe = false; result = RoundResult::Failed; break; }

            bool devConn = is_connected(dev.device);
            bool sessOk = true;
            if (session) {
                int32_t sst = -1;
                session->SessionStatus(&sst);
                sessOk = (sst == SESSION_STATUS_ACTIVE);
            }
            if (devConn && sessOk) {
                misses = 0;
            } else {
                misses++;
                teardownComSafe = false;
                if (misses == 1) {
                    log_line("ANCS", fmt("链路健康检查未通过：device_connected=%d gatt_session_active=%d", (int)devConn, (int)sessOk));
                }
                if (misses >= 5) {
                    log_line("ANCS", "链路断开，准备重连");
                    result = RoundResult::Disconnected;
                    break;
                }
            }
            DWORD idle = GetTickCount() - shared->lastActivity.load();
            if (idle >= 300000) {
                shared->lastActivity = GetTickCount();
                log_line("ANCS", "ANCS 静默五分钟，检查并刷新通知订阅");
                int32_t a = write_cccd(dsChar, CCCD_NOTIFY, 8000, &abort);
                int32_t b = write_cccd(nsChar, CCCD_NOTIFY, 8000, &abort);
                log_line("ANCS", fmt("刷新订阅结果：DS=%d NS=%d", a, b));
                if (abort.load()) { result = RoundResult::Stopped; break; }
                if (a != 0 || b != 0) {
                    teardownComSafe = false;
                    log_line("ANCS", "刷新订阅失败，重建会话");
                    result = RoundResult::Failed;
                    break;
                }
            }
        }
    } while (false);

    // Unified teardown. Stop the writer first, then (while the link is still healthy and the
    // process is not exiting) explicitly unregister our WinRT event handlers so the Bluetooth
    // stack cannot invoke freed delegates on a later round. On a dead link we must NOT touch
    // those COM proxies: the characteristic pointers are either null (failed before discovery)
    // or already invalidated by Windows, and calling into them faults.
    if (shared) {
        shared->abort = true;
        shared->stopping = true;
        shared->cv.notify_all();
    }
    if (writer.joinable()) writer.join();
    if (!stop.load() && teardownComSafe) {
        if (nsToken && nsChar) nsChar->RemoveValueChanged(nsToken);
        if (dsToken && dsChar) dsChar->RemoveValueChanged(dsToken);
        write_cccd(dsChar, CCCD_NONE, 2000, &stop);
        write_cccd(nsChar, CCCD_NONE, 2000, &stop);
        if (session) session->SetMaintainConnection(false);
    } else if (!stop.load() && (nsToken || dsToken)) {
        log_line("ANCS", "链路已断，跳过 COM 反注册与 CCCD 关闭");
    }
    inFlight->drain();
    dsHandler.reset();
    nsHandler.reset();
    adv.stop();
    gatt.stop();
    if (!errMsg.empty() && !abort.load() && !stop.load()) onState(LinkState::Error, errMsg);
    log_line("ANCS", fmt("ANCS 会话结束（result=%d）", (int)result));
    return result;
}

} // namespace

const wchar_t* link_state_name(LinkState state) {
    switch (state) {
        case LinkState::Starting: return L"启动中";
        case LinkState::Advertising: return L"正在准备广播";
        case LinkState::WaitingForDevice: return L"等待 iPhone";
        case LinkState::Connecting: return L"正在连接";
        case LinkState::Subscribing: return L"正在订阅 ANCS";
        case LinkState::Subscribed: return L"已连接";
        case LinkState::Reconnecting: return L"重连中";
        case LinkState::Error: return L"出错";
        case LinkState::Stopped: return L"已停止";
    }
    return L"";
}

AncsLink::~AncsLink() {
    shutdown();
}

void AncsLink::start(StateCb onState, NotifCb onNotif) {
    if (running_.exchange(true)) {
        // Already running: treat as a restart request instead of spawning a second thread.
        abort_ = true;
        restart_ = true;
        return;
    }
    stop_ = false;
    abort_ = false;
    restart_ = false;
    onState_ = std::move(onState);
    onNotif_ = std::move(onNotif);
    thread_ = std::thread([this] { run(); });
}

void AncsLink::request_stop() {
    stop_ = true;
    abort_ = true;
}

void AncsLink::request_restart() {
    if (!running_.load()) return;
    abort_ = true;
    restart_ = true;
}

void AncsLink::shutdown() {
    stop_ = true;
    abort_ = true;
    if (thread_.joinable()) thread_.join();
    running_ = false;
}

void AncsLink::emit(LinkState s, const std::string& detail) {
    if (onState_) onState_(s, detail);
}

void AncsLink::set_options(int reconnectDelayMs, bool autoReconnect) {
    if (reconnectDelayMs < 1000) reconnectDelayMs = 1000;
    reconnectDelayMs_ = reconnectDelayMs;
    autoReconnect_ = autoReconnect;
}

void AncsLink::run() {
    RoInitialize(RO_INIT_MULTITHREADED);
    log_line("APP", fmt("AncsLink 启动，数据目录=%s", wstr_to_utf8(app_data_dir()).c_str()));
    emit(LinkState::Starting, "");
    while (!stop_.load()) {
        bool quickRestart = restart_.exchange(false);
        abort_ = false;
        RoundResult r = run_round(stop_, abort_,
                                  [this](LinkState s, const std::string& d) { emit(s, d); },
                                  [this](const PhoneNotification& n) { if (onNotif_) onNotif_(n); });
        if (stop_.load()) break;
        if (r == RoundResult::Stopped) {
            if (restart_.exchange(false) || quickRestart) continue;
            break;
        }
        if (!autoReconnect_.load()) {
            log_line("APP", "自动重连已关闭，链路停止");
            break;
        }
        if (restart_.exchange(false)) { emit(LinkState::Reconnecting, ""); continue; }
        emit(LinkState::Reconnecting, "");
        int delay = reconnectDelayMs_.load();
        if (delay < 1000) delay = 1000;
        // Wait interruptibly: a user-triggered restart should not wait out the reconnect delay.
        DWORD end = GetTickCount() + (DWORD)delay;
        while (!stop_.load() && !restart_.load() && (int)(end - GetTickCount()) > 0) Sleep(50);
    }
    emit(LinkState::Stopped, "");
    RoUninitialize();
    running_ = false;
}
