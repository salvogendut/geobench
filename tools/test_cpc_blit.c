/* Run the CPC kernel's screen routines on 1984's Z80 and check every byte they
 * write against C models of the Mode-1 layout, then print their CPC timings
 * (each instruction rounded up to whole microseconds, as the Gate Array does).
 * Arguments: GBKERN.RAW, RASM -s symbols. Optional: -q prints only the timings.
 * Built and run by tools/test_cpc_blit.sh (#538). */
#include "z80.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int g_debug_enabled, cpc_frame_count;

static unsigned char ram[65536];
static FILE *symbols;
static unsigned long us;               /* microseconds of the last run() */
static unsigned seed = 538;

/* Fixed low-RAM cells (kernel/lowram.tsv); equates are not in the symbol file. */
enum { BM_SRC = 0x14A4, BM_X = 0x14A6, BM_Y, BM_W, BM_H, BM_KEEP = 0x14AD,
       CLIP_X = 0x1338, CLIP_Y, CLIP_W, CLIP_H,
       FB_X = 0x14B8, FB_Y, FB_W, FB_H, CUR_BG = 0x1291, SRC = 0x4000 };

static unsigned sym(const char *name)
{
    char line[256], label[128];
    unsigned value;
    rewind(symbols);
    while (fgets(line, sizeof line, symbols))
        if (sscanf(line, "%127s #%x", label, &value) == 2 && !strcmp(label, name))
            return value;
    fprintf(stderr, "Missing RASM label: %s\n", name);
    exit(1);
}
static unsigned rnd(void) { seed = seed * 1103515245u + 12345u; return seed >> 16; }
static unsigned char rd(void *ctx, unsigned short a) { (void)ctx; return ram[a]; }
static void wr(void *ctx, unsigned short a, unsigned char v) { (void)ctx; ram[a] = v; }
static unsigned char in(void *ctx, unsigned short port) { (void)ctx; (void)port; return 0xff; }
static void out(void *ctx, unsigned short port, unsigned char v)
{
    (void)ctx; (void)v;
    assert((port >> 8) == 0x7f);       /* only the Gate Array ROM/mode register */
}
static bool iff_in;                    /* interrupt state the routine is entered with */
static Z80 run_regs(const char *label, unsigned bc, unsigned de, unsigned hl)
{
    Z80 cpu;
    Z80Bus bus = { .mem_read = rd, .mem_write = wr, .io_read = in, .io_write = out };
    z80_init(&cpu);
    cpu.iff1 = cpu.iff2 = iff_in;
    cpu.sp = 0xbe00; ram[0xbe00] = ram[0xbe01] = 0;   /* return to 0 ends the run */
    cpu.pc = sym(label); cpu.bc = bc; cpu.de = de; cpu.hl = hl;
    us = 0;
    for (unsigned steps = 0; cpu.pc; steps++) {
        assert(steps < 4000000);
        us += (unsigned)(z80_step(&cpu, &bus) + 3) / 4;
    }
    return cpu;
}
static Z80 run(const char *label, unsigned de) { return run_regs(label, 0, de, 0); }
static unsigned addr(unsigned x, unsigned y)
{
    return 0xC000 + (y & 7) * 0x800 + (y >> 3) * 80 + x;
}
static void scramble(unsigned from, unsigned to)
{
    for (unsigned a = from; a < to; a++) ram[a] = rnd();
}
static void clip_all(void) { ram[CLIP_X] = 0; ram[CLIP_Y] = 0; ram[CLIP_W] = 80; ram[CLIP_H] = 200; }

static unsigned long blit(unsigned x, unsigned y, unsigned w, unsigned h, unsigned keep)
{
    static unsigned char want[0x4000];
    scramble(0xC000, 0x10000);
    scramble(SRC, SRC + w * h);
    memcpy(want, ram + 0xC000, sizeof want);
    for (unsigned r = 0; r < h; r++)
        for (unsigned c = 0; c < w; c++) {
            unsigned char m = ram[SRC + r * w + c], o = (m | m >> 4) & 15;
            unsigned char mask = o | o << 4, *s = &want[addr(x + c, y + r) - 0xC000];
            *s = (*s & (unsigned char)~mask & keep) | m;
        }
    ram[BM_SRC] = SRC & 255; ram[BM_SRC + 1] = SRC >> 8;
    ram[BM_X] = x; ram[BM_Y] = y; ram[BM_W] = w; ram[BM_H] = h; ram[BM_KEEP] = keep;
    run("BLIT_BITMAP", 0);
    assert(!memcmp(want, ram + 0xC000, sizeof want));
    assert(ram[BM_SRC] + 256u * ram[BM_SRC + 1] == SRC + w * h);
    return us;
}
static void blit_culled(void)
{
    static unsigned char before[0x4000];
    scramble(0xC000, 0x10000);
    memcpy(before, ram + 0xC000, sizeof before);
    ram[CLIP_X] = 40; ram[CLIP_Y] = 100; ram[CLIP_W] = 20; ram[CLIP_H] = 50;
    ram[BM_SRC] = SRC & 255; ram[BM_SRC + 1] = SRC >> 8;
    ram[BM_X] = 4; ram[BM_Y] = 10; ram[BM_W] = 8; ram[BM_H] = 32; ram[BM_KEEP] = 0;
    run("BLIT_BITMAP", 0);
    assert(!memcmp(before, ram + 0xC000, sizeof before));
    clip_all();
}
static unsigned long fill(unsigned x, unsigned y, unsigned w, unsigned h,
                          unsigned cx, unsigned cy, unsigned cw, unsigned ch)
{
    static unsigned char want[0x4000];
    unsigned char v = rnd();
    scramble(0xC000, 0x10000);
    memcpy(want, ram + 0xC000, sizeof want);
    unsigned x0 = x > cx ? x : cx, y0 = y > cy ? y : cy;
    unsigned x1 = x + w < cx + cw ? x + w : cx + cw, y1 = y + h < cy + ch ? y + h : cy + ch;
    for (unsigned r = y0; r < y1; r++)
        for (unsigned c = x0; c < x1; c++) want[addr(c, r) - 0xC000] = v;
    ram[CLIP_X] = cx; ram[CLIP_Y] = cy; ram[CLIP_W] = cw; ram[CLIP_H] = ch;
    ram[FB_X] = x; ram[FB_Y] = y; ram[FB_W] = w; ram[FB_H] = h; ram[sym("FB_VAL")] = v;
    iff_in = rnd() & 1;                /* the repaint-all loop fills with interrupts off */
    Z80 cpu = run("FILL_BLOCK", 0);
    assert(cpu.iff1 == iff_in && cpu.iff2 == iff_in && cpu.sp == 0xbe02);
    iff_in = false;
    assert(!memcmp(want, ram + 0xC000, sizeof want));
    clip_all();
    return us;
}
static unsigned long save_restore(unsigned x, unsigned y, unsigned w, unsigned h,
                                  unsigned long *restore_us)
{
    static unsigned char want[0x4000];
    unsigned sb = sym("SB_X"), buf = 0x4000;
    scramble(0xC000, 0x10000);
    scramble(buf, buf + w * h + 1);
    unsigned char guard = ram[buf + w * h];
    ram[sb] = x; ram[sb + 1] = y; ram[sb + 2] = w; ram[sb + 3] = h;
    ram[sb + 4] = buf & 255; ram[sb + 5] = buf >> 8;
    run("SAVE_BLOCK", 0);
    unsigned long save_us = us;
    for (unsigned r = 0; r < h; r++)
        for (unsigned c = 0; c < w; c++) assert(ram[buf + r * w + c] == ram[addr(x + c, y + r)]);
    assert(ram[buf + w * h] == guard);
    scramble(buf, buf + w * h);
    memcpy(want, ram + 0xC000, sizeof want);
    for (unsigned r = 0; r < h; r++)
        for (unsigned c = 0; c < w; c++) want[addr(x + c, y + r) - 0xC000] = ram[buf + r * w + c];
    run("RESTORE_BLOCK", 0);
    assert(!memcmp(want, ram + 0xC000, sizeof want));
    if (restore_us) *restore_us = us;
    return save_us;
}
/* Draw the pointer at a guest position, check the save-under and the composite,
   erase it and check the screen is back. Returns the draw time. */
static unsigned long pointer(unsigned px, unsigned py, unsigned long *erase_us)
{
    static unsigned char before[0x4000], want[0x4000];
    unsigned cx = sym("CURSOR_X");
    scramble(0x1500, 0x1700);          /* the loaded cursor sprite */
    scramble(0xC000, 0x10000);
    memcpy(before, ram + 0xC000, sizeof before);
    ram[sym("CUR_PAINTLOCK")] = 0; ram[sym("CUR_SUPP")] = 0;
    ram[cx] = px; ram[cx + 1] = px >> 8; ram[cx + 2] = py; ram[cx + 3] = py >> 8;
    run("CURSOR_DRAW", 0);
    unsigned long draw_us = us;
    unsigned xb = ram[sym("CUR_XBYTE")], line = ram[sym("CUR_LINE")], sub = ram[sym("CUR_SUB")];
    unsigned cols = ram[sym("CUR_DCOLS")], rows = ram[sym("CUR_DROWS")], skip = ram[sym("CUR_SKIP")];
    unsigned table = sym("CURSOR_ARROW_SPR") + 2 * sub;
    unsigned spr = ram[table] + 256u * ram[table + 1];
    assert(cols && rows && line + rows <= 200 && xb + cols <= 80);
    memcpy(want, before, sizeof want);
    for (unsigned r = 0; r < rows; r++)
        for (unsigned c = 0; c < cols; c++) {
            unsigned char bg = before[addr(xb + c, line + r) - 0xC000];
            assert(ram[CUR_BG + r * cols + c] == bg);
            unsigned s = spr + 2 * (r * (cols + skip) + c);
            want[addr(xb + c, line + r) - 0xC000] = (bg & ram[s]) | ram[s + 1];
        }
    assert(!memcmp(want, ram + 0xC000, sizeof want));
    run("CURSOR_ERASE", 0);
    assert(!memcmp(before, ram + 0xC000, sizeof before));
    if (erase_us) *erase_us = us;
    return draw_us;
}

/* draw_text with a random font: every covered pixel takes the pen (ink) or the
   paper, uncovered pixels keep the screen, exactly as the old per-pixel renderer. */
static unsigned long text(unsigned tx, unsigned ty, unsigned fw, unsigned fh, unsigned len,
                          unsigned pen, unsigned paper)
{
    static unsigned char want[0x4000];
    static const unsigned char solid[4] = { 0x00, 0xF0, 0x0F, 0xFF };
    unsigned font = 0x4010, str = 0x7000, px = tx * 4;
    unsigned char cov = (unsigned char)(0xFF << (8 - fw));
    scramble(0xC000, 0x10000);
    scramble(font, font + 96 * fh);
    for (unsigned i = 0; i < len; i++) ram[str + i] = 32 + rnd() % 96;
    ram[str + len] = 0;
    ram[sym("FONT_GLYPHS")] = font & 255; ram[sym("FONT_GLYPHS") + 1] = font >> 8;
    ram[sym("FONT_FIRST")] = 32; ram[sym("FONT_W")] = fw; ram[sym("FONT_H")] = fh;
    ram[sym("FONT_COVMASK")] = cov;
    run_regs("SET_TEXT_PENS", pen << 8 | paper, 0, 0);
    memcpy(want, ram + 0xC000, sizeof want);
    for (unsigned i = 0; i < len; i++, px += fw) {
        unsigned phase = px & 3, gp = font + (ram[str + i] - 32) * fh;
        for (unsigned r = 0; r < fh; r++) {
            unsigned P = (ram[gp + r] << 8) >> phase, C = (cov << 8) >> phase;
            unsigned a = addr(px >> 2, ty + r) - 0xC000;
            for (; C & 0xFFFF; a++, P <<= 4, C <<= 4) {
                unsigned pn = P >> 12 & 15, cn = C >> 12 & 15;
                unsigned char m = cn | cn << 4, ink = (pn & cn) | (pn & cn) << 4;
                want[a] = (want[a] & (unsigned char)~m) | (solid[pen] & ink)
                        | (solid[paper] & m & (unsigned char)~ink);
            }
        }
    }
    ram[sym("TC_X")] = tx; ram[sym("TC_Y")] = ty;
    run_regs("DRAW_TEXT", 0, 0, str);
    assert(!memcmp(want, ram + 0xC000, sizeof want));
    assert(ram[sym("TC_X")] == ((px >> 2) & 255));
    return us;
}

int main(int argc, char **argv)
{
    int quiet = argc == 4 && !strcmp(argv[3], "-q");
    assert(argc == 3 || quiet);
    FILE *f = fopen(argv[1], "rb");
    assert(f && fread(ram + 0x8000, 1, 0x4000, f) > 0 && feof(f));
    fclose(f);
    symbols = fopen(argv[2], "r");
    assert(symbols);
    clip_all();

    for (unsigned y = 0; y < 200; y++)
        for (unsigned x = 0; x < 80; x++) {
            Z80 cpu = run("SCR_ADDR", x << 8 | y);
            assert((cpu.h << 8 | cpu.l) == addr(x, y) && cpu.d == x && cpu.e == y);
        }
    unsigned long scr_us = us;

    for (int i = 0; i < 300; i++) {
        unsigned w = 1 + rnd() % 12, h = 1 + rnd() % 40;
        blit(rnd() % (81 - w), rnd() % (201 - h), w, h, rnd() & 1 ? 0xff : 0);
        unsigned fw = 1 + rnd() % 80, fh = 1 + rnd() % 200, cw = 1 + rnd() % 80, ch = 1 + rnd() % 200;
        fill(rnd() % (81 - fw), rnd() % (201 - fh), fw, fh,
             rnd() % (81 - cw), rnd() % (201 - ch), cw, ch);
        unsigned sw = 1 + rnd() % 60, sh = 1 + rnd() % 120;
        save_restore(rnd() % (81 - sw), rnd() % (201 - sh), sw, sh, 0);
        pointer(rnd() % 640, rnd() % 400, 0);
        unsigned tw = 4 + rnd() % 5, th = 6 + rnd() % 5, len = 1 + rnd() % 20;
        if (len * tw > 300) len = 300 / tw;
        text(rnd() % ((320 - len * tw) / 4 + 1), rnd() % (201 - th), tw, th, len,
             rnd() & 3, rnd() & 3);
    }
    blit_culled();
    /* Edges: the last byte column, the last line, a character-row boundary. */
    blit(72, 168, 8, 32, 0xff); blit(79, 199, 1, 1, 0); blit(0, 7, 8, 2, 0);
    save_restore(79, 199, 1, 1, 0); save_restore(0, 0, 80, 200, 0);
    pointer(639, 0, 0); pointer(0, 399, 0); pointer(638, 1, 0);
    if (!quiet) printf("Screen routines match the Mode-1 models.\n");

    unsigned long icon_t = blit(10, 60, 8, 32, 0xff), icon_o = blit(10, 60, 8, 32, 0);
    unsigned long body = fill(8, 40, 56, 120, 0, 0, 80, 200);
    unsigned long rs_small, rs_big;
    unsigned long sv_small = save_restore(30, 90, 3, 16, &rs_small);
    unsigned long sv_big = save_restore(8, 40, 56, 120, &rs_big);
    unsigned long erase, draw = pointer(321, 201, &erase);
    unsigned long label = text(10, 50, 6, 8, 20, 2, 1);
    printf("CPC microseconds: scr_addr %lu | 32x32 icon: desktop %lu, opaque %lu |"
           " fill 224x120 %lu | save/restore 12x16 %lu/%lu, 224x120 %lu/%lu |"
           " pointer draw %lu, erase %lu | 20-char label %lu\n",
           scr_us, icon_t, icon_o, body, sv_small, rs_small, sv_big, rs_big, draw, erase, label);
    fclose(symbols);
    return 0;
}
