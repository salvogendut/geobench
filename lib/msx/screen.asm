; Compile-time MSX video backend selector. Only the selected driver is resident.
                ifdef MSX_SCREEN7
                include "screen7.asm"
                else
                include "screen6.asm"
                endif

; --- VRAM save-under (#538) --------------------------------------------------
; save_block/restore_block with sb_buf = 0 (GB_SCRATCH) keep the pixels in VRAM
; instead of RAM: one HMMM copies the rectangle to or from a fixed scratch origin
; at (0, VSCRATCH_Y), the start of page 1. GEOBENCH never displays page 1 or keeps
; anything there (the sprite tables are in page 0, both modes). The copy is raw
; VRAM, so it is lossless and needs no Screen 7 repacking, and the CPU carries on
; while the VDP works: every primitive waits for CE before it touches VRAM.
; The origin is fixed, so a caller may restore somewhere other than it saved (the
; File Manager scrolls that way). There is one scratch area; its users (dropdowns,
; the icon-drag ghost, File Manager scrolling) never overlap.
; Both modes are 512 pixels wide with 4-pixel byte columns, so pixel x = col * 4.
VSCRATCH_Y      equ   256

sb_vsave
                call  vs_geom                 ; HL = x pixels, DE = y
                ld    (vs_sx),hl
                ld    (vs_sy),de
                ld    hl,0
                ld    (vs_dx),hl
                ld    hl,VSCRATCH_Y
                ld    (vs_dy),hl
                jr    vs_go
sb_vrestore
                call  vs_geom
                ld    (vs_dx),hl
                ld    (vs_dy),de
                ld    hl,0
                ld    (vs_sx),hl
                ld    hl,VSCRATCH_Y
                ld    (vs_sy),hl
vs_go
                call  vdp_wait_ce
                ld    a,32                    ; R#17 = 32, autoincrement -> R#32..R#46
                ld    c,17
                call  vdp_reg
                di
                ld    hl,vs_sx
                ld    bc,#0F00|VDP_IND        ; B = 15 bytes, C = indirect data port
vs_out          outi
                jr    nz,vs_out
                ei
                ret

; vs_geom: NX/NY = sb_w*4 x sb_h; HL = sb_x*4, DE = sb_y.
vs_geom
                ld    a,(sb_w)
                ld    l,a
                ld    h,0
                add   hl,hl
                add   hl,hl
                ld    (vs_nx),hl
                ld    a,(sb_h)
                ld    l,a
                ld    h,0
                ld    (vs_ny),hl
                ld    a,(sb_y)
                ld    e,a
                ld    d,h
                ld    a,(sb_x)
                ld    l,a
                add   hl,hl
                add   hl,hl
                ret

; HMMM register block (streamed to R#32..R#46)
vs_sx           dw    0                       ; R32-33 SX
vs_sy           dw    0                       ; R34-35 SY
vs_dx           dw    0                       ; R36-37 DX
vs_dy           dw    0                       ; R38-39 DY
vs_nx           dw    0                       ; R40-41 NX
vs_ny           dw    0                       ; R42-43 NY
                db    0                       ; R44 CLR (unused by HMMM)
                db    0                       ; R45 ARG: right/down, VRAM to VRAM
                db    #D0                     ; R46 HMMM

; xor_block: invert a D x E byte rectangle at (B, C) with one LMMV in XOR mode, no
; clip - the GB_XOR frame edges (k_xframe). Colour 3 swaps pens 0<->3 and 1<->2 like
; the CPC's CPL, and a second pass restores the pixels.
xor_block
                ld    l,b
                ld    h,0
                add   hl,hl
                add   hl,hl
                ld    (vc_dx),hl
                ld    l,c
                ld    h,0
                ld    (vc_dy),hl
                ld    l,d
                ld    h,0
                add   hl,hl
                add   hl,hl
                ld    (vc_nx),hl
                ld    l,e
                ld    h,0
                ld    (vc_ny),hl
                ld    a,3
                ld    (vc_clr),a
                xor   a
                ld    (vc_arg),a
                ld    a,#83                   ; LMMV, logical operation XOR
                ld    (vc_cmd),a
                jp    vdp_hmmv
