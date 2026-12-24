; kernel/msx_run.asm - run a .COM from Files, then start GEOBENCH again (#559).
;
; GB_EXIT tears GEOBENCH down as usual; with a name in MSX_RUN_NAME the kernel
; then copies this monitor just below the DOS's BDOS entry and jumps to it
; (kernel/boot_msx.asm, msx_run_launch). For that one program it does what
; COMMAND2 does for every transient:
;   - copies the BDOS page head (xx00..xx08, the JP at xx06) to its own first
;     bytes and points #0006 there, so the program's TPA ends below it;
;   - points the warm-boot jump (the JP that #0000 reaches) at its return entry:
;     every way out of a program arrives there (RET, JP 0, _TERM0, _TERM, an
;     abort or Ctrl-STOP - NEXTOR.SYS drops the abort routines and jumps to 0);
;   - _FORKs, sets PROGRAM, loads NAME.COM from the current folder (Files'
;     folder) at #0100 and runs it, with blank FCBs and an empty tail.
; On return it puts both vectors back, _JOINs (the child's files are closed and
; its RAM segments freed) and reloads GBMSX.COM, whose full path COMMAND left in
; PROGRAM when GEOBENCH started, from its own folder: the desktop comes back as
; after a fresh start, which re-reads GEOBENCH.CFG and the shortcuts.
; GBMSX.COM gets "/Rhh" in its tail, hh being the DOS error code the program
; ended with (or why it could not start, e.g. .NORAM when it is too big): it
; explains a real error as COMMAND2 would and waits for a key, so the
; program's last screen can be read before the desktop comes back.
;
; The monitor is position-independent by page only: build_kernel_msx.sh
; assembles it at #0000 and at #0100 (MR_ORG), and msx_run_launch copies the
; first image adding the target page to each byte where the two differ - the
; high bytes of the monitor's own addresses. The build checks that every such
; byte differs by exactly one.

                include "../lib/msx/bios.inc"
                include "../lib/msx/glue.inc"

_STROUT         equ   #09
MR_PAGES        equ   3                       ; as in kernel/boot_msx.asm

                org   MR_ORG

mr_head         ds    9                       ; the BDOS page head: +6 = the program's BDOS
                jp    mr_setup                ; +9: from the kernel
mr_back_entry   jp    mr_back                 ; +12: the warm-boot hook

mr_setup        ld    sp,mr_stack             ; (the kernel copied us with IRQs off: the
                ei                            ;  old stack lies under our top page)
                ld    hl,(#0006)              ; xx06: the BDOS entry GEOBENCH had
                ld    (mr_bdos),hl
                ld    l,0
                ld    de,mr_head
                ld    bc,9
                ldir
                ld    a,(MSX_MOUSE)           ; the glue lies in the program's TPA
                ld    (mr_mouse),a
                ld    hl,mr_s_prog            ; GEOBENCH's own "D:\DIR\GBMSX.COM"
                ld    de,mr_gbpath
                ld    b,mr_gbpath_end-mr_gbpath
                ld    c,_GENV
                call  BDOS
                or    a
                jr    nz,mr_nopath
                ld    a,(mr_gbpath)
                or    a
                jr    nz,mr_hook
mr_nopath       ld    hl,mr_gbdef             ; none: the boot drive's root
                ld    de,mr_gbpath
                ld    bc,mr_gbdef_end-mr_gbdef
                ldir
                ld    a,(MSX_BOOT_DOS)
                add   a,'A'
                ld    (mr_gbpath),a

mr_hook         ld    hl,(#0001)              ; #0000 is JP xx03, and xx03 JP <re-boot>
                inc   hl
                ld    e,(hl)
                inc   hl
                ld    d,(hl)
                ld    (mr_boot),de
                ld    de,mr_back_entry
                ld    (hl),d
                dec   hl
                ld    (hl),e
                ld    hl,mr_head+6            ; the program's BDOS entry, just below us
                ld    (#0006),hl
                ld    hl,#00FF                ; no child process yet, no error
                ld    (mr_parent),hl          ; (mr_err follows mr_parent)
                ld    c,_FORK
                call  BDOS
                or    a
                jp    nz,mr_fail
                ld    a,b
                ld    (mr_parent),a

                ld    c,_CURDRV               ; PROGRAM = "D:\CWD\NAME.COM", as COMMAND
                call  BDOS                    ; sets it
                add   a,'A'
                ld    hl,mr_path
                ld    (hl),a
                inc   hl
                ld    (hl),':'
                inc   hl
                ld    (hl),92
                inc   hl
                ld    (hl),0
                push  hl
                ex    de,hl
                ld    b,0
                ld    c,_GETCD
                call  BDOS
                pop   hl
mr_end1         ld    a,(hl)
                or    a
                jr    z,mr_end2
                inc   hl
                jr    mr_end1
mr_end2         dec   hl
                ld    a,(hl)
                inc   hl
                cp    92
                jr    z,mr_cat
                ld    (hl),92
                inc   hl
mr_cat          ex    de,hl
                ld    hl,MSX_RUN_NAME
                ld    bc,13
                ldir
                ld    hl,mr_s_prog
                ld    de,mr_path
                ld    c,_SENV
                call  BDOS

                ld    de,mr_path              ; load the program at #0100
                ld    a,1                     ; read only
                ld    c,_DOPEN
                call  BDOS
                or    a
                jp    nz,mr_fail
                call  mr_read
                jp    nz,mr_fail              ; unreadable or empty
                ld    de,mr_head-#0100
                sbc   hl,de
                ld    a,#DE                   ; .NORAM: it filled the TPA, too big
                jp    z,mr_fail

                ld    hl,#005C                ; blank FCBs at #5C/#6C, empty tail at #80
                ld    b,#25
                xor   a
mr_zero         ld    (hl),a
                inc   hl
                djnz  mr_zero
                ld    a,' '
                ld    hl,#005D
                call  mr_blank
                ld    l,#6D
                call  mr_blank
                ld    de,#0080
                ld    c,_SETDTA
                call  BDOS
                xor   a
                ld    (#0003),a
                ld    c,_CURDRV
                call  BDOS
                ld    (#0004),a
                ld    de,0
                ld    c,_DEFAB
                call  BDOS
                ld    de,0
                ld    c,_DEFER
                call  BDOS
                ld    sp,mr_head              ; the program's stack: the top of its TPA
                ld    hl,0
                push  hl                      ; so its RET is a JP 0
                jp    #0100

; mr_read: B = handle from _DOPEN. Read up to all of the TPA at #0100, close.
; Returns Z with HL = bytes read, NZ on an error (.EOF for an empty file).
mr_read         ld    a,b
                ld    (mr_handle),a
                ld    de,#0100
                ld    hl,mr_head-#0100
                ld    c,_READ
                call  BDOS
                push  af
                push  hl
                ld    a,(mr_handle)
                ld    b,a
                ld    c,_DCLOSE
                call  BDOS
                pop   hl
                pop   af
                or    a
                ret

mr_blank        ld    b,11
mr_blank1       ld    (hl),a
                inc   hl
                djnz  mr_blank1
                ret

mr_fail         ld    (mr_err),a              ; the program could not start
mr_back         ld    sp,mr_stack             ; the program has ended, one way or another
                ei
                ld    hl,(#0001)              ; the warm boot back to COMMAND's re-load
                inc   hl
                ld    de,(mr_boot)
                ld    (hl),e
                inc   hl
                ld    (hl),d
                ld    hl,(mr_bdos)
                ld    (#0006),hl
                ld    a,(mr_parent)
                cp    #FF
                jr    z,mr_joined
                ld    b,a
                ld    c,_JOIN
                call  BDOS
                ld    a,(mr_err)
                or    a
                jr    nz,mr_joined
                ld    a,b                     ; the code the program ended with
                ld    (mr_err),a
mr_joined       ld    hl,mr_s_prog
                ld    de,mr_gbpath
                ld    c,_SENV
                call  BDOS
                ld    de,mr_gbpath            ; reload GBMSX.COM
                ld    a,1
                ld    c,_DOPEN
                call  BDOS
                or    a
                jr    nz,mr_dead
                call  mr_read
                jr    nz,mr_dead

                ld    hl,mr_gbpath            ; its folder becomes current: GBMSX opens
                ld    d,h                     ; GEOBENCH.CFG and GBMSX6/7.COM by name
                ld    e,l
mr_find         ld    a,(hl)
                or    a
                jr    z,mr_found
                inc   hl
                cp    92
                jr    nz,mr_find
                ld    d,h                     ; DE = just past the last backslash
                ld    e,l
                jr    mr_find
mr_found        ld    hl,mr_gbpath+3          ; keep the root's backslash ("D:\")
                or    a
                sbc   hl,de
                jr    z,mr_cut
                dec   de
mr_cut          xor   a
                ld    (de),a
                ld    de,mr_gbpath
                ld    c,_CHDIR
                call  BDOS
                ld    a,(mr_gbpath)
                and   #DF
                sub   'A'
                ld    e,a
                ld    c,_SELDSK
                call  BDOS

                ld    hl,#0081                ; GBMSX /Rhh, plus /M if the mouse was on
                ld    (hl),'/'
                inc   hl
                ld    (hl),'R'
                inc   hl
                ld    a,(mr_err)
                push  af
                rrca
                rrca
                rrca
                rrca
                call  mr_nib
                pop   af
                call  mr_nib
                ld    a,(mr_mouse)
                or    a
                jr    z,mr_tail
                ld    (hl),'/'
                inc   hl
                ld    (hl),'M'
                inc   hl
mr_tail         ld    (hl),0
                ld    a,l
                sub   #81
                ld    (#0080),a
                ld    hl,(mr_bdos)
                ld    l,0
                ld    sp,hl
                ld    hl,0
                push  hl
                jp    #0100

mr_dead         ld    de,mr_msg               ; no GEOBENCH to go back to: COMMAND
                ld    c,_STROUT
                call  BDOS
                ld    c,_TERM0
                jp    BDOS

mr_nib          and   #0F                     ; one upper-case hex digit to (HL)+
                add   a,#90
                daa
                adc   a,#40
                daa
                ld    (hl),a
                inc   hl
                ret

mr_s_prog       db    "PROGRAM",0
mr_gbdef        db    "A:",92,"GBMSX.COM",0
mr_gbdef_end
mr_msg          db    "No GBMSX.COM",13,10,"$"
mr_img_end                                    ; the rest needs no initial bytes

mr_bdos         ds    2
mr_boot         ds    2
mr_parent       ds    1
mr_err          ds    1                       ; set with mr_parent: keep it next
mr_handle       ds    1
mr_mouse        ds    1
mr_path         ds    3+64+1+13
mr_gbpath       ds    64                      ; longer: .ELONG, use the boot root
mr_gbpath_end
                ds    40
mr_stack
mr_end
                assert mr_end-MR_ORG<=MR_PAGES*256,"msx_run monitor too big for MR_PAGES"

                if MR_ORG
                save  "MSXRUN1.BIN",MR_ORG,mr_img_end-MR_ORG
                else
                save  "MSXRUN0.BIN",MR_ORG,mr_img_end-MR_ORG
                endif
