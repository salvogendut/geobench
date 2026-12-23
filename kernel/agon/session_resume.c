/* Session test build only, linked into DROP: rebuild the display after a
 * native child that may have changed the screen mode and cleared every VDP
 * buffer, bitmap and sprite. Unlike a resolution switch (workspace.c's
 * rebuild), this keeps each window's rectangle, maximize state, the pointer
 * position and typing focus: the same desktop in the same mode. The old
 * save-unders are not plotted; the video change starts with no layers. */
#include "gb.h"
#include "agon_display.h"
#include "bar.h"
#include "effects.h"
#include "storage.h"
#include "workspace.h"
static __at(0x17e6) u8 slot;
extern u8 pending_key;
extern void activate(u8), bind(u8), store_active(void), message(u8), paint(void);
extern void ws_fetch(u8), ws_footer(void), layer_open(const u8 *);
extern u8 ag_bar_owner, ag_typing;

void session_rebuild(void)
{
    unsigned *pointer=*(unsigned **)0x0018;      /* AG_POINTER_PX: x, then y */
    unsigned x=pointer[0], y=pointer[1];
    u8 i, owner=ag_bar_owner, typing=ag_typing;
    store_active();
    ag_close(0);    /* every file: the child's, and handles guests reopen on 250 */
    ag_ybase=0;
    /* Mode, logo, pointer image, Files' caches, no layers, theme, desktop
     * and top bar, as after a resolution switch. The logo borrows 4000h. */
    ((void (*)(void))0x001b)();
    ws_fetch(slot);
    ag_bar_owner=owner; ag_typing=typing;
    pointer[0]=x; pointer[1]=y;
    ((void (*)(void))0x0015)();                  /* pointer_plot */
    bind(slot);
    for(i=0;i<count;++i) {
        activate(order[i]);
        pending_key=250; message(GB_MSG_FRAME);  /* its VDP objects are gone */
        layer_open(&guests[slot].desc->min_w); paint();
    }
    FX.repaint=0; ws_footer(); ag_bar();
}
