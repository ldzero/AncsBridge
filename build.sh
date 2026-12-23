#!/usr/bin/env bash
# Build AncsBridge (Windows, MinGW-w64 g++ 15+).
# Usage: ./build.sh [debug|release]
set -euo pipefail
cd "$(dirname "$0")"

MODE="${1:-release}"
CXX="${CXX:-g++}"
OUT=build
mkdir -p "$OUT"

SRC=(src/ancs.cpp src/util.cpp src/link.cpp src/json.cpp src/config.cpp src/filter.cpp src/otp.cpp
     src/autostart.cpp src/widgets.cpp src/popup.cpp src/tray.cpp src/settings_window.cpp src/app_main.cpp)
LIBS=(-lwindowsapp -lole32 -lruntimeobject -lgdiplus -luser32 -lgdi32 -lshell32 -loleaut32
      -lcomctl32 -luuid -ladvapi32 -lshlwapi -lmsimg32 -ltaskschd -lsecur32)
COMMON=(-std=c++17 -municode -mwindows -DWIN32_LEAN_AND_MEAN -DUNICODE -D_UNICODE -Isrc)

if [ "$MODE" = "debug" ]; then
    FLAGS=(-O1 -g)
else
    FLAGS=(-O2 -s)
fi

echo "==> Building AncsBridge ($MODE)"
"$CXX" "${COMMON[@]}" "${FLAGS[@]}" "${SRC[@]}" -o "$OUT/AncsBridge.exe" "${LIBS[@]}"
echo "OK: $OUT/AncsBridge.exe"
