/* Agon Browser core. GBWEB.MOD owns HTML parsing; this page owns the socket,
 * HTTP response, navigation and window. */
#include "gb.h"
#include "gbagon.h"
#include "gbbrowser.h"
#include "gbnet_agon.h"
#include "agon_page.h"
#include "agon_image.h"
#include "agon_url.h"
#ifndef BROWSER_AGON_HOST
#include "agon_display.h"
#endif
#include <string.h>

#define URL_MAX 95U
#define HOST_MAX 63U
#define PATH_MAX 95U
#define HEADER_MAX 111U
#define RX_MAX 128U
#define RX_IDLE_TICKS 1200U
#define SOURCE_STAGE_MAX 256U
#define SOURCE_FILE_MAX 262144UL
#define IMAGE_SLOT_SIZE (BROWSER_AGON_PAGE_SIZE - BROWSER_AGON_IMAGE_OFF)
#define MAX_REDIRECTS 4U
#define ST_IDLE 0U
#define ST_INIT 1U
#define ST_DNS 2U
#define ST_OPEN 3U
#define ST_CONNECT 4U
#define ST_SEND 5U
#define ST_RECV 6U
#define EDIT_NONE 0U
#define EDIT_URL 1U
#define EDIT_FORM 2U
#define EDIT_PROXY 3U
#define WINDOW_Y 10U
#define WINDOW_H 220U
#define URL_Y 14U
#define STATUS_Y 32U
#define TITLE_Y 43U
#define CONTENT_Y 56U
#define VIEW_ROWS 20U
#define TEXT_X 5U
#define TABLE_X 6U
#define TABLE_COL_W 35U

static char url[URL_MAX + 1], back_url[URL_MAX + 1];
static char proxy[URL_MAX + 1];
static char host[HOST_MAX + 1];
static unsigned char ip[4];
static char request[256], header_line[HEADER_MAX + 1], location[URL_MAX + 1];
static char url_base[URL_MAX + 1], url_result[URL_MAX + 1];
static unsigned char rxbuf[RX_MAX], source_stage[SOURCE_STAGE_MAX];
static char rowbuf[BROWSER_AGON_LINE_SIZE], textbuf[49];
static BrowserAgonMeta meta;
static const char *status = "Enter URL";
static unsigned short source_stage_len, source_len, port, last_rx;
static unsigned long bytes_done;
static unsigned char state, network_active, header_done, header_overflow;
static unsigned char rx_len, rx_pos, redirects, view_top, have_page, have_back;
static unsigned char editing, dirty, armed, transport_status;
static unsigned short image_len, image_url_off, image_failed_off;
static unsigned char image_w, image_h, image_loading, image_ready, image_scan;
static unsigned char source_file, source_owned, spool_handle;
static char spool_path[] = "/GBENCH/GBWS0.TMP";
#ifdef BROWSER_AGON_HOST
static unsigned short now;
extern unsigned char browser_agon_test_slot;
extern unsigned int browser_agon_test_sd_write(const void *buf, unsigned int len);
extern void browser_agon_test_sd_select(unsigned char handle);
extern unsigned char browser_agon_test_sd_close(unsigned char handle);
extern unsigned char browser_agon_test_sd_delete(const char *path);
extern unsigned char browser_agon_test_module_begin(unsigned int len);
extern unsigned char browser_agon_test_module_finish(unsigned char handle,
                                                      unsigned long size);
extern unsigned char browser_agon_test_module_local(const char *path);
extern unsigned char browser_agon_test_module_image(const char *path,
                                                     unsigned short *length);
extern unsigned char browser_agon_test_module_save(const char *path);
#define BR_SD_WRITE browser_agon_test_sd_write
#define BR_SD_SELECT browser_agon_test_sd_select
#define BR_SD_CLOSE browser_agon_test_sd_close
#define BR_SD_DELETE browser_agon_test_sd_delete
#else
/* The input dispatcher samples the low word of the MOS clock on each event. */
#define now (*(volatile unsigned short *)0x17e8)
#define BR_SD_WRITE gb_sd_write
#define BR_SD_SELECT gb_sd_select
#define BR_SD_CLOSE gb_sd_close
#define BR_SD_DELETE gb_sd_delete
#endif

static unsigned char module_op;
#ifdef BROWSER_AGON_HOST
static unsigned short module_image_param;
static unsigned char module_image_width, module_image_height;
static unsigned short module_spool_len;
static unsigned char module_spool_handle;
static unsigned long module_expected;
static char module_arg[256];
extern char browser_agon_test_url_host[64];
extern unsigned int browser_agon_test_url_port;
extern unsigned char browser_agon_test_url_error;
#define MODULE_HOST browser_agon_test_url_host
#define MODULE_PORT browser_agon_test_url_port
#define MODULE_ERROR browser_agon_test_url_error
static unsigned char module_call(void)
{
    return module_op == 1 ? browser_agon_page_render() :
           module_op == 2 ? browser_agon_page_form_url() :
           module_op == 3 ? browser_agon_image_upload(module_image_param,
                                    &module_image_width, &module_image_height) :
           module_op == 4 ? (browser_agon_image_clear(), 1) :
           module_op == 5 ? (proxy[0] = 0, 1) :
           module_op == 6 ? 1 :
           module_op == 7 ? (module_spool_handle =
               browser_agon_test_module_begin(module_spool_len)) != 0 :
           module_op == 8 ? browser_agon_test_module_finish(
               module_spool_handle, module_expected) :
           module_op == 9 ? browser_agon_test_module_save(module_arg) :
           module_op == 10 ? browser_agon_test_module_local(module_arg) :
           module_op == 11 ? browser_agon_test_module_image(module_arg,
                       &module_image_param) :
           module_op == 12 ? browser_agon_url_prepare() :
           module_op == 13 ? browser_agon_url_resolve() :
           module_op == 14 ? browser_agon_url_proxy_valid(proxy) : 0;
}
#else
#define module_image_param (*(volatile unsigned short *)0x1701)
#define module_image_width (*(volatile unsigned char *)0x1701)
#define module_image_height (*(volatile unsigned char *)0x1702)
#define module_spool_len (*(volatile unsigned short *)0x1702)
#define module_spool_handle (*(volatile unsigned char *)0x1701)
#define module_expected (*(volatile unsigned long *)0x1708)
#define MODULE_HOST ((const char *)0x1708)
#define MODULE_PORT (*(volatile unsigned int *)0x1748)
#define MODULE_ERROR (*(volatile unsigned char *)0x174A)
static const char module_path[] = "/GBENCH/GBWEB.MOD";
static const char io_module_path[] = "/GBENCH/GBWIO.MOD";
static unsigned char module_call(void) __naked
{
__asm
    ld a,(_module_op)
    cp #5
    jr c,01101$
    ld hl,#_io_module_path
    jr 01102$
01101$:
    ld hl,#_module_path
01102$:
    call #0x80bd
    ret
__endasm;
}
#endif

static void copy_url(char *dst, const char *src)
{
    unsigned char n = 0;
    while (src[n] && n < URL_MAX) { dst[n] = src[n]; n++; }
    dst[n] = 0;
}

static unsigned char text_len(const char *s)
{
    unsigned char n = 0;
    while (s[n]) n++;
    return n;
}

static void set_status(const char *s)
{
    status = s;
    dirty = 1;
}

static void close_socket(void)
{
    if (network_active) gb_agon_net_shutdown();
    network_active = 0;
}

static void cleanup_source(void)
{
    if (spool_handle) { BR_SD_CLOSE(spool_handle); spool_handle = 0; }
    if (source_owned) BR_SD_DELETE(spool_path);
    source_owned = source_file = 0;
}

static void fail_page(const char *s)
{
    close_socket();
    state = ST_IDLE;
    if (image_loading) {
        image_loading = 0;
        image_failed_off = image_url_off;
        image_scan = 1;
    } else cleanup_source();
    set_status(s);
}

static unsigned char source_flush(void)
{
    if (!source_stage_len) return 1;
    if (source_file) {
        BR_SD_SELECT(spool_handle);
        if (BR_SD_WRITE(source_stage, source_stage_len) != source_stage_len)
            return 0;
        source_stage_len = 0;
        return 1;
    }
    if (!browser_agon_ram_write(BROWSER_AGON_SOURCE_OFF + source_len,
                                source_stage, source_stage_len)) return 0;
    source_len = (unsigned short)(source_len + source_stage_len);
    source_stage_len = 0;
    return 1;
}

static unsigned char begin_spool(void)
{
    if (!source_flush()) return 0;
    spool_path[sizeof spool_path - 6U] =
#ifdef BROWSER_AGON_HOST
        (char)('0' + browser_agon_test_slot);
#else
        (char)('0' + *(volatile unsigned char *)0x17e6);
#endif
    module_spool_len = source_len;
    module_op = 7;
    if (!module_call()) return 0;
    spool_handle = module_spool_handle;
    source_owned = source_file = 1;
    return 1;
}

static unsigned char body_write(const unsigned char *buf, unsigned int len)
{
    while (len--) {
        if (image_loading) {
            if ((unsigned int)image_len + source_stage_len >= IMAGE_SLOT_SIZE) {
                fail_page("Image too large");
                return 0;
            }
            source_stage[source_stage_len] = *buf;
            source_stage_len++;
            buf++;
            bytes_done++;
            /* A proxy can convert arbitrary image URLs to GBPC. Check the
             * actual bytes, not the extension, before downloading the rest. */
            if (bytes_done == 4 && memcmp(source_stage, "GBPC", 4)) {
                fail_page("Page complete");
                return 0;
            }
            if (source_stage_len == SOURCE_STAGE_MAX) {
                if (!browser_agon_ram_write(BROWSER_AGON_IMAGE_OFF + image_len,
                                             source_stage, source_stage_len)) {
                    fail_page("Image cache failed");
                    return 0;
                }
                image_len = (unsigned short)(image_len + source_stage_len);
                source_stage_len = 0;
            }
            continue;
        }
        if (!source_file &&
            (unsigned int)source_len + source_stage_len >= BROWSER_AGON_SOURCE_MAX) {
            if (!begin_spool()) { fail_page("Page spool failed"); return 0; }
        }
        if (bytes_done >= SOURCE_FILE_MAX) {
            fail_page("Page too large"); return 0;
        }
        source_stage[source_stage_len] = *buf;
        source_stage_len++;
        buf++;
        bytes_done++;
        if (source_stage_len == SOURCE_STAGE_MAX && !source_flush()) {
            fail_page("Page cache failed");
            return 0;
        }
    }
    return 1;
}

static void render_source(void)
{
    memset(&meta, 0, sizeof meta);
    meta.source_len = source_len;
    if (source_file) meta.flags = BROWSER_AGON_FLAG_FILE_SOURCE;
    if (!browser_agon_ram_write(BROWSER_AGON_META_OFF, &meta, sizeof meta)) {
        set_status("Page cache failed"); return;
    }
    module_op = 1;
    if (!module_call() ||
        !browser_agon_ram_read(BROWSER_AGON_META_OFF, &meta, sizeof meta)) {
        if (source_owned) cleanup_source();
        set_status("HTML parser failed"); return;
    }
    view_top = 0;
    have_page = 1;
    image_scan = 1;
    set_status((meta.flags & BROWSER_AGON_FLAG_FULL) ? "Page cache full" :
               "Page complete");
}

static void finish_page(void)
{
    close_socket();
    state = ST_IDLE;
    if (image_loading) {
        image_loading = 0;
        if (source_stage_len) {
            if (!browser_agon_ram_write(BROWSER_AGON_IMAGE_OFF + image_len,
                                         source_stage, source_stage_len)) {
                image_failed_off = image_url_off;
                set_status("Image cache failed"); return;
            }
            image_len = (unsigned short)(image_len + source_stage_len);
            source_stage_len = 0;
        }
        module_image_param = image_len;
        module_op = 3;
        if (!module_call()) {
            image_failed_off = image_url_off;
            set_status("Image unavailable");
        } else {
            image_w = module_image_width;
            image_h = module_image_height;
            image_ready = 1;
            set_status("Page complete");
        }
        image_scan = 1;
        return;
    }
    if (!source_flush()) { cleanup_source(); set_status("Page cache failed"); return; }
    if (source_file) {
        module_spool_handle = spool_handle;
        module_expected = bytes_done;
        module_op = 8;
        if (!module_call()) {
            spool_handle = 0;
            cleanup_source(); set_status("Page spool failed"); return;
        }
        spool_handle = 0;
    }
    render_source();
}

#define GB_HTTP_HEADER_LINE header_line
#define GB_HTTP_LOCATION location
#define GB_HTTP_LOCATION_MAX URL_MAX
#define GB_HTTP_TRAILER_MAX HEADER_MAX
#define GB_HTTP_INVALID_RESPONSE() fail_page("Bad HTTP response")
#define GB_HTTP_INVALID_STATUS() fail_page("Bad HTTP status")
#define GB_HTTP_BODY_WRITE(b,n) body_write((b),(n))
#define GB_HTTP_FINISH() finish_page()
#define GB_HTTP_BAD_CHUNK() fail_page("Bad chunk")
#define GB_HTTP_BAD_CHUNK_SIZE() fail_page("Bad chunk size")
#define GB_HTTP_CHUNK_TOO_LARGE() fail_page("Chunk too large")
#include "gbhttp.h"

static unsigned char prepare_request(const char *target)
{
    if (gb_http_ci_prefix(target, "https://")) { set_status("HTTPS unsupported"); return 0; }
    if (!gb_http_ci_prefix(target, "http://") ||
        !browser_agon_ram_write(BROWSER_AGON_ARG_OFF, target,
                                 (unsigned int)strlen(target) + 1U) ||
        !browser_agon_ram_write(BROWSER_AGON_ARG_OFF + 96U, proxy,
                                 (unsigned int)strlen(proxy) + 1U)) {
        set_status("Invalid URL"); return 0;
    }
    module_op = 12;
    MODULE_ERROR = 99;
    if (!module_call()) {
        set_status(MODULE_ERROR == 99 ? "URL helper unavailable" :
                   MODULE_ERROR == 2 ? "Invalid proxy" :
                   MODULE_ERROR == 3 ? "Request too long" : "Invalid URL");
        return 0;
    }
    strncpy(host, MODULE_HOST, HOST_MAX);
    host[HOST_MAX] = 0;
    port = MODULE_PORT;
    if (!browser_agon_ram_read(BROWSER_AGON_ARG_OFF,
                                request, sizeof request)) {
        set_status("Request cache failed"); return 0;
    }
    request[sizeof request - 1U] = 0;
    return 1;
}

static unsigned char resolve_href(const char *href)
{
    if (strlen(href) > URL_MAX ||
        !browser_agon_ram_write(BROWSER_AGON_ARG_OFF, url,
                                 (unsigned int)strlen(url) + 1U) ||
        !browser_agon_ram_write(BROWSER_AGON_ARG_OFF + 96U, href,
                                 (unsigned int)strlen(href) + 1U)) return 0;
    module_op = 13;
    if (!module_call() ||
        !browser_agon_ram_read(BROWSER_AGON_ARG_OFF,
                                url_result, sizeof url_result)) return 0;
    url_result[URL_MAX] = 0;
    return url_result[0] != 0;
}

static unsigned char resolve_url(const char *href)
{
    if (!resolve_href(href)) return 0;
    copy_url(url, url_result);
    return 1;
}

static unsigned char module_set_arg(const char *p)
{
    unsigned int n = (unsigned int)strlen(p) + 1U;
    if (n > 256U) return 0;
#ifdef BROWSER_AGON_HOST
    memcpy(module_arg, p, n);
    return 1;
#else
    return browser_agon_ram_write(BROWSER_AGON_ARG_OFF, p, n);
#endif
}

static void start_local(const char *local_path)
{
    if (!module_set_arg(local_path)) { set_status("Local path too long"); return; }
    close_socket();
    cleanup_source();
    if (image_ready) { module_op = 4; (void)module_call(); }
    image_ready = image_loading = image_scan = 0;
    image_failed_off = BROWSER_INVALID_OFFSET;
    source_len = source_stage_len = 0;
    source_file = 1;
    have_page = 0;
    state = ST_IDLE;
    module_op = 10;
    if (!module_call()) {
        source_file = 0;
        set_status("Cannot open HTML"); return;
    }
    module_op = 1;
    if (!module_call() ||
        !browser_agon_ram_read(BROWSER_AGON_META_OFF, &meta, sizeof meta)) {
        source_file = 0;
        set_status("Cannot open HTML"); return;
    }
    view_top = 0;
    have_page = image_scan = 1;
    set_status((meta.flags & BROWSER_AGON_FLAG_FULL) ? "Page cache full" :
               "Page complete");
}

static void load_proxy(void)
{
    module_op = 5;
    if (!module_call()) { set_status("Config read failed"); return; }
#ifndef BROWSER_AGON_HOST
    copy_url(proxy, (const char *)0x1708);
#endif
}

static void save_proxy(void)
{
#ifndef BROWSER_AGON_HOST
    copy_url((char *)0x1708, proxy);
#endif
    module_op = 14;
    if (!module_call()) {
        copy_url(proxy, url_base);
        set_status("Invalid proxy"); return;
    }
    module_op = 6;
    if (module_call()) set_status(proxy[0] ? "HTTP proxy enabled" :
                                      "Direct enabled");
    else {
        copy_url(proxy, url_base);
        set_status("Config save failed");
    }
}

static void start_page(void)
{
    if (!url[0]) { set_status("Enter URL"); return; }
    if (gb_http_ci_prefix(url, "file:")) {
        start_local(url + 5);
        return;
    }
    if (!prepare_request(url)) return;
    close_socket();
    cleanup_source();
    if (image_ready) { module_op = 4; (void)module_call(); }
    image_ready = image_loading = image_scan = 0;
    image_failed_off = BROWSER_INVALID_OFFSET;
    gb_http_response_init();
    source_len = source_stage_len = 0;
    bytes_done = 0;
    rx_len = rx_pos = header_done = header_overflow = 0;
    state = ST_INIT;
    editing = EDIT_NONE;
    have_page = 0;
    set_status("Network init...");
}

static void open_link(const char *href)
{
    char old[URL_MAX + 1];
    if (state != ST_IDLE) return;
    copy_url(old, url);
    if (!resolve_url(href)) { set_status("Invalid link URL"); return; }
    copy_url(back_url, old);
    have_back = 1;
    redirects = 0;
    start_page();
}

static void headers_complete(void)
{
    unsigned char redirect = (unsigned char)(gb_http_status_code == 301 ||
        gb_http_status_code == 302 || gb_http_status_code == 303 ||
        gb_http_status_code == 307 || gb_http_status_code == 308);
    header_done = 1;
    if (redirect) {
        if (image_loading) { fail_page("Image redirect"); return; }
        if (gb_http_have_location != 1) { fail_page("Bad redirect"); return; }
        if (redirects >= MAX_REDIRECTS) { fail_page("Redirect limit"); return; }
        if (!resolve_url(location)) { fail_page("Bad redirect URL"); return; }
        redirects++;
        close_socket();
        if (!prepare_request(url)) { state = ST_IDLE; return; }
        gb_http_response_init();
        source_len = source_stage_len = 0;
        bytes_done = 0;
        rx_len = rx_pos = header_done = header_overflow = 0;
        state = ST_INIT;
        set_status("Redirecting...");
        return;
    }
    if (gb_http_status_code < 200 || gb_http_status_code >= 300) {
        fail_page("HTTP failed"); return;
    }
    if (gb_http_chunked) {
        gb_http_have_length = 0;
        gb_http_chunk_state = 0;
        gb_http_chunk_left = 0;
        gb_http_chunk_have_digit = 0;
    }
    if (gb_http_have_length &&
        gb_http_content_length > (image_loading ? IMAGE_SLOT_SIZE :
                                                 SOURCE_FILE_MAX)) {
        fail_page("Page too large"); return;
    }
    if (gb_http_have_length && !gb_http_content_length) finish_page();
    else set_status(image_loading ? "Receiving image..." : "Receiving page...");
}

static void process_rx(void)
{
    unsigned char c;
    while (rx_pos < rx_len && state == ST_RECV) {
        c = rxbuf[rx_pos++];
        if (!header_done) {
            if (c == '\r') continue;
            if (c == '\n') {
                if (header_overflow) {
                    header_overflow = 0;
                    gb_http_line_len = 0;
                    continue;
                }
                if (!gb_http_line_len) { headers_complete(); continue; }
                gb_http_process_header_line();
                gb_http_line_len = 0;
            } else if (gb_http_line_len < HEADER_MAX)
                header_line[gb_http_line_len++] = (char)c;
            else header_overflow = 1;
            continue;
        }
        if (gb_http_chunked) {
            if (!gb_http_chunk_byte(c)) return;
        } else {
            if (!body_write(&c, 1)) return;
            if (gb_http_have_length && bytes_done >= gb_http_content_length) {
                finish_page(); return;
            }
        }
    }
    if (rx_pos >= rx_len) rx_pos = rx_len = 0;
}

static void network_tick(void)
{
    unsigned int n;
    unsigned int limit = sizeof rxbuf;
    if (state == ST_INIT) {
        network_active = 1;
        if (!gb_net_init(0)) { fail_page(gb_agon_connect_error("No network")); return; }
        state = ST_DNS;
        set_status("Resolving host...");
        return;
    }
    if (state == ST_DNS) {
        if (!gb_net_resolve(host, ip)) {
            fail_page(gb_agon_connect_error("DNS lookup failed")); return;
        }
        state = ST_OPEN;
        return;
    }
    if (state == ST_OPEN) {
        if (!gb_net_open()) { fail_page("Socket failed"); return; }
        state = ST_CONNECT;
        set_status("Connecting...");
        return;
    }
    if (state == ST_CONNECT) {
        if (!gb_net_connect(ip, port)) {
            fail_page(gb_agon_connect_error("TCP connect failed")); return;
        }
        state = ST_SEND;
        set_status("Sending...");
        return;
    }
    if (state == ST_SEND) {
        if (!gb_net_send((const unsigned char *)request, text_len(request))) {
            fail_page("Send failed"); return;
        }
        state = ST_RECV;
        last_rx = now;
        set_status("Waiting...");
        return;
    }
    if (state != ST_RECV) return;
    /* Return to the desktop after one pull. At 9600 baud even 48 bytes
     * plus PerryNet framing take about 75 ms on the wire. */
#ifdef GB_AGON_RUNTIME
    if (!gb_agon_net_backend()) limit = 48;
#endif
    n = gb_net_recv(rxbuf, limit);
    transport_status = gb_net_recv_status();
    if (n) {
        last_rx = now;
        rx_len = (unsigned char)n;
        rx_pos = 0;
        process_rx();
        return;
    }
    if (transport_status == GB_NET_RX_CLOSED) {
        if (!header_done) fail_page("Closed early");
        else if (gb_http_chunked) fail_page("Incomplete chunk");
        else if (gb_http_have_length && bytes_done != gb_http_content_length)
            fail_page("Incomplete page");
        else finish_page();
    } else if (transport_status == GB_NET_RX_ERROR) fail_page("Receive failed");
    else if (transport_status == GB_NET_RX_TIMEOUT) fail_page("Adapter timeout");
    else if ((unsigned short)(now - last_rx) >= RX_IDLE_TICKS)
        fail_page("Network timeout");
}

static unsigned char read_row(unsigned char index)
{
    if (index >= meta.hist_count) return 0;
    if (!browser_agon_ram_read((unsigned int)index * BROWSER_AGON_LINE_SIZE,
                                rowbuf, sizeof rowbuf)) return 0;
    rowbuf[sizeof rowbuf - 1] = 0;
    return 1;
}

#ifdef BROWSER_AGON_HOST
static void plot_image(unsigned char y) { (void)y; }
#else
static void vdp_send(const void *p, unsigned int len) __naked
{
    (void)p; (void)len;
__asm
    ld b,d
    ld c,e
    .db 0x49
    rst 0x18
    ret
__endasm;
}
static void plot_image(unsigned char y)
{
    unsigned int x, py;
    unsigned char plot[] = {23,27,0x20,0x51,0x47,23,27,3,0,0,0,0};
    if ((unsigned int)y + image_h > CONTENT_Y + VIEW_ROWS * 8U) return;
    x = (gb_wm_x() + TEXT_X) * 4U + (72U * 4U - image_w) / 2U;
    py = AG_PHYS_Y(gb_wm_y() + y);
    plot[3] = (unsigned char)(0x51 + *(volatile unsigned char *)0x17e6);
    plot[8] = (unsigned char)x;
    plot[9] = (unsigned char)(x >> 8);
    plot[10] = (unsigned char)py;
    plot[11] = (unsigned char)(py >> 8);
    vdp_send(plot, sizeof plot);
}
#endif

static unsigned char read_resource(unsigned int off, char *out)
{
    unsigned int len;
    if (off < BROWSER_AGON_RESOURCE_OFF || off >= meta.resource_tail) return 0;
    len = (unsigned int)(meta.resource_tail - off);
    if (len > 48U) len = 48U;
    if (!browser_agon_ram_read(off, out, len)) return 0;
    out[len - 1] = 0;
    return 1;
}

static unsigned int field(unsigned char pos)
{
    return (unsigned char)rowbuf[pos] |
           ((unsigned int)(unsigned char)rowbuf[pos + 1] << 8);
}

/* Controls and rows use window-relative byte columns and scanlines. The
 * kernel adds the VGA vertical offset for everything except raw VDP plots. */
static void page_fill(unsigned char x, unsigned char y, unsigned char w,
                      unsigned char h, unsigned char pen)
{
    gb_fill(gb_wm_x() + x, gb_wm_y() + y, w, h, pen);
}

static void page_frame(unsigned char x, unsigned char y, unsigned char w,
                       unsigned char h, unsigned char pen)
{
    gb_frame(gb_wm_x() + x, gb_wm_y() + y, w, h, pen);
}

static void page_text(unsigned char x, unsigned char y, const char *s)
{
    gb_text(gb_wm_x() + x, gb_wm_y() + y, s);
}

static void page_textbw(unsigned char x, unsigned char y, const char *s)
{
    gb_textbw(gb_wm_x() + x, gb_wm_y() + y, s);
}

static void draw_table(unsigned char y)
{
    unsigned char cell, count = (unsigned char)rowbuf[BROWSER_TABLE_COUNT];
    unsigned char height = (unsigned char)(CONTENT_Y + VIEW_ROWS * 8 - y);
    if (count > BROWSER_TABLE_MAX_CELLS) return;
    if (height > 16) height = 16;
    for (cell = 0; cell < count && cell < 2; cell++) {
        unsigned char x = (unsigned char)(TABLE_X + cell * TABLE_COL_W);
        unsigned int off = field((unsigned char)(BROWSER_TABLE_HEADER +
                                  cell * BROWSER_TABLE_CELL_SIZE +
                                  BROWSER_TABLE_TEXT));
        page_fill(x, y, TABLE_COL_W - 1, height, 1);
        page_frame(x, y, TABLE_COL_W - 1, height, 2);
        if (height >= 11 && read_resource(off, textbuf)) {
            textbuf[21] = 0;
            page_textbw((unsigned char)(x + 1), (unsigned char)(y + 3), textbuf);
        }
    }
}

static void draw_progress(void)
{
    unsigned long n = bytes_done;
    char *p = textbuf + 6;
    strcpy(p, " bytes");
    do { *--p = (char)('0' + n % 10); n /= 10; } while (n);
    page_text(34, STATUS_Y, p);
}

static void draw_page(void)
{
    unsigned char i, row, y, n, start;
    gb_curhide();
    page_fill(1, URL_Y, 78, 204, 0);
    page_fill(2, URL_Y, 52, 13, 1);
    page_frame(2, URL_Y, 52, 13, editing == EDIT_URL ? 3 : 2);
    n = text_len(editing == EDIT_PROXY ? proxy : url);
    start = n > 33 ? (unsigned char)(n - 33) : 0;
    page_textbw(4, URL_Y + 2, (editing == EDIT_PROXY ? proxy : url) + start);
    page_fill(56, URL_Y, 9, 13, 1);
    page_frame(56, URL_Y, 9, 13, 2);
    if (state == ST_IDLE) page_textbw(58, URL_Y + 2, "Go");
    else page_textbw(57, URL_Y + 2, "Stop");
    page_fill(67, URL_Y, 11, 13, 1);
    page_frame(67, URL_Y, 11, 13, 2);
    page_textbw(68, URL_Y + 2, "Back");
    page_text(2, STATUS_Y, status);
    if (state == ST_RECV && header_done) draw_progress();
    if (have_page && meta.title[0]) page_text(2, TITLE_Y, meta.title);
    page_fill(TEXT_X - 1, CONTENT_Y, 74, VIEW_ROWS * 8, 1);
    page_fill(1, CONTENT_Y, 3, VIEW_ROWS * 8, 1);
    page_text(1, CONTENT_Y, "^");
    page_text(1, (unsigned char)(CONTENT_Y + VIEW_ROWS * 8 - 8), "v");
    if (have_page) for (i = 0; i < VIEW_ROWS; i++) {
        row = (unsigned char)(view_top + i);
        if (!read_row(row)) break;
        y = (unsigned char)(CONTENT_Y + i * 8);
        if (rowbuf[0] == BROWSER_LINK_MARK) {
            page_textbw(TEXT_X, y, rowbuf + 3);
        } else if (rowbuf[0] == BROWSER_FORM_MARK) {
            if (i + 1 == VIEW_ROWS) break;
            page_frame(TEXT_X, y, 56, 14, editing == EDIT_FORM ? 3 : 2);
            n = text_len(meta.form_value);
            page_textbw(TEXT_X + 1, y + 2, meta.form_value + (n > 36 ? n - 36 : 0));
            page_frame(63, y, 14, 14, 2);
            page_textbw(65, y + 2, "Search");
        } else if (rowbuf[0] == BROWSER_IMAGE_MARK) {
            unsigned char height = (unsigned char)(CONTENT_Y + VIEW_ROWS * 8 - y);
            if (height > 92) height = 92;
            if (image_ready && field(1) == image_url_off &&
                (unsigned int)y + image_h <= CONTENT_Y + VIEW_ROWS * 8U)
                plot_image(y);
            else {
                page_frame(TEXT_X, y, 72, height, 2);
                if (height >= 12) page_textbw(TEXT_X + 2, y + 4, rowbuf + 3);
            }
        } else if (rowbuf[0] == BROWSER_TABLE_MARK) {
            draw_table(y);
        } else if (rowbuf[0] != BROWSER_FORM_CONT_MARK &&
                   rowbuf[0] != BROWSER_IMAGE_CONT_MARK &&
                   rowbuf[0] != BROWSER_TABLE_CONT_MARK) {
            page_textbw(TEXT_X, y, rowbuf);
        }
    }
    gb_curshow();
    dirty = 0;
}

static void scroll_page(unsigned char down)
{
    unsigned char max_top = meta.hist_count > VIEW_ROWS ?
                            (unsigned char)(meta.hist_count - VIEW_ROWS) : 0;
    if (down) {
        if (view_top < max_top) view_top = (unsigned char)(
            max_top - view_top > 3 ? view_top + 3 : max_top);
    } else if (view_top) view_top = (unsigned char)(view_top > 3 ? view_top - 3 : 0);
    dirty = 1;
    image_scan = 1;
}

static void start_visible_image(void)
{
    unsigned char i;
    unsigned int off;
    char href[48];
    if (!image_scan || !have_page || state != ST_IDLE) return;
    image_scan = 0;
    for (i = 0; i < (unsigned char)(VIEW_ROWS - BROWSER_IMAGE_ROWS + 1U); i++) {
        if (!read_row((unsigned char)(view_top + i)) ||
            rowbuf[0] != BROWSER_IMAGE_MARK) continue;
        off = field(1);
        if (off == image_failed_off || (image_ready && off == image_url_off))
            return;
        if (!read_resource(off, href) || !resolve_href(href)) {
            image_failed_off = off;
            continue;
        }
        if (gb_http_ci_prefix(url_result, "file:")) {
            if (!module_set_arg(url_result + 5)) {
                image_failed_off = off; return;
            }
            if (image_ready) { module_op = 4; (void)module_call(); }
            image_ready = 0;
            module_op = 11;
            if (!module_call()) { image_failed_off = off; return; }
            module_op = 3;
            if (!module_call()) { image_failed_off = off; return; }
            image_url_off = off;
            image_w = module_image_width;
            image_h = module_image_height;
            image_ready = 1;
            dirty = 1;
            return;
        }
        if (!prepare_request(url_result)) {
            image_failed_off = off;
            continue;
        }
        if (image_ready) { module_op = 4; (void)module_call(); }
        image_ready = 0;
        image_url_off = off;
        image_len = source_stage_len = 0;
        bytes_done = 0;
        rx_len = rx_pos = header_done = header_overflow = 0;
        gb_http_response_init();
        image_loading = 1;
        state = ST_INIT;
        set_status("Loading image...");
        return;
    }
}

static void submit_form(void)
{
    if (!have_page || state != ST_IDLE) return;
    if (!browser_agon_ram_write(BROWSER_AGON_META_OFF, &meta, sizeof meta)) {
        set_status("Form failed"); return;
    }
    module_op = 2;
    if (!module_call() ||
        !browser_agon_ram_read(BROWSER_AGON_META_OFF, &meta, sizeof meta)) {
        set_status("Form failed"); return;
    }
    editing = EDIT_NONE;
    open_link(meta.form_url);
}

static unsigned char save_source_to(const char *dest)
{
    if (!have_page || state != ST_IDLE || !module_set_arg(dest)) return 0;
    module_op = 9;
    return module_call();
}

#ifndef BROWSER_AGON_HOST
/* A local page: picked with File > Open HTML, or the file Browser was
   started on from Files or a desktop shortcut. */
static void open_local(const char *picked)
{
    if (picked && strlen(picked) + 5U <= URL_MAX) {
        strcpy(url, "file:"); strcat(url, picked);
        start_page();
    } else set_status("Local path too long");
}

static void browser_menu_action(unsigned char col)
{
    static const char *const files[] = {"Open HTML", "Save Source"};
    static const char *const network[] = {"HTTP Proxy"};
    static const char *const html_exts[] = {"HTM", "HTL", 0};
    unsigned char choice;
    char name[13];
    const char *picked;
    if (col >= 18) {
        choice = gb_popup(18, 8, network, 1);
        if (choice == 0) {
            copy_url(url_base, proxy);
            editing = EDIT_PROXY;
            set_status("Proxy (blank for direct)");
        }
    } else {
        choice = gb_popup(10, 8, files, 2);
        if (choice == 0 && gb_pickfile(name, html_exts)) open_local(gb_agon_doc_path(0));
        else if (choice == 1) {
            if (!have_page || state != ST_IDLE) set_status("No complete page");
            else if (gb_pickdir(html_exts) && gb_prompt("Save HTML as:", name, 0x40 | 12)) {
                picked = gb_agon_doc_path(1);
                if (picked) {
                    strcpy(request, picked);
                    set_status(save_source_to(request) ? "Page saved" :
                                                       "Save failed");
                }
            }
        }
    }
    dirty = 1;
}
#endif

static void click_page(void)
{
    unsigned char x = gb_mx() - gb_wm_x(), y = gb_my() - gb_wm_y(), index, cell;
    unsigned int off;
    char href[48];
    if (x >= 80) return;
    if (y >= URL_Y && y < URL_Y + 13) {
        if (x < 54) { editing = EDIT_URL; dirty = 1; }
        else if (x >= 56 && x < 65) {
            if (state != ST_IDLE) { fail_page("Cancelled"); image_scan = 0; }
            else { redirects = 0; start_page(); }
        } else if (x >= 67 && have_back && state == ST_IDLE) {
            copy_url(url, back_url); have_back = 0;
            redirects = 0; start_page();
        }
        return;
    }
    if (y < CONTENT_Y || y >= CONTENT_Y + VIEW_ROWS * 8) return;
    if (x < 4) { scroll_page((unsigned char)(y >= CONTENT_Y + VIEW_ROWS * 4)); return; }
    if (!have_page || state != ST_IDLE) return;
    index = (unsigned char)(view_top + (y - CONTENT_Y) / 8);
    if (!read_row(index)) return;
    if (rowbuf[0] == BROWSER_LINK_MARK) {
        off = field(1);
        if (read_resource(off, href)) open_link(href);
    } else if (rowbuf[0] == BROWSER_FORM_MARK) {
        if (x >= 63) submit_form();
        else { editing = EDIT_FORM; dirty = 1; }
    } else if (rowbuf[0] == BROWSER_TABLE_MARK) {
        if (x < TABLE_X || x >= TABLE_X + 2 * TABLE_COL_W) return;
        cell = (unsigned char)((x - TABLE_X) / TABLE_COL_W);
        if (cell >= (unsigned char)rowbuf[BROWSER_TABLE_COUNT]) return;
        off = field((unsigned char)(BROWSER_TABLE_HEADER +
                    cell * BROWSER_TABLE_CELL_SIZE + BROWSER_TABLE_LINK));
        if (read_resource(off, href)) open_link(href);
    }
}

static void handle_keys(void)
{
    unsigned char c, n = 8, len;
    while (n-- && (c = gb_getkey()) != 0) {
        if (editing == EDIT_NONE) {
            if (c == 'g' || c == 'G') { editing = EDIT_URL; dirty = 1; }
            else if ((c == 'b' || c == 'B') && have_back && state == ST_IDLE) {
                copy_url(url, back_url); have_back = 0;
                redirects = 0; start_page(); return;
            } else if (c == 11 || c == 0x10) scroll_page(0);
            else if (c == 10 || c == 0x0e) scroll_page(1);
            else if (c == 27 && state != ST_IDLE) fail_page("Cancelled");
            continue;
        }
        if (editing == EDIT_PROXY) {
            len = text_len(proxy);
            if (c == 13) {
                editing = EDIT_NONE;
                save_proxy();
                return;
            }
            if (c == 27) {
                copy_url(proxy, url_base);
                editing = EDIT_NONE;
                dirty = 1;
                continue;
            }
            if ((c == 8 || c == 127) && len) proxy[len - 1] = 0;
            else if (c >= 32 && c < 127 && len < URL_MAX) {
                proxy[len++] = (char)c; proxy[len] = 0;
            }
        } else if (editing == EDIT_URL) {
            len = text_len(url);
            if (c == 13) { redirects = 0; start_page(); return; }
            if (c == 27) { editing = EDIT_NONE; dirty = 1; continue; }
            if ((c == 8 || c == 127) && len) url[len - 1] = 0;
            else if (c >= 32 && c < 127 && len < URL_MAX) {
                url[len++] = (char)c; url[len] = 0;
            }
        } else {
            len = text_len(meta.form_value);
            if (c == 13) { submit_form(); return; }
            if (c == 27) { editing = EDIT_NONE; dirty = 1; continue; }
            if ((c == 8 || c == 127) && len) meta.form_value[len - 1] = 0;
            else if (c >= 32 && c < 127 && len < 47) {
                meta.form_value[len++] = (char)c;
                meta.form_value[len] = 0;
            }
        }
        dirty = 1;
    }
}

static void browser_proc(void)
{
    switch (gb_msg.type) {
    case GB_MSG_DRAW: dirty = 1; draw_page(); break;
    case GB_MSG_FRAME:
        if (!armed) {
            armed = 1;
#ifndef BROWSER_AGON_HOST
            {   /* started on an .HTM: the window's document, if any */
                const char *doc = gb_agon_doc_path(0);
                if (doc) open_local(doc);
            }
#endif
            break;
        }
        handle_keys();
        {
            unsigned char before = (unsigned char)(bytes_done >> 8);
            network_tick();
            if (!dirty && state == ST_RECV && before != (unsigned char)(bytes_done >> 8))
                draw_progress();
        }
        start_visible_image();
        if (dirty) draw_page();
        break;
    case GB_MSG_CLICK: click_page(); break;
#ifndef BROWSER_AGON_HOST
    case GB_MSG_MENU: browser_menu_action(gb_msg.p0); break;
#endif
    case GB_MSG_CLOSE:
        close_socket();
        cleanup_source();
        if (image_ready) { module_op = 4; (void)module_call(); }
        gb_wm_close();
        break;
    }
}

static const gb_mwin_t browser_window =
    {0, WINDOW_Y, 80, WINDOW_H, 0, 0, browser_proc, "Browser", 0};

#ifndef BROWSER_AGON_HOST
static const unsigned char browser_menu[] = {
    2, 10, 'F','i','l','e',0,0,0,0,
    18, 'N','e','t',0,0,0,0,0
};
#endif

void main(void)
{
    url[0] = back_url[0] = 0;
    state = ST_IDLE;
    gb_wm_managed(&browser_window);
#ifndef BROWSER_AGON_HOST
    gb_menu(browser_menu);
#endif
    load_proxy();
    gb_restore_parent();
}
