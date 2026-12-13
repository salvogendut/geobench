#include <assert.h>
#include <string.h>
#include "../apps/browser/agon_page.h"
#include "../lib/gb/gbagon.h"

#define FILE_COUNT 6
#define FILE_CAP 22000
typedef struct {
    char path[64];
    unsigned char data[FILE_CAP];
    unsigned long size, pos;
    unsigned char exists;
} TestFile;

static TestFile files[FILE_COUNT];
static unsigned char selected, fail_write, fail_read;

static TestFile *find_file(const char *path)
{
    unsigned char i;
    for (i = 0; i < FILE_COUNT; i++)
        if (files[i].exists && !strcmp(files[i].path, path)) return files + i;
    return 0;
}

static TestFile *put_file(const char *path, const void *data, unsigned long size)
{
    unsigned char i;
    TestFile *f = find_file(path);
    if (!f) for (i = 0; i < FILE_COUNT; i++) if (!files[i].exists) {
        f = files + i;
        break;
    }
    assert(f && size <= FILE_CAP && strlen(path) < sizeof f->path);
    strcpy(f->path, path);
    if (size) memcpy(f->data, data, size);
    f->size = size;
    f->pos = 0;
    f->exists = 1;
    return f;
}

static unsigned char mock_stat(void *info, const char *path)
{
    TestFile *f = find_file(path);
    unsigned char *p = info;
    if (!f) return 4;
    memset(p, 0, 288);
    p[0] = (unsigned char)f->size;
    p[1] = (unsigned char)(f->size >> 8);
    p[2] = (unsigned char)(f->size >> 16);
    p[3] = (unsigned char)(f->size >> 24);
    return 0;
}

static unsigned char mock_open(const char *path)
{
    TestFile *f = find_file(path);
    if (!f) return 0;
    f->pos = 0;
    return (unsigned char)(f - files + 1);
}

static unsigned char mock_create(const char *path)
{
    if (find_file(path)) return 0;
    return (unsigned char)(put_file(path, 0, 0) - files + 1);
}

static unsigned char mock_close(unsigned char handle)
{ assert(handle > 0 && handle <= FILE_COUNT); return 0; }

static void mock_select(unsigned char handle)
{ assert(handle > 0 && handle <= FILE_COUNT); selected = handle; }

static unsigned int mock_read(void *out, unsigned int len)
{
    TestFile *f = files + selected - 1;
    assert(selected && f->exists);
    if (fail_read) { fail_read = 0; return 0; }
    if (len > f->size - f->pos) len = (unsigned int)(f->size - f->pos);
    memcpy(out, f->data + f->pos, len);
    f->pos += len;
    return len;
}

static unsigned int mock_write(const void *src, unsigned int len)
{
    TestFile *f = files + selected - 1;
    assert(selected && f->exists && f->size + len <= FILE_CAP);
    if (fail_write) { fail_write = 0; return 0; }
    memcpy(f->data + f->size, src, len);
    f->size += len;
    return len;
}

static unsigned char mock_delete(const char *path)
{
    TestFile *f = find_file(path);
    if (!f) return 1;
    f->exists = 0;
    return 0;
}

static unsigned char mock_publish(const char *stage, const char *dest,
                                  const char *backup)
{
    TestFile *src = find_file(stage), *old = find_file(dest);
    assert(src);
    if (old) {
        assert(backup);
        put_file(backup, old->data, old->size);
        old->exists = 0;
    }
    assert(strlen(dest) < sizeof src->path);
    strcpy(src->path, dest);
    if (backup) mock_delete(backup);
    return 1;
}

static void mock_changed(const char *path) { (void)path; }

#undef gb_sd_stat
#undef gb_sd_open
#undef gb_sd_create
#undef gb_sd_close
#undef gb_sd_select
#undef gb_sd_read
#undef gb_sd_write
#undef gb_sd_delete
#undef gb_sd_publish
#undef gb_sd_changed
#define gb_sd_stat mock_stat
#define gb_sd_open mock_open
#define gb_sd_create mock_create
#define gb_sd_close mock_close
#define gb_sd_select mock_select
#define gb_sd_read mock_read
#define gb_sd_write mock_write
#define gb_sd_delete mock_delete
#define gb_sd_publish mock_publish
#define gb_sd_changed mock_changed
#define BROWSER_AGON_IO_HOST 1
#include "../apps/browser/agon_io.c"
#include "../apps/browser/agon_config.c"

extern unsigned char browser_agon_test_slot;

static void arg(const char *path)
{ assert(browser_agon_ram_write(BROWSER_AGON_ARG_OFF, path,
                                 (unsigned int)strlen(path) + 1U)); }

static void test_save(void)
{
    static unsigned char large[18000];
    static const char small[] = "<title>Saved</title><p>Exact source</p>";
    static const char old[] = "old destination";
    BrowserAgonMeta meta;
    TestFile *f;
    memset(&meta, 0, sizeof meta);
    meta.source_len = sizeof small - 1U;
    assert(browser_agon_ram_write(BROWSER_AGON_SOURCE_OFF, small,
                                  sizeof small - 1U));
    assert(browser_agon_ram_write(BROWSER_AGON_META_OFF, &meta, sizeof meta));
    put_file("/SAVED.HTM", old, sizeof old - 1U);
    arg("/SAVED.HTM");
    fail_write = 1;
    assert(!browser_agon_io_save());
    f = find_file("/SAVED.HTM");
    assert(f && f->size == sizeof old - 1U &&
           !memcmp(f->data, old, f->size));
    assert(!find_file("/GBENCH/GBWV0.TMP"));
    assert(browser_agon_io_save());
    f = find_file("/SAVED.HTM");
    assert(f && f->size == sizeof small - 1U &&
           !memcmp(f->data, small, f->size));

    memset(large, 'x', sizeof large);
    memcpy(large, "<title>Large</title>", 20);
    put_file("/LARGE.HTM", large, sizeof large);
    arg("/LARGE.HTM");
    assert(browser_agon_io_local());
    arg("/COPY.HTM");
    assert(browser_agon_io_save());
    f = find_file("/COPY.HTM");
    assert(f && f->size == sizeof large && !memcmp(f->data, large, sizeof large));
    arg("/LARGE.HTM");
    assert(!browser_agon_io_save());
    f = find_file("/LARGE.HTM");
    assert(f && f->size == sizeof large && !memcmp(f->data, large, sizeof large));
    arg("/COPY.HTM");
    fail_read = 1;
    assert(!browser_agon_io_save());
    f = find_file("/COPY.HTM");
    assert(f && f->size == sizeof large && !memcmp(f->data, large, sizeof large));
    assert(!find_file("/GBENCH/GBWV0.TMP"));
}

static void test_config(void)
{
    static const char cfg[] = "THEME=BLUE\r\nNETWORK=PERRYNET\r\n";
    char proxy[96];
    TestFile *f;
    put_file("/GEOBENCH.CFG", cfg, sizeof cfg - 1U);
    assert(browser_agon_proxy_load(proxy) && !proxy[0]);
    assert(browser_agon_proxy_save("proxy.test:3128"));
    assert(browser_agon_proxy_load(proxy));
    assert(!strcmp(proxy, "proxy.test:3128"));
    f = find_file("/GEOBENCH.CFG");
    assert(f && f->size > sizeof cfg - 1U &&
           !memcmp(f->data, cfg, sizeof cfg - 1U));
    assert(browser_agon_proxy_save(""));
    assert(browser_agon_proxy_load(proxy) && !proxy[0]);
    put_file("/GBENCH/GBPROXY.TMP", "occupied", 8);
    assert(!browser_agon_proxy_save("new.proxy"));
    f = find_file("/GBENCH/GBPROXY.TMP");
    assert(f && f->size == 8 && !memcmp(f->data, "occupied", 8));
}

static void test_local_image(void)
{
    static const unsigned char image[] = {
        'G', 'B', 'P', 'C', 2, 6, 16, 0, 8, 0, 0, 10, 12, 26,
        0x1b, 0x1b, 0x1b, 0x1b
    };
    unsigned char result[sizeof image];
    unsigned int len = 0;
    put_file("/PHOTO.PIC", image, sizeof image);
    arg("/PHOTO.PIC");
    assert(browser_agon_io_image_file(&len) && len == sizeof image);
    assert(browser_agon_ram_read(BROWSER_AGON_IMAGE_OFF, result, len));
    assert(!memcmp(result, image, len));
    fail_read = 1;
    assert(!browser_agon_io_image_file(&len));
    arg("/MISSING.PIC");
    assert(!browser_agon_io_image_file(&len));
}

int main(void)
{
    browser_agon_test_slot = 0;
    test_save();
    memset(files, 0, sizeof files);
    selected = 0;
    test_config();
    memset(files, 0, sizeof files);
    selected = 0;
    test_local_image();
    return 0;
}
