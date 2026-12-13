/* ESP8266 ESP-AT transport for AgonLight2 UART1. Socket data stays in the
 * module's passive-receive buffer while the VDP draws or an app is paused. */
#include "gb.h"
#include "agon_uart.h"
#include "gbnet_agon.h"
#include <string.h>

#define AT_LINE 80
#define AT_SHORT 120U
#define AT_LONG  1200U
#define AT_DATA  512U

static char line[AT_LINE], cmd[AT_LINE];
static unsigned char net_error, uart_ready, socket_open, connected, peer_closed;
static unsigned char rx_status = GB_NET_RX_IDLE;
static unsigned long active_baud;

static char *append(char *p, const char *s)
{
    while (*s) *p++ = *s++;
    *p = 0;
    return p;
}

static char *append_num(char *p, unsigned int n)
{
    char tmp[6];
    unsigned char i = 0;
    do { tmp[i++] = (char)('0' + n % 10); n /= 10; } while (n);
    while (i) *p++ = tmp[--i];
    *p = 0;
    return p;
}

static unsigned int parse_num(const char *p)
{
    unsigned int n = 0;
    unsigned char digit;
    while (*p >= '0' && *p <= '9') {
        digit = (unsigned char)(*p++ - '0');
        if (n > (unsigned int)((65535UL - digit) / 10UL)) return 65535U;
        n = (unsigned int)(n * 10U + digit);
    }
    return n;
}

static unsigned char send_bytes(const unsigned char *p, unsigned int n)
{
    while (n--) if (!gb_agon_uart_write(*p++)) return 0;
    return 1;
}

static unsigned char send_cmd(const char *s)
{
    if (!send_bytes((const unsigned char *)s, strlen(s))) return 0;
    return send_bytes((const unsigned char *)"\r\n", 2);
}

static unsigned int get_byte(unsigned int ticks)
{
    unsigned long start = gb_agon_uart_clock();
    unsigned int c;
    do {
        c = gb_agon_uart_read();
        if (c != 0xffffU) return c;
    } while (gb_agon_uart_clock() - start < ticks);
    return 0xffffU;
}

/* Line reader consumes CRLF, including unsolicited +IPD and CLOSED notices. */
static unsigned char get_line(unsigned int ticks)
{
    unsigned long start = gb_agon_uart_clock();
    unsigned char n = 0;
    unsigned int c;
    for (;;) {
        c = gb_agon_uart_read();
        if (c == 0xffffU) {
            if (gb_agon_uart_clock() - start >= ticks) return 0;
            continue;
        }
        if (c == '\r') continue;
        if (c == '\n') {
            if (!n) continue;
            line[n] = 0;
            if (!strcmp(line, "CLOSED")) peer_closed = 1;
            return 1;
        }
        if (n < AT_LINE - 1) line[n++] = (char)c;
    }
}

static unsigned char response_ok(unsigned int ticks)
{
    unsigned long start = gb_agon_uart_clock();
    for (;;) {
        unsigned long elapsed = gb_agon_uart_clock() - start;
        if (elapsed >= ticks || !get_line((unsigned int)(ticks - elapsed))) break;
        if (!strcmp(line, "OK")) return 1;
        if (!strcmp(line, "ERROR") || !strcmp(line, "FAIL") ||
            !strcmp(line, "SEND FAIL")) return 0;
    }
    return 0;
}

static unsigned char command_ok(const char *s, unsigned int ticks)
{
    return send_cmd(s) && response_ok(ticks);
}

static unsigned char wifi_joined(void)
{
    unsigned char found = 0;
    unsigned long start;
    if (!send_cmd("AT+CWJAP?")) return 0;
    start = gb_agon_uart_clock();
    for (;;) {
        unsigned long elapsed = gb_agon_uart_clock() - start;
        if (elapsed >= AT_SHORT || !get_line((unsigned int)(AT_SHORT - elapsed))) break;
        if (!strncmp(line, "+CWJAP:", 7)) found = 1;
        if (!strcmp(line, "OK")) return found;
        if (!strcmp(line, "ERROR")) return 0;
    }
    return 0;
}

#ifdef GB_AGON_PROBE
static void probe_copy(char *dest, const char *src)
{
    unsigned char n = 0;
    while (*src && n < GB_AGON_PROBE_TEXT - 1) {
        unsigned char c = (unsigned char)*src++;
        dest[n++] = c >= 32 && c <= 126 ? (char)c : '.';
    }
    dest[n] = 0;
}

/* Drain a reply before calling MOS again; its clock call can overrun a fast
 * UART response when the ESP sends several lines back to back. */
static void probe_reply(gb_agon_probe_t *result, const char *command,
                        unsigned char kind)
{
    unsigned long start = gb_agon_uart_clock();
    unsigned char n = 0, count = 0, idle = 0;
    unsigned int c;
    if (!send_cmd(command)) return;
    if (!kind) result->gmr_sent = 1;
    for (;;) {
        c = gb_agon_uart_read();
        if (c == 0xffffU) {
            if (++idle) continue;
            if (gb_agon_uart_clock() - start >= 240U) return;
            continue;
        }
        idle = 0;
        if (!kind && result->gmr_bytes != 255) {
            if (result->gmr_bytes < GB_AGON_PROBE_SAMPLE)
                result->gmr_sample[result->gmr_bytes] = (unsigned char)c;
            result->gmr_bytes++;
        }
        if (c == '\r') continue;
        if (c != '\n') {
            if (n < AT_LINE - 1) line[n++] = (char)c;
            continue;
        }
        if (!n) continue;
        line[n] = 0;
        n = 0;
        if (!strcmp(line, "OK")) return;
        if (!strcmp(line, "ERROR")) {
            if (kind == 2) result->passive = 3;
            return;
        }
        if (!kind) {
            if (!strncmp(line, "AT+GMR", 6) || !strncmp(line, "WIFI ", 5) ||
                !strcmp(line, "ready")) continue;
            if (count < GB_AGON_PROBE_LINES) probe_copy(result->version[count++], line);
        } else if (kind == 1 && !strncmp(line, "+UART_CUR:", 10)) {
            probe_copy(result->uart, line + 10);
        } else if (kind == 2 && !strncmp(line, "+CIPRECVMODE:", 13)) {
            if (line[13] == '0') result->passive = 1;
            if (line[13] == '1') result->passive = 2;
        }
    }
}

/* No setup commands: a probe must not change the module's saved state. */
unsigned char gb_agon_net_probe(gb_agon_probe_t *result)
{
    static const unsigned long baud_rates[] = {115200UL, 9600UL, 57600UL, 38400UL};
    unsigned char i, count;
    if (!result || uart_ready) return 0;
    memset(result, 0, sizeof *result);
    for (i = 0; i < sizeof baud_rates / sizeof baud_rates[0]; i++) {
        if (!gb_agon_uart_open(baud_rates[i])) continue;
        count = 0;
        while (count++ < 64 && gb_agon_uart_read() != 0xffffU) {}
        if (command_ok("AT", 80U)) {
            result->baud = baud_rates[i];
            break;
        }
        gb_agon_uart_close();
    }
    if (!result->baud) return 0;

    probe_reply(result, "AT+GMR", 0);
    probe_reply(result, "AT+UART_CUR?", 1);
    probe_reply(result, "AT+CIPRECVMODE?", 2);
    gb_agon_uart_close();
    return 1;
}
#endif

unsigned char gb_net_init(const unsigned char *cfg22)
{
    static const unsigned long baud_rates[] = {115200UL, 9600UL, 57600UL, 38400UL};
    unsigned char i;
    (void)cfg22;                 /* ESP-AT owns IP setup through WiFi DHCP. */
    net_error = GB_AGON_NET_NO_AT;
    socket_open = connected = peer_closed = 0;
    rx_status = GB_NET_RX_IDLE;
    if (uart_ready) gb_agon_uart_close();
    uart_ready = 0;
    for (i = 0; i < sizeof baud_rates / sizeof baud_rates[0]; i++) {
        gb_agon_uart_open(baud_rates[i]);
        uart_ready = 1;
        active_baud = baud_rates[i];
        if (command_ok("AT", 60U)) break;
        gb_agon_uart_close();
        uart_ready = 0;
    }
    if (!uart_ready) return 0;
    if (!command_ok("ATE0", AT_SHORT) ||
        !command_ok("AT+CIPMUX=0", AT_SHORT)) {
        net_error = GB_AGON_NET_COMMAND;
        return 0;
    }
    if (!command_ok("AT+CIPRECVMODE=1", AT_SHORT)) {
        net_error = GB_AGON_NET_NO_PASSIVE;
        return 0;
    }
    if (!wifi_joined()) {
        net_error = GB_AGON_NET_NO_WIFI;
        return 0;
    }
    net_error = GB_AGON_NET_OK;
    return 1;
}

unsigned char gb_net_set_backend(unsigned char backend)
{
    return backend == GB_NET_BACKEND_DEFAULT || backend == GB_NET_BACKEND_NATIVE;
}

unsigned char gb_net_device(unsigned char op, unsigned int arg)
{
    (void)arg;
    return op == 0 ? net_error : 0;
}

#ifndef GB_AGON_COMPACT
unsigned char gb_net_resolve(const char *host, unsigned char *ip4)
{
    unsigned long start;
    unsigned char i, part, seen = 0;
    const char *p;
    char *d = cmd;
    if (!uart_ready || !host || !ip4 || strlen(host) > 60) return 0;
    d = append(d, "AT+CIPDOMAIN=\"");
    d = append(d, host);
    append(d, "\"");
    if (!send_cmd(cmd)) return 0;
    start = gb_agon_uart_clock();
    for (;;) {
        unsigned long elapsed = gb_agon_uart_clock() - start;
        if (elapsed >= AT_LONG || !get_line((unsigned int)(AT_LONG - elapsed))) break;
        if (!strncmp(line, "+CIPDOMAIN:", 11)) {
            p = line + 11;
            if (*p == '"') p++;
            for (i = 0; i < 4; i++) {
                part = 0;
                if (*p < '0' || *p > '9') return 0;
                do {
                    unsigned int next = (unsigned int)part * 10U + (*p++ - '0');
                    if (next > 255U) return 0;
                    part = (unsigned char)next;
                } while (*p >= '0' && *p <= '9');
                ip4[i] = part;
                if (i != 3) { if (*p++ != '.') return 0; }
                else if (*p && strcmp(p, "\"")) return 0;
            }
            seen = 1;
        }
        if (!strcmp(line, "OK")) return seen;
        if (!strcmp(line, "ERROR")) return 0;
    }
    return 0;
}

#endif
unsigned char gb_net_open(void)
{
    if (!uart_ready || net_error) return 0;
    socket_open = 1;
    connected = peer_closed = 0;
    rx_status = GB_NET_RX_IDLE;
    return 1;
}

#ifndef GB_AGON_COMPACT
unsigned char gb_net_connect(const unsigned char *ip, unsigned int port)
{
    char *d = cmd;
    unsigned char i;
    if (!socket_open || !ip || !port) return 0;
    d = append(d, "AT+CIPSTART=\"TCP\",\"");
    for (i = 0; i < 4; i++) {
        if (i) *d++ = '.';
        d = append_num(d, ip[i]);
    }
    d = append(d, "\",");
    append_num(d, port);
    if (!command_ok(cmd, AT_LONG)) {
        rx_status = GB_NET_RX_ERROR;
        return 0;
    }
    connected = 1;
    return 1;
}

unsigned char gb_net_connect_host(const char *host, unsigned int port)
{
    unsigned char ip[4] = {0, 0, 0, 0};
    return gb_net_resolve(host, ip) && gb_net_connect(ip, port);
}
#else
unsigned char gb_net_connect_host(const char *host, unsigned int port)
{
    char *d = cmd;
    if (!socket_open || !host || !port || strlen(host) > 48) return 0;
    d = append(d, "AT+CIPSTART=\"TCP\",\"");
    d = append(d, host);
    d = append(d, "\",");
    append_num(d, port);
    if (!command_ok(cmd, AT_LONG)) {
        rx_status = GB_NET_RX_ERROR;
        return 0;
    }
    connected = 1;
    return 1;
}
#endif

unsigned char gb_net_send(const unsigned char *buf, unsigned int len)
{
    char *d = cmd;
    unsigned int c;
    unsigned long start;
    if (!connected || !buf || len > GB_NET_MAXIO) return 0;
    d = append(d, "AT+CIPSEND=");
    append_num(d, len);
    if (!send_cmd(cmd)) goto fail;
    start = gb_agon_uart_clock();
    do {
        c = get_byte(AT_SHORT);
        if (c == '>') break;
        if (c == 0xffffU) goto fail;
    } while (gb_agon_uart_clock() - start < AT_SHORT);
    if (c != '>' || !send_bytes(buf, len)) goto fail;
    start = gb_agon_uart_clock();
    for (;;) {
        unsigned long elapsed = gb_agon_uart_clock() - start;
        if (elapsed >= AT_LONG || !get_line((unsigned int)(AT_LONG - elapsed))) break;
        if (!strcmp(line, "SEND OK")) return 1;
        if (!strcmp(line, "ERROR") || !strcmp(line, "SEND FAIL")) break;
    }
fail:
    rx_status = GB_NET_RX_ERROR;
    return 0;
}

static unsigned int pending_bytes(void)
{
    unsigned int pending = 0;
    unsigned char seen = 0;
    unsigned long start;
    if (!send_cmd("AT+CIPRECVLEN?")) return 0;
    start = gb_agon_uart_clock();
    for (;;) {
        unsigned long elapsed = gb_agon_uart_clock() - start;
        if (elapsed >= AT_SHORT || !get_line((unsigned int)(AT_SHORT - elapsed))) break;
        if (!strncmp(line, "+CIPRECVLEN:", 12)) {
            pending = parse_num(line + 12);
            seen = 1;
        }
        if (!strcmp(line, "OK")) return seen ? pending : 0;
        if (!strcmp(line, "ERROR")) break;
    }
    rx_status = GB_NET_RX_ERROR;
    return 0;
}

unsigned int gb_net_recv(unsigned char *buf, unsigned int maxlen)
{
    unsigned int ask, got, c, i;
    unsigned char n = 0;
    unsigned long start;
    char *d;
    if (!socket_open || !buf || !maxlen) return 0;
    ask = pending_bytes();
    if (rx_status == GB_NET_RX_ERROR) return 0;
    if (!ask) {
        rx_status = peer_closed ? GB_NET_RX_CLOSED : GB_NET_RX_IDLE;
        if (peer_closed) connected = 0;
        return 0;
    }
    if (ask > maxlen) ask = maxlen;
    if (ask > AT_DATA) ask = AT_DATA;
    d = append(cmd, "AT+CIPRECVDATA=");
    append_num(d, ask);
    if (!send_cmd(cmd)) goto fail;
    start = gb_agon_uart_clock();
    for (;;) {
        c = gb_agon_uart_read();
        if (c == 0xffffU) {
            if (gb_agon_uart_clock() - start >= AT_SHORT) goto fail;
            continue;
        }
        if (c == '\r' || c == '\n') { n = 0; continue; }
        if (((c == ':' && n > 13 && line[12] == ',') ||
             (c == ',' && n > 13 && line[12] == ':')) &&
            !strncmp(line, "+CIPRECVDATA", 12)) break;
        if (n < AT_LINE - 1) line[n++] = (char)c;
        line[n] = 0;
    }
    got = parse_num(line + 13);
    if (!got || got > ask) goto fail;
    for (i = 0; i < got; i++) {
        c = get_byte(AT_SHORT);
        if (c == 0xffffU) goto fail;
        buf[i] = (unsigned char)c;
    }
    if (!response_ok(AT_SHORT)) goto fail;
    rx_status = GB_NET_RX_DATA;
    return got;
fail:
    rx_status = GB_NET_RX_ERROR;
    return 0;
}

unsigned char gb_net_recv_status(void) { return rx_status; }
unsigned int gb_net_rxavail(void) { return socket_open ? pending_bytes() : 0; }
unsigned char gb_net_connected(void) { return connected; }

void gb_net_close(void)
{
    if (connected) (void)command_ok("AT+CIPCLOSE", AT_SHORT);
    socket_open = connected = peer_closed = 0;
    rx_status = GB_NET_RX_CLOSED;
}

unsigned char gb_agon_net_error(void) { return net_error; }
unsigned long gb_agon_net_baud(void) { return active_baud; }

unsigned char gb_agon_net_rejoin(void)
{
    if (!uart_ready || connected || !command_ok("AT+CWJAP", 2000U) || !wifi_joined()) {
        net_error = GB_AGON_NET_NO_WIFI;
        return 0;
    }
    net_error = GB_AGON_NET_OK;
    return 1;
}

void gb_agon_net_shutdown(void)
{
    if (connected) gb_net_close();
    if (uart_ready) gb_agon_uart_close();
    uart_ready = socket_open = connected = 0;
}
