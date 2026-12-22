; ---------------------------------------------------------------------------
; lib/screen.asm - GEOBENCH direct screen-memory access (Mode 1)
;
; The firmware draws one call per pixel/line, which is far too slow for real
; bitmap icons. These routines write straight to screen RAM instead, so a
; bitmap row is a byte copy rather than a string of firmware calls.
;
; CPC Mode 1 screen (default base #C000, 16 KB):
;   - 320x200, 4 pens, 2 bits per pixel, 4 pixels per byte -> 80 bytes / line.
;   - Lines are interleaved in 8 banks of #800:
;         addr = #C000 + (y AND 7)*#800 + (y >> 3)*80 + xbyte
;   - In-byte pixel encoding (pen = bit0 + 2*bit1):
;         pixel 0: bit7 = pen bit0, bit3 = pen bit1
;         pixel 1: bit6 / bit2
;         pixel 2: bit5 / bit1
;         pixel 3: bit4 / bit0
;     so a byte of one pen p:  p0->#00  p1->#F0  p2->#0F  p3->#FF
;   Bitmaps are stored already encoded in this byte format (the host tool does
;   the encoding), so blitting is a plain memory copy.
;
; Writes to #C000.. always reach screen RAM even with the upper ROM paged in,
; so blitting needs no ROM juggling. (Reading screen RAM, for save-under, will -
; that comes later.)
;
; Requires nothing. Assembled into the consumer; no org.
;
; Interface:
;   D = xbyte (0..79), E = y (0..199) : scr_addr -> HL = screen address
;   blit params in bm_src/bm_x/bm_y/bm_w/bm_h, then call blit_bitmap
; ---------------------------------------------------------------------------

SCREEN_BASE     equ   #C000

; ---------------------------------------------------------------------------
; scr_addr: D = xbyte, E = y -> HL = screen address. Clobbers A, BC; keeps DE.
; (y >> 3) * 80 = (y AND #F8) * 10, at most #780, so its high byte only uses bits
; 0-2 and ORs with #C0 + (y AND 7)*8; adding xbyte (< 80) never carries into bit 3.
scr_addr
                ld    a,e
                and   #F8                     ; 8 * char row
                ld    l,a
                ld    h,0
                add   hl,hl                   ; 16 * char row
                ld    b,h
                ld    c,l
                add   hl,hl
                add   hl,hl                   ; 64 * char row
                add   hl,bc                   ; HL = (y >> 3) * 80
                ld    a,e
                and   7
                add   a,a
                add   a,a
                add   a,a
                or    #C0
                or    h                        ; + #C000 + (y AND 7) * #800
                ld    h,a
                ld    c,d
                ld    b,0
                add   hl,bc                   ; + xbyte
                ret

; ---------------------------------------------------------------------------
; row_next: HL = a screen address -> the same column one line down (+#800, or
; +#C050 - #10000 out of the last line of a character row), then count the row:
; Z set when scr_rows reaches 0. Clobbers A. The row loops below keep their
; pointers in registers and step with this instead of a scr_addr per row (#538).
row_next
                ld    a,h
                add   a,8
                ld    h,a
                jr    nc,rn_count
                ld    a,l
                add   a,#50
                ld    l,a
                ld    a,h
                adc   a,#C0
                ld    h,a
rn_count
                ld    a,(scr_rows)
                dec   a
                ld    (scr_rows),a
                ret

; ---------------------------------------------------------------------------
; blit_bitmap: copy a bm_w x bm_h byte bitmap at (bm_x, bm_y) straight to the
; screen. bm_src points at row-major, already-encoded bytes.
blit_bitmap
                ld    a,(bm_x)               ; cull if fully outside the clip rect, so
                ld    b,a                     ; an icon under a higher window is not drawn
                ld    a,(bm_y)               ; over it during a partial repaint
                ld    c,a
                ld    a,(bm_w)
                ld    d,a
                ld    a,(bm_h)
                ld    e,a
                call  rect_cull
                ret   c
                ld    a,(bm_h)
                ld    (scr_rows),a
                ld    a,(bm_x)
                ld    d,a
                ld    a,(bm_y)
                ld    e,a
                call  scr_addr               ; HL = first screen row
                ld    de,(bm_src)            ; DE = source
bl_loop
                push  hl
                ld    a,(bm_w)
                ld    b,a
                ld    a,(bm_keep)            ; #FF lets the backdrop show through an icon's
                or    a                        ; pen-0 pixels (desktop, #128); #00 = opaque
                jr    z,bl_copy
                ; screen = (screen AND NOT mask) OR icon, where mask has both Mode-1 bit
                ; planes set for every non-pen-0 pixel. Swapping the byte's nibbles and
                ; ORing it back sets exactly that in both halves.
bl_byte
                ld    a,(de)
                ld    c,a
                rrca
                rrca
                rrca
                rrca
                or    c
                cpl
                and   (hl)
                or    c
                ld    (hl),a
                inc   hl
                inc   de
                djnz  bl_byte
                jr    bl_next
bl_copy                                         ; opaque: a straight row copy (#182)
                ld    c,b
                ld    b,0                       ; BC = width
                ex    de,hl
                ldir
                ex    de,hl
bl_next
                pop   hl
                call  row_next
                jr    nz,bl_loop
                ld    (bm_src),de            ; leave bm_src past the bitmap, as before
                ret

; ---------------------------------------------------------------------------
; fill_block: fill an fb_w x fb_h byte rectangle at (fb_x, fb_y) with fb_val.
; (fb_val is a Mode 1 byte: #00 blue, #F0 white, #0F black, #FF red.)
fill_block
                call  clip_fb_copy           ; fbw_* = fb_* clipped to the clip rect
                ret   c                        ; fully outside -> nothing to fill (else w,h >= 1)
                ; Stack fill (#538): each row points SP at its end and PUSHes the fill
                ; byte pair leftwards, two bytes per 3 us instead of one per 8. Enter the
                ; run of 40 PUSHes so it does width/2 of them; an odd first byte is
                ; written directly. Interrupts are off for one row at a time, and come
                ; back on after it only if they were on at entry: callers such as the
                ; repaint-all loop draw with interrupts off and must stay that way.
                ; IFF2 is read twice: an interrupt taken during the first LD A,I makes an
                ; NMOS Z80 report it as off.
                ld    a,i
                jp    pe,fb_iff
                ld    a,i
fb_iff          ld    a,#FB                    ; EI if interrupts were on
                jp    pe,fb_iffset
                xor   a                        ; else NOP
fb_iffset       ld    (fb_ei),a
                ld    a,(fbw_w)
                srl   a                        ; width / 2 PUSHes
                neg
                add   a,40
                ld    l,a
                ld    h,0
                ld    de,fb_pushes
                add   hl,de
                ld    (fb_entry+1),hl
                ld    a,(fbw_h)
                ld    (scr_rows),a
                ld    a,(fbw_x)
                ld    d,a
                ld    a,(fbw_y)
                ld    e,a
                call  scr_addr
                ld    a,(fbw_w)
                ld    c,a
                ld    b,0                      ; BC = width
                ld    a,(fb_val)
                ld    d,a
                ld    e,a                      ; DE = fill byte pair
fbk_loop
                push  hl
                ld    (hl),e                   ; the first byte (the PUSHes redo it when even)
                add   hl,bc                    ; HL = row end
                di
                ld    (fb_sp+1),sp
                ld    sp,hl
fb_entry        jp    fb_pushes                ; patched: into the PUSH run
fb_pushes
                repeat 40
                push  de
                rend
fb_sp           ld    sp,0                     ; patched: the real stack
fb_ei           ei                             ; patched: EI or NOP
                pop   hl
                call  row_next
                jr    nz,fbk_loop
                ret

                if BACKDROP_TILE
; fill_pattern: like fill_block, but fills with the 16x16 backdrop tile at BD_TILE
; (16 rows x 4 Mode-1 bytes) instead of a constant, phased off ABSOLUTE screen x,y so
; adjacent fills line up (the desktop backdrop + every WM damage-repair use it). The
; tile byte for screen (x,y) is BD_TILE[(y & 15)*4 + (x & 3)]. Same clip as fill_block.
fill_pattern
                call  clip_fb_copy           ; fbw_* = fb_* clipped to the clip rect
                ret   c                        ; fully outside -> nothing to fill
                ld    a,(fbw_h)
                ld    (fb_rows),a
                ld    a,(fbw_y)
                ld    (fb_cy),a
fp_row
                ; tile offset = (fb_cy & 15)*4 + (fbw_x & 3); saved across scr_addr.
                ld    a,(fb_cy)
                and   15
                add   a,a
                add   a,a
                ld    c,a
                ld    a,(fbw_x)
                and   3
                add   a,c
                ld    (fp_off),a
                ld    a,(fbw_x)              ; HL = screen addr for (fbw_x, fb_cy)
                ld    d,a
                ld    a,(fb_cy)
                ld    e,a
                call  scr_addr
                ; DE = tile byte ptr = BD_TILE + offset. The row base (BD_TILE 4-aligned +
                ; a *4 offset) has low 2 bits 0, and a tile row never crosses a 256-byte
                ; page, so the column phase wraps by masking E's low 2 bits.
                ld    a,(fp_off)
                ld    e,a
                ld    d,0
                push  hl
                ld    hl,BD_TILE
                add   hl,de
                ld    d,h
                ld    e,l                      ; DE = tile ptr
                pop   hl                       ; HL = screen
                ld    a,(fbw_w)
                ld    b,a                      ; B = byte count
fp_col
                ld    a,(de)                  ; tile byte -> screen byte
                ld    (hl),a
                inc   hl
                inc   e                        ; advance the tile ptr; wrap every 4 bytes
                ld    a,e
                and   3
                jr    nz,fp_nw
                dec   e
                dec   e
                dec   e
                dec   e                        ; back to the start of this 4-byte tile row
fp_nw
                djnz  fp_col
                ld    a,(fb_cy)
                inc   a
                ld    (fb_cy),a
                ld    a,(fb_rows)
                dec   a
                ld    (fb_rows),a
                jr    nz,fp_row
                ret
fp_off          defb  0                        ; tile offset for the current row (scratch)
                endif

                include "screen_clip.asm"    ; clip_fb_copy + rect_cull (shared with lib/msx/, #287)

; ---------------------------------------------------------------------------
; save_block / restore_block: copy a sb_w x sb_h byte rectangle at (sb_x, sb_y)
; between the screen and a RAM buffer (sb_buf) - the basis for cursor/sprite
; save-under.
;
; READING screen RAM is shadowed by the upper ROM at #C000, so save_block pages
; the upper ROM out around the reads (DI + Gate Array ROM/mode register: #8D =
; mode 1, upper ROM off + lower ROM off; #85 = mode 1, upper ROM on + lower ROM
; off). WRITING always reaches RAM, so restore_block needs none of that.
;
; The ROM/mode byte MUST keep the lower ROM OFF (bit2 set) - GEOBENCH runs with
; low RAM visible at #0000-#3FFF (cursor sprite at CUR_LOW=#1500, FAT scratch,
; etc.). The old #89/#81 cleared bit2, paging the firmware LOWER ROM over that
; low RAM (the #152 "#7F81 also enabled the lower ROM" gotcha). It was usually
; masked because a deferred interrupt fired after EI and reset the banking before
; the caller read low RAM - but a SHORT save_block (a bottom-clipped cursor, just
; 1-2 rows) finishes too fast for that, so the composite then read firmware bytes
; as the sprite = garbage on the pointer's top rows near the screen bottom.

; xor_block: invert a D x E byte rectangle at (B, C), no clip - the GB_XOR frame
; edges (k_xframe). CPL swaps pens 0<->3 and 1<->2, so a second pass restores the
; screen. Reads screen RAM, so the upper ROM is paged out around it as in save_block.
xor_block
                ld    a,e
                ld    (scr_rows),a
                ld    a,d
                ld    (xb_w+1),a
                ld    d,b
                ld    e,c
                call  scr_addr               ; HL = screen
                di
                ld    bc,#7F8D               ; upper ROM off + lower ROM off (mode 1)
                out   (c),c
xb_row          push  hl
xb_w            ld    b,0
xb_col          ld    a,(hl)
                cpl
                ld    (hl),a
                inc   hl
                djnz  xb_col
                pop   hl
                call  row_next
                jr    nz,xb_row
                ld    bc,#7F85               ; upper ROM back on (lower ROM stays off)
                out   (c),c
                ei
                ret

save_block
                di
                ld    bc,#7F8D               ; upper ROM off + lower ROM off (mode 1)
                out   (c),c
                xor   a                        ; NOP: copy screen -> buffer
                call  sb_copy
                ld    bc,#7F85               ; upper ROM back on (lower ROM stays off)
                out   (c),c
                ei
                ret

restore_block
                ld    a,#EB                    ; EX DE,HL: copy buffer -> screen
; sb_copy: one LDIR per row between the screen (HL) and sb_buf (DE). A is patched
; in around the LDIR: NOP saves, EX DE,HL swaps the direction to restore.
sb_copy
                ld    (sb_dir1),a
                ld    (sb_dir2),a
                ld    a,(sb_h)
                ld    (scr_rows),a
                ld    a,(sb_x)
                ld    d,a
                ld    a,(sb_y)
                ld    e,a
                call  scr_addr               ; HL = screen
                ld    de,(sb_buf)            ; DE = buffer
sb_row
                push  hl
sb_dir1         nop
                ld    a,(sb_w)
                ld    c,a
                ld    b,0
                ldir
sb_dir2         nop                             ; restore: DE = the advanced buffer again
                pop   hl
                call  row_next
                jr    nz,sb_row
                ret

; --- Blit parameters / scratch -------------------------------------------
; #196: relocated to the low-RAM scratch pool (#14A4..) - all write-before-read per
; blit, label-accessed only, so they cost 0 resident image bytes (see gbkern.asm:153).
bm_src          equ   #14A4        ; source bitmap pointer (advanced by blit)
bm_x            equ   #14A6        ; destination x in bytes (0..79)
bm_y            equ   #14A7        ; destination y (0..199)
bm_w            equ   #14A8        ; width in bytes
bm_h            equ   #14A9        ; height in rows
scr_rows        equ   #14AA        ; row_next's counter: rows left in the current blit/fill/copy
bm_keep         equ   #14AD        ; #FF = pen-0 transparent (desktop), #00 = opaque (#182)

; --- fill_block parameters / scratch -------------------------------------
; #196: fb_x/y/w/h relocated to low RAM (#14B8..) - set before every fill (via fill_xywh
; or k_backdrop) and re-read on reuse, exactly as in resident RAM; label-accessed only.
fb_x            equ   #14B8        ; x in bytes
fb_y            equ   #14B9        ; y line
fb_w            equ   #14BA        ; width in bytes
fb_h            equ   #14BB        ; height in rows
fb_val          db    0            ; Mode 1 fill byte
fb_rows         equ   #14AE        ; #196: relocated to low RAM (fill loop scratch)
fb_cy           equ   #14AF        ; #196: relocated to low RAM

; --- clip rectangle (issue #45 phase 4) ----------------------------------
; fill_block clips its rect to this window before drawing, so a partial repaint
; (a moved/closed window's damage area) only erases inside that area - the rest of
; the screen is untouched, so unchanged windows/icons don't flicker. Default =
; whole screen (no clipping). The WM narrows it around a repaint, then resets it.
clip_x          equ   #1338        ; clip rect, byte col / line / byte-w / lines
clip_y          equ   #1339
clip_w          equ   #133A
clip_h          equ   #133B
fbw_x           equ   #14B0        ; #196: fill_block's clipped working rect, relocated to low
fbw_y           equ   #14B1        ; RAM (computed per fill from fb_* + clip; write-before-read)
fbw_w           equ   #14B2
fbw_h           equ   #14B3

; --- save_block / restore_block parameters / scratch ---------------------
sb_x            db    0            ; rectangle x in bytes
sb_y            db    0            ; rectangle y
sb_w            db    0            ; width in bytes
sb_h            db    0            ; height in rows
sb_buf          dw    0            ; RAM buffer pointer
