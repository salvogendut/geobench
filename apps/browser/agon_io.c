#include "agon_io.h"
#include "agon_page.h"
#include "gbagon.h"
#include <string.h>

#define SOURCE_FILE_MAX 262144UL
#define IMAGE_SLOT_SIZE (BROWSER_AGON_PAGE_SIZE - BROWSER_AGON_IMAGE_OFF)

unsigned char browser_agon_io_info[288];
unsigned char browser_agon_io_data[256];
static char spool[] = "/GBENCH/GBWS0.TMP";
static char stage[] = "/GBENCH/GBWV0.TMP";
static char backup[] = "/GBENCH/GBWB0.BAK";

#ifdef BROWSER_AGON_IO_HOST
extern unsigned char browser_agon_test_slot;
#define IO_SLOT browser_agon_test_slot
#else
#define IO_SLOT (*(volatile unsigned char *)0x17e6)
#endif

static void slot_name(char *path, unsigned char len)
{ path[len - 6U] = (char)('0' + IO_SLOT); }

static unsigned long stat_size(void)
{
    return (unsigned long)browser_agon_io_info[0] |
           ((unsigned long)browser_agon_io_info[1] << 8) |
           ((unsigned long)browser_agon_io_info[2] << 16) |
           ((unsigned long)browser_agon_io_info[3] << 24);
}

static unsigned char store_source_file(const char *path, unsigned long size)
{
    unsigned int n = (unsigned int)strlen(path) + 1U;
    return n <= BROWSER_AGON_FILE_MAX &&
           browser_agon_ram_write(BROWSER_AGON_FILE_OFF, path, n) &&
           browser_agon_ram_write(BROWSER_AGON_FILE_SIZE_OFF, &size, 4);
}

static unsigned char read_arg(void)
{
    if (!browser_agon_ram_read(BROWSER_AGON_ARG_OFF, browser_agon_io_data,
                                sizeof browser_agon_io_data)) return 0;
    browser_agon_io_data[sizeof browser_agon_io_data - 1U] = 0;
    return browser_agon_io_data[0] != 0;
}

unsigned char browser_agon_io_begin_spool(unsigned int len)
{
    unsigned int off, n;
    unsigned char h;
    slot_name(spool, sizeof spool);
    h = gb_sd_create(spool);
    if (!h) return 0;
    for (off = 0; off < len; off += n) {
        n = len - off >= sizeof browser_agon_io_data ?
            sizeof browser_agon_io_data : len - off;
        if (!browser_agon_ram_read(BROWSER_AGON_SOURCE_OFF + off,
                                    browser_agon_io_data, n)) break;
        gb_sd_select(h);
        if (gb_sd_write(browser_agon_io_data, n) != n) break;
    }
    if (off == len) return h;
    gb_sd_close(h);
    gb_sd_delete(spool);
    return 0;
}

unsigned char browser_agon_io_finish_spool(unsigned char handle,
                                            unsigned long expected)
{
    unsigned char ok;
    slot_name(spool, sizeof spool);
    gb_sd_close(handle);
    ok = (unsigned char)(!gb_sd_stat(browser_agon_io_info, spool) &&
                         stat_size() == expected &&
                         store_source_file(spool, expected));
    if (!ok) gb_sd_delete(spool);
    return ok;
}

unsigned char browser_agon_io_local(void)
{
    BrowserAgonMeta meta;
    unsigned long size;
    if (!read_arg() ||
        gb_sd_stat(browser_agon_io_info, (char *)browser_agon_io_data) ||
        (browser_agon_io_info[8] & 16U)) return 0;
    size = stat_size();
    if (size > SOURCE_FILE_MAX ||
        !store_source_file((char *)browser_agon_io_data, size)) return 0;
    memset(&meta, 0, sizeof meta);
    meta.flags = BROWSER_AGON_FLAG_FILE_SOURCE;
    if (!browser_agon_ram_write(BROWSER_AGON_META_OFF, &meta, sizeof meta))
        return 0;
    return 1;
}

unsigned char browser_agon_io_image_file(unsigned int *length)
{
    unsigned char h;
    unsigned long size, off;
    unsigned int n;
    if (!read_arg() ||
        gb_sd_stat(browser_agon_io_info, (char *)browser_agon_io_data) ||
        (browser_agon_io_info[8] & 16U)) return 0;
    size = stat_size();
    if (size > IMAGE_SLOT_SIZE ||
        !(h = gb_sd_open((char *)browser_agon_io_data))) return 0;
    for (off = 0; off < size; off += n) {
        n = size - off >= sizeof browser_agon_io_info ?
            sizeof browser_agon_io_info : (unsigned int)(size - off);
        gb_sd_select(h);
        if (gb_sd_read(browser_agon_io_info, n) != n ||
            !browser_agon_ram_write(BROWSER_AGON_IMAGE_OFF + (unsigned int)off,
                                     browser_agon_io_info, n)) break;
    }
    gb_sd_close(h);
    if (off != size) return 0;
    *length = (unsigned int)size;
    return 1;
}

static unsigned char source_chunk(unsigned char file_source,
                                   unsigned char handle, unsigned long off,
                                   unsigned int n)
{
    if (file_source) {
        gb_sd_select(handle);
        return gb_sd_read(browser_agon_io_info, n) == n;
    }
    return browser_agon_ram_read(BROWSER_AGON_SOURCE_OFF + (unsigned int)off,
                                  browser_agon_io_info, n);
}

unsigned char browser_agon_io_save(void)
{
    BrowserAgonMeta meta;
    unsigned long size, off;
    unsigned int n;
    unsigned char in = 0, out = 0, verify = 0, exists, ok = 0, created = 0;
    if (!read_arg() ||
        !browser_agon_ram_read(BROWSER_AGON_META_OFF, &meta, sizeof meta))
        return 0;
    if (meta.flags & BROWSER_AGON_FLAG_FILE_SOURCE) {
        if (!browser_agon_ram_read(BROWSER_AGON_FILE_SIZE_OFF, &size, 4) ||
            !browser_agon_ram_read(BROWSER_AGON_FILE_OFF,
                                    browser_agon_io_info,
                                    BROWSER_AGON_FILE_MAX)) return 0;
        browser_agon_io_info[BROWSER_AGON_FILE_MAX - 1U] = 0;
        if (!strcmp((char *)browser_agon_io_info,
                    (char *)browser_agon_io_data)) return 0;
        in = gb_sd_open((char *)browser_agon_io_info);
        if (!in) return 0;
    } else size = meta.source_len;
    slot_name(stage, sizeof stage);
    slot_name(backup, sizeof backup);
    exists = (unsigned char)(!gb_sd_stat(browser_agon_io_info,
                                         (char *)browser_agon_io_data));
    if (exists && (browser_agon_io_info[8] & 16U)) goto done;
    out = gb_sd_create(stage);
    if (!out) goto done;
    created = 1;
    for (off = 0; off < size; off += n) {
        n = size - off >= sizeof browser_agon_io_info ?
            sizeof browser_agon_io_info : (unsigned int)(size - off);
        if (!source_chunk(meta.flags & BROWSER_AGON_FLAG_FILE_SOURCE,
                          in, off, n)) goto done;
        gb_sd_select(out);
        if (gb_sd_write(browser_agon_io_info, n) != n) goto done;
    }
    gb_sd_close(out); out = 0;
    if (gb_sd_stat(browser_agon_io_info, stage) || stat_size() != size)
        goto done;
    verify = gb_sd_open(stage);
    if (!verify) goto done;
    if (in) { gb_sd_close(in); in = 0; }
    if (meta.flags & BROWSER_AGON_FLAG_FILE_SOURCE) {
        if (!browser_agon_ram_read(BROWSER_AGON_FILE_OFF,
                                    browser_agon_io_info,
                                    BROWSER_AGON_FILE_MAX)) goto done;
        in = gb_sd_open((char *)browser_agon_io_info);
        if (!in) goto done;
    }
    for (off = 0; off < size; off += n) {
        n = size - off >= sizeof browser_agon_io_data ?
            sizeof browser_agon_io_data : (unsigned int)(size - off);
        if (!source_chunk(meta.flags & BROWSER_AGON_FLAG_FILE_SOURCE,
                          in, off, n)) goto done;
        gb_sd_select(verify);
        if (gb_sd_read(browser_agon_io_data, n) != n ||
            memcmp(browser_agon_io_data, browser_agon_io_info, n)) goto done;
    }
    gb_sd_close(verify); verify = 0;
    if (in) { gb_sd_close(in); in = 0; }
    if (!read_arg()) goto done;
    ok = gb_sd_publish(stage, (char *)browser_agon_io_data,
                       exists ? backup : 0);
    if (ok) gb_sd_changed("/");
done:
    if (in) gb_sd_close(in);
    if (out) gb_sd_close(out);
    if (verify) gb_sd_close(verify);
    if (!ok && created) gb_sd_delete(stage);
    return ok;
}
