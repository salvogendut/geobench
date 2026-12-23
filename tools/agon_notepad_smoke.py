"""Notepad fullscreen keeps an edit intact: run inside the Fab harness
(make test-agon-notepad), on its disposable card only.

At 320x240 and 640x480, a scratch document opens from Files. View >
Fullscreen hides the top bar and window and shows the text from the
screen's top-left under a title band. There, typed text and Space go into
the document, the arrows move the caret (Left apart from Backspace), and a
click (Shift+Space) does nothing. Esc brings back the screen outside the
window exactly, and the window keeps its rectangle and shows the text, the
caret where it was left and the unsaved mark. Ctrl-Q in fullscreen leaves
and offers to save. After cancelling that, a key typed at once is still an
edit, and File > Exit offers Save, which writes exactly the text typed.
Coordinates are native pixels.

With session=True (make test-agon-session-live) the supervisor suspends the
desktop with Ctrl-Y and runs its child. AGON_SESSION_RESET=1 says the child
resets the Agon instead of returning (AGON_SESSION_CHILD=RESET): MOS boots
again, the card's autoexec.txt runs "suplive resume", the test answers Y,
and the same checks then apply to the resumed desktop. AGON_SESSION_GAME=path
makes a real program the child, on the disposable card only, at 320x240
alone; Steady Eddy quits with such a reset. A session pass ends by quitting
to MOS's prompt without its start-up banner: a reset there would pass the
ordinary prompt check. Run these with
AGON_VDP=build/fabvdp/vdp_fixed.so: stock Fab 1.2.6 can hang a program that
changes colour depth after the desktop (tools/fab_vdp_init.patch)."""
import os
import time
from pathlib import Path
from PIL import Image, ImageChops

# Notepad's default window (apps/notepad/main.c): byte columns and lines.
DEF_X, DEF_Y, DEF_W, DEF_H = 2, 14, 66, 158
TEXT = (16, 30)                 # first text row in the window, from TX_COL/TX_Y0
FS_TEXT = (8, 16)               # the same in fullscreen: the window is the screen
LINE = 10
PROMPT = (116, 92)              # "Save" in the Save/Discard/Cancel prompt
# The session test's Viewer (apps/viewer: column 9, line 17) on LOGO.PIC,
# its title, the middle of its picture, and a spot only Files covers.
VIEW_TITLE = (40, 20)
VIEW_PICTURE = (48, 40, 212, 180)
FILES_ONLY = (256, 60)


def exercise(sd, launch, key, run, screen, wait, matches, font, double_click, move, close_matches,
             session=False):
    from agon_effects_smoke import exit_to_mos
    from agon_viewer_smoke import config, POINTER
    folder = sd / "NPFS"
    folder.mkdir()
    doc = folder / "DRAFT.TXT"
    cfg = sd / "GEOBENCH.CFG"
    capture = os.environ.get("AGON_CAPTURE_DIR")
    game = os.environ.get("AGON_SESSION_GAME") if session else None
    reset = bool(game or os.environ.get("AGON_SESSION_RESET")) and session
    if game:
        (sd / "CLOBBER.BIN").write_bytes(Path(game).read_bytes())

    def no_failure():
        assert not (sd / "LIVE.FAIL").exists(), \
            f"supervisor failed stage {(sd / 'LIVE.FAIL').read_bytes()!r}"

    def answer_resume(mode):
        """The child reset the Agon: MOS boots and autoexec's "suplive resume"
        asks for Y. Answer once it is waiting, then wait for the restore."""
        record = sd / "LIVE.RUN"
        wait(lambda _: no_failure() or record.exists(),
             f"{mode}: the supervisor wrote no resume record", 600)
        time.sleep(8)                     # reset, MOS's boot, autoexec, build tag
        for _ in range(12):
            if not record.exists():
                break
            run("xdotool", "key", "--clearmodifiers", "y")
            until = time.monotonic() + 5
            while record.exists() and time.monotonic() < until:
                time.sleep(.2)
        assert not record.exists(), f"{mode}: the resume prompt did not take Y"
        ok = sd / "LIVE.OK"
        wait(lambda _: no_failure() or ok.exists(),
             f"{mode}: the resumed supervisor did not restore the desktop", 600)
        assert ok.read_bytes() == b"resumed.", ok.read_bytes()

    for vga in (False, True):
        if session:
            for name in ("LIVE.TMP", "LIVE.OK", "LIVE.FAIL", "LIVE.RUN"):
                (sd / name).unlink(missing_ok=True)
        doc.write_bytes(b"First line\nSecond line")
        if session:
            (folder / "LOGO.PIC").write_bytes((sd / "PICS/LOGO.PIC").read_bytes())
        cfg.write_bytes(config(vga))
        W, H = (640, 480) if vga else (320, 240)
        mode = f"{W}x{H}"
        rest = (0, H - 8)                 # the footer's left corner, no text there
        pos = [16, 16]

        def native(s):
            return s.resize((W, H), Image.Resampling.NEAREST)

        def has(s, x, y, text, selected=False, blue=False):
            return matches(native(s).crop((x, y, x + 320, y + 240)), font, 0, 0, text,
                           selected, blue)

        def word(x, y, text, selected=False, blue=False, message=None):
            try:
                return wait(lambda s: has(s, x, y, text, selected, blue),
                            f"{mode}: {message or f'missing {text!r} at {x},{y}'}", 30)
            except AssertionError:
                if capture:
                    Path(capture).mkdir(parents=True, exist_ok=True)
                    native(screen()).save(Path(capture, f"notepad-{W}-fail.png"))
                raise

        def pointer_at(s, x, y):
            im = native(s)
            return all(im.getpixel((x + dx, y + dy)) == (v,) * 3 for dx, dy, v in POINTER)

        def point(x, y):
            """Clamp at the top-left first, so a dropped tap can't make the
            position drift (see agon_viewer_smoke.py)."""
            move("Left", pos[0] // 8 + 3)
            move("Up", pos[1] // 8 + 3)
            for i, v in enumerate((x, y)):
                k = ("Right", "Down")[i]
                if v // 8:
                    move(k, v // 8)
                if v % 8:
                    run("xdotool", "key", "--repeat", str(v % 8), "--delay", "60", k)
                pos[i] = v

        def go(x, y):
            for attempt in range(5):
                point(x, y)
                try:
                    return wait(lambda s: pointer_at(s, x, y),
                                f"{mode}: pointer did not reach {x},{y}", 4)
                except AssertionError:
                    if attempt == 4:
                        raise

        def click(x, y):
            go(x, y)
            key("shift+space")            # Notepad has the keys: plain Space types

        def park():
            go(*rest)

        def cell(name):
            def find(s):
                return next(((x, y) for y in (64, 108, 152) for x in (48, 124, 200)
                             if has(s, x, y, name, blue=True)), None)
            return find(wait(find, f"{mode}: {name} missing from Files"))

        def typed(text):
            run("xdotool", "type", "--delay", "110", text)

        def window(lines, title):
            """The window at its own rectangle: title, close gadget, text."""
            word((DEF_X + 1) * 4, DEF_Y + 3, title, True,
                 message=f"window title is not {title!r} at its own place")
            wait(lambda s: close_matches(s, sd, (DEF_X + DEF_W) * 4 - 12, DEF_Y + 3, (W, H)),
                 f"{mode}: Notepad is not {DEF_W} columns wide at column {DEF_X}", 30)
            for i, text in enumerate(lines):
                word(TEXT[0], TEXT[1] + i * LINE, text, blue=True,
                     message=f"window line {i + 1} is not {text!r}")

        def fullscreen():
            s = wait(lambda s: any(has(s, x, 0, "View") for x in range(64, 160, 4)),
                     f"{mode}: Notepad offers no View menu", 30)
            view = next(x for x in range(64, 160, 4) if has(s, x, 0, "View"))
            click(view + 6, 3)
            wait(lambda s: any(has(s, x, 10, "llscreen") for x in range(view, view + 24)),
                 f"{mode}: View menu did not open", 30)   # the pointer covers its "Fu"
            key("1")
            word(FS_TEXT[0], 3, "DRAFT.TXT", blue=True,
                 message="fullscreen did not show the title band")
            word(FS_TEXT[0], H - 11, "Arrows move the caret.", blue=True,
                 message="fullscreen text does not reach the screen's bottom")
            assert not has(screen(), 40, 0, "File"), f"{mode}: the top bar is still shown"

        def full_lines(lines):
            for i, text in enumerate(lines):
                word(FS_TEXT[0], FS_TEXT[1] + i * LINE, text, blue=True,
                     message=f"fullscreen line {i + 1} is not {text!r}")

        launch()
        word(40, 0, "System")
        key("f")
        word(36, 19, "Disk C", True)
        go(*(c + d for c, d in zip(cell("NPFS"), (16, -24))))
        double_click()
        word(36, 19, "Disk C/NPFS", True)
        if session:
            # A Viewer under Files and Notepad: its picture is a VDP bitmap,
            # and a game destroys those. Crop it once it has streamed.
            go(*(c + d for c, d in zip(cell("LOGO.PIC"), (16, -24))))
            double_click()
            word(*VIEW_TITLE, "LOGO.PIC", True, message="Viewer did not open LOGO.PIC")
            park()
            last = [None]
            def streamed(s):
                crop = native(s).crop(VIEW_PICTURE)
                same = last[0] is not None and ImageChops.difference(crop, last[0]).getbbox() is None
                last[0] = crop
                time.sleep(1)
                return same
            wait(streamed, f"{mode}: the Viewer's picture did not settle", 30)
            picture = last[0]
            assert len(picture.getcolors(256)) > 2, f"{mode}: the Viewer shows no picture"
            click(*FILES_ONLY)                           # raise Files over it
            word(36, 19, "Disk C/NPFS", True, message="a click did not raise Files")
        go(*(c + d for c, d in zip(cell("DRAFT.TXT"), (16, -24))))
        double_click()
        window(("First line", "Second line"), "DRAFT.TXT")
        park()
        before = native(screen())
        box = (DEF_X * 4, DEF_Y, (DEF_X + DEF_W) * 4, DEF_Y + DEF_H)

        # Fullscreen from a clean document: the caret is at the end.
        fullscreen()
        full_lines(("First line", "Second line"))
        typed(" end")                                   # Space types here
        full_lines(("First line", "Second line end"))
        word(FS_TEXT[0], 3, "DRAFT.TXT *", blue=True, message="no unsaved mark in fullscreen")
        for k in ("Left", "Left", "Left"):
            key(k)
        typed("X")                                      # Left moved, it didn't delete
        full_lines(("First line", "Second line Xend"))
        key("Right")
        key("BackSpace")
        full_lines(("First line", "Second line Xnd"))
        key("Up")
        typed("!")                                      # end of the shorter line above
        key("Down")
        typed("Y")                                      # back under it, before the space
        full_lines(("First line!", "Second lineY Xnd"))
        key("shift+space")                              # a click: nothing to do
        time.sleep(1)
        full_lines(("First line!", "Second lineY Xnd"))

        # Esc: the screen outside the window as it was, the window at its
        # own rectangle with the edit, the unsaved mark and the caret.
        key("Escape")
        word(40, 0, "File", message="Esc did not leave fullscreen")
        window(("First line!", "Second lineY Xnd"), "DRAFT.TXT *")
        if game:
            def shot(name):
                if capture:
                    Path(capture).mkdir(parents=True, exist_ok=True)
                    screen().save(Path(capture, f"{name}.png"))
            def hold(name):                 # games poll the keyboard matrix
                run("xdotool", "keydown", name)
                time.sleep(.4)
                run("xdotool", "keyup", name)
            key("ctrl+y")
            started = time.monotonic()
            # The resume record is written once the checkpoint is verified,
            # just before the game is loaded.
            wait(lambda _: no_failure() or (sd / "LIVE.RUN").exists(),
                 f"{mode}: the supervisor wrote no resume record", 600)
            print(f"Agon supervisor game: checkpoint saved and {Path(game).name} started "
                  f"after {time.monotonic() - started:.0f} s", flush=True)
            checkpoint = (sd / "LIVE.TMP").read_bytes()
            assert len(checkpoint) == 263244
            memory = b"".join(checkpoint[64+i*1028:1088+i*1028] for i in range(256))
            assert memory[0x1350] == 3, "checkpoint lost a window"
            assert b"First line!\nSecond lineY Xnd" in memory, "unsaved text absent from snapshot"
            time.sleep(20)                  # loaded, past its title's start
            shot("game-title")
            hold("p")                       # Play Game: Esc quits only in play
            time.sleep(3)
            hold("space")                   # past the story
            time.sleep(4)
            shot("game-play")
            hold("Escape")                  # Steady Eddy resets the Agon
            shot("after-quit")
            answer_resume(mode)
            assert doc.read_bytes() == b"First line\nSecond line", "the document changed"
            window(("First line!", "Second lineY Xnd"), "DRAFT.TXT *")
            shot("resumed")
            print(f"Agon supervisor game: {Path(game).name} ran from the live desktop; it "
                  "reset the Agon when quit, and the desktop with its unsaved edit came "
                  "back after Y at the resume prompt", flush=True)
        elif reset:
            key("ctrl+y")
            answer_resume(mode)
        elif session:
            key("ctrl+y")
            erased = [False]
            def restored(s):
                # The child clears to black before the slow RAM restore.
                # Prove the redraw was needed, not just an intact old frame.
                colors = native(s).getdata()
                if sum(pixel == (0, 0, 0) for pixel in colors) > W * H * .98:
                    erased[0] = True
                assert not (sd / "LIVE.FAIL").exists(), f"supervisor failed stage {(sd / 'LIVE.FAIL').read_bytes()!r}"
                return (sd / "LIVE.OK").exists()
            wait(restored,
                 f"{mode}: supervisor did not finish restoration", 600)
            assert (sd / "LIVE.OK").read_bytes() == b"restored"
            assert erased[0], "native child did not visibly erase the desktop"
        if session:
            checkpoint = (sd / "LIVE.TMP").read_bytes()
            assert len(checkpoint) == 263244
            memory = b"".join(checkpoint[64+i*1028:1088+i*1028] for i in range(256))
            assert memory[0x1350] == (3 if session else 2), "checkpoint lost a window"
            assert b"First line!\nSecond lineY Xnd" in memory, "unsaved text absent from snapshot"
            assert doc.read_bytes() == b"First line\nSecond line", "test accidentally saved the document"
            window(("First line!", "Second lineY Xnd"), "DRAFT.TXT *")
            print(f"Agon supervisor {mode}: live Files, Viewer and unsaved Notepad "
                  + ("resumed after the child reset the Agon" if reset else "restored"),
                  flush=True)
        typed("Z")
        window(("First line!", "Second lineYZ Xnd"), "DRAFT.TXT *")
        park()

        def outside(s):
            d = ImageChops.difference(native(s), before)
            for b in (box, ((W // 4 - 13) * 4, 0, W, 8)):       # the window, the clock
                d.paste((0, 0, 0), b)
            return d.getbbox() is None
        try:
            wait(outside, f"{mode}: leaving fullscreen changed the screen outside Notepad", 30)
        except AssertionError:
            d = ImageChops.difference(native(screen()), before)
            if capture:
                Path(capture).mkdir(parents=True, exist_ok=True)
                before.save(Path(capture, f"notepad-{W}-before.png"))
                native(screen()).save(Path(capture, f"notepad-{W}-after.png"))
            raise AssertionError(f"{mode}: leaving fullscreen changed the screen outside "
                                 f"Notepad at {d.getbbox()}")

        # Ctrl-Q in fullscreen leaves and offers to save; cancel, type at
        # once: still an edit, so File > Exit offers Save, which writes it.
        fullscreen()
        full_lines(("First line!", "Second lineYZ Xnd"))
        key("ctrl+q")
        word(*PROMPT, "Save", message="Ctrl-Q in fullscreen offered no Save")
        run("xdotool", "key", "--clearmodifiers", "--delay", "0", "3", "w")   # Cancel, type
        window(("First line!", "Second lineYZw Xnd"), "DRAFT.TXT *")
        go(48, 3)
        key("shift+space")
        word(44, 58, "Exit", message="File menu did not open")
        key("5")
        word(*PROMPT, "Save", message="File > Exit offered no Save after a cancelled dialog")
        key("1")
        word(36, 19, "Disk C/NPFS", True, message="saving did not close Notepad")
        expected = b"First line!\nSecond lineYZw Xnd"
        wait(lambda _: doc.read_bytes() == expected,
             f"{mode}: Save wrote {doc.read_bytes()!r}, not {expected!r}", 15)
        park()                            # off the bar, where the File menu left it
        key("Escape")
        if session:
            # The Viewer was never raised after the resume: closing Files
            # shows what it painted then. Zooming in and out streams the
            # picture again from the file it reopened.
            word(*VIEW_TITLE, "LOGO.PIC", True, message="the Viewer is not on top after Files")
            def same_picture(what):
                def same(s):
                    return ImageChops.difference(native(s).crop(VIEW_PICTURE), picture).getbbox() is None
                try:
                    wait(same, f"{mode}: the Viewer's picture differs {what}", 30)
                except AssertionError:
                    if capture:
                        Path(capture).mkdir(parents=True, exist_ok=True)
                        picture.save(Path(capture, f"viewer-{W}-before.png"))
                        native(screen()).crop(VIEW_PICTURE).save(Path(capture, f"viewer-{W}-after.png"))
                    raise
            same_picture("after the resume")
            typed("+")
            time.sleep(3)
            assert ImageChops.difference(native(screen()).crop(VIEW_PICTURE), picture).getbbox(), \
                f"{mode}: + did not zoom the Viewer"
            typed("-")
            same_picture("after zooming in and out")
            key("Escape")
            print(f"Agon supervisor {mode}: the Viewer's picture came back, and zooms from "
                  "its reopened file", flush=True)
        word(40, 0, "System")
        exit_to_mos(key, wait)
        if session:
            # A reset also ends at MOS's prompt, but under its start-up banner.
            top = screen().resize((320, 240), Image.Resampling.NEAREST).crop((40, 0, 320, 40))
            assert top.getbbox() is None, \
                f"{mode}: quitting the desktop reset the Agon instead of returning to MOS"
        print(f"Agon Notepad {mode}: fullscreen hides the bar and window, types text and "
              "Space, moves the caret with the arrows (Left apart from Backspace), ignores a "
              "click; Esc restores the screen and the window's rectangle with the text, caret "
              "and unsaved mark; Ctrl-Q offers Save, and after a cancelled dialog a key typed "
              "at once is saved", flush=True)
        if game:
            break                           # one resolution: the game is slow
    cfg.unlink()
    doc.unlink()
    (folder / "LOGO.PIC").unlink(missing_ok=True)
    folder.rmdir()
