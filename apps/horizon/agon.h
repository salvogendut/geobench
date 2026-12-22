/* agon.h - HORIZON's Agon backend, included by main.c through the saver
 * guest (kernel/agon/saver_guest.c), which owns input and the screen.
 *
 * The VDP draws; every line is a VDU command over the serial link. Its
 * palette is left alone (the guest's host restores the desktop from bitmaps
 * of it, and is not told when a saver ends), so frames go as on the PCW:
 * with XOR, line i of the old frame out just before line i of the new one
 * in. The grid is bright green, the typed line bright red and the stars
 * white; where XORed lines cross, the colours mix for a pixel.
 *
 * The flight is worked out at 320x240 and drawn there or doubled at 640x480.
 * Time: the MOS counter at AG_NOW, 120 a second, scaled to the 50 ticks. */

#define NSEGS   200
#define AG_NOW  (*(volatile unsigned int *)0x17E8)
#define C_GRID  10                 /* bright green */
#define C_TEXT  9                  /* bright red */
#define C_STAR  15                 /* white */
#define C_BACK  0                  /* black */
#define HZ_STARS_ONCE              /* stars go in after a clear only */

static u8 segs[2][NSEGS * 6];      /* x0 (2 bytes), y0, x1 (2), y1 */
static u8 *old_at, *new_at, *old_text;
static u8 old_left, new_left, new_over, redo, col_now, sent;
static u8 nseg[2], ntext[2];

/* the packet's next n bytes, sent first if they would not fit */
static u8 *room(u8 n)
{
    u8 *p;
    if (used + n > sizeof packet) flush();
    p = packet + used;
    used += n;
    return p;
}

/* GCOL mode, colour, unless it is the one already set (sent: mode << 4 | c) */
static void gcol(u8 mode, u8 c)
{
    u8 *p;
    if (sent == (u8)(mode << 4 | c)) return;
    sent = (u8)(mode << 4 | c);
    p = room(3);
    p[0] = 18; p[1] = mode; p[2] = c;
}

static void put_xy(u8 *p, u16 x, u8 y)
{
    u16 v = (u16)y;
    x <<= ag_vga; v <<= ag_vga;
    p[0] = (u8)x; p[1] = (u8)(x >> 8); p[2] = (u8)v; p[3] = (u8)(v >> 8);
}

/* a stored segment, XORed in colour c: MOVE then DRAW */
static void vline(const u8 *e, u8 c)
{
    u8 *p;
    gcol(3, c);
    p = room(12);
    p[0] = 25; p[1] = 4; put_xy(p + 2, *(const u16 *)e, e[2]);
    p[6] = 25; p[7] = 5; put_xy(p + 8, *(const u16 *)(e + 3), e[5]);
}

/* a segment on screen, from cl_*: the old frame's line in its place goes,
 * this one goes in and into the list */
static u8 sg_tmp[6];
static void hz_draw(void)
{
    u8 *e = new_left ? new_at : sg_tmp;
    if (old_left) {
        vline(old_at, old_at >= old_text ? C_TEXT : C_GRID);
        old_at += 6; old_left--;
    }
    *(u16 *)e = (u16)cl_x0; e[2] = (u8)cl_y0;
    *(u16 *)(e + 3) = (u16)cl_x1; e[5] = (u8)cl_y1;
    vline(e, col_now);
    if (new_left) { new_at += 6; new_left--; }
    else new_over = 1;
}

/* a star: a white pixel, two by two at 640x480 */
static void star_plot(int x, unsigned char y)
{
    u8 *p;
    gcol(0, C_STAR);
    if (ag_vga) {
        p = room(12);
        p[0] = 25; p[1] = 4; put_xy(p + 2, (u16)x, y);
        p[6] = 25; p[7] = 101; put_xy(p + 8, (u16)x, y);
        p[8]++;                    /* the far corner, a pixel on */
        p[10]++;
    } else {
        p = room(6);
        p[0] = 25; p[1] = 69; put_xy(p + 2, (u16)x, y);
    }
}

/* the whole screen black */
static void scr_clear(void)
{
    u8 *p;
    gcol(0, C_BACK);
    p = room(12);
    p[0] = 25; p[1] = 4; p[2] = p[3] = p[4] = p[5] = 0;
    p[6] = 25; p[7] = 101; put_xy(p + 8, (u16)(SCR_W - 1), (u8)(SCR_H - 1));
    if (ag_vga) { p[8]++; p[10]++; }
}
#define CLEAR_SCREEN() scr_clear()

static void restore_palette(void) { }

/* --- time ---------------------------------------------------------------- */
static u16 t_last, t_now;
static u8 t_acc;
static u16 ticks(void)
{
    u16 n = AG_NOW, d = n - t_last;
    t_last = n;
    if (d > 240) d = 240;          /* the host held us up: don't leap */
    d = d * 5 + t_acc;             /* 120ths of a second to 50ths */
    t_now += d / 12;
    t_acc = (u8)(d % 12);
    return t_now;
}
static void ticks_reset(void)
{
    t_last = AG_NOW;
    t_now = 0;
    t_acc = 0;
}

/* --- frames -------------------------------------------------------------- */
static void build_video(void) { }
static void plane_reset(void)              /* the screen was cleared */
{
    nseg[0] = nseg[1] = 0;
    redo = 1;                              /* stars in, at the next frame */
}
static void plane_begin(void)
{
    sent = 255;                            /* the host may have drawn */
    if (redo) {                            /* a list ran out: start clean */
        scr_clear();
        nseg[0] = nseg[1] = 0;
        stars_draw();
        redo = 0;
    }
    old_at = segs[cur ^ 1];
    old_left = nseg[cur ^ 1];
    old_text = old_at + ntext[cur ^ 1] * 6;
    new_at = segs[cur];
    new_left = NSEGS;
    new_over = 0;
    col_now = C_GRID;
    ntext[cur] = NSEGS;
}
static void text_begin(void)
{
    ntext[cur] = (u8)(NSEGS - new_left);
    col_now = C_TEXT;
}
static void plane_end(void)
{
    while (old_left) {
        vline(old_at, old_at >= old_text ? C_TEXT : C_GRID);
        old_at += 6; old_left--;
    }
    nseg[cur] = (u8)(NSEGS - new_left);
    redo = new_over;
}
