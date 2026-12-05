/* SNDTEST.APP - non-blocking app-linked audio diagnostic (#452). */
#include "gb.h"

#define DEF_X   ((GB_COLS - WIN_W) / 2)
#define DEF_Y   38
#define WIN_W   43
#define WIN_H   82
#define TITLE_H 14
#define BTN_W   11
#define BTN_H   14
#define BTN_GAP 2

#define STATE_IDLE  0
#define STATE_SCALE 1
#define STATE_NOISE 2

#ifdef GB_AGON
/* Every MOS interrupt is a frame here, including the VDP's reply to each
 * audio command, so notes are timed by the MOS clock instead. It counts 2
 * per vertical blank: these match the MSX's 60 Hz frame counts. Its full
 * 32 bits are needed: an absence of a whole 16-bit wrap (nine minutes)
 * must not look like a short one. */
#define NOTE_LEN  14
#define NOISE_LEN 60
/* No frames arrive during a menu, an accessory or a drag, or while another
 * window has focus, but the VDP ends each sound after GB_SOUND_AGON_MS. In
 * MOS counts this is no later than that at 100 or 120 counts a second, so
 * a sound held this long has ended: the test stops instead of resuming. */
#define HELD_MAX  (GB_SOUND_AGON_MS / 10)
static unsigned long started;
#define STAMP() (started = gb_sound_clock())
#else
#define NOTE_LEN  7
#define NOISE_LEN 30
#define STAMP()
#endif

static unsigned char win_x = DEF_X, win_y = DEF_Y;
static unsigned char state, step, ticks;
static const unsigned char scale[8] = {
    GB_NOTE_C4,
    GB_SOUND_NOTE(GB_PITCH_D, 4),
    GB_SOUND_NOTE(GB_PITCH_E, 4),
    GB_SOUND_NOTE(GB_PITCH_F, 4),
    GB_SOUND_NOTE(GB_PITCH_G, 4),
    GB_SOUND_NOTE(GB_PITCH_A, 4),
    GB_SOUND_NOTE(GB_PITCH_B, 4),
    GB_NOTE_C5
};

static unsigned char button_x(unsigned char index)
{
    return (unsigned char)(win_x + 3 + index * (BTN_W + BTN_GAP));
}

static void draw_status(void)
{
    gb_fill((unsigned char)(win_x + 3), (unsigned char)(win_y + 30),
            36, 10, 1);
    if (state == STATE_SCALE)
        gb_textbw((unsigned char)(win_x + 4), (unsigned char)(win_y + 31),
                  "Playing scale");
    else if (state == STATE_NOISE)
        gb_textbw((unsigned char)(win_x + 4), (unsigned char)(win_y + 31),
                  "Playing noise");
    else
        gb_textbw((unsigned char)(win_x + 4), (unsigned char)(win_y + 31),
                  "Stopped");
}

static void draw_app(void)
{
    win_x = gb_wm_x();
    win_y = gb_wm_y();
    gb_fill(win_x, (unsigned char)(win_y + TITLE_H), WIN_W,
            (unsigned char)(WIN_H - TITLE_H), 1);
#ifdef GB_PCW
    if (gb_sound_caps() & GB_SOUND_CAP_PITCH)
        gb_textbw((unsigned char)(win_x + 3), (unsigned char)(win_y + 18),
                  "DKsound AY channel A");
    else
        gb_textbw((unsigned char)(win_x + 3), (unsigned char)(win_y + 18),
                  "PCW fixed beeper");
#elif defined(GB_AGON)
    gb_textbw((unsigned char)(win_x + 3), (unsigned char)(win_y + 18),
              "VDP audio channel 0");
#else
    gb_textbw((unsigned char)(win_x + 3), (unsigned char)(win_y + 18),
              "PSG channel A");
#endif
    draw_status();
    gb_button(button_x(0), (unsigned char)(win_y + 48),
              BTN_W, BTN_H, "Scale", 0);
    gb_button(button_x(1), (unsigned char)(win_y + 48),
              BTN_W, BTN_H, "Noise", 0);
    gb_button(button_x(2), (unsigned char)(win_y + 48),
              BTN_W, BTN_H, "Stop", 0);
}

static void redraw_status(void)
{
    gb_curhide();
    draw_status();
    gb_curshow();
}

static void stop_sound(void)
{
    gb_sound_stop();
    state = STATE_IDLE;
    ticks = 0;
}

static void start_scale(void)
{
    state = STATE_SCALE;
    step = 0;
    ticks = NOTE_LEN;
    STAMP();
    gb_sound_tone(scale[0], 12);
}

static void start_noise(void)
{
    state = STATE_NOISE;
    ticks = NOISE_LEN;
    STAMP();
    gb_sound_noise(5, 11);
}

static void choose_action(unsigned char action)
{
    if (action == 0) start_scale();
    else if (action == 1) start_noise();
    else stop_sound();
    redraw_status();
}

static void app_click(void)
{
    unsigned char mx = gb_mx(), my = gb_my();
    if (gb_widget_hit(button_x(0), (unsigned char)(win_y + 48),
                      BTN_W, BTN_H, mx, my))
        choose_action(0);
    else if (gb_widget_hit(button_x(1), (unsigned char)(win_y + 48),
                           BTN_W, BTN_H, mx, my))
        choose_action(1);
    else if (gb_widget_hit(button_x(2), (unsigned char)(win_y + 48),
                           BTN_W, BTN_H, mx, my))
        choose_action(2);
}

static void app_frame(void)
{
    unsigned char key;
#ifdef GB_AGON
    unsigned long held;
#endif
    while ((key = gb_getkey()) != 0) {
        if (key == 't' || key == 'T') choose_action(0);
        else if (key == 'n' || key == 'N') choose_action(1);
        else if (key == 's' || key == 'S') choose_action(2);
    }
#ifdef GB_AGON
    held = gb_sound_clock() - started;
    if (state == STATE_IDLE || held < ticks) return;
    if (state == STATE_NOISE || held >= HELD_MAX) {
#else
    if (state == STATE_IDLE || !ticks || --ticks) return;
    if (state == STATE_NOISE) {
#endif
        stop_sound();
        redraw_status();
        return;
    }
    step++;
    if (step >= 8) {
        stop_sound();
        redraw_status();
        return;
    }
    gb_sound_tone(scale[step], 12);
    ticks = NOTE_LEN;
    STAMP();
}

static void app_drag(void)
{
    win_x = gb_wm_x();
    win_y = gb_wm_y();
    if (gb_drag_window(&win_x, &win_y, WIN_W, WIN_H)) {
        gb_wm_setpos(win_x, win_y);
        gb_restore_parent();
    }
}

static void app_proc(void)
{
    switch (gb_msg.type) {
        case GB_MSG_DRAW:  draw_app();  break;
        case GB_MSG_CLICK: app_click(); break;
        case GB_MSG_FRAME: app_frame(); break;
        case GB_MSG_CLOSE:
            stop_sound();
            gb_wm_close();
            break;
        case GB_MSG_DRAG:  app_drag(); break;
    }
}

static const gb_mwin_t app_window = {
    DEF_X, DEF_Y, WIN_W, WIN_H, 0, 0, app_proc, "Sound Test", 0
};

void main(void)
{
    unsigned char n;
    gb_sound_stop();
    gb_wm_managed(&app_window);
    for (n = 64; n; n--) if (!gb_getkey()) break;
    gb_restore_parent();
}
