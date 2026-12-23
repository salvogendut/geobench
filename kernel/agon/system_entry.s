        .module system_entry
        .globl _sys_init, _sys_event, _sys_open, _sys_text_focus
        .globl _ag_load, _ag_handle, _ag_name, _ag_setname, _ag_doc_read, _ag_doc_save, _ag_dialog
        .globl _ws_run, _ws_register, _ws_damage, _ws_close, _ws_key, _ws_request_app, _ws_request_doc
        .area _CODE
        jp _sys_init
        jp _sys_event
        jp _sys_open
        jp pixel_fence          ; compatibility fence, A = byte scanline
        jp _ag_load
        jp _ws_run
        jp _ws_register
        jp _ws_damage
        jp _ws_close
        jp _ws_key
        jp _ws_request_app
        jp _ws_request_doc
        jp get_name
        jp _ag_setname
        jp doc_read
        jp doc_save
        jp dialog
        jp _sys_text_focus
        .globl _ag_path, _ag_files_action
        jp _ag_path             ; a036: active guest's absolute path
        jp _ag_files_action     ; a039: managed Files action
        .globl _sys_probe_visible
        jp _ws_store
        jp _ws_fetch
        jp _sys_probe_visible
        jp 0x3b2c               ; a045: start a pure worker (SDCC: HL=fn, DE=progress)
_ag_worker_stop::
        jp 0x3b23               ; a048: cancel only the focused owner's worker
        .globl _ag_export_pic, _ag_validate_next
        jp _ag_export_pic
        jp _ag_validate_next
        .globl _sys_preferences
        jp _sys_preferences     ; a051: load preferences before entering graphics
        .globl _ag_form_panel, _ag_dismiss
        jp _ag_form_panel       ; a054: capture a guest modal and enable text input
        jp _ag_dismiss          ; a057: restore the captured region
        .globl _ws_menu
        jp _ws_menu             ; a05a: copy this guest's top-bar definition
        .globl _ag_maximize
        jp _ag_maximize         ; a05d: toggle size, retaining the per-guest restore box
        .globl _ag_new, _ag_publish, _ws_path_changed, _ws_path_busy
        jp _ag_stat             ; a060: root-callback-only storage calls
        jp _ag_dopen
        jp _ag_dread
        jp _ag_dclose
        jp _ag_read_open
        jp _ag_new
        jp _ag_close
        jp _ag_read
        jp _ag_write
        jp select_handle
        jp _ag_delete
        jp _ag_publish
        jp _ws_path_changed
        jp _ws_path_busy
        .globl _ag_doc_path
        jp _ag_doc_path         ; a08a: picked Open file / Save target (class 11)
        .globl _ag_drag
        jp _ag_drag             ; a08d: GB_DRAGSTART, HL = 8.3 name; A = 0 for a click
        .globl _sys_fullscreen
        jp _sys_fullscreen      ; a090: the focused guest takes the whole screen
; a093 (AG_KEY_EVENT): MOS's keyboard vector, called in ADL mode from its
; keyboard interrupt with DE(24) at the packet (ASCII, modifiers, VK, down)
; before MOS updates its sysvars. CALL.SIS runs key_event in Z80 mode.
key_stub::
        .db 0x40, 0xcd          ; CALL.SIS key_event
        .dw key_event
        .db 0xc9                ; RET to MOS
; a098 (AG_KEY_OFF): only on the way back to MOS, clear the keyboard vector,
; then stop any worker. A guest close stops its worker (a048) but keeps keys.
key_off::
        .db 0x5b, 0x21, 0, 0, 0 ; LD.LIL HL,0
        ld c,l                  ; C=0: HL is a 24-bit address
        ld a,#0x1d              ; mos_setkbvector
        .db 0x49
        rst 0x08
        jp 0x3b29               ; AG_PROBE+9: worker shutdown
AG_KEYQ = 0x1d44                ; input.inc: count, read, write, 8 x (down, VK, ASCII, mods)
key_event:
        push af
        push bc
        push hl
        .db 0x5b
        push ix                 ; PUSH.LIL: the interrupted IX, all 24 bits
        .db 0x5b
        push de
        .db 0x5b
        pop ix                  ; IX(24) = the packet
        ld hl,#AG_KEYQ
        inc (hl)                ; count the packet as MOS will (vkeycount)
        inc hl
        ld a,(hl)               ; read
        inc hl
        ld c,(hl)               ; write
        sub c
        and #31
        cp #4
        jr z,key_full           ; full: drop this packet
        ld a,c
        add a,#4
        and #31
        ld b,a
        inc hl
        ld a,l
        add a,c
        ld l,a                  ; the entries stay in one page
        .db 0x5b
        ld a,3(ix)              ; LD.LIL: down
        ld (hl),a
        inc hl
        .db 0x5b
        ld a,2(ix)              ; VK
        ld (hl),a
        inc hl
        .db 0x5b
        ld a,0(ix)              ; ASCII
        ld (hl),a
        inc hl
        .db 0x5b
        ld a,1(ix)              ; modifiers: Shift may be up when this is read
        ld (hl),a
        ld a,b
        ld (AG_KEYQ+2),a        ; publish the entry
key_full:
        .db 0x5b
        pop ix
        pop hl
        pop bc
        pop af
        .db 0x49
        ret                     ; RET.L
select_handle:
        ld (_ag_handle),a
        ret
get_name:
        call _ag_name
        ex de,hl
        ret
doc_read:
        call _ag_doc_read
        ld b,d
        ld c,e
        ret
doc_save:
        call _ag_doc_save
        rrca                    ; bool -> saved in carry
        ret
dialog:
        call _ag_dialog
        ld c,a
        ld b,#0
        ret
_ws_input::
        .ifdef SESSION_TEST
        jp session_input
        .area _DROP
session_input:
        call 0x0003
        cp #25                  ; Ctrl-Y: private supervisor test card only
        ret nz
        .db 0x5b
        push ix
        call key_off
        .db 0x5b,0xcd,8,0,0x0b
        ld a,#8
        .db 0x49
        rst 0x08
        .db 0x5b
        ld a,0x19(ix)
        call 0x3b33             ; restore keyboard callback, not the desktop
        .globl _sys_session_resume
        call _sys_session_resume
        .db 0x5b
        pop ix
        ld a,#253
        ret
        .area _CODE
        .else
        jp 0x0003
        .endif
_ws_entry::  jp 0x4000
_ws_chrome:: jp 0x80c0
_ws_footer:: jp 0x80c3
_ws_error::  jp 0x80c6
_ws_target:: jp 0x8818
_ws_document:: jp 0x882a
_ws_selected:: jp 0x882d
; 16 KiB pages starting at MB+1. Pages 0..3 hold guests and DESKFX,
; 4..9 are private guest RAM; 10/11 cache the two network module images.
_ws_fetch::
        call page_addresses
        jr copy_page
_ws_store::
        call page_addresses
        .db 0x5b
        ex de,hl
copy_page:
        .db 0x5b,0x01,0,0x40,0,0x5b,0xed,0xb0
        ret
page_addresses:
        rrca
        rrca
        ld b,a
        and #0xc0
        ld (backing+2),a
        ld a,b
        and #3
        ld b,a
        .db 0xed,0x6e           ; LD A,MB
        ld (active+3),a
        inc a
        add a,b
        ld (backing+3),a
        .db 0x5b
backing: .db 0x21,0,0,0
        .db 0x5b
active:  .db 0x11,0,0x40,0
        ret
_ag_create_new::
        ld c,#6                 ; FA_CREATE_NEW | FA_WRITE
        jr ag_open
_ag_read_open::
        ld c,#1
ag_open:ld a,#0x0a
        jr ag_mos
_ag_read::
        ld a,#0x1a
        jr ag_io
_ag_write::
        ld a,#0x1b
; SDCC supplies a 16-bit count, but MOS consumes the full 24-bit DE.
ag_io:  push de
        .db 0x5b,0x11,0,0,0
        pop de
        push af
        ld a,(_ag_handle)
        ld c,a
        pop af
        jr ag_mos
_ag_close::
        ld c,a
        ld a,#0x0b
        jr ag_mos
_ag_rename::
        ld a,#6
        jr ag_mos
_ag_delete::
        ld a,#5
        jr ag_mos
_ag_mkdir::
        ld a,#7
        jr ag_mos
_ag_stat::
        ld a,#0x96
        jr ag_mos
_ag_dopen::
        ld a,#0x91
        jr ag_mos
_ag_dread::
        ld a,#0x93
        jr ag_mos
_ag_dclose::
        ld a,#0x92
ag_mos: .db 0x5b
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
_sys_send::
        ld b,d
        ld c,e
        .db 0x49
        rst 0x18
        ret
_sys_rtc::
        ld a,#0x12
        jr mos
mos:    .db 0x49
        rst 0x08
        ret
_layer_open::
        jp 0x0903
_layer_click::
        jp 0x0906
_layer_close::
        jp 0x0909

; Synchronous point query for MOS 2.x as well as 3.x. The tick deadline
; prevents a VDP with no response from trapping the desktop in the saver.
pixel_fence:
        ld l,a
        ld h,#0
_saver_pixel::
        ld (pixel_y),hl
        ld hl,#319
        ld a,(0x17eb)
        or a
        jr z,pixel_width
        ld hl,#639
pixel_width:
        ld (pixel_x),hl
        .db 0x5b
        push ix
        ld a,#8
        .db 0x49
        rst 0x08
        .db 0x5b
        res 2,4(ix)
        ld hl,#pixel_query
        ld bc,#7
        .db 0x49
        rst 0x18
        .db 0x5b
        ld b,0(ix)
pixel_wait:
        .db 0x5b
        bit 2,4(ix)
        jr nz,pixel_ready
        halt
        .db 0x5b
        ld a,0(ix)
        sub b
        cp #100
        jr c,pixel_wait
        ld a,#255
        jr pixel_done
pixel_ready:
        .db 0x5b
        ld a,0x16(ix)
pixel_done:
        .db 0x5b
        pop ix
        ret
pixel_query:
        .db 23,0,0x84
pixel_x: .dw 319
pixel_y: .db 0,0
