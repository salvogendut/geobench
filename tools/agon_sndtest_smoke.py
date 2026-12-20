"""Sound Test on the Agon VDP: run inside the Fab harness (make
test-agon-sound), which records Fab's audio output with SDL's disk driver.

Fab mixes the VDP's sound generator into 48 kHz signed 16-bit stereo; the
file grows in real time, so its size marks when each action happened. The
checks measure the recording, not the status label: the scale must be eight
square-wave notes at the expected pitches, noise must have no stable period,
and Stop, closing the window and focus loss must each leave silence."""
from array import array
from statistics import median
import time

from agon_viewer_smoke import POINTER, config

RATE = 48000                    # frames per second; 4 bytes per frame
WIN = (18, 38, 43, 82)          # SNDTEST's registered rectangle (columns, lines)
LEASE = 1.0                     # GB_SOUND_AGON_MS
# The backend's C6..B6 table, rounded down the octaves as gbsound.c does.
SCALE = [(f + 2) >> 2 for f in (1047, 1175, 1319, 1397, 1568, 1760, 1976)] + [(1047 + 1) >> 1]


class Recording:
    def __init__(self, path):
        self.path = path

    def mark(self):
        """Frames written so far."""
        try:
            return self.path.stat().st_size // 4
        except FileNotFoundError:
            return 0

    def after(self, start, seconds):
        """The left channel from frame start, once that much is written."""
        end = start + int(seconds * RATE)
        until = time.monotonic() + seconds + 10
        while self.mark() < end:
            assert time.monotonic() < until, "Fab stopped writing audio"
            time.sleep(.1)
        with self.path.open("rb") as f:
            f.seek(start * 4)
            data = array("h")
            data.frombytes(f.read((end - start) * 4))
        return data[0::2]


def active(samples, block=480):
    """(start, end) sample ranges that are not silent, gaps < 20 ms merged."""
    spans = []
    for i in range(0, len(samples) - block + 1, block):
        part = samples[i:i + block]
        if max(part) - min(part) > 4000:
            if spans and i - spans[-1][1] <= 2 * block:
                spans[-1][1] = i + block
            else:
                spans.append([i, i + block])
    return [tuple(s) for s in spans]


def notes(samples, start, end):
    """Runs of a stable period within one active span: (start, end, Hz)."""
    part = samples[start:end]
    lo, hi = min(part), max(part)
    mid, h = (lo + hi) / 2, (hi - lo) / 4
    rising, low = [], False
    for i, v in enumerate(part):
        if v < mid - h:
            low = True
        elif v > mid + h and low:
            rising.append(start + i)
            low = False
    runs, first = [], 0
    for i in range(1, len(rising)):
        period = rising[i] - rising[i - 1]
        base = median(rising[j] - rising[j - 1] for j in range(first + 1, i + 1)) if i > first + 1 else period
        if abs(period - base) > base * .04:
            runs.append((first, i - 1))
            first = i
    runs.append((first, len(rising) - 1))
    found = []
    for a, b in runs:
        if b - a >= 8:          # eight steady periods: a tone, not noise
            found.append((rising[a], rising[b], RATE * (b - a) / (rising[b] - rising[a])))
    return found


def describe(samples):
    """Active spans with their tonal content, for checks and messages."""
    out = []
    for s, e in active(samples):
        tones = notes(samples, s, e)
        tonal = sum(b - a for a, b, _ in tones)
        out.append({"start": s / RATE, "end": e / RATE, "tones": tones,
                    "tonal": tonal / (e - s)})
    return out


def summary(spans):
    return "; ".join(f"{s['start']:.2f}-{s['end']:.2f}s " +
                     (",".join(f"{f:.0f}Hz" for _, _, f in s["tones"]) or "noise")
                     for s in spans) or "silence"


def exercise(sd, recording, launch, key, run, screen, wait, matches, font, double_click, move,
             close_matches, drag):
    from PIL import Image
    from agon_effects_smoke import exit_to_mos
    audio = Recording(recording)
    cfg = sd / "GEOBENCH.CFG"

    def button(name):
        return (x + 3 + ("Scale", "Noise", "Stop").index(name) * 13) * 4 + 22, y + 55

    for vga in (False, True):
        x, y, w, h = WIN
        cfg.write_bytes(config(vga))
        W, H = (640, 480) if vga else (320, 240)
        mode = f"{W}x{H}"
        pos = [16, 16]

        def native(s):
            return s.resize((W, H), Image.Resampling.NEAREST)

        def has(s, tx, ty, text, selected=False, blue=False):
            return matches(native(s).crop((tx, ty, tx + 320, ty + 240)), font, 0, 0, text,
                           selected, blue)

        def word(tx, ty, text, selected=False, blue=False, timeout=30):
            return wait(lambda s: has(s, tx, ty, text, selected, blue),
                        f"{mode}: missing {text!r} at {tx},{ty}", timeout)

        def status(text):
            return word((x + 4) * 4, y + 31, text)

        def go(px, py):
            """Move until the built-in pointer's own pixels are at (px, py)."""
            def there(s):
                im = native(s)
                return all(im.getpixel((px + dx, py + dy)) == (v,) * 3 for dx, dy, v in POINTER)
            for attempt in range(5):
                move("Left", pos[0] // 8 + 3)
                move("Up", pos[1] // 8 + 3)
                for i, v in enumerate((px, py)):
                    k = ("Right", "Down")[i]
                    if v // 8:
                        move(k, v // 8)
                    if v % 8:
                        run("xdotool", "key", "--repeat", str(v % 8), "--delay", "60", k)
                    pos[i] = v
                try:
                    return wait(there, f"{mode}: pointer did not reach {px},{py}", 4)
                except AssertionError:
                    if attempt == 4:
                        raise

        def heard(start, seconds):
            return describe(audio.after(start, seconds))

        def quiet(seconds=.6):
            """No sound over the next interval."""
            start = audio.mark()
            spans = heard(start, seconds)
            assert not spans, f"{mode}: unexpected sound: {summary(spans)}"

        def scale_heard(spans, what):
            tones = [f for s in spans for _, _, f in s["tones"]]
            assert len(tones) == 8 and all(abs(f - e) <= e * .03 for f, e in zip(tones, SCALE)), \
                f"{mode}: {what}: heard {summary(spans)}, expected {SCALE} Hz"
            return [b - a for s in spans for a, b, _ in s["tones"]]

        launch()
        word(40, 0, "System")
        key("f")
        word(36, 19, "Disk C", True)
        def gbench(s):
            return next(((cx, cy) for cy in (64, 108, 152) for cx in (48, 124, 200)
                         if has(s, cx, cy, "GBENCH", blue=True)), None)
        cell = gbench(wait(gbench, f"{mode}: GBENCH folder missing from Files"))
        go(cell[0] + 16, cell[1] - 24)
        double_click()
        word(36, 19, "Disk C/GBENCH", True)
        # SNDTEST.APP starts the fourth row: scroll one row, as for XAOS.
        word(200, 152, "SHELL.APP", blue=True)
        go(40, 176)
        key("space")
        word(48, 152, "SNDTEST.APP", blue=True)
        go(64, 128)
        double_click()
        word((x + 1) * 4, y + 3, "Sound Test", True)
        wait(lambda s: close_matches(s, sd, (x + w) * 4 - 12, y + 3, (W, H)),
             f"{mode}: Sound Test window not {w} columns wide", 30)
        word((x + 3) * 4, y + 18, "VDP audio channel 0")
        status("Stopped")
        quiet()

        # Scale: eight distinct, rising notes, then silence.
        go(*button("Scale"))
        start = audio.mark()
        key("space")
        spans = heard(start, 2.0)
        lengths = scale_heard(spans, "Scale")
        assert spans[-1]["end"] < 1.9, f"{mode}: sound continued after the scale: {summary(spans)}"
        note = median(lengths[1:-1]) / RATE
        assert .06 <= note <= .25, f"{mode}: scale notes last {note:.3f}s"
        status("Stopped")
        quiet()

        # Noise: aperiodic sound for about half a second, then silence.
        go(*button("Noise"))
        start = audio.mark()
        key("space")
        spans = heard(start, 1.5)
        assert len(spans) == 1 and spans[0]["tonal"] < .2, \
            f"{mode}: Noise: heard {summary(spans)}"
        noise = spans[0]["end"] - spans[0]["start"]
        assert .25 <= noise <= .8, f"{mode}: noise lasted {noise:.2f}s"
        status("Stopped")

        def cut_short(action, what):
            """Start the scale by key, act during it: the rest is silent."""
            start = audio.mark()
            key("t")
            time.sleep(.3)
            at = (audio.mark() - start) / RATE
            action()
            spans = heard(start, 2.0)
            tones = [f for s in spans for _, _, f in s["tones"]]
            assert 1 <= len(tones) < 8 and spans[-1]["end"] < at + .3, \
                f"{mode}: {what} at {at:.2f}s left {summary(spans)}"

        # Stop during the scale.
        go(*button("Stop"))
        cut_short(lambda: key("space"), "Stop")
        status("Stopped")

        # Moving the window: no frames arrive during the drag, so the note is
        # held, then the scale goes on. The repaint has no audio effect.
        go((x + 25) * 4, y + 6)               # title bar, right of the text
        start = audio.mark()
        key("t")
        drag(1, 0)
        x += 2
        word((x + 1) * 4, y + 3, "Sound Test", True)
        spans = heard(start, 2.5)
        moved = max(scale_heard(spans, "Scale while moving")) / RATE
        status("Stopped")
        quiet()

        # Files takes focus: SNDTEST gets no frames, so the scale cannot step
        # and the VDP ends the held note. Raised again long after, the test
        # stays stopped instead of resuming.
        start = audio.mark()
        key("t")
        time.sleep(.3)
        at = (audio.mark() - start) / RATE
        key("ctrl+w")
        word(36, 19, "Disk C/GBENCH", True)
        spans = heard(start, 3.0)
        tones = [f for s in spans for _, _, f in s["tones"]]
        assert spans and len(tones) < 8 and spans[-1]["end"] <= at + LEASE + .3, \
            f"{mode}: Ctrl+W to Files at {at:.2f}s left {summary(spans)}"
        unfocused = spans[-1]["end"] - at
        start = audio.mark()
        key("ctrl+w")
        status("Stopped")
        spans = heard(start, 1.5)
        assert not spans, f"{mode}: the scale resumed after Files: {summary(spans)}"

        # The System menu is modal: SNDTEST gets no frames and only the VDP
        # ends the sound. Dismissed later, the scale must not start a note.
        go(12, 3)
        start = audio.mark()
        key("t")
        key("space")
        word(4, 70, "About GEOBENCH")      # the pointer covers the first row
        spans = heard(start, 2.5)
        tones = [f for s in spans for _, _, f in s["tones"]]
        assert len(spans) == 1 and len(tones) <= 2 and spans[0]["end"] <= LEASE + .3, \
            f"{mode}: scale under the System menu: {summary(spans)}"
        start = audio.mark()
        key("Escape")
        status("Stopped")
        spans = heard(start, 1.5)
        assert not spans, f"{mode}: dismissing the menu restarted the scale: {summary(spans)}"
        # Noise would stop by itself after half a second; here it lasts the
        # whole lease.
        start = audio.mark()
        key("n")
        key("space")
        word(4, 70, "About GEOBENCH")
        spans = heard(start, 2.5)
        held = spans[0]["end"] - spans[0]["start"] if spans else 0
        assert len(spans) == 1 and spans[0]["tonal"] < .2 and \
            LEASE - .15 <= held <= LEASE + .3, \
            f"{mode}: noise under the System menu not ended by its lease: {summary(spans)}"
        key("Escape")
        status("Stopped")
        quiet()

        # Close during the scale: the window goes and the sound with it.
        go((x + w - 2) * 4 + 2, y + 6)        # the close gadget
        cut_short(lambda: key("space"), "closing")
        word(36, 19, "Disk C/GBENCH", True)
        key("Escape")
        word(40, 0, "System")
        exit_to_mos(key, wait)
        print(f"Agon Sound Test {mode}: scale {', '.join(str(f) for f in SCALE)} Hz "
              f"({note * 1000:.0f} ms notes), noise {noise:.2f}s; Stop and close silent; "
              f"scale kept through a move (note held {moved:.2f}s); Files and the System "
              f"menu end it ({unfocused:.2f}s after Ctrl+W) without a restart; "
              f"{held:.2f}s noise lease", flush=True)
    cfg.unlink()
