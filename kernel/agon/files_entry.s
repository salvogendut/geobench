; SDCC's first two pointer arguments already arrive in HL and DE.
        .module files_entry
        .globl _browse, _dir_open, _dir_read, _dir_close, _file_key, _fm_document
        .globl _fm_reset, _fm_first, _fm_next, _fm_raw, _fm_isdir
        .globl _fm_down, _fm_up, _fm_target, _fm_end, _fm_icon, _fm_icons_done, _fm_icons_reset, _fm_text, _send_vdu
        .area _CODE
        jp _browse
        jp _fm_reset
        jp _fm_first
        jp _fm_next
        jp _fm_raw
        jp _fm_isdir
        jp _fm_down
        jp _fm_up
        jp _fm_target
        jp _fm_end
        jp _fm_icon
        jp _fm_icons_done
        jp _fm_icons_reset
        jp _fm_text
        jp _fm_document
        .globl _fm_selected
        jp _fm_selected
        .globl _ag_stamp_y, _ag_text16, _ag_textbw16, _ag_frame16, _ag_grip16, _ag_pointer_line
        jp _ag_stamp_y
        jp _ag_text16
        jp _ag_textbw16
        jp _ag_frame16
        jp _ag_grip16
        jp _ag_pointer_line
        jp _ag_run_prepare      ; 8842: Files runs a MOS program
        jp lil_out              ; 8845: boot names itself to LAUNCH.MOD
        .globl _ag_reopen, _ag_shell_run, _ag_shell_dir
        jp _ag_reopen           ; 8848: boot reopens the Shell after its program
        jp _ag_shell_run        ; 884b: the Shell runs a MOS program
        jp _ag_shell_dir        ; 884e: the Shell takes back its folder
_managed_path:: jp 0xa036
_send_vdu::
        ld b,d
        ld c,e
        .db 0x49
        rst 0x18
        ret
_dir_open::
        ld a,#0x91
        jr mos
_dir_read::
        ld a,#0x93
        jr mos
_dir_close::
        ld a,#0x92
mos:
        .db 0x49
        rst 0x08
        ret
_file_key::
        jp 0x0003               ; AG_WAIT_INPUT in the bootstrap

; A MOS program from Files (kernel/agon/launch.asm): load LAUNCH.MOD at its
; moslet address and give it the path after Files' marker in DESK_PATH. Returns
; A = 0 when the launcher is ready: GEOBENCH must then close at once, because
; the run action is set. Loading it again under a running launcher is safe.
_ag_run_prepare::
        ld hl,#run_load
        ld a,#0x10
        .db 0x49
        rst 0x08                ; mos_oscli
        or a
        ret nz
        call launch_ok
        ret nz
        ld hl,#0x3a21           ; DESK_PATH+1
        ld de,#0x0320           ; PROG
        ld bc,#256
        call lil_out
        inc a
        .db 0x5b,0x32,13,0,0x0b ; LD.LIL (&B000D),A: run
        xor a
        ret
; The Shell runs a MOS program (apps/shell/main.c): as ag_run_prepare, then
; HL's 192 bytes - its arguments, folder and own path - go to launch.asm's
; ARGS, WORKDIR and REOPEN. Returns A = 0 when GEOBENCH must close.
_ag_shell_run::
        push hl
        call _ag_run_prepare
        pop hl
        or a
        ret nz
        ld de,#0x0240           ; ARGS
        ld bc,#192
        jr lil_out
; GEOBENCH starts again after a program the Shell ran: NZ with A = 1 when
; LAUNCH.MOD names an app to reopen, now in DESK_PATH for a shortcut open.
; Taken once: a later start of GEOBENCH from MOS opens nothing.
_ag_reopen::
        call launch_ok
        jr nz,reopen_none
        .db 0x5b,0x3a,0xc0,0x02,0x0b ; LD.LIL A,(&B02C0): REOPEN
        or a
        ret z
        ld hl,#0x3a20           ; DESK_PATH
        ld de,#0x02c0
        ld bc,#64
        call lil_in
        .db 0x5b,0x32,0xc0,0x02,0x0b ; LD.LIL (&B02C0),A: taken
        inc a
        ret
reopen_none:
        xor a
        ret
; The reopened Shell's folder, once: 48 bytes to HL, "" without one.
_ag_shell_dir::
        ld (hl),#0
        push hl
        call launch_ok
        pop hl
        ret nz
        ld de,#0x0290           ; WORKDIR
        ld bc,#48
        call lil_in
        .db 0x5b,0x32,0x90,0x02,0x0b ; LD.LIL (&B0290),A: taken
        ret
; Z when LAUNCH.MOD, version 1, is at &B0000.
launch_ok:
        or a
        .db 0x5b,0x2a,4,0,0x0b  ; LD.LIL HL,(&B0004): "GB"
        ld de,#0x4247
        sbc hl,de
        ld a,h
        or l
        ret nz
        .db 0x5b,0x3a,8,0,0x0b  ; LD.LIL A,(&B0008): version 1
        dec a
        ret
; Copy BC bytes from &B0000+DE to HL in GEOBENCH's segment (lil_in), or from
; HL to &B0000+DE (lil_out). Returns A = 0.
lil_in:
        ld (lil_dst),hl
        ld (lil_src),de
        ld a,#0x0b
        ld (lil_src+2),a
        .db 0xed,0x6e           ; LD A,MB
        ld (lil_dst+2),a
        jr lil_copy
lil_out:
        ld (lil_src),hl
        ld (lil_dst),de
        ld a,#0x0b
        ld (lil_dst+2),a
        .db 0xed,0x6e           ; LD A,MB
        ld (lil_src+2),a
lil_copy:
        ld (lil_len),bc
        .db 0x5b,0x21
lil_src: .db 0,0,0
        .db 0x5b,0x11
lil_dst: .db 0,0,0
        .db 0x5b,0x01
lil_len: .db 0,0,0
        .db 0x5b,0xed,0xb0      ; LDIR.LIL
        xor a
        ret
run_load:
        .ascii "load /GBENCH/LAUNCH.MOD &B0000"
        .db 0
