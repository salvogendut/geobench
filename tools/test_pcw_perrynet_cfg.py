"""Exercise the PCW PerryNet baud reader as compiled Z80 code."""

from pathlib import Path
import re
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]


def main():
    with tempfile.TemporaryDirectory() as tmp:
        image = Path(tmp) / "cfg.ihx"
        subprocess.run(
            ["sdcc", "-mz80", "--no-std-crt0", "--code-loc", "0x8000",
             "--data-loc", "0xC000", "-I", str(ROOT / "lib/gb"),
             "-o", str(image), str(ROOT / "tools/test_pcw_perrynet_cfg.c")],
            check=True,
        )
        listing = image.with_suffix(".map").read_text()
        match = re.search(r"^\s*([0-9A-Fa-f]{8})\s+_cfg_probe\b", listing, re.M)
        if not match:
            raise AssertionError("cfg_probe missing from SDCC map")
        addr = int(match.group(1), 16)
        call = [0xCD, addr & 0xFF, addr >> 8, 0x00]
        cases = [
            ("default", b"PROXY=\r\n", 0),
            ("9600 before trailing key", b"PERRYNET_BAUD=9600\r\nPROXY=\r\n", 0),
            ("9600 after leading key", b"PROXY=\r\nPERRYNET_BAUD=9600\r\n", 0),
            ("17857 before trailing key", b"PERRYNET_BAUD=17857\r\nPROXY=\r\n", 1),
            ("41667 before trailing key", b"PERRYNET_BAUD=41667\r\nPROXY=\r\n", 2),
            ("last value wins", b"PERRYNET_BAUD=41667\r\nPERRYNET_BAUD=9600\r\nPROXY=\r\n", 0),
            ("invalid value", b"PERRYNET_BAUD=bogus\r\nPROXY=\r\n", 0),
        ]
        for name, cfg, expected in cases:
            commands = [
                "set mem rom 0x1000 " + " ".join(map(str, cfg)),
                f"set mem rom 0x1200 {len(cfg) & 255} {len(cfg) >> 8}",
                "set mem rom 0x6000 " + " ".join(map(str, call)),
                "run 0x6000 0x6003",
                "quit",
            ]
            result = subprocess.run(
                ["ucsim_z80", "-c", "-", str(image)],
                input="\n".join(commands) + "\n", text=True,
                capture_output=True, check=True, timeout=5,
            )
            actual = re.search(r"Flags=.*?\bA= 0x([0-9a-fA-F]+)", result.stdout)
            if not actual or int(actual.group(1), 16) != expected:
                raise AssertionError(f"{name}: expected {expected}\n{result.stdout}")
            print(f"ok   {name}")


if __name__ == "__main__":
    main()
