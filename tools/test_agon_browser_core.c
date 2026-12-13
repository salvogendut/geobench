#include <assert.h>
#include <stdio.h>
#include <string.h>

#define BROWSER_AGON_HOST 1
#define main agon_browser_entry
#include "../apps/browser/agon_main.c"
#undef main

extern unsigned char browser_agon_test_slot;
extern unsigned char browser_agon_test_ram[3][BROWSER_AGON_RAM_SIZE];
unsigned char browser_agon_io_info[288], browser_agon_io_data[256];
char browser_agon_test_url_host[64];
unsigned int browser_agon_test_url_port;
unsigned char browser_agon_test_url_error;

static const unsigned char *replies[3];
static size_t reply_len[3];
static unsigned char reply_count, connection, rx_status;
static unsigned char end_status, mx, my, shutdowns, fail_stage;
static unsigned char win_x, win_y = WINDOW_Y;
static unsigned int pulls;
static size_t reply_pos;
static char sent[256];
static unsigned char disk[70000];
static unsigned long disk_size, disk_pos;
static unsigned char disk_exists;
unsigned char browser_agon_test_file_open(const char *path)
{ if (strcmp(path, "/GBENCH/GBWS0.TMP") || !disk_exists) return 0;
  disk_pos = 0; return 1; }
unsigned int browser_agon_test_file_read(void *out, unsigned int len)
{ if (len > disk_size - disk_pos) len = (unsigned int)(disk_size - disk_pos);
  memcpy(out, disk + disk_pos, len); disk_pos += len; return len; }
void browser_agon_test_file_close(void) {}
unsigned char browser_agon_test_sd_stat(void *info, const char *path)
{ unsigned char *p = info; if (strcmp(path, "/GBENCH/GBWS0.TMP") || !disk_exists) return 4;
  p[0] = (unsigned char)disk_size; p[1] = (unsigned char)(disk_size >> 8);
  p[2] = (unsigned char)(disk_size >> 16); p[3] = 0; p[8] = 0; return 0; }
unsigned char browser_agon_test_sd_open(const char *path)
{ return browser_agon_test_file_open(path); }
unsigned char browser_agon_test_sd_create(const char *path)
{ if (strcmp(path, "/GBENCH/GBWS0.TMP") || disk_exists) return 0;
  disk_exists = 1; disk_size = disk_pos = 0; return 1; }
unsigned int browser_agon_test_sd_read(void *out, unsigned int len)
{ return browser_agon_test_file_read(out, len); }
unsigned int browser_agon_test_sd_write(const void *src, unsigned int len)
{ assert(disk_size + len <= sizeof disk); memcpy(disk + disk_size, src, len);
  disk_size += len; return len; }
void browser_agon_test_sd_select(unsigned char handle) { assert(handle == 1); }
unsigned char browser_agon_test_sd_close(unsigned char handle)
{ assert(handle == 1); return 0; }
unsigned char browser_agon_test_sd_delete(const char *path)
{ if (strcmp(path, "/GBENCH/GBWS0.TMP") || !disk_exists) return 1;
  disk_exists = 0; return 0; }
unsigned char browser_agon_test_sd_publish(const char *stage,
                                            const char *dest,
                                            const char *backup)
{ (void)stage; (void)dest; (void)backup; return 0; }
void browser_agon_test_sd_changed(const char *path) { (void)path; }
unsigned char browser_agon_test_module_begin(unsigned int len)
{
    unsigned int off, n;
    if (disk_exists || len > sizeof disk) return 0;
    for (off = 0; off < len; off += n) {
        n = len - off > 256 ? 256 : len - off;
        if (!browser_agon_ram_read(BROWSER_AGON_SOURCE_OFF + off,
                                    disk + off, n)) return 0;
    }
    disk_exists = 1;
    disk_size = len;
    return 1;
}
unsigned char browser_agon_test_module_finish(unsigned char handle,
                                               unsigned long size)
{
    if (handle != 1 || size != disk_size) return 0;
    return browser_agon_ram_write(BROWSER_AGON_FILE_OFF,
                                   "/GBENCH/GBWS0.TMP",
                                   sizeof "/GBENCH/GBWS0.TMP") &&
           browser_agon_ram_write(BROWSER_AGON_FILE_SIZE_OFF, &size, 4);
}
unsigned char browser_agon_test_module_local(const char *path)
{ (void)path; return 0; }
unsigned char browser_agon_test_module_image(const char *path,
                                              unsigned short *length)
{ (void)path; (void)length; return 0; }
unsigned char browser_agon_test_module_save(const char *path)
{ (void)path; return 0; }

unsigned char gb_net_init(const unsigned char *cfg) { (void)cfg; return 1; }
unsigned char gb_agon_net_error(void) { return GB_AGON_NET_OK; }
unsigned char gb_net_resolve(const char *name, unsigned char *address)
{
    assert(!strcmp(name, "example.test"));
    memcpy(address, "\xc0\x00\x02\x01", 4);
    return fail_stage != ST_DNS;
}
unsigned char gb_net_open(void) { return fail_stage != ST_OPEN; }
unsigned char gb_net_connect(const unsigned char *address, unsigned int p)
{
    assert(!memcmp(address, "\xc0\x00\x02\x01", 4));
    assert(p == 8080);
    if (fail_stage == ST_CONNECT) return 0;
    assert(connection < reply_count);
    reply_pos = 0;
    connection++;
    return 1;
}
unsigned char gb_net_send(const unsigned char *buf, unsigned int len)
{
    assert(len < sizeof sent);
    memcpy(sent, buf, len);
    sent[len] = 0;
    return 1;
}
unsigned int gb_net_recv(unsigned char *buf, unsigned int max)
{
    const unsigned char *reply = replies[connection - 1];
    size_t left = reply_len[connection - 1] - reply_pos, n = left;
    pulls++;
    if (!left) { rx_status = end_status; return 0; }
    if (n > max) n = max;
    if (n > 17) n = 17;
    memcpy(buf, reply + reply_pos, n);
    reply_pos += n;
    rx_status = GB_NET_RX_DATA;
    return (unsigned int)n;
}
unsigned char gb_net_recv_status(void) { return rx_status; }
void gb_net_close(void) {}
void gb_agon_net_shutdown(void) { shutdowns++; }
void gb_curhide(void) {}
void gb_curshow(void) {}
void gb_fill(unsigned char x, unsigned char y, unsigned char w,
             unsigned char h, unsigned char p)
{ (void)x; (void)y; (void)w; (void)h; (void)p; }
void gb_frame(unsigned char x, unsigned char y, unsigned char w,
              unsigned char h, unsigned char p)
{ (void)x; (void)y; (void)w; (void)h; (void)p; }
void gb_text(unsigned char x, unsigned char y, const char *s)
{ (void)x; (void)y; (void)s; }
void gb_textbw(unsigned char x, unsigned char y, const char *s)
{ (void)x; (void)y; (void)s; }
unsigned char gb_getkey(void) { return 0; }
unsigned char gb_mx(void) { return mx; }
unsigned char gb_my(void) { return my; }
unsigned char gb_wm_x(void) { return win_x; }
unsigned char gb_wm_y(void) { return win_y; }
void gb_restore_parent(void) {}
void gb_wm_close(void) {}
void gb_wm_managed(const gb_mwin_t *window) { (void)window; }
void browser_agon_vdp_send(const void *p, unsigned int len)
{ (void)p; (void)len; }

static void reset(const char *first, const char *second)
{
    browser_agon_test_slot = 0;
    memset(browser_agon_test_ram, 0, sizeof browser_agon_test_ram);
    agon_browser_entry();
    replies[0] = (const unsigned char *)first;
    replies[1] = (const unsigned char *)second;
    reply_len[0] = strlen(first);
    reply_len[1] = second ? strlen(second) : 0;
    reply_count = second ? 2 : 1;
    connection = rx_status = fail_stage = 0;
    end_status = GB_NET_RX_CLOSED;
    pulls = shutdowns = 0;
    disk_exists = source_file = source_owned = spool_handle = 0;
    copy_url(url, "http://example.test:8080/start");
    redirects = 0;
}

static void load(void);
static unsigned char find_row_for_test(unsigned char mark);

static void test_spool(void)
{
    static char reply[19000];
    unsigned long stored_size = 0;
    const char *head = "HTTP/1.0 200 OK\r\nConnection: close\r\n\r\n";
    size_t h = strlen(head);
    memset(reply, ' ', sizeof reply);
    memcpy(reply, head, h);
    memcpy(reply + h, "<title>Large page</title><p>Spool works</p>", 43);
    reply[sizeof reply - 1] = 0;
    reset(reply, 0);
    load();
    assert(have_page && source_file && source_owned);
    assert(disk_exists && disk_size == strlen(reply) - h);
    assert(browser_agon_ram_read(BROWSER_AGON_FILE_SIZE_OFF, &stored_size, 4));
    assert(stored_size == disk_size);
    assert(meta.flags & BROWSER_AGON_FLAG_FILE_SOURCE);
    assert(!strcmp(meta.title, "Large page"));
    cleanup_source();
    assert(!disk_exists);
}

static void test_image_response(void)
{
    static const char page[] =
        "HTTP/1.0 200 OK\r\nConnection: close\r\n\r\n"
        "<title>Image</title><img src='photo.pic' alt='Photo'>";
    static unsigned char reply[96];
    static const unsigned char pic[] = {
        'G','B','P','C',2,6,4,0,4,0,0,10,12,26,
        0x1b,0x1b,0x1b,0x1b
    };
    const char *head = "HTTP/1.0 200 OK\r\nContent-Length: 18\r\n\r\n";
    size_t h = strlen(head);
    unsigned int guard = 1000;
    memcpy(reply, head, h);
    memcpy(reply + h, pic, sizeof pic);
    reset(page, 0);
    replies[1] = reply;
    reply_len[1] = h + sizeof pic;
    reply_count = 2;
    load();
    assert(have_page && find_row_for_test(BROWSER_IMAGE_MARK));
    start_visible_image();
    assert(image_loading && state == ST_INIT);
    while (state != ST_IDLE && guard--) network_tick();
    assert(guard && image_ready && image_w == 4 && image_h == 4);
    assert(image_len == sizeof pic);
    assert(!strcmp(url, "http://example.test:8080/start"));
}

static void test_proxy_and_local_links(void)
{
    static const char page[] = "HTTP/1.0 200 OK\r\n\r\n<p>Hi</p>";
    reset(page, 0);
    copy_url(proxy, "http://proxy.test:3128");
    assert(prepare_request(url));
    assert(!strcmp(host, "proxy.test") && port == 3128);
    assert(strstr(request, "GET http://example.test:8080/start HTTP/1.0\r\n"));
    assert(strstr(request, "Host: example.test:8080\r\n"));
    copy_url(url, "file:/PAGES/INDEX.HTM");
    assert(resolve_href("../NEXT.HTM"));
    assert(!strcmp(url_result, "file:/NEXT.HTM"));
    assert(resolve_href("/OTHER.HTM"));
    assert(!strcmp(url_result, "file:/OTHER.HTM"));
}

static void load(void)
{
    unsigned int guard = 2000;
    start_page();
    while (state != ST_IDLE && guard--) network_tick();
    assert(guard);
}

static void stall_after_body(void)
{
    reset("HTTP/1.1 200 OK\r\nConnection: close\r\n\r\n<title>Test</title>", 0);
    end_status = GB_NET_RX_IDLE;
    now = 65530;
    start_page();
    for (unsigned int i = 0; i < 16; ++i) {
        unsigned int before = pulls;
        network_tick();
        assert(pulls <= before + 1);
        if (state == ST_RECV && rx_status == GB_NET_RX_IDLE) break;
    }
    assert(state == ST_RECV && header_done && bytes_done == 19);
    assert(!shutdowns && network_active);
}

static void test_connect_failure(void)
{
    static const char *errors[] = {"DNS lookup failed", "Socket failed", "TCP connect failed"};
    for (unsigned char i = ST_DNS; i <= ST_CONNECT; ++i) {
        reset("HTTP/1.0 200 OK\r\n\r\n<title>Test</title>", 0);
        fail_stage = i;
        load();
        assert(!strcmp(status, errors[i-ST_DNS]) && !network_active && shutdowns == 1);
        assert(!connection && !pulls);
        fail_stage = 0;
        load();
        assert(have_page && shutdowns == 2);
    }
}

static void test_slow_receive(void)
{
    stall_after_body();
    now += RX_IDLE_TICKS - 1;
    network_tick();
    assert(state == ST_RECV);
    end_status = GB_NET_RX_CLOSED;
    network_tick();
    assert(have_page && !strcmp(meta.title, "Test") && shutdowns == 1);

    stall_after_body();
    now += RX_IDLE_TICKS;
    network_tick();
    assert(state == ST_IDLE && !strcmp(status, "Network timeout") && shutdowns == 1);

    stall_after_body();
    end_status = GB_NET_RX_TIMEOUT;
    network_tick();
    assert(state == ST_IDLE && !strcmp(status, "Adapter timeout") && shutdowns == 1);

    stall_after_body();
    win_x = 74; win_y = 11;
    mx = win_x + 58; my = win_y + URL_Y + 4;
    click_page();
    assert(state == ST_IDLE && !strcmp(status, "Cancelled") && shutdowns == 1);
    win_x = 0; win_y = WINDOW_Y;
}

static void test_non_gbpc(void)
{
    reset("HTTP/1.1 200 OK\r\nConnection: close\r\n\r\n"
          "<title>Test</title><img src='pic.gif' alt='Alt'>",
          "HTTP/1.1 200 OK\r\n\r\nGIF89a..............................");
    load();
    start_visible_image();
    end_status = GB_NET_RX_IDLE;
    for (unsigned int i = 0; i < 12; ++i) network_tick();
    assert(state == ST_IDLE && have_page && !image_ready && !image_loading);
    assert(reply_pos < reply_len[1] && shutdowns == 2);
    start_visible_image();
    assert(state == ST_IDLE && !strcmp(status, "Page complete"));
}

static unsigned char find_row_for_test(unsigned char mark)
{
    unsigned char i;
    for (i = 0; i < meta.hist_count; i++)
        if (read_row(i) && (unsigned char)rowbuf[0] == mark) return 1;
    return 0;
}

static void test_html(void)
{
    static const char body[] =
        "<title>Test</title><p>Hello</p><a href='next'>Next</a>"
        "<form action='/search'><input type='text' name='q' value='one'></form>"
        "<table><tr><td>A</td><td>B</td><td>C</td><td>D</td></tr></table>";
    static char reply[512];
    char source[sizeof body];
    unsigned char i, tables = 0;
    snprintf(reply, sizeof reply,
             "HTTP/1.0 200 OK\r\nContent-Length: %zu\r\n\r\n%s",
             sizeof body - 1, body);
    reset(reply, 0);
    load();
    assert(have_page);
    assert(!strcmp(status, "Page complete"));
    assert(!strcmp(meta.title, "Test"));
    assert(meta.flags & BROWSER_AGON_FLAG_FORM);
    assert(meta.source_len == sizeof body - 1);
    assert(browser_agon_ram_read(BROWSER_AGON_SOURCE_OFF,
                                 source, sizeof body - 1));
    source[sizeof body - 1] = 0;
    assert(!strcmp(source, body));
    assert(find_row_for_test(BROWSER_LINK_MARK));
    for (i = 0; i < meta.hist_count; i++) {
        if (!read_row(i) || rowbuf[0] != BROWSER_TABLE_MARK) continue;
        assert(rowbuf[BROWSER_TABLE_COUNT] == 2);
        if (tables == 1) {
            assert(read_resource(field(BROWSER_TABLE_HEADER + BROWSER_TABLE_TEXT),
                                 textbuf));
            assert(!strcmp(textbuf, "C"));
            assert(read_resource(field(BROWSER_TABLE_HEADER +
                                       BROWSER_TABLE_CELL_SIZE + BROWSER_TABLE_TEXT),
                                 textbuf));
            assert(!strcmp(textbuf, "D"));
        }
        tables++;
    }
    assert(tables == 2);
    assert(strstr(sent, "GET /start HTTP/1.0\r\nHost: example.test:8080\r\n"));
    open_link("next");
    assert(!strcmp(back_url, "http://example.test:8080/start"));
    assert(!strcmp(url, "http://example.test:8080/next"));
}

static void test_redirect(void)
{
    static const char first[] =
        "HTTP/1.1 302 Found\r\nLocation: /final\r\nContent-Length: 0\r\n\r\n";
    static const char second[] =
        "HTTP/1.0 200 OK\r\nContent-Length: 9\r\n\r\n<p>Hi</p>";
    reset(first, second);
    load();
    assert(connection == 2);
    assert(have_page && !strcmp(url, "http://example.test:8080/final"));
    assert(meta.source_len == 9);
    assert(!strcmp(status, "Page complete"));
}

static void test_form(void)
{
    static const char first[] =
        "HTTP/1.0 200 OK\r\n\r\n"
        "<title>Search</title><form action='/search'>"
        "<input type='text' name='q' value='one'></form>";
    reset(first, first);
    load();
    assert(meta.flags & BROWSER_AGON_FLAG_FORM);
    strcpy(meta.form_value, "one two");
    submit_form();
    assert(!strcmp(url, "http://example.test:8080/search?q=one+two"));
    load();
    assert(strstr(sent, "GET /search?q=one+two HTTP/1.0\r\n"));
}

static void test_chunked_and_bounds(void)
{
    static const char chunked[] =
        "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n"
        "9\r\n<p>Hi</p>\r\n0\r\n\r\n";
    static const char too_large[] =
        "HTTP/1.0 200 OK\r\nContent-Length: 300000\r\n\r\n";
    reset(chunked, 0);
    load();
    assert(have_page && meta.source_len == 9);
    reset(too_large, 0);
    load();
    assert(!have_page && !strcmp(status, "Page too large"));
}

int main(void)
{
    test_html();
    test_redirect();
    test_form();
    test_chunked_and_bounds();
    test_connect_failure();
    test_slow_receive();
    test_non_gbpc();
    test_spool();
    test_image_response();
    test_proxy_and_local_links();
    return 0;
}
