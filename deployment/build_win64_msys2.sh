#!/usr/bin/env bash
# MSYS2 UCRT64: build the standalone Qt 6 application and the x86 J2534 bridge.
# Run once: pacman -S --needed mingw-w64-ucrt-x86_64-{gcc,make,qt6-static,openssl} mingw-w64-i686-gcc
# --deploy-only reuses a completed static build of this software version.
set -uo pipefail
# Store logs next to (not inside) the per-configuration build directory.
DEPLOY="$(cd "$(dirname "$0")" && pwd)" || exit 1
LOG_DIR="$DEPLOY/build/logs"
mkdir -p -- "$LOG_DIR" || exit 1
LOG="$(mktemp "$LOG_DIR/build_$(date +%Y%m%d_%H%M%S)_XXXXXX.log")" || exit 1
printf 'Build log: %s\n' "$LOG"

# Run in a separate shell so errexit remains effective, including under tee.
# Preserve the actual build exit status, not merely tee's exit status.
(
    set -euo pipefail
    SECONDS=0
    trap 'rc=$?; echo "Finished: exit=$rc, elapsed=${SECONDS}s"; exit "$rc"' EXIT
    printf 'Started: %s\n' "$(date '+%Y-%m-%d %H:%M:%S %z')"
    printf 'Arguments:'; printf ' %q' "$@"; printf '\n'
    [[ "${MSYSTEM:-}" == UCRT64 && "${MINGW_PREFIX:-}" == /ucrt64 ]] || { echo 'Run this script in MSYS2 UCRT64.' >&2; exit 1; }
    if (( $# > 1 )) || [[ $# == 1 && "$1" != --deploy-only ]]; then
        echo 'Usage: build_win64_msys2.sh [--deploy-only]' >&2; exit 2
    fi

    SRC="$(dirname "$DEPLOY")"
    # Same version and accepted format as deployment/release_assets.py.
    VERSION="$(sed -nE 's/.*\bsoftware_version[[:space:]]*=[[:space:]]*"([^"]*)".*/\1/p' "$SRC/file_actions.h")"
    [[ "$VERSION" =~ ^[0-9]+\.[0-9]+\.[0-9]+([.-][A-Za-z0-9]+)*$ ]] || {
        echo 'Expected one valid software_version in file_actions.h.' >&2; exit 1;
    }
    NAME="FastECU-$VERSION-win64-qt6"
    BUILD="$DEPLOY/build/$NAME-ucrt64-static"
    DIST="$DEPLOY/dist/$NAME"
    BRIDGE_SRC="$SRC/serial_port/j2534_bridge"
    HELPER=j2534_bridge/j2534_bridge_host.exe
    HOST="$BUILD/$HELPER"
    echo "Target: $DIST"

    if [[ "${1:-}" != --deploy-only ]]; then
        QT_ROOT="$MINGW_PREFIX/qt6-static"
        QMAKE="$QT_ROOT/bin/qmake6.exe"
        QT_DATA="$QT_ROOT/share/qt6"
        SPEC="$QT_DATA/mkspecs/win32-g++"
        [[ -x "$QMAKE" && -f "$QT_ROOT/lib/libQt6Core.a" && -f "$MINGW_PREFIX/lib/libcrypto.a" ]] || {
            echo 'Install static Qt and OpenSSL: pacman -S --needed mingw-w64-ucrt-x86_64-qt6-static mingw-w64-ucrt-x86_64-openssl' >&2
            exit 1
        }
        QT_VERSION="$("$QMAKE" -query QT_VERSION)"
        [[ "$QT_VERSION" == 6.* ]] || { echo 'Qt 6 required.' >&2; exit 1; }
        echo "Static Qt: $QT_VERSION ($QMAKE)"
        # MSYS2 keeps the static Qt mkspecs and host tools under share/qt6.
        # Do not let a dynamic Qt installation supply specs or feature files.
        for file in "$SPEC/qmake.conf" "$QT_DATA/mkspecs/qconfig.pri" "$QT_DATA/mkspecs/modules/qt_lib_core.pri"; do
            [[ -f "$file" ]] || {
                echo "Missing static Qt file: $file" >&2
                echo 'Reinstall with: pacman -S mingw-w64-ucrt-x86_64-qt6-static' >&2
                exit 1
            }
        done
        unset QMAKESPEC QMAKEPATH QMAKEFEATURES XQMAKESPEC
        export PATH="$QT_DATA/bin:$QT_ROOT/bin:$PATH"
        MAKE="$(command -v mingw32-make)"
        [[ "$(g++ -dumpmachine)" == x86_64-w64-mingw32 ]] || { echo 'x64 compiler required.' >&2; exit 1; }
        X86_CXX=/mingw32/bin/i686-w64-mingw32-g++.exe
        [[ -x "$X86_CXX" ]] || {
            echo 'Install x86 helper compiler: pacman -S --needed mingw-w64-i686-gcc' >&2; exit 1;
        }
        [[ "$(PATH="/mingw32/bin:$PATH" "$X86_CXX" -dumpmachine)" == i686-w64-mingw32 ]] || { echo 'x86 compiler required.' >&2; exit 1; }

        # Never clean the legacy runtime, or a build tree used as a portable profile.
        for root in "$BUILD" "$BUILD/release" "$BUILD/debug"; do
            for dir in config calibrations definitions datalogs syslogs kernels; do
                if [[ -e "$root/$dir" || -L "$root/$dir" ]]; then
                    echo "Move user data out of $root/$dir before rebuilding." >&2; exit 1
                fi
            done
        done
        rm -rf -- "$BUILD"
        mkdir -p "$BUILD/j2534_bridge"
        cd "$BUILD"
        # Keep overrides local to this build, including when MSYS2 is relocated.
        cat > qt.conf <<EOF
[Paths]
Prefix=$(cygpath -m "$QT_ROOT")
Headers=include/qt6
Libraries=lib
Binaries=bin
LibraryExecutables=share/qt6/bin
Data=share/qt6
ArchData=share/qt6
Plugins=share/qt6/plugins
HostData=share/qt6
HostBinaries=share/qt6/bin
HostLibraryExecutables=share/qt6/bin
EOF
        QT_CONF="$(cygpath -m "$BUILD/qt.conf")"
        echo "[build] Configuring static FastECU x64 with $SPEC"
        "$QMAKE" -query -qtconf "$QT_CONF" | grep -E '^QT_(HOST_DATA|HOST_BINS|INSTALL_(HEADERS|LIBS|ARCHDATA)):'
        # Static qmake imports every image format by default. MSYS2 can ship
        # the TIFF/WebP plugins without their third-party static libraries.
        image_formats="qgif qicns qico qjpeg qsvg qtga qwbmp"
        skipped=()
        optional_format() {
            local plugin="$1" lib
            shift
            for lib in "$@"; do
                if [[ ! -f "$MINGW_PREFIX/lib/lib$lib.a" ]]; then
                    echo "[build] Skipping optional $plugin (missing lib$lib.a)"
                    skipped+=("$plugin")
                    return
                fi
            done
            image_formats+=" $plugin"
        }
        optional_format qtiff tiff zstd lzma Lerc jbig jpeg deflate
        optional_format qwebp webp webpdemux webpmux sharpyuv
        echo "[build] Static image formats: $image_formats"
        "$QMAKE" -qtconf "$QT_CONF" -spec "$(cygpath -m "$SPEC")" "$(cygpath -m "$SRC/FastECU.pro")" CONFIG+=release CONFIG-=debug_and_release \
            "QTPLUGIN.imageformats=$image_formats" \
            "INCLUDEPATH+=$(cygpath -m "$MINGW_PREFIX/include")" "LIBS+=-L$(cygpath -m "$MINGW_PREFIX/lib")" \
            -after 'QMAKE_LFLAGS+=-static -s' 'LIBS+=-lws2_32 -lcrypt32 -ladvapi32 -lbcrypt -luser32'
        [[ -s Makefile ]] || { echo 'qmake did not generate a Makefile.' >&2; exit 1; }
        for plugin in "${skipped[@]}"; do
            if grep -Fq "lib$plugin.a" Makefile; then
                echo "qmake still links disabled image plugin $plugin. Check $BUILD/Makefile." >&2
                exit 1
            fi
        done
        echo '[build] Building static x86 J2534 helper'
        PATH="/mingw32/bin:$PATH" "$X86_CXX" -std=c++17 -O2 -s -static -static-libgcc -static-libstdc++ \
            "$(cygpath -m "$BRIDGE_SRC/host_main.cpp")" \
            "$(cygpath -m "$BRIDGE_SRC/j2534_bridge_protocol.cpp")" \
            -o "$(cygpath -m "$HOST")"
        echo '[build] Building static FastECU x64'
        # qmake merges and reorders LIBS. In static Qt 6.12 this puts
        # graphite2/rpcrt4 before harfbuzz, bz2 before freetype and bcrypt
        # before crypto. Group the final list so GNU ld rescans archives.
        cat > static-link.mk <<'EOF'
include Makefile
ifeq ($(strip $(LIBS)),)
$(error Expected qmake to generate a nonempty LIBS variable)
endif
override LIBS := -Wl,--start-group $(LIBS) -Wl,--end-group
EOF
        "$MAKE" -f static-link.mk -j"${JOBS:-6}"
        touch "$BUILD/.build-complete"
    fi

    [[ -f "$BUILD/.build-complete" && -s "$HOST" ]] || {
        echo 'No complete static build for this version. Run without --deploy-only.' >&2; exit 1;
    }
    mapfile -t EXES < <(find "$BUILD" -type f -iname FastECU.exe)
    [[ "${#EXES[@]}" == 1 ]] || { echo 'Expected exactly one FastECU.exe.' >&2; exit 1; }
    WIN_DIR="${WINDIR:-${windir:-${SystemRoot:-${SYSTEMROOT:-}}}}"
    [[ -n "$WIN_DIR" ]] || { echo 'Cannot resolve Windows directory.' >&2; exit 1; }
    WIN_DIR="$(cygpath -u "$WIN_DIR")"
    check_binary() {
        local exe="$1" format="$2" system="$3" imports dll
        [[ -d "$system" ]] || { echo "Missing Windows system directory: $system" >&2; return 1; }
        objdump -f "$exe" | grep -F "file format $format" >/dev/null || {
            echo "Expected $format executable: $exe" >&2; return 1;
        }
        imports="$(objdump -p "$exe" | awk '/DLL Name:/{sub(/\r$/, "", $3); print $3}')"
        [[ -n "$imports" ]] || { echo "Cannot verify imports: $exe" >&2; return 1; }
        while IFS= read -r dll; do
            case "${dll,,}" in
                api-ms-win-*|ext-ms-win-*) continue ;;
                qt6*|libcrypto*|libssl*|libgcc*|libstdc++*|libwinpthread*) ;;
                *) [[ ! -f "$system/$dll" ]] || continue ;;
            esac
            echo "Non-system dependency in $exe: $dll. A static build is required." >&2
            return 1
        done <<< "$imports"
    }
    check_binary "${EXES[0]}" pei-x86-64 "$WIN_DIR/System32"
    check_binary "$HOST" pei-i386 "$WIN_DIR/SysWOW64"

    # Stage first. Keep an existing distribution intact on build or copy failure.
    mkdir -p "$DEPLOY/dist"
    WORK="$(mktemp -d "$DEPLOY/dist/.$NAME-XXXXXXXX")"
    STAGE="$WORK/new"
    cleanup() {
        local rc=$?
        if [[ -d "$WORK/old" && ! -e "$DIST" ]]; then
            mv -T -- "$WORK/old" "$DIST" || echo "Previous distribution retained at $WORK/old" >&2
        fi
        if [[ ! -d "$WORK/old" ]]; then rm -rf -- "$WORK"; fi
        echo "Finished: exit=$rc, elapsed=${SECONDS}s"
        exit "$rc"
    }
    trap cleanup EXIT
    mkdir -p "$STAGE/j2534_bridge"
    cp -- "${EXES[0]}" "$STAGE/FastECU.exe"
    cp -- "$HOST" "$STAGE/$HELPER"
    cp -- "$SRC/LICENSE" "$STAGE/LICENSE"
    (cd "$STAGE" && sha256sum FastECU.exe "$HELPER")

    # Only replace a previous release layout. Leave user data in place.
    if [[ -e "$DIST" || -L "$DIST" ]]; then
        [[ -d "$DIST" && ! -L "$DIST" ]] || { echo "Unexpected output path: $DIST" >&2; exit 1; }
        extra="$(cd "$DIST" && find . -mindepth 1 \
            ! \( -type f \( -path ./FastECU.exe -o -path ./LICENSE -o -path "./$HELPER" \) \) \
            ! \( -type d -path ./j2534_bridge \) -print -quit)"
        [[ -z "$extra" ]] || { echo "Preserving unexpected file: $DIST/$extra. Move the old folder before deploying." >&2; exit 1; }
        mv -T -- "$DIST" "$WORK/old"
    fi
    mv -T -- "$STAGE" "$DIST"
    rm -rf -- "$WORK/old"
    echo "Built and staged: $DIST"
    echo 'Windows launch and actual ECU connection must still be tested.'

) 2>&1 | awk '{ sub(/\r$/, ""); print strftime("[%Y-%m-%d %H:%M:%S]"), $0; fflush() }' | tee "$LOG"
status=("${PIPESTATUS[@]}")
printf 'Build log: %s\n' "$LOG"
if (( status[0] != 0 )); then exit "${status[0]}"; fi
if (( status[1] != 0 )); then exit "${status[1]}"; fi
exit "${status[2]}"
