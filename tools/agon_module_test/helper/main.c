#include "../../../apps/browser/agon_ram.h"

static unsigned char data[4];

void main(void)
{
    if (*(volatile unsigned char *)0x1700 != 0x5a ||
        !browser_agon_ram_read(0x3ffe, data, 4) ||
        data[0] != 'A' || data[1] != 'B' || data[2] != 'C' || data[3] != 'D')
        return;
    data[0] = 'W'; data[1] = 'X'; data[2] = 'Y'; data[3] = 'Z';
    if (browser_agon_ram_write(0x3ffe, data, 4))
        *(volatile unsigned char *)0x1704 = 1;
}
