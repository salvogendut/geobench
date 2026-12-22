/* scene.h - the HORIZON flight: camera path, floor grid, gravity well, rings.
 *
 * Shared by the saver (main.c) and the host test build. Everything is 16-bit
 * integer: world distances are in units of 1/256 cell, angles in 1/4096 of a
 * turn, sines and the camera matrix are Q14, and time is in ticks of 1/50 s.
 *
 * The includer defines, before including this file:
 *   SCR_W, SCR_H   screen size in pixels
 *   KX, KY         horizontal and vertical focal length in pixels (KY folds
 *                  in the pixel aspect)
 *   FAR            grid draw distance in cells
 *   WR             well grid half-size in cells (the dent's radius)
 *   NRING          rings down the throat (12 points each)
 *   NSTAR          stars in the backdrop
 *   TXS, TYS       pixels per text-grid unit across and down
 * and provides
 *   static void out_seg(int x0, int y0, int x1, int y1);   every visible
 *                  segment, already clipped to the screen
 *   static int mq(int a, int b);              (a * b) >> 14
 *   static int mqr(int a, int b);             the same, leaving the 14 bits
 *                                             below in u16 mq_rem
 *   m8(a, b)                                  (a * b) >> 8 for a byte b
 *                                             (a function or a macro)
 *   static int mulsh(int a, int r, s8 sh);    (a * r) >> sh, sh 8..20
 *   static int muldiv(int a, int b, int c);   a * b / c
 * all rounding down. With HZ_ASM_PROJECT it also provides project() (below),
 * doing exactly what the C version here does.
 *
 * One pass (T_END ticks): looking straight down at the grid (it reads as a
 * wall) while "GEOBENCH" types itself out; tilting up until the grid is a
 * floor running to the horizon; a banking glide; the floor sinking into a
 * well off to one side while the camera turns and flies at it; a drop down
 * the throat past its rings; then only stars. scene_new() varies the side of
 * the well, its bearing and the phases of the glide for the next pass. */

#ifndef HZ_TYPES
typedef unsigned char u8;
typedef signed char s8;
typedef unsigned int u16;
#endif

static int mq(int a, int b);
static int mqr(int a, int b);
static u16 mq_rem;
#ifndef m8
static int m8(int a, u8 b);
#endif
static int mulsh(int a, int r, s8 sh);
static int muldiv(int a, int b, int c);

#define CELL   256
#define ZN     128                 /* near plane: half a cell */
#define CX     (SCR_W / 2)
#define CY     (SCR_H / 2)
#define CLAMP  8000                /* projected coordinates are kept within this */

/* the script, in ticks */
#define T_TYPE0  40
#define T_TILT0  200
#define T_TILT1  450
#define T_TEXT1  520               /* the text is gone */
#define T_TURN0  1400              /* the well starts to sink; the camera turns */
#define T_WELL1  1650
#define T_TURN1  1700
#define T_DIVE1  2200              /* hovering over the throat */
#define T_FALL1  2400              /* the drop down the tube ends */
#define T_END    2480

#define WT     230                 /* throat: the centre is pushed out 0.9 cell */
#define WDEPTH 30                  /* depth of the throat in cells */

/* --- tables -------------------------------------------------------------- */
static const int sinq[65] = {
    0, 402, 804, 1205, 1606, 2006, 2404, 2801, 3196, 3590, 3981, 4370, 4756,
    5139, 5520, 5897, 6270, 6639, 7005, 7366, 7723, 8076, 8423, 8765, 9102,
    9434, 9760, 10080, 10394, 10702, 11003, 11297, 11585, 11866, 12140, 12406,
    12665, 12916, 13160, 13395, 13623, 13842, 14053, 14256, 14449, 14635,
    14811, 14978, 15137, 15286, 15426, 15557, 15679, 15791, 15893, 15986,
    16069, 16143, 16207, 16261, 16305, 16340, 16364, 16379, 16384 };
static const int atq[33] = {
    0, 20, 41, 61, 81, 101, 121, 140, 160, 179, 197, 216, 234, 252, 269, 286,
    302, 318, 334, 349, 364, 379, 393, 406, 419, 432, 445, 457, 469, 480, 491,
    502, 512 };
#define ATQ(i) atq[i]

/* 65536 / (2 z + 1/2) for z = 128..255, at most 255 */
static const u8 rtab[128] = {
    255, 254, 252, 250, 248, 246, 244, 242, 240, 239, 237, 235, 234, 232, 230,
    229, 227, 226, 224, 223, 221, 220, 218, 217, 215, 214, 212, 211, 210, 208,
    207, 206, 204, 203, 202, 201, 200, 198, 197, 196, 195, 194, 192, 191, 190,
    189, 188, 187, 186, 185, 184, 183, 182, 181, 180, 179, 178, 177, 176, 175,
    174, 173, 172, 171, 170, 170, 169, 168, 167, 166, 165, 164, 164, 163, 162,
    161, 160, 160, 159, 158, 157, 157, 156, 155, 154, 154, 153, 152, 152, 151,
    150, 149, 149, 148, 147, 147, 146, 145, 145, 144, 144, 143, 142, 142, 141,
    140, 140, 139, 139, 138, 138, 137, 136, 136, 135, 135, 134, 134, 133, 133,
    132, 131, 131, 130, 130, 129, 129, 128 };

/* sin of a (4096 per turn), Q14 */
static int isin(int a)
{
    u16 x = (u16)a & 4095u;
    u8 q = (u8)(x >> 10), f;
    int v;
    x &= 1023u;
    if (q & 1) x = 1024u - x;
    f = (u8)(x & 15u);
    x >>= 4;
    v = sinq[x];
    if (f) v += ((sinq[x + 1] - v) * (int)f) >> 4;
    return (q & 2) ? -v : v;
}
#define icos(a) isin((a) + 1024)

/* atan of y/x for 0 <= y <= x, x > 0, in 4096ths of a turn (0..512) */
static int iatan(u16 y, u16 x)
{
    u16 r = (u16)muldiv((int)(y >> 1), 256, (int)(x >> 1));
    u8 i = (u8)(r >> 3), f = (u8)(r & 7);
    int v = ATQ(i);
    if (f) v += ((ATQ(i + 1) - v) * (int)f) >> 3;
    return v;
}
/* atan2 for y, x >= 0 (0..1024) */
static int iatan2(u16 y, u16 x)
{
    if (!y) return 0;
    if (y <= x) return iatan(y, x);
    return 1024 - iatan(x, y);
}

/* |(x, y)| within a few per cent */
static u16 ihypot(int x, int y)
{
    u16 a = (u16)(x < 0 ? -x : x), b = (u16)(y < 0 ? -y : y), t;
    if (a < b) { t = a; a = b; b = t; }
    t = a - (a >> 4) + (b >> 1) - (b >> 5);
    return t > a ? t : a;
}

/* 0..256 smoothstep between ticks a and b */
static int smooth(u16 a, u16 b, u16 t)
{
    u16 x;
    if (t <= a) return 0;
    if (t >= b) return 256;
    x = (u16)muldiv((int)(t - a), 256, (int)(b - a));
    return mulsh((int)((x * x) >> 8), (int)(768u - 2u * x), 8);
}
/* a + (b - a) * w / 256, w 0..256 */
static int mix(int a, int b, int w)
{
    return w >= 256 ? b : a + m8(b - a, (u8)w);
}

static u16 rng;
static u16 rnd(void)
{
    rng ^= (u16)(rng << 7);
    rng ^= (u16)(rng >> 9);
    rng ^= (u16)(rng << 8);
    return rng;
}

/* --- the pass ------------------------------------------------------------ */
static int side;                   /* +1 well to the right, -1 to the left */
static int bearing;                /* bearing of the well, 4096ths of a turn */
static int ph1, ph2, ph3;          /* glide phases */
static int wu, wv;                 /* well centre, on the lattice */
static int v0;                     /* camera v when the approach starts */

/* 2 cells a second: 10.25 units a tick */
#define VFREE(t) ((int)((t) * 10u + ((t) >> 2)))
#define LAPP     4100              /* the approach: starts at flight speed, stops over the well */

static void scene_new(void)
{
    side = (rnd() & 1) ? 1 : -1;
    bearing = side * (200 + (int)(rnd() & 63));        /* 17..23 degrees */
    ph1 = (int)(rnd() & 4095);
    ph2 = (int)(rnd() & 4095);
    ph3 = (int)(rnd() & 4095);
    v0 = VFREE(T_TURN0);
    wu = (mq(LAPP, isin(bearing)) + 128) & ~255;
    wv = (v0 + mq(LAPP, icos(bearing)) + 128) & ~255;
}

/* --- camera -------------------------------------------------------------- */
static int cu, cv, ch;             /* camera position */
static int kw;                     /* well depth factor 0..256 */
static int mx0, mx1, mx2, my0, my1, my2, mz0, mz1, mz2;   /* Q14 */

#ifdef HZ_DEBUG
static int dbg_yaw, dbg_pitch, dbg_roll;
#endif
static void camera(u16 t)
{
    int tilt, yaw, pitch, roll, sy, cyw, sp, cp, sr, cr, a, turn, sps, spc;

    tilt = smooth(T_TILT0, T_TILT1, t);
    cv = VFREE(t);
    cu = 0;
    ch = 563 + mq(154, isin(ph1 + (int)((t * 11u) >> 2))) + ((256 - tilt) << 2);
    yaw = mq(98, isin(ph2 + (int)(((t >> 1) * 27u) >> 3)));
    pitch = mix(-978, -78, tilt);
    roll = mq(59, isin(ph3 + (int)(((unsigned long)t * 121u) >> 5)));
    kw = smooth(T_TURN0, T_WELL1, t);

    if (t > T_TURN0) {
        u16 x = (t < T_DIVE1 ? t : T_DIVE1) - T_TURN0;
        /* s = 2x/td - (x/td)^2, Q8, td = 800 */
        int s = muldiv((int)x, 512, 800) - muldiv((int)x, (int)x, 2500);
        cu = mulsh(wu, s, 8);
        cv = v0 + mulsh(wv - v0, s, 8);
        a = smooth(T_TURN0, T_DIVE1, t);
        ch = mix(ch, CELL, a);
        turn = smooth(T_TURN0, T_TURN1, t);
        yaw = mix(yaw, bearing, turn);
        /* (SDCC 4.6 miscompiled wu - cu as ihypot's first argument: it built
         * the low byte into L while HL still pointed at cu) */
        a = cu - wu;
        a = (int)ihypot(a, wv - cv);
        pitch = mix(pitch, -iatan2((u16)(ch + 4 * CELL), (u16)a), turn);
        roll = mix(roll, 0, turn)
             - side * mq(118, isin(smooth(T_TURN0, T_DIVE1 - 150, t) << 3));
    }
    if (t > T_DIVE1) {
        u16 f = (t < T_FALL1 ? t : T_FALL1) - T_DIVE1;
        ch -= muldiv((int)f, (int)f * 32, 125);   /* 640 f^2 / 2500 */
        roll += (int)((f * 21u) >> 2);
    }

#ifdef HZ_DEBUG
    dbg_yaw = yaw; dbg_pitch = pitch; dbg_roll = roll;
#endif
    sy = isin(yaw); cyw = icos(yaw);
    sp = isin(pitch); cp = icos(pitch);
    sr = isin(roll); cr = icos(roll);
    sps = mq(sr, sp);
    spc = mq(cr, sp);
    /* camera X (right), Y (up), Z (forward) from world x (right), y (ahead), z (up),
     * with the focal lengths folded into the X and Y rows: screen = 256 X / Z */
    mx0 = mulsh(mq(cr, cyw) - mq(sps, sy), KX, 8);
    mx1 = mulsh(-mq(cr, sy) - mq(sps, cyw), KX, 8);
    mx2 = mulsh(mq(sr, cp), KX, 8);
    my0 = mulsh(-mq(sr, cyw) - mq(spc, sy), KY, 8);
    my1 = mulsh(mq(sr, sy) - mq(spc, cyw), KY, 8);
    my2 = mulsh(mq(cr, cp), KY, 8);
    mz0 = mq(sy, cp);
    mz1 = mq(cyw, cp);
    mz2 = sp;
}

/* --- vertices ------------------------------------------------------------ */
/* camera space, then the screen and its outcode (OC_BEHIND: not projected) */
typedef struct { int x, y, z; u8 oc; int sx, sy; } vtx;
#define OC_BEHIND 0x10

static int clampc(int v)
{
    return v > CLAMP ? CLAMP : v < -CLAMP ? -CLAMP : v;
}

/* Screen position of a camera-space point with z >= ZN: 256 x / z through
 * an 8-bit reciprocal. z is brought to 128..255 by e halvings (e = -1 for a
 * z already below 256, which then counts double). */
#define OUTCODE(x, y) (u8)(((x) < 0) | (((x) >= SCR_W) << 1) | (((y) < 0) << 2) | (((y) >= SCR_H) << 3))
#ifndef HZ_ASM_PROJECT
static int pscale(int x, u8 rc, s8 e)
{
    int q = m8(x, rc);
    if (e < 0) {
        q = q > CLAMP / 2 ? CLAMP / 2 : q < -CLAMP / 2 ? -CLAMP / 2 : q;
        return q * 2;
    }
    return clampc(q >> e);
}
static void project(vtx *v)
{
    u16 z;
    s8 e = -1;
    u8 rc;
    if (v->z < ZN) { v->oc = OC_BEHIND; return; }
    z = (u16)v->z;
    while (z >= 256u) { z >>= 1; e++; }
    rc = rtab[z - 128u];
    v->sx = CX + pscale(v->x, rc, e);
    v->sy = CY - pscale(v->y, rc, e);
    v->oc = OUTCODE(v->sx, v->sy);
}
#else
static void project(vtx *v);
#endif

/* camera space of a world offset from the camera */
static void cam_pt(vtx *v, int dx, int dy, int dz)
{
    v->x = mq(dx, mx0) + mq(dy, mx1) + mq(dz, mx2);
    v->y = mq(dx, my0) + mq(dy, my1) + mq(dz, my2);
    v->z = mq(dx, mz0) + mq(dy, mz1) + mq(dz, mz2);
}

/* --- clipping ------------------------------------------------------------ */
/* clip_go() clips the segment (cl_x0, cl_y0)-(cl_x1, cl_y1) to the screen
 * and hands what is left to out_seg. Cohen-Sutherland, always moving the end
 * that is outside to the front first. With HZ_ASM_SEG the includer provides
 * clip_go() and seg(), doing the same steps. */
static int cl_x0, cl_y0, cl_x1, cl_y1;


#ifndef HZ_ASM_SEG
static void clip_go(void)
{
    u8 c0, c1, n;
    int t;
#ifdef HZ_STATS
    HZ_STATS(255, 255);
#endif
    for (n = 0; n < 8; n++) {
        c0 = OUTCODE(cl_x0, cl_y0);
        c1 = OUTCODE(cl_x1, cl_y1);
#ifdef HZ_STATS
        HZ_STATS(c0, c1);
#endif
        if (!(c0 | c1)) { out_seg(cl_x0, cl_y0, cl_x1, cl_y1); return; }
        if (c0 & c1) return;
        if (!c0) {
            t = cl_x0; cl_x0 = cl_x1; cl_x1 = t;
            t = cl_y0; cl_y0 = cl_y1; cl_y1 = t;
            c0 = c1;
        }
        if (c0 & 3) {
            t = (c0 & 1) ? 0 : SCR_W - 1;
            cl_y0 += muldiv(cl_y1 - cl_y0, t - cl_x0, cl_x1 - cl_x0);
            cl_x0 = t;
        } else {
            t = (c0 & 4) ? 0 : SCR_H - 1;
            cl_x0 += muldiv(cl_x1 - cl_x0, t - cl_y0, cl_y1 - cl_y0);
            cl_y0 = t;
        }
    }
}
#else
static void clip_go(void);
#endif

/* a segment with one end behind the near plane: cut it there (256 x / ZN) */
static void seg_near(const vtx *a, const vtx *b)
{
    int n = ZN - a->z, d = b->z - a->z, x, y;
    x = a->x + muldiv(b->x - a->x, n, d);
    y = a->y + muldiv(b->y - a->y, n, d);
    x = x > CLAMP / 2 ? CLAMP / 2 : x < -CLAMP / 2 ? -CLAMP / 2 : x;
    y = y > CLAMP / 2 ? CLAMP / 2 : y < -CLAMP / 2 ? -CLAMP / 2 : y;
    x = CX + x * 2;
    y = CY - y * 2;
    if (a->z >= ZN) { cl_x0 = a->sx; cl_y0 = a->sy; cl_x1 = x; cl_y1 = y; }
    else            { cl_x0 = x; cl_y0 = y; cl_x1 = b->sx; cl_y1 = b->sy; }
    clip_go();
}

/* a segment between two projected vertices */
#ifndef HZ_ASM_SEG
static void seg(const vtx *a, const vtx *b)
{
    if (a->z >= ZN && b->z >= ZN) {
        cl_x0 = a->sx; cl_y0 = a->sy; cl_x1 = b->sx; cl_y1 = b->sy;
        clip_go();
        return;
    }
    if (a->z < ZN && b->z < ZN) return;
    seg_near(a, b);
}
#else
static void seg(const vtx *a, const vtx *b);
#endif

/* --- the well ------------------------------------------------------------ */
#define WN (2 * WR + 1)
static u8 wg[(WR + 1) * (WR + 1)];   /* radial push, Q8, by |di|, |dj| */
static u8 wf[(WR + 1) * (WR + 1)];   /* depth fraction, Q8 (255 at the centre) */
static vtx wgrid[WN * WN];
static int ring_r[NRING], ring_d[NRING];
static u8 ring_s[NRING];                    /* each ring over the last, Q8 */   /* ring radius and depth, units */

/* depth fraction (Q8) at flat radius r (units): c (R - r) / ((r + c) R) */
#define WRU (WR * CELL)
#define WC  (WR * CELL * 12 / 100)
static u8 well_f(int r)
{
    return (u8)muldiv(muldiv(WC, WRU - r, WRU), 255, r + WC);
}
/* the radial push T (R - r) / R, units */
static int well_t(int r)
{
    return muldiv(WT, WRU - r, WRU);
}

static void scene_init(void)
{
    u8 i, j;
    int k, r;
    for (i = 0; i <= WR; i++)
        for (j = 0; j <= WR; j++) {
            r = (int)ihypot(i * CELL, j * CELL);
            k = i * (WR + 1) + j;
            if (r >= WRU) { wg[k] = 0; wf[k] = 0; continue; }
            wf[k] = r ? well_f(r) : 255;
            wg[k] = r ? (u8)muldiv(well_t(r), 256, r) : 0;
        }
    /* rings: flat radii closing in on the centre */
    r = 230;
    for (i = 0; i < NRING; i++) {
        ring_r[i] = r + well_t(r);
        ring_d[i] = muldiv(well_f(r), WDEPTH * CELL, 256);
        r = muldiv(r, 7, 10);
    }
    for (i = 1; i < NRING; i++) ring_s[i] = (u8)muldiv(ring_r[i], 256, ring_r[i - 1]);
}

/* Every lattice point of the square around the well centre, four at a time:
 * (+-i, +-j) share their push and depth. The offsets along world x and y
 * are kept in eighths of a camera unit. Globals rather than arguments keep
 * the code short; the Z80 machines replace well_quad and ring_pts with
 * assembly (HZ_ASM_WELL). */
static vtx wc;                     /* the well centre, camera space */
static int wfq[6];                 /* the throat at full depth, then the quad centre */
/* wbuf: i cells along world x then j along y (x, y, z each), as stepped;
 * the same pushed out; then a + b, b - a, a - b and -a - b */
static int wbuf[24];
static u8 wkc;                     /* kw, at most 255 */
static u8 wq_k, wq_i, wq_j, wq_c, wq_r;
static void well_quad(void);
#ifndef HZ_ASM_WELL
static void well_put(u8 at, const int *o)
{
    vtx *v = wgrid + at;
    v->x = wfq[3] + (o[0] >> 3);
    v->y = wfq[4] + (o[1] >> 3);
    v->z = wfq[5] + (o[2] >> 3);
    project(v);
}
static void well_quad(void)
{
    u8 m, n, c;
    int *a = wbuf + 6, *b = wbuf + 9;
    m = m8(wg[wq_k], wkc);
    for (c = 0; c < 6; c++) a[c] = m ? wbuf[c] + m8(wbuf[c], m) : wbuf[c];
    n = wf[wq_k];
    for (c = 0; c < 3; c++) {
        wfq[3 + c] = ((int *)&wc)[c] + m8(wfq[c], n);
        wbuf[12 + c] = a[c] + b[c];
        wbuf[21 + c] = -wbuf[12 + c];
        wbuf[18 + c] = a[c] - b[c];
        wbuf[15 + c] = -wbuf[18 + c];
    }
    well_put(wq_c + wq_i, wbuf + 12);
    if (wq_i) well_put(wq_c - wq_i, wbuf + 15);
    if (wq_j) {
        well_put(wq_r + wq_i, wbuf + 18);
        if (wq_i) well_put(wq_r - wq_i, wbuf + 21);
    }
}
#endif
static void well_grid(void)
{
    u8 j;
    int s0x = mx0 >> 3, s0y = my0 >> 3, s0z = mz0 >> 3;
    int s1x = mx1 >> 3, s1y = my1 >> 3, s1z = mz1 >> 3;
    int d = kw * WDEPTH;           /* units down, at full depth */
    wfq[0] = -mq(d, mx2); wfq[1] = -mq(d, my2); wfq[2] = -mq(d, mz2);
    wkc = (u8)(kw > 255 ? 255 : kw);
    wbuf[3] = wbuf[4] = wbuf[5] = 0;
    for (j = 0; j <= WR; j++) {
        wbuf[0] = wbuf[1] = wbuf[2] = 0;
        wq_j = j; wq_k = j;
        wq_c = (u8)((WR + j) * WN + WR);
        wq_r = (u8)((WR - j) * WN + WR);
        /* the global is the counter: SDCC 4.6.2 ran "for (i...) wq_i = i;"
         * backwards (4, 3, .. 0), reversing the loop as if i were unused */
        for (wq_i = 0; wq_i <= WR; wq_i++) {
            well_quad();
            wq_k += WR + 1;
            wbuf[0] += s0x; wbuf[1] += s0y; wbuf[2] += s0z;
        }
        wbuf[3] += s1x; wbuf[4] += s1y; wbuf[5] += s1z;
    }
}

/* Rings of 12 points, 30 degrees apart: centre +- (cos a A + sin a B) for
 * the six angles 0..150, where A and B are the radius along world x and y
 * and the cosines and sines are 0, 1/2, 0.866 and 1. Each ring is 0.7 times
 * the one outside it. */
static vtx rp[12];
static int rc3[3];                 /* the ring centre */
static int ro[18];                 /* offsets: x for the six angles, then y, z */
static int rab[6];                 /* A then B (x, y, z each) */
static void ring_offsets(int *o, int a, int b)
{
    int a8 = m8(a, 222), b8 = m8(b, 222), a5 = a >> 1, b5 = b >> 1;
    o[0] = a; o[1] = a8 + b5; o[2] = a5 + b8;
    o[3] = b; o[4] = b8 - a5; o[5] = b5 - a8;
}
static void ring_pts(void);
#ifndef HZ_ASM_WELL
static void ring_pts(void)
{
    u8 p, c;
    vtx *v = rp;
    for (p = 0; p < 6; p++, v++) {
        for (c = 0; c < 3; c++) {
            ((int *)v)[c] = rc3[c] + ro[6 * c + p];
            ((int *)(v + 6))[c] = rc3[c] - ro[6 * c + p];
        }
        project(v);
        project(v + 6);
    }
}
#endif
static void rings(void)
{
    u8 i, p;
    int dep;
    dep = ring_r[0];
    rab[0] = mq(dep, mx0); rab[1] = mq(dep, my0); rab[2] = mq(dep, mz0);
    rab[3] = mq(dep, mx1); rab[4] = mq(dep, my1); rab[5] = mq(dep, mz1);
    for (i = 0; i < NRING; i++) {
        if (i) for (p = 0; p < 6; p++) rab[p] = m8(rab[p], ring_s[i]);
        dep = ring_d[i];
        rc3[0] = wc.x - mq(dep, mx2); rc3[1] = wc.y - mq(dep, my2); rc3[2] = wc.z - mq(dep, mz2);
        ring_offsets(ro, rab[0], rab[3]);
        ring_offsets(ro + 6, rab[1], rab[4]);
        ring_offsets(ro + 12, rab[2], rab[5]);
        ring_pts();
        for (p = 0; p < 11; p++) seg(&rp[p], &rp[p + 1]);
        seg(&rp[11], &rp[0]);
    }
}

/* --- the frame ----------------------------------------------------------- */
/* Lattice lines along one world axis, on globals: ln_n + 1 lines starting
 * a step apart from ln_a and ln_b. The offset of line i, (a + 256 i) * m >> 14
 * for the axis column m, is stepped exactly: m >> 6 a step plus a fraction
 * of (m & 63) / 64. Lines ln_k0 .. ln_k0 + 2 WR cross the well square and
 * run through its grid from cell ln_lo to ln_hi (ln_ws grid points apart,
 * line ln_k0's points from ln_w0, the next line's ln_ls further on). */
static vtx ln_a, ln_b, lp, lq;
static int ln_n, ln_first, ln_k0, ln_lo, ln_hi, ln_beg, ln_end;
static u8 ln_ws, ln_ls;
static vtx *ln_w0;
static int sx_v, sx_dv, sy_v, sy_dv, sz_v, sz_dv;
static u16 sx_f, sx_df, sy_f, sy_df, sz_f, sz_df;

static void lines(int a, int mx, int my, int mz)
{
    int i, k;
    vtx *w;
    sx_v = mqr(a, mx); sx_f = mq_rem; sx_dv = mx >> 6; sx_df = (u16)(mx & 63) << 8;
    sy_v = mqr(a, my); sy_f = mq_rem; sy_dv = my >> 6; sy_df = (u16)(my & 63) << 8;
    sz_v = mqr(a, mz); sz_f = mq_rem; sz_dv = mz >> 6; sz_df = (u16)(mz & 63) << 8;
    for (i = 0; i <= ln_n; i++) {
        lp.x = ln_a.x + sx_v; lq.x = ln_b.x + sx_v;
        lp.y = ln_a.y + sy_v; lq.y = ln_b.y + sy_v;
        lp.z = ln_a.z + sz_v; lq.z = ln_b.z + sz_v;
        sx_v += sx_dv; sx_f += sx_df; if (sx_f >= 16384u) { sx_f -= 16384u; sx_v++; }
        sy_v += sy_dv; sy_f += sy_df; if (sy_f >= 16384u) { sy_f -= 16384u; sy_v++; }
        sz_v += sz_dv; sz_f += sz_df; if (sz_f >= 16384u) { sz_f -= 16384u; sz_v++; }
        project(&lp);
        project(&lq);
        k = ln_first + i - ln_k0;
        if (kw && (u16)k <= 2 * WR && ln_lo <= ln_hi) {
            w = ln_w0 + k * ln_ls;
            if (ln_beg < ln_lo) seg(&lp, w);
            for (k = ln_lo; k < ln_hi; k++, w += ln_ws) seg(w, w + ln_ws);
            if (ln_hi < ln_end) seg(w, &lq);
        } else seg(&lp, &lq);
    }
}

static void scene_frame(u16 t)
{
    int gx, gy, half, ia, ib, ja, jb, wi, wj, zr;

    camera(t);

    /* the lattice window: a square reaching FAR ahead, the camera inside */
    half = FAR / 2 + 2;
    gx = cu + mq(mz0, FAR * CELL / 2);
    gy = cv + mq(mz1, FAR * CELL / 2);
    ia = (gx >> 8) - half; ib = (gx >> 8) + half + 1;
    ja = (gy >> 8) - half; jb = (gy >> 8) + half + 1;
    wi = wu >> 8; wj = wv >> 8;
    zr = -ch;
    if (kw) {
        cam_pt(&wc, wu - cu, wv - cv, zr);
        well_grid();
    }

    /* lines along world y (x = i), bent through the well where they cross it */
    cam_pt(&ln_a, 0, ja * CELL - cv, zr);
    cam_pt(&ln_b, 0, jb * CELL - cv, zr);
    ln_lo = wj - WR > ja ? wj - WR : ja;
    ln_hi = wj + WR < jb ? wj + WR : jb;
    ln_n = ib - ia; ln_first = ia; ln_k0 = wi - WR; ln_beg = ja; ln_end = jb;
    ln_ws = WN; ln_ls = 1; ln_w0 = wgrid + (ln_lo - wj + WR) * WN;
    lines(ia * CELL - cu, mx0, my0, mz0);
    /* lines along world x (y = j) */
    cam_pt(&ln_a, ia * CELL - cu, 0, zr);
    cam_pt(&ln_b, ib * CELL - cu, 0, zr);
    ln_lo = wi - WR > ia ? wi - WR : ia;
    ln_hi = wi + WR < ib ? wi + WR : ib;
    ln_n = jb - ja; ln_first = ja; ln_k0 = wj - WR; ln_beg = ia; ln_end = ib;
    ln_ws = 1; ln_ls = WN; ln_w0 = wgrid + (ln_lo - wi + WR);
    lines(ja * CELL - cv, mx1, my1, mz1);
    if (kw >= 256) rings();
}

/* --- text ---------------------------------------------------------------- */
/* Strokes on a 4x6 grid: x*8+y per point, 255 lifts the pen, 254 ends. */
#define P(x, y) ((x) * 8 + (y))
static const u8 glyph_g[] = { P(4,1),P(3,0),P(1,0),P(0,1),P(0,5),P(1,6),P(3,6),P(4,5),P(4,3),P(2,3),254 };
static const u8 glyph_e[] = { P(4,0),P(0,0),P(0,6),P(4,6),255,P(0,3),P(3,3),254 };
static const u8 glyph_o[] = { P(1,0),P(3,0),P(4,1),P(4,5),P(3,6),P(1,6),P(0,5),P(0,1),P(1,0),254 };
static const u8 glyph_b[] = { P(0,0),P(3,0),P(4,1),P(4,2),P(3,3),P(0,3),255,P(3,3),P(4,4),P(4,5),P(3,6),P(0,6),P(0,0),254 };
static const u8 glyph_n[] = { P(0,6),P(0,0),P(4,6),P(4,0),254 };
static const u8 glyph_c[] = { P(4,1),P(3,0),P(1,0),P(0,1),P(0,5),P(1,6),P(3,6),P(4,5),254 };
static const u8 glyph_h[] = { P(0,0),P(0,6),255,P(4,0),P(4,6),255,P(0,3),P(4,3),254 };
static const u8 * const word[8] = { glyph_g, glyph_e, glyph_o, glyph_b, glyph_e, glyph_n, glyph_c, glyph_h };

#define TXT_X (CX - 23 * TXS)
#define TXT_Y (SCR_H * 5 / 8)

/* letters typed by tick t, and whether the cursor shows */
static u8 text_state(u16 t, u8 *cursor)
{
    u8 n;
    *cursor = 0;
    if (t < T_TYPE0 || t >= T_TEXT1) return 0;
    n = (u8)((t - T_TYPE0) / 12);
    if (n > 8) n = 8;
    *cursor = (n < 8) || ((t >> 4) & 1);
    return n;
}

static void text_strokes(u8 n, u8 cursor)
{
    u8 i, pen;
    int x0 = TXT_X, y0 = TXT_Y, x, y, px = 0, py = 0;
    const u8 *g;
    for (i = 0; i < n; i++, x0 += 6 * TXS) {
        pen = 0;
        for (g = word[i]; *g != 254; g++) {
            if (*g == 255) { pen = 0; continue; }
            x = x0 + (*g >> 3) * TXS;
            y = y0 + (*g & 7) * TYS;
            if (pen) out_seg(px, py, x, y);
            px = x; py = y; pen = 1;
        }
    }
    if (cursor)
        for (i = 0; i <= 6 * TYS; i++) out_seg(x0, y0 + i, x0 + 4 * TXS, y0 + i);
}

/* --- stars --------------------------------------------------------------- */
static int star_x[NSTAR];
static u8 star_y[NSTAR];
static void stars_new(void)
{
    u8 i;
    for (i = 0; i < NSTAR; i++) {
        star_x[i] = (int)(rnd() % SCR_W);
        star_y[i] = (u8)(rnd() % SCR_H);
    }
}
#ifndef STAR_PLOT
#define STAR_PLOT(x, y) out_seg((x), (y), (x), (y))
#endif
static void stars_draw(void)
{
    u8 i;
    for (i = 0; i < NSTAR; i++) STAR_PLOT(star_x[i], star_y[i]);
}
