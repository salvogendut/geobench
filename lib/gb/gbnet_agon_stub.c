/* App-side ABI for the cached Agon UART network modules. The #1700 transfer
 * block is shared with other synchronous helpers but never used concurrently. */
#include "gb.h"
#include "gbnet_agon.h"
#include <string.h>

#define OP (*(volatile unsigned char *)0x1700)
#define COUNT (*(volatile unsigned int *)0x1702)
#define RESULT (*(volatile unsigned char *)0x1704)
#define PORT (*(volatile unsigned int *)0x1706)
#define DATA ((unsigned char *)0x1708)
#define CHUNK 192U
static unsigned char recv_status = GB_NET_RX_IDLE;
static const char pn_path[] = "/GBENCH/GBNETPN.MOD";
static const char at_path[] = "/GBENCH/GBNETAT.MOD";

static unsigned char call_module(void) __naked
{
__asm
    ld a,(0x1e78)
    ld b,a
    ld a,(0x17e6)
    cp b
    jr nz,09001$
    ld a,(0x1e79)
    jr 09002$
09001$:
    ld a,(0x1e75)
09002$:
    or a
    ld a,(0x1e77)
    jr nz,09004$
    ld hl,#_pn_path
    bit 6,a
    jr z,09003$
    ld a,#0x4a
    jp 0x000f
09004$:
    ld hl,#_at_path
    bit 7,a
    jr z,09003$
    ld a,#0x4b
    jp 0x000f
09003$:
    ld a,#0x40
    call 0x80bd
    ret
__endasm;
}

unsigned char gb_agon_net_backend(void)
{
    volatile unsigned char *owner = (volatile unsigned char *)0x1e78;
    return *owner == *(volatile unsigned char *)0x17e6 ?
        *(volatile unsigned char *)0x1e79 : *(volatile unsigned char *)0x1e75;
}

unsigned char gb_net_set_backend(unsigned char backend)
{
    return backend == GB_NET_BACKEND_DEFAULT ||
        backend == (gb_agon_net_backend() ? GB_NET_BACKEND_NATIVE : GB_NET_BACKEND_PERRYNET);
}

unsigned char gb_net_init(const unsigned char *cfg22)
{
    OP=1;
    if (cfg22) memcpy(DATA,cfg22,22);
    else memset(DATA,0,22);
    recv_status=call_module()?GB_NET_RX_IDLE:GB_NET_RX_ERROR;
    return RESULT;
}

unsigned char gb_net_open(void) { OP=2; return call_module(); }

unsigned char gb_net_connect(const unsigned char *ip,unsigned int port)
{
    if (!ip) return 0;
    memcpy(DATA,ip,4); PORT=port; OP=3;
    return call_module();
}

unsigned char gb_net_connect_host(const char *host,unsigned int port)
{
    unsigned int n;
    if (!host) return 0;
    n=strlen(host);
    if (!n || n>=CHUNK) return 0;
    memcpy(DATA,host,n+1); PORT=port; OP=10;
    return call_module();
}

unsigned char gb_net_resolve(const char *host,unsigned char *ip4)
{
    unsigned int n;
    if (!host || !ip4) return 0;
    n=strlen(host);
    if (!n || n>=CHUNK) return 0;
    memcpy(DATA,host,n+1); OP=9;
    if (!call_module()) return 0;
    memcpy(ip4,DATA,4);
    return 1;
}

unsigned char gb_net_send(const unsigned char *buf,unsigned int len)
{
    unsigned int n;
    if (!buf || len>GB_NET_MAXIO) return 0;
    while(len) {
        n=len>CHUNK?CHUNK:len;
        memcpy(DATA,buf,n); COUNT=n; OP=4;
        if (!call_module()) return 0;
        buf+=n; len-=n;
    }
    return 1;
}

unsigned int gb_net_recv(unsigned char *buf,unsigned int maxlen)
{
    unsigned int n;
    if (!buf || !maxlen) { recv_status=GB_NET_RX_IDLE; return 0; }
    COUNT=maxlen>CHUNK?CHUNK:maxlen;
    OP=5;
    recv_status=call_module();
    if (!recv_status) recv_status=GB_NET_RX_ERROR;
    n=COUNT;
    if (recv_status!=GB_NET_RX_DATA || n>CHUNK || n>maxlen) return 0;
    memcpy(buf,DATA,n);
    return n;
}

unsigned char gb_net_recv_status(void) { return recv_status; }
unsigned int gb_net_rxavail(void) { OP=7; call_module(); return COUNT; }
unsigned char gb_net_connected(void) { OP=8; return call_module(); }
void gb_net_close(void) { OP=6; call_module(); recv_status=GB_NET_RX_CLOSED; }
unsigned char gb_net_device(unsigned char op,unsigned int arg)
{
    OP=16; DATA[0]=op; COUNT=arg;
    return call_module();
}
unsigned char gb_agon_net_error(void) { OP=11; return call_module(); }
unsigned long gb_agon_net_baud(void)
{
    unsigned long baud;
    OP=12;
    if (!call_module()) return 0;
    memcpy(&baud,DATA,4);
    return baud;
}
unsigned char gb_agon_net_rejoin(void) { OP=13; return call_module(); }
void gb_agon_net_shutdown(void)
{
    /* A failed attempt or disconnect may already have released UART1. */
    if (*(volatile unsigned char *)0x1e78 != *(volatile unsigned char *)0x17e6) return;
    OP=14;
    call_module();
}
