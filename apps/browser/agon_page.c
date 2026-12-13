#include "agon_page.h"
#include "agon_image.h"
#include "gbbrowser.h"
#ifndef BROWSER_AGON_PAGE_HOST
#include "gbagon.h"
#else
extern unsigned char browser_agon_test_file_open(const char *path);
extern unsigned int browser_agon_test_file_read(void *buf, unsigned int len);
extern void browser_agon_test_file_close(void);
#endif

#define LINE_SIZE BROWSER_AGON_LINE_SIZE
#define TEXT_COLS 48U
#define LINK_MAX BROWSER_LINK_MAX
#define ALT_MAX 23U
#define INVALID_OFFSET BROWSER_INVALID_OFFSET
#define IMAGE_ROWS BROWSER_IMAGE_ROWS
#define TABLE_GRID_MAX 2U
#define TABLE_ACTIVE 1U
#define TABLE_IN_ROW 2U
#define TABLE_IN_CELL 4U

static BrowserAgonMeta meta;
static char pending[LINE_SIZE];
static unsigned char pending_len;
static unsigned char link_active, link_image;
static unsigned int link_off;
static unsigned char table_state, table_grid_cols, table_row_cells, table_depth;
static unsigned int table_cell_image, table_cell_link;
static char table_row[BROWSER_TABLE_MAX_CELLS * BROWSER_TABLE_CELL_SIZE];
static unsigned char title_len;

static char tag_buf[112], url_buf[48], alt_buf[24], entity_buf[10];

static unsigned char write_ram(unsigned int off, const void *buf, unsigned int len)
{
    if (!browser_agon_ram_write(off, buf, len)) {
        meta.flags |= BROWSER_AGON_FLAG_IO_ERROR;
        return 0;
    }
    return 1;
}

static void add_line(void)
{
    if (meta.hist_count >= BROWSER_AGON_CACHE_LINES) {
        meta.flags |= BROWSER_AGON_FLAG_FULL;
    } else {
        pending[pending_len] = 0;
        if (write_ram((unsigned int)meta.hist_count * LINE_SIZE,
                      pending, (unsigned int)pending_len + 1U))
            meta.hist_count++;
    }
    pending_len = 0;
}

static unsigned int store_resource(const char *text)
{
    unsigned char n = 0;
    unsigned int off = meta.resource_tail;
    while (text[n] && n < LINK_MAX) n++;
    if (!n || (unsigned int)(off + n + 1U) > BROWSER_AGON_IMAGE_OFF)
        return INVALID_OFFSET;
    if (!write_ram(off, text, (unsigned int)n + 1U)) return INVALID_OFFSET;
    meta.resource_tail = (unsigned int)(off + n + 1U);
    return off;
}

static void table_put(unsigned char cell, unsigned char field, unsigned int value)
{
    unsigned char pos = (unsigned char)(cell * BROWSER_TABLE_CELL_SIZE + field);
    table_row[pos] = (char)value;
    table_row[pos + 1] = (char)(value >> 8);
}

static unsigned int table_get(unsigned char cell, unsigned char field)
{
    unsigned char pos = (unsigned char)(cell * BROWSER_TABLE_CELL_SIZE + field);
    return (unsigned char)table_row[pos] |
           ((unsigned int)(unsigned char)table_row[pos + 1] << 8);
}

static void table_emit_row(void)
{
    unsigned char start = 0, cell, count, i, rows, parent, have_image;
    if (!table_row_cells) return;
    if (!table_grid_cols) {
        table_grid_cols = table_row_cells;
        if (table_grid_cols > TABLE_GRID_MAX) table_grid_cols = TABLE_GRID_MAX;
    }
    while (start < table_row_cells && !(meta.flags & BROWSER_AGON_FLAG_FULL)) {
        count = (unsigned char)(table_row_cells - start);
        if (count > table_grid_cols) count = table_grid_cols;
        have_image = 0;
        pending[0] = BROWSER_TABLE_MARK;
        pending[BROWSER_TABLE_GRID] = (char)table_grid_cols;
        pending[BROWSER_TABLE_COUNT] = (char)count;
        for (cell = 0; cell < count; cell++) {
            unsigned char source = (unsigned char)(start + cell);
            unsigned char dst = (unsigned char)(BROWSER_TABLE_HEADER +
                cell * BROWSER_TABLE_CELL_SIZE);
            unsigned char src = (unsigned char)(source * BROWSER_TABLE_CELL_SIZE);
            for (i = 0; i < BROWSER_TABLE_CELL_SIZE; i++)
                pending[dst + i] = table_row[src + i];
            if (table_get(source, BROWSER_TABLE_IMAGE) != INVALID_OFFSET)
                have_image = 1;
        }
        rows = have_image ? IMAGE_ROWS : BROWSER_TABLE_TEXT_ROWS;
        pending[BROWSER_TABLE_ROWS] = (char)rows;
        pending_len = (unsigned char)(BROWSER_TABLE_HEADER +
            count * BROWSER_TABLE_CELL_SIZE);
        parent = meta.hist_count;
        add_line();
        for (i = 1; i < rows && !(meta.flags & BROWSER_AGON_FLAG_FULL); i++) {
            pending[0] = BROWSER_TABLE_CONT_MARK;
            pending[1] = (char)parent;
            pending_len = 2;
            add_line();
        }
        start = (unsigned char)(start + count);
    }
    table_row_cells = 0;
}

static void table_close_cell(void)
{
    unsigned int text_off = INVALID_OFFSET;
    unsigned char cell;
    if (!(table_state & TABLE_IN_CELL)) return;
    while (pending_len && pending[pending_len - 1] == ' ') pending_len--;
    if (pending_len) {
        pending[pending_len] = 0;
        text_off = store_resource(pending);
    }
    pending_len = 0;
    cell = table_row_cells;
    if (cell < BROWSER_TABLE_MAX_CELLS) {
        table_put(cell, BROWSER_TABLE_IMAGE, table_cell_image);
        table_put(cell, BROWSER_TABLE_LINK, table_cell_link);
        table_put(cell, BROWSER_TABLE_TEXT, text_off);
        table_row_cells++;
    }
    table_cell_image = table_cell_link = INVALID_OFFSET;
    link_active = link_image = 0;
    table_state &= (unsigned char)~TABLE_IN_CELL;
}

static void table_close_row(void)
{
    if (!(table_state & TABLE_IN_ROW)) return;
    table_close_cell();
    table_emit_row();
    table_state &= (unsigned char)~TABLE_IN_ROW;
}

static void output_break(unsigned char kind);

static void table_tag(unsigned char kind, unsigned char attr_start)
{
    (void)attr_start;
    if (!table_depth &&
        (kind == GB_HTML_ROW_OPEN || kind == GB_HTML_ROW_CLOSE)) {
        output_break(1);
        return;
    }
    if (kind == GB_HTML_TABLE_OPEN) {
        if (table_depth) { table_depth++; return; }
        output_break(1);
        table_depth = 1;
        table_state = TABLE_ACTIVE;
        table_grid_cols = table_row_cells = 0;
        return;
    }
    if (!table_depth) return;
    if (kind == GB_HTML_TABLE_CLOSE) {
        if (table_depth > 1) { table_depth--; return; }
        table_close_row();
        table_depth = table_state = 0;
        output_break(1);
        return;
    }
    if (table_depth > 1) return;
    if (kind == GB_HTML_ROW_OPEN) {
        table_close_row();
        table_row_cells = 0;
        table_state |= TABLE_IN_ROW;
    } else if (kind == GB_HTML_ROW_CLOSE) {
        table_close_row();
    } else if (kind == GB_HTML_CELL_OPEN || kind == GB_HTML_HEADER_OPEN) {
        if (!(table_state & TABLE_IN_ROW)) {
            table_row_cells = 0;
            table_state |= TABLE_IN_ROW;
        }
        table_close_cell();
        if (table_row_cells >= BROWSER_TABLE_MAX_CELLS) table_emit_row();
        pending_len = 0;
        table_cell_image = table_cell_link = INVALID_OFFSET;
        table_state |= TABLE_IN_CELL;
    } else if (kind == GB_HTML_CELL_CLOSE || kind == GB_HTML_HEADER_CLOSE) {
        table_close_cell();
    }
}

static void output_char(unsigned char c)
{
    if (c < 32 || c >= 127) c = '?';
    if (table_state & TABLE_ACTIVE) {
        if ((table_state & TABLE_IN_CELL) && pending_len < ALT_MAX)
            pending[pending_len++] = (char)c;
        return;
    }
    if (link_active) {
        if (pending_len < TEXT_COLS - 3U) pending[pending_len++] = (char)c;
        return;
    }
    pending[pending_len++] = (char)c;
    if (pending_len >= TEXT_COLS) add_line();
}

static void output_break(unsigned char kind)
{
    if (table_state & TABLE_ACTIVE) {
        if ((table_state & TABLE_IN_CELL) && pending_len &&
            pending[pending_len - 1] != ' ' && pending_len < ALT_MAX)
            pending[pending_len++] = ' ';
        return;
    }
    if (link_active) {
        if (pending_len && pending[pending_len - 1] != ' ' &&
            pending_len < TEXT_COLS - 3U) pending[pending_len++] = ' ';
        return;
    }
    if (pending_len) add_line();
    else if (kind == 2 && meta.hist_count) add_line();
}

static void output_text(const char *s)
{
    while (*s) output_char((unsigned char)*s++);
}

static void title_char(unsigned char c)
{
    if (title_len < 31U && c >= 32 && c < 127) {
        meta.title[title_len++] = (char)c;
        meta.title[title_len] = 0;
    }
}

static void emit_link_line(void)
{
    unsigned char i;
    if (!pending_len && link_image) return;
    if (!pending_len) {
        pending[0] = 'L'; pending[1] = 'i'; pending[2] = 'n'; pending[3] = 'k';
        pending_len = 4;
    }
    if (link_off != INVALID_OFFSET) {
        i = pending_len;
        while (i) { i--; pending[i + 3] = pending[i]; }
        pending[0] = BROWSER_LINK_MARK;
        pending[1] = (char)link_off;
        pending[2] = (char)(link_off >> 8);
        pending_len = (unsigned char)(pending_len + 3);
    }
    add_line();
}

static void link_begin(const char *href)
{
    if (table_state & TABLE_IN_CELL) {
        table_cell_link = store_resource(href);
        link_active = 1;
        return;
    }
    output_break(1);
    link_off = store_resource(href);
    link_active = 1;
    link_image = pending_len = 0;
}

static void link_end(void)
{
    if (table_state & TABLE_IN_CELL) { link_active = 0; return; }
    if (link_active) {
        emit_link_line();
        link_active = link_image = 0;
    } else output_break(1);
}

static void image_tag(const char *src, const char *alt)
{
    unsigned int image_off;
    unsigned char i, parent;
    if (!*src) { output_text(alt); return; }
    if (table_state & TABLE_IN_CELL) {
        if (table_cell_image == INVALID_OFFSET)
            table_cell_image = store_resource(src);
        if (!pending_len) output_text(*alt ? alt : "Image");
        return;
    }
    if (link_active) {
        if (!pending_len) output_text(*alt ? alt : "Image");
        emit_link_line();
        link_image = 1;
    } else output_break(1);
    image_off = store_resource(src);
    if (image_off == INVALID_OFFSET) { output_text(alt); return; }
    parent = meta.hist_count;
    pending[0] = BROWSER_IMAGE_MARK;
    pending[1] = (char)image_off;
    pending[2] = (char)(image_off >> 8);
    i = 0;
    while (alt[i] && i < LINE_SIZE - 4U) { pending[i + 3] = alt[i]; i++; }
    pending_len = (unsigned char)(i + 3);
    add_line();
    for (i = 1; i < IMAGE_ROWS && !(meta.flags & BROWSER_AGON_FLAG_FULL); i++) {
        pending[0] = BROWSER_IMAGE_CONT_MARK;
        pending[1] = (char)parent;
        pending_len = 2;
        add_line();
    }
}

#define GB_FORM_EXTERNAL_STORAGE 1
#define GB_FORM_ACTION meta.form_action
#define GB_FORM_NAME meta.form_name
#define GB_FORM_VALUE meta.form_value
#define GB_FORM_URL meta.form_url
#define GB_FORM_ACTIVE form_active
static unsigned char form_active;
#include "gbform.h"

static void form_tag(unsigned char kind, unsigned char attr_start)
{
    if (table_state & TABLE_ACTIVE) return;
    if (gb_form_process(kind, tag_buf + attr_start)) {
        output_break(1);
        pending[0] = BROWSER_FORM_MARK;
        pending_len = 1;
        add_line();
        pending[0] = BROWSER_FORM_CONT_MARK;
        pending_len = 1;
        add_line();
        meta.flags |= BROWSER_AGON_FLAG_FORM;
    }
}

#define GB_HTML_TAG_MAX 111
#define GB_HTML_URL_MAX 47
#define GB_HTML_ALT_MAX 23
#define GB_HTML_EXTERNAL_STORAGE 1
#define GB_HTML_TAG_BUFFER tag_buf
#define GB_HTML_URL_BUFFER url_buf
#define GB_HTML_ALT_BUFFER alt_buf
#define GB_HTML_ENTITY_BUFFER entity_buf
#define GB_HTML_RAW_ATTRS 1
#define GB_HTML_NO_FORM_CLOSE 1
#define GB_HTML_NAMED_ENTITIES_ONLY 1
#define GB_HTML_EMIT_TEXT(c) output_char(c)
#define GB_HTML_EMIT_TITLE(c) title_char(c)
#define GB_HTML_EMIT_BREAK(k) output_break(k)
#define GB_HTML_LINK_BEGIN(u) link_begin(u)
#define GB_HTML_LINK_END() link_end()
#define GB_HTML_IMAGE(s,a) image_tag(s,a)
#define GB_HTML_FORM_TAG(k,a) form_tag(k,a)
#define GB_HTML_TABLE_TAG(k,a) table_tag(k,a)
#include "gbhtml.h"

unsigned char browser_agon_page_render(void)
{
    unsigned char chunk[256];
    unsigned int pos = 0, n;
    unsigned long file_size = 0, file_pos = 0;
    unsigned char file_source, handle = 0;
    char file_path[BROWSER_AGON_FILE_MAX];
    if (!browser_agon_ram_read(BROWSER_AGON_META_OFF, &meta, sizeof(meta)))
        return 0;
    file_source = (unsigned char)(meta.flags & BROWSER_AGON_FLAG_FILE_SOURCE);
    if (!file_source && meta.source_len > BROWSER_AGON_SOURCE_MAX) return 0;
    if (file_source) {
        if (!browser_agon_ram_read(BROWSER_AGON_FILE_OFF, file_path,
                                    sizeof file_path) ||
            !browser_agon_ram_read(BROWSER_AGON_FILE_SIZE_OFF, &file_size, 4))
            return 0;
        file_path[sizeof file_path - 1] = 0;
        if (!file_path[0]) return 0;
#ifdef BROWSER_AGON_PAGE_HOST
        handle = browser_agon_test_file_open(file_path);
#else
        handle = gb_sd_open(file_path);
#endif
        if (!handle) return 0;
    }
    meta.resource_tail = BROWSER_AGON_RESOURCE_OFF;
    meta.hist_count = title_len = pending_len = 0;
    meta.flags = file_source;
    link_active = link_image = table_state = table_grid_cols = 0;
    table_row_cells = table_depth = form_active = 0;
    link_off = table_cell_image = table_cell_link = INVALID_OFFSET;
    meta.title[0] = meta.form_action[0] = meta.form_name[0] = 0;
    meta.form_value[0] = meta.form_url[0] = 0;
    gb_html_reset();
    while ((file_source ? file_pos < file_size : pos < meta.source_len) &&
           !(meta.flags & BROWSER_AGON_FLAG_IO_ERROR)) {
        n = file_source ? (file_size - file_pos >= sizeof chunk ?
                           sizeof chunk : (unsigned int)(file_size - file_pos)) :
                          (unsigned int)(meta.source_len - pos);
        if (n > sizeof(chunk)) n = sizeof(chunk);
        if (file_source) {
#ifdef BROWSER_AGON_PAGE_HOST
            if (browser_agon_test_file_read(chunk, n) != n) {
#else
            gb_sd_select(handle);
            if (gb_sd_read(chunk, n) != n) {
#endif
                meta.flags |= BROWSER_AGON_FLAG_IO_ERROR;
                break;
            }
            file_pos += n;
        } else if (!browser_agon_ram_read(BROWSER_AGON_SOURCE_OFF + pos, chunk, n)) {
            meta.flags |= BROWSER_AGON_FLAG_IO_ERROR;
            break;
        }
        gb_html_feed(chunk, n);
        pos = (unsigned int)(pos + n);
    }
    if (file_source) {
#ifdef BROWSER_AGON_PAGE_HOST
        browser_agon_test_file_close();
#else
        gb_sd_close(handle);
#endif
    }
    gb_html_end();
    if (table_depth) table_tag(GB_HTML_TABLE_CLOSE, 0);
    if (pending_len) add_line();
    if (!browser_agon_ram_write(BROWSER_AGON_META_OFF, &meta, sizeof(meta)))
        return 0;
    return (unsigned char)!(meta.flags & BROWSER_AGON_FLAG_IO_ERROR);
}

unsigned char browser_agon_page_form_url(void)
{
    unsigned char ok;
    if (!browser_agon_ram_read(BROWSER_AGON_META_OFF, &meta, sizeof(meta)))
        return 0;
    ok = gb_form_build_url();
    if (!browser_agon_ram_write(BROWSER_AGON_META_OFF, &meta, sizeof(meta)))
        return 0;
    return ok;
}

#ifndef BROWSER_AGON_PAGE_HOST
int main(void)
{
    unsigned char op = *(volatile unsigned char *)0x1700;
    unsigned char ok = 0;
    if (op == 1) ok = browser_agon_page_render();
    else if (op == 2) ok = browser_agon_page_form_url();
    else if (op == 3) {
        unsigned char w, h;
        ok = browser_agon_image_upload(*(volatile unsigned int *)0x1701, &w, &h);
        if (ok) {
            *(volatile unsigned char *)0x1701 = w;
            *(volatile unsigned char *)0x1702 = h;
        }
    } else if (op == 4) { browser_agon_image_clear(); ok = 1; }
    *(volatile unsigned char *)0x1704 = ok;
    return 0;
}
#endif
