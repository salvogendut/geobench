#!/usr/bin/env bash
# Check the CPC kernel's screen routines byte-for-byte on 1984's Z80 and print
# their timings (#538). Requires the CPC build assets (make cpc) and the sibling
# 1984 checkout. BASE=<git ref> also times that revision's kernel for comparison.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
cd "$root"
emu="$(cd "${CPC1984_DIR:-../1984}" && pwd)"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
"${CC:-cc}" -std=gnu11 -O2 -I"$emu/src" "$root/tools/test_cpc_blit.c" "$emu/src/z80.c" \
    -o "$work/check"
kernel() {                               # $1 = source tree, $2 = output dir
    mkdir -p "$2/build"
    cp "$root/build/DEFAULT.SPR" "$2/build/"
    (cd "$2" && "${RASM:-rasm}" "$1/kernel/gbkern.asm" -eo -DPREEMPTIVE=1 \
        -DPREEMPTIVE_CONTEXT=1 -DTITLEBAR_TILE=1 -DSTORAGE_ALBIREO=1 -s -sl >/dev/null)
}
kernel "$root" "$work/new"
"$work/check" "$work/new/build/GBKERN.RAW" "$work/new/rasmoutput.sym"
if [ -n "${BASE:-}" ]; then
    mkdir -p "$work/base-src"
    git archive "$BASE" kernel lib | tar -x -C "$work/base-src"
    ln -s "$root/build" "$work/base-src/build"   # the kernel incbins ../build/* products
    kernel "$work/base-src" "$work/base"
    printf '%s: ' "$BASE"
    "$work/check" "$work/base/build/GBKERN.RAW" "$work/base/rasmoutput.sym" -q
fi
