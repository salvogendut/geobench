"""Viewer windows fit the picture at 1:1 (#512), and fullscreen browses a
folder's pictures: run inside the Fab harness (make test-agon-viewer), on its
disposable card only.

Each fixture opens from Files at 320x240 and 640x480. The expected window
follows the issue: at 1:1, the picture's own size plus the Viewer's chrome,
at least the minimum window. Only a dimension that can't fit the workspace is
clamped and scrolls, and the window moves up or left only as far as it must.
The checks read the title, the close gadget, the picture's pixels at the
expected view origin (a vertical scrollbar would shift it) and whether the
horizontal scrollbar strip is drawn. Coordinates are native pixels.

Fullscreen must hide the top bar, footer and pointer and centre the picture
at 1:1 on a plain backdrop. Right and Space step forward, Left back, through
the folder's pictures only, wrapping. The card lists a folder in its own
order, so browsing is checked as a cycle, not as a fixed sequence. A picture
whose path is exactly 255 characters is in it; one a character longer is
skipped. A quick Right while a large picture loads still steps past it, and
neither that nor a held Right moves the hidden pointer. Leaving restores
everything outside the Viewer, whose window keeps its rectangle."""
from functools import reduce
from operator import xor
from struct import pack
import os
import shutil
import time
from pathlib import Path
from PIL import Image, ImageChops

CORNER = (9, 17)                 # the Viewer's registered top-left
CHROME_W, CHROME_H = 3, 33       # frame and gap columns; title, zoom row lines
MIN_W, MIN_H, SB_W = 30, 72, 3
# Pixels of GEOBENCH's built-in pointer (black 0, white 255) from its hotspot.
POINTER = ((0, 0, 0), (0, 1, 0), (1, 2, 255), (2, 2, 0), (2, 3, 255), (3, 3, 0),
           (1, 6, 255), (1, 7, 0))
# name, width, height, GBPC mode
FIXTURES = (("SMALL.PIC", 40, 20, 1), ("ODD.PIC", 113, 77, 1), ("TALL.PIC", 150, 300, 1),
            ("WIDE.PIC", 400, 60, 7), ("HUGE.PIC", 512, 512, 1))
# Fullscreen: five pictures among a text file, two folders (one named like
# a picture, one holding a picture) and a picture whose path, at 256
# characters, is too long to open; and a folder with one picture. BIG.PIC
# takes a while to load; the long name makes /VMANY/<name> 255 characters.
LONG = "F" * 244 + ".PIC"
TOO_LONG = "G" * 245 + ".PIC"
MANY = (("A.PIC", 40, 20, 1), ("C.PIC", 113, 77, 1), ("D.PIC", 60, 150, 7),
        ("BIG.PIC", 316, 236, 1), (LONG, 88, 50, 1))
ONLY = ("ONLY.PIC", 72, 40, 1)


def pen(x, y, mode):
    return (x + 3 * y + (x // 17) ^ (y // 13)) % (16 if mode == 7 else 4)


def fixture(path, w, h, mode):
    raw = bytearray(b"GBPC" + bytes((2, mode)) + pack("<HH", w, h) + bytes((1, 26, 0, 6)))
    ppb = 2 if mode == 7 else 4
    for y in range(h):
        for x in range(0, w, ppb):
            b = 0
            for i in range(ppb):
                p = pen(x + i, y, mode) if x + i < w else 0
                if mode == 1:
                    b |= (p & 1) << (7 - i) | (p >> 1) << (3 - i)
                else:
                    b = (b << (8 // ppb)) | p
            raw.append(b)
    path.write_bytes(raw)


def fitted(w, h, vga, corner=CORNER):
    """The window the issue asks for: (x, y, w, h, vertical scrollbar)."""
    right, bottom = (159, 471) if vga else (79, 231)
    wh = max(h + CHROME_H, MIN_H)
    vsb = wh > bottom - 8
    if vsb:
        wh = bottom - 8
    ww = min(max((w + 3) // 4 + CHROME_W + (SB_W if vsb else 0), MIN_W), right)
    return min(corner[0], right - ww), min(corner[1], bottom - wh), ww, wh, vsb


def config(vga):
    s = bytes((0, 3, 2 if vga else 0, 0, 0, 0, 0, 0, 0, 0, 0,
               4, 15, 0, 9, 64, 4, 15, 2, 120, 0, 2, 10))
    return b"GBA2" + s + bytes([reduce(xor, s, 0xa5)])


def exercise(sd, launch, key, run, screen, wait, matches, font, double_click, move, close_matches):
    from agon_effects_smoke import exit_to_mos
    folder = sd / "VFIT"
    folder.mkdir()
    for name, w, h, mode in FIXTURES:
        fixture(folder / name, w, h, mode)
    one, many = sd / "VONE", sd / "VMANY"
    for d in (one, many, many / "SUB", many / "PIX.PIC"):
        d.mkdir()
    fixture(one / ONLY[0], *ONLY[1:])
    (one / "NOTE.TXT").write_bytes(b"not a picture")
    for name, w, h, mode in MANY:
        fixture(many / name, w, h, mode)
    (many / "B.TXT").write_bytes(b"not a picture")
    fixture(many / "SUB/E.PIC", 32, 32, 1)
    fixture(many / TOO_LONG, 96, 40, 1)
    assert len(f"/VMANY/{LONG}") == 255 and len(f"/VMANY/{TOO_LONG}") == 256
    cfg = sd / "GBENCH/AGON.CFG"
    for vga in (False, True):
        cfg.write_bytes(config(vga))
        W, H = (640, 480) if vga else (320, 240)
        mode_name = f"{W}x{H}"
        rest = (0, H - 8)                 # the footer's left corner, no text there
        pos = [16, 16]

        def native(s):
            return s.resize((W, H), Image.Resampling.NEAREST)

        def has(s, x, y, text, selected=False, blue=False):
            return matches(native(s).crop((x, y, x + 320, y + 240)), font, 0, 0, text,
                           selected, blue)

        def word(x, y, text, selected=False, blue=False):
            return wait(lambda s: has(s, x, y, text, selected, blue),
                        f"{mode_name}: missing {text!r} at {x},{y}", 30)

        def point(x, y):
            """Clamp at the top-left first: an app launch puts the pointer
            back at (16,16), and a missed tap would make the position drift."""
            move("Left", pos[0] // 8 + 3)
            move("Up", pos[1] // 8 + 3)
            for i, v in enumerate((x, y)):
                k = ("Right", "Down")[i]
                if v // 8:
                    move(k, v // 8)
                if v % 8:
                    run("xdotool", "key", "--repeat", str(v % 8), "--delay", "60", k)
                pos[i] = v

        def pointer_at(s, x, y):
            im = native(s)
            return all(im.getpixel((x + dx, y + dy)) == (v,) * 3 for dx, dy, v in POINTER)

        def go(x, y):
            """GEOBENCH drops arrow taps while it builds a large bitmap. Move
            until the built-in pointer's own pixels show at (x, y)."""
            def there(s):
                return pointer_at(s, x, y)
            for attempt in range(5):
                point(x, y)
                try:
                    return wait(there, f"{mode_name}: pointer did not reach {x},{y}", 4)
                except AssertionError:
                    if attempt == 4:
                        raise

        def press(x, y):
            go(x, y)
            key("space")

        def park():
            go(*rest)

        def parked(check, message):
            park()
            return wait(check, message, 30)

        def cell(name):
            def find(s):
                return next(((x, y) for y in (64, 108, 152) for x in (48, 124, 200)
                             if has(s, x, y, name, blue=True)), None)
            return find(wait(find, f"{mode_name}: {name} missing from Files"))

        def centred(w, h):
            """Where fullscreen shows a picture at 1:1: x, y, width, height."""
            cols = (w + 3) // 4
            vx = (W // 4 - cols) // 2 * 4 if cols < W // 4 else 0
            vy = (H - min(h, H)) // 2
            return vx, vy, min(w, W - vx), min(h, H - vy)

        def shown(s, pictures):
            """The picture fullscreen shows at 1:1, centred, with only the
            backdrop around it: no top bar, footer, pointer or window."""
            im = native(s)
            back = im.getpixel((0, 0))
            for name, w, h, mode in pictures:
                vx, vy, dw, dh = centred(w, h)
                plain = Image.new("RGB", (W, H), back)
                plain.paste(im.crop((vx, vy, vx + dw, vy + dh)), (vx, vy))
                if (ImageChops.difference(im, plain).getbbox() is None and
                        picture(s, vx, vy, dw, dh, w, mode)):
                    return name
            return None

        def full(pictures, message, after=None):
            """Wait for fullscreen to show a picture other than after."""
            def check(s):
                name = shown(s, pictures)
                return name if name != after else None
            return shown(wait(check, f"{mode_name}: {message}", 30), pictures)

        def outside(reference, box, message):
            """Everything but box, if any, and the live clock matches reference."""
            masks = [((W // 4 - 13) * 4, 0, W, 8)] + ([box] if box else [])
            def changed(s):
                d = ImageChops.difference(native(s), reference)
                for b in masks:
                    d.paste((0, 0, 0), b)
                return d.getbbox()
            park()
            try:
                wait(lambda s: changed(s) is None, f"{mode_name}: {message}", 30)
            except AssertionError:
                raise AssertionError(f"{mode_name}: {message} at {changed(screen())}")

        def picture(s, vx, vy, dw, dh, w, mode, scale=1, sx=0, sy=0):
            data = native(s).crop((vx, vy, vx + dw, vy + dh)).load()
            colours = {}
            for j in range(dh):
                for i in range(dw):
                    rgb = data[i, j]
                    if colours.setdefault(pen(sx + int(i / scale), sy + int(j / scale), mode),
                                          rgb) != rgb:
                        return False
            return len(set(colours.values())) >= (8 if mode == 7 else 4)

        view = []

        def viewer(name, w, h, mode, corner=CORNER):
            """Check the fitted window; return its geometry."""
            x, y, ww, wh, vsb = fitted(w, h, vga, corner)
            view_w, view_h = ww - CHROME_W - (SB_W if vsb else 0), wh - CHROME_H
            vx, vy = (x + ww - 1 - view_w) * 4, y + 15
            hsb = (w + 3) // 4 > view_w
            dw, dh = min(w, view_w * 4), min(h, view_h)
            zoom_x = x + ww - 14
            bar = ((vx // 4 - 1) * 4, y + wh - 13, zoom_x * 4 - 4, y + wh - 7)
            what = f"{mode_name}: {name} ({w}x{h})"
            park()
            word((x + 1) * 4, y + 3, name, True)
            wait(lambda s: close_matches(s, sd, (x + ww) * 4 - 12, y + 3, (W, H)),
                 f"{what}: window not {ww} columns wide at column {x}", 30)
            parked(lambda s: picture(s, vx, vy, dw, dh, w, mode),
                   f"{what}: picture not shown at 1:1 from ({vx},{vy}), {dw}x{dh}")
            view[:] = (vx, vy, dw, dh)
            strip = native(screen()).crop(bar)
            assert (len(set(strip.getdata())) > 1) == hsb, \
                f"{what}: horizontal scrollbar {'missing' if hsb else 'unexpected'}"
            return x, y, ww, wh, vsb

        def maximize(name, x, y, ww):
            """Use the maximize gadget; the window must fill the workspace."""
            right = W // 4 - 1
            press((x + ww - 6) * 4 + 2, y + 6)
            time.sleep(2)            # an unchanged window must not mean an unread click
            park()
            word(4, 11, name, True)
            wait(lambda s: close_matches(s, sd, right * 4 - 12, 11, (W, H)),
                 f"{mode_name}: {name} did not maximize to the workspace", 30)

        launch()
        word(40, 0, "System")
        key("f")
        word(36, 19, "SD:", True)
        go(*(c + d for c, d in zip(cell("VFIT"), (16, -24))))
        double_click()
        word(36, 19, "SD:/VFIT", True)
        for name, w, h, mode in FIXTURES:
            go(*(c + d for c, d in zip(cell(name), (16, -24))))
            double_click()
            x, y, ww, wh, vsb = viewer(name, w, h, mode)
            if name == "TALL.PIC":
                # Taller than 223 lines: at 640x480 the window has a line
                # offset, which fullscreen must neither use nor lose.
                park()
                before = native(screen())
                key("f")
                full([(name, w, h, mode)], f"F did not show {name} fullscreen")
                key("f")
                outside(before, None, f"leaving fullscreen did not restore {name}'s screen")
            if name == "ODD.PIC":
                # The fit is made once: zoom and File > Open still work.
                zoom_x, zoom_y = x + ww - 14, y + wh - 17
                press((zoom_x + 5) * 4 + 8, zoom_y + 8)
                vsb2 = 2 * h > wh - CHROME_H
                view_w = ww - CHROME_W - (SB_W if vsb2 else 0)
                vx = (x + ww - 1 - view_w) * 4
                parked(lambda s: picture(s, vx, y + 15, min(2 * w, view_w * 4),
                                         min(2 * h, wh - CHROME_H), w, mode, 2),
                       f"{mode_name}: {name} did not zoom in its fitted window")
                press(48, 3)
                key("1")
                def row(s):
                    return next((i + 1 for i in range(8)
                                 if has(s, 56, 67 + 12 * i, f"{i + 1}  SMALL.PIC")), 0)
                key(str(row(wait(row, f"{mode_name}: SMALL.PIC not offered by Open"))))
                sx, sy, sw, _, _ = viewer("SMALL.PIC", 40, 20, 1, (x, y))
                # Leave a restore box in this slot: HUGE.PIC opens here later.
                maximize("SMALL.PIC", sx, sy, sw)
            if name == "HUGE.PIC":
                vx0, vy0, dw0, dh0 = view
                # This window ends just above the footer. Zooming repaints
                # only inside it: the footer's first lines stay intact.
                footer = (16, H - 9, W, H - 6)
                park()
                first = native(screen())
                before = first.crop(footer).tobytes()
                key("minus")
                vsb2 = h > 2 * (wh - CHROME_H)
                view_w = ww - CHROME_W - (SB_W if vsb2 else 0)
                parked(lambda s: picture(s, (x + ww - 1 - view_w) * 4, y + 15,
                                         min(w // 2, view_w * 4), min(h // 2, wh - CHROME_H),
                                         w, mode, .5),
                       f"{mode_name}: {name} did not zoom out")
                park()
                after = native(screen())
                if after.crop(footer).tobytes() != before:
                    capture = os.environ.get("AGON_CAPTURE_DIR")
                    if capture:
                        first.save(Path(capture, "footer-before.png"))
                        after.save(Path(capture, "footer-after.png"))
                    box = ImageChops.difference(first.crop(footer), after.crop(footer)).getbbox()
                    raise AssertionError(f"{mode_name}: zooming {name} painted over the "
                                         f"footer at {box} (from x=16, y={H - 9})")
                key("equal")
                parked(lambda s: picture(s, vx0, vy0, dw0, dh0, w, mode),
                       f"{mode_name}: {name} did not return to 1:1")
                # At 320x240 it already fills the workspace. Its gadget must
                # not restore the closed window's size (#512 review).
                maximize(name, x, y, ww)
            key("Escape")
            word(36, 19, "SD:/VFIT", True)
        key("Escape")
        word(40, 0, "System")

        def open_in(sub_folder, name):
            key("f")
            word(36, 19, "SD:", True)
            go(*(c + d for c, d in zip(cell(sub_folder), (16, -24))))
            double_click()
            word(36, 19, f"SD:/{sub_folder}", True)
            go(*(c + d for c, d in zip(cell(name), (16, -24))))
            double_click()

        # One picture: View > Fullscreen, nothing to step to, Esc restores.
        open_in("VONE", ONLY[0])
        x, y, ww, wh, _ = viewer(*ONLY)
        park()
        before = native(screen())
        press(17 * 4 + 6, 3)
        key("1")
        full([ONLY], "View > Fullscreen did not show ONLY.PIC alone, centred, without bar or footer")
        for k in ("Right", "space", "Left"):
            key(k)
            time.sleep(1.5)
            assert shown(screen(), [ONLY]) == ONLY[0], \
                f"{mode_name}: {k} changed fullscreen in a folder with one picture"
        key("Escape")
        outside(before, None, "Esc did not restore the screen exactly")
        key("Escape")
        word(36, 19, "SD:/VONE", True)
        key("Escape")
        word(40, 0, "System")

        # Five pictures among other entries: F enters from the maximized
        # window, Right and Space step forward, Left back, both wrapping;
        # F leaves, and the window keeps the maximized rectangle.
        open_in("VMANY", MANY[0][0])
        x, y, ww, wh, _ = viewer(*MANY[0])
        maximize(MANY[0][0], x, y, ww)              # enter from a resized window
        x, y, ww, wh = 0, 8, W // 4 - 1, H - 17
        park()
        before = native(screen())
        key("f")
        assert full(MANY, "F did not show A.PIC fullscreen") == "A.PIC"
        order = ["A.PIC"]
        for _ in MANY:
            key("Right")
            order.append(full(MANY, f"Right after {order[-1]} showed no other picture of the folder",
                              order[-1]))
        assert order[-1] == "A.PIC" and sorted(order[:-1]) == sorted(p[0] for p in MANY), \
            f"{mode_name}: Right visited {order}, not each picture once before wrapping"
        back = ["A.PIC"]
        for _ in MANY:
            key("Left")
            back.append(full(MANY, f"Left after {back[-1]} showed no other picture", back[-1]))
        assert back == order[::-1], f"{mode_name}: Left visited {back}, not {order[::-1]}"
        key("space")
        assert full(MANY, "Space did not step forward", "A.PIC") == order[1]
        cycle, at = order[:-1], 1

        def right(how, what):
            nonlocal at
            how()
            at = (at + 1) % len(cycle)
            wait(lambda s: shown(s, MANY) == cycle[at],
                 f"{mode_name}: {what} did not show {cycle[at][:12]}", 30)

        # Keys typed while a picture loads stay queued. Two quick Rights back
        # to back: the second arrives while the Viewer is still busy with
        # the first, which loads BIG.PIC, and must still step past it.
        big = cycle.index("BIG.PIC")
        while (at + 1) % len(cycle) != big:
            right(lambda: key("Right"), "Right")
        at = big
        right(lambda: run("xdotool", "key", "--clearmodifiers", "--delay", "0", "Right", "Right"),
              "a quick Right typed during BIG.PIC's load")
        # Held, an arrow is one key, not pointer motion (checked on leaving).
        right(lambda: run("xdotool", "keydown", "Right", "sleep", ".3", "keyup", "Right"),
              "a held Right")
        while cycle[at] != "C.PIC":
            right(lambda: key("Right"), "Right")
        key("f")
        # The hidden pointer is still at rest, where it was on entering.
        wait(lambda s: pointer_at(s, *rest),
             f"{mode_name}: arrows in fullscreen moved the pointer from {rest}", 30)
        name, w, h, mode = next(p for p in MANY if p[0] == "C.PIC")
        word((x + 1) * 4, y + 3, name, True)
        wait(lambda s: close_matches(s, sd, (x + ww) * 4 - 12, y + 3, (W, H)),
             f"{mode_name}: leaving fullscreen did not keep the {ww}-column window", 30)
        view_h = wh - CHROME_H
        view_w = ww - CHROME_W - (SB_W if h > view_h else 0)
        parked(lambda s: picture(s, (x + ww - 1 - view_w) * 4, y + 15, min(w, view_w * 4),
                                 min(h, view_h), w, mode),
               f"{mode_name}: the window did not show {name}, the picture browsed to")
        outside(before, (x * 4, y, (x + ww) * 4, y + wh),
                "leaving fullscreen changed the screen outside the Viewer")
        key("Escape")
        word(36, 19, "SD:/VMANY", True)
        key("Escape")
        word(40, 0, "System")
        exit_to_mos(key, wait)
        print(f"Agon Viewer {mode_name}: small, odd-width, tall, wide and oversized pictures "
              "open fitted at 1:1; zoom and File > Open still work; fullscreen hides the bar, "
              "footer and pointer, browses only the folder's pictures both ways with wrap, "
              "keeps arrows typed during a load without moving the pointer, skips a path "
              "too long to open, and restores the screen and window", flush=True)
    cfg.unlink()
    for p in folder.iterdir():
        p.unlink()
    folder.rmdir()
    shutil.rmtree(one)
    shutil.rmtree(many)
