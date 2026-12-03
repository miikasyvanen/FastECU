#!/usr/bin/env bash
# Native Qt XML fixture test; no ECU required.
set -euo pipefail
[[ "${MSYSTEM:-}" == UCRT64 && "${MINGW_PREFIX:-}" == /ucrt64 ]] || { echo 'Run in MSYS2 UCRT64.' >&2; exit 1; }
SRC="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="$SRC/deployment/build/ecu-logger-xml"
QMAKE="$(command -v qmake6 || command -v qmake)"
[[ "$("$QMAKE" -query QT_VERSION)" == 6.* ]] || { echo 'Qt 6 required.' >&2; exit 1; }
mkdir -p "$BUILD"
cd "$BUILD"
"$QMAKE" "$(cygpath -m "$SRC/tests/ecu_logger/xml_test.pro")" CONFIG+=release CONFIG-=debug_and_release
mingw32-make -j"${JOBS:-6}"
mapfile -t EXES < <(find "$BUILD" -type f -iname ecu_logger_xml_test.exe)
[[ "${#EXES[@]}" == 1 ]] || { echo 'Expected exactly one ecu_logger_xml_test.exe.' >&2; exit 1; }
"${EXES[0]}"
