/* agon.h - how QUILT.APP draws on the Agon: native pixels, by VDU command.
 * The savers have the same shape() in kernel/agon/saver_guest.c. */
#ifndef QUILT_AGON_H
#define QUILT_AGON_H
#include "gb.h"
#include "gbagon.h"
#include "agon_display.h"

/* VDP colours for pens 0..15: blue, white, black, then the bright ones. */
static const unsigned char colours[] = { 4, 15, 0, 9, 10, 12, 14, 13, 11, 6, 1, 3, 2, 5, 8, 7 };
static unsigned char packet[150];
static unsigned int used;

static void vdu(const void *p, unsigned int n) __naked
{
    (void)p; (void)n;
__asm
    ld   b,d
    ld   c,e
    .db  0x49                   ; RST.LIS 18h: MOS block output
    rst  0x18
    ret
__endasm;
}
static void flush(void)
{
    if (used) vdu(packet, used);
    used = 0;
}
/* PLOT op from x,y to r,b: 5 is a line, 101 a filled rectangle. */
static void shape(int x, int y, int r, int b, unsigned char pen, unsigned char op)
{
    unsigned char *p;
    if (used + 15 > sizeof packet) flush();
    p = packet + used;
    used += 15;
    *p++ = 18; *p++ = 0; *p++ = colours[pen & 15];
    *p++ = 25; *p++ = 4;
    *p++ = x; *p++ = x >> 8; *p++ = y; *p++ = y >> 8;
    *p++ = 25; *p++ = op;
    *p++ = r; *p++ = r >> 8; *p++ = b; *p = b >> 8;
}

/* What is held, from MOS's key map: GB_PAD_* bits, and 16 for Space. */
static unsigned char keys_held(void) __naked
{
__asm
    .db  0x5b                   ; PUSH.LIL IX: keep all 24 bits
    push ix
    ld   a,#0x1e                ; mos_getkbmap: IXU = the key map
    .db  0x49
    rst  0x08
    ld   c,#0
    .db  0x5b
    bit  1,7 (ix)               ; Up
    jr   z,10$
    set  0,c
10$:
    .db  0x5b
    bit  1,5 (ix)               ; Down
    jr   z,20$
    set  1,c
20$:
    .db  0x5b
    bit  1,3 (ix)               ; Left
    jr   z,30$
    set  2,c
30$:
    .db  0x5b
    bit  1,15 (ix)              ; Right
    jr   z,40$
    set  3,c
40$:
    .db  0x5b
    bit  2,12 (ix)              ; Space
    jr   z,50$
    set  4,c
50$:
    .db  0x5b
    pop  ix
    ld   a,c
    ret
__endasm;
}
#endif
