/* SNDTEST's note timing on the Agon, run on the host with SNDTEST's own
 * source. A guest gets no frames while a menu, an accessory, a drag or
 * another window has focus, and the VDP ends each sound GB_SOUND_AGON_MS
 * after it starts. A short absence only holds the current note. After a
 * long one the note has ended, and the scale must stay stopped, even if the
 * absence is a whole wrap of the clock's low word (nine minutes at 120
 * counts a second) plus a few counts. */
#include <assert.h>
#include <stdio.h>
#define GB_AGON
#define __at(addr)
#define main sndtest_main
#ifndef SNDTEST_SRC
#define SNDTEST_SRC "../apps/sndtest/main.c"
#endif
#include SNDTEST_SRC
#undef main

static unsigned long now;                   /* MOS clock counts */
static unsigned tones, noises, stops;

unsigned long gb_sound_clock(void) { return now; }
unsigned char gb_sound_caps(void) { return GB_SOUND_CAP_PSG; }
void gb_sound_tone(unsigned char note, unsigned char volume) { (void)note; (void)volume; tones++; }
void gb_sound_noise(unsigned char period, unsigned char volume) { (void)period; (void)volume; noises++; }
void gb_sound_stop(void) { stops++; }

unsigned char gb_getkey(void) { return 0; }
unsigned char gb_mx(void) { return 0; }
unsigned char gb_my(void) { return 0; }
unsigned char gb_wm_x(void) { return DEF_X; }
unsigned char gb_wm_y(void) { return DEF_Y; }
void gb_curhide(void) {}
void gb_curshow(void) {}
void gb_fill(unsigned char c, unsigned char l, unsigned char w, unsigned char h, unsigned char p)
{ (void)c; (void)l; (void)w; (void)h; (void)p; }
void gb_textbw(unsigned char c, unsigned char l, const char *s) { (void)c; (void)l; (void)s; }
void gb_button(unsigned char x, unsigned char y, unsigned char w, unsigned char h,
               const char *label, unsigned char flags)
{ (void)x; (void)y; (void)w; (void)h; (void)label; (void)flags; }
unsigned char gb_widget_hit(unsigned char x, unsigned char y, unsigned char w, unsigned char h,
                            unsigned char mx, unsigned char my)
{ (void)x; (void)y; (void)w; (void)h; (void)mx; (void)my; return 0; }
unsigned char gb_drag_window(unsigned char *x, unsigned char *y, unsigned char w, unsigned char h)
{ (void)x; (void)y; (void)w; (void)h; return 0; }
void gb_wm_setpos(unsigned char x, unsigned char y) { (void)x; (void)y; }
void gb_restore_parent(void) {}
void gb_wm_managed(const gb_mwin_t *d) { (void)d; }
void gb_wm_close(void) {}

/* Frames arriving one clock count apart, as while focused. */
static void frames(unsigned long counts)
{
    while (counts--) { now++; app_frame(); }
}

/* No frames for this long, then one. */
static void away(unsigned long counts)
{
    now += counts;
    app_frame();
}

static void start(unsigned char action, unsigned long at)
{
    now = at;
    tones = noises = stops = 0;
    choose_action(action);
}

/* After this absence the sound has ended: no new note, and stopped. */
static void expired(unsigned char action, unsigned long at, unsigned long gap)
{
    start(action, at);
    away(gap);
    frames(400);
    if (tones + noises != 1 || state != STATE_IDLE || !stops) {
        fprintf(stderr, "FAIL: %s started at %lu, back after %lu counts: %u notes sent, %s\n",
               action ? "noise" : "scale", at, gap, tones + noises,
               state == STATE_IDLE ? "stopped" : "still playing");
        assert(0);
    }
}

int main(void)
{
    static const unsigned long wraps[] = { 65536, 131072 };
    static const unsigned long extra[] = { 0, 5, NOTE_LEN, 20, HELD_MAX - 1 };
    unsigned i, j;

    /* Uninterrupted: eight notes, then stopped. */
    start(0, 1000);
    frames(8 * NOTE_LEN + 20);
    assert(tones == 8 && state == STATE_IDLE);

    /* A quick move holds the current note, then the scale goes on. */
    start(0, 1000);
    away(HELD_MAX - 1);
    assert(tones == 2 && state == STATE_SCALE);
    frames(8 * NOTE_LEN + 20);
    assert(tones == 8 && state == STATE_IDLE);

    /* The System menu for two seconds (240 counts): no fresh note. */
    expired(0, 1000, 240);
    expired(0, 1000, HELD_MAX);
    expired(1, 1000, 240);

    /* Back after whole wraps of the low word, at any phase of it. */
    for (i = 0; i < sizeof wraps / sizeof *wraps; i++)
        for (j = 0; j < sizeof extra / sizeof *extra; j++) {
            expired(0, 1000, wraps[i] + extra[j]);
            expired(0, 65530, wraps[i] + extra[j]);
            expired(1, 1000, wraps[i] + extra[j]);
        }

    puts("SNDTEST timing: scale, quick move, two-second menu and returns after "
         "16-bit clock wraps OK");
    return 0;
}
