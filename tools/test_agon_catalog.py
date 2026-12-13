"""tools/agon_catalog.py: the loader's bitmap range (the same crafted cases as
tools/test_agon_guest.c, which runs the kernel's code), and catalogue v2
refusing any GBAP header whose validated icons do not exactly fill it."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import agon_catalog as cat  # noqa: E402

DUAL = bytes.fromhex("c32043474241500202082003100000000108200000012000071020000002200 1".replace(" ", ""))


def body(n=2048):
    return bytearray((k * 7 + 3) & 255 for k in range(n))


def dual():
    d = body()
    d[:32] = DUAL
    return d


def v1():
    d = body()
    d[:16] = cat.GBAP_V1 + b"\0"
    return d


def refused(d, what):
    try:
        cat.checked_range(bytes(d))
    except ValueError:
        return
    raise AssertionError(f"accepted {what}")


# The range rule, case for case with test_agon_guest.c.
d = dual()
assert cat.icon_range(bytes(d)) == (32, 768)
for end, want in ((1, (0, 0)), (31, (0, 0)), (32, (32, 0)), (0xFFFF, (32, 0xFFFF - 32))):
    d[10], d[11] = end & 255, end >> 8
    assert cat.icon_range(bytes(d)) == want, (end, cat.icon_range(bytes(d)))
d[8] = 200; d[10], d[11] = 0x00, 0x07
assert cat.icon_range(bytes(d)) == (1616, 1792 - 1616)
d[7] = 1
assert cat.icon_range(bytes(d)) == (16, 256)
d[7] = 3
assert cat.icon_range(bytes(d)) == (0, 0)
d[3] = ord("g"); d[7] = 2
assert cat.icon_range(bytes(d)) == (0, 0)

# Valid layouts pass and are left out of the CRC; nothing else is.
assert cat.checked_range(bytes(dual())) == (32, 768)
assert cat.checked_range(bytes(v1())) == (16, 256)
assert cat.checked_range(bytes(body())) == (0, 0)          # headerless
a, b = dual(), dual()
b[32:800] = bytes(768)                                     # other icons, same code
b[900] ^= 1
assert cat.fingerprint(bytes(a)) != cat.fingerprint(bytes(b))
b[900] ^= 1
assert cat.fingerprint(bytes(a)) == cat.fingerprint(bytes(b))

# Headers whose validated icons do not exactly fill the range.
d = dual(); d[1], d[2], d[10], d[11] = 0x30, 0x43, 0x30, 0x03         # 16 spare bytes
refused(d, "a gap after the icons")
d = dual(); d[30], d[31] = 0x30, 0x01                                  # codec 7 at 304
d[1], d[2], d[10], d[11] = 0x30, 0x43, 0x30, 0x03
refused(d, "a gap between the icons")
d = dual(); d[30], d[31] = 0x20, 0x00                                  # both at 32
refused(d, "overlapping icons")
d = dual(); d[24] = 3                                                  # unknown codec
refused(d, "an invalid second resource")
refused(dual()[:700], "a preamble past the end of the file")
d = dual(); d[16] = 7                                                  # entry 0 not portable
refused(d, "a 16-colour first resource")
d = v1(); d[13] = 17
refused(d, "a v1 header with its bitmap moved")

# The catalogue: version 2, and an ambiguous pair is refused.
out = cat.catalog([(7, bytes(dual())), (3, bytes(v1()))])
assert out[:6] == b"AGAC\x02\x02" and len(out) == 16
b = dual(); b[40] ^= 0xFF
try:
    cat.catalog([(7, bytes(dual())), (8, bytes(b))])
except ValueError:
    pass
else:
    raise AssertionError("two guests differing only in icons were both catalogued")

# Browser and its paged helper lift the previous 32-entry limit. The loader's
# fixed read bound must agree with the generator at both sides of 40.
many = []
for i in range(41):
    d = v1()
    d[900] = i
    many.append((7, bytes(d)))
assert cat.catalog(many[:40])[5] == 40
try:
    cat.catalog(many)
except ValueError:
    pass
else:
    raise AssertionError("41-entry catalogue was accepted")
print("Agon catalogue v2: the loader's range, refusing headers whose icons do not fill it")
