; Experimental Z80-mode moslet, loaded by MOS at B0000, not at 40000.
; All C workspace and SPS stay in B0000..B7FFF. MOS owns SPL.
        .module session_entry
        .globl _sup_test, _sup_address, _sup_buffer, _sup_length
        .globl _sup_handle, _sup_mode, _sup_info
        .area _CODE
        jp start
        .ifdef LIVE_SESSION
        .globl _sup_suspend
        .ds 5
        .db 0xc3
        .dw yield_adl
        .db 0x0b
        .ds 52
        .else
        .ds 61
        .endif
        .ascii "MOS"
        .db 0,0
start:
        .db 0xed,0x6e            ; LD A,MB
        cp #0x0b
        jr z,resident
        ld hl,#21               ; Invalid executable placement, no RAM touched
        .db 0x49
        ret
resident:
        ld (entry_sp),sp
        ld sp,#0x7f00
        .db 0x5b
        push ix
        .db 0x5b
        push iy
        ld hl,#0x6000
        ld de,#0x6001
        ld bc,#0x1bff
        ld (hl),#0
        ldir
        call _sup_test
        .db 0x5b
        pop iy
        .db 0x5b
        pop ix
        ld sp,(entry_sp)
        ld hl,#0
        .db 0x49
        ret
entry_sp: .dw 0

_sup_open::
        ld hl,(_sup_buffer)
        ld a,(_sup_mode)
        ld c,a
        ld a,#0x0a
        jr mos
_sup_close::
        ld a,(_sup_handle)
        ld c,a
        ld a,#0x0b
        jr mos
_sup_stat::
        ld hl,#_sup_info
        ld de,(_sup_buffer)
        ld a,#0x96
        jr mos
_sup_seek::
        ; Offset is a number, NOT a pointer in MB. Preserve all 32 bits.
        .db 0x5b,0x2a
        .dw _sup_address
        .db 0x0b
        ld a,(_sup_address+3)
        ld e,a
        ld a,(_sup_handle)
        ld c,a
        ld a,#0x1c
        jr mos
_sup_read::
        ld a,#0x1a
        jr transfer
_sup_write::
        ld a,#0x1b
transfer:
        push af
        .db 0x5b,0x11,0,0,0
        ld de,(_sup_length)
        ld hl,(_sup_buffer)
        ld a,(_sup_handle)
        ld c,a
        pop af
        ; SDCC returns uint16 in DE, as does MOS fread/fwrite.
mos:
        .db 0x5b
        push ix
        .db 0x5b
        push iy
        .db 0x49
        rst 0x08
        .db 0x5b
        pop iy
        .db 0x5b
        pop ix
        ret

_sup_memory_read::
        call addresses
        jr copy
_sup_memory_write::
        call addresses
        .db 0x5b
        ex de,hl
copy:
        .db 0x5b,0xed,0xb0
        ret
addresses:
        .db 0x5b,0x2a
        .dw _sup_address
        .db 0x0b
        .db 0x5b,0x11,0,0,0x0b
        ; A 16-bit LD DE,(nn) clears DEU. Set the bytes separately so the
        ; destination stays in the supervisor's physical B segment.
        ld a,(_sup_buffer)
        ld e,a
        ld a,(_sup_buffer+1)
        ld d,a
        .db 0x5b,0x01,0,0,0
        ld bc,(_sup_length)
        ret
_sup_print::
        ld bc,#0
        xor a
        .db 0x49
        rst 0x18
        ret
_sup_vdu::                      ; HL = bytes in this segment, DE = count
        ld b,d
        ld c,e
        .db 0x49
        rst 0x18
        ret
_sup_screen_mode::              ; A = sysvar_scrMode (MOS 1.04 onwards)
        .db 0x5b
        push ix
        ld a,#8                 ; mos_sysvars: IXU:IX
        .db 0x49
        rst 0x08
        .db 0x5b
        ld a,0x27(ix)
        .db 0x5b
        pop ix
        ret
_sup_child::
        ; MOS load rewrites DEU with MB for a Z80 caller. Enter ADL with
        ; MB=0 so the child really loads at 40000, never over this moslet.
        .db 0x5b,0xcd
        .dw child_adl
        .db 0x0b
        ret
child_adl:
        push ix
        push iy
        xor a
        .db 0xed,0x6d
        .db 0x21
        .dw child_path
        .db 0x0b
        .db 0x11,0,0,4
        .db 0x01,0,0,7
        ld a,#1
        .db 0x5b,0xcf
        or a
        jr nz,child_done
        .db 0x21
        .dw run_text
        .db 0x0b
        ld a,#0x10
        .db 0x5b,0xcf
child_done:
        ld c,a
        ld a,#0x0b
        .db 0xed,0x6d
        ld a,c
        pop iy
        pop ix
        .db 0x49,0xc9
child_path: .asciz "/CLOBBER.BIN"
run_text: .asciz "run &40000"

        .ifdef LIVE_SESSION
; Launch GEOBENCH directly: MOS's internal RUN trampoline is shared, so a
; nested RUN must not replace the outer Z80 CALL.IS/RET trampoline.
_sup_desktop::
        .db 0x5b,0xcd
        .dw desktop_adl
        .db 0x0b
        ret
desktop_adl:
        push ix
        push iy
        .db 0x21,0,0,0,0x40,0x39 ; HL = SPS
        .db 0x22
        .dw supervisor_sp
        .db 0x0b
        .db 0x21,0,0,0,0x39      ; HL = SPL, recovery if restore fails
        .db 0x22
        .dw supervisor_spl
        .db 0x0b
        xor a
        .db 0xed,0x6d
        .db 0x21
        .dw desktop_path
        .db 0x0b
        .db 0x11,0,0,4,0x01,0,0,4
        ld a,#1
        .db 0x5b,0xcf
        or a
        jr nz,desktop_done
        ld a,#4
        .db 0xed,0x6d
        .db 0x40,0x31,0,0       ; entry frame at FFFE, above GEOBENCH's FF00 stack
        .db 0x49,0xcd,0,0       ; CALL.LIS 0000 in segment 4
        xor a
desktop_done:
        ld c,a
        ld a,#0x0b
        .db 0xed,0x6d
        .db 0x2a
        .dw supervisor_sp
        .db 0x0b
        .db 0x40,0xf9          ; restore supervisor SPS
        ld a,c
        pop iy
        pop ix
        .db 0x49,0xc9

; Entered by CALL.LIL at the workspace input boundary, keyboard vector off.
; Keep the suspended guest's short stack in its checkpointed segment, and
; switch to the supervisor short stack before running any C or disk I/O.
yield_adl:
        push ix
        push iy
        .db 0x21,0,0,0,0x40,0x39
        .db 0x22
        .dw guest_sp
        .db 0x0b
        ld a,#0x0b
        .db 0xed,0x6d
        .db 0x2a
        .dw supervisor_sp
        .db 0x0b
        .db 0x40,0xf9
        .db 0x49,0xcd
        .dw suspend_z80
        or a
        jr z,restore_failed
        .db 0x2a
        .dw guest_sp
        .db 0x0b
        ld a,#4
        .db 0xed,0x6d
        .db 0x40,0xf9
        pop iy
        pop ix
        .db 0x49,0xc9
restore_failed:
        ; Abandon the damaged guest context. Never RET into partial RAM.
        .db 0x2a
        .dw supervisor_spl
        .db 0x0b
        ld sp,hl
        ld a,#1
        jr desktop_done
supervisor_sp: .ds 3
supervisor_spl: .ds 3
guest_sp: .ds 3
desktop_path: .asciz "/GEOBENCH.BIN"
suspend_z80:
        call _sup_suspend
        .db 0x49,0xc9          ; compiled C's plain RET cannot change back to ADL
        .endif
