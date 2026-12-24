/* Which Files windows a card change refreshes (kernel/agon/workspace.c), on
 * the host, and which app a document request loads. A Files window showing the changed folder relists. After Files'
 * own copy or delete the other Files windows only retitle. Free space is
 * read once, and only when some Files title will be redrawn: a document
 * save with no Files window on that folder costs no filesystem call.
 * Notepad and Shell get keys only after a click in their text (#534). */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define GB_AGON
#define __at(addr)
/* ws_run reaches low RAM through gb_msg, FX and DESK_PATH: give it host copies. */
#include "gb.h"
#include "effects.h"
static gb_msg_t host_msg;
static FxState host_fx;
#undef gb_msg
#define gb_msg host_msg
#undef FX
#define FX host_fx
static char host_desk[64];          /* DESK_PATH: the run marker, shortcuts */
#undef DESK_PATH
#define DESK_PATH host_desk
#ifndef WORKSPACE_SRC
#define WORKSPACE_SRC "../kernel/agon/workspace.c"
#endif
#include WORKSPACE_SRC

static unsigned queries;
unsigned char gb_fs_free_kib(unsigned int *kib) { queries++; *kib = 900; return 1; }

/* Everything else workspace.c links against; none of it runs here. */
u8 ag_load(const char *p) { (void)p; return 0; }
/* A scripted session: each input is a key, or a click (' ') at x,y that
 * the window layer reports as `hit` (1 text, 0 title bar). Before each
 * input the log records + or - for whether the window has the keyboard. */
typedef struct { u8 key, x, y, hit; } Input;
static const Input *script;
static u8 pointer_x, click_hit;
static char log_text[128];
static void note(char c) { size_t n = strlen(log_text); log_text[n] = c; log_text[n + 1] = 0; }
u8 ws_input(void)
{
    const Input *in = script++;
    note(ag_typing ? '+' : '-');
    pointer_x = in->x; ag_mouse_y = in->y; click_hit = in->hit;
    return in->key;
}
u8 layer_click(void) { return click_hit; }
/* Logs a click C, a menu M, a close X and each frame's key (_ for none). */
static void window_proc(void)
{
    u8 k;
    switch (gb_msg.type) {
    case GB_MSG_CLICK: note('C'); break;
    case GB_MSG_MENU: note('M'); break;
    case GB_MSG_CLOSE: note('X'); ws_close(); break;
    case GB_MSG_FRAME: k = ws_key(); note(k ? (char)k : '_'); break;
    }
}
static const gb_mwin_t window = {2, 14, 66, 158, 20, 40, window_proc, "DOC", 0};
static const u8 file_menu[] = {1, 10, 'F', 'i', 'l', 'e', ' ', ' ', ' ', ' '};
void ws_entry(void) { ws_register(&window); ws_menu(file_menu); }
void ws_chrome(void) {}
void ws_footer(void) {}
void ws_error(void) {}
void ws_store(u8 s) { (void)s; }
void ws_fetch(u8 s) { (void)s; }
void layer_open(const u8 *m) { (void)m; }
void layer_close(void) {}
char *ws_target(const char *n) { (void)n; return 0; }
static char *document;                  /* what Files' fm_document accepted */
char *ws_document(const char *n) { (void)n; return document; }
void ag_doc_reset(void) {}
void ag_worker_stop(void) {}
void ag_maximize_reset(void) {}
u8 ag_text_ok(const char *p) { (void)p; return 1; }
void sys_saver_file(const char *p) { (void)p; }
void sys_open(u8 key) { (void)key; }
u8 ag_within(const char *path, const char *ancestor)
{
    size_t n = strlen(ancestor);
    return !strncmp(path, ancestor, n) && (!path[n] || path[n] == '/');
}
void gb_textbw(unsigned char c, unsigned char l, const char *s) { (void)c; (void)l; (void)s; }
void gb_fill(unsigned char c, unsigned char l, unsigned char w, unsigned char h, unsigned char p)
{ (void)c; (void)l; (void)w; (void)h; (void)p; }
unsigned char gb_mx(void) { return pointer_x; }

static void open(u8 id, u8 kind, const char *path)
{
    guests[id].kind = kind;
    strcpy(guests[id].path, path);
    order[count++] = id;
}

static void reset(void)
{
    memset(guests, 0, sizeof guests);
    count = 0;
    refresh = 0;
    queries = 0;
    ag_free.known = 0;
}

int main(void)
{
    /* XAOS exports a picture with no Files window open: nothing, no query. */
    reset();
    open(0, 5, "/VIEW.TXT");
    ws_path_changed("/");
    assert(!refresh && !queries);

    /* A save into a folder no Files window shows: nothing, no query. */
    reset();
    open(0, 1, "/GBENCH");
    open(1, 5, "/VIEW.TXT");
    ws_path_changed("/");
    assert(!refresh && !queries);

    /* A save into a folder a Files window shows: it relists, one query. */
    reset();
    open(0, 1, "/");
    open(1, 1, "/GBENCH");
    ws_path_changed("/");
    assert(refresh == 1 << 0 && queries == 1 && ag_free.known && ag_free.kib == 900);

    /* Files copies into /DNDB: DNDB relists, DNDA and the root window only
     * retitle, XAOS is untouched, and free space is read once. */
    reset();
    open(0, 1, "/DNDA");
    open(1, 1, "/DNDB");
    open(2, 5, "/VIEW.TXT");
    ws_files_changed("/DNDB");
    assert(refresh == ((16 << 0) | (1 << 1)) && queries == 1);

    /* Files' own change with no other Files window: its own relist only. */
    reset();
    open(0, 1, "/DNDA");
    ws_files_changed("/DNDA");
    assert(refresh == 1 << 0 && queries == 1);

    /* Files and shortcuts open a document in its app, Browser included
     * (files.c doc_types). With no accepted file there is nothing to open. */
    {
        static char path[] = "/AA/PAGE.HTM";
        static const struct { const char *app; u8 want; } apps[] = {
            {"NOTEPAD APP", 3}, {"VIEWER  APP", 6}, {"ICONED  APP", 11},
            {"BROWSER APP", 7}, {"PICVIEW APP", 2}};
        unsigned i;
        for (i = 0; i < sizeof apps / sizeof apps[0]; i++) {
            document = path; want = 0;
            ws_request_doc(apps[i].app);
            assert(want == apps[i].want && launch == path);
            document = 0;
            ws_request_doc(apps[i].app);
            assert(!launch);
        }
    }

    /* Notepad (3) and Shell (10) open without the keyboard: a key is only a
     * tick. A click in the text takes it, Space typed (254) included; their
     * own menu and title bar keep it. Esc gives it back, a second Esc
     * closes. The System side of the bar gives it back too, and a key then
     * goes nowhere. Files (1) gets keys without a click. */
    {
        static const Input editor[] = {
            {'a', 0, 100, 0}, {' ', 20, 60, 1}, {'a', 0, 100, 0}, {254, 0, 100, 0},
            {' ', 12, 0, 0}, {'b', 0, 100, 0}, {27, 0, 100, 0}, {'c', 0, 100, 0},
            {' ', 20, 60, 1}, {' ', 60, 0, 0}, {'d', 0, 100, 0}, {' ', 20, 16, 0},
            {'e', 0, 100, 0}, {' ', 20, 60, 1}, {' ', 20, 16, 0}, {'f', 0, 100, 0},
            {27, 0, 100, 0}, {27, 0, 100, 0}};
        static const Input files[] = {{'a', 0, 100, 0}, {27, 0, 100, 0}};
        static const u8 kinds[] = {3, 10};
        unsigned i;
        for (i = 0; i < 2; i++) {
            reset(); log_text[0] = 0; script = editor; mode = kinds[i];
            ws_run();
            if (strcmp(log_text, "-_-C+a+ +M_+b+-_-C+---_-C++f+-X")) {
                fprintf(stderr, "kind %u: %s\n", kinds[i], log_text);
                assert(0);
            }
            assert(script == editor + sizeof editor / sizeof editor[0] && !count && !ag_typing);
        }
        reset(); log_text[0] = 0; script = files; mode = 1;
        ws_run();
        assert(!strcmp(log_text, "-a-X"));
    }

    puts("Agon workspace: card changes relist or retitle only Files windows, "
         "with one free-space query and none when no title is redrawn; documents "
         "open in Notepad, Viewer, ICONED, Browser or PICVIEW; Notepad and Shell "
         "take the keyboard only from a click in their text, keep it through "
         "their own menu and title bar, and give it back on Esc or the System "
         "bar OK");
    return 0;
}
