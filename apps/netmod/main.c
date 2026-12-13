#include "gb.h"
#include "gbnet_agon.h"
#include "../browser/agon_ram.h"
#include <string.h>

#define OP (*(volatile unsigned char *)0x1700)
#define COUNT (*(volatile unsigned int *)0x1702)
#define RESULT (*(volatile unsigned char *)0x1704)
#define PORT (*(volatile unsigned int *)0x1706)
#define DATA ((unsigned char *)0x1708)
#define OWNER (*(volatile unsigned char *)0x1e78)
#define ACTIVE (*(volatile unsigned char *)0x1e79)
#define SLOT (*(volatile unsigned char *)0x17e6)
#define CACHED (*(volatile unsigned char *)0x1e77)
#define STATE_OFF 0x7d00U
#define STATE_BYTES 256U
#define STORE_PAGE ((void (*)(unsigned char))0xa03c)
#ifdef GB_AGON_PN
#define BACKEND 0
#else
#define BACKEND 1
#endif

static unsigned char state_restore(void)
{
    if (!(CACHED & (1U << (SLOT * 2U + BACKEND)))) return 1;
    return browser_agon_ram_read(STATE_OFF + BACKEND * STATE_BYTES,
                                 (void *)0x7000, STATE_BYTES);
}

static void state_save(void)
{
    if (browser_agon_ram_write(STATE_OFF + BACKEND * STATE_BYTES,
                               (const void *)0x7000, STATE_BYTES))
        CACHED |= (unsigned char)(1U << (SLOT * 2U + BACKEND));
}

void main(void)
{
    unsigned char op, slot, ip[4];
    unsigned int n;
    RESULT = 0;
    op = OP; slot = SLOT;
    if (slot >= 3) return;
    /* Cache the clean, catalogue-checked page before restoring guest data.
     * The crt0 entry will initialise it again on each subsequent call. */
    if (!(CACHED & (0x40U << BACKEND))) {
        STORE_PAGE(10 + BACKEND);
        CACHED |= 0x40U << BACKEND;
    }
    if (!state_restore()) return;
    if (op == 1) {
        if (OWNER != 255 && (OWNER != slot || ACTIVE != BACKEND)) goto done;
        OWNER = slot;
        ACTIVE = BACKEND;
        RESULT = gb_net_init(DATA);
        goto done;
    }
    if (OWNER != slot || ACTIVE != BACKEND) goto done;
    switch (op) {
    case 2: RESULT = gb_net_open(); break;
    case 3: memcpy(ip, DATA, 4); RESULT = gb_net_connect(ip, PORT); break;
    case 4: RESULT = gb_net_send(DATA, COUNT); break;
    case 5:
        n = COUNT;
        if (n > 128) n = 128;
        COUNT = gb_net_recv(DATA, n);
        RESULT = gb_net_recv_status();
        break;
    case 6: gb_net_close(); RESULT = 1; break;
    case 7: COUNT = gb_net_rxavail(); RESULT = 1; break;
    case 8: RESULT = gb_net_connected(); break;
    case 9:
        RESULT = gb_net_resolve((const char *)DATA, ip);
        if (RESULT) memcpy(DATA, ip, 4);
        break;
    case 10: RESULT = gb_net_connect_host((const char *)DATA, PORT); break;
    case 11: RESULT = gb_agon_net_error(); break;
    case 12: *(unsigned long *)DATA = gb_agon_net_baud(); RESULT = 1; break;
    case 13: RESULT = gb_agon_net_rejoin(); break;
    case 14:
        gb_agon_net_shutdown();
        OWNER = 255;
        RESULT = 1;
        break;
    case 16: RESULT = gb_net_device(DATA[0], COUNT); break;
    }
done:
    state_save();
}
