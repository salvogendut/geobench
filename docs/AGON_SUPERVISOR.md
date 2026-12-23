# Agon Session Supervisor

For continuation order, commands and known pitfalls, read
[the AI handover](AGON_SUPERVISOR_HANDOVER.md).

Development branch: `feat/agon-session-supervisor`, based on
`feat/agon-native-bin`. This is not yet a replacement launcher or a board-test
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
The live card now stages `SCREEN.BIN` under the child name: in addition to
overwriting RAM it resets the text viewport and clears the framebuffer to
black. The standalone MOS diagnostic retains its RAM-only child.
On resume, a test-only system helper rebuilds theme assets and the complete
top bar, restores text colours and clears the margins, then requests the
workspace redraw the desktop and recreate window save-unders in stacking
order. This does not reset typing focus. The helper
also resets the idle-time baseline: time spent in the child must not start a
screensaver immediately on return.

The supervisor starts GEOBENCH through its own mixed-mode trampoline, not a
nested MOS RUN: MOS's internal executable trampoline is shared with the child
RUN. Both the supervisor and desktop short stacks, the long-stack recovery
point, and preserved index registers have explicit ownership. A failed save
returns to the untouched desktop without launching a child. A failed restore
abandons the guest stack and returns to the supervisor instead of executing
partially restored RAM.

This remains a constrained experiment, not general native-program support:

- The child may erase the framebuffer, but must retain the screen mode,
  palette, VDP buffers and other external resources. Games and BASIC are not
  enabled yet. Repainting is not equivalent to restoring arbitrary VDP state.
- Test with Files and Notepad, without active workers, audio or network apps.
  Suspending arbitrary MOS handles and restoring devices is still outstanding.
- Start the experimental card through `suplive`. Its Ctrl-Y handoff requires
  the resident supervisor; do not invoke it after launching GEOBENCH directly.
- One checkpoint per supervisor invocation; `LIVE.TMP` is CREATE_NEW, never
  overwritten. The test removes its own previous checkpoint before each run.
- Resume context is resident, not persisted in the checkpoint. Reset recovery
  and startup recovery remain unsupported.
- The checkpoint tag is test-only; an exact release/module build tag and
  transactional publication are still required for production.

`make test-agon-session-live` extends the existing Notepad emulator acceptance
test. It pauses with Files and an unsaved Notepad open, checks the checkpoint
contains both windows and unsaved bytes while the on-disk document remains
unchanged, resumes, checks text/title/geometry, types at the restored caret,
and completes the existing cancel/save/exit checks at both resolutions.
It also requires observing the black framebuffer during restoration, so an
unchanged old display cannot make the redraw test pass accidentally.
Host lifecycle tests exercise failed create/save/reopen/check, child errors,
missing overwrite and failed restore; only a verified restore permits resume
after a child has run.

## Remaining Integration

### Display Resource Ownership

- `system.c` owns the top bar; `workspace.c` rebuilds guests in stacking order.
  The resume helper reuses their renderers without reinitializing guest state
  or keyboard focus. Settings' deferred refresh path is not a resume API.
- `window.c` owns the `46xx` save-under bitmaps. These must be discarded and
  recaptured after a destructive child, not trusted as a desktop checkpoint.
- `effects.c` can reload theme assets, font, backdrop, wallpaper and pointer
  from the card. `boot.asm` separately owns the logo and mode setup.
- Files has glyph/icon caches; other guests also own VDP objects, including
  Browser's image and Viewer's bitmap. Their RAM cache flags must be invalidated
  or their assets recreated before redraw after buffers are destroyed.
- Saver/modal captures also reside in the VDP. General launch must occur only
  after modal callbacks have unwound, not with a live modal capture to restore.

The framebuffer-only experiment deliberately preserves these objects. A
mode-changing/buffer-clearing child is the next stronger acceptance case.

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
6. Handle reset-on-exit separately. The existing Steady Eddy test deliberately
   exercises a reset, not a RET. A resident user-space supervisor alone cannot
   guarantee interception. Recovery after MOS boot must validate a committed
   session and reconstruct external resources; alternatively a verified game
   adaptation can return normally. Do not scan-and-patch arbitrary reset bytes.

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
- The live supervisor links to 3464 bytes of code and 1614 bytes of static
  data. With the framebuffer-refresh hook, the experimental kernel is 32480
  bytes; its workspace DROP section uses 838 of 1024 bytes. Shipping builds
  do not enable the test handoff.
- Host lifecycle failure tests and Python syntax checks passed.
- An additional ASan/UBSan host build was unavailable: the installed compiler
  could not link the required runtime libraries. Normal host tests passed.

End-to-end acceptance will use Files, an edited unsaved Notepad and Viewer open
together; run a child that overwrites the desktop's old memory, return, and
verify the same windows, document bytes, caret, focus and pictures. Repeat at
both resolutions, with repeated launches and with load/save failures. Test
reset recovery independently from normal-return execution.
