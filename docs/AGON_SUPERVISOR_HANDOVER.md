# Agon Session Supervisor: AI Handover

Updated: 2026-12-23. Start here, then read [AGON_SUPERVISOR.md](AGON_SUPERVISOR.md)
for the checkpoint format, memory map and implementation details.

**Shelved (2026-12-23).** After the first board test the user stopped this
experiment: saving the desktop took about 50 s on the board (up to 5 s would
be acceptable), and Steady Eddy showed its initialising screen briefly, then
crashed to MOS; the slow resume prompt followed. In Fab the same card
passes. The branch is kept as a record, not for merging. Revisit only with a
save of 5 s or less and an explanation of the board crash. The save time is
the supervisor's own code (256 KiB through 512-byte Z80-mode chunks, a CRC
per byte, save plus verify plus restore passes), not the SD card.

## 1. User Goal and Branch

The user wants to run external Agon programs from GEOBENCH and return to the
same live desktop, including open windows and unsaved application state.
They also want to launch `.BBC` programs through BBC BASIC and return after
exiting the interpreter. Rebooting GEOBENCH through `autoexec.txt`, or reopening
document filenames in a fresh desktop, does not satisfy this requirement.

- Workspace: `/var/home/salvogendut/Dev/geobench`.
- Working branch: `feat/agon-session-supervisor`.
- Base: `feat/agon-native-bin`, commit `03856f7` (Run MOS programs from Files
  on the Agon).
- This handover is committed with the experimental implementation. It is not
  a merge into main and not a production-ready replacement launcher.
- Files still uses the original close/run/reload launcher. The supervisor
  experiment is invoked separately on its own disposable card.
- Do not modify the CPC, MSX or PCW implementations for this work.

Useful original inputs, if still available:

- `/var/home/salvogendut/Downloads/External Binary Support.html` and
  `/var/home/salvogendut/Downloads/External Binary Support_files` contain the
  user's saved design discussion.
- `/var/home/salvogendut/Downloads/steady_eddy_V2.3.bin` is the user's example
  game. Its exit resets rather than returns. In Fab the start-up recovery
  brings the session back after it; on the board the game crashed early.
- `../fab-agon-emulator` contains emulator sources and bundled BASIC docs.

## 2. What Is Implemented

### A. Portable Checkpoint Core

`kernel/agon/session.c` and `session.h` save and restore physical
`040000..07FFFF`: the live GEOBENCH segment, guest backing pages, private guest
RAM and network module cache. This is 256 KiB, not only the visible app page.

The fixed-size file has a validated header, a 16-byte compatibility tag,
1024-byte records with corruption checks, and a final completion record.
Its exact size is 263244 bytes. See the format table in the implementation doc.
The checks are for accidental corruption, not authentication.

Save performs readback validation. Restore validates the entire file before
writing RAM and rechecks records during copying. A failure during the copying
pass may leave partial RAM; the caller must never resume that desktop.

### B. Real MOS Adapter and Standalone Diagnostic

`session_mos.c` plus the assembly bridge perform real MOS file operations and
physical memory copies. The resident Z80 moslet lives at `B0000`, outside the
checkpointed area. Code stays below `B6000`, static data below `B7C00`, and its
private short stack is below `B7F00`.

`SUPTEST.BIN` fills the entire checkpoint range with an address-dependent
pattern, saves it, runs a real ADL child which overwrites that range with A5,
restores it, compares every byte and returns normally to MOS. The child moves
its wiping routine to `80000` before erasing its original load image.
`GUARD.BIN` checks that the moslet refuses the wrong load segment with error 21.

### C. Live Desktop Handoff

`SUPLIVE.BIN` starts a test GEOBENCH directly through a mixed-mode trampoline.
In that build only, Ctrl-Y through the workspace input hook disables the
keyboard vector, stops workers, switches to the supervisor stack and saves
the live desktop. The fixed child runs, RAM is restored, and execution returns
through the original workspace call stack. There is no desktop restart.

`AGON_SESSION_CHILD` picks the child staged as `CLOBBER.BIN`:

- `SCREEN` (default): resets the text viewport, clears the framebuffer to
  black, overwrites RAM and returns. It leaves the video mode, palette and
  VDP buffers intact.
- `VDP`: also clears every VDP buffer, then selects mode 3 and turns the
  text cursor on, as Steady Eddy's start does.

Before running the child, the supervisor resets sprites, the mouse,
logical coordinates and the text cursor, and restores MOS's mode, as
GEOBENCH's own exit does. `AGON_SESSION_GAME=path` runs a real program as
the child in the live test (320x240 only) and records what its reset leaves;
run it with `AGON_VDP` set to the fixed VDP (`build/fabvdp/vdp_fixed.so`).

The test-only `sys_session_resume` helper resets the idle-time baseline, so
the long suspension does not immediately start the screensaver, then jumps to
`session_rebuild` (`kernel/agon/session_resume.c`, DROP). That rebuilds the
display as a resolution switch would, for the same mode: mode, logo, pointer
image, Files caches, theme assets, desktop and top bar, with no window layers.
Stale save-unders are never plotted. It closes every MOS file first, keeps
each window's rectangle and maximize state, the pointer position, the bar
owner and typing focus, sends every guest key 250 in stacking order, then
recaptures its save-under and paints it. Files drops its icon pens on 250;
the Viewer forgets its old file handle (its number may have been reused),
reopens its picture by path (zoom and scroll kept) and rebuilds its bitmap at
once on the next draw.

Reset recovery (Stage 3): before the child runs, the supervisor also writes
and verifies `/LIVE.RUN`, a 128-byte commit record holding what it otherwise
keeps only in RAM (the desktop's SPS and its frames on SPL, at most 64
bytes), paired with that `LIVE.TMP` and tagged with CRC-32s of
`SUPLIVE.BIN` and `GEOBENCH.BIN`. The live card's `autoexec.txt` runs
`suplive resume`. After a child resets the Agon, that asks "Resume it?
(Y/N)". Y deletes the record first (no boot loop), restores RAM, rebuilds the
stack frames under a new supervisor entry and returns into the desktop as a
child's return does. N, Esc, a damaged or unpaired record, or another
build discards both files. With no record it prints nothing. Layout and rules
are in the implementation doc's Reset Recovery section.

### D. Acceptance Coverage

The live test opens Files, a Viewer on `LOGO.PIC` (then raises Files over it)
and a scratch Notepad document, edits without saving, then suspends. It
observes the erased framebuffer, checks the checkpoint contains the three
windows and unsaved bytes, and confirms the disk document has not changed.
After resume it checks title, text, geometry and surrounding desktop pixels,
including the strip of the Viewer's picture below Files, types at the
restored caret, cancels an exit/save dialog, types again, saves exact
expected bytes and closes Notepad. Closing Files then shows the Viewer, not
raised since the resume, with the same picture pixels as before suspension;
zooming in and out streams it again from the reopened file to the same
pixels. It then returns to MOS. It runs at both 320x240 and 640x480.

## 3. File Map

| Files | Responsibility |
| --- | --- |
| `kernel/agon/session.{c,h}` | Portable checkpoint format and validation |
| `kernel/agon/session_mos.{c,h}` | File and physical-memory adapters |
| `kernel/agon/session_entry.s` | Placement guard, MOS bridges, stacks, child launch and return |
| `kernel/agon/session_live_entry.s` | Enables live supervisor entry in shared assembly |
| `kernel/agon/session_workspace_entry.s` | Enables test-only workspace input hook |
| `kernel/agon/system_entry.s` | Conditional Ctrl-Y handoff and keyboard restoration |
| `kernel/agon/system.c` | Conditional idle-time resume helper, jumps to `session_rebuild` |
| `kernel/agon/session_resume.c` | Test build only (DROP): display rebuild after a mode/buffer-clearing child |
| `kernel/agon/workspace.c` | `WS_SHARED`: helpers exported to `session_resume.c` in the test build only |
| `apps/viewer/agon_bitmap.h` | Key 250: reopen the picture by path, rebuild the bitmap at once |
| `kernel/agon/boot.asm` | Conditional inclusion of experimental system/drop images |
| `tools/agon_session_diag.c` | Standalone destructive diagnostic |
| `tools/agon_session_live.c` | Test-only save/child/restore lifecycle, commit record, start-up resume and result markers |
| `tools/agon_session_clobber.asm` | RAM-only, screen-erasing and mode/VDP-clearing child variants |
| `tools/agon_session_misload.asm` | Wrong-load-address refusal test |
| `tools/test_agon_session.c` | Core corruption and I/O failure tests |
| `tools/test_agon_session_mos.c` | Host adapter tests |
| `tools/test_agon_session_live.c` | Host lifecycle failure tests |
| `tools/test_agon_session_mos.py` | Real MOS diagnostic and independent file validation |
| `tools/test_agon_boot.py` | Existing Fab harness, new live-test selection |
| `tools/agon_notepad_smoke.py` | Existing acceptance workflow, optional supervisor round trip |
| `Makefile` | Builds, bounds checks, isolated card staging and test targets |

## 4. Verified State at Handover

- `make check`: passed on the final implementation.
- `make test-agon-session`: passed; includes core, adapter and lifecycle tests.
- Python syntax checks for the modified harnesses: passed.
- Live RAM plus framebuffer destruction: full acceptance passed at both
  320x240 and 640x480 in Fab.
- Earlier standalone diagnostic: passed on Fab MOS 3.0.2 with a folder-backed
  card and Console8 MOS 2.3.3 with a real FAT16 image. This is not a claim that
  the newer live framebuffer test has been repeated on every firmware/backend.
- Independent checkpoint validation and normal MOS return passed in the
  standalone diagnostic, including the wrong-placement refusal.
- Compiling `system.c` without `AGON_SESSION_TEST` produced a byte-identical
  `sys.rel` to the pre-existing shipping build.
- Continuation (same branch, after the handover): with the `VDP` child, the
  previous repaint-only resume failed at 320x240 (plain blue screen, no
  window title). With `session_resume.c` the full acceptance passed at both
  resolutions, and still passed with the `SCREEN` child. Adding the Viewer,
  the three-window acceptance passed at both resolutions with the `VDP`
  child; run with the previous `VIEWER.APP` it failed, on the blank strip of
  the picture below Files. `make test-agon-viewer` and `make test-agon-notepad`
  passed with the new Viewer. The shipping `GEOBENCH.BIN` was byte-identical
  after the `workspace.c` change. All of this is Fab only.
- Steady Eddy as the child (Fab, with `AGON_VDP=build/fabvdp/vdp_fixed.so`):
  the checkpoint is saved, the game plays, and Esc resets the Agon to MOS,
  leaving the session in `/LIVE.TMP` and `/LIVE.RUN`. Stock Fab 1.2.6 hangs it at
  "Loading the Magic...": a Fab VDP bug (a mode change's new display
  controller keeps a stale busy flag, so activating sprites spins), fixed by
  `tools/fab_vdp_init.patch`. Stock Fab can hang a resume the same way, so
  use the fixed VDP for session tests. See the implementation doc.
- Stage 3 reset recovery (Fab, fixed VDP): the `RESET` child's full
  acceptance passed at both resolutions through the start-up prompt, and
  Steady Eddy's at 320x240, each quitting to a clean MOS prompt; the `VDP`
  child's normal return still passed at both. Host tests cover the record
  lifecycle and every refusal. Run the reset variant with
  `make agon-session-live AGON_SESSION_CHILD=RESET`, then the live harness
  with `AGON_SESSION_RESET=1` and `AGON_VDP=build/fabvdp/vdp_fixed.so`.
- Board (2026-12-23, the user, Steady Eddy as the child): the save took
  about 50 s; the game crashed to MOS after its initialising screen, and the
  resume was slow too. No arbitrary-game or BASIC launch test.
- The full `test-agon-features` gate has not been run for this supervisor work.
- ASan/UBSan builds were unavailable because the installed toolchain could
  not link their runtime libraries. Normal host tests passed.

Current size observations, not permanent budgets:

| Item | Size |
| --- | --- |
| Live supervisor code | 5539 bytes |
| Live supervisor static data | 2466 bytes |
| Experimental GEOBENCH.BIN | 32640 bytes |
| Experimental system CODE | 18164 / 18176 bytes |
| Experimental system DROP | 998 / 1024 bytes |
| VIEWER.APP | 11548 bytes (was 11459) |

The kernel is tight. Keep checking linker bounds, and do not silently move
sections into stacks or guest RAM to make a build fit.

## 5. Reproduce and Continue Locally

Run from the repository root. Native tools include SDCC, sdasz80, makebin and
RASM. Emulator tests use the installed Fab Flatpak through distrobox, Xvfb,
xdotool and Pillow. The FAT-image diagnostic also needs mkfs.fat and mtools.

```sh
make check
make agon-session-diag
make agon-session-live
```

This stages `build/agon-session-card`. Its `mos/SUPLIVE.BIN` must start the
experimental `GEOBENCH.BIN`: type `suplive` from MOS. Do not start that
GEOBENCH directly and press Ctrl-Y without its resident supervisor.
Do not treat this card as the normal user QA card.

Recommended full live-test invocation, including rebuild/staging:

```sh
distrobox enter my-distrobox -- env AGON_TEST_HOST=distrobox-host-exec \
  make test-agon-session-live
```

Exact harness invocation used successfully for the final already-staged card:

```sh
distrobox enter my-distrobox -- env AGON_SESSION_LIVE=1 \
  AGON_CAPTURE_DIR=/tmp/agon-screen-captures \
  xvfb-run -a -s '-screen 0 1024x768x24' \
  python3 tools/test_agon_boot.py build/agon-session-card distrobox-host-exec
```

Standalone MOS diagnostic variants:

```sh
distrobox enter my-distrobox -- env AGON_TEST_HOST=distrobox-host-exec \
  make test-agon-session-mos
distrobox enter my-distrobox -- env AGON_TEST_HOST=distrobox-host-exec \
  AGON_SESSION_FAT=1 AGON_FIRMWARE=console8 make test-agon-session-mos
```

The live harness uses a disposable `build/tmp*/card`. Its `LIVE.TMP` checkpoint
and result markers belong to that temporary card, not the staged source card.
The standalone harness retains failures in `build/agon/session/failed-card-*`.
Capture directories can contain old failures; check timestamps before drawing
conclusions. The last successful emulator run completed and exited; no test
process needs to be resumed from this handover.

Checkpointing currently takes minutes in these tests. The scalar implementation
and repeated validation passes prioritize correctness; do not lower timeouts
or declare a hang from lack of visible progress alone.

Full rebuilds may refresh generated QA files/catalogs, including embedded build
IDs. Inspect such changes, keep binary/catalog pairs consistent, and do not
revert other people's work. Do not use make's `-o` shortcuts for a clean test;
earlier incremental debugging used them only with already-built prerequisites.

### Marker Interpretation

`LIVE.OK` contains `restored` after a child's return, or `resumed.` after a
resume at start-up. `LIVE.FAIL` contains one binary stage byte:

| Stage | Meaning | Resume allowed by current lifecycle |
| --- | --- | --- |
| 1 | Cannot create checkpoint, build files unreadable or stack slice over 64 bytes | Yes, child was not launched |
| 2 | Save or first reopen failed | Yes, child was not launched |
| 3 | Prelaunch validation failed | Yes, child was not launched |
| 4 | Cannot reopen after child | No |
| 5 | Restore failed | No |
| 6 | Child failed or expected overwrite absent, but restore succeeded | Yes |
| 7 | Commit record `LIVE.RUN` failed to write or read back | Yes, child was not launched |

After stages 4 and 5 the record stays, so `suplive resume` can still try.

`LIVE.OK` is a test marker, not a transactional session commit. Missing markers
can also mean a crash or marker-write failure; do not equate absence with a
specific restore outcome. Each Ctrl-Y deletes the old `LIVE.TMP` and
`LIVE.RUN` before creating them (CREATE_NEW), so a card holds one session.

## 6. Important Pitfalls Already Found

1. Do not nest the desktop inside MOS RUN and then use MOS RUN for the child.
   MOS has a shared launch trampoline. The supervisor directly CALL.LISes the
   Z80 desktop at segment 4 and retains its own return context.
2. MOS load can replace DEU with MB for a Z80 caller. The ADL child bridge sets
   MB=0 around load/run, then restores MB=B before returning to supervisor C.
3. Short `LD DE,(nn)` clears DEU. Construct physical adapter pointers bytewise
   after setting their high byte; truncation can overwrite the supervisor.
4. A compiled C routine's plain RET cannot return directly across CALL.LIS to
   ADL. `suspend_z80` calls C normally and then uses RET.LIS explicitly.
5. ADL diagnostic VDU calls need explicit RST.LIL. Missing prefixes caused a
   MOS panic in the first screen-clearing test child.
6. Track both SPS and SPL, plus MB and full IX/IY. If RAM restore fails, abandon
   the suspended desktop stack; never unwind through partially restored RAM.
7. MOS fclose returns remaining handle count, not a FatFS error status.
   Durability must be checked by close/reopen/readback.
8. VDP output is asynchronous. Existing window code fences capture/plot/free
   operations; retain those rules when rebuilding or discarding resources.
9. Settings' deferred appearance refresh is not a general resume API. The
   experiment needs its explicit resume helper and idle-baseline reset.
10. Restoring windows without restoring text colours leaves a black footer.
    The surrounding-screen comparison caught this; do not weaken that check.
11. Changing `#pragma codeseg` mid-file did not place the C helper in DROP as
    intended. The current naked helper has an explicit assembly DROP body and
    a small CODE trampoline. Check emitted assembly and the map, not intent.
12. `B0000` is a convention, not protected memory. An arbitrary child can erase
    the supervisor, change interrupt state, leave a VDU command incomplete or
    reset MOS. Compatibility rules are essential.
13. MOS does not reset SPS after an eZ80 reset; the program's value stays. MOS's
    return address for the next moslet can then sit inside the supervisor's
    own stack at `B7Exx`. The entry keeps it in a variable; on the stack, quitting a
    resumed desktop jumped to `0000`. Fab's debugger (`-d`, breakpoints
    at the entry and final `RET.LIS`) found it.
14. Fab's folder-backed card does not enforce CREATE_NEW: an existing file is
    overwritten. A real FAT card refuses. Delete before creating.

## 7. Remaining Work: Three Delivery Stages

### Stage 1: Finish a Robust Normal-Return Experiment

This is the recommended immediate next work. Keep Files' production launch
path unchanged while strengthening the existing test.

1. Add a deterministic child which changes video mode and destroys/replaces
   VDP buffers, then returns normally. First run it against the current code
   to establish a failing test. Use verified local VDP documentation/firmware
   semantics; do not guess buffer reset commands.
2. Separate restoring a display from user-requested resolution changes.
   Preserve the saved resolution, rectangles, maximize state, pointer position,
   focus and caret. Existing change_video/rebuild paths may reset geometry or
   pointer state and borrow a guest page; do not call them blindly.
3. Discard stale window save-unders without plotting them. Reinitialize layer
   depth, restore mode/palette/viewport/font/pointer, reload desktop/logo/theme
   assets, then rebuild guest layers in stacking order.
4. Inventory every app-owned VDP object. Files glyph/icon caches, Viewer and
   Picview bitmaps, Browser images, modal/saver captures and audio need explicit
   invalidation or reconstruction. Do not trust restored RAM cache flags.
5. Extend acceptance to Files + unsaved Notepad + Viewer together. Verify the
   picture, text/selection/caret, geometry, focus and subsequent window moves,
   closes and reopenings at both resolutions.
6. Test missing media/assets and reconstruction failures. A RAM restore alone
   must not report a usable desktop if required resources cannot be rebuilt.
7. Keep unsupported live resource owners refused explicitly until safe. Stopping
   a worker is not the same as restoring it, and UART/network/audio state is
   not included in the CPU checkpoint.

Progress: steps 1-3 and 5 are done for Files, Notepad and the Viewer (see
section 4). The step 5 test checks the picture, text, caret, geometry,
surrounding pixels and a later zoom, but not yet window moves or a reopened
window after the resume. Step 4's inventory is in the implementation doc
(Display Resource Ownership): Browser, ICONED, Mahjong, Picview, Telnet,
saver/modal captures and audio are not rebuilt. Steps 6 and 7 are open: a
failed logo or asset load during the rebuild is not detected, and the
Ctrl-Y test hook does not refuse those guests. DROP has 26 bytes left, so
step 6/7 code may need another home; do not move sections to make it fit.

Exit gate: deterministic normal-return child can overwrite RAM and VDP state;
the three-window session is restored and remains usable without a reboot.
Repeat on folder-backed and FAT-backed cards and supported MOS versions.

### Stage 2: Productize Launching and Add BBC BASIC

1. Define a versioned supervisor presence/request ABI. Replace hardcoded child
   paths with bounded launch requests: program, arguments, working directory,
   expected load/memory constraints and return status.
2. Queue Files' request and launch only after all app/modal callbacks unwind.
   The test-only Ctrl-Y hook is not proof of safe entry from arbitrary menus,
   fullscreen loops or nested ws_input calls. Guard those states explicitly.
3. Start the supervisor as the normal entry point, while preserving exit back
   to MOS. Remove reliance on the old destructive leave/restart path for
   supported normal-return programs; do not silently restart and call it resume.
4. Define supported child memory limits around the resident supervisor and
   establish safe callback/device quiescence. Preserve/reconstruct MOS-visible
   context such as working directory. Reopen files/directories by path/position
   or refuse owners that cannot safely suspend; do not restore MOS's heap or
   internal handle tables wholesale.
5. Replace the test tag with an exact kernel-and-modules compatibility ID.
   Add transactional checkpoint publication, cleanup and repeated-launch
   support. Retain the last valid checkpoint until its replacement is complete.
   Define failure/retry behavior for full, removed or write-protected media.
6. Make all load errors and child return paths restore or fail closed. Add
   repeated-launch tests, not only one successful handoff per boot.
7. Add `.BBC` association through a validated BBC BASIC interpreter. Verify
   installed interpreter version, program format, argument syntax, cwd and RAM
   limits/HIMEM before passing a filename. It must not allocate over B0000.
8. The bundled emulator BASIC docs describe `RUN . /path/to/file.bas` for
   automatic CHAIN and `*BYE` for exiting the interpreter. Confirm these against
   the actual interpreter used. `END` normally returns to BASIC's prompt;
   GEOBENCH resumes after interpreter exit, not merely program END. Do not
   silently alter the user's program to force a different lifecycle.
9. Measure suspend/restore latency and optimize only after correctness is
   covered. Keep complete validation and failure guarantees intact.

Exit gate: Files launches supported native binaries and BASIC programs, their
normal exits restore the same session, repeated launches work, and hardware
tests pass. Run the broader Agon regression gate before proposing a merge.

### Stage 3: Reset Recovery and Steady Eddy

Status: start-up recovery is implemented on the live card (section 2C and the
implementation doc) and passes in Fab; see section 4. On the board the save
took about 50 s and Steady Eddy crashed early; the work is shelved.
The original plan follows.

1. Treat reset-on-exit as a distinct feature. A resident user program cannot
   guarantee interception of a hardware/MOS reset.
2. Choose between persistent recovery at MOS startup and a verified adaptation
   of a specific game's exit routine. Never scan/patch arbitrary reset bytes.
3. Persistent recovery requires durable CPU resume metadata, an exact build
   match, validated committed checkpoint and full external-resource rebuild.
   The present format and resident-only stack context are NOT sufficient.
4. Provide explicit resume/discard behavior for stale, corrupt or incompatible
   sessions. Avoid boot loops and preserve a route back to MOS.
5. Test reset during execution, interrupted save/publication/restore, changed
   media/builds, and normal quit versus reset separately on emulator and board.
6. Finally test the user's Steady Eddy binary. Do not claim support based only
   on the synthetic child's normal RET path.

Exit gate: the selected reset-recovery strategy works reliably and its limits
are documented. Startup-assisted recovery is acceptable only if it restores
the old session, not if it simply starts a fresh GEOBENCH desktop.

## 8. Suggested First Actions for the Next AI

1. Read this file, the implementation doc and current git status. Preserve all
   user changes made after this handover; do not reset the worktree.
2. Run host tests and reproduce the final framebuffer test before changing it.
3. Read `video.asm`, `workspace.c` rebuild, `window.c`, `effects.c`, guest bitmap
   code and `saver_screen.c`; create a resource-by-resource recovery checklist.
4. Implement Stage 1's mode/buffer-destroying child and its failing acceptance
   case, then implement reconstruction incrementally.
5. Keep milestone claims precise: CPU restore, display rebuild and start-up
   recovery after a reset work in Fab; arbitrary games, board behaviour and
   `.BBC` launching are not established.

The user asked for this handover and for the current branch to be committed
and pushed. They did not request a merge. Continue on this branch unless they
direct otherwise.
