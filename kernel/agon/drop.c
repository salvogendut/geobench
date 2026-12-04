/* Drag a file out of Files (GB_DRAGSTART). An icon-sized outline follows the
 * pointer, by mouse or keyboard, while the button or Space is held. Dropped
 * on another Files window, the file is copied into that folder; dropped on
 * the desktop Trash, it is deleted after a confirmation that names it. Only
 * the listing that changed is refreshed. */
#include <string.h>
#include "gb.h"
#include "agon_display.h"
#include "geometry.h"
#include "storage.h"
#include "workspace.h"
static __at(0x1306) volatile u8 gesture_x;     /* pointer column */
static __at(0x1448) volatile Rect live;        /* the source window */
static __at(0xf080) char copied[256];          /* Files' Copy source */
static __at(0x3a20) char dragged[256];         /* free outside document saves */
/* Resident entry points; tools/test_agon_drop.c supplies its own. */
#ifndef WIN_GESTURE
#define WIN_GESTURE ((u8 (*)(AgBox *,const u8 *,u8))0x0915)
#define POLL_HELD   ((u8 (*)(void))0x0009)
#define POINTER_PX  (**(volatile unsigned **)0x0018)  /* boot table: pixels */
#endif
/* The desktop Trash, under the Clock (boot.asm): icon and caption. */
#define TRASH_X  (ag_vga ? 148 : 68)
#define TRASH_Y  62
#define TRASH_H  42
/* The Files module's directory walk over this window's folder. */
#ifndef fm_first
typedef char *(*fm_fn)(void);
#define fm_first ((fm_fn)0x8806)
#define fm_next  ((fm_fn)0x8809)
#define fm_raw   ((fm_fn)0x880c)
#endif
extern char *ag_path(void), *ws_selected(void);
extern u8 ag_copy(const char *,const char *), ws_path_busy(const char *);
extern u8 ag_choose(u8,u8,const char *,u8,const char *);
extern void ag_notice(const char *), ws_files_changed(const char *);

/* Free low RAM after the icon cache (icons.c, 1800..1d0f); gbagon.h's
 * free-space cell follows at 1d40 and the key queue (input.inc) at 1d44. */
static __at(0x1d10) struct { AgBox r; unsigned py, x0; u8 px; char label[28]; } d;
#define px d.px
#define py d.py
#define label d.label

static u8 inside(const Rect *r,u8 base,u8 hhi)
{
    unsigned top=base+r->y;
    return px>=r->x && px<r->x+r->w && py>=top && py<top+r->h+((unsigned)hhi<<8);
}

/* The dragged entry's full MOS path, from its 8.3 name in this window. */
static u8 resolve(const char *raw)
{
    char *p;
    for(p=fm_first(); p; p=fm_next())
        if(!memcmp(fm_raw(),raw,11)) {
            if(!(p=ws_selected())) break;
            strcpy(dragged,p);
            if(ag_stat(ag_info,dragged) || (ag_info[8]&16)) break;
            return 1;
        }
    ag_notice("Only files can be dropped");
    return 0;
}

static void trash(const char *raw)
{
    char *s=label+7;
    u8 i;
    memcpy(label,"Delete ",7);
    for(i=0;i<11;i++) {
        if(i==8) *s++='.';
        if(raw[i]!=' ') *s++=raw[i];
    }
    if(s[-1]=='.') --s;
    memcpy(s,"\0Cancel",8);
    if(!resolve(raw)) return;
    if(ws_path_busy(dragged)) { ag_notice("Close the open file first"); return; }
    if(ag_choose(TRASH_X,TRASH_Y+TRASH_H,label,2,"DC")) return;
    if(ag_delete(dragged)) { ag_notice("File was not deleted"); return; }
    if(!strcmp(copied,dragged)) copied[0]=0;
    ws_files_changed(ag_path());
}

/* 0: a click, for Files to select or open. 1: the drag is complete. */
u8 ag_drag(const char *raw)
{
    static const u8 nomin[2];
    const Guest *g;
    u8 i, held;
    /* A press is a click until the pointer moves 4 pixels on either axis, as
     * a mouse can shift a little, across a 4-pixel column, while clicking.
     * Past that it is a drag wherever it is released, even back here. One
     * poll can bring both the movement and the release: that is a drop. */
    d.x0=POINTER_PX; py=ag_mouse_y;
    for(;;) {
        held=POLL_HELD() & GB_FIRE;
        if((unsigned)(POINTER_PX-d.x0+3)>=7 || (unsigned)(ag_mouse_y-py+3)>=7) break;
        if(!held) return 0;
    }
    if(held) {
        px=gesture_x; py=ag_mouse_y;
        d.r.x=px ? px-1 : 0; d.r.w=8;
        d.r.y=py-2; d.r.h=24;
        WIN_GESTURE(&d.r,nomin,0);            /* the outline, until release */
    }
    px=gesture_x; py=ag_mouse_y;
    if(inside((const Rect *)&live,ag_ybase,ag_hhi)) return 1;
    for(i=count-1; i; --i) {
        g=&guests[order[i-1]];
        if(inside(&g->rect,g->base,g->hhi)) {
            if(g->kind==1 && resolve(raw) && ag_copy(dragged,g->path))
                ws_files_changed(g->path);
            return 1;
        }
    }
    i=TRASH_X;
    if(px>=i && px<i+8 && py>=TRASH_Y && py<TRASH_Y+TRASH_H) trash(raw);
    return 1;
}
