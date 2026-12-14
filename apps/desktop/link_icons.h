/* Embedded shortcut artwork. Loaded outside repaint callbacks; dragging and
   repainting use only RAM (banked on MSX to accommodate 16-colour icons). */
#include "gbap.h"
#if !defined(GB_MSX2) && !defined(GB_PCW)
extern unsigned char gb_app_probe(char *);
#endif
#ifdef GB_MSX2
static unsigned char link_page, link_art[LINK_COUNT];
static void link_bank(void)
{
    PIC_PAGE_K = link_page;
    PIC_PAGE2_K = PIC_PAGE3_K = PIC_PAGE4_K = 0;
}
#else
static unsigned char link_pixels[LINK_COUNT][256], link_art[LINK_COUNT];
#endif

static void load_link_icons(void)
{
    unsigned char i, drive = gb_get_drive();
    unsigned int off, got;
    char name[11];
    gb_get_name(name);
    guard_dir(0);
    for (i = 0; i < LINK_COUNT; i++) {
        link_art[i] = 0;
        if (!links[i].name[0] || links[i].slot != 9 || !locate_link(&links[i])) continue;
        gb_set_name(links[i].name);
#if defined(GB_MSX2) || defined(GB_PCW)
        memset((void *)0x144c, 0, 3);
        *(volatile unsigned char *)0x144f = 1;
        got = gb_fs_load(gb_copybuf, 1024);
        *(volatile unsigned char *)0x144f = 0;
#else
        got = gb_app_probe(gb_copybuf) ? 1024 : 0;
#endif
        off = gbap_bitmap((unsigned char *)gb_copybuf, got, 0);
        if (!off) continue;
#ifdef GB_MSX2
        if (!link_page) {
            unsigned char k;
            for (k = 0; k < *(volatile unsigned char *)0x1437; k++)
                if (!((volatile unsigned char *)0x1440)[k]) {
                    ((volatile unsigned char *)0x1440)[k] = 1;
                    link_page = ((volatile unsigned char *)0x1438)[k];
                    break;
                }
        }
        if (!link_page) continue;
        link_art[i] = 1;
        {
            unsigned int colour = gbap_bitmap((unsigned char *)gb_copybuf, got, 1);
            if (colour && gbap_codec((unsigned char *)gb_copybuf, 1) == 7 &&
                *(volatile unsigned char *)0xfcaf == 7) {
                off = colour;
                link_art[i] = 7;
            }
        }
        link_bank();
        gb_pic_edit_buf = (unsigned int)(gb_copybuf + off);
        gb_pic_edit_off = (unsigned int)i * 512;
        *(volatile unsigned int *)0x14fd = link_art[i] == 7 ? 512 : 256;
        if (!gb_pic_edit(GB_PICEDIT_WRITE)) link_art[i] = 0;
#else
        memcpy(link_pixels[i], gb_copybuf + off, 256);
        link_art[i] = 1;
#ifdef GB_PCW
        for (off = 0; off < 256; off++) {
            unsigned char b = link_pixels[i][off], k, native = 0;
            for (k = 0; k < 4; k++)
                native |= (((b >> (7-k)) & 1) | (((b >> (3-k)) & 1) << 1)) << (6-2*k);
            link_pixels[i][off] = ((native & 0x55) << 1) | (((native ^ 255) & 0xaa) >> 1);
        }
#endif
#endif
    }
    guard_dir(1);
    gb_set_drive(drive);
    gb_set_name(name);
}

static unsigned char draw_link_icon(unsigned char i)
{
    if (i < FIRST_LINK || !link_art[i - FIRST_LINK]) return 0;
#ifdef GB_MSX2
    link_bank();
    PIC_MODE_K = link_art[i - FIRST_LINK];
    PIC_STRIDE_K = PIC_MODE_K == 7 ? 16 : 8;
    gb_pic_blit(ic_x[i], ic_y[i], 8, 32, (unsigned int)(i - FIRST_LINK) * 512);
#else
    gb_restorerect(ic_x[i], ic_y[i], 8, 32, link_pixels[i - FIRST_LINK]);
#endif
    return 1;
}
