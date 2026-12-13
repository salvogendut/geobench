#include "agon_ram.h"

#ifdef BROWSER_AGON_RAM_HOST
#include <string.h>
unsigned char browser_agon_test_slot;
unsigned char browser_agon_test_ram[3][BROWSER_AGON_RAM_SIZE];

static unsigned char transfer(unsigned int off, void *buf, unsigned int len,
                              unsigned char write)
{
    if (browser_agon_test_slot >= 3 || len > BROWSER_AGON_IO_MAX ||
        off > BROWSER_AGON_RAM_SIZE || len > BROWSER_AGON_RAM_SIZE - off)
        return 0;
    if (write) memcpy(browser_agon_test_ram[browser_agon_test_slot] + off, buf, len);
    else memcpy(buf, browser_agon_test_ram[browser_agon_test_slot] + off, len);
    return 1;
}
#else
#include "gbagon.h"

#define AG_SLOT (*(volatile unsigned char *)0x17e6)
static unsigned char lil_src[3], lil_dst[3];
static unsigned int lil_len;

static unsigned char ag_mb(void) __naked
{
__asm
    .db 0xed,0x6e               ; LD A,MB
    ret
__endasm;
}

static void lil_copy(void) __naked
{
__asm
    ld hl,(_lil_src)
    ld (09101$+2),hl
    ld a,(_lil_src+2)
    ld (09101$+4),a
    ld hl,(_lil_dst)
    ld (09102$+2),hl
    ld a,(_lil_dst+2)
    ld (09102$+4),a
    ld hl,(_lil_len)
    ld (09103$+2),hl
09101$: .db 0x5b,0x21,0,0,0      ; LD.LIL HL,source
09102$: .db 0x5b,0x11,0,0,0      ; LD.LIL DE,destination
09103$: .db 0x5b,0x01,0,0,0      ; LD.LIL BC,length
    .db 0x5b,0xed,0xb0           ; LDIR.LIL
    ret
__endasm;
}

static unsigned char transfer(unsigned int off, void *buf, unsigned int len,
                              unsigned char write)
{
    unsigned char slot = AG_SLOT, mb, *guest, *private_ram;
    if (slot >= 3 || len > BROWSER_AGON_IO_MAX ||
        off > BROWSER_AGON_RAM_SIZE || len > BROWSER_AGON_RAM_SIZE - off)
        return 0;
    if (!len) return 1;
    mb = ag_mb();
    guest = write ? lil_src : lil_dst;
    private_ram = write ? lil_dst : lil_src;
    guest[0] = (unsigned char)(unsigned int)buf;
    guest[1] = (unsigned char)((unsigned int)buf >> 8);
    guest[2] = mb;
    private_ram[0] = (unsigned char)off;
    private_ram[1] = (unsigned char)(((slot & 1) << 7) | (off >> 8));
    private_ram[2] = (unsigned char)(mb + AG_GUEST_RAM_SEGMENT + (slot >> 1));
    lil_len = len;
    lil_copy();
    return 1;
}
#endif

unsigned char browser_agon_ram_read(unsigned int off, void *dst, unsigned int len)
{
    return transfer(off, dst, len, 0);
}

unsigned char browser_agon_ram_write(unsigned int off, const void *src, unsigned int len)
{
    return transfer(off, (void *)src, len, 1);
}
