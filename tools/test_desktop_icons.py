"""Compile the actual desktop icon cache for all three Z80 targets and run it."""
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def main():
    with tempfile.TemporaryDirectory() as tmp:
        for target, flags in (("CPC", []), ("MSX", ["-DGB_MSX2"]),
                              ("PCW", ["-DGB_PCW"])):
            image = Path(tmp) / (target + ".ihx")
            subprocess.run(["sdcc", "-mz80", "--no-std-crt0", "--code-loc", "0x4000",
                            "--data-loc", "0x9000", "-I", str(ROOT / "lib/gb"), *flags,
                            "-o", str(image), str(ROOT / "tools/test_desktop_icons.c")],
                           check=True)
            listing = image.with_suffix(".map").read_text()
            addr = int(re.search(r"^\s*([0-9A-Fa-f]{8})\s+_icon_probe\b", listing, re.M)[1], 16)
            commands = (f"set mem rom 0x3000 205 {addr & 255} {addr >> 8} 0\n"
                        "run 0x3000 0x3003\nquit\n")
            result = subprocess.run(["ucsim_z80", "-c", "-", str(image)], input=commands,
                                    text=True, capture_output=True, check=True, timeout=30)
            actual = re.search(r"Flags=.*?\bA= 0x([0-9a-fA-F]+)", result.stdout)
            if not actual or int(actual[1], 16):
                raise AssertionError(f"{target}: icon check failed\n{result.stdout}")
            print(f"{target}: six distinct cached icons, movement, fallback, no redraw I/O OK")


if __name__ == "__main__":
    main()
