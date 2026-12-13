#include "gb.h"
#include "agon_uart.h"
#include "gbnet_agon.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned char rx[8192], payload[7000];
static unsigned int head, tail, payload_pos, payload_size, sending;
static char command[128];
static unsigned char command_len, old_at, no_wifi, no_passive, no_dns, no_module;
static unsigned char config_count, probe_mode, clock_penalty, penalty_active;
static unsigned char gap_pending;
static unsigned long clock_tick, baud, module_baud;
static unsigned int clocks_with_rx;

static void queue(const char *s)
{
    if (head) {
        memmove(rx, rx + head, tail - head);
        tail -= head;
        head = 0;
    }
    while (*s) {
        assert(tail < sizeof rx);
        rx[tail++] = (unsigned char)*s++;
    }
}

static void queue_data(unsigned int n)
{
    char header[64];
    unsigned int i;
    if (old_at) sprintf(header, "\r\n+CIPRECVDATA,%u:", n);
    else sprintf(header, "\r\n+CIPRECVDATA:%u,", n);
    queue(header);
    for (i = 0; i < n; i++) rx[tail++] = payload[payload_pos++];
    queue("\r\nOK\r\n");
}

static void reply(const char *s)
{
    unsigned int n;
    if (probe_mode) assert(!strcmp(s, "AT") || !strcmp(s, "AT+GMR") ||
                           !strcmp(s, "AT+UART_CUR?") ||
                           !strcmp(s, "AT+CIPRECVMODE?"));
    if (!strcmp(s, "ATE0") || !strcmp(s, "AT+CIPMUX=0") ||
        !strcmp(s, "AT+CIPRECVMODE=1")) config_count++;
    if (!strcmp(s, "AT") || !strcmp(s, "ATE0") ||
        !strcmp(s, "AT+CIPMUX=0") || !strcmp(s, "AT+CIPCLOSE")) queue("\r\nOK\r\n");
    else if (!strcmp(s, "AT+GMR")) {
        penalty_active = clock_penalty;
        if (no_passive)
            queue("\r\nAT+GMR\r\nAT version:1.3.0.0(Jul 14 2016 18:54:01)\r\n"
                  "SDK version:2.0.0(656edbf)\r\n"
                  "compile time:Jul 19 2016 18:44:22\r\nOK\r\n");
        else
            queue("\r\nAT+GMR\r\nAT version:1.6.0.0\r\nSDK version:2.2.2\r\n"
                  "compile time:Feb 6 2018\r\nBin version:1.6.0.0\r\nOK\r\n");
    }
    else if (!strcmp(s, "AT+UART_CUR?"))
        queue("\r\n+UART_CUR:115200,8,1,0,0\r\nOK\r\n");
    else if (!strcmp(s, "AT+CIPRECVMODE?"))
        queue(no_passive ? "\r\nERROR\r\n" : "\r\n+CIPRECVMODE:0\r\nOK\r\n");
    else if (!strcmp(s, "AT+CIPRECVMODE=1")) queue(no_passive ? "\r\nERROR\r\n" : "\r\nOK\r\n");
    else if (!strcmp(s, "AT+CWJAP?")) queue(no_wifi ? "\r\nNo AP\r\nOK\r\n" : "\r\n+CWJAP:\"home\"\r\nOK\r\n");
    else if (!strcmp(s, "AT+CWJAP")) {
        no_wifi = 0;
        queue("\r\nWIFI CONNECTED\r\nWIFI GOT IP\r\nOK\r\n");
    }
    else if (!strncmp(s, "AT+CIPDOMAIN=", 13)) {
        if (no_dns) queue("\r\nOK\r\n");
        else if (old_at) queue("\r\n+CIPDOMAIN:93.184.215.14\r\nOK\r\n");
        else queue("\r\n+CIPDOMAIN:\"93.184.215.14\"\r\nOK\r\n");
    } else if (!strncmp(s, "AT+CIPSTART=", 12)) queue("\r\nCONNECT\r\nOK\r\n");
    else if (sscanf(s, "AT+CIPSEND=%u", &n) == 1) {
        sending = n;
        queue("\r\nOK\r\n>");
    } else if (!strcmp(s, "AT+CIPRECVLEN?")) {
        char line[64];
        if (payload_pos == payload_size) queue("\r\nCLOSED\r\n");
        sprintf(line, "\r\n+CIPRECVLEN:%u,,,,\r\nOK\r\n", payload_size - payload_pos);
        queue(line);
    } else if (sscanf(s, "AT+CIPRECVDATA=%u", &n) == 1) {
        if (n > payload_size - payload_pos) n = payload_size - payload_pos;
        queue_data(n);
    } else abort();
}

unsigned char gb_agon_uart_open(unsigned long b) { baud = b; return 1; }
void gb_agon_uart_close(void) { baud = 0; }
unsigned int gb_agon_uart_read(void)
{
    if (head < tail) {
        if (penalty_active && !gap_pending) {
            gap_pending = 1;
            return 0xffffU;
        }
        gap_pending = 0;
        return rx[head++];
    }
    head = tail = 0;
    penalty_active = gap_pending = 0;
    return 0xffffU;
}
unsigned char gb_agon_uart_write(unsigned char c)
{
    if (baud != module_baud || no_module) return 1;
    if (sending) {
        if (!--sending) queue("\r\nSEND OK\r\n");
    } else if (c == '\n' && command_len && command[command_len - 1] == '\r') {
        command[--command_len] = 0;
        reply(command);
        command_len = 0;
    } else {
        assert(command_len < sizeof command - 1);
        command[command_len++] = (char)c;
    }
    return 1;
}
unsigned long gb_agon_uart_clock(void)
{
    if (penalty_active && head < tail) {
        unsigned int lost = tail - head;
        if (lost > 24) lost = 24;
        head += lost;
    }
    if (head < tail) clocks_with_rx++;
    return clock_tick++;
}

static void reset(void)
{
    unsigned int i;
    head = tail = payload_pos = sending = command_len = 0;
    clock_tick = 0;
    clocks_with_rx = 0;
    no_wifi = no_passive = no_dns = no_module = 0;
    old_at = config_count = probe_mode = clock_penalty = penalty_active = gap_pending = 0;
    module_baud = 115200UL;
    for (i = 0; i < sizeof payload; i++) payload[i] = (unsigned char)(i & 255);
    payload_size = sizeof payload;
}

static void roundtrip(unsigned char legacy)
{
#ifndef GB_AGON_COMPACT
    unsigned char ip[4] = {0, 0, 0, 0}, out[128];
#else
    unsigned char out[128];
#endif
    unsigned int n;
    reset(); old_at = legacy;
    assert(gb_net_init(0));
    assert(gb_agon_net_baud() == 115200UL);
#ifndef GB_AGON_COMPACT
    assert(gb_net_resolve("example.com", ip));
    assert(ip[0] == 93 && ip[1] == 184 && ip[2] == 215 && ip[3] == 14);
#endif
    assert(gb_net_open());
#ifdef GB_AGON_COMPACT
    assert(gb_net_connect_host("example.com", 80));
#else
    assert(gb_net_connect(ip, 80));
#endif
    assert(gb_net_send((const unsigned char *)"GET\r\n", 5));
    assert(gb_net_rxavail() == 7000);
    n = gb_net_recv(out, sizeof out);
    assert(n == sizeof out && !memcmp(out, payload, n));
    assert(gb_net_recv_status() == GB_NET_RX_DATA);
    while ((n = gb_net_recv(out, sizeof out))) {
        assert(!memcmp(out, payload + payload_pos - n, n));
    }
    assert(gb_net_recv_status() == GB_NET_RX_CLOSED && !gb_net_connected());
    gb_agon_net_shutdown();
}

int main(void)
{
    gb_agon_probe_t probe;
#ifndef GB_AGON_COMPACT
    unsigned char ip[4] = {1, 2, 3, 4};
#endif
    roundtrip(0);
    roundtrip(1);
    reset(); no_wifi = 1;
    assert(!gb_net_init(0) && gb_agon_net_error() == GB_AGON_NET_NO_WIFI);
    assert(gb_agon_net_rejoin() && gb_agon_net_error() == GB_AGON_NET_OK);
    reset(); no_passive = 1;
    assert(!gb_net_init(0) && gb_agon_net_error() == GB_AGON_NET_NO_PASSIVE);
#ifndef GB_AGON_COMPACT
    reset(); no_dns = 1;
    assert(gb_net_init(0));
    assert(!gb_net_resolve("example.com", ip));
#endif
    reset(); no_module = 1;
    assert(!gb_net_init(0) && gb_agon_net_error() == GB_AGON_NET_NO_AT);
    gb_agon_net_shutdown();
    reset(); probe_mode = 1;
    assert(gb_agon_net_probe(&probe));
    assert(probe.baud == 115200UL && baud == 0 && config_count == 0);
    assert(!strcmp(probe.version[0], "AT version:1.6.0.0"));
    assert(!strcmp(probe.version[3], "Bin version:1.6.0.0"));
    assert(probe.gmr_sent && probe.gmr_bytes > 16);
    assert(probe.gmr_sample[0] == '\r' && probe.gmr_sample[1] == '\n');
    assert(!strcmp(probe.uart, "115200,8,1,0,0") && probe.passive == 1);
    assert(clocks_with_rx < 40);
    reset(); probe_mode = clock_penalty = 1;
    assert(gb_agon_net_probe(&probe));
    assert(!strcmp(probe.version[0], "AT version:1.6.0.0"));
    assert(!strcmp(probe.uart, "115200,8,1,0,0") && probe.passive == 1);
    reset(); probe_mode = 1; module_baud = 9600UL; no_passive = 1;
    assert(gb_agon_net_probe(&probe));
    assert(probe.baud == 9600UL && baud == 0 && config_count == 0);
    assert(!strncmp(probe.version[0], "AT version:1.3.0.0", 18));
    assert(probe.passive == 3);
    reset(); probe_mode = 1; no_module = 1;
    assert(!gb_agon_net_probe(&probe));
    assert(probe.baud == 0 && baud == 0 && config_count == 0);
    puts("Agon ESP-AT transcripts: PASS");
    return 0;
}
