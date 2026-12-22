/* pcw.h - HORIZON's PCW backend, included by main.c.
 *
 * The PCW has no palette to hide a plane behind, so each frame is drawn
 * over the last with XOR: just before line i of the new frame goes in, line
 * i of the old one goes again and takes itself out. Every line moves in
 * place, with no blank moment, at the price of a dark dot where two lines
 * cross. A GEOBENCH pixel is two of the screen's (pen 1, both bits); the
 * stars go in once a pass (the frame after a clear), and lines crossing them
 * leave them as they were.
 *
 * The framebuffer is blocks 4 and 5, seen through slot 3 one block at a
 * time: cell row r of eight lines at #C000 + (r & 15) * 1024 in block
 * 4 + r / 16, a byte column every 8 bytes, a line every byte.
 *
 * Time: the ASIC counts the 300 Hz ticks, up to 15, until port #F4 is read.
 * The kernel's scheduler takes each tick as an interrupt and reads #F4, but
 * it never preempts the task a saver runs in, so a frame is drawn with the
 * interrupts off: project() and every line read #F4 (t300) long before it
 * fills, and the poll between frames is allowed a fixed few ticks. */

#define NSEGS 200
#define HZ_STARS_ONCE              /* stars go in after a clear only */
static u8 segs[2][NSEGS * 6];      /* x0 (2 bytes), y0, x1 (2), y1 */
static u8 *old_at, *new_at;
static u8 old_left, new_left, new_over, redo;
static u8 nseg[2];

/* --- the line, XOR ------------------------------------------------------ *
 * pl_seg(e): the segment at e = {x0 (2 bytes), y0, x1 (2), y1}, drawn top
 * down. One over 255 pixels across goes in two halves (the second from
 * beside the middle). Steep and middling lines go a pixel at a time; a flat
 * one (5 across for each down, or more) a row at a time, with the row's run
 * worked out from the error term (q or q + 1 pixels after the first row)
 * and XORed in a byte at a time. The pixels are the same either way: the
 * plain Bresenham's. dx and dy go into the loops' own instructions. */
static u8 pf_r;                    /* flat: pixels left, less one */
static void pl_seg(const u8 *e) __naked
{
    (void)e;
__asm
    in   a,(#0xF4)              ; the 300 Hz ticks so far
    and  #0x0F
    jr   z,ps_nt
    ex   de,hl
    ld   hl,(_t300)
    add  a,l
    ld   l,a
    jr   nc,.+3
    inc  h
    ld   (_t300),hl
    ex   de,hl
ps_nt:
    ld   e,(hl)
    inc  hl
    ld   d,(hl)
    inc  hl
    ld   b,(hl)
    inc  hl
    ld   a,(hl)
    inc  hl
    ld   c,(hl)
    inc  hl
    ld   l,(hl)
    ld   h,c
    ld   c,l
    ld   l,a                    ; DE = x0, B = y0, HL = x1, C = y1
    push hl
    or   a
    sbc  hl,de
    jr   nc,ps_p
    xor  a
    sub  l
    ld   l,a
    sbc  a,a
    sub  h
    ld   h,a
ps_p:
    ld   a,h                    ; over 255 across?
    or   a
    pop  hl
    jr   z,pl_core
    push hl                     ; x1
    push bc                     ; y1
    or   a
    sbc  hl,de
    sbc  a,a
    or   #1                     ; the step across: 1 or -1
    add  hl,de
    push af
    add  hl,de
    srl  h
    rr   l
    push hl                     ; xm = (x0 + x1) / 2
    ld   a,b
    add  a,c
    rra
    ld   c,a                    ; ym = (y0 + y1) / 2
    push bc
    call pl_core
    pop  bc
    ld   b,c
    pop  de
    pop  af
    ld   l,a
    add  a,a
    sbc  a,a
    ld   h,a
    add  hl,de
    ex   de,hl                  ; from xm + step, ym
    pop  hl
    ld   c,l
    pop  hl                     ; to x1, y1
; DE = x0, B = y0, HL = x1, C = y1, under 256 across
pl_core:
    ld   a,c
    sub  b
    jr   nc,pc_dn
    neg                         ; upwards: from the other end
    ex   de,hl
    ld   b,c
pc_dn:
    ld   c,a                    ; C = dy
    or   a
    sbc  hl,de
    ld   a,l
    bit  7,h
    jr   z,pc_r
    neg
pc_r:
    ld   l,a
    push hl                     ; H = #FF leftwards, L = dx
    ld   a,b                    ; the block for y0
    rla
    ld   a,#0x84
    adc  a,#0
    out  (#0xF3),a
    ld   a,e
    and  #3
    push af                     ; x0 & 3
    ld   a,e
    and  #0xFC
    ld   l,a
    ld   h,d
    add  hl,hl                  ; x0 / 4 * 8
    ld   a,b
    and  #0x78
    rrca
    add  a,#0xC0
    add  a,h
    ld   h,a                    ; + #C000 + (y0 / 8 & 15) * 1024
    ld   a,b
    and  #7
    or   l
    ld   l,a                    ; + y0 & 7
    pop  af
    pop  de                     ; D = direction, E = dx
    ld   b,a                    ; B = x0 & 3
    ld   a,c
    or   a
    jp   z,pc_flat              ; level
    ld   a,e
    cp   c
    jr   c,pc_steep
    ld   a,c
    cp   #52
    jr   nc,pc_wide
    add  a,a
    add  a,a
    add  a,c
    dec  a
    cp   e
    jp   c,pc_flat              ; 5 dy <= dx
pc_wide:
    call pc_mask
    ld   b,a                    ; the pixel, for now
    ld   a,e
    srl  a
    .db  0x08                   ; ex af,af: the error, dx / 2
    ld   a,c
    bit  0,d
    jr   nz,pc_wl
    ld   (pwr_dy+1),a
    ld   a,e
    ld   (pwr_dx+1),a
    ld   c,b
    ld   b,e
    inc  b                      ; dx + 1 pixels (0: 256)
    jp   pwr
pc_wl:
    ld   (pwl_dy+1),a
    ld   a,e
    ld   (pwl_dx+1),a
    ld   c,b
    ld   b,e
    inc  b
    jp   pwl
pc_steep:
    call pc_mask
    ld   b,a
    ld   a,c
    srl  a
    .db  0x08                   ; the error, dy / 2
    ld   a,e
    bit  0,d
    jr   nz,pc_sl
    ld   (psr_dx+1),a
    ld   a,c
    ld   (psr_dy+1),a
    ld   a,b
    ld   b,c
    inc  b                      ; dy + 1 pixels
    ld   c,a
    jp   psr
pc_sl:
    ld   (psl_dx+1),a
    ld   a,c
    ld   (psl_dy+1),a
    ld   a,b
    ld   b,c
    inc  b
    ld   c,a
    jp   psl

; A = the pixel for x0 & 3 (B), #C0 >> 2 (x0 & 3)
pc_mask:
    ld   a,#0xC0
    bit  1,b
    jr   z,pm_1
    ld   a,#0x0C
pm_1:
    bit  0,b
    ret  z
    rrca
    rrca
    ret

; --- a pixel at a time: HL the byte, C the pixel, B the count, the error in the other A
pwr:                            ; wide, rightwards
    ld   a,(hl)
    xor  c
    ld   (hl),a
    rrc  c
    rrc  c
    jr   c,pwr_xb
pwr_e:
    .db  0x08
pwr_dy:
    sub  #0
    jr   c,pwr_y
    .db  0x08
    djnz pwr
    ret
pwr_xb:
    ld   a,l
    add  a,#8
    ld   l,a
    jr   nc,pwr_e
    inc  h
    jr   pwr_e
pwr_y:
pwr_dx:
    add  a,#0
    .db  0x08
    inc  hl
    ld   a,l
    and  #7
    call z,ycross
    djnz pwr
    ret

pwl:                            ; wide, leftwards
    ld   a,(hl)
    xor  c
    ld   (hl),a
    rlc  c
    rlc  c
    jr   c,pwl_xb
pwl_e:
    .db  0x08
pwl_dy:
    sub  #0
    jr   c,pwl_y
    .db  0x08
    djnz pwl
    ret
pwl_xb:
    ld   a,l
    sub  #8
    ld   l,a
    jr   nc,pwl_e
    dec  h
    jr   pwl_e
pwl_y:
pwl_dx:
    add  a,#0
    .db  0x08
    inc  hl
    ld   a,l
    and  #7
    call z,ycross
    djnz pwl
    ret

psr:                            ; steep, rightwards
    ld   a,(hl)
    xor  c
    ld   (hl),a
    inc  hl
    ld   a,l
    and  #7
    call z,ycross
    .db  0x08
psr_dx:
    sub  #0
    jr   c,psr_x
    .db  0x08
    djnz psr
    ret
psr_x:
psr_dy:
    add  a,#0
    .db  0x08
    rrc  c
    rrc  c
    jr   nc,psr_n
    ld   a,l
    add  a,#8
    ld   l,a
    jr   nc,psr_n
    inc  h
psr_n:
    djnz psr
    ret

psl:                            ; steep, leftwards
    ld   a,(hl)
    xor  c
    ld   (hl),a
    inc  hl
    ld   a,l
    and  #7
    call z,ycross
    .db  0x08
psl_dx:
    sub  #0
    jr   c,psl_x
    .db  0x08
    djnz psl
    ret
psl_x:
psl_dy:
    add  a,#0
    .db  0x08
    rlc  c
    rlc  c
    jr   nc,psl_n
    ld   a,l
    sub  #8
    ld   l,a
    jr   nc,psl_n
    dec  h
psl_n:
    djnz psl
    ret

; down a line, when HL has just gone from the last line of a cell row into the
; next byte column: the next cell row, 1024 - 8 on, past #FFFF into block 5
ycross:
    ld   de,#0x03F8
    add  hl,de
    ret  nc
    ld   a,h
    or   #0xC0
    ld   h,a
    ld   a,#0x85
    out  (#0xF3),a
    ret

; --- a row at a time: HL the byte, C the start pixel (counted from the start side
; of the line), IYH its mask to the far side of the byte, IYL the rows before the
; last, the error in the other A, pf_r the pixels left less one
pc_flat:
    ld   a,e
    ld   (_pf_r),a
    srl  a
    .db  0x08                   ; the error, dx / 2
    ld   a,c
    .db  0xFD,0x6F               ; ld iyl,a
    ld   (pfr_dy1+1),a
    ld   (pfr_dy2+1),a
    ld   a,e
    ld   (pfr_dx1+1),a
    ld   (pfr_dx2+1),a
    ld   a,c                    ; q = dx / dy and q dy, for the rows between
    or   a
    jr   z,pf_q
    push hl
    ld   h,e
    xor  a
    ld   l,#8
pf_dv:
    sla  h
    rla
    cp   c
    jr   c,pf_dv1
    sub  c
    inc  h
pf_dv1:
    dec  l
    jr   nz,pf_dv
    ld   l,a                    ; L = dx mod dy
    ld   a,e
    sub  l
    ld   (pfr_qd+1),a
    ld   a,h
    ld   (pfr_q1+1),a
    dec  a
    ld   (pfr_q0+1),a
    pop  hl
pf_q:
    ld   a,b                    ; the start pixel, and the span drawer
    bit  0,d
    jr   nz,pf_lt
    ld   de,#pfs_r
    ld   (pfr_call+1),de
    ld   (pfr_call2+1),de
    ld   de,#ftab_r
    jr   pf_go
pf_lt:
    ld   de,#pfs_l
    ld   (pfr_call+1),de
    ld   (pfr_call2+1),de
    cpl
    and  #3                     ; leftwards, counted from the right
    ld   de,#ftab_l
pf_go:
    ld   c,a
    add  a,e
    ld   e,a
    jr   nc,.+3
    inc  d
    ld   a,(de)
    .db  0xFD,0x67               ; ld iyh,a
    .db  0xFD,0x7D               ; ld a,iyl
    or   a
    jr   z,pfr_last
    .db  0x08                   ; the first row: count its run
    ld   d,#0xFF
pfr_c:
    inc  d
pfr_dy1:
    sub  #0
    jr   nc,pfr_c
pfr_dx1:
    add  a,#0
    .db  0x08
    jr   pfr_go
pfr_mid:
    .db  0x08                   ; a row between: q or q + 1
pfr_qd:
    sub  #0
    jr   c,pfr_lo
pfr_dy2:
    sub  #0
pfr_q1:
    ld   d,#0
    jr   pfr_m2
pfr_lo:
pfr_q0:
    ld   d,#0
pfr_m2:
pfr_dx2:
    add  a,#0
    .db  0x08
pfr_go:
    ld   a,(_pf_r)
    sub  d
    dec  a
    ld   (_pf_r),a
pfr_call:
    call pfs_r
    inc  hl
    ld   a,l
    and  #7
    call z,ycross
    .db  0xFD,0x2D               ; dec iyl
    jr   nz,pfr_mid
pfr_last:
    ld   a,(_pf_r)
    ld   d,a
pfr_call2:
    jp   pfs_r

; a run of D + 1 pixels from C: the first byte from C to its far side, whole
; bytes, then the bytes past the end of the run in the last one back out
pfs_r:
    ld   a,c
    scf
    adc  a,d
    ld   e,a
    rra
    srl  a
    ld   b,a
    ld   a,e
    and  #3
    ld   c,a
    .db  0xFD,0x7C               ; ld a,iyh
    xor  (hl)
    ld   (hl),a
    inc  b
    jr   pfr_n
pfr_f:
    ld   a,l
    add  a,#8
    ld   l,a
    jr   nc,.+3
    inc  h
    ld   a,(hl)
    cpl
    ld   (hl),a
pfr_n:
    djnz pfr_f
    ld   a,c
    ld   de,#ftab_r
    add  a,e
    ld   e,a
    jr   nc,.+3
    inc  d
    ld   a,(de)
    .db  0xFD,0x67               ; ld iyh,a
    xor  (hl)
    ld   (hl),a
    ret
pfs_l:
    ld   a,c
    scf
    adc  a,d
    ld   e,a
    rra
    srl  a
    ld   b,a
    ld   a,e
    and  #3
    ld   c,a
    .db  0xFD,0x7C               ; ld a,iyh
    xor  (hl)
    ld   (hl),a
    inc  b
    jr   pfl_n
pfl_f:
    ld   a,l
    sub  #8
    ld   l,a
    jr   nc,.+3
    dec  h
    ld   a,(hl)
    cpl
    ld   (hl),a
pfl_n:
    djnz pfl_f
    ld   a,c
    ld   de,#ftab_l
    add  a,e
    ld   e,a
    jr   nc,.+3
    inc  d
    ld   a,(de)
    .db  0xFD,0x67               ; ld iyh,a
    xor  (hl)
    ld   (hl),a
    ret
ftab_r:
    .db  0xFF,0x3F,0x0F,0x03,0x00
ftab_l:
    .db  0xFF,0xFC,0xF0,0xC0,0x00
__endasm;
}

/* --- keys ---------------------------------------------------------------- *
 * The kernel sees a key only when it is down as it polls, between frames; a
 * tap inside a frame (a third of a second, or more) would go by. So the
 * keyboard matrix (block 3, #FFF0 in slot 3) and the joystick (AY register
 * 14) are read every few lines too, against how they were as the frame
 * began, and anything new pressed ends the saver at the next frame. */
static u8 kb_base[12], key_hit, kc_n;
static void kb_snap(void) __naked
{
__asm
    ld   a,#0x83
    out  (#0xF3),a
    ld   hl,#0xFFF0
    ld   de,#_kb_base
    ld   bc,#11
    ldir
    ld   a,#14
    out  (#0xAA),a
    in   a,(#0xA9)
    cpl
    ld   (de),a
    ret
__endasm;
}
static void kb_check(void) __naked
{
__asm
    ld   a,#0x83
    out  (#0xF3),a
    ld   hl,#0xFFF0
    ld   de,#_kb_base
    ld   b,#11
kc_l:
    ld   a,(de)
    cpl
    and  (hl)
    jr   nz,kc_hit
    inc  hl
    inc  de
    djnz kc_l
    ld   a,#14
    out  (#0xAA),a
    in   a,(#0xA9)
    cpl
    ld   b,a
    ld   a,(de)
    cpl
    and  b
    and  #0x7C                  ; up, down, left, right, fire
    ret  z
kc_hit:
    ld   a,#1
    ld   (_key_hit),a
    ret
__endasm;
}
#define HZ_KEYHIT key_hit

/* a segment on screen, from cl_*: the old frame's line in its place goes,
 * this one goes in and into the list */
static u8 sg_tmp[6];
static void hz_draw(void)
{
    u8 *e = new_left ? new_at : sg_tmp;
    if (!(++kc_n & 3)) kb_check();
    if (old_left) { pl_seg(old_at); old_at += 6; old_left--; }
    *(u16 *)e = (u16)cl_x0; e[2] = (u8)cl_y0;
    *(u16 *)(e + 3) = (u16)cl_x1; e[5] = (u8)cl_y1;
    pl_seg(e);
    if (new_left) { new_at += 6; new_left--; }
    else new_over = 1;
}

/* a star: one pixel, XORed in once a pass */
static void star_plot(int x, unsigned char y)
{
    *(u16 *)sg_tmp = (u16)x; sg_tmp[2] = y;
    *(u16 *)(sg_tmp + 3) = (u16)x; sg_tmp[5] = y;
    pl_seg(sg_tmp);
}

static void restore_palette(void) { }

/* --- time ---------------------------------------------------------------- */
static u16 t0;
static u16 ticks(void)
{
    __asm
    in   a,(#0xF4)
    and  #0x0F
    ld   hl,(_t300)
    add  a,l
    ld   l,a
    jr   nc,.+3
    inc  h
    ld   (_t300),hl
    __endasm;
    return (u16)(t300 - t0) / 6;
}
static void ticks_reset(void)
{
    ticks();
    t0 = t300;
}

/* --- frames -------------------------------------------------------------- */
static void build_video(void) { }
static void plane_reset(void)               /* the screen was cleared */
{
    nseg[0] = nseg[1] = 0;
    redo = 1;                                /* stars in, at the next frame */
}
static u8 irq_on;
static void irq_off(void) __naked
{
__asm
    ld   a,i                    ; P/V = IFF2
    di
    ld   a,#0
    jp   po,io_was
    inc  a
io_was:
    ld   (_irq_on),a
    ret
__endasm;
}
static void irq_back(void) __naked
{
__asm
    in   a,(#0xF4)
    and  #0x0F
    ld   hl,(_t300)
    add  a,#3                   ; the poll between frames, about 10 ms
    add  a,l
    ld   l,a
    jr   nc,.+3
    inc  h
    ld   (_t300),hl
    ld   a,(_irq_on)
    or   a
    ret  z
    ei
    ret
__endasm;
}
static void plane_begin(void)
{
    irq_off();
    kb_snap();
    if (redo) {                              /* a list ran out: start clean */
        gb_fill(0, 0, GB_COLS, GB_LINES, 2);
        nseg[0] = nseg[1] = 0;
        stars_draw();
        redo = 0;
    }
    old_at = segs[cur ^ 1];
    old_left = nseg[cur ^ 1];
    new_at = segs[cur];
    new_left = NSEGS;
    new_over = 0;
}
#define text_begin()
static void plane_end(void)
{
    while (old_left) { pl_seg(old_at); old_at += 6; old_left--; }
    nseg[cur] = (u8)(NSEGS - new_left);
    redo = new_over;
    irq_back();
}
