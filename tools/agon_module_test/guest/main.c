#include "gb.h"
#include "gbagon.h"
#include "../../../apps/browser/agon_ram.h"
#include "../../../apps/browser/agon_page.h"
#include "gbbrowser.h"
#include <string.h>

static const char good_path[] = "/GBENCH/GBWEBT.MOD";
static const char page_path[] = "/GBENCH/GBWEB.MOD";
static const char wrong_path[] = "/GBENCH/CALC.APP";
static const char missing_path[] = "/GBENCH/MISSING.MOD";
static const char *path;
static unsigned char tested, passed, op;
static unsigned char data[4];
static BrowserAgonMeta meta;

static unsigned char run_module(void) __naked
{
__asm
    ld hl,(_path)
    ld a,(_op)
    call #0x80bd
    ret
__endasm;
}

static void check(void)
{
    static const char original[4] = {'A','B','C','D'};
    static const char changed[4] = {'W','X','Y','Z'};
    static const char html[] = "<title>Probe</title><a href='next'>Link</a>";
    op = 0x5a;
    if (!browser_agon_ram_write(0x3ffe, original, 4)) return;
    path = good_path;
    if (run_module() != 1) return;
    if (!browser_agon_ram_read(0x3ffe, data, 4) || memcmp(data, changed, 4)) return;
    path = wrong_path;
    if (run_module()) return;
    path = missing_path;
    if (run_module()) return;
    if (!browser_agon_ram_read(0x3ffe, data, 4) || memcmp(data, changed, 4)) return;
    memset(&meta, 0, sizeof meta);
    meta.source_len = sizeof html - 1;
    if (!browser_agon_ram_write(BROWSER_AGON_META_OFF, &meta, sizeof meta) ||
        !browser_agon_ram_write(BROWSER_AGON_SOURCE_OFF, html, sizeof html - 1))
        return;
    op = 1;
    path = page_path;
    if (run_module() != 1 ||
        !browser_agon_ram_read(BROWSER_AGON_META_OFF, &meta, sizeof meta) ||
        strcmp(meta.title, "Probe") || !meta.hist_count ||
        meta.resource_tail <= BROWSER_AGON_RESOURCE_OFF ||
        !browser_agon_ram_read(0, data, sizeof data) ||
        data[0] != BROWSER_LINK_MARK)
        return;
    passed = 1;
}

static void proc(void)
{
    if (gb_msg.type == GB_MSG_DRAW) {
        if (!tested) { tested = 1; check(); }
        gb_fill((unsigned char)(gb_wm_x() + 1),
                (unsigned char)(gb_wm_y() + 14), 62, 48, 0);
        gb_text((unsigned char)(gb_wm_x() + 2),
                (unsigned char)(gb_wm_y() + 22),
                passed ? "Module OK" : "Module failed");
    } else if (gb_msg.type == GB_MSG_CLOSE) gb_wm_close();
}

static const gb_mwin_t window = {8,18,64,76,0,0,proc,"Module Test",0};

void main(void)
{
    gb_wm_managed(&window);
    gb_restore_parent();
}
