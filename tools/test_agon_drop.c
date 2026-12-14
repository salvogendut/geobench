/* The Files drag handler (kernel/agon/drop.c) on the host, fed scripted
 * pointer polls. A press is a click until the pointer moves 4 pixels; past
 * that it is a drag wherever it ends, even when the movement arrives in the
 * same poll as the release. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define GB_AGON
#define __at(addr)
#include "gb.h"
#include "agon_display.h"
#include "geometry.h"

typedef struct { unsigned x, y; u8 held; } Sample;
static const Sample *script;
static unsigned pointer_px, gestures, copies, deletes, choices;
static char copied_to[64], changed[64];
static u8 answer;                               /* ag_choose: 0 Delete, 1 Cancel */

static u8 poll(void);
static u8 gesture(AgBox *r, const u8 *min, u8 mode);
static char *first(void), *next(void), *raw_name(void);
#define POINTER_PX  pointer_px
#define POLL_HELD   poll
#define WIN_GESTURE gesture
#include "../kernel/agon/icon_drag.h"
#define fm_first    first
#define fm_next     next
#define fm_raw      raw_name
static u8 desk_call(u8 op);
#define DESK_CALL desk_call
#ifndef DROP_SRC
#define DROP_SRC "../kernel/agon/drop.c"
#endif
#include DROP_SRC

Guest guests[MAX_GUESTS];
u8 order[MAX_GUESTS], count, ag_info[288];
u8 gb_mx(void) { return gesture_x; }
static u8 desk_call(u8 op) {
    if(op==FX_DRAG) return icon_drag();
    assert(op==FX_DROP_TARGET);
    return gesture_x==69 && ag_mouse_y==200;
}

/* One poll: the pointer moves to the next sample, then reports the button. */
static u8 poll(void)
{
    const Sample *s = script++;
    pointer_px = s->x;
    gesture_x = (u8)(s->x / 4);
    ag_mouse_y = s->y;
    return s->held ? GB_FIRE : 0;
}
/* The outline follows until release. */
static u8 gesture(AgBox *r, const u8 *min, u8 mode)
{
    (void)r; (void)min; (void)mode;
    gestures++;
    while (poll() & GB_FIRE) ;
    return 4;
}
static char *first(void) { return "FILE.TXT"; }
static char *next(void) { return 0; }
static char *raw_name(void) { return "FILE    TXT"; }
char *ws_selected(void) { return "/DNDA/FILE.TXT"; }
char *ag_path(void) { return "/DNDA"; }
u8 ag_stat(void *info, const char *path) { (void)path; ((u8 *)info)[8] = 0; return 0; }
u8 ag_delete(const char *path) { (void)path; deletes++; return 0; }
u8 ag_copy(const char *from, const char *dir)
{
    (void)from; copies++; strcpy(copied_to, dir); return 1;
}
u8 ws_path_busy(const char *path) { (void)path; return 0; }
u8 ag_choose(u8 x, u8 y, const char *labels, u8 n, const char *keys)
{
    (void)x; (void)y; (void)n; (void)keys;
    assert(!strcmp(labels, "Delete FILE.TXT"));
    choices++;
    return answer;
}
void ag_notice(const char *s) { (void)s; }
void ws_files_changed(const char *dir) { strcpy(changed, dir); }

/* Press at (x, y), then the polls; returns what Files is told. */
static u8 press(unsigned x, unsigned y, const Sample *polls)
{
    pointer_px = x;
    gesture_x = (u8)(x / 4);
    ag_mouse_y = y;
    script = polls;
    gestures = copies = deletes = choices = 0;
    copied_to[0] = changed[0] = 0;
    return ag_drag("FILE    TXT");
}

int main(void)
{
    /* Files at 320x240: DNDB (id 1) underneath at columns 0-63, DNDA (id 0,
     * the source, live) on top at columns 3-66. The Trash is at column 68. */
    live.x = 3; live.y = 24; live.w = 64; live.h = 168;
    guests[1].rect.x = 0; guests[1].rect.y = 16; guests[1].rect.w = 64; guests[1].rect.h = 168;
    guests[1].kind = 1;
    strcpy(guests[1].path, "/DNDB");
    count = 2; order[0] = 1; order[1] = 0;

    {   /* A press released where it started is a click. */
        static const Sample s[] = {{100, 100, 0}};
        assert(press(100, 100, s) == 0 && !gestures);
    }
    {   /* Within 3 pixels on either axis, across a column, still a click. */
        static const Sample s[] = {{101, 100, 1}, {103, 103, 1}, {97, 97, 0}};
        assert(press(100, 100, s) == 0 && !gestures);
    }
    {   /* The review's sequence: x 100, then x 108 and button-up in one poll.
         * A drag, dropped there without waiting for another release. */
        static const Sample s[] = {{108, 100, 0}};
        assert(press(100, 100, s) == 1 && !gestures && !copies);
    }
    {   /* The same, 4 pixels down: a drag. */
        static const Sample s[] = {{100, 104, 0}};
        assert(press(100, 100, s) == 1 && !gestures);
    }
    {   /* Moved and released in one poll over DNDB's uncovered strip: copied. */
        static const Sample s[] = {{8, 120, 0}};
        assert(press(100, 100, s) == 1 && !gestures && copies == 1);
        assert(!strcmp(copied_to, "/DNDB") && !strcmp(changed, "/DNDB"));
    }
    {   /* Moved and released in one poll on the Trash: the menu names the
         * file; Cancel keeps it, Delete removes it. */
        static const Sample s[] = {{276, 200, 0}};
        answer = 1;
        assert(press(100, 100, s) == 1 && choices == 1 && !deletes && !changed[0]);
        answer = 0;
        assert(press(100, 100, s) == 1 && choices == 1 && deletes == 1);
        assert(!strcmp(changed, "/DNDA"));
    }
    {   /* Held past the threshold, back to the start, released: a drag. */
        static const Sample s[] = {{104, 100, 1}, {108, 100, 1}, {100, 100, 0}};
        assert(press(100, 100, s) == 1 && gestures == 1 && !copies);
    }
    {   /* Held past the threshold onto DNDB, released by the outline loop. */
        static const Sample s[] = {{90, 100, 1}, {8, 120, 1}, {8, 120, 0}};
        assert(press(100, 100, s) == 1 && gestures == 1 && copies == 1);
    }
    puts("Agon drag handler: clicks within 3 pixels, drags past them including "
         "movement in the release poll, drops on Files and Trash OK");
    return 0;
}
