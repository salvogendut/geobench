#include "gb.h"
#include <string.h>

static const char first[] =
    "HTTP/1.0 200 OK\r\nConnection: close\r\n\r\n"
    "<title>Agon Test</title><p>First line</p>"
    "<a href='next'>Next page</a>"
    "<form action='/search'><input type='text' name='q' value='one'></form>"
    "<table><tr><td>A</td><td><a href='next'>B</a></td>"
    "<td>C</td><td>D</td></tr></table>"
    "<img src='/photo.pic' alt='Colour test'>";
static const char second[] =
    "HTTP/1.0 200 OK\r\nConnection: close\r\n\r\n"
    "<title>Second</title><p>Next page loaded</p>";
static const char stalled[] =
    "HTTP/1.1 200 OK\r\nConnection: close\r\n\r\n<p>still waiting</p>";
static const char search[] =
    "HTTP/1.0 200 OK\r\nConnection: close\r\n\r\n"
    "<title>Search</title><p>Form submitted</p>"
    "<p>Line 01</p><p>Line 02</p><p>Line 03</p><p>Line 04</p>"
    "<p>Line 05</p><p>Line 06</p><p>Line 07</p><p>Line 08</p>"
    "<p>Line 09</p><p>Line 10</p><p>Line 11</p><p>Line 12</p>"
    "<p>Line 13</p><p>Line 14</p><p>Line 15</p><p>Line 16</p>"
    "<p>Line 17</p><p>Line 18</p><p>Line 19</p><p>Line 20</p>"
    "<p>Line 21</p><p>Line 22</p><p>Line 23</p><p>Line 24</p>"
    "<p>Line 25</p><p>Line 26</p><p>Line 27</p><p>Line 28</p>"
    "<p>Line 29</p><p>Line 30</p><p>Line 31</p><p>Line 32</p>";
static const char proxy_page[] =
    "HTTP/1.0 200 OK\r\nConnection: close\r\n\r\n"
    "<title>Proxy Test</title><p>Absolute request</p>";
static const char large_head[] = "HTTP/1.0 200 OK\r\nConnection: close\r\n\r\n";
static const char large_body[] =
    "<title>Remote Large</title><p>Spool over 16K</p>";

static const unsigned char *response;
static unsigned int response_len;
static unsigned int position;
static unsigned char connected, status, large_mode;
static unsigned char using_proxy;
static unsigned char image_response[96];

unsigned char gb_net_init(const unsigned char *cfg)
{
    (void)cfg;
    return 1;
}
unsigned char gb_net_open(void) { return 1; }
unsigned char gb_net_connect(const unsigned char *ip, unsigned int port)
{
    return gb_net_connect_host(ip[3] == 2 ? "proxy.test" : "example.test", port);
}
unsigned char gb_net_resolve(const char *host, unsigned char *ip)
{
    if (!strcmp(host, "proxy.test")) ip[3] = 2;
    else if (!strcmp(host, "example.test")) ip[3] = 1;
    else return 0;
    ip[0] = 192; ip[1] = 0; ip[2] = 2;
    return 1;
}
unsigned char gb_net_connect_host(const char *host, unsigned int port)
{
    using_proxy = (unsigned char)(!strcmp(host, "proxy.test") && port == 3128);
    if (!using_proxy && (strcmp(host, "example.test") || port != 8080)) return 0;
    connected = 1;
    position = 0;
    return 1;
}
unsigned char gb_net_send(const unsigned char *data, unsigned int len)
{
    static const char header[] =
        "HTTP/1.0 200 OK\r\nContent-Length: 46\r\n\r\n";
    unsigned char i;
    if (!connected) return 0;
    large_mode = 0;
    if (using_proxy) {
        if (len < 36 || memcmp(data, "GET http://example.test:8080/start ", 35))
            return 0;
        response = (const unsigned char *)proxy_page;
        response_len = sizeof proxy_page - 1U;
        return 1;
    }
    if (len >= 11 && !memcmp(data, "GET /large ", 11)) {
        response = (const unsigned char *)large_head;
        response_len = 19000;
        large_mode = 1;
        return 1;
    }
    if (len >= 11 && !memcmp(data, "GET /stall ", 11)) response = (const unsigned char *)stalled;
    else if (len >= 16 && !memcmp(data, "GET /next ", 10)) response = (const unsigned char *)second;
    else if (len >= 16 && !memcmp(data, "GET /search?", 12)) response = (const unsigned char *)search;
    else if (len >= 16 && !memcmp(data, "GET /photo.pic ", 15)) {
        memcpy(image_response, header, sizeof header - 1U);
        memcpy(image_response + sizeof header - 1U, "GBPC", 4);
        image_response[sizeof header + 3U] = 2;
        image_response[sizeof header + 4U] = 6;
        image_response[sizeof header + 5U] = 16;
        image_response[sizeof header + 6U] = 0;
        image_response[sizeof header + 7U] = 8;
        image_response[sizeof header + 8U] = 0;
        image_response[sizeof header + 9U] = 0;
        image_response[sizeof header + 10U] = 10;
        image_response[sizeof header + 11U] = 12;
        image_response[sizeof header + 12U] = 26;
        for (i = 0; i < 32; i++)
            image_response[sizeof header + 13U + i] = 0x1b;
        response = image_response;
        response_len = (sizeof header - 1U) + 46U;
        return 1;
    } else response = (const unsigned char *)first;
    response_len = (unsigned int)strlen((const char *)response);
    return 1;
}
unsigned int gb_net_recv(unsigned char *buf, unsigned int max)
{
    unsigned int n = 0;
    if (!connected || !response) { status = GB_NET_RX_ERROR; return 0; }
    while (position < response_len && n < max && n < 127) {
        buf[n] = large_mode ? (position < sizeof large_head - 1U ?
            large_head[position] : position < sizeof large_head +
            sizeof large_body - 2U ? large_body[position -
            (sizeof large_head - 1U)] : 'x') : response[position];
        n++;
        position++;
    }
    status = n ? GB_NET_RX_DATA : response == (const unsigned char *)stalled ?
             GB_NET_RX_IDLE : GB_NET_RX_CLOSED;
    return n;
}
unsigned char gb_net_recv_status(void) { return status; }
unsigned int gb_net_rxavail(void) { return 0; }
unsigned char gb_net_connected(void) { return connected; }
unsigned char gb_net_device(unsigned char op, unsigned int arg)
{
    (void)op; (void)arg; return 0;
}
unsigned char gb_agon_net_error(void) { return 0; }
unsigned long gb_agon_net_baud(void) { return 9600UL; }
unsigned char gb_agon_net_rejoin(void) { return 1; }
void gb_net_close(void) { connected = 0; }
void gb_agon_net_shutdown(void) { connected = 0; }
