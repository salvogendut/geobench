"""Describe compatible raw Z80 guests without modifying their GBAP artwork.

Catalogue v2 (kernel/agon/guest.c): each record is a window class, the
guest's size, and the CRC of its bytes outside its icon bitmaps, so an app
whose icons were edited in place still launches. The loader takes the
bitmap range from the file's own header: from the end of the directory to
the end of the preamble (16..271 for v1). It never covers the header, which
therefore stays in the CRC. Here a header is accepted only if its resources
pass lib/gb/gbap.h's checks and fill exactly that range, so the only bytes
left out of any record are validated icon bitmaps. A file with any other
header cannot match a record, since its range too starts after its header."""
from binascii import crc_hqx
from pathlib import Path
from struct import pack
import sys

GBAP_HEADER = 16
GBAP_V1 = bytes([0xC3, 0x10, 0x41]) + b"GBAP" + bytes([1, 1, 8, 32, 0, 1, GBAP_HEADER, 0])
GBAP_MODE1 = bytes([1, 8, 32, 0, 0, 1, GBAP_HEADER, 0])
GBAP_MODE7 = bytes([7, 16, 32, 0, 0, 2])


def gbap_bitmap(d, got, k):
    """lib/gb/gbap.h's gbap_bitmap(): resource k's bitmap offset, or 0."""
    e, avail, first = GBAP_MODE1, got, GBAP_HEADER
    if got < GBAP_HEADER:
        return 0
    if d[:15] != GBAP_V1:
        n = d[8]
        if (d[0] != 0xC3 or d[3:7] != b"GBAP" or d[7] != 2 or not n or n > 8 or k >= n
                or d[9] != 8 or d[12] != GBAP_HEADER or d[13]):
            return 0
        first = GBAP_HEADER + 8 * n
        avail = d[10] | d[11] << 8
        if (got < first or avail < first or d[1] != avail & 255
                or d[2] != (0x40 + (avail >> 8)) & 255):
            return 0
        avail = min(avail, got)
        e = d[GBAP_HEADER + 8 * k:GBAP_HEADER + 8 * k + 8]
        if e[:6] != GBAP_MODE1[:6] and (not k or e[:6] != GBAP_MODE7):
            return 0
    elif k:
        return 0
    off = e[6] | e[7] << 8
    if off < first or off > avail or ((avail - off) >> 8) & 255 < e[5]:
        return 0
    return off


def icon_range(data):
    """The (start, length) the loader leaves out of the CRC, mirroring
    kernel/agon/guest.c; length 0 when there is none."""
    d = data + bytes(16)                  # the loader's page is zero past the file
    if d[3:7] != b"GBAP":
        return 0, 0
    if d[7] == 1:
        return 16, 256
    if d[7] == 2:
        start, end = 16 + 8 * d[8], d[10] | d[11] << 8
        if end >= start:                    # it may pass the end of the file
            return start, end - start
    return 0, 0


def checked_range(data):
    """icon_range(), after proving it is exactly the file's validated bitmaps."""
    start, length = icon_range(data)
    if data[3:7] != b"GBAP":
        return start, length
    count = 1 if data[7] == 1 else data[8]
    spans = []
    for k in range(count):
        off = gbap_bitmap(data, len(data), k)
        if not off:
            raise ValueError(f"GBAP icon resource {k} is invalid")
        entry = GBAP_MODE1 if data[7] == 1 else data[16 + 8 * k:24 + 8 * k]
        spans.append((off, entry[4] | entry[5] << 8))
    spans.sort()
    at = start
    for off, size in spans:
        if off != at:
            raise ValueError("GBAP icons do not exactly fill the preamble after the directory")
        at += size
    if at != start + length:
        raise ValueError("GBAP icons do not exactly fill the preamble after the directory")
    return start, length


def fingerprint(data):
    start, length = checked_range(data)
    return len(data), crc_hqx(data[:start] + data[start + length:], 0xffff)


def catalog(guests):
    records = bytearray()
    seen = set()
    for kind, data in guests:
        if not 0 <= kind <= 11 or not 0 < len(data) <= 0x3f00:
            raise ValueError("invalid Agon window class or guest size")
        key = fingerprint(data)
        if key in seen:
            raise ValueError("ambiguous guest fingerprint")
        seen.add(key)
        records.extend(pack("<BHH", kind, *key))
    if not 1 <= len(seen) <= 32:
        raise ValueError("catalogue must describe 1..32 guests")
    return b"AGAC\x02" + bytes([len(seen)]) + records


if __name__ == "__main__":
    out, *args = sys.argv[1:]
    Path(out).write_bytes(catalog((int(kind), Path(path).read_bytes())
                                  for kind, path in (arg.split(":", 1) for arg in args)))
