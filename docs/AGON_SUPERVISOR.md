# Agon Session Supervisor

For continuation order, commands and known pitfalls, read
[the AI handover](AGON_SUPERVISOR_HANDOVER.md).

Shelved on 2026-12-23 after a board test (a 50 s save, and Steady Eddy
crashing early); see the handover. Development branch:
`feat/agon-session-supervisor`, based on `feat/agon-native-bin`. This is not yet a replacement launcher or a board-test
card. Files still uses the old close/run/reload behaviour on this branch.

## Goal

MOS starts the supervisor, which starts GEOBENCH. A native launch suspends the
desktop at a defined event-loop boundary instead of closing its windows. On a
normal return the supervisor restores the suspended session: open windows,
unsaved text, selection, caret and application-private state.

This is sequential suspend/resume, not transparent multitasking of arbitrary
games. A saved screen alone is not a session, and reopening document filenames
is not sufficient to preserve unsaved changes.

## First Milestone: CPU Checkpoint Core

Implemented in `kernel/agon/session.c` and `session.h`. No heap allocation or
host pointers are stored in the checkpoint. I/O adapters take physical 32-bit
addresses and explicit lengths; the core requires complete transfers.

The current default-load memory inventory is:

| Physical addresses | Owner |
| --- | --- |
| `040000-04FFFF` | GEOBENCH live segment: kernel, active guest, state, Z80 stack |
| `050000-05FFFF` | Three guest backing pages and DESKFX backing page |
| `060000-077FFF` | Private guest RAM, two 16 KiB pages per guest |
| `078000-07FFFF` | Cached network backend images |

See `page_addresses` in `kernel/agon/system_entry.s` and the private-RAM
contract in `lib/gb/gbagon.h`. The snapshot covers this whole 256 KiB range;
relocated GEOBENCH builds are not supported by this format.

The core has three operations:

- `ag_session_save`: write a new empty temporary file, finish with a completion
  record, then read back and validate the entire image.
- `ag_session_check`: validate without modifying any guest RAM.
- `ag_session_restore`: validate the complete image first, then recheck and copy
  each block. A second-pass I/O failure may leave partial RAM; it MUST NOT lead
  to resuming GEOBENCH. A successful return only means RAM was copied, not that
  CPU context or hardware is ready to resume.

The supervisor must exclusively own the file and freeze memory writers during
save/restore. The MOS adapter must close/sync, reopen and validate the temporary
file before publishing it. The caller must not launch a child on any failure.
Never overwrite the last committed checkpoint while creating its replacement.

### Experimental File Format

All integers are little-endian. Format 1 is a CPU-memory image only, not a
bootable/resumable session on its own. Do not autoload it during MOS startup.

| Offset | Bytes | Value |
| --- | --- | --- |
| 0 | 8 | `GBSNAP1` followed by NUL |
| 8 | 4 | Version byte 1, three zero bytes |
| 12 | 4 | Physical base `040000` |
| 16 | 4 | Memory length `040000` |
| 20 | 4 | Block length 1024 |
| 24 | 16 | Exact-build compatibility tag, supplied by caller |
| 40 | 20 | Reserved, all zero |
| 60 | 4 | CRC-32/ISO-HDLC over header bytes 0-59 |
| 64 | 256 x 1028 | 1024 data bytes, then CRC-32(data) XOR record's file offset |
| 263232 | 12 | `GBDONE1` plus NUL, followed by the header CRC |

Total size is exactly 263244 bytes. Address ranges and sizes are constants,
not instructions accepted from a file. CRCs detect accidental corruption,
including reordered records; they are not authentication. The compatibility
tag must identify the kernel AND its modules, not just a release version.
Tag generation will be added with the supervisor build.

## Resident I/O Diagnostic

`make agon-session-diag` builds `build/agon/session/SUPTEST.BIN` and
`CLOBBER.BIN`, plus the placement-check helper `GUARD.BIN`. These are
destructive diagnostics, deliberately NOT copied to
the shipping QA card. Run them only through `make test-agon-session-mos`,
which creates its own disposable card. Do not run them over a live desktop.

The diagnostic is a Z80-mode moslet at `B0000`, with code below `B6000`,
workspace at `B6000` and a private short stack below `B7F00`. The build rejects
code/data overlap and data encroaching on the reserved stack region. All
memory-copy addresses and disk offsets retain their full physical width.
It uses the same checkpoint core as the host tests, not a second implementation.
Startup refuses execution unless MOS has loaded it in segment B; the emulator
harness first tries a copy at `50000` and checks MOS error 21 for this refusal.

The test fills `40000..7FFFF` with an address-dependent pattern, verifies it,
saves a new checkpoint, closes/reopens it and validates it again. It then
loads a real ADL child at `40000`. The child moves its tiny destructive routine
to `80000`, overwrites the entire saved range (including its original code)
with `A5`, and returns to the resident supervisor. The supervisor checks the
overwrite, restores the checkpoint and compares every byte with the original
pattern. A subsequent command in the test card's autoexec proves normal return
to MOS. Autoexec does NOT perform restoration or restart GEOBENCH.

The Python harness independently checks the file size, header/footer, all
block checksums and all saved bytes. `AGON_SESSION_FAT=1` uses a real FAT16
image through MOS FatFS instead of Fab's host-folder filesystem. Set
`AGON_FIRMWARE=console8` to exercise Fab's MOS 2.x firmware. As with other Fab
tests, use `AGON_TEST_HOST=distrobox-host-exec` when running inside distrobox.
Failures retain a private card, emulator log and screenshot under
`build/agon/session/failed-card-*`.

Two calling-convention details matter:

- MOS `load` replaces the destination's high byte with MB for Z80 callers.
  The child bridge enters ADL with MB zero for load/run, restoring MB before
  returning to C. Otherwise it would load the child over the supervisor.
- A short `LD DE,(nn)` clears DEU. The physical buffer address is constructed
  with individual byte loads after setting DEU, preserving the B segment.

The adapter never replaces an existing checkpoint. It rejects short transfers,
invalid memory ranges and oversized offsets. MOS `fclose` reports the number
of remaining handles, not a FatFS error; close/reopen/readback verification is
therefore mandatory before declaring a checkpoint durable. The diagnostic has
no hardware callbacks or guest file handles to suspend. Its fixed tag describes
only the diagnostic, not a GEOBENCH build.
The scalar C checksum and multiple validation passes are not performance-tuned;
this milestone proves correctness, not interactive suspend/resume latency.

## Live Handoff Experiment

`make agon-session-live` stages `build/agon-session-card`, with a `SUPLIVE`
moslet that boots a test GEOBENCH directly. The ordinary shipping build does
not include the handoff shortcut. In the test build only, Ctrl-Y at the
workspace input boundary suspends open windows between callbacks, clears the
keyboard vector and stops workers, then enters the supervisor on its private
stack. It saves RAM, runs the fixed test `CLOBBER.BIN`, restores RAM and
returns through the original workspace call stack. It does not restart the
desktop or reopen the document. The keyboard callback is reinstalled on return.
The live card stages one of two children under the child name, chosen by
`AGON_SESSION_CHILD` (default `SCREEN`):

- `SCREEN.BIN` overwrites RAM, resets the text viewport and clears the
  framebuffer to black, leaving the mode and VDP buffers intact.
- `VDP.BIN` does what Steady Eddy's start does: it clears every VDP buffer
  (`VDU 23,0,&A0,65535;2`), selects mode 3 (640x240, 64 colours, used by
  neither desktop resolution), shows the text cursor and clears the screen,
  then overwrites RAM. Against the earlier resume it left a plain blue
  screen: the colours came back, every bitmap did not.

Before the child, the supervisor puts the VDP back as GEOBENCH's own exit
leaves it (`boot.asm`'s cleanup): sprites reset, MOS's mouse cursor, mouse
off, logical coordinates, MOS's mode (read before the desktop starts) and the
text cursor. A child then sees the VDP as from MOS's prompt.

The standalone MOS diagnostic retains its RAM-only child.

On resume, `kernel/agon/session_resume.c` (test build only, in DROP) rebuilds
the display as a resolution switch does, but for the same mode: the screen
mode, logo, pointer image, Files' glyph and icon caches, theme assets, desktop
and the complete top bar, with no window layers. The old save-unders are not
plotted. Before that it closes every MOS file (`fclose(0)`): the child's, and
any a guest kept open, whose numbers may since have been reused. It then
sends each guest, in stacking order, key 250 ("your VDP objects and open
files are gone") and recreates its save-under and paint. Unlike
`workspace.c`'s `rebuild(1)` it keeps every window's rectangle and maximize
state, the pointer position, the bar owner and typing focus. The helper also
resets the idle-time baseline: time spent in the child must not start a
screensaver immediately on return. Only the session build exports the
`workspace.c` helpers it reuses; the shipping kernel is byte-identical.

Guests that own VDP objects or keep a file open must handle key 250. Files
drops its opaque icon pens. The Viewer forgets its old handle without closing
it, reopens its picture by path, keeping zoom and scroll, and builds its
bitmap at once on the next draw: a window under others gets no frame ticks, and those above
capture it as their background. Browser, ICONED, Mahjong, Picview and Telnet
do not yet (see Display Resource Ownership).

The supervisor starts GEOBENCH through its own mixed-mode trampoline, not a
nested MOS RUN: MOS's internal executable trampoline is shared with the child
RUN. Both the supervisor and desktop short stacks, the long-stack recovery
point, and preserved index registers have explicit ownership. A failed save
returns to the untouched desktop without launching a child. A failed restore
abandons the guest stack and returns to the supervisor instead of executing
partially restored RAM.

This remains a constrained experiment, not general native-program support:

- The child may change the screen mode and clear every VDP buffer, bitmap
  and sprite, but not other VDP state: a redefined system font, keyboard
  layout, audio channels or a VDP reset. Games and BASIC are not enabled yet.
- Test with Files, Notepad and the Viewer, without active workers, audio or
  network apps. Other guests with VDP objects are not refused yet by the
  test hook; do not suspend them. Suspending arbitrary MOS handles and
  restoring devices is still outstanding.
- Resume does not yet detect a failed rebuild. If `/PICS/LOGO.PIC` cannot
  be read, the video change keeps the child's display and shows its error.
- Start the experimental card through `suplive`. Its Ctrl-Y handoff requires
  the resident supervisor; do not invoke it after launching GEOBENCH directly.
- One suspended session per card: each Ctrl-Y deletes the previous
  `LIVE.TMP` and `LIVE.RUN`, then creates them again (CREATE_NEW).
- Recovery after a reset needs the card's `autoexec.txt` to run
  `suplive resume` (see Reset Recovery).
- The checkpoint's own tag is test-only. The commit record's tag covers
  `SUPLIVE.BIN` and `GEOBENCH.BIN`, not the guests' `.APP` files or the
  modules: replacing one of those between suspend and resume goes unnoticed.

### Reset Recovery

Many MOS games quit by resetting the Agon (Steady Eddy's Esc does), so they
never return to the supervisor. The live card brings the old session back at
MOS start-up instead.

The resident supervisor holds two things only in RAM: the desktop's short
stack pointer, and the "slice", GEOBENCH's frames on MOS's long stack
between its Ctrl-Y call and the supervisor's own entry. Before the child
runs, they go into a 128-byte commit record, `/LIVE.RUN`:

| Offset | Contents |
| --- | --- |
| 0 | `GBRESUM1` |
| 8 | Build tag: `GBLV`, CRC-32 of `/mos/SUPLIVE.BIN`, CRC-32 of `/GEOBENCH.BIN`, version 2 |
| 24 | CRC-32 of the checkpoint header, pairing the record with that `LIVE.TMP` |
| 28 | Short stack pointer (3 bytes) |
| 32 | Slice length, at most 64 (a longer slice refuses the launch) |
| 36 | Slice |
| 124 | CRC-32 of bytes 0..123 |

On Ctrl-Y the supervisor puts the VDP back in MOS's mode and prints
"GEOBENCH: saving the desktop...", deletes any old `LIVE.RUN` and
`LIVE.TMP`, saves and checks the checkpoint, then writes the record and reads
it back. Only a matching readback lets the child start; anything else is
failure stage 7, with the desktop resumed untouched. A child that returns is
restored as before, then `LIVE.RUN` is deleted and `LIVE.OK` reads
`restored`.

After a reset, MOS runs `autoexec.txt`. Its line `suplive resume` starts the
supervisor in recovery mode:

- No record: it prints nothing and returns to MOS's prompt.
- A valid record: it asks "GEOBENCH: a desktop was suspended for a program
  that reset the Agon. Resume it? (Y/N)". N or Esc deletes both files and
  returns to MOS's prompt.
- Y deletes `LIVE.RUN` first, so a crash during the restore cannot repeat at
  every boot, then restores RAM from `LIVE.TMP` and writes `LIVE.OK`
  `resumed.`. It rebuilds the slice under a new supervisor entry, and
  returns into the desktop exactly as a child's return does.
  `session_resume.c` then rebuilds the display.
- A record from another build (either file changed), a damaged record, or
  one whose checkpoint is missing or different, is reported; both files are
  deleted and MOS's prompt returns. So does a restore that fails here.

A child that returns but whose restore then fails (stages 4 and 5) abandons
the desktop and keeps the record, so `suplive resume` can still try it.

Plain `suplive` ignores a record and starts a new desktop; the next Ctrl-Y
replaces the old session. The eZ80 reset does not reset the VDP, so the
display is rebuilt as for a child that changed the mode and cleared every
buffer; the same limits on other VDP state apply.

The resumed desktop quits through the new supervisor entry. After a reset
MOS does not reset SPS: the program's value stays, so MOS's return address
for `suplive resume` can land inside the supervisor's own stack. The
supervisor keeps that word in a variable and puts it back just before its
final `RET.LIS`; on the stack, its own calls overwrote it and quitting the
resumed desktop jumped to `0000`.

`make test-agon-session-live` extends the existing Notepad emulator acceptance
test. It opens a Viewer on `LOGO.PIC`, crops its picture once streamed, then
raises Files over it and opens an unsaved Notepad on top. It pauses with the
three open, checks the checkpoint contains all three windows and the unsaved
bytes while the on-disk document remains unchanged, resumes, checks
text/title/geometry, types at the restored caret, compares the whole screen
outside Notepad with its pre-suspension pixels, and completes the existing
cancel/save/exit checks. Closing Files then shows the Viewer, never raised
since the resume, with exactly the cropped picture; zooming in and out
streams it again from the reopened file to the same pixels. All of this runs
at both resolutions. It also requires observing the black framebuffer during
restoration, so an unchanged old display cannot make the redraw test pass
accidentally. `make test-agon-session-live AGON_SESSION_CHILD=VDP` runs it
against the mode- and buffer-clearing child.
Host lifecycle tests exercise failed create/save/reopen/check, child errors,
missing overwrite and failed restore; only a verified restore permits resume
after a child has run.

## Remaining Integration

### Display Resource Ownership

Rebuilt by `session_resume.c` after a mode- and buffer-clearing child:

- `boot.asm`: mode setup, logo bitmap `4742`, pointer bitmap `4744` and
  sprite (`input_init`), through `change_video`, which also resets the
  pointer; the resume puts the pointer back and replots it.
- `window.c`: the `46xx` save-unders. The video change starts with no layers
  (`win_init`); the stale ones are never plotted, and each window's is
  captured again in stacking order.
- `effects.c`: theme bitmaps `4bxx`, backdrop, wallpaper, font and custom
  pointer, reloaded from the card (`FX_ASSETS`).
- `icons.c` (the Files module): glyph and icon caches, released and
  reinitialised by `change_video`; each Files window drops its icon pens on
  key 250.
- The Viewer's picture bitmap `47xx`: reopened and rebuilt on key 250.
- `system.c`'s top bar and `workspace.c`'s menu titles and footer.

Not rebuilt yet, so guests that own these must be refused before a launch:

- Browser's images (`4751`...), ICONED's document bitmaps, Mahjong's tiles,
  Picview's preview and anything Telnet keeps in the VDP.
- Saver and modal captures. General launch must occur only after modal
  callbacks have unwound, not with a live modal capture to restore.
- Audio channels, a redefined system font or keyboard layout, and any other
  VDP state a child changes beyond mode, buffers, bitmaps and sprites.

### BBC BASIC Launch Contract

`.BBC` programs are a required follow-on, using the same suspended desktop,
not a second reboot-based launcher. The supervisor must launch a compatible
BBC BASIC interpreter at its normal program address and pass the selected
file as the interpreter's argument, with the working directory set for the
program's accompanying files. The bundled emulator documentation
(`sdcard/docs/BBC-BASIC-for-Agon.md`) documents automatic CHAIN via
`RUN . /path/to/file.bas` and `*BYE` to leave BASIC and return to MOS.

Program `END` and interpreter exit are different: return to GEOBENCH follows
interpreter exit, not merely reaching BASIC's prompt. Check the installed
interpreter version, its argument syntax, tokenized/text program format and
RAM/HIMEM limits before enabling this association. In particular, BASIC must
not allocate over the resident supervisor at `B0000`. VDP changes and reset
exits need the same restoration/compatibility rules as native binaries.
No `.BBC` association or interpreter board test is implemented yet.

### Outstanding Work

1. Turn the live handoff experiment into a production supervisor.
   `B0000` is not protected memory: moslets and other programs can overwrite it.
   Enforce a documented child compatibility policy, preserve MOS launch context
   and add transactional publication of checkpoints. The diagnostic's child
   path is fixed; it does not yet accept arbitrary Files requests.
2. Defer Files' launch request until callbacks unwind. Stop workers and device
   callbacks, record the active window state, and save explicit resume context
   in the checkpointed segment. Do not call the existing destructive `leave`
   path. The live test exercises the resume trampoline, but device quiescence,
   persistent resume context and exact build tag are not complete.
3. Inventory and reconstruct VDP resources: palette, font, pointer, icons,
   window buffers, guest-owned bitmaps and audio. Existing saver capture buffers
   live in VDP memory and cannot be assumed to survive an arbitrary game.
4. Reopen files/directories by path and position, not stale MOS handles. Handle
   changed files/media and document explicit disconnect/reconnect behaviour
   for network guests. Never restore MOS's heap, stack or internal file tables
   wholesale from a desktop checkpoint.
5. Add normal-return child execution and error handling. Only offer launch with
   open windows after CPU, resource and resume tests pass together.
6. Reset-on-exit: start-up recovery works on the live card (Reset
   Recovery). Still open: a board test, installing the `autoexec.txt` line
   without replacing a user's own, and a build tag that also covers the
   guests and modules. Do not scan-and-patch arbitrary reset bytes.

## Verification

`make test-agon-session` runs the real C core against bounded file/RAM adapters:
full memory round-trip, wrong build, malformed metadata, corruption in every
block, swapped blocks, truncated and oversized files, save/readback failures,
memory-copy failures and second-pass restore failures. It is included in
`make check`. Adapter host tests additionally cover full-width offsets, stale
versus reopened file sizes, short transfers, failed seek/open/stat, exclusive
file ownership, read-only handles and out-of-range memory copies. The separate
Fab diagnostic exercises the actual SDCC/assembly code and MOS APIs. Hardware
testing is still pending; constrained live desktop resume now passes in Fab.

Verified during this milestone:

- `make check`, including checkpoint and adapter host tests: passed.
- Fab MOS 3.0.2 with a folder-backed card: full destructive-child round-trip,
  independent file validation and normal MOS return passed. The final rerun
  also checked refusal of a copy loaded at `50000`.
- Fab Console8 MOS 2.3.3 with a FAT16 image: full destructive-child round-trip,
  independent file validation and normal MOS return passed.
- The diagnostic links to 3919 bytes of code and 2638 bytes of static data,
  within its reserved regions. This is not the eventual full supervisor size.
- The live supervisor test passed at 320x240 and 640x480: Files and unsaved
  Notepad survived the native child's RAM overwrite without restarting the
  desktop. Typing at the restored caret, cancelling the save dialog, saving
  the exact expected document and exiting normally back to MOS all passed.
- The stronger framebuffer-erasing child also passed the full sequence at
  both resolutions. The harness observed a black frame, then compared the
  surrounding desktop against its pre-suspension pixels and checked the
  restored window, caret, unsaved text, subsequent editing and saved file.
  This caught the need to reset the idle baseline and restore text colours;
  neither the screensaver nor a black footer is accepted as a successful
  resume. The child uses explicit RST.LIL for MOS VDU calls.
- Compiling `system.c` without `AGON_SESSION_TEST` produces a byte-identical
  object to the existing shipping build.
- The live supervisor links to 3542 bytes of code and 1616 bytes of static
  data (5539 and 2466 with reset recovery). With the display rebuild, the experimental kernel is 32640 bytes;
  its workspace DROP section uses 998 of 1024 bytes. Shipping builds do not
  enable the test handoff, and the shipping `GEOBENCH.BIN` is byte-identical
  to the one built before `session_resume.c`.
- With the mode- and buffer-clearing child (`AGON_SESSION_CHILD=VDP`), the
  resume that only repainted (theme assets, bar, desktop, windows) failed at
  320x240: a plain blue screen with no window title. With `session_resume.c`
  the full sequence passed at both resolutions, and the framebuffer-only
  child still passed with it.
- The acceptance with a Viewer on `LOGO.PIC` under Files and Notepad then
  passed at both resolutions with the VDP child: the picture was the same
  pixels after the resume, before the Viewer was raised again, and again after
  zooming in and out. Run against the previous `VIEWER.APP`, the same test
  failed at 320x240: the only change outside Notepad was the strip of the
  Viewer's picture below Files, now blank. `make test-agon-viewer` and
  `make test-agon-notepad` passed with the new Viewer.
- Host lifecycle failure tests and Python syntax checks passed.
- An additional ASan/UBSan host build was unavailable: the installed compiler
  could not link the required runtime libraries. Normal host tests passed.

- Steady Eddy (`AGON_SESSION_GAME=path`, Fab only) runs from the live
  desktop: the checkpoint is saved (50 s), the game reaches its title and
  plays, and Esc resets the Agon to MOS's prompt as the game always does.
  With reset recovery, Y at the prompt brings back that desktop (see below).
  This needs a fixed VDP, `AGON_VDP` set to
  `build/fabvdp/vdp_fixed.so` (`make build/fabvdp/vdp_fixed.so`, from
  `tools/fab_vdp_init.patch`).
- With stock Fab 1.2.6 the game stops at "Loading the Magic...". That is a
  Fab bug, not the supervisor's: in Fab, `VGABaseController::begin()` has
  `init()` compiled out, so a display controller created when a mode change
  alters the colour depth keeps whatever its heap memory held. The game's
  MODE 8 (64 colours) got one whose `m_taskProcessingPrimitives` read 224,
  so its next `VDU 23,27,7` (activate sprites) spun forever in
  `suspendBackgroundPrimitiveExecution()`, and MOS then waited on CTS while
  sending the game's next bytes (an audio sample). From MOS's prompt that
  memory happened to be clean; after the desktop had allocated and freed
  its bitmaps it was not. Upstream `userspace-vdp-gl` main still has this.
  GEOBENCH's own resume activates its pointer sprite after a mode change
  too, so on stock Fab a resume can hang the same way; the board's VDP runs
  `init()`, so it should not be affected there (not yet board-tested).
  A watchdog VDP that signalled the stuck thread for its stack found this.

- Reset recovery, Fab with the fixed VDP: `AGON_SESSION_RESET=1` with the
  `RESET` child (`make agon-session-live AGON_SESSION_CHILD=RESET`) passed
  the full acceptance at both resolutions. MOS boots, autoexec's
  `suplive resume` asks, the test answers Y, and the resumed desktop passes
  every check a returning child's does, ending at a clean MOS prompt.
  Steady Eddy as the child passed the same sequence at 320x240 after its own
  Esc reset. The normal-return `VDP` child still passed at both resolutions.
  Quitting to MOS was also checked by a MOS `save` typed afterwards, with
  `suplive resume` from autoexec and typed by hand.
- Before the SPS fix, quitting a resumed desktop jumped to `0000`; MOS
  rebooted and drew its banner. The harness's prompt check accepted that,
  so session passes now also require the prompt without the banner; the old
  screen fails that check.
- Host tests cover the record lifecycle: a verified record before every
  child, none after a save failure, stale-file cleanup, the slice limit,
  missing build files, Y/N/Esc, no record, another `GEOBENCH.BIN`, a damaged
  record, an unpaired checkpoint and a failed restore at start-up.

Still to cover: the board, repeated launches in one session, a second Ctrl-Y
in a resumed session, load/save failures, a failed display rebuild, and a
reset or power loss during the save or the restore.
