/* z80math.h - HORIZON's arithmetic on the Z80 machines (CPC, MSX2, PCW).
 *
 * main.c defines HZ_ASM_PROJECT and the m8 macro before scene.h and includes
 * this after it. Each routine gives exactly what the C in scene.h and the host
 * test build give (build/horizonsim checks them against each other). */

/* HLDE = HL * DE: unsigned (hz_mulu) and signed (hz_muls), as two unrolled
 * 16x8 passes; the signed one corrects the high word for negative factors. */
static int hz_ma, hz_mb;
static void hz_mul(void) __naked
{
__asm
hz_muls:
    ld   (_hz_ma),hl
    ld   (_hz_mb),de
    call hz_mulu
    ld   a,(_hz_ma+1)
    rla
    jr   nc,hm_s1
    ld   bc,(_hz_mb)
    or   a
    sbc  hl,bc
hm_s1:
    ld   a,(_hz_mb+1)
    rla
    ret  nc
    ld   bc,(_hz_ma)
    or   a
    sbc  hl,bc
    ret
hz_mulu:
    ld   b,h
    ld   c,l
    ld   a,e
    push de
    ld   hl,#0
    add  hl,hl
    rla
    jr   nc,.+5
    add  hl,bc
    adc  a,#0
    add  hl,hl
    rla
    jr   nc,.+5
    add  hl,bc
    adc  a,#0
    add  hl,hl
    rla
    jr   nc,.+5
    add  hl,bc
    adc  a,#0
    add  hl,hl
    rla
    jr   nc,.+5
    add  hl,bc
    adc  a,#0
    add  hl,hl
    rla
    jr   nc,.+5
    add  hl,bc
    adc  a,#0
    add  hl,hl
    rla
    jr   nc,.+5
    add  hl,bc
    adc  a,#0
    add  hl,hl
    rla
    jr   nc,.+5
    add  hl,bc
    adc  a,#0
    add  hl,hl
    rla
    jr   nc,.+5
    add  hl,bc
    adc  a,#0
    ld   e,l                    ; bits 0-7
    ld   l,h
    ld   h,a
    pop  af                     ; A = high byte of the multiplier
    push de
    ex   de,hl
    ld   hl,#0
    add  hl,hl
    rla
    jr   nc,.+5
    add  hl,bc
    adc  a,#0
    add  hl,hl
    rla
    jr   nc,.+5
    add  hl,bc
    adc  a,#0
    add  hl,hl
    rla
    jr   nc,.+5
    add  hl,bc
    adc  a,#0
    add  hl,hl
    rla
    jr   nc,.+5
    add  hl,bc
    adc  a,#0
    add  hl,hl
    rla
    jr   nc,.+5
    add  hl,bc
    adc  a,#0
    add  hl,hl
    rla
    jr   nc,.+5
    add  hl,bc
    adc  a,#0
    add  hl,hl
    rla
    jr   nc,.+5
    add  hl,bc
    adc  a,#0
    add  hl,hl
    rla
    jr   nc,.+5
    add  hl,bc
    adc  a,#0
    add  hl,de
    adc  a,#0
    pop  de
    ld   d,l                    ; bits 8-15
    ld   l,h
    ld   h,a                    ; HL = bits 16-31
    ret
__endasm;
}

/* (a * b) >> 14; mqr also leaves the 14 bits below in mq_rem */
static int mqr(int a, int b) __naked
{
    (void)a; (void)b;
__asm
    call hz_muls
    ld   a,d
    and  #0x3F
    ld   (_mq_rem+1),a
    ld   a,e
    ld   (_mq_rem),a
    jr   mq_sh
_mq::
    call hz_muls                ; HLDE = a * b
mq_sh:
    sla  d
    rl   l
    rl   h
    sla  d
    rl   l
    rl   h
    ex   de,hl
    ret
__endasm;
}
static int mq(int a, int b);
/* (a * r) >> msh, msh 8..20 */
static u8 msh;
static int mulsh_core(int a, int r) __naked
{
    (void)a; (void)r;
__asm
    call hz_muls
    ld   a,(_msh)
    sub  #16
    jr   z,ms_done
    jr   nc,ms_right
    cp   #0xF8                  ; 8: the middle two bytes
    jr   nz,ms_left0
    ld   h,l
    ld   l,d
    jr   ms_done
ms_left0:
    neg
ms_left:
    sla  d
    rl   l
    rl   h
    dec  a
    jr   nz,ms_left
    jr   ms_done
ms_right:
    sra  h
    rr   l
    dec  a
    jr   nz,ms_right
ms_done:
    ex   de,hl
    ret
__endasm;
}
static int mulsh(int a, int r, s8 sh)
{
    msh = (u8)sh;
    return mulsh_core(a, r);
}
/* a * b / c, truncated towards zero; the quotient is assumed to fit (it is
 * clamped to +-32767 if not) and c = 0 gives 0 */
static int md_c;
static int muldiv_core(int a, int b) __naked
{
    (void)a; (void)b;
__asm
    ld   a,h
    xor  d
    ld   b,a                    ; B bit 7: sign of a * b (comes back as A)
    bit  7,h
    jr   z,md_apos
    xor  a
    sub  l
    ld   l,a
    sbc  a,a
    sub  h
    ld   h,a
md_apos:
    bit  7,d
    jr   z,md_bpos
    xor  a
    sub  e
    ld   e,a
    sbc  a,a
    sub  d
    ld   d,a
md_bpos:
    push bc
    call hz_mulu                ; HLDE = |a| * |b|
    pop  af                     ; A = sign of a * b
    push hl
    ld   hl,(_md_c)
    xor  h
    push af                     ; sign of the result
    bit  7,h
    jr   z,md_cpos
    xor  a
    sub  l
    ld   l,a
    sbc  a,a
    sub  h
    ld   h,a
md_cpos:
    ld   b,h
    ld   c,l                    ; BC = |c|
    pop  af
    pop  hl                     ; HLDE = dividend
    push af
    ld   a,b
    or   c
    jr   z,md_zero
    or   a
    sbc  hl,bc
    jr   nc,md_big              ; the quotient would not fit
    add  hl,bc
    ld   a,#4                   ; 16 bits; each goes into E inverted
md_loop:
    rl   e
    rl   d
    adc  hl,hl                  ; no carry out: HL < BC <= 32768
    sbc  hl,bc
    jr   nc,.+3
    add  hl,bc                  ; restored: carry set, the bit is 0
    rl   e
    rl   d
    adc  hl,hl                  ; no carry out: HL < BC <= 32768
    sbc  hl,bc
    jr   nc,.+3
    add  hl,bc                  ; restored: carry set, the bit is 0
    rl   e
    rl   d
    adc  hl,hl                  ; no carry out: HL < BC <= 32768
    sbc  hl,bc
    jr   nc,.+3
    add  hl,bc                  ; restored: carry set, the bit is 0
    rl   e
    rl   d
    adc  hl,hl                  ; no carry out: HL < BC <= 32768
    sbc  hl,bc
    jr   nc,.+3
    add  hl,bc                  ; restored: carry set, the bit is 0
    dec  a
    jr   nz,md_loop
    rl   e
    rl   d
    ld   a,e
    cpl
    ld   e,a
    ld   a,d
    cpl
    ld   d,a
md_sign:
    bit  7,d
    jr   nz,md_big              ; 32768 or more
    pop  af
    rla
    ret  nc
    xor  a
    sub  e
    ld   e,a
    sbc  a,a
    sub  d
    ld   d,a
    ret
md_zero:
    pop  af
    ld   de,#0
    ret
md_big:
    pop  af
    rla
    ld   de,#0x7FFF
    ret  nc
    ld   de,#0x8001
    ret
__endasm;
}
static int muldiv(int a, int b, int c)
{
    md_c = c;
    return muldiv_core(a, b);
}

/* --- CPC: lines into one bit plane of the Mode-1 screen ------------------ */

/* (a * b) >> 8 for a byte b, rounding down: an unrolled 16x8 multiply.
 * m8core: DE = a, A = C = b; returns DE, keeps B and C. */
static int m8r(unsigned char b, int a) __naked
{
    (void)b; (void)a;
__asm
    ld   c,a
m8core:
    ld   hl,#0
    add  hl,hl
    rla
    jr   nc,.+5
    add  hl,de
    adc  a,#0
    add  hl,hl
    rla
    jr   nc,.+5
    add  hl,de
    adc  a,#0
    add  hl,hl
    rla
    jr   nc,.+5
    add  hl,de
    adc  a,#0
    add  hl,hl
    rla
    jr   nc,.+5
    add  hl,de
    adc  a,#0
    add  hl,hl
    rla
    jr   nc,.+5
    add  hl,de
    adc  a,#0
    add  hl,hl
    rla
    jr   nc,.+5
    add  hl,de
    adc  a,#0
    add  hl,hl
    rla
    jr   nc,.+5
    add  hl,de
    adc  a,#0
    add  hl,hl
    rla
    jr   nc,.+5
    add  hl,de
    adc  a,#0
    bit  7,d                    ; a negative: the unsigned product is b * 65536 over
    jr   z,.+3
    sub  c
    ld   d,a
    ld   e,h
    ret
__endasm;
}

/* project(v), as in scene.h: z brought to 128..255 by e halvings, the
 * reciprocal from rtab, x and y scaled, clamped and centred. ZN is 128. */
static void project(vtx *v) __naked
{
    (void)v;
__asm
#ifdef GB_PCW
    in   a,(#0xF4)              ; the PCW 300 Hz ticks so far (pcw.h)
    and  #0x0F
    ld   de,(_t300)
    add  a,e
    ld   e,a
    jr   nc,.+3
    inc  d
    ld   (_t300),de
#endif
    push hl
    ld   de,#4
    add  hl,de
    ld   e,(hl)
    inc  hl
    ld   d,(hl)                 ; DE = z
    bit  7,d
    jr   nz,pj_none
    ld   b,#0xFF                ; e = -1
    ld   a,d
    or   a
    jr   z,pj_small
pj_norm:
    srl  d
    rr   e
    inc  b
    ld   a,d
    or   a
    jr   nz,pj_norm
pj_small:
    ld   a,e
    sub  #128
    jr   c,pj_none              ; z < ZN
    ld   hl,#_rtab
    add  a,l
    ld   l,a
    adc  a,h
    sub  l
    ld   h,a
    ld   c,(hl)                 ; C = reciprocal
    pop  hl
    ld   e,(hl)
    inc  hl
    ld   d,(hl)                 ; DE = x
    inc  hl
    push hl
    call pj_scale
    ld   hl,#CX
    add  hl,de
    ex   de,hl
    pop  hl
    push de                     ; sx
    ld   e,(hl)
    inc  hl
    ld   d,(hl)                 ; DE = y
    inc  hl
    push hl
    call pj_scale
    ld   hl,#CY
    or   a
    sbc  hl,de
    ex   de,hl                  ; DE = sy
    pop  hl
    inc  hl
    inc  hl                     ; HL = v + 6: the outcode, then sx, sy
    pop  bc                     ; BC = sx
    push hl
    xor  a                      ; A = outcode
    bit  7,b
    jr   z,pj_c1
    inc  a                      ; x < 0
    jr   pj_c2
pj_c1:
    ld   hl,#SCR_W - 1
    sbc  hl,bc
    jr   nc,pj_c2
    ld   a,#2                   ; x >= SCR_W
pj_c2:
    bit  7,d
    jr   z,pj_c3
    or   #4                     ; y < 0
    jr   pj_c4
pj_c3:
    ld   hl,#SCR_H - 1
    or   a
    sbc  hl,de
    jr   nc,pj_c4
    or   #8                     ; y >= SCR_H
pj_c4:
    pop  hl
    ld   (hl),a
    inc  hl
    ld   (hl),c
    inc  hl
    ld   (hl),b
    inc  hl
    ld   (hl),e
    inc  hl
    ld   (hl),d
    ret
pj_none:
    pop  hl
    ld   de,#6
    add  hl,de
    ld   (hl),#OC_BEHIND
    ret

; DE = DE * C >> 8 >> B (B = 0xFF: << 1), clamped; keeps B, C
pj_scale:
    ld   a,c
    call m8core
    ld   a,b
    inc  a
    jr   z,pj_dbl
    dec  a
    jr   z,pj_cl
pj_shr:
    sra  d
    rr   e
    dec  a
    jr   nz,pj_shr
pj_cl:
    ld   hl,#CLAMP
    jr   pj_clamp
pj_dbl:
    ld   hl,#CLAMP / 2
    call pj_clamp
    sla  e
    rl   d
    ret
; clamp DE to -HL..HL
pj_clamp:
    bit  7,d
    jr   nz,pj_cneg
    push hl
    or   a
    sbc  hl,de
    pop  hl
    ret  nc
    ex   de,hl
    ret
pj_cneg:
    push hl
    or   a
    adc  hl,de
    pop  hl
    ret  p
    xor  a
    sub  l
    ld   e,a
    sbc  a,a
    sub  h
    ld   d,a
    ret
__endasm;
}
