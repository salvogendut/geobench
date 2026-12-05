"""Ghost pointers (#511): run inside the Fab harness (make test-agon-pointer),
on its disposable card only.

Every action below returns GEOBENCH to an earlier state. The pointer is then
parked on the same spot as for that state's reference and the whole screen is
compared, so a pointer copy left anywhere fails, whole or partial. Only the
clock is excluded. Stock Fab draws each VDP primitive at once and can't show
#511; the make target loads a VDP that queues them for the next frame, as the
board does. Coordinates are native pixels in either mode."""
from functools import reduce
from operator import xor
from pathlib import Path
import os
import time
from PIL import Image, ImageChops

TILE = (152, 88)        # ICONED.APP in /GBENCH
TITLE = (152, 20)       # the Files title bar
DRAG = 3                # drag steps of 8 px


def config(vga, cursor):
    """Launcher defaults, with the resolution and pointer theme to test."""
    s = bytes((0, 3, 2 if vga else 0, 0, 0, 0, 0, 0, cursor, 0, 0,
               4, 15, 0, 9, 64, 4, 15, 2, 120, 0, 2, 10))
    return b"GBA2" + s + bytes([reduce(xor, s, 0xa5)])


def exercise(sd, launch, key, run, screen, wait, matches, font, double_click, move):
    from agon_effects_smoke import exit_to_mos
    cfg = sd / "GBENCH/AGON.CFG"
    for vga, cursor, name in ((False, 1, "320x240, Pointer SPR"),
                              (True, 0, "640x480, built-in pointer")):
        cfg.write_bytes(config(vga, cursor))
        w, h = (640, 480) if vga else (320, 240)
        rest = (600, 440) if vga else (296, 224)
        pos = [16, 16]

        def has(s, x, y, text, selected=False):
            im = s.resize((w, h), Image.Resampling.NEAREST)
            return matches(im.crop((x, y, x + 320, y + 240)), font, 0, 0, text, selected)

        def word(x, y, text, selected=False):
            return wait(lambda s: has(s, x, y, text, selected),
                        f"{name}: missing {text!r} at {x},{y}", 20)

        def home():
            """Clamp at the top-left: GEOBENCH can miss an arrow tap while
            it loads an app, and the tracked position would drift."""
            move("Left", pos[0] // 8 + 3)
            move("Up", pos[1] // 8 + 3)
            pos[0] = pos[1] = 0

        def point(x, y):
            home()
            for i, v in enumerate((x, y)):
                k = ("Right", "Down")[i]
                if v // 8:
                    move(k, v // 8)
                if v % 8:
                    run("xdotool", "key", "--repeat", str(v % 8), "--delay", "60", k)
                pos[i] = v

        def drag(steps):
            run("xdotool", "keydown", "space")
            time.sleep(.15)
            try:
                move("Right" if steps > 0 else "Left", abs(steps))
                move("Down" if steps > 0 else "Up", abs(steps))
            finally:
                run("xdotool", "keyup", "space")
            pos[0] += 8 * steps
            pos[1] += 8 * steps

        def difference(ref, s):
            d = ImageChops.difference(ref, s)
            sx, sy = s.width / w, s.height / h
            d.paste((0, 0, 0), (int((w - 52) * sx), 0, int((w - 4) * sx), int(8 * sy)))
            box = d.getbbox()
            return box and (int(box[0] / sx), int(box[1] / sy), int(box[2] / sx), int(box[3] / sy))

        def reference():
            """The settled screen with the pointer parked on the rest spot."""
            point(*rest)
            time.sleep(.8)
            ref = screen()
            wait(lambda s: difference(ref, s) is None, f"{name}: screen not settled")
            return screen()

        def same(ref, what):
            point(*rest)
            try:
                wait(lambda s: difference(ref, s) is None, what, 8)
            except AssertionError:
                actual = screen()
                capture = os.environ.get("AGON_CAPTURE_DIR")
                if capture:
                    Path(capture).mkdir(parents=True, exist_ok=True)
                    ref.save(Path(capture, "expected.png"))
                    actual.save(Path(capture, "actual.png"))
                raise AssertionError(f"{name}: {what} left pixels changed at "
                                     f"{difference(ref, actual)}") from None

        launch()
        word(40, 0, "System")
        desk = reference()
        for x, y in ((160, 120), (240, 200), (80, 200)):
            point(x, y)
        same(desk, "moving the pointer over the desktop")

        key("f")
        word(36, 19, "SD:", True)
        point(64, 40)
        double_click()
        word(36, 19, "SD:/GBENCH", True)
        point(*TILE)
        key("space")
        files = reference()

        # The reported case: launch over the tile, close, move away.
        point(*TILE)
        double_click()
        word(12, 17, "UNTITLED", True)
        key("Escape")
        word(36, 19, "SD:/GBENCH", True)
        same(files, "ICONED opened over the pointer and closed")

        point(48, 0)
        key("space")
        word(44, 22, "New folder")
        key("Escape")
        same(files, "File menu opened over the pointer and dismissed")

        point(40, 176)
        key("space")
        word(36, 19, "SD:/GBENCH", True)
        point(40, 32)
        key("space")
        same(files, "Files scrolled down and up")

        point(*TITLE)
        drag(DRAG)
        word(36 + 8 * DRAG, 19 + 8 * DRAG, "SD:/GBENCH", True)
        point(TITLE[0] + 8 * DRAG, TITLE[1] + 8 * DRAG)
        drag(-DRAG)
        word(36, 19, "SD:/GBENCH", True)
        same(files, "Files dragged away and back")

        # Move off while the window is still being saved and drawn.
        point(*TILE)
        double_click()
        point(rest[0] - 48, rest[1] - 24)
        word(12, 17, "UNTITLED", True)
        key("Escape")
        word(36, 19, "SD:/GBENCH", True)
        same(files, "ICONED launched as the pointer moved off, then closed")

        key("Escape")
        word(40, 0, "System")
        same(desk, "Files closed")

        key("v")
        time.sleep(3)
        key("z")
        word(40, 0, "System")
        same(desk, "saver started and woken")

        exit_to_mos(key, wait)
        print(f"Agon pointer {name}: desktop, ICONED over the pointer, menu, "
              "scrollbar, drag, early move-off, close and saver leave no copy", flush=True)
    cfg.unlink()
