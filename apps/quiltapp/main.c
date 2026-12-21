/* quiltapp - QUILT.APP: the game in apps/quilt/quilt.h, with you at the keys.
 *
 * The arrow keys or a joystick walk the button along the seams. With Space or
 * fire held it leaves them and stitches a thread across the cloth. Keep fire
 * held the whole way for fine stitches: half as fast, twice the score. P
 * pauses, M turns the sound off and on, Esc goes back to the desktop.
 *
 * It takes the whole screen, as the savers do. On the CPC, MSX2 and PCW the
 * window manager calls frame() fifty times a second; on the Agon the game has
 * its own loop, inside gb_agon_fullscreen(). */
#ifdef GB_PCW
#define TRAILMAX 150                        /* its wider board leaves less room */
#else
#define TRAILMAX 200
#endif
#ifdef GB_AGON
#include "agon.h"
#endif
#include "../quilt/quilt.h"

#define BONUS 2500u                         /* a new button each 25000 on screen */
#define MAXLIVES 4                          /* the box holds three more */
#define GRACE 12                            /* steps of rest before the thread frays */

static u8 pad, fire, pressed, turn;
static u8 waiting, paused, muted, wink;
static u16 best, bonus;

/* --- sound ---------------------------------------------------------------- */
/* A tune is pairs of a note and its length in steps, up to a length of 0. */
#define NOISE 0xFF
#define N(p, o) GB_SOUND_NOTE(GB_PITCH_##p, o)
static const u8 t_fast[] = { N(A, 4), 1, 0, 0 };
static const u8 t_fine[] = { N(E, 4), 1, 0, 0 };
static const u8 t_sewn[] = { N(C, 5), 3, N(E, 5), 3, N(G, 5), 5, 0, 0 };
static const u8 t_die[] = { NOISE, 5, N(E, 4), 5, N(C, 4), 5, N(GS, 3), 5, N(E, 3), 10, 0, 0 };
static const u8 t_clear[] = { N(C, 5), 5, N(E, 5), 5, N(G, 5), 5, N(C, 6), 9, N(G, 5), 5, N(C, 6), 16, 0, 0 };
static const u8 t_over[] = { N(G, 4), 12, N(E, 4), 12, N(D, 4), 12, N(C, 4), 24, 0, 0 };
static const u8 t_bonus[] = { N(G, 5), 4, N(C, 6), 4, N(E, 6), 8, 0, 0 };
static const u8 *tune;
static u8 beat;

static void play(const u8 *t) { tune = t; beat = 0; }
static void sound(void)                     /* once a step */
{
    if (!tune || (beat && --beat)) return;
    beat = tune[1];
    if (!beat || muted) {
        gb_sound_stop();
        tune = 0;
        beat = 0;
        return;
    }
    if (*tune == NOISE) gb_sound_noise(12, 10); else gb_sound_tone(*tune, 10);
    tune += 2;
}

/* --- the button ----------------------------------------------------------- */
static const u8 way_bit[4] = { GB_PAD_RIGHT, GB_PAD_DOWN, GB_PAD_LEFT, GB_PAD_UP };

/* What is held now. A new direction goes before the older ones, and a quick
 * tap between two nodes still counts at the next. */
static void steer(u8 p, u8 f)
{
    static u8 i, fresh;
    fresh = p & (pad ^ 0xFF);
    pad = p;
    for (i = 0; i < 4; i++) if (fresh & way_bit[i]) turn = i;
    pressed = f && !fire;
    fire = f;
}

/* Heads the button that way when it can go there: along a seam, across open
 * cloth but not over its own thread, or off a seam with fire held. */
static u8 can_go(u8 d)
{
    static const u8 *p;
    static int s;
    s = dstep[d];
    p = at(bx, by) + s;
    if (drawing) {
        if (*p > MARK || ntrail > TRAILMAX - 2) return 0;
        p += s;
        if (*p > MARK && *p != WALL) return 0;
    } else if (*p != WALL) {
        if (*p > MARK || !fire) return 0;
        drawing = slow = 1;
        ntrail = nfray = idle = 0;
        startx = bx;
        starty = by;
    }
    bdir = d;
    return 1;
}
static u8 choose(void)
{
    static u8 i;
    if (turn < 4) {
        i = turn;
        if (!(pad & way_bit[i])) turn = 4;
        if (can_go(i)) return 1;
    }
    if ((pad & way_bit[bdir]) && can_go(bdir)) return 1;
    for (i = 0; i < 4; i++) if ((pad & way_bit[i]) && can_go(i)) return 1;
    return 0;
}

static void button_step(void)
{
    static u8 node;
    if (drawing && slow) {
        if (!fire) slow = 0;
        else if (tick & 2) return;
    }
    node = !((bx | by) & 1);
    if (node && !choose()) {
        if (!drawing) return;
        if (!++idle) idle = 128;
        if (idle > GRACE && (idle & 1)) fray_step();
        return;
    }
    if (drawing && idle > GRACE) {          /* on again, before the fray got here */
        trail_cell(nfray);
        cell_at(gx, gy);
    }
    idle = 0;
    advance();
    /* No clicks on the PCW's own beeper: it has one pitch, and it is loud. */
    if (node && drawing && !tune && gb_sound_caps()) play(slow ? t_fine : t_fast);
}

/* --- the screen around it ------------------------------------------------- */
static void middle(u8 y, const char *t, u8 pen)     /* centred, 8 pixels a letter */
{
    static u8 n;
    for (n = 0; t[n]; n++) ;
    text(SCELLS / 2 - n, y, 2, t, pen);
}
static void title(void)
{
    static const char *const how[] = {
        "ARROWS WALK THE SEAMS", "HOLD SPACE OR FIRE TO STITCH",
        "KEEP IT HELD FOR DOUBLE SCORE", "P PAUSE   M SOUND   ESC EXIT",
    };
    static u8 i;
    for (i = 0; i < 4; i++) middle(MID + 4 + i * 13, how[i], P_SEAM);
    if (best) {
        text(SCELLS / 2 - 11, MID - 62, 2, "BEST", P_SNIP);
        number(best, 5);
        digits[5] = '0';
        digits[6] = 0;
        text(SCELLS / 2 - 1, MID - 62, 2, digits, P_SEAM);
    }
    waiting = 1;
    wink = 0;
}
static void first_game(void)
{
    bonus = BONUS;
    paused = 0;
    sew_all = 0;
    new_game();
}
/* On the title: PRESS FIRE comes and goes until somebody does. */
static void wait_fire(void)
{
    static u8 i;
    rr(1);
    if (pressed) {
        for (i = H / 2 - 16; i < H / 2 + 21; i++) box(1, i, W - 2, NOSHADE);
        show_button(P_SEAM);
        bonus = BONUS;
        waiting = 0;
        state = S_PLAY;
        return;
    }
    if (!(wink & 31)) {
        if (wink & 32) bar(2 * SCELLS - 40, MID + 64, 80, 10, BG);
        else middle(MID + 64, "PRESS FIRE", P_SNIP);
    }
    wink++;
}
static void set_pause(u8 on)
{
    paused = on;
    bar(4, HUD_Y, 40, 10, BG);
    text(1, HUD_Y, 2, on ? "PAUSE" : "SCORE", on ? P_SEAM : P_SNIP);
}
static void key(u8 k)
{
    k &= 0xDF;
    if (k == 'M') { muted ^= 1; play(t_fast); }
    if (k == 'P' && !waiting) set_pause(!paused);
}

/* One step of the game, and whatever that calls for. */
static void step(void)
{
    static u8 was;
    sound();
    if (waiting) { wait_fire(); return; }
    if (paused) {
        if (pressed) set_pause(0);
        return;
    }
    if (pressed && ((state == S_CLEAR && timer < 130) || (state == S_OVER && timer < 150))) timer = 1;
    /* The tangle holds still while a patch is sewn, so that takes half as long. */
    if (state >= S_SEAL && state <= S_SEW && !sew_all) tick |= 1;
    was = state;
    game_step();
    if (state == was) return;
    if (state == S_SEAL) play(t_sewn);
    else if (state == S_DIE) play(t_die);
    else if (state == S_CLEAR) play(t_clear);
    else if (state == S_OVER) {
        if (score > best) best = score;
        play(t_over);
    } else if (was == S_SEW && score >= bonus && bonus < 60000u) {
        bonus += BONUS;
        if (lives < MAXLIVES) {
            lives++;
            show_lives();
            play(t_bonus);
        }
    }
}

static void set_up(void)
{
    open_quilt();
    tune = 0;
    beat = muted = pad = 0;
    fire = 1;                               /* the click that opened it is still held */
    turn = 4;
    best = 0;
    first_game();
}

#ifdef GB_AGON
/* --- the Agon: a small window, and full screen from its first frame ------- */
#define NOW (*(volatile u16 *)0x17e8)       /* the MOS clock, two per vertical blank */
#define WINDOW_X 25
#define WINDOW_Y 90
static const char *note;

static u8 game(void)                        /* 0 when the screen cannot be saved */
{
    static u8 k, tap, owed;
    static u16 then, gone;
    if (!gb_agon_fullscreen(GB_AGON_FS_PICTURE)) return 0;
    used = 0;
    set_up();
    rng ^= NOW;
    flush();
    then = NOW;
    owed = tap = 0;
    for (;;) {
        k = gb_agon_input();
        if (k == 27) break;
        if (k == ' ') tap = 1;              /* Space or a mouse button */
        else if (k != 253) key(k);
        gone = NOW - then;                  /* 50 steps a second out of 120 ticks */
        then += gone;
        owed = gone > 9 ? 24 : owed + (u8)gone * 5;
        if (owed < 12) continue;
        owed = owed > 24 ? 12 : owed - 12;
        k = keys_held();
        steer(k & 15, tap | (k & 16));
        tap = 0;
        step();
        flush();
    }
    gb_sound_stop();
    gb_agon_fullscreen(0);
    return 1;
}
static void proc(void)
{
    switch (gb_msg.type) {
    case GB_MSG_DRAW:
        gb_text(WINDOW_X + 2, WINDOW_Y + 22, note);
        break;
    case GB_MSG_FRAME:
        if (*note) break;
        if (game()) gb_wm_close();
        else { note = "The VDP is out of memory"; gb_restore_parent(); }
        break;
    case GB_MSG_CLOSE:
        gb_wm_close();
    }
}
static const gb_mwin_t window = { WINDOW_X, WINDOW_Y, 30, 40, 0, 0, proc, "Quilt", 0 };
void main(void)
{
    note = "";
    gb_wm_managed(&window);
}
#else
/* --- the CPC, MSX2 and PCW ------------------------------------------------ */
#if !defined(GB_MSX2) && !defined(GB_PCW)
#define CPC
static u8 key_down(u8 n) __naked            /* by firmware key number */
{
    (void)n;
__asm
    call 0xBB1E                 ; KM TEST KEY
    ld   a,#0
    ret  z
    inc  a
    ret
__endasm;
}
#endif

/* The window manager repaints what lies under a window; nothing opens one over
 * the game. Should it ask all the same, the level starts again. */
static void paint(void)
{
    if (waiting) { new_game(); return; }
    start_level();
    state = S_PLAY;
}
static void frame(void)
{
    static u8 f, d;
#ifdef CPC
    static u8 k, was_k;
#endif
    f = gb_flags();
    if (f & GB_QUIT) {
        gb_sound_stop();
        gb_pad(0);
        close_quilt();
        return;
    }
    d = gb_pad(GB_PAD_ON);
    f &= GB_FIRE;
#ifdef CPC
    /* The kernel looks at the joystick only, and drops what is typed while a
     * direction is held. */
    if (key_down(0)) d |= GB_PAD_UP;
    if (key_down(1)) d |= GB_PAD_RIGHT;
    if (key_down(2)) d |= GB_PAD_DOWN;
    if (key_down(8)) d |= GB_PAD_LEFT;
    if (key_down(47)) f = 1;
    k = key_down(27) ? 'P' : key_down(38) ? 'M' : 0;
    if (k != was_k) key(k);
    was_k = k;
    gb_getkey();
#else
    key(gb_getkey());
#endif
    steer(d & 15, f);
    step();
}

static const gb_win_t window = { 0, 0, GB_COLS, GB_LINES, frame, paint, 0, 0 };

void main(void)
{
    set_up();
    gb_pad(GB_PAD_ON);
    gb_wm_add(&window);
}
#endif
