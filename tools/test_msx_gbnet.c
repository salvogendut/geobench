/* Exercise the real MSX gb_net_* implementation with a register-level UNAPI. */
#include <assert.h>
#include <string.h>

#define GB_MSX2 1
#define GB_NET_UNAPI_TEST 1
#include "../lib/gb/gb.h"

static volatile unsigned char test_extbio_arg[7];
static volatile unsigned char test_net_buf[GB_NET_MAXIO];
#define EXTBIO_ARG test_extbio_arg
#define GBNET_BUF test_net_buf
#include "../lib/gb/gbnet_unapi_stub.c"

static unsigned char present = 1, mapped, state, rx_error;
static unsigned char rx_data[1200], tx_data[GB_NET_MAXIO];
static unsigned int rx_len, rx_pos, tx_len, recv_max;
static unsigned int waits, aborts, sends, dns_queries, dns_polls;
static unsigned char block_send_once;

static void extbio_call(unsigned char fn, unsigned int bc,
                        unsigned int de, unsigned int hl)
{
    (void)bc; (void)hl;
    assert(de == 0x2222);
    assert(memcmp((const void *)test_extbio_arg, "TCP/IP", 6) == 0);
    if (fn == 0) gbua_bc = present ? 0x0100 : 0;
    else if (fn == 1) {
        gbua_a = 2;
        gbua_bc = 0x0300;
        gbua_hl = mapped ? 0x4000 : 0xC100;
    } else {
        assert(fn == 0xFF);
        gbua_hl = 0xC200;
    }
}

static unsigned char unapi_call(unsigned char fn, unsigned int bc,
                                unsigned int de, unsigned int hl)
{
    unsigned int i, n;
    switch (fn) {
    case 0:
        gbua_de = 0x0100;
        return ERR_OK;
    case TCPIP_GET_CAPAB:
        assert(bc == 0x0100);
        gbua_hl = 0x0008;
        return ERR_OK;
    case TCPIP_DNS_Q:
        assert(hl == 0x2200);
        assert(strcmp((const char *)test_net_buf, "example.com") == 0);
        dns_queries++;
        dns_polls = 0;
        return ERR_OK;
    case TCPIP_DNS_S:
        gbua_bc = ++dns_polls == 1 ? 0x0100 : 0x0200;
        gbua_hl = 0xB85D; /* 93.184 */
        gbua_de = 0x0ED7; /* 215.14 */
        return ERR_OK;
    case TCPIP_TCP_OPEN:
        assert(hl == 0x2200 && test_net_buf[0] == 93);
        assert(test_net_buf[4] == 80 && test_net_buf[5] == 0);
        state = TCP_SYN_SENT;
        gbua_bc = 0x0500;
        return ERR_OK;
    case TCPIP_TCP_STATE:
        assert(bc == 0x0500);
        gbua_bc = (unsigned int)state << 8;
        gbua_hl = rx_len - rx_pos;
        return ERR_OK;
    case TCPIP_TCP_SEND:
        assert(bc == 0x0501 && de == 0x2200 && hl <= UNAPI_SEND_CHUNK);
        sends++;
        if (block_send_once) {
            block_send_once = 0;
            return ERR_BUFFER;
        }
        assert(tx_len + hl <= sizeof tx_data);
        for (i = 0; i < hl; i++) tx_data[tx_len + i] = test_net_buf[i];
        tx_len += hl;
        return ERR_OK;
    case TCPIP_TCP_RCV:
        assert(bc == 0x0500 && de == 0x2200);
        recv_max = hl;
        if (rx_error) return rx_error;
        if (rx_pos == rx_len) return ERR_NO_DATA;
        n = rx_len - rx_pos;
        if (n > hl) n = hl;
        for (i = 0; i < n; i++) test_net_buf[i] = rx_data[rx_pos + i];
        rx_pos += n;
        gbua_bc = n;
        return ERR_OK;
    case TCPIP_TCP_ABORT:
        assert(bc == 0x0500);
        aborts++;
        state = 0;
        return ERR_OK;
    case TCPIP_WAIT:
        waits++;
        if (state == TCP_SYN_SENT) state = TCP_ESTABLISHED;
        return ERR_OK;
    default:
        assert(0);
        return 15;
    }
}

int main(void)
{
    unsigned char ip[4], out[1200], payload[GB_NET_MAXIO + 1];
    unsigned int i;

    assert(gb_net_init(0));
    assert(gbua_kind == UNAPI_DIRECT);
    assert(gb_net_resolve("example.com", ip));
    assert(ip[0] == 93 && ip[1] == 184 && ip[2] == 215 && ip[3] == 14);
    assert(dns_queries == 1 && waits == 1);
    assert(gb_net_open() && gb_net_connect(ip, 80));
    assert(gb_net_connected() && gb_net_recv_status() == GB_NET_RX_IDLE);

    for (i = 0; i < sizeof payload; i++) payload[i] = (unsigned char)i;
    assert(!gb_net_send(payload, sizeof payload) && sends == 0);
    block_send_once = 1;
    assert(gb_net_send(payload, GB_NET_MAXIO));
    assert(tx_len == GB_NET_MAXIO && sends == 3);
    assert(memcmp(tx_data, payload, GB_NET_MAXIO) == 0);
    assert(gb_net_recv(out, 12) == 0 && gb_net_recv_status() == GB_NET_RX_IDLE);

    for (i = 0; i < sizeof rx_data; i++) rx_data[i] = (unsigned char)(i + 7);
    rx_len = sizeof rx_data;
    assert(gb_net_rxavail() == sizeof rx_data);
    assert(gb_net_recv(out, sizeof out) == GB_NET_MAXIO);
    assert(recv_max == GB_NET_MAXIO && gb_net_recv_status() == GB_NET_RX_DATA);
    assert(memcmp(out, rx_data, GB_NET_MAXIO) == 0);
    assert(gb_net_recv(out, sizeof out) == sizeof rx_data - GB_NET_MAXIO);
    assert(memcmp(out, rx_data + GB_NET_MAXIO, rx_len - GB_NET_MAXIO) == 0);
    assert(gb_net_recv_status() == GB_NET_RX_DATA);
    assert(gb_net_recv(out, sizeof out) == 0 && gb_net_recv_status() == GB_NET_RX_IDLE);
    state = TCP_CLOSE_WAIT;
    assert(gb_net_recv(out, sizeof out) == 0 && gb_net_recv_status() == GB_NET_RX_CLOSED);
    assert(aborts == 1 && !gb_net_connected());

    assert(gb_net_open() && gb_net_connect(ip, 80));
    rx_error = 15;
    assert(gb_net_recv(out, 16) == 0 && gb_net_recv_status() == GB_NET_RX_ERROR);
    rx_error = 0;
    gb_net_close();
    assert(aborts == 2 && gb_net_recv_status() == GB_NET_RX_CLOSED);

    unapi_ready = 0;
    present = 0;
    assert(!gb_net_init(0) && gb_net_recv_status() == GB_NET_RX_ERROR);
    present = 1;
    mapped = 1;
    assert(gb_net_init(0) && gbua_kind == UNAPI_MAPPED);
    assert(gbua_helper == 0xC200 && gbua_iy == 0x0203);
    return 0;
}
