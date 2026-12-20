"""Embedded APP icons on Agon: run inside the Fab harness
(make test-agon-appicon), on its disposable card only. Every check reads
pixels or card bytes; nothing trusts the editor's own report. Coordinates
are native pixels in either mode.

Files: in /ICONS7 a dual-variant app shows its 16-colour icon in the icon
and list views, also after a gap before that icon. A v1 app, an invalid
16-colour entry and a file ending in that gap show the portable icon; a
file ending where the 16-colour bitmap starts or inside it, and a
headerless app, show the generic one. Double-clicking an app the loader
refuses (cut short here, and later the CPC build in /APPED) opens nothing
and reports it.

ICONED, in /APPED: opened from an icon set there, it refuses an app whose
directory is cut short and a 66-byte headerless app (a cursor's size), and
keeps the set. A cursor whose artwork spells GBAP opens, saves exactly and
reopens, and one whose bytes start like an icon set opens as a cursor. File > Open edits a copy of
FORMREF. A portable pixel and two 16-colour pixels (Next) are kept
across Prev, and Save writes exactly those bits. The Files window behind,
at that folder, then shows the new icon, and the app still launches. A
save that cannot create its temp file leaves the file and the other save's
temp as they were; Cancel keeps the editor, Don't Save leaves the file,
and the app launches again. Save As over another app is refused and leaves both files as they were;
Save As to a new name keeps .APP and that copy launches. A
13,528-byte Mahjong copy is saved whole with one pixel changed, and
launches. At 640x480 the 16-colour canvas is also painted below line 255."""
import os
import struct
import time
from pathlib import Path
from PIL import Image

from agon_pen16 import pens16, codec7_pen

PENS = ((0, 0, 170), (255, 255, 255), (0, 0, 0), (255, 0, 0))
CANVAS = (12, 30)
PEN2, PEN3 = (142, 57), (142, 66)
UNDO = (150, 103)
PREV, NEXT = (148, 82), (158, 82)
PREVIEW = (144, 114)
MENU = (44, 3)
SW16 = (140, 38)              # 16-colour swatch 0: 12 x 7, a 4 x 4 grid of 12 x 9 steps
ICON_APP = 9                  # Files' generic APP slot


def swatch16(pen):
    return SW16[0] + 12 * (pen % 4) + 4, SW16[1] + 9 * (pen // 4) + 3


def portable_pen(art, x, y):
    b = art[y * 8 + x // 4] >> (3 - x % 4)
    return (b >> 4 & 1) | (b & 1) << 1


def set_portable(data, off, x, y, pen):
    i, bit = off + y * 8 + x // 4, x % 4
    data[i] &= ~(1 << (7 - bit) | 1 << (3 - bit)) & 255
    data[i] |= (pen & 1) << (7 - bit) | (pen >> 1 & 1) << (3 - bit)


def content(path):
    """A file's bytes, or None while a save has it renamed away."""
    try:
        return path.read_bytes()
    except FileNotFoundError:
        return None


def cursor_pen(data, x, y):
    """Agon cursor: hotspot, then outline and fill planes, left 8 columns first."""
    at, bit = (0 if x < 8 else 16) + y, 0x80 >> (x & 7)
    return 1 if data[2 + at] & bit else 3 if data[34 + at] & bit else 0


def set_codec7(data, off, x, y, pen):
    i = off + y * 16 + x // 2
    data[i] = (data[i] & 0xF0) | pen if x & 1 else (data[i] & 0x0F) | pen << 4


def exercise(sd, launch, key, run, screen, wait, matches, font, double_click, move):
    from agon_effects_smoke import exit_to_mos
    gb = sd / "GBENCH"
    formref, notepad = (gb / "FORMREF.APP").read_bytes(), (gb / "NOTEPAD.APP").read_bytes()
    mahjong, sndtest = (gb / "MAHJONG.APP").read_bytes(), (gb / "SNDTEST.APP").read_bytes()
    ist = (gb / "DEFAULT.IST").read_bytes()
    cpc_notepad = Path("QA/CPC/CARD/GBENCH/NOTEPAD.APP").read_bytes()
    assert cpc_notepad[3:8] == b"GBAP\x01" and cpc_notepad != notepad
    assert formref[3:9] == b"GBAP\x02\x02" and formref[24] == 7 and formref[30:32] == b"\x20\x01"
    p16 = pens16()

    # /ICONS7: Files' variants, all 11-character names, sorted as listed.
    bad = bytearray(formref); bad[24] = 3                      # unknown second codec
    gap = bytearray(formref[:288]) + bytes(16) + formref[288:]
    gap[1:3] = b"\x30\x43"; gap[10:12] = b"\x30\x03"; gap[30:32] = b"\x30\x01"
    variants = {"BADSEVN.APP": (bytes(bad), "portable"), "CUTSEVN.APP": (formref[:600], "generic"),
                "ENDFOUR.APP": (formref[:288], "generic"), "ENDGAPS.APP": (bytes(gap[:300]), "portable"),
                "FORMREF.APP": (formref, "16"),
                "GAPSEVN.APP": (bytes(gap), "16"), "NOHEADR.APP": (sndtest, "generic"),
                "NOTEPAD.APP": (notepad, "v1")}

    for command, w, h in (("geobench", 320, 240), ("gbvga", 640, 480)):
        icons7, apped = sd / "ICONS7", sd / "APPED"
        for folder in (icons7, apped):
            folder.mkdir(exist_ok=True)
            for p in folder.iterdir():
                p.unlink()
        for name, (data, _) in variants.items():
            (icons7 / name).write_bytes(data)
        (apped / "AICONS.IST").write_bytes((gb / "REFINED.IST").read_bytes())
        (apped / "FORMREF.APP").write_bytes(formref)
        (apped / "MAHJONG.APP").write_bytes(mahjong)
        (apped / "WRONGTG.APP").write_bytes(cpc_notepad)
        pos = [16, 16]
        ybase = [0]

        def native(s):
            return s.resize((w, h), Image.Resampling.NEAREST)

        def snap(name):
            """Keep a screenshot of a step when AGON_CAPTURE_DIR is set."""
            if capture := os.environ.get("AGON_CAPTURE_DIR"):
                Path(capture).mkdir(parents=True, exist_ok=True)
                time.sleep(.5)
                native(screen()).save(Path(capture, f"appicon-{w}-{name}.png"))

        def has_n(im, x, y, text, selected=False, blue=False):
            return matches(im.crop((x, y, x + 320, y + 240)), font, 0, 0, text, selected, blue)

        def has(s, x, y, text, selected=False, blue=False):
            return has_n(native(s), x, y, text, selected, blue)

        def word(x, y, text, selected=False, blue=False, timeout=20):
            return wait(lambda s: has(s, x, y, text, selected, blue),
                        f"{command}: missing {text!r} at {x},{y}", timeout)

        def point(x, y):
            y += ybase[0]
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

        def park():
            point(200, 196 - ybase[0])

        def cell(name):
            """A Files icon-view entry by its label (at the cell's left edge;
            ".." is centred): returns the corner of the cell's icon, at
            (68 + 76c, 31 + 44r). Deselecting a cell erases its frame, which
            also erases part of the label's first character, so a longer
            label is matched from its second."""
            skip = 1 if len(name) > 2 else 0
            def find(s):
                im = native(s)
                for r, y in enumerate((64, 108, 152)):
                    for c in range(3):
                        for x in range(46 + 76 * c, 122 + 76 * c - 6 * len(name) + 1):
                            if has_n(im, x + 6 * skip, y, name[skip:], blue=True):
                                return 68 + 76 * c, 31 + 44 * r
                return None
            return find(wait(lambda s: find(s) is not None, f"{command}: {name} missing from Files"))

        def enter(name):
            """Double-click a folder or app in the Files icon view."""
            home()
            x, y = cell(name)
            point(x + 16, y + 9)
            double_click()

        def pixels(x, y, rows, pen_at, pens):
            def check(s):
                im = native(s)
                return all(im.getpixel((x + dx, y + dy)) == pens[pen_at(dx, dy)]
                           for dy in range(rows) for dx in range(32))
            return check

        error_footer = [None]

        def refused(name):
            """Double-clicking an app the loader refuses opens nothing: only
            the footer changes (the MOS-font error), not the windows. The
            error stays until the footer is redrawn, so it must not be
            showing already."""
            home()
            x, y = cell(name)
            point(x + 16, y + 9)
            key("space")                                        # select it first
            time.sleep(1)
            ref = native(screen())
            footer, rest = (0, h - 8, w, h), (0, 10, w, h - 8)   # the bar clock may tick
            assert ref.crop(footer).tobytes() != error_footer[0], \
                f"{command}: the footer already shows an error before {name}"
            double_click()
            wait(lambda s: native(s).crop(footer).tobytes() != ref.crop(footer).tobytes(),
                 f"{command}: {name}: no load error")
            time.sleep(1.5)
            now = native(screen())
            assert now.crop(rest).tobytes() == ref.crop(rest).tobytes(), \
                f"{command}: the refused {name} opened a window"
            error_footer[0] = now.crop(footer).tobytes()

        def generic_pen(half):
            start, wb, ih = struct.unpack_from("<HBB", ist, 16 + 4 * ICON_APP)
            first = (ih - 16) // 2 if half and ih > 16 else 0
            return lambda dx, dy: (portable_pen(ist[start + (first + dy) * wb:], dx, 0)
                                   if dx < wb * 4 else 0)

        def icon_check(kind, data, half):
            first = 8 if half else 0
            if kind == "16":
                off = data[30] | data[31] << 8
                return (lambda dx, dy: codec7_pen(data[off:off + 512], dx, dy + first)), p16
            if kind in ("portable", "v1"):
                off = 16 if kind == "v1" else 32
                return (lambda dx, dy: portable_pen(data[off:off + 256], dx, dy + first)), PENS
            return generic_pen(half), PENS

        def shows(x, y, kind, data, half, what):
            park()                                              # the pointer covers pixels
            pen_at, pens = icon_check(kind, data, half)
            wait(pixels(x, y, 16 if half else 32, pen_at, pens),
                 f"{command}: {what} is not its {kind} icon", 20)

        launch(command)
        word(40, 0, "System")
        key("f")
        word(36, 19, "Disk C", True)

        # Files: every variant in the icon view, then the list view's halves.
        enter("ICONS7")
        word(36, 19, "Disk C/ICONS7", True)
        for name, (data, kind) in variants.items():
            shows(*cell(name), kind, data, False, name)
        home()
        point(72, 0); key("space"); word(72, 22, "List"); key("2")
        for row, name in enumerate(("BADSEVN.APP", "CUTSEVN.APP", "ENDFOUR.APP",
                                    "ENDGAPS.APP", "FORMREF.APP"), 1):
            word(84, 36 + 18 * row, name, blue=True)
            data, kind = variants[name]
            shows(48, 31 + 18 * row, kind, data, True, f"{name} in the list view")
        point(72, 0); key("space"); word(72, 10, "Icons"); key("1")
        refused("CUTSEVN.APP")
        word(36, 19, "Disk C/ICONS7", True)
        enter("..")
        word(36, 19, "Disk C", True)

        # ICONED from an icon set in /APPED, so Files stays at that folder.
        enter("APPED")
        word(36, 19, "Disk C/APPED", True)
        enter("AICONS.IST")
        word(12, 17, "AICONS.IST", True)

        def menu(item):
            home()
            click(MENU[0], MENU[1] - ybase[0])
            word(44, 22, "Open")
            key(str(item))

        def pick(name):
            def row(s):
                return next((r for r in range(6) if has(s, 74, 67 + 12 * r, name)), None)
            shot = wait(lambda s: row(s) is not None, f"{command}: picker lacks {name}")
            key(str(row(shot) + 1))

        def open_doc(name):
            menu(2)
            word(56, 41, "Open file")
            pick(name)
            word(12, 17 + ybase[0], name, True)

        def canvas(pen_at, pens, what, size=32):
            park()
            ox, oy = CANVAS[0], CANVAS[1] + ybase[0]
            px = PREVIEW[0] + (8 - size // 4) // 2 * 4                # centred in 8 x 32
            py = PREVIEW[1] + (32 - size) // 2 + ybase[0]
            def check(s):
                im = native(s)
                for cy in range(size):
                    for cx in range(size):
                        want = pens[pen_at(cx, cy)]
                        if im.getpixel((px + cx, py + cy)) != want:
                            return False
                        if any(im.getpixel((ox + 4 * cx + d, oy + 4 * cy + d)) != want
                               for d in (0, 3)):
                            return False
                return True
            wait(check, f"{command}: {what}: canvas or preview differs", 20)

        def swatches16():
            """Each pen's swatch shows its colour between the frame's columns."""
            park()
            def check(s):
                im = native(s)
                return all(im.getpixel((SW16[0] + 12 * (k % 4) + 4 + dx,
                                        SW16[1] + 9 * (k // 4) + 1 + dy + ybase[0])) == p16[k]
                           for k in range(16) for dx in range(4) for dy in range(5))
            wait(check, f"{command}: the 16-colour palette differs")

        def grid_cleared():
            """After a 16-colour icon, nothing is left right of the four pens."""
            park()
            def check(s):
                im = native(s)
                return all(im.getpixel((x, y + ybase[0])) == PENS[0]
                           for x in range(SW16[0] + 16, SW16[0] + 48)
                           for y in range(SW16[1] - 1, SW16[1] + 35))
            wait(check, f"{command}: the 16-colour palette was left beside the four pens")

        def select(x, y, frame):
            """Click a swatch, then wait for its red selection frame: arrow
            taps sent while ICONED redraws the palette can be lost."""
            home()
            click(x, y)
            wait(lambda s: native(s).getpixel((frame[0], frame[1] + ybase[0])) == PENS[3],
                 f"{command}: the swatch at {x},{y} was not selected")

        def pen4(pen):
            select(*(PEN2 if pen == 2 else PEN3), (148, 37 + 9 * pen))

        def pen16(pen):
            x, y = SW16[0] + 12 * (pen % 4), SW16[1] + 9 * (pen // 4)
            select(*swatch16(pen), (x + 5, y - 1))

        def portable_of(data, off):
            return lambda x, y: portable_pen(data[off:off + 256], x, y)

        def codec7_of(data, off):
            return lambda x, y: codec7_pen(data[off:off + 512], x, y)

        def stored(path, data, what):
            """path holds data, and the save's temp and backup are gone."""
            wait(lambda _: content(path) == data
                 and not [p for p in apped.iterdir() if p.name.startswith("GBICON")],
                 f"{command}: {what}")

        def editor_pixels():
            park()
            time.sleep(.5)
            box = (CANVAS[0], CANVAS[1] + ybase[0], PREVIEW[0] + 32, PREVIEW[1] + 32 + ybase[0])
            return native(screen()).crop(box).tobytes()

        set_pixels = editor_pixels()
        for name, data in (("BADDIR.APP", formref[:24]),               # directory cut short
                           ("TINY.APP", (gb / "POINTER.SPR").read_bytes())):  # cursor-sized
            (apped / name).write_bytes(data)
            menu(2)
            word(56, 41, "Open file")
            pick(name)
            word(96, 86, "Cannot open: not an icon")
            key("space")
            word(12, 17, "AICONS.IST", True)
            assert editor_pixels() == set_pixels, f"{command}: refusing {name} changed the editor"
            (apped / name).unlink()

        # A cursor is all artwork after its hotspot: GBAP in the outline plane
        # (rows 1-4) is pixels. It opens, saves exactly and reopens.
        sig = bytearray(66)
        sig[3:7] = b"GBAP"
        sigptr = apped / "SIGPTR.SPR"
        sigptr.write_bytes(bytes(sig))
        open_doc("SIGPTR.SPR")
        canvas(lambda x, y: cursor_pen(sig, x, y), PENS, "GBAP-pattern cursor", 16)
        pen4(3)
        click(CANVAS[0] + 4 * 15 + 1, CANVAS[1] + 4 * 15 + 1)      # fill at (15,15)
        sig[34 + 16 + 15] |= 0x01
        menu(3)
        stored(sigptr, bytes(sig), "the GBAP-pattern cursor did not save exactly")
        open_doc("AICONS.IST")
        open_doc("SIGPTR.SPR")
        canvas(lambda x, y: cursor_pen(sig, x, y), PENS, "reopened GBAP-pattern cursor", 16)
        sigptr.unlink()
        # Bytes that start like an icon set still open as a cursor.
        gbis = bytearray(66)
        gbis[0:6] = b"GBIS\x02\x01"
        (apped / "GBISPTR.SPR").write_bytes(bytes(gbis))
        open_doc("GBISPTR.SPR")
        canvas(lambda x, y: cursor_pen(gbis, x, y), PENS, "GBIS-pattern cursor", 16)
        (apped / "GBISPTR.SPR").unlink()

        open_doc("FORMREF.APP")
        canvas(portable_of(formref, 32), PENS, "portable icon on open")
        word(140, 89, "1/2", blue=True)
        expect = bytearray(formref)
        pen4(3)
        click(CANVAS[0] + 1, CANVAS[1] + 1)
        set_portable(expect, 32, 0, 0, 3)
        canvas(portable_of(expect, 32), PENS, "portable paint")
        click(*NEXT)
        word(140, 89, "2/2", blue=True)
        canvas(codec7_of(expect, 288), p16, "16-colour icon after Next")
        swatches16()
        for x, pen in ((1, 9), (2, 13)):                         # olive, magenta
            pen16(pen)
            click(CANVAS[0] + 4 * x + 1, CANVAS[1] + 1)
            set_codec7(expect, 288, x, 0, pen)
        canvas(codec7_of(expect, 288), p16, "16-colour paint")
        click(*PREV)
        canvas(portable_of(expect, 32), PENS, "Prev keeps the portable edit")
        grid_cleared()
        menu(3)
        target = apped / "FORMREF.APP"


        stored(target, bytes(expect), "Save did not write exactly the three pixels")
        saved = bytes(expect)

        # Close: Files behind relisted /APPED and shows the new icon; it launches.
        key("Escape")
        word(36, 19, "Disk C/APPED", True)
        shows(*cell("FORMREF.APP"), "16", saved, False, "the saved FORMREF in Files")
        refused("WRONGTG.APP")                                  # closing ICONED redrew the footer
        enter("FORMREF.APP")
        word(88, 63, "GEOBENCH")
        key("Escape")
        word(36, 19, "Disk C/APPED", True)

        # A save that cannot create its temp leaves both files as they were.
        temp = apped / "GBICON.TMP"
        temp.write_bytes(b"another save")
        snap("1-files-before")
        enter("AICONS.IST")
        word(12, 17, "AICONS.IST", True)
        open_doc("FORMREF.APP")
        pen = 2 if portable_pen(saved[32:288], 3, 3) == 3 else 3
        pen4(pen)
        click(CANVAS[0] + 13, CANVAS[1] + 13)
        snap("2-painted")
        menu(3)
        word(96, 86, "Not saved - check the name,")
        snap("3-alert")
        key("space")
        word(12, 17, "FORMREF.APP *", True)
        snap("4-after-alert")
        assert target.read_bytes() == saved and temp.read_bytes() == b"another save"
        key("Escape")
        word(116, 92, "Save")
        snap("5-prompt")
        key("3")                                                # Cancel
        word(12, 17, "FORMREF.APP *", True)
        snap("6-cancelled")
        key("Escape")
        word(116, 92, "Save")
        key("2")                                                # Don't Save
        word(36, 19, "Disk C/APPED", True)
        snap("7-closed")
        assert target.read_bytes() == saved
        temp.unlink()
        enter("FORMREF.APP")
        word(88, 63, "GEOBENCH")
        key("Escape")
        word(36, 19, "Disk C/APPED", True)

        # Save As over another app is refused: it would replace that app's code.
        enter("AICONS.IST")
        word(12, 17, "AICONS.IST", True)
        open_doc("FORMREF.APP")

        def save_as(name):
            menu(4)
            word(56, 41, "Save in folder")
            key("Return")
            word(80, 85, "Save as:")
            run("xdotool", "type", "--delay", "100", name)
            key("Return")

        save_as("mahjong")
        word(96, 86, "Not saved: that app exists,")
        key("space")
        word(12, 17, "FORMREF.APP", True)
        assert target.read_bytes() == saved and (apped / "MAHJONG.APP").read_bytes() == mahjong
        assert not [p for p in apped.iterdir() if p.name.startswith("GBICON")]

        # Save As to a new name keeps .APP; the copy is byte-identical and launches.
        save_as("edited")
        word(12, 17, "EDITED.APP", True)
        stored(apped / "EDITED.APP", saved, "Save As did not write EDITED.APP")
        assert target.read_bytes() == saved

        # Mahjong: 13,528 bytes, saved whole with one pixel changed.
        open_doc("MAHJONG.APP")
        canvas(portable_of(mahjong, 16), PENS, "Mahjong icon")
        pen = 2 if portable_pen(mahjong[16:272], 5, 5) == 3 else 3
        pen4(pen)
        click(CANVAS[0] + 21, CANVAS[1] + 21)
        menu(3)
        big = bytearray(mahjong)
        set_portable(big, 16, 5, 5, pen)
        stored(apped / "MAHJONG.APP", bytes(big), "MAHJONG.APP is not the original plus one pixel")

        if w == 640:
            # The 16-colour canvas below line 255.
            open_doc("EDITED.APP")
            click(*NEXT)
            word(140, 89, "2/2", blue=True)
            point(100, 17)
            run("xdotool", "keydown", "space")
            time.sleep(.15)
            try:
                move("Down", 30)
            finally:
                run("xdotool", "keyup", "space")
            pos[1] += 240
            ybase[0] = 240
            word(12, 17 + 240, "EDITED.APP", True)
            low = bytearray(saved)
            canvas(codec7_of(low, 288), p16, "16-colour icon below line 255")
            pen16(4)
            click(CANVAS[0] + 13, CANVAS[1] + 1)
            set_codec7(low, 288, 3, 0, 4)
            canvas(codec7_of(low, 288), p16, "16-colour paint below line 255")
            key("Escape")
            word(116, 92, "Save")
            key("2")                                            # Don't Save
            ybase[0] = 0
        else:
            key("Escape")

        word(36, 19, "Disk C/APPED", True)
        for name, title in (("EDITED.APP", "GEOBENCH"), ("MAHJONG.APP", "Kana Mahjong")):
            enter(name)
            if title == "GEOBENCH":
                word(88, 63, title)
            else:
                word(4, 13, title, True)
            key("Escape")
            word(36, 19, "Disk C/APPED", True)
        assert not [p for p in apped.iterdir() if p.name.startswith("GBICON")]
        key("Escape")
        exit_to_mos(key, wait)
        print(f"Agon APP icons {w}x{h}: Files shows 16-colour, portable and generic icons in "
              "both views and opens no app the loader refuses; ICONED saves portable and 16-colour pixels exactly, Files relists, "
              "and edited apps launch; a failed save, Cancel and Don't Save keep the file; "
              "headerless and cut-short apps don't open; Save As refuses another app and "
              "keeps .APP; Mahjong saved whole"
              + (", 16-colour canvas below line 255" if w == 640 else ""), flush=True)
    for folder in (sd / "ICONS7", sd / "APPED"):
        for p in folder.iterdir():
            p.unlink()
        folder.rmdir()
