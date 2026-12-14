/* Run the real shortcut cache as Z80 code. Only disk and drawing APIs are
   substituted; fixed-address parameters and SDCC's 16-bit pointers stay real. */
#include <string.h>
#define gb_copybuf ((char *)0x2200)
#include "gblinks.h"
#define FIRST_LINK 5
static gb_link links[LINK_COUNT];
static unsigned char ic_x[11], ic_y[11], drive, current, variant, reads, drawn;
static char filename[11];
static unsigned char pixels[512], banks[3072], draw_x, draw_y, mode;
static unsigned char page, page2, page3, page4;
static unsigned stride, gb_pic_edit_buf, gb_pic_edit_off;
#define PIC_PAGE_K page
#define PIC_PAGE2_K page2
#define PIC_PAGE3_K page3
#define PIC_PAGE4_K page4
#define PIC_MODE_K mode
#define PIC_STRIDE_K stride
#define GB_PICEDIT_WRITE 3
static unsigned char gb_get_drive(void) { return drive; }
static void gb_set_drive(unsigned char d) { drive=d; }
static void gb_get_name(char *p) { memcpy(p,filename,11); }
static void gb_set_name(const char *p) { memcpy(filename,p,11); }
static void guard_dir(unsigned char restore) { (void)restore; }
static unsigned char locate_link(const gb_link *p)
{
    current=p-links; drive=1;
    return variant!=4;
}
static unsigned gb_fs_load(char *p, unsigned n)
{
    unsigned j;
    (void)n;
    reads++;
    memset(p,0,1024);
    if(variant==3) return 32;
    memcpy(p,"\xC3\x20\x43GBAP\x02\x02\x08\x20\x03\x10\x00\x00\x00",16);
    memcpy(p+16,"\x01\x08\x20\x00\x00\x01\x20\x00",8);
    memcpy(p+24,"\x07\x10\x20\x00\x00\x02\x20\x01",8);
    for(j=0;j<256;j++) p[32+j]=(unsigned char)(j+current*17);
    for(j=0;j<512;j++) p[288+j]=(unsigned char)(j^current);
    if(variant==1) p[24]=99; /* invalid optional resource, valid fallback */
    if(variant==2) { p[0]=0; return 100; }
    return 800;
}
unsigned char gb_app_probe(char *p) { return gb_fs_load(p,1024)!=0; }
static unsigned char gb_pic_edit(unsigned char op)
{
    unsigned len=*(unsigned *)0x14fd;
    if(op!=3 || page!=42 || page2 || page3 || page4 || gb_pic_edit_off+len>3072)
        return 0;
    memcpy(banks+gb_pic_edit_off,(void *)gb_pic_edit_buf,len);
    return 1;
}
static void gb_restorerect(unsigned char x,unsigned char y,unsigned char w,
                           unsigned char h,void *src)
{
    draw_x=x; draw_y=y; drawn=(w==8 && h==32);
    memcpy(pixels,src,256);
}
static void gb_pic_blit(unsigned char x,unsigned char y,unsigned char w,
                        unsigned char h,unsigned off)
{
    draw_x=x; draw_y=y;
    drawn=(w==8 && h==32 && page==42 && !page2 && !page3 && !page4 &&
           stride==(mode==7?16:8));
    memcpy(pixels,banks+off,mode==7?512:256);
}
#include "../apps/desktop/link_icons.h"

#define CHECK(n,c) do { if(!(c)) return n; } while(0)
unsigned char icon_probe(void)
{
    unsigned j;
    unsigned char i, old_reads, expected;
#ifdef GB_PCW
    unsigned char k, pen;
#endif
    reads=0;
    *(unsigned char *)0x144f=0;
    memset(links,0,sizeof links);
    memset(link_art,0,sizeof link_art);
#ifdef GB_MSX2
    link_page=0;
#endif
    *(unsigned char *)0x1437=2;
    *(unsigned char *)0x1438=41; *(unsigned char *)0x1439=42;
    *(unsigned char *)0x1440=1; *(unsigned char *)0x1441=0;
    *(unsigned char *)0xfcaf=7;
    for(i=0;i<6;i++) {
        memcpy(links[i].name,"TEST    APP",11);
        links[i].slot=9;
        ic_x[i+5]=10+i*12; ic_y[i+5]=40+i*20;
    }
    for(variant=0;variant<5;variant++) {
        drive=2; memcpy(filename,"SAVED   TXT",11);
        load_link_icons();
        CHECK(1,drive==2 && !memcmp(filename,"SAVED   TXT",11));
        CHECK(2,!*(unsigned char *)0x144f);
        old_reads=reads;
        /* Destroy the shared disk buffer, and move all icons before drawing. */
        memset(gb_copybuf,0xee,1024);
        for(i=0;i<6;i++) {
            ic_x[i+5]++; ic_y[i+5]++;
            drawn=0;
            CHECK(3,draw_link_icon(i+5)==(variant<2));
            if(variant>=2) { CHECK(4,!drawn); continue; }
            CHECK(5,drawn && draw_x==ic_x[i+5] && draw_y==ic_y[i+5]);
            for(j=0;j<256;j++) {
                expected=(unsigned char)(j+i*17);
#ifdef GB_PCW
                /* Independent pixel-by-pixel native encoding. */
                expected=0;
                for(k=0;k<4;k++) {
                    pen=(((j+i*17)>>(7-k))&1) | ((((j+i*17)>>(3-k))&1)<<1);
                    expected|=((pen&1)*2+!(pen&2))<<(6-2*k);
                }
#endif
#ifdef GB_MSX2
                if(!variant) expected=(unsigned char)(j^i);
#endif
                CHECK(6,pixels[j]==expected);
            }
#ifdef GB_MSX2
            if(!variant) for(j=256;j<512;j++) CHECK(7,pixels[j]==(unsigned char)(j^i));
#endif
        }
        CHECK(8,reads==old_reads);
        CHECK(9,!draw_link_icon(0));
    }
#ifdef GB_MSX2
    /* No free mapper segment must fall back, never overwrite a guest. */
    variant=0; link_page=0; *(unsigned char *)0x1441=1;
    load_link_icons();
    CHECK(10,!draw_link_icon(5));
#endif
    return 0;
}
