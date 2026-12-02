#!/bin/bash
# Cross-compile a static FastECU.exe for Windows on Linux, using MXE.
# Optional --j2534-bridge (64 only): bundle a separate x86 J2534 helper.
#   qt6 -> Windows 10/11
#   qt5 -> Windows 7 (also runs on 10/11)
# Architecture defaults to 32-bit; pass 64 (or --64) for a 64-bit build.
# Usage: deployment/build_windows.sh [qt6|qt5] [32|64] [--j2534-bridge] [MXE dir, default ~/.mxe]
#   (tokens may be given in any order; anything unrecognised is the MXE dir)
# Build files go to deployment/build/win<arch>-<qt>/, the .exe to deployment/dist/.
set -euo pipefail

QTVER=qt6
ARCH=32
BRIDGE=0
MXE="${MXE_DIR:-$HOME/.mxe}"

for arg in "$@"; do
    case "$arg" in
        qt5|qt6)              QTVER="$arg" ;;
        32|--32|win32|x86)    ARCH=32 ;;
        64|--64|win64|x86_64) ARCH=64 ;;
        --j2534-bridge)       BRIDGE=1 ;;
        *)                    MXE="$arg" ;;
    esac
done

case "$ARCH" in
    32) TARGET=i686-w64-mingw32.static ;;
    64) TARGET=x86_64-w64-mingw32.static ;;
    *)  echo "usage: $0 [qt6|qt5] [32|64] [mxe dir]" >&2; exit 1 ;;
esac

if [ "$BRIDGE" = 1 ] && [ "$ARCH" != 64 ]; then
    echo "--j2534-bridge requires a 64-bit FastECU build" >&2
    exit 1
fi
DEPLOY="$(cd "$(dirname "$0")" && pwd)"
SRC="$(dirname "$DEPLOY")"
VERSION="$(grep -oP 'software_version = "\K[^"]+' "$SRC/file_actions.h")"

case "$QTVER" in
    qt5) QMAKE="$MXE/usr/bin/$TARGET-qmake-qt5" ;;
    qt6) QMAKE="$MXE/usr/bin/$TARGET-qt6-qmake" ;;
    *) echo "usage: $0 [qt6|qt5] [32|64] [mxe dir]" >&2; exit 1 ;;
esac
[ -x "$QMAKE" ] || { echo "qmake not found: $QMAKE (build the $TARGET Qt in MXE first)" >&2; exit 1; }

export PATH="$MXE/usr/bin:$PATH"
if [ "$BRIDGE" = 1 ]; then
    HOST_CXX="$MXE/usr/bin/i686-w64-mingw32.static-g++"
    [ -x "$HOST_CXX" ] || { echo "Missing MXE x86 C++ compiler: $HOST_CXX" >&2; exit 1; }
fi
BUILD="$DEPLOY/build/win$ARCH-$QTVER"
mkdir -p "$BUILD" "$DEPLOY/dist"
cd "$BUILD"
"$QMAKE" "$SRC/FastECU.pro" CONFIG+=release CONFIG-=debug_and_release
make -j"${JOBS:-6}"

EXE="$(find "$BUILD" -maxdepth 2 -name FastECU.exe -newer "$SRC/FastECU.pro" | head -1)"
[ -n "$EXE" ] || EXE="$(find "$BUILD" -maxdepth 2 -name FastECU.exe | head -1)"
"$TARGET-strip" "$EXE"
OUT="$DEPLOY/dist/FastECU-$VERSION-win$ARCH-$QTVER.exe"
cp "$EXE" "$OUT"
echo "Built: $OUT"
# show DLL imports - should be Windows system DLLs only
"$TARGET-objdump" -p "$OUT" | grep 'DLL Name' | sort -u

if [ "$BRIDGE" = 1 ]; then
    HOST_SRC="$SRC/serial_port/j2534_bridge"
    HOST_DIR="$BUILD/j2534_bridge"
    mkdir -p "$HOST_DIR"
    HOST="$HOST_DIR/j2534_bridge_host.exe"
    "$HOST_CXX" -std=c++17 -O2 -static -static-libgcc -static-libstdc++ \
        "$HOST_SRC/host_main.cpp" "$HOST_SRC/j2534_bridge_protocol.cpp" -o "$HOST"
    "$MXE/usr/bin/i686-w64-mingw32.static-objdump" -f "$HOST" | grep -q 'file format pei-i386'
    "$MXE/usr/bin/i686-w64-mingw32.static-strip" "$HOST"
    BUNDLE="$DEPLOY/dist/FastECU-$VERSION-win64-$QTVER-j2534"
    mkdir -p "$BUNDLE/j2534_bridge"
    cp "$OUT" "$BUNDLE/FastECU.exe"
    cp "$HOST" "$BUNDLE/j2534_bridge/j2534_bridge_host.exe"
    cp "$SRC/LICENSE" "$BUNDLE/LICENSE"
    echo "Built optional x64/x86 J2534 bundle: $BUNDLE"
fi
