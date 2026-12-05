# Embedded APP icon format

GEOBENCH applications may begin with an optional `GBAP` executable preamble.
The first three bytes remain a Z80 `JP` to the relocated application entry, so
the kernel continues launching every `.APP` at `#4000`. Headerless applications
remain valid and use their mapped or generic `.IST` icon.

All embedded icons are 32x32 pixels:

- codec `1`: portable four-colour CPC Mode-1 packing, 8 bytes per row and
  256 bytes total;
- codec `7`: native MSX Screen-7 packing, two four-bit pixels per byte,
  16 bytes per row and 512 bytes total.

## GBAP v1

V1 carries one codec-1 icon:

| Offset | Size | Meaning |
|---:|---:|---|
| 0 | 3 | `JP #4110` |
| 3 | 4 | ASCII `GBAP` |
| 7 | 1 | version `1` |
| 8 | 1 | codec `1` |
| 9 | 1 | packed row width `8` |
| 10 | 1 | height `32` |
| 11 | 2 | bitmap length `256` |
| 13 | 2 | bitmap offset `16` |
| 15 | 1 | reserved |
| 16 | 256 | canonical bitmap |

`APP_ICON=path/icon.asm` continues to generate this byte-identical format.
GEOBENCH-owned applications keep this source beside `main.c`.

## GBAP v2

V2 adds an explicit resource directory:

| Offset | Size | Meaning |
|---:|---:|---|
| 0 | 3 | `JP` to `#4000 + preamble size` |
| 3 | 4 | ASCII `GBAP` |
| 7 | 1 | version `2` |
| 8 | 1 | resource count |
| 9 | 1 | directory entry size, currently `8` |
| 10 | 2 | complete preamble size |
| 12 | 2 | directory offset, currently `16` |
| 14 | 2 | reserved |

Each eight-byte directory entry is:

| Entry offset | Size | Meaning |
|---:|---:|---|
| 0 | 1 | codec |
| 1 | 1 | packed row width |
| 2 | 1 | height |
| 3 | 1 | flags, currently zero |
| 4 | 2 | bitmap length |
| 6 | 2 | bitmap offset from APP start |

Entry 0 is the required codec-1 fallback. Entry 1 may be codec 7. A dual
32x32 header is 800 bytes, relocates the entry to `#4320`, and is produced with:

```sh
APP_ICON=apps/example/icon.asm \
APP_ICON16=apps/example/icon16.asm \
tools/build_capp.sh apps/example build/EXAMPLE.RAW
```

The 16-colour ASM source declares its packing explicitly:

```asm
appicon16_mode  equ 7
appicon16_w     equ 16
appicon16_h     equ 32
appicon16
                db  #12,#34
                ; ...512 bytes total
```

File Manager selects codec 7 only while the MSX is running Screen 7. MSX
Screen 6, CPC, and PCW use codec 1. All targets preserve resources they do not
display when saving an APP.

When `APP_ICON=apps/name/icon.asm` is supplied, `build_capp.sh` automatically
uses an adjacent `apps/name/icon16.asm` on MSX builds. Adding that file later is
therefore sufficient to opt an application into a native 16-colour icon. CPC
and PCW continue to embed only the canonical fallback unless `APP_ICON16` is
passed explicitly.

## Agon

Files on Agon shows the 16-colour icon of a dual v2 app in both views. It
reads the first 288 bytes, so the portable icon must start at byte 32 (as
`build_capp.sh` writes it), and then streams a codec-7 icon that starts at
or after byte 288. If that resource is absent or invalid, or the file ends
before its offset, Files shows the portable icon; if the file ends at its
offset or inside it, the generic icon. The desktop runs in a 16-colour VDP mode: pens 0..3 are the
desktop pens and pens 4..15 become the nearest of its 16 palette colours
(`GB_AGON_PEN16_*` in `lib/gb/gbagon.h`). Orange and lime both show as
olive, and pink, grey and mint as silver.

ICONED on Agon opens and saves apps through File > Open, Save and Save As
(which keeps `.APP` and won't replace another existing app), editing the
first two resources that pass `lib/gb/gbap.h`, including a 16-colour one.
An `.APP` without such a portable icon is refused. Double-clicking an app in Files
still launches it. Every other byte of the file is saved unchanged.

An edited app still launches because the Agon catalogue (`AGON.CAT`
version 2) identifies a guest by its size and the CRC of its bytes outside
its icon bitmaps: from the end of the directory to the end of the preamble
(bytes 16..271 for v1). The loader takes that range from the file's own
header but never starts it inside the header, so the header stays in the
CRC and only a file whose header equals the catalogued one can match.
`tools/agon_catalog.py` accepts a header only if its validated resources
fill exactly that range. Code, the jump and the length are identified as
before, so a truncated, longer, or other target's file is still refused.

## Resident-set impact

A portable APP header costs 272 bytes. Removing one 32x32 icon from an IST
saves 260 bytes: 256 bitmap bytes and its four-byte directory entry. Moving an
application icon out of both `DEFAULT.IST` and `REFINED.IST` therefore saves a
net 248 raw distribution bytes and, more importantly, 260 bytes from the icon
set kept in the kernel data page. A dual four-/sixteen-colour header costs 800
bytes, so native variants remain optional per application.

Issue #430 moved Notepad, Icon Editor, Paint, Browser, Viewer, Telnet, Mahjong,
and Shell into app-owned headers; BASIC.APP followed from its external
repository. Removing those nine application slots recovered 2,340 bytes from
the boot-loaded set. Additional system/file-type slots were added later, so the
current `DEFAULT.IST` and `REFINED.IST` each contain **21 slots** and occupy
**5,284 bytes**. Clock, Desktop, File Manager, and shared file-type/device icons
remain resident. At the format level, before application-specific code-size
reductions, moving the nine v1 icons still reduces the combined raw distribution
payload by 2,232 bytes.

`tools/iconedit.py` opens either ASM source and both resources inside a v2 APP.
Use Previous/Next to switch variants. `ICONED.APP` edits both variants on MSX
Screen 7; on other targets and in MSX Screen 6 it exposes the portable icon and
preserves the native resource. Its whole-document ceiling is 7,168 bytes.
ICONED borrows one expansion page while a document is open; low RAM is used only
for short filesystem and editor transfers, so File Manager repaints cannot
overwrite the document.
