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

# Embed the application icon + version info (version comes from src/version.h).
VER=$(sed -n 's/^#define ANCSBRIDGE_VERSION "\([^"]*\)".*/\1/p' src/version.h)
VERCOMMA=$(echo "$VER" | awk -F. '{printf "%d,%d,%d,%d", $1, $2, $3, ($4 == "" ? 0 : $4)}')
ICONPATH="$(cygpath -m "$(pwd)/assets/AncsBridge.ico")"
sed -e "s|@ICONPATH@|$ICONPATH|g" -e "s|@VERCOMMA@|$VERCOMMA|g" -e "s|@VERSION@|$VER|g" \
    src/AncsBridge.rc.in > "$OUT/AncsBridge.rc"
windres -I. -O coff "$OUT/AncsBridge.rc" "$OUT/AncsBridge.res"

if [ "$MODE" = "debug" ]; then
    FLAGS=(-O1 -g)
else
    FLAGS=(-O2 -s)
fi

echo "==> Building AncsBridge ($MODE) v$VER"
"$CXX" "${COMMON[@]}" "${FLAGS[@]}" "${SRC[@]}" "$OUT/AncsBridge.res" -o "$OUT/AncsBridge.exe" "${LIBS[@]}"
echo "OK: $OUT/AncsBridge.exe"
