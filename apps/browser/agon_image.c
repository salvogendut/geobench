#include "agon_image.h"
#include "agon_page.h"

#ifdef BROWSER_AGON_PAGE_HOST
extern unsigned char browser_agon_test_slot;
extern void browser_agon_vdp_send(const void *p, unsigned int len);
#else
#define browser_agon_test_slot (*(volatile unsigned char *)0x17e6)
static void browser_agon_vdp_send(const void *p, unsigned int len) __naked
{
    (void)p; (void)len;
__asm
    ld b,d
    ld c,e
    .db 0x49
    rst 0x18
    ret
__endasm;
}
#endif

#define IMAGE_SLOT_SIZE (BROWSER_AGON_PAGE_SIZE - BROWSER_AGON_IMAGE_OFF)

static unsigned char header[14], packed[40], output[160], palette[4];
static unsigned char clear_cmd[] = {23,0,0xa0,0x51,0x47,2};
static unsigned char append_cmd[] = {23,0,0xa0,0x51,0x47,0,0,0};
static unsigned char define_cmd[] = {23,0,0xa0,0x51,0x47,14,23,27,0x20,
                                     0x51,0x47,23,27,0x21,0,0,0,0,1};

void browser_agon_image_clear(void)
{
    clear_cmd[3] = (unsigned char)(0x51 + browser_agon_test_slot);
    browser_agon_vdp_send(clear_cmd, sizeof clear_cmd);
}

unsigned char browser_agon_image_upload(unsigned int len,
                                         unsigned char *width,
                                         unsigned char *height)
{
    static const unsigned char level[] = {0,2,3};
    unsigned int expected, y, x;
    unsigned char mode, w, h, stride, pen, ink, b, i;
    if (len < sizeof header || len > IMAGE_SLOT_SIZE ||
        !browser_agon_ram_read(BROWSER_AGON_IMAGE_OFF, header, sizeof header))
        return 0;
    if (header[0] != 'G' || header[1] != 'B' || header[2] != 'P' ||
        header[3] != 'C' || header[4] != 2 || header[7] || header[9]) return 0;
    mode = header[5]; w = header[6]; h = header[8];
    if ((mode != 1 && mode != 6) || !w || w > 160 || !h || h > 96) return 0;
    stride = (unsigned char)((w + 3U) / 4U);
    expected = (unsigned int)(14U + (unsigned int)stride * h);
    if (expected != len) return 0;
    for (i = 0; i < 4; i++) {
        ink = header[10 + i];
        if (ink > 26) return 0;
        palette[i] = (unsigned char)(0xc0 | (level[ink % 3] << 4) |
            (level[ink / 9] << 2) | level[(ink / 3) % 3]);
    }
    clear_cmd[3] = append_cmd[3] = define_cmd[3] = define_cmd[9] =
        (unsigned char)(0x51 + browser_agon_test_slot);
    append_cmd[6] = define_cmd[14] = w;
    define_cmd[16] = h;
    browser_agon_vdp_send(clear_cmd, sizeof clear_cmd);
    for (y = 0; y < h; y++) {
        if (!browser_agon_ram_read(BROWSER_AGON_IMAGE_OFF + 14U + y * stride,
                                    packed, stride)) {
            browser_agon_image_clear();
            return 0;
        }
        for (x = 0; x < w; x++) {
            b = packed[x / 4U];
            i = (unsigned char)(x & 3U);
            pen = mode == 6 ? (unsigned char)((b >> (6U - 2U * i)) & 3U) :
                (unsigned char)(((b >> (7U - i)) & 1U) |
                                (((b >> (3U - i)) & 1U) << 1));
            output[x] = palette[pen];
        }
        browser_agon_vdp_send(append_cmd, sizeof append_cmd);
        browser_agon_vdp_send(output, w);
    }
    browser_agon_vdp_send(define_cmd, sizeof define_cmd);
    *width = w;
    *height = h;
    return 1;
}
