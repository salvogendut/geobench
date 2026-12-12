/* CPC GB_NET socket ownership. APP_BUSY is cleared when an app page is freed,
 * so a later occupant of the same bank cannot inherit its connection. */
#ifndef GBNET_OWNER_H
#define GBNET_OWNER_H

#define GBNET_OWNER_NATIVE 2
#define GBNET_OWNER_PN     4
#ifdef GBNET_OWNER_HOST_TEST
extern unsigned char gbnet_owner_ram[];
#define OWNER_MEM(a) (gbnet_owner_ram + (a))
#else
#define OWNER_MEM(a) ((volatile unsigned char *)(a))
#endif
#define OWNER_NPAGES (*(volatile unsigned char *)OWNER_MEM(0x1437))
#define OWNER_PAGES  ((volatile unsigned char *)OWNER_MEM(0x1438))
#define OWNER_BUSY   ((volatile unsigned char *)OWNER_MEM(0x1440))
#define OWNER_CALLER (*(volatile unsigned char *)OWNER_MEM(0x133E))

static unsigned char owner_slot(unsigned char bit)
{
    unsigned char i;
    for (i = 0; i < OWNER_NPAGES; i++)
        if (OWNER_BUSY[i] & bit) return i + 1;
    return 0;
}

static unsigned char caller_slot(void)
{
    unsigned char i;
    for (i = 0; i < OWNER_NPAGES; i++)
        if ((OWNER_BUSY[i] & 1) && OWNER_PAGES[i] == OWNER_CALLER) return i + 1;
    return 0;
}

static unsigned char owner_allows(unsigned char bit, unsigned char op)
{
    unsigned char held = owner_slot(bit);
    if (held) {
        if (held != caller_slot()) return 0;
        return op != 2 && op != 12;
    }
    if (op == 1 || op == 9 || op == 10 || op == 11) return 1;
    if (op == 2 || op == 12) return caller_slot() != 0;
    return 0;
}

static void owner_claim(unsigned char bit)
{
    unsigned char slot = caller_slot();
    if (slot) OWNER_BUSY[slot - 1] |= bit;
}

static void owner_release(unsigned char bit)
{
    unsigned char slot = caller_slot();
    if (slot) OWNER_BUSY[slot - 1] &= (unsigned char)~bit;
}

#endif
