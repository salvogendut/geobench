"""ICONED on Agon: run inside the Fab harness (make test-agon-iconed), on its
disposable card only. Every check reads pixels or card bytes; nothing trusts
the editor's own report. Coordinates are native pixels in either mode."""
import time
from PIL import Image

PENS = ((0, 0, 170), (255, 255, 255), (0, 0, 0), (255, 0, 0))
CANVAS = (12, 30)            # (ox + 1) columns, oy + 16 lines for the default window
PEN2, PEN3 = (142, 57), (142, 66)   # third and fourth palette swatches
UNDO = (150, 103)
PREV, NEXT = (148, 82), (158, 82)
PREVIEW = (144, 114)         # 32 x 32 preview, centred in an 8 x 32 cell
SWATCH_X, SWATCH_Y = 148, 37         # pen 0's selection-frame top; one pen per 9 lines
MENU = (44, 3)


def ist_slot(data, k):
    off = data[16 + 4 * k] | data[17 + 4 * k] << 8
    return off, data[18 + 4 * k], data[19 + 4 * k]


def ist_pens(data, k):
    off, wb, h = ist_slot(data, k)
    return [[(data[off + y * wb + x // 4] >> (7 - x % 4) & 1)
             | (data[off + y * wb + x // 4] >> (3 - x % 4) & 1) << 1
             for x in range(wb * 4)] for y in range(h)]


def set_ist_pen(data, k, x, y, pen):
    off, wb, _ = ist_slot(data, k)
    i, bit = off + y * wb + x // 4, x % 4
    data[i] &= ~(1 << (7 - bit) | 1 << (3 - bit)) & 255
    data[i] |= (pen & 1) << (7 - bit) | (pen >> 1 & 1) << (3 - bit)


def spr_pens(data):
    out = []
    for y in range(16):
        row = []
        for x in range(16):
            at, bit = (0 if x < 8 else 16) + y, 0x80 >> (x & 7)
            row.append(1 if data[2 + at] & bit else 3 if data[34 + at] & bit else 0)
        out.append(row)
    return out


def exercise(sd, launch, key, run, screen, wait, matches, font, double_click, move):
    from agon_effects_smoke import exit_to_mos
    gb = sd / "GBENCH"
    refined, pointer = (gb / "REFINED.IST").read_bytes(), (gb / "POINTER.SPR").read_bytes()
    default = (gb / "DEFAULT.IST").read_bytes()
    bad = bytearray(refined)
    bad[16 + 12:18 + 12] = b"\xf0\xff"            # slot 3 starts past the end
    for command, w, h in (("geobench", 320, 240), ("gbvga", 640, 480)):
        for name in ("NEW1.IST", "NEWPTR.SPR"):
            (sd / name).unlink(missing_ok=True)
        (sd / "MYICONS.IST").write_bytes(refined)
        (sd / "MYPTR.SPR").write_bytes(pointer)
        (sd / "ZBAD.IST").write_bytes(bytes(bad))
        pos = [16, 16]
        ybase = [0]                                # window displacement after a drag

        def native(s):
            return s.resize((w, h), Image.Resampling.NEAREST)

        def has(s, x, y, text, selected=False, blue=False):
            return matches(native(s).crop((x, y, x + 320, y + 240)), font, 0, 0, text,
                           selected, blue)

        def word(x, y, text, selected=False, timeout=20):
            return wait(lambda s: has(s, x, y, text, selected),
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
            """Clamp the pointer at the top-left. GEOBENCH can miss an arrow tap
            while it loads an app, and the next click then lands 8 px out."""
            move("Left", pos[0] // 8 + 3)
            move("Up", pos[1] // 8 + 3)
            pos[0] = pos[1] = 0

        def park():
            point(200, 196 - ybase[0])             # off the editor and preview

        def grid_ok(cells, origin, size=4):
            ox, oy = origin[0], origin[1] + ybase[0]
            def check(s):
                im = native(s)
                for cy, row in enumerate(cells):
                    for cx, pen in enumerate(row):
                        for dy in range(size):
                            for dx in range(size):
                                if im.getpixel((ox + cx * size + dx, oy + cy * size + dy)) != PENS[pen]:
                                    return False
                return True
            return check

        def editor(cells, what):
            park()
            gw, gh = len(cells[0]), len(cells)
            preview = (PREVIEW[0] + (8 - gw // 4) // 2 * 4, PREVIEW[1] + (32 - gh) // 2)
            wait(lambda s: grid_ok(cells, CANVAS)(s) and grid_ok(cells, preview, 1)(s),
                 f"{command}: {what}: canvas or preview differs", 20)

        def palette(selected, pen2=True):
            """Only `selected` has the red frame; pen 2 is black or an empty slot."""
            def check(s):
                im = native(s)
                px = lambda pen, d: im.getpixel((SWATCH_X, SWATCH_Y + 9 * pen + d + ybase[0]))
                if pen2 != (px(2, 4) == PENS[2]):
                    return False
                if not pen2 and any(px(2, d) != PENS[0] for d in range(9)):
                    return False
                return all(px(pen, 0) == PENS[3 if pen == selected else 0]
                           for pen in range(4) if pen2 or pen != 2)
            return check

        def open_root(name):
            """Double-click a root entry, found by its label: cards differ."""
            cells = [(x, y) for y in (64, 108, 152) for x in (48, 124, 200)]
            cell = lambda s: next((c for c in cells if has(s, *c, name, blue=True)), None)
            x, y = cell(wait(lambda s: cell(s) is not None, f"{command}: no {name} in Files"))
            point(x + 16, y - 24)               # two presses; a third would reach ICONED
            double_click()
            title(name)
            home()

        def title(name):
            word(12, 17 + ybase[0], name, True)

        def menu(item):
            home()
            click(MENU[0], MENU[1] - ybase[0])
            word(44, 22, "Open")                    # "New" lies under the pointer
            key(str(item))

        def pick(name, folder=False):
            x = 68 if folder else 74
            def row(s):
                return next((r for r in range(6) if has(s, x, 67 + 12 * r, name)), None)
            shot = wait(lambda s: row(s) is not None, f"{command}: picker lacks {name}")
            key(str(row(shot) + 1))

        def save_as(name, folder=None):
            menu(4)
            word(56, 41, "Save in folder")
            if folder:
                pick(folder, True)
                word(56, 54, "/" + folder.strip("[]"))
            key("Return")
            word(80, 85, "Save as:")
            run("xdotool", "type", "--delay", "100", name)
            key("Return")

        launch(command)
        word(40, 0, "System")
        key("f")
        word(36, 19, "Disk C", True)
        open_root("MYICONS.IST")
        slot0, slot1 = ist_pens(refined, 0), ist_pens(refined, 1)
        editor(slot0, "IST slot 1 on open")

        # Paint, undo it, paint the neighbour; edit slot 2; return to slot 1.
        click(*PEN3)
        click(CANVAS[0] + 1, CANVAS[1] + 1)
        edited = [row[:] for row in slot0]
        edited[0][0] = 3
        editor(edited, "first paint")
        click(*UNDO)
        editor(slot0, "undo")
        click(CANVAS[0] + 5, CANVAS[1] + 1)
        edited = [row[:] for row in slot0]
        edited[0][1] = 3
        click(*NEXT)
        editor(slot1, "Next to slot 2")
        click(CANVAS[0] + 1, CANVAS[1] + 1)
        slot1_edit = [row[:] for row in slot1]
        slot1_edit[0][0] = 3
        editor(slot1_edit, "slot 2 paint")
        click(*PREV)
        editor(edited, "Prev keeps the slot 1 edit")

        # Save As writes exactly the intended bits; the source is unchanged.
        save_as("new1")
        expect = bytearray(refined)
        set_ist_pen(expect, 0, 1, 0, 3)
        set_ist_pen(expect, 1, 0, 0, 3)
        wait(lambda _: (sd / "NEW1.IST").exists()
             and (sd / "NEW1.IST").read_bytes() == bytes(expect),
             f"{command}: NEW1.IST is not the original plus two pixels")
        assert (sd / "MYICONS.IST").read_bytes() == refined
        title("NEW1.IST")

        # The boot set cannot be replaced, and the save target is kept.
        save_as("default", "[GBENCH]")
        word(96, 86, "DEFAULT.IST is protected:")
        key("space")
        title("NEW1.IST")
        assert (gb / "DEFAULT.IST").read_bytes() == default
        assert not [p for p in gb.iterdir() if p.name.startswith("GBICON")]

        # Undo after Save leaves the canvas unlike the file, so closing asks;
        # saving then and reopening shows the pixel as it was.
        new1 = bytes(expect)
        click(CANVAS[0] + 9, CANVAS[1] + 1)
        expect = bytearray(new1)
        set_ist_pen(expect, 0, 2, 0, 3)
        menu(3)
        wait(lambda _: (sd / "NEW1.IST").read_bytes() == bytes(expect),
             f"{command}: Save did not add the third pixel")
        click(*UNDO)
        editor(edited, "Undo after Save")
        key("Escape")
        word(116, 92, "Save")
        key("1")
        word(36, 19, "Disk C", True)
        wait(lambda _: (sd / "NEW1.IST").read_bytes() == new1,
             f"{command}: closing with Save kept the undone pixel")
        open_root("NEW1.IST")
        editor(edited, "reopened after Undo and Save")

        # A corrupt set is rejected without disturbing the open document.
        menu(2)
        word(56, 41, "Open file")
        pick("ZBAD.IST")
        word(96, 86, "Cannot open: not an icon")
        key("space")
        title("NEW1.IST")
        editor(edited, "after a failed Open")

        # Every pen serves an icon set. A cursor has no plane for pen 2: opening
        # one drops that selection, its slot is empty, and clicking it selects
        # nothing, so a transparent cell paints with pen 1 (then undone).
        click(*PEN2)
        park()
        wait(palette(2), f"{command}: pen 2 is not selectable for an icon set")

        # The 66-byte cursor: hotspot preserved, one pixel moves to the fill plane.
        menu(2)
        word(56, 41, "Open file")
        pick("MYPTR.SPR")
        title("MYPTR.SPR")
        cursor = spr_pens(pointer)
        editor(cursor, "cursor on open")
        wait(palette(1, False), f"{command}: a cursor still offers pen 2")
        clear = next((x, y) for y in range(16) for x in range(16) if not cursor[y][x])
        click(*PEN2)
        click(CANVAS[0] + 4 * clear[0] + 1, CANVAS[1] + 4 * clear[1] + 1)
        painted = [row[:] for row in cursor]
        painted[clear[1]][clear[0]] = 1
        editor(painted, "pen 2 click ignored for a cursor")
        wait(palette(1, False), f"{command}: pen 2 became selectable for a cursor")
        click(*UNDO)
        editor(cursor, "cursor undo")
        click(*PEN3)
        click(CANVAS[0] + 1, CANVAS[1] + 1)
        save_as("newptr")
        expect = bytearray(pointer)
        expect[2] &= 0x7f
        expect[34] |= 0x80
        wait(lambda _: (sd / "NEWPTR.SPR").exists()
             and (sd / "NEWPTR.SPR").read_bytes() == bytes(expect),
             f"{command}: NEWPTR.SPR is not the cursor plus one fill pixel")
        title("NEWPTR.SPR")
        cursor[0][0] = 3

        if w == 640:
            # Drag the editor's title bar until the canvas lies below line 255.
            point(100, 17)
            run("xdotool", "keydown", "space")
            time.sleep(.15)
            try:
                move("Down", 30)
            finally:
                run("xdotool", "keyup", "space")
            pos[1] += 240
            ybase[0] = 240
            title("NEWPTR.SPR")
            editor(cursor, "below scanline 255")
            click(CANVAS[0] + 9, CANVAS[1] + 1)
            cursor[0][2] = 3
            editor(cursor, "paint below scanline 255")

        # Dirty close: Cancel keeps the editor; Don't Save discards the edit.
        click(CANVAS[0] + 13, CANVAS[1] + 13)
        key("Escape")
        word(116, 92, "Save")
        key("3")
        title("NEWPTR.SPR")
        key("Escape")
        word(116, 92, "Save")
        key("2")
        word(36, 19, "Disk C", True)
        assert (sd / "NEWPTR.SPR").read_bytes() == bytes(expect)
        assert not [p for p in sd.iterdir() if p.name.startswith("GBICON")]
        key("Escape")
        exit_to_mos(key, wait)
        print(f"Agon ICONED: {w}x{h} open from Files, canvas and preview, paint/undo, "
              "slot navigation, byte-exact Save As, DEFAULT.IST protection, Undo after "
              "Save, failed Open, cursor hotspot and pen 2" + (", below line 255" if w == 640 else "")
              + " and dirty close OK", flush=True)
