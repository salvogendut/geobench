#!/usr/bin/env bash
# Requires the CPC build assets (make cpc) and the sibling 1984 checkout.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
cd "$root"
emu="$(cd "${CPC1984_DIR:-../1984}" && pwd)"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
mkdir "$work/build"
cp build/DEFAULT.SPR "$work/build/"
cd "$work"
"${RASM:-rasm}" "$root/kernel/gbkern.asm" -eo -DPREEMPTIVE=1 -DPREEMPTIVE_CONTEXT=1 \
    -DTITLEBAR_TILE=1 -DSTORAGE_ALBIREO=1 -s -sl
"${CC:-cc}" -std=gnu11 -O2 -I"$emu/src" -I"$emu/web/compat" \
    "$root/tools/test_cpc_albireo.c" "$emu/src/"{z80,ch376,fat}.c -o check
# Mount a private copy: the emulated controller opens images read/write.
cp "${CPC_CARD_IMAGE:-$root/QA/CPC/GEOBENCH.IMG}" card.img
./check build/GBKERN.RAW rasmoutput.sym card.img "$root/QA/CPC/CARD/GBENCH/SETTINGS.APP"
