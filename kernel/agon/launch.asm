; LAUNCH.MOD: runs a MOS program for GEOBENCH, then starts GEOBENCH again.
; ADL code for &B0000, the moslet area, which GEOBENCH never uses: it survives
; the program and each new GEOBENCH at &40000. It has no MOS header, so MOS's
; RUN refuses it. Files or the Shell loads it and fills its mailbox
; (ag_run_prepare in kernel/agon/files_entry.s); the Shell adds the program's
; arguments, the folder to run it in and itself, to be reopened (ag_shell_run,
; apps/shell/agon_io.h); with no program, the arguments are a MOS command
; (*COMMAND in the Shell). GEOBENCH then closes in one of two ways:
;  - started from MOS, it jumps to adopt with MOS's RUN frame still on the
;    stacks, and quit returns to MOS through that frame;
;  - started from here (RUN_TOKEN), it returns, with the action set.
; MOS starts GEOBENCH, a Z80-mode program, with CALL.IS: the low 16 bits of
; the return address go on the Z80 stack in GEOBENCH's segment, where a big
; program overwrites them. adopt keeps them at FRAME; quit puts them back and
; returns in Z80 mode, the only RET.L that reads them there.
; Between programs the state lives on the stack, at FRAME and in the mailbox,
; past the end of this file: loading it again while it runs changes nothing
; but the Shell's request (ARGS..), zero in the file, so each load clears it.
; A program that resets the Agon (RST 0) comes back only through autoexec.
; RASM assembles Z80 code: the macros give ADL's 3-byte operands.
BASE            equ #b0000
RUN_TOKEN       equ #b547             ; also in boot.asm
SELF            equ #300              ; GEOBENCH's own path, 32 bytes
PROG            equ #320              ; the program's path, 256 bytes
DIR             equ #420              ; its folder; later MOS's error text
FRAME           equ #520              ; MOS's Z80 stack: SPS and MB, then the
                                      ; return address MOS's CALL.IS left there
CMD             equ #530              ; "run &40000 " and ARGS, for mos_oscli

                macro IMM24 value
                dw ({value}) & #ffff
                db ({value}) >> 16
                mend
                macro LD_HL value
                db #21
                IMM24 {value}
                mend
                macro LD_DE value
                db #11
                IMM24 {value}
                mend
                macro LD_BC value
                db #01
                IMM24 {value}
                mend
                macro CALL24 addr
                db #cd
                IMM24 BASE+{addr}
                mend
                macro JP_NZ addr
                db #c2
                IMM24 BASE+{addr}
                mend
                macro JP_Z addr
                db #ca
                IMM24 BASE+{addr}
                mend
                macro LD_A_MEM addr
                db #3a
                IMM24 BASE+{addr}
                mend
                macro LD_MEM_A addr
                db #32
                IMM24 BASE+{addr}
                mend
                macro LD_MEM_HL addr
                db #22
                IMM24 BASE+{addr}
                mend
                macro MOS                     ; RST.LIL #08: API call A
                db #5b,#cf
                mend

                org 0
                db #c3                        ; jp adopt
                IMM24 BASE+adopt
                db "GBRL",1                   ; magic and version, checked by Files
                db 0
                assert $ == 10
token           dw 0                          ; RUN_TOKEN while GEOBENCH starts
                db 0
                assert $ == 13
action          db 0                          ; 1: run PROG
                defs 2

adopt           push ix                       ; MOS's RUN needs IX and IY back
                push iy
                LD_HL 0
                db #40,#39                    ; ADD.SIS HL,SP: MOS's Z80 stack
                LD_MEM_HL FRAME
                db #ed,#6e                    ; LD A,MB: GEOBENCH's segment
                LD_MEM_A FRAME+2
                db #2a                        ; LD HL,(FRAME)
                IMM24 BASE+FRAME
                db #ed,#17                    ; LD DE,(HL): the return address,
                db #ed,#53                    ; which a big program overwrites
                IMM24 BASE+FRAME+3
                xor a
                db #ed,#6d                    ; LD MB,A: MOS sees an ADL caller
program         xor a
                LD_MEM_A action
                LD_A_MEM PROG                 ; no program: ARGS is a MOS
                or a                          ; command from the Shell
                JP_Z command
                LD_HL BASE+PROG               ; DIR = PROG up to its last '/'
                LD_DE BASE+DIR
                push de
                pop ix
dir_copy        ld a,(hl)
                ld (de),a
                cp '/'
                jr nz,dir_next
                push de
                pop ix
dir_next        inc hl
                inc de
                or a
                jr nz,dir_copy
                push ix
                pop hl
                LD_DE BASE+DIR
                sbc hl,de                     ; carry is clear after OR A
                jr nz,dir_cut
                inc ix                        ; a file at the root keeps "/"
dir_cut         ld (ix+0),a
                LD_HL BASE+DIR
                LD_A_MEM WORKDIR
                or a
                jr z,go_cd                    ; from Files: programs find their
                LD_HL BASE+WORKDIR            ; files beside them; from the
go_cd           ld a,#03                      ; Shell, its folder, as at MOS's
                MOS                           ; prompt (mos_cd)
                LD_HL BASE+PROG
                LD_DE #40000
                LD_BC BASE-#40000             ; never over this code
                ld a,#01                      ; mos_load
                MOS
                or a
                jr nz,failed
                db #2a                        ; LD HL,(&40040)
                IMM24 #40040
                LD_DE "M"+"O"*256+"S"*65536
                sbc hl,de
                ld a,21                       ; MOS: "Invalid executable"
                jr nz,failed
                LD_HL BASE+run_text           ; RUN hands the program what
                LD_DE BASE+CMD                ; follows the address, as MOS's
                LD_BC 10                      ; prompt does what follows its
                ldir                          ; name
                ld a,' '
                ld (de),a
                inc de
                LD_HL BASE+ARGS
                LD_BC ARGS_LEN                ; the last byte is always 0
                ldir
                LD_HL BASE+CMD
oscli           ld a,#10                      ; mos_oscli: RUN, Z80 or ADL mode
                MOS
                or a
                jr z,pause                    ; its last screen stays readable
                ld e,a                        ; the program's own error code
                push de
                jr report
command         LD_HL BASE+WORKDIR
                ld a,#03                      ; mos_cd: the Shell's folder
                MOS
                LD_HL BASE+ARGS
                jr oscli
failed          ld e,a                        ; a MOS error: name the program
                push de
                LD_HL BASE+cannot_text
                CALL24 say
                LD_HL BASE+PROG
                CALL24 say
report          LD_HL BASE+newline
                CALL24 say
                pop de
                LD_HL BASE+DIR
                LD_BC 128
                ld a,#0f                      ; mos_getError: E's message
                MOS
                LD_HL BASE+DIR
                CALL24 say
pause           LD_HL 0
                ld c,l
                ld a,#1d                      ; mos_setkbvector: drop a left hook
                MOS
                LD_HL BASE+press_text
                CALL24 say
                ld a,#08                      ; mos_sysvars: IX
                MOS
                push ix
                pop iy                        ; IY: the sysvars, the time at +0
                ld a,#1e                      ; mos_getkbmap: IX = 16 bytes, a bit
                MOS                           ; per key held
                ld c,(iy+0)
held            ld a,(iy+0)                   ; centiseconds
                sub c
                cp 200                        ; wait at most 2 s for the key that
                jr nc,wait_key                ; ended the program to come up, or
                push ix                       ; its repeat would answer at once
                pop hl
                ld b,16
                xor a
held_or         or (hl)
                inc hl
                djnz held_or
                or a
                jr nz,held
wait_key        xor a                         ; mos_getkey: the next key press
                MOS
                LD_HL BASE+root
                ld a,#03                      ; mos_cd
                MOS
                LD_HL BASE+SELF
                LD_DE #40000
                LD_BC BASE-#40000
                ld a,#01                      ; mos_load GEOBENCH
                MOS
                or a
                jr nz,lost
                LD_HL RUN_TOKEN
                LD_MEM_HL token
                LD_HL BASE+run_text
                ld a,#10                      ; GEOBENCH takes the token
                MOS
                LD_HL 0
                LD_MEM_HL token
                LD_A_MEM action
                or a
                JP_NZ program                 ; Files asked for another one
quit            push hl                       ; MOS's error code
                db #2a                        ; LD HL,(FRAME)
                IMM24 BASE+FRAME
                db #ed,#5b                    ; LD DE,(FRAME+3)
                IMM24 BASE+FRAME+3
                ld (hl),e                     ; the return address again
                inc hl
                ld (hl),d
                dec hl
                db #40,#f9                    ; LD.SIS SP,HL: MOS's Z80 stack
                dec hl
                ld (hl),#c9                   ; RET.LIS, just below the frame:
                dec hl                        ; MOS's CALL.IS wants its return
                ld (hl),#49                   ; in Z80 mode
                LD_MEM_HL resume+2
                LD_A_MEM FRAME+2
                db #ed,#6d                    ; LD MB,A
                pop hl
                pop iy
                pop ix
resume          db #40,#c3                    ; JP.SIS to it: back to MOS
                dw 0
                db 0                          ; the third byte LD_MEM_HL writes
lost            LD_HL BASE+lost_text
                CALL24 say
                LD_HL BASE+SELF
                CALL24 say
                LD_HL BASE+newline
                CALL24 say
                LD_HL 0
                jr quit

say             LD_BC 0                       ; HL: zero-terminated text
                xor a
                db #5b,#df                    ; RST.LIL #18
                ret

run_text        db "run &40000",0
root            db "/",0
cannot_text     db 13,10,"GEOBENCH cannot run ",0
lost_text       db 13,10,"GEOBENCH cannot start again: ",0
newline         db 13,10,0
press_text      db 13,10,"Press a key to return to GEOBENCH",0
; The Shell's request (files_entry.s copies its 192 bytes to ARGS).
                assert $ <= #240
                defs #240-$
ARGS_LEN        equ 80                        ; the Shell's line is 79 at most
ARGS            defs ARGS_LEN                 ; the program's arguments
WORKDIR         defs 48                       ; the folder to run it in
REOPEN          defs 64                       ; the app GEOBENCH then reopens
                assert ARGS == #240 && WORKDIR == #290 && REOPEN == #2c0
                assert $ == SELF
