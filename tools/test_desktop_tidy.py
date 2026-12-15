"""Run Tidy Icons' shortcut columns (#528) as Z80 code under ucsim, compiled by
SDCC the way build_capp.sh compiles the desktop, at each target's geometry."""
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
# Target, GB_COLS x GB_LINES, and the desktop's APP_CFLAGS in build_kernel*.sh.
TARGETS = (("CPC", 80, 200, ["--max-allocs-per-node", "100000"]),
           ("MSX", 128, 212, []),
           ("PCW", 90, 248, ["--max-allocs-per-node", "100000"]))
WHAT = ("a shortcut in the wrong place", "bounds or overlap", "a second tidy moved it")


def explain(code):
    if code == 0x7F:
        return "seven places were not enough"
    return (f"layout {(code >> 4) & 7}, {(code >> 2) & 3} drives: "
            f"{WHAT[code & 3] if code & 3 < 3 else '?'}")


def main():
    with tempfile.TemporaryDirectory() as tmp:
        for target, cols, lines, cflags in TARGETS:
            image = Path(tmp) / (target + ".ihx")
            subprocess.run(["sdcc", "-mz80", "--fomit-frame-pointer", *cflags,
                            "--no-std-crt0", "--code-loc", "0x4000", "--data-loc", "0x9000",
                            f"-DGB_COLS={cols}", f"-DGB_LINES={lines}",
                            "-I", str(ROOT / "lib/gb"), "-o", str(image),
                            str(ROOT / "tools/test_desktop_tidy.c")], check=True)
            listing = image.with_suffix(".map").read_text()
            addr = int(re.search(r"^\s*([0-9A-Fa-f]{8})\s+_tidy_probe\b", listing, re.M)[1], 16)
            commands = (f"set mem rom 0x3000 205 {addr & 255} {addr >> 8} 0\n"
                        "run 0x3000 0x3003\nquit\n")
            result = subprocess.run(["ucsim_z80", "-c", "-", str(image)], input=commands,
                                    text=True, capture_output=True, check=True, timeout=60)
            actual = re.search(r"Flags=.*?\bA= 0x([0-9a-fA-F]+)", result.stdout)
            if not actual:
                raise AssertionError(f"{target}: no result\n{result.stdout}")
            code = int(actual[1], 16)
            if code:
                raise AssertionError(f"{target}: {explain(code)} (code {code:02X})")
            print(f"{target}: tidy columns, order, overflow and gaps OK as Z80 code")


if __name__ == "__main__":
    main()
