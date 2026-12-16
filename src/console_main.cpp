// Console harness: validates the C++ BLE/ANCS stack before the GUI is built.
#include "link.h"
#include <cstdio>
#include <cstdlib>
#include <string>

int wmain(int argc, wchar_t** argv) {
    int seconds = 45;
    if (argc > 1) seconds = _wtoi(argv[1]);
    SetConsoleOutputCP(CP_UTF8);
    printf("ancsbridge console test: %d seconds\n", seconds);
    AncsLink link;
    link.start(
        [](LinkState s, const std::string& detail) {
            printf("[state] %s %s\n", wstr_to_utf8(link_state_name(s)).c_str(), detail.c_str());
            fflush(stdout);
        },
        [](const PhoneNotification& n) {
            printf("[notify] uid=%u app=%s title=%s msg=%s\n", n.uid, n.app.c_str(), n.title.c_str(), n.message.c_str());
            fflush(stdout);
        });
    Sleep((DWORD)seconds * 1000);
    link.stop();
    printf("done\n");
    return 0;
}
