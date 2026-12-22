/* Three CP/M records. Even with a 128-byte AMSDOS header this fits one
   512-byte read. Keep offset 16 + LINK_COUNT records below the checksum. */
#define LAYOUT_SIZE 384
#define LINK_W 12
static gb_link links[LINK_COUNT];
static char labels[LINK_COUNT][13];          /* NAME, or NAME.EXT (see link_label) */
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

/* A shortcut's label: NAME, or NAME.EXT while another shortcut has the same
   name and a different type, so TEST.CFG and TEST.HTM stay apart. Compare
   each link's name: the first byte that differs is in the type when 1 to 3
   are left. An unused slot starts with 0, so it never matches. Hand-written
   for the targets: SDCC's took over 250 bytes. */
#ifdef GB_LINKS_TEST
static void link_label(const char *name, char *d)
{
    unsigned char i, j, left, n = 8;
    for (i = 0; i < LINK_COUNT; ++i) {
        for (left = 11; left && links[i].name[11 - left] == name[11 - left]; --left) ;
        if (left >= 1 && left <= 3) n = 11;
    }
    for (j = 0; j < n; ++j) {
        if (j == 8) *d++ = '.';
        if (name[j] != ' ') *d++ = name[j];
    }
    if (d[-1] == '.') --d;
    *d = 0;
}
#else
/* HL = name, DE = label. Assumes the gb_link layout tidy.h checks: 55 bytes,
   name at offset 4. */
static void link_label(const char *name, char *label) __naked
{
    (void)name; (void)label;
__asm
    push de
    push hl
    ex de,hl                         ; DE = name
    ld hl,#_links+4                  ; links[0].name
    ld c,#6                          ; LINK_COUNT; still nonzero on a clash
09801$:
    push hl
    push de
    ld b,#11
09802$:
    ld a,(de)
    cp (hl)
    jr nz,09803$
    inc hl
    inc de
    djnz 09802$
09803$:
    pop de
    pop hl
    ld a,b                           ; bytes left, the differing one included
    dec a
    cp #3
    jr c,09804$                      ; 1 to 3: the same name, another type
    push de
    ld de,#55                        ; sizeof(gb_link)
    add hl,de
    pop de
    dec c
    jr nz,09801$                     ; no clash: C is 0
09804$:
    pop hl                           ; name
    pop de                           ; label
    ld b,#11
09805$:
    ld a,b
    cp #3                            ; before the type
    jr nz,09806$
    ld a,c
    or a
    jr z,09808$                      ; name only
    ld a,#0x2e
    ld (de),a
    inc de
09806$:
    ld a,(hl)
    inc hl
    cp #0x20                         ; padding
    jr z,09807$
    ld (de),a
    inc de
09807$:
    djnz 09805$
    dec de
    ld a,(de)
    cp #0x2e                         ; no type: drop the dot
    jr z,09808$
    inc de
09808$:
    xor a
    ld (de),a
    ret
__endasm;
}
#endif

static void sync_links(void)
{
    unsigned char i, k;
    for (i = 0; i < LINK_COUNT; ++i) {
        gb_link *s = &links[i];
        k = i + FIRST_LINK;
        ic_present[k] = (s->name[0] != 0);
        ic_x[k] = s->x;
        ic_y[k] = s->y;
        ic_slot[k] = s->slot;
        link_label(s->name, labels[i]);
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
    if (!ok) {
        gb_alert("Shortcuts not saved", "Check the boot disk.");
        repaint_stack();
    }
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
    repaint_stack();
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
#ifndef GB_MSX2
    drv_mask = 0xFF;                           /* re-probe: a floppy may have gone in since */
#endif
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

#ifndef GB_LINKS_TEST
#include "link_icons.h"
#else
static void load_link_icons(void) {}
static unsigned char draw_link_icon(unsigned char i) { (void)i; return 0; }
#endif
