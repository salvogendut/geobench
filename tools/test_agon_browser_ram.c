#include <assert.h>
#include <string.h>
#include "../apps/browser/agon_ram.h"

extern unsigned char browser_agon_test_slot;
extern unsigned char browser_agon_test_ram[3][BROWSER_AGON_RAM_SIZE];

int main(void)
{
    unsigned char in[BROWSER_AGON_IO_MAX], out[BROWSER_AGON_IO_MAX];
    unsigned int i, slot;
    memset(browser_agon_test_ram, 0xA5, sizeof browser_agon_test_ram);
    for (slot = 0; slot < 3; slot++) {
        browser_agon_test_slot = (unsigned char)slot;
        for (i = 0; i < sizeof in; i++) in[i] = (unsigned char)(i ^ (0x5A + slot));
        assert(browser_agon_ram_write(BROWSER_AGON_CACHE_OFF, in, sizeof in));
        assert(browser_agon_ram_write(BROWSER_AGON_PAGE_SIZE - sizeof in / 2,
                                      in, sizeof in));
        assert(browser_agon_ram_write(BROWSER_AGON_SOURCE_OFF, in, sizeof in));
        assert(browser_agon_ram_write(BROWSER_AGON_RAM_SIZE - sizeof in, in, sizeof in));
        memset(out, 0, sizeof out);
        assert(browser_agon_ram_read(BROWSER_AGON_SOURCE_OFF, out, sizeof out));
        assert(!memcmp(in, out, sizeof in));
        memset(out, 0, sizeof out);
        assert(browser_agon_ram_read(BROWSER_AGON_PAGE_SIZE - sizeof in / 2,
                                    out, sizeof out));
        assert(!memcmp(in, out, sizeof in));
        assert(browser_agon_ram_write(BROWSER_AGON_RAM_SIZE, in, 0));
        assert(!browser_agon_ram_write(BROWSER_AGON_RAM_SIZE, in, 1));
        assert(!browser_agon_ram_read(BROWSER_AGON_RAM_SIZE - 1, out, 2));
        assert(!browser_agon_ram_write(0, in, BROWSER_AGON_IO_MAX + 1));
    }
    for (slot = 0; slot < 3; slot++) {
        browser_agon_test_slot = (unsigned char)slot;
        for (i = 0; i < sizeof in; i++) in[i] = (unsigned char)(i ^ (0x5A + slot));
        assert(browser_agon_ram_read(BROWSER_AGON_CACHE_OFF, out, sizeof out));
        assert(!memcmp(in, out, sizeof in));
        assert(browser_agon_test_ram[slot][BROWSER_AGON_PAGE_SIZE - sizeof in / 2 - 1] == 0xA5);
        assert(browser_agon_test_ram[slot][BROWSER_AGON_PAGE_SIZE + sizeof in] == 0xA5);
    }
    browser_agon_test_slot = 3;
    assert(!browser_agon_ram_read(0, out, 1));
    return 0;
}
