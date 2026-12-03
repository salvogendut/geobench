"""Extract resident sections from an Agon link, checking each stays inside
its reserved region (the next module, the cfg area or the stack).

usage: agon_sections.py BUILD/LINK AREA:BASE:END:NAME...
reads LINK.map and LINK.flat, writes BUILD/NAME.bin for each area."""
from pathlib import Path
import re
import sys

link = Path(sys.argv[1])
layout = link.with_suffix(".map").read_text()
flat = link.with_suffix(".flat").read_bytes()
for spec in sys.argv[2:]:
    area, base, end, name = spec.split(":")
    base, end = int(base, 0), int(end, 0)
    match = re.search(rf"^_{area}\s+(\w+)\s+(\w+)", layout, re.M)
    if not match:
        raise SystemExit(f"Missing {area} in {link.name}.map")
    addr, size = (int(v, 16) for v in match.groups())
    if addr != base or not 0 < size <= end-base or addr+size > len(flat):
        raise SystemExit(f"{name} section at {addr:#06x}+{size:#06x} outside {base:#06x}..{end:#06x}")
    (link.parent / f"{name}.bin").write_bytes(flat[addr:addr+size])
