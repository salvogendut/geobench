#include <assert.h>
#include <string.h>

unsigned char gbnet_test_ram[0x2600];
#include "gbnet_stub.c"

static unsigned int calls;
static unsigned char last_op;
static unsigned char reply_status;
static unsigned char reply_connect = 1;
static unsigned int reply_len;

unsigned char gb_net(void)
{
    last_op = GBNET_OP;
    calls++;
    if ((last_op & 0x7f) == 5) {
        GBNET_RES2 = reply_len;
        GBNET_RES = reply_status;
        GBNET_BUF[0] = 'A';
        GBNET_BUF[1] = 'B';
    } else if ((last_op & 0x7f) == 9) {
        GBNET_IP[0] = 192;
        GBNET_IP[1] = 0;
        GBNET_IP[2] = 2;
        GBNET_IP[3] = 1;
        GBNET_RES = 1;
    } else if ((last_op & 0x7f) == 3) {
        GBNET_RES = reply_connect;
    } else {
        GBNET_RES = 1;
    }
    return GBNET_RES;
}

int main(void)
{
    unsigned char cfg[22] = {0}, ip[4] = {0}, data[5] = {9,9,9,9,9};
    unsigned char large[1025] = {0};
    unsigned int before;

    assert(gb_net_init(cfg) && last_op == 1);
    assert(gb_net_open() && last_op == 2);
    before = calls;
    reply_connect = 0;
    assert(!gb_net_connect(ip, 23) && calls == before + 2 && last_op == 6);
    reply_connect = 1;
    assert(gb_net_open() && gb_net_connect(ip, 23));
    assert(gb_net_resolve("example.test", ip) && ip[3] == 1);
    before = calls;
    assert(gb_net_resolve("example.test", ip) && calls == before);

    before = calls;
    assert(!gb_net_send(large, sizeof large) && calls == before);
    assert(gb_net_send(large, GB_NET_MAXIO) && GBNET_LEN == GB_NET_MAXIO);
    assert(gb_net_send(data, 4) && last_op == 4 && GBNET_LEN == 4);
    reply_status = GB_NET_RX_DATA;
    reply_len = 2;
    assert(gb_net_recv(data, 4) == 2 && data[0] == 'A' && data[1] == 'B');
    assert(gb_net_recv_status() == GB_NET_RX_DATA);
    memset(data, 9, sizeof data);
    reply_len = 5;
    assert(gb_net_recv(data, 4) == 0 && data[0] == 9);
    assert(gb_net_recv_status() == GB_NET_RX_ERROR);
    reply_len = 2;
    reply_status = GB_NET_RX_CLOSED;
    assert(gb_net_recv(data, 4) == 0 && data[0] == 9);
    assert(gb_net_recv_status() == GB_NET_RX_CLOSED);
    reply_len = 0;
    reply_status = GB_NET_RX_IDLE;
    assert(gb_net_recv(data, 4) == 0 && gb_net_recv_status() == GB_NET_RX_IDLE);
    reply_status = GB_NET_RX_DATA;
    assert(gb_net_recv(data, 4) == 0 && gb_net_recv_status() == GB_NET_RX_ERROR);
    gb_net_close();
    assert(last_op == 6 && gb_net_recv_status() == GB_NET_RX_CLOSED);
    assert(!gb_net_set_backend(3));
    assert(gb_net_set_backend(GB_NET_BACKEND_PERRYNET));
    assert(gb_net_init(cfg) && last_op == 0x81);
    assert(gb_net_open() && last_op == 0x82);
    assert(!gb_net_set_backend(GB_NET_BACKEND_NATIVE));
    assert(gb_net_send(data, 2) && last_op == 0x84);
    assert(gb_net_device(11, 0) && last_op == 0x8b);
    gb_net_close();
    assert(last_op == 0x86);
    assert(gb_net_set_backend(GB_NET_BACKEND_NATIVE));
    assert(gb_net_init(cfg) && last_op == 1);
    assert(gb_net_set_backend(GB_NET_BACKEND_PERRYNET));
    assert(gb_net_device(12, 2) && last_op == 0x8c && GBNET_LEN == 2);
    assert(!gb_net_set_backend(GB_NET_BACKEND_NATIVE));
    gb_net_close();
    assert(gb_net_set_backend(GB_NET_BACKEND_DEFAULT));
    gbnet_test_ram[0x133D] = 1;
    assert(gb_net_init(cfg) && last_op == 1);
    assert(gb_net_set_backend(GB_NET_BACKEND_NATIVE));
    assert(gb_net_init(cfg) && last_op == 0x81);
    return 0;
}
