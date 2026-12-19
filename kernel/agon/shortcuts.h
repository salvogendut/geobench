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
static u8 last_icon;                  /* the icon clicked once, plus 1; 0 for none */
static unsigned long last_press;
static u8 art[DESK_LINKS], art_pens[4];
static const u8 art_colours[]={0,0,0,0,GB_AGON_PEN16_RGBA};
/* Files uses themed slots for these names, even without a GBAP header. */
static const char named_art[]="CLOCK   \1DESKTOP \13FILEMGR \14DISKUTIL\0CALC    \24";
#define POS desk.pos[ag_vga]
/* desk.link[i-3] for icon i. One copy of the multiply by 107 saves page
 * space over SDCC expanding it at every use. A is i; SDCC expects the
 * pointer back in DE. */
static Shortcut *link_of(u8 i) __naked { (void)i;
__asm
    ld hl,#_desk+58-3*107
    ld de,#107
    inc a
09700$:
    dec a
    jr z,09701$
    add hl,de
    jr 09700$
09701$:
    ex de,hl
    ret
__endasm;
}
#define LINK(i) (*link_of(i))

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

/* The types Files opens, as link_handler (lib/gb/gblinks.h) lists them for
 * CPC, MSX2 and PCW, less BASIC, which the Agon lacks. Each gives the open
 * request (1 app, 3 Notepad, 6 Viewer, 7 Browser, 8 saver, 11 ICONED), and
 * want_icon turns that into the DEFAULT.IST slot Files shows the type with. */
static const char assoc_ext[]="APPSAVTXTCFGHTMPICISTSPR";
static const u8 assoc_want[]={1,8,3,3,7,6,11,11};
static const u8 want_icon[12]={5,9,5,7,5,5,6,7,15,5,5,5};

static u8 association(const char *raw)
{
    const char *e=assoc_ext;
    u8 i;
    for(i=0;i<sizeof assoc_want;i++,e+=3) if(!memcmp(raw+8,e,3)) return assoc_want[i];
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

/* Keep an icon on screen: 0 <= x <= 68 (148 at 640x480) and
 * 8 <= y <= 188 (428). Hand-written to save page space; y is on the stack
 * and, as SDCC expects here, removed by the callee. */
static void position(Position *p,int x,int y) __naked { (void)p;(void)x;(void)y;
__asm
    ld a,(_ag_vga)
    or a
    ld bc,#68
    jr z,09601$
    ld c,#148
09601$:
    bit 7,d
    jr z,09602$
    ld e,b                           ; x < 0
    jr 09603$
09602$:
    ld a,d
    or a
    jr nz,09604$
    ld a,c
    cp e
    jr nc,09603$
09604$:
    ld e,c                           ; x > right
09603$:
    ld (hl),e
    inc hl
    pop bc
    pop de                           ; y
    push bc
    ld a,(_ag_vga)
    or a
    ld bc,#188
    jr z,09605$
    ld bc,#428
09605$:
    bit 7,d
    jr nz,09606$
    ld a,d
    or a
    jr nz,09607$
    ld a,e
    cp #8
    jr nc,09607$
09606$:
    ld de,#8                         ; y < 8
    jr 09608$
09607$:
    push hl
    ld h,b
    ld l,c
    or a
    sbc hl,de
    pop hl
    jr nc,09608$
    ld e,c                           ; y > bottom
    ld d,b
09608$:
    ld (hl),e
    inc hl
    ld (hl),d
    ret
__endasm;
}

/* NAME into buf, or NAME.EXT as Files lists it while another shortcut
 * has the same name and a different type (TEST.CFG and TEST.HTM). Returns
 * the column the label may start at, at most, to end on screen: a long
 * label moves left of its icon. Hand-written: SDCC's version took 120
 * bytes, and the clash test in C 148. HL = the 8.3 name. */
static u8 caption83(const char *raw) __naked { (void)raw;
__asm
    ex de,hl                         ; DE = this name
    ld c,#0                          ; C: nonzero to show the type
    ld hl,#_desk+58                  ; desk.link[0]
09710$:
    push hl
    push de
    ld b,#11
09711$:                              ; the first byte that differs decides
    ld a,(de)
    cp (hl)
    jr nz,09712$
    inc hl
    inc de
    djnz 09711$
    jr 09713$                        ; the same 8.3 name: no clash
09712$:
    ld a,b
    cp #4                            ; B 1-3: the same name, another type
    jr nc,09713$
    ld e,b
    ld d,#0
    add hl,de                        ; HL + B = the link's path
    ld a,(hl)
    or c                             ; an empty path: not a shortcut
    ld c,a
09713$:
    pop de
    pop hl
    push de
    ld de,#107                       ; sizeof(Shortcut)
    add hl,de
    pop de
    ld a,l
    cp #<(_desk+58+6*107)            ; past desk.link[5]: no other link has this low byte
    jr nz,09710$
    ex de,hl
    ld de,#_buf
    ld b,#11
09701$:
    ld a,b
    cp #3                            ; before the type
    jr nz,09702$
    ld a,c
    or a
    jr z,09704$                      ; name only
    ld a,#0x2e
    ld (de),a
    inc de
09702$:
    ld a,(hl)
    inc hl
    cp #0x20                         ; padding
    jr z,09703$
    ld (de),a
    inc de
09703$:
    djnz 09701$
    dec de
    ld a,(de)
    cp #0x2e                         ; no type: drop the dot
    jr z,09704$
    inc de
09704$:
    xor a
    ld (de),a
    ld a,e
    sub #<_buf                       ; length, at most 12
    ld b,a
    add a,a
    add a,b
    inc a
    srl a                            ; columns: 1.5 per 6-px character
    ld b,a
    ld a,(_ag_vga)
    or a
    ld a,#80
    jr z,09705$
    ld a,#160
09705$:
    sub b
    ret
__endasm;
}

static void desk_draw(void)
{
    static const char *const names[]={"SD:","Clock","Trash"};
    static const u8 slots[]={13,1,2};
    u8 i,n,lim,slot,base=ag_ybase;
    const char *caption;
    if(memcmp(art_pens,AG_RGBA,4)) {
        memcpy(art_pens,AG_RGBA,4);
        memset(art,0,sizeof art);
    }
    for(i=0;i<DESK_N;i++) {
        Position *p=&POS[i];
        lim=255;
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
            lim=caption83(s->raw); caption=(char *)buf;
            slot=want_icon[association(s->raw)];
            if(art[i-3]>2) slot=art[i-3]-3;
        }
        position(p,p->x,p->y);
        ag_ybase=p->y>210?210:0;
        if(i>=3 && art[i-3]==2) plot(32+i-3,(unsigned)p->x*4,p->y);
        else gb_icon(slot,p->x,p->y-ag_ybase);
        n=p->x+(i==0?2:0);
        gb_text(n>lim?lim:n,p->y-ag_ybase+34,caption);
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

/* System > Tidy Icons, at both resolutions. SD: heads the left column, and
 * Clock and Trash head and end the right one (desk_draw restores an icon whose
 * y is 0). Shortcuts, topmost first, then pack down the column on their side
 * of the screen, 43 px apart at 320x240 and 46 px at 640x480, moving to the
 * other column once theirs is full (5 rows, or 10 at 640x480; Trash has the
 * right column's last). A shortcut not yet placed at one resolution starts
 * from its scaled position at the other, as desk_draw would place it.
 * Hand-written: SDCC's version did not fit the page.
 *
 * Scratch, from the geometry table at 09590$: 0 half width and 1 right column
 * (units of 4 px), 2 rows, 3 first shortcut row, 4 row spacing; then 5 the
 * resolution, 6-7 icons per column, 8-9 the y being scanned, 10-13 each
 * column's next row, 14-15 the links' positions. A scanned link is marked
 * with bit 15 of its y until the scan ends, so it never moves twice. */
u8 desk_tidy_v[16];
static void desk_tidy(void) __naked {
__asm
    xor a
09500$:
    ld (_desk_tidy_v+5),a
    ld hl,#09590$
    or a
    jr z,09501$
    ld hl,#09590$+5
09501$:
    ld de,#_desk_tidy_v
    ld bc,#5
    ldir
    ld hl,#_desk+13                  ; desk.pos[0][3]
    ld de,#_desk+40                  ; desk.pos[1][3]
    ld a,(_desk_tidy_v+5)
    or a
    jr z,09502$
    ex de,hl
09502$:
    ld (_desk_tidy_v+14),hl
    ld b,#6                          ; HL: this resolution, DE: the other
09503$:
    push hl
    push de
    inc hl
    ld a,(hl)
    inc hl
    or (hl)
    jr nz,09506$
    ex de,hl
    ld c,(hl)
    inc hl
    ld a,(hl)
    inc hl
    ld h,(hl)
    ld l,a
    ld a,(_desk_tidy_v+5)
    or a
    jr z,09504$
    add hl,hl
    sla c
    jr 09505$
09504$:
    srl h
    rr l
    srl c
09505$:
    ex de,hl
    ld (hl),d
    dec hl
    ld (hl),e
    dec hl
    ld (hl),c
09506$:
    pop de
    pop hl
    inc hl
    inc hl
    inc hl
    inc de
    inc de
    inc de
    djnz 09503$
    ld a,#1
    ld (_desk_tidy_v+6),a
    ld (_desk_tidy_v+7),a
    ld a,(_desk_tidy_v+3)
    ld l,a
    ld h,#0
    ld (_desk_tidy_v+10),hl
    ld (_desk_tidy_v+12),hl
    ld l,h
    ld (_desk_tidy_v+8),hl
09510$:
    ld hl,(_desk_tidy_v+14)
    ld de,#_desk+69                  ; desk.link[0].path
    ld b,#6
09511$:
    ld a,(de)
    or a
    jr z,09519$
    push hl
    inc hl
    ld a,(_desk_tidy_v+8)
    cp (hl)
    jr nz,09518$
    inc hl
    ld a,(_desk_tidy_v+9)
    cp (hl)
    jr nz,09518$
    pop hl
    push hl
    push de
    push bc
    call 09530$
    pop bc
    pop de
09518$:
    pop hl
09519$:
    inc hl
    inc hl
    inc hl
    push hl
    ld hl,#107
    add hl,de
    ex de,hl
    pop hl
    djnz 09511$
    ld hl,(_desk_tidy_v+8)
    inc hl
    ld (_desk_tidy_v+8),hl
    ld de,#432
    or a
    sbc hl,de
    jr c,09510$
    ld hl,(_desk_tidy_v+14)
    inc hl
    inc hl
    ld b,#6
09520$:
    res 7,(hl)
    inc hl
    inc hl
    inc hl
    djnz 09520$
    ld a,(_desk_tidy_v+5)
    inc a
    cp #2
    jp c,09500$
    xor a
    ld hl,#_desk+5                   ; desk.pos[0][0].y
    ld de,#27
    ld c,#2
09521$:
    push hl
    ld b,#3
09522$:
    ld (hl),a
    inc hl
    ld (hl),a
    inc hl
    inc hl
    djnz 09522$
    pop hl
    add hl,de
    dec c
    jr nz,09521$
    jp _desk_save
09530$:                              ; place the link at HL
    ld a,(hl)
    add a,#4
    push hl
    ld hl,#_desk_tidy_v
    sub (hl)
    ccf
    ld a,#0
    rla                              ; column: 1 = right
    ld e,a
    ld d,#0
    ld hl,#_desk_tidy_v+6
    add hl,de
    ld a,(_desk_tidy_v+2)
    sub e
    dec a
    cp (hl)
    jr nc,09532$                     ; room in this column
    ld a,e
    xor #1
    ld e,a
    ld hl,#_desk_tidy_v+6
    add hl,de
09532$:
    inc (hl)
    ld c,#2
    ld a,e
    or a
    jr z,09533$
    ld a,(_desk_tidy_v+1)
    ld c,a
09533$:
    ld hl,#_desk_tidy_v+10
    add hl,de
    add hl,de
    ld e,(hl)
    inc hl
    ld d,(hl)
    dec hl
    ld a,(_desk_tidy_v+4)
    add a,(hl)
    ld (hl),a
    inc hl
    ld a,(hl)
    adc a,#0
    ld (hl),a
    pop hl
    ld (hl),c
    inc hl
    ld (hl),e
    inc hl
    ld a,d
    or #0x80
    ld (hl),a
    ret
09590$:
    .db 40,68,5,59,43
    .db 80,148,10,62,46
__endasm;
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
    if(i==1 || i==2) { last_icon=0; return i==1?DESK_CLOCK:0; }
    if(i+1==last_icon && PRESS_TIME-last_press<=100) {   /* SD: and shortcuts: a double click */
        Shortcut *s=&LINK(i);
        last_icon=0;
        if(!i) return 5;
        if(((u8(*)(void *,const char *))0xa060)(buf,s->path) || (buf[8]&16)) {
            desk_message("Shortcut not found"); return 0;
        }
        strcpy(DESK_PATH,s->path);
        memcpy(DESK_RAW,s->raw,11);
        return association(s->raw);
    }
    last_icon=i+1;
    last_press=PRESS_TIME;
    return 0;
}
