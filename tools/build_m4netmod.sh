#!/usr/bin/env bash
# Build a single-source CPC GB_NET backend: M4 by default (#259), or
# tools/build_m4netmod.sh build/GBNETPN.RAW pn for PicoTron/232/W.
set -euo pipefail
cd "$(dirname "$0")/.."

OUT="${1:-build/GBNETM4.RAW}"
KC="kernel/kc"
GB="lib/gb"

SDCC="${SDCC:-sdcc}"
BIN="$(dirname "$(command -v "$SDCC")")"
SDAS="$BIN/sdasz80"
MAKEBIN="$BIN/makebin"

backend="${2:-m4}"
case "$backend" in m4|pn) ;; *) echo "Unknown CPC network backend: $backend" >&2; exit 2 ;; esac
if [ "$backend" = pn ]; then
    cflags=(--max-allocs-per-node 100000)
else
    cflags=()
fi
src="$KC/gbnet_${backend}_mod.c"
work="build/${backend}netmod"
mkdir -p "$work"
mkdir -p "$(dirname "$OUT")"
. tools/build_cache.sh

deps=("$0" "tools/build_cache.sh" "$GB/crt0.s" "$src" "$KC/gbnet_owner.h")
if [ "$backend" = pn ]; then deps+=("$GB/gbpicotron.h"); fi
stamp="$OUT.stamp"
cache_key=$(printf '%s\n' \
    "build_netmod.$backend.v2" \
    "SDCC=$SDCC" \
    "SDAS=$SDAS" \
    "MAKEBIN=$MAKEBIN" \
    "CFLAGS=${cflags[*]}")
if ! gb_needs_rebuild "$OUT" "$stamp" "$cache_key" "${deps[@]}"; then
    echo "Up to date $OUT ($(stat -c%s "$OUT") bytes)"
    exit 0
fi

"$SDAS" -o "$work/crt0.rel" "$GB/crt0.s"
"$SDCC" -mz80 --fomit-frame-pointer "${cflags[@]}" -I "$KC" -I "$GB" -c "$src" -o "$work/driver.rel"
"$SDCC" -mz80 --no-std-crt0 --code-loc 0x6000 --data-loc 0x7600 \
    "$work/crt0.rel" "$work/driver.rel" -o "$work/mod.ihx"

python3 - "$work/mod.map" <<'PY'
import sys, re
area = {}
for line in open(sys.argv[1]):
    m = re.match(r'^(_CODE|_DATA|_BSS|_INITIALIZED|_GSINIT|_GSFINAL|_INITIALIZER)\s+([0-9A-Fa-f]{8})\s+([0-9A-Fa-f]{8})', line)
    if m: area[m.group(1)] = (int(m.group(2),16), int(m.group(3),16))
LOAD = ('_CODE','_GSINIT','_GSFINAL','_INITIALIZER')
img = max((area[a][0]+area[a][1]) for a in LOAD if a in area)
top = max((s+sz) for s,sz in area.values()) if area else 0
e=[]
if img > 0x7600: e.append('image ends 0x%04X > data-loc 0x7600'%img)
if top > 0x8000: e.append('data/bss ends 0x%04X > 0x8000'%top)
if e: sys.stderr.write('FIT ERROR ('+sys.argv[1]+'): '+'; '.join(e)+'\n'); sys.exit(1)
PY

"$MAKEBIN" -p "$work/mod.ihx" "$work/mod.bin"
tail -c +24577 "$work/mod.bin" > "$OUT"
gb_write_stamp "$stamp" "$cache_key"
echo "Built $OUT ($(stat -c%s "$OUT") bytes)"
