#!/usr/bin/env python3
"""Write GEOBENCH.CFG with the default appearance and ESP-AT selected, for emulator tests."""

import sys
from pathlib import Path

from agon_config import config

Path(sys.argv[1]).write_bytes(config(NETWORK="ESPAT"))
