"""Colours of a 16-colour (codec 7) APP icon on Agon, for the Fab tests: the
desktop pens, then lib/gb/gbagon.h's GB_AGON_PEN16_RGBA as 8-bit RGB."""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DESKTOP = ((0, 0, 170), (255, 255, 255), (0, 0, 0), (255, 0, 0))   # default pens 0..3


def macro(name):
    text = (ROOT / "lib/gb/gbagon.h").read_text()
    return [int(v, 0) for v in re.search(rf"#define {name}\s+([^\n]+)", text).group(1).split(",")]


def rgb(rgba2222):
    return tuple((rgba2222 >> shift & 3) * 85 for shift in (0, 2, 4))


def pens16(desktop=DESKTOP):
    return list(desktop) + [rgb(v) for v in macro("GB_AGON_PEN16_RGBA")]


def codec7_pen(art, x, y):
    """Pen of pixel (x, y) in a 512-byte codec-7 bitmap: high nibble first."""
    return art[y * 16 + x // 2] >> (0 if x & 1 else 4) & 15
