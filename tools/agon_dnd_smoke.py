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
        p.unlink()
    (a / "ICON.APP").write_bytes(icon_app)
    (a / "COPYME.TXT").write_bytes(TEXT)
    (a / "CLASH.TXT").write_bytes(b"from DNDA\r\n")
    (b / "CLASH.TXT").write_bytes(b"already in DNDB\r\n")
    (a / "JUNK.TXT").write_bytes(b"delete me\r\n")
    (a / "BIG.TXT").write_bytes(bytes(range(256)) * 1024)      # 256 KiB: a slow copy
    for name in FILLERS:
        (a / name).write_bytes(b"filler\r\n")
    return a, b


def exercise(sd, launch, key, run, screen, wait, matches, font, double_click, move):
    from PIL import Image
    from agon_effects_smoke import exit_to_mos
    icon_app = (sd / "GBENCH/MAHJONG.APP").read_bytes()
    assert icon_app[3:7] == b"GBAP", "MAHJONG.APP lost its embedded icon"
    cfg = sd / "GBENCH/AGON.CFG"
    for vga in (False, True):
        a, b = stage(sd, icon_app)
        opens = Opens(a / "ICON.APP")
        cfg.write_bytes(config(vga))
        W, H = (640, 480) if vga else (320, 240)
        mode = f"{W}x{H}"
        trash = ((148 if vga else 68) * 4, 62)
        pos = [16, 16]

        def native(s):
            return s.resize((W, H), Image.Resampling.NEAREST)

        def has(s, x, y, text, selected=False, blue=False):
            return matches(native(s).crop((x, y, x + 320, y + 240)), font, 0, 0, text,
                           selected, blue)

        def word(x, y, text, selected=False, blue=False, timeout=30):
            return wait(lambda s: has(s, x, y, text, selected, blue),
                        f"{mode}: missing {text!r} at {x},{y}", timeout)

        def gone(x, y, text, blue=True):
            return wait(lambda s: not has(s, x, y, text, blue=blue),
                        f"{mode}: {text!r} still shown at {x},{y}", 30)

        def steps(dx, dy):
            for v, plus, minus in ((dx, "Right", "Left"), (dy, "Down", "Up")):
                k = plus if v > 0 else minus
                if abs(v) // 8:
                    move(k, abs(v) // 8)
                if abs(v) % 8:
                    run("xdotool", "key", "--repeat", str(abs(v) % 8), "--delay", "60", k)

        def go(x, y):
            """Move until the built-in pointer's own pixels are at (x, y)."""
            def there(s):
                im = native(s)
                return all(im.getpixel((x + dx, y + dy)) == (v,) * 3 for dx, dy, v in POINTER)
            for attempt in range(5):
                steps(-(pos[0] + 24), -(pos[1] + 24))
                steps(x, y)
                pos[:] = (x, y)
                try:
                    return wait(there, f"{mode}: pointer did not reach {x},{y}", 4)
                except AssertionError:
                    if attempt == 4:
                        raise

        def drag(x0, y0, x1, y1):
            """Hold Space on (x0, y0), move to (x1, y1), release."""
            go(x0, y0)
            run("xdotool", "keydown", "space")
            try:
                time.sleep(.2)
                steps(x1 - x0, y1 - y0)
                time.sleep(.3)
            finally:
                run("xdotool", "keyup", "space")
            pos[:] = (x1, y1)

        def find(name, cells):
            def at(s):
                return next((c for c in cells if has(s, *c, name, blue=True)), None)
            return at(wait(at, f"{mode}: {name} missing from Files"))

        def window_to(title_x, title_y, dx):
            """Move a window by its title bar, then park the pointer."""
            drag(title_x, title_y, title_x + dx, title_y)
            go(0, H - 8)

        # Window 1 (DNDB), moved to the left edge.
        launch()
        word(40, 0, "System")
        key("f")
        word(36, 19, "SD:", True)
        # A host-folder card cannot report free space: say nothing, not 0KiB.
        shot = screen()
        assert not any(has(shot, 36 + 6 * k, 19, "free", True) for k in range(40)), \
            f"{mode}: free space shown although MOS cannot report it for this card"
        cells =[(x, y) for y in (64, 108, 152) for x in (48, 124, 200)]
        cell = find("DNDB", cells)
        go(cell[0] + 16, cell[1] - 24)
        double_click()
        word(36, 19, "SD:/DNDB", True)
        window_to(60, 22, -32)                  # x 8 -> 0
        word(4, 19, "SD:/DNDB", True)
        # Window 2 (DNDA) opens cascaded at x 11, y 24; move it to x 3 so
        # columns 0-2 of DNDB and the Trash stay uncovered.
        key("o")
        word(48, 27, "SD:", True)
        cells2 = [(x + 12, y + 8) for x, y in cells]
        cell = find("DNDA", cells2)
        go(cell[0] + 16, cell[1] - 24)
        double_click()
        word(48, 27, "SD:/DNDA", True)
        window_to(80, 30, -32)                  # x 11 -> 3
        word(16, 27, "SD:/DNDA", True)
        # DNDA, sorted: .., ICON.APP, BIG.TXT / CLASH, COPYME, JUNK / fillers.
        grid = {name: (x, y) for name, (x, y) in zip(
            ("..", "ICON.APP", "BIG.TXT", "CLASH.TXT", "COPYME.TXT", "JUNK.TXT"),
            [(x - 32, y) for x, y in cells2])}
        for name in ("ICON.APP", "COPYME.TXT", "JUNK.TXT"):
            word(*grid[name], name, blue=True)

        def icon(name):
            x, y = grid[name]
            return x + 16, y - 24

        time.sleep(1)
        assert opens.take(), f"{mode}: no open of ICON.APP seen: the watch is not working"
        target = (4, 120)                       # DNDB's uncovered strip

        # A plain press is still a click: nothing is copied or asked.
        go(*icon("COPYME.TXT"))
        key("space")
        time.sleep(1)
        assert not (b / "COPYME.TXT").exists(), f"{mode}: a click copied the file"
        assert not has(screen(), 56, 87, "Destination not free"), f"{mode}: a click dropped"

        # Copy: identical bytes, and only DNDB's listing changes.
        drag(*icon("COPYME.TXT"), *target)
        wait(lambda s: (b / "COPYME.TXT").exists() and
             (b / "COPYME.TXT").read_bytes() == TEXT, f"{mode}: copy into DNDB differs", 30)
        assert not (b / "GBCOPY.TMP").exists()
        key("ctrl+w")
        word(4, 19, "SD:/DNDB", True)
        word(168, 64, "COPYME.TXT", blue=True)  # DNDB: .., CLASH, COPYME
        key("ctrl+w")
        word(16, 27, "SD:/DNDA", True)

        # A name already in DNDB is refused and left as it was.
        drag(*icon("CLASH.TXT"), *target)
        word(56, 87, "Destination not free")
        key("Escape")
        gone(56, 87, "Destination not free", blue=False)
        assert (b / "CLASH.TXT").read_bytes() == b"already in DNDB\r\n"

        # Cancelling a copy leaves neither the file nor its temporary copy.
        drag(*icon("BIG.TXT"), *target)
        word(64, 86, "Copying file")
        time.sleep(.5)
        key("Escape")
        gone(64, 86, "Copying file", blue=False)
        time.sleep(.5)
        assert not (b / "BIG.TXT").exists() and not (b / "GBCOPY.TMP").exists(), \
            f"{mode}: the cancelled copy left {sorted(p.name for p in b.iterdir())}"

        # Scrolling down a row and back plots the cached icon again.
        go(20, 184)
        key("space")
        gone(*grid["ICON.APP"], "ICON.APP")
        go(20, 40)
        key("space")
        word(*grid["ICON.APP"], "ICON.APP", blue=True)
        time.sleep(1)
        reread = opens.take()
        assert not reread, f"{mode}: dragging or scrolling reread ICON.APP {reread} times"

        # Trash: the confirmation names the file. Cancel keeps it.
        popup = ((132 if vga else 52) * 4 + 4, 106)
        drag(*icon("JUNK.TXT"), trash[0] + 4, trash[1] + 12)
        word(*popup, "Delete JUNK.TXT")
        word(popup[0], popup[1] + 12, "Cancel")
        key("c")
        gone(*popup, "Delete JUNK.TXT", blue=False)
        time.sleep(.5)
        assert (a / "JUNK.TXT").exists(), f"{mode}: Cancel deleted the file"
        word(*grid["JUNK.TXT"], "JUNK.TXT", blue=True)
        # Delete removes it, and DNDA's listing drops it.
        drag(*icon("JUNK.TXT"), trash[0] + 4, trash[1] + 12)
        word(*popup, "Delete JUNK.TXT")
        key("d")
        wait(lambda s: not (a / "JUNK.TXT").exists(), f"{mode}: Delete kept the file", 15)
        gone(*grid["JUNK.TXT"], "JUNK.TXT")
        assert (a / "COPYME.TXT").read_bytes() == TEXT
        time.sleep(1)
        assert opens.take(), f"{mode}: DNDA's listing was not refreshed after the delete"

        key("Escape")
        word(4, 19, "SD:/DNDB", True)
        key("Escape")
        word(40, 0, "System")
        exit_to_mos(key, wait)
        print(f"Agon Files {mode}: drag copies byte-exact, refuses a name clash, cancels "
              "cleanly; Trash names the file, Cancel keeps it, Delete removes it; no icon "
              "reread while dragging or scrolling", flush=True)
    cfg.unlink()
    for folder in (sd / "DNDA", sd / "DNDB"):
        for p in folder.iterdir():
            p.unlink()
        folder.rmdir()


def free_space(image, launch, key, screen, wait, matches, font):
    """On a FAT image, the Files title shows what MOS reports as free."""
    out = subprocess.check_output(["mdir", "-i", str(image), "::/"]).decode()
    kib = min(int(re.search(r"([\d ]+) bytes free", out).group(1).replace(" ", "")) // 1024,
              65535)
    text = (">63MiB" if kib == 65535 else f"{kib >> 10}MiB" if kib >= 1024 else f"{kib}KiB")
    title = f"SD: {text} free"
    launch()
    wait(lambda s: matches(s, font, 40, 0, "System"), "no desktop", 30)
    key("f")
    fat = os.environ["AGON_FREE_ONLY"].upper()
    wait(lambda s: matches(s, font, 36, 19, title, True),
         f"Files title is not {title!r} on a {fat} card", 30)
    print(f"Agon Files: MOS reports free space on a {fat} card ({title})", flush=True)
