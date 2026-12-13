/* Host test for the Agon loader's guest identity (kernel/agon/guest.c, the
 * real source) against the catalogue tools/agon_catalog.py wrote.
 *
 *   test_agon_guest AGON.CAT kind:APP... [-- foreign APP...]
 *
 * Every catalogued guest loads as its class. Its icon bitmaps (by
 * lib/gb/gbap.h) may be rewritten and it still loads; a change to any other
 * byte checked (all of the preamble and some later, every 61st), or one
 * byte more or less, is refused. Foreign apps (other targets' builds) are
 * refused, unless one is shipped unchanged as a guest (the CPC calculator).
 * Crafted headers check the loader's range rule itself: it never
 * starts inside the header, an end before its start (which would wrap)
 * leaves nothing out, and an end past the file stops at the file. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define __at(a)
#include "../kernel/agon/storage.h"
static unsigned char page[0x4000];
#define AG_IMAGE page
#define unsigned unsigned short        /* the Z80's 16-bit unsigned */
#ifndef GUEST_SRC
#define GUEST_SRC "../kernel/agon/guest.c"
#endif
#include GUEST_SRC
#undef unsigned
#include "../lib/gb/gbap.h"

u8 ag_info[288];
static unsigned char cat[288], img[0x4001];
static unsigned catlen, imglen, pos;
static const unsigned char *src;
static unsigned srclen;
static int failures;

u8 ag_read_open(const char *p)
{
    if (!strcmp(p, "/GBENCH/AGON.CAT")) { src = cat; srclen = catlen; }
    else { src = img; srclen = imglen; }
    pos = 0;
    return 1;
}
unsigned ag_read(void *d, unsigned n)
{
    if (n > srclen - pos) n = srclen - pos;
    memcpy(d, src + pos, n);
    pos += n;
    return n;
}
u8 ag_close(u8 h) { (void)h; return 0; }

static unsigned char *slurp(const char *path, unsigned *n)
{
    static unsigned char data[0x10000];
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(2); }
    *n = (unsigned)fread(data, 1, sizeof data, f);
    fclose(f);
    return data;
}

static unsigned char *shipped[40];
static unsigned shipped_len[40], nshipped;

static int is_shipped(const unsigned char *d, unsigned n)
{
    unsigned k;
    for (k = 0; k < nshipped; k++)
        if (shipped_len[k] == n && !memcmp(shipped[k], d, n)) return 1;
    return 0;
}

static u8 load(const unsigned char *d, unsigned n)
{
    memcpy(img, d, n);
    imglen = n;
    return ag_load("/X/GUEST.APP");
}

static void fail(const char *name, const char *what, long at)
{
    printf("FAIL %s: %s (byte %ld)\n", name, what, at);
    failures++;
}

/* Is byte i inside one of the file's validated icon bitmaps? */
static int in_icon(const unsigned char *d, unsigned n, unsigned i)
{
    unsigned char k, count = d[7] == 1 ? 1 : d[8];
    if (n < 16 || memcmp(d + 3, "GBAP", 4)) return 0;
    for (k = 0; k < count && k < GBAP_MAX_RES; k++) {
        unsigned off = gbap_bitmap(d, n, k);
        unsigned len = gbap_codec(d, k) == GBAP_CODEC_MODE7 ? 512 : 256;
        if (off && i >= off && i - off < len) return 1;
    }
    return 0;
}

static void guest(const char *name, u8 kind, const unsigned char *orig, unsigned n)
{
    static unsigned char d[0x4001];
    unsigned i, icon = 0;
    memcpy(d, orig, n);
    if (load(d, n) != kind) { fail(name, "does not load as its class", -1); return; }
    for (i = 0; i < n; i++)
        if (in_icon(orig, n, i)) { d[i] ^= 0xFF; icon++; }
    if (icon && load(d, n) != kind) fail(name, "rewritten icons stop it loading", -1);
    memcpy(d, orig, n);
    for (i = 0; i < n; i += i < 1024 ? 1 : 61) {
        if (in_icon(orig, n, i)) continue;
        d[i] ^= 0x01;
        if (load(d, n) != 255) fail(name, "a changed byte outside the icons still loads", i);
        d[i] = orig[i];
    }
    if (load(d, n - 1) != 255) fail(name, "one byte short still loads", n - 1);
    d[n] = 0;
    if (load(d, n + 1) != 255) fail(name, "one byte longer still loads", n);
    printf("  %-12s class %2u, %5u bytes, %3u icon bytes free to edit\n", name, kind, n, icon);
}

static unsigned crc_except(const unsigned char *d, unsigned n, unsigned from, unsigned skip)
{
    unsigned crc = 0xffff, i;
    unsigned char bit;
    for (i = 0; i < n; i++) {
        if (i >= from && i - from < skip) continue;
        crc ^= (unsigned)d[i] << 8;
        for (bit = 8; bit; --bit) crc = crc & 0x8000 ? ((crc << 1) ^ 0x1021) & 0xffff : (crc << 1) & 0xffff;
    }
    return crc;
}

/* A one-record catalogue for d, expecting the loader to leave out [from, from+skip). */
static void rule(const char *what, const unsigned char *d, unsigned n, unsigned from, unsigned skip)
{
    unsigned crc = crc_except(d, n, from, skip);
    memcpy(cat, "AGAC\2\1", 6);
    cat[6] = 7; cat[7] = (unsigned char)n; cat[8] = (unsigned char)(n >> 8);
    cat[9] = (unsigned char)crc; cat[10] = (unsigned char)(crc >> 8);
    catlen = 11;
    if (load(d, n) != 7) fail("range rule", what, -1);
}

int main(int argc, char **argv)
{
    unsigned char *data, save[288];
    unsigned n, k, savelen;
    int i, foreign = 0;
    if (argc < 3) { fprintf(stderr, "usage: %s AGON.CAT kind:APP... [-- APP...]\n", argv[0]); return 2; }
    data = slurp(argv[1], &n);
    if (n > sizeof cat) { puts("FAIL catalogue too long"); return 1; }
    memcpy(cat, data, catlen = n);
    for (i = 2; i < argc; i++) {
        char *colon = strchr(argv[i], ':');
        if (!strcmp(argv[i], "--")) { foreign = 1; continue; }
        if (foreign) {
            data = slurp(argv[i], &n);
            if (n <= 0x3f00 && !is_shipped(data, n) && load(data, n) != 255)
                fail(argv[i], "a foreign app loads", -1);
            continue;
        }
        if (!colon) { fprintf(stderr, "%s: expected kind:path\n", argv[i]); return 2; }
        data = slurp(colon + 1, &n);
        if (nshipped < 40) {
            shipped[nshipped] = malloc(n);
            memcpy(shipped[nshipped], data, n);
            shipped_len[nshipped++] = n;
        }
        guest(strrchr(colon + 1, '/') ? strrchr(colon + 1, '/') + 1 : colon + 1,
              (u8)atoi(argv[i]), data, n);
    }
    memcpy(save, cat, sizeof save);
    savelen = catlen;

    /* The rule on crafted v2 headers over a 2048-byte body of varied bytes. */
    data = slurp(argv[1], &n);          /* reuse the buffer as scratch */
    for (k = 0; k < 2048; k++) data[k] = (unsigned char)(k * 7 + 3);
    memcpy(data, "\xC3\x20\x43GBAP\x02\x02\x08\x20\x03\x10\x00\x00\x00", 16);
    rule("dual preamble leaves out 32..799", data, 2048, 32, 768);
    data[10] = 0x01; data[11] = 0x00;   /* end 1, before the directory's end 32 */
    rule("an end before the start leaves nothing out", data, 2048, 0, 0);
    data[10] = 0x1F;                    /* end 31: one short of the start */
    rule("an end one before the start leaves nothing out", data, 2048, 0, 0);
    data[10] = 0x20;                    /* end 32 = start: an empty range */
    rule("an empty range leaves nothing out", data, 2048, 0, 0);
    data[10] = 0xFF; data[11] = 0xFF;   /* past the file: stops at its end */
    rule("an end past the file stops there", data, 2048, 32, 2048 - 32);
    data[8] = 0xFF;                     /* 255 entries: starts after all of them */
    rule("255 entries start the range at 2056", data, 2048, 0, 0);
    data[8] = 200; data[10] = 0x00; data[11] = 0x07;
    rule("200 entries: 1616..1791", data, 2048, 1616, 1792 - 1616);
    data[7] = 1;                        /* v1: always 16..271 */
    rule("v1 leaves out 16..271", data, 2048, 16, 256);
    data[7] = 3;                        /* another version: nothing */
    rule("version 3 leaves nothing out", data, 2048, 0, 0);
    data[3] = 'g'; data[7] = 2; data[8] = 2; data[10] = 0x20; data[11] = 0x03;
    rule("no GBAP signature leaves nothing out", data, 2048, 0, 0);

    /* Catalogue framing: wrong version, a count the length contradicts. */
    memcpy(cat, save, sizeof save);
    catlen = savelen;
    data = slurp(strchr(argv[2], ':') + 1, &n);
    if (load(data, n) != (u8)atoi(argv[2])) fail("catalogue", "the restored catalogue is not read", -1);
    cat[4] = 1;
    if (load(data, n) != 255) fail("catalogue", "version 1 is still read", -1);
    cat[4] = 2; cat[5]++;
    if (load(data, n) != 255) fail("catalogue", "a count its length contradicts is read", -1);
    memset(cat + 6, 0xff, 40 * 5);
    memcpy(cat + 6 + 39 * 5, save + 6, 5);
    cat[5] = 40;
    catlen = 6 + 40 * 5;
    if (load(data, n) != (u8)atoi(argv[2]))
        fail("catalogue", "the fortieth record is not read", -1);
    if (failures) { printf("%d failure(s)\n", failures); return 1; }
    puts("Agon guest identity: edited icons load, any other change, length or foreign "
         "build is refused; the range rule never reaches the header");
    return 0;
}
