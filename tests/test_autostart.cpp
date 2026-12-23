// Unit test: autostart via Task Scheduler (uses a throwaway task name, never touches the real
// AncsBridge task or HKCU Run entry).
#include "../src/autostart.h"
#include <windows.h>
#include <cstdio>
#include <string>

int wmain() {
    const std::wstring name = L"AncsBridgeAutostartSelfTest";
    autostart_disable(name);

    int fail = 0;
    auto expect = [&](const char* label, bool got, bool want) {
        printf("%-32s %s (got=%d want=%d)\n", label, got == want ? "OK" : "FAIL", (int)got, (int)want);
        if (got != want) fail++;
    };

    expect("absent before enable", autostart_is_enabled(name), false);
    bool ok = autostart_enable(L"C:\\Windows\\System32\\notepad.exe", L"--self-test", name);
    expect("enable registers task", ok, true);
    expect("enabled after enable", autostart_is_enabled(name), true);
    autostart_disable(name);
    expect("absent after disable", autostart_is_enabled(name), false);

    printf("%s (%d failures)\n", fail ? "FAILED" : "ALL PASS", fail);
    return fail;
}
