"""Clock > Set time and Settings > Defaults: run inside the Fab harness
(make test-agon-clock), on its disposable card.

Stock Fab ignores mos_setrtc, so the test loads a VDP built with
tools/fab_rtc.patch: its RTC can be set, as on the board. With -DFAB_NO_RTC
the same VDP has no RTC at all. Set time must then report that nothing changed.
The time is read back from MOS through GEOBENCH's top bar, also after a
relaunch. Settings are compared with GEOBENCH.CFG on the card."""
import re
import subprocess
import time

from agon_dnd_smoke import Session
from agon_config import config

SET_X, SET_Y = 25, 60                         # the Set time page (system.c geom)


def closed(t, x, y, title):
    """A white-on-black window title is gone."""
    t.wait(lambda s: not t.has(s, x, y, title, True), f"{t.mode}: {title} did not close", 30)


def deepest(t, key, screen, wait):
    """Seven layers: three Files windows; Settings, Clock (from the bar clock)
    and Set time; then the System menu. Closing them all restores every pixel."""
    def system(entry, y):
        t.go(12, 0)
        key("space")
        t.word(4, y, entry)

    def bar_free(s):                          # the top-bar clock ticks
        im = t.native(s)
        im.paste((0, 0, 0), (264, 0, 320, 8))
        return im

    key("f")
    t.word(36, 19, "Disk C", True)
    key("o")
    t.word(48, 27, "Disk C", True)
    key("o")
    t.word(60, 35, "Disk C", True)
    t.go(0, t.H - 8)
    before = bar_free(screen())
    system("Settings", 46)
    key("s")
    t.word(64, 40, "Settings", True)
    t.go(300, 0)                              # the bar clock, seconds off
    key("space")
    t.word(100, 23, "Clock", True)
    t.go(48, 0)
    key("space")
    t.word(44, 22, "Toggle Seconds")
    key("s")
    t.word((SET_X + 1) * 4, SET_Y + 3, "Set time", True)
    system("Settings", 46)                    # the seventh layer
    key("Escape")
    t.word((SET_X + 1) * 4, SET_Y + 3, "Set time", True)
    for x, y, title in (((SET_X + 1) * 4, SET_Y + 3, "Set time"), (100, 23, "Clock"),
                        (64, 40, "Settings")):
        key("Escape")
        closed(t, x, y, title)
    t.word(60, 35, "Disk C", True)
    t.go(0, t.H - 8)
    wait(lambda s: bar_free(s).tobytes() == before.tobytes(),
         f"{t.mode}: seven layers did not restore the screen", 15)
    for _ in range(3):
        key("Escape")
    t.word(40, 0, "System")


def exercise(sd, launch, key, run, screen, wait, matches, font, double_click, move):
    from agon_effects_smoke import exit_to_mos
    cfg = sd / "GEOBENCH.CFG"
    # Save keeps the lines Settings does not own, ending the last one, and
    # drops its own; values out of range or unknown keep the default.
    proxy, view = b"PROXY=http://10.0.0.1:5001\r\n", b"VIEW=LIST"
    keep = proxy + view + b"\r\n"
    for vga in (False, True):
        cfg.write_bytes(proxy + config(vga) + b"STARFLD_STARS=200\r\nTITLEBAR=NOSUCH\r\n" + view)
        t = Session(vga, launch, key, run, screen, wait, matches, font, double_click, move)
        mode = t.mode
        rows = [(156, 57 + 18 * i) for i in range(4)]

        def settings(*values):
            key("s")
            t.word(64, 40, "Settings", True)
            for (x, y), v in zip(rows, values):
                t.word(x, y, v)

        def click(x, y):
            t.go(x, y)
            key("space")

        def relaunch():
            """From the bare desktop: Escape leaves for MOS, then start again."""
            exit_to_mos(key, wait)
            launch()
            t.word(40, 0, "System")
            t.pos[:] = (16, 16)

        launch()
        t.word(40, 0, "System")
        if not vga:
            deepest(t, key, screen, wait)
        # Change the General page and a title bar, and save.
        settings("Squares", "2 minutes", "Off")
        click(240, 64); t.word(*rows[0], "Blank")
        click(240, 80); t.word(*rows[1], "5 minutes")
        click(240, 96); t.word(*rows[2], "On")
        click(96, 164); t.word(68, 58, "Title bar")
        click(240, 64); t.word(*rows[0], "FANCY")
        key("Return")
        closed(t, 64, 40, "Settings")
        saved = cfg.read_bytes()
        assert saved == keep + config(vga, SAVER="BLANK", SAVERTIME="5", CLOCKSECS="TRUE",
                                      TITLEBAR="FANCY"), f"{mode}: Save wrote {saved!r}"
        relaunch()
        # Defaults is a draft: Cancel keeps the saved preferences.
        settings("Blank", "5 minutes", "On")
        click(216, 164)
        t.word(68, 177, "Save keeps the defaults")
        for (x, y), v in zip(rows, ("Squares", "2 minutes", "Off")):
            t.word(x, y, v)
        click(96, 164); t.word(*rows[0], "ORIGINAL")
        key("Escape")
        closed(t, 64, 40, "Settings")
        assert cfg.read_bytes() == saved, f"{mode}: Cancel changed GEOBENCH.CFG"
        settings("Blank", "5 minutes", "On")
        # Save keeps the defaults, the resolution included, across a relaunch.
        click(216, 164)
        key("Return")
        closed(t, 64, 40, "Settings")
        assert cfg.read_bytes() == keep + config(vga), \
            f"{mode}: Defaults saved {cfg.read_bytes()!r}"
        relaunch()
        settings("Squares", "2 minutes", "Off", "640x480" if vga else "320x240")
        click(96, 164); t.word(*rows[0], "ORIGINAL")
        key("Escape")
        closed(t, 64, 40, "Settings")

        # Set time: read the dialog, step the hour and minute, save.
        bar = ((148 if vga else 68) + 3) * 4, 0  # the top-bar clock, no seconds

        def options():
            key("t")
            t.word(100, 23, "Clock", True)
            click(48, 0)
            t.word(44, 10, "Set time")
            t.word(44, 22, "Toggle Seconds")
            key("s")
            t.word((SET_X + 1) * 4, SET_Y + 3, "Set time", True)

        def shown(y, top):
            s = screen()
            return next(v for v in range(top) if t.has(s, (SET_X + 17) * 4, y, f"{v:02d}"))

        def near(s, h, m, slack=3):
            """The top bar shows h:m, or up to slack minutes later."""
            return any(t.has(s, *bar, f"{(h * 60 + m + d) // 60 % 24:02d}:{(m + d) % 60:02d}")
                       for d in range(slack + 1))

        options()
        h, m = shown(SET_Y + 21, 24), shown(SET_Y + 39, 60)
        h2, m2 = (h + 1) % 24, (m + 1) % 60
        click((SET_X + 22) * 4, SET_Y + 24)
        click((SET_X + 22) * 4, SET_Y + 42)
        t.word((SET_X + 17) * 4, SET_Y + 21, f"{h2:02d}")
        t.word((SET_X + 17) * 4, SET_Y + 39, f"{m2:02d}")
        click((SET_X + 5) * 4, SET_Y + 60)    # Save
        closed(t, (SET_X + 1) * 4, SET_Y + 3, "Set time")
        t.go(0, t.H - 8)
        wait(lambda s: near(s, h2, m2), f"{mode}: the top bar did not show {h2:02d}:{m2:02d}", 10)
        # Cancel leaves the RTC alone.
        click(48, 0)
        t.word(44, 10, "Set time")
        key("s")
        t.word((SET_X + 1) * 4, SET_Y + 3, "Set time", True)
        click((SET_X + 22) * 4, SET_Y + 24)
        key("Escape")
        closed(t, (SET_X + 1) * 4, SET_Y + 3, "Set time")
        t.go(0, t.H - 8)
        time.sleep(2)
        assert near(screen(), h2, m2), f"{mode}: Cancel changed the time"
        # Settings, then Clock from the bar clock, then Set time: three
        # accessories deep. Cancelling back down leaves Settings' draft as it was.
        key("Escape")                         # the Clock
        t.word(40, 0, "System")
        settings("Squares")
        click(240, 64); t.word(*rows[0], "Blank")
        click(*bar)
        t.word(100, 23, "Clock", True)
        click(48, 0)
        t.word(44, 22, "Toggle Seconds")
        key("s")
        t.word((SET_X + 1) * 4, SET_Y + 3, "Set time", True)
        key("Escape")
        closed(t, (SET_X + 1) * 4, SET_Y + 3, "Set time")
        t.word(100, 23, "Clock", True)
        key("Escape")
        closed(t, 100, 23, "Clock")
        t.word(64, 40, "Settings", True)
        t.word(*rows[0], "Blank")
        key("Escape")
        closed(t, 64, 40, "Settings")
        settings("Squares")
        key("Escape")
        closed(t, 64, 40, "Settings")
        t.go(0, t.H - 8)
        key("t")
        t.word(100, 23, "Clock", True)
        # MOS still has it after GEOBENCH exits and starts again.
        key("Escape")                         # the Clock
        t.word(40, 0, "System")
        relaunch()
        wait(lambda s: near(s, h2, m2), f"{mode}: MOS did not keep {h2:02d}:{m2:02d}", 10)
        exit_to_mos(key, wait)
        print(f"Agon Clock and Settings {mode}: Defaults is a draft (Cancel keeps GEOBENCH.CFG, "
              f"Save writes the defaults, kept across a relaunch); Set time {h:02d}:{m:02d} -> "
              f"{h2:02d}:{m2:02d} read back from MOS after a relaunch; Cancel keeps the time"
              + ("" if vga else "; seven layers (three Files, Settings, Clock, Set time, "
                 "System menu) close back to the same pixels"),
              flush=True)
    cfg.unlink()


def no_rtc(sd, launch, key, run, screen, wait, matches, font, double_click, move):
    """A VDP without an RTC: Set time must say that nothing changed."""
    t = Session(False, launch, key, run, screen, wait, matches, font, double_click, move)
    launch()
    t.word(40, 0, "System")
    # MOS waits about a second for each unanswered request; after three the
    # desktop stops asking and says the time is unknown.
    t.word(284, 0, "--:--")
    key("t")
    t.word(100, 23, "Clock", True)
    t.word(104, 44, "No RTC time", blue=True)
    t.go(48, 0)
    key("space")
    t.word(44, 10, "Set time")
    key("s")
    t.word((SET_X + 1) * 4, SET_Y + 3, "Set time", True)
    t.go((SET_X + 5) * 4, SET_Y + 60)
    key("space")                              # Save
    t.word((SET_X + 1) * 4, SET_Y + 71, "Time not changed")
    key("Escape")
    closed(t, (SET_X + 1) * 4, SET_Y + 3, "Set time")
    print("Agon Clock without an RTC: Set time reports that the time was not changed",
          flush=True)


def readonly_rtc(sd, launch, key, run, screen, wait, matches, font, double_click, move):
    """An RTC that answers but ignores writes: Set time must not succeed, even
    when the unchanged clock is within a minute of the request."""
    t = Session(False, launch, key, run, screen, wait, matches, font, double_click, move)

    def seconds_between(lo, hi):          # the read-only VDP reports host time
        while not lo <= time.localtime().tm_sec <= hi:
            time.sleep(.2)

    def set_time():
        t.go(48, 0)
        key("space")
        t.word(44, 22, "Toggle Seconds")
        key("s")
        t.word((SET_X + 1) * 4, SET_Y + 3, "Set time", True)

    def refused():
        t.go((SET_X + 5) * 4, SET_Y + 60)
        key("space")                          # Save
        t.word((SET_X + 1) * 4, SET_Y + 71, "Time not changed")
        t.word((SET_X + 1) * 4, SET_Y + 3, "Set time", True)
        key("Escape")
        closed(t, (SET_X + 1) * 4, SET_Y + 3, "Set time")

    launch()
    t.word(40, 0, "System")
    key("t")
    t.word(100, 23, "Clock", True)
    # A minute earlier: the ignored write reads back as the minute after it.
    seconds_between(5, 35)
    set_time()
    t.go((SET_X + 14) * 4, SET_Y + 42)
    key("space")                              # Minute -
    refused()
    # The current minute, with the clock already past :10.
    seconds_between(10, 35)
    set_time()
    refused()
    print("Agon Clock with an RTC that ignores writes: Set time reports that the time "
          "was not changed, a minute back and in the same minute", flush=True)


def midnight(image, launch, key, run, screen, wait, matches, font, double_click, move):
    """Set time opened before midnight and saved after it writes the new day.
    The card is a FAT16 image, so MOS stamps GEOBENCH.CFG with its RTC date."""
    from agon_effects_smoke import exit_to_mos
    t = Session(False, launch, key, run, screen, wait, matches, font, double_click, move)
    run("xdotool", "type", "--delay", "75", "time 2026 12 3 23 59 20")
    key("Return")
    time.sleep(1)
    launch()
    t.word(40, 0, "System")
    t.word(284, 0, "23:59")
    key("t")
    t.word(100, 23, "Clock", True)
    t.go(48, 0)
    key("space")
    t.word(44, 22, "Toggle Seconds")
    key("s")
    t.word((SET_X + 1) * 4, SET_Y + 3, "Set time", True)
    t.word((SET_X + 17) * 4, SET_Y + 21, "23")
    t.go(0, t.H - 8)
    wait(lambda s: t.has(s, 284, 0, "00:00"), "midnight did not pass", 60)
    for y in (SET_Y + 24, SET_Y + 42, SET_Y + 42):   # 23:59 -> 00:01
        t.go((SET_X + 22) * 4, y)
        key("space")
    t.word((SET_X + 17) * 4, SET_Y + 21, "00")
    t.word((SET_X + 17) * 4, SET_Y + 39, "01")
    t.go((SET_X + 5) * 4, SET_Y + 60)
    key("space")                              # Save
    closed(t, (SET_X + 1) * 4, SET_Y + 3, "Set time")
    key("Escape")                             # the Clock
    t.go(0, t.H - 8)
    t.word(40, 0, "System")
    key("s")                                  # MOS stamps the file it writes
    t.word(64, 40, "Settings", True)
    t.go(240, 96)
    key("space")
    key("Return")
    closed(t, 64, 40, "Settings")
    exit_to_mos(key, wait)
    listing = subprocess.check_output(["mdir", "-i", str(image), "::/GEOBENCH.CFG"]).decode()
    stamp = re.search(r"(\d{4})-(\d\d)-(\d\d)\s+(\d+):(\d\d)", listing)
    line = next((l.strip() for l in listing.splitlines() if l.startswith("GEOBENCH")), listing)
    assert stamp and stamp.groups()[:3] == ("2026", "12", "04"), \
        f"Set time across midnight wrote another date: {line}"
    print(f"Agon Clock: Set time opened at 23:59 on 3 December and saved after midnight "
          f"keeps 4 December (GEOBENCH.CFG stamped {'-'.join(stamp.groups()[:3])} "
          f"{stamp.group(4)}:{stamp.group(5)})", flush=True)
