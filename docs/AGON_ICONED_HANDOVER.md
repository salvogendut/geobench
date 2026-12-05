# Agon ICONED.APP handover

Start on `port/agonlight2-iconed`, based on `17b9f70` (File Manager icons)
and `8f926fd` (Shell and MOS storage calls). The user has accepted Shell.
The icon change is a **reader in File Manager**, not a port of the editor.
First deliverable: open a **copy** of an IST on the Agon card, change a pixel,
undo it, save under a new name, reopen it and see the same icon. Keep the
shipped apps and boot assets usable throughout.

## What the icon fix does

- [File Manager](../apps/filemgr/main.c): `entry_icon` keeps named IST mappings
  such as Calculator. Otherwise `appicon_draw` probes each visible unknown APP
  once per listing; invalid/headerless APPs fall back to the generic IST slot.
  GBAP v1 uses portable codec 1; v2 uses its **first, portable** resource,
  or since package 6 a valid codec-7 second resource (see
  [the GBAP layout](APP_ICON_FORMAT.md#agon)). These are individual APP
  resources, not IST slots.
- The full 32x32 icon and the middle 16 rows for list view are converted with
  the current four `AG_RGBA` pens. VDP bank pairs `0x68/69`, `0x6A/6B` and
  `0x6C/6D` belong to Files guest slots 0, 1 and 2. Redraws plot cached
  bitmaps; relisting or changing pens can reread headers. Reuse/close fences
  protect queued plots. Do not assign those IDs to ICONED's preview.
- **Fix before reusing the v2 parser:** `appicon_read` checks for 16 bytes,
  then inspects a directory entry without first proving it was read. Its
  `off + length` checks can wrap on the 16-bit guest; it also accepts offsets
  inside the header/directory. A malformed APP can consequently be drawn
  from bytes outside its bitmap. Require the directory to fit, the bitmap
  to start after it, and `off <= end && length <= end - off` for both the
  declared extent and available bytes. Reject to the IST fallback. Apply the
  same rules to ICONED's `sniff_app` / `add_app_resource` before allowing edits.
  (Done for File Manager; the CPC/MSX/PCW editor is tracked in #510.)

## Port in this order

1. **Guest and drawing.** Build [the shared editor](../apps/iconed/main.c)
   with `GB_AGON` and `apps/iconed/icon.asm`. Keep its packed grid,
   palette, slot navigation, one-cell undo/redo and dirty/title handling.
   Replace the CPC canvas/preview paths (`gb_restorerect`, `gb_pic_blit`)
   with Agon drawing; use [the viewport API](../lib/gb/agon_viewport.h) for
   VGA scanlines. Start with the existing fixed-size movable window.
   Editing one pixel should update the cell, preview and changed controls,
   not redraw Files or the desktop. MOS/VDP calls belong on root callbacks;
   bounded file jobs suffice, no timer worker needed.
2. **Document storage.** Do not use ICONED's `buf=0x2200`, `APP_BUSY`,
   picture-page globals or legacy modal flags on Agon. That buffer overlaps
   the resident IST at `0x2000`. Keep editor state per guest and check
   the SDCC map against its 16 KiB page. If code and a complete document do
   not fit, stream the unchanged data into a create-new sibling temp while
   replacing only edited ranges. Keep pending edits for **every** changed
   slot when navigating. See [Shell's SD jobs](../apps/shell/agon_io.h),
   [storage services](../lib/gb/gbagon.h) and [safe publish](../kernel/agon/storage.c).
   Verify writes, then publish; failure/cancel must preserve the original,
   dirty document and save target. Do not borrow the DESKFX guest slot.
3. **Files, menus and packaging.** Add an Agon target and catalogue record in
   [Makefile](../Makefile); do not copy a CPC or MSX binary. Wire `.IST` and
   `.SPR` in `open_entry`, [fm_document](../kernel/agon/files.c), and
   [workspace dispatch](../kernel/agon/workspace.c). Normal APP double-click
   must still **launch**; edit embedded art via ICONED's File > Open or an
   explicit Files command. Use the focus-aware File menu. The [resident
   picker and document service](../kernel/agon/document.c) do not already
   support this editor: reads/writes are class-gated, Save expects TXT,
   and replacement is capped at 4096 bytes. Do not loosen Notepad's limits
   globally. If adding a guest class, update both catalogue producer and
   loader, workspace routing, and idle frame delivery.
4. **IST and SPR before writable APPs.** Both distributed ISTs are GBIS v2,
   21 slots / 5284 bytes. Validate the entire slot directory before opening.
   Agon uses the **66-byte MSX-style cursor**: two hotspot bytes and two
   32-byte planes; reuse that codec, not the CPC fallback or MSX VDP calls.
   Preserve the hotspot. Test with `POINTER.SPR` and `THINNER.SPR`.
   [DESKFX](../kernel/agon/effects.c) currently accepts exactly 5284 bytes
   for a desktop set and scans names at preferences load. A valid small
   New IST is an editor document, not automatically a selectable theme.
   [Boot](../kernel/agon/boot.asm) checks the shipped `DEFAULT.IST` size and
   CRC before allowing Files to open. Protect this path from replacement;
   use e.g. `/GBENCH/MYICONS.IST` copied from REFINED for the first theme test.
5. **Resolve APP identity before enabling in-place APP saves.** The
   [loader](../kernel/agon/guest.c) matches size and CRC over the **entire**
   file against [AGON.CAT](../tools/agon_catalog.py). Editing a single Shell
   icon pixel in memory changed its catalogue match from class 10 to none.
   Keep APP editing read-only initially; do not silently rewrite the
   catalogue or accept any binary with a GBAP header. If editable launchable
   APPs are required, design and test a versioned identity that excludes
   only validated bitmap bytes while still identifying the header and code.
   Preserve executable bytes, jump, file length and unedited v2 resource.
   Check sizes: the card's Shell is 8966 bytes and Mahjongg 13528; legacy
   `BUFSZ=7168` is a staging limit, not a licence to truncate either file.

## Verification and delivery

- Use a disposable SD copy. Exercise direct launch and Files association,
  New/Open/Save As, dirty-close Save/Discard/Cancel, and failed Open/Save.
  Change two IST slots, undo one edit, save and compare the file byte-for-byte
  outside the intended pixel bits. Reopen after restarting GEOBENCH. For a
  full-size custom set, select it in Settings and check Files and the desktop.
- For APP support, test v1, dual v2, missing/truncated directories, invalid
  ranges and headerless fallback. After a successful save, notify Files of
  the affected directory; hiding and uncovering a window alone just redraws
  its cached icon. Check full and list views, changed pens, two Files windows,
  and close/reopen. Verify that edited supported APPs can still **launch**.
- Add a targeted `test-agon-iconed` next to `test-agon-shell`; run at
  320x240 and 640x480, including dragging the editor below scanline 255.
  The existing guest tests locate apps by fixed grid positions; adding
  ICONED alphabetically moves Mahjongg and others. Locate by label or update
  the affected fixtures without dropping their pixel assertions.
- Build with `make agon-vga`. On this machine the existing icon regression is
  `distrobox enter my-distrobox -- make test-agon-guests AGON_TEST_HOST=distrobox-host-exec`.
  `make run-agon` starts the emulator; enter `geobench` at MOS.
  Deliver [QA/AGON/CARD](../QA/AGON/CARD/) and ask for the same save/reopen
  check on a spare physical SD. Keep unrelated PCW/network edits and MSX
  card files out of the port.

## Status (2026-12-02)

Done on `port/agonlight2-iconed`:
- The GBAP bounds fix: `lib/gb/gbap.h`, host-tested by `tools/test_gbap.c`
  and used by the Agon File Manager. ICONED doesn't parse APPs on Agon yet.
  The CPC/MSX/PCW ICONED still has its own `sniff_app` checks, which accept
  wrapped offsets and bitmaps over the header or directory (confirmed with
  the unchanged code under `ucsim_z80`). Fixing them is outside the Agon
  port and is tracked in #510.
- ICONED as window class 11, launched from Files for `.IST`/`.SPR`.
  Documents live in 32 KiB of private user RAM per guest slot (`gbagon.h`).
  Open stages a file in the spare half and validates it before swapping.
  Owned I/O (`GBDOC_OWNED_IO`) keeps the shared File menu and dirty-close
  flow. The resident `ag_doc_path` gives it the picked file or Save target,
  and Save As keeps the document's extension.
- Undo or redo marks the document unsaved, so Undo after Save prompts on
  close. A cursor has no plane for pen 2: its swatch is an empty slot that
  ignores clicks, and opening a cursor with pen 2 selected switches to pen 1.
  CPC/MSX/PCW share the Undo bug and MSX the pen-2 bug; see #510.
- `make test-agon-iconed` covers the acceptance flows above at both
  resolutions, including dragging below line 255, Undo after Save with
  a reopen, and pen 2 in an IST versus a cursor.

Open: the board check on a spare SD.

## Status (2026-12-05): writable APP icons

Step 5 is done on `port/agonlight2-app-icons16` (package 6 in
[the remaining ports](AGON_REMAINING_PORTS.md)):
- `AGON.CAT` version 2 identifies a guest by its size and the CRC of every
  byte outside its icon bitmaps, as validated by `lib/gb/gbap.h`. The header
  stays in the CRC, and the catalogue builder accepts a header only if its
  bitmaps fill exactly the range the loader leaves out. Executable bytes,
  the jump and the length are identified as before.
  `tools/test_agon_guest.c` runs the real loader on the host.
- ICONED opens `.APP` through File > Open (Files still launches on a
  double-click) and edits the first two resources `gbap.h` accepts, including
  a 16-colour codec-7 one, with a 4x4 palette of the colours Files shows.
  An app must pass the same checks as in Files, so a truncated directory,
  invalid ranges or a missing header are refused. Save writes the whole
  file, changing only the re-encoded bitmaps, through the existing temp,
  verify and publish path, then notifies Files. Save As keeps `.APP` and
  refuses to replace an existing app other than the open one, since the
  whole file, code included, would be written. Open checks the content
  against the picked extension (`.APP`, `.SPR` or `.IST`), so a small
  headerless app can't open as a cursor. An `.SPR` only has to be 66
  bytes and always opens as a cursor, whatever its artwork spells.
- Files no longer runs an app the loader refuses. The class-11 change in
  `workspace.c` had let the loader's 255 through, so any uncatalogued APP
  double-clicked in Files was started.
- `make test-agon-appicon` covers v1, dual v2, an invalid second entry,
  truncations, a gap, a headerless app and a refused Open in Files and
  ICONED, a failed save, Cancel and Don't Save, launching every edited app
  including a 13,528-byte Mahjongg, and painting below line 255.

Review baseline (2026-12-02): Fab compared **every pixel** of the shipped
Mahjongg, Notepad and Shell full-size icons successfully in both resolutions.
The first broader guest run later timed out waiting for the Mahjongg filename
after FORMREF closed in VGA; a full rerun passed unchanged. There is no
confirmed link to the icon reader.
The two shipped ISTs and two Agon SPRs also passed the host codec round trips.
These checks do not cover v2, half-height APP bitmaps, palette invalidation,
or physical hardware. See also [the GBAP layout](APP_ICON_FORMAT.md) and
[the Agon port plan](AGON_PORT_PLAN.md).
