; Load the diagnostic outside its reserved segment. It must return error 21
; before clearing workspace or writing RAM/files. This wrapper returns zero
; only for that expected refusal, allowing the test autoexec to continue.
                macro PTR label
                dw {label}
                db 4
                mend
                org 0
                db #c3
                PTR start
                defs #40-$
                db "MOS",0,1
start           push ix
                push iy
                db #21
                PTR path
                db #11,0,0,5
                db #01,0,#80,0
                ld a,1
                db #5b,#cf
                or a
                jr nz,failed
                db #21
                PTR command
                ld a,#10
                db #5b,#cf
                cp 21
                jr nz,failed
                db #21,0,0,0
                jr finished
failed          db #21,1,0,0
finished        pop iy
                pop ix
                ret
path            db "/MISLOAD.BIN",0
command         db "run &50000",0
