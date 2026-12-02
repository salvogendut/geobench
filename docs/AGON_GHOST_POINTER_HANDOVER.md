# Agon handover: ghost pointers after desktop actions

Tracked in #511. Work on `fix/agon-ghost-pointer-on-actions`, based on `port/agonlight2`
at `b347351`. Target the Agon port only. Leave unrelated PCW networking
and MSX card changes in the working tree alone.

**Reported on the physical AgonLight2:** double-clicking or running actions
can leave several red/white pointers visible at once. The photo shows Files
open at `SD:/GBENCH`, ICONED.APP selected, and arrow shapes on the scrollbar,
in the tile area and on the otherwise empty desktop below. It does not show
which pointer was live or when the copies first appeared. ICONED is a useful
test case, not an established cause. The acceptance criterion is one moving
pointer with the original pixels restored at every position it leaves.

## 1. Find the first action that leaves a copy

Use a spare card with a solid backdrop. Record resolution, cursor theme,
input method and MOS/VDP firmware versions. On both Fab and the board:

1. Move the pointer across three distinct empty desktop spots without clicking.
   Park it somewhere else. Use those spots as clean reference patches.
2. Open Files and enter `/GBENCH`. Take a baseline with the pointer parked.
   Single-click ICONED.APP, move away and check; then double-click it, move
   away and check again. Close it and check once more. Note the *first*
   failing step. Compare pixels against the tile's own artwork, not its name.
3. Repeat with a System menu over the pointer, then with the pointer parked
   outside the region that opens or closes (use keyboard commands where
   available). Also try clicking the Files scrollbar and moving away. Record
   whether a mark appears on repaint, on moving away, or only on closing an
   overlay; note whether repainting that spot erases it.
4. Repeat the shortest failing sequence with the built-in Agon pointer and a
   custom SPR, at 320x240 and 640x480. Try keyboard arrows/Space and a PS/2
   mouse if available. A passing emulator is not a substitute for the board.

## 2. Separate capture mistakes from drawing under a live sprite

| What the baseline shows | Where to investigate first |
| --- | --- |
| Moving without clicking leaves copies | [input.asm](../kernel/agon/input.asm): keyboard and PS/2 both drive VDP sprite 0; setup suppresses the native pointer. Check sprite selection, move and refresh. If theme-dependent, trace `release_pointer` / `attach_pointer` in [effects.c](../kernel/agon/effects.c). |
| The mark reappears at its old position only after closing/moving a window or menu | [window.c](../kernel/agon/window.c): `capture` submits hide, refresh, rectangle grab, show and refresh in **one packet**. Test whether the grab includes the visible sprite. `restore` plots the bitmap then calls `win_sync` to protect its lifetime; that does not establish that sprite hiding completed before capture. |
| The mark remains when the pointer leaves a freshly painted area, without closing anything | Isolate one Files selection, scrollbar repaint or guest paint in [workspace.c](../kernel/agon/workspace.c). Test whether drawing under the stationary sprite changes what is restored when it moves. Guest cursor hide/show calls are stubs in [runtime.asm](../kernel/agon/runtime.asm); don't change the guest ABI on suspicion. |

Run **one diagnostic change at a time**. For capture, separate hide/refresh,
grab and show/refresh, testing a bounded completion check between stages.
For painting, temporarily hide the sprite only around the single implicated
paint/restore. Repeat the same baseline after each change. The existing
[pixel fence](../kernel/agon/system_entry.s) is a candidate to test, not a
proven sprite-refresh barrier. A mark outside a saved rectangle cannot be
explained by restoring that rectangle alone.

## 3. Fix and verify

- Fix the narrowest confirmed path. Keep the saved-region optimization: no
  full desktop repaint, fixed delays, disk reads on movement or hiding the
  cursor for the duration of a launch. Balance any hide/show on nested and
  timeout paths. Check the Agon link maps before growing resident modules.
- Extend [test_agon_window.c](../tools/test_agon_window.c) if capture/restore
  is implicated. Its mock currently expects a combined capture packet and
  tests bitmap lifetime, not cursor pixels. Test the observed failure, not
  just the packet shape; retain the queued-plot lifetime check.
- Add a Fab regression using [the Agon harness](../tools/test_agon_boot.py).
  Park the live pointer on a known patch after each action and compare the old
  positions against a clean screen in the same UI state. Exclude only the
  live cursor and changing clock, not the places where ghosts were seen.
- Run the focused host test and existing Fab regressions from the repo root:

  ```sh
  make build/agon/test_window && build/agon/test_window
  distrobox enter my-distrobox -- make test-agon-guests test-agon-iconed test-agon-effects test-agon-vga AGON_TEST_HOST=distrobox-host-exec
  ```

- On the board, repeat the failing sequence ten times; include opening and
  dismissing a nested menu/dialog, dragging a window, changing cursor theme
  and waking the saver. Check that the pointer neither disappears nor lags
  and that closing a window restores its contents correctly underneath.
  Hand back the shortest repro, what failed before/passes after, firmware
  details, and the exact rebuilt card path. Mark hardware verification
  pending until the reporter confirms it.

## Status (2026-12-02)

**Cause, reproduced with the board's drawing order; the board check is
pending.** `capture` sent hide, refresh, grab, show and refresh in one packet.
The VDP changes the sprite's visible flag as soon as it reads 23,27,12 or 11.
On the ESP32, vdp-gl queues the refresh and the grab and runs them at the next
frame. By then the pointer was visible again, so the refresh redrew it and the
grab copied it into the save-under. Closing or dragging the window painted
that copy back where the pointer had been when the window opened, typically on
the tile that was double-clicked. A menu opened from the bar left the lower
half of the arrow below the bar. Stock Fab runs each primitive as soon as it
is read, so it never showed the copy.

**Fix:** `capture` sends hide and refresh, then waits on the existing pixel
query before the grab, show and refresh. The query runs the VDP's queue
before it replies (`waitPlotCompletion`); the grab is then queued ahead of
the next refresh, so it can't include the pointer. Show is sent on the
timeout path too. The window code grows 13 bytes, from 1382 to 1395 of
1792. Moving the pointer and drawing under it were already safe: vdp-gl hides
sprites before each drawing primitive. The saver's screen grab already waited
between hide and grab, and every other `23,27,&21` defines a bitmap from a
buffer, not from the screen.

**Tests:**
- `test_window` models the board's order: hide and show act at once, while
  refresh, grab and plot wait for `win_sync`. It also checks Fab's order, and
  it fails on the old `capture`.
- `make test-agon-pointer` builds Fab's VDP with
  [the deferred-primitive patch](../tools/fab_deferred_vdp.patch) from
  `FAB_SRC` (default `~/Dev/fab-agon-emulator`, version 1.2.6). It runs at
  320x240 with POINTER.SPR and at 640x480 with the built-in pointer. Each
  action returns to an earlier state and is compared with it, whole screen,
  excluding the clock:
  - ICONED opened over the pointer and closed;
  - the File menu over the pointer;
  - scrolling down and up;
  - a drag away and back;
  - an early move-off during launch;
  - closing Files;
  - the saver.
  The old kernel fails at the first ICONED close.

**Board check:** repeat the steps from section 1 on the card in
`QA/AGON/CARD` (or `build/agon-vga-sd` with `GBVGA.BIN`). In particular,
double-click ICONED.APP, close it and move away; also open a menu from the bar
and dismiss it. Record the MOS and VDP versions. This fix assumes the board's
VDP drains its queue for a pixel query, as console8 2.16 does. Window close
and drag already relied on that.
