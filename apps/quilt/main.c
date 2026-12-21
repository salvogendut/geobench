/* quilt - a claim-the-field arcade game that plays itself (#550).
 *
 * A screensaver that looks as if somebody were playing a game. The button
 * walks along the seams of an empty cloth and stitches threads across it.
 * When a thread reaches another seam, the side without the tangle is sewn up
 * as a new patch. Things that cost a life:
 *   the tangle  a closed shape that keeps changing its outline and squeezes
 *               into whatever cloth is left; it must not touch a loose thread
 *   the snips   small scissors that walk the seams
 *   fraying     a thread left hanging frays from its start to the button
 * At 75% the rest is sewn up, the finished quilt stays up for a moment, and
 * the next level has a faster tangle and more snips. No lives left: game over
 * and a new game.
 *
 * The board is a grid of 4x4-pixel cells, one byte each. Seams run only
 * through even columns and rows ("nodes" are cells with both even), so two of
 * them are never side by side and every walker turns at nodes only.
 *
 * Everything on screen goes through box (whole cells in one shade), bar (a
 * small rectangle in one pen) and line. Only those differ per target. */
#include "gb.h"

#ifndef WM_FS
#define WM_FS (*(volatile unsigned char *)0x130A)
#endif
#define KCFG_INKS ((volatile unsigned char *)0x122C)

typedef unsigned char u8;
typedef signed char s8;
typedef unsigned int u16;

/* Board size in cells (odd both ways), the row length with the two edge
 * cells, screen width in cells and the top of the board in lines. Pixels
 * below are 4 per cell; bar and line scale them to the screen. */
#if defined(GB_AGON_SAVER)
#define W 77
#define H 55
#define SCELLS 80
#define OY 16
#elif defined(GB_MSX2)
#define W 61
#define H 49
#define SCELLS 64
#define OY 14
#elif defined(GB_PCW)
#define W 87
#define H 57
#define SCELLS 90
#define OY 16
#else
#define W 77
#define H 45
#define SCELLS 80
#define OY 16              /* a multiple of 4: a cell never leaves its character row */
#endif
#define STRIDE (W + 2)
#define OX 1
#define CLOTH ((u16)(W - 2) * (H - 2))      /* cells inside the border */

/* Cell values. Up to MARK the cell is open cloth. */
#define EMPTY 0
#define MARK  1            /* cloth the tangle can reach, during a flood */
#define TRAIL 2
#define FRAY  3
#define WALL  4
#define OUT   5            /* the ring around the board */
#define PATCH 8            /* + style */
#define NSTYLE 64

enum { S_TITLE, S_PLAY, S_SEAL, S_FLOOD, S_SEW, S_DIE, S_UNDO, S_CLEAR, S_OVER };

#define GOAL     75
#define LIVES    3
#define NV       8         /* corners of the tangle */
#define NSNIP    3
#define TRAILMAX 150       /* cells in one thread */
#define NSTACK   64

/* Pens 1..3 for lines, text and figures; BG is the cloth. */
#if defined(GB_PCW) || defined(GB_AGON_SAVER)
#define BG 2
#else
#define BG 0
#endif
#define P_SEAM 1
#define P_SNIP 3

static u8 lmx, lmy, armed;
static u16 rng;
static u8 board[STRIDE * (H + 2)];
static u8 *rowp[H];                         /* cell (0, y) */

static u8 state, tick, timer, level, lives, slow, sew_all, pct;
static u16 score, left, gained;

/* the button */
static u8 bx, by, bdir, want, pause, idle, drawing, startx, starty;
static u8 seg_d[3], seg_n[3], nseg, segi;   /* the planned thread, in nodes */
static u8 trail_x[TRAILMAX + 2], trail_y[TRAILMAX + 2], ntrail, nfray, work;

/* the snips */
static u8 sx[NSNIP], sy[NSNIP], sd[NSNIP], nsnip, sacc, sspd, cut_by_snip;

/* the tangle: centre and speed in 1/64 pixel (so the cell is the high byte),
 * its cell, and one radius and phase per corner */
static int tx, ty, tvx, tvy, px, py;
static u8 tcx, tcy, tspd, tangled, tpen, rad[NV], pha[NV];
typedef struct { int x; u8 y; } point;
static point corners[NV + 1];               /* in board pixels, the first one twice */
static point outer[NV + 1];                 /* as drawn, in screen pixels */
#ifdef GB_AGON_SAVER
#define TWO_LINES                           /* a second outline inside the first */
static point inner[NV + 1];
#endif

static u8 gx, gy;                               /* go() and tangle_gap() */
static u8 *stack[NSTACK];
static u8 nstack, overflow, sewy;
static u8 st_a[NSTYLE], st_b[NSTYLE], st_k[NSTYLE], style, nshade;

static const int dstep[4] = { 1, STRIDE, -1, -STRIDE };      /* R D L U */
static const s8 sin32[32] = {
    0, 12, 24, 36, 45, 53, 59, 63, 64, 63, 59, 53, 45, 36, 24, 12,
    0, -12, -24, -36, -45, -53, -59, -63, -64, -63, -59, -53, -45, -36, -24, -12,
};

/* A 16-bit LCG; rr(n) spreads its high byte over 0..n-1. The argument goes
 * through a static: SDCC has miscompiled this helper with n in a register. */
static u8 rr(u8 n)
{
    static u8 range;
    range = n;
    rng = (u16)(rng * 25173u + 13849u);
    return (u8)(((rng >> 8) * (u16)range) >> 8);
}

/* The cell at x,y, and the screen position of a cell (cell -1 is allowed). */
static u8 *at(u8 x, u8 y) { return rowp[y] + x; }
static u16 xpix(u8 cx) { return (u16)(u8)(OX + cx) << 2; }
static u8 ypix(u8 cy) { return (u8)(OY + (u8)(cy << 2)); }

/* Moves gx,gy n cells in direction d. */
static void go(u8 d, u8 n)
{
    if (!d) gx += n;
    else if (d == 1) gy += n;
    else if (d == 2) gx -= n;
    else gy -= n;
}

/* --- drawing primitives --------------------------------------------------- */
/* bar: pen rectangle, x y w h in screen pixels (4 per cell across).
 * line: thin line from p[0] to p[1] in lpen, same pixels.
 * box: n cells of row cy from cx in a shade; NOSHADE is the cloth colour. */
#define NOSHADE 255
static u8 lpen;

#if defined(GB_AGON_SAVER)
static const u8 shades[] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13 };
static void bar(u16 x, u8 y, u8 w, u8 h, u8 pen)
{
    shape(x << ag_vga, (u16)y << ag_vga, ((x + w) << ag_vga) - 1,
          (((u16)y + h) << ag_vga) - 1, pen, 101);
}
static void line(const point *p)
{
    shape(p[0].x << ag_vga, (u16)p[0].y << ag_vga, p[1].x << ag_vga, (u16)p[1].y << ag_vga, lpen, 5);
}
static void box(u8 cx, u8 cy, u8 n, u8 shade)
{
    u16 x = xpix(cx), y = ypix(cy);
    shape(x << ag_vga, y << ag_vga, ((x + ((u16)n << 2)) << ag_vga) - 1,
          ((y + 4) << ag_vga) - 1, shade == NOSHADE ? BG : shades[shade], 101);
}
#elif defined(GB_MSX2) || defined(GB_PCW)
#ifdef GB_MSX2
#define GLINE ((volatile u16 *)0xC030)
#define GLINE_PEN (*(volatile u8 *)0xC038)
#define XS 1                                /* 8 screen pixels per cell */
#define MSX_SCRMOD (*(volatile u8 *)0xFCAF)
/* Screen 7 in hue order after the three ink pens of Screen 6 */
static const u8 shades[] = { 3, 9, 6, 12, 4, 15, 8, 11, 5, 13, 7, 10 };
static const u8 shades6[] = { 2, 3, 1 };
static u8 mode7;
#else
#define GLINE ((volatile u16 *)0x0F10)
#define GLINE_PEN (*(volatile u8 *)0x0F18)
#define XS 0
#endif
static void fw_line(void) __naked
{
__asm
    call 0x8009
    ret
__endasm;
}
static void line(const point *p)
{
    GLINE[0] = (u16)p->x << XS; GLINE[1] = p->y;
    p++;
    GLINE[2] = (u16)p->x << XS; GLINE[3] = p->y;
    GLINE_PEN = lpen;
    fw_line();
}
static void bar(u16 x, u8 y, u8 w, u8 h, u8 pen)
{
    static u16 a, b;
    a = x << XS;
    b = (u16)w << XS;
    if (pen < 4 && !(((u8)a | (u8)b) & 3)) {    /* gb_fill has the four desktop pens */
        gb_fill((u8)(a >> 2), y, (u8)(b >> 2), h, pen);
        return;
    }
    b += a - 1;
    GLINE_PEN = pen;
    if (w < h && w < 3) {                   /* the fewer lines, the better */
        for (; a <= b; a++) {
            GLINE[0] = GLINE[2] = a; GLINE[1] = y; GLINE[3] = (u8)(y + h - 1);
            fw_line();
        }
        return;
    }
    for (; h; h--, y++) {
        GLINE[0] = a; GLINE[2] = b; GLINE[1] = GLINE[3] = y;
        fw_line();
    }
}
#ifdef GB_MSX2
static void box(u8 cx, u8 cy, u8 n, u8 shade)
{
    bar(xpix(cx), ypix(cy), (u8)(n << 2), 4,
        shade == NOSHADE ? BG : mode7 ? shades[shade] : shades6[shade]);
}
#else
/* The PCW has one colour, so its patches are textures: four native bytes, one
 * per line of a cell. */
static const u8 shades[][4] = {
    { 0xFF, 0xFF, 0xFF, 0xFF }, { 0xAA, 0x55, 0xAA, 0x55 }, { 0x88, 0x00, 0x22, 0x00 },
    { 0xFF, 0x00, 0xFF, 0x00 }, { 0xC3, 0x3C, 0x3C, 0xC3 }, { 0x88, 0x44, 0x22, 0x11 },
    { 0xEE, 0xBB, 0xEE, 0xBB }, { 0xCC, 0xCC, 0x33, 0x33 },
};
static u8 strip[4 * 16];
static void box(u8 cx, u8 cy, u8 n, u8 shade)
{
    static u8 i, k, m, *p;
    static const u8 *s;
    cx += OX;
    cy = ypix(cy);
    if (shade == NOSHADE) { gb_fill(cx, cy, n, 4, BG); return; }
    s = shades[shade];
    while (n) {
        m = n > 16 ? 16 : n;
        p = strip;
        for (k = 0; k < 4; k++) for (i = m; i; i--) *p++ = s[k];
        gb_restorerect(cx, cy, m, 4, strip);
        cx += m;
        n -= m;
    }
}
#endif
#else
/* CPC: the Mode-1 screen at #C000 through a table of line addresses. */
static u16 line_at[GB_LINES];
static const u8 penbyte[4] = { 0x00, 0xF0, 0x0F, 0xFF };
static const u8 from[4] = { 0xFF, 0x77, 0x33, 0x11 }, upto[4] = { 0x88, 0xCC, 0xEE, 0xFF };
/* solid pens 2 and 3, then checkered pairs of two pens, even and odd lines */
static const u8 shades[][2] = {
    { 0x0F, 0x0F }, { 0xFF, 0xFF }, { 0xAF, 0x5F }, { 0xA5, 0x5A }, { 0xFA, 0xF5 }, { 0x0A, 0x05 },
};
static void build_lines(void)
{
    u16 a = 0xC000u;
    u8 y;
    for (y = 0; y < GB_LINES; y++) {
        line_at[y] = a;
        a += 0x800u;
        if (a < 0x800u) a += 0xC050u;       /* wrapped: next character row */
    }
}
static void bar(u16 x, u8 y, u8 w, u8 h, u8 pen)
{
    static u8 c, e, n, a, z, ink, *p;
    c = (u8)(x >> 2);
    a = from[(u8)x & 3];
    x += w - 1;
    e = (u8)(x >> 2) - c;
    z = upto[(u8)x & 3];
    ink = penbyte[pen];
    if (!e) a &= z;
    for (; h; h--, y++) {
        p = (u8 *)(line_at[y] + c);
        *p = (u8)((*p & (u8)~a) | (ink & a));
        if (!e) continue;
        for (n = e; --n; ) *++p = ink;
        p++;
        *p = (u8)((*p & (u8)~z) | (ink & z));
    }
}
/* n bytes on each of the four lines of a cell row, two bytes in turns. */
static u8 b_n;
static u16 b_two;
static void box_rows(u8 *p) __naked
{
    (void)p;
__asm
    ld   a,(_b_n)
    ld   c,a
    ld   de,(_b_two)
    call lq_two
lq_two:
    call lq_row
lq_row:
    ld   b,c
    push hl
lq_byte:
    ld   (hl),e
    inc  hl
    djnz lq_byte
    pop  hl
    ld   a,h
    add  a,#8
    ld   h,a
    ld   a,e
    ld   e,d
    ld   d,a
    ret
__endasm;
}
static void box(u8 cx, u8 cy, u8 n, u8 shade)
{
    b_n = n;
    b_two = shade == NOSHADE ? 0 : *(const u16 *)shades[shade];
    box_rows((u8 *)(line_at[ypix(cy)] + (u8)(OX + cx)));
}
/* Bresenham, always downwards, with the sides, the ink and the step to the
 * left or right patched into the code. Lines are under 128 pixels. The mask
 * in C keeps the other three pixels of the byte; rotating it carries out a 0
 * exactly when the line enters the next byte. */
static const u8 keep[4] = { 0x77, 0xBB, 0xDD, 0xEE };
static void line(const point *p) __naked
{
    (void)p;
__asm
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
    jr   nc,lq_down
    neg                         ; upwards: start from the other end
    ex   de,hl
    ld   c,a
    ld   a,b
    sub  c
    ld   b,a
    ld   a,c
lq_down:
    ld   c,a                    ; C = dy
    or   a
    sbc  hl,de
    ld   a,l                    ; A = dx
    ld   hl,#0x2309             ; rrc c, inc hl: to the right
    jr   nc,lq_right
    neg
    ld   hl,#0x2B01             ; rlc c, dec hl
lq_right:
    push af
    ld   a,l
    ld   (lq_turn1+1),a
    ld   (lq_turn2+1),a
    ld   a,h
    ld   (lq_step1),a
    ld   (lq_step2),a
    ld   l,b                    ; HL = line_at[y0] + x0 / 4
    ld   h,#0
    add  hl,hl
    ld   a,l
    add  a,#<(_line_at)
    ld   l,a
    ld   a,h
    adc  a,#>(_line_at)
    ld   h,a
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
    ld   e,a
    ld   d,#0
    push hl
    ld   hl,#_keep
    add  hl,de
    ld   d,(hl)
    ld   a,(_lpen)
    ld   e,a
    ld   hl,#_penbyte
    ld   a,l
    add  a,e
    ld   l,a
    jr   nc,lq_pen
    inc  h
lq_pen:
    ld   a,(hl)
    ld   (lq_ink1+1),a
    ld   (lq_ink2+1),a
    ld   (lq_ink3+1),a
    ld   (lq_ink4+1),a
    pop  hl
    pop  af                     ; A = dx, C = dy, D = keep
    cp   c
    jr   c,lq_steep
    ld   b,a                    ; wide: across every time, down now and then
    ld   (lq_dx1+1),a
    ld   a,c
    ld   (lq_dy1+1),a
    ld   c,d
    ld   a,b
    srl  a
    ld   e,a                    ; E = error term
    inc  b
lq_wide:
lq_ink1:
    ld   a,#0
    xor  (hl)
    and  c
lq_ink2:
    xor  #0
    ld   (hl),a
    ld   a,e
lq_dy1:
    sub  #0
    jr   nc,lq_level
lq_dx1:
    add  a,#0
    ld   e,a
    ld   a,h
    add  a,#8
    ld   h,a
    jr   nc,lq_turn1
    ld   a,l
    add  a,#0x50
    ld   l,a
    ld   a,h
    adc  a,#0xC0
    ld   h,a
    jr   lq_turn1
lq_level:
    ld   e,a
lq_turn1:
    rrc  c
    jr   c,lq_same1
lq_step1:
    inc  hl
lq_same1:
    djnz lq_wide
    ret
lq_steep:
    ld   (lq_dx2+1),a           ; steep: down every time, across now and then
    ld   a,c
    ld   (lq_dy2+1),a
    ld   b,a
    ld   c,d
    srl  a
    ld   e,a
    inc  b
lq_tall:
lq_ink3:
    ld   a,#0
    xor  (hl)
    and  c
lq_ink4:
    xor  #0
    ld   (hl),a
    ld   a,e
lq_dx2:
    sub  #0
    jr   nc,lq_same2
lq_dy2:
    add  a,#0
lq_turn2:
    rrc  c
    jr   c,lq_same2
lq_step2:
    inc  hl
lq_same2:
    ld   e,a
    ld   a,h
    add  a,#8
    ld   h,a
    jr   nc,lq_row2
    ld   a,l
    add  a,#0x50
    ld   l,a
    ld   a,h
    adc  a,#0xC0
    ld   h,a
lq_row2:
    djnz lq_tall
    ret
__endasm;
}
#endif

/* --- colour --------------------------------------------------------------- */
#if !defined(GB_AGON_SAVER) && !defined(GB_PCW)
/* Firmware inks per level: seams and text, then the two cloth colours. */
#define NTRIO 6
static const u8 trio[NTRIO][3] = {
    { 26, 6, 20 }, { 25, 8, 18 }, { 26, 15, 11 }, { 26, 2, 24 }, { 25, 7, 21 }, { 26, 12, 17 },
};
static u8 saved_inks[5];
static volatile u8 pal_pen, pal_ink;
#ifdef GB_MSX2
static void pal_set_call(void) __naked
{
__asm
    ld   a,(_pal_ink)
    ld   b,a
    ld   a,(_pal_pen)
    call 0x8006
    ret
__endasm;
}
#else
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
#endif
static void set_ink(u8 pen, u8 ink)
{
    pal_pen = pen;
    pal_ink = ink;
    pal_set_call();
}
static void level_inks(void)
{
    const u8 *t = trio[(u8)(level - 1) % NTRIO];
#ifdef GB_MSX2
    if (mode7) { set_ink(1, 26); set_ink(3, 6); return; }
#endif
    set_ink(1, t[0]);
    set_ink(2, t[1]);
    set_ink(3, t[2]);
}
static void restore_palette(void)
{
    u8 i;
    for (i = 0; i < 4; i++) set_ink(i, saved_inks[i]);
#ifndef GB_MSX2
    pal_ink = saved_inks[4];
    border_set_call();
#endif
}
#else
#define level_inks() ((void)0)
#endif

/* The tangle changes colour now and then. */
static void tangle_pen(void)
{
#if defined(GB_AGON_SAVER)
    tpen = (u8)(3 + rr(7));
#elif defined(GB_PCW)
    tpen = 1;
#else
#ifdef GB_MSX2
    if (mode7) { tpen = shades[rr(12)]; return; }
#endif
    tpen = (u8)(2 + rr(2));
#endif
}

/* --- text: a 3x5 font in blocks of s pixels ------------------------------- */
static const u16 font[37] = {               /* 0-9 A-Z %, top row first */
    0x7B6F, 0x2C97, 0x73E7, 0x72CF, 0x5BC9, 0x79CF, 0x79EF, 0x7252,
    0x7BEF, 0x7BCF, 0x7BED, 0x6BAE, 0x7927, 0x6B6E, 0x79A7, 0x79A4,
    0x796F, 0x5BED, 0x7497, 0x126F, 0x5BAD, 0x4927, 0x5FED, 0x6B6D,
    0x7B6F, 0x7BE4, 0x7B79, 0x7BAD, 0x79CF, 0x7492, 0x5B6F, 0x5B6A,
    0x5BFD, 0x5AAD, 0x5A92, 0x72A7, 0x52A5,
};
static void text(u8 cx, u8 y, u8 s, const char *t, u8 pen)
{
    static u8 r, c, yy;
    static u16 g, x, xx;
    for (x = (u16)cx << 2; (c = (u8)*t) != 0; t++, x = xx + s) {
        c = c == '%' ? 36 : c >= 'A' ? (u8)(c - 'A' + 10) : (u8)(c - '0');
        g = c < 37 ? font[c] << 1 : 0;      /* anything else is a space */
        yy = y;
        for (r = 5; r; r--, yy += s) {
            xx = x;
            for (c = 3; c; c--, xx += s) {
                if (g & 0x8000u) bar(xx, yy, s, s, pen);
                g <<= 1;
            }
        }
    }
}

/* --- cells ---------------------------------------------------------------- */
static u8 shade_at(u8 v, u8 cx, u8 cy)
{
    static u8 s, t;
    s = v;
    switch (st_k[s]) {
    case 1:  t = cx ^ cy; break;                             /* checks */
    case 2:  t = cy; break;                                  /* stripes across */
    case 3:  t = cx; break;                                  /* stripes down */
    case 4:  t = cx + cy; break;                             /* diagonals */
    case 5:  t = (cx & cy & 1) ? cx ^ cy : 0; break;         /* dots */
    default: t = 0;
    }
    return (t & 2) ? st_b[s] : st_a[s];
}

/* One cell as the board has it. cx and cy may be one off the board. Seams and
 * threads are at most a cross: three masks of four pixels for its top, its
 * two middle lines and its bottom. */
#if defined(GB_AGON_SAVER)
static void tile(u8 cx, u8 cy, u8 top, u8 mid, u8 bottom, u8 pen)
{
    static u8 y, a;
    static u16 x;
    box(cx, cy, 1, NOSHADE);
    x = xpix(cx);
    y = ypix(cy);
    if (mid) {
        a = (mid & 8) ? 0 : 1;
        bar(x + a, y + 1, ((mid & 1) ? 4 : 3) - a, 2, pen);
    }
    if (top | bottom) {
        a = top ? 0 : 1;
        bar(x + 1, y + a, 2, (bottom ? 4 : 3) - a, pen);
    }
}
#elif defined(GB_MSX2)
static u8 tiles[8];
static void two(u8 *t, u8 m, u8 pen)        /* four board pixels, eight on screen */
{
    pen = pen == 1 ? 0x55 : 0xFF;
    t[0] = (((m & 8) ? 0xF0 : 0) | ((m & 4) ? 0x0F : 0)) & pen;
    t[1] = (((m & 2) ? 0xF0 : 0) | ((m & 1) ? 0x0F : 0)) & pen;
}
static void tile(u8 cx, u8 cy, u8 top, u8 mid, u8 bottom, u8 pen)
{
    two(tiles, top, pen);
    two(tiles + 2, mid, pen);
    tiles[4] = tiles[2];
    tiles[5] = tiles[3];
    two(tiles + 6, bottom, pen);
    gb_restorerect((u8)(OX + cx) << 1, ypix(cy), 2, 4, tiles);
}
#elif defined(GB_PCW)
static u8 tiles[4];
static u8 wide(u8 m, u8 pen)                /* two dots per pixel, one for pen 3 */
{
    static u8 r;
    r = ((m & 8) ? 0xC0 : 0) | ((m & 4) ? 0x30 : 0) | ((m & 2) ? 0x0C : 0) | ((m & 1) ? 0x03 : 0);
    return pen == 1 ? r : r & 0xAA;
}
static void tile(u8 cx, u8 cy, u8 top, u8 mid, u8 bottom, u8 pen)
{
    tiles[0] = wide(top, pen);
    tiles[1] = tiles[2] = wide(mid, pen);
    tiles[3] = wide(bottom, pen);
    gb_restorerect(OX + cx, ypix(cy), 1, 4, tiles);
}
#else
static void tile(u8 cx, u8 cy, u8 top, u8 mid, u8 bottom, u8 pen)
{
    static u8 *p, ink;
    ink = penbyte[pen];
    p = (u8 *)(line_at[ypix(cy)] + (u8)(OX + cx));
    *p = (top | (top << 4)) & ink;
    p += 0x800;
    mid = (mid | (mid << 4)) & ink;
    *p = mid;
    p += 0x800;
    *p = mid;
    p += 0x800;
    *p = (bottom | (bottom << 4)) & ink;
}
#endif
static void cell(const u8 *p, u8 cx, u8 cy)
{
    static u8 v, mid;
    v = *p;
    if (v >= PATCH) { box(cx, cy, 1, shade_at(v - PATCH, cx, cy)); return; }
    if (v <= MARK || v == OUT || (v != WALL && !((cx ^ cy) & 1))) {
        box(cx, cy, 1, NOSHADE);
        return;
    }
    if (v != WALL) {                        /* a thread: one stitch per edge */
        v = v == TRAIL ? P_SEAM : P_SNIP;
        if (cx & 1) tile(cx, cy, 0, 15, 0, v);
        else        tile(cx, cy, 6, 6, 6, v);
        return;
    }
    mid = 6;
    if (p[-1] == WALL) mid = 14;
    if (p[1] == WALL) mid |= 1;
    tile(cx, cy, p[-STRIDE] == WALL ? 6 : 0, mid, p[STRIDE] == WALL ? 6 : 0, P_SEAM);
}
static void cell_at(u8 cx, u8 cy) { cell(at(cx, cy), cx, cy); }

/* The figures: a button, and the snips open and shut. 8x8 and centred on
 * their cell, so they always start two pixels into a byte. Dark pixels around
 * them and in their holes keep them clear of the patches. */
#if !defined(GB_AGON_SAVER) && !defined(GB_MSX2) && !defined(GB_PCW)
static const u8 figure[3][48] = {           /* what to keep, what to ink */
    {   /* button */
        0xFF, 0x00, 0x00, 0xFF, 0xFF, 0x00,
        0xEE, 0x11, 0x00, 0xFF, 0x77, 0x88,
        0xCC, 0x33, 0x00, 0x66, 0x33, 0xCC,
        0xCC, 0x33, 0x00, 0xFF, 0x33, 0xCC,
        0xCC, 0x33, 0x00, 0xFF, 0x33, 0xCC,
        0xCC, 0x33, 0x00, 0x66, 0x33, 0xCC,
        0xEE, 0x11, 0x00, 0xFF, 0x77, 0x88,
        0xFF, 0x00, 0x00, 0xFF, 0xFF, 0x00,
    },
    {   /* snips open */
        0xDD, 0x22, 0xFF, 0x00, 0xBB, 0x44,
        0xCC, 0x33, 0x00, 0x00, 0x33, 0xCC,
        0xCC, 0x11, 0x00, 0x99, 0x33, 0x88,
        0xEE, 0x00, 0x00, 0xFF, 0x77, 0x00,
        0xEE, 0x00, 0x00, 0x66, 0x77, 0x00,
        0xCC, 0x11, 0x00, 0x99, 0x33, 0x88,
        0xCC, 0x22, 0x00, 0x66, 0x33, 0x44,
        0xEE, 0x11, 0x00, 0x99, 0x77, 0x88,
    },
    {   /* and shut */
        0xFF, 0x00, 0x00, 0x66, 0xFF, 0x00,
        0xFF, 0x00, 0x00, 0x66, 0xFF, 0x00,
        0xFF, 0x00, 0x00, 0x66, 0xFF, 0x00,
        0xFF, 0x00, 0x00, 0x66, 0xFF, 0x00,
        0xFF, 0x00, 0x00, 0x66, 0xFF, 0x00,
        0xCC, 0x11, 0x00, 0x99, 0x33, 0x88,
        0xCC, 0x22, 0x00, 0x66, 0x33, 0x44,
        0xEE, 0x11, 0x00, 0x99, 0x77, 0x88,
    },
};
static void figure_at(u16 x, u8 y, u8 k, u8 pen)
{
    const u8 *f = figure[k];
    u8 *p;
    static u8 r, ink;
    ink = penbyte[pen];
    x >>= 2;
    for (r = 8; r; r--, y++) {
        p = (u8 *)(line_at[y] + x);
        *p = (*p & *f++) | (ink & *f++);
        p++;
        *p = (*p & *f++) | (ink & *f++);
        p++;
        *p = (*p & *f++) | (ink & *f++);
    }
}
#else
/* As runs of pixels: line and column, then twice the length plus 1 if dark. */
static const u8 run_button[] = {
    0x02, 0x08, 0x11, 0x0C, 0x20, 0x04, 0x22, 0x03, 0x23, 0x04, 0x25, 0x03,
    0x26, 0x04, 0x30, 0x10, 0x40, 0x10, 0x50, 0x04, 0x52, 0x03, 0x53, 0x04,
    0x55, 0x03, 0x56, 0x04, 0x61, 0x0C, 0x72, 0x08,
    0xFF
};
static const u8 run_open[] = {
    0x00, 0x02, 0x07, 0x02, 0x10, 0x04, 0x12, 0x09, 0x16, 0x04, 0x20, 0x03,
    0x21, 0x04, 0x23, 0x05, 0x25, 0x04, 0x27, 0x03, 0x31, 0x03, 0x32, 0x08,
    0x36, 0x03, 0x41, 0x05, 0x43, 0x04, 0x45, 0x05, 0x50, 0x03, 0x51, 0x04,
    0x53, 0x05, 0x55, 0x04, 0x57, 0x03, 0x60, 0x02, 0x61, 0x05, 0x63, 0x04,
    0x65, 0x05, 0x67, 0x02, 0x71, 0x04, 0x73, 0x05, 0x75, 0x04,
    0xFF
};
static const u8 run_shut[] = {
    0x02, 0x03, 0x03, 0x04, 0x05, 0x03, 0x12, 0x03, 0x13, 0x04, 0x15, 0x03,
    0x22, 0x03, 0x23, 0x04, 0x25, 0x03, 0x32, 0x03, 0x33, 0x04, 0x35, 0x03,
    0x42, 0x03, 0x43, 0x04, 0x45, 0x03, 0x50, 0x03, 0x51, 0x04, 0x53, 0x05,
    0x55, 0x04, 0x57, 0x03, 0x60, 0x02, 0x61, 0x05, 0x63, 0x04, 0x65, 0x05,
    0x67, 0x02, 0x71, 0x04, 0x73, 0x05, 0x75, 0x04,
    0xFF
};
static const u8 *const figure[3] = { run_button, run_open, run_shut };
static void figure_at(u16 x, u8 y, u8 k, u8 pen)
{
    static const u8 *f;
    static u8 a, n;
    for (f = figure[k]; *f != 255; f++) {
        a = *f++;
        n = *f;
        bar(x + (a & 15), y + (a >> 4), n >> 1, 1, (n & 1) ? BG : pen);
    }
}
#endif
static void sprite(u8 cx, u8 cy, u8 k, u8 pen)
{
    figure_at(xpix(cx) - 2, ypix(cy) - 2, k, pen);
}
static void show_button(u8 pen) { sprite(bx, by, 0, pen); }

/* Redraw the cells a figure covered: all nine (d 4), or the six behind it
 * after a step in direction d. */
static void uncover(u8 cx, u8 cy, u8 d)
{
    static u8 i, j, w, h;
    static const u8 *p;
    w = h = 3;
    p = at(cx, cy) - STRIDE - 1;
    cx--;
    cy--;
    if (d < 4) {
        if (d & 1) h = 2; else w = 2;
        if (d == 2) { cx++; p++; }
        if (d == 3) { cy++; p += STRIDE; }
    }
    for (j = h; j; j--, cy++, p += STRIDE - 3) {
        for (i = 0; i < 3; i++, p++) if (i < w) cell(p, (u8)(cx + i), cy);
    }
}

/* --- score line ----------------------------------------------------------- */
/* Ten lines, ending above the cells around the board: uncover clears those.
 * Two lines clear of the edge on the PCW and Agon, which have no border. */
#define HUD_Y   (OY - 14)
#define X_LEVEL (SCELLS * 28 / 64)
#define X_LIVES (SCELLS - 20)
#define X_PCT   (SCELLS - 9)
static char digits[7];
static const u16 tens[5] = { 10000, 1000, 100, 10, 1 };
static void number(u16 v, u8 n)             /* n digits into digits[] */
{
    static char *q;
    static const u16 *t;
    q = digits;
    for (t = tens + 5 - n; n; n--, t++, q++) {
        *q = '0';
        while (v >= *t) { v -= *t; ++*q; }
    }
    *q = 0;
}
static char shown[10];                      /* the score and the percentage on screen */
static void field(u8 cx, char *old)         /* digits[], only where they changed */
{
    static char one[2];
    static u8 i;
    for (i = 0; digits[i]; i++, cx += 2) {
        if (digits[i] == old[i]) continue;
        old[i] = one[0] = digits[i];
        bar((u16)cx << 2, HUD_Y, 8, 10, BG);
        text(cx, HUD_Y, 2, one, P_SEAM);
    }
}
static void show_score(void)
{
    number(score, 5);
    digits[5] = '0';
    digits[6] = 0;
    field(13, shown);
}
static void show_pct(void)
{
    number(pct, 3);
    if (pct < 100) digits[0] = ' ';
    if (pct < 10) digits[1] = ' ';
    digits[3] = '%';
    digits[4] = 0;
    field(X_PCT, shown + 6);
}
static void show_lives(void)                /* the buttons still in the box */
{
    static u8 i;
    bar(4 * X_LIVES - 4, HUD_Y, 44, 10, BG);
    for (i = 1; i < lives; i++) figure_at(4 * (X_LIVES - 3) + i * 12 - 2, HUD_Y + 1, 0, P_SNIP);
}
static void show_level(u8 cx, u8 y, u8 s)
{
    text(cx, y, s, "LEVEL", P_SEAM);
    if (level < 10) { digits[0] = (char)('0' + level); digits[1] = 0; }
    else number(level, 2);
    text((u8)(cx + 6 * s), y, s, digits, P_SEAM);
}

/* --- the tangle ----------------------------------------------------------- */
static void outline(const point *p, u8 pen)
{
    static u8 i;
    lpen = pen;
    for (i = NV; i; i--) line(p++);
}
static void tangle_off(void)
{
    if (!tangled) return;
    outline(outer, BG);
#ifdef TWO_LINES
    outline(inner, BG);
#endif
    tangled = 0;
}

/* What the edge from corner i runs into: 0 open cloth, 1 a seam or a patch,
 * 2 a loose thread. Checked at eight points, four pixels apart or closer,
 * which is enough because the drawn seams leave a dark pixel on both sides.
 * Coordinates are in 1/64 pixel here: the cell is the high byte. */
static int ex, ey, edx, edy;
#ifdef __SDCC
static u8 follow_edge(void) __naked
{
__asm
    .allow_undocumented         ; IYL and IYH
    ld   hl,(_edx)
    ld   (lq_edx+1),hl
    ld   hl,(_edy)
    ld   (lq_edy+1),hl
    ld   hl,(_ex)
    ld   bc,(_ey)
    ld   iy,#8                  ; IYL counts, IYH is the result
lq_edge:
lq_edx:
    ld   de,#0
    add  hl,de
    ex   de,hl                  ; DE = x
lq_edy:
    ld   hl,#0
    add  hl,bc
    ld   b,h
    ld   c,l                    ; BC = y
    ld   a,h
    add  a,a
    add  a,#<(_rowp)
    ld   l,a
    ld   a,#0
    adc  a,#>(_rowp)
    ld   h,a
    ld   a,(hl)
    inc  hl
    ld   h,(hl)
    add  a,d
    ld   l,a
    jr   nc,lq_cell
    inc  h
lq_cell:
    ld   a,(hl)
    ex   de,hl
    cp   #2                     ; TRAIL
    jr   nc,lq_hit
lq_clear:
    dec  iyl
    jr   nz,lq_edge
    ld   a,iyh
    ret
lq_hit:
    cp   #4                     ; WALL
    ld   a,#1
    ret  nc
    ld   iyh,#2
    jr   lq_clear
__endasm;
}
#else
static u8 follow_edge(void)
{
    u8 n, v, hit = 0;
    for (n = 8; n; n--) {
        ex += edx;
        ey += edy;
        v = *at((u8)((u16)ex >> 8), (u8)((u16)ey >> 8));
        if (v <= MARK) continue;
        if (v > FRAY) return 1;
        hit = 2;
    }
    return hit;
}
#endif
static u8 crosses(u8 i)
{
    const point *p = corners + i;
    ex = p->x;
    ey = p->y;
    p++;
    edx = (p->x - ex) << 3;
    edy = (p->y - ey) << 3;
    ex <<= 6;
    ey <<= 6;
    return follow_edge();
}

/* Corner i at its radius from the centre, kept on the board. The corners are
 * 45 degrees apart, starting to the right. */
static const s8 way_x[NV] = { 1, 1, 0, -1, -1, -1, 0, 1 }, way_y[NV] = { 0, 1, 1, 1, 0, -1, -1, -1 };
static void corner(u8 i)
{
    static u8 r;
    static int v;
    point *p = corners + i;
    r = rad[i];
    if (i & 1) r -= r >> 2;                 /* cos 45, near enough */
    v = px;
    if (way_x[i] > 0) { v += r; if (v > 4 * W - 1) v = 4 * W - 1; }
    else if (way_x[i]) { v -= r; if (v < 0) v = 0; }
    p->x = v;
    v = py;
    if (way_y[i] > 0) { v += r; if (v > 4 * H - 1) v = 4 * H - 1; }
    else if (way_y[i]) { v -= r; if (v < 0) v = 0; }
    p->y = (u8)v;
    if (!i) { corners[NV].x = p->x; corners[NV].y = p->y; }
}
static void pull_in(u8 i)
{
    i &= NV - 1;
    rad[i] = rad[i] > 3 ? rad[i] - 3 : 0;
    corner(i);
}

static void turn_tangle(void)
{
    static u8 a;
    a = rr(32);
    tvx = (sin32[(a + 8) & 31] * (int)tspd) >> 1;
    tvy = (sin32[a] * (int)tspd) >> 1;
    /* From level 2 on it sometimes heads for the button. */
    if (level > 1 && rr(8) < level) {
        if ((tvx > 0) != (bx > tcx)) tvx = -tvx;
        if ((tvy > 0) != (by > tcy)) tvy = -tvy;
    }
}

/* Moves and reshapes the tangle. Returns 1 when it touches a loose thread. */
static u8 tangle_step(void)
{
    static u8 i, k, r, hit, tight, killed;
    static int x, y;

    for (k = 4; k; k--) {
        x = tx + tvx;
        y = ty + tvy;
        i = (u8)((u16)x >> 8);
        r = (u8)((u16)y >> 8);
        if (*at(i, r) <= FRAY) { tx = x; ty = y; tcx = i; tcy = r; break; }
        turn_tangle();
    }
    if (!rr(20)) turn_tangle();
    if (!rr(50)) tangle_pen();
    if (*at(tcx, tcy) > MARK) return 1;     /* right on the thread */
    px = tx >> 6;
    py = ty >> 6;

    for (i = 0; i < NV; i++) {              /* 6..26 pixels */
        pha[i] += 5 + ((i & 3) << 1);
        r = 16 + (sin32[pha[i] >> 3] >> 3) + (sin32[(tick >> 2) & 31] >> 5);
        k = rad[i];
        if (k < r) k += 2;
        else if (k > (u8)(r + 1)) k -= 2;
        rad[i] = k;
        corner(i);
    }
    /* Pull in the corners of any edge that leaves the cloth. Pulling one in
     * changes both of its edges, so go round again until a round is clean. */
    tight = killed = 0;
    for (r = 24; r; r--) {
        hit = 0;
        for (i = 0; i < NV; i++) {
            k = crosses(i);
            if (k == 2) killed = 1;
            if (k != 1) continue;
            hit = 1;
            tight++;
            pull_in(i);
            pull_in(i + 1);
        }
        if (!hit) break;
    }
    if (tight > 5) turn_tangle();           /* squeezed against something */

    tangle_off();
    for (i = 0; i <= NV; i++) {
        outer[i].x = corners[i].x + 4 * OX;
        outer[i].y = corners[i].y + OY;
#ifdef TWO_LINES
        inner[i].x = ((px + corners[i].x) >> 1) + 4 * OX;
        inner[i].y = (u8)((py + corners[i].y) >> 1) + OY;
#endif
    }
    outline(outer, tpen);
#ifdef TWO_LINES
    outline(inner, P_SEAM);
#endif
    tangled = 1;
    return killed;
}

/* --- walking the seams ---------------------------------------------------- */
/* A seam edge from node p in direction d with cloth on one side. */
static u8 open_edge(const u8 *p, u8 d)
{
    static int s;
    s = dstep[(d + 1) & 3];
    p += dstep[d];
    return *p == WALL && (p[s] <= MARK || p[-s] <= MARK);
}
/* Where to go from a node when heading d: on, or a random turn, or back. Left
 * behind on a finished seam, follow it until there is cloth again. */
static u8 walk(u8 x, u8 y, u8 d)
{
    static u8 i, way[4];
    static const u8 *p;
    p = at(x, y);
    way[0] = d;
    way[1] = (d + 1 + (rr(2) << 1)) & 3;
    way[2] = way[1] ^ 2;
    way[3] = d ^ 2;
    for (i = 0; i < 4; i++) if (open_edge(p, way[i])) return way[i];
    for (i = 1; i < 5; i++) if (p[dstep[way[i & 3]]] == WALL) return way[i & 3];
    return d;
}

static u8 gap(u8 a, u8 b) { return a > b ? a - b : b - a; }
static u8 snip_gap(u8 i) { return gap(sx[i], bx) + gap(sy[i], by); }

static void place_snip(u8 i)                /* on an open seam, far from the button */
{
    static u8 n, d;
    for (n = 200; n; n--) {
        gx = rr((W + 1) / 2) << 1;
        gy = rr((H + 1) / 2) << 1;
        d = rr(4);
        if (gap(gx, bx) + gap(gy, by) > 36 && *at(gx, gy) == WALL &&
            open_edge(at(gx, gy), d)) break;
    }
    if (!n) { gx = bx > W / 2 ? 0 : W - 1; gy = by > H / 2 ? 0 : H - 1; }
    sx[i] = gx;
    sy[i] = gy;
    sd[i] = d;
}

/* Moves the snips one cell. Returns 1 when one of them reaches the button. */
static u8 snips_step(void)
{
    static u8 i, d, caught;
    caught = 0;
    for (i = 0; i < nsnip; i++) {
        gx = sx[i];
        gy = sy[i];
        d = sd[i];
        if (!((gx | gy) & 1)) sd[i] = d = walk(gx, gy, d);
        uncover(gx, gy, d);
        go(d, 1);
        sx[i] = gx;
        sy[i] = gy;
        sprite(gx, gy, 1 + ((gx ^ gy) & 1), P_SNIP);
        if (!drawing && snip_gap(i) < 2) caught = 1;
    }
    return caught;
}

/* --- the player ----------------------------------------------------------- */
/* Nodes from node gx,gy in direction d to the next seam; 0 when the way is
 * not clear cloth. */
static u8 ray(u8 d)
{
    int s = dstep[d];
    u8 n = 1;
    const u8 *p = at(gx, gy);
    for (;;) {
        p += s;
        if (*p != EMPTY) return 0;
        p += s;
        if (*p == WALL) return n;
        if (*p != EMPTY) return 0;
        n++;
    }
}
static u8 away(u8 c, u8 a, u8 b)            /* c from the stretch a..b */
{
    static u8 t;
    if (a > b) { t = a; a = b; b = t; }
    return c < a ? a - c : c > b ? c - b : 0;
}
/* Cells between the tangle's centre and a straight stretch from gx,gy.
 * Moves gx,gy to its end. */
static u8 tangle_gap(u8 d, u8 nodes)
{
    static u8 x, y;
    x = gx;
    y = gy;
    go(d, nodes << 1);
    x = away(tcx, x, gx);
    y = away(tcy, y, gy);
    return x > y ? x : y;
}
static void from_button(void) { gx = bx; gy = by; }

/* Thinks up one thread from the button's node and judges it: straight over,
 * round a corner, or out and back. Returns 1 when it is worth the risk. */
static u8 plan(u8 hurry)
{
    static u8 a, b, d, t, m, k, total, worth, need;

    from_button();
    d = rr(4);
    m = ray(d);
    if (m < 2) return 0;
    t = (d + 1 + (rr(2) << 1)) & 3;
    seg_d[0] = d;
    nseg = 1;
    k = rr(8);
    if (m < 4 || k < 2) {
        go(d, m & 0xFE);                    /* halfway: how wide is either side? */
        a = ray(t);
        b = ray(t ^ 2);
        if (b < a) a = b;
        if (a > 6) a = 6;
        worth = a * m;
        total = 0;
    } else {
        total = a = 2 + rr(m > 14 ? 12 : m - 2);
        seg_n[0] = a;
        go(d, a << 1);
        m = ray(t);
        if (!m) return 0;
        seg_d[1] = t;
        nseg = 2;
        worth = m > 16 ? 16 : m;
        if (k > 4 && m > 4) {
            b = 3 + rr(m > 17 ? 14 : m - 3);
            seg_n[1] = b;
            total += b;
            worth = b;
            go(t, b << 1);
            d ^= 2;
            m = ray(d);
            if (!m) return 0;
            seg_d[2] = d;
            nseg = 3;
        }
        worth *= a;
    }
    seg_n[nseg - 1] = m;
    total += m;
    if (total > TRAILMAX / 2 - 2 || worth < (hurry ? 8 : want)) return 0;

    /* Room for the tangle to come closer meanwhile; now and then, a gamble. */
    slow = !hurry && !rr(3);
    need = 8 + (slow ? total : total >> 1);
    if (!rr(24)) need = 7;
    from_button();
    for (k = 0; k < nseg; k++)
        if (tangle_gap(seg_d[k], seg_n[k]) < need) return 0;
    return 1;
}

/* On a seam: run from the snips, or look for a good thread. */
static void look_around(void)
{
    static u8 i, dist, danger;
    danger = 0;
    from_button();
    go(bdir, 1);
    for (i = 0; i < nsnip; i++) {
        dist = snip_gap(i);
        if (dist < 16 && (u8)(gap(sx[i], gx) + gap(sy[i], gy)) < dist) danger |= 1;
        else if (dist < 10) danger |= 2;
    }
    want = want > 2 ? want - 2 : 0;
    for (i = danger ? 5 : 2; i; i--) {
        if (!plan(danger)) continue;
        drawing = 1;
        ntrail = nfray = segi = 0;
        startx = bx;
        starty = by;
        bdir = seg_d[0];
        return;
    }
    if (danger != 1 || !open_edge(at(bx, by), bdir ^ 2)) bdir = walk(bx, by, bdir);
    else bdir ^= 2;
}
/* Out on the cloth: follow the plan, bail out when the tangle comes close, or
 * stop to think for a moment. */
static void follow_plan(void)
{
    static u8 i, n, d, best, rest, near;
    if (!--seg_n[segi] && segi + 1 < nseg) segi++;
    bdir = seg_d[segi];
    for (rest = 0, i = segi; i < nseg; i++) rest += seg_n[i];
    from_button();
    near = tangle_gap(bdir, seg_n[segi]);
    if (near < 13) {
        from_button();
        for (best = rest, i = 0; i < 4; i++) {
            n = ray(i);
            if (n && n < best && i != (bdir ^ 2)) { best = n; d = i; }
        }
        if (best < rest) {
            seg_d[0] = bdir = d;
            seg_n[0] = best;
            nseg = 1;
            segi = 0;
        }
        slow = 0;
    } else if (ntrail > 10 && near > 16 && !rr(40)) pause = 12 + rr(30);
}

static void die(void)
{
    state = S_DIE;
    timer = 48;
}

static void trail_cell(u8 i) { gx = trail_x[i]; gy = trail_y[i]; }

static void fray_step(void)                 /* the thread frays towards the button */
{
    if (nfray + 1 >= ntrail) { die(); return; }
    trail_cell(nfray);
    *at(gx, gy) = FRAY;
    cell_at(gx, gy);
    trail_cell(++nfray);
    bar(xpix(gx), ypix(gy), 4, 4, (idle & 2) ? P_SEAM : P_SNIP);
}

static void button_step(void)
{
    static u8 x, y, *p;

    if (pause) {
        pause--;
        if (++idle > 6 && (idle & 1)) {
            fray_step();
            if ((u8)(ntrail - nfray) < 6 && rr(8)) pause = 0;    /* that was close */
        }
        if (!pause && state == S_PLAY) {
            trail_cell(nfray);
            cell_at(gx, gy);
        }
        return;
    }
    idle = 0;
    if (drawing && slow && (tick & 2)) return;
    if (!((bx | by) & 1)) {
        if (drawing) follow_plan(); else look_around();
        if (pause) return;
    }
    x = bx;
    y = by;
    from_button();
    go(bdir, 1);
    bx = gx;
    by = gy;
    p = at(bx, by);
    if (drawing) {
        if (*p == WALL) {
            /* The thread has reached a seam and becomes one itself. The cloth
             * on the tangle's side of it will stay open. */
            for (work = 0; work < ntrail; work++) {
                trail_cell(work);
                *at(gx, gy) = WALL;
            }
            drawing = work = 0;
            state = S_SEAL;
        } else {
            *p = TRAIL;
            trail_x[ntrail] = bx;
            trail_y[ntrail++] = by;
        }
    }
    uncover(x, y, bdir);
    show_button(P_SEAM);
}

/* --- sewing up ------------------------------------------------------------ */
static void new_style(void)
{
    static u8 a, b;
    a = rr(nshade);
    if (a == st_a[style] && !a--) a = nshade - 1;
    b = a + 1 + rr(nshade - 1);
    if (b >= nshade) b -= nshade;
    style = (style + 1) & (NSTYLE - 1);
    st_a[style] = a;
    st_b[style] = b;
    st_k[style] = (slow || rr(2)) ? 1 + rr(5) : 0;
    sewy = 0;
    state = S_SEW;
}

static void push(u8 *p)
{
    if (nstack < NSTACK) stack[nstack++] = p;
    else overflow = 1;
}
/* Marks the cloth the tangle can reach, a few runs of cells per call.
 * Returns 1 when done. */
static u8 flood_step(void)
{
    static u8 n, up, down;
    u8 *p;
    for (n = 8; n; n--) {
        if (!nstack) {
            if (!overflow) return 1;
            overflow = 0;                   /* find the runs that did not fit */
            for (p = board + STRIDE; p != board + STRIDE * (H + 1) && !overflow; p++) {
                if (*p != MARK) continue;
                if (!p[-STRIDE]) push(p - STRIDE);
                if (!p[STRIDE]) push(p + STRIDE);
            }
            if (!nstack) return 1;
        }
        p = stack[--nstack];
        if (*p) continue;
        while (!p[-1]) p--;
        up = down = 1;
        do {
            *p = MARK;
            if (p[-STRIDE]) up = 1; else if (up) { push(p - STRIDE); up = 0; }
            if (p[STRIDE]) down = 1; else if (down) { push(p + STRIDE); down = 0; }
            p++;
        } while (!*p);
    }
    return 0;
}

/* Turns unmarked cloth (all cloth, at the end of a level) into the new patch,
 * one row per call. Returns 1 when done. */
static u8 sew_row(void)
{
    static u8 v, run, shade, s, pattern[4];
    u8 x, *p;
    if (sewy == H) return 1;
    p = at(0, sewy);
    for (x = 0; x < 4; x++) pattern[x] = shade_at(style, x, sewy);  /* repeats */
    run = shade = 0;
    for (x = 0; x < W; x++, p++) {
        v = *p;
        s = NOSHADE;
        if (v == MARK && !sew_all) { *p = EMPTY; left++; }
        else if (v <= MARK) {
            *p = PATCH + style;
            gained++;
            s = pattern[x & 3];
        }
        if (run && s != shade) { box(x - run, sewy, run, shade); run = 0; }
        if (s != NOSHADE) { shade = s; run++; }
    }                                       /* the border ends the last run */
    sewy++;
    return 0;
}

/* --- the game ------------------------------------------------------------- */
static void start_level(void)
{
    static u8 x, y, *p;

    level_inks();
#ifdef GB_AGON_SAVER
    bar(0, 0, 160, 240, BG);
    bar(160, 0, 160, 240, BG);
#else
    gb_fill(0, 0, GB_COLS, GB_LINES, BG);
#endif
    for (p = board; p != board + sizeof board; ) *p++ = OUT;
    for (y = 0; y < H; y++) {
        p = at(0, y);
        for (x = 0; x < W; x++)
            *p++ = !x || !y || x == W - 1 || y == H - 1 ? WALL : EMPTY;
    }
    for (x = 0; x < W; x++) { cell_at(x, 0); cell_at(x, H - 1); }
    for (y = 1; y < H - 1; y++) { cell_at(0, y); cell_at(W - 1, y); }

    pct = 0;
    for (x = 0; x < sizeof shown; x++) shown[x] = 0;
    text(1, HUD_Y, 2, "SCORE", P_SNIP);
    show_score();
    show_level(X_LEVEL, HUD_Y, 2);
    show_lives();
    show_pct();

    tangled = drawing = pause = 0;
    bx = (W / 2) & 0xFE;
    by = H - 1;
    bdir = rr(2) << 1;
    want = 40;
    /* Half pixels per step. Below 8, or it could jump over a seam. */
    tspd = level > 3 ? 7 : 3 + level;
    nsnip = level > 5 ? 3 : level > 2 ? 2 : 1;
    sspd = level > 8 ? 14 : 6 + level;
    for (x = 0; x < NSNIP; x++) {
        sx[x] = x ? x == 1 ? W - 1 : (W / 2) & 0xFE : 0;
        sy[x] = sd[x] = 0;
    }
    tcx = W / 2;
    tcy = H / 2;
    tx = tcx << 8;
    ty = tcy << 8;
    turn_tangle();
    tangle_pen();
    for (x = 0; x < NV; x++) { rad[x] = 0; pha[x] = rr(255); }
}

#define MID (OY + 2 * H)                    /* the middle of the board */
static void new_game(void)
{
    level = 1;
    lives = LIVES;
    score = 0;
    start_level();
    text((SCELLS - 40) / 2, MID - 44, 8, "OUILT", P_SNIP);     /* a 3x5 Q reads as a 9, */
    bar(2 * SCELLS - 80 + 18, MID - 10, 8, 8, P_SNIP);         /* so the O gets a tail */
    show_level((SCELLS - 28) / 2, MID + 16, 4);
    state = S_TITLE;
    timer = 110;
}

static void game_step(void)
{
    static u8 i;

    tick++;
    if (state >= S_SEAL && state <= S_SEW && !sew_all && (tick & 1)) {
        tangle_step();
        return;
    }
    switch (state) {
    case S_TITLE:
        if (--timer) return;
        for (i = H / 2 - 12; i < H / 2 + 12; i++) box(1, i, W - 2, NOSHADE);
        show_button(P_SEAM);
        state = S_PLAY;
        return;

    case S_PLAY:
        if (tick & 1) {
            if (tangle_step() && drawing) die();
            return;
        }
        sacc += sspd;
        if (sacc >= 16) {
            sacc -= 16;
            if (snips_step()) { cut_by_snip = 1; die(); return; }
        }
        button_step();
        return;

    case S_SEAL:                            /* stitches become a seam */
        for (i = 10; i && work < ntrail; i--) {
            trail_cell(work++);
            cell_at(gx, gy);
        }
        if (i) {
            cell_at(startx, starty);
            cell_at(bx, by);
            nstack = overflow = 0;
            /* beside the centre too, in case that very cell is the seam */
            push(at(tcx, tcy));
            for (i = 0; i < 4; i++) push(stack[0] + dstep[i]);
            state = S_FLOOD;
        }
        show_button(P_SEAM);
        return;

    case S_FLOOD:
        if (!flood_step()) return;
        left = gained = 0;
        new_style();
        return;

    case S_SEW:
        for (i = sew_all ? 1 : 3; i; i--) if (sew_row()) break;
        if (!i) return;
        if (sew_all) {
            sew_all = 0;
            pct = 100;
            show_pct();
            state = S_CLEAR;
            timer = 170;
            return;
        }
        for (i = 0; i < nsnip; i++) sprite(sx[i], sy[i], 1, P_SNIP);
        show_button(P_SEAM);
        pct = (u8)((CLOTH - left) * 10 / (CLOTH / 10));
        score += slow ? gained >> 1 : gained >> 2;
        show_score();
        show_pct();
        want = 20 + rr(30);
        state = S_PLAY;
        if (pct < GOAL) return;
        tangle_off();                       /* enough: sew up the rest */
        for (i = 0; i < nsnip; i++) uncover(sx[i], sy[i], 4);
        uncover(bx, by, 4);
        slow = sew_all = 1;
        new_style();
        return;

    case S_DIE:
        if (!(--timer & 3)) show_button((timer & 4) ? P_SNIP : P_SEAM);
        if (timer) return;
        uncover(bx, by, 4);
        if (!drawing) ntrail = 0;
        else {
            bx = startx;
            by = starty;
        }
        state = S_UNDO;
        return;

    case S_UNDO:                            /* pull the thread out again */
        for (i = 6; i && ntrail; i--) {
            trail_cell(--ntrail);
            *at(gx, gy) = EMPTY;
            cell_at(gx, gy);
        }
        if (ntrail) return;
        drawing = pause = 0;
        if (cut_by_snip) {
            for (i = 0; i < nsnip; i++) {
                uncover(sx[i], sy[i], 4);
                place_snip(i);
            }
            cut_by_snip = 0;
        }
        lives--;
        show_lives();
        if (lives) {
            uncover(bx, by, 4);
            show_button(P_SEAM);
            bdir = walk(bx, by, bdir);
            want = 30;
            state = S_PLAY;
            return;
        }
        for (i = H / 2 - 5; i < H / 2 + 6; i++) box((W - 50) / 2, i, 50, NOSHADE);
        text((SCELLS - 45) / 2, MID - 10, 5, "GAME OVER", P_SEAM);
        state = S_OVER;
        timer = 200;
        return;

    case S_CLEAR:                           /* admire the quilt */
        if (--timer) return;
        if (level < 99) level++;
        start_level();
        show_level((SCELLS - 35) / 2, MID - 12, 5);
        state = S_TITLE;
        timer = 70;
        return;

    default:
        if (!--timer) new_game();
    }
}

static void ss_paint(void)
{
    sew_all = 0;
    new_game();
}

static void ss_frame(void)
{
    u8 f = gb_flags();
    if (!armed) {
        while (gb_getkey()) ;
        if (!(f & (GB_CLICK | GB_FIRE | GB_QUIT))) { lmx = gb_mx(); lmy = gb_my(); armed = 1; }
        return;
    }
    if (gb_getkey() || (f & (GB_CLICK | GB_FIRE | GB_QUIT)) ||
        gb_mx() != lmx || gb_my() != lmy) {
#if !defined(GB_AGON_SAVER) && !defined(GB_PCW)
        restore_palette();
#endif
        WM_FS = 0;
        gb_wm_close();
        return;
    }
    game_step();
}

static const gb_win_t sswin = { 0, 0, GB_COLS, GB_LINES, ss_frame, ss_paint, 0, 0 };

void main(void)
{
    u8 n;
    lmx = gb_mx(); lmy = gb_my();
    armed = 0;
    gb_time();
    rng = (u16)((gb_sec << 8) ^ (gb_min << 3) ^ gb_hour ^ 0x5157u);
    for (n = 0; n < H; n++) rowp[n] = board + (u16)(n + 1) * STRIDE + 1;
    cut_by_snip = sacc = tick = style = st_a[0] = 0;

    WM_FS = 1;
#if defined(GB_AGON_SAVER)
    nshade = 11;
#elif defined(GB_PCW)
    nshade = 8;
#else
    for (n = 0; n < 5; n++) saved_inks[n] = KCFG_INKS[n];
#ifdef GB_MSX2
    mode7 = MSX_SCRMOD == 7;
    nshade = mode7 ? 12 : 3;
#else
    nshade = 6;
    pal_ink = 0;
    border_set_call();
    build_lines();
#endif
    set_ink(0, 0);
#endif
    gb_curhide();
    for (n = 64; n; n--) if (!gb_getkey()) break;
    ss_paint();
    gb_wm_add(&sswin);
}
