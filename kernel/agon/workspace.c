/* A guest always executes at 4000h. Only switch its backing page between
 * callbacks: neither a C stack frame nor a MOS call is ever suspended. */
#include "gb.h"
#include "agon_display.h"
#include "bar.h"
#include "effects.h"
#include <string.h>
#include "storage.h"
#include "workspace.h"
static __at(0x1448) volatile Rect live;
static __at(0x17ef) volatile u8 mode;
static __at(0x17e3) volatile u8 requested_vga;
static __at(0x17e4) const char *const *titleptr;
static __at(0x17e6) u8 slot;
static __at(0x17fd) const char *docpath;
static __at(0x1350) u8 used;
extern u8 ag_load(const char *), ws_input(void), layer_click(void);
extern void ws_entry(void), ws_chrome(void), ws_footer(void), ws_error(void);
extern void ws_store(u8), ws_fetch(u8), layer_open(const u8 *), layer_close(void);
extern char *ws_target(const char *), *ws_document(const char *);
extern void ag_doc_reset(void);
extern void ag_worker_stop(void);
extern void ag_maximize_reset(void);
extern u8 ag_text_ok(const char *);
extern void sys_saver_file(const char *);
extern void sys_open(u8);
Guest guests[MAX_GUESTS];
u8 order[MAX_GUESTS], count;
/* The session test build's resume (session_resume.c) reuses these; the
 * shipping build keeps them private, and its code is unchanged. */
#ifdef AGON_SESSION_TEST
#define WS_SHARED
#else
#define WS_SHARED static
#endif
WS_SHARED u8 dirty, closing, pending_key, want;
/* Bits 0-2: that Files window's folder changed, so it relists (252).
 * Bits 4-6: Files copied or deleted elsewhere: it only retitles (251). */
static u8 refresh;
/* Free space, read once after a change for every Files title (gbagon.h). */
static __at(0x1d40) struct { u8 known; unsigned kib; } ag_free;
static const char *launch;
u8 ag_modal;
u8 ag_bar_owner, ag_typing;

/* Copy GB_MENU records rather than retaining pointers into a switchable page.
 * The Agon Files descriptor at f000 occupies only its first 12 bytes. */
static __at(0xf010) u8 menus[MAX_GUESTS][1+4*9];
static u8 bar_pending;
void ws_menu(const u8 *def)
{
    u8 *dst=menus[slot];
    if(def && *def<=4) memcpy(dst,def,1+*def*9);
    else *dst=0;
    bar_pending=1;
}

/* Draw and hit-test the same extents; fixed-width labels need not end in NUL. */
static u8 titles(u8 hit)
{
    const u8 *p=menus[slot];
    u8 n=*p++,x,len;
    char label[9];
    while(n--) {
        x=*p++; memcpy(label,p,8); p+=8; label[8]=0; len=strlen(label);
        if(x<8 || x+(len*6+3)/4>54) continue;
        if(hit==255) gb_textbw(x,0,label);
        else if(hit>=x && hit<x+(len*6+3)/4) return 1;
    }
    return 0;
}
void ag_bar(void)
{
    u8 base=ag_ybase;
    ag_ybase=0; gb_fill(8,0,46,8,1);
    if(ag_bar_owner==BAR_GUEST) titles(255);
    else if(ag_bar_owner==BAR_CLOCK) gb_textbw(10,0,"Options");
    else if(ag_bar_owner==BAR_SYSTEM) gb_textbw(10,0,"System");
    ag_ybase=base; bar_pending=0;
}
void ag_focus(u8 owner)
{
    if(owner!=ag_bar_owner) { ag_bar_owner=owner; ag_typing=0; ag_bar(); }
}

char *ag_name(void) { return guests[slot].raw; }
void ag_setname(const char *name) { memcpy(ag_name(),name,11); }
char *ag_path(void) { return guests[slot].path; }
void ws_new_files(void) { want=5; }
u8 ws_path_busy(const char *path)
{
    u8 i;
    for(i=0;i<count;i++)
        if(ag_within(guests[order[i]].path,path)) return 1;
    return 0;
}
/* Files windows showing dir relist (every one for a null dir: System >
 * Refresh Media). After Files' own copy or delete the
 * others retitle, without reading their folders. Free space is read once,
 * and only when a Files title will be redrawn. */
static void changed(const char *dir,u8 others)
{
    u8 i, id, any=0;
    for(i=0;i<count;i++) {
        id=order[i];
        if(guests[id].kind!=1) continue;
        if(!dir || !strcmp(guests[id].path,dir)) refresh|=1<<id;
        else if(others) refresh|=16<<id;
        else continue;
        any=1;
    }
    if(any) ag_free.known=gb_fs_free_kib(&ag_free.kib);
}
void ws_path_changed(const char *dir) { changed(dir,0); }
void ws_files_changed(const char *dir) { changed(dir,1); }
void ws_dir_changed(void) { ws_path_changed(ag_path()); }
void ws_damage(void) { dirty=1; }
void ws_close(void) { closing=1; }
u8 ws_key(void) { u8 k=pending_key; pending_key=0; return k; }
/* Notepad and Shell type; they take the keyboard only from a click (#534). */
static u8 editor(void) { return mode==3 || mode==10; }

/* A new top window: its footer and menus, without the keyboard. */
static void top_bar(void)
{
    ws_footer(); ag_bar_owner=BAR_GUEST; ag_typing=0; ag_bar();
}

WS_SHARED void bind(u8 id)
{
    slot=id; live=guests[id].rect; mode=guests[id].kind; ag_ybase=guests[id].base; ag_hhi=guests[id].hhi;
    docpath=guests[id].path;
    if (guests[id].desc) titleptr=&guests[id].desc->title;
}

WS_SHARED void store_active(void)
{
    guests[slot].rect=live; guests[slot].base=ag_ybase; guests[slot].hhi=ag_hhi; ws_store(slot);
}

WS_SHARED void activate(u8 id)
{
    if (slot==id) return;
    if (slot!=NONE) store_active();
    ws_fetch(id);
    bind(id);
}

void ws_register(const gb_mwin_t *d)
{
    ag_doc_reset(); ag_maximize_reset();
    menus[slot][0]=0; bar_pending=1;
    guests[slot].desc=d; titleptr=&d->title;
    memcpy((void *)&live,d,sizeof live);
    if(mode==1 && count>0 && slot) { live.x+=slot*3; live.y+=slot*8; }
    layer_open(&d->min_w);
    dirty=1;
}

WS_SHARED void message(u8 type)
{
    gb_msg.type=type;
    guests[slot].desc->proc();
}

WS_SHARED void paint(void)
{
    u8 bit=1<<slot;
    dirty=0;
    if(refresh & (bit|bit<<4)) {
        pending_key=refresh & bit ? 252 : 251;  /* relist (retaining scroll) or retitle */
        refresh&=~(bit|bit<<4);
        message(GB_MSG_FRAME);
    }
    ws_chrome();
    message(GB_MSG_DRAW);
}

void ws_request_app(const char *name)
{
    want=!memcmp(name+8,"SAV",3)?8:1;
    launch=ws_target(name);
}

void ws_request_doc(const char *name)
{
    /* ws_document accepts only the pairs in files.c's doc_types, so the first
     * letter names the app; PICVIEW is the rest. */
    u8 c=*name;
    launch=ws_document(name);
    want=c=='N' ? 3 : c=='V' ? 6 : c=='I' ? 11 : c=='B' ? 7 : 2;
}

static void open_requested(void)
{
    u8 id, old=slot, kind, expected=want;
    const char *app=expected==5 ? "/GBENCH/FILEMGR.APP" : expected==3 ? "/GBENCH/NOTEPAD.APP" :
                    expected==2 ? "/GBENCH/PICVIEW.APP" : expected==6 ? "/GBENCH/VIEWER.APP" :
                    expected==11 ? "/GBENCH/ICONED.APP" : expected==7 ? "/GBENCH/BROWSER.APP" :
                    launch;
    want=0;
    if(expected==8) { if(launch) sys_saver_file(launch); else ws_error(); return; }
    if (count>=MAX_GUESTS) { gb_textbw(1,232,"Close a window first (3 open)"); return; }
    if ((expected!=5 && !launch) || (expected==3 && !ag_text_ok(launch))) { ws_error(); return; }
    for (id=0;guests[id].desc;id++) ;
    if (expected==5) { strcpy(guests[id].path,"/"); memset(guests[id].raw,' ',11); }
    else if (expected!=1) {
        strcpy(guests[id].path,launch);
        memcpy(guests[id].raw,(const void *)0xf001,11); /* stable selected 8.3 name */
    } else {
        guests[id].path[0]=0;
        memset(guests[id].raw,' ',11);
    }
    if(count) store_active();
    kind=ag_load(app);
    /* 255: not in AGON.CAT (another target's build, cut short or changed) */
    if ((kind>7 && kind<10) || kind>11 || (expected!=1 && kind!=(expected==5?1:expected)) ||
        (expected==1 && kind==2)) { if(count) ws_fetch(old); ws_error(); return; }
    guests[id].kind=kind; guests[id].base=guests[id].hhi=0;
    if(kind==1) strcpy(guests[id].path,"/");
    bind(id);
    ws_entry();
    if (!guests[id].desc) { slot=NONE; if(count) activate(old); ws_error(); return; }
    order[count++]=id; used=count;
    if(kind!=1) ++FX.video_blockers;
    top_bar();
}

/* Remove and recreate only the layers whose stacking order changes.
 * The underlying desktop and the unaffected lower windows stay in the VDP. */
static void raise_at(u8 at)
{
    u8 i, id=order[at];
    for (i=count;i>at;) {
        activate(order[--i]);
        layer_close();
    }
    for (i=at;i+1<count;i++) order[i]=order[i+1];
    order[count-1]=id;
    for (i=at;i<count;i++) {
        activate(order[i]);
        layer_open(&guests[slot].desc->min_w);
        paint();
    }
    top_bar();
}

/* Old-mode save-unders cannot survive a mode switch. Keep the guest pages
 * intact and take new backgrounds in stacking order after the desktop is up. */
static void rebuild(u8 switching)
{
    u8 i,max_x,max_y,owner=ag_bar_owner;
    for(i=count;i;) { activate(order[--i]); layer_close(); }
    store_active();
    ag_ybase=0;
    if(switching) {
        ((void (*)(void))0x001b)();
        ws_fetch(slot);  /* read_logo borrowed this page, even on failure */
        ag_bar_owner=owner;
    } else ((void (*)(void))0x0012)();
    bind(slot);
    for(i=0;i<count;++i) {
        activate(order[i]);
        if(switching) {
            ag_maximize_reset();
            if(!ag_vga) {
                if(live.w>79) live.w=79;
                if(ag_hhi || live.h>223) live.h=223;
                max_x=79-live.w; max_y=231-live.h;
                if(live.x>max_x) live.x=max_x;
                if(AG_PHYS_Y(live.y)>max_y) live.y=max_y;
                else live.y+=ag_ybase;
                ag_hhi=ag_ybase=0;
            }
            pending_key=250; message(GB_MSG_FRAME); /* discard old-mode VDP icons, not the listing */
        }
        layer_open(&guests[slot].desc->min_w); paint();
    }
    FX.repaint=0; ws_footer(); ag_bar();
}

void ws_run(void)
{
    static const u8 net_clear[3]={0xfc,0xf3,0xcf};
    u8 k, i, hit, x;
    memset(guests,0,sizeof guests);
    dirty=closing=want=pending_key=ag_modal=refresh=0;
    if (mode & 128) { /* Launch from the bare desktop through Files' loader. */
        want=mode & 127; launch=DESK_PATH;
        used=count=FX.video_blockers=0;
        open_requested();
    } else {
        order[0]=0; slot=0; used=count=1; ag_bar_owner=BAR_GUEST;
        guests[0].kind=mode; memset(guests[0].raw,' ',11);
        if(mode==1) strcpy(guests[0].path,"/");
        bind(0);
        ws_footer(); ws_entry();
        if (!guests[0].desc) { used=0; ag_focus(BAR_SYSTEM); return; }
        FX.video_blockers=mode!=1;
    }
    while (count) {
        if(!FX.video_blockers && requested_vga!=ag_vga) rebuild(1);
        else if(FX.repaint==2) rebuild(0);
        if (closing) {
            if(mode!=1) --FX.video_blockers;
            ag_worker_stop();
            FX.network_cached &= net_clear[slot];
            if (FX.network_owner==slot) FX.network_owner=255;
            closing=dirty=pending_key=0;
            layer_close(); guests[slot].desc=0; slot=NONE; used=--count;
            if (!count) break;
            activate(order[count-1]); top_bar();
            continue;
        }
        if (want) { open_requested(); continue; }
        if (refresh) {
            /* Rebuild from the lowest changed layer, keeping snapshots of
             * all higher windows consistent without repainting the desktop. */
            u8 first=0;
            while(first<count && !(refresh & (17<<order[first]))) first++;
            for(i=count;i>first+1;) { activate(order[--i]); layer_close(); }
            activate(order[first]); paint();
            for(i=first+1;i<count;i++) {
                activate(order[i]); layer_open(&guests[slot].desc->min_w); paint();
            }
            continue;
        }
        if (dirty) { paint(); continue; }
        if (bar_pending) ag_bar();
        k=ws_input();
        if (k==23 && count>1) { raise_at(0); continue; } /* Ctrl-W cycles windows */
        if (k==' ') {
            x=gb_mx();
            if (ag_mouse_y<8) {
                if(ag_bar_owner==BAR_GUEST && titles(x)) { gb_msg.p0=x; message(GB_MSG_MENU); message(GB_MSG_FRAME); }
                else ag_focus(BAR_SYSTEM);
                continue;
            }
            if (x<live.x || x>=live.x+live.w || ag_mouse_y<AG_PHYS_Y(live.y) || ag_mouse_y>=AG_PHYS_Y(live.y)+AG_HEIGHT16(live.h)) {
                for (i=count-1;i;--i) {
                    const Guest *g=&guests[order[i-1]];
                    const Rect *r=&g->rect;
                    unsigned ry=g->base+r->y;
                    if (x>=r->x && x<r->x+r->w && ag_mouse_y>=ry && ag_mouse_y<ry+r->h+((unsigned)g->hhi<<8)) {
                        raise_at(i-1); break;
                    }
                }
                /* Raising an editor by a click in its text takes the keyboard too. */
                if(i) ag_typing=editor() && ag_mouse_y>=AG_PHYS_Y(live.y)+14;
                else {
                    ag_focus(BAR_SYSTEM);
                    hit=effects(FX_PRESS);
                    if(hit==DESK_CLOCK) sys_open('T');
                    else if(hit==DESK_CHANGED) FX.repaint=2;
                    else if(hit) { want=hit; launch=DESK_PATH; }
                }
                continue;
            }
            ag_focus(BAR_GUEST);
            hit=layer_click();
            /* A click in the text takes the keyboard; its title bar and
             * menus keep it. Elsewhere, ag_focus or raise_at give it back. */
            if (hit==1) { ag_typing=editor(); message(GB_MSG_CLICK); }
            else if (hit==2) message(GB_MSG_CLOSE);
            else if (hit==4) dirty=1;
        } else if (ag_bar_owner!=BAR_GUEST && k!=253) continue;
        else if (k==27) { if(ag_typing) ag_typing=0; else message(GB_MSG_CLOSE); } /* Esc stops typing first */
        else {
            if(editor() && !ag_typing) k=253;   /* not typing: no keys, only ticks */
            pending_key=k==253 ? 0 : k==254 ? ' ' : k; message(GB_MSG_FRAME);
        }
    }
    mode=ag_ybase=ag_hhi=0; ag_focus(BAR_SYSTEM);
}
