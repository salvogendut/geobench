/* iconed - the GEOBENCH icon / cursor editor (C), pointer-driven (#70).
 *
 * A split-window pixel editor: the left pane is the current icon/cursor magnified
 * 4x (one bitmap pixel = a 1-byte x 4-px screen cell); the right pane is a palette
 * of the 4 Mode-1 pens (cursors swap pen 0 for a "transparent" brush) plus Prev/
 * Next to cycle the icons in a set. Pick a colour, click a cell to paint it (pen 0
 * erases). The kernel-drawn "File" menu does Load / Save.
 *
 * Three file types, told apart by content (no filename needed):
 *   .IST icon set  - "GBIS" header, a directory, then each icon's bitmap. Edited in
 *                    place (never resized); Prev/Next walk the set.
 *   .APP application - optional "GBAP" v1/v2 executable preamble containing a
 *                    canonical 32x32 icon and, in v2, an optional native
 *                    Screen-7 sixteen-colour icon. The executable is preserved.
 *   .SPR cursor    - on CPC/PCW, a 256-byte sprite: two pre-shifted phases
 *                    (shift 0, shift 2) with mask,data INTERLEAVED per column.
 *                    Shipped files may append the low-RAM helper through byte 512;
 *                    we edit the sprite and preserve that tail. On MSX2, a strict
 *                    66-byte V9938 hardware sprite (hotspot + outline + fill
 *                    planes). Both match png2spr.py.
 * The bit packing / mask / shift math matches tools/packicons.py + tools/png2spr.py
 * and is round-trip-checked by tools/test_iconed_codec.py.
 *
 * #146: a kernel-MANAGED window like Notepad - the WM owns the frame/title/close/drag;
 * main() registers (gb_wm_managed), loads the file, paints once via gb_restore_parent. The
 * kernel calls ie_draw / ie_frame / ie_click / ie_drag / ie_close. The File menu and its
 * Load popup poll themselves (modal). */
#include "gb.h"
#ifdef GB_AGON
#include "gbap.h"              /* the APP checks Files uses */
#endif

#define DEF_X     2
#define DEF_Y     14
#define WIN_W     46           /* bytes (4px) */
#define WIN_H     160          /* px */
#define TITLE_H   14
#define CELL_H    4            /* screen px per bitmap row (4x zoom; 1 byte wide)   */

/* live (draggable) window-relative geometry */
#define CANVAS_X  (ox + 1)
#define CANVAS_Y0 (oy + 16)
#define PANEL_X   (ox + 33)

#define SW_W      4            /* standard four-pen palette: one vertical column */
#define SW_H      7
#define SW16_W    3            /* native MSX palette: compact 4x4 grid */
#define SW_COLS   4
#define SW_ROWS   4
#define SW_STEP   9
#define SW_Y      (CANVAS_Y0 + 8)
#define NAV_Y     (SW_Y + SW_ROWS * SW_STEP + 4)
#define PREV_X    PANEL_X            /* left-triangle button  */
#define NEXT_X    (PANEL_X + 4)      /* right-triangle button */
#define NAV_BW    3                  /* button width (bytes); height = NAV_BH */
#define NAV_BH    9
#define UNDO_X    PANEL_X            /* UNDO button */
#define UNDO_Y    (NAV_Y + NAV_BH + 12)
#define UNDO_W    7
#define UNDO_H    9
#define PREVIEW_X (PANEL_X + 1)
#define PREVIEW_Y (UNDO_Y + UNDO_H + 6)
#define PREVIEW_W 8
#define PREVIEW_H 32

/* Low RAM is staging only: File Manager, filesystem modules, and dialogs all use
   this area. Keeping an open document here lets a parent repaint corrupt it. The
   persistent copy lives in one borrowed app-pool page and is moved through this
   buffer only while an operation is active. */
#ifndef GB_AGON
#define BUFSZ     7168
#define buf       ((unsigned char *)0x2200)
#define APP_NPAGES    (*(volatile unsigned char *)0x1437)
#define APP_PAGES     ((volatile unsigned char *)0x1438)
#define APP_BUSY      ((volatile unsigned char *)0x1440)
#define PIC_PAGE_K    (*(volatile unsigned char *)0x130B)
#define PIC_PAGE2_K   (*(volatile unsigned char *)0x1348)
#define FS_SAVE_LEN_K (*(volatile unsigned int *)0x14FD)
#define FS_LOAD_OFS   ((volatile unsigned char *)0x144C)
#define FS_XFLAGS     (*(volatile unsigned char *)0x144F)
#define KCFG_ICONNAME ((volatile unsigned char *)0x1202)
#define FS_BOOT_DRIVE (*(volatile unsigned char *)0x1336)
#endif
#define CUR_W     4            /* cursor: 4 bytes/row x 16 rows, phase = 64 bytes */
#define CUR_H     16
#define PHASE     64
#if defined(GB_MSX2) || defined(GB_AGON)
#define CURSOR_LEN 66          /* MSX2/Agon: hotspot + outline and fill planes */
#define CURSOR_FILE_MAX CURSOR_LEN
#else
#define CURSOR_LEN 256         /* CPC: 2 interleaved, pre-shifted masked phases */
#define CURSOR_FILE_MAX 512    /* shipped CPC/PCW files append PICEDITL at +256 */
#endif

#define M_ICON    0
#define M_CURSOR  1
#define M_APP     2
#define M_NONE    0xFF
#define APPICON_OFF 16
#define APPICON_WB  8
#define APPICON_H   32
#define APPICON_LEN (APPICON_WB * APPICON_H)
#define APPICON7_WB 16
#define APPICON7_LEN (APPICON7_WB * APPICON_H)
#define APP_CODEC_MODE1 1
#define APP_CODEC_MODE7 7
#define BTN_NONE  0
#define BTN_PREV  1
#define BTN_NEXT  2
#define BTN_UNDO  3
#define UI_MODAL_K (*(volatile unsigned char *)0x1705)

static unsigned char win_x = DEF_X, win_y = DEF_Y;
static unsigned char winw = WIN_W, winh = WIN_H;   /* live window size (Fullscreen, #142) */
static unsigned char ox = DEF_X, oy = DEF_Y;       /* content origin (centered when bigger) */
static void recalc_origin(void);                   /* defined below */
static unsigned int  filelen;
static unsigned char mode;                 /* M_ICON / M_CURSOR / M_NONE          */
/* Four-bit cells cover both codecs. Four-colour documents simply use pens 0..3. */
static unsigned char grid[32][16];         /* [row][col>>1], high nibble first */
static unsigned char gw, gh;               /* current item size in pixels          */
static unsigned char count, idx;           /* icon-set count + current index       */
static unsigned char selpen;               /* selected palette pen 0..15           */
static unsigned int app_off[2];
static unsigned char app_codec[2];
static unsigned char doc_page;             /* borrowed page holding the open file  */
static unsigned char stream_loaded;
static unsigned char stream_save_ok;
/* Compose the magnified four-pen canvas in low RAM and submit one rectangle.
   Each target's save-under format has a different solid-byte encoding. */
static unsigned char canvas_y, canvas_x;
static unsigned int canvas_pos;
static unsigned char canvas_repeat;
#ifdef GB_AGON
static unsigned char canvas_pen;
#elif defined(GB_PCW)
static const unsigned char canvas_solid[4] = { 0x55, 0xFF, 0x00, 0xAA };
#elif defined(GB_MSX2)
static const unsigned char canvas_solid[4] = { 0x00, 0x55, 0xAA, 0xFF };
#else
static const unsigned char canvas_solid[4] = { 0x00, 0xF0, 0x0F, 0xFF };
#endif
#ifdef GB_MSX2
#define MSX_SCRMOD (*(volatile unsigned char *)0xFCAF)
#define PIC_PAGE3_K (*(volatile unsigned char *)0x1291)
#define PIC_PAGE4_K (*(volatile unsigned char *)0x1292)
#define PIC_MODE_K  (*(volatile unsigned char *)0x1293)
#define PIC_STRIDE_K (*(volatile unsigned int *)0x1294)
static unsigned char native_row[APPICON7_WB * CELL_H * CELL_H];
#endif
static char fbase[14];                     /* "NAME.EXT" from gb_doc_name() (title) */
static char wtitle[18];                    /* fbase + " *" when modified           */
static unsigned char u_valid, u_cx, u_cy, u_pen;  /* single-level undo of last paint */
#ifdef GB_AGON
/* The two-plane cursor stores only pens 0, 1 and 3; pen 2 would save as
 * transparent, so it is not offered while a cursor is open. */
#define pen_off(p) (mode == M_CURSOR && (p) == 2)
#endif
static unsigned char pressed_btn;          /* one-frame shared-button feedback     */
static unsigned char save_active;          /* keep long CPC writes visibly alive   */
static unsigned char save_title_repaint;   /* Save changes chrome, not the editor body */
static unsigned char icons_reloaded;       /* active IST changed: repaint the full stack */
static void fmt83(char *dst, const char *n11);   /* both defined below; used by draw() */
static const char *win_title(void);
static void sniff(void);

/* ---- pixel packing for the portable .IST byte format ------------------------
 * Every target stores CPC Mode-1 bytes: pixel i has bit0 @ 7-i and bit1 @ 3-i.
 * The non-CPC kernels transcode the desktop set after loading it, while ICONED
 * reads and writes the canonical on-disk representation on every platform.
 * set_pixel assumes the target bits are clear, as its callers start with zero. */

static unsigned char dec_pixel(unsigned char b, unsigned char i)
{
    return (unsigned char)(((b >> (7 - i)) & 1) | (((b >> (3 - i)) & 1) << 1));
}

static unsigned char set_pixel(unsigned char b, unsigned char i, unsigned char pen)
{
    if (pen & 1) b |= (unsigned char)(1 << (7 - i));
    if (pen & 2) b |= (unsigned char)(1 << (3 - i));
    return b;
}

/* gget/gset: read/write a single pen in the four-bit edit grid. */
static unsigned char gget(unsigned char y, unsigned char x)
{
    unsigned char value = grid[y][x >> 1];
    return (x & 1) ? (unsigned char)(value & 15)
                   : (unsigned char)(value >> 4);
}
static void gset(unsigned char y, unsigned char x, unsigned char pen)
{
    unsigned char *value = &grid[y][x >> 1];
    if (x & 1) *value = (unsigned char)((*value & 0xF0) | (pen & 15));
    else       *value = (unsigned char)((*value & 0x0F) | ((pen & 15) << 4));
}

/* ---- persistent document page --------------------------------------------- */

#ifdef GB_AGON
#include "agon_doc.h"

static void adopt_document(unsigned int len)
{
    filelen = len;
    mode = M_NONE;
    if (!len || len > BUFSZ) return;
    doc_write(0, len);
    sniff();
}
#else
static unsigned char alloc_doc_page(void)
{
    unsigned char i;
    for (i = 0; i < APP_NPAGES; i++)
        if (!APP_BUSY[i]) {
            APP_BUSY[i] = 1;
            doc_page = APP_PAGES[i];
            return doc_page;
        }
    return 0;
}

static void select_doc_page(void)
{
    PIC_PAGE_K = doc_page;
    PIC_PAGE2_K = 0;
#ifdef GB_MSX2
    PIC_PAGE3_K = 0;
    PIC_PAGE4_K = 0;
#endif
}

/* Transfer between the borrowed page and low-RAM `buf`. The format validators
   bound every caller before it reaches here. */
static void doc_xfer(unsigned int off, unsigned int len, unsigned char op)
{
    select_doc_page();
    gb_pic_edit_buf = (unsigned int)buf;
    gb_pic_edit_off = off;
    FS_SAVE_LEN_K = len;
    (void)gb_pic_edit(op);
}

#define doc_read(off, len)  doc_xfer((off), (len), GB_PICEDIT_CHUNK)
#define doc_write(off, len) doc_xfer((off), (len), GB_PICEDIT_WRITE)

static void release_doc_page(void)
{
    if (!doc_page) return;
    select_doc_page();
    gb_pic_close();
    doc_page = 0;
}

static void adopt_document(unsigned int len)
{
    filelen = len;
    mode = M_NONE;
    gb_wm_damage(win_x, win_y, winw, winh);
    if (!len || len > BUFSZ) return;
    if (!doc_page && !alloc_doc_page()) return;
    doc_write(0, len);
    sniff();
}
#endif

#ifdef GBUI_APPICON_PICKER
/* Applications can occupy nearly their full 16 KiB page, while ICONED's shared
 * filesystem staging area is only 6.5 KiB. Keep every selected document in the
 * borrowed page and stream it through the low-RAM buffer in bounded chunks. */
#ifdef GBDOC_BOUNDED_IO
unsigned char gb_doc_stream_write(unsigned int off, unsigned int len)
{
    if (!off) {
        mode = M_NONE;
        gb_wm_damage(win_x, win_y, winw, winh);
        if (!doc_page && !alloc_doc_page()) return 0;
        stream_loaded = 1;
    }
    if (!doc_page || off > 0x4000 || len > (unsigned int)(0x4000 - off)) return 0;
    doc_write(off, len);
    return 1;
}

unsigned char gb_doc_stream_read(unsigned int off, unsigned int len)
{
    if (!doc_page || off > filelen || len > (unsigned int)(filelen - off)) return 0;
    doc_read(off, len);
    return 1;
}

void gb_doc_stream_saved(unsigned char ok)
{
    stream_save_ok = ok;
    UI_MODAL_K = 0;
}

void gb_doc_stream_close(void) { release_doc_page(); }
#else
unsigned int gb_doc_stream_load(void)
{
    unsigned int off = 0, got, take;

    mode = M_NONE;
    gb_wm_damage(win_x, win_y, winw, winh);
    if (!doc_page && !alloc_doc_page()) {
        UI_MODAL_K = 0;
        return 0;
    }
    for (;;) {
        if (off >= 0x4000) {
            FS_XFLAGS = 0;
            stream_loaded = 1;
            UI_MODAL_K = 0;
            return off;
        }
        take = (unsigned int)(0x4000 - off);
        if (take > BUFSZ) take = BUFSZ;
        FS_LOAD_OFS[0] = (unsigned char)off;
        FS_LOAD_OFS[1] = (unsigned char)(off >> 8);
        FS_LOAD_OFS[2] = 0;
        FS_XFLAGS = 1;
        got = gb_fs_load(buf, take);
        FS_XFLAGS = 0;
        if (!got) break;
        doc_write(off, got);
        off += got;
        if (got < take) break;
    }
    stream_loaded = 1;
    /* CPC storage backends reuse the GBUI request block at #1700. In
       particular, a failed launch-time read can leave UI_MODAL nonzero, which
       makes the kernel suppress every subsequent top-bar menu click. */
    UI_MODAL_K = 0;
    return off;
}

/* ie_save has already folded the edited resource back into doc_page. Rewrite
 * the complete file so bytes outside the embedded icon remain unchanged. */
unsigned char gb_doc_stream_save(unsigned int len)
{
    unsigned int off = 0, take;
    unsigned char first = 1;

    stream_save_ok = 0;
    if (!len || !doc_page || len > 0x4000) {
        UI_MODAL_K = 0;
        return 0;
    }
    while (off < len) {
        take = len - off;
        if (take > BUFSZ) take = BUFSZ;
        doc_read(off, take);
        FS_XFLAGS = first ? 0x04 : 0x06;
        if (!gb_fs_save(buf, take)) {
            FS_XFLAGS = 0;
            UI_MODAL_K = 0;
            return 0;
        }
        first = 0;
        off += take;
    }
    FS_XFLAGS = 0;
    UI_MODAL_K = 0;
    stream_save_ok = 1;
    return 1;
}
#endif
#endif

/* ---- .IST icon set ---------------------------------------------------------- */

static unsigned int  icon_off;
static unsigned char icon_wb, icon_h;

static unsigned char icon_dir(unsigned char k) /* read directory entry -> off/wb/h */
{
    unsigned int p = 16 + (unsigned int)k * 4;
    doc_read(p, 4);
    icon_off = (unsigned int)buf[0] | ((unsigned int)buf[1] << 8);
    icon_wb  = buf[2];
    icon_h   = buf[3];
    return (unsigned char)(icon_wb && icon_wb <= APPICON_WB
        && icon_h && icon_h <= APPICON_H
        && icon_off <= filelen
        && (unsigned int)icon_wb * icon_h <= filelen - icon_off);
}

/* Pack the editable grid into the canonical four-colour representation. */
static void pack_grid(unsigned char wbytes, unsigned char height)
{
    unsigned char y, bx, i, b;
    for (y = 0; y < height; y++)
        for (bx = 0; bx < wbytes; bx++) {
            b = 0;
            for (i = 0; i < 4; i++)
                b = set_pixel(b, i, gget(y, (unsigned char)(bx * 4 + i)));
            buf[(unsigned int)y * wbytes + bx] = b;
        }
}

static void decode_icon(unsigned char k)
{
    unsigned char y, bx, i, b;
    u_valid = 0;                            /* a fresh icon -> nothing to undo */
    if (!icon_dir(k)) {
        mode = M_NONE;
        return;
    }
    doc_read(icon_off, (unsigned int)icon_wb * icon_h);
    gw = (unsigned char)(icon_wb * 4);
    gh = icon_h;
    for (y = 0; y < icon_h; y++)
        for (bx = 0; bx < icon_wb; bx++) {
            b = buf[(unsigned int)y * icon_wb + bx];
            for (i = 0; i < 4; i++) gset(y, (unsigned char)(bx * 4 + i), dec_pixel(b, i));
        }
}

static void encode_icon(unsigned char k)   /* current grid -> buf at icon k */
{
    if (!icon_dir(k)) return;
    pack_grid(icon_wb, icon_h);
    doc_write(icon_off, (unsigned int)icon_wb * icon_h);
}

#if defined(GB_MSX2) || defined(GB_AGON)
#define NATIVE16 1                 /* sixteen-colour APP icons can be edited */
#endif

static void decode_app_icon(unsigned char k)
{
    unsigned char y, bx, i, b;
    unsigned int off = app_off[k];
    u_valid = 0;
    gw = APPICON_WB * 4;
    gh = APPICON_H;
#ifdef NATIVE16
    doc_read(off, app_codec[k] == APP_CODEC_MODE7
                  ? APPICON7_LEN : APPICON_LEN);
    if (app_codec[k] == APP_CODEC_MODE7) {
        for (y = 0; y < APPICON_H; y++)
            for (bx = 0; bx < APPICON7_WB; bx++) {
                b = buf[(unsigned int)y * APPICON7_WB + bx];
                gset(y, (unsigned char)(bx * 2), (unsigned char)(b >> 4));
                gset(y, (unsigned char)(bx * 2 + 1), (unsigned char)(b & 15));
            }
    } else
#else
    doc_read(off, APPICON_LEN);
#endif
    {
        for (y = 0; y < APPICON_H; y++)
            for (bx = 0; bx < APPICON_WB; bx++) {
                b = buf[(unsigned int)y * APPICON_WB + bx];
                for (i = 0; i < 4; i++)
                    gset(y, (unsigned char)(bx * 4 + i), dec_pixel(b, i));
            }
    }
#ifdef NATIVE16
    if (selpen >= (app_codec[k] == APP_CODEC_MODE7 ? 16 : 4)) selpen = 1;
#else
    if (selpen >= 4) selpen = 1;
#endif
}

static void encode_app_icon(unsigned char k)
{
    unsigned int off = app_off[k];
#ifdef NATIVE16
    unsigned char y, bx;
    if (app_codec[k] == APP_CODEC_MODE7) {
        for (y = 0; y < APPICON_H; y++)
            for (bx = 0; bx < APPICON7_WB; bx++)
                buf[(unsigned int)y * APPICON7_WB + bx] =
                    (unsigned char)((gget(y, (unsigned char)(bx * 2)) << 4)
                        | gget(y, (unsigned char)(bx * 2 + 1)));
        doc_write(off, APPICON7_LEN);
    } else
#endif
    {
        pack_grid(APPICON_WB, APPICON_H);
        doc_write(off, APPICON_LEN);
    }
}

#ifdef GB_AGON
/* The first two resources that pass lib/gb/gbap.h's checks against the whole
 * file, as Files reads them; any other byte is never written. The loader
 * leaves exactly these bitmaps out of an app's identity, so a saved app
 * still launches (kernel/agon/guest.c). sniff() has read the header. */
static unsigned char sniff_app(void)
{
    unsigned char k;
    count = 0;
    for (k = 0; k < 2; k++) {
        app_off[k] = gbap_bitmap(buf, filelen, k);
        if (!app_off[k]) break;
        app_codec[k] = gbap_codec(buf, k);
        count++;
    }
    if (!count) return 0;
    mode = M_APP;
    idx = 0;
    decode_app_icon(0);
    return 1;
}
#else
static unsigned char add_app_resource(unsigned char codec, unsigned char wbytes,
                                      unsigned char height, unsigned int length,
                                      unsigned int off, unsigned int total)
{
    if (count >= 2 || height != APPICON_H || off + length > total) return 0;
    if (codec == APP_CODEC_MODE1) {
        if (wbytes != APPICON_WB || length != APPICON_LEN) return 0;
#ifdef GB_MSX2
    } else if (codec == APP_CODEC_MODE7 && MSX_SCRMOD == 7) {
        if (wbytes != APPICON7_WB || length != APPICON7_LEN) return 0;
#endif
    } else return 0;
    app_codec[count] = codec;
    app_off[count] = off;
    count++;
    return 1;
}

static unsigned char sniff_app(void)
{
    unsigned char i, n;
    unsigned int total, pos, length, off;
    if (filelen < APPICON_OFF || buf[0] != 0xC3 || buf[3] != 'G'
        || buf[4] != 'B' || buf[5] != 'A' || buf[6] != 'P') return 0;
    count = 0;
    if (buf[7] == 1) {
        if (filelen < APPICON_OFF + APPICON_LEN || buf[8] != APP_CODEC_MODE1
            || buf[9] != APPICON_WB || buf[10] != APPICON_H
            || buf[11] != 0 || buf[12] != 1
            || buf[13] != APPICON_OFF || buf[14] != 0)
            return 0;
        add_app_resource(APP_CODEC_MODE1, APPICON_WB, APPICON_H,
                         APPICON_LEN, APPICON_OFF, filelen);
    } else if (buf[7] == 2) {
        n = buf[8];
        total = (unsigned int)buf[10] | ((unsigned int)buf[11] << 8);
        if (!n || n > 8 || buf[9] != 8 || buf[12] != APPICON_OFF
            || buf[13] != 0 || total > filelen
            || buf[1] != (unsigned char)total
            || buf[2] != (unsigned char)(0x40 + (total >> 8))
            || buf[APPICON_OFF] != APP_CODEC_MODE1)
            return 0;
        for (i = 0; i < n; i++) {
            pos = APPICON_OFF + (unsigned int)i * 8;
            length = (unsigned int)buf[pos + 4]
                   | ((unsigned int)buf[pos + 5] << 8);
            off = (unsigned int)buf[pos + 6]
                | ((unsigned int)buf[pos + 7] << 8);
            (void)add_app_resource(buf[pos], buf[pos + 1], buf[pos + 2],
                                   length, off, total);
        }
    } else return 0;
    if (!count || app_codec[0] != APP_CODEC_MODE1) return 0;
    mode = M_APP;
    idx = 0;
    decode_app_icon(0);
    return 1;
}
#endif /* GB_AGON */

/* ---- .SPR cursor ----------------------------------------------------------- */
#if defined(GB_MSX2) || defined(GB_AGON)
/* MSX2: a 66-byte V9938 hardware-sprite cursor - +0/+1 hotspot, +2..33 outline
 * plane, +34..65 fill plane. Each plane is a 16x16 pattern: 16 bytes for the left
 * 8-px column (rows 0..15, bit7 = leftmost), then 16 for the right. Grid convention
 * matches iconedit.py --platform msx2 / lib/msx/cursor.asm: pen 1 (white) = outline,
 * pen 3 (red) = fill, pen 0 = transparent. */
static unsigned char cur_hx, cur_hy;       /* hotspot, preserved across an edit */

static void decode_cursor(void)
{
    unsigned char y, x, idx, bit;
    u_valid = 0;
    gw = 16; gh = 16;
    doc_read(0, CURSOR_LEN);
    cur_hx = buf[0]; cur_hy = buf[1];
#ifdef GB_AGON
    if (selpen == 2) selpen = 1;
#endif
    for (y = 0; y < 16; y++)
        for (x = 0; x < 16; x++) {
            idx = (unsigned char)((x < 8 ? 0 : 16) + y);
            bit = (unsigned char)(0x80 >> (x & 7));
            gset(y, x, (buf[2 + idx] & bit) ? 1 :          /* outline -> pen 1 */
                       (buf[34 + idx] & bit) ? 3 : 0);     /* fill -> pen 3     */
        }
}

static void encode_cursor(void)
{
    unsigned char y, x, idx, bit, pen;
    unsigned int i;
    for (i = 0; i < CURSOR_LEN; i++) buf[i] = 0;
    buf[0] = cur_hx; buf[1] = cur_hy;
    for (y = 0; y < 16; y++)
        for (x = 0; x < 16; x++) {
            pen = gget(y, x);
            idx = (unsigned char)((x < 8 ? 0 : 16) + y);
            bit = (unsigned char)(0x80 >> (x & 7));
            if (pen == 1)      buf[2 + idx]  |= bit;       /* outline plane */
            else if (pen == 3) buf[34 + idx] |= bit;       /* fill plane    */
        }
    doc_write(0, CURSOR_LEN);
}
#else
/* CPC/PCW: 256 bytes = two pre-shifted phases (shift 0, shift 2) back to back,
 * each CUR_H rows of CUR_W byte-columns with mask,data INTERLEAVED per column.
 * PCW stores 2-bit fields in CGA2 hardware-pen order; CPC stores Mode-1 bits. */
static void decode_cursor(void)
{
    unsigned char y, bx, i, d, m, pen;
#ifdef GB_PCW
    unsigned char sh;
#endif
    unsigned int off;
    u_valid = 0;
    gw = 16; gh = 16;
    doc_read(0, CURSOR_LEN);
    for (y = 0; y < CUR_H; y++)
        for (bx = 0; bx < CUR_W; bx++) {
            off = (unsigned int)y * (CUR_W * 2) + bx * 2;  /* phase 0: mask, data */
            m = buf[off];
            d = buf[off + 1];
            for (i = 0; i < 4; i++) {
#ifdef GB_PCW
                sh = (unsigned char)(6 - 2 * i);
                if ((m >> sh) & 3) pen = 0;
                else {
                    pen = (unsigned char)((d >> sh) & 3);
                    pen = (pen == 3) ? 1 : (pen == 0) ? 2 : 3;
                }
#else
                pen = ((m >> (7 - i)) & 1) ? 0 : dec_pixel(d, i);
#endif
                gset(y, (unsigned char)(bx * 4 + i), pen);
            }
        }
}

static void enc_cursor_phase(unsigned char shift, unsigned int base)
{
    unsigned char y, bx, i, d, m, pen;
#ifdef GB_PCW
    unsigned char sh;
#endif
    int x;
    unsigned int off;
    for (y = 0; y < CUR_H; y++)
        for (bx = 0; bx < CUR_W; bx++) {
            d = 0; m = 0;
            for (i = 0; i < 4; i++) {
                x = bx * 4 + i - shift;            /* source pixel for this column */
                pen = (x >= 0 && x < 16) ? gget(y, (unsigned char)x) : 0;
#ifdef GB_PCW
                sh = (unsigned char)(6 - 2 * i);
                if (pen == 0) m |= (unsigned char)(3 << sh);
                else {
                    pen = (pen == 1) ? 3 : (pen == 2) ? 0 : 2;
                    d |= (unsigned char)(pen << sh);
                }
#else
                if (pen == 0) m = set_pixel(m, i, 3);   /* transparent: mask both bits */
                else          d = set_pixel(d, i, pen);
#endif
            }
            off = base + (unsigned int)y * (CUR_W * 2) + bx * 2;
            buf[off]     = m;                     /* interleaved: mask, then data */
            buf[off + 1] = d;
        }
}

static void encode_cursor(void)
{
    enc_cursor_phase(0, 0);                         /* phase 0 (shift 0)          */
    enc_cursor_phase(2, 2 * PHASE);                 /* phase 1 (shift 2) @ +128   */
    doc_write(0, CURSOR_LEN);
}
#endif

/* sniff: classify the loaded buffer and decode the first item. */
static void sniff(void)
{
    unsigned int probe = filelen < 512 ? filelen : 512;
    doc_read(0, probe);
    if (filelen >= 16 && buf[0] == 'G' && buf[1] == 'B' && buf[2] == 'I' &&
        buf[3] == 'S' && buf[4] == 2) {
        mode = M_ICON; count = buf[5]; idx = 0;
        if (count == 0) { mode = M_NONE; return; }
        decode_icon(0);
    } else if (sniff_app()) {
        return;
    } else if (filelen >= CURSOR_LEN && filelen <= CURSOR_FILE_MAX) {
        mode = M_CURSOR; count = 1; idx = 0;
        decode_cursor();
    } else {
        mode = M_NONE;
    }
}

/* ---- drawing ---------------------------------------------------------------- */

static char numbuf[8];
static void fmt_idx(void)                  /* "idx+1/count" */
{
    unsigned char a = idx + 1, b = count, p = 0;
    if (a >= 10) numbuf[p++] = '0' + a / 10;
    numbuf[p++] = '0' + a % 10;
    numbuf[p++] = '/';
    if (b >= 10) numbuf[p++] = '0' + b / 10;
    numbuf[p++] = '0' + b % 10;
    numbuf[p] = 0;
}

#ifdef NATIVE16
static unsigned char native_app_icon(void)
{
    return (unsigned char)(mode == M_APP && app_codec[idx] == APP_CODEC_MODE7);
}
#endif
#ifdef GB_MSX2

static void native_blit(unsigned char x, unsigned char y, unsigned char w,
                        unsigned char h, unsigned char *source)
{
    gb_pic_edit_buf = (unsigned int)source;
    gb_pic_edit_off = (unsigned int)x | ((unsigned int)y << 8);
    FS_SAVE_LEN_K = (unsigned int)w | ((unsigned int)h << 8);
    (void)gb_pic_edit(GB_PICEDIT_NATIVE16);
}

static void native_solid(unsigned char x, unsigned char y, unsigned char w,
                         unsigned char h, unsigned char pen)
{
    unsigned int i, length = (unsigned int)w * 2 * h;
    unsigned char value = (unsigned char)((pen << 4) | pen);
    for (i = 0; i < length; i++) native_row[i] = value;
    native_blit(x, y, w, h, native_row);
}
#endif

static void draw_canvas(void)
{
#ifdef GB_AGON
    /* Clear the largest canvas and its outline: slots in one set differ in
       size. draw() repaints the palette column afterwards. */
    gb_fill(CANVAS_X, (unsigned char)(CANVAS_Y0 - 1), APPICON_WB * 4 + 1,
            APPICON_H * CELL_H + 2, 0);
    if (mode == M_NONE) { gb_text(CANVAS_X, CANVAS_Y0, "Empty - File>Open"); return; }
    /* One fill per run of equal pens. Statics keep SDCC from carrying loop
       state across the drawing ABI (see the staging note below). */
    for (canvas_y = 0; canvas_y < gh; canvas_y++)
        for (canvas_x = 0; canvas_x < gw; canvas_x += canvas_repeat) {
            canvas_pen = gget(canvas_y, canvas_x);
            for (canvas_repeat = 1; canvas_x + canvas_repeat < gw
                 && gget(canvas_y, (unsigned char)(canvas_x + canvas_repeat)) == canvas_pen;
                 canvas_repeat++) ;
            fill16((unsigned char)(CANVAS_X + canvas_x),
                   (unsigned char)(CANVAS_Y0 + canvas_y * CELL_H),
                   canvas_repeat, CELL_H, canvas_pen);
        }
    canvas_outline(CANVAS_X, CANVAS_Y0, gw, (unsigned char)(gh * CELL_H));
#else
    if (mode == M_NONE) { gb_text(CANVAS_X, CANVAS_Y0, "Empty - File>Load"); return; }
#ifdef GB_MSX2
    if (native_app_icon()) {
        unsigned char y, x, b, h = gh;
        unsigned char repeat;
        unsigned int p;
        for (y = 0; y < h; y++) {
            p = 0;
            for (repeat = 0; repeat < CELL_H; repeat++)
                for (x = 0; x < gw; x++) {
                    b = gget(y, x);
                    b = (unsigned char)((b << 4) | b);
                    native_row[p++] = b;
                    native_row[p++] = b;
                }
            native_blit(CANVAS_X, (unsigned char)(CANVAS_Y0 + y * CELL_H),
                        gw, CELL_H, native_row);
        }
        gb_frame(CANVAS_X, CANVAS_Y0, gw, gh * CELL_H, 2);
        return;
    }
#endif
    /* Render into low-RAM staging, then blit once. Besides being much faster
       than 1024 kernel calls, this avoids an SDCC register-allocation failure
       that made the remaining panel draw depend on generated-code layout. */
    canvas_pos = 0;
    for (canvas_y = 0; canvas_y < gh; canvas_y++)
        for (canvas_repeat = 0; canvas_repeat < CELL_H; canvas_repeat++)
            for (canvas_x = 0; canvas_x < gw; canvas_x++)
                buf[canvas_pos++] = canvas_solid[gget(canvas_y, canvas_x) & 3];
    gb_restorerect(CANVAS_X, CANVAS_Y0, gw,
                   (unsigned char)(gh * CELL_H), buf);
    gb_frame(CANVAS_X, CANVAS_Y0, gw, gh * CELL_H, 2);
#endif
}

static void draw_swatch(unsigned char pen, unsigned char x,
                        unsigned char y, unsigned char w)
{
#ifdef GB_AGON
    if (pen_off(pen)) {
        gb_fill(x, (unsigned char)(y - 1), w, SW_H + 2, 0);
        return;
    }
#endif
#ifdef GB_MSX2
    if (native_app_icon())
        native_solid(x, y, w, SW_H, pen);
    else
#endif
#ifdef GB_AGON
        fill16(x, y, w, SW_H, pen);
#else
        gb_fill(x, y, w, SW_H, pen);
#endif
    if (mode == M_CURSOR && pen == 0)       /* mark transparent brush */
        gb_text(x, y, "T");
    gb_frame(x, y, w, SW_H, 2);
    gb_frame(x, (unsigned char)(y - 1), w, SW_H + 2,
             (pen == selpen) ? 3 : 0);
}

static void draw_palette(void)
{
    if (mode == M_NONE) return;
#ifdef NATIVE16
    if (native_app_icon()) {
        unsigned char k;
        for (k = 0; k < 16; k++)
            draw_swatch(k,
                (unsigned char)(PANEL_X + (k % SW_COLS) * SW16_W),
                (unsigned char)(SW_Y + (k / SW_COLS) * SW_STEP),
                SW16_W);
        return;
    }
#endif
#ifdef GB_AGON
    /* An app's sixteen-pen grid is wider, and nothing clears the body. */
    gb_fill((unsigned char)(PANEL_X + SW_W), (unsigned char)(SW_Y - 1),
            SW_COLS * SW16_W - SW_W, SW_ROWS * SW_STEP, 0);
#endif
    /* Keep the portable pens in their original, easily scanned vertical
       arrangement. Explicit calls also keep the CPC compiler from carrying
       loop state across the drawing ABI. */
    draw_swatch(0, PANEL_X, SW_Y, SW_W);
    draw_swatch(1, PANEL_X, (unsigned char)(SW_Y + SW_STEP), SW_W);
    draw_swatch(2, PANEL_X, (unsigned char)(SW_Y + 2 * SW_STEP), SW_W);
    draw_swatch(3, PANEL_X, (unsigned char)(SW_Y + 3 * SW_STEP), SW_W);
}

static void draw_preview(void)
{
    unsigned char wbytes, px, py;
    gb_fill(PREVIEW_X, PREVIEW_Y, PREVIEW_W, PREVIEW_H, 0);
    if (mode == M_NONE) return;
    wbytes = (unsigned char)(gw >> 2);
    px = (unsigned char)(PREVIEW_X + (PREVIEW_W - wbytes) / 2);
    py = (unsigned char)(PREVIEW_Y + (PREVIEW_H - gh) / 2);
#ifdef GB_MSX2
    if (native_app_icon()) {
        native_blit(px, py, wbytes, gh, grid[0]);
        return;
    }
    if (MSX_SCRMOD == 7) {
        unsigned char y, x;
        for (y = 0; y < gh; y++) {
            for (x = 0; x < gw; x += 2)
                native_row[x >> 1] = (unsigned char)((gget(y, x) << 4)
                    | gget(y, (unsigned char)(x + 1)));
            native_blit(px, (unsigned char)(py + y), wbytes, 1, native_row);
        }
        return;
    }
#endif
#ifdef GB_AGON
    preview_show(px, py);
#elif !defined(GB_MSX2) && !defined(GB_PCW)
    {
        unsigned int i, length = (unsigned int)wbytes * gh;

        /* CPC's direct low-RAM restore path can turn this small bitmap into
           swapped-width display bands. Use the established banked blitter
           instead, but preserve the document bytes borrowed as scratch: APP
           icons may occupy almost the entire 16 KiB page. */
        doc_read(0, length);
        for (i = 0; i < length; i++) buf[APPICON_LEN + i] = buf[i];
        pack_grid(wbytes, gh);
        doc_write(0, length);
        select_doc_page();
        gb_pic_blit(px, py, wbytes, gh, 0);
        for (i = 0; i < length; i++) buf[i] = buf[APPICON_LEN + i];
        doc_write(0, length);
    }
#else
    pack_grid(wbytes, gh);
#ifdef GB_MSX2
    gb_pic_edit_buf = (unsigned int)buf;
    gb_pic_edit_off = (unsigned int)(buf + APPICON_LEN);
    FS_SAVE_LEN_K = (unsigned int)wbytes * gh;
    (void)gb_pic_edit(GB_PICEDIT_NATIVE);
    gb_restorerect(px, py, wbytes, gh, buf + APPICON_LEN);
#else
#ifdef GB_PCW
    {
        unsigned int p, length = (unsigned int)wbytes * gh;
        unsigned char value, bit, pen, native;
        for (p = 0; p < length; p++) {
            value = buf[p]; native = 0;
            for (bit = 0; bit < 4; bit++) {
                pen = (unsigned char)(((value >> (7 - bit)) & 1)
                    | (((value >> (3 - bit)) & 1) << 1));
                native |= (unsigned char)(pen << (6 - 2 * bit));
            }
            buf[p] = (unsigned char)(((native & 0x55) << 1)
                | (((native ^ 0xFF) & 0xAA) >> 1));
        }
    }
#endif
    gb_restorerect(px, py, wbytes, gh, buf);
#endif
#endif
}

static void draw_nav(void)
{
    unsigned char flags =
        ((mode == M_ICON || mode == M_APP) && count > 1) ? 0 : GB_WIDGET_DISABLED;
    gb_button(PREV_X, NAV_Y, NAV_BW, NAV_BH, GLYPH_TRI_LEFT,
              (unsigned char)(flags | (pressed_btn == BTN_PREV ? GB_WIDGET_PRESSED : 0)));
    gb_button(NEXT_X, NAV_Y, NAV_BW, NAV_BH, GLYPH_TRI_RIGHT,
              (unsigned char)(flags | (pressed_btn == BTN_NEXT ? GB_WIDGET_PRESSED : 0)));
    gb_fill(PREV_X, NAV_Y + NAV_BH + 2, 8, 8, 0);
    if (!(flags & GB_WIDGET_DISABLED)) {
        fmt_idx();
        gb_text(PREV_X, NAV_Y + NAV_BH + 2, numbuf);
    }
}

static void draw_undo(void)
{
    unsigned char flags = u_valid ? 0 : GB_WIDGET_DISABLED;
    if (pressed_btn == BTN_UNDO) flags |= GB_WIDGET_PRESSED;
    gb_button(UNDO_X, UNDO_Y, UNDO_W, UNDO_H, "UNDO", flags);
}

static void status_line(void)
{
#ifdef GB_AGON
    /* Agon I/O completes within the File action that started it. */
    gb_fill(win_x + 1, win_y + winh - 12, winw - 2, 10, 0);
    gb_text(win_x + 1, win_y + winh - 11,
            save_active ? "Saving..." : "Pick a pen, click to paint");
#else
    unsigned char busy = gb_doc_busy();
    gb_fill(win_x + 1, win_y + winh - 12, winw - 2, 10, 0);
    gb_text(win_x + 1, win_y + winh - 11,
            busy == 1 ? "Loading..." :
            (busy == 2 || save_active) ? "Saving..." : "Pick a pen, click to paint");
#endif
}

static void draw(void)            /* content only; the WM drew the frame/title (#146) */
{
    recalc_origin();
    draw_canvas();
    draw_palette();
    draw_nav();
    draw_undo();
    draw_preview();
    status_line();
}
/* sync_rect: pull the live WM-owned geometry before we use it (#146). */
static void sync_rect(void)
{
    win_x = gb_wm_x(); win_y = gb_wm_y(); winw = gb_wm_w(); winh = gb_wm_h();
}

/* ---- file menu (kernel-drawn top bar; popup pattern from notepad) ------------ */

/* on_menu: a top-bar title was clicked -> hand it to the framework. */
static void on_menu(void) { gb_doc_event(); }

/* fmt83: 11-byte space-padded 8.3 name -> "NAME.EXT" display string (window title). */
static void fmt83(char *dst, const char *n11)
{
    unsigned char i, j = 0;
    for (i = 0; i < 8 && n11[i] != ' '; i++) dst[j++] = n11[i];
    if (n11[8] != ' ') {
        dst[j++] = '.';
        for (i = 8; i < 11 && n11[i] != ' '; i++) dst[j++] = n11[i];
    }
    dst[j] = 0;
}

/* win_title: the file name (from gb_doc) + " *" when unsaved. Single-index copy (the
   two-index form is miscompiled by SDCC under --fomit-frame-pointer, #142). */
static const char *win_title(void)
{
    unsigned char j = 0;
    char c;
    fmt83(fbase, gb_doc_name());
    while ((c = fbase[j]) != 0) { wtitle[j] = c; j++; }
    if (gb_doc_modified()) { wtitle[j++] = ' '; wtitle[j++] = '*'; }
    wtitle[j] = 0;
    return wtitle;
}

/* ---- the document, via the gb_doc framework (#142) -------------------------- *
 * gb_doc stages a .IST set, icon-bearing .APP, or .SPR cursor in buf. The hooks
 * immediately move it to the borrowed document page; Save copies it back just
 * before the framework writes it. */
static const char *const ie_exts[] = { "IST", "SPR", "APP", 0 };

/* ie_new: a blank single 24x24 icon set (GBIS v2) so New gives something to draw. */
static void ie_new(void)
{
    unsigned int i;
    save_title_repaint = 0;                   /* New needs the normal full redraw */
    for (i = 0; i < 20 + 6 * 24; i++) buf[i] = 0;
    buf[0] = 'G'; buf[1] = 'B'; buf[2] = 'I'; buf[3] = 'S';
    buf[4] = 2; buf[5] = 1;                       /* version 2, count 1 */
    buf[16] = 20; buf[18] = 6; buf[19] = 24;      /* dir[0]: off=20, wb=6, h=24 */
    adopt_document(20 + 6 * 24);
}

/* The picker path has already streamed the file into doc_page. Launch-time and
 * non-picker builds still adopt a complete low-RAM buffer. */
static void ie_open(unsigned int len)
{
    save_title_repaint = 0;                   /* Load replaces the editor body */
#ifdef GBUI_APPICON_PICKER
    if (stream_loaded) {
        stream_loaded = 0;
        filelen = len;
        mode = M_NONE;
        gb_wm_damage(win_x, win_y, winw, winh);
        if (len) sniff();
        return;
    }
#endif
    adopt_document(len);
}

/* ie_save: fold the current edit back into buf and return the byte count to write. */
static unsigned int ie_save(void)
{
    if (mode != M_ICON && mode != M_APP && mode != M_CURSOR) return 0;
    save_active = 1;
    gb_curhide();
    status_line();
    gb_curshow();
    if (mode == M_ICON) encode_icon(idx);
    else if (mode == M_APP) encode_app_icon(idx);
    else encode_cursor();
#if defined(GBUI_APPICON_PICKER) || defined(GB_AGON)
    return filelen;                 /* saved straight from the document page */
#else
    doc_read(0, filelen);
    return filelen;
#endif
}

#ifndef GB_AGON
static unsigned char active_icon_set(void)
{
    const char *name = gb_doc_name();
    unsigned char i;

    if (mode != M_ICON || gb_get_drive() != FS_BOOT_DRIVE) return 0;
    for (i = 0; i < 11; i++)
        if ((unsigned char)name[i] != KCFG_ICONNAME[i]) return 0;
    return 1;
}
#endif

static void ie_saved(void)
{
    save_active = 0;
    save_title_repaint = 1;
    gb_curhide();
    status_line();
#ifdef GB_AGON
    /* Settings applies a saved set; Agon has no live icon-set reload. */
#else
#ifdef GBUI_APPICON_PICKER
    if (stream_save_ok && active_icon_set()) {
#else
    if (active_icon_set()) {
#endif
        /* The resident set is cached in PAGE_DATA. Reload through the existing
           asset ABI, then redraw every managed layer once so the desktop and
           open File Managers immediately use the edited glyphs. */
        gb_reload();
        icons_reloaded = 1;
    }
#endif
    gb_curshow();
}

/* recalc_origin: refresh the centered content origin from the live geometry. */
static void recalc_origin(void)
{
    ox = (unsigned char)(win_x + (winw - WIN_W) / 2);
    oy = (unsigned char)(win_y + (winh - WIN_H) / 2);
}

#ifndef GB_AGON
/* ie_fullscreen: View > Fullscreen - cover the screen (grid + panel recenter) and back. */
static void ie_fullscreen(unsigned char on)
{
    if (on) { gb_wm_setpos(0, 8); gb_wm_setsize(GB_COLS, GB_LINES - 8); }
    else    { gb_wm_setpos(DEF_X, DEF_Y); gb_wm_setsize(WIN_W, WIN_H); }
    gb_wm_damage(0, 8, GB_COLS, GB_LINES - 8); /* repaint ONCE in on_frame, clipped to the toggle area;
                                     repainting here too double-paints (the flicker, #153) */
}
#endif

#ifdef GB_AGON
static const gb_doc_t iedoc = {
    (char *)buf, BUFSZ, ie_new, ie_open, ie_save, ie_saved, 0, 0, 0, ie_exts,
    0, 0, 0, 0, 0, 0, 0, ie_io
};
#else
static const gb_doc_t iedoc = {
    buf, BUFSZ, ie_new, ie_open, ie_save, ie_saved, 0, 0, 0, ie_exts,
    0, 0, ie_fullscreen, 0, 0
};
#endif

/* ---- WM callbacks ----------------------------------------------------------- */

static void ie_draw(void) { sync_rect(); draw(); }   /* on_draw (#146): WM owns the cursor */

static void cell_redraw(unsigned char cx, unsigned char cy)
{
    gb_curhide();
#ifdef GB_MSX2
    if (native_app_icon())
        native_solid((unsigned char)(CANVAS_X + cx),
                     (unsigned char)(CANVAS_Y0 + cy * CELL_H),
                     1, CELL_H, gget(cy, cx));
    else
#endif
#ifdef GB_AGON
        fill16(CANVAS_X + cx, CANVAS_Y0 + cy * CELL_H, 1, CELL_H, gget(cy, cx));
#else
        gb_fill(CANVAS_X + cx, CANVAS_Y0 + cy * CELL_H,
                1, CELL_H, gget(cy, cx));
#endif
    draw_preview();
    gb_curshow();
}

static void paint_cell(unsigned char cx, unsigned char cy)
{
    unsigned char had_undo = u_valid;
    u_cx = cx; u_cy = cy;                 /* remember for UNDO */
    u_pen = gget(cy, cx);
    u_valid = 1;
    gset(cy, cx, selpen);
    gb_doc_dirty();                       /* mark the document unsaved (#142) */
    cell_redraw(cx, cy);
    if (!had_undo) {
        gb_curhide();
        draw_undo();
        gb_curshow();
    }
}

/* do_undo: restore the last painted cell's previous pen. Swaps, so pressing UNDO
   again redoes the change (single-level undo/redo of the last paint). */
static void do_undo(void)
{
    unsigned char t;
    if (!u_valid) return;
    t = gget(u_cy, u_cx);
    gset(u_cy, u_cx, u_pen);
    u_pen = t;
#ifdef GB_AGON
    gb_doc_dirty();                       /* e.g. Undo after Save: the file has the paint */
#endif
    cell_redraw(u_cx, u_cy);
}

static void switch_icon(unsigned char next)
{
    if (mode == M_APP) encode_app_icon(idx);
    else               encode_icon(idx);
    if (next) idx = (idx + 1 == count) ? 0 : idx + 1;
    else      idx = (idx == 0) ? count - 1 : idx - 1;
    if (mode == M_APP) decode_app_icon(idx);
    else               decode_icon(idx);
    gb_curhide();
    draw();
    gb_curshow();
}

/* on_frame (#146): the WM handled close/drag; run the menu framework. */
static void ie_frame(void)
{
#ifndef GB_AGON
    unsigned char doc_result, was_busy, busy;
#endif
    sync_rect();
    win_title();                                      /* keep wtitle fresh for the WM title */
    if (pressed_btn != BTN_NONE) {
        pressed_btn = BTN_NONE;
        gb_curhide();
        draw_nav();
        draw_undo();
        gb_curshow();
    }
#ifdef GB_AGON
    if (gb_doc_frame()) {                      /* a File action or dialog ran */
        save_title_repaint = 0;
        win_title();
        gb_restore_parent();
    }
#else
    was_busy = gb_doc_busy();
    doc_result = gb_doc_frame();
    if (doc_result == GB_DOC_CLOSED) return;      /* File > Quit closed the window */
    if (doc_result) {
        busy = gb_doc_busy();
        if (save_title_repaint) {
            save_title_repaint = 0;
            win_title();                              /* dirty state changed during Save */
            if (icons_reloaded) {
                gb_wm_damage(0, 0, GB_COLS, GB_LINES);
            } else {
                gb_wm_damage(win_x, win_y, winw, TITLE_H);
            }
        }
        if (icons_reloaded) {
            icons_reloaded = 0;
            gb_wm_damage(0, 0, GB_COLS, GB_LINES);
            gb_restore_parent();
        } else if (was_busy || busy) {
            if (!was_busy && busy)
                gb_wm_damage(win_x + 1, win_y + winh - 12, winw - 2, 10);
            gb_repaint_top();
        } else {
            gb_restore_parent();
        }
        return;
    }
#endif
}

/* on_close (#146): offer to save, then close (or repaint on cancel). */
static void ie_close(void)
{
    if (gb_doc_close()) {
#ifdef GB_AGON
        preview_release();
#else
        release_doc_page();
#endif
        gb_wm_close();
    }
    else gb_restore_parent();
}

#ifndef GB_AGON
/* on_drag (#146): a title-bar press -> move the window. */
static void ie_drag(void)
{
    sync_rect();
    if (gb_drag_window(&win_x, &win_y, winw, winh)) {
        gb_wm_setpos(win_x, win_y);
        gb_restore_parent();
    }
}
#endif

/* on_click (#146): a content press - canvas paint, palette, Prev/Next, or UNDO. */
static void ie_click(void)
{
    unsigned char mx, my, y, flags;
    sync_rect();
    recalc_origin();                                  /* origin for the CANVAS_X/PANEL hit-tests */
    mx = gb_mx(); my = gb_my();

    if (mode != M_NONE &&                              /* canvas paint */
        mx >= CANVAS_X && mx < CANVAS_X + gw &&
        my >= CANVAS_Y0 && my < CANVAS_Y0 + gh * CELL_H) {
        paint_cell((unsigned char)(mx - CANVAS_X),
                   (unsigned char)((my - CANVAS_Y0) / CELL_H));
        return;
    }

    if (mode != M_NONE && my >= SW_Y) {
        unsigned char row = (unsigned char)((my - SW_Y) / SW_STEP);
        y = (unsigned char)(SW_Y + row * SW_STEP);
        if (row < SW_ROWS && my >= y && my < y + SW_H) {
#ifdef NATIVE16
            if (native_app_icon()) {
                if (mx >= PANEL_X && mx < PANEL_X + SW_COLS * SW16_W) {
                    unsigned char col =
                        (unsigned char)((mx - PANEL_X) / SW16_W);
                    selpen = (unsigned char)(row * SW_COLS + col);
                    gb_curhide(); draw_palette(); gb_curshow();
                    return;
                }
            } else
#endif
            if (mx >= PANEL_X && mx < PANEL_X + SW_W) {
#ifdef GB_AGON
                if (pen_off(row)) return;
#endif
                selpen = row;
                gb_curhide(); draw_palette(); gb_curshow();
                return;
            }
        }
    }

    flags = ((mode == M_ICON || mode == M_APP) && count > 1)
        ? 0 : GB_WIDGET_DISABLED;
    if (gb_button_hit(PREV_X, NAV_Y, NAV_BW, NAV_BH, mx, my, flags)) {
        pressed_btn = BTN_PREV;
        gb_curhide(); draw_nav(); gb_curshow();
        switch_icon(0);
        return;
    }
    if (gb_button_hit(NEXT_X, NAV_Y, NAV_BW, NAV_BH, mx, my, flags)) {
        pressed_btn = BTN_NEXT;
        gb_curhide(); draw_nav(); gb_curshow();
        switch_icon(1);
        return;
    }

    flags = u_valid ? 0 : GB_WIDGET_DISABLED;
    if (gb_button_hit(UNDO_X, UNDO_Y, UNDO_W, UNDO_H, mx, my, flags)) {
        pressed_btn = BTN_UNDO;
        gb_curhide(); draw_undo(); gb_curshow();
        do_undo();
    }
}

/* the window's single handler (#148). */
static void ie_proc(void)
{
    switch (gb_msg.type) {
        case GB_MSG_DRAW:  ie_draw();  break;
        case GB_MSG_CLICK: ie_click(); break;
        case GB_MSG_FRAME: ie_frame(); break;
        case GB_MSG_CLOSE: ie_close(); break;
#ifndef GB_AGON
        case GB_MSG_DRAG:  ie_drag();  break;
#endif
        case GB_MSG_MENU:
        case GB_MSG_DROP:  on_menu();  break;
    }
}

static const gb_mwin_t iemw = {
    DEF_X, DEF_Y, WIN_W, WIN_H, 0, 0,        /* min_w=0: not grip-resizable */
    ie_proc, wtitle
};

void main(void)
{
    unsigned char n;

    gb_wm_managed(&iemw);                    /* register FIRST (no draw): captures our file arg */
    gb_doc(&iedoc);                          /* standard File menu; adopts the launch name */
#ifdef GB_AGON
    mode = M_NONE;
    if (*gb_agon_path()) (void)ie_io(0);      /* opened from Files with a document */
#elif defined(GBDOC_BOUNDED_IO)
    mode = M_NONE;
    gb_doc_startup_load();
#elif defined(GBUI_APPICON_PICKER)
    ie_open(gb_doc_stream_load());
#else
    adopt_document(gb_fs_load(buf, BUFSZ));   /* stage, then retain in a borrowed page */
#endif
    selpen = 1;
    win_title();                             /* build wtitle before the first paint */
    for (n = 64; n; n--) if (!gb_getkey()) break;

    gb_wm_damage(win_x, win_y, winw, winh);
#ifdef GBDOC_BOUNDED_IO
    gb_repaint_top();                        /* first paint: only our opaque window */
#else
    gb_restore_parent();                     /* first paint: WM chrome + ie_draw */
#endif
}
