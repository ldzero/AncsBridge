#!/usr/bin/env bash
# Build and run the unit tests. Usage: tests/run_tests.sh
set -euo pipefail
cd "$(dirname "$0")/.."

CXX="${CXX:-g++}"
OUT=build/tests
mkdir -p "$OUT"
FLAGS=(-std=c++17 -O1 -municode -mwindows -DWIN32_LEAN_AND_MEAN -DUNICODE -D_UNICODE -Isrc)

build_run() {
    local name="$1"; shift
    echo "==> $name"
    # shellcheck disable=SC2086
    "$CXX" "${FLAGS[@]}" "$@" -o "$OUT/$name.exe" ${LINK_EXTRA:-}
    "$OUT/$name.exe"
}

build_run test_otp tests/test_otp.cpp src/otp.cpp
build_run test_config tests/test_config.cpp src/config.cpp src/json.cpp src/util.cpp \
    -lwindowsapp -lruntimeobject -lole32
build_run test_autostart tests/test_autostart.cpp src/autostart.cpp src/util.cpp \
    -ltaskschd -lsecur32 -lole32 -loleaut32 -luuid -ladvapi32 -luser32 -lgdi32 -lshlwapi \
    -lwindowsapp -lruntimeobject
build_run test_filter tests/test_filter.cpp src/filter.cpp src/config.cpp src/json.cpp src/util.cpp \
    src/popup.cpp src/widgets.cpp -lgdiplus -luser32 -lgdi32 -lole32 -lwindowsapp -lruntimeobject -lmsimg32
build_run test_popup_copy tests/test_popup_copy.cpp src/config.cpp src/json.cpp src/util.cpp \
    src/popup.cpp -lgdiplus -luser32 -lgdi32 -lole32 -lwindowsapp -lruntimeobject -lmsimg32
build_run test_tray tests/test_tray.cpp src/tray.cpp src/util.cpp \
    -lgdiplus -luser32 -lgdi32 -lole32 -lwindowsapp -lruntimeobject -lmsimg32
build_run test_link_cancel tests/test_link_cancel.cpp
build_run test_link_teardown tests/test_link_teardown.cpp src/ancs.cpp src/util.cpp \
    -lwindowsapp -lruntimeobject -lole32
echo "All tests passed."
