"""Files drag-and-drop and the desktop Trash: run inside the Fab harness
(make test-agon-dnd), on its disposable card only.

Two Files windows show DNDA (on top, the source) and DNDB (underneath, the
target). Windows are moved so a strip of DNDB and the Trash stay exposed.
Everything is driven with keyboard arrows and Space, as on a board without a
mouse. The card is a host folder, so the checks read the files themselves,
and inotify shows whether Files reread an app's embedded icon."""
import ctypes
import os
import re
import struct
import subprocess
import time
from pathlib import Path

from agon_viewer_smoke import POINTER, config

IN_OPEN = 0x20
TEXT = b"GEOBENCH drag-and-drop\r\n" * 40
FILLERS = [f"ZFILL{i}.TXT" for i in range(1, 5)]


class Opens:
    """Count opens of one host file (Fab reads the card's files directly)."""
    def __init__(self, path):
        self.libc = ctypes.CDLL("libc.so.6", use_errno=True)
        self.fd = self.libc.inotify_init1(os.O_NONBLOCK)
        if self.fd < 0 or self.libc.inotify_add_watch(self.fd, str(path).encode(), IN_OPEN) < 0:
            raise OSError(ctypes.get_errno(), f"inotify on {path}")

    def take(self):
        n = 0
        while True:
            try:
                data = os.read(self.fd, 4096)
            except BlockingIOError:
                return n
            while data:
                length = struct.unpack_from("iIII", data)[3]
                n += 1
                data = data[16 + length:]


def stage(sd, icon_app):
    a, b = sd / "DNDA", sd / "DNDB"
    a.mkdir(exist_ok=True)
    b.mkdir(exist_ok=True)
    for p in list(a.iterdir()) + list(b.iterdir()):
        p.rmdir() if p.is_dir() else p.unlink()
    (a / "SUB").mkdir()                                         # a double-click target
    (a / "ICON.APP").write_bytes(icon_app)
    (a / "COPYME.TXT").write_bytes(TEXT)
    (a / "CLASH.TXT").write_bytes(b"from DNDA\r\n")
    (b / "CLASH.TXT").write_bytes(b"already in DNDB\r\n")
    (a / "JUNK.TXT").write_bytes(b"delete me\r\n")
    (a / "BIG.TXT").write_bytes(bytes(range(256)) * 1024)      # 256 KiB: a slow copy
    for name in FILLERS:
        (a / name).write_bytes(b"filler\r\n")
    return a, b


class Session:
    """Pointer and window helpers for one Fab run at one resolution."""
    def __init__(self, vga, launch, key, run, screen, wait, matches, font, double_click, move):
        from PIL import Image
        self.Image = Image
        self.W, self.H = (640, 480) if vga else (320, 240)
        self.mode = f"{self.W}x{self.H}"
        self.trash = ((148 if vga else 68) * 4, self.H - 52)
        self.popup = ((132 if vga else 52) * 4 + 4, 106)
        self.launch, self.key, self.run, self.screen, self.wait = launch, key, run, screen, wait
        self.matches, self.font, self.double_click, self.move = matches, font, double_click, move
        self.pos = [16, 16]

    def native(self, s):
        return s.resize((self.W, self.H), self.Image.Resampling.NEAREST)

    def has(self, s, x, y, text, selected=False, blue=False):
        return self.matches(self.native(s).crop((x, y, x + 320, y + 240)), self.font, 0, 0,
                            text, selected, blue)

    def word(self, x, y, text, selected=False, blue=False, timeout=30):
        return self.wait(lambda s: self.has(s, x, y, text, selected, blue),
                         f"{self.mode}: missing {text!r} at {x},{y}", timeout)

    def gone(self, x, y, text, blue=True, selected=False):
        return self.wait(lambda s: not self.has(s, x, y, text, selected, blue),
                         f"{self.mode}: {text!r} still shown at {x},{y}", 30)

    def steps(self, dx, dy):
        for v, plus, minus in ((dx, "Right", "Left"), (dy, "Down", "Up")):
            k = plus if v > 0 else minus
            if abs(v) // 8:
                self.move(k, abs(v) // 8)
            if abs(v) % 8:
                self.run("xdotool", "key", "--repeat", str(abs(v) % 8), "--delay", "60", k)

    def go(self, x, y):
        """Move until the built-in pointer's own pixels are at (x, y)."""
        def there(s):
            im = self.native(s)
            return all(im.getpixel((x + dx, y + dy)) == (v,) * 3 for dx, dy, v in POINTER)
        for attempt in range(5):
            self.steps(-(self.pos[0] + 24), -(self.pos[1] + 24))
            self.steps(x, y)
            self.pos[:] = (x, y)
            try:
                return self.wait(there, f"{self.mode}: pointer did not reach {x},{y}", 4)
            except AssertionError:
                if attempt == 4:
                    raise

    def held(self, *moves):
        """Hold Space through moves of (dx, dy), then release."""
        self.run("xdotool", "keydown", "space")
        try:
            time.sleep(.2)
            for dx, dy in moves:
                self.steps(dx, dy)
                self.pos[0] += dx
                self.pos[1] += dy
            time.sleep(.3)
        finally:
            self.run("xdotool", "keyup", "space")

    def drag(self, x0, y0, x1, y1):
        """Hold Space on (x0, y0), move to (x1, y1), release."""
        self.go(x0, y0)
        self.held((x1 - x0, y1 - y0))

    def find(self, name, cells):
        def at(s):
            return next((c for c in cells if self.has(s, *c, name, blue=True)), None)
        return at(self.wait(at, f"{self.mode}: {name} missing from Files"))

    def window_to(self, title_x, title_y, dx):
        """Move a window by its title bar, then park the pointer."""
        self.drag(title_x, title_y, title_x + dx, title_y)
        self.go(0, self.H - 8)

    def two_windows(self):
        """DNDB at the left edge, DNDA (on top) at x 3: DNDB's columns 0-2
        and the Trash stay uncovered. Returns DNDA's grid label positions."""
        self.launch()
        self.word(40, 0, "System")
        self.key("f")
        self.word(36, 19, "Disk C", True)
        cells = [(x, y) for y in (64, 108, 152) for x in (48, 124, 200)]
        cell = self.find("DNDB", cells)
        self.go(cell[0] + 16, cell[1] - 24)
        self.double_click()
        self.word(36, 19, "Disk C/DNDB", True)
        self.window_to(60, 22, -32)              # x 8 -> 0
        self.word(4, 19, "Disk C/DNDB", True)
        self.key("o")                            # cascaded at x 11, y 24
        self.word(48, 27, "Disk C", True)
        cells2 = [(x + 12, y + 8) for x, y in cells]
        cell = self.find("DNDA", cells2)
        self.go(cell[0] + 16, cell[1] - 24)
        self.double_click()
        self.word(48, 27, "Disk C/DNDA", True)
        self.window_to(80, 30, -32)              # x 11 -> 3
        self.word(16, 27, "Disk C/DNDA", True)
        return [(x - 32, y) for x, y in cells2]

    @staticmethod
    def icon(label):
        return label[0] + 16, label[1] - 24


TARGET = (4, 120)                                # DNDB's uncovered strip


def shortcuts(sd, launch, key, run, screen, wait, matches, font, double_click, move):
    """Re-enter from MOS so the shortcuts must come back from disk."""
    from agon_effects_smoke import exit_to_mos
    from agon_pen16 import pens16, codec7_pen
    from agon_appicon_smoke import portable_pen, PENS
    folder = sd / "AA"
    folder.mkdir()
    app = (sd / "GBENCH/FORMREF.APP").read_bytes()
    (folder / "TRY.APP").write_bytes(app)
    (folder / "NOTE.TXT").write_bytes(TEXT)
    for vga in (False, True):
        (sd / "GEOBENCH.CFG").write_bytes(config(vga))
        t = Session(vga, launch, key, run, screen, wait, matches, font, double_click, move)
        edge, bottom = t.trash
        def artwork():
            t.go(0, t.H - 8)
            off = int.from_bytes(app[30:32], "little")
            palette = pens16()
            def same(s):
                im = t.native(s)
                return all(im.getpixel((144 + x, bottom + y)) ==
                           palette[codec7_pen(app[off:off + 512], x, y)]
                           for y in range(32) for x in range(32))
            wait(same, f"{t.mode}: desktop shortcut lost its 16-colour artwork", 30)
        launch()
        t.word(40, 0, "System")
        t.word(edge, bottom + 34, "Trash", blue=True)
        t.go(24, 32)                          # Disk C opens Files on a double click only
        key("space")
        time.sleep(1.5)                       # past the 1 s double-click time
        t.gone(36, 19, "Disk C", blue=False, selected=True)
        double_click()
        t.word(36, 19, "Disk C", True)
        t.go(edge + 24, 32)                   # Clock with a guest still open
        key("space")
        t.word(100, 23, "Clock", True)
        key("Escape")
        t.gone(100, 23, "Clock", blue=False, selected=True)
        t.go(64, 40)
        double_click()
        t.word(36, 19, "Disk C/AA", True)
        for x, name, dest in ((124, "TRY.APP", 160), (200, "NOTE.TXT", 72)):
            t.word(x, 64, name, blue=True)
            t.drag(x + 16, 40, dest, bottom + 16)
            t.word(dest - 16, bottom + 34, name[:-4], blue=True)   # no clash: no type
        key("Escape")
        t.word(40, 0, "System")
        artwork()
        t.drag(72, bottom + 16, 80, 120)
        t.word(64, 138, "NOTE", blue=True)
        t.drag(edge + 16, 32, 176, 32)
        t.word(160, 50, "Clock", blue=True)
        exit_to_mos(key, wait)

        launch()
        t.word(160, 50, "Clock", blue=True)
        t.word(64, 138, "NOTE", blue=True)
        t.word(144, bottom + 34, "TRY", blue=True)
        artwork()
        t.go(176, 32)
        key("space")
        t.word(100, 23, "Clock", True)
        key("Escape")
        t.gone(100, 23, "Clock", blue=False, selected=True)
        t.go(80, 120)
        double_click()
        t.word(12, 17, "NOTE.TXT", True)
        t.word(16, 30, "GEOBENCH", blue=True)
        key("Escape")
        t.word(40, 0, "System")
        t.go(160, bottom + 16)
        double_click()
        t.word(88, 63, "GEOBENCH")
        key("Escape")
        t.word(40, 0, "System")
        t.drag(80, 120, edge + 16, bottom + 16)
        t.gone(64, 138, "NOTE")
        exit_to_mos(key, wait)
        launch()
        t.word(144, bottom + 34, "TRY", blue=True)
        artwork()
        assert not t.has(screen(), 64, 138, "NOTE", blue=True)
        assert (folder / "NOTE.TXT").read_bytes() == TEXT
        assert (folder / "TRY.APP").read_bytes() == app
        exit_to_mos(key, wait)
        # A saved built-in shortcut must use the same themed slot as Files,
        # even though CALC has no GBAP header. Keep the saved position intact.
        layout = sd / "GBENCH/GBLINKS.DAT"
        saved = bytearray(layout.read_bytes())
        assert len(saved) == 701 and saved[:4] == b"AGL1"
        at = next(at for at in range(58, 700, 107) if saved[at:at+11] == b"TRY     APP")
        saved[at:at+11] = b"CALC    APP"
        saved[at+11:at+107] = b"/GBENCH/CALC.APP".ljust(96, b"\0")
        saved[-1] = sum(saved[:-1]) & 255
        layout.write_bytes(saved)
        launch()
        t.word(144, bottom + 34, "CALC", blue=True)
        t.go(0, t.H - 8)
        ist = (sd / "GBENCH/DEFAULT.IST").read_bytes()
        off, wb, height = struct.unpack_from("<HBB", ist, 16 + 4 * 20)
        def calculator(s):
            im = t.native(s)
            return all(im.getpixel((144+x, bottom+y)) ==
                       PENS[portable_pen(ist[off+y*wb:], x, 0)]
                       for y in range(height) for x in range(wb*4))
        wait(calculator, f"{t.mode}: CALC shortcut lost its themed icon", 30)
        exit_to_mos(key, wait)
        other_types(t, sd, folder, layout, at, ist, launch, key, wait, double_click)
        layout.unlink()
        print(f"Agon shortcuts {t.mode}: embedded/themed pixels, restart, launch, move, Disk C double click, labels, Clock, "
              "Trash, and .SAV/.CFG/.HTM from the desktop and Files OK", flush=True)


def other_types(t, sd, folder, layout, at, ist, launch, key, wait, double_click):
    """Every type Files opens can be a shortcut, as on CPC, MSX2 and PCW: a
    saver runs, a .CFG opens in Notepad and saves back, an .HTM opens in
    Browser. The saved TRY shortcut (at offset at) becomes each in turn."""
    from agon_effects_smoke import exit_to_mos
    from agon_appicon_smoke import portable_pen, PENS
    from agon_notepad_smoke import PROMPT
    edge, bottom = t.trash
    cfg, page = folder / "SET.CFG", folder / "PAGE.HTM"
    cfg.write_bytes(TEXT)
    page.write_bytes(b"<title>Agon Page</title><p>Opened as a shortcut</p>\r\n")

    def themed(slot):                       # the DEFAULT.IST icon Files shows the type with
        off, wb, height = struct.unpack_from("<HBB", ist, 16 + 4 * slot)
        def same(s):
            im = t.native(s)
            return all(im.getpixel((144 + x, bottom + y)) ==
                       PENS[portable_pen(ist[off + y * wb:], x, 0)]
                       for y in range(height) for x in range(wb * 4))
        return same

    def browser():
        t.word(8, 53, "Agon Page", blue=True)
        t.word(20, 66, "Opened as a shortcut")
        key("Escape")

    def notepad(typed):
        t.word(12, 17, "SET.CFG", True)
        t.word(16, 30, "GEOBENCH", blue=True)
        if typed:                           # Notepad saves back to a .CFG, not only .TXT
            t.go(160, 30)                   # it opens without the keyboard (#534): a click in
            key("space")                    # the text takes it. Past the end of the top row's
                                            # text: the caret goes before its CR+LF (#547)
            key(typed)
            key("Escape")                   # stop typing
            key("Escape")
            t.word(*PROMPT, "Save")         # offered only for an edited document
            key("1")
            def saved(_):
                data = cfg.read_bytes()     # the text, with one character added at the click
                return (data.count(typed.encode()) == 1 and data.replace(typed.encode(), b"") == TEXT
                        and b"drop" + typed.encode() + b"\r\n" in data)
            def where():
                data = cfg.read_bytes(); i = data.find(typed.encode())
                return (f"{len(data)} bytes, {typed!r} at {i} (line {data[:i].count(b'\n') + 1}): "
                        f"{data[max(0, i - 30):i + 10]!r}")
            try:
                wait(saved, f"{t.mode}: Notepad did not save SET.CFG", 15)
            except AssertionError:          # say what it saved, read after the wait
                raise AssertionError(f"{t.mode}: Notepad did not save SET.CFG as expected: {where()}")
        else:
            key("Escape")

    for raw, path, slot in ((b"SQUARES SAV", b"/GBENCH/SQUARES.SAV", 15),
                            (b"SET     CFG", b"/AA/SET.CFG", 7),
                            (b"PAGE    HTM", b"/AA/PAGE.HTM", 7)):
        saved = bytearray(layout.read_bytes())
        saved[at:at+11] = raw
        saved[at+11:at+107] = path.ljust(96, b"\0")
        saved[-1] = sum(saved[:-1]) & 255
        layout.write_bytes(saved)
        label = raw[:8].decode().strip()    # the only shortcut with its name: no type
        launch()
        t.word(144, bottom + 34, label, blue=True)
        t.go(0, t.H - 8)
        wait(themed(slot), f"{t.mode}: {label} shortcut lacks Files' icon for its type", 30)
        t.go(160, bottom + 16)
        double_click()
        if slot == 15:
            wait(lambda s: not t.has(s, 4, 0, "512K"),
                 f"{t.mode}: the .SAV shortcut did not run the saver", 15)
            key("z")
        elif label == "SET":
            notepad("x")
        else:
            browser()
        t.word(40, 0, "System")
        exit_to_mos(key, wait)

    # Two shortcuts with the same name and different types both show the
    # type. A long label moves left to stay on screen: at the right column
    # SQUARES.SAV (11 chars, 17 columns) starts 5 columns, 20 px, left of its
    # icon. Once the other goes, it is plain SQUARES again, under its icon.
    vga = t.W == 640
    right = 148 if vga else 68
    saved = bytearray(layout.read_bytes())
    other = next(o for o in range(58, 700, 107) if o != at and not saved[o+11])
    for o, raw, path, x in ((at, b"SQUARES SAV", b"/GBENCH/SQUARES.SAV", right),
                            (other, b"SQUARES CFG", b"/GBENCH/SQUARES.CFG", 20)):
        saved[o:o+11] = raw
        saved[o+11:o+107] = path.ljust(96, b"\0")
        struct.pack_into("<BH", saved, 4 + (vga * 9 + 3 + (o - 58) // 107) * 3, x, 100)
    saved[-1] = sum(saved[:-1]) & 255
    layout.write_bytes(saved)
    launch()
    t.word((right - 5) * 4, 134, "SQUARES.SAV", blue=True)
    t.word(80, 134, "SQUARES.CFG", blue=True)
    t.word(40, 0, "System")
    exit_to_mos(key, wait)
    saved = bytearray(layout.read_bytes())
    saved[other+11] = 0
    saved[-1] = sum(saved[:-1]) & 255
    layout.write_bytes(saved)
    launch()
    t.word(right * 4, 134, "SQUARES", blue=True)
    assert not t.has(t.screen(), (right - 5) * 4, 134, "SQUARES.SAV", blue=True)
    t.word(40, 0, "System")
    exit_to_mos(key, wait)

    # Files opens both documents with the same apps.
    launch()
    t.word(40, 0, "System")
    key("f")
    t.word(36, 19, "Disk C", True)
    t.go(64, 40)
    double_click()
    t.word(36, 19, "Disk C/AA", True)
    cells = [(x, y) for y in (64, 108, 152) for x in (48, 124, 200)]
    for name, check in (("PAGE.HTM", browser), ("SET.CFG", lambda: notepad(None))):
        t.go(*Session.icon(t.find(name, cells)))
        double_click()
        check()
        t.word(36, 19, "Disk C/AA", True)
    key("Escape")
    t.word(40, 0, "System")
    exit_to_mos(key, wait)
    cfg.unlink()
    page.unlink()


def exercise(sd, launch, key, run, screen, wait, matches, font, double_click, move):
    from agon_effects_smoke import exit_to_mos
    icon_app = (sd / "GBENCH/MAHJONG.APP").read_bytes()
    assert icon_app[3:7] == b"GBAP", "MAHJONG.APP lost its embedded icon"
    cfg = sd / "GEOBENCH.CFG"
    for vga in (False, True):
        a, b = stage(sd, icon_app)
        opens = Opens(a / "ICON.APP")
        cfg.write_bytes(config(vga))
        t = Session(vga, launch, key, run, screen, wait, matches, font, double_click, move)
        mode = t.mode
        # DNDA, sorted: .., SUB, ICON.APP / BIG, CLASH, COPYME / JUNK, fillers.
        cells = t.two_windows()
        # A host-folder card cannot report free space: say nothing, not 0KiB.
        shot = screen()
        assert not any(t.has(shot, 16 + 6 * k, 27, "free", True) for k in range(40)), \
            f"{mode}: free space shown although MOS cannot report it for this card"
        grid = dict(zip(("..", "SUB", "ICON.APP", "BIG.TXT", "CLASH.TXT", "COPYME.TXT",
                         "JUNK.TXT"), cells))
        for name in ("SUB", "ICON.APP", "COPYME.TXT", "JUNK.TXT"):
            t.word(*grid[name], name, blue=True)
        icon = lambda name: t.icon(grid[name])
        time.sleep(1)
        assert opens.take(), f"{mode}: no open of ICON.APP seen: the watch is not working"

        # A click that moves one pixel, into the next 4-pixel column, is still
        # half of a double-click: SUB opens.
        x, y = icon("SUB")
        t.go(x - x % 4 + 3, y)                   # the column's last pixel
        t.held((1, 0))
        key("space")
        t.word(16, 27, "Disk C/DNDA/SUB", True)
        t.go(*icon(".."))
        double_click()
        t.word(16, 27, "Disk C/DNDA", True)
        t.word(*grid["SUB"], "SUB", blue=True)
        # Dragged away and back, a press is a drag: it ends a double-click.
        t.go(*icon("SUB"))
        key("space")
        t.held((8, 0), (-8, 0))
        time.sleep(1.5)
        shot = screen()
        assert t.has(shot, 16, 27, "Disk C/DNDA", True) and \
            not t.has(shot, 16, 27, "Disk C/DNDA/SUB", True), \
            f"{mode}: a drag away and back counted as the second click"
        opens.take()                            # opening SUB and back relisted DNDA

        # A plain press is still a click: nothing is copied or asked.
        t.go(*icon("COPYME.TXT"))
        key("space")
        time.sleep(1)
        assert not (b / "COPYME.TXT").exists(), f"{mode}: a click copied the file"
        assert not t.has(screen(), 56, 87, "Destination not free"), f"{mode}: a click dropped"

        # Copy: identical bytes, and only DNDB's listing changes.
        t.drag(*icon("COPYME.TXT"), *TARGET)
        wait(lambda s: (b / "COPYME.TXT").exists() and
             (b / "COPYME.TXT").read_bytes() == TEXT, f"{mode}: copy into DNDB differs", 30)
        assert not (b / "GBCOPY.TMP").exists()
        key("ctrl+w")
        t.word(4, 19, "Disk C/DNDB", True)
        t.word(168, 64, "COPYME.TXT", blue=True)  # DNDB: .., CLASH, COPYME
        key("ctrl+w")
        t.word(16, 27, "Disk C/DNDA", True)

        # A name already in DNDB is refused and left as it was.
        t.drag(*icon("CLASH.TXT"), *TARGET)
        t.word(56, 87, "Destination not free")
        key("Escape")
        t.gone(56, 87, "Destination not free", blue=False)
        assert (b / "CLASH.TXT").read_bytes() == b"already in DNDB\r\n"

        # Cancelling a copy leaves neither the file nor its temporary copy.
        t.drag(*icon("BIG.TXT"), *TARGET)
        t.word(64, 86, "Copying file")
        time.sleep(.5)
        key("Escape")
        t.gone(64, 86, "Copying file", blue=False)
        time.sleep(.5)
        assert not (b / "BIG.TXT").exists() and not (b / "GBCOPY.TMP").exists(), \
            f"{mode}: the cancelled copy left {sorted(p.name for p in b.iterdir())}"

        # Scrolling down a row and back plots the cached icon again.
        t.go(20, 184)
        key("space")
        t.gone(*grid["ICON.APP"], "ICON.APP")
        t.go(20, 40)
        key("space")
        t.word(*grid["ICON.APP"], "ICON.APP", blue=True)
        time.sleep(1)
        reread = opens.take()
        assert not reread, f"{mode}: dragging or scrolling reread ICON.APP {reread} times"

        # Trash: the confirmation names the file. Cancel keeps it.
        drop = (t.trash[0] + 4, t.trash[1] + 12)
        t.drag(*icon("JUNK.TXT"), *drop)
        t.word(*t.popup, "Delete JUNK.TXT")
        t.word(t.popup[0], t.popup[1] + 12, "Cancel")
        key("c")
        t.gone(*t.popup, "Delete JUNK.TXT", blue=False)
        time.sleep(.5)
        assert (a / "JUNK.TXT").exists(), f"{mode}: Cancel deleted the file"
        t.word(*grid["JUNK.TXT"], "JUNK.TXT", blue=True)
        # Delete removes it, and DNDA's listing drops it.
        t.drag(*icon("JUNK.TXT"), *drop)
        t.word(*t.popup, "Delete JUNK.TXT")
        key("d")
        wait(lambda s: not (a / "JUNK.TXT").exists(), f"{mode}: Delete kept the file", 15)
        t.gone(*grid["JUNK.TXT"], "JUNK.TXT")
        assert (a / "COPYME.TXT").read_bytes() == TEXT
        time.sleep(1)
        assert opens.take(), f"{mode}: DNDA's listing was not refreshed after the delete"

        # A file open in Notepad is not deleted, and the document is untouched.
        t.go(*icon("CLASH.TXT"))
        double_click()
        t.word(12, 17, "CLASH.TXT", True)       # Notepad on top
        key("ctrl+w")
        key("ctrl+w")                           # DNDB, then DNDA on top
        t.word(16, 27, "Disk C/DNDA", True)
        t.drag(*icon("CLASH.TXT"), *drop)
        t.word(56, 87, "Close the open file first")
        key("Escape")
        t.gone(56, 87, "Close the open file first", blue=False)
        assert (a / "CLASH.TXT").read_bytes() == b"from DNDA\r\n", f"{mode}: open file changed"
        key("ctrl+w")
        t.word(12, 17, "CLASH.TXT", True)       # still clean: no " *"
        assert not t.has(screen(), 12 + 6 * 9, 17, " *", True), f"{mode}: document now dirty"
        key("Escape")
        t.word(16, 27, "Disk C/DNDA", True)

        key("Escape")
        t.word(4, 19, "Disk C/DNDB", True)
        key("Escape")
        t.word(40, 0, "System")
        exit_to_mos(key, wait)
        print(f"Agon Files {mode}: a 1-pixel click and a drag away and back are told apart; "
              "drag copies byte-exact, refuses a name clash, cancels cleanly; Trash names "
              "the file, Cancel keeps it, Delete removes it, an open file is refused; no icon "
              "reread while dragging or scrolling", flush=True)
    cfg.unlink()
    for folder in (sd / "DNDA", sd / "DNDB"):
        for p in folder.iterdir():
            p.rmdir() if p.is_dir() else p.unlink()
        folder.rmdir()


def stage_free(sd):
    """Before a "drag" image is built: a file to copy and one to delete. The
    harness then pads the card to about 900 KiB free, so titles count KiB."""
    (sd / "DNDA").mkdir()
    (sd / "DNDB").mkdir()
    (sd / "DNDA/FREE.BIN").write_bytes(bytes(range(256)) * 160)      # 40 KiB
    (sd / "DNDA/GONE.TXT").write_bytes(b"freed by Trash\r\n" * 640)  # 10 KiB


def free_bytes(image):
    out = subprocess.check_output(["mdir", "-i", str(image), "::/"]).decode()
    return int(re.search(r"([\d ]+) bytes free", out).group(1).replace(" ", ""))


def kib_text(kib):
    return ">63MiB" if kib >= 65535 else f"{kib >> 10}MiB" if kib >= 1024 else f"{kib}KiB"


def free_space(image, launch, key, run, screen, wait, matches, font, double_click, move):
    """On a FAT image, Files titles show what MOS reports as free. On the
    "drag" cards, copying and deleting update every window's title, and the
    card is still consistent afterwards."""
    from agon_effects_smoke import exit_to_mos
    fat = os.environ["AGON_FREE_ONLY"]
    drag = fat.startswith("drag")
    fat = "FAT" + fat[-2:]
    kib = free_bytes(image) // 1024
    if not drag:
        title = f"Disk C {kib_text(kib)} free"
        launch()
        wait(lambda s: matches(s, font, 40, 0, "System"), "no desktop", 30)
        key("f")
        wait(lambda s: matches(s, font, 36, 19, title, True),
             f"Files title is not {title!r} on a {fat} card", 30)
        print(f"Agon Files: MOS reports free space on a {fat} card ({title})", flush=True)
        return
    assert kib < 1024, f"the card has {kib} KiB free: the titles would not show KiB"
    t = Session(False, launch, key, run, screen, wait, matches, font, double_click, move)
    cells = t.two_windows()
    grid = dict(zip(("..", "GONE.TXT", "FREE.BIN"), cells))     # text sorts first

    def titles(free):
        top = f"Disk C/DNDA {kib_text(free)} free"
        t.word(16, 27, top, True)
        key("ctrl+w")                           # the other window, never relisted
        t.word(4, 19, f"Disk C/DNDB {kib_text(free)} free", True)
        key("ctrl+w")
        t.word(16, 27, top, True)

    titles(kib)
    t.drag(*t.icon(grid["FREE.BIN"]), *TARGET)
    titles(kib - 40)
    t.drag(*t.icon(grid["GONE.TXT"]), t.trash[0] + 4, t.trash[1] + 12)
    t.word(*t.popup, "Delete GONE.TXT")
    key("d")
    t.gone(*grid["GONE.TXT"], "GONE.TXT")
    titles(kib - 30)
    key("Escape")
    key("Escape")
    t.word(40, 0, "System")
    exit_to_mos(key, wait)
    time.sleep(1)
    check = subprocess.run(["fsck.fat", "-n", str(image)], capture_output=True, text=True)
    assert check.returncode == 0, f"the card is damaged after copy and delete:\n{check.stdout}"
    print(f"Agon Files: on a {fat} card both titles follow a 40 KiB copy and a 10 KiB "
          f"Trash delete ({kib_text(kib)} -> {kib_text(kib - 40)} -> {kib_text(kib - 30)} "
          "free); fsck clean", flush=True)
