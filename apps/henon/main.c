/* henon - multicolour Henon map screensaver for GEOBENCH (#219 family).
 *
 * Draws the area-preserving quadratic map that Michel Henon studied in 1969:
 *     x' = x cos a - (y - x^2) sin a
 *     y' = x sin a + (y - x^2) cos a
 * Orbits start at evenly spaced points along the x axis. Each orbit is plotted
 * point by point in its own colour, so the nested closed curves, island chains
 * and chaotic outer layer show up as coloured bands. Orbits that leave the
 * plane stop early; their stray points form the speckled halo.
 *
 * Arithmetic is Q12 fixed point (4096 = 1.0). Eleven angles that give good
 * pictures carry a framing measured offline (centre and extent of the bounded
 * orbits plus a margin), and each figure nudges its cosine slightly, so no two
 * figures are identical.
 *
 * Colour per target:
 *   CPC, MSX Screen 6: pens 1-3 get a fresh trio of inks per figure, rotated
 *     while the finished figure is held. The launch palette is restored.
 *   MSX Screen 7, Agon: a rainbow across the fixed extended palette.
 *   PCW: white and the two half-lit patterns of its mono screen.
 * Every target plots at its native resolution and pixel aspect. */
#include "gb.h"

#ifndef WM_FS
#define WM_FS (*(volatile unsigned char *)0x130A)
#endif
#define KCFG_INKS ((volatile unsigned char *)0x122C)

#define Q     4096
#define LIM   8192        /* |x| or |y| >= 2.0: the orbit has escaped */
#define NORB  36          /* orbits across the bounded region */
#define XORB  5           /* further orbits beyond it, for the halo */
#define HOLD  250         /* frames a finished figure stays up */
#define CYCLE 6           /* frames between ink rotations while held */

/* Native screen size, pixel aspect (horizontal over vertical pixels per unit,
 * AN/AD), points per orbit and points per frame. */
#if defined(GB_AGON_SAVER)
#define FIT_W  320        /* framing is fitted to 320x240 and doubled at 640x480 */
#define FIT_H  240
#define SCR_W  (ag_vga ? 640 : 320)
#define SCR_H  (ag_vga ? 480 : 240)
#define AN 1
#define AD 1
#define PTS   (ag_vga ? 700 : 400)
#define PPF   48
#define BG    2
#elif defined(GB_MSX2)
#define SCR_W  512
#define SCR_H  212
#define FIT_W  SCR_W
#define FIT_H  SCR_H
#define AN 29             /* 512x212 shown at 4:3 */
#define AD 16
#define PTS   340
#define PPF   24
#define BG    0
#elif defined(GB_PCW)
#define SCR_W  360
#define SCR_H  248
#define FIT_W  SCR_W
#define FIT_H  SCR_H
#define AN 12             /* MOUNTAIN's PCW proportions */
#define AD 11
#define PTS   300
#define PPF   24
#define BG    2
#else
#define SCR_W  320
#define SCR_H  200
#define FIT_W  SCR_W
#define FIT_H  SCR_H
#define AN 6              /* 320x200 shown at 4:3 */
#define AD 5
#define PTS   300
#define PPF   24
#define BG    0
#endif

/* Each angle's framing, measured offline from the bounded orbits plus a
 * margin: cos a, the largest bounded start on the x axis, the centre, and the
 * extent in x and y. The vertical scale (pixels per unit) is the larger one
 * at which both extents fit; the horizontal scale follows the pixel aspect.
 * Both are compile-time constants, so the saver does no long division. */
#define FITY(ex, ey) ((long)FIT_H * Q / (ey) < (long)FIT_W * Q * AD / ((long)(ex) * AN) \
                      ? (int)((long)FIT_H * Q / (ey)) \
                      : (int)((long)FIT_W * Q * AD / ((long)(ex) * AN)))
#define PRESET(c, start, cx, cy, ex, ey) \
    { c, (start) / NORB, cx, cy, (int)((long)FITY(ex, ey) * AN / AD), FITY(ex, ey) }
#define NPRESET 11
/* cos a, start step per orbit, centre x/y, pixels per unit in x/y */
static const int preset[NPRESET][6] = {
    PRESET(-1434, 2352,  174, 1223, 8360, 9532),  /* cos -0.35 */
    PRESET( -819, 4512,  500, 1337, 7751, 8969),  /* cos -0.20 */
    PRESET(    0, 2864,  386,  419, 8509, 8521),  /* cos 0.00 */
    PRESET(  410, 3056,  538,  367, 7902, 7705),  /* cos 0.10 */
    PRESET(  983, 3440,  458,  152, 7712, 7559),  /* cos 0.24 */
    PRESET( 1229, 4096, 1046,  527, 8998, 7955),  /* cos 0.30 */
    PRESET( 1638, 3424,  615,   55, 7574, 6968),  /* cos 0.40 */
    PRESET( 2048, 3424,  959,   32, 7967, 6764),  /* cos 0.50 */
    PRESET( 2458, 2928,  918,   16, 7017, 5745),  /* cos 0.60 */
    PRESET( 2867, 2624,  753,    6, 5980, 4972),  /* cos 0.70 */
    PRESET( 3277, 1904,  625,   -5, 4860, 4010),  /* cos 0.80 */
};

static unsigned char lmx, lmy, armed, drawing, orbit, colour, last_preset;
static unsigned int  hold, left, rng;
static int ca, sa, step, x0, xc, yc, sx, sy, x, y;

static unsigned int rnd(void)
{
    rng ^= (unsigned int)(rng << 7);
    rng ^= (unsigned int)(rng >> 9);
    rng ^= (unsigned int)(rng << 8);
    return rng;
}

/* (a * b) >> 12 with an arithmetic shift, as (int)(((long)a * b) >> 12).
 * SDCC shifts the long one bit at a time; dropping the low byte and shifting
 * the other three by four is about 360 cycles faster, and the map uses seven
 * of these per point. */
static int mulq(int a, int b) __naked
{
    (void)a; (void)b;
__asm
    call ___mulsint2slong       ; HL:DE = a * b
    sra  h
    rr   l
    rr   d
    sra  h
    rr   l
    rr   d
    sra  h
    rr   l
    rr   d
    sra  h
    rr   l
    rr   d
    ld   e,d                    ; DE = bits 12..27
    ld   d,l
    ret
__endasm;
}

/* sin a from cos a: the largest r with r*r <= 4096^2 - c*c. */
static int sine(int c)
{
    unsigned long n = (unsigned long)((long)Q * Q - (long)c * c);
    unsigned int r = 0, b = 0x1000, t;
    for (; b; b >>= 1) {
        t = r | b;
        if ((unsigned long)t * t <= n) r = t;
    }
    return (int)r;
}

/* --- plotting ------------------------------------------------------------ */
#if defined(GB_AGON_SAVER)
/* One native pixel, PLOT 69, through the saver host's packet. Every byte
 * crosses the serial link to the VDP, so the GCOL goes only when the pen
 * changes: once per orbit, and again at the start of each step in case the
 * host drew in between (sent_pen = 255). */
static unsigned char sent_pen;
static void dot(int px, int py, unsigned char pen)
{
    unsigned char *p;
    if (used + 9 > sizeof packet) flush();
    p = packet + used;
    if (pen != sent_pen) {
        sent_pen = pen;
        p[0] = 18; p[1] = 0; p[2] = sav_pens[pen & 15];
        p += 3; used += 3;
    }
    p[0] = 25; p[1] = 69;
    p[2] = (unsigned char)px; p[3] = (unsigned char)(px >> 8);
    p[4] = (unsigned char)py; p[5] = (unsigned char)(py >> 8);
    used += 6;
}
#elif defined(GB_MSX2) || defined(GB_PCW)
/* A zero-length GB_LINE: the V9938 LINE command on MSX, the kernel's
 * Bresenham on PCW. */
#ifdef GB_MSX2
#define GLINE ((volatile unsigned int *)0xC030)
#define GLINE_PEN (*(volatile unsigned char *)0xC038)
#else
#define GLINE ((volatile unsigned int *)0x0F10)
#define GLINE_PEN (*(volatile unsigned char *)0x0F18)
#endif
static void fw_line(void) __naked
{
__asm
    call 0x8009
    ret
__endasm;
}
static void dot(int px, int py, unsigned char pen)
{
    GLINE[0] = GLINE[2] = (unsigned int)px;
    GLINE[1] = GLINE[3] = (unsigned int)py;
    GLINE_PEN = pen;
    fw_line();
}
#else
/* The Mode-1 screen at #C000, through tables instead of arithmetic: the
 * address of every line (built once by stepping #800 per line and #C050 at
 * each character row), and for each of a byte's four pixels the mask that
 * keeps the other three plus the bits of each pen. */
static unsigned int line_at[SCR_H];
static const unsigned char keep[4] = { 0x77, 0xBB, 0xDD, 0xEE };
static const unsigned char pen_bits[4][4] = {
    { 0x00, 0x00, 0x00, 0x00 }, { 0x80, 0x40, 0x20, 0x10 },
    { 0x08, 0x04, 0x02, 0x01 }, { 0x88, 0x44, 0x22, 0x11 },
};
static void build_lines(void)
{
    unsigned int a = 0xC000u;
    unsigned char yy;
    for (yy = 0; yy < SCR_H; yy++) {
        line_at[yy] = a;
        a += 0x800u;
        if (a < 0x800u) a += 0xC050u;   /* wrapped: next character row */
    }
}
static void dot(int px, int py, unsigned char pen)
{
    unsigned char *p = (unsigned char *)(line_at[py] + ((unsigned int)px >> 2));
    unsigned char pos = (unsigned char)px & 3;
    *p = (unsigned char)((*p & keep[pos]) | pen_bits[pen][pos]);
}
#endif

/* --- colour -------------------------------------------------------------- */
#if defined(GB_AGON_SAVER)
static const unsigned char ring[12] = { 3, 10, 11, 8, 4, 12, 9, 6, 5, 13, 7, 1 };
#define NRING 12
#elif defined(GB_PCW)
static const unsigned char ring[3] = { 1, 3, 0 };
#define NRING 3
#else
static const unsigned char ring[3] = { 1, 2, 3 };
#ifdef GB_MSX2
#define MSX_SCRMOD (*(volatile unsigned char *)0xFCAF)
/* Screen 7: pen 3 (set to bright red) and the fixed palette entries 4..15
 * in hue order, red through magenta, then pen 1 (white). */
static const unsigned char ring7[13] = { 3, 9, 6, 12, 4, 15, 8, 11, 5, 13, 7, 10, 1 };
static unsigned char mode7;
#endif
/* Firmware ink trios: fire, ice, spring, violet, primaries, candy, sea, dusk. */
#define NTRIO 8
static const unsigned char trio[NTRIO][3] = {
    { 24, 15,  6 }, { 26, 20, 11 }, { 18, 21, 24 }, {  8, 17,  2 },
    {  6, 24, 20 }, { 16, 26,  8 }, { 20, 18, 22 }, { 15, 16,  5 },
};
static unsigned char inks[3], saved_inks[5], last_trio;
static volatile unsigned char pal_pen, pal_ink;
#define NRING 3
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
static void set_ink(unsigned char pen, unsigned char ink)
{
    pal_pen = pen;
    pal_ink = ink;
    pal_set_call();
}
static void show_inks(void)
{
    set_ink(1, inks[0]);
    set_ink(2, inks[1]);
    set_ink(3, inks[2]);
}
static void restore_palette(void)
{
    unsigned char i;
    for (i = 0; i < 4; i++) set_ink(i, saved_inks[i]);
#ifndef GB_MSX2
    pal_ink = saved_inks[4];
    border_set_call();
#endif
}
#endif

static unsigned char orbit_pen(void)
{
#ifdef GB_MSX2
    if (mode7) return ring7[colour % 13];
#endif
    return ring[colour % NRING];
}

/* --- figures ------------------------------------------------------------- */
static void begin_orbit(void)
{
    x = x0 += step;
    y = 0;
    left = PTS;
}

static void ss_paint(void)
{
    const int *p;
    unsigned char k;

    k = (unsigned char)(rnd() % NPRESET);
    if (k == last_preset) k = (unsigned char)((k + 1) % NPRESET);
    last_preset = k;
    p = preset[k];
    ca = p[0] + (int)(rnd() & 127) - 64;
    sa = sine(ca);
    step = p[1];
    xc = p[2];
    yc = p[3];
    sx = p[4];
    sy = p[5];
#ifdef GB_AGON_SAVER
    sx <<= ag_vga;
    sy <<= ag_vga;
#endif

    colour = (unsigned char)rnd();
#if !defined(GB_AGON_SAVER) && !defined(GB_PCW)
#ifdef GB_MSX2
    if (!mode7)
#endif
    {
        k = (unsigned char)(rnd() % NTRIO);
        if (k == last_trio) k = (unsigned char)((k + 1) % NTRIO);
        last_trio = k;
        inks[0] = trio[k][0]; inks[1] = trio[k][1]; inks[2] = trio[k][2];
        show_inks();
    }
#endif
    gb_fill(0, 0, GB_COLS, GB_LINES, BG);
    orbit = 1;
    x0 = 0;
    begin_orbit();
    drawing = 1;
}

static void draw_step(void)
{
    unsigned char n, pen = orbit_pen();
    int t, nx, px, py;
#ifdef GB_AGON_SAVER
    sent_pen = 255;
#endif

    for (n = 0; n < PPF; n++) {
        t = y - mulq(x, x);
        nx = mulq(x, ca) - mulq(t, sa);
        y = mulq(x, sa) + mulq(t, ca);
        x = nx;
        if (x >= LIM || x <= -LIM || y >= LIM || y <= -LIM) left = 0;
        else {
            px = SCR_W / 2 + mulq(x - xc, sx);
            py = SCR_H / 2 - mulq(y - yc, sy);
            if ((unsigned int)px < SCR_W && (unsigned int)py < SCR_H) dot(px, py, pen);
            left--;
        }
        if (!left) {
            if (++orbit > NORB + XORB) {
                drawing = 0;
                hold = HOLD;
                return;
            }
            colour++;
            pen = orbit_pen();
            begin_orbit();
        }
    }
}

static void ss_frame(void)
{
    unsigned char f = gb_flags();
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
    if (drawing) { draw_step(); return; }
    if (hold) {
        hold--;
#if !defined(GB_AGON_SAVER) && !defined(GB_PCW)
#ifdef GB_MSX2
        if (!mode7)
#endif
        if (!(hold % CYCLE)) {
            unsigned char i = inks[0];
            inks[0] = inks[1]; inks[1] = inks[2]; inks[2] = i;
            show_inks();
        }
#endif
        return;
    }
    ss_paint();
}

static const gb_win_t sswin = { 0, 0, GB_COLS, GB_LINES, ss_frame, ss_paint, 0, 0 };

void main(void)
{
    unsigned char n;
    lmx = gb_mx(); lmy = gb_my();
    armed = 0; hold = 0; drawing = 0; last_preset = 255;
    gb_time();
    rng = (unsigned int)((gb_sec << 8) ^ (gb_min << 3) ^ gb_hour ^ 0x4E4Fu);
    if (!rng) rng = 0x4E4Fu;

    WM_FS = 1;
#if !defined(GB_AGON_SAVER) && !defined(GB_PCW)
    last_trio = 255;
    for (n = 0; n < 5; n++) saved_inks[n] = KCFG_INKS[n];
#ifdef GB_MSX2
    mode7 = (MSX_SCRMOD == 7);
    if (mode7) { set_ink(1, 26); set_ink(3, 6); }
#else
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
