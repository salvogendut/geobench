; ---------------------------------------------------------------------------
; lib/msx/text7.asm - bitmap-font text for the MSX2 Screen 7 driver.
;
; Same pipeline as lib/text.asm (the .FNT glyph format is 1bpp and platform
; neutral; the shift-register sub-byte placement is identical). What changes
; is the emission: each glyph row's touched span (up to six native bytes) is
; read from VRAM, composited with Screen 7's two 4-bit pixels per byte, and
; written back -
; one VRAM read burst + one write burst per row.
;
; Speed (#538): a glyph's pixel phase, byte column and covered pixels are the
; same on every row, so draw_glyph works them out once and patches them, with
; the paper byte and pen XOR paper (set_text_pens), into the row loop. Each byte
; is then  screen ^ ((screen ^ paper ^ ((pen ^ paper) AND ink)) AND covered),
; and the command engine is waited for once per glyph, not once per row.
;
; Requires lib/msx/screen.asm (vdp_setrd/vdp_setwr/vdp_wait_ce, pen_to_byte,
; rect_cull). Interface identical to the CPC file: font_apply_header,
; set_text_pens, draw_char, draw_text (+ tc_x/tc_y).
; ---------------------------------------------------------------------------

; font_apply_header: HL = base of a loaded font set (identical to the CPC).
font_apply_header
                push  hl
                ld    de,16
                add   hl,de
                ld    (font_glyphs),hl
                pop   hl
                push  hl
                ld    de,5
                add   hl,de
                ld    a,(hl)                 ; +5 first char code
                ld    (font_first),a
                inc   hl
                inc   hl                       ; +7 width in pixels
                ld    a,(hl)
                ld    (font_w),a
                ld    b,a                     ; covmask = #FF << (8 - width)
                ld    a,8
                sub   b
                ld    b,a
                ld    a,#FF
                inc   b
fah_cm
                dec   b
                jr    z,fah_cmdone
                add   a,a
                jr    fah_cm
fah_cmdone
                ld    (font_covmask),a
                inc   hl                       ; +8 height in rows
                ld    a,(hl)
                ld    (font_h),a
                pop   hl
                ret

; set_text_pens: B = pen, C = paper (palette indices) -> patch the paper byte
; and pen XOR paper into the glyph row loop.
set_text_pens
                ld    a,c
                call  s7_solid
                ld    (br7_p0+1),a
                ld    (br7_p1+1),a
                ld    (br7_p2+1),a
                ld    (br7_p3+1),a
                ld    (br7_p4+1),a
                ld    (br7_p5+1),a
                ld    d,a
                ld    a,b
                call  s7_solid
                xor   d
                ld    (br7_x0+1),a
                ld    (br7_x1+1),a
                ld    (br7_x2+1),a
                ld    (br7_x3+1),a
                ld    (br7_x4+1),a
                ld    (br7_x5+1),a
                ret
s7_solid                                      ; A = index -> A = index * #11
                and   #0F
                ld    e,a
                rlca
                rlca
                rlca
                rlca
                or    e
                ret

; draw_text / draw_char / draw_glyph: identical control flow to the CPC file.
draw_text
                push  hl
                ld    a,(tc_x)               ; pixel cursor = tc_x * 4
                ld    l,a
                ld    h,0
                add   hl,hl
                add   hl,hl
                ld    (dc_px),hl
                pop   hl
dt_loop
                ld    a,(hl)
                or    a
                jr    z,dt_end
                push  hl
                call  draw_glyph
                ld    a,(font_w)
                ld    e,a
                ld    d,0
                ld    hl,(dc_px)
                add   hl,de
                ld    (dc_px),hl
                pop   hl
                inc   hl
                jr    dt_loop
dt_end
                ld    hl,(dc_px)             ; tc_x = cursor / 4
                srl   h
                rr    l
                srl   h
                rr    l
                ld    a,l
                ld    (tc_x),a
                ret

draw_char
                ld    c,a
                ld    a,(tc_x)
                ld    l,a
                ld    h,0
                add   hl,hl
                add   hl,hl
                ld    (dc_px),hl
                ld    a,c
                ; fall through

draw_glyph
                push  af
                ld    hl,(dc_px)             ; glyph byte col = dc_px / 4
                srl   h
                rr    l
                srl   h
                rr    l
                ld    b,l
                ld    a,(tc_y)
                ld    c,a
                ld    a,(font_w)
                srl   a
                srl   a
                add   a,2
                ld    d,a
                ld    a,(font_h)
                ld    e,a
                call  rect_cull
                jr    c,dg_culled
                pop   af
                ld    hl,font_first
                jr    dg_go
dg_culled       pop   af
                ret
dg_go
                sub   (hl)
                ld    e,a
                ld    d,0
                ld    a,(font_h)
                ld    (dc_rows),a
                ld    b,a
                ld    hl,0
dg_mul
                add   hl,de
                djnz  dg_mul
                ld    de,(font_glyphs)
                add   hl,de
                ld    (dc_gp),hl
                ld    a,(tc_y)
                ld    (dc_y),a
                ld    hl,(dc_px)             ; phase = pixel AND 3, column = pixel / 4
                ld    a,l
                and   3
                ld    (dg_phase+1),a
                ld    b,a
                srl   h
                rr    l
                srl   h
                rr    l
                ld    a,l
                ld    (dg_col+1),a
                ld    a,(font_covmask)       ; HL = coverage << 8 >> phase
                ld    h,a
                ld    l,0
                inc   b
                jr    dg_cs
dg_csl
                srl   h
                rr    l
dg_cs
                djnz  dg_csl
                call  dg_pair
                ld    (br7_m0+1),a
                call  dg_pair
                ld    (br7_m1+1),a
                call  dg_pair
                ld    (br7_m2+1),a
                call  dg_pair
                ld    (br7_m3+1),a
                call  dg_pair
                ld    (br7_m4+1),a
                call  dg_pair
                ld    (br7_m5+1),a
                call  vdp_wait_ce            ; once per glyph: the rows start no command
dg_row
                ld    hl,(dc_gp)             ; DE = glyph row << 8 >> phase
                ld    d,(hl)
                inc   hl
                ld    (dc_gp),hl
                ld    e,0
dg_phase        ld    a,0                      ; patched: the phase
                or    a
                jr    z,dg_shifted
dg_shift
                srl   d
                rr    e
                dec   a
                jr    nz,dg_shift
dg_shifted
                push  de
dg_col          ld    d,0                      ; patched: the byte column
                ld    a,(dc_y)
                ld    e,a
                call  vdp_setrd              ; read the 6-byte native span
                ld    hl,br_buf
                ld    bc,#0600|VDP_DATA
                inir
                pop   de                       ; D = pixels 0-7, E = pixels 8-11 (top nibble)
                ld    hl,br_buf
                ld    b,s7_pair>>8
                xor   a                        ; byte 0: next two pixels' ink bits
                sla   e
                rl    d
                rla
                sla   e
                rl    d
                rla
                or    s7_pair & #FF
                ld    c,a
                ld    a,(bc)
br7_x0          and   0                        ; patched: pen XOR paper
br7_p0          xor   0                        ; patched: paper
                xor   (hl)
br7_m0          and   0                        ; patched: the covered pixels
                xor   (hl)
                ld    (hl),a
                inc   hl
                xor   a                        ; byte 1: next two pixels' ink bits
                sla   e
                rl    d
                rla
                sla   e
                rl    d
                rla
                or    s7_pair & #FF
                ld    c,a
                ld    a,(bc)
br7_x1          and   0                        ; patched: pen XOR paper
br7_p1          xor   0                        ; patched: paper
                xor   (hl)
br7_m1          and   0                        ; patched: the covered pixels
                xor   (hl)
                ld    (hl),a
                inc   hl
                xor   a                        ; byte 2: next two pixels' ink bits
                sla   e
                rl    d
                rla
                sla   e
                rl    d
                rla
                or    s7_pair & #FF
                ld    c,a
                ld    a,(bc)
br7_x2          and   0                        ; patched: pen XOR paper
br7_p2          xor   0                        ; patched: paper
                xor   (hl)
br7_m2          and   0                        ; patched: the covered pixels
                xor   (hl)
                ld    (hl),a
                inc   hl
                xor   a                        ; byte 3: next two pixels' ink bits
                sla   e
                rl    d
                rla
                sla   e
                rl    d
                rla
                or    s7_pair & #FF
                ld    c,a
                ld    a,(bc)
br7_x3          and   0                        ; patched: pen XOR paper
br7_p3          xor   0                        ; patched: paper
                xor   (hl)
br7_m3          and   0                        ; patched: the covered pixels
                xor   (hl)
                ld    (hl),a
                inc   hl
                xor   a                        ; byte 4: next two pixels' ink bits
                sla   e
                rl    d
                rla
                sla   e
                rl    d
                rla
                or    s7_pair & #FF
                ld    c,a
                ld    a,(bc)
br7_x4          and   0                        ; patched: pen XOR paper
br7_p4          xor   0                        ; patched: paper
                xor   (hl)
br7_m4          and   0                        ; patched: the covered pixels
                xor   (hl)
                ld    (hl),a
                inc   hl
                xor   a                        ; byte 5: next two pixels' ink bits
                sla   e
                rl    d
                rla
                sla   e
                rl    d
                rla
                or    s7_pair & #FF
                ld    c,a
                ld    a,(bc)
br7_x5          and   0                        ; patched: pen XOR paper
br7_p5          xor   0                        ; patched: paper
                xor   (hl)
br7_m5          and   0                        ; patched: the covered pixels
                xor   (hl)
                ld    (hl),a
                inc   hl
                ld    a,(dg_col+1)           ; write the span back
                ld    d,a
                ld    a,(dc_y)
                ld    e,a
                call  vdp_setwr
                ld    hl,br_buf
                ld    bc,#0600|VDP_DATA
                otir
                ld    hl,dc_y
                inc   (hl)
                ld    hl,dc_rows
                dec   (hl)
                jp    nz,dg_row
                ret

; dg_pair: shift two coverage bits out of the top of HL -> A = those two
; pixels as a Screen 7 byte mask. Clobbers DE.
dg_pair
                xor   a
                add   hl,hl
                rla
                add   hl,hl
                rla
                or    s7_pair & #FF
                ld    e,a
                ld    d,s7_pair>>8
                ld    a,(de)
                ret
                align 4
s7_pair                                       ; two pixels (bit1 = left) -> byte mask
                db    #00,#0F,#F0,#FF

; --- State (same shared low-RAM homes as the CPC renderer) -------------------
tc_x            db    0
tc_y            db    0
dc_px           equ   #14C2
dc_gp           equ   #14C4
dc_rows         equ   #14C6
dc_y            equ   #14C7
br_buf          ds    6            ; the six-byte Screen-7 span being composited

font_glyphs     dw    0
font_first      db    32
font_w          db    6
font_h          db    8
font_covmask    db    #FC
