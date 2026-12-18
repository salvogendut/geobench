# Agon handover: SNDTEST and desktop gaps

**Integration status:** All six packages below are implemented. The board
tester also confirmed that saving a resolution change works with Files open.
The package notes distinguish emulator coverage from recorded board tests.
Networking, Browser, BASIC, Paint and Disk Utility were outside these six
packages. The [official AgonLight2 distribution](BUILDING.md#agonlight2-target)
now includes [networking](AGON_NETWORK.md), Browser, Telnet and Net Test.

## Work packages

1. **Sound Test: add an Agon audio backend.** Reuse [SNDTEST](../apps/sndtest/main.c)
   and the opt-in [sound API](../lib/gb/gbsound.c). Add an explicit Agon VDP
   path for capabilities, tone, noise and stop; do not fall through to CPC PSG
   I/O. Keep the existing Scale, Noise and Stop controls and label the backend
   accurately. Use the existing `SOUND=1` [guest build](../tools/build_capp.sh)
   and add the resulting app to the [Agon card and catalogue build](../Makefile).
   Keep audio app-linked: no resident sound service or sequencer. Guests stop
   receiving frame callbacks when unfocused, so a note must have a bounded
   lifetime even if Files takes focus before the next tick.
   **Accept:** launch from Files; verify distinct scale pitches, audible noise,
   Stop, close mid-note and focus loss. Test the controls in Fab at both
   resolutions and listen on the board. A status label alone is not a sound test.
   **Status:** emulator-verified on `port/agonlight2-sndtest`; board listening
   pending. `make test-agon-sound` records Fab's audio. At both resolutions
   it measures the eight scale pitches (262-524 Hz) and aperiodic noise. It
   checks that a quick move keeps the scale going, and that Stop and close
   silence it at once. Ctrl+W to Files and the System menu leave the note to
   its one-second VDP duration, and the test must not restart afterwards.
   A host test of SNDTEST's frame handler (`build/agon/test_sndtest`, run
   first) repeats this after whole 16-bit wraps of the clock.

2. **Files and desktop: drag-and-drop and Trash.** Start with the drag/drop
   stub in [the Agon runtime](../kernel/agon/runtime.asm) and the existing
   [MOS file operations](../kernel/agon/fileops.c). Dropping a file into a
   second directory window should use the existing cancellable copy and
   no-overwrite rules. Dropping on Trash should name the file and require
   confirmation before deletion. Keep a plain click or double-click distinct
   from a drag, including with keyboard arrows and Space. For the Files title,
   show SD free space only if MOS can report it; unknown is not zero.
   **Accept:** on a spare card with two folders, verify destination bytes,
   collision refusal, cancelled copy, and both Cancel and Confirm on Trash.
   Refresh only affected listings; dragging or scrolling must not reread icons.
   **Status:** emulator-verified on `port/agonlight2-files-dnd`; board test
   pending. `make test-agon-dnd` covers these checks at both resolutions.
   It watches an app's file with inotify to prove that dragging and scrolling
   don't reread its icon. It checks a one-pixel click across a column and a
   drag away and back, and that a file open in Notepad is not deleted. It
   reads free space from FAT16 and FAT32 card images. On both, it checks that
   two titles follow a copy and a delete and that fsck.fat finds the card
   clean afterwards. Fab can't report free space for a host-folder card, so
   the title shows none there. Host tests (test_drop, test_workspace) cover a
   drag whose movement arrives with the release, and the free-space query
   being made only when a Files title is redrawn.

3. **Clock and Settings: Set time and restore defaults.** The working Agon
   clock already reads the MOS RTC and has **Options > Toggle Seconds**.
   Add **Set time** alongside it, using the [shared Clock](../apps/clock/main.c)
   as the interaction reference and [Agon System](../kernel/agon/system.c)
   for integration. Verify RTC write support on the target firmware; do not
   report success for a display-only change. In the compact
   [Settings pages](../kernel/agon/effects.c), offer **Return to Defaults** as
   a draft change: Cancel keeps the old preferences, Save persists the defaults.
   **Accept:** set and read the time back from MOS, cancel without changing it,
   and handle an absent RTC. Verify Settings Save/Cancel across a relaunch;
   preserve the existing seconds control and compact layout.
   **Status:** integrated into `port/agonlight2`; board test
   pending. Stock Fab ignores mos_setrtc, so `make test-agon-clock` runs Fab's
   VDP with `tools/fab_rtc.patch`: a settable RTC, and with `-DFAB_NO_RTC` none.
   At both resolutions it sets the time, reads it back after a relaunch and
   cancels a change. It also saves and cancels Defaults across a relaunch,
   comparing GEOBENCH.CFG. Without an RTC, and with an RTC that ignores writes,
   Set time says "Time not changed". The desktop stops polling after three
   identical readings, so it stays usable. A FAT16 card image checks that
   Set time saved after midnight writes the new day: GEOBENCH.CFG's timestamp
   comes from the RTC. Settings, then Clock, then Set time nests three
   accessories and leaves the Settings draft intact. With three Files
   windows open as well, the System menu is a seventh window layer: the
   window manager's layer table holds seven (it held six), the host
   window test in `make test-agon` opens seven under a bounds-trapping
   build, and the Clock test closes all seven back to the same pixels.

4. **Viewer: borderless fullscreen and picture cycling.** Use the existing
   [Viewer fullscreen and navigation behaviour](../apps/viewer/main.c) as the
   reference. Maximize is not fullscreen. Enter from a fitted or manually
   resized window, use Space/Right for the next PIC and Left for the previous
   PIC in the same folder, and wrap at either end. Keep Quick Preview separate.
   **Accept:** test a single-picture folder, then a folder with multiple PICs
   and unrelated files. Exit fullscreen to the prior window rectangle, with
   the top bar, footer and underlying Files window intact. Normal open must
   still fit at 1:1 as in #512; rerun `make test-agon-viewer`.
   **Status:** merged into `port/agonlight2` and tested on the board.
   Package 5 changed how Left arrives (see below), so recheck Left and
   Backspace in fullscreen on the board. **View > Fullscreen** or **F** calls the new
   `gb_agon_fullscreen` (#A090, [gbagon.h](../lib/gb/gbagon.h)). It saves
   the whole screen as the screensaver does and makes the Viewer modal, so
   its own loop gets every key, click and idle tick, and no menu, window
   switch, saver or bar clock draws over the picture. Leaving restores the
   screen. While it's on, the kernel queues arrow keys for the guest like
   any other key (Left as #88, apart from Backspace's 8, and Right as 21)
   and they don't move the hidden pointer; the flag that switches this is a
   byte at #1A, in the space before the MOS header. A mouse click is still sampled,
   so a click shorter than a picture's load can be missed. Browsing skips a
   picture whose path would be over 255 characters. `make test-agon-viewer`
   checks, at both resolutions: a one-picture folder (from a fitted window);
   five pictures among a text file, two folders and a picture whose path is
   one character too long (from a maximized window), including one whose
   path is exactly 255 characters; wrap both ways; a quick Right during a
   large picture's load; a held Right; the pointer still where it was on
   leaving; and a tall window with a line offset at 640x480. Package 5 can
   reuse the service, with Notepad's own key loop while fullscreen.

5. **Notepad: fullscreen without disturbing an edit.** Wire the Agon
   [Notepad](../apps/notepad/main.c) fullscreen callback into its existing
   document menu. Reuse the Viewer window transition where practical, not
   its image navigation. The dirty-state problem reported after cancelling
   a dialog was a lost key, not a lost dirty flag, and is fixed on
   `port/agonlight2`: the kernel now queues MOS key
   events, and Notepad no longer discards keys for four frames after a
   dialog or click on Agon. `make test-agon-notepad` types straight after
   cancelled dialogs.
   **Accept:** edit a scratch document, enter fullscreen, type, exit, and
   verify text, caret, dirty state and original window geometry. Cancel a
   dialog, type again and close: Save/Discard/Cancel must still be offered.
   **Status:** emulator-verified on `port/agonlight2-notepad-fullscreen`;
   board test pending. **View > Fullscreen** calls `gb_agon_fullscreen`
   with the new `GB_AGON_FS_TEXT` mode, in which Space types (254) as in a
   focused editor; a click or Shift+Space is still `' '`. In both modes
   Left now arrives as #88, apart from Backspace's 8, and the Viewer takes
   either for the previous picture. Notepad draws the text over the whole
   screen, under a band with the name and unsaved mark, and runs its own key
   loop: the arrows move the caret and a click does nothing. Esc restores
   the screen, and the document framework repaints the window at its own
   rectangle. Ctrl-Q leaves and then closes with the usual prompt. The
   window's rectangle is never changed. `make test-agon-notepad` now also
   runs `tools/agon_notepad_smoke.py` at both resolutions. From a scratch
   document it enters fullscreen, types text and Space, uses all four arrows
   and Backspace, and checks that a click does nothing. After Esc it checks
   the window's title, unsaved mark, width, position and text, types where
   the caret was left, and compares the screen outside the window with
   before. Ctrl-Q in fullscreen offers Save. After Cancel, a key typed at
   once is still an edit, File > Exit offers Save, and the file then holds
   exactly the text typed.
   Review fixes, Agon only (the CPC, MSX and PCW Notepads compile to the
   same code): display rows are 16-bit, so Down past row 255 no longer
   jumps to the start; an edit repaints from its row to the end of its
   paragraph, so text pushed onto later wrapped rows is shown; a scroll by
   an arrow clears the text before repainting. Drawing now wraps a full row
   at once, as the caret, click and selection code always did: a line
   exactly as wide as the text is followed by an empty row, where the caret
   before its line break is shown. Before, every later line was drawn one
   row above where the caret code put it. Notepad's buffer lost the 512
   bytes of sector slack the CPC loader needs (MOS reads exactly the file),
   so its data starts at #6E00, and it now builds with
   `--max-allocs-per-node 100000` like the other targets' Notepads; 295
   bytes of code space are left. An edit's rows are repainted in one pass
   over the text.
   `make test-agon-notepad` now first runs `build/agon/test_notepad`, a
   host test of Notepad's own source at both fullscreen sizes. Before each
   scripted key it checks that the screen matches a fresh repaint, that
   each visible character is where the caret code puts it, and that the
   caret is drawn at its position. Its cases: Down and Up across row 255,
   inserts, Backspace, Space and Enter in wrapped paragraphs (including
   edits that keep the row count), an arrow scroll from a long line to a
   short one, a full row before a line break, and eight keys in one window
   frame. A second review found that an arrow after a selection made in the
   window repainted the caret's row without its highlight. An arrow now ends
   the selection and repaints the text. The host test keeps reverse-video
   text apart from plain text, and its selection case tries all four arrows
   with the caret at either end.

6. **ICONED and Files: embedded application icons.** Keep two steps separate.
   First, extend [Files icon rendering](../kernel/agon/icons.c) to show a
   16-colour codec-7 icon from a dual-variant GBAP fixture, retaining the
   portable fallback. Second, address the identity decision in the
   [ICONED handover](AGON_ICONED_HANDOVER.md): editing APP bytes changes the
   fingerprint in [the loader](../kernel/agon/guest.c). Keep APP writes
   disabled until an edited, valid app can still launch without weakening
   rejection of wrong-target or truncated apps.
   **Accept:** verify both icon views and fallback. On a disposable app copy,
   edit, save, reopen and launch; failed or cancelled saves must leave the
   original launchable. Rerun `make test-agon-iconed` for IST/SPR regressions.
   **Status:** emulator-verified on `port/agonlight2-app-icons16` and accepted
   after board testing. Step 1: Files shows FORMREF's 16-colour icon in both views. It
   streams a codec-7 resource at or after byte 288 from the open file, so
   the 288-byte read and Files' code size are unchanged. Pens 4..15 map to
   the nearest of mode 9's 16 colours (`lib/gb/gbagon.h`,
   checked by `tools/test_agon_pen16.py`): orange and lime both show as
   olive, and pink, grey and mint as silver. An invalid second entry, or a
   file that ends before it, shows the portable icon; a file that ends at
   or inside it shows the generic one. Files now builds with
   `--max-allocs-per-node 30000`, like the other targets' Files.
   Step 2: `AGON.CAT` version 2 leaves validated icon bitmaps out of each
   guest's CRC (see [the GBAP layout](APP_ICON_FORMAT.md#agon)), so an
   edited app still launches. A wrong-target, truncated or otherwise
   changed app is still refused: `build/agon/test_guest`, now part of
   `make test-agon`, runs the real loader on the host against every
   catalogued guest and the CPC and MSX builds. ICONED opens and saves apps
   through File > Open, with a 16-pen palette for a codec-7 icon. Its data
   moved from #7000 to #7200 for the extra code; 186 bytes of code space are
   left. Testing this showed that, since the ICONED port (c02408c), Files
   ran an app the loader refused: allowing class 11 had turned the launch
   check into `kind>7 && kind<10`, which lets the loader's 255 through, so a
   truncated app or another target's build was started anyway. The check
   now refuses any class above 11. These kernel changes (133 bytes) pushed
   the `make agon-taskdiag` image past #8000, so `kernel/agon/document.c`
   now builds with `--max-allocs-per-node 100000`, like `workspace.c`, which
   saves 256 bytes. GEOBENCH.BIN is 32,500 bytes (268 under its limit) and
   the task-probe image 32,604.
   `make test-agon-appicon` checks at both resolutions: in Files, eight
   variants (v1, dual, an invalid second entry, three truncations, a gap
   before the 16-colour icon, a headerless app) in the icon view and five
   in the list view. Double-clicking an app cut short, or the CPC build of
   Notepad, must open nothing and change only the footer. In
   ICONED it checks a refused truncated directory and
   portable and 16-colour edits kept across Prev and Next. Save must write
   exactly those bits, after which Files shows the new icon and the app
   launches. A save blocked by another save's `GBICON.TMP` must leave both
   files alone, then Cancel and Don't Save are tried and the app launches.
   Save As must keep `.APP` and write a copy that launches. A 13,528-byte
   Mahjongg copy is saved with one pixel changed and launched. At 640x480
   the 16-colour canvas is also painted below line 255. Mutants of ICONED,
   Files and the loader each fail it.
   Review fixes: Save saves an app whole, code included, so Save As now
   refuses an existing app other than the open one ("Not saved: that app
   exists"); before, it replaced Mahjong with an edited FORMREF and kept no
   backup. Save to the open file is unchanged. Open now goes by the
   picked file's extension: an `.APP` needs a portable icon that passes
   `gbap.h`, an `.SPR` is any 66 bytes and an `.IST` a GBIS v2 set.
   Before, a 66-byte headerless `.APP` opened as a cursor. A cursor is all
   artwork after its hotspot, so an `.SPR` is never checked for "GBAP" or
   "GBIS" and always opens as a cursor; a first version of this fix refused
   a cursor whose outline spelled GBAP after saving it. A refused Open
   keeps the current document. `lib/gb/gbap.h` is now a dependency of
   ICONED in the Makefile and, for every app that includes it, in
   `tools/build_capp.sh`'s cache, which otherwise reported Files up to date
   after the header changed. `make test-agon-appicon` refuses a 66-byte
   headerless app at Open, with the editor's pixels unchanged, and Save As
   FORMREF as MAHJONG, with both files unchanged. It saves and reopens a
   cursor whose outline spells GBAP, and opens one whose bytes start like a
   set as a cursor. Removing any of these fixes fails it.
   Known, not changed here: deselecting an icon-view cell in Files erases
   part of its label's first character. `sel_frame` erases the frame with
   pen 0, and its 4-pixel column covers the label (shared Files code,
   already on `port/agonlight2`).

## Delivery

Take one package per branch. Add a focused [Fab test](../tools/test_agon_boot.py)
at **320x240 and 640x480**; for window changes also rerun the pointer/restore
regression (`make test-agon-pointer`). Build with `make agon` and give the
tester the matching [QA/AGON/CARD](../QA/AGON/CARD) and a short board procedure.
Use a spare SD for write tests. Report emulator and board results separately.
