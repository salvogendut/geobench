; Deliberately destroys 40000..7FFFF, including its original load image.
; Run ONLY on the disposable supervisor diagnostic card.
                org 0
                db #c3
                dw start
                db 4
                defs #40-$
                db "MOS",0,1
start           push iy
                push ix
                ifdef CLOBBER_VDP
                ; As a game's exit does (Steady Eddy: clear all buffers, then
                ; MODE): a mode neither desktop resolution uses, then every
                ; VDP buffer, bitmap and sprite gone, as documented in
                ; VDP---Buffered-Commands-API.md (command 2, id 65535) and
                ; VDP---Bitmaps-API.md (23,27,16).
                db #21
                dw vdp_text
                db 4
                db #01
                dw vdp_end-vdp_text
                db 0
                db #5b
                rst #18
                endif
                ifdef CLOBBER_SCREEN
                ld a,26               ; remove the guest's text viewport
                db #5b
                rst #10
                ld a,17
                db #5b
                rst #10
                ld a,128              ; black text paper
                db #5b
                rst #10
                ld a,12               ; erase framebuffer, retain VDP assets
                db #5b
                rst #10
                endif
                db #21
                dw stub
                db 4
                db #11,0,0,8             ; DE = 80000
                db #01
                dw stub_end-stub
                db 0
                ldir
                db #c3,0,0,8             ; execute outside the wiped range
stub            db #21,0,0,4
                db #11,1,0,4
                db #01,#ff,#ff,3
                ld (hl),#a5
                ldir
                pop ix
                pop iy
                db #21,0,0,0
                ret
stub_end
                ifdef CLOBBER_VDP
vdp_text        db 22,3               ; MODE 3: 640x240, 64 colours
                db 23,0,#a0,#ff,#ff,2 ; clear all buffers
                db 23,27,16           ; reset bitmaps and sprites
                db 23,1,1             ; text cursor on
                db 17,128,12          ; black paper, CLS
vdp_end
                endif
