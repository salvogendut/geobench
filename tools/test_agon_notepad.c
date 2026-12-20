/* Notepad's fullscreen editing on the Agon, run on the host with Notepad's
 * own source. The fullscreen loop gets scripted keys; before each key, the
 * text on the screen must match a fresh repaint of the same state, every
 * visible character must be where the caret routines think it is, and the
 * caret must be drawn at its own position. The screen is a glyph map: text
 * is opaque cells 6 pixels wide, and a fill erases any glyph it touches.
 * Reverse-video text (the selection) is kept apart from plain text.
 * Each case runs at both fullscreen sizes (80x240 and 160x480 byte columns
 * by scanlines). */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define GB_AGON
#define __at(addr)
#define main notepad_main
#include "gb.h"
#include "gbagon.h"

/* agon_display.h and agon_viewport.h address the hardware: replace them. */
#define AGON_DISPLAY_H
#define AGON_VIEWPORT_H
static unsigned char ag_vga;
#define SW 640
#define SH 480
static char glyph[SH][SW];                  /* a glyph's top-left pixel holds it; */
#define INVERSE 0x80                        /* reverse video sets the top bit */

static void erase(int x0, int y0, int x1, int y1)
{
    int x, y;
    for (y = y0 - 7 < 0 ? 0 : y0 - 7; y < y1 && y < SH; y++)
        for (x = x0 - 5 < 0 ? 0 : x0 - 5; x < x1 && x < SW; x++)
            glyph[y][x] = 0;
}
static void host_fill(unsigned char x, unsigned y, unsigned char w, unsigned h, unsigned char pen)
{
    (void)pen;
    assert(x * 4 + w * 4 <= SW && y + h <= SH);
    erase(x * 4, (int)y, (x + w) * 4, (int)(y + h));
}
static void host_text(unsigned char x, unsigned y, const char *s)
{
    int px = x * 4;
    assert(y + 8 <= SH);
    for (; *s; s++, px += 6) {
        assert(px + 6 <= SW);
        erase(px, (int)y, px + 6, (int)y + 8);
        if (*s != ' ') glyph[y][px] = *s;
    }
}
static void host_textbw(unsigned char x, unsigned y, const char *s);
static void host_grip(unsigned char x, unsigned y, unsigned char w, unsigned h)
{ (void)x; (void)y; (void)w; (void)h; }
#define gb_fill host_fill
#define gb_text host_text
#define gb_textbw host_textbw
#define gb_draw_grip host_grip
#define gb_my() 0u
#define gb_wm_h() 158u

static unsigned char host_fullscreen(unsigned char on);
static unsigned char host_input(void);
#undef gb_agon_fullscreen
#undef gb_agon_input
#define gb_agon_fullscreen host_fullscreen
#define gb_agon_input host_input

#ifndef NOTEPAD_SRC
#define NOTEPAD_SRC "../apps/notepad/main.c"
#endif
#include NOTEPAD_SRC
#undef main

/* The selection draws one character at byte column TX_COL + col*3/2, which
   for an odd column is 2 pixels left of where a row's text puts it: snap
   it to the text's 6-pixel grid. */
static void host_textbw(unsigned char x, unsigned y, const char *s)
{
    int x0 = TX_COL * 4, px = x0 + (x * 4 - x0 + 2) / 6 * 6;
    assert(s[0] && !s[1] && y + 8 <= SH && px + 6 <= SW);
    erase(px, (int)y, px + 6, (int)y + 8);
    glyph[y][px] = (char)(s[0] | INVERSE);
}

/* The document framework and window manager, as far as Notepad asks. */
static unsigned char dirty;
static char name11[12] = "DRAFT   TXT";
void gb_doc(const gb_doc_t *d) { (void)d; }
unsigned char gb_doc_frame(void) { return 0; }
unsigned char gb_doc_modified(void) { return dirty; }
void gb_doc_dirty(void) { dirty = 1; }
const char *gb_doc_name(void) { return name11; }
unsigned char gb_doc_event(void) { return 0; }
unsigned char gb_doc_close(void) { return 1; }
unsigned char gb_doc_key(unsigned char c) { (void)c; return 0; }
static const unsigned char *typed;          /* the window's keys for one frame */
unsigned char gb_getkey(void) { return typed && *typed ? *typed++ : 0; }
unsigned char gb_mx(void) { return 0; }
unsigned char gb_flags(void) { return 0; }
unsigned char gb_poll(void) { return 0; }
unsigned char gb_wm_x(void) { return DEF_X; }
unsigned char gb_wm_y(void) { return DEF_Y; }
unsigned char gb_wm_w(void) { return DEF_W; }
void gb_curhide(void) {}
void gb_curshow(void) {}
void gb_restore_parent(void) {}
void gb_wm_managed(const gb_mwin_t *d) { (void)d; }
void gb_wm_close(void) {}
void gb_wm_setpos(unsigned char x, unsigned char y) { (void)x; (void)y; }
unsigned char gb_drag_window(unsigned char *x, unsigned char *y, unsigned char w, unsigned char h)
{ (void)x; (void)y; (void)w; (void)h; return 0; }
unsigned int gb_fs_load(char *dst, unsigned int max) { (void)dst; (void)max; return 0; }
void gb_clip_set(const char *p, unsigned int n) { (void)p; (void)n; }
unsigned int gb_clip_get(char *p, unsigned int max) { (void)p; (void)max; return 0; }
unsigned int gb_clip_size(void) { return 0; }

static unsigned char host_fullscreen(unsigned char on) { (void)on; return 1; }

/* The text row r of a screen. */
static void screen_row(char (*scr)[SW], unsigned r, char *out)
{
    unsigned y = TX_Y0 + r * LINE_H;
    int k, px = TX_COL * 4, end = 0;
    for (k = 0; k < WRAP + 1; k++, px += 6) {
        char c = px < SW ? scr[y][px] : 0;
        out[k] = c ? c : ' ';
        if (c) end = k + 1;
    }
    out[end] = 0;
}

/* A row for a message: reverse-video characters in brackets. */
static const char *shown(const char *row)
{
    static char out[2][3 * (MAXWRAP + 2)];
    static int which;
    char *o = out[which ^= 1], *p = o;
    for (; *row; row++)
        if (*row & INVERSE) { *p++ = '['; *p++ = (char)(*row & 0x7f); *p++ = ']'; }
        else *p++ = *row;
    *p = 0;
    return o;
}

static const char *what;                    /* the current case, for messages */
static int vga_now;

static void fail(const char *msg, unsigned a, unsigned b)
{
    fprintf(stderr, "FAIL %s at %dx%d: %s (%u, %u)\n", what, vga_now ? 640 : 320,
            vga_now ? 480 : 240, msg, a, b);
    exit(1);
}

/* The screen against a fresh repaint, the layout and the caret. */
static void check_screen(void)
{
    static char drawn[SH][SW], fresh[SH][SW];
    unsigned i, r, vis = MAX_LINES;
    np_row row;
    unsigned char col, scr = cur_scr, ccol = cur_col;
    char a[MAXWRAP + 2], b[MAXWRAP + 2];
    memcpy(drawn, glyph, sizeof glyph);
    host_fill(TX_BG_X, TX_Y0, TX_BG_W, TX_H, 0);
    render(0xFE);
    draw_selection();
    memcpy(fresh, glyph, sizeof glyph);
    memcpy(glyph, drawn, sizeof glyph);
    for (r = 0; r < vis; r++) {
        screen_row(drawn, r, a);
        screen_row(fresh, r, b);
        if (strcmp(a, b)) {
            fprintf(stderr, "row %u shows \"%s\", a repaint shows \"%s\"\n", r, shown(a), shown(b));
            fail("stale text", r, view_first);
        }
    }
    if (scr != cur_scr || ccol != cur_col) fail("caret drawn away from its position", scr, cur_scr);
    for (i = 0; i < len; i++) {
        if ((unsigned char)buf[i] <= 32) continue;
        pos_of(i, &row, &col);
        if (row < view_first || row - view_first >= vis) continue;
        screen_row(drawn, (unsigned)(row - view_first), a);
        if (col >= strlen(a) || (a[col] & 0x7f) != buf[i]) {
            fprintf(stderr, "byte %u '%c': pos_of says row %u col %u, which shows \"%s\"\n",
                    i, buf[i], (unsigned)row, col, shown(a));
            fail("character not where pos_of puts it", i, (unsigned)row);
        }
    }
}

static const unsigned char *script;
static unsigned char host_input(void)
{
    check_screen();
    return *script ? *script++ : 27;
}

static void setup(const char *text, unsigned caret)
{
    memset(glyph, 0, sizeof glyph);
    len = (unsigned)strlen(text);
    assert(len <= NP_MAX);
    memcpy(buf, text, len);
    cur = caret; view_first = 0; sel_on = 0; dirty = 0;
}

static void edit(const unsigned char *keys)
{
    script = keys;
    np_fullscreen(1);
}

#define DOWN 10
#define UP 11
#define LEFT GB_AGON_KEY_LEFT
#define RIGHT 21
#define BS 8

static char text[NP_MAX + 1];

/* Fullscreen's wrap width. Leaving fullscreen restores the window's size,
   so each case measures again. */
static int fs_wrap(void)
{
    win_w = SCREEN_COLS; win_h = SCREEN_LINES;
    return WRAP;
}

/* Down and Up across display row 255. */
static void rows_past_255(void)
{
    static const unsigned char down[] = { DOWN, 0 }, up[] = { UP, 0 };
    unsigned i;
    what = "Down from row 255";
    for (i = 0; i < 300; i++) { text[2 * i] = 'z'; text[2 * i + 1] = '\n'; }
    text[600] = 0;
    setup(text, 510);
    edit(down);
    if (cur != 512) fail("Down from byte 510 did not reach 512", cur, 512);
    what = "Up from row 256";
    setup(text, 512);
    edit(up);
    if (cur != 510) fail("Up from byte 512 did not reach 510", cur, 510);
    what = "typing on row 299";
    setup(text, 598);
    { static const unsigned char k[] = { 'q', 0 }; edit(k); }
    if (buf[598] != 'q') fail("typing on row 299 went elsewhere", cur, 599);
}

/* Inserting at the start of a wrapped paragraph moves characters to later rows. */
static void wrapped_insert(void)
{
    static const unsigned char ins_q[] = { 'Q', 0 }, del[] = { BS, 0 }, spaces[] = { 254, 254, 0 };
    int w = fs_wrap(), i;
    what = "insert into a wrapped paragraph";
    for (i = 0; i < w - 1; i++) text[i] = 'a';
    strcpy(text + w - 1, "bcd\nnext");
    setup(text, 0);
    edit(ins_q);
    what = "typing in a row's last column";
    w = fs_wrap();
    for (i = 0; i < 2 * w; i++) text[i] = (char)('a' + i % 26);
    strcpy(text + 2 * w, "\nz");
    setup(text, (unsigned)w - 1);
    edit(ins_q);                            /* the caret moves down a row */
    what = "Backspace in a wrapped paragraph";
    w = fs_wrap();
    for (i = 0; i < w - 1; i++) text[i] = 'a';
    strcpy(text + w - 1, "bcd\nnext");
    setup(text, 1);
    edit(del);
    what = "Space in a three-row paragraph";
    w = fs_wrap();
    for (i = 0; i < 2 * w + 3; i++) text[i] = (char)('a' + i % 26);
    strcpy(text + 2 * w + 3, "\nlast");
    setup(text, 2);
    edit(spaces);
    {   /* Enter splits a two-row paragraph into two one-row lines: same row count */
        static const unsigned char enter[] = { 13, 0 };
        what = "Enter keeps the row count";
        w = fs_wrap();
        for (i = 0; i < 2 * w - 2; i++) text[i] = (char)('a' + i % 26);
        strcpy(text + 2 * w - 2, "\ntail");
        setup(text, (unsigned)w - 1);
        edit(enter);
        if (buf[w - 1] != '\n') fail("Enter went elsewhere", cur, (unsigned)w);
        /* Backspace joins two one-row lines into two rows: same row count */
        what = "Backspace joins lines";
        w = fs_wrap();
        for (i = 0; i < w - 1; i++) text[i] = 'j';
        strcpy(text + w - 1, "\nkl\ntail");
        setup(text, (unsigned)w);
        edit(del);
        if (len != (unsigned)w + 6) fail("Backspace did not join the lines", len, (unsigned)w + 6);
    }
}

/* The window gets up to eight keys a frame: one repaint must cover them all.
   Typing, then deleting past where it started, then typing again leaves the
   paragraph one shorter, pulling a character back across a row boundary. */
static void window_batch(void)
{
    static const unsigned char keys[] = { 'x', 8, 8, 8, 'y', 'z', 8, 0 };
    int w, i;
    what = "eight keys in one window frame";
    full = 0;
    win_x = DEF_X; win_y = DEF_Y; win_w = DEF_W; win_h = gb_wm_h();
    w = WRAP;
    for (i = 0; i < 3 * w - 7; i++) text[i] = (char)('A' + i % 26);
    strcpy(text + 3 * w - 7, "\nnext line\nlast");
    setup(text, (unsigned)w + 4);
    draw();
    typed = keys;
    n_frame();
    typed = 0;
    check_screen();
    if (len != 3 * (unsigned)w + 7) fail("the keys did not all arrive", len, 3 * (unsigned)w + 7);
}

/* An arrow that scrolls the view must not leave the old rows' text. */
static void arrow_scroll(void)
{
    static const unsigned char down[] = { DOWN, 0 };
    unsigned n = 0, i, vis;
    what = "Down scrolls one row";
    fs_wrap();
    vis = MAX_LINES;
    for (i = 0; i < vis + 4; i++) {
        const char *l = i % 2 ? "x\n" : "LONGWORD\n";
        strcpy(text + n, l); n += (unsigned)strlen(l);
    }
    text[n] = 0;
    setup(text, 0);
    for (i = 0; i + 1 < vis; i++) {        /* the last visible row's start */
        while (text[cur] != '\n') cur++;
        cur++;
    }
    edit(down);
    if (view_first != 1) fail("Down did not scroll one row", view_first, 1);
    what = "Up scrolls one row";
    {
        static unsigned char ups[64];
        memset(ups, UP, vis); ups[vis] = 0;  /* row vis to row 0: the last one scrolls */
        edit(ups);
    }
    if (view_first != 0) fail("Up did not scroll back", view_first, 0);
}

/* A row of exactly WRAP characters, then a newline: where is the next line? */
static void full_row_newline(void)
{
    static const unsigned char keys[] = { DOWN, 'k', RIGHT, LEFT, DOWN, UP, UP, 0 };
    int w = fs_wrap(), i;
    what = "a full row then a newline";
    for (i = 0; i < w; i++) text[i] = 'f';
    strcpy(text + w, "\nsecond\nthird");
    setup(text, 0);
    edit(keys);                             /* Down reaches the end of the full row */
    if (buf[w] != 'k') fail("typing after Down from a full row went elsewhere", cur, (unsigned)w);
}

/* Two lines selected in the window, as a drag leaves them (the caret at
   either end), then fullscreen and an arrow: the arrow ends the selection,
   and no row may keep or lose its highlight on its own. */
static void selection_arrow(void)
{
    static const unsigned char arrows[] = { LEFT, RIGHT, UP, DOWN };
    static const char doc[] = "first line\nsecond line\nthird line";
    unsigned char keys[2] = { 0, 0 }, k, end;
    what = "an arrow with two lines selected";
    for (end = 0; end < 2; end++)
        for (k = 0; k < 4; k++) {
            fs_wrap();
            setup(doc, 0);
            sel_a = 3; sel_b = 18; sel_on = 1;   /* "st line\nsecond " */
            cur = end ? sel_b : sel_a;
            keys[0] = arrows[k];
            edit(keys);
            if (sel_on) fail("an arrow left the selection on", k, end);
        }
}

/* With an argument, run only that case: rows, wrap, scroll, full, window or select. */
/* #547: a CR+LF file edits as plain \n lines, so no caret position falls
 * between a CR and its LF, and it saves as CR+LF again. A file without CRs
 * saves unchanged; a .BAS always saves CR+LF. */
static void crlf_round_trip(void)
{
    static const char file[] = "ONE\r\nTWO\r\n";
    unsigned int n;
    memcpy(buf, file, sizeof file - 1);
    np_open(sizeof file - 1);
    assert(len == 8 && !memcmp(buf, "ONE\nTWO\n", 8));
    memmove(buf + 4, buf + 3, len - 3);         /* type X at the end of line one */
    buf[3] = 'X';
    len++;
    n = np_save();
    assert(n == 11 && !memcmp(buf, "ONEX\r\nTWO\r\n", 11));
    np_saved();
    assert(len == 9 && !memcmp(buf, "ONEX\nTWO\n", 9));

    memcpy(buf, "A\nB", 3);
    np_open(3);
    assert(len == 3 && np_save() == 3 && !memcmp(buf, "A\nB", 3));
    np_saved();
    assert(len == 3);

    memcpy(name11, "PROG    BAS", 11);
    memcpy(buf, "10 REM", 6);
    np_open(6);
    assert(np_save() == 8 && !memcmp(buf, "10 REM\r\n", 8));
    np_saved();
    assert(len == 6 && !memcmp(buf, "10 REM", 6));
    memcpy(name11, "DRAFT   TXT", 11);
    np_new();
}

int main(int argc, char **argv)
{
    const char *only = argc > 1 ? argv[1] : "";
    for (vga_now = 0; vga_now < 2; vga_now++) {
        ag_vga = (unsigned char)vga_now;
        if (!*only || !strcmp(only, "rows")) rows_past_255();
        if (!*only || !strcmp(only, "wrap")) wrapped_insert();
        if (!*only || !strcmp(only, "scroll")) arrow_scroll();
        if (!*only || !strcmp(only, "full")) full_row_newline();
        if (!*only || !strcmp(only, "window")) window_batch();
        if (!*only || !strcmp(only, "select")) selection_arrow();
    }
    if (!*only || !strcmp(only, "crlf")) crlf_round_trip();
    puts("Notepad fullscreen: rows past 255, wrapped-paragraph edits, arrow scrolling, "
         "full rows and an arrow over a selection repaint as a fresh draw at 320x240 and 640x480; "
         "CR+LF files edit as plain lines and save as CR+LF");
    return 0;
}
