#include "agon_url.h"
#include "agon_io.h"
#include "agon_page.h"
#include <string.h>

#ifdef BROWSER_AGON_PAGE_HOST
extern char browser_agon_test_url_host[64];
extern unsigned int browser_agon_test_url_port;
extern unsigned char browser_agon_test_url_error;
#define URL_HOST browser_agon_test_url_host
#define URL_PORT browser_agon_test_url_port
#define URL_ERROR browser_agon_test_url_error
#else
#define URL_HOST ((char *)0x1708)
#define URL_PORT (*(volatile unsigned int *)0x1748)
#define URL_ERROR (*(volatile unsigned char *)0x174A)
#endif

#define TARGET ((char *)browser_agon_io_info)
#define PROXY ((char *)browser_agon_io_info + 96)
#define HOST ((char *)browser_agon_io_info + 192)
#define REQUEST ((char *)browser_agon_io_data)

static unsigned char lower(unsigned char c)
{ return c >= 'A' && c <= 'Z' ? (unsigned char)(c + 32) : c; }

static unsigned char prefix(const char *s, const char *want)
{
    while (*want) if (lower((unsigned char)*s++) != (unsigned char)*want++)
        return 0;
    return 1;
}

/* Keep SDCC from reusing a stack address as the source in indexed scans. */
static unsigned char url_at(const char *s, unsigned char pos)
{ return (unsigned char)s[pos]; }

static unsigned char put(unsigned char *n, char c)
{
    if (*n >= 254U) return 0;
    REQUEST[(*n)++] = c;
    return 1;
}

static unsigned char puts_req(unsigned char *n, const char *s)
{
    while (*s) if (!put(n, *s++)) return 0;
    return 1;
}

static unsigned char port_number(const char *s, unsigned char *pos,
                                  unsigned int *port)
{
    unsigned char digit;
    *port = 0;
    if (url_at(s, *pos) < '0' || url_at(s, *pos) > '9') return 0;
    while (url_at(s, *pos) >= '0' && url_at(s, *pos) <= '9') {
        digit = (unsigned char)(url_at(s, *pos) - '0');
        ++*pos;
        if (*port > 6553U || (*port == 6553U && digit > 5U)) return 0;
        *port = (unsigned int)(*port * 10U + digit);
    }
    return *port != 0;
}

static unsigned char endpoint(const char *s, unsigned char is_proxy,
                              unsigned char *pos, unsigned int *port)
{
    unsigned char i = 0, n = 0;
    if (prefix(s, "https://")) return 0;
    if (prefix(s, "http://")) i = 7;
    else if (!is_proxy) return 0;
    while (url_at(s, i) && url_at(s, i) != '/' &&
           url_at(s, i) != ':' && url_at(s, i) != '?' &&
           url_at(s, i) != '#' && n < 63U) HOST[n++] = url_at(s, i++);
    HOST[n] = 0;
    if (!n || (url_at(s, i) && url_at(s, i) != '/' &&
               url_at(s, i) != ':' && url_at(s, i) != '?' &&
               url_at(s, i) != '#')) return 0;
    *port = 80;
    if (url_at(s, i) == ':') {
        i++;
        if (!port_number(s, &i, port)) return 0;
    }
    if (is_proxy) {
        if (url_at(s, i) == '/') i++;
        if (url_at(s, i)) return 0;
    } else if (url_at(s, i) && url_at(s, i) != '/' &&
               url_at(s, i) != '?' && url_at(s, i) != '#')
        return 0;
    *pos = i;
    return 1;
}

unsigned char browser_agon_url_proxy_valid(const char *value)
{
    unsigned char pos;
    unsigned int port;
    return !*value || endpoint(value, 1, &pos, &port);
}

static unsigned char put_port(unsigned char *n, unsigned int port)
{
    unsigned int d = 10000U, v = port;
    unsigned char digit, started = 0;
    if (port == 80) return 1;
    if (!put(n, ':')) return 0;
    while (d) {
        digit = 0;
        while (v >= d) { v = (unsigned int)(v - d); digit++; }
        if (digit || started || d == 1U) {
            if (!put(n, (char)('0' + digit))) return 0;
            started = 1;
        }
        d /= 10U;
    }
    return 1;
}

unsigned char browser_agon_url_prepare(void)
{
    unsigned char pos, n = 0;
    unsigned int origin_port, connect_port;
    if (!browser_agon_ram_read(BROWSER_AGON_ARG_OFF,
                                browser_agon_io_info, 192)) return 0;
    TARGET[95] = PROXY[95] = 0;
    URL_ERROR = 1;
    if (!endpoint(TARGET, 0, &pos, &origin_port)) return 0;
    if (!puts_req(&n, "GET ")) goto long_request;
    if (PROXY[0]) {
        if (!puts_req(&n, TARGET)) goto long_request;
    } else {
        if (url_at(TARGET, pos) != '/' && !put(&n, '/')) goto long_request;
        while (url_at(TARGET, pos) && url_at(TARGET, pos) != '#')
            if (!put(&n, url_at(TARGET, pos++))) goto long_request;
    }
    if (!puts_req(&n, " HTTP/1.0\r\nHost: ") ||
        !puts_req(&n, HOST) || !put_port(&n, origin_port) ||
        !puts_req(&n, "\r\nUser-Agent: GB/1\r\nConnection: close\r\n\r\n"))
        goto long_request;
    REQUEST[n] = 0;
    connect_port = origin_port;
    if (PROXY[0]) {
        URL_ERROR = 2;
        if (!endpoint(PROXY, 1, &pos, &connect_port)) return 0;
    }
    strcpy(URL_HOST, HOST);
    URL_PORT = connect_port;
    URL_ERROR = 0;
    return browser_agon_ram_write(BROWSER_AGON_ARG_OFF, REQUEST,
                                   (unsigned int)n + 1U);
long_request:
    URL_ERROR = 3;
    return 0;
}

#define GB_URL_EXTERNAL_STORAGE 1
#define GB_URL_BASE ((char *)browser_agon_io_info)
#define GB_URL_LINK ((char *)browser_agon_io_info + 96)
#define GB_URL_RESULT ((char *)browser_agon_io_info + 192)
#include "gburl.h"

unsigned char browser_agon_url_resolve(void)
{
    char *result = GB_URL_RESULT, *base = GB_URL_BASE;
    const char *href = GB_URL_LINK;
    unsigned char n;
    if (!browser_agon_ram_read(BROWSER_AGON_ARG_OFF,
                                browser_agon_io_info, 192)) return 0;
    base[95] = GB_URL_LINK[95] = 0;
    if (prefix(base, "file:")) {
        if (prefix(href, "http://") || prefix(href, "https://"))
            strcpy(result, href);
        else {
            strcpy(result, base);
            if (*href == '/') strcpy(result, "file:");
            else {
                n = (unsigned char)strlen(result);
                while (n > 5U && result[n - 1U] != '/') n--;
                result[n] = 0;
                while (href[0] == '.' && href[1] == '.' && href[2] == '/') {
                    href += 3;
                    n = (unsigned char)strlen(result);
                    if (n > 6U) {
                        n--;
                        while (n > 5U && result[n - 1U] != '/') n--;
                        result[n] = 0;
                    }
                }
            }
            if ((unsigned int)strlen(result) + strlen(href) > 95U) return 0;
            strcat(result, href);
        }
    } else if (!gb_url_resolve()) return 0;
    if (prefix(result, "https://")) return 0;
    return browser_agon_ram_write(BROWSER_AGON_ARG_OFF, result,
                                   (unsigned int)strlen(result) + 1U);
}
