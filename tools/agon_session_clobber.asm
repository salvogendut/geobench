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
