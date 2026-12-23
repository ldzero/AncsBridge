#include "autostart.h"
#include "util.h"
#include "version.h"
#ifndef SECURITY_WIN32
#define SECURITY_WIN32
#endif
#include <windows.h>
#include <objbase.h>
#include <oleauto.h>
#include <secext.h>
#include <taskschd.h>
#include <string>

namespace {

const wchar_t* kRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
const wchar_t* kRunValue = L"AncsBridge";

struct ComInit {
    HRESULT hr = E_FAIL;
    bool uninit = false;
    ComInit() {
        hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        uninit = SUCCEEDED(hr);
    }
    ~ComInit() {
        if (uninit) CoUninitialize();
    }
};

template <class T>
void release(T*& p) {
    if (p) {
        p->Release();
        p = nullptr;
    }
}

struct Bstr {
    BSTR b = nullptr;
    explicit Bstr(const std::wstring& s) : b(SysAllocStringLen(s.data(), (UINT)s.size())) {}
    ~Bstr() { SysFreeString(b); }
    Bstr(const Bstr&) = delete;
    Bstr& operator=(const Bstr&) = delete;
    operator BSTR() const { return b; }
};

VARIANT empty_variant() {
    VARIANT v;
    VariantInit(&v);
    return v;
}

// Caller must VariantClear() the result.
VARIANT bstr_variant(const std::wstring& s) {
    VARIANT v;
    VariantInit(&v);
    v.vt = VT_BSTR;
    v.bstrVal = SysAllocStringLen(s.data(), (UINT)s.size());
    return v;
}

std::wstring current_user_sam() {
    wchar_t buf[512];
    ULONG n = 512;
    if (GetUserNameExW(NameSamCompatible, buf, &n)) return std::wstring(buf, n);
    wchar_t user[256];
    DWORD usz = 256;
    wchar_t dom[256];
    DWORD dsz = 256;
    if (GetUserNameW(user, &usz)) {
        if (GetEnvironmentVariableW(L"USERDOMAIN", dom, dsz)) return std::wstring(dom) + L"\\" + user;
        return user;
    }
    return L"";
}

bool has_run_value() {
    HKEY k = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_QUERY_VALUE, &k) != ERROR_SUCCESS) return false;
    bool found = RegQueryValueExW(k, kRunValue, nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS;
    RegCloseKey(k);
    return found;
}

void delete_run_value() {
    HKEY k = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_SET_VALUE, &k) != ERROR_SUCCESS) return;
    RegDeleteValueW(k, kRunValue);
    RegCloseKey(k);
}

bool write_run_value(const std::wstring& exePath, const std::wstring& args) {
    HKEY k = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) !=
        ERROR_SUCCESS)
        return false;
    std::wstring cmd = L"\"" + exePath + L"\"";
    if (!args.empty()) cmd += L" " + args;
    LONG rc = RegSetValueExW(k, kRunValue, 0, REG_SZ, (const BYTE*)cmd.c_str(),
                             (DWORD)((cmd.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(k);
    return rc == ERROR_SUCCESS;
}

// Opens a connected ITaskService and the root task folder. Returns true on success.
bool open_root(ITaskService*& svc, ITaskFolder*& root) {
    svc = nullptr;
    root = nullptr;
    if (FAILED(CoCreateInstance(CLSID_TaskScheduler, nullptr, CLSCTX_INPROC_SERVER, IID_ITaskService,
                                (void**)&svc)) ||
        !svc) {
        release(svc);
        return false;
    }
    VARIANT e = empty_variant();
    if (FAILED(svc->Connect(e, e, e, e))) {
        release(svc);
        return false;
    }
    Bstr rootPath(L"\\");
    if (FAILED(svc->GetFolder(rootPath, &root)) || !root) {
        release(root);
        release(svc);
        return false;
    }
    return true;
}

bool task_exists(const std::wstring& taskName) {
    ComInit com;
    if (FAILED(com.hr)) return false;
    ITaskService* svc = nullptr;
    ITaskFolder* root = nullptr;
    if (!open_root(svc, root)) return false;
    IRegisteredTask* task = nullptr;
    Bstr name(taskName);
    bool exists = SUCCEEDED(root->GetTask(name, &task)) && task != nullptr;
    release(task);
    release(root);
    release(svc);
    return exists;
}

bool task_register(const std::wstring& taskName, const std::wstring& exePath, const std::wstring& args) {
    ComInit com;
    if (FAILED(com.hr)) return false;
    ITaskService* svc = nullptr;
    ITaskFolder* root = nullptr;
    if (!open_root(svc, root)) return false;

    bool ok = false;
    ITaskDefinition* def = nullptr;
    IRegistrationInfo* ri = nullptr;
    IPrincipal* pr = nullptr;
    ITaskSettings* st = nullptr;
    ITriggerCollection* trs = nullptr;
    ITrigger* tr = nullptr;
    ILogonTrigger* lt = nullptr;
    IActionCollection* acts = nullptr;
    IAction* act = nullptr;
    IExecAction* ex = nullptr;
    IRegisteredTask* rt = nullptr;
    const std::wstring user = current_user_sam();

    do {
        if (FAILED(svc->NewTask(0, &def)) || !def) break;

        if (SUCCEEDED(def->get_RegistrationInfo(&ri)) && ri) {
            Bstr author(L"AncsBridge");
            Bstr desc(L"AncsBridge 开机自动启动（由应用设置页管理）");
            Bstr ver(ANCSBRIDGE_VERSION_W);
            ri->put_Author(author);
            ri->put_Description(desc);
            ri->put_Version(ver);
        }

        if (FAILED(def->get_Principal(&pr)) || !pr) break;
        pr->put_LogonType(TASK_LOGON_INTERACTIVE_TOKEN);
        pr->put_RunLevel(TASK_RUNLEVEL_LUA);
        if (!user.empty()) {
            Bstr ub(user);
            pr->put_UserId(ub);
            pr->put_GroupId(nullptr);
        }

        if (FAILED(def->get_Settings(&st)) || !st) break;
        st->put_Enabled(VARIANT_TRUE);
        st->put_StartWhenAvailable(VARIANT_FALSE);       // start immediately at logon, no wait for idle
        st->put_DisallowStartIfOnBatteries(VARIANT_FALSE);
        st->put_StopIfGoingOnBatteries(VARIANT_FALSE);
        st->put_MultipleInstances(TASK_INSTANCES_IGNORE_NEW);
        st->put_Priority(4); // 0 = highest .. 10 = lowest, default tasks use 7 (below normal)
        {
            Bstr limit(L"PT0S"); // no execution time limit
            st->put_ExecutionTimeLimit(limit);
        }

        if (FAILED(def->get_Triggers(&trs)) || !trs) break;
        if (FAILED(trs->Create(TASK_TRIGGER_LOGON, &tr)) || !tr) break;
        if (FAILED(tr->QueryInterface(IID_ILogonTrigger, (void**)&lt)) || !lt) break;
        lt->put_Enabled(VARIANT_TRUE);
        if (!user.empty()) {
            Bstr ub(user);
            lt->put_UserId(ub);
        }
        {
            Bstr noDelay(L"PT0S");
            lt->put_Delay(noDelay);
        }

        if (FAILED(def->get_Actions(&acts)) || !acts) break;
        if (FAILED(acts->Create(TASK_ACTION_EXEC, &act)) || !act) break;
        if (FAILED(act->QueryInterface(IID_IExecAction, (void**)&ex)) || !ex) break;
        {
            Bstr path(exePath);
            ex->put_Path(path);
        }
        if (!args.empty()) {
            Bstr a(args);
            ex->put_Arguments(a);
        }
        {
            size_t pos = exePath.find_last_of(L"\\/");
            if (pos != std::wstring::npos) {
                Bstr dir(exePath.substr(0, pos));
                ex->put_WorkingDirectory(dir);
            }
        }

        Bstr name(taskName);
        VARIANT userVar = user.empty() ? empty_variant() : bstr_variant(user);
        VARIANT pw = empty_variant();
        VARIANT sddl = empty_variant();
        HRESULT hr = root->RegisterTaskDefinition(name, def, TASK_CREATE_OR_UPDATE, userVar, pw,
                                                  TASK_LOGON_INTERACTIVE_TOKEN, sddl, &rt);
        VariantClear(&userVar);
        ok = SUCCEEDED(hr) && rt != nullptr;
    } while (false);

    release(rt);
    release(ex);
    release(act);
    release(acts);
    release(lt);
    release(tr);
    release(trs);
    release(st);
    release(pr);
    release(ri);
    release(def);
    release(root);
    release(svc);
    return ok;
}

bool task_delete(const std::wstring& taskName) {
    ComInit com;
    if (FAILED(com.hr)) return false;
    ITaskService* svc = nullptr;
    ITaskFolder* root = nullptr;
    if (!open_root(svc, root)) return false;
    Bstr name(taskName);
    HRESULT hr = root->DeleteTask(name, 0);
    release(root);
    release(svc);
    return SUCCEEDED(hr);
}

bool is_default_name(const std::wstring& taskName) {
    return taskName == kRunValue; // the real autostart entry shares the legacy Run value name
}

} // namespace

bool autostart_is_enabled(const std::wstring& taskName) {
    if (task_exists(taskName)) return true;
    return is_default_name(taskName) && has_run_value();
}

bool autostart_enable(const std::wstring& exePath, const std::wstring& args, const std::wstring& taskName) {
    if (task_register(taskName, exePath, args)) {
        // Migrated to Task Scheduler: drop the old Run value so the app does not start twice.
        if (is_default_name(taskName)) delete_run_value();
        log_line("APP", "开机自启已注册为任务计划程序登录任务（登录即启动，优先级高于普通启动项）");
        return true;
    }
    if (!is_default_name(taskName)) return false;
    bool ok = write_run_value(exePath, args);
    log_line("APP", ok ? "任务计划程序注册失败，已回退到注册表 Run 自启"
                       : "开机自启注册失败（任务计划程序与注册表 Run 均失败）");
    return ok;
}

void autostart_disable(const std::wstring& taskName) {
    task_delete(taskName);
    if (is_default_name(taskName)) delete_run_value();
}
