#include <assert.h>
#include <stdio.h>
#include <string.h>

#define GB_PCW 1
#define GB_NET_PCW_TEST 1
#define PN_MAX_PAYLOAD 96
#define PN_HOST_MAX 47

static unsigned char serial_present(void);
static void serial_drain(void);
static void serial_set_divisor(unsigned char div);
static unsigned int serial_recv(unsigned char *buf, unsigned int max);
static unsigned char serial_send(const unsigned char *buf, unsigned int len);
#include "gbnet_pcw.h"

static unsigned char rx_wire[512], tx_frame[256];
static unsigned int rx_head, rx_tail, tx_len;
static unsigned char tx_esc, reply_mode, last_pull;
static unsigned char opened_host[64], opened_host_len;

enum { REPLY_DATA, REPLY_IDLE, REPLY_CLOSED, REPLY_ERROR, REPLY_TIMEOUT,
       REPLY_EVENT_DATA };

static void queue_byte(unsigned char b)
{
    assert(rx_tail < sizeof(rx_wire));
    rx_wire[rx_tail++] = b;
}

static void queue_escaped(unsigned char b)
{
    if (b == PN_END) { queue_byte(PN_ESC); queue_byte(PN_ESC_END); }
    else if (b == PN_ESC) { queue_byte(PN_ESC); queue_byte(PN_ESC_ESC); }
    else queue_byte(b);
}

static void queue_frame(unsigned char op, unsigned char seq,
                        unsigned char channel, const unsigned char *body,
                        unsigned char len)
{
    unsigned char frame[80], i;
    unsigned int crc;
    frame[0] = PN_VERSION; frame[1] = op; frame[2] = seq;
    frame[3] = channel; frame[4] = len; frame[5] = 0;
    for (i = 0; i < len; i++) frame[6 + i] = body[i];
    crc = pn_crc16(frame, (unsigned int)(6 + len));
    frame[6 + len] = (unsigned char)crc;
    frame[7 + len] = (unsigned char)(crc >> 8);
    queue_byte(PN_END);
    for (i = 0; i < (unsigned char)(8 + len); i++) queue_escaped(frame[i]);
    queue_byte(PN_END);
}

static void answer_request(void)
{
    unsigned char body[65], op, seq, len;
    unsigned int crc;
    assert(tx_len >= 8 && tx_frame[0] == PN_VERSION);
    len = tx_frame[4];
    assert(tx_frame[5] == 0 && tx_len == (unsigned int)(8 + len));
    crc = pn_crc16(tx_frame, (unsigned int)(6 + len));
    assert(tx_frame[6 + len] == (unsigned char)crc);
    assert(tx_frame[7 + len] == (unsigned char)(crc >> 8));
    op = tx_frame[1]; seq = tx_frame[2];
    body[0] = PN_STATUS_OK;
    if (op == PN_OP_TCP_OPEN) {
        opened_host_len = tx_frame[6];
        assert(opened_host_len <= PN_HOST_MAX);
        memcpy(opened_host, tx_frame + 7, opened_host_len);
        opened_host[opened_host_len] = 0;
        body[1] = 2;
        queue_frame(PN_OP_ACK, seq, 0, body, 2);
    } else if (op == PN_OP_TCP_RECV) {
        last_pull = tx_frame[6];
        if (reply_mode == REPLY_TIMEOUT) return;
        if (reply_mode == REPLY_EVENT_DATA) {
            unsigned char event = PN_EVT_TCP_CLOSED;
            queue_frame(PN_OP_EVENT, 0, 2, &event, 1);
        }
        if (reply_mode == REPLY_CLOSED) body[0] = PN_STATUS_BAD_CHANNEL;
        if (reply_mode == REPLY_ERROR) body[0] = PN_STATUS_IO_ERROR;
        if (reply_mode == REPLY_DATA || reply_mode == REPLY_EVENT_DATA) {
            body[1] = 'A'; body[2] = 'B';
            queue_frame(PN_OP_ACK, seq, 2, body, 3);
        } else queue_frame(PN_OP_ACK, seq, 2, body, 1);
    } else queue_frame(PN_OP_ACK, seq, tx_frame[3], body, 1);
}

static unsigned char serial_present(void) { return 1; }
static void serial_drain(void) { rx_head = rx_tail = 0; }
static void serial_set_divisor(unsigned char div) { (void)div; }

static unsigned int serial_recv(unsigned char *buf, unsigned int max)
{
    if (!max || rx_head == rx_tail) return 0;
    *buf = rx_wire[rx_head++];
    if (rx_head == rx_tail) rx_head = rx_tail = 0;
    return 1;
}

static unsigned char serial_send(const unsigned char *buf, unsigned int len)
{
    unsigned int i;
    for (i = 0; i < len; i++) {
        unsigned char b = buf[i];
        if (b == PN_END) {
            if (tx_len) answer_request();
            tx_len = 0; tx_esc = 0;
        } else if (b == PN_ESC) tx_esc = 1;
        else {
            if (tx_esc) {
                assert(b == PN_ESC_END || b == PN_ESC_ESC);
                b = b == PN_ESC_END ? PN_END : PN_ESC;
                tx_esc = 0;
            }
            assert(tx_len < sizeof(tx_frame));
            tx_frame[tx_len++] = b;
        }
    }
    return 1;
}

int main(void)
{
    unsigned char buf[128];
    char long_host[64];
    unsigned int n;
    memset(long_host, 'X', sizeof(long_host));
    long_host[sizeof(long_host) - 1] = 0;
    assert(gb_net_init(0) && gb_net_open());
    assert(!gb_net_connect_host(long_host, 23));
    assert(gb_net_connect_host("aardwolf.org", 23));
    assert(!strcmp((char *)opened_host, "aardwolf.org"));
    assert(gb_net_connected());
    assert(!gb_net_send(buf, PN_MAX_PAYLOAD + 1));
    reply_mode = REPLY_DATA;
    n = gb_net_recv(buf, sizeof(buf));
    assert(n == 2 && buf[0] == 'A' && buf[1] == 'B');
    assert(last_pull == PN_PULL_CHUNK && gb_net_recv_status() == GB_NET_RX_DATA);
    n = gb_net_recv(buf, 1);
    assert(n == 1 && buf[0] == 'A' && last_pull == 1);
    reply_mode = REPLY_IDLE;
    assert(!gb_net_recv(buf, sizeof(buf)) && gb_net_recv_status() == GB_NET_RX_IDLE);
    reply_mode = REPLY_TIMEOUT;
    assert(!gb_net_recv(buf, sizeof(buf)) && gb_net_recv_status() == GB_NET_RX_TIMEOUT);
    reply_mode = REPLY_EVENT_DATA;
    assert(gb_net_recv(buf, sizeof(buf)) == 2 && gb_net_recv_status() == GB_NET_RX_DATA);
    assert(!gb_net_recv(buf, sizeof(buf)) && gb_net_recv_status() == GB_NET_RX_CLOSED);
    gb_net_close();
    assert(!gb_net_connected());
    assert(gb_net_connect_host("again", 23));
    reply_mode = REPLY_ERROR;
    assert(!gb_net_recv(buf, sizeof(buf)) && gb_net_recv_status() == GB_NET_RX_ERROR);
    assert(!gb_net_connected());
    gb_net_close();
    assert(gb_net_connect_host("again", 23));
    reply_mode = REPLY_CLOSED;
    assert(!gb_net_recv(buf, sizeof(buf)) && gb_net_recv_status() == GB_NET_RX_CLOSED);
    gb_net_close();
    puts("PCW PerryNet socket contract: OK");
    return 0;
}
