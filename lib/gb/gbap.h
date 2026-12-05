/* GBAP executable preamble validation (docs/APP_ICON_FORMAT.md), shared by
 * the Agon File Manager and ICONED and compiled on the host by
 * tools/test_gbap.c. `got` is how many bytes of the file are present in d.
 * Every bound is checked by subtraction, never by adding an untrusted offset,
 * so a 16-bit guest and a 32-bit host reach the same verdicts. Fixed fields
 * are compared against templates: SDCC compiles each indexed test into a
 * long frame access, which made a field-by-field version over 1 KiB. */
#ifndef GBAP_H
#define GBAP_H
#include <string.h>

#define GBAP_HEADER    16
#define GBAP_ENTRY     8
#define GBAP_MAX_RES   8
#define GBAP_CODEC_MODE1 1          /* portable 8 bytes x 32 rows */
#define GBAP_CODEC_MODE7 7          /* MSX Screen 7: 16 bytes x 32 rows */

/* A complete v1 header (JP #4110 + one codec-1 bitmap at 16). The directory
 * templates are the first six bytes of a v2 entry (codec, width, height,
 * flags, length); the portable one continues with offset 16 so it can stand
 * in for v1's implicit entry. */
static const unsigned char gbap_v1[15] = {
    0xC3, 0x10, 0x41, 'G', 'B', 'A', 'P', 1, GBAP_CODEC_MODE1, 8, 32, 0, 1, GBAP_HEADER, 0 };
static const unsigned char gbap_mode1[8] = { GBAP_CODEC_MODE1, 8, 32, 0, 0, 1, GBAP_HEADER, 0 };
static const unsigned char gbap_mode7[6] = { GBAP_CODEC_MODE7, 16, 32, 0, 0, 2 };

/* Offset of resource k's bitmap, or 0 when the preamble or that resource is
 * malformed (a valid bitmap never starts before byte 16). It is accepted only
 * when its directory entry was read, it starts after the directory, and it
 * lies entirely inside both the declared preamble and the bytes present.
 * Entry 0 must be the portable codec-1 fallback; later entries may be either
 * codec. Read the codec with gbap_codec() after a nonzero result. The working
 * values are statics because SDCC addresses locals through a costly frame. */
static const unsigned char *gbap_d, *gbap_e;
static unsigned int gbap_avail, gbap_off;
static unsigned char gbap_first, gbap_n;

static unsigned int gbap_bitmap(const unsigned char *d, unsigned int got, unsigned char k)
{
    gbap_d = d;
    gbap_e = gbap_mode1;
    gbap_avail = got;
    gbap_first = GBAP_HEADER;
    if (got < GBAP_HEADER) return 0;
    if (memcmp(gbap_d, gbap_v1, sizeof gbap_v1)) {
        gbap_n = gbap_d[8];
        if (gbap_d[0] != 0xC3 || memcmp(gbap_d + 3, gbap_v1 + 3, 4) || gbap_d[7] != 2
            || !gbap_n || gbap_n > GBAP_MAX_RES || k >= gbap_n || gbap_d[9] != GBAP_ENTRY
            || gbap_d[12] != GBAP_HEADER || gbap_d[13])
            return 0;
        gbap_first = (unsigned char)(GBAP_HEADER + GBAP_ENTRY * gbap_n);   /* at most 80 */
        gbap_avail = (unsigned int)gbap_d[10] | ((unsigned int)gbap_d[11] << 8); /* preamble */
        if (got < gbap_first || gbap_avail < gbap_first
            || gbap_d[1] != (unsigned char)gbap_avail
            || gbap_d[2] != (unsigned char)(0x40 + (gbap_avail >> 8)))
            return 0;
        if (gbap_avail > got) gbap_avail = got;
        gbap_e = gbap_d + (unsigned char)(GBAP_HEADER + GBAP_ENTRY * k);
        if (memcmp(gbap_e, gbap_mode1, 6) && (!k || memcmp(gbap_e, gbap_mode7, 6))) return 0;
    } else if (k) return 0;
    gbap_off = (unsigned int)gbap_e[6] | ((unsigned int)gbap_e[7] << 8);
    /* Both lengths are multiples of 256: compare high bytes only. */
    if (gbap_off < gbap_first || gbap_off > gbap_avail
        || (unsigned char)((gbap_avail - gbap_off) >> 8) < gbap_e[5])
        return 0;
    return gbap_off;
}

/* Codec of resource k, valid only after gbap_bitmap(d, ..., k) succeeded. */
#define gbap_codec(d, k) \
    ((d)[7] == 1 ? GBAP_CODEC_MODE1 : (d)[GBAP_HEADER + GBAP_ENTRY * (k)])

#endif
