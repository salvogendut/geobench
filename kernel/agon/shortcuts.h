/* DESKFX owns all the desktop icons. Keep hit testing and rendering in
   physical coordinates, independent of the current guest's viewport. */
#include "geometry.h"
#include "icon_drag.h"
#include "gbap.h"
#include "gbagon.h"
#define DESK_LINKS 6
#define DESK_N (3 + DESK_LINKS)
#define PRESS_TIME (*(volatile unsigned long *)0x17f4)

typedef struct { u8 x; unsigned y; } Position;
typedef struct { char raw[11], path[96]; } Shortcut;
static struct {
    char magic[4];
    Position pos[2][DESK_N];
    Shortcut link[DESK_LINKS];
    u8 checksum;
} desk;
static const char desk_file[]="/GBENCH/GBLINKS.DAT";
static u8 last_icon;
static unsigned long last_press;
static u8 art[DESK_LINKS], art_pens[4];
static const u8 art_colours[]={0,0,0,0,GB_AGON_PEN16_RGBA};
/* Files uses themed slots for these names, even without a GBAP header. */
static const char named_art[]="CLOCK   \1DESKTOP \13FILEMGR \14DISKUTIL\0CALC    \24";
#define POS desk.pos[ag_vga]
#define LINK(i) desk.link[(i)-3]

/* Dedicated 4b20..4b25 VDP buffers survive guest launches and window moves.
   Read the preamble once per shortcut/palette, not on every desktop repaint. */
static void desk_art(u8 i)
{
    unsigned got,off,colour;
    u8 y,x,b,codec=1,id=32+i;
    art[i]=1;
    if(memcmp(desk.link[i].raw+8,"APP",3)) return;
    for(x=0;x<5;x++) if(!memcmp(desk.link[i].raw,named_art+x*9,8)) {
        art[i]=named_art[x*9+8]+3; return;
    }
    got=load(desk.link[i].path,sizeof buf);
    off=gbap_bitmap(buf,got,0);
    if(!off) return;
    colour=gbap_bitmap(buf,got,1);
    if(colour && gbap_codec(buf,1)==7) { off=colour; codec=7; }
    clear(id);
    for(y=0;y<32;y++) {
        for(x=0;x<32;x++) {
            b=buf[off+(unsigned)y*(codec==7?16:8)+x/(codec==7?2:4)];
            b=codec==7 ? ((x&1)?b&15:b>>4) : pen(b,x);
            tile[x]=b<4?AG_RGBA[b]:art_colours[b];
        }
        append(id,tile,32);
    }
    define(id,32,32);
    art[i]=2;
}

static u8 association(const char *raw)
{
    const char *e=raw+8;
    if(!memcmp(e,"APP",3)) return 1;
    if(!memcmp(e,"TXT",3)) return 3;
    if(!memcmp(e,"PIC",3)) return 6;
    if(!memcmp(e,"SPR",3) || !memcmp(e,"IST",3)) return 11;
    return 0;
}

static u8 desk_check(const u8 *bytes)
{
    unsigned n=sizeof desk-1;
    u8 sum=0;
    while(n--) sum+=*bytes++;
    return sum;
}

static void desk_load(void)
{
    u8 i;
    if(load(desk_file,sizeof desk+1)!=sizeof desk || memcmp(buf,"AGL1",4) ||
       buf[sizeof desk-1]!=desk_check(buf)) return;
    memcpy(&desk,buf,sizeof desk);
    for(i=3;i<DESK_N;i++) {
        Shortcut *s=&LINK(i);
        if(s->path[0]!='/' || s->path[sizeof s->path-1] || !association(s->raw))
            s->path[0]=0;
    }
}

static u8 desk_save(void)
{
    unsigned n;
    last_icon=0;
    memcpy(desk.magic,"AGL1",4);
    desk.checksum=desk_check((const u8 *)&desk);
    handle=create(desk_file);
    if(!handle) return 0;
    n=write_file(&desk,sizeof desk);
    close_file();
    return n==sizeof desk;
}

static void position(Position *p,int x,int y)
{
    int right=ag_vga?148:68, bottom=ag_vga?428:188;
    p->x=x<0?0:x>right?right:x;
    p->y=y<8?8:y>bottom?bottom:y;
}

static void desk_draw(void)
{
    static const char *const names[]={"SD:","Clock","Trash"};
    static const u8 slots[]={13,1,2};
    u8 i,n,slot,base=ag_ybase;
    const char *caption;
    if(memcmp(art_pens,AG_RGBA,4)) {
        memcpy(art_pens,AG_RGBA,4);
        memset(art,0,sizeof art);
    }
    for(i=0;i<DESK_N;i++) {
        Position *p=&POS[i];
        if(i<3) {
            caption=names[i]; slot=slots[i];
            if(!p->y) position(p,i?148:2,i==2?428:16);
        } else {
            Shortcut *s=&LINK(i);
            if(!s->path[0]) continue;
            if(!art[i-3]) desk_art(i-3);
            if(!p->y) {
                Position *other=&desk.pos[!ag_vga][i];
                if(ag_vga) position(p,other->x*2,other->y*2);
                else position(p,other->x/2,other->y/2);
            }
            for(n=0;n<8 && s->raw[n]!=' ';n++) buf[n]=s->raw[n];
            buf[n]=0; caption=(char *)buf;
            slot=association(s->raw);
            slot=slot==1?9:slot==3?7:slot==6?6:5;
            if(art[i-3]>2) slot=art[i-3]-3;
        }
        position(p,p->x,p->y);
        ag_ybase=p->y>210?210:0;
        if(i>=3 && art[i-3]==2) plot(32+i-3,(unsigned)p->x*4,p->y);
        else gb_icon(slot,p->x,p->y-ag_ybase);
        gb_text(p->x+(i==0?2:0),p->y-ag_ybase+34,caption);
    }
    ag_ybase=base;
}

static u8 desk_hit(void)
{
    u8 i,x=gb_mx();
    for(i=0;i<DESK_N;i++) {
        Position *p=&POS[i];
        if(i>=3 && !LINK(i).path[0]) continue;
        if(x>=p->x && x<p->x+(i<3?8:12) &&
           (unsigned)(ag_mouse_y-p->y)<42) return i;
    }
    return 255;
}

static u8 desk_target(void)
{
    u8 hit=desk_hit();
    if(hit==2) return 1;
    if(hit==255 && ag_mouse_y>=8 && ag_mouse_y<(ag_vga?472:232)) return 2;
    return 0;
}

/* The resident Files drop handler has already resolved and stat'ed this
   absolute path. Never retain a pointer into that guest. */
static u8 desk_pin(void)
{
    u8 i,id=255;
    if(!association(DESK_RAW) || strlen(DESK_PATH)>=sizeof LINK(3).path) return 1;
    for(i=3;i<DESK_N;i++) {
        if(!LINK(i).path[0]) id=i;
        else if(!strcmp(LINK(i).path,DESK_PATH)) { id=i; break; }
    }
    if(id==255) return 1;
    memcpy(LINK(id).raw,DESK_RAW,11);
    strcpy(LINK(id).path,DESK_PATH);
    art[id-3]=0;
    position(&POS[id],gb_mx()-4,ag_mouse_y-16);
    desk.pos[!ag_vga][id].y=0;
    FX.repaint=2;
    return desk_save()?0:2;
}

/* System > Tidy Icons: SD:, Clock and Trash return to where they start, in
 * both resolutions (desk_draw places an icon whose y is 0); shortcuts stay. */
static void desk_tidy(void)
{
    u8 i;
    for(i=0;i<3;i++) desk.pos[0][i].y=desk.pos[1][i].y=0;
    desk_save();
}

static void desk_message(const char *text)
{
    u8 base=ag_ybase;
    ag_ybase=ag_vga?240:0;
    gb_textbw(1,232,text);
    ag_ybase=base;
}

static u8 desk_press(void)
{
    u8 i=desk_hit(),x=gb_mx();
    unsigned y=ag_mouse_y;
    Position *p;
    if(i==255) { last_icon=0; return 0; }
    p=&POS[i];
    if(icon_drag()) {
        Position old=*p;
        u8 remove=i>=3 && desk_hit()==2;
        if(remove) LINK(i).path[0]=0;
        else position(p,gb_mx()-(x-p->x),(int)ag_mouse_y-(int)(y-p->y));
        if(!desk_save()) {
            *p=old;
            if(remove) LINK(i).path[0]='/';
            desk_message("Shortcuts not saved");
            return 0;
        }
        return DESK_CHANGED;
    }
    if(i<3) { last_icon=0; return i==0?5:i==1?DESK_CLOCK:0; }
    if(i==last_icon && PRESS_TIME-last_press<=100) {
        Shortcut *s=&LINK(i);
        last_icon=0;
        if(((u8(*)(void *,const char *))0xa060)(buf,s->path) || (buf[8]&16)) {
            desk_message("Shortcut not found"); return 0;
        }
        strcpy(DESK_PATH,s->path);
        memcpy(DESK_RAW,s->raw,11);
        return association(s->raw);
    }
    last_icon=i;
    last_press=PRESS_TIME;
    return 0;
}
