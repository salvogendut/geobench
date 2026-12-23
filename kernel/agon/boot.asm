; Standalone MOS program, running Z80 code in the user segment.
; RASM is a Z80 assembler. The mode prefixes below apply to the immediately
; following instruction: LIS for mixed-mode MOS calls/return, LIL for full
; register saves and absolute addressing through MOS's 24-bit sysvars pointer.
LIS             equ #49
LIL             equ #5b
LOGO_W          equ 176
LOGO_H          equ 176
PIC_SIZE        equ 14 + LOGO_W/4 * LOGO_H
DESK_PATH       equ #3a20                ; effects.h; Files' MOS-program marker
RUN_TOKEN       equ #b547                ; kernel/agon/launch.asm
BITMAP_ID       equ #4742
POINTER_ID      equ #4744
                include "../../lib/gbapp.inc"
PREEMPTIVE      equ 0
                include "../lowram.inc"
                include "input.inc"
                include "../../build/agon/ist.inc"

                org 0
                jp start
                assert $ == AG_WAIT_INPUT
                jp input_wait
                assert $ == AG_LOAD_CALC
                jp read_calc_at
                assert $ == AG_POLL_HELD
                jp input_held
                assert $ == AG_LOAD_PREVIEW
                jp read_preview
                jp fx_call           ; SDCC: A = operation, A = result
                jp themed_desktop
                jp pointer_plot      ; apply a new cursor hotspot without moving the hit point
                assert $ == AG_POINTER_PX
                dw pointer_x          ; pointer x in pixels, for drag thresholds
                assert $ == AG_FULLSCREEN
                db 0                  ; set while gb_agon_fullscreen holds the screen
                assert $ == AG_CHANGE_VIDEO
                jp guest_video        ; workspace has saved its guests and removed all layers
; The space before MOS's header holds input_wait's fullscreen gates: the guest
; gets every typed key, arrows too, and the hidden pointer stays where it was.
; Left types 8 as Backspace does, so it arrives as AG_KEY_LEFT instead.
fs_keys         ld hl,AG_FULLSCREEN   ; A = ASCII, E = VK
                bit 0,(hl)
                jp z,input_arrows
                cp 8
                jr nz,fs_typed
                ld a,e
                cp 132                ; fabgl::VK_BACKSPACE
                ld a,8
                jr z,fs_typed
                ld a,AG_KEY_LEFT
fs_typed        jp input_return
fs_pointer      ld a,(AG_FULLSCREEN)
                or a
                ret nz
                jp keyboard_pointer
                defs #40-$
                db "MOS",0,0          ; header v0, run in Z80 mode
start
                ld (entry_sp),sp
                ld sp,#ff00           ; MOS supplies an ADL stack, not a Z80 stack
                db LIL
                push ix
                db LIL
                push iy
                ld hl,gesture_image
                ld de,#f240
                ld bc,gesture_end-gesture_image
                ldir
                ld hl,drop_image
                ld de,#f700
                ld bc,drop_end-drop_image
                ldir
                ld hl,runtime_image
                ld de,GB_KERNEL
                ld bc,runtime_end-runtime_image
                ldir
                ld hl,files_image
                ld de,AG_FILES
                ld bc,files_end-files_image
                ldir
                ld hl,system_image
                ld de,AG_SYSTEM
                ld bc,system_end-system_image
                ldir
                ld hl,probe_image
                ld de,AG_PROBE
                ld bc,probe_end-probe_image
                ldir
                db LIL,#2a
                dw 10
                db #0b                ; LD.LIL HL,(&B000A): LAUNCH.MOD's token
                ld de,RUN_TOKEN
                xor a
                ld (DESK_PATH),a      ; no MOS program to run (launch.asm)
                sbc hl,de
                jr nz,run_alone
                db LIL,#22
                dw 10
                db #0b                ; take it: a later start from MOS runs alone
                inc a
run_alone       ld (under),a
                ld hl,fx_path
                call AG_SYSTEM+12
                cp 9
                jr nz,file_error_fx
                ld a,3
                call AG_SYSTEM+60    ; fourth backing page holds the Settings renderer
                call read_logo
                jp nz,file_error
                jr fx_ready
file_error_fx   ld hl,fx_error
                ld bc,fx_error_end-fx_error
                jp startup_error
fx_ready
                ifdef AGON_VGA
                ld a,1                ; compatibility launcher: default without AGON.CFG
                else
                xor a
                endif
                call AG_SYSTEM+81     ; load saved settings, including requested mode
                ld a,8
                call mos
                db LIL
                ld a,(ix+#27)
                ld (restore_mode),a   ; restore original MOS mode even after several changes
                xor a
                ld (WM_NWIN),a
                ld (AG_FILEMODE),a
                call enter_video
                jr wait_key
change_video    call read_logo        ; leave old display intact on failure
                jr z,release_display
                ld a,(AG_VGA)
                ld (AG_WANT_VGA),a
                ld hl,logo_error
                ld bc,logo_error_end-logo_error
                jp vdu
release_display call AG_FILES+33      ; release old glyphs and icons before resetting VDP
enter_video     call configure_video
                call upload_logo
                ld a,(WM_NWIN)        ; read_logo borrowed the active guest page
                or a
                ld a,(#17e6)
                call nz,AG_SYSTEM+63  ; restore it before fx_call snapshots the page
                ld hl,16
                ld (pointer_x),hl
                ld (pointer_y),hl
                call input_init
                xor a
                ld (AG_YBASE),a
                ld (AG_HHI),a
                call AG_FILES+36     ; initialise the VDP icon cache
                call AG_WM           ; start with no saved window backgrounds
                call load_icons
                ld a,8
                call fx_call
                call themed_desktop
                jp AG_SYSTEM         ; draw the top bar in the new mode
toggle_logo     xor 1
                ld (visible),a
                call themed_desktop
                jr wait_key
paint
                call vdu
wait_key        call video_pending
                call nz,change_video
                call AG_WAIT_INPUT
                cp 27
                jp z,leave
                cp ' '
                jr nz,desktop_key
                ld a,16              ; FX_PRESS: same hit test as the workspace
                call fx_call
                or a
                jr z,wait_key
                cp 5
                jp z,open_manager
                cp 13                ; moved or removed
                jr z,restore_desktop
                cp 12
                jr nz,open_shortcut
                ld a,'T'
                jr accessory
open_shortcut   or #80               ; start ws_run with a pending open
                ld (AG_FILEMODE),a
                ld a,3
                ld (APP_NPAGES),a
                call GB_INIT
                jr restore_desktop
desktop_key     and #df
                cp 'S'
                jr z,accessory
                cp 'T'
                jr z,accessory
                cp 'V'
                jr z,accessory
                cp 'F'
                jp z,open_manager
                cp 'B'
                jr z,open_files
                cp 'C'
                jr z,open_calc
                cp 'W'
                jr nz,wait_key
                ld a,(visible)
                jp toggle_logo
accessory       call AG_SYSTEM+6
                jp wait_key
open_calc       call read_calc
                jr nz,app_error
                call GB_INIT          ; single-app dispatcher; returns after close
restore_desktop
                ld a,(DESK_PATH)      ; 1: Files closed to run a MOS program
                dec a
                jp z,run_program
                call video_pending    ; all document windows have now closed
                jr nz,wait_key
                call themed_desktop
                ld hl,status_line
                ld bc,setup_end-status_line
                call vdu
                jp wait_key
app_error       ld hl,calc_error
                ld bc,calc_error_end-calc_error
                jp paint
open_files      xor a
files_loop      push af
                ld hl,files_setup
                ld bc,files_setup_end-files_setup
                call vdu
                pop af
                call AG_FILES         ; SDCC: A = mode, DE = path or NULL
                ld a,d
                or e
                jr z,close_files
                ex de,hl
                call read_calc_at
                ld a,2
                jr nz,files_loop
                call GB_INIT
                ld a,1
                jr files_loop
close_files     ld bc,#0810           ; browser rectangle, x in 4-pixel columns
                ld de,#40a8
                xor a
                call GB_FILL
                jr restore_desktop
themed_desktop  ld a,(visible)
                ld (#1e7e),a
                ld a,6
                call fx_call
                or a
                jr z,desktop_disk
                ld hl,plot_logo
                ld bc,plot_end-plot_logo
                call vdu
desktop_disk    ld a,15              ; FX_ICONS, always after the logo
                jp fx_call
load_icons      ld a,(icons_loaded)
                or a
                ret nz
                ld hl,ist_path
                ld de,#2000
                ld bc,IST_SIZE
                ld ix,IST_CRC
                call read_checked
                ret nz
                ld a,1
                ld (icons_loaded),a
                ret
open_manager    call load_icons
                ld a,(icons_loaded)
                or a
                jr z,manager_error
                ld hl,manager_path
                call AG_SYSTEM+12
                cp 1
                jr nz,manager_error
                call AG_FILES+3      ; new File Manager starts at the MOS root
                ld a,3
                ld (APP_NPAGES),a
                ld a,1
                ld (WM_NWIN),a
                ld (AG_FILEMODE),a
                call GB_INIT
                xor a
                ld (AG_FILEMODE),a
                call AG_FILES+27     ; an enumeration can finish on a match
                jp restore_desktop
manager_error   ld hl,fm_error
                ld bc,fm_error_end-fm_error
                jp paint
; Files has loaded LAUNCH.MOD with the program (kernel/agon/launch.asm). Leave
; as for MOS, then hand over: return to the launcher that started us, or let
; it take MOS's RUN frame from here.
run_program     ld (DESK_PATH),a      ; A = 0: taken
                ld hl,self_path
                ld de,#300            ; its SELF: what to start again
                ld bc,self_end-self_path
                call AG_FILES+69
                call shutdown
                ld a,(under)
                or a
                jr nz,leave_mos       ; the launcher runs it when we return
                db LIL
                pop iy
                db LIL
                pop ix
                ld sp,(entry_sp)
                db LIL,#c3
                dw 0
                db #0b                ; JP.LIL &B0000
leave           call shutdown
leave_mos       ld hl,0
                jr return_mos
shutdown        ld a,9
                call fx_call
                call AG_KEY_OFF      ; clear MOS's keyboard vector, stop any worker
                call AG_FILES+33     ; discard bitmap buffers owned by this run
                ld hl,cleanup
                ld bc,cleanup_end-cleanup
                jp vdu
file_error
                ld hl,error_text
                ld bc,error_end-error_text
startup_error   call vdu
                ld hl,1
return_mos
                db LIL
                pop iy
                db LIL
                pop ix
                ld sp,(entry_sp)
                db LIS
                ret

mos             db LIS
                rst #08
                ret

fx_call         equ #80cb
vdu             db LIS
                rst #18
                ret

; Load exactly the canonical logo, not an arbitrary-size bitmap. The extra
; byte detects oversized files. No graphics state is touched on failure.
read_logo
                ld hl,logo_path
                ld de,picture
                ld bc,PIC_SIZE
                call read_exact
                ret nz
                ld hl,picture
                ld de,logo_header
                ld b,14
check_header    ld a,(de)
                cp (hl)
                ret nz
                inc de
                inc hl
                djnz check_header
                ret

; HL = absolute filename, DE = destination, BC = expected size. Reserve one
; extra byte at the destination to distinguish an oversized file.
read_exact      push bc
                push de
                ld c,1                ; FA_READ
                ld a,#0a              ; mos_fopen
                call mos
                pop hl
                db LIL,#11,0,0,0     ; LD.LIL DE,0 before the 16-bit pop
                pop de
                or a
                jr z,read_missing
                ld c,a
                push de
                inc de
                ld a,#1a              ; mos_fread: C=handle, DE=actual count
                call mos
                ld a,#0b              ; mos_fclose preserves DE
                call mos
                pop hl
                or a
                sbc hl,de
                ret
read_missing    ld a,1
                or a
                ret

; CRC-16/CCITT-FALSE. This is a compatibility check, not a security boundary.
read_preview    ld hl,preview_path
                call AG_SYSTEM+12
                cp 2
                ret
read_calc       ld hl,calc_path
read_calc_at    call AG_SYSTEM+12
                or a
                ret
read_checked    push ix
                push bc
                push de
                call read_exact
                pop hl
                pop bc
                pop ix
                ret nz
                ld de,#ffff
crc_byte        ld a,(hl)
                inc hl
                xor d
                ld d,a
                push bc
                ld b,8
crc_bit         sla e
                rl d
                jr nc,crc_next
                ld a,d
                xor #10
                ld d,a
                ld a,e
                xor #21
                ld e,a
crc_next        djnz crc_bit
                pop bc
                dec bc
                ld a,b
                or c
                jr nz,crc_byte
                push ix
                pop hl
                sbc hl,de
                ret

; Stream one VDP buffer block, converting just one scanline at a time.
; Pen zero is transparent over the desktop blue. The remaining three pens
; are opaque white, black and red in Agon's ABGR2222 byte order.
upload_logo
                ld hl,upload_start
                ld bc,upload_end-upload_start
                call vdu
                ld hl,picture+14
                ld a,LOGO_H
next_row        push af
                ld de,row_buf
                ld b,LOGO_W/4
next_byte       ld c,(hl)
                inc hl
                push bc
                ld b,4
next_pixel      bit 7,c
                jr z,low_clear
                ld a,#ff
                bit 3,c
                jr z,store
                ld a,#c3
                jr store
low_clear       xor a
                bit 3,c
                jr z,store
                ld a,#c0
store           ld (de),a
                inc de
                sla c
                djnz next_pixel
                pop bc
                djnz next_byte
                push hl
                ld hl,row_buf
                ld bc,LOGO_W
                call vdu
                pop hl
                pop af
                dec a
                jr nz,next_row
                ld hl,define_bitmap
                ld bc,define_end-define_bitmap
                jp vdu

calc_path       db "/GBENCH/CALC.APP",0
preview_path    db "/GBENCH/PICVIEW.APP",0
manager_path    db "/GBENCH/FILEMGR.APP",0
ist_path        db "/GBENCH/DEFAULT.IST",0
logo_header     db "GBPC",2,1
                dw LOGO_W,LOGO_H
                db 1,26,0,6
screen_setup    db 22,9
                db 23,1,0             ; hide text cursor
                db 17,132,12          ; blue paper, CLS
                db 17,135,17,0,31,0,0
                db " GEOBENCH                    AgonLight2 "
; Leave the bottom-right character untouched: printing there scrolls the VDP.
status_line     db 17,132,17,7,31,0,AG_STATUS_ROW," F: Files  C: Calc  W: Wall  Esc: MOS  "
setup_end
files_setup     db 31,0,AG_STATUS_ROW," Arrows: pointer  Space: click  Esc    "
files_setup_end
calc_error      db 31,0,AG_STATUS_ROW," CALC.APP missing or invalid; C: retry "
calc_error_end
fm_error        db 31,0,AG_STATUS_ROW," Missing/invalid FILEMGR.APP or IST    "
fm_error_end
upload_start    db 23,0,#a0
                dw BITMAP_ID
                db 2                  ; discard any previous block
                db 23,0,#a0
                dw BITMAP_ID
                db 0
                dw LOGO_W*LOGO_H
upload_end
define_bitmap   db 23,27,#20
                dw BITMAP_ID
                db 23,27,#21
                dw LOGO_W,LOGO_H
                db 1                  ; RGBA2222
define_end
plot_logo       db 23,27,#20
                dw BITMAP_ID
                db 23,27,3
                dw 0,0               ; centred by configure_video
plot_end
cleanup         db 23,27,12,23,27,15,23,27,7,0,23,27,5
                db 23,0,#a0
                dw POINTER_ID
                db 2,23,0,#89,3,0,0,23,0,#89,1,23,0,#c0,1
                db 23,0,#a0
                dw BITMAP_ID
                db 2,22
restore_mode    db 0
                db 23,1,1             ; restore visible MOS prompt
cleanup_end
entry_sp        dw 0
visible         db 1
icons_loaded    db 0
under           db 0                  ; started by LAUNCH.MOD
                include "input.asm"
                assert $ <= AG_WM
                defs AG_WM-$
                incbin "../../build/agon/window.bin"
                include "video.asm"
logo_path       db "/PICS/LOGO.PIC",0
fx_path         db "/GBENCH/DESKFX.MOD",0
self_path
                ifdef AGON_VGA
                db "/GBVGA.BIN",0
                else
                db "/GEOBENCH.BIN",0
                endif
self_end
error_text      db "GEOBENCH: missing or invalid /PICS/LOGO.PIC",13,10
error_end
fx_error        db "GEOBENCH: FX error",13,10
fx_error_end
runtime_image   incbin "../../build/agon/runtime.bin"
runtime_end
files_image     incbin "../../build/agon/files.bin"
files_end
system_image
                ifdef AGON_SESSION_TEST
                incbin "../../build/agon/session/system.bin"
                else
                incbin "../../build/agon/system.bin"
                endif
system_end
probe_image
                ifdef AGON_TASK_PROBE
                incbin "../../build/agon/task_probe.bin"
                else
                incbin "../../build/agon/worker.bin"
                endif
probe_end
gesture_image   incbin "../../build/agon/gesture.bin"
gesture_end
drop_image
                ifdef AGON_SESSION_TEST
                incbin "../../build/agon/session/drop.bin"
                else
                incbin "../../build/agon/drop.bin"
                endif
drop_end
                assert drop_end < GB_KERNEL
                assert gesture_end < GB_KERNEL
                assert probe_end < GB_KERNEL
; The bootstrap is live below the app-visible low-RAM contracts. The temporary
; runtime image is copied before those contracts or the PIC scratch are used.
                assert runtime_image < #1000
                assert system_end < GB_KERNEL
                assert AG_SYSTEM+system_end-system_image <= #e700
                assert AG_FILES+files_end-files_image <= #a000
                assert #2000+IST_SIZE <= #3500 ; document path and MOS FILINFO follow
picture         equ #4000            ; live guests must be in their backing slots before read_logo
row_buf         equ picture+PIC_SIZE+1
                assert GB_KERNEL+runtime_end-runtime_image <= AG_FILES
                assert row_buf+LOGO_W <= GB_KERNEL
