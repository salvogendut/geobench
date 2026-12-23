/* Agon desktop accessories. They run from resident memory: opening Settings,
 * the clock or a saver never replaces the active guest's code or directory. */
#include "gb.h"
#include "agon_display.h"
#include "prefs.h"
#include "bar.h"
#include "effects.h"
#include <string.h>

typedef unsigned char u8;
typedef struct { u8 x,y,w,h; } Rect;
enum { DESK, SETTINGS, CLOCK, SETTIME, SAVER, ART_PREVIEW };
static __at(0x1448) volatile Rect live;
static __at(0x17ef) volatile u8 guest;
static __at(0x17e8) volatile unsigned now;
static __at(0x17ea) volatile u8 motion;
static __at(0x17e3) volatile u8 requested_vga;
extern void layer_open(const u8 *minimum);
extern u8 layer_click(void);
extern void layer_close(void);
extern void sys_send(const void *, unsigned);
extern u8 sys_rtc(char *);
extern void ws_store(u8), ws_fetch(u8);
extern u8 ag_load(const char *);
extern void agon_clock_draw(u8), agon_clock_tick(u8);
extern u8 saver_screen_save(u8);
extern void saver_screen_restore(void);
extern u8 ag_modal;
extern void ag_notice(const char *), ag_panel(u8,u8,u8,u8), ag_dismiss(void);
extern u8 ag_choose(u8,u8,const char *,u8,const char *), ws_input(void);
extern void ws_path_changed(const char *);
#define GUESTS (*(volatile u8 *)0x1350)

static const unsigned delays[] = {0, 1500, 6000, 12000, 30000};
static const u8 geom[][6] = {
    {0,0,0,0,0,0}, {15,37,50,153,50,153},
    {24,20,28,122,22,96}, {25,60,26,84,26,84}
};
typedef struct { Rect rect; u8 guest, page, base, hhi, owner; } AccessoryParent;
/* Settings and Clock in either order, then Set time over the Clock. */
static AccessoryParent stack[3];
#define prefs FX.saved.basic
#define editing FX.edit.basic
static u8 depth, page, moved, valid_time, animation, first_event, before_saver;
/* Unforced reads, at least 0.8 s apart, that returned the same time. A VDP
 * without an RTC never answers and MOS waits about a second each time: after
 * three, stop asking until Set time succeeds. */
static u8 rtc_stuck;
static unsigned activity, rtc_at, frame_at;
static u8 saver_base;

static u8 digit(char c) { return c >= '0' && c <= '9'; }
static u8 pair(const char *p) { return (p[0]-'0')*10 + p[1]-'0'; }
static void clock_read(u8 force)
{
    char s[41];
    u8 former = gb_min, prev_h = gb_hour, prev_s=gb_sec, was_valid = valid_time, i, n;
    u8 start=(ag_vga?160:80)-13, seconds=prefs.flags&SECONDS,base;
    char *display=0;
    if (!force && (unsigned)(now-rtc_at) < 100) return;
    rtc_at = now;
    if (rtc_stuck>=3) { n=0; goto absent; }
    n = sys_rtc(s);
    if (n >= sizeof(s)) n = sizeof(s)-1;
    valid_time = 0;
    for (i=0; i+8<=n; ++i) {
        char *t = s+i;
        if (!digit(t[0]) || !digit(t[1]) || t[2]!=':' || !digit(t[3]) ||
            !digit(t[4]) || t[5]!=':' || !digit(t[6]) || !digit(t[7])) continue;
        if (pair(t)>23 || pair(t+3)>59 || pair(t+6)>59) continue;
        gb_hour=pair(t); gb_min=pair(t+3); gb_sec=pair(t+6); gb_binmode=1;
        if (!force) rtc_stuck = was_valid && prev_h==gb_hour && former==gb_min && prev_s==gb_sec ?
                                rtc_stuck+1 : 0;
        if (rtc_stuck>=3) break;
        valid_time=1;
        if (force || !was_valid || prev_h!=gb_hour || former!=gb_min || (seconds && prev_s!=gb_sec)) {
            t[seconds?8:5]=0; display=t;
        }
        break;
    }
absent:
    if (!valid_time && (force || was_valid)) display=seconds?"--:--:--":"--:--";
    if(display && page!=SAVER) {
        base=ag_ybase; ag_ybase=0;
        if(force) gb_fill(start,0,13,8,1);
        gb_textbw(seconds?start:start+4,0,display);
        ag_ybase=base;
    }
}

static void overlay(u8 kind)
{
    AccessoryParent *p=&stack[depth++];
    p->rect=live; p->guest=guest; p->page=page; p->owner=ag_bar_owner;
    p->base=ag_ybase; p->hhi=ag_hhi; ag_ybase=ag_hhi=0;
    page=kind;
    memcpy((void *)&live,geom[kind],4);
    guest=kind==CLOCK ? 4 : 0;   /* only Clock is resizable */
    layer_open(geom[kind]+4);
    ag_focus(kind==CLOCK ? BAR_CLOCK : BAR_NONE);
}

static void pop(void)
{
    AccessoryParent *p=&stack[--depth];
    layer_close();
    live=p->rect; guest=p->guest; page=p->page;
    ag_ybase=p->base; ag_hhi=p->hhi;
    ag_focus(p->owner);
    activity=now;
}


static void draw(void)
{
    u8 x=live.x,y=live.y,w=live.w;
    gb_fill(x,y,w,live.h,page==CLOCK ? 0 : 1);
    gb_frame(x,y,w,live.h,2);
    effects(FX_CHROME);
    gb_textrev(x+1,y+3,page==CLOCK ? "Clock" : page==SETTINGS ? "Settings" : "Set time");
    if (page==CLOCK) {
        if (valid_time) agon_clock_draw(prefs.flags & SECONDS);
        else gb_text(x+2,y+24,"No RTC time");
        return;
    }
    effects(page==SETTINGS ? FX_SETTINGS : FX_TIME);
}
static void desktop_art(void) { ((void(*)(void))0x0012)(); }
static u8 current_slot(void) { return GUESTS ? *(u8 *)0x17e6 : 0; }
/* A saver and a fullscreen guest take the whole screen alike. SAVER keeps
 * the bar clock off it; both restore the page and window offset after. */
static u8 take_screen(void)
{
    if (!saver_screen_save(ag_vga)) return 0;
    saver_base=ag_ybase; ag_ybase=0;
    before_saver=page; page=SAVER;
    return 1;
}
static void give_screen(void)
{
    saver_screen_restore();
    ag_ybase=saver_base;
    page=before_saver; activity=now; clock_read(1);
}
static void start_saver(u8 kind,const char *file)
{
    activity=now;
    if (!take_screen()) return;
    FX.current=kind;
    FX.previewing=before_saver==SETTINGS;
    animation=kind!=1;
    /* Some animations build their background in bands over several frames. */
    { unsigned x=ag_vga?639:319, y=ag_vga?479:239;
      u8 black[]={18,0,0,25,4,0,0,0,0,25,101,x,x>>8,y,y>>8};
      sys_send(black,sizeof black); }
    if(animation) {
        if(!file) { effects(FX_SAVER_PATH); file=FX.path; }
        ws_store(current_slot());
        FX.saver_running=1;
        if(ag_load(file)==8) ((void(*)(void))0x4000)();
        else { ws_fetch(current_slot()); FX.saver_running=animation=0; }
    }
    frame_at=now;
}
void sys_saver_file(const char *file) { start_saver(255,file); }

void sys_open(u8 key)
{
    u8 kind=key=='S' ? SETTINGS : CLOCK;
    if (page==SETTIME) pop();       /* another accessory cancels Set time */
    if (key=='V') { start_saver(prefs.saver,0); return; }
    if (depth==2 && page!=kind) pop(); /* requested accessory is underneath */
    if (page==kind) { ag_focus(kind==CLOCK ? BAR_CLOCK : BAR_NONE); return; }
    if (kind==SETTINGS) { FX.edit=FX.saved; FX.network_edit=FX.network_saved; editing.flags=(prefs.flags & SECONDS) | requested_vga<<1; FX.error=FX.tab=0; }
    overlay(kind);
    draw();
}

static void setting(u8 action)
{
    switch(action) {
    case 0: break;
    case 4:
        if(FX.tab && FX.tab!=3) {
            if(!saver_screen_save(ag_vga)) return;
            saver_base=ag_ybase; ag_ybase=0; page=ART_PREVIEW;
            effects(FX_SWAP_ART); desktop_art();
        } else start_saver(editing.saver,0);
        return;
    case 5:
        if (effects(FX_SAVE)) {
            if(memcmp(&FX.saved.motif,&FX.edit.motif,ART_BYTES)) FX.repaint=1;
            FX.saved=FX.edit; FX.network_saved=FX.network_edit; requested_vga=prefs.flags>>1; pop(); clock_read(1);
            return;
        }
        FX.error=1; break;
    default: pop(); return;
    }
    draw();
}

/* Set time sits over the Clock. DESKFX writes the RTC and reads it back. */
static void set_time(u8 action)
{
    if (action==6) { pop(); return; }
    if (action==5 && effects(FX_TIME_SAVE)) { rtc_stuck=0; pop(); clock_read(1); draw(); return; }
    draw();
}

void sys_preferences(u8 initial_vga)
{
    extern void ag_files_init(void);
    ag_files_init();
    memset(&FX,0,sizeof FX); FX.network_owner=255; prefs.flags=initial_vga<<1;
    effects(FX_LOAD); requested_vga=prefs.flags>>1;
}

/* The whole bar: total RAM, menu titles, clock and, if on, Ram Usage. */
static void bar(void)
{
    gb_fill(0,0,ag_vga ? 160 : 80,8,1);
    gb_textbw(1,0,"512K"); /* AgonLight2 CPU RAM, not VDP memory */
    ag_bar(); clock_read(1); effects(FX_RAM_SHOW);
}

void sys_init(void)
{
    depth=page=valid_time=rtc_stuck=0;
    ag_modal=ag_typing=0; first_event=1; activity=now=0; moved=motion=0;
    ag_bar_owner=BAR_SYSTEM; bar();
}

#ifdef AGON_SESSION_TEST
/* Keep the experimental helper out of the nearly full resident CODE area. */
void sys_session_resume(void) __naked
{
    /* Time spent in the child is not idle desktop time. Keep focus intact. */
    __asm
        jp session_resume_body
        .area _DROP
session_resume_body:
        ld a,#1
        ld (_first_event),a
        ld a,(_ag_ybase)
        push af
        xor a
        ld (_ag_ybase),a
        ld hl,#session_video
        ld bc,#5
        xor a
        .db 0x49
        rst 0x18
        ld a,#8
        call 0x000f             ; FX_ASSETS, preserves the active guest
        call _bar
        pop af
        ld (_ag_ybase),a
        ld a,#2
        ld (0x1e4f),a           ; FX.repaint
        ret
session_video:
        .db 17,132,17,7,12     ; restore desktop text colours and clear margins
        .area _CODE
    __endasm;
}
#endif

/* gb_agon_fullscreen (gbagon.h). The guest's loop holds the input as a
 * modal does, which also keeps the saver from starting meanwhile. The flag
 * makes input_wait hand the guest arrow keys and leave the pointer still;
 * its bit 1 (text) makes Space type, as in a focused editor. */
#define FULLSCREEN (*(volatile u8 *)0x1a)   /* input.inc AG_FULLSCREEN */
u8 sys_fullscreen(u8 on)
{
    if(on) {
        if(ag_modal || !take_screen()) return 0;
        ag_modal=2;                 /* idle ticks reach the guest as 253 */
        FULLSCREEN=on|1;
        return 1;
    }
    if(!FULLSCREEN) return 0;
    ag_typing=guest==3;             /* Esc steps out of Notepad's fullscreen still typing */
    ag_modal=FULLSCREEN=0;
    give_screen();
    return 1;
}

u8 sys_text_focus(void)
{
    return ag_modal==3 || (FULLSCREEN&2) || (ag_typing && !ag_modal);
}
u8 sys_probe_visible(void) { return page==DESK && !ag_modal; }

u8 sys_event(u8 key)
{
    u8 motion_now=motion, changed=motion_now!=moved, hit, x, y;
    moved=motion_now;
    if (ag_modal) { activity=now; clock_read(0); return !key && ag_modal==2 ? 253 : key; }
    if (first_event) { first_event=0; activity=rtc_at=now; }
    if (page==ART_PREVIEW) {
        if(key || changed) {
            effects(FX_SWAP_ART); saver_screen_restore();
            ag_ybase=saver_base; page=SETTINGS; activity=now; clock_read(1);
        }
        return 0;
    }
    if (page==SAVER) {
        if (key || changed) {
            if(FX.saver_running) { ws_fetch(current_slot()); FX.saver_running=0; }
            give_screen();
        } else if (animation && (unsigned)(now-frame_at)>=3) {
            clock_read(0); frame_at=now; ((void(*)(void))0x4003)();
        }
        return 0;
    }
    if (key || changed) activity=now;
    else if (prefs.timeout && (unsigned)(now-activity)>=delays[prefs.timeout]) {
        start_saver(prefs.saver,0); return 0;
    }
    clock_read(0);
    if (page==CLOCK && valid_time) agon_clock_tick(prefs.flags & SECONDS);
    if (!key) return page==DESK && ((guest>=3 && guest<=7) || guest>=10) ? 253 : 0;
    x=gb_mx(); y=gb_my();
    if (key==' ' && ag_mouse_y<8) {
        if(x<8 || (ag_bar_owner==BAR_SYSTEM && x>=10 && x<19)) {
            effects(FX_MENU);
            hit=ag_choose(x<8?0:10,8,SYS_LABELS,SYS_ITEMS,SYS_KEYS);
            if(hit<3) {
                if(hit==2) {                    /* Tidy Icons: repaint under what's open */
                    effects(FX_TIDY);
                    if(GUESTS) FX.repaint=2; else if(depth) FX.repaint=1; else desktop_art();
                } else if(hit) ws_path_changed(0); /* Refresh Media: every Files window */
                else effects(FX_RAM);
                return 253;                     /* ws_run relists or rebuilds now, not at the next key */
            } else if(hit<5) sys_open("SV"[hit-3]);
            else if(hit==5) { ag_panel(10,89,60,62); effects(FX_ABOUT); ws_input(); ag_dismiss(); }
            else if(hit==6) {                   /* windows open: Esc would close one */
                if(!GUESTS && !depth) return 27;
                effects(FX_BUSY); ag_notice(DESK_PATH);
            }
        } else if(x>=(ag_vga?160:80)-(prefs.flags&SECONDS?13:9)) sys_open('T');
        else if(ag_bar_owner==BAR_CLOCK && x>=10 && x<21) {
            hit=ag_choose(10,8,"Set time\0Toggle Seconds",2,"ST");
            if(hit==1) {
                prefs.flags^=SECONDS; clock_read(1);
                if (valid_time) agon_clock_tick(prefs.flags & SECONDS);
            } else if(!hit && depth<3) { effects(FX_TIME_OPEN); overlay(SETTIME); draw(); }
        } else if(ag_bar_owner==BAR_GUEST) return key;
        else ag_focus(BAR_SYSTEM);
    } else if (page==DESK) return key;
    else if (key==27 && ag_bar_owner!=BAR_SYSTEM) pop();
    else if (key==' ') {
        if(x<live.x || x>=live.x+live.w || ag_mouse_y<AG_PHYS_Y(live.y) ||
           ag_mouse_y>=AG_PHYS_Y(live.y)+AG_HEIGHT16(live.h)) {
            ag_focus(BAR_SYSTEM); return 0;
        }
        ag_focus(page==CLOCK ? BAR_CLOCK : BAR_NONE);
        hit=layer_click();
        if (hit==2) pop();
        else if (hit==4) draw();
        else if (hit==1 && page==SETTINGS) {
            setting(effects(FX_CLICK));
        }
        else if (hit==1 && page==SETTIME) set_time(effects(FX_TIME_CLICK));
    } else if (page==SETTINGS && ag_bar_owner!=BAR_SYSTEM) {
        if (key==13) setting(5);
        else if (key=='p' || key=='P') setting(4);
    } else if (page==SETTIME && key==13) set_time(5);
    /* Apply after the last accessory closes, without consuming the next key. */
    if(page==DESK && FX.repaint==1) {
        u8 base=ag_ybase; ag_ybase=0;
        effects(FX_ASSETS);
        bar();
        if(!GUESTS) desktop_art();
        ag_ybase=base; FX.repaint=GUESTS?2:0;
        return 253;
    }
    return page==DESK && requested_vga!=ag_vga ? 253 : 0;
}
