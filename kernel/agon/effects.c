/* Page-switched desktop artwork and Settings. No callback into a guest and no
 * event dispatch while this page occupies the execution window. */
#include "gb.h"
#include "agon_display.h"
#include "effects.h"
#include "themes.h"
#include <string.h>
typedef unsigned char u8;
#define COUNT(a) (sizeof(a)/sizeof((a)[0]))
#define X (*(volatile u8 *)0x1448)
#define Y (*(volatile u8 *)0x1449)
#define W (*(volatile u8 *)0x144a)
#define MODE (*(volatile u8 *)0x17ef)
#define A FX.edit
#define B FX.saved
static u8 handle, buf[896], palette[16], tile[64];
/* The widest wallpaper needs 256 input bytes and 640 output pixels. */
#define row (buf+sizeof(buf)-640)
/* title_assets' tiles sit between its .TBR/.GDT loads (57 bytes at most) and
 * the rows it converts them through, so the page needn't hold them as well. */
#define TILES 106
#define tiles (buf+128)
typedef char tiles_fit[(128+TILES<=sizeof(buf)-640 && sizeof(original)==TILES)?1:-1];
static unsigned wallw,wallh;
static const u8 rgba16[]={0xc0,0xc2,0xc8,0xca,0xe0,0xe2,0xe8,0xea,
                          0xd5,0xc3,0xcc,0xcf,0xf0,0xf3,0xfc,0xff};
static const char *const colours[]={"Black","Red","Green","Yellow","Blue","Magenta","Cyan",
    "Silver","Grey","Bright red","Lime","Gold","Bright blue","Pink","Aqua","White"};
static const char *const roles[]={"Window","Face","Ink","Accent"};
static const char *const savers[]={"Squares","Blank","Ant","Cat Clock","Deco","Forest","Fractalic",
    "Helix","Lightning","Mountain","Munch","Pyro","Rorschach","Starfield","Truchet","XMatrix","XRoach"};
static const char *const savfiles[]={"SQUARES","","ANT","CATCLK","DECO","FOREST","FRACTALI",
    "HELIX","LIGHTN","MOUNTAIN","MUNCH","PYRO","RORSCH","STARFLD","TRUCHET","XMATRIX","XROACH"};
static const char *const icons[]={"DEFAULT","REFINED"}, *const cursors[]={"Agon","Pointer","Thin"};
static const char *const fonts[]={"DEFAULT","CLASSIC"};
static const char *const delays[]={"Off","15 seconds","1 minute","2 minutes","5 minutes"};
static const char *const papers[]={"Blue","Black","Green","Cyan","Red","White"};
static const u8 bgbytes[]={0xe0,0xc0,0xc8,0xe8,0xc2,0xff};
static const char *const fields[]={"Title bar","Gadgets","Backdrop","Wallpaper","Icons","Cursor","Paper","Font"};
static const char *const *const choices[]={motifs,gadgets,backs,walls,icons,cursors,papers,fonts};
static const u8 limits[]={COUNT(motifs),COUNT(gadgets),COUNT(backs),COUNT(walls),2,3,COUNT(papers),2};
/* The distributed choices retain stable indices. Discovered art is stored by
 * filename in preferences, not by FAT enumeration order. */
static struct { u8 field; char name[9]; } extra[48];
static u8 nextra, counts[8];
static const char *const exts[]={"TBR","GDT","BDP","PIC","IST","SPR","","FNT"};
extern u8 fx_dopen(void *,const char *),fx_dread(void *,void *),fx_dclose(void *);
static const char *choice(u8 field,u8 index) {
    u8 i;
    if(index<limits[field]) return choices[field][index];
    index-=limits[field];
    for(i=0;i<nextra;i++) if(extra[i].field==field && !index--) return extra[i].name;
    return choices[field][0];
}
static u8 lookup(u8 field,const char *name) {
    u8 i;
    for(i=0;i<counts[field];i++) if(!strcmp(name,choice(field,i))) return i;
    return 255;
}
static void scan_art(u8 pictures) {
    char *s=(char *)buf+256+22;
    u8 i,k,field;
    memset(buf,0,256);
    if(fx_dopen(buf,pictures?"/PICS":"/GBENCH")) return;
    while(nextra<COUNT(extra) && !fx_dread(buf,buf+256) && s[0]) {
        if(buf[256+8]&0x18) continue;
        for(i=0;s[i] && i<13;i++) if(s[i]>='a' && s[i]<='z') s[i]-=32;
        if(i<5 || i>12 || s[i-4]!='.') continue;
        k=i-4;
        for(i=0;i<k;i++) if(s[i]<33 || s[i]>126 || s[i]=='.') break;
        if(i!=k) continue;
        for(field=0;field<8;field++) if(!strcmp(exts[field],s+k+1)) break;
        if(field==8 || field==6 || (field==3)!=pictures) continue;
        s[k]=0;
        if(field==5 && (!strcmp(s,"POINTER") || !strcmp(s,"THINNER"))) continue;
        if(lookup(field,s)!=255) continue;
        extra[nextra].field=field; strcpy(extra[nextra++].name,s); counts[field]++;
    }
    fx_dclose(buf);
}
static const Appearance defaults={{0,3,0},0,0,0,0,0,0,0,0,{4,15,0,9},64,4,15,2,120,0,2,10};
static const char config[]="/GBENCH/AGON.CFG";
#include "agon_pic.h"
#include "fx_keys.h"
static u8 create(const char *p) __naked { (void)p;
__asm
    ld c,#10
    ld a,#10
    .db 0x49
    rst 0x08
    ret
__endasm;
}
static unsigned write_file(const void *p,unsigned n) __naked { (void)p;(void)n;
__asm
    push de
    .db 0x5b,0x11,0,0,0
    pop de
    ld a,(_handle)
    ld c,a
    ld a,#0x1b
    .db 0x49
    rst 0x08
    ret
__endasm;
}
/* Set time: MOS keeps the date. Read the packed RTC system variable after
 * mos_getrtc has asked the VDP for the time, and write all six fields back. */
static u8 rtc_raw[6], rtc[6], hh, mm, time_err;     /* year-1980, month, day, h, m, s */
static void rtc_fetch(void) __naked {
__asm
    ld hl,#_buf                      ; mos_getrtc: refresh sysvar_rtc
    ld a,#0x12
    .db 0x49
    rst 0x08
    .db 0x5b
    push ix
    ld a,#8                          ; mos_sysvars: IXU
    .db 0x49
    rst 0x08
    ld hl,#_rtc_raw
    ld b,#6
09401$:
    .db 0x5b
    ld a,0x1a (ix)                   ; sysvar_rtc
    ld (hl),a
    inc hl
    .db 0x5b
    inc ix
    djnz 09401$
    .db 0x5b
    pop ix
    ret
__endasm;
}
static void rtc_store(const u8 *t) __naked { (void)t;
__asm
    ld a,#0x13                       ; mos_setrtc: HL = 6 bytes
    .db 0x49
    rst 0x08
    ret
__endasm;
}
/* Month 0-3 (0-11 as the VDP sends it), day 4-8, hour 21-25 and minute
 * 26-31 of the first 32 bits; mos_setrtc takes the month as 1-12. */
static u8 rtc_now(u8 *t) {
    const u8 *p=rtc_raw;
    rtc_fetch();
    t[0]=p[5]; t[1]=(p[0]&15)+1; t[2]=(p[0]>>4)|(p[1]&1)<<4;
    t[3]=(p[2]>>5)|(p[3]&3)<<3; t[4]=p[3]>>2; t[5]=p[4];
    return t[1]<=12 && t[2] && t[3]<24 && t[4]<60;
}
static void path(const char *dir,const char *name,const char *ext) {
    strcpy(FX.path,dir); strcat(FX.path,name); strcat(FX.path,ext);
}
static unsigned load(const char *file,unsigned max) {
    unsigned n=0;
    handle=open_read(file);
    if(handle) { n=read_file(buf,max); close_file(); }
    return n;
}
static u8 valid(const Appearance *a) {
    u8 i; const u8 *v=&a->motif;
    for(i=0;i<8;i++) if(v[i]>=counts[i]) return 0;
    for(i=0;i<4;i++) if(a->pens[i]>=16) return 0;
    return a->basic.saver<NSAVERS && a->basic.timeout<5 && a->basic.flags<4 &&
        a->stars>=16 && a->stars<=96 && a->velocity && a->velocity<=8 &&
        a->peaks>=4 && a->peaks<=30 && a->speed && a->speed<=3 && a->hold>=30 &&
        a->hold<=240 && a->kana<=1 && a->rain && a->rain<=3 && a->colour && a->colour<=15;
}
static u8 checksum(u8 n) { u8 sum=0xa5; while(n--) sum^=buf[4+n]; return sum; }
static void read_cfg(void) {
    u8 i,initial=B.basic.flags,n=load(config,sizeof(A)+72+6);
    B=defaults; B.basic.flags=initial;
    FX.network_saved=0;
    if(n==8 && !memcmp(buf,"GBA1",4) && buf[4]<2 && buf[5]<5 && buf[6]<4 && buf[7]==checksum(3))
        memcpy(&B,buf+4,3);
    else if((n==sizeof(A)+5 && !memcmp(buf,"GBA2",4)) ||
            (n==sizeof(A)+72+5 && !memcmp(buf,"GBA3",4)) ||
            (n==sizeof(A)+6 && !memcmp(buf,"GBA4",4)) ||
            (n==sizeof(A)+72+6 && !memcmp(buf,"GBA5",4))) {
        u8 newer=buf[3]>='4';
        if(buf[n-1]==checksum(n-5)) {
            Appearance *a=(Appearance *)(buf+4);
            if(buf[3]=='3' || buf[3]=='5') for(i=0;i<8;i++) {
                char *name=(char *)buf+4+sizeof(A)+9*i;
                name[8]=0;
                if(i!=6 && name[0]) {
                    u8 v=lookup(i,name); (&a->motif)[i]=v==255?0:v;
                }
            }
            if(valid(a) && (!newer || buf[n-2]<=1)) {
                B=*a;
                if(newer) FX.network_saved=buf[n-2];
            }
        }
    }
    A=B; FX.network_edit=FX.network_saved;
}
static u8 save_cfg(void) {
    u8 i,n=sizeof A,named=0;
    if(A.basic.saver<2 && !FX.network_edit && !memcmp(&A.motif,&defaults.motif,sizeof(A)-3)) n=3;
    memcpy(buf,n==3?"GBA1":"GBA2",4); memcpy(buf+4,&A,n);
    for(i=0;i<8;i++) if((&A.motif)[i]>=limits[i]) named=1;
    if(named) {
        buf[3]='3'; memset(buf+4+n,0,72);
        for(i=0;i<8;i++) if((&A.motif)[i]>=limits[i])
            strcpy((char *)buf+4+n+9*i,choice(i,(&A.motif)[i]));
        n+=72;
    }
    /* Keep the original format for the default (PerryNet) backend. */
    if(FX.network_edit) { buf[3]+=2; buf[4+n++]=FX.network_edit; }
    buf[4+n]=checksum(n);
    handle=create(config);
    if(!handle) return 0;
    { unsigned sent=write_file(buf,n+5); close_file(); return sent==n+5; }
}
/* 4bxx is reserved for theme bitmaps; the wallpaper is stored as one VDP
 * block per row, consolidated only after all complete rows are received. */
static void clear(u8 id) { u8 c[]={23,0,0xa0,id,0x4b,2}; send(c,sizeof c); }
static void append(u8 id,const u8 *p,unsigned n) {
    u8 c[]={23,0,0xa0,id,0x4b,0,n,n>>8}; send(c,sizeof c); send(p,n);
    sample_keys();
}
static void define(u8 id,unsigned w,unsigned h) {
    u8 c[]={23,0,0xa0,id,0x4b,14,23,27,0x20,id,0x4b,23,27,0x21,w,w>>8,h,h>>8,1};
    send(c,sizeof c);
}
static void plot(u8 id,unsigned x,unsigned y) {
    u8 p[]={23,27,0x20,id,0x4b,23,27,3,x,x>>8,y,y>>8}; send(p,sizeof p);
}
static u8 pen(u8 b,u8 i) { b<<=(i&3); return (b>>7)|((b>>2)&2); }
static void bitmap(u8 id,const u8 *src,u8 stride,u8 h,unsigned w,u8 backdrop) {
    u8 y; unsigned x;
    clear(id);
    for(y=0;y<h;y++) {
        for(x=0;x<w;x++) { u8 i=x%(stride*4),p=pen(src[y*stride+i/4],i);
            row[x]=(!p && backdrop)?bgbytes[B.paper]:AG_RGBA[p]; }
        append(id,row,w);
    }
    define(id,w,h);
}
static u8 asset(const char *name,const char *ext,unsigned size) {
    path("/GBENCH/",name,ext); return load(FX.path,size+1)==size;
}
static void wallpaper(void) {
    u8 h[14],mode;
    unsigned w,y,height,stride,x,skip,take,start;
    wallw=wallh=0; clear(8);
    if(B.wall<2) return;
    path("/PICS/",choice(3,B.wall),".PIC"); handle=open_read(FX.path);
    if(!handle) return;
    if(read_file(h,14)!=14 || memcmp(h,"GBPC\2",5) || !picture_palette(palette,h+10)) goto done;
    mode=h[5]; w=word(h+6); height=word(h+8);
    if(!w || w>512 || !height || height>512 || (mode!=1 && mode!=6 && mode!=7)) goto done;
    stride=mode==7?(w+1)/2:(w+3)/4;
    /* Centre-crop at native resolution, without covering the system bars. */
    take=ag_vga?640:320; if(take>w) take=w;
    wallh=ag_vga?464:224; if(wallh>height) wallh=height;
    start=(w-take)/2; skip=(height-wallh)/2;
    for(y=0;y<height;y++) {
        if(read_file(buf,stride)!=stride) goto done;
        if(y<skip || y>=skip+wallh) continue;
        for(x=0;x<take;x++) { unsigned sx=x+start;
            u8 b=buf[mode==7?sx/2:sx/4];
            row[x]=palette[mode==7?(sx&1?b&15:b>>4):mode==6?(b>>(6-2*(sx&3)))&3:pen(b,sx)];
        }
        append(8,row,take);
    }
    define(8,take,wallh); wallw=take;
done: close_file(); if(!wallw) clear(8);
}
static void title_assets(const Appearance *theme,u8 base) {
    u8 i;
    memcpy(tiles,original,TILES);
    if(asset(choice(0,theme->motif),".TBR",56)) memcpy(tiles,buf,56);
    if(asset(choice(1,theme->gadgets),".GDT",50)) memcpy(tiles+56,buf,50);
    for(i=1;i<=4;i++) bitmap(base+i,tiles,4,14,i*4,0);
    bitmap(base+5,tiles+56,2,10,8,0); bitmap(base+6,tiles+76,3,10,12,0);
}
static u8 preview_motif,preview_gadget;
static void release_pointer(void) {
    static const u8 cmd[]={23,27,4,0,23,27,12,23,27,15,23,27,7,0,23,27,5};
    send(cmd,sizeof cmd);
    ((u8(*)(u8))0xa009)(0);
}
static void attach_pointer(u8 custom) {
    u8 cmd[]={23,27,0x26,custom?9:0x44,custom?0x4b:0x47,23,27,7,1,23,27,11};
    send(cmd,sizeof cmd); ((void(*)(void))0x0015)();
}
/* Read only the IST directory into scratch. Check size and all extents
   before streaming the bitmap data into its final place in low RAM. */
static void icon_set(void) {
    u8 i;
    path("/GBENCH/",choice(4,B.icons),".IST");
    if(((u8(*)(void *,const char *))0xa060)(buf,FX.path) ||
       word(buf)!=5284 || word(buf+2)) return;
    handle=open_read(FX.path);
    if(!handle) return;
    if(read_file(buf,144)==144 && !memcmp(buf,"GBIS",4) && buf[5]<=32) {
        for(i=0;i<buf[5];i++) {
            const u8 *e=buf+16+i*4; unsigned off=word(e),n=e[2]*e[3];
            if(e[2]>8 || e[3]>32 || off>5284 || n>5284-off) break;
        }
        if(i==buf[5] && read_file((void *)0x2090,5284-144)==5284-144)
            memcpy((void *)0x2000,buf,144);
    }
    close_file();
}
static void upload(void) {
    u8 i;
    for(i=0;i<4;i++) { AG_INKS[i]=B.pens[i]; AG_RGBA[i]=rgba16[B.pens[i]]; }
    title_assets(&B,0); preview_motif=255;
    memset(tile,0,sizeof tile);
    if(B.backdrop && asset(choice(2,B.backdrop),".BDP",64)) memcpy(tile,buf,64);
    bitmap(7,tile,4,16,ag_vga?640:320,1);
    wallpaper();
    ((void(*)(void))0x8821)(); /* release old glyph and icon variants */
    icon_set();
    path("/GBENCH/",choice(7,B.font),".FNT");
    unsigned bytes=load(FX.path,817);
    if((bytes!=784 && bytes!=816) || memcmp(buf,"GBFN\1\40",6) ||
            buf[7]>8 || buf[8]!=8 || buf[6]-31!=(bytes-16)/8) {
        bytes=asset(fonts[0],".FNT",816)?816:0;
    }
    if(bytes) {
        u8 *dst=*(u8 **)0x80c9;
        memset(dst,0,800);
        if(buf[7]<=6) memcpy(dst,buf+16,bytes-16);
        else {
            unsigned n;
            for(n=0;n<bytes-16;n++) {
                u8 b=buf[16+n]; /* Preserve both edges of the 8-wide Classic glyphs. */
                dst[n]=(b&0xc0)|((b&0x3c)<<1)|((b&3)<<2);
            }
        }
    }
    ((void(*)(void))0x8824)();
    /* Activation sizes the sprite backing store from its attached frames. */
    release_pointer();
    *(unsigned *)0x1ea8=0;
    if(B.cursor && asset(B.cursor==1?"POINTER":B.cursor==2?"THINNER":choice(5,B.cursor),".SPR",66)) {
        for(i=0;;i++) { u8 at=(i>>4)+((i&8)?16:0),mask=128>>(i&7);
            row[i]=(buf[2+at]&mask)?AG_RGBA[1]:(buf[34+at]&mask)?AG_RGBA[3]:0;
            if(i==255) break;
        }
        clear(9); append(9,row,256); define(9,16,16);
        *(u8 *)0x1ea8=buf[0]&15; *(u8 *)0x1ea9=buf[1]&15;
        attach_pointer(1);
    } else attach_pointer(0);
}
static void chrome(u8 base) {
    unsigned x=X*4,y=AG_PHYS_Y(Y); u8 w=W;
    while(w>=4) { plot(base+4,x,y); x+=16; w-=4; }
    if(w) plot(base+w,x,y);
    plot(base+5,(X+W-3)*4,y+2);
    if(MODE==1 || MODE==2 || MODE==3 || MODE==6 || MODE==10)
        plot(base+6,(X+W-7)*4,y+2);
}
static void button(u8 x,u8 y,u8 w,const char *s) {
    gb_fill(x,y,w,12,1); gb_frame(x,y,w,12,2); gb_textbw(x+1,y+2,s);
}
static char number[4];
static const char *num(u8 v) {
    u8 i=0;
    if(v>=100) number[i++]='0'+v/100;
    if(v>=10) number[i++]='0'+v/10%10;
    number[i++]='0'+v%10; number[i]=0; return number;
}
static void setting_row(u8 i,const char *label,const char *value) {
    gb_textbw(X+2,Y+21+i*18,label); button(X+23,Y+18+i*18,24,value);
}
static u8 options(void) { return A.basic.saver==9 || A.basic.saver==13 || A.basic.saver==15; }
static void settings(void) {
    u8 i;
    if(A.motif!=B.motif || A.gadgets!=B.gadgets) {
        if(A.motif!=preview_motif || A.gadgets!=preview_gadget) {
            title_assets(&A,12); preview_motif=A.motif; preview_gadget=A.gadgets;
        }
        chrome(12); gb_textrev(X+1,Y+3,"Settings");
    }
    if(!FX.tab) {
        setting_row(0,"Screensaver",savers[A.basic.saver]); setting_row(1,"Idle timeout",delays[A.basic.timeout]);
        setting_row(2,"Show seconds",A.basic.flags&1?"On":"Off"); setting_row(3,"Resolution",A.basic.flags&2?"640x480":"320x240");
        setting_row(4,"Network",FX.network_edit?"ESP-AT":"PerryNet");
    } else if(FX.tab<3) {
        for(i=0;i<4;i++) { u8 j=i+(FX.tab-1)*4; setting_row(i,fields[j],choice(j,(&A.motif)[j])); }
    } else if(FX.tab==4) {
        for(i=0;i<4;i++) {
            u8 c=A.pens[i];
            u8 p[]={18,0,c,25,4,0,0,0,0,25,101,0,0,0,0};
            unsigned x=(X+43)*4, y=AG_PHYS_Y(Y+20+i*18);
            setting_row(i,roles[i],colours[c]);
            p[5]=x;p[6]=x>>8;p[7]=y;p[8]=y>>8;
            x+=7;y+=7;p[11]=x;p[12]=x>>8;p[13]=y;p[14]=y>>8;send(p,sizeof p);
        }
    } else if(A.basic.saver==9) {
        setting_row(0,"Peaks",num(A.peaks)); setting_row(1,"Speed",num(A.speed)); setting_row(2,"Hold",num(A.hold));
    } else if(A.basic.saver==13) {
        setting_row(0,"Stars",num(A.stars)); setting_row(1,"Speed",num(A.velocity));
    } else {
        setting_row(0,"Glyphs",A.kana?"Kana":"Binary"); setting_row(1,"Speed",num(A.rain)); setting_row(2,"Colour",num(A.colour));
    }
    button(X+2,Y+107,14,"Preview"); button(X+19,Y+107,11,"Save"); button(X+33,Y+107,14,"Cancel");
    if(FX.error==1) gb_textbw(X+2,Y+140,"Cannot write AGON.CFG");
    else if(FX.error) gb_textbw(X+2,Y+140,"Save keeps the defaults");
    else if((A.basic.flags>>1)!=ag_vga && FX.video_blockers) gb_textbw(X+2,Y+140,"Applies when apps close");
    button(X+2,Y+122,16,FX.tab==0?"Appearance":FX.tab==1?"More...":FX.tab==2?"Colours":"General");
    if(options()) button(X+19,Y+122,12,"Options");
    button(X+33,Y+122,14,"Defaults");
}
static void cycle(u8 *v,u8 low,u8 high,u8 step,u8 back) {
    *v=back?(*v<=low?high:*v-step):(*v>=high?low:*v+step);
}
static void time_page(void) {
    static const char *const names[]={"Hour","Minute"};
    char t[3];
    u8 i,v;
    for(i=0;i<2;i++) {
        v=i?mm:hh; t[0]='0'+v/10; t[1]='0'+v%10; t[2]=0;
        gb_textbw(X+2,Y+21+i*18,names[i]); button(X+13,Y+18+i*18,3,"-");
        gb_textbw(X+17,Y+21+i*18,t); button(X+21,Y+18+i*18,3,"+");
    }
    button(X+2,Y+54,11,"Save"); button(X+15,Y+54,11,"Cancel");
    if(time_err) gb_textbw(X+1,Y+71,"Time not changed");
}
static u8 time_click(void) {
    u8 x=gb_mx()-X,y=gb_my()-Y;
    if(y>=18 && y<48 && (y-18)%18<12) {
        u8 *v=y<36?&hh:&mm, top=y<36?23:59;
        if(x>=13 && x<16) cycle(v,0,top,1,1);
        if(x>=21 && x<24) cycle(v,0,top,1,0);
    } else if(y>=54 && y<66) {
        if(x>=2 && x<13) return 5;
        if(x>=15 && x<26) return 6;
    }
    return 0;
}
/* Write the date as it is now, not as it was when the dialog opened; without
 * a date, write nothing. Success only if MOS then reads back exactly the time
 * written, give or take the seconds the read itself takes. */
static u8 time_save(void) {
    u8 now[6];
    if(rtc_now(rtc)) {
        rtc[3]=hh; rtc[4]=mm; rtc[5]=0;
        rtc_store(rtc);
        if(rtc_now(now) && !memcmp(now,rtc,5) && now[5]<3) return 1;
    }
    time_err=1; return 0;
}
static u8 click(void) {
    u8 x=gb_mx()-X,y=gb_my()-Y,i,back=x<25;
    if(y>=122 && y<134) { if(x>=2 && x<18) FX.tab=FX.tab<2?FX.tab+1:FX.tab==2?4:0;
        if(x>=19 && x<31 && options()) FX.tab=3;
        /* A draft, like any other change: Save keeps it, Cancel discards it.
         * The resolution is a display choice for this launcher: keep it. */
        if(x>=33 && x<47) { i=A.basic.flags&VGA; A=defaults; A.basic.flags=i; FX.network_edit=0; FX.error=2; } }
    else if(x>=23 && x<47 && y>=18 && y<(FX.tab?84:102) && (y-18)%18<12) {
        i=(y-18)/18;
        if(!FX.tab) {
            if(!i) cycle(&A.basic.saver,0,NSAVERS-1,1,back);
            if(i==1) cycle(&A.basic.timeout,0,4,1,back);
            if(i==4) FX.network_edit^=1;
            else if(i>=2) A.basic.flags^=1<<(i-2);
        } else if(FX.tab<3) { i+=(FX.tab-1)*4; cycle(&(&A.motif)[i],0,counts[i]-1,1,back); }
        else if(FX.tab==4) cycle(&A.pens[i],0,15,1,back);
        else if(A.basic.saver==9) {
            if(!i) cycle(&A.peaks,4,30,1,back); if(i==1) cycle(&A.speed,1,3,1,back); if(i==2) cycle(&A.hold,30,240,30,back);
        } else if(A.basic.saver==13) {
            if(!i) cycle(&A.stars,16,96,8,back); if(i==1) cycle(&A.velocity,1,8,1,back);
        } else {
            if(!i) A.kana^=1; if(i==1) cycle(&A.rain,1,3,1,back); if(i==2) cycle(&A.colour,1,15,1,back);
        }
    } else if(y>=107 && y<119) {
        if(x>=2 && x<16) return 4; if(x>=19 && x<30) return 5; if(x>=33 && x<47) return 6;
    }
    return 0;
}
#include "shortcuts.h"

/* ---- System menu (system.c shows it; these are its items' work) ---------- */
/* Shortcut letters, then the labels of apps/desktop/main.c's sys_items. The
 * Agon has MOS where the others have DOS. */
static const char sys_menu[]="RMISVA\0Ram Usage\0Refresh Media\0Tidy Icons\0Settings\0"
                             "Activate screensaver\0About GEOBENCH\0Exit to MOS";
#define STR(x) #x
#define XSTR(x) STR(x)
static u8 show_ram;
/* Ram Usage: GEOBENCH's resident size, left of the clock, as gb_ksize is on
 * the other targets. The build passes GEOBENCH.BIN's size in KiB. */
static void footprint(void)
{
    u8 base=ag_ybase,col=(ag_vga?160:80)-26;
    ag_ybase=0;
    if(show_ram) gb_textbw(col,0,XSTR(AG_KSIZE_K) "K used");
    else gb_fill(col,0,13,8,1);
    ag_ybase=base;
}
/* kernel/kc/gbui_mod.c's About box, inside system.c's 60x62 panel at 10,89:
 * column and line, then the text. The OK button is drawn as ag_choose draws
 * a one-item menu, which is what the other targets show there. */
static const char about_text[]=
    "\x0d\x5e" "GEOBENCH (C) salvogendut 2026\0"
    "\x0d\x6a" "Version : " GB_VERSION " Git: " GB_GIT "\0"
    "\x0d\x76" "RAM:\0"
    "\x14\x76" "512K\0"
    "\x22\x85" "  OK  \0";
static void about(void)
{
    const char *s=about_text;
    gb_fill(33,131,14,14,1); gb_frame(33,131,14,14,2);
    do { gb_textbw(s[0],s[1],s+2); s+=strlen(s+2)+3; } while(*s);
}

u8 fx_dispatch(u8 op) {
    unsigned y,h=ag_vga?480:240,w=ag_vga?640:320;
    switch(op) {
    case FX_LOAD:
        memcpy(counts,limits,sizeof counts); nextra=0;
        scan_art(0); scan_art(1); read_cfg(); desk_load(); break;
    case FX_ICONS: desk_draw(); break;
    case FX_PRESS: return desk_press();
    case FX_DRAG: return icon_drag();
    case FX_DROP_TARGET: return desk_target();
    case FX_PIN: return desk_pin();
    case FX_SAVE: return save_cfg();
    case FX_SETTINGS: settings(); break;
    case FX_CLICK: return click();
    case FX_CHROME: chrome(0); break;
    case FX_BACKGROUND:
        for(y=8;y<h-8;y+=16) plot(7,0,y);
        if(!*(u8 *)0x1e7e) return 0;
        if(!B.wall) return 1;
        if(wallw) plot(8,(w-wallw)/2,(h-wallh)/2);
        break;
    case FX_SAVER_PATH: path("/GBENCH/",savfiles[FX.current],".SAV"); break;
    case FX_ASSETS: upload(); break;
    case FX_CLEAN:
        release_pointer(); for(y=1;y<=18;y++) clear(y);
        for(y=32;y<38;y++) clear(y);
        memset(art,0,sizeof art); break;
    case FX_TIME_OPEN:
        time_err=0;
        if(!rtc_now(rtc)) rtc[3]=rtc[4]=0;
        hh=rtc[3]; mm=rtc[4]; break;
    case FX_TIME: time_page(); break;
    case FX_TIME_CLICK: return time_click();
    case FX_TIME_SAVE: return time_save();
    case FX_MENU: memcpy(SYS_KEYS,sys_menu,sizeof sys_menu); break;
    case FX_RAM: show_ram^=1; /* fall through */
    case FX_RAM_SHOW: if(op==FX_RAM || show_ram) footprint(); break;
    case FX_TIDY: desk_tidy(); break;
    case FX_ABOUT: about(); break;
    case FX_BUSY: strcpy(DESK_PATH,"Close all windows first"); break;
    case FX_SWAP_ART:
        for(y=0;y<ART_BYTES;y++) {
            u8 tmp=(&B.motif)[y]; (&B.motif)[y]=(&A.motif)[y]; (&A.motif)[y]=tmp;
        }
        upload(); break;
    }
    return 0;
}
