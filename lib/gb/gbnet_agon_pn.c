/* PerryNet v1 socket transport for Agon UART1. Receive is host-pulled so the
 * ESP8266 never fills the UART FIFO while the VDP is drawing. */
#include "gb.h"
#include "agon_uart.h"
#include "gbnet_agon.h"
#include <string.h>

#define PN_END 0xC0
#define PN_ESC 0xDB
#define PN_ESC_END 0xDC
#define PN_ESC_ESC 0xDD
#define PN_PAYLOAD 128U
#define PN_FRAME (PN_PAYLOAD + 8U)
#define PN_READ 96U
#define PN_ACK 0x80
#define PN_EVENT 0x81
#define PN_OK 0
#define PN_BAD_CHANNEL 4
#define PN_NO_SLOT 5
#define PN_WIFI_DOWN 6
#define PN_CONNECT_FAILED 7
#define PN_TIMEOUT 0xff

static unsigned char frame[PN_FRAME];
static unsigned int frame_len;
static unsigned char started, escaped, overflow, seq, channel, connected;
static unsigned char uart_ready, socket_open, net_error, last_status;
static unsigned char rx_status = GB_NET_RX_IDLE;

static unsigned int crc16(const unsigned char *p, unsigned int n)
{
    unsigned int crc = 0xffff, i;
    unsigned char bit;
    for (i = 0; i < n; i++) {
        crc ^= (unsigned int)p[i] << 8;
        for (bit = 0; bit < 8; bit++)
            crc = (crc & 0x8000) ? (unsigned int)(((crc << 1) ^ 0x1021) & 0xffff)
                                 : (unsigned int)((crc << 1) & 0xffff);
    }
    return crc;
}

static unsigned char put(unsigned char b) { return gb_agon_uart_write(b); }

static unsigned char slip_put(unsigned char b)
{
    if (b == PN_END) return put(PN_ESC) && put(PN_ESC_END);
    if (b == PN_ESC) return put(PN_ESC) && put(PN_ESC_ESC);
    return put(b);
}

static unsigned char transmit(unsigned char op, unsigned char ch,
                              const unsigned char *data, unsigned int n)
{
    unsigned int i, crc;
    if (n > PN_PAYLOAD) return 0;
    if (!++seq) ++seq;
    frame[0] = 1; frame[1] = op; frame[2] = seq; frame[3] = ch;
    frame[4] = (unsigned char)n; frame[5] = (unsigned char)(n >> 8);
    if (n) memcpy(frame + 6, data, n);
    crc = crc16(frame, n + 6);
    frame[n + 6] = (unsigned char)crc;
    frame[n + 7] = (unsigned char)(crc >> 8);
    if (!put(PN_END)) return 0;
    for (i = 0; i < n + 8; i++) if (!slip_put(frame[i])) return 0;
    return put(PN_END) ? seq : 0;
}

static unsigned char read_frame(unsigned long start, unsigned int ticks)
{
    unsigned int c, n, crc;
    for (;;) {
        c = gb_agon_uart_read();
        if (c == 0xffffU) {
            if (gb_agon_uart_clock() - start >= ticks) return 0;
            continue;
        }
        if (c == PN_END) {
            if (started && !overflow && frame_len >= 8 && frame[0] == 1) {
                n = (unsigned int)frame[4] | ((unsigned int)frame[5] << 8);
                crc = (unsigned int)frame[frame_len - 2] |
                      ((unsigned int)frame[frame_len - 1] << 8);
                if (n <= PN_PAYLOAD && n + 8 == frame_len &&
                    crc16(frame, frame_len - 2) == crc) {
                    frame_len = 0; escaped = overflow = 0;
                    return 1;
                }
            }
            started = 1; frame_len = 0; escaped = overflow = 0;
            continue;
        }
        if (!started) continue;
        if (c == PN_ESC) { escaped = 1; continue; }
        if (escaped) {
            if (c == PN_ESC_END) c = PN_END;
            else if (c == PN_ESC_ESC) c = PN_ESC;
            else { overflow = 1; escaped = 0; continue; }
            escaped = 0;
        }
        if (frame_len < PN_FRAME) frame[frame_len++] = (unsigned char)c;
        else overflow = 1;
    }
}

static unsigned char wait_ack(unsigned char want, unsigned char ch, unsigned char *out,
                              unsigned int *out_len, unsigned int ticks)
{
    unsigned long start = gb_agon_uart_clock();
    unsigned int n;
    last_status = PN_TIMEOUT;
    while (read_frame(start, ticks)) {
        n = (unsigned int)frame[4] | ((unsigned int)frame[5] << 8);
        if (frame[1] == PN_EVENT && n && frame[3] == channel &&
            (frame[6] == 0x11 || frame[6] == 0x12)) {
            connected = 0;
            rx_status = frame[6] == 0x11 ? GB_NET_RX_CLOSED : GB_NET_RX_ERROR;
        }
        /* Sequence numbers wrap and restart for a new app. A late reply
         * from a Telnet channel must not answer the next app's DNS query. */
        if (frame[1] != PN_ACK || frame[2] != want || frame[3] != ch || !n) continue;
        last_status = frame[6];
        if (last_status != PN_OK) return 0;
        n--;
        if (out_len) {
            if (n > *out_len) n = *out_len;
            if (out && n) memcpy(out, frame + 7, n);
            *out_len = n;
        }
        return 1;
    }
    return 0;
}

static unsigned char command(unsigned char op, unsigned char ch,
                             const unsigned char *data, unsigned int n,
                             unsigned char *out, unsigned int *out_len,
                             unsigned int ticks)
{
    unsigned char want = transmit(op, ch, data, n);
    if (!want) last_status = PN_TIMEOUT;
    return want && wait_ack(want, ch, out, out_len, ticks);
}

static unsigned char wifi_connected(void)
{
    unsigned char reply[2];
    unsigned int n = sizeof reply;
    return command(0x14, 0, 0, 0, reply, &n, 120U) && n == 2 && reply[1];
}

unsigned char gb_net_init(const unsigned char *cfg22)
{
    unsigned char hello[4];
    unsigned int n = sizeof hello, i;
    (void)cfg22;
    if (uart_ready) gb_agon_uart_close();
    uart_ready = socket_open = connected = channel = 0;
    started = escaped = overflow = 0; frame_len = 0;
    rx_status = GB_NET_RX_IDLE;
    net_error = GB_AGON_NET_NO_PERRYNET;
    if (!gb_agon_uart_open(9600UL)) return 0;
    uart_ready = 1;
    for (i = 0; i < 64 && gb_agon_uart_read() != 0xffffU; i++) {}
    if (!command(0x01, 0, 0, 0, hello, &n, 120U) || n < 4 ||
        ((unsigned int)hello[2] | ((unsigned int)hello[3] << 8)) < PN_PAYLOAD)
        return 0;
    net_error = GB_AGON_NET_NO_WIFI;
    if (!wifi_connected()) return 0;
    net_error = GB_AGON_NET_OK;
    return 1;
}

unsigned char gb_net_set_backend(unsigned char backend)
{
    return backend == GB_NET_BACKEND_DEFAULT || backend == GB_NET_BACKEND_PERRYNET;
}

unsigned char gb_net_device(unsigned char op, unsigned int arg)
{
    (void)arg;
    return op == 0 ? net_error : 0;
}

unsigned char gb_net_resolve(const char *host, unsigned char *ip4)
{
    unsigned int n, cap = 4;
    if (!uart_ready || !host || !ip4) return 0;
    n = strlen(host);
    if (!n || n > 63) return 0;
    if (command(0x20, 0, (const unsigned char *)host, n, ip4, &cap, 1200U))
        return cap == 4;
    /* Resynchronise with a status query before retrying one transient
     * lookup. Never restart Wi-Fi or replay socket data on a DNS error. */
    if (last_status != PN_TIMEOUT && last_status != PN_CONNECT_FAILED) return 0;
    if (!wifi_connected()) {
        if (last_status == PN_OK) last_status = PN_WIFI_DOWN;
        return 0;
    }
    return command(0x20, 0, (const unsigned char *)host, n, ip4, &cap, 1200U) && cap == 4;
}

unsigned char gb_net_open(void)
{
    if (net_error) return 0;
    socket_open = 1; channel = connected = 0;
    return 1;
}

static unsigned char connect_address(const char *host, unsigned int port)
{
    unsigned char request[68], reply[1];
    unsigned int n, cap = 1;
    if (!socket_open || !host || !port) return 0;
    n = strlen(host);
    if (!n || n > 63) return 0;
    request[0] = (unsigned char)n;
    memcpy(request + 1, host, n);
    request[n + 1] = (unsigned char)port;
    request[n + 2] = (unsigned char)(port >> 8);
    request[n + 3] = 3; /* TCP_NODELAY and host-pulled receive */
    if (!command(0x30, 0, request, n + 4, reply, &cap, 1200U) || cap != 1)
        return 0;
    channel = reply[0]; connected = channel != 0;
    rx_status = connected ? GB_NET_RX_IDLE : GB_NET_RX_ERROR;
    return connected;
}

unsigned char gb_net_connect(const unsigned char *ip, unsigned int port)
{
    char host[16], *p = host;
    unsigned char i;
    if (!ip) return 0;
    for (i = 0; i < 4; i++) {
        unsigned char n = ip[i];
        if (i) *p++ = '.';
        if (n >= 100) { *p++ = '0' + n / 100; n %= 100; *p++ = '0' + n / 10; }
        else if (n >= 10) *p++ = '0' + n / 10;
        *p++ = '0' + n % 10;
    }
    *p = 0;
    return connect_address(host, port);
}

unsigned char gb_net_connect_host(const char *host, unsigned int port)
{
    unsigned char ip[4];
    return gb_net_resolve(host, ip) && gb_net_connect(ip, port);
}

unsigned char gb_net_send(const unsigned char *buf, unsigned int len)
{
    unsigned int n;
    if (!connected || !buf || len > GB_NET_MAXIO) return 0;
    while (len) {
        n = len > PN_PAYLOAD ? PN_PAYLOAD : len;
        if (!command(0x32, channel, buf, n, 0, 0, 1200U)) {
            rx_status = GB_NET_RX_ERROR; return 0;
        }
        buf += n; len -= n;
    }
    return 1;
}

unsigned int gb_net_recv(unsigned char *buf, unsigned int maxlen)
{
    unsigned char request[2];
    unsigned int n;
    if (!connected) { rx_status = GB_NET_RX_CLOSED; return 0; }
    if (!buf || !maxlen) { rx_status = GB_NET_RX_IDLE; return 0; }
    if (maxlen > PN_READ) maxlen = PN_READ;
    request[0] = (unsigned char)maxlen; request[1] = 0;
    n = maxlen;
    if (!command(0x35, channel, request, 2, buf, &n, 120U)) {
        if (last_status == PN_BAD_CHANNEL || !connected) {
            connected = 0; rx_status = GB_NET_RX_CLOSED;
        } else rx_status = last_status == PN_TIMEOUT ? GB_NET_RX_TIMEOUT : GB_NET_RX_ERROR;
        return 0;
    }
    rx_status = n ? GB_NET_RX_DATA : connected ? GB_NET_RX_IDLE : GB_NET_RX_CLOSED;
    return n;
}

unsigned char gb_net_recv_status(void) { return rx_status; }
unsigned int gb_net_rxavail(void) { return 0; }
unsigned char gb_net_connected(void) { return connected; }

void gb_net_close(void)
{
    /* No other app can open a socket until we release UART1. If only the
     * ACK was lost, the second close returns BAD_CHANNEL and we're done. */
    if (channel && !command(0x31, channel, 0, 0, 0, 0, 120U) &&
        last_status == PN_TIMEOUT)
        (void)command(0x31, channel, 0, 0, 0, 0, 120U);
    channel = socket_open = connected = 0;
    rx_status = GB_NET_RX_CLOSED;
}

unsigned char gb_agon_net_error(void)
{
    if (net_error) return net_error;
    if (last_status == PN_NO_SLOT) return GB_AGON_NET_NO_SLOT;
    if (last_status == PN_WIFI_DOWN) return GB_AGON_NET_NO_WIFI;
    if (last_status == PN_TIMEOUT) return GB_AGON_NET_TIMEOUT;
    return GB_AGON_NET_OK;
}
unsigned long gb_agon_net_baud(void) { return 9600UL; }

unsigned char gb_agon_net_rejoin(void)
{
    if (!uart_ready || connected ||
        !command(0x12, 0, 0, 0, 0, 0, 1200U)) return 0;
    net_error = GB_AGON_NET_NO_WIFI;
    return 1;
}

void gb_agon_net_shutdown(void)
{
    if (socket_open) gb_net_close();
    if (uart_ready) gb_agon_uart_close();
    uart_ready = connected = socket_open = 0;
}
