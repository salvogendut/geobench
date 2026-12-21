/* Each .SAV gets its original animation and artwork, but no desktop WM or
 * machine firmware calls. The resident host owns input, time and save-under. */
#include "gb.h"
#include "agon_display.h"
#include "effects.h"
#include "gbsaver.h"
#include <string.h>
typedef unsigned char u8;
static u8 wm, packet[320];
static unsigned used;
static u8 sav_pens[16];
static const u8 colours[]={4,15,0,9,10,12,14,13,11,6,1,3,2,5,8,7};
static void send(const void *p,unsigned n) __naked {
    (void)p;(void)n;
__asm
    ld b,d
    ld c,e
    .db 0x49
    rst 0x18
    ret
__endasm;
}
#include "fx_keys.h"
static void flush(void) { if(used) { send(packet,used); used=0; sample_keys(); } }
static void shape(int x,int y,int r,int b,u8 pen,u8 op)
{
    u8 *p;
    if(used+15>sizeof packet) flush();
    p=packet+used; used+=15;
    *p++=18; *p++=0; *p++=sav_pens[pen&15]; *p++=25; *p++=4;
    p[0]=x; p[1]=x>>8; p[2]=y; p[3]=y>>8; p+=4;
    *p++=25; *p++=op; p[0]=r; p[1]=r>>8; p[2]=b; p[3]=b>>8;
}
#ifndef SAV_NATIVE          /* 320x200 drawing, scaled to the mode */
static int sav_y(int y) { return (y*6/5)<<ag_vga; }
static void rect(int x,int y,int w,int h,u8 pen)
{
    int scale=1+ag_vga;
    if(w && h) shape(x*scale,sav_y(y),(x+w)*scale-1,sav_y(y+h)-1,pen,101);
}
static void sav_line(int x,int y,int r,int b,u8 pen)
{
    int dx=r-x,dy=b-y,scale=1+ag_vga;
    /* Terrain and other filled figures use adjacent logical scanline spans.
     * Cover the entire scaled span, including the last row/column. */
    if(!dy) { rect(dx<0?r:x,y,(dx<0?-dx:dx)+1,1,pen); return; }
    if(!dx) { rect(x,dy<0?b:y,1,(dy<0?-dy:dy)+1,pen); return; }
    x*=scale;r*=scale;y=sav_y(y);b=sav_y(b);
    shape(x,y,r,b,pen,5);
    if(ag_vga) {
        if((dx<0?-dx:dx)>(dy<0?-dy:dy)) shape(x,y+1,r,b+1,pen,5);
        else shape(x+1,y,r+1,b,pen,5);
    }
}
static void sav_pixel(int x,int y,u8 pen)
{
    if((unsigned)x<320 && (unsigned)y<200) rect(x,y,1,1,pen);
}
static void sav_fill(u8 x,u8 y,u8 w,u8 h,u8 pen) { rect(x*4,y,w*4,h,pen); }
static void sav_blit(u8 x,u8 y,u8 w,u8 h,const u8 *src)
{
    unsigned i,n=w*4;
    while(h--) {
        unsigned start=0; u8 old=255,pen;
        for(i=0;i<n;i++) {
            u8 b=src[i/4]<<(i&3);
            pen=(b>>7)|((b>>2)&2);
            if(pen!=old) { if(i) rect(x*4+start,y,i-start,1,old); start=i; old=pen; }
        }
        rect(x*4+start,y,n-start,1,old); src+=w; ++y;
    }
}
#define gb_fill sav_fill
#define gb_restorerect sav_blit
#define vram_line sav_line
#define vram_pixel sav_pixel
#endif
#define WM_FS wm
#define gb_flags() 0
#define gb_getkey() 0
#define gb_mx() 0
#define gb_my() 0
#define gb_time() ((void)0)
#define gb_curhide() ((void)0)
#define gb_wm_add(d) ((void)(d))
#define gb_wm_close() ((void)0)
#define GBCFG_H
#ifndef SAV_NATIVE          /* the Options page */
static u8 option(const char *key,u8 def,u8 lo,u8 hi)
{
    Appearance *a=FX.previewing?&FX.edit:&FX.saved;
    if(!strcmp(key,GB_STARFLD_SPEED_KEY)) return a->velocity;
    if(!strcmp(key,GB_STARFLD_STARS_KEY)) return a->stars;
    if(!strcmp(key,GB_MOUNTAIN_SPEED_KEY)) return a->speed;
    if(!strcmp(key,GB_MOUNTAIN_PEAKS_KEY)) return a->peaks;
    if(!strcmp(key,GB_MOUNTAIN_HOLD_KEY)) return a->hold;
    if(!strcmp(key,GB_XMATRIX_GLYPHS_KEY)) return a->kana;
    if(!strcmp(key,GB_XMATRIX_SPEED_KEY)) return a->rain;
    (void)lo; (void)hi; return def;
}
#define gbcfg_u8 option
static void sav_matrix_palette(void) {
    sav_pens[0]=0; sav_pens[1]=15; sav_pens[3]=FX.previewing?FX.edit.colour:FX.saved.colour; sav_pens[2]=sav_pens[3]&7;
    if(!sav_pens[2]) sav_pens[2]=8;
}
#endif
#define main saver_start
#include SAVER_SOURCE
#undef main
void saver_init(void) { used=0; memcpy(sav_pens,colours,16); saver_start(); flush(); }
void saver_step(void) { ss_frame(); flush(); }
