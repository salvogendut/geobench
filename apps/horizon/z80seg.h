/* z80seg.h - HORIZON's segment path on the Z80 machines (CPC, MSX2, PCW).
 *
 * seg() and clip_go() as in scene.h, in assembly: most segments are either
 * wholly on screen or wholly off it, and the C spent more time getting there
 * than drawing. A segment that survives goes to hz_draw, which each machine
 * provides: it draws (cl_x0, cl_y0)-(cl_x1, cl_y1), already on screen.
 * main.c defines HZ_ASM_SEG before scene.h and includes this after
 * z80math.h. */

static void hz_draw(void);

/* everything scene.h draws directly (the text) */
static void out_seg(int x0, int y0, int x1, int y1)
{
    cl_x0 = x0; cl_y0 = y0; cl_x1 = x1; cl_y1 = y1;
    hz_draw();
}

/* Cohen-Sutherland on cl_*, as clip_go in scene.h */
static void clip_go(void) __naked
{
__asm
    ld   a,#8
    ld   (cg_n),a
cg_loop:
    ld   hl,(_cl_x0)
    ld   de,(_cl_y0)
    call cg_code
    ld   b,a
    push bc
    ld   hl,(_cl_x1)
    ld   de,(_cl_y1)
    call cg_code
    pop  bc
    ld   c,a                    ; B = code of end 0, C = code of end 1
    or   b
    jp   z,_hz_draw
    ld   a,b
    and  c
    ret  nz
    ld   a,b
    or   a
    jr   nz,cg_e0
    ld   hl,(_cl_x0)            ; end 0 is inside: swap the ends
    ld   de,(_cl_x1)
    ld   (_cl_x0),de
    ld   (_cl_x1),hl
    ld   hl,(_cl_y0)
    ld   de,(_cl_y1)
    ld   (_cl_y0),de
    ld   (_cl_y1),hl
    ld   b,c
cg_e0:
    ld   a,b
    and  #3
    jr   z,cg_y
    ld   hl,#0                  ; to x = 0 or SCR_W - 1
    bit  0,b
    jr   nz,cg_x1
    ld   hl,#SCR_W - 1
cg_x1:
    push hl
    ld   de,(_cl_x0)
    or   a
    sbc  hl,de
    push hl                     ; t - x0
    ld   hl,(_cl_x1)
    or   a
    sbc  hl,de
    ld   (_md_c),hl             ; x1 - x0
    ld   hl,(_cl_y1)
    ld   de,(_cl_y0)
    or   a
    sbc  hl,de                  ; y1 - y0
    pop  de
    call _muldiv_core
    ld   hl,(_cl_y0)
    add  hl,de
    ld   (_cl_y0),hl
    pop  hl
    ld   (_cl_x0),hl
    jr   cg_next
cg_y:
    ld   hl,#0                  ; to y = 0 or SCR_H - 1
    bit  2,b
    jr   nz,cg_y1
    ld   hl,#SCR_H - 1
cg_y1:
    push hl
    ld   de,(_cl_y0)
    or   a
    sbc  hl,de
    push hl                     ; t - y0
    ld   hl,(_cl_y1)
    or   a
    sbc  hl,de
    ld   (_md_c),hl             ; y1 - y0
    ld   hl,(_cl_x1)
    ld   de,(_cl_x0)
    or   a
    sbc  hl,de                  ; x1 - x0
    pop  de
    call _muldiv_core
    ld   hl,(_cl_x0)
    add  hl,de
    ld   (_cl_x0),hl
    pop  hl
    ld   (_cl_y0),hl
cg_next:
    ld   hl,#cg_n
    dec  (hl)
    jp   nz,cg_loop
    ret
cg_n:
    .db  0

; A = outcode of (HL, DE)
cg_code:
    xor  a
    bit  7,h
    jr   z,cg_c1
    or   #1
    jr   cg_c2
cg_c1:
    ld   bc,#SCR_W
    sbc  hl,bc
    jr   c,cg_c2
    or   #2
cg_c2:
    bit  7,d
    jr   z,cg_c3
    or   #4
    ret
cg_c3:
    ex   de,hl
    ld   bc,#SCR_H
    or   a
    sbc  hl,bc
    ret  c
    or   #8
    ret
__endasm;
}

/* seg(a, b) as in scene.h, from the outcodes project() left */
static void seg(const vtx *a, const vtx *b) __naked
{
    (void)a; (void)b;
__asm
    push hl
    ld   bc,#6
    add  hl,bc
    ex   de,hl
    add  hl,bc
    ld   a,(hl)                 ; C = code of b, B = code of a
    ld   c,a
    ld   a,(de)
    ld   b,a
    or   c
    jr   z,sg_in                ; both on screen
    ld   a,b
    and  c
    jr   nz,sg_out              ; both behind, or both past one edge
    ld   a,b
    or   c
    and  #OC_BEHIND
    jr   nz,sg_near
    ld   bc,#_clip_go           ; both in front: clip
    jr   sg_copy
sg_in:
    ld   bc,#_hz_draw
sg_copy:
    pop  af                     ; drop a
    push bc                     ; where to go
    inc  hl                     ; HL = b + 7, DE = a + 6
    ld   c,(hl)
    inc  hl
    ld   b,(hl)
    inc  hl
    ld   (_cl_x1),bc
    ld   c,(hl)
    inc  hl
    ld   b,(hl)
    ld   (_cl_y1),bc
    ex   de,hl
    inc  hl
    ld   c,(hl)
    inc  hl
    ld   b,(hl)
    inc  hl
    ld   (_cl_x0),bc
    ld   c,(hl)
    inc  hl
    ld   b,(hl)
    ld   (_cl_y0),bc
    ret                         ; to clip_go or hz_draw
sg_out:
    pop  hl
    ret
sg_near:
    ld   bc,#-6
    add  hl,bc
    ex   de,hl                  ; DE = b
    pop  hl                     ; HL = a
    jp   _seg_near
__endasm;
}

/* well_quad and ring_pts as in scene.h (HZ_ASM_WELL) */
static void well_quad(void) __naked
{
__asm
    ld   a,(_wq_k)              ; B = m = wg[k] * wkc >> 8
    ld   e,a
    ld   d,#0
    ld   hl,#_wg
    add  hl,de
    ld   e,(hl)
    ld   a,(_wkc)
    ld   c,a
    call m8core
    ld   b,e
    ld   iy,#_wbuf              ; the six offsets pushed out by m
    ld   a,#6
wq_push:
    push af
    ld   e,0 (iy)
    ld   d,1 (iy)
    ld   a,b
    or   a
    jr   z,wq_keep
    push de
    ld   c,a
    call m8core
    pop  hl
    add  hl,de
    ex   de,hl
wq_keep:
    ld   12 (iy),e
    ld   13 (iy),d
    inc  iy
    inc  iy
    pop  af
    dec  a
    jr   nz,wq_push
    ld   a,(_wq_k)              ; B = n = wf[k]
    ld   e,a
    ld   d,#0
    ld   hl,#_wf
    add  hl,de
    ld   b,(hl)
    ld   iy,#_wfq               ; the quad centre: wc + f * n >> 8
    ld   hl,#_wc
    ld   a,#3
wq_q:
    push af
    push hl
    ld   e,0 (iy)
    ld   d,1 (iy)
    ld   a,b
    ld   c,a
    call m8core
    pop  hl
    ld   a,(hl)
    inc  hl
    add  a,e
    ld   6 (iy),a
    ld   a,(hl)
    inc  hl
    adc  a,d
    ld   7 (iy),a
    inc  iy
    inc  iy
    pop  af
    dec  a
    jr   nz,wq_q
    ld   iy,#_wbuf + 12         ; a + b, b - a, a - b, -a - b
    ld   b,#3
wq_sd:
    ld   l,0 (iy)
    ld   h,1 (iy)
    ld   e,6 (iy)
    ld   d,7 (iy)
    push hl
    add  hl,de
    ld   12 (iy),l
    ld   13 (iy),h
    xor  a
    sub  l
    ld   30 (iy),a
    sbc  a,a
    sub  h
    ld   31 (iy),a
    pop  hl
    or   a
    sbc  hl,de
    ld   24 (iy),l
    ld   25 (iy),h
    xor  a
    sub  l
    ld   18 (iy),a
    sbc  a,a
    sub  h
    ld   19 (iy),a
    inc  iy
    inc  iy
    djnz wq_sd
    ld   a,(_wq_c)              ; c + i: a + b
    ld   hl,#_wq_i
    add  a,(hl)
    ld   iy,#_wbuf + 24
    call wq_put
    ld   a,(_wq_i)              ; c - i: b - a
    or   a
    jr   z,wq_n1
    ld   b,a
    ld   a,(_wq_c)
    sub  b
    ld   iy,#_wbuf + 30
    call wq_put
wq_n1:
    ld   a,(_wq_j)
    or   a
    ret  z
    ld   a,(_wq_r)              ; r + i: a - b
    ld   hl,#_wq_i
    add  a,(hl)
    ld   iy,#_wbuf + 36
    call wq_put
    ld   a,(_wq_i)              ; r - i: -a - b
    or   a
    ret  z
    ld   b,a
    ld   a,(_wq_r)
    sub  b
    ld   iy,#_wbuf + 42

; wgrid[A] = quad centre + offsets at IY >> 3, projected
wq_put:
    ld   l,a                    ; x 11
    ld   h,#0
    ld   e,l
    ld   d,h
    add  hl,hl
    add  hl,hl
    add  hl,de
    add  hl,hl
    add  hl,de
    ld   de,#_wgrid
    add  hl,de
    push hl
    ld   de,#_wfq + 6
    ld   b,#3
wp_l:
    push bc
    ld   c,0 (iy)
    ld   b,1 (iy)
    sra  b
    rr   c
    sra  b
    rr   c
    sra  b
    rr   c
    ld   a,(de)
    add  a,c
    ld   (hl),a
    inc  de
    inc  hl
    ld   a,(de)
    adc  a,b
    ld   (hl),a
    inc  de
    inc  hl
    inc  iy
    inc  iy
    pop  bc
    djnz wp_l
    pop  hl
    jp   _project
__endasm;
}

static void ring_pts(void) __naked
{
__asm
    push ix
    ld   ix,#_rp
    ld   iy,#_ro
    ld   b,#6
rp_l:
    push bc
    ld   hl,(_rc3)
    ld   e,0 (iy)
    ld   d,1 (iy)
    add  hl,de
    ld   0 (ix),l
    ld   1 (ix),h
    ld   hl,(_rc3)
    or   a
    sbc  hl,de
    ld   66 (ix),l
    ld   67 (ix),h
    ld   hl,(_rc3 + 2)
    ld   e,12 (iy)
    ld   d,13 (iy)
    add  hl,de
    ld   2 (ix),l
    ld   3 (ix),h
    ld   hl,(_rc3 + 2)
    or   a
    sbc  hl,de
    ld   68 (ix),l
    ld   69 (ix),h
    ld   hl,(_rc3 + 4)
    ld   e,24 (iy)
    ld   d,25 (iy)
    add  hl,de
    ld   4 (ix),l
    ld   5 (ix),h
    ld   hl,(_rc3 + 4)
    or   a
    sbc  hl,de
    ld   70 (ix),l
    ld   71 (ix),h
    push iy
    push ix
    pop  hl
    call _project
    push ix
    pop  hl
    ld   de,#66
    add  hl,de
    call _project
    pop  iy
    ld   de,#11
    add  ix,de
    inc  iy
    inc  iy
    pop  bc
    djnz rp_l
    pop  ix
    ret
__endasm;
}
