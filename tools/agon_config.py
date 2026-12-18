"""GEOBENCH.CFG as AgonLight2 Settings writes it (kernel/agon/geocfg.h).

Settings owns these keys, writes them in this order after the lines it keeps,
and ends every line with CR LF. The Fab tests use this to seed a card and to
check what Save wrote. The file is at the card root, as on CPC, MSX2
and PCW."""

KEYS = ("TITLEBAR", "GADGETS", "BACKDROP", "WALLPAPER", "ICONS", "CURSOR", "PAPER", "FONT",
        "SAVER", "SAVERTIME", "CLOCKSECS", "RESOLUTION", "NETWORK", "PENS",
        "STARFLD_STARS", "STARFLD_SPEED", "MOUNTAIN_PEAKS", "MOUNTAIN_SPEED",
        "MOUNTAIN_HOLD", "XMATRIX_GLYPHS", "XMATRIX_SPEED", "XMATRIX_COLOR")
DEFAULTS = {
    "TITLEBAR": "ORIGINAL", "GADGETS": "ORIGINAL", "BACKDROP": "SOLID", "WALLPAPER": "LOGO",
    "ICONS": "DEFAULT", "CURSOR": "Agon", "PAPER": "Blue", "FONT": "DEFAULT",
    "SAVER": "SQUARES", "SAVERTIME": "2", "CLOCKSECS": "FALSE", "RESOLUTION": "320X240",
    "NETWORK": "PERRYNET", "PENS": "4,15,0,9", "STARFLD_STARS": "64", "STARFLD_SPEED": "4",
    "MOUNTAIN_PEAKS": "15", "MOUNTAIN_SPEED": "2", "MOUNTAIN_HOLD": "120",
    "XMATRIX_GLYPHS": "0", "XMATRIX_SPEED": "2", "XMATRIX_COLOR": "10",
}
assert tuple(DEFAULTS) == KEYS


def config(vga=False, **changes):
    """The text Save writes, from the defaults with these keys changed."""
    unknown = set(changes) - set(KEYS)
    assert not unknown, f"not a Settings key: {sorted(unknown)}"
    values = dict(DEFAULTS, RESOLUTION="640X480" if vga else "320X240", **changes)
    return b"".join(f"{k}={values[k]}\r\n".encode() for k in KEYS)


def parse(data):
    """KEY=value lines as a dict; later lines win, as in Settings."""
    out = {}
    for line in data.decode("latin-1").replace("\r", "\n").split("\n"):
        if "=" in line:
            key, value = line.split("=", 1)
            out[key] = value
    return out
