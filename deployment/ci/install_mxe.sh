#!/usr/bin/env bash
# Provision Miika's published, non-relocatable SDK. No Qt build here.
set -euo pipefail

readonly SDK_URL='https://github.com/miikasyvanen/FastECU-SDK/releases/download/1.0.0'
readonly SDK_SHA256='a5a1e13df939b6e645a2bcf7b7abb9415d2cec6d64595a4f3e6dde41711de7a9'
readonly SDK_PREFIX='/home/miika/.mxe'

verify_archive() {
    local directory=$1 digest=$2
    # Do not let a downloaded checksum file select arbitrary paths.
    printf '%s  mxe-sdk.tar.gz\n' "$digest" | cmp - "$directory/SHA256SUMS"
    (cd "$directory" && printf '%s  mxe-sdk.tar.gz\n' "$digest" | sha256sum --check --strict -)
}

check_sdk() {
    local prefix=$1 target qt qmake version expected tool machine
    for target in i686-w64-mingw32.static x86_64-w64-mingw32.static; do
        for tool in g++ objdump strip; do
            [[ -x "$prefix/usr/bin/$target-$tool" ]] || { echo "Missing MXE tool: $target-$tool" >&2; return 1; }
        done
        machine=$("$prefix/usr/bin/$target-g++" -dumpmachine)
        [[ "$machine" == "$target" || "$machine" == "${target%.static}" ]] || {
            echo "Wrong compiler target: $target" >&2; return 1;
        }
        "$prefix/usr/bin/$target-g++" --version
        for qt in 5 6; do
            if [[ "$qt" == 5 ]]; then
                qmake="$prefix/usr/bin/$target-qmake-qt5"
                expected=5.15.19
            else
                qmake="$prefix/usr/bin/$target-qt6-qmake"
                expected=6.12.0
            fi
            [[ -x "$qmake" ]] || { echo "Missing MXE qmake: $qmake" >&2; return 1; }
            version=$("$qmake" -query QT_VERSION)
            [[ "$version" == "$expected" ]] || { echo "Expected $expected from $qmake, got $version" >&2; return 1; }
            echo "PASS: $target Qt $version"
            "$qmake" -query
        done
    done
}

main() {
    . /etc/os-release
    [[ "$ID" == fedora && "$VERSION_ID" == 44 && "$(uname -m)" == x86_64 ]] || {
        echo 'MXE SDK 1.0.0 requires Fedora 44 x86_64' >&2; exit 1;
    }
    if [[ -L "$SDK_PREFIX" ]] || { [[ -d "$SDK_PREFIX" ]] && [[ -n "$(ls -A "$SDK_PREFIX")" ]]; }; then
        echo "MXE destination must be empty and not a symlink: $SDK_PREFIX" >&2; exit 1
    fi
    archive_dir=$(mktemp -d)
    trap 'rm -rf -- "$archive_dir"' EXIT
    df -h "$archive_dir" /home
    for file in SHA256SUMS mxe-sdk.tar.gz; do
        curl --proto '=https' --proto-redir '=https' --fail --location --retry 3 --silent --show-error \
            "$SDK_URL/$file" -o "$archive_dir/$file"
    done
    verify_archive "$archive_dir" "$SDK_SHA256"
    mkdir -p "$SDK_PREFIX"
    tar --extract --gzip --file "$archive_dir/mxe-sdk.tar.gz" --directory "$SDK_PREFIX" --no-same-owner --no-same-permissions
    rm -f -- "$archive_dir/mxe-sdk.tar.gz"
    export PATH="$SDK_PREFIX/usr/bin:$PATH"
    check_sdk "$SDK_PREFIX"
}

if [[ "${BASH_SOURCE[0]}" == "$0" ]]; then main "$@"; fi
