"""GB_AGON_PEN16_INK/RGBA (lib/gb/gbagon.h) follow their documented rule: each
MSX extended pen (the CPC inks in lib/gb/agon_pic.h) becomes the nearest of
the desktop's 16 VDP colours (kernel/agon/effects.c) by RGB distance, and the
RGBA2222 list is those colours. Files must use the shared list."""
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from agon_pen16 import ROOT, macro, rgb  # noqa: E402


def c_list(path, name):
    text = (ROOT / path).read_text()
    return [int(v, 0) for v in re.search(rf"{name}\[\]\s*=\s*\{{([^}}]+)\}}", text).group(1).split(",")]


rgba16 = c_list("kernel/agon/effects.c", "rgba16")
extras = c_list("lib/gb/agon_pic.h", "extras")
level = (0, 0x80, 0xFF)                 # a CPC ink's three levels
ink = macro("GB_AGON_PEN16_INK")
rgba = macro("GB_AGON_PEN16_RGBA")
assert len(rgba16) == 16 and len(extras) == 12 == len(ink) == len(rgba)
for k, cpc in enumerate(extras):
    want = (level[cpc // 3 % 3], level[cpc // 9], level[cpc % 3])
    dist = [sum((a - b) ** 2 for a, b in zip(want, rgb(v))) for v in rgba16]
    best = min(range(16), key=lambda i: (dist[i], i))
    assert dist.count(dist[best]) == 1, f"pen {k + 4}: a tie between palette colours"
    assert ink[k] == best, f"pen {k + 4} (CPC ink {cpc}) should be palette colour {best}"
    assert rgba[k] == rgba16[best], f"pen {k + 4}: RGBA2222 is not palette colour {best}"
fm = (ROOT / "apps/filemgr/main.c").read_text()
assert "appicon_pal[16] = { 0, 0, 0, 0, GB_AGON_PEN16_RGBA }" in fm, "Files has its own pen list"
print("Agon 16-colour icon pens: nearest desktop colours, shared by Files")
