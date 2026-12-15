/* Tidy Icons for shortcuts (#528), as on the Agon (#526). Each shortcut joins
   the side of the screen it is on, DRIVE_STEP apart: under the drives on the
   left, under Clock and above Trash on the right. These screens hold only a few
   rows, so when a side's outer column is full it goes on in a second column
   TIDY_PITCH further in, on the same rows. When a side is full the rest go to
   the other one. Every target has room for at least seven (a CPC with three
   drives), and there are only LINK_COUNT (6).

   Shortcuts near the screen's edge go first, then the ones further in, each
   in top-to-bottom order. So tidying a tidy desktop leaves it as it is.

   Needs links[], LINK_COUNT, IC_W, IC_RCOL, IC_BOTY, YMAX, DRIVE_TOP,
   DRIVE_STEP, CLOCK_Y and GB_COLS. */
#include <stddef.h>

#define TIDY_PITCH 13         /* an 8-character label is 12 columns wide */
#define TIDY_ROWS(top, last) (((last) - (top)) / DRIVE_STEP + 1)

/* Per side: outer x, inner x, top row's y, outer rows, inner rows. Row 0 of
   the outer column is the first drive's or Clock's. */
const unsigned char tidy_g[2][5] = {
    { 0, TIDY_PITCH, DRIVE_TOP,
      TIDY_ROWS(DRIVE_TOP, YMAX), TIDY_ROWS(DRIVE_TOP, YMAX) },
    { IC_RCOL, IC_RCOL - TIDY_PITCH, CLOCK_Y,
      TIDY_ROWS(CLOCK_Y, IC_BOTY - DRIVE_STEP), TIDY_ROWS(CLOCK_Y, YMAX) }
};
/* An icon whose x is at least [0] is on the right (its middle is). On the right
   it is in from the edge below [1], on the left from [2]. */
const unsigned char tidy_cut[3] = {
    GB_COLS / 2 - IC_W / 2, IC_RCOL - TIDY_PITCH + 1, TIDY_PITCH
};
unsigned char tidy_r[2];                 /* per side: next row, outer then inner */
unsigned char tidy_kb[2 * LINK_COUNT];   /* per shortcut: start y (0xFF if none),
                                            then 1 = right side | 2 = in from the edge */

/* Hand-written: SDCC's C for this took 400 bytes. The asm relies on these. */
typedef char tidy_asm_layout[(sizeof(gb_link) == 55 && offsetof(gb_link, name) == 4 &&
                              LINK_COUNT == 6 && DRIVE_STEP == 46) ? 1 : -1];

/* drives (A): how many drive icons head the left column. Shortcuts at the edge
   go first, then the rest; each pass scans y from 0 to 254 and places every
   shortcut that started there, the first one first on a tie. */
void tidy_links(unsigned char drives) __naked
{
    (void)drives;
__asm
    ld   hl, #_tidy_r
    ld   (hl), a              ; left: the row below the drives
    inc  hl
    ld   (hl), #1             ; right: the row below Clock
    ld   hl, #_links
    ld   de, #_tidy_kb
    ld   b, #6
09700$:                       ; start y and flags of each shortcut
    ld   c, (hl)              ; x
    inc  hl
    ld   a, (hl)              ; y
    inc  hl
    inc  hl
    inc  hl
    inc  (hl)                 ; name[0] == 0: no shortcut here
    dec  (hl)
    jr   nz, 09701$
    ld   a, #0xFF             ; no row matches it
09701$:
    ld   (de), a
    inc  de
    push hl
    ld   hl, #_tidy_cut
    ld   a, c
    cp   (hl)
    jr   c, 09702$            ; left half
    inc  hl
    cp   (hl)
    ld   a, #3                ; right, in from the edge
    jr   c, 09703$
    ld   a, #1                ; right edge
    jr   09703$
09702$:
    inc  hl
    inc  hl
    cp   (hl)
    ld   a, #0                ; left edge
    jr   c, 09703$
    ld   a, #2                ; left, in from the edge
09703$:
    ld   (de), a
    inc  de
    pop  hl                   ; at name[0]: on to the next shortcut
    ld   a, #55-4
    add  a, l
    ld   l, a
    jr   nc, 09704$
    inc  h
09704$:
    djnz 09700$

    ld   c, #0                ; pass: 0 at the edge, 2 in from it
09710$:
    ld   b, #0                ; y
09711$:
    ld   hl, #_tidy_kb
    ld   de, #_links
09712$:
    ld   a, (hl)
    inc  hl
    cp   b
    jr   nz, 09713$
    ld   a, (hl)
    xor  c
    and  #2
    jr   nz, 09713$           ; the other pass
    ld   a, (hl)
    and  #1                   ; side
    push bc
    push de
    push hl
    call 09720$
    pop  hl
    pop  de
    pop  bc
09713$:
    inc  hl
    ld   a, #55
    add  a, e
    ld   e, a
    jr   nc, 09714$
    inc  d
09714$:
    ld   a, l
    cp   #<(_tidy_kb + 12)
    jr   nz, 09712$
    inc  b
    ld   a, b
    inc  a
    jr   nz, 09711$           ; up to y = 254
    inc  c
    inc  c
    bit  2, c
    jr   z, 09710$
    ret

09720$:                       ; put DE on side A, or on the other when full
    push af
    call 09730$
    pop  bc                   ; B = side
    ret  nz
    ld   a, b
    xor  #1
09730$:                       ; put DE on side A; Z when that side is full
    ld   c, a
    ld   b, #0
    ld   hl, #_tidy_r
    add  hl, bc
    ld   a, (hl)              ; next row on this side
    inc  (hl)
    ld   hl, #_tidy_g
    add  hl, bc
    sla  c
    sla  c
    add  hl, bc               ; tidy_g[side]
    ld   c, (hl)              ; outer x
    inc  hl
    ld   b, (hl)              ; inner x
    inc  hl
    push hl                   ; y of the top row
    inc  hl
    cp   (hl)
    jr   c, 09731$            ; in the outer column
    sub  (hl)
    inc  hl
    cp   (hl)
    pop  hl
    jr   nc, 09733$           ; inner column full too
    ld   c, b
    jr   09732$
09731$:
    pop  hl
09732$:                       ; A = row, C = x
    ld   b, a
    ld   a, (hl)
    inc  b
    jr   09735$
09734$:
    add  a, #46               ; DRIVE_STEP
09735$:
    djnz 09734$
    ex   de, hl
    ld   (hl), c
    inc  hl
    ld   (hl), a              ; y is never 0, so NZ
    or   a
    ret
09733$:
    xor  a
    ret
__endasm;
}
