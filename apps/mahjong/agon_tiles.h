/* Each open game owns a VDP buffer bank. Immutable faces can be plotted
 * repeatedly without uploading their pixels when the board is exposed. */
#include "agon_display.h"
#define TILE_PATCH (MJ_FACE_COUNT_MAX*3)
static unsigned char ready[(TILE_PATCH+8)/8];
static unsigned char tile_pixels[MJ_TILE_BYTES*4];
static void tile_send(const void *p,unsigned n) __naked
{
    (void)p; (void)n;
__asm
    ld b,d
    ld c,e
    .db 0x49
    rst 0x18
    ret
__endasm;
}
static unsigned char tile_bank(void) { return 0x60+*(volatile unsigned char *)0x17e6; }
static unsigned char tile_ready(unsigned char id) { return ready[id>>3] & (1<<(id&7)); }
static void tile_fence(void) { ((unsigned char (*)(unsigned char))0xa009)(0); }

static void tile_plot(unsigned char id,unsigned char col,unsigned char line,const unsigned char *src)
{
    unsigned char bank=tile_bank();
    unsigned x=(unsigned)col*4,y=AG_PHYS_Y(line);
    unsigned char plot[]={23,27,0x20,id,bank,23,27,3,x,x>>8,y,y>>8};
    if (id==TILE_PATCH || !tile_ready(id)) {
        static const unsigned char pens[]={0xe0,0xff,0xc0,0xc3};
        unsigned char start[]={23,0,0xa0,id,bank,2,23,0,0xa0,id,bank,0,
                               sizeof(tile_pixels)&255,sizeof(tile_pixels)>>8};
        unsigned char define[]={23,27,0x20,id,bank,23,27,0x21,MJ_TILE_WB*4,0,MJ_TILE_H,0,1};
        unsigned char n,k,*out=tile_pixels;
        for(n=0;n<MJ_TILE_BYTES;n++) {
            unsigned char b=*src++;
            for(k=4;k;k--,b<<=1) *out++=pens[(b>>7)|((b>>2)&2)];
        }
        if (id==TILE_PATCH && tile_ready(id)) tile_fence();
        tile_send(start,sizeof start); tile_send(tile_pixels,sizeof tile_pixels);
        tile_send(define,sizeof define);
        ready[id>>3]|=1<<(id&7);
    }
    tile_send(plot,sizeof plot);
}

static void tile_release(void)
{
    unsigned char id,clear[]={23,0,0xa0,0,tile_bank(),2};
    tile_fence();
    for(id=0;id<=TILE_PATCH;id++) if(tile_ready(id)) {
        clear[3]=id; tile_send(clear,sizeof clear);
    }
    for(id=0;id<sizeof ready;id++) ready[id]=0;
}
