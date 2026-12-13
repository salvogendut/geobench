#!/usr/bin/env python3
"""Write the GBA4 default appearance with ESP-AT selected for emulator tests."""

import sys
from pathlib import Path


appearance = bytes((0, 3, 0) + (0,) * 8 +
                   (4, 15, 0, 9, 64, 4, 15, 2, 120, 0, 2, 10))
payload = appearance + bytes((1,))
checksum = 0xA5
for value in payload:
    checksum ^= value
Path(sys.argv[1]).write_bytes(b"GBA4" + payload + bytes((checksum,)))
