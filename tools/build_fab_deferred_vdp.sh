#!/bin/sh
# Build Fab's console8 VDP so that it runs drawing primitives the way the
# ESP32 VDP does: queued, then run at the next frame or when the VDP waits for
# completion (a pixel query, for example). Stock Fab draws each primitive as
# soon as it is read, which hides races between immediate sprite commands and
# queued drawing, such as the save-under that kept a pointer copy (#511).
# fab_rtc.patch also makes the emulated RTC settable, as on the board;
# -DFAB_NO_RTC as an extra flag builds a VDP without an RTC.
# fab_vdp_init.patch fixes a hang in stock Fab: a display controller made by
# a mode change kept a stale "busy" flag, so activating sprites could spin.
# -UFAB_DEFER as an extra flag keeps Fab's own drawing order, with the fixes.
#
# usage: build_fab_deferred_vdp.sh FAB_CHECKOUT OUT.so [EXTRA_CFLAGS...]
# Made against fab-agon-emulator 1.2.6; load the result with `--vdp OUT.so`.
set -eu
fab=$1
out=$2
shift 2
work=$(dirname "$out")/fabvdp-src
tools=$(cd "$(dirname "$0")" && pwd)
patchfile=$tools/fab_deferred_vdp.patch

[ -d "$fab/src/vdp" ] || { echo "no Fab checkout at $fab (set FAB_SRC)" >&2; exit 1; }
grep -q '^version = "1.2.6"' "$fab/Cargo.toml" ||
    echo "warning: $patchfile was made against Fab 1.2.6" >&2

# Copying over an earlier build restores the unpatched sources.
mkdir -p "$work"
cp -R "$fab/src/vdp/." "$work/"
patch -s -d "$work" -p1 < "$patchfile"
patch -s -d "$work" -p1 < "$tools/fab_rtc.patch"
patch -s -d "$work" -p1 < "$tools/fab_vdp_init.patch"
make -s -C "$work" clean >/dev/null 2>&1 || true
make -s -C "$work" -j8 EXTRA_FLAGS="-DFAB_DEFER $*" rust_glue.o vdp-console8.o userspace-vdp-gl/vdp_gl.a

# The Flatpak runtime's glibc may be older than this host's; newer glibc
# versions sqrtf, so keep that one function inside the library.
printf 'float sqrtf(float x) { return __builtin_sqrtf(x); }\n' > "$work/shim.c"
cc -O2 -fno-math-errno -fPIC -c "$work/shim.c" -o "$work/shim.o"
c++ -O2 -fPIC -shared "$work/rust_glue.o" "$work/vdp-console8.o" "$work/shim.o" \
    "$work/userspace-vdp-gl/src/vdp-gl.a" -o "$out"
case " $* " in *" -UFAB_DEFER "*) order="Fab's drawing order" ;; *) order="deferred VDP primitives" ;; esac
echo "Built $out ($order, fab_rtc.patch, fab_vdp_init.patch${*:+, $*})"
