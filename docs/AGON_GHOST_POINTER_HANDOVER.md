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
