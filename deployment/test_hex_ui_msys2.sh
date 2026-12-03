#!/usr/bin/env bash
# Test-only native Qt widget smoke test; no ECU required.
set -euo pipefail
[[ "${MSYSTEM:-}" == UCRT64 && "${MINGW_PREFIX:-}" == /ucrt64 ]] || { echo 'Run in MSYS2 UCRT64.' >&2; exit 1; }
SRC="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="$SRC/deployment/build/pr04-05-qt-smoke"
QMAKE="$(command -v qmake6 || command -v qmake)"
[[ "$("$QMAKE" -query QT_VERSION)" == 6.* ]] || { echo 'Qt 6 required.' >&2; exit 1; }
mkdir -p "$BUILD"
cd "$BUILD"
"$QMAKE" "$(cygpath -m "$SRC/tests/hex_editor_test.pro")" CONFIG+=release CONFIG-=debug_and_release CONFIG+=c++17 \
    "INCLUDEPATH+=$(cygpath -m "$MINGW_PREFIX/include")" "LIBS+=-L$(cygpath -m "$MINGW_PREFIX/lib")"
mingw32-make -j"${JOBS:-6}"
mapfile -t EXES < <(find "$BUILD" -type f -iname hex_editor_test.exe)
[[ "${#EXES[@]}" == 1 ]] || { echo 'Expected exactly one hex_editor_test.exe.' >&2; exit 1; }
"${EXES[0]}"
