/* Browser transport: GBNET on CPC, PerryNet binary protocol on PCW.
 * The including unit provides host, port, socket_open, transport_rx_status,
 * and (on CPC) netcfg. */
#ifndef BROWSER_TR_HOST
#define BROWSER_TR_HOST host
#define BROWSER_TR_PORT port
#endif
#ifdef GB_PCW
#include "gbperrynet.h"

static volatile unsigned char ser_io;
static unsigned char pcw_ser_inited;

static void ser_in_data(void) __naked
{ __asm
    in a,(0xE0)
    ld (_ser_io),a
    ret
__endasm; }
static void ser_out_data(void) __naked
{ __asm
    ld a,(_ser_io)
    out (0xE0),a
    ret
__endasm; }
static void ser_in_status(void) __naked
{ __asm
    xor a
    out (0xE1),a
    in a,(0xE1)
    ld (_ser_io),a
    ret
__endasm; }
static void ser_out_ctrl(void) __naked
{ __asm
    ld a,(_ser_io)
    out (0xE1),a
    ret
__endasm; }
static void pit_out_tx(void) __naked
{ __asm
    ld a,(_ser_io)
    out (0xE4),a
    ret
__endasm; }
static void pit_out_rx(void) __naked
{ __asm
    ld a,(_ser_io)
    out (0xE5),a
    ret
__endasm; }
static void pit_out_ctrl(void) __naked
{ __asm
    ld a,(_ser_io)
    out (0xE7),a
    ret
__endasm; }

static void dart_wr(unsigned char reg, unsigned char val)
{
    ser_io = reg; ser_out_ctrl();
    ser_io = val; ser_out_ctrl();
}

static void serial_set_divisor(unsigned char div)
{
    ser_io = 0x36; pit_out_ctrl(); ser_io = div; pit_out_tx(); ser_io = 0; pit_out_tx();
    ser_io = 0x76; pit_out_ctrl(); ser_io = div; pit_out_rx(); ser_io = 0; pit_out_rx();
}

static void serial_hw_init(void)
{
    if (pcw_ser_inited) return;
    serial_set_divisor(13);
    ser_io = 0x18; ser_out_ctrl();
    dart_wr(4, 0x44); dart_wr(3, 0xC1); dart_wr(5, 0x68); dart_wr(1, 0x00);
    pcw_ser_inited = 1;
}

static unsigned char serial_present(void)
{
    serial_hw_init();
    ser_in_status();
    return (unsigned char)(ser_io != 0x7F && ser_io != 0xFF);
}

static void serial_drain(void)
{
    unsigned int budget = 2048, quiet = 60000;
    serial_hw_init();
    while (budget && quiet) {
        ser_in_status();
        if (ser_io & 1) { ser_in_data(); budget--; quiet = 60000; }
        else quiet--;
    }
}

static unsigned int serial_recv(unsigned char *buf, unsigned int max)
{
    unsigned int n = 0;
    while (n < max) {
        ser_in_status();
        if (!(ser_io & 1)) break;
        ser_in_data(); buf[n++] = ser_io;
    }
    return n;
}

static unsigned char serial_send(const unsigned char *buf, unsigned int len)
{
    unsigned int i;
    for (i = 0; i < len; i++) {
        unsigned int guard = 60000;
        unsigned char ready = 0;
        while (guard--) { ser_in_status(); if (ser_io & 4) { ready = 1; break; } }
        if (!ready) return 0;
        ser_io = buf[i]; ser_out_data();
    }
    return 1;
}

#define PN_MAX_PAYLOAD 256
#ifdef BROWSER_PCW_FRAME_BUFFER
#define PN_FRAME_BUFFER BROWSER_PCW_FRAME_BUFFER
#endif
#include "gbnet_pcw.h"

static unsigned char tr_init(void) { return gb_net_init(0); }
static unsigned char tr_resolve(void) { return 1; }
static unsigned char tr_connect(void)
{
    if (!gb_net_open()) return 0;
    socket_open = 1;
    return gb_net_connect_host(BROWSER_TR_HOST, BROWSER_TR_PORT);
}
static unsigned char tr_send(const unsigned char *buf, unsigned int len)
{
    return gb_net_send(buf, len);
}
static unsigned int tr_recv(unsigned char *buf, unsigned int max)
{
    unsigned int n = gb_net_recv(buf, max);
    transport_rx_status = gb_net_recv_status();
    return n;
}
static void tr_close(void)
{
    if (socket_open) gb_net_close();
    socket_open = 0;
    transport_rx_status = GB_NET_RX_CLOSED;
}
#else
static unsigned char ip[4];
static unsigned char ip_part, ip_octet, ip_digit, ip_twice, ip_eight;

static unsigned char parse_ip(const char *s, unsigned char *out)
{
    for (ip_part = 0; ip_part < 4; ip_part++) {
        if (*s < '0' || *s > '9') return 0;
        ip_octet = 0;
        while (*s >= '0' && *s <= '9') {
            ip_digit = (unsigned char)(*s++ - '0');
            if (ip_octet > 25 || (ip_octet == 25 && ip_digit > 5)) return 0;
            ip_twice = (unsigned char)(ip_octet + ip_octet);
            ip_eight = (unsigned char)(ip_twice + ip_twice);
            ip_eight = (unsigned char)(ip_eight + ip_eight);
            ip_octet = (unsigned char)(ip_eight + ip_twice + ip_digit);
        }
        out[ip_part] = ip_octet;
        if (ip_part < 3 && *s++ != '.') return 0;
    }
    return (unsigned char)(*s == 0);
}

static unsigned char tr_init(void) { return gb_net_init(netcfg); }
static unsigned char tr_resolve(void)
{
    if (parse_ip(BROWSER_TR_HOST, ip)) return 1;
    return gb_net_resolve(BROWSER_TR_HOST, ip);
}
static unsigned char tr_connect(void)
{
    if (!gb_net_open()) return 0;
    socket_open = 1;
    return gb_net_connect(ip, BROWSER_TR_PORT);
}
static unsigned char tr_send(const unsigned char *buf, unsigned int len)
{
    return gb_net_send(buf, len);
}
static unsigned int tr_recv(unsigned char *buf, unsigned int max)
{
    unsigned int n = gb_net_recv(buf, max);
    transport_rx_status = gb_net_recv_status();
    return n;
}
static void tr_close(void)
{
    if (socket_open) gb_net_close();
    socket_open = 0;
    transport_rx_status = GB_NET_RX_CLOSED;
}
#endif
