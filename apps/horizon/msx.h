/* msx.h - HORIZON's MSX2 backend, included by main.c.
 *
 * Screen 6 has two bits a pixel: plane 0 is bit 0, plane 1 bit 1, and the
 * palette shows one of them. Screen 7 has four, so the text of each plane
 * goes into bits 2 and 3 and shows red. The V9938 draws every line with its
 * LINE command, ORing the plane's bit in. Each plane keeps a list of the
 * lines it drew, and two frames later the same lines go again with AND to
 * take the bit out: a few thousand dots instead of an LMMV over the screen,
 * which is several times slower. A plane whose list ran out is cleared with
 * that LMMV. Page 1 of the VRAM is the kernel's scratch, so it stays unused.
 *
 * The VDP runs each command while the Z80 works on; the next command waits
 * for it (CE), and the palette swaps once all are done, in the retrace. */

#define MSX_SCRMOD (*(volatile u8 *)0xFCAF)
#define RG9SAV     (*(volatile u8 *)0xFFE8)    /* R#9: bit 1 set = 50 Hz */
#define JIFFY      (*(volatile u16 *)0xFC9E)
#define NSEGS      200

static u8 mode7;
static u8 segs[2][NSEGS * 6];      /* x0 (2 bytes), y0, x1 (2), y1 */
static u8 nseg[2], over[2];
static u8 *seg_at;                 /* the next free entry of the hidden plane */
static u8 seg_left, seg_over;
static u8 vd_clr;                  /* the bits a line ORs in */
static u8 vtmp[6];
/* the command block: R#36..R#46 */
static struct { u16 dx, dy, nx, ny; u8 clr, arg, cmd; } vc;

/* wait for the VDP to finish its command, then send vc */
static void vc_issue(void) __naked
{
__asm
vg_issue:
    di
    ld   a,#2                   ; S#2: CE in bit 0
    out  (#0x99),a
    ld   a,#0x8F
    out  (#0x99),a
    in   a,(#0x99)
    rra
    ld   a,#0                   ; back to S#0 for the interrupt handler
    out  (#0x99),a
    ld   a,#0x8F
    out  (#0x99),a
    ei
    jr   c,vg_issue
    di
    ld   a,#36                  ; R#17 = 36, auto-increment
    out  (#0x99),a
    ld   a,#0x91
    out  (#0x99),a
    ld   hl,#_vc
    ld   bc,#0x0B9B             ; 11 bytes to R#36..R#46; R#46 starts it
    otir
    ei
    ret
__endasm;
}

/* LINE from the entry at HL (x0, y0, x1, y1), with vc.clr and vc.cmd */
static void vl_go(void) __naked
{
__asm
vl_go:
    ld   e,(hl)
    inc  hl
    ld   d,(hl)
    inc  hl
    ld   (_vc),de               ; DX = x0
    ld   a,(hl)
    inc  hl
    ld   (_vc + 2),a            ; DY = y0
    ld   c,(hl)
    inc  hl
    ld   b,(hl)
    inc  hl
    ld   l,(hl)                 ; L = y1
    ld   h,a                    ; H = y0
    push hl
    ld   h,b
    ld   l,c
    xor  a
    sbc  hl,de                  ; HL = x1 - x0
    jr   nc,vl_r
    ex   de,hl
    ld   hl,#0
    or   a
    sbc  hl,de
    ld   a,#4                   ; DIX: leftwards
vl_r:
    ld   b,h
    ld   c,l                    ; BC = |dx|
    pop  hl
    ld   e,a
    ld   a,l
    sub  h                      ; A = y1 - y0
    jr   nc,vl_d
    neg
    set  3,e                    ; DIY: upwards
vl_d:
    ld   l,a
    ld   h,#0                   ; HL = |dy|
    or   a
    sbc  hl,bc
    jr   c,vl_x
    add  hl,bc                  ; y major: NX = |dy|, NY = |dx|
    set  0,e
    ld   (_vc + 4),hl
    ld   (_vc + 6),bc
    jr   vl_g
vl_x:
    add  hl,bc                  ; x major: NX = |dx|, NY = |dy|
    ld   (_vc + 4),bc
    ld   (_vc + 6),hl
vl_g:
    ld   a,e
    ld   (_vc + 9),a
    jp   vg_issue
__endasm;
}

/* a segment on screen, from cl_*: listed for the erase, then drawn */
static void hz_draw(void) __naked
{
__asm
    ld   a,(_seg_left)
    or   a
    jr   z,hd_full
    dec  a
    ld   (_seg_left),a
    ld   hl,(_seg_at)
    push hl
    ld   de,#6
    add  hl,de
    ld   (_seg_at),hl
    pop  de
    jr   hd_rec
hd_full:
    ld   a,#1
    ld   (_seg_over),a
    ld   de,#_vtmp
hd_rec:
    push de
    ld   hl,#_cl_x0
    ldi
    ldi
    ld   hl,#_cl_y0
    ldi
    ld   hl,#_cl_x1
    ldi
    ldi
    ld   hl,#_cl_y1
    ldi
    ld   a,(_vd_clr)
    ld   (_vc + 8),a
    ld   a,#0x72                ; LINE, OR
    ld   (_vc + 10),a
    pop  hl
    jp   vl_go
__endasm;
}

/* a star: one dot in the plane, not listed (stars stay put, and each frame
 * puts back any an erase went through) */
static void star_plot(int x, unsigned char y)
{
    *(u16 *)vtmp = (u16)x; vtmp[2] = y;
    *(u16 *)(vtmp + 3) = (u16)x; vtmp[5] = y;
    vc.clr = (u8)(1 << cur);
    vc.cmd = 0x72;
    __asm
    ld   hl,#_vtmp
    call vl_go
    __endasm;
}

/* the lines of a list again, ANDing the plane out */
static u8 *el_at;
static u8 el_n;
static void vl_erase(void) __naked
{
__asm
    ld   a,(_el_n)
    or   a
    ret  z
    ld   b,a
    ld   hl,(_el_at)
el_l:
    push bc
    push hl
    call vl_go
    pop  hl
    ld   de,#6
    add  hl,de
    pop  bc
    djnz el_l
    ret
__endasm;
}

/* --- palette ------------------------------------------------------------- */
static u8 pal[32];                  /* 16 entries: R << 4 | B, then G */
static const u8 lvl[3] = { 0, 4, 7 };
static const u8 extra_inks[12] = { 18, 2, 24, 8, 20, 15, 16, 11, 21, 5, 13, 22 };

/* wait for the start of the vertical retrace */
static void vr_wait(void) __naked
{
__asm
    di
    ld   a,#2
    out  (#0x99),a
    ld   a,#0x8F
    out  (#0x99),a
vw_1:
    in   a,(#0x99)
    and  #0x40
    jr   nz,vw_1
vw_2:
    in   a,(#0x99)
    and  #0x40
    jr   z,vw_2
    xor  a
    out  (#0x99),a
    ld   a,#0x8F
    out  (#0x99),a
    ei
    ret
__endasm;
}
/* S#2 VR now, interrupts off only for the read */
static u8 vr_now(void) __naked
{
__asm
    di
    ld   a,#2
    out  (#0x99),a
    ld   a,#0x8F
    out  (#0x99),a
    in   a,(#0x99)
    and  #0x40
    ld   b,a
    xor  a
    out  (#0x99),a
    ld   a,#0x8F
    out  (#0x99),a
    ei
    ld   a,b
    ret
__endasm;
}
/* palette entries 0 .. A-1 from pal */
static void pal_out(u8 n) __naked
{
    (void)n;
__asm
    add  a,a
    ld   b,a
    di
    xor  a
    out  (#0x99),a
    ld   a,#0x90                ; R#16 = 0
    out  (#0x99),a
    ld   hl,#_pal
    ld   c,#0x9A
    otir
    ei
    ret
__endasm;
}
/* a CPC firmware ink (9 green + 3 red + blue, levels 0..2) as a V9938 pair */
static void ink_pair(u8 *q, u8 ink)
{
    q[0] = (u8)(lvl[(u8)(ink / 3) % 3] << 4 | lvl[ink % 3]);
    q[1] = lvl[ink / 9];
}

/* show plane p: its line bit green, in Screen 7 its text bit red */
static void show(u8 p)
{
    u8 c, n = mode7 ? 16 : 4, g = (u8)(1 << p), r = (u8)(4 << p), *q = pal;
    for (c = 0; c < n; c++, q += 2) {
        q[0] = q[1] = 0;
        if (mode7 && (c & r)) q[0] = 0x70;
        else if (c & g) q[1] = 7;
    }
    vr_wait();
    pal_out(n);
}

static volatile u8 pal_pen, pal_ink;
static void pal_set_call(void) __naked
{
__asm
    ld   a,(_pal_ink)
    ld   b,a
    ld   a,(_pal_pen)
    call 0x8006
    ret
__endasm;
}
static void restore_palette(void)
{
    u8 i;
    if (mode7) {
        for (i = 0; i < 12; i++) ink_pair(pal + 8 + 2 * i, extra_inks[i]);
        pal_out(16);
    }
    for (i = 0; i < 4; i++) {
        pal_pen = i;
        pal_ink = KCFG_INKS[i];
        pal_set_call();
    }
}

/* --- time ---------------------------------------------------------------- */
/* JIFFY counts the frame interrupts, but on some machines they come several
 * times a frame. So count its steps over 25 retraces (watched with the
 * interrupts on) and scale. If it stands still, step a fixed time a frame. */
static u16 j0, jrate, fclock;
static u8 vfreq;
static u16 jiffy(void)
{
    u16 a;
    do a = JIFFY; while (a != JIFFY);
    return a;
}
static void time_cal(void)
{
    u8 n = 0, last = vr_now(), v;
    u16 j = 0, s = 0;
    vfreq = (RG9SAV & 2) ? 50 : 60;
    while (n < 26 && ++s) {
        v = vr_now();
        if (v && !last) { if (!n) j = jiffy(); n++; }
        last = v;
    }
    jrate = n == 26 ? jiffy() - j : 0;
}
static u16 ticks(void)
{
    if (!jrate) return fclock += 12;
    return (u16)muldiv((int)(jiffy() - j0), 1250, (int)(jrate * vfreq));
}
static void ticks_reset(void)
{
    j0 = jiffy();
    fclock = 0;
}

/* --- planes -------------------------------------------------------------- */
static void build_video(void)
{
    mode7 = MSX_SCRMOD == 7;
    show(0);
    time_cal();
}
static void plane_reset(void)
{
    nseg[0] = nseg[1] = 0;
    over[0] = over[1] = 0;
}
static void plane_begin(void)
{
    u8 b = (u8)(1 << cur);
    vc.clr = (u8)~(mode7 ? b | b << 2 : b) & (mode7 ? 15 : 3);
    if (over[cur]) {                         /* the list ran out: all of it */
        vc.dx = 0; vc.dy = 0; vc.nx = SCR_W; vc.ny = SCR_H;
        vc.arg = 0;
        vc.cmd = 0x81;                       /* LMMV, AND */
        vc_issue();
    } else {
        vc.cmd = 0x71;                       /* LINE, AND */
        el_at = segs[cur];
        el_n = nseg[cur];
        vl_erase();
    }
    seg_at = segs[cur];
    seg_left = NSEGS;
    seg_over = 0;
    vd_clr = b;
}
static void text_begin(void)
{
    if (mode7) vd_clr = (u8)(4 << cur);
}
static void vc_wait(void) __naked
{
__asm
vg_wait:
    di
    ld   a,#2
    out  (#0x99),a
    ld   a,#0x8F
    out  (#0x99),a
    in   a,(#0x99)
    rra
    ld   a,#0
    out  (#0x99),a
    ld   a,#0x8F
    out  (#0x99),a
    ei
    jr   c,vg_wait
    ret
__endasm;
}
static void plane_end(void)
{
    nseg[cur] = (u8)(NSEGS - seg_left);
    over[cur] = seg_over;
    vc_wait();                               /* the last line is drawn */
    show(cur);
}
