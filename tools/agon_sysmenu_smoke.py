"""The Agon System menu (issue #526): run inside the Fab harness (make
test-agon-sysmenu), on its disposable card only. Coordinates are native
pixels in either mode.

The menu lists the seven items CPC, MSX2 and PCW show, in their order, with
Exit to MOS. Ram Usage shows GEOBENCH.BIN's size left of the clock and
keeps it while Files opens and closes, then hides it. About shows the
version and commit DESKFX was built with, the RAM and an OK button, and a
key leaves the screen as it was. Refresh Media relists a Files window: a
file added on the card appears only then. With Files open, Exit to MOS says
to close windows first and leaves Files open. Tidy Icons (on the bare
desktop at 320x240, under Files at 640x480) puts Disk C, Clock and Trash,
preset elsewhere in GBLINKS.DAT, back where they start. Six shortcuts
then pack down the column on their side, Disk C's on the left and Clock's on
the right, topmost first, and the fifth on the left at 320x240 moves to
the right column. Both resolutions are tidied and saved, including a
shortcut never placed at one of them. Ram Usage survives the bar repaint
after Settings saves a new title motif. Exit to MOS then leaves from the
bare desktop."""
import os
import re
import subprocess
import time
from pathlib import Path
from PIL import Image

ITEMS = ("Ram Usage", "Refresh Media", "Tidy Icons", "Settings",
         "Activate screensaver", "About GEOBENCH", "Exit to MOS")

# Shortcuts 3-8 (8.3 name, path), and each one's preset x (units of 4 px) and
# y at 320x240 and 640x480. A y of 0 means "not placed at this resolution":
# the desktop scales the other one. CALC is above NOTEPAD, which comes first,
# and clear of the 36 px "Disk C" caption that starts at x 8.
LINKS = ((b"NOTEPAD APP", b"/GBENCH/NOTEPAD.APP", (12, 100), (12, 260)),
         (b"CALC    APP", b"/GBENCH/CALC.APP", (12, 30), (100, 100)),
         (b"ICONED  APP", b"/GBENCH/ICONED.APP", (50, 40), (30, 50)),
         (b"VIEWER  APP", b"/GBENCH/VIEWER.APP", (2, 140), (120, 400)),
         (b"WELCOME TXT", b"/GBENCH/WELCOME.TXT", (0, 0), (8, 380)),
         (b"MAHJONG APP", b"/GBENCH/MAHJONG.APP", (30, 170), (0, 0)))
# Where the desktop first draws the unplaced ones: half, or twice, the other.
SCALED = {(0, 4): (4, 188), (1, 5): (60, 340)}
# After Tidy Icons, at each resolution: rows 43 px apart from y 16 at
# 320x240, 46 px at 640x480; columns x 2 and 68 (148). At 320x240 the left
# column holds Disk C and four shortcuts, so WELCOME, the lowest, goes right.
TIDIED = (((2, 102), (2, 59), (68, 59), (2, 145), (68, 102), (2, 188)),
          ((2, 108), (148, 62), (2, 62), (148, 108), (2, 200), (2, 154)))


def layout(positions):
    """GBLINKS.DAT: AGL1, then x and 16-bit y for Disk C, Clock, Trash and six
    shortcuts at each resolution, six shortcuts (8.3 name, path), and a byte
    sum. A y of 0 means "where it starts" (Disk C, Clock and Trash) or "scaled
    from the other resolution" (shortcuts)."""
    data = bytearray(b"AGL1")
    for res in (0, 1):
        for i in range(9):
            x, y = positions.get((res, i), LINKS[i - 3][2 + res] if i >= 3 else (0, 0))
            data += bytes((x, y & 255, y >> 8))
    for raw, path, *_ in LINKS:
        data += raw + path.ljust(96, b"\0")
    data.append(sum(data) & 255)
    assert len(data) == 701
    return bytes(data)


def exercise(sd, launch, key, run, screen, wait, matches, font, double_click, move):
    gb = sd / "GBENCH"
    links = gb / "GBLINKS.DAT"
    media = sd / "AAMEDIA"
    kib = ((sd / "GEOBENCH.BIN").stat().st_size + 512) // 1024
    deskfx = (gb / "DESKFX.MOD").read_bytes()
    at = deskfx.index(b"Version : ")
    version = deskfx[at:deskfx.index(b"\0", at)].decode()
    want = (Path("VERSION").read_text().strip(),)
    m = re.fullmatch(r"Version : (\S+) Git: ([0-9a-f]{12})", version)
    assert m and m.group(1) == want[0], f"DESKFX shows {version!r}"
    subprocess.run(["git", "rev-parse", "--verify", "--quiet", m.group(2) + "^{commit}"],
                   check=True, stdout=subprocess.DEVNULL)

    for command, w, h in (("geobench", 320, 240), ("gbvga", 640, 480)):
        vga = w == 640
        cols = w // 4
        # Preset: Clock and Trash moved, the shortcuts, Disk C where it starts.
        moved = {(0, 1): (40, 100), (0, 2): (24, 20),
                 (1, 1): (100, 320), (1, 2): (60, 250)}
        links.write_bytes(layout(moved))
        media.mkdir(exist_ok=True)
        for p in media.iterdir():
            p.unlink()
        (media / "OLD.TXT").write_bytes(b"old\r\n")
        pos = [16, 16]

        def native(s):
            return s.resize((w, h), Image.Resampling.NEAREST)

        def has_n(im, x, y, text, selected=False, blue=False):
            return matches(im.crop((x, y, x + 320, y + 240)), font, 0, 0, text, selected, blue)

        def has(s, x, y, text, selected=False, blue=False):
            return has_n(native(s), x, y, text, selected, blue)

        def word(x, y, text, selected=False, blue=False, timeout=20):
            return wait(lambda s: has(s, x, y, text, selected, blue),
                        f"{command}: missing {text!r} at {x},{y}", timeout)

        def point(x, y):
            for i, v in enumerate((x, y)):
                d = v - pos[i]
                k = (("Left", "Right"), ("Up", "Down"))[i][d > 0]
                if abs(d) >= 8:
                    move(k, abs(d) // 8)
                if abs(d) % 8:
                    run("xdotool", "key", "--repeat", str(abs(d) % 8), "--delay", "60", k)
                pos[i] = v

        def click(x, y):
            point(x, y)
            key("space")

        def home():
            move("Left", pos[0] // 8 + 3)
            move("Up", pos[1] // 8 + 3)
            pos[0] = pos[1] = 0

        def bar_still(s):
            """The screen without the ticking clock."""
            im = native(s)
            im.paste((0, 0, 0), (w - 13 * 4, 0, w, 8))
            return im.tobytes()

        def settle(what):
            """Wait until the screen, but the clock, is still for a second:
            pointer keys sent during a desktop repaint are dropped."""
            last, since = [None], [0.0]
            def still(s):
                now = bar_still(s)
                if now != last[0]:
                    last[0], since[0] = now, time.monotonic()
                return time.monotonic() - since[0] >= 1
            wait(still, f"{command}: {what} kept changing the screen", 30)

        def unchanged(before, what):
            wait(lambda s: bar_still(s) == before, f"{command}: {what} left the screen changed")

        def bare():
            """Back on the desktop: System is the bar's title again (the
            pointer, left on the title by a click, would hide it)."""
            point(200, 120 if not vga else 200)
            word(40, 0, "System")

        def system(corner):
            """Open System from its title, or from the RAM label over a window."""
            x = 12 if corner else 48
            click(x, 0)
            col = 4 if corner else 44
            for i, item in enumerate(ITEMS):
                word(col, 10 + 12 * i, item)

        def cell(name):
            """A Files icon-view entry by its label, from its second character
            (deselecting a cell clips the first): the corner of its icon."""
            def find(s):
                im = native(s)
                for r, y in enumerate((64, 108, 152)):
                    for c in range(3):
                        for x in range(46 + 76 * c, 122 + 76 * c - 6 * len(name) + 1):
                            if has_n(im, x + 6, y, name[1:], blue=True):
                                return 68 + 76 * c, 31 + 44 * r
                return None
            return find

        def label_x(name, x):                    # a long label moves left to end on screen
            return min(x, (640 if vga else 320) - (len(name) * 3 + 1) // 2 * 4)

        def desktop(name, x, y):
            word(label_x(name, x), y + 34, name, blue=True)

        def gone(name, x, y):
            wait(lambda s: not has(s, label_x(name, x), y + 34, name, blue=True),
                 f"{command}: {name} still drawn at {x},{y}")

        launch(command)
        word(40, 0, "System")
        right = (148 if vga else 68) * 4         # shortcuts.h position(), clamped
        defaults = {"Disk C": (8, 16), "Clock": (right, 16), "Trash": (right, 428 if vga else 188)}
        res = 1 if vga else 0
        names = [raw[:8].decode().strip() for raw, *_ in LINKS]   # no clash: no type shown
        preset = [SCALED.get((res, i), link[2 + res]) for i, link in enumerate(LINKS)]
        desktop("Clock", moved[(res, 1)][0] * 4, moved[(res, 1)][1])
        desktop("Trash", moved[(res, 2)][0] * 4, moved[(res, 2)][1])
        for name, (x, y) in zip(names, preset):
            desktop(name, x * 4, y)
        desktop("Disk C", *defaults["Disk C"])

        # The seven items, from the title and from the RAM label; Esc closes.
        point(200, 120 if not vga else 200)
        before = bar_still(screen())
        system(False)
        key("Escape")
        point(200, 120 if not vga else 200)
        unchanged(before, "Esc on the menu")

        # Ram Usage: on, kept over Files, then off.
        foot = ((cols - 26) * 4, 0)
        system(False)
        key("r")
        word(*foot, f"{kib}K used")
        key("f")
        word(36, 19, "Disk C", True)
        word(*foot, f"{kib}K used")
        key("Escape")
        bare()
        word(*foot, f"{kib}K used")

        # About: the GBUI box's lines and button; a key restores the screen.
        point(200, 120 if not vga else 200)
        before = bar_still(screen())
        system(False)
        key("a")
        word(52, 94, "GEOBENCH (C) salvogendut 2026")
        word(52, 106, version)
        word(52, 118, "RAM:")
        word(80, 118, "512K")
        word(148, 133, "OK")
        key("space")
        point(200, 120 if not vga else 200)
        unchanged(before, "About")

        # Refresh Media relists Files: the new file isn't there before it.
        key("f")
        word(36, 19, "Disk C", True)
        home()
        find = cell("AAMEDIA")
        x, y = find(wait(lambda s: find(s) is not None, f"{command}: AAMEDIA missing from Files"))
        point(x + 16, y + 9)
        double_click()
        word(36, 19, "Disk C/AAMEDIA", True)
        wait(lambda s: cell("OLD.TXT")(s), f"{command}: OLD.TXT missing")
        (media / "NEW.TXT").write_bytes(b"new\r\n")
        time.sleep(1.5)
        assert not cell("NEW.TXT")(screen()), f"{command}: Files relisted on its own"
        system(True)
        key("m")
        wait(lambda s: cell("NEW.TXT")(s) and cell("OLD.TXT")(s),
             f"{command}: Refresh Media did not relist Files")

        # Exit to MOS with a window open: a message, and Files stays.
        point(12, 0)
        before = bar_still(screen())
        system(True)
        key("7")
        word(56, 87, "Close all windows first")
        word(56, 102, "Press a key")
        key("x")
        point(12, 0)
        unchanged(before, "the refused Exit")
        word(36, 19, "Disk C/AAMEDIA", True)

        # Tidy Icons: under Files at 640x480, on the bare desktop at 320x240.
        if not vga:
            key("Escape")
            bare()
        system(True)
        key("3")
        for name, (x, y) in defaults.items():
            if not (vga and name == "Disk C"):      # Files' left edge covers its caption
                desktop(name, x, y)
        gone("Clock", moved[(res, 1)][0] * 4, moved[(res, 1)][1])
        gone("Trash", moved[(res, 2)][0] * 4, moved[(res, 2)][1])
        if vga:
            word(36, 19, "Disk C/AAMEDIA", True)
            wait(lambda s: cell("NEW.TXT")(s), f"{command}: Tidy Icons damaged Files")
            key("Escape")                        # Files covers the left column
            bare()
        for name, (x, y), (ox, oy) in zip(names, TIDIED[res], preset):
            desktop(name, x * 4, y)
            gone(name, ox * 4, oy)
        saved = links.read_bytes()
        assert saved[-1] == sum(saved[:-1]) & 255 and saved[58:69] == b"NOTEPAD APP"
        for r in (0, 1):
            for i in range(9):
                x, y = saved[4 + (r * 9 + i) * 3], int.from_bytes(saved[5 + (r * 9 + i) * 3:][:2], "little")
                if i < 3:
                    assert y == 0, f"{command}: icon {i} at resolution {r} not tidied in GBLINKS.DAT"
                else:
                    assert (x, y) == TIDIED[r][i - 3], \
                        f"{command}: {names[i - 3]} at resolution {r} saved at {(x, y)}, not {TIDIED[r][i - 3]}"

        # Saving a new title motif repaints the whole bar; Ram Usage stays.
        key("s")
        word(64, 40, "Settings", True)
        click(96, 160)
        word(68, 58, "Title bar")
        click(240, 64)
        word(156, 57, "FANCY")
        key("Return")
        wait(lambda s: not has(s, 64, 40, "Settings", True), f"{command}: Settings did not close")
        settle("the motif repaint")
        assert (sd / "GEOBENCH.CFG").exists(), f"{command}: Settings did not save the motif"
        word(*foot, f"{kib}K used")
        bare()

        # Ram Usage off, then Exit to MOS from the bare desktop.
        system(False)
        key("1")
        wait(lambda s: native(s).crop((foot[0], 0, foot[0] + 48, 8)).getextrema() == ((255, 255),) * 3,
             f"{command}: Ram Usage did not hide")
        system(False)
        key("7")

        def prompt(s):
            im = s.resize((320, 240), Image.Resampling.NEAREST)
            return im.crop((0, 40, 320, 240)).getbbox() is None and im.crop((0, 0, 30, 40)).getbbox()
        wait(prompt, f"{command}: Exit to MOS did not reach the MOS console", 15)
        time.sleep(.25)
        (sd / "GEOBENCH.CFG").unlink()
        print(f"Agon System menu {w}x{h}: the seven items from the title and the RAM label, "
              "Ram Usage on/off and kept over Files, About's lines and OK, Refresh Media "
              "relists Files, Exit refused over Files, Tidy Icons "
              + ("under Files" if vga else "on the bare desktop")
              + " (both resolutions saved, shortcuts in columns), Ram Usage kept by a motif repaint and Exit to MOS OK",
              flush=True)
    links.unlink()
    for p in media.iterdir():
        p.unlink()
    media.rmdir()
