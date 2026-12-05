/* Agon document storage and preview for ICONED.
 *
 * The open file lives in private user RAM, not in the 16 KiB guest page:
 * this slot's 32 KiB from segment MB+AG_GUEST_RAM_SEGMENT (gbagon.h), as two
 * 16 KiB halves. Open stages the incoming file in the spare half and swaps
 * only after it has been read completely and validated, so a failed Open
 * leaves the current document untouched. `buf` is a small staging area in
 * the guest page, moved to and from that RAM with LIL block copies.
 *
 * All SD access runs from root callbacks (menu actions, close, startup).
 * Save writes a create-new sibling temp, verifies it byte for byte against
 * the document, then publishes it with a backup of any replaced file. A
 * failure deletes only the temp this save created; the document, its name
 * and save target stay unchanged. An app is saved whole, with only its icon
 * bitmaps re-encoded, so it keeps its identity and still launches. */
#include "gbagon.h"
#include "agon_display.h"
#include <string.h>

#define BUFSZ      512                 /* staging: directory, one item, I/O chunks */
#define DOC_MAX    0x4000              /* one half of this slot's document RAM     */
#define AG_SLOT    (*(volatile unsigned char *)0x17e6)
#define ag_fence() ((unsigned char (*)(unsigned char))0xa009)(0)
static unsigned char agon_buf[BUFSZ];
#define buf agon_buf

static unsigned char doc_half;         /* which half holds the open document */
static char ie_path[256];              /* path being opened or saved          */
static char ie_temp[256];              /* the save's sibling temp file        */

/* ---- private document RAM -------------------------------------------------- */

static unsigned char lil_src[3], lil_dst[3];
static unsigned int lil_len;

static unsigned char ag_mb(void) __naked
{
__asm
    .db 0xed,0x6e               ; LD A,MB
    ret
__endasm;
}

/* Patch three 24-bit immediates, then LDIR.LIL. lil_len is never zero. */
static void lil_copy(void) __naked
{
__asm
    ld hl,(_lil_src)
    ld (09101$+2),hl
    ld a,(_lil_src+2)
    ld (09101$+4),a
    ld hl,(_lil_dst)
    ld (09102$+2),hl
    ld a,(_lil_dst+2)
    ld (09102$+4),a
    ld hl,(_lil_len)
    ld (09103$+2),hl
09101$: .db 0x5b,0x21,0,0,0      ; LD.LIL HL,source
09102$: .db 0x5b,0x11,0,0,0      ; LD.LIL DE,destination
09103$: .db 0x5b,0x01,0,0,0      ; LD.LIL BC,length (upper byte 0)
    .db 0x5b,0xed,0xb0           ; LDIR.LIL
    ret
__endasm;
}

/* Copy len bytes between guest memory `at` and offset `off` of the current
 * half. Every caller moves at most one staging buffer; anything larger, or
 * anything that would leave the half (and so this slot), is refused rather
 * than overrunning guest or resident memory. */
static void doc_xfer(unsigned char *at, unsigned int off, unsigned int len,
                     unsigned char to_doc)
{
    unsigned char mb = ag_mb();
    unsigned char page = (unsigned char)((AG_SLOT << 1) | doc_half);
    unsigned char *g = to_doc ? lil_src : lil_dst;
    unsigned char *d = to_doc ? lil_dst : lil_src;
    if (!len || len > BUFSZ || off > DOC_MAX || len > DOC_MAX - off) return;
    g[0] = (unsigned char)(unsigned int)at;
    g[1] = (unsigned char)((unsigned int)at >> 8);
    g[2] = mb;
    d[0] = (unsigned char)off;
    d[1] = (unsigned char)(((page & 3) << 6) | (off >> 8));
    d[2] = (unsigned char)(mb + AG_GUEST_RAM_SEGMENT + (page >> 2));
    lil_len = len;
    lil_copy();
}

#define doc_read(off, len)  doc_xfer(buf, (off), (len), 0)
#define doc_write(off, len) doc_xfer(buf, (off), (len), 1)

/* ---- validation --------------------------------------------------------------- */

/* The picked file's type, from its extension: 'A'pp, 'S'pr or 'I'st (the
 * picker offers nothing else). */
static char ie_type(void)
{
    const char *dot = strrchr(ie_path, '.');
    return dot && !strchr(dot, '/') ? (char)(dot[1] & 0xDF) : 0;
}

/* The extension decides what the content must be: an .APP needs a portable
 * icon that passes lib/gb/gbap.h's checks against the whole file, an .SPR is
 * any 66 bytes (all artwork after the hotspot, so never checked for
 * signatures), and an .IST a whole GBIS v2 set (every directory entry inside
 * the file and after the directory). Reads only the current half. */
static unsigned char ie_valid(unsigned int len)
{
    unsigned char n, k, *e;
    unsigned int first, off;
    char type = ie_type();
    doc_read(0, len < BUFSZ ? len : BUFSZ);
    if (type == 'A') return (unsigned char)(gbap_bitmap(buf, len, 0) != 0);
    if (type == 'S') return (unsigned char)(len == CURSOR_LEN);
    if (len < 16 || memcmp(buf, "GBIS\2", 5)) return 0;
    n = buf[5];
    first = 16 + 4 * (unsigned int)n;
    if (!n || n > 32 || len < first) return 0;
    for (k = 0, e = buf + 16; k < n; k++, e += 4) {
        off = (unsigned int)e[0] | ((unsigned int)e[1] << 8);
        if (!e[2] || e[2] > APPICON_WB || !e[3] || e[3] > APPICON_H
            || off < first || off > len
            || (unsigned int)e[2] * e[3] > len - off)
            return 0;
    }
    return 1;
}

/* ---- Open ----------------------------------------------------------------------- */

static void sniff(void);
static void decode_cursor(void);

static unsigned char ie_load(void)
{
    unsigned int len, off, got;
    unsigned char h;
    if (gb_sd_stat(buf, ie_path) || (buf[8] & 16) || buf[2] || buf[3]) goto bad;
    len = (unsigned int)buf[0] | ((unsigned int)buf[1] << 8);
    if (!len || len > DOC_MAX) goto bad;
    h = gb_sd_open(ie_path);
    if (!h) goto bad;
    doc_half ^= 1;                              /* stage in the spare half */
    for (off = 0; off < len; off += got) {
        gb_sd_select(h);
        got = gb_sd_read(buf, len - off < BUFSZ ? len - off : BUFSZ);
        if (!got) break;
        doc_write(off, got);
    }
    gb_sd_close(h);
    if (off != len || !ie_valid(len)) { doc_half ^= 1; goto bad; }
    filelen = len;
    strcpy(gb_agon_path(), ie_path);            /* commit the new document */
    if (ie_type() == 'S') {                     /* sniff() would read its artwork as a set */
        mode = M_CURSOR; count = 1; idx = 0;
        decode_cursor();
    } else sniff();
    return 1;
bad:
    gb_alert("Cannot open: not an icon", "set, cursor or icon app");
    return 0;
}

/* ---- Save ------------------------------------------------------------------------ */

static unsigned char same_path(const char *a, const char *b)
{
    unsigned char x, y;
    do {
        x = (unsigned char)*a++; y = (unsigned char)*b++;
        if (x >= 'a' && x <= 'z') x -= 32;
        if (y >= 'a' && y <= 'z') y -= 32;
        if (x != y) return 0;
    } while (x);
    return 1;
}

/* Write a sibling name into `to`: the folder of ie_path plus `leaf`. */
static unsigned char sibling(char *to, const char *leaf)
{
    const char *slash = strrchr(ie_path, '/');
    unsigned int n;
    if (!slash) return 0;
    n = (unsigned int)(slash - ie_path) + 1;    /* keep the slash */
    if (n + strlen(leaf) >= 256) return 0;
    memcpy(to, ie_path, n);
    strcpy(to + n, leaf);
    return 1;
}

static unsigned char ie_verify(void)
{
    unsigned int off, n;
    unsigned char h;
    if (gb_sd_stat(buf, ie_temp) || buf[0] != (unsigned char)filelen
        || buf[1] != (unsigned char)(filelen >> 8) || buf[2] || buf[3])
        return 0;
    h = gb_sd_open(ie_temp);
    if (!h) return 0;
    for (off = 0; off < filelen; off += n) {
        n = filelen - off > BUFSZ / 2 ? BUFSZ / 2 : filelen - off;
        gb_sd_select(h);
        if (gb_sd_read(buf, n) != n) break;
        doc_xfer(buf + BUFSZ / 2, off, n, 0);
        if (memcmp(buf, buf + BUFSZ / 2, n)) break;
    }
    gb_sd_close(h);
    return (unsigned char)(off >= filelen);
}

static unsigned char ie_store(void)
{
    unsigned int off, n;
    unsigned char h, exists, ok = 0;
    /* Boot checks this file's size and CRC before Files can open. */
    if (same_path(ie_path, "/GBENCH/DEFAULT.IST")) {
        gb_alert("DEFAULT.IST is protected:", "choose another name");
        return 0;
    }
    if (!sibling(ie_temp, "GBICON.TMP")) goto bad;
    exists = (unsigned char)!gb_sd_stat(buf, ie_path);
    if (exists && (buf[8] & 16)) goto bad;      /* a folder has that name */
    /* An app is saved whole, code included: Save As must not replace another. */
    if (exists && mode == M_APP && !same_path(ie_path, gb_agon_path())) {
        gb_alert("Not saved: that app exists,", "choose a new name");
        return 0;
    }
    h = gb_sd_create(ie_temp);
    if (!h) goto bad;                            /* never remove another save's temp */
    for (off = 0; off < filelen; off += n) {
        n = filelen - off > BUFSZ ? BUFSZ : filelen - off;
        doc_read(off, n);
        gb_sd_select(h);
        if (gb_sd_write(buf, n) != n) break;
    }
    gb_sd_close(h);
    if (off >= filelen && ie_verify() && sibling((char *)buf, "GBICON.BAK"))
        ok = gb_sd_publish(ie_temp, ie_path, exists ? (char *)buf : 0);
    if (!ok) {
        gb_sd_delete(ie_temp);
        goto bad;
    }
    strcpy(gb_agon_path(), ie_path);
    *strrchr(ie_path, '/') = 0;                  /* let Files windows relist */
    gb_sd_changed(*ie_path ? ie_path : "/");
    return 1;
bad:
    gb_alert("Not saved - check the name,", "card and GBICON.BAK");
    return 0;
}

/* gb_doc owned I/O: Open (save=0) or Save/Save As (save=1). */
static unsigned char ie_io(unsigned char save)
{
    const char *p = gb_agon_doc_path(save);
    if (!p) {
        if (save) gb_alert("Not saved:", "choose File > Save As");
        return 0;
    }
    strcpy(ie_path, p);                          /* resident scratch: copy at once */
    return save ? ie_store() : ie_load();
}

/* ---- preview: an actual-size VDP bitmap in this slot's own bank ---------- */

#define PREVIEW_BANK ((unsigned char)(0x70 + AG_SLOT))
static unsigned char preview_ready;
static unsigned char preview_row[APPICON_WB * 4];
static struct { unsigned char vdu[3], id, bank, op; unsigned int len; } pv_buffer = {
    {23, 0, 0xa0}, 0, 0, 0, 0 };
static struct { unsigned char vdu[3], id, bank; } pv_select = { {23, 27, 0x20}, 0, 0 };
static struct { unsigned char vdu[3]; unsigned int w, h; unsigned char rgba2222; } pv_create = {
    {23, 27, 0x21}, 0, 0, 1 };
static struct { unsigned char vdu[3]; unsigned int x, y; } pv_plot = { {23, 27, 3}, 0, 0 };

static void vdu(const void *p, unsigned int n) __naked
{
    (void)p; (void)n;
__asm
    ld b,d
    ld c,e
    .db 0x49
    rst 0x18
    ret
__endasm;
}

static unsigned char gget(unsigned char y, unsigned char x);

/* Pens 4..15 of a sixteen-colour app icon, as Files shows them (gbagon.h). */
static const unsigned char pen16_ink[12] = { GB_AGON_PEN16_INK };
static const unsigned char pen16_rgba[12] = { GB_AGON_PEN16_RGBA };
static unsigned char fill_vdu[] = {18, 0, 0, 25, 4, 0, 0, 0, 0, 25, 101, 0, 0, 0, 0};

/* gb_fill for any of the sixteen pens: the desktop pens through the kernel,
 * the others as a palette-colour rectangle (GCOL, MOVE, filled PLOT). */
static void fill16(unsigned char col, unsigned char line, unsigned char w,
                   unsigned char h, unsigned char pen)
{
    unsigned int y = AG_PHYS_Y(line);
    unsigned char *p;
    if (pen < 4) { gb_fill(col, line, w, h, pen); return; }
    fill_vdu[2] = pen16_ink[pen - 4];
    p = fill_vdu + 5;
    p[0] = (unsigned char)(col << 2); p[1] = (unsigned char)(col >> 6);
    p[2] = (unsigned char)y; p[3] = (unsigned char)(y >> 8);
    p += 6;
    p[0] = (unsigned char)(((unsigned int)(col + w) << 2) - 1);
    p[1] = (unsigned char)((((unsigned int)(col + w) << 2) - 1) >> 8);
    y += h - 1;
    p[2] = (unsigned char)y; p[3] = (unsigned char)(y >> 8);
    vdu(fill_vdu, sizeof fill_vdu);
}

/* gb_frame's vertical edges are a whole 4-pixel column, which is exactly one
 * magnified icon pixel: it would hide the outer columns. Outline the canvas
 * with 1-pixel VDP lines just outside it instead (GCOL, MOVE, four DRAWs). */
static unsigned char canvas_box[] = {             /* GCOL, then five 6-byte PLOTs */
    18, 0, 0, 25, 4, 0, 0, 0, 0, 25, 5, 0, 0, 0, 0, 25, 5, 0, 0, 0, 0,
    25, 5, 0, 0, 0, 0, 25, 5, 0, 0, 0, 0 };

/* The last PLOT must end the packet, or the VDP reads following commands. */
typedef char canvas_box_ends_with_plot[(sizeof canvas_box == 3 + 6 * 5) ? 1 : -1];

static void canvas_point(unsigned char k, unsigned int x, unsigned int y)
{
    unsigned char *p = canvas_box + 5 + 6 * k;     /* x, y after "25, mode" */
    p[0] = (unsigned char)x; p[1] = (unsigned char)(x >> 8);
    p[2] = (unsigned char)y; p[3] = (unsigned char)(y >> 8);
}

static void canvas_outline(unsigned char col, unsigned char line,
                           unsigned char w, unsigned char h)
{
    unsigned int x0 = ((unsigned int)col << 2) - 1;
    unsigned int x1 = (unsigned int)(col + w) << 2;
    unsigned int y0 = AG_PHYS_Y(line) - 1;
    unsigned int y1 = AG_PHYS_Y(line) + h;
    canvas_box[2] = AG_INKS[2];
    canvas_point(0, x0, y0);
    canvas_point(1, x1, y0);
    canvas_point(2, x1, y1);
    canvas_point(3, x0, y1);
    canvas_point(4, x0, y0);
    vdu(canvas_box, sizeof canvas_box);
}

static void preview_show(unsigned char px, unsigned char py)
{
    unsigned char y, x;
    if (preview_ready) ag_fence();               /* the last plot may still be queued */
    pv_buffer.bank = pv_select.bank = PREVIEW_BANK;
    pv_buffer.op = 2;
    vdu(&pv_buffer, 6);
    pv_buffer.op = 0;
    pv_buffer.len = (unsigned int)gw * gh;
    vdu(&pv_buffer, sizeof pv_buffer);
    for (y = 0; y < gh; y++) {
        for (x = 0; x < gw; x++) {
            unsigned char pen = gget(y, x);
            preview_row[x] = pen < 4 ? AG_RGBA[pen] : pen16_rgba[pen - 4];
        }
        vdu(preview_row, gw);
    }
    pv_create.w = gw;
    pv_create.h = gh;
    vdu(&pv_select, sizeof pv_select);
    vdu(&pv_create, sizeof pv_create);
    preview_ready = 1;
    pv_plot.x = (unsigned int)px << 2;
    pv_plot.y = AG_PHYS_Y(py);
    vdu(&pv_select, sizeof pv_select);
    vdu(&pv_plot, sizeof pv_plot);
}

static void preview_release(void)
{
    if (!preview_ready) return;
    ag_fence();
    pv_buffer.bank = PREVIEW_BANK;
    pv_buffer.op = 2;
    vdu(&pv_buffer, 6);
    preview_ready = 0;
}
