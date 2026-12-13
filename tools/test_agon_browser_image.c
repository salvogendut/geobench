#include <assert.h>
#include <string.h>
#include "../apps/browser/agon_image.h"
#include "../apps/browser/agon_page.h"

extern unsigned char browser_agon_test_slot;
extern unsigned char browser_agon_test_ram[3][BROWSER_AGON_RAM_SIZE];

static unsigned char vdp[256];
static unsigned int vdp_len;

void browser_agon_vdp_send(const void *p, unsigned int len)
{
    assert(vdp_len + len <= sizeof vdp);
    memcpy(vdp + vdp_len, p, len);
    vdp_len += len;
}

static void put(const unsigned char *pic, unsigned int len)
{
    memset(browser_agon_test_ram, 0, sizeof browser_agon_test_ram);
    memcpy(browser_agon_test_ram[browser_agon_test_slot] +
           BROWSER_AGON_IMAGE_OFF, pic, len);
    vdp_len = 0;
}

int main(void)
{
    unsigned char w, h;
    unsigned char pic[] = {'G','B','P','C',2,1,4,0,2,0,0,1,2,3,0x53,0x1b};
    browser_agon_test_slot = 2;
    put(pic, sizeof pic);
    assert(browser_agon_image_upload(sizeof pic, &w, &h));
    assert(w == 4 && h == 2);
    assert(vdp[0] == 23 && vdp[2] == 0xa0 && vdp[3] == 0x53);
    assert(vdp[6] == 23 && vdp[11] == 0 && vdp[12] == 4);
    assert(vdp[14] == 0xc0 && vdp[15] == 0xe0 &&
           vdp[16] == 0xf0 && vdp[17] == 0xc2);
    assert(vdp[vdp_len - 5] == 4 && vdp[vdp_len - 3] == 2);
    pic[5] = 6;
    put(pic, sizeof pic);
    assert(browser_agon_image_upload(sizeof pic, &w, &h));
    assert(vdp[14] == 0xe0 && vdp[15] == 0xe0 &&
           vdp[16] == 0xc0 && vdp[17] == 0xc2);
    pic[5] = 7;
    put(pic, sizeof pic);
    assert(!browser_agon_image_upload(sizeof pic, &w, &h) && !vdp_len);
    pic[5] = 1;
    put(pic, sizeof pic);
    assert(!browser_agon_image_upload(sizeof pic - 1, &w, &h) && !vdp_len);
    pic[10] = 27;
    put(pic, sizeof pic);
    assert(!browser_agon_image_upload(sizeof pic, &w, &h) && !vdp_len);
    browser_agon_image_clear();
    assert(vdp_len == 6 && vdp[3] == 0x53);
    return 0;
}
