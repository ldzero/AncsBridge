// Unit test: config defaults / save-load roundtrip, including popup.copyContent.
#include "../src/config.h"
#include <windows.h>
#include <cstdio>
#include <string>

int wmain() {
    int fail = 0;
    auto expect = [&](const char* name, bool got, bool want) {
        printf("%-32s %s (got=%d want=%d)\n", name, got == want ? "OK" : "FAIL", (int)got, (int)want);
        if (got != want) fail++;
    };

    Config c;
    c.normalize();
    expect("default copyContent", c.copyContentEnabled, true);
    expect("default otpAutoCopy", c.otpAutoCopy, true);

    const std::wstring path = L"build\\tests\\tmp_config_test.json";
    c.copyContentEnabled = false;
    c.otpAutoCopy = false;
    c.popupWidth = 420;
    expect("save", c.save(path), true);

    Config d;
    expect("load ok", d.load(path), true);
    d.normalize();
    expect("roundtrip copyContent", d.copyContentEnabled, false);
    expect("roundtrip otpAutoCopy", d.otpAutoCopy, false);
    expect("roundtrip width", d.popupWidth == 420, true);

    // Older config without the key keeps the default (enabled).
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"wb") == 0 && f) {
        fputs("{\"version\":1}", f);
        fclose(f);
    }
    Config e;
    expect("legacy load ok", e.load(path), true);
    e.normalize();
    expect("legacy default copyContent", e.copyContentEnabled, true);

    DeleteFileW(path.c_str());
    printf("%s (%d failures)\n", fail ? "FAILED" : "ALL PASS", fail);
    return fail;
}
