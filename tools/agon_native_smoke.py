"""MOS programs from Files (kernel/agon/launch.asm): run inside the Fab harness
(make test-agon-native), on its disposable card only. AGON_FIRMWARE picks
Fab's MOS (console8 is MOS 2.x).

A file with no MOS header, or a moslet, is refused and GEOBENCH stays. Before a
program runs Files asks "Do you want to exit GEOBENCH?": N or Esc keeps Files
open and runs nothing, Y runs it. PROBE.BIN, an ADL
program in /TOOLS, writes PROBE.OK there (MOS starts it in its folder) and
returns. The launcher then waits for a key, so the program's last screen
stays readable, and GEOBENCH starts again: once from MOS's own RUN, then from
the launcher's. FAILS.BIN ends with MOS error 4: its message comes before the
same wait. With two windows open Files refuses to run one.
Exit to MOS then leaves to a working MOS prompt, and a new start from MOS,
with the old launcher still in RAM, also runs a program and returns.
AGON_NATIVE_GAME names a program kept off the repository that resets the
Agon when Esc quits it (RST 0), and runs that check alone: started from
/GAMES, it comes back to GEOBENCH through /autoexec.txt. A long name needs
AGON_NATIVE_IMG, a real FAT card: Files lists it by its 8.3 alias."""
import os
import time
from pathlib import Path
from PIL import Image


def program(name, code):
    """A minimal ADL MOS executable at &40000: header, then code, which saves
    NAME.OK (mos_save) in the current folder and returns HL = code."""
    base = 0x40000
    def at(offset):
        a = base + offset
        return bytes((a & 255, a >> 8 & 255, a >> 16))
    text = f"{name} running\r\n".encode() + b"\0"
    marker = f"{name}.OK".encode() + b"\0"
    data = b"ran\r\n"
    body = bytearray()
    start = 0x45
    tail = start + 2 + 2 + 4 + 4 + 1 + 2 + 4 + 4 + 4 + 2 + 2 + 2 + 2 + 4 + 1
    t, m, d = tail, tail + len(text), tail + len(text) + len(marker)
    body += b"\xfd\xe5\xdd\xe5"                      # push iy / push ix
    body += b"\x21" + at(t) + b"\x01\0\0\0\xaf\x5b\xdf"  # print the banner
    body += b"\x21" + at(m) + b"\x11" + at(d)        # mos_save NAME.OK
    body += b"\x01" + bytes((len(data), 0, 0)) + b"\x3e\x02\x5b\xcf"
    body += b"\xdd\xe1\xfd\xe1"                      # pop ix / pop iy
    body += b"\x21" + bytes((code, 0, 0)) + b"\xc9"  # ld hl,code / ret
    assert start + len(body) == tail, (start + len(body), tail)
    head = b"\xc3" + at(start) + bytes(0x3c) + b"MOS\0\x01"
    return head + bytes(body) + text + marker + data


def args_program(name):
    """A minimal ADL MOS executable at &40000 that prints "NAME args: " and
    its arguments, then saves them (mos_save) as ARGS.OK in the current
    folder."""
    base = 0x40000
    def at(offset):
        a = base + offset
        return bytes((a & 255, a >> 8 & 255, a >> 16))
    text = f"{name} args: ".encode() + b"\0"
    marker = b"ARGS.OK\0"
    start = 0x45
    def body(t, m):
        say = b"\x01\0\0\0\xaf\x5b\xdf"            # ld bc,0 / xor a / rst.lil 18h
        return (b"\xfd\xe5\xdd\xe5\xe5"                # push iy / ix / hl (args)
                + b"\x21" + at(t) + say                  # the banner
                + b"\xe1\xe5" + say                       # the arguments
                + b"\xe1\xe5\x01\0\0\0"                  # their length in BC
                + b"\x7e\xb7\x28\x04\x23\x03\x18\xf8"
                + b"\xd1\x21" + at(m)                    # mos_save HL name, DE, BC
                + b"\x3e\x02\x5b\xcf"
                + b"\xdd\xe1\xfd\xe1\x21\0\0\0\xc9")      # pop ix / iy, HL = 0
    tail = start + len(body(0, 0))
    code = body(tail, tail + len(text))
    head = b"\xc3" + at(start) + bytes(0x3c) + b"MOS\0\x01"
    return head + code + text + marker


def exercise(sd, launch, key, run, screen, wait, matches, font, double_click, move):
    tools = sd / "TOOLS"
    tools.mkdir()
    (tools / "PROBE.BIN").write_bytes(program("PROBE", 0))
    (tools / "FAILS.BIN").write_bytes(program("FAILS", 4))
    (sd / "JUNK.BIN").write_bytes(bytes(range(256)) * 2)
    # A moslet jumps into &B0000, where only MOS's own loader puts it.
    (sd / "MOSLET.BIN").write_bytes(b"\xc3\x45\x00\x0b" + bytes(0x3c) + b"MOS\0\x01\xc9")
    assert (sd / "GBENCH/LAUNCH.MOD").read_bytes()[4:9] == b"GBRL\x01"
    pos = [16, 16]

    def word(x, y, text, blue=False, timeout=20):
        return wait(lambda s: matches(s, font, x, y, text, False, blue),
                    f"missing {text!r} at {x},{y}", timeout)

    def point(x, y):
        for i, v in enumerate((x, y)):
            d = v - pos[i]
            k = (("Left", "Right"), ("Up", "Down"))[i][d > 0]
            if abs(d) >= 8:
                move(k, abs(d) // 8)
            if abs(d) % 8:
                run("xdotool", "key", "--repeat", str(abs(d) % 8), "--delay", "60", k)
            pos[i] = v

    def home():
        move("Left", pos[0] // 8 + 3)
        move("Up", pos[1] // 8 + 3)
        pos[0] = pos[1] = 0

    def settle(what):
        """Wait until all but the ticking clock is still for a second."""
        last, since = [None], [0.0]
        def still(s):
            im = s.resize((320, 240), Image.Resampling.NEAREST)
            im.paste((0, 0, 0), (320 - 13 * 4, 0, 320, 8))
            now = im.tobytes()
            if now != last[0]:
                last[0], since[0] = now, time.monotonic()
            return time.monotonic() - since[0] >= 1
        wait(still, f"{what} kept changing the screen", 30)

    off = [0, 0]                     # a second Files opens 3 columns right, 8 down

    def cell(name):
        """A Files icon-view entry, by its label from the second character:
        where to point at its icon."""
        ox, oy = off
        def find(s):
            for r, y in enumerate((64, 108, 152)):
                for c in range(3):
                    for x in range(46 + 76 * c, 122 + 76 * c - 6 * len(name) + 1):
                        if matches(s, font, ox + x + 6, oy + y, name[1:], False, True):
                            return ox + 68 + 76 * c, oy + 31 + 44 * r
            return None
        return find

    def open_entry(name):
        find = cell(name)
        point(*find(wait(lambda s: find(s) is not None, f"Files shows no {name}")))
        double_click()

    def asked():
        """Files' question, centred under the pointer as apps/filemgr's
        ask_exit puts it, then kept on screen by the chooser (document.c)."""
        x = min(pos[0] // 4 - 24 if pos[0] // 4 > 26 else 2, 79 - 48)
        y = pos[1] + 16 if pos[1] < 176 else pos[1] - 54
        y = min(y, 230 - 38)
        for row, text in enumerate(("Do you want to exit GEOBENCH?", "Yes", "No")):
            shot = word(x * 4 + 4, y + 2 + 12 * row, text)
        capture = os.environ.get("AGON_CAPTURE_DIR")
        if capture:
            shot.save(Path(capture, "question.png"))

    def desktop():
        """The desktop of a fresh GEOBENCH: System on the bar, no window."""
        word(40, 0, "System")
        settle("the desktop")
        home()

    def title():
        wait(lambda s: matches(s, font, 36, 19, "Disk C", True, False),
             "no Files window")

    def files():
        key("f")
        title()
        settle("Files")

    def press():
        """The launcher's "Press a key to return to GEOBENCH": GEOBENCH stays
        away until a key comes."""
        time.sleep(3)
        shot = screen()
        capture = os.environ.get("AGON_CAPTURE_DIR")
        if capture:
            shot.save(Path(capture, "pause.png"))
        assert not matches(shot, font, 40, 0, "System", False, False), \
            "GEOBENCH came back without waiting for a key"
        key("space")

    def run_probe(name, folder="TOOLS", after=press):
        marker = tools / f"{name}.OK"
        marker.unlink(missing_ok=True)
        files()
        open_entry(folder)
        settle(f"/{folder}")
        open_entry(f"{name}.BIN")
        asked()
        key("y")
        deadline = time.monotonic() + 20
        while not marker.exists():
            assert time.monotonic() < deadline, f"{name}.BIN did not run"
            time.sleep(.2)
        assert marker.read_bytes() == b"ran\r\n"
        if after:
            after()
        desktop()

    def reset_game(game):
        """The optional game: run from Files, quit with Esc (a reset)."""
        files()                      # the harness staged it in /GAMES
        open_entry("GAMES")
        settle("/GAMES")
        shot = screen()
        capture = os.environ.get("AGON_CAPTURE_DIR")
        alias = next((n for n in (Path(game).stem.upper()[:6] + "~1.BIN",
                                  Path(game).stem.upper()[:8] + ".BIN")
                      if cell(n)(shot)), None)
        if not alias and capture:
            shot.save(Path(capture, "games.png"))
        assert alias, f"Files shows no entry for {Path(game).name}"
        open_entry(alias)
        asked()
        key("y")
        wait(lambda s: not matches(s, font, 40, 0, "System", False, False),
             "the game did not take the screen", 20)
        def hold(name):              # it polls the keyboard matrix
            run("xdotool", "keydown", name)
            time.sleep(.4)
            run("xdotool", "keyup", name)
        time.sleep(8)                    # its title screen
        if capture:
            screen().save(Path(capture, "game.png"))
        hold("p")                        # Play Game: Esc quits only in play
        time.sleep(3)
        hold("space")                    # past the story
        time.sleep(4)
        if capture:
            screen().save(Path(capture, "play.png"))
        hold("Escape")                   # the game resets the Agon
        word(40, 0, "System", timeout=40)
        settle("GEOBENCH after the reset")
        print(f"Agon MOS programs: {Path(game).name} ran from Files as {alias}; "
              "after its reset autoexec started GEOBENCH OK", flush=True)

    game = os.environ.get("AGON_NATIVE_GAME")
    if game:
        desktop()                    # autoexec.txt starts GEOBENCH
        reset_game(game)
        return
    launch()
    desktop()

    # No MOS header, or a moslet: Files says so and keeps its window.
    def refused(name):
        open_entry(name)
        time.sleep(1)
        key("space")                 # dismiss the alert
        settle(f"refusing {name}")
        title()
    files()
    refused("JUNK.BIN")
    refused("MOSLET.BIN")
    # A second window (Files again, from Disk C left of the first): refused.
    point(16, 30)
    double_click()
    settle("a second Files")
    off[:] = [12, 8]
    open_entry("TOOLS")
    settle("/TOOLS")
    (tools / "PROBE.OK").unlink(missing_ok=True)
    open_entry("PROBE.BIN")
    time.sleep(2)
    assert not (tools / "PROBE.OK").exists(), "ran with two windows open"
    key("space")
    settle("refusing two windows")
    key("Escape")
    settle("closing the second Files")
    off[:] = [0, 0]
    key("Escape")
    desktop()

    # The question: N, then Esc, run nothing and keep Files (its File menu).
    for answer in ("n", "Escape"):
        files()
        open_entry("TOOLS")
        settle("/TOOLS")
        open_entry("PROBE.BIN")
        asked()
        key(answer)
        settle(f"answering {answer} to the question")
        word(40, 0, "File")
        assert not (tools / "PROBE.OK").exists(), f"ran after {answer}"
        key("Escape")
        desktop()
    print("Agon MOS programs: Files asks before exiting GEOBENCH; N and Esc keep it",
          flush=True)

    run_probe("PROBE")               # GEOBENCH from MOS: the launcher adopts
    run_probe("PROBE")               # GEOBENCH from the launcher: it returns

    run_probe("FAILS")

    key("Escape")                    # Exit to MOS from the bare desktop
    time.sleep(2)
    ok = sd / "MOS.OK"
    run("xdotool", "type", "--delay", "75", "save /MOS.OK &40000 4")
    key("Return")
    deadline = time.monotonic() + 10
    while not ok.exists():
        if time.monotonic() > deadline:
            capture = os.environ.get("AGON_CAPTURE_DIR")
            if capture:
                screen().save(Path(capture, "mos.png"))
            raise AssertionError("no MOS prompt after Exit to MOS")
        time.sleep(.2)
    time.sleep(1)
    launch()                         # the old launcher is still at &B0000
    desktop()
    run_probe("PROBE")
    print("Agon MOS programs: header check, run and return from MOS and from "
          "the launcher, program folder, error report, Exit to MOS OK", flush=True)

    # The Shell runs NAME [ARGS] from /BIN in its own folder, then GEOBENCH
    # reopens it there (apps/shell/agon_io.h, kernel/agon/launch.asm).
    (sd / "BIN").mkdir(exist_ok=True)
    (sd / "BIN" / "ARGPROBE.BIN").write_bytes(args_program("ARGPROBE"))
    got = sd / "PICS" / "ARGS.OK"

    def typed(text):
        run("xdotool", "type", "--delay", "100", text)
        key("Return")

    def says(text):
        return wait(lambda s: any(matches(s, font, 32, y, text, False, True)
                                  for y in range(32, 184, 8)),
                    f"the Shell shows no {text!r}", 25)

    def take_keys():                 # #534: a click in the text takes them,
        point(284, 150)              # right of the lines checked here
        key("space")

    def open_shell():
        find = cell("SHELL.APP")
        for _ in range(16):
            spot = find(screen())
            if spot:
                point(*spot)
                double_click()
                break
            point(40, 176)           # Files' scroll arrow
            key("space")
            time.sleep(.15)
        else:
            raise AssertionError("Files shows no SHELL.APP")
        says("GEOBENCH Shell")
        time.sleep(1)                # its caret blinks: no settle()

    def made(path, what):
        deadline = time.monotonic() + 20
        while not path.exists():
            if time.monotonic() > deadline:
                capture = os.environ.get("AGON_CAPTURE_DIR")
                if capture:
                    screen().save(Path(capture, "not-run.png"))
                raise AssertionError(f"{what} did not run")
            time.sleep(.2)
        time.sleep(.5)
        data = path.read_bytes()
        path.unlink()
        return data

    def back():
        press()
        word(32, 192, "SD:/PICS>", blue=True, timeout=40)   # reopened, there
        time.sleep(1)
        pos[:] = [16, 16]            # a new GEOBENCH's pointer

    def ran(args):
        assert made(got, f"ARGPROBE {args}") == args.encode()
        back()

    files()
    open_entry("GBENCH")
    settle("/GBENCH")
    open_shell()
    key("ctrl+w")                    # Files on top again: a second Shell
    time.sleep(1)
    open_shell()
    take_keys()
    typed("argprobe x")
    says("Close other apps first.")
    time.sleep(1)
    assert not got.exists(), "ran with another app open"
    typed("exit")
    time.sleep(1)
    key("ctrl+w")                    # the first Shell, over Files
    time.sleep(1)
    take_keys()
    typed("cd /pics")
    word(32, 192, "SD:/PICS>", blue=True)
    typed("nosuch")
    says("command not found: nosuch")
    typed("/junk")
    says("not a MOS program: /JUNK.BIN")
    typed("/moslet")
    says("moslets run only from MOS: /MOSLET.BIN")
    typed("argprobe hello 8.8.8.8")  # Files is still open: it closes too
    ran("hello 8.8.8.8")
    take_keys()
    typed("argprobe again")          # now from the launcher's GEOBENCH
    ran("again")
    take_keys()
    # *COMMAND: MOS runs the line in the Shell's folder; not a moslet, which
    # would load over LAUNCH.MOD.
    (sd / "MOS").mkdir(exist_ok=True)
    (sd / "MOS" / "FAKE.BIN").write_bytes(b"\xc3\x45\x00\x0b" + bytes(0x3c) + b"MOS\0\x01\xc9")
    typed("*fake")
    says("moslets run only from MOS: /MOS/FAKE.BIN")
    typed("*save STAR.OK &40000 4")  # Fab's card keeps a name's case
    assert len(made(sd / "PICS" / "STAR.OK", "*save")) == 4
    back()
    take_keys()
    typed("exit")
    desktop()
    print("Agon Shell programs: /BIN lookup, arguments, its folder, reopen, "
          "*COMMAND, refusals and the other-app guard OK", flush=True)
