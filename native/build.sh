#!/usr/bin/env bash
# Builds the native library (host target, or a zig triple such as
# x86_64-windows-gnu) and copies it into src/O5Script/runtimes.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$HERE"
TARGET="${1:-}"
# Own prefix per target: a shared one can pick up another target's stale output.
OUT="$HERE/zig-out/${TARGET:-host}"
rm -rf "$OUT"
# The binaries ship to other machines: no host-only CPU features or glibc.
CPU=baseline
case "${TARGET:-$(uname -m)}" in x86_64*) CPU=x86_64_v2 ;; esac
ZIG_TARGET="$TARGET"
[[ -z "$TARGET" && "$(uname -s)" == Linux ]] && ZIG_TARGET="$(uname -m)-linux-gnu.2.28"
zig build --release=fast -Dcpu="$CPU" ${ZIG_TARGET:+-Dtarget="$ZIG_TARGET"} --prefix "$OUT"

case "$(echo "${TARGET:-$(uname -s)}" | tr '[:upper:]' '[:lower:]')" in
    *linux*) OS="linux"; EXT="so"; SRC="lib/libo5script.so" ;;
    *windows*|*mingw*) OS="win"; EXT="dll"; SRC="bin/o5script.dll" ;;
    *darwin*|*macos*) OS="mac"; EXT="dylib"; SRC="lib/libo5script.dylib" ;;
    *) echo "unknown os in ${TARGET:-$(uname -s)}" >&2; exit 1 ;;
esac

# libo5script is what DllImport asks for: Mono has no import resolver. Not
# o5script.dll, which would overwrite the managed O5Script.dll on Windows.
RUNTIMES="$HERE/../src/O5Script/runtimes"
cp -f "$OUT/$SRC" "$RUNTIMES/libo5script.$EXT"
cp -f "$OUT/$SRC" "$RUNTIMES/O5ScriptNative.$OS.$EXT"
if [[ "$OS" == win ]]; then cp -f "$OUT/lib/o5script.lib" "$RUNTIMES/"; fi
if [[ -z "$TARGET" ]]; then
    mkdir -p "$HERE/zig-out/lib"
    cp -f "$OUT/$SRC" "$HERE/zig-out/lib/"
    cp -f "$OUT/bin/o5s" "$HERE/../o5s"
fi
ls -la "$RUNTIMES"
