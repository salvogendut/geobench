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
                ; As Steady Eddy's start does: clear every VDP buffer
                ; (VDP---Buffered-Commands-API.md, command 2, id 65535), with
                ; no sprite reset, then a mode neither desktop resolution
                ; uses. A sprite or mouse cursor left showing one of the
                ; buffers must not hang the VDP.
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
                ifdef CLOBBER_RESET
                ; Quit as Steady Eddy's Esc does: restart MOS. Nothing that
                ; called this program survives, only the card's files.
                rst #00
                endif
                pop ix
                pop iy
                db #21,0,0,0
                ret
stub_end
                ifdef CLOBBER_VDP
vdp_text        db 23,0,#a0,#ff,#ff,2 ; clear all buffers
                db 22,3               ; MODE 3: 640x240, 64 colours
                db 23,1,1             ; text cursor on
                db 17,128,12          ; black paper, CLS
vdp_end
                endif
