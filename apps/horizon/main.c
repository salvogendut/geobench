/* horizon - a wireframe flight into a gravity well, for GEOBENCH (#554).
 *
 * A green grid seen from above, tipping back into a floor that runs to the
 * horizon, a banking glide, the floor sinking into a well, and a drop down its
 * throat into the stars: after the wireframe titles of late-1970s films.
 * The flight is in scene.h; this file draws it on each machine.
 *
 * On the CPC and the MSX2, frames are drawn without flicker by keeping two of
 * them on screen in two bit planes and showing one through the palette: the
 * next frame is erased and drawn into the hidden plane, then the palette
 * swaps. The CPC and MSX2 Screen 6 have only those two bits, so everything
 * there is green; MSX2 Screen 7 has two more, for a red typed line (msx.h).
 * The PCW (pcw.h), with one bit per pixel, and the Agon (agon.h), whose
 * palette the desktop's save-under relies on, draw each frame over the last
 * with XOR instead, a line out just before the next one goes in; the Agon has
 * the colours for a red line and white stars. */
#include "gb.h"

#ifndef WM_FS
#define WM_FS (*(volatile unsigned char *)0x130A)
#endif
#define KCFG_INKS ((volatile unsigned char *)0x122C)

#if defined(GB_AGON_SAVER)
/* Agon, worked out at 320x240 (square pixels) and drawn doubled at 640x480 */
#define SCR_W  320
#define SCR_H  240
#define KX     256
#define KY     256
#define FAR    14
#define WR     4
#define NRING  5
#define NSTAR  48
#define TXS    2
#define TYS    2
typedef signed char s8;            /* the guest has u8 */
typedef unsigned int u16;
#define HZ_TYPES
#elif defined(GB_MSX2)
/* MSX2 Screen 6 or 7, 512x212 shown at 4:3 */
#define SCR_W  512
#define SCR_H  212
#define KX     410
#define KY     226
#define FAR    14
#define WR     4
#define NRING  5
#define NSTAR  32
#define TXS    3
#define TYS    2
#elif defined(GB_PCW)
/* PCW, GEOBENCH's 360x248 (a pixel is two of the screen's), near square */
#define SCR_W  360
#define SCR_H  248
#define KX     288
#define KY     273
#define FAR    14
#define WR     4
#define NRING  5
#define NSTAR  32
#define TXS    2
#define TYS    2
#define BGPEN  2                   /* #00: dark */
static unsigned int t300;          /* 300 Hz ticks, read by project() too */
#else
/* CPC Mode 1, 320x200 shown at 4:3 */
#define SCR_W  320
#define SCR_H  200
#define KX     256
#define KY     213
#define FAR    14
#define WR     4
#define NRING  5
#define NSTAR  32
#define TXS    2
#define TYS    2
#define GREEN  18                  /* firmware inks */
#define BLACK  0
#endif
#ifndef BGPEN
#define BGPEN  0
#endif

static void out_seg(int x0, int y0, int x1, int y1);
#define HZ_ASM_PROJECT
#define HZ_ASM_SEG
#define HZ_ASM_WELL
static int m8r(unsigned char b, int a);
#define m8(a, b) m8r((unsigned char)(b), (a))
static void star_plot(int x, unsigned char y);
#define STAR_PLOT(x, y) star_plot((x), (y))
#include "scene.h"
#include "z80math.h"
#include "z80seg.h"

static u8 lmx, lmy, armed;

static u8 cur;                     /* the hidden plane being drawn */
#if !defined(GB_MSX2) && !defined(GB_PCW) && !defined(GB_AGON_SAVER)
static u8 ylo[2], yhi[2];          /* rows each plane has lines on */
static u8 pl_lo, pl_hi;            /* the same while drawing */
static u8 pl_bits;                 /* the plane's pixel bits, #F0 or #0F */

/* --- CPC: lines into one bit plane of the Mode-1 screen ------------------ */
static u16 line_at[SCR_H];
static const u8 m8tab[4] = { 0x88, 0x44, 0x22, 0x11 };
static struct { u16 x0; u8 y0; u16 x1; u8 y1; } ln;

static void build_lines(void)
{
    u16 a = 0xC000u;
    u8 y;
    for (y = 0; y < SCR_H; y++) {
        line_at[y] = a;
        a += 0x800u;
        if (a < 0x800u) a += 0xC050u;
    }
}

/* Bresenham, always downwards, between points under 256 pixels apart. One
 * copy of the loop per pixel position in the byte, wide and steep, rightwards
 * and leftwards: each plots with its own SET b,(HL), patched by set_plane
 * for the plane, and a step across goes on in the next copy. Registers in
 * the loops: HL the byte, DE #800, A the error, C the minor delta, IYL the
 * major one, B the pixels left. */
static void line_raw(void) __naked
{
__asm
    ld   hl,#_ln
    ld   e,(hl)
    inc  hl
    ld   d,(hl)                 ; DE = x0
    inc  hl
    ld   b,(hl)                 ; B = y0
    inc  hl
    ld   c,(hl)
    inc  hl
    ld   a,(hl)
    inc  hl
    push af
    ld   a,(hl)
    pop  hl
    ld   l,c                    ; HL = x1, A = y1
    sub  b
    jr   nc,lr_down
    neg                         ; upwards: start from the other end
    ex   de,hl
    ld   c,a
    ld   a,b
    sub  c
    ld   b,a
    ld   a,c
lr_down:
    ld   c,a                    ; C = dy
    or   a
    sbc  hl,de
    ld   a,l                    ; A = dx
    ld   iy,#lr_jr
    jr   nc,lr_right
    neg
    ld   iy,#lr_jl
lr_right:
    push af
    ld   l,b                    ; HL = line_at[y0] + x0 / 4
    ld   h,#0
    add  hl,hl
    push de
    ld   de,#_line_at
    add  hl,de
    pop  de
    ld   a,(hl)
    inc  hl
    ld   h,(hl)
    ld   l,a
    ld   a,e
    and  #3
    srl  d
    rr   e
    srl  d
    rr   e
    add  hl,de
    add  a,a                    ; IY = the loop for the pixel
    ld   e,a
    ld   d,#0
    add  iy,de
    pop  af                     ; A = dx, C = dy
    cp   c
    jr   nc,lr_wide
    ld   de,#8                  ; steep: dy is the major delta
    add  iy,de
    ld   b,a
    ld   a,c
    ld   c,b
lr_wide:
    ld   e,0 (iy)
    ld   d,1 (iy)
    push de
    .db  0xFD,0x6F              ; ld iyl,a
    ld   b,a
    inc  b
    srl  a
    ld   de,#0x0800
    ret                         ; into the loop
lwR0:
    set  7,(hl)
    sub  c
    jr   c,lwR0y
lwR0n:
    djnz lwR1
    ret
lwR0y:
    .db  0xFD,0x85              ; add a,iyl
    add  hl,de
    jr   nc,lwR0n
    ld   de,#0xC050
    add  hl,de
    ld   de,#0x0800
    jr   lwR0n
lwR1:
    set  6,(hl)
    sub  c
    jr   c,lwR1y
lwR1n:
    djnz lwR2
    ret
lwR1y:
    .db  0xFD,0x85              ; add a,iyl
    add  hl,de
    jr   nc,lwR1n
    ld   de,#0xC050
    add  hl,de
    ld   de,#0x0800
    jr   lwR1n
lwR2:
    set  5,(hl)
    sub  c
    jr   c,lwR2y
lwR2n:
    djnz lwR3
    ret
lwR2y:
    .db  0xFD,0x85              ; add a,iyl
    add  hl,de
    jr   nc,lwR2n
    ld   de,#0xC050
    add  hl,de
    ld   de,#0x0800
    jr   lwR2n
lwR3:
    set  4,(hl)
    sub  c
    jr   c,lwR3y
lwR3n:
    inc  hl
    djnz lwR0
    ret
lwR3y:
    .db  0xFD,0x85              ; add a,iyl
    add  hl,de
    jr   nc,lwR3n
    ld   de,#0xC050
    add  hl,de
    ld   de,#0x0800
    jr   lwR3n
lwL0:
    set  7,(hl)
    sub  c
    jr   c,lwL0y
lwL0n:
    dec  hl
    djnz lwL3
    ret
lwL0y:
    .db  0xFD,0x85              ; add a,iyl
    add  hl,de
    jr   nc,lwL0n
    ld   de,#0xC050
    add  hl,de
    ld   de,#0x0800
    jr   lwL0n
lwL1:
    set  6,(hl)
    sub  c
    jr   c,lwL1y
lwL1n:
    djnz lwL0
    ret
lwL1y:
    .db  0xFD,0x85              ; add a,iyl
    add  hl,de
    jr   nc,lwL1n
    ld   de,#0xC050
    add  hl,de
    ld   de,#0x0800
    jr   lwL1n
lwL2:
    set  5,(hl)
    sub  c
    jr   c,lwL2y
lwL2n:
    djnz lwL1
    ret
lwL2y:
    .db  0xFD,0x85              ; add a,iyl
    add  hl,de
    jr   nc,lwL2n
    ld   de,#0xC050
    add  hl,de
    ld   de,#0x0800
    jr   lwL2n
lwL3:
    set  4,(hl)
    sub  c
    jr   c,lwL3y
lwL3n:
    djnz lwL2
    ret
lwL3y:
    .db  0xFD,0x85              ; add a,iyl
    add  hl,de
    jr   nc,lwL3n
    ld   de,#0xC050
    add  hl,de
    ld   de,#0x0800
    jr   lwL3n
lsR0:
    set  7,(hl)
    add  hl,de
    jr   c,lsR0w
lsR0b:
    sub  c
    jr   c,lsR0x
    djnz lsR0
    ret
lsR0w:
    ld   de,#0xC050
    add  hl,de
    ld   de,#0x0800
    jr   lsR0b
lsR0x:
    .db  0xFD,0x85              ; add a,iyl
    djnz lsR1
    ret
lsR1:
    set  6,(hl)
    add  hl,de
    jr   c,lsR1w
lsR1b:
    sub  c
    jr   c,lsR1x
    djnz lsR1
    ret
lsR1w:
    ld   de,#0xC050
    add  hl,de
    ld   de,#0x0800
    jr   lsR1b
lsR1x:
    .db  0xFD,0x85              ; add a,iyl
    djnz lsR2
    ret
lsR2:
    set  5,(hl)
    add  hl,de
    jr   c,lsR2w
lsR2b:
    sub  c
    jr   c,lsR2x
    djnz lsR2
    ret
lsR2w:
    ld   de,#0xC050
    add  hl,de
    ld   de,#0x0800
    jr   lsR2b
lsR2x:
    .db  0xFD,0x85              ; add a,iyl
    djnz lsR3
    ret
lsR3:
    set  4,(hl)
    add  hl,de
    jr   c,lsR3w
lsR3b:
    sub  c
    jr   c,lsR3x
    djnz lsR3
    ret
lsR3w:
    ld   de,#0xC050
    add  hl,de
    ld   de,#0x0800
    jr   lsR3b
lsR3x:
    .db  0xFD,0x85              ; add a,iyl
    inc  hl
    djnz lsR0
    ret
lsL0:
    set  7,(hl)
    add  hl,de
    jr   c,lsL0w
lsL0b:
    sub  c
    jr   c,lsL0x
    djnz lsL0
    ret
lsL0w:
    ld   de,#0xC050
    add  hl,de
    ld   de,#0x0800
    jr   lsL0b
lsL0x:
    .db  0xFD,0x85              ; add a,iyl
    dec  hl
    djnz lsL3
    ret
lsL1:
    set  6,(hl)
    add  hl,de
    jr   c,lsL1w
lsL1b:
    sub  c
    jr   c,lsL1x
    djnz lsL1
    ret
lsL1w:
    ld   de,#0xC050
    add  hl,de
    ld   de,#0x0800
    jr   lsL1b
lsL1x:
    .db  0xFD,0x85              ; add a,iyl
    djnz lsL0
    ret
lsL2:
    set  5,(hl)
    add  hl,de
    jr   c,lsL2w
lsL2b:
    sub  c
    jr   c,lsL2x
    djnz lsL2
    ret
lsL2w:
    ld   de,#0xC050
    add  hl,de
    ld   de,#0x0800
    jr   lsL2b
lsL2x:
    .db  0xFD,0x85              ; add a,iyl
    djnz lsL1
    ret
lsL3:
    set  4,(hl)
    add  hl,de
    jr   c,lsL3w
lsL3b:
    sub  c
    jr   c,lsL3x
    djnz lsL3
    ret
lsL3w:
    ld   de,#0xC050
    add  hl,de
    ld   de,#0x0800
    jr   lsL3b
lsL3x:
    .db  0xFD,0x85              ; add a,iyl
    djnz lsL2
    ret
lr_jr:
    .dw  lwR0, lwR1, lwR2, lwR3, lsR0, lsR1, lsR2, lsR3
lr_jl:
    .dw  lwL0, lwL1, lwL2, lwL3, lsL0, lsL1, lsL2, lsL3
lr_ops:                         ; each set: where its opcode is, 8 x its pixel
    .dw  lwR0 + 1
    .db  0
    .dw  lwR1 + 1
    .db  8
    .dw  lwR2 + 1
    .db  16
    .dw  lwR3 + 1
    .db  24
    .dw  lwL0 + 1
    .db  0
    .dw  lwL1 + 1
    .db  8
    .dw  lwL2 + 1
    .db  16
    .dw  lwL3 + 1
    .db  24
    .dw  lsR0 + 1
    .db  0
    .dw  lsR1 + 1
    .db  8
    .dw  lsR2 + 1
    .db  16
    .dw  lsR3 + 1
    .db  24
    .dw  lsL0 + 1
    .db  0
    .dw  lsL1 + 1
    .db  8
    .dw  lsL2 + 1
    .db  16
    .dw  lsL3 + 1
    .db  24

__endasm;
}
/* patch the plane into every SET: A = the opcode for pixel 0 */
static void lr_patch(u8 op) __naked
{
    (void)op;
__asm
    ld   c,a
    ld   hl,#lr_ops
    ld   b,#16
lp_l:
    ld   e,(hl)
    inc  hl
    ld   d,(hl)
    inc  hl
    ld   a,c
    sub  (hl)
    inc  hl
    ld   (de),a
    djnz lp_l
    ret
__endasm;
}
/* the plane the lines go into: pixel bits #F0 or #0F */
static void set_plane(u8 bits)
{
    lr_patch(bits == 0xF0 ? 0xFE : 0xDE);   /* SET 7,(HL) or SET 3,(HL) */
    pl_bits = bits;
}

/* a star: one pixel in the plane, not counted in its rows (stars stay put,
 * so a row that is not cleared keeps them) */
static void star_plot(int x, unsigned char y)
{
    *(u8 *)(line_at[y] + ((u16)x >> 2)) |= m8tab[x & 3] & pl_bits;
}

/* hz_draw: a segment on screen, from cl_*. Counts its rows for the plane,
 * then draws it left to right: a flat one row by row in runs of pixels set a
 * byte at a time (run-slice, after Abrash's Graphics Programming Black
 * Book), a steep one pixel by pixel. */
static u8 rs_y, rs_sy, hf_frac;
/* pixel masks: [4p + q] pixels p..q of a byte, then [16 + p] p..3, [20 + q] 0..q */
static const u8 hz_masks[24] = {
    0x88, 0xCC, 0xEE, 0xFF, 0x00, 0x44, 0x66, 0x77,
    0x00, 0x00, 0x22, 0x33, 0x00, 0x00, 0x00, 0x11,
    0xFF, 0x77, 0x33, 0x11, 0x88, 0xCC, 0xEE, 0xFF };

static void hz_draw(void) __naked
{
__asm
    ld   a,(_cl_y0)
    ld   b,a
    ld   a,(_cl_y1)
    ld   c,a
    cp   b
    jr   nc,hd_r1
    ld   c,b
    ld   b,a                    ; B = top row, C = bottom row
hd_r1:
    ld   a,(_pl_lo)
    cp   b
    jr   c,hd_r2
    ld   a,b
    ld   (_pl_lo),a
hd_r2:
    ld   a,(_pl_hi)
    cp   c
    jr   nc,hd_r3
    ld   a,c
    ld   (_pl_hi),a
hd_r3:
    ld   hl,(_cl_x1)            ; left to right
    ld   de,(_cl_x0)
    or   a
    sbc  hl,de
    jr   nc,hd_lr
    ld   hl,(_cl_x1)
    ld   (_cl_x0),hl
    ld   (_cl_x1),de
    ld   hl,(_cl_y0)
    ld   de,(_cl_y1)
    ld   (_cl_y0),de
    ld   (_cl_y1),hl
    ld   hl,(_cl_x1)
    ld   de,(_cl_x0)
    or   a
    sbc  hl,de
hd_lr:
    ld   a,(_cl_y0)             ; HL = dx; B = |dy|, rs_sy = its sign
    ld   (_rs_y),a
    ld   b,a
    ld   a,(_cl_y1)
    sub  b
    ld   c,#1
    jr   nc,hd_dn
    neg
    ld   c,#0xFF
hd_dn:
    ld   b,a
    ld   a,c
    ld   (_rs_sy),a
    ld   a,b
    or   a
    jr   z,hd_flat
    ld   a,h
    or   a
    jr   nz,hd_long             ; over 255 across
    push hl
    ld   e,b
    ld   d,#0
    ld   h,d
    ld   l,e
    add  hl,hl
    add  hl,de
    ex   de,hl                  ; DE = 3 |dy|
    pop  hl
    push hl
    or   a
    sbc  hl,de
    pop  hl
    jr   nc,hd_fast             ; runs of 3 or more
hd_raw:
    ld   hl,(_cl_x0)            ; pixel by pixel
    ld   (_ln),hl
    ld   a,(_cl_y0)
    ld   (_ln+2),a
    ld   hl,(_cl_x1)
    ld   (_ln+3),hl
    ld   a,(_cl_y1)
    ld   (_ln+5),a
    jp   _line_raw
hd_flat:
    ld   de,(_cl_x0)
    ld   bc,(_cl_x1)
    ld   a,(_rs_y)
    jp   hz_span
hd_long:                        ; over 255 across: runs if flat enough,
    push hl                     ; else two halves pixel by pixel
    ld   e,b
    ld   d,#0
    ld   h,d
    ld   l,e
    add  hl,hl
    add  hl,de
    ex   de,hl
    pop  hl
    push hl
    or   a
    sbc  hl,de
    pop  hl
    jr   nc,hd_fast
    ld   hl,(_cl_x0)            ; the middle point
    ld   de,(_cl_x1)
    add  hl,de
    srl  h
    rr   l
    push hl
    ld   a,(_cl_y0)
    ld   b,a
    ld   a,(_cl_y1)
    add  a,b
    rra
    push af
    ld   hl,(_cl_x0)
    ld   (_ln),hl
    ld   a,(_cl_y0)
    ld   (_ln+2),a
    pop  af
    pop  hl
    ld   (_ln+3),hl
    ld   (_ln+5),a
    ld   (_cl_x0),hl
    ld   (_cl_y0),a
    call _line_raw
    jr   hd_raw

; runs: HL = dx, B = |dy| (1..106, dx >= 3 |dy|), rows go rs_sy
hd_fast:
    ld   a,b
    add  a,a
    ld   c,a                    ; C = 2 dy
    ld   (hf_d1+1),a
    ld   (hf_d2+1),a
    push bc
    call hz_div                 ; L = q = dx / 2dy, A = r
    pop  bc
    ld   d,a
    ld   a,l
    inc  a
    ld   (hf_fin+1),a           ; last run q + 1
    ld   a,l
    add  a,a
    ld   e,a                    ; whole = 2q (+1)
    ld   a,d
    cp   b
    jr   c,hf_w0
    sub  b
    inc  e
hf_w0:
    add  a,a
    ld   (hf_r2+1),a            ; 2 (dx % dy)
    ld   a,e
    ld   (hf_wh+1),a
    ld   (hf_wh2+1),a
    ld   a,d                    ; first run and the fraction
    or   a
    jr   z,hf_r0
    dec  a
    ld   (_hf_frac),a           ; r - 1
    ld   a,l
    inc  a                      ; q + 1
    jr   hf_go
hf_r0:
    ld   a,c
    dec  a
    ld   (_hf_frac),a           ; 2dy - 1
    ld   a,l                    ; q
hf_go:
    push af
    ld   a,(_pl_bits)
    ld   (hf_pm1+1),a
    ld   (hf_pm2+1),a
    ld   (hf_pm3+1),a
    ld   (hf_pm4+1),a
    ld   hl,#hf_down
    ld   a,(_rs_sy)
    rla
    jr   nc,hf_dir
    ld   hl,#hf_up
hf_dir:
    ld   (hf_c1+1),hl
    ld   (hf_c2+1),hl
    ld   a,(_cl_y0)             ; HL = first byte, C = its pixel
    ld   l,a
    ld   h,#0
    add  hl,hl
    ld   de,#_line_at
    add  hl,de
    ld   e,(hl)
    inc  hl
    ld   d,(hl)
    ld   hl,(_cl_x0)
    ld   a,l
    and  #3
    ld   c,a
    srl  h
    rr   l
    srl  h
    rr   l
    add  hl,de
    pop  af
    call hf_span                ; the first run
    dec  b
    jr   z,hf_last
hf_mid:
hf_c1:
    call hf_down
    ld   a,(_hf_frac)
hf_r2:
    add  a,#0
    jr   c,hf_ex
hf_d1:
    cp   #0
    jr   c,hf_nx
hf_ex:
hf_d2:
    sub  #0
    ld   (_hf_frac),a
hf_wh:
    ld   a,#0
    inc  a
    jr   hf_dr
hf_nx:
    ld   (_hf_frac),a
hf_wh2:
    ld   a,#0
hf_dr:
    call hf_span
    djnz hf_mid
hf_last:
hf_c2:
    call hf_down
hf_fin:
    ld   a,#0

; A pixels (1..163) from pixel C of the byte at HL; HL and C follow on
hf_span:
    add  a,c
    cp   #5
    jr   nc,hf_m
    ld   d,a                    ; within the byte: mask [4p + t - 1]
    ld   a,c
    add  a,a
    add  a,a
    add  a,d
    dec  a
    call hf_mask
hf_pm1:
    and  #0
    or   (hl)
    ld   (hl),a
    ld   a,d
    and  #3
    ld   c,a
    ret  nz
    inc  hl
    ret
hf_m:
    ld   d,a                    ; t = p + n
    ld   a,c
    add  a,#16
    call hf_mask
hf_pm2:
    and  #0
    or   (hl)
    ld   (hl),a
    inc  hl
    ld   a,d
    sub  #4
    ld   e,a                    ; pixels left
    srl  a
    srl  a
    jr   z,hf_nf
    ld   d,a
hf_full:
    ld   a,(hl)
hf_pm3:
    or   #0
    ld   (hl),a
    inc  hl
    dec  d
    jr   nz,hf_full
hf_nf:
    ld   a,e
    and  #3
    ld   c,a
    ret  z
    add  a,#19
    call hf_mask
hf_pm4:
    and  #0
    or   (hl)
    ld   (hl),a
    ret
; A = hz_masks[A]
hf_mask:
    push hl
    ld   hl,#_hz_masks
    add  a,l
    ld   l,a
    adc  a,h
    sub  l
    ld   h,a
    ld   a,(hl)
    pop  hl
    ret
; the next row down / up
hf_down:
    ld   a,h
    add  a,#8
    ld   h,a
    ret  nc
    ld   a,l
    add  a,#0x50
    ld   l,a
    ld   a,h
    adc  a,#0xC0
    ld   h,a
    ret
hf_up:
    ld   a,h
    sub  #8
    ld   h,a
    cp   #0xC0
    ret  nc
    ld   a,l
    add  a,#0xB0
    ld   l,a
    ld   a,h
    adc  a,#0x3F
    ld   h,a
    ret

; HL = HL / C, A = HL % C
hz_div:
    xor  a
    ld   b,#16
hz_dv1:
    add  hl,hl
    rla
    jr   c,hz_dv2
    cp   c
    jr   c,hz_dv3
hz_dv2:
    sub  c
    inc  l
hz_dv3:
    djnz hz_dv1
    ret

; pixels DE..BC (DE <= BC) of row A into the plane
hz_span:
    push bc
    ld   l,a
    ld   h,#0
    add  hl,hl
    ld   bc,#_line_at
    add  hl,bc
    ld   a,(hl)
    inc  hl
    ld   h,(hl)
    ld   l,a
    ld   a,e
    and  #3
    ld   c,a                    ; C = first pixel in its byte
    srl  d
    rr   e
    srl  d
    rr   e
    add  hl,de                  ; HL = first byte
    ld   b,e
    pop  de
    ld   a,e
    and  #3
    push af                     ; last pixel in its byte
    srl  d
    rr   e
    srl  d
    rr   e
    ld   a,e
    sub  b
    ld   b,a                    ; B = bytes after the first
    ld   a,c
    ld   de,#_hz_masks + 16
    add  a,e
    ld   e,a
    adc  a,d
    sub  e
    ld   d,a
    ld   a,(de)
    ld   c,a                    ; C = mask of the first byte
    pop  af
    ld   de,#_hz_masks + 20
    add  a,e
    ld   e,a
    adc  a,d
    sub  e
    ld   d,a
    ld   a,(de)
    ld   e,a                    ; E = mask of the last byte
    ld   a,(_pl_bits)
    ld   d,a
    ld   a,b
    or   a
    jr   nz,hs_multi
    ld   a,c
    and  e
    and  d
    or   (hl)
    ld   (hl),a
    ret
hs_multi:
    ld   a,c
    and  d
    or   (hl)
    ld   (hl),a
    inc  hl
    dec  b
    jr   z,hs_last
hs_mid:
    ld   a,(hl)
    or   d
    ld   (hl),a
    inc  hl
    djnz hs_mid
hs_last:
    ld   a,e
    and  d
    or   (hl)
    ld   (hl),a
    ret
__endasm;
}

/* clear the plane in rows y0..y0+n-1: every byte ANDed with keep */
static u8 clr_y0, clr_n, clr_keep;
static void clear_rows(void) __naked
{
__asm
    ld   a,(_clr_keep)
    ld   c,a
    ld   a,(_clr_y0)
    ld   l,a
    ld   h,#0
    add  hl,hl
    ld   de,#_line_at
    add  hl,de
    ld   a,(_clr_n)
    ld   b,a
cr_row:
    push bc
    ld   e,(hl)
    inc  hl
    ld   d,(hl)
    inc  hl
    push hl
    ex   de,hl
    ld   b,#5                   ; 5 x 16 bytes; rows start on 16, so only
cr_16:                          ; the last of a group can cross a page
    ld   a,(hl)
    and  c
    ld   (hl),a
    inc  l
    ld   a,(hl)
    and  c
    ld   (hl),a
    inc  l
    ld   a,(hl)
    and  c
    ld   (hl),a
    inc  l
    ld   a,(hl)
    and  c
    ld   (hl),a
    inc  l
    ld   a,(hl)
    and  c
    ld   (hl),a
    inc  l
    ld   a,(hl)
    and  c
    ld   (hl),a
    inc  l
    ld   a,(hl)
    and  c
    ld   (hl),a
    inc  l
    ld   a,(hl)
    and  c
    ld   (hl),a
    inc  l
    ld   a,(hl)
    and  c
    ld   (hl),a
    inc  l
    ld   a,(hl)
    and  c
    ld   (hl),a
    inc  l
    ld   a,(hl)
    and  c
    ld   (hl),a
    inc  l
    ld   a,(hl)
    and  c
    ld   (hl),a
    inc  l
    ld   a,(hl)
    and  c
    ld   (hl),a
    inc  l
    ld   a,(hl)
    and  c
    ld   (hl),a
    inc  l
    ld   a,(hl)
    and  c
    ld   (hl),a
    inc  l
    ld   a,(hl)
    and  c
    ld   (hl),a
    inc  hl
    djnz cr_16
    pop  hl
    pop  bc
    djnz cr_row
    ret
__endasm;
}

/* --- palette ------------------------------------------------------------- */
static volatile u8 pal_pen, pal_ink;
static u8 saved_inks[5];
static void pal_set_call(void) __naked
{
__asm
    ld   a,(_pal_ink)
    ld   b,a
    ld   c,a
    ld   a,(_pal_pen)
    call 0xBC32
    ret
__endasm;
}
static void border_set_call(void) __naked
{
__asm
    ld   a,(_pal_ink)
    ld   b,a
    ld   c,a
    call 0xBC38
    ret
__endasm;
}
static void set_ink(u8 pen, u8 ink)
{
    pal_pen = pen;
    pal_ink = ink;
    pal_set_call();
}
/* show plane p: its pen green, the other black; pen 3 (both) green */
static void show(u8 p)
{
    set_ink(1, p ? BLACK : GREEN);
    set_ink(2, p ? GREEN : BLACK);
}
static void restore_palette(void)
{
    u8 i;
    for (i = 0; i < 4; i++) set_ink(i, saved_inks[i]);
    pal_ink = saved_inks[4];
    border_set_call();
}

/* --- time ---------------------------------------------------------------- */
static u16 now300, start300;      /* the low 16 bits do: a pass is 15000 */
static void time_please(void) __naked
{
__asm
    call 0xBD0D                 ; KL TIME PLEASE: DEHL = 1/300 s
    ld   (_now300),hl
    ret
__endasm;
}
static u16 ticks(void)
{
    time_please();
    return (u16)(now300 - start300) / 6;
}
static void ticks_reset(void)
{
    time_please();
    start300 = now300;
}

static void build_video(void)
{
    u8 n;
    for (n = 0; n < 5; n++) saved_inks[n] = KCFG_INKS[n];
    pal_ink = BLACK;
    border_set_call();
    set_ink(0, BLACK);
    set_ink(3, GREEN);
    show(0);
    build_lines();
}
static void plane_reset(void)
{
    ylo[0] = ylo[1] = 255;
    yhi[0] = yhi[1] = 0;
}
/* erase the frame two back from the hidden plane, then draw into it */
static void plane_begin(void)
{
    if (ylo[cur] <= yhi[cur]) {
        clr_y0 = ylo[cur];
        clr_n = (u8)(yhi[cur] - ylo[cur] + 1);
        clr_keep = cur ? 0xF0 : 0x0F;
        clear_rows();
    }
    pl_lo = 255; pl_hi = 0;
    set_plane(cur ? 0x0F : 0xF0);
}
#define text_begin()
static void plane_end(void)
{
    ylo[cur] = pl_lo; yhi[cur] = pl_hi;
    show(cur);
}
#elif defined(GB_MSX2)
#include "msx.h"
#elif defined(GB_PCW)
#include "pcw.h"
#else
#include "agon.h"
#endif
#ifndef CLEAR_SCREEN
#define CLEAR_SCREEN() gb_fill(0, 0, GB_COLS, GB_LINES, BGPEN)
#endif

/* --- frames -------------------------------------------------------------- */

#ifdef HZ_FCOUNT
u16 hz_frames;                     /* measuring builds only */
#endif
static void frame(u16 t)
{
    u8 n, cursor;
#ifdef HZ_FCOUNT
    hz_frames++;
#endif
    cur ^= 1;
    plane_begin();
#ifndef HZ_STARS_ONCE
    stars_draw();
#endif
    scene_frame(t);
    n = text_state(t, &cursor);
    text_begin();
    text_strokes(n, cursor);
    plane_end();
}

#ifndef HZ_KEYHIT
#define HZ_KEYHIT 0                /* a key down inside a frame (PCW) */
#endif

static void ss_paint(void)
{
    CLEAR_SCREEN();
    plane_reset();
}

static void new_pass(void)
{
    scene_new();
    stars_new();
    ticks_reset();
}

static void ss_frame(void)
{
    u8 f = gb_flags();
    u16 t;
    if (!armed) {
        while (gb_getkey()) ;
        if (!(f & (GB_CLICK | GB_FIRE | GB_QUIT))) { lmx = gb_mx(); lmy = gb_my(); armed = 1; }
        return;
    }
    if (gb_getkey() || HZ_KEYHIT || (f & (GB_CLICK | GB_FIRE | GB_QUIT)) ||
        gb_mx() != lmx || gb_my() != lmy) {
        restore_palette();
        WM_FS = 0;
        gb_wm_close();
        return;
    }
    t = ticks();
    if (t >= T_END) { ss_paint(); new_pass(); t = 0; }
    frame(t);
}

static const gb_win_t sswin = { 0, 0, GB_COLS, GB_LINES, ss_frame, ss_paint, 0, 0 };

void main(void)
{
    u8 n;
    lmx = gb_mx(); lmy = gb_my();
    armed = 0; cur = 0;
    gb_time();
    rng = (u16)((gb_sec << 8) ^ (gb_min << 3) ^ gb_hour ^ 0x4E4Fu);
    if (!rng) rng = 0x4E4Fu;

    WM_FS = 1;
    build_video();
    scene_init();
    gb_curhide();
    for (n = 64; n; n--) if (!gb_getkey()) break;
    ss_paint();
    new_pass();
    gb_wm_add(&sswin);
}
