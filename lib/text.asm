; ---------------------------------------------------------------------------
; lib/text.asm - draw bitmap-font text straight to screen (Mode 1).
;
; Independent of the firmware text VDU, so text can sit at any byte column and
; any layout (windows, overscan). Glyphs come from a font set loaded at runtime
; (see kernel/gbkern.asm font_init); font_apply_header caches its geometry here.
;
; The font is fixed-width but the width need not be a whole Mode 1 byte (a 6 px
; glyph is 1.5 bytes), so each glyph row is blitted pixel-accurately: the glyph
; bits are shifted into a 16-bit register at the right sub-byte phase, then each
; touched Mode 1 byte is read-modify-written. Per pixel the value is the pen
; (glyph ink), the paper (glyph cell background) or the untouched screen (the
; pixel lies outside this glyph's width). penbyte/paperbyte are the solid Mode 1
; bytes for the current pen/paper.
;
; A glyph row byte holds the leftmost `font_w` pixels in its top bits (bit 7 =
; leftmost). Text starts at a byte column (tc_x); glyphs then advance by font_w
; pixels, so successive glyphs land at sub-byte positions.
;
; Speed (#538): a glyph's pixel phase, and so which pixels of its (up to three)
; screen bytes it covers, is the same on every row. draw_glyph works those out
; once and patches them, with the paper byte, into the row loop as immediates;
; each row then shifts the glyph byte into place and writes every byte with
;   screen ^ ((screen ^ paper ^ ((pen ^ paper) AND ink)) AND covered)
; and steps to the next line with row_next. This code is RAM-resident only.
;
; Requires lib/screen.asm (scr_addr). Assembled in; no org.
;
; Interface:
;   HL = font buffer base : font_apply_header   (after loading a font set)
;   B = pen, C = paper : set_text_pens          (call before drawing)
;   A = char, tc_x = byte col, tc_y = line : draw_char
;   HL = string (0-term), tc_x/tc_y set : draw_text  (advances tc_x past text)
; ---------------------------------------------------------------------------

; font_apply_header: HL = base of a loaded font set. Cache the geometry the
; renderer needs (glyph base, first char, width, height, coverage mask).
font_apply_header
                push  hl
                ld    de,16                  ; glyph data follows the 16-byte header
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

; set_text_pens: B = pen, C = paper -> patch the paper byte into the glyph row
; loop and keep pen XOR paper for it.
set_text_pens
                ld    a,c
                call  pen_to_byte
                ld    (br_pp0+1),a
                ld    (br_pp1+1),a
                ld    (br_pp2+1),a
                ld    d,a
                ld    a,b
                call  pen_to_byte            ; (keeps B, C, D)
                xor   d
                ld    (txt_xorb),a
                ret

; pen_to_byte: A = pen (0..3) -> A = Mode 1 byte of 4 pixels all that pen.
pen_to_byte
                ld    e,0
                bit   0,a
                jr    z,ptb1
                ld    e,#F0
ptb1
                bit   1,a
                jr    z,ptb2
                ld    a,e
                or    #0F
                ld    e,a
ptb2
                ld    a,e
                ret

; draw_text: HL = 0-terminated string at (tc_x, tc_y). Advances a pixel cursor
; by font_w per glyph; on return tc_x is the byte column just past the text.
draw_text
                push  hl                     ; save string pointer (HL is reused)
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
                ld    a,(font_w)             ; advance cursor by one glyph width
                ld    e,a
                ld    d,0
                ld    hl,(dc_px)
                add   hl,de
                ld    (dc_px),hl
                pop   hl
                inc   hl
                jr    dt_loop
dt_end
                ld    hl,(dc_px)             ; tc_x = cursor / 4 (byte column)
                srl   h
                rr    l
                srl   h
                rr    l
                ld    a,l
                ld    (tc_x),a
                ret

; draw_char: A = char, at (tc_x, tc_y) in the current pen/paper.
draw_char
                ld    c,a
                ld    a,(tc_x)               ; pixel cursor = tc_x * 4
                ld    l,a
                ld    h,0
                add   hl,hl
                add   hl,hl
                ld    (dc_px),hl
                ld    a,c
                ; fall through

; draw_glyph: A = char. Draws the glyph at (dc_px pixels, tc_y line). Culled if the
; glyph cell is fully outside the clip rect, so a lower layer's text never paints
; over a higher window during a partial repaint.
draw_glyph
                push  af                      ; cull clobbers A (the char)
                ld    hl,(dc_px)             ; glyph byte col = dc_px / 4
                srl   h
                rr    l
                srl   h
                rr    l
                ld    b,l                      ; B = x (byte col)
                ld    a,(tc_y)
                ld    c,a                      ; C = y
                ld    a,(font_w)             ; D = w in byte cols (generous: px/4 + 2)
                srl   a
                srl   a
                add   a,2
                ld    d,a
                ld    a,(font_h)
                ld    e,a                      ; E = h
                call  rect_cull
                jr    c,dg_culled
                pop   af
                ld    hl,font_first          ; glyph = font_glyphs + (char-first)*h
                jr    dg_go
dg_culled       pop   af
                ret
dg_go
                sub   (hl)
                ld    e,a
                ld    d,0
                ld    a,(font_h)
                ld    (scr_rows),a           ; rows for row_next
                ld    b,a
                ld    hl,0
dg_mul
                add   hl,de
                djnz  dg_mul
                ld    de,(font_glyphs)
                add   hl,de
                ld    (dc_gp),hl             ; first glyph row
                ld    a,(dc_px)              ; phase = pixel AND 3, the same on every row
                and   3
                ld    (dg_phase+1),a
                ld    b,a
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
                ld    a,l                      ; byte 2 covers pixels 7..4 of that
                and   #F0
                call  dg_exp
                ld    (br_m2+1),a
                cp    1                        ; none covered: jump over byte 2
                sbc   a,a
                and   br_rowdone-br_j2-2
                ld    (br_j2+1),a
                ld    a,h                      ; byte 1: pixels 11..8
                and   #0F
                call  dg_exp
                ld    (br_m1+1),a
                cp    1                        ; none covered: jump over bytes 1 and 2
                sbc   a,a
                and   br_rowdone-br_j1-2
                ld    (br_j1+1),a
                ld    a,h                      ; byte 0: pixels 15..12
                and   #F0
                call  dg_exp
                ld    (br_m0+1),a
                ld    hl,(dc_px)             ; first screen row: (dc_px / 4, tc_y)
                srl   h
                rr    l
                srl   h
                rr    l
                ld    d,l
                ld    a,(tc_y)
                ld    e,a
                call  scr_addr
                ld    a,(txt_xorb)
                ld    b,a                      ; B = pen XOR paper for the whole glyph
dg_row
                push  hl                       ; row start
                ld    hl,(dc_gp)
                ld    d,(hl)                   ; DE = glyph row << 8 >> phase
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
                pop   hl
                push  hl
                ld    a,d                      ; byte 0: ink pixels in both planes
                and   #F0
                ld    c,a
                rrca
                rrca
                rrca
                rrca
                or    c
                and   b
br_pp0          xor   0                        ; patched: paper
                xor   (hl)
br_m0           and   0                        ; patched: covered pixels
                xor   (hl)
                ld    (hl),a
                inc   hl
br_j1           jr    $+2                      ; patched past bytes this glyph does not touch
                ld    a,d                      ; byte 1
                and   #0F
                ld    c,a
                rrca
                rrca
                rrca
                rrca
                or    c
                and   b
br_pp1          xor   0
                xor   (hl)
br_m1           and   0
                xor   (hl)
                ld    (hl),a
                inc   hl
br_j2           jr    $+2
                ld    a,e                      ; byte 2
                and   #F0
                ld    c,a
                rrca
                rrca
                rrca
                rrca
                or    c
                and   b
br_pp2          xor   0
                xor   (hl)
br_m2           and   0
                xor   (hl)
                ld    (hl),a
br_rowdone
                pop   hl
                call  row_next
                jr    nz,dg_row
                ret

; dg_exp: A = pixels in one nibble -> A = those pixels in both Mode 1 bit planes.
dg_exp
                ld    c,a
                rrca
                rrca
                rrca
                rrca
                or    c
                ret

; --- State ---------------------------------------------------------------
tc_x            db    0            ; text byte column (start of text)
tc_y            db    0            ; text top line
txt_xorb        db    0            ; pen byte XOR paper byte (the paper is patched in)
; #196: the per-draw / per-glyph renderer scratch below is relocated to the low-RAM
; pool (#14BC..#14CC) - all set-before-use within one text draw, label-accessed only,
; so they cost 0 resident image bytes (freeing room for the bootsplash; gbkern.asm:153).
dc_px           equ   #14C2        ; pixel-X cursor while drawing
dc_gp           equ   #14C4        ; current glyph row pointer

; --- Font geometry (cached from the loaded font header) ------------------
font_glyphs     dw    0            ; glyph data base (font buffer + 16)
font_first      db    32           ; first char code
font_w          db    6            ; width in pixels
font_h          db    8            ; height in rows
font_covmask    db    #FC          ; #FF << (8 - width)
