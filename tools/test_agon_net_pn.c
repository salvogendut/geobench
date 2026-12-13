#include "gb.h"
#include "agon_uart.h"
#include "gbnet_agon.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static unsigned char incoming[8192], outgoing[520], data[256], sent[512];
static unsigned int in_head, in_tail, out_len, sent_len, data_pos, data_len;
static unsigned char out_started, out_escape, wifi_up, module_present, sock;
static unsigned char corrupt_next, send_count, recv_count, open_count, close_after_data;
static unsigned char fail_open;
static unsigned char close_count, drop_close, drop_close_ack;
static unsigned char lookups, drop_dns, fail_dns, stale_channel;
static unsigned long baud, tick;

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

static void queue_byte(unsigned char c)
{
    assert(in_tail < sizeof incoming);
    incoming[in_tail++] = c;
}

static void queue_slip(unsigned char c)
{
    if (c == 0xc0) { queue_byte(0xdb); queue_byte(0xdc); }
    else if (c == 0xdb) { queue_byte(0xdb); queue_byte(0xdd); }
    else queue_byte(c);
}

static void reply_frame(unsigned char op, unsigned char seq,
                        unsigned char ch, const unsigned char *p, unsigned int n)
{
    unsigned char b[520];
    unsigned int i, crc;
    assert(n <= 512);
    b[0] = 1; b[1] = op; b[2] = seq; b[3] = ch;
    b[4] = (unsigned char)n; b[5] = (unsigned char)(n >> 8);
    if (n) memcpy(b + 6, p, n);
    crc = crc16(b, n + 6);
    if (corrupt_next) { crc ^= 1; corrupt_next = 0; }
    b[n + 6] = (unsigned char)crc; b[n + 7] = (unsigned char)(crc >> 8);
    queue_byte(0xc0);
    for (i = 0; i < n + 8; i++) queue_slip(b[i]);
    queue_byte(0xc0);
}

static void reply(unsigned char seq, unsigned char ch,
                  unsigned char status, const unsigned char *p, unsigned int n)
{
    unsigned char b[512];
    b[0] = status;
    if (n) memcpy(b + 1, p, n);
    reply_frame(0x80, seq, ch, b, n + 1);
}

static void process(void)
{
    static const unsigned char hello[] = {0, 4, 0, 2, 8, 2};
    static const unsigned char ip[] = {93, 184, 215, 14};
    unsigned char b[128], op, seq, ch;
    unsigned int n, ask, got, crc;
    assert(out_len >= 8 && outgoing[0] == 1);
    n = (unsigned int)outgoing[4] | ((unsigned int)outgoing[5] << 8);
    assert(n + 8 == out_len);
    crc = (unsigned int)outgoing[n + 6] | ((unsigned int)outgoing[n + 7] << 8);
    assert(crc == crc16(outgoing, n + 6));
    op = outgoing[1]; seq = outgoing[2]; ch = outgoing[3];
    switch (op) {
    case 0x01: reply(seq, ch, 0, hello, sizeof hello); break;
    case 0x14:
        b[0] = 3; b[1] = wifi_up;
        reply(seq, ch, 0, b, 2); break;
    case 0x12:
        wifi_up = 1; reply(seq, ch, 0, 0, 0); break;
    case 0x20:
        assert(n == 11 && !memcmp(outgoing + 6, "example.com", 11));
        lookups++;
        if (drop_dns) { drop_dns--; break; }
        if (fail_dns) { fail_dns--; reply(seq, ch, 7, 0, 0); break; }
        if (stale_channel) reply(seq, 1, 0, (const unsigned char *)"late", 4);
        reply(seq, ch, 0, ip, 4); break;
    case 0x30:
        assert(n >= 4 && (unsigned int)outgoing[6] + 4U == n &&
               outgoing[9 + outgoing[6]] == 3);
        assert(outgoing[6] == 13 &&
               !memcmp(outgoing + 7, "93.184.215.14", 13));
        if (fail_open) { reply(seq, ch, fail_open, 0, 0); break; }
        assert(!sock); sock = 1; open_count++;
        /* Channel, local IPv4 and local port, as returned by the ESP8266. */
        b[0] = sock; memcpy(b+1, "\xc0\xa8\x00\x17\xdb\xc0", 6);
        reply(seq, ch, 0, b, 7); break;
    case 0x32:
        assert(sock == ch && sent_len + n <= sizeof sent);
        memcpy(sent + sent_len, outgoing + 6, n);
        sent_len += n; send_count++;
        b[0] = (unsigned char)n; b[1] = (unsigned char)(n >> 8);
        reply(seq, ch, 0, b, 2); break;
    case 0x35:
        assert(n == 2);
        if (!sock) { reply(seq, ch, 4, 0, 0); break; }
        assert(ch == sock);
        ask = (unsigned int)outgoing[6] | ((unsigned int)outgoing[7] << 8);
        assert(ask <= 96);
        got = data_len - data_pos;
        if (got > ask) got = ask;
        reply(seq, ch, 0, data + data_pos, got);
        data_pos += got; recv_count++;
        if (close_after_data && data_pos == data_len) {
            b[0] = 0x11;
            reply_frame(0x81, 0, ch, b, 1);
            sock = 0;
        }
        break;
    case 0x31:
        close_count++;
        if (drop_close) { drop_close--; break; }
        if (drop_close_ack) { drop_close_ack--; sock = 0; break; }
        if (ch != sock) reply(seq, ch, 4, 0, 0);
        else { sock = 0; reply(seq, ch, 0, 0, 0); }
        break;
    default: assert(0);
    }
}

unsigned char gb_agon_uart_open(unsigned long b) { baud = b; return 1; }
void gb_agon_uart_close(void) { baud = 0; }
unsigned int gb_agon_uart_read(void)
{
    if (in_head < in_tail) return incoming[in_head++];
    in_head = in_tail = 0;
    return 0xffffU;
}
unsigned char gb_agon_uart_write(unsigned char c)
{
    if (!module_present || baud != 9600UL) return 1;
    if (c == 0xc0) {
        if (out_started && out_len) process();
        out_started = 1; out_len = out_escape = 0;
    } else if (out_started) {
        if (c == 0xdb) { out_escape = 1; return 1; }
        if (out_escape) {
            c = c == 0xdc ? 0xc0 : 0xdb;
            out_escape = 0;
        }
        assert(out_len < sizeof outgoing);
        outgoing[out_len++] = c;
    }
    return 1;
}
unsigned long gb_agon_uart_clock(void) { return tick++; }

static void reset(void)
{
    unsigned int i;
    in_head = in_tail = out_len = sent_len = data_pos = 0;
    send_count = recv_count = open_count = sock = 0;
    out_started = out_escape = corrupt_next = close_after_data = fail_open = 0;
    lookups = drop_dns = fail_dns = stale_channel = 0;
    close_count = drop_close = drop_close_ack = 0;
    wifi_up = module_present = 1; tick = 0;
    for (i = 0; i < sizeof data; i++) data[i] = (unsigned char)(i ^ 0xc0);
    data_len = sizeof data;
}

int main(void)
{
    unsigned char ip[4], got[256], tx[200];
    unsigned int n, total = 0, i;
    reset();
    assert(gb_net_set_backend(GB_NET_BACKEND_PERRYNET));
    assert(!gb_net_set_backend(GB_NET_BACKEND_NATIVE));
    assert(gb_net_init(0));
    assert(gb_agon_net_baud() == 9600UL);
    assert(gb_net_resolve("example.com", ip));
    assert(ip[0] == 93 && ip[1] == 184 && ip[2] == 215 && ip[3] == 14);
    assert(gb_net_open() && gb_net_connect(ip, 80));
    assert(open_count == 1);
    for (i = 0; i < sizeof tx; i++) tx[i] = (unsigned char)(i ^ 0xdb);
    assert(gb_net_send(tx, sizeof tx));
    assert(send_count == 2 && sent_len == sizeof tx && !memcmp(sent, tx, sizeof tx));
    while ((n = gb_net_recv(got + total, sizeof got - total))) total += n;
    assert(total == sizeof data && !memcmp(got, data, sizeof data));
    assert(gb_net_recv_status() == GB_NET_RX_IDLE && recv_count >= 3);
    gb_net_close();
    assert(!gb_net_connected() && gb_net_recv_status() == GB_NET_RX_CLOSED);
    gb_agon_net_shutdown();

    reset(); data_len = 3; close_after_data = 1;
    assert(gb_net_init(0) && gb_net_open());
    assert(gb_net_connect_host("example.com", 80));
    assert(gb_net_recv(got, sizeof got) == 3);
    assert(gb_net_recv_status() == GB_NET_RX_DATA);
    assert(!gb_net_recv(got, sizeof got));
    assert(gb_net_recv_status() == GB_NET_RX_CLOSED && !gb_net_connected());
    gb_agon_net_shutdown();

    reset(); wifi_up = 0;
    assert(!gb_net_init(0) && gb_agon_net_error() == GB_AGON_NET_NO_WIFI);
    assert(gb_agon_net_rejoin());
    assert(gb_net_init(0));
    gb_agon_net_shutdown();

    reset();
    assert(gb_net_init(0));
    corrupt_next = 1;
    assert(gb_net_resolve("example.com", ip) && lookups == 2);
    drop_dns = 2;
    assert(!gb_net_resolve("example.com", ip));
    assert(lookups == 4 && gb_agon_net_error() == GB_AGON_NET_TIMEOUT);
    fail_dns = 2;
    assert(!gb_net_resolve("example.com", ip) && lookups == 6);
    assert(gb_agon_net_error() == GB_AGON_NET_OK); /* caller reports DNS */
    fail_dns = 1; wifi_up = 0;
    assert(!gb_net_resolve("example.com", ip) && lookups == 7);
    assert(gb_agon_net_error() == GB_AGON_NET_NO_WIFI);
    gb_agon_net_shutdown();
    for (i = 0; i < 2; ++i) {
        reset();
        assert(gb_net_init(0) && gb_net_open() && gb_net_connect(ip, 23));
        if (i) drop_close_ack = 1;
        else drop_close = 1;
        gb_agon_net_shutdown();
        assert(!baud && !sock && close_count == 2);
        assert(gb_net_init(0));
        stale_channel = fail_dns = 1;
        assert(gb_net_resolve("example.com", ip) && lookups == 2);
        assert(!memcmp(ip, "\x5d\xb8\xd7\x0e", 4));
        gb_agon_net_shutdown();
    }
    for (i = 5; i <= 7; ++i) {
        fail_open = (unsigned char)i;
        assert(gb_net_init(0) && gb_net_resolve("example.com", ip) && gb_net_open());
        assert(!gb_net_connect(ip, 80));
        if (i == 5) assert(gb_agon_net_error() == GB_AGON_NET_NO_SLOT);
        if (i == 6) assert(gb_agon_net_error() == GB_AGON_NET_NO_WIFI);
        gb_agon_net_shutdown();
        assert(!baud && !sock);
    }
    fail_open = 0;
    assert(gb_net_init(0) && gb_net_resolve("example.com", ip) && gb_net_open());
    assert(gb_net_connect(ip, 80));
    gb_agon_net_shutdown();
    assert(!baud && !sock);

    reset(); module_present = 0;
    assert(!gb_net_init(0) && gb_agon_net_error() == GB_AGON_NET_NO_PERRYNET);
    gb_agon_net_shutdown();

    reset(); corrupt_next = 1;
    assert(!gb_net_init(0) && gb_agon_net_error() == GB_AGON_NET_NO_PERRYNET);
    gb_agon_net_shutdown();
    puts("Agon PerryNet transcripts: PASS");
    return 0;
}
