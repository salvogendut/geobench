/* Three CP/M records. Even with a 128-byte AMSDOS header this fits one
   512-byte read. Keep offset 16 + LINK_COUNT records below the checksum. */
#define LAYOUT_SIZE 384
#define LINK_W 12
static gb_link links[LINK_COUNT];
static char labels[LINK_COUNT][9];
static unsigned char layout_drive;
static void load_link_icons(void);

#if !defined(GB_MSX2) && !defined(GB_PCW)
/* Disk C has a single kernel-wide CWD, even when Files is not focused.
   GB_RUN returns DE=path, or leaves DE zero on older kernels. */
static char *cwd;
static char saved_dir[64];
static char *borrow_dir(void) __naked
{
__asm
    ld de,#0
    jp 0x802d
__endasm;
}

static void guard_dir(unsigned char restore)
{
    if (!restore) cwd = borrow_dir();
    if (!cwd) return;
    if (restore) memcpy(cwd, saved_dir, sizeof saved_dir);
    else memcpy(saved_dir, cwd, sizeof saved_dir);
}
#else
#define guard_dir(restore) ((void)0)
#endif

static void link_root(unsigned char drive)
{
    gb_set_drive(drive);
#ifndef GB_PCW
    unsigned char i;
    for (i = 0; i < 20; ++i) gb_back(); /* shortest component is "/A" */
#endif
}

static void sync_links(void)
{
    unsigned char i, j, k;
    for (i = 0; i < LINK_COUNT; ++i) {
        gb_link *s = &links[i];
        k = i + FIRST_LINK;
        ic_present[k] = (s->name[0] != 0);
        ic_x[k] = s->x;
        ic_y[k] = s->y;
        ic_slot[k] = s->slot;
        for (j = 0; j < 8 && s->name[j] != ' '; ++j) labels[i][j] = s->name[j];
        labels[i][j] = 0;
        ic_lbl[k] = labels[i];
    }
}

static unsigned char layout_check(void)
{
    unsigned int i;
    unsigned char sum = 0;
    for (i = 0; i < LAYOUT_SIZE - 1; ++i) sum += gb_copybuf[i];
    return sum;
}

static void load_links(void)
{
    unsigned char i;
    layout_drive = boot_drive();
    link_root(layout_drive);
    gb_set_name("GBLINKS DAT");
    if (gb_fs_load(gb_copybuf, 512) != LAYOUT_SIZE || memcmp(gb_copybuf,"GBL1",4) ||
        (unsigned char)gb_copybuf[LAYOUT_SIZE-1] != layout_check()) return;
    for (i = 0; i < FIRST_LINK; ++i) {
        unsigned char x = gb_copybuf[5+i], y = gb_copybuf[10+i];
        if ((gb_copybuf[4] & (1 << i)) && x <= XMAX && y >= YMIN && y <= YMAX) {
            ic_x[i] = x; ic_y[i] = y; positioned |= 1 << i;
        }
    }
    memcpy(links, gb_copybuf + 16, sizeof(links));
    for (i = 0; i < LINK_COUNT; ++i) {
        gb_link *s = &links[i];
        if (s->x > GB_COLS - LINK_W || s->y < YMIN || s->y > YMAX ||
            s->drive > 2 || s->slot > 20 || s->dir[39] || !link_handler(s->name))
            s->name[0] = 0;
    }
    sync_links();
}

static void save_links(void)
{
    unsigned char drive = gb_get_drive(), ok;
    sync_links();
    guard_dir(0);
    link_root(layout_drive);
    gb_set_name("GBLINKS DAT");
    memset(gb_copybuf, 0, LAYOUT_SIZE);
    memcpy(gb_copybuf, "GBL1", 4);
    gb_copybuf[4] = positioned;
    memcpy(gb_copybuf + 5, ic_x, FIRST_LINK);
    memcpy(gb_copybuf + 10, ic_y, FIRST_LINK);
    memcpy(gb_copybuf + 16, links, sizeof(links));
    gb_copybuf[LAYOUT_SIZE-1] = layout_check();
    ok = gb_get_drive() == layout_drive && gb_fs_save(gb_copybuf, LAYOUT_SIZE);
    guard_dir(1);
    gb_set_drive(drive);
    if (!ok) gb_alert("Shortcuts not saved", "Check the boot disk.");
    repaint_stack();
}

static void place_link(gb_link *s, unsigned char x, unsigned char y)
{
    s->x = x > GB_COLS - LINK_W ? GB_COLS - LINK_W : x;
    s->y = y > YMAX ? YMAX : y;
}

static void pin_link(void)
{
    unsigned char i;
    gb_link *free_slot = 0, *src = GB_DRAG_LINK;
    if (src->slot == 8 || src->slot > 20 || src->drive > 2 || src->dir[39] ||
        !link_handler(gb_dragname)) return;
    for (i = 0; i < LINK_COUNT; ++i) {
        gb_link *s = &links[i];
        if (!s->name[0]) free_slot = s;
        else if (s->drive == src->drive && same11(s->name, gb_dragname) &&
                 !strcmp(s->dir, src->dir)) { free_slot = s; break; }
    }
    if (!free_slot) { gb_alert("Desktop full", "Remove a shortcut."); return; }
    free_slot->drive = src->drive;
    free_slot->slot = src->slot;
    strcpy(free_slot->dir, src->dir);
    copy11(free_slot->name, gb_dragname);
    place_link(free_slot, gb_mx(), gb_my());
    load_link_icons();
    save_links();
}

/* Re-resolve every component: neither cached directory entry numbers nor FAT
   clusters survive a disk swap. launch_as needs the final entry positioned. */
static unsigned char seek_link(const char *raw, unsigned char folder)
{
    char *p;
    for (p = gb_dir1(); p; p = gb_dirn())
        if (gb_isdir() == folder && same11(raw, gb_entname())) return 1;
    return 0;
}

static unsigned char locate_link(const gb_link *s)
{
    const char *p = s->dir;
    unsigned char n;
    char raw[11];
    if (!drive_present(s->drive)) return 0;
    link_root(s->drive);
    if (gb_get_drive() != s->drive) return 0;
    while (*p) {
        if (*p++ != '/') return 0;
        memset(raw, ' ', 11);
        n = 0;
        while (*p && *p != '/') {
            if (*p == '.') n = 8;
            else if (n < 11) raw[n++] = *p;
            else return 0;
            ++p;
        }
        if (!seek_link(raw, 1)) return 0;
        gb_chdir();
    }
    return seek_link(s->name, 0);
}

static void open_link(const gb_link *s)
{
    const char *app = link_handler(s->name);
    unsigned char old = gb_get_drive();
    guard_dir(0);
    if (!app || !locate_link(s)) goto missing;
    if (*app) gb_wm_launch_as(app);
    else gb_wm_open(s->name);
    return;
missing:
    guard_dir(1);
    gb_set_drive(old);
    gb_alert("Shortcut not found", "Check disk and path.");
    repaint_stack();
}

#if !defined(GB_MSX2) && !defined(GB_PCW)
#include "gbap.h"
extern unsigned char gb_app_probe(char *);
static unsigned char link_pixels[LINK_COUNT][256], link_art[LINK_COUNT];

/* Read once, outside repaint callbacks. Drawing or dragging never does disk I/O. */
static void load_link_icons(void)
{
    unsigned char i, drive = gb_get_drive();
    unsigned int off;
    char name[11];
    gb_get_name(name);
    guard_dir(0);
    for (i = 0; i < LINK_COUNT; i++) {
        link_art[i] = 0;
        if (!links[i].name[0] || links[i].slot != 9 || !locate_link(&links[i])) continue;
        gb_set_name(links[i].name);
        if (!gb_app_probe(gb_copybuf)) continue;
        off = gbap_bitmap((unsigned char *)gb_copybuf, 1024, 0);
        if (!off) continue;
        memcpy(link_pixels[i], gb_copybuf + off, 256);
        link_art[i] = 1;
    }
    guard_dir(1);
    gb_set_drive(drive);
    gb_set_name(name);
}

static unsigned char draw_link_icon(unsigned char i)
{
    if (i < FIRST_LINK || !link_art[i - FIRST_LINK]) return 0;
    gb_restorerect(ic_x[i], ic_y[i], 8, 32, link_pixels[i - FIRST_LINK]);
    return 1;
}
#else
static void load_link_icons(void) {}
static unsigned char draw_link_icon(unsigned char i) { (void)i; return 0; }
#endif
