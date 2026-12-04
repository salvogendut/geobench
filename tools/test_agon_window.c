/* The hardware queues plots by bitmap pointer; accepting the VDU bytes
 * does not mean that the bitmap can already be freed or replaced.
 *
 * The mock also models the pointer as the VDP on the board handles it:
 * 23,27,12 and 11 change the sprite's visible flag as soon as they are read,
 * while refreshes, screen grabs and bitmap plots wait in a queue for the next
 * frame. A pixel query (win_sync) waits for that queue. Fab runs each queued
 * command immediately instead, so every check runs in both modes. */
#include <assert.h>
#include <stdio.h>
#define GB_AGON
#define __at(addr)
#include "../kernel/agon/window.c"
#include "../kernel/agon/maximize.c"
#define AG_MAXIMIZE ag_maximize
#include "../kernel/agon/gesture.c"

enum { REFRESH, GRAB, PLOT };
static struct { u8 op, id; } queue[64];
static u8 queued, deferred;
static u8 pending[8], allocated[8], current, selected;
/* visible: the sprite flag; drawn: the pointer is in the frame buffer.
 * pointer[id]: that save-under holds a copy of the pointer. */
static u8 visible = 1, drawn = 1, pointer[8], ghosts;
static u8 timeout;
static unsigned sends;

static void execute(void)
{
    u8 i;
    for (i=0;i<queued;i++) {
        u8 id=queue[i].id;
        switch (queue[i].op) {
        case REFRESH: drawn=visible; break;
        case GRAB:    pointer[id]=drawn; break;
        case PLOT:    ghosts+=pointer[id]; pending[id]=0; break;
        }
    }
    queued=0;
}

static void submit(u8 op, u8 id)
{
    assert(queued < sizeof queue/sizeof *queue);
    queue[queued].op=op; queue[queued++].id=id;
    if (op==PLOT) pending[id]=1;
    if (!deferred) execute();
}

void win_send(const void *packet, unsigned len)
{
    const u8 *p = packet, *end = p+len;
    ++sends;
    while (p < end) {
        if (p[0] == 18) { p += 3; continue; }       /* GCOL: drag outline */
        if (p[0] == 25) { p += 6; continue; }       /* PLOT: grab corners, outline */
        assert(p[0] == 23 && p+3 <= end);
        if (p[1] == 27 && (p[2] == 11 || p[2] == 12)) {
            visible = p[2] == 11; p += 3;
        } else if (p[1] == 27 && p[2] == 15) {
            submit(REFRESH,0); p += 3;
        } else if (p[1] == 27 && p[2] == 0x21) {     /* grab into 0x46xx */
            assert(p+7 <= end && p[4] == 0x46 && !p[5] && !p[6]);
            current = p[3];
            assert(current && current < sizeof allocated && !pending[current]);
            allocated[current] = 1;
            submit(GRAB,current); p += 7;
        } else if (p[1] == 27 && p[2] == 0x20) {     /* select 0x46xx */
            assert(p+5 <= end && p[4] == 0x46);
            selected = p[3]; p += 5;
        } else if (p[1] == 27 && p[2] == 3) {        /* plot the selected bitmap */
            assert(p+7 <= end && allocated[selected]);
            submit(PLOT,selected); p += 7;
        } else {                                     /* free a save-under */
            assert(p+6 <= end && p[1] == 0 && p[2] == 0xa0 && p[4] == 0x46 && p[5] == 2);
            assert(!pending[p[3]]);
            allocated[p[3]] = 0; p += 6;
        }
    }
}

u8 win_sync(void)
{
    if (timeout) return 255;
    execute();
    return 0;
}

static u8 dest_x;
static unsigned dest_y;
u8 win_poll(void) { gesture_x=dest_x; ag_mouse_y=dest_y; return 0; }

static void run(u8 defer)
{
    const u8 min[] = {10,20};
    deferred = defer; timeout = 0; ghosts = 0; queued = 0; visible = drawn = 1;
    memset(allocated,0,sizeof allocated); memset(pointer,0,sizeof pointer);
    memset(pending,0,sizeof pending);
    ag_vga = mode = 0;
    win_init();
    live = (Rect){0,8,27,38};
    /* The deepest stack: three guests; Settings, Clock and Set time; then the
     * System menu. Built with -fsanitize=bounds, a short layer table traps. */
    for (unsigned i=1;i<=7;i++) { win_open(min); assert(current==i); }
    for (unsigned i=7;i;i--) { win_close(); assert(!allocated[i]); }
    win_open(min);
    win_close();                  /* dismiss System directly */
    assert(!allocated[1]);
    win_open(min);
    live = (Rect){24,20,28,122};
    win_open(min);                /* nested accessory */
    gesture_x=live.x+2; dest_x=gesture_x+1; dest_y=ag_mouse_y=live.y+2;
    assert(win_click()==4 && live.x==25); /* move and recapture the same ID */
    win_close();
    assert(allocated[1] && !allocated[2]);
    ag_vga=mode=1;
    live=(Rect){0,8,70,200};
    dest_x=gesture_x=60; dest_y=ag_mouse_y=12;
    assert(win_click()==0); /* the former View hitbox is ordinary titlebar */
    gesture_x=64;
    assert(win_click()==4 && live.w==159 && AG_HEIGHT16(live.h)==463);
    gesture_x=153;
    assert(win_click()==4 && live.w==70 && live.h==200);
    gesture_x=69; ag_mouse_y=207; dest_x=159; dest_y=479;
    assert(win_click()==4 && live.w==159 && AG_HEIGHT16(live.h)==463);
    gesture_x=158; ag_mouse_y=470; dest_x=39; dest_y=107;
    assert(win_click()==4 && live.w==40 && live.h==100 && !ag_hhi);
    /* The Viewer sizes its window to a picture (#512): a 640x480 window
     * taller than 255 lines keeps its 16-bit height and physical top. */
    {
        AgBox fit={9,67,17,333}, bad[]={{9,9,17,100},{9,67,7,100},{100,60,17,100},{9,67,140,333},
                                       {9,67,0xff00,0x200},{9,67,8,0xfff8}}; /* y+h wraps at 16 bits */
        u8 i;
        for (i=0;i<sizeof bad/sizeof *bad;i++) {   /* below min, bar, right, footer */
            sends=0;
            assert(!win_place(&bad[i]) && !sends && live.w==40);
        }
        assert(win_place(&fit) && current==1);
        assert(live.x==9 && live.w==67 && AG_PHYS_Y(live.y)==17 && AG_HEIGHT16(live.h)==333);
        ag_vga=0;                                   /* 320x240: the whole workspace */
        fit=(AgBox){0,79,8,223};
        assert(win_place(&fit) && AG_PHYS_Y(live.y)==8 && AG_HEIGHT16(live.h)==223 && !ag_hhi);
        fit.x=1; assert(!win_place(&fit));
        ag_vga=1;
    }
    /* A new window in a slot gets no restore box from the slot's previous
     * window: maximize one, close it, then open a window that is already
     * full-size (a fitted Viewer) and use its maximize gadget. */
    {
        const u8 doc[]={30,72};
        AgBox full={0,79,8,223};
        u8 old_mode=mode;
        ag_vga=0; mode=6;
        win_open(doc); ag_maximize_reset();
        assert(win_place(&(AgBox){9,30,17,72}));
        gesture_x=9+30-6; ag_mouse_y=17+2;        /* the maximize gadget */
        assert(win_click()==4 && !live.x && live.w==79 && AG_HEIGHT16(live.h)==223);
        win_close();
        win_open(doc); ag_maximize_reset();     /* what ws_register does */
        assert(win_place(&full));
        gesture_x=79-6; ag_mouse_y=8+2;
        assert(win_click()==4);
        assert(!live.x && live.w==79 && AG_PHYS_Y(live.y)==8 && AG_HEIGHT16(live.h)==223);
        win_close();
        mode=old_mode; ag_vga=1;
    }
    /* Every save-under was grabbed with the pointer off screen, and the
     * pointer is back on once the queue has run. */
    win_sync();
    assert(!ghosts && visible && drawn);
    for (unsigned i=1;i<sizeof pointer;i++) assert(!pointer[i]);
    timeout=1;
    win_close();
    assert(allocated[1]);         /* don't free a potentially live bitmap */
}

int main(void)
{
    run(0);                       /* Fab: each queued command runs at once */
    run(1);                       /* board: the queue runs at the next frame */
    puts("Agon windows: pointer-free save-unders, placement, fresh restore boxes, delayed VDP plots on dismiss, move and timeout OK");
    return 0;
}
