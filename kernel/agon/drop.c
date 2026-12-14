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
#include "effects.h"
static __at(0x1306) volatile u8 gesture_x;     /* pointer column */
static __at(0x1448) volatile Rect live;        /* the source window */
static __at(0xf080) char copied[256];          /* Files' Copy source */
static __at(0x3a20) char dragged[256];         /* free outside document saves */
#ifndef DESK_CALL
#define DESK_CALL effects
#endif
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
static __at(0x1d10) struct { unsigned py; u8 px; char label[28]; } d;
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
    if(ag_choose(px,104,label,2,"DC")) return;
    if(ag_delete(dragged)) { ag_notice("File was not deleted"); return; }
    if(!strcmp(copied,dragged)) copied[0]=0;
    ws_files_changed(ag_path());
}

/* 0: a click, for Files to select or open. 1: the drag is complete. */
u8 ag_drag(const char *raw)
{
    const Guest *g;
    u8 i;
    if(!DESK_CALL(FX_DRAG)) return 0;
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
    i=DESK_CALL(FX_DROP_TARGET);
    if(i==1) trash(raw);
    else if(i==2 && resolve(raw)) {
        i=DESK_CALL(FX_PIN);
        if(i) ag_notice(i==1?"Cannot add shortcut":"Shortcuts not saved");
    }
    return 1;
}
