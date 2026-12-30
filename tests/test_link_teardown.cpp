// Regression test (v1.1.4): teardown write_cccd must not dereference a null characteristic.
// Reproduces the 2026-12-30 10:58:59 crash: iPhone walked away, get_ancs_service failed,
// then run_round() teardown called write_cccd(dsChar, CCCD_NONE, ...) on a null ComPtr.
#include "../src/link.cpp"
#include <cstdio>

int wmain() {
    int fail = 0;
    auto expect = [&](const char* name, bool got) {
        printf("%-36s %s\n", name, got ? "OK" : "FAIL");
        if (!got) fail++;
    };

    ComPtr<IGattCharacteristic> empty;
    std::atomic<bool> stop{false};
    int32_t r = write_cccd(empty, CCCD_NONE, 2000, &stop);
    expect("null char returns error without crash", r == -1000);

    stop = true;
    r = write_cccd(empty, CCCD_NONE, 2000, &stop);
    expect("stop flag wins over null char", r == -1002);

    printf(fail ? "FAILED (%d)\n" : "All tests passed.\n", fail);
    return fail ? 1 : 0;
}
