# Building, deploying and running

GEOBENCH has four official targets. For **Amstrad CPC** see below; for
**MSX2** see [Building for MSX2](#building-for-msx2), and for **Amstrad PCW**
see [PCW media](PCW.md#what-ships-where). **[AgonLight2](#agonlight2-target)**
has its own MOS build and SD card. All four use RASM and SDCC.

`make all` builds all four distributions. Run `make agon` for just the
AgonLight2 card, or `make agon-vga` to also build the optional VGA launcher.
The project distrobox supplies RASM,
SDCC, `mtools` and `dosfstools`. The CPC, MSX2 and PCW builds also require sibling
`GB-PAINT` and `GB-BASIC` checkouts; override their locations with
`GB_PAINT_DIR=` and `GB_BASIC_DIR=`.

## Amstrad CPC

The kernel is assembled with **RASM**; the apps are compiled with **SDCC**
(`sdcc`, `sdasz80`, `makebin` on `PATH`). In practice development happens inside
the project distrobox, where those tools plus `mtools`/`dosfstools` already
exist. One script builds the whole distribution; app and module helper scripts
cache unchanged outputs, so a repeat full build does **not** rebuild every app
unnecessarily. `iDSK` is only needed to inject the convenience `GB.BAS` loader
into the floppy images; without it the floppy still boots via `RUN"GBKERN`:

```bash
bash tools/build_kernel.sh
```

The repository also has a thin top-level Makefile: `make cpc`, `make msx`,
and `make pcw` build the default preemptive distributions, while
`make cpc-cooperative`, `make msx-cooperative`, and `make pcw-cooperative`
retain scheduler-free regression builds. `make check` runs the static and host
tests. Direct `tools/build_kernel*.sh` invocations are preemptive by default;
set `PREEMPTIVE=0` explicitly for a cooperative build.
`make formref` builds only the CPC, MSX2, and PCW reusable-form reference
binaries for quick UI iteration; `make sndtest` likewise builds only the
three app-linked sound diagnostics.

Window title motifs are standalone 56-byte `.TBR` assets, while the close and
maximize pair is a standalone 50-byte `.GDT`. Both are selected independently
from each other and from the icon set. Open the defaults together in the visual
tile editor with:

```bash
make titlebar-editor
```

The CPC, MSX2 and AgonLight2 cards and the MSX2 boot floppy include every
motif in `assets/titlebars/` and button pair in `assets/gadgets/`.
The space-constrained CPC and PCW boot floppies carry the default
`ORIGINAL.TBR` plus `ORIGINAL.GDT`; their `EXTRAS.DSK` carries the remaining
themes. Available assets appear in Settings > Title bar and Settings > Gadgets.
`ORIGINAL` is the default for both. The CPC, MSX2 and PCW loaders also
accept legacy 106-byte combined `.TBR` files.

The About dialog reads the release version from the root `VERSION` file and bakes
that value plus the current 12-character Git commit into `GBUI.MOD`; installed
RAM is read at runtime. Override either build value for a packaged build with
`VERSION=...` or `GIT_COMMIT=...`.

This stages these outputs (the staged media under `QA/` are committed, so you
can test or deploy without rebuilding first):

- **`QA/CPC/CARD/`** — the loose card distribution. Copy its contents onto an Albireo
  card or use it as the source for an M4 card/image. The card root holds the
  loader `GB.BAS`, `M4DETECT.BIN`, both kernels (`GBALB.BIN`, `GBM4.BIN`), and
  `GEOBENCH.CFG` — everything else the kernel loads at boot lives in a `GBENCH/`
  subfolder, while the complete gallery lives in root-level `PICS/` and diagnostic
  programs such as `NETTEST.APP`, `FORMREF.APP`, and `SNDTEST.APP` live in
  root-level `DIAG/`.
- **`QA/CPC/GEOBENCH.IMG`** — a ready-to-flash shared **Albireo/M4 card image**: a
  partitioned FAT16 disk the CH376 auto-detects and 1984's M4 image mode can mount.
  Built by `tools/build_card_img.sh`; a 32 MB local artifact by default,
  rebuilt every build and not committed. Pass a size in megabytes as the third
  argument to build a different 4-2048 MB image.
- **`QA/CPC/Floppies/GEOBENCH.DSK`** — the bootable **Main** floppy image.
- **`QA/CPC/Floppies/COMPANION.DSK`** — the **Companion** floppy with the larger apps
  (including Telnet, WGET, Browser, Shell, Mahjong and Calculator) and extra savers for drive B.
  Browser's `BRSAVE.APP` worker and `GBIMG.MOD` renderer, Paint's `PAINT.IST`
  tool set, and the optional `HAND.SPR` cursor are kept beside those apps.
  Configurable savers carry their
  same-stem Configure companions (`XMATRIX.MOD`, `STARFLD.MOD`) on this disk;
  the shared `GBWEB.MOD` module remains on Main.
- **`QA/CPC/Floppies/EXTRAS.DSK`** — the complete `.PIC` gallery plus
  `DISKUTIL.APP`, `XROACH.SAV`, `CATCLK.SAV`, `HELIX.SAV`, `HENON.SAV`, `FOREST.SAV`,
  `MOUNTAIN.SAV`, `MOUNTAIN.MOD`, and `WELCOME.TXT` on an extended 80-track,
  single-sided AMSDOS DATA disk. Its files
  retain AMSDOS headers and multi-extent
  layout, so the existing chunked picture reader can open the larger images. A
  standard 180K CF2 is too small; use a Gotek/emulator or compatible 80-track drive.

Boot with **`RUN"GB`**: the card loader `GB.BAS` loads `M4DETECT.BIN`, probes for
M4ROM's RSX table, and then `RUN"`s `GBM4` on M4 hardware or `GBALB` otherwise. On
the floppy, `GB.BAS` still `RUN"`s `GBKERN`. The selected kernel then drives the
card backend or falls back to the AMSDOS floppy path. On a floppy you can also
`RUN"GBKERN` directly.

```bash
1984 --memory=128 --disk-a=QA/CPC/Floppies/GEOBENCH.DSK --autostart=GB
```

`tools/build_capp.sh <app_dir> <out.RAW>` builds a single C app against `libgb`
if you just want to iterate on one.

## Building for PCW

```bash
bash tools/build_kernel_pcw.sh
# or: make pcw
```

This rebuilds `QA/PCW/Floppies/GEOBENCH.DSK`, `COMPANION.DSK`, and the 720K
`EXTRAS.DSK`. The build imports Paint and BASIC from their sibling repositories.
Use `../1985/1985` with the current 1985 configuration for emulator testing;
see [PCW.md](PCW.md) for boot, disk geometry, serial networking, and deployment
details.

## Optional: the GEOBENCH ROM

`tools/build_rom.sh` builds an optional legacy 16K upper ROM:
`rom/GBALB.ROM` for Albireo or the archived IDE
`rom/GEOBENCH.ROM`. Neither is required or included in normal release media.
The proof-of-concept does two things:

- **Offloads the low-level drivers.** The screen-independent storage drivers (FAT
  read/write, the AMSDOS floppy reader, the IDE backend and the CH376/Albireo backend) run
  from the ROM instead of the resident kernel, freeing `#8000` RAM. The resident kernel keeps
  thin stubs that page the ROM in and call it; build that variant with
  `EXTRA_RASM="-DGB_ROM_REQ=1"`. Without the ROM the plain kernel runs every driver resident,
  so the ROM is **optional**.
- **Announces GEOBENCH at boot.** It is a standard CPC **background ROM**, so the firmware
  prints a `GEOBENCH <commit>` banner at cold boot (like M4 or SymbOS) before BASIC's prompt.

Flash the matching ROM into a free upper-ROM slot.

## Building for MSX2

The same kernel and app sources cross-build for the MSX2 (`-DPLATFORM_MSX` for the
kernel, `-DGB_MSX2` for the apps). See [The MSX2 target](MSX2.md) for the runtime
design; this is the build.

```bash
bash tools/fetch_msx_deps.sh       # one-time: Nextor, UNAPINET + NMS 8250 ROMs
bash tools/build_kernel_msx.sh     # the whole MSX2 distribution
tools/run_msx.sh                   # boot it in openMSX (interactive)
tools/run_msx.sh QA/MSX/Floppies/GEOBENCH.DSK
MSX_SHOTS="25 40" tools/run_msx.sh # headless: screenshots into build/msx/
```

Browser and Telnet are included in the MSX distribution and use TCP/IP UNAPI.
The dependency fetcher places openMSXnet v0.9.7's guest TSR in ignored
`QA/MSXDEPS/`; the standard MSX build stages it automatically. Enable the
matching emulator extension while running:

```bash
make msx
OPENMSX=/path/to/openmsxnet/openmsx \
OPENMSX_SYSTEM_DATA=/path/to/openmsxnet/share \
tools/run_msx.sh
```

`MSX_UNAPI_TSR=/path/to/UNAPINET.COM` overrides the fetched driver, while an
explicitly empty `MSX_UNAPI_TSR=` builds a network-free image. openMSXnet does
not work without both the guest TSR and emulator extension. `run_msx.sh` enables
the `unapinet` extension by default and automatically uses a bundle installed at
`QA/MSXDEPS/openmsxnet/`; use `OPENMSXNET_HOME` for another location, or the
explicit `OPENMSX` variables shown above. If the bundle needs libraries absent
from the host (notably Tcl 8.6 on current Fedora), the launcher automatically
uses `my-distrobox`; `MSX_DISTROBOX` overrides its name. Set `MSX_UNAPI=0` for a
non-networked run. The standalone staged TSR and generated card image remain
ignored, while the released system floppy embeds the MIT-licensed TSR and its
`UNAPI.TXT` notice. See [The MSX2 target](MSX2.md#browser-and-telnet-networking)
for current UNAPI implementation coverage.

`build_kernel_msx.sh` produces:

- **`QA/MSX/CARD/`** — the loose MSX distribution (committed): the `GBMSX.COM`
  mode selector, `GBMSX6.COM`, `GBMSX7.COM`, an `AUTOEXEC.BAT` that runs the
  selector, `GEOBENCH.CFG`, the `GBENCH/` system folder
  (fonts/icons/cursor/modules/apps/savers), the complete gallery in `PICS/`, and
  development diagnostics in `DIAG/`.
- **`QA/MSX/GBMSX.IMG`** — a bootable, 32 MB by default **FAT16 hard-disk
  image** (a local artifact, git-ignored like the CPC card image).
  `tools/build_msx_img.sh` fills it from `QA/MSX/CARD` plus the Nextor system
  files, so Nextor's Sunrise IDE driver boots it straight to the desktop. Pass
  a size in megabytes as the third argument to build a different 4-2048 MB
  image.
- **`QA/MSX/Floppies/GEOBENCH.DSK`** — the bootable 720K FAT12 system floppy,
  with the selectors, complete `GBENCH/` and `DIAG/` trees, `NEXTOR.SYS`,
  `COMMAND2.COM`, `UNAPINET.COM`, both third-party distribution notices, and
  `PICS/LOGO.PIC` so the default wallpaper is available without the extras disk.
- **`QA/MSX/Floppies/EXTRAS.DSK`** — the second 720K floppy containing the
  complete `PICS/` gallery.

**Assets are packaged automatically.** Portable `.PIC` files are canonical GBPC Mode-1 and
are copied byte-for-byte into root-level `PICS/`; the kernel translates pictures
while displaying them on MSX as on other targets. Mode-7 sixteen-colour files
from the same asset directory are added only to the MSX `PICS/` gallery. Icon
sets (`.IST`) are also now
stored in canonical Mode-1 bytes and are decoded when loaded by the MSX kernel.
Backdrop tiles (`.BDP`) use the same model: one canonical file is converted once
when selected on MSX2/PCW; CPC uses those Mode-1 bytes directly in the desktop.
Hardware sprites and bootsplash bitmaps remain target-specific.
[Portable GEOBENCH picture format](PIC_FORMAT.md) explains why this works.
System assets stay in `GBENCH/`. The mouse pointer is a V9938 hardware sprite: a
hand-edited **`assets/thinner.SPR`** is staged as the MSX
`GBENCH/DEFAULT.SPR`. Edit it with
`tools/iconedit.py assets/thinner.SPR`; its 66-byte size lets the editor detect
the MSX2 sprite format automatically.

### Deploying

Copy the contents of **`QA/MSX/CARD/`** onto storage your MSX-DOS 2 / Nextor setup
mounts (an SD card, IDE disk, …) and run **`GBMSX.COM`** (the `AUTOEXEC.BAT` runs
it for you) — or write the whole `QA/MSX/GBMSX.IMG` to the device. It needs **MSX-DOS
2** (mapper support); a bare MSX2 with only Disk BASIC / MSX-DOS 1 won't run it.
`GBMSX.COM` reads `MSXMODE=6|7` from `GEOBENCH.CFG` and loads the matching
mode-specific binary. System Settings updates that key for the next boot.

When testing the SD Mapper card in 1983, SD images are read-only by default.
To test saves, use a working copy of `QA/MSX/GBMSX.IMG` with
`--sd-a /path/to/copy.img --sd-mode read-write`. A protected card should
still let you dismiss a save error and continue using the desktop.

### Floppy distribution

`tools/build_msx_floppy.sh` assembles two standard **720K FAT12** images under
`QA/MSX/Floppies/`. `GEOBENCH.DSK` contains the complete desktop and development
diagnostics; `EXTRAS.DSK` contains the picture gallery. FAT12 cluster overhead
makes this split necessary even though the loose files are close to 720K in
total. Run `make msx-floppies` to rebuild only these images and
`python3 tools/check_msx_floppies.py` to validate their geometry and contents.

The system disk includes the open-source `NEXTOR.SYS`, `COMMAND2.COM`, and the
required Nextor notice. It also includes openMSXnet's MIT-licensed
`UNAPINET.COM`, starts it before `GBMSX`, and carries its license as
`UNAPI.TXT`. It intentionally does **not** include proprietary
`MSXDOS2.SYS`. As shipped, the disk must therefore find a **Nextor kernel ROM**
in built-in firmware or a cartridge. A Sunrise IDE Nextor cartridge is one such
provider, but the floppy continues to use the machine's normal FDC; IDE storage
is not required by the disk format or by GEOBENCH. GEOBENCH itself also runs on
MSX-DOS 2, but users of a DOS2 kernel must supply their own licensed
`MSXDOS2.SYS` instead of the included `NEXTOR.SYS`.

The floppy builder obtains `UNAPINET.COM` from the staged tree or
`QA/MSXDEPS/`, so clean release staging retains networking. An explicitly empty
`MSX_UNAPI_TSR=` still produces a network-free local disk; the committed release
validator requires the network-enabled form.

For openMSX:

```bash
tools/run_msx.sh QA/MSX/Floppies/GEOBENCH.DSK
```

The default Philips NMS 8250 definition exposes one drive, so swap
`EXTRAS.DSK` into drive A after boot. With a two-drive machine definition, set
`MSX_MACHINE` appropriately and pass
`MSX_DISKB=QA/MSX/Floppies/EXTRAS.DSK`.

## TWM window style

In **System > Settings**, set **Title bar** and **Gadgets** to **TWM**.
On AgonLight2 these are under **Appearance**; choose **Save** when done.
The two parts are independent: keep either one set to **ORIGINAL** to mix
the styles. Button positions and actions stay the same.

For the [pictured desktop](FEATURES.md#desktop-screenshots), set **Wallpaper**
to **NONE**, then choose **DARKER** for a fine checkerboard or **SOLID** for a
plain background. The title trim and grip use the desktop accent pen. For a
magenta variant, set **Accent** to **Magenta** under Agon's **Appearance >
More... > Colours**. This changes other accents, including icons, too.

On CPC and PCW floppies, first copy `TWM.TBR` and `TWM.GDT` from `EXTRAS.DSK`
to the root of a working copy of the boot disk. Settings lists title art from
the boot drive, not drive B. The PCW boot disk is full: set the wallpaper to
**NONE** and remove the optional `LOGO.PIC` from the working copy to make room.
The picture is also on `EXTRAS.DSK`.

On CPC, MSX2 and PCW the equivalent `GEOBENCH.CFG` entries are:

```ini
TITLEBAR=TWM
GADGETS=TWM
WALLPAPER=NONE
BACKDROP=SOLID
```

AgonLight2 uses the same keys, in `/GEOBENCH.CFG` at the root of its card.

## AgonLight2 target

AgonLight2 is GEOBENCH's fourth official target. To run it without building,
copy the contents of [QA/AGON/CARD](../QA/AGON/CARD) to the root of an SD
card and run `geobench` from MOS. Keep the launcher, catalogue, modules and
apps together. For a build with both launchers, `make agon-browser-card`
stages the same card plus `GBVGA.BIN` in `build/agon-browser-card/`.

**Networking is experimental.** System > Settings > Network selects
PerryNet (default) or ESP-AT for Net Test, Telnet and Browser. The two
drivers ship on the same card. Start with `GBENCH/NETTEST.APP`. Browser
runs at either resolution; Telnet needs the 640x480 desktop and switches
to 640x240 for the session. See [Agon networking](AGON_NETWORK.md) for the
Olimex firmware, serial option and board tests, and [Browser](AGON_BROWSER_PORT.md)
for HTTP, proxy and local file support.

From the checkout root, run `make run-agon`. This builds a standalone MOS
program, then launches **Fab Agon Emulator** (Flatpak
`io.github.tomm.fab_agon_emulator`) with a writable SD copy in
`build/agon-sd/`. Settings can persist between runs without changing the
distribution in `QA/AGON/CARD/`. At the MOS prompt enter `geobench`.
The desktop defaults to 320x240; **System > Settings > Resolution** also
offers native 640x480. Double-click the SD card icon or its **Disk C**
caption to open the card at its root. With no mouse, use the four
**cursor keys** to move the pointer and **Space** to left-click. Tap an arrow
to move one pixel, hold it for continuous motion, or hold two arrows to move
diagonally. **Shift+arrow** takes an eight-pixel step. This works
without an input setting, including on Calculator's buttons. **F** also opens
File Manager. Drag a title bar to move File Manager, Calculator or picture
preview. Drag the bottom-right square to resize File Manager or picture preview;
Calculator's keypad is fixed-size. On the keyboard, position the pointer,
hold **Space**, use the arrows, then release **Space** to place the outline.
Files shows each application's own icon when the .APP embeds one.
Click an entry to select it; double-click to open. When Files has focus,
choose **View > Icons** or **View > List** on the desktop's top bar,
or press **V** to toggle. Open **PICS** and double-click a picture such as
`1984.PIC` (four pens) or `46416.PIC` (sixteen pens). Viewer opens the
picture at actual size. **Esc** or **X** returns
to the same folder and selection. Alternatively, open
**GBENCH**, then **CALC.APP**, and type `6x7=` to calculate 42. **Esc** returns
to the same directory. Double-click **..** to go up; **Esc** or the window's
**X** closes File Manager.

**Running MOS programs:** double-click a `.BIN` in Files to run it, like a
game or tool you would start at the MOS prompt. Files first asks **Do you
want to exit GEOBENCH?**: **Y** or **Yes** runs it; **N**, **No** or **Esc**
keeps Files open. GEOBENCH closes while it runs (Files must be the only window, as for Exit to MOS) and starts again
when the program returns to MOS. The program starts in its own folder.
`/GBENCH/LAUNCH.MOD` does this: GEOBENCH loads it into MOS's moslet area
(`&B0000`), which programs normally leave alone, and it loads the program at
`&40000`. If the program cannot be loaded, or ends with an error, MOS's
message stays on screen until you press a key. Files refuses a file without
a MOS header, and a moslet (a program built for `&B0000`; run those at the
MOS prompt). A program that resets the Agon when it quits, as some games do
on **Esc**, comes back to the MOS prompt instead: put `geobench` in
`/autoexec.txt` to start GEOBENCH after every reset. A program that runs a
moslet, or uses memory from `&B0000`, also stops GEOBENCH coming back.

**Running MOS programs from the Shell:** type a program's name and its
arguments, as at the MOS prompt: `ping 8.8.8.8` runs `PING.BIN` from the
Shell's folder, or else from `/BIN`. A name with a `/` is a path
(`/tools/probe`); `.BIN` is added when there is no extension. The Shell's
own commands (`ls`, `cd`, `cat`, ...) come first. GEOBENCH closes without
asking, and Files windows close with it. Close any other app first; if you
don't, the Shell tells you to. The program runs in the Shell's folder. After you press a
key, GEOBENCH starts again and reopens the Shell in that folder; its earlier
output is gone. Moslets and files without a MOS header are refused, as in
Files. A line starting with `*` is a MOS command (`*cat`, `*mem`,
`*save x.dat &40000 16`): it runs the same way, in the Shell's folder, on
MOS's own screen. A name found in `/MOS` (a moslet) is refused, because
moslets load where `LAUNCH.MOD` lives. Commands that load or jump to
`&B0000` and above also stop GEOBENCH coming back.

**Choosing a resolution:** copy the contents of `QA/AGON/CARD/` to the SD
card and run `geobench` at MOS. In Settings, click **Resolution**, then
**Save**. The desktop switches immediately when only Files windows are open
or the desktop is empty. Files keeps its folders and view settings; windows
that would extend off the smaller desktop are moved or shrunk to fit.
If another app is open, the change waits until it closes; Files can stay
open. The same launcher uses
the saved choice next time. If the VDP cannot confirm 640x480 at 16 colours,
GEOBENCH falls back to 320x240. **Cancel** changes neither the screen nor the SD.
The optional `gbvga` launcher (`make run-agon-vga`, or `build/agon-vga-sd/`
for hardware) uses 640x480 by default on an unconfigured card; it also
honours a saved choice. It is not required for VGA.
VGA gives windows more room to move, not doubled pixels: fonts, artwork
and controls keep their native size. Drag the bottom-right grip of File Manager, Notepad,
Viewer or Quick Preview to use the larger workspace. Files shows more rows
and columns, Notepad rewraps, and Viewer reveals more of the picture at the
current zoom. Fixed-layout tools such as Calculator retain their size.
To check the port, move Files to the bottom-right, open a folder there,
then close it and check the exposed wallpaper. Run `make test-agon-vga`
for the VGA window regression, or `make test-agon-resolution` to test saving
and switching modes (same host options as `test-agon`).

In Files, use **File > New window** to open another view at the SD root.
Each keeps its own folder, scroll position and selection when you switch.
**New folder** and **Rename** accept an 8.3 name. To copy a file, select
it once, choose **Copy**, switch to the destination folder or window, and
choose **Paste**. **Esc** or the **Cancel** button stops an active copy.
Paste never overwrites an existing file. Use **M** to open the menu from
the keyboard, or **O/N/R/C/P** for New window/New folder/Rename/Copy/Paste.

You can also drag a file. Hold the mouse button or **Space** on it, move
with the mouse or the arrow keys, and release. An outline follows the
pointer. Drop the file on another Files window to copy it into that window's
folder, with the same progress, Cancel and no-overwrite rules as Paste. Drop
it on the desktop **Trash** (bottom right by default) to delete it: a menu names the
file, **Delete** (D) removes it and **Cancel** (C or Esc) keeps it. A file
open in another app is not deleted. Only the listing whose folder changed is
read again. A press that moves less than 4 pixels is still a click or
double-click; once the pointer goes further, it is a drag, even if it comes
back. On MOS 3, a Files title also shows the card's free space, such as `Disk C
62MiB free`; it shows nothing when MOS cannot report it. Above 63 MiB it
shows `>63MiB free`. After a copy or delete, every Files title updates
without its listing being read again. `make test-agon-dnd` runs the click,
drag, copy, refusal, cancel and Trash checks at both resolutions on two
folders. On FAT16 and FAT32 card images it reads free space, follows it
through a copy and a delete, and checks the card with fsck.fat.

Drop an app, screensaver, text or `.CFG` file, picture, icon set, cursor or
`.HTM` page on empty desktop space to create a shortcut instead. Its label
is the name without the type, such as `TEST`, unless another shortcut has the
same name and a different type: then both show it, such as `TEST.CFG` and
`TEST.HTM`. Double-click it to open it as Files would. Dropping a shortcut on
Trash removes only the shortcut. **Disk C**, **Clock** and **Trash** can also
be repositioned. Click Clock once to open it, including with Files open.
The card stores up to six shortcuts (absolute paths of at most 95 characters)
and separate icon positions for each resolution in `/GBENCH/GBLINKS.DAT`.
`make test-agon-shortcuts` checks both resolutions, including leaving and
restarting GEOBENCH, opening the restored shortcuts and removing one. It also
compares the restored app icon's pixels with its embedded 16-colour artwork
and checks Calculator's themed icon without an embedded header. Then one
shortcut becomes a screensaver, a `.CFG` file and an `.HTM` page in turn:
each shows Files' icon for its type, the saver runs, Notepad saves the edited
`.CFG`, and Browser shows the page. Files opens the same two documents.
`make test-desktop-links` tests layout persistence on the host and runs the
shared shortcut icon cache as compiled Z80 code for CPC, MSX and PCW (requires
SDCC and `ucsim_z80`). It checks all six cache slots, native pixel conversion,
movement without disk reads, invalid artwork and MSX mapper exhaustion. It also
runs Tidy Icons' shortcut columns as Z80 code at each target's screen size, with
one to three drives: their places, top-to-bottom order, overflow to the other
side, no overlaps, and that tidying twice changes nothing.

As a keyboard alternative, select a `.PIC` in Files and press **I** to open Viewer.
A picture opens at normal size in a window that fits it, moved up or left
if needed. Only a picture larger than the desktop needs scrollbars, and only
in the direction that doesn't fit. Resizing the window afterwards is up to you.
Use the boxed **+** and **-** or the keyboard to choose half, normal,
double or quadruple size. Use the left and bottom scrollbars to pan;
with the keyboard pointer, **Space** clicks the track. Each picture window
keeps its own zoom and scroll position. **File > Open** changes the picture
in that window and fits the window to it. You can also launch
`GBENCH/VIEWER.APP` directly.
**View > Fullscreen** or **F** shows the picture centred on the whole
screen, without the top bar, footer or pointer. **Space**, **Right** or a
click shows the next `.PIC` in the same folder and **Left** (or
**Backspace**) the previous one. Keys pressed while a picture loads are
kept; a click that short may not be. Browsing wraps at either end and skips
other files, folders and any picture whose path is over 255 characters.
**+** and **-** still zoom. **F** or **Esc** restores the screen; the
window keeps its size and position and shows the picture you browsed to.
The screensaver waits while fullscreen is on. If the VDP can't save the
screen, the picture stays in its window. `make test-agon-viewer` checks the
fitting and fullscreen browsing at both resolutions.
For a fit-to-window preview instead, select the picture in Files and use
**File > Quick preview** or press **Q**.

Double-click `GBENCH/WELCOME.TXT` to open Notepad. It opens without the
keyboard: **Space** clicks, and other keys go nowhere. Click in the text to
type. From then on **Space** types a space, even if the pointer rests over a
menu, and **Shift+Space** or the mouse clicks. Notepad keeps the keyboard
through its own menus, dialogs and title bar. **Esc** gives the keyboard
back; a second **Esc** closes Notepad. Clicking outside the window, the
System menu or the desktop, **Ctrl-W** and opening another window give it
back too. In menus, dialogs and Files, **Space** still clicks.
**File > Open** and **File > Save As** start in the document's folder. Click
a numbered row (or press its number); brackets denote folders. **Backspace**
goes up, **-** and **+** change pages, and **Esc** cancels. For Save As,
choose **Use this folder** or press **Enter**, then enter an 8.3 filename
(for example `TEST.TXT`). **Save** updates that copy. Canceling either
prompt does not change the save target or File Manager's directory.
**File > Exit** closes Notepad, not GEOBENCH. A clean document offers Exit
or Cancel; with unsaved edits choose Save, Don't Save or Cancel. If the save
fails, the editor stays open with the edits intact.
**View > Fullscreen** fills the screen with the text, under a band with the
document's name and unsaved mark, without the top bar, footer or pointer.
Type as usual; **Space** types a space, the arrows move the caret (and end
a selection), and a click or **Shift+Space** does nothing. **Esc** restores the screen: the
window keeps its size and position and shows the text and caret as you left
them, still typing. **Ctrl-Q** leaves fullscreen and then closes Notepad as **File > Exit**
does. The screensaver waits while fullscreen is on. If the VDP can't save
the screen, the text stays in its window. A line exactly as wide as the
text is followed by an empty row, where the caret before its line break is
shown.
Keys typed while GEOBENCH is busy, for example closing a dialog, are queued
and arrive afterwards: MOS's keyboard vector hands each key event to
GEOBENCH as it arrives, with the Shift state at that moment, so a queued
Shift+Space still clicks. GEOBENCH keeps the vector until you return to
MOS. On a MOS without that vector, GEOBENCH reads MOS's most recent key
event when it polls, so a quick key press during a long redraw can still be
lost. `make test-agon-notepad` checks the editor: three-window focus, safe
saves, a cancelled Save As, and keys and Shift+Space typed straight after a
dialog, also after Files has been closed and reopened. It then edits a
scratch document in fullscreen at both resolutions. Before both, a host
test of Notepad's own source (`build/agon/test_notepad`) checks that
edits, scrolling and long documents repaint exactly as a fresh draw.
Notepad accepts up to 4096 bytes. For board tests use a spare writable card.
If a failed replacement leaves `GBSAVE.BAK` or `GBSAVE.TMP`, inspect it in
MOS before removing it; the editor won't overwrite a recovery file.

Open **GBENCH/SHELL.APP** in Files for the GEOBENCH command shell (not a
MOS command prompt). It starts at `SD:/`; paths accept 8.3 names, `/`,
`.` and `..`. Try `cd /gbench`, `ls`, `cat welcome.txt`, then
`cp welcome.txt /sample.txt`. Open `SAMPLE.TXT` from Files to check it
in Notepad. Copy refuses to overwrite a file. Ctrl-C cancels the current
job; `exit` closes Shell. Like Notepad, Shell takes the keyboard only once
you click in its text; then Space types a space, Shift+Space clicks, Esc
gives the keyboard back, and Ctrl-P/Ctrl-N recall commands. Use `make test-agon-shell` with the same
host options as `test-agon` to check both display modes on a scratch card.

Double-click an `.IST` icon set or an `.SPR` cursor in Files to edit it in
**ICONED** (or open `GBENCH/ICONED.APP` and use **File > Open**). Pick a pen
on the right and click a cell to paint; **UNDO** reverts the last cell (press
it again to redo). The arrows step through the icons of a set, and each icon
keeps its edits until you save. Cursors use the Agon 66-byte format: white
outline, red fill, and **T** marks the transparent pen. Black has no plane in
a cursor, so its slot stays empty there; the hotspot is kept.
**File > Save As** keeps the document's extension. **Save** writes a
verified sibling copy first, then replaces the file; if `GBICON.TMP` or
`GBICON.BAK` is left over, Save refuses until you inspect and remove it.
`/GBENCH/DEFAULT.IST` is protected because GEOBENCH checks it at startup:
for a custom set, copy `REFINED.IST` to a new name, edit it, then select it in
Settings. To change an app's icon, use **File > Open** in ICONED and pick
the `.APP` (double-clicking an app in Files still launches it). The arrows
step between its portable icon and, for FORMREF, its 16-colour icon, which
offers sixteen pens: the desktop's four and twelve palette colours (orange
and lime show as olive, and pink, grey and mint as silver, as in Files).
Save rewrites only the icon bitmaps, so the app still launches. A failed
save leaves the file as it was, but a successful one replaces it, so try
edits on a copy first. Save As won't replace a different app that already
exists; choose a new name. Files shows the new icon once the save completes. Run
`make test-agon-iconed` (same host options as `test-agon`) to check both
display modes on a scratch card, and `make test-agon-appicon` for app
icons in Files and ICONED.

Open **GBENCH/XAOS.APP** to explore the Mandelbrot set. Click to recenter,
use **+** or **-** to zoom and **R** to reset. A render continues while you
browse Files (**Ctrl+W** to switch). **File > Save As** saves a small
`.TXT` definition: `XAOS`, the two signed centre coordinates, then the
positive step, one decimal integer per line after the header (Q4.12 units).
Use **File > Open** inside XAOS to resume it; double-clicking a text file in
Files still opens Notepad. **File > Export PIC** writes the completed 80x56
four-pen image as a portable mode-1 GBPC v2 picture. Give it an unused name;
export doesn't overwrite files or change where **Save** writes the definition.
Double-click the exported `.PIC` in Files to view it.
On the desktop **C** is a Calculator shortcut, **W** toggles the wallpaper,
and **Esc** returns to MOS.
The top bar shows RAM on the left and the focused app's menu titles beside
it. On the desktop, **System** has the same items as on the other targets:
- **Ram Usage** shows GEOBENCH's size left of the clock; choose it again to
  hide it.
- **Refresh Media** reads the card's free space again and relists every
  Files window.
- **Tidy Icons** puts Disk C, Clock and Trash back where they start and lines
  up the shortcuts under them: each one joins the column on its side of the
  screen (Disk C's on the left, Clock's on the right), in their top-to-bottom
  order, evenly spaced. When a column is full the rest go to the other one.
  Both resolutions are tidied.
- **Settings** and **Activate screensaver**.
- **About GEOBENCH** shows the version, commit and RAM; any key or click
  closes it.
- **Exit to MOS**. While windows are open it says to close them first.

Click a blank part of the bar or desktop to restore **System** without
closing the window; click the window to get its menus back. Clicking the RAM
label opens the System dropdown directly. In the dropdown, 1-7 pick an item,
and so do **R**, **M**, **I**, **S**, **V** and **A**.
Click the top-right time or desktop Clock icon to open the analog face.
Its **Options > Set time** steps the hour and minute with **-** and **+**
from the current RTC time. **Save** (or Enter) reads the date again and
writes it with the new hour and minute and the seconds at zero; if MOS
cannot report the date, nothing is written. It closes only if MOS then
reads back that date and time, within the read's own seconds. Otherwise
it says "Time not changed". **Cancel**
or Esc leaves the clock alone. **Options > Toggle Seconds**
immediately switches both digital readouts between `HH:MM` and `HH:MM:SS`
and toggles the analog second hand. The menu works without writing to the
card; **Settings > Show seconds** shows the same choice, and **Save** keeps
it for the next boot. Both clocks read the MOS RTC. If the VDP never
answers, which costs MOS about a second per request, the desktop stops
asking after three identical readings. It then shows dashes until a Set
time succeeds. `make test-agon-clock` sets and reads back the time in Fab
through a VDP with a settable RTC (`tools/fab_rtc.patch`). It checks Set
time against a VDP without an RTC and one that ignores writes, and across
midnight on a FAT16 card image.
Desktop shortcuts are **S** (Settings), **T** (Clock) and **V** (run saver).
In Settings, click a value to cycle forward, or click its left edge to cycle
backward. **Appearance** selects the window title motif and gadget stamps
independently, a solid or tiled backdrop, and a wallpaper from the bundled
pictures (or None). At startup Agon also discovers up to 48 additional
8.3-named theme files: put wallpapers in `/PICS` and portable theme assets
in `/GBENCH`. Custom selections are saved by name. The Settings title shows motif and gadget changes as
you choose them. **More...** selects the icon set, pointer, desktop paper
colour and font. **Colours** sets the window, face, ink and accent colours.
On these pages **Preview** shows the proposed desktop without saving it;
press a key or move the pointer to return. **Cancel** discards edits;
**Save** applies them to open windows and writes them to `/GEOBENCH.CFG`.
**Defaults** returns every choice except the resolution to its default. It
is a draft like any other edit: **Save** keeps the defaults, **Cancel**
keeps the saved preferences. A read-only card can preview changes but cannot
save them.

`/GEOBENCH.CFG` is the text settings file that CPC, MSX2 and PCW use too.
Settings rewrites only its own keys and keeps every other line, such as the
Browser's `PROXY=`. You can also edit it in Notepad: a missing key, or a value
Settings doesn't offer, keeps its default. These are the defaults:

```ini
TITLEBAR=ORIGINAL
GADGETS=ORIGINAL
BACKDROP=SOLID
WALLPAPER=LOGO
ICONS=DEFAULT
CURSOR=Agon
PAPER=Blue
FONT=DEFAULT
SAVER=SQUARES
SAVERTIME=2
CLOCKSECS=FALSE
RESOLUTION=320X240
NETWORK=PERRYNET
PENS=4,15,0,9
STARFLD_STARS=64
STARFLD_SPEED=4
MOUNTAIN_PEAKS=15
MOUNTAIN_SPEED=2
MOUNTAIN_HOLD=120
XMATRIX_GLYPHS=0
XMATRIX_SPEED=2
XMATRIX_COLOR=10
```

The keys shared with CPC mean the same there. `SAVERTIME` is in minutes;
`0` is Off and `15S` is the Agon's 15 seconds. `SAVER=BLANK` selects Blank.
`CURSOR` and `PAPER` take the names Settings shows. `PENS` lists the Window,
Face, Ink and Accent colours, and `XMATRIX_COLOR` the XMatrix colour, as Agon
palette numbers. `NETWORK` is `PERRYNET` or `ESPAT`. Earlier builds kept
these settings in a binary `/GBENCH/AGON.CFG`. GEOBENCH no longer reads it:
choose your settings again and Save, then delete the old file.

The general Settings page selects all 19 Agon screensaver executables or the
built-in Blank. You can also double-click a shipped `.SAV` in Files.
**Options** appears for Mountain (peaks, speed, hold),
Starfield (stars, speed), and XMatrix (glyphs, speed, colour). **Preview**
here tests the edited saver. The default is Squares after two idle minutes;
select **Off** to disable automatic activation. A key, click or pointer
movement wakes the saver without passing that action to the underlying app.
If the screen cannot be captured the saver does not start; a missing or
invalid saver executable falls back to Blank. Do not copy MSX, CPC or PCW
`.SAV` binaries onto the Agon card.

`make agon` stages `QA/AGON/CARD/GEOBENCH.BIN`, the sample `PICS/` directory,
and `GBENCH/` with the guest apps, `DESKFX.MOD`, `GBWEB.MOD`, `GBWIO.MOD`,
`GBNETPN.MOD`, `GBNETAT.MOD`, `LAUNCH.MOD`, `AGON.CAT`, the saver
executables, and the portable theme assets. Copy **all three** to a board.
The card has no `GEOBENCH.CFG`, so updating keeps your settings. `make test-agon-effects`
exercises the full saver list, display restoration and themed desktop at
both resolutions in the emulator. `make test-agon-pointer` checks that windows,
menus, drags and the saver leave no pointer copies behind. It rebuilds Fab's
VDP to run drawing in the board's order, so it needs a Fab 1.2.6 checkout in
`FAB_SRC` (default `~/Dev/fab-agon-emulator`).

Open **FORMREF.APP** in Files and choose **Open form**. Name accepts spaces;
Tab moves between fields, and + or - changes the focused Style or Level.
Click **Save** (or press Enter) to keep the values for this app session.
**Cancel** or Esc discards the draft. Use Shift+Space for a keyboard click
while the form is open.

In **MAHJONG.APP**, click a free tile to see its enlarged Kana and pronunciation,
then its matching tile to remove the pair. The top-bar **Game** menu offers
**New Game**, **Undo**, **Hint** and **Quit**. **Tiles** selects Katakana or
Hiragana; switching scripts starts a fresh deal. N, U, H, Q and K are also
available as shortcuts. Both apps use
movable, fixed-size windows at either resolution.

**QUILT.APP** takes the whole screen. The arrow keys walk the seams; hold Space
to stitch out into the cloth, and keep it held for double score. **P** pauses,
**M** turns the sound off and on, and Esc returns to the desktop.

**SNDTEST.APP** plays through VDP audio channel 0. **Scale** (or T) plays
C4 to C5, **Noise** (N) plays half a second of noise and **Stop** (S)
silences it, as does closing the window. The app gets frames only while it
has focus, so each note also ends by itself after one second. That happens
when another window takes focus, or when a menu, accessory or drag outlasts
the note. A test interrupted that long stays stopped. A shorter
interruption, such as a quick move, only holds the current note.
`make test-agon-sound` records Fab's audio output. At both resolutions it
checks the pitches, the noise and a move during the scale. It also checks
for silence after Stop, close, Ctrl+W to Files and the System menu. On the
board, listen for eight rising notes, then noise. Stop and close should
silence it at once. Ctrl+W to Files should end it within a second, and it
must not restart when you come back.

When updating a physical SD, copy the card contents together. The launcher
checks each executable against the Agon catalogue's length and CRC before
entering it; changing an app requires updating the catalogue, not rebuilding
the resident kernel. Calculator is byte-for-byte the
shipped CPC binary, not a reimplementation. The test baseline is
Fab Agon Emulator 1.2.6 with its default Platform firmware; the graphics
code requires the [buffer-backed bitmap commands](https://agonplatform.github.io/agon-docs/vdp/Bitmaps-API/)
(VDP 2.2 or later). The browser uses the
[FatFS directory calls in MOS 2.2 or later](https://agonplatform.github.io/agon-docs/mos/API/#0x91-ffs_dopen).
Desktop startup and readable File Manager titles and filenames have been
confirmed on a physical AgonLight2. Picture preview still needs a board test.

Up to three managed guests, including multiple Files windows, can remain open.
Click an exposed part of a window to raise it, or use **Ctrl+W** to cycle.
The focused app receives input and frame callbacks. The workspace copies
16 KiB guest pages on switches. UI callbacks remain cooperative. Applications
keep their own variables, window geometry and document paths. File Manager
uses the shared app source and cached VDP bitmaps from the portable icon set.
The optional read-only `PICVIEW.APP` is the Quick preview action:
it accepts GBPC v2 modes 1, 6 and 7 up to 512x512, maps their pens to the
active Agon palette, and fits the image to the window (initially 240x144).
Moving the preview reuses its bitmap; resizing refits the source. It has no zoom or
editing controls. Files opens `.PIC` in Viewer, `.TXT` and `.CFG` in
Notepad, `.IST` and `.SPR` in ICONED, and `.HTM` in Browser.
The resident jump table at `0x8000` handles window registration, drawing with
GEOBENCH's 6x8 font, keyboard input, pointer clicks and close. Closing the window restores
the previous desktop from the cached VDP bitmap; quitting restores the MOS mode.
File Manager uses 8.3 names. **B** on the desktop still opens the compact MOS
browser for long-name-only files. Neither browser changes the MOS working
directory. The compact browser is fixed in place and read-only. Managed
Files can copy individual files, not directory trees; deleting files and
dragging them between windows are not implemented yet. General preemptive
scheduling is not enabled on Agon.

For an automated check, `make test-agon` needs the Flatpak, Xvfb, xdotool,
ImageMagick and Python with Pillow. It uses a private display and a temporary
copy of the staged card. On the development machine those X11 tools are in
`my-distrobox`; use
`distrobox enter my-distrobox -- make test-agon AGON_TEST_HOST=distrobox-host-exec`.
Use `test-agon-guests` with the same arguments to exercise FORMREF and
Kana Mahjongg through Files in both resolutions. `make test-agon-features`
runs every per-feature target in turn; run it and the default `test-agon`
before merging.

### Optional Agon timer diagnostic

`make run-agon-taskdiag` launches Fab with a separate card in
`build/agon-task-sd/`. At MOS run `geobench`, open the SD icon, launch
`TASKDEMO.APP` from the root, then return to Files with **Ctrl+W**.
Open `GBENCH/WELCOME.TXT` and type: the hexadecimal **Task** counter in
the top bar should change while Notepad owns the keyboard. Close the demo
window: the counter should disappear and the document should remain editable.
Exit to MOS and repeat. The automated equivalent is `make test-agon-taskdiag`
with the same `AGON_TEST_HOST` setting as above.

Close TASKDEMO before starting **GBENCH/XAOS.APP** to see its background row count. A home Mandelbrot render
starts immediately. Press **Ctrl+W**, browse Files and watch **Task** count the
completed rows in hexadecimal (`0038` = all 56). Switch back to see the
finished picture. Use **+** or **-** to zoom, click the picture to recenter,
or **R** to reset. Start a zoom, close XAOS before the counter finishes,
then reopen it. Both cards run the same XAOS app; only the diagnostic card
shows a **Task** counter and includes TASKDEMO.

Only one compute worker can own timer 5. It has a private Z80 stack; a
one-shot eZ80 PRT5 interrupt records its PC. The dispatcher preserves its
registers and restores the foreground guest page before returning to input.
Only published rows are drawn, by the foreground callback. The ISR never
calls MOS or the VDP. The previous vector is restored on completion,
cancellation, owner close or exit to MOS. The normal card installs the hook
only when requested. If timer 5 is busy, XAOS renders eight pixels per
focused frame instead. New compute guests must reserve the top 512 bytes of
their guest page and follow the contract in [gbagon.h](../lib/gb/gbagon.h).

On physical hardware first use a spare card with the normal build: Save As
from `GBENCH/WELCOME.TXT` to `/TEST.TXT`, close and reboot, then verify both
files and try switching between Files, Notepad and a picture. For the timer
test copy the **entire** diagnostic card to a separate SD. Check typing,
counter movement, background rendering while browsing, closing mid-render,
MOS return and relaunch. On the normal card also save and reopen a fractal
definition and open its exported PIC from Files.
