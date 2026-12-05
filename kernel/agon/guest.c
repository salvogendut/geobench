/* The card catalogue describes the target ABI, not a trust boundary. Keep
 * raw GBAP binaries unmodified and never enter a partial or oversized read.
 *
 * Catalogue v2 identifies a guest by its size and the CRC of its bytes
 * outside its GBAP icon bitmaps, so that ICONED can edit an app's icons and
 * the app still launches. The bitmaps are the range from the end of the
 * header's directory to the end of the preamble, the jump target (bytes
 * 16..271 for v1). The range is read from the file's own header but never
 * starts inside it, so the header stays in the CRC: only a file whose header
 * equals the catalogued one can match, and tools/agon_catalog.py accepted
 * that header only if its validated icon resources (lib/gb/gbap.h) fill
 * exactly this range. Any other header needs no further check here: as long
 * as its range starts after it, it cannot match. Code, the jump and the length are
 * identified as before; a truncated or longer file still fails the size. */
#include <string.h>
#include "storage.h"
#ifndef AG_IMAGE
#define AG_IMAGE ((u8 *)0x4000)     /* fixed: indexed directly, as absolute addresses */
#endif
u8 ag_handle;
static unsigned word(const u8 *p) { return p[0] | (unsigned)p[1]<<8; }

u8 ag_load(const char *path)
{
    unsigned n, bytes, crc=0xffff, i, from=0, skip=0;
    u8 *catalog=ag_info, *p, bit;
    ag_handle=ag_read_open("/GBENCH/AGON.CAT");
    if (!ag_handle) return 255;
    n=ag_read(catalog,6+32*5+1);
    ag_close(ag_handle);
    /* The length check alone limits the count to 0..32 (at most 167 bytes are
       read) and needs at least 6 bytes; no record means nothing can match. */
    if (memcmp(catalog,"AGAC\2",5) || n!=6+5*catalog[5]) return 255;
    ag_handle=ag_read_open(path);
    if (!ag_handle) return 255;
    memset(AG_IMAGE,0,0x4000); /* raw images contain no initial contents for BSS */
    bytes=ag_read(AG_IMAGE,0x3f01);
    ag_close(ag_handle);
    if (!bytes || bytes>0x3f00) return 255;
    if (!memcmp(AG_IMAGE+3,"GBAP",4)) {    /* past the file the page reads as zero */
        if (AG_IMAGE[7]==1) { from=16; skip=256; }
        else if (AG_IMAGE[7]==2) {  /* an end before the start would wrap to cover the header */
            from=16+8*AG_IMAGE[8]; i=word(AG_IMAGE+10);
            if (i>=from) skip=i-from;
        }
    }
    for (i=0;i<bytes;i++) {
        if ((unsigned)(i-from)<skip) continue;   /* below from it wraps high */
        crc^=(unsigned)AG_IMAGE[i]<<8;
        for (bit=8;bit;--bit) crc=crc&0x8000 ? (crc<<1)^0x1021 : crc<<1;
    }
    for (p=catalog+6; p<catalog+n; p+=5)
        if (p[0]<=11 && word(p+1)==bytes && word(p+3)==crc) return *p;
    return 255;
}
