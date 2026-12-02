#!/usr/bin/env bash
# Alternative native Win64 build, using the MSYS2 UCRT64 environment.
# Test-only helper; see ../README_PR04_05_UI_TEST.md. Not part of the PR.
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
    QMAKE="$(command -v qmake6 || command -v qmake)"
    DEPLOYQT="$(command -v windeployqt6 || command -v windeployqt)"
    MAKE="$(command -v mingw32-make)"
    [[ "$(g++ -dumpmachine)" == x86_64-w64-mingw32 ]] || { echo 'x64 compiler required.' >&2; exit 1; }
    QT_VERSION="$("$QMAKE" -query QT_VERSION)"
    [[ "$QT_VERSION" == 6.* ]] || { echo 'Qt 6 required.' >&2; exit 1; }
    QT_PLUGINS="$(cygpath -u "$("$QMAKE" -query QT_INSTALL_PLUGINS)")"
    # Resolve the actual DLL pair from the installed package, not a fixed ABI.
    OPENSSL_PACKAGE=mingw-w64-ucrt-x86_64-openssl
    OPENSSL_VERSION="$(pacman -Q "$OPENSSL_PACKAGE")"
    OPENSSL_FILES="$(pacman -Qlq "$OPENSSL_PACKAGE")"
    OPENSSL_DLLS=()
    while IFS= read -r file; do
        file="${file%$'\r'}"
        case "$file" in
            "$MINGW_PREFIX"/bin/libcrypto-*-x64.dll|"$MINGW_PREFIX"/bin/libssl-*-x64.dll)
                [[ -f "$file" ]] || { echo "Missing package file: $file" >&2; exit 1; }
                OPENSSL_DLLS+=("${file##*/}")
                ;;
        esac
    done <<< "$OPENSSL_FILES"
    [[ "${#OPENSSL_DLLS[@]}" == 2 ]] || {
        echo "Expected one OpenSSL crypto/ssl DLL pair in $OPENSSL_PACKAGE." >&2
        exit 1
    }
    crypto_dll= ssl_dll=
    for dll in "${OPENSSL_DLLS[@]}"; do
        case "$dll" in libcrypto-*) crypto_dll="$dll" ;; libssl-*) ssl_dll="$dll" ;; esac
    done
    [[ -n "$crypto_dll" && "$ssl_dll" == "libssl-${crypto_dll#libcrypto-}" ]] || {
        echo 'OpenSSL DLL versions do not match.' >&2; exit 1;
    }
    echo "OpenSSL package: $OPENSSL_VERSION"
    printf 'OpenSSL DLL: %s\n' "${OPENSSL_DLLS[@]}"

    # Reject unavailable versions in actual PE imports; never rename DLLs.
    check_openssl_imports() {
        local pe="$1" imports dll
        imports="$(objdump -p "$pe" | awk '/DLL Name:/{sub(/\r$/, "", $3); print $3}')" || return 1
        while IFS= read -r dll; do
            case "${dll,,}" in
                libcrypto*.dll|libssl*.dll)
                    if [[ ! -f "$MINGW_PREFIX/bin/$dll" ]]; then
                        echo "Missing OpenSSL import $dll required by $pe" >&2
                        echo 'Use matching Qt/OpenSSL packages; rebuild the EXE if its ABI changed.' >&2
                        return 1
                    fi
                    ;;
            esac
        done <<< "$imports"
    }
    OPENSSL_PLUGIN="$QT_PLUGINS/tls/qopensslbackend.dll"
    [[ -f "$OPENSSL_PLUGIN" ]] || {
        echo "Missing $OPENSSL_PLUGIN; check mingw-w64-ucrt-x86_64-qt6-base." >&2
        exit 1
    }
    echo "Qt version: $QT_VERSION"
    echo "Qt plugins: $QT_PLUGINS"
    echo "Compiler: $(g++ -dumpmachine)"
    SRC="$(dirname "$DEPLOY")"
    BUILD="$DEPLOY/build/win64-qt6-ucrt64-pr04-05"
    DIST="$DEPLOY/dist/FastECU-PR04-05-win64-qt6"
    BRIDGE_SRC="$SRC/serial_port/j2534_bridge"
    HOST="$BUILD/j2534_bridge/j2534_bridge_host.exe"
    # R1-R5 used local profiles. Preserve them outside both cleanable
    # directories before removing the old distribution or build tree.
    LEGACY_RECORD="$DEPLOY/legacy-runtime-profile.txt"
    has_legacy_data() {
        local root="$1" dir
        if [[ -e "$root/config/fastecu.cfg" || -L "$root/config/fastecu.cfg" ||
              -e "$root/config/logger.cfg" || -L "$root/config/logger.cfg" ]]; then
            return 0
        fi
        for dir in calibrations definitions datalogs syslogs kernels; do
            if [[ -d "$root/$dir" || -L "$root/$dir" ]]; then
                return 0
            fi
        done
        return 1
    }
    preserve_legacy_profile() {
        local tree="$1" profile="$2" prefer="$3"
        local backup original_root record_tmp saved_root
        if ! has_legacy_data "$tree/$profile"; then
            return 0
        fi
        mkdir -p "$DEPLOY/legacy-runtime-backups"
        backup="$(mktemp -d "$DEPLOY/legacy-runtime-backups/profile-XXXXXXXX")"
        original_root="$(cygpath -m "$tree/$profile")"
        mv -- "$tree" "$backup/preserved"
        echo "Preserved legacy profile: $backup/preserved/$profile"
        # Keep data-only backups, but do not advertise them as settings sources.
        if [[ ! -f "$backup/preserved/$profile/config/fastecu.cfg" ]]; then
            return 0
        fi
        # Prefer the actually deployed runtime over a secondary build-tree
        # profile. Never discard an already preserved profile or its files.
        if [[ "$prefer" != yes && -f "$LEGACY_RECORD" ]]; then
            return 0
        fi
        record_tmp="$(mktemp "$DEPLOY/.legacy-profile-XXXXXXXX")"
        saved_root="$(cygpath -m "$backup/preserved/$profile")"
        printf '%s\n%s\n' "$saved_root" "$original_root" > "$record_tmp"
        mv -f -- "$record_tmp" "$LEGACY_RECORD"
    }
    preserve_legacy_runtime() {
        preserve_legacy_profile "$DIST" runtime yes
    }
    preserve_legacy_build() {
        if [[ -e "$BUILD/config/fastecu.cfg" ]]; then
            preserve_legacy_profile "$BUILD" . no
        elif [[ -e "$BUILD/release/config/fastecu.cfg" ]]; then
            preserve_legacy_profile "$BUILD" release no
        elif [[ -e "$BUILD/debug/config/fastecu.cfg" ]]; then
            preserve_legacy_profile "$BUILD" debug no
        elif has_legacy_data "$BUILD"; then
            preserve_legacy_profile "$BUILD" . no
        elif has_legacy_data "$BUILD/release"; then
            preserve_legacy_profile "$BUILD" release no
        elif has_legacy_data "$BUILD/debug"; then
            preserve_legacy_profile "$BUILD" debug no
        fi
    }
    # Default: clean rebuild. --deploy-only: reuse a successfully built EXE.
    [[ "$#" -le 1 ]] || { echo 'Usage: build_win64_msys2.sh [--deploy-only]' >&2; exit 2; }
    case "${1:-}" in
        '')
            X86_CXX=/mingw32/bin/i686-w64-mingw32-g++.exe
            [[ -x "$X86_CXX" ]] || {
                echo 'Install x86 helper compiler: pacman -S --needed mingw-w64-i686-gcc' >&2; exit 1;
            }
            [[ "$(PATH="/mingw32/bin:$PATH" "$X86_CXX" -dumpmachine)" == i686-w64-mingw32 ]] || { echo 'x86 compiler required.' >&2; exit 1; }
            preserve_legacy_runtime
            preserve_legacy_build
            rm -rf -- "$BUILD" "$DIST"
            mkdir -p "$BUILD/j2534_bridge"
            echo '[build] Building statically linked x86 J2534 helper (no Qt/OpenSSL)'
            PATH="/mingw32/bin:$PATH" "$X86_CXX" -std=c++17 -O2 -static -static-libgcc -static-libstdc++ \
                "$(cygpath -m "$BRIDGE_SRC/host_main.cpp")" \
                "$(cygpath -m "$BRIDGE_SRC/j2534_bridge_protocol.cpp")" \
                -o "$(cygpath -m "$HOST")"
            cd "$BUILD"
            echo '[build] Generating Makefile with qmake'
            "$QMAKE" "$(cygpath -m "$SRC/FastECU.pro")" CONFIG+=release CONFIG-=debug_and_release CONFIG+=c++17 \
                "INCLUDEPATH+=$(cygpath -m "$MINGW_PREFIX/include")" "LIBS+=-L$(cygpath -m "$MINGW_PREFIX/lib")"
            [[ -f Makefile ]] || { echo 'Makefile was not generated by qmake.' >&2; exit 1; }
            "$MAKE" -j"${JOBS:-6}"
            ;;
        --deploy-only)
            [[ -d "$BUILD" ]] || { echo 'Build directory missing; run without --deploy-only.' >&2; exit 1; }
            ;;
        *) echo 'Usage: build_win64_msys2.sh [--deploy-only]' >&2; exit 2 ;;
    esac
    mapfile -t EXES < <(find "$BUILD" -type f -iname FastECU.exe)
    [[ "${#EXES[@]}" == 1 ]] || { echo 'Expected exactly one FastECU.exe.' >&2; exit 1; }
    objdump -f "${EXES[0]}" | grep -q 'file format pei-x86-64' || { echo 'Built EXE is not x64.' >&2; exit 1; }
    [[ -f "$HOST" ]] || { echo 'Missing x86 helper; run a full build.' >&2; exit 1; }
    objdump -f "$HOST" | grep -q 'file format pei-i386' || { echo 'J2534 helper is not x86.' >&2; exit 1; }
    # Host is deliberately static: refuse accidental imports from either MinGW runtime.
    WIN_DIR="${WINDIR:-${windir:-${SystemRoot:-${SYSTEMROOT:-}}}}"
    [[ -n "$WIN_DIR" ]] || { echo 'Cannot resolve Windows directory.' >&2; exit 1; }
    WOW64_DIR="$(cygpath -u "$WIN_DIR")/SysWOW64"
    [[ -d "$WOW64_DIR" ]] || { echo 'Windows SysWOW64 directory missing.' >&2; exit 1; }
    host_imports="$(objdump -p "$HOST" | awk '/DLL Name:/{sub(/\r$/, "", $3); print $3}')"
    while IFS= read -r dll; do
        [[ -n "$dll" ]] || continue
        case "${dll,,}" in
            api-ms-win-*|ext-ms-win-*) continue ;;
        esac
        if [[ ! -f "$WOW64_DIR/$dll" ]]; then
            echo "Unexpected non-system x86 helper import: $dll" >&2; exit 1
        fi
    done <<< "$host_imports"
    echo '[deploy] Checking OpenSSL imports before staging'
    check_openssl_imports "${EXES[0]}"
    check_openssl_imports "$OPENSSL_PLUGIN"
    check_openssl_imports "$MINGW_PREFIX/bin/Qt6Network.dll"
    preserve_legacy_runtime
    rm -rf -- "$DIST"
    RUNTIME="$DIST/runtime"
    mkdir -p "$RUNTIME"
    cp "${EXES[0]}" "$RUNTIME/FastECU.exe"
    # The runtime DLLs are collected below; avoid windeployqt's duplicate runtime step.
    echo "[deploy] Starting windeployqt (timeout: ${DEPLOY_TIMEOUT:-180s})"
    if timeout --kill-after=10s "${DEPLOY_TIMEOUT:-180s}" "$DEPLOYQT" \
        --release --no-compiler-runtime --no-translations --force-openssl --no-system-dxc-compiler \
        "$(cygpath -m "$RUNTIME/FastECU.exe")"; then
        echo '[deploy] windeployqt completed successfully'
    else
        rc=$?
        echo "[deploy] windeployqt failed (exit=$rc); distribution is incomplete." >&2
        if [[ "$rc" == 124 || "$rc" == 137 ]]; then
            echo '[deploy] windeployqt exceeded its timeout or was killed.' >&2
        fi
        exit "$rc"
    fi
    echo '[deploy] Copying OpenSSL DLLs and TLS plugin'
    # Qt may load OpenSSL at runtime, so PE import traversal alone is insufficient.
    for dll in "${OPENSSL_DLLS[@]}"; do
        cp -v -- "$MINGW_PREFIX/bin/$dll" "$RUNTIME/$dll"
    done
    mkdir -p "$RUNTIME/tls"
    cp -v -- "$OPENSSL_PLUGIN" "$RUNTIME/tls/qopensslbackend.dll"
    # Copy runtime DLLs from the same toolchain recursively, including OpenSSL.
    # Windows-provided DLLs are deliberately not copied from the system directory.
    echo '[deploy] Resolving runtime DLL imports'
    pass=0
    while :; do
        pass=$((pass + 1))
        echo "[deploy] Runtime DLL scan: pass $pass"
        added=0
        while IFS= read -r -d '' pe; do
            imports="$(objdump -p "$pe" | awk '/DLL Name:/{sub(/\r$/, "", $3); print $3}')"
            while IFS= read -r dll; do
                [[ -n "$dll" ]] || continue
                [[ ! -f "$RUNTIME/$dll" ]] || continue
                if [[ -f "$MINGW_PREFIX/bin/$dll" ]]; then
                    cp -v -- "$MINGW_PREFIX/bin/$dll" "$RUNTIME/$dll"
                    added=1
                fi
            done <<< "$imports"
        done < <(find "$RUNTIME" -type f \( -iname '*.exe' -o -iname '*.dll' \) -print0)
        [[ "$added" == 1 ]] || break
    done
    echo '[deploy] Checking PE architecture'
    while IFS= read -r -d '' pe; do
        check_openssl_imports "$pe"
        objdump -f "$pe" | grep -q 'file format pei-x86-64' || { echo "Not x64: $pe" >&2; exit 1; }
    done < <(find "$RUNTIME" -type f \( -iname '*.exe' -o -iname '*.dll' \) -print0)
    # Stage the x86 helper only AFTER the x64 DLL scan and PE checks. Keep its
    # directory separate so Windows cannot resolve an x86 DLL in the x64 app.
    mkdir -p "$RUNTIME/j2534_bridge"
    cp -v "$HOST" "$RUNTIME/j2534_bridge/j2534_bridge_host.exe"
    # Build the small native launcher even in --deploy-only mode. The actual
    # Qt executable and all of its DLLs/plugins remain together in runtime/.
    echo '[deploy] Building native x64 launcher'
    (cd "$SRC" && windres -i fastecu.rc -o "$(cygpath -m "$BUILD/fastecu_launcher_res.o")" --include-dir=.)
    g++ -std=c++17 -O2 -Wall -Wextra -Werror -static -static-libgcc -static-libstdc++ -municode -mwindows \
        "$(cygpath -m "$DEPLOY/fastecu_launcher.cpp")" "$(cygpath -m "$BUILD/fastecu_launcher_res.o")" \
        -o "$(cygpath -m "$DIST/FastECU.exe")" -luser32
    objdump -f "$DIST/FastECU.exe" | grep -q 'file format pei-x86-64' || { echo 'Launcher is not x64.' >&2; exit 1; }
    SYSTEM64_DIR="$(cygpath -u "$WIN_DIR")/System32"
    launcher_imports="$(objdump -p "$DIST/FastECU.exe" | awk '/DLL Name:/{sub(/\r$/, "", $3); print $3}')"
    while IFS= read -r dll; do
        [[ -n "$dll" ]] || continue
        case "${dll,,}" in
            api-ms-win-*|ext-ms-win-*) continue ;;
        esac
        [[ -f "$SYSTEM64_DIR/$dll" ]] || { echo "Unexpected non-system launcher import: $dll" >&2; exit 1; }
    done <<< "$launcher_imports"
    # User settings live in Documents/FastECU, independently of this build.
    # Stock config/kernel resources are embedded in FastECU.exe. Only a pointer
    # to an old, preserved profile is staged for first-launch migration.
    if [[ -f "$LEGACY_RECORD" ]]; then
        cp -- "$LEGACY_RECORD" "$RUNTIME/legacy-profile.txt"
    fi
    cp "$SRC/LICENSE" "$DIST/LICENSE"
    sha256sum "$DIST/FastECU.exe" "$RUNTIME/FastECU.exe" "$RUNTIME/j2534_bridge/j2534_bridge_host.exe"
    echo "Built and staged: $DIST"
    echo 'Windows launch and actual ECU connection must still be tested.'

) 2>&1 | awk '{ sub(/\r$/, ""); print strftime("[%Y-%m-%d %H:%M:%S]"), $0; fflush() }' | tee "$LOG"
status=("${PIPESTATUS[@]}")
printf 'Build log: %s\n' "$LOG"
if (( status[0] != 0 )); then exit "${status[0]}"; fi
if (( status[1] != 0 )); then exit "${status[1]}"; fi
exit "${status[2]}"
