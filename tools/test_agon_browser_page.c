#include <assert.h>
#include <string.h>
#include "../apps/browser/agon_page.h"
#include "../lib/gb/gbbrowser.h"

extern unsigned char browser_agon_test_slot;
extern unsigned char browser_agon_test_ram[3][BROWSER_AGON_RAM_SIZE];

static BrowserAgonMeta meta;
static const unsigned char *file_data;
static unsigned long file_size, file_pos;

unsigned char browser_agon_test_file_open(const char *path)
{ return (unsigned char)(!strcmp(path, "/TEST.HTM") && file_data != 0 && (file_pos = 0, 1)); }
unsigned int browser_agon_test_file_read(void *out, unsigned int len)
{
    if (len > file_size - file_pos) len = (unsigned int)(file_size - file_pos);
    memcpy(out, file_data + file_pos, len);
    file_pos += len;
    return len;
}
void browser_agon_test_file_close(void) {}
void browser_agon_vdp_send(const void *p, unsigned int len)
{ (void)p; (void)len; }

static void put_page(const char *source)
{
    size_t len = strlen(source);
    assert(len <= BROWSER_AGON_SOURCE_MAX);
    memset(&meta, 0, sizeof meta);
    meta.source_len = (unsigned int)len;
    assert(browser_agon_ram_write(BROWSER_AGON_META_OFF, &meta, sizeof meta));
    memcpy(browser_agon_test_ram[browser_agon_test_slot] +
           BROWSER_AGON_SOURCE_OFF, source, len);
    assert(browser_agon_page_render());
    assert(browser_agon_ram_read(BROWSER_AGON_META_OFF, &meta, sizeof meta));
}

static const unsigned char *find_row(unsigned char mark)
{
    unsigned int i;
    for (i = 0; i < meta.hist_count; i++) {
        const unsigned char *p = browser_agon_test_ram[browser_agon_test_slot] +
                                 i * BROWSER_AGON_LINE_SIZE;
        if (p[0] == mark) return p;
    }
    return 0;
}

static const char *resource(unsigned int off)
{
    assert(off >= BROWSER_AGON_RESOURCE_OFF && off < meta.resource_tail);
    return (const char *)(browser_agon_test_ram[browser_agon_test_slot] + off);
}

static unsigned int field(const unsigned char *p, unsigned char pos)
{
    return (unsigned int)p[pos] | ((unsigned int)p[pos + 1] << 8);
}

static void test_features(void)
{
    const unsigned char *row;
    put_page("<title>Hello &amp; Bye</title><p>First line</p>"
             "<a href='next.html'>Next</a>"
             "<form action='/find' method='get'>"
             "<input type='text' name='q' value='old'></form>"
             "<img src='photo.gbpc' alt='Picture'>"
             "<table><tr><td>A</td><td><a href='item'>B</a></td>"
             "</tr></table>");
    assert(!strcmp(meta.title, "Hello & Bye"));
    assert(!strcmp(meta.form_action, "/find"));
    assert(!strcmp(meta.form_name, "q"));
    assert(!strcmp(meta.form_value, "old"));
    assert(meta.flags & BROWSER_AGON_FLAG_FORM);
    assert(meta.hist_count >= BROWSER_IMAGE_ROWS + 4);
    row = find_row(BROWSER_LINK_MARK);
    assert(row && !strcmp((const char *)row + 3, "Next"));
    assert(!strcmp(resource(field(row, 1)), "next.html"));
    assert(find_row(BROWSER_FORM_MARK));
    row = find_row(BROWSER_IMAGE_MARK);
    assert(row && !strcmp((const char *)row + 3, "Picture"));
    assert(!strcmp(resource(field(row, 1)), "photo.gbpc"));
    assert(find_row(BROWSER_IMAGE_CONT_MARK));
    row = find_row(BROWSER_TABLE_MARK);
    assert(row && row[BROWSER_TABLE_GRID] == 2);
    assert(row[BROWSER_TABLE_COUNT] == 2);
    assert(!strcmp(resource(field(row, BROWSER_TABLE_HEADER +
                                  BROWSER_TABLE_TEXT)), "A"));
    assert(!strcmp(resource(field(row, BROWSER_TABLE_HEADER +
                                  BROWSER_TABLE_CELL_SIZE +
                                  BROWSER_TABLE_LINK)), "item"));
    assert(!strcmp(resource(field(row, BROWSER_TABLE_HEADER +
                                  BROWSER_TABLE_CELL_SIZE +
                                  BROWSER_TABLE_TEXT)), "B"));
    assert(find_row(BROWSER_TABLE_CONT_MARK));
    strcpy(meta.form_value, "a & b");
    assert(browser_agon_ram_write(BROWSER_AGON_META_OFF, &meta, sizeof meta));
    assert(browser_agon_page_form_url());
    assert(browser_agon_ram_read(BROWSER_AGON_META_OFF, &meta, sizeof meta));
    assert(!strcmp(meta.form_url, "/find?q=a+%26+b"));
}

static void test_file_source(void)
{
    static unsigned char large[20000];
    unsigned long expected = sizeof large;
    memset(large, ' ', sizeof large);
    memcpy(large, "<title>SD page</title><p>File-backed text</p>", 44);
    file_data = large;
    file_size = sizeof large;
    memset(&meta, 0, sizeof meta);
    meta.flags = BROWSER_AGON_FLAG_FILE_SOURCE;
    assert(browser_agon_ram_write(BROWSER_AGON_META_OFF, &meta, sizeof meta));
    assert(browser_agon_ram_write(BROWSER_AGON_FILE_OFF, "/TEST.HTM", 10));
    assert(browser_agon_ram_write(BROWSER_AGON_FILE_SIZE_OFF, &expected, 4));
    assert(browser_agon_page_render());
    assert(file_pos == expected);
    assert(browser_agon_ram_read(BROWSER_AGON_META_OFF, &meta, sizeof meta));
    assert(meta.flags & BROWSER_AGON_FLAG_FILE_SOURCE);
    assert(!strcmp(meta.title, "SD page"));
    assert(meta.hist_count > 0);
    file_size--;
    assert(!browser_agon_page_render());
    file_data = 0;
}

static void test_bounds_and_isolation(void)
{
    static char source[4096];
    unsigned int i, pos = 0;
    unsigned char first_row[BROWSER_AGON_LINE_SIZE];
    browser_agon_test_slot = 0;
    memcpy(first_row, browser_agon_test_ram[0], sizeof first_row);
    browser_agon_test_slot = 1;
    for (i = 0; i < 350; i++) {
        memcpy(source + pos, "<p>x</p>", 8);
        pos += 8;
    }
    source[pos] = 0;
    put_page(source);
    assert(meta.hist_count == BROWSER_AGON_CACHE_LINES);
    assert(meta.flags & BROWSER_AGON_FLAG_FULL);
    assert(meta.resource_tail <= BROWSER_AGON_IMAGE_OFF);
    assert(!memcmp(first_row, browser_agon_test_ram[0], sizeof first_row));
    meta.source_len = BROWSER_AGON_SOURCE_MAX + 1;
    assert(browser_agon_ram_write(BROWSER_AGON_META_OFF, &meta, sizeof meta));
    assert(!browser_agon_page_render());
}

int main(void)
{
    assert(sizeof meta == 254);
    memset(browser_agon_test_ram, 0, sizeof browser_agon_test_ram);
    browser_agon_test_slot = 0;
    test_features();
    test_file_source();
    test_bounds_and_isolation();
    return 0;
}
