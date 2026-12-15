/* Tidy Icons' shortcut columns (#528), built once per target geometry:
   -DGB_COLS=80 -DGB_LINES=200 (CPC), 128/212 (MSX2) or 90/248 (PCW).
   tools/test_desktop_tidy.py compiles it with SDCC and runs tidy_probe as Z80
   code under ucsim, so the desktop's own compiler output is what gets tested.
   The expected places come from a separate model of the rule. Every layout is
   also checked for bounds and overlaps against the drives, Clock and Trash. */
#define gb_copybuf ((char *)0x2200)
#include "gblinks.h"

/* As in apps/desktop/main.c and shortcuts.h. */
#define IC_W       8
#define BOX_H      44
#define LINK_W     12
#define YMIN       9
#define YMAX       (GB_LINES - BOX_H)
#define IC_RCOL    (GB_COLS - 14)
#define IC_BOTY    (GB_LINES - 50)
#define CLOCK_Y    35
#define DRIVE_TOP  20
#define DRIVE_STEP 46
static gb_link links[LINK_COUNT];
#include "../apps/desktop/tidy.h"

static const unsigned char start[3][LINK_COUNT][2] = {
    { {10,100}, {60,30}, {30,40}, {50,140}, {2,60}, {40,150} },  /* both sides */
    { {64,80},  {7,99},  {0,80},  {64,80},  {68,9}, {5,156} },   /* ties, a gap */
    { {0,150},  {5,9},   {10,100}, {2,60},  {8,120}, {0,30} },   /* all left */
};

#if GB_LINES == 200 /* CPC */
static const unsigned char want[3][3][LINK_COUNT][2] = {
    { /* SIX */ {{0,112},{66,81},{13,20},{53,35},{0,66},{53,81}},
      {{13,20},{66,81},{13,66},{53,35},{0,112},{53,81}},
      {{13,66},{66,81},{13,112},{53,35},{13,20},{53,81}} },
    { /* TIES */ {{53,35},{0,0},{0,66},{53,81},{66,81},{0,112}},
      {{53,35},{0,0},{0,112},{53,81},{66,81},{13,20}},
      {{53,35},{0,0},{13,20},{53,81},{66,81},{13,66}} },
    { /* LEFT */ {{66,81},{0,66},{13,66},{13,20},{13,112},{0,112}},
      {{53,35},{0,112},{13,112},{13,66},{66,81},{13,20}},
      {{53,81},{13,20},{66,81},{13,112},{53,35},{13,66}} },
};
#elif GB_LINES == 212 /* MSX2 */
static const unsigned char want[3][3][LINK_COUNT][2] = {
    { /* SIX */ {{0,112},{114,81},{0,158},{13,20},{0,66},{13,66}},
      {{0,158},{114,81},{13,20},{13,66},{0,112},{13,112}},
      {{13,20},{114,81},{13,66},{13,112},{0,158},{13,158}} },
    { /* TIES */ {{101,35},{0,0},{0,66},{101,81},{114,81},{0,112}},
      {{101,35},{0,0},{0,112},{101,81},{114,81},{0,158}},
      {{101,35},{0,0},{0,158},{101,81},{114,81},{13,20}} },
    { /* LEFT */ {{13,112},{0,66},{13,20},{0,158},{13,66},{0,112}},
      {{13,158},{0,112},{13,66},{13,20},{13,112},{0,158}},
      {{114,81},{0,158},{13,112},{13,66},{13,158},{13,20}} },
};
#elif GB_LINES == 248 /* PCW */
static const unsigned char want[3][3][LINK_COUNT][2] = {
    { /* SIX */ {{0,112},{76,81},{0,158},{76,127},{0,66},{0,204}},
      {{0,158},{76,81},{0,204},{76,127},{0,112},{13,20}},
      {{0,204},{76,81},{13,20},{76,127},{0,158},{13,66}} },
    { /* TIES */ {{76,127},{0,0},{0,66},{63,35},{76,81},{0,112}},
      {{76,127},{0,0},{0,112},{63,35},{76,81},{0,158}},
      {{76,127},{0,0},{0,158},{63,35},{76,81},{0,204}} },
    { /* LEFT */ {{13,66},{0,66},{0,204},{0,158},{13,20},{0,112}},
      {{13,112},{0,112},{13,20},{0,204},{13,66},{0,158}},
      {{13,158},{0,158},{13,66},{13,20},{13,112},{0,204}} },
};
#else
#error "build with the CPC, MSX2 or PCW GB_COLS/GB_LINES"
#endif

static unsigned char overlap(unsigned char ax, unsigned char ay,
                             unsigned char bx, unsigned char by)
{
    return ax < bx + LINK_W && bx < ax + LINK_W && ay < by + BOX_H && by < ay + BOX_H;
}

/* Shortcuts may not cover each other or a built-in icon at its start place. */
static unsigned char bad_layout(unsigned char drives)
{
    unsigned char i, j, k;
    for (i = 0; i < LINK_COUNT; ++i) {
        const gb_link *s = &links[i];
        if (!s->name[0]) continue;
        if (s->x > GB_COLS - LINK_W || s->y < YMIN || s->y > YMAX) return 1;
        for (k = 0; k < drives; ++k)
            if (overlap(s->x, s->y, 0, DRIVE_TOP + k * DRIVE_STEP)) return 1;
        if (overlap(s->x, s->y, IC_RCOL, CLOCK_Y) || overlap(s->x, s->y, IC_RCOL, (unsigned char)IC_BOTY))
            return 1;
        for (j = 0; j < i; ++j)
            if (links[j].name[0] && overlap(s->x, s->y, links[j].x, links[j].y)) return 1;
    }
    return 0;
}

/* 0 when every layout comes out right, else 0x80 | layout << 4 | drives << 2 |
   what failed (0 a place, 1 bounds or overlap, 2 a second tidy moved it), or
   0x7F when seven places were not enough. */
unsigned char tidy_probe(void)
{
    unsigned char t, d, i, n;
    const unsigned char *w;
    for (t = 0; t < 3; ++t)
        for (d = 1; d <= 3; ++d)
            for (n = 0; n < 2; ++n) {      /* tidying a tidy desktop changes nothing */
                if (!n)
                    for (i = 0; i < LINK_COUNT; ++i) {
                        links[i].name[0] = (t == 1 && i == 1) ? 0 : 'A';
                        links[i].x = start[t][i][0];
                        links[i].y = start[t][i][1];
                    }
                tidy_links(d);
                for (i = 0; i < LINK_COUNT; ++i) {
                    w = links[i].name[0] ? want[t][d-1][i] : start[t][i];
                    if (links[i].x != w[0] || links[i].y != w[1])
                        return (unsigned char)(0x80 | t << 4 | d << 2 | n << 1);
                }
                if (bad_layout(d)) return (unsigned char)(0x80 | t << 4 | d << 2 | 1);
            }
    for (i = 0; i < LINK_COUNT; ++i) { links[i].name[0] = 'A'; links[i].x = 0; links[i].y = (unsigned char)YMAX; }
    tidy_links(3);
    return bad_layout(3) ? 0x7F : 0;
}
