/* Host checks for lib/gb/gbap.h: synthetic edge cases, then every APP passed
 * on the command line, read both whole and through File Manager's 288-byte
 * window (16-byte header + one v2 entry pair + one portable bitmap). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../lib/gb/gbap.h"

#define WINDOW (GBAP_HEADER + 16 + 256)
static int failures;

static void expect(const char *what, const unsigned char *d, unsigned got,
                   unsigned char k, unsigned char codec, unsigned off)
{
    unsigned at = gbap_bitmap(d, got, k);
    unsigned char c = at ? gbap_codec(d, k) : 0;
    if (c != codec || (codec && at != off)) {
        printf("FAIL %s: codec %u off %u, expected %u off %u\n", what, c, at, codec, off);
        failures++;
    }
}

static void v1(unsigned char *d)
{
    memset(d, 0xAA, 1024);
    memcpy(d, "\xC3\x10\x41GBAP\x01\x01\x08\x20\x00\x01\x10\x00\x00", 16);
}

/* A dual 800-byte v2 preamble: codec 1 at 32, codec 7 at 288. */
static void v2(unsigned char *d)
{
    memset(d, 0x55, 1024);
    memcpy(d, "\xC3\x20\x43GBAP\x02\x02\x08\x20\x03\x10\x00\x00\x00", 16);
    memcpy(d + 16, "\x01\x08\x20\x00\x00\x01\x20\x00", 8);
    memcpy(d + 24, "\x07\x10\x20\x00\x00\x02\x20\x01", 8);
}

static void set_off(unsigned char *entry, unsigned off)
{
    entry[6] = (unsigned char)off;
    entry[7] = (unsigned char)(off >> 8);
}

static void synthetic(void)
{
    unsigned char d[1024];

    v1(d);
    expect("v1 window", d, WINDOW, 0, 1, 16);
    expect("v1 exact", d, 272, 0, 1, 16);
    expect("v1 one byte short", d, 271, 0, 0, 0);
    expect("v1 header only", d, 16, 0, 0, 0);
    expect("v1 has no entry 1", d, WINDOW, 1, 0, 0);
    d[2] = 0x42;
    expect("v1 wrong entry jump", d, WINDOW, 0, 0, 0);

    v2(d);
    expect("v2 portable in File Manager window", d, WINDOW, 0, 1, 32);
    expect("v2 native beyond window", d, WINDOW, 1, 0, 0);
    expect("v2 native in whole file", d, 800, 1, 7, 288);
    /* The stale bytes after `got` still describe a valid directory. */
    expect("v2 truncated directory", d, 20, 0, 0, 0);
    expect("v2 directory exactly read, bitmap missing", d, 32, 0, 0, 0);
    expect("v2 entry past count", d, 800, 2, 0, 0);

    set_off(d + 16, 0);
    expect("v2 offset in header", d, 800, 0, 0, 0);
    set_off(d + 16, 24);
    expect("v2 offset in directory", d, 800, 0, 0, 0);
    set_off(d + 16, 0xFF80);
    expect("v2 offset wraps 16 bits", d, 800, 0, 0, 0);
    set_off(d + 16, 0xFFFF);
    expect("v2 offset at 0xFFFF", d, 800, 0, 0, 0);
    set_off(d + 16, 545);
    expect("v2 bitmap past declared preamble", d, 800, 0, 0, 0);
    set_off(d + 16, 544);
    expect("v2 bitmap ends at preamble", d, 800, 0, 1, 544);

    v2(d);
    d[16] = 7;
    expect("v2 native as entry 0", d, 800, 0, 0, 0);
    v2(d);
    d[8] = 0;
    expect("v2 zero resources", d, 800, 0, 0, 0);
    d[8] = 9;
    expect("v2 nine resources", d, 800, 0, 0, 0);
    v2(d);
    d[10] = 24; d[11] = 0; d[1] = 24; d[2] = 0x40;
    expect("v2 preamble smaller than directory", d, 800, 0, 0, 0);
    v2(d);
    d[1] = 0x21;
    expect("v2 jump disagrees with preamble size", d, 800, 0, 0, 0);
    v2(d);
    d[20] = 0; d[21] = 2;
    expect("v2 portable bitmap with native length", d, 800, 0, 0, 0);
    v2(d);
    d[19] = 1;
    expect("v2 nonzero flags", d, 800, 0, 0, 0);
    v2(d);
    d[23] = 0;           /* preamble claims 800 but entry 0 sits at offset 32 */
    d[22] = 0x20;
    d[10] = 0x20; d[11] = 0x01; d[1] = 0x20; d[2] = 0x41;   /* 288-byte preamble */
    d[8] = 1;
    expect("v2 single portable resource", d, WINDOW, 0, 1, 32);
}

static void shipped(const char *path)
{
    unsigned char *d;
    long n;
    unsigned off;
    FILE *f = fopen(path, "rb");
    if (!f) { printf("FAIL cannot open %s\n", path); failures++; return; }
    fseek(f, 0, SEEK_END); n = ftell(f); rewind(f);
    d = malloc((size_t)n);
    if (!d || fread(d, 1, (size_t)n, f) != (size_t)n) { failures++; fclose(f); free(d); return; }
    fclose(f);
    if (n < 7 || memcmp(d + 3, "GBAP", 4)) {
        expect(path, d, n < WINDOW ? (unsigned)n : WINDOW, 0, 0, 0);
    } else {
        off = gbap_bitmap(d, n < WINDOW ? (unsigned)n : WINDOW, 0);
        if (!off || gbap_codec(d, 0) != 1) {
            printf("FAIL %s: shipped portable icon rejected in the File Manager window\n", path);
            failures++;
        }
        if (d[7] == 2 && d[8] > 1
            && (!gbap_bitmap(d, (unsigned)n, 1) || gbap_codec(d, 1) != 7)) {
            printf("FAIL %s: shipped native icon rejected\n", path);
            failures++;
        }
    }
    free(d);
}

int main(int argc, char **argv)
{
    int i;
    synthetic();
    for (i = 1; i < argc; i++) shipped(argv[i]);
    if (failures) return 1;
    printf("GBAP: synthetic bounds and %d shipped APPs OK\n", argc - 1);
    return 0;
}
