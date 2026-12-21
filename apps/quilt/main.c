/* quilt - a screensaver that looks as if somebody were playing a game (#550).
 * The game is in quilt.h; this is the player. */
#include "quilt.h"

static u8 lmx, lmy, armed;
static u8 seg_d[3], seg_n[3], nseg, segi;   /* the planned thread, in nodes */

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


static void button_step(void)
{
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
    advance();
}

/* --- the screensaver ------------------------------------------------------ */
static void title(void) { show_level((SCELLS - 28) / 2, MID + 16, 4); }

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
        close_quilt();
        return;
    }
    game_step();
}

static const gb_win_t sswin = { 0, 0, GB_COLS, GB_LINES, ss_frame, ss_paint, 0, 0 };

void main(void)
{
    lmx = gb_mx(); lmy = gb_my();
    armed = 0;
    open_quilt();
    ss_paint();
    gb_wm_add(&sswin);
}
