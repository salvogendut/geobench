/* gbnet_stub.c - app-side stubs for the paged networking module (#238/#259).
 *
 * Apps that want networking link this (build_capp NET=1). Each gb_net_* call marshals an
 * op + args into the fixed low-RAM GBNET block and calls gb_net() (the GB_NET kernel
 * call), which pages in the backend module selected by the kernel. Mirrors gbui_stub.c.
 * Buffers cross via the #2200 low-RAM data region (shared with the file-write modules,
 * mutually exclusive). The app-visible driver is one TCP socket. */
#include "gb.h"
#include <string.h>

#ifdef GB_NET_HOST_TEST
#include <stdint.h>
extern unsigned char gbnet_test_ram[];
#define NET_MEM(a) (gbnet_test_ram + (a))
#define NET_WORD uint16_t
#else
#define NET_MEM(a) ((volatile unsigned char *)(a))
#define NET_WORD unsigned int
#endif
#define GBNET_OP   (*(volatile unsigned char *)NET_MEM(0x1490))
#define GBNET_RES  (*(volatile unsigned char *)NET_MEM(0x1491))
#define GBNET_RES2 (*(volatile NET_WORD *)NET_MEM(0x1492))
#define GBNET_IP   ((unsigned char *)NET_MEM(0x1494))
#define GBNET_PORT (*(volatile NET_WORD *)NET_MEM(0x1498))
#define GBNET_LEN  (*(volatile NET_WORD *)NET_MEM(0x149A))
#define GBNET_BUF  ((unsigned char *)NET_MEM(0x2200))
#define GBNET_DNS_MAX_HOST 239U                          /* M4 command packet ceiling */
#define GBNET_DNS_CACHE_MAX 63U                          /* current app URL/host limit */

extern unsigned char gb_net(void);   /* GB_NET trampoline -> GBNET_RES in A */

/* Per-app state: no resident kernel allocation. Keep one recently resolved
 * host for clients that stay on the configured backend. */
static unsigned char recv_status = GB_NET_RX_IDLE;
static unsigned char route_flag;
#ifndef GB_NET_SESSION
static unsigned char backend, socket_open;
#endif
#ifndef GB_NET_SESSION
static unsigned char dns_cache_valid;
static unsigned char dns_cache_ip[4];
static char dns_cache_host[GBNET_DNS_CACHE_MAX + 1];
#endif

static unsigned char net_call(void)
{
#if !defined(GB_PCW) && !defined(GB_AGON)
    GBNET_OP |= route_flag;
#endif
    return gb_net();
}

unsigned char gb_net_set_backend(unsigned char choice)
{
#ifndef GB_NET_SESSION
    if (choice > GB_NET_BACKEND_PERRYNET || (socket_open && choice != backend)) return 0;
    backend = choice;
    dns_cache_valid = 0;
#endif
#if !defined(GB_PCW) && !defined(GB_AGON)
    route_flag = choice != GB_NET_BACKEND_DEFAULT &&
        ((choice == GB_NET_BACKEND_PERRYNET) != (*NET_MEM(0x133D) != 0)) ? 0x80 : 0;
#endif
    return 1;
}

unsigned char gb_net_device(unsigned char command, unsigned int arg)
{
#ifndef GB_NET_SESSION
    if (command < 10 || command > 12) return 0;
#endif
    GBNET_LEN = arg;
    GBNET_OP = command;
    command = net_call();
#ifndef GB_NET_SESSION
    if ((GBNET_OP & 0x7f) == 12 && command == 1) socket_open = 1;
#endif
    return command;
}

/* gb_net_init: cfg22 = ip[4] mask[4] gw[4] dns[4] mac[6]. Returns 1 = chip ok. */
unsigned char gb_net_init(const unsigned char *cfg22)
{
    unsigned char i;
    for (i = 0; i < 22; i++) GBNET_BUF[i] = cfg22[i];
    GBNET_OP = 1;
    i = net_call();
    recv_status = i ? GB_NET_RX_IDLE : GB_NET_RX_ERROR;
    return i;
}

unsigned char gb_net_open(void)
{
    unsigned char ok;
    GBNET_OP = 2;
    ok = net_call();
#ifndef GB_NET_SESSION
    if (ok) socket_open = 1;
#endif
    recv_status = ok ? GB_NET_RX_IDLE : GB_NET_RX_ERROR;
    return ok;
}

unsigned char gb_net_connect(const unsigned char *ip, unsigned int port)
{
    unsigned char ok;
    GBNET_IP[0] = ip[0]; GBNET_IP[1] = ip[1]; GBNET_IP[2] = ip[2]; GBNET_IP[3] = ip[3];
    GBNET_PORT = port;
    GBNET_OP = 3;
    ok = net_call();
    if (!ok) gb_net_close();
    recv_status = ok ? GB_NET_RX_IDLE : GB_NET_RX_ERROR;
    return ok;
}

/* Return failure rather than silently reporting a truncated send as success. */
unsigned char gb_net_send(const unsigned char *buf, unsigned int len)
{
    if (len > GB_NET_MAXIO) return 0;
    memcpy(GBNET_BUF, buf, len);
    GBNET_LEN = len;
    GBNET_OP = 4;
    net_call();
    return GBNET_RES;
}

/* gb_net_recv: up to maxlen bytes into buf; returns bytes received (0 if none ready). */
unsigned int gb_net_recv(unsigned char *buf, unsigned int maxlen)
{
    unsigned int n;
    if (maxlen > GB_NET_MAXIO) maxlen = GB_NET_MAXIO;
    GBNET_LEN = maxlen;
    GBNET_OP = 5;
    net_call();
    n = GBNET_RES2;
    recv_status = GBNET_RES;
    if (recv_status < GB_NET_RX_DATA || recv_status > GB_NET_RX_ERROR)
        recv_status = n ? GB_NET_RX_DATA : GB_NET_RX_ERROR;
    if (n > maxlen) {
        recv_status = GB_NET_RX_ERROR;
        return 0;
    }
    if (!n && recv_status == GB_NET_RX_DATA) recv_status = GB_NET_RX_ERROR;
    if (recv_status != GB_NET_RX_DATA) return 0;
    memcpy(buf, GBNET_BUF, n);
    return n;
}

unsigned char gb_net_recv_status(void) { return recv_status; }

void gb_net_close(void)
{
    GBNET_OP = 6;
    net_call();
#ifndef GB_NET_SESSION
    socket_open = 0;
#endif
    recv_status = GB_NET_RX_CLOSED;
}

unsigned int gb_net_rxavail(void) { GBNET_OP = 7; net_call(); return GBNET_RES2; }

unsigned char gb_net_connected(void) { GBNET_OP = 8; return net_call(); }

/* gb_net_resolve: resolve a hostname to ip4[4] via DNS (UDP socket 1; uses the DNS
 * server from gb_net_init's cfg). Returns 1 = resolved, 0 = failed. Blocks (~seconds)
 * on a lost reply. Call after gb_net_init. */
unsigned char gb_net_resolve(const char *host, unsigned char *ip4)
{
    unsigned int i = 0;
#ifndef GB_NET_SESSION
    unsigned int j;
    if (dns_cache_valid) {
        while (i <= GBNET_DNS_CACHE_MAX && host[i] == dns_cache_host[i]) {
            if (!host[i]) {
                ip4[0] = dns_cache_ip[0]; ip4[1] = dns_cache_ip[1];
                ip4[2] = dns_cache_ip[2]; ip4[3] = dns_cache_ip[3];
                return 1;
            }
            i++;
        }
    }
    i = 0;
#endif
    while (host[i] && i < GBNET_DNS_MAX_HOST) {
        GBNET_BUF[i] = (unsigned char)host[i]; i++;
    }
    if (host[i]) return 0;
    GBNET_BUF[i] = 0;
    GBNET_OP = 9;
    if (!net_call()) return 0;
    ip4[0] = GBNET_IP[0]; ip4[1] = GBNET_IP[1]; ip4[2] = GBNET_IP[2]; ip4[3] = GBNET_IP[3];
#ifndef GB_NET_SESSION
    if (i <= GBNET_DNS_CACHE_MAX) {
        for (j = 0; j <= i; j++) dns_cache_host[j] = host[j];
        dns_cache_ip[0] = ip4[0]; dns_cache_ip[1] = ip4[1];
        dns_cache_ip[2] = ip4[2]; dns_cache_ip[3] = ip4[3];
        dns_cache_valid = 1;
    }
#endif
    return 1;
}
