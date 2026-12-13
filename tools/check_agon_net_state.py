#!/usr/bin/env python3
"""Keep the persistent Agon network module state inside its 256-byte slot."""
import re
import sys
from pathlib import Path

for path in map(Path, sys.argv[1:]):
    areas = {
        name: (int(start, 16), int(size, 16))
        for name, start, size in re.findall(
            r"^_(DATA|INITIALIZED|BSS)\s+([0-9A-F]{8})\s+([0-9A-F]{8})",
            path.read_text(), re.M)
    }
    if not areas or any(start < 0x7000 or start + size > 0x7100
                        for start, size in areas.values()):
        raise SystemExit(f"{path}: network state exceeds #7000..#70ff")
