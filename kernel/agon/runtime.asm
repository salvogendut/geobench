; Shared guest ABI, in the MOS program's Z80 segment.
                include "../../lib/gbapp.inc"
PREEMPTIVE      equ 0
                include "../lowram.inc"
                include "input.inc"
                org GB_KERNEL
                jp AG_SYSTEM+15      ; enter the Agon workspace
                defs GB_TEXT-$,#c9
                jp draw_text
                defs GB_DIR1-$,#c9
                jp dir_first
                jp dir_next
                defs GB_POLL-$,#c9
                jp AG_POLL_HELD
                defs GB_FRAME-$,#c9   ; cursor show/hide unnecessary for VDP overlay
                jp draw_frame
                defs GB_GETARG-$,#c9
                jp AG_SYSTEM+36
                defs GB_ICON-$,#c9
                jp icon_full
                jp draw_fill
                defs GB_FSLOAD-$,#c9
                jp AG_SYSTEM+42
                jp AG_SYSTEM+45
                defs GB_GETKEY-$,#c9
                jp AG_SYSTEM+27
                defs GB_MENU-$,#c9
                jp AG_SYSTEM+90
                defs GB_SETNAME-$,#c9
                jp AG_SYSTEM+39
                defs GB_RESTPAR-$,#c9
                jp AG_SYSTEM+21
                defs GB_WMOPEN-$,#c9
                jp AG_SYSTEM+30
                jp AG_SYSTEM+24
                defs GB_ISDIR-$,#c9
                jp AG_FILES+15
                jp AG_FILES+18
                jp AG_FILES+21
                jp entry_name
                jp AG_SYSTEM+141     ; GB_DRAGSTART: Files drag-and-drop
                defs GB_GETDRIVE-$,#c9
                jp no_result         ; single SD volume
                defs GB_WMLAUNCHAS-$,#c9
                jp AG_SYSTEM+33
                defs GB_FSFREE-$,#c9
                jp fs_free
                jp icon_half
                defs GB_CLIPSET-$,#c9
                jp clip_set
                jp clip_get
                jp clip_size
                defs GB_UI-$,#c9
                jp AG_SYSTEM+48
                defs GB_WMMANAGED-$,#c9
                jp AG_SYSTEM+18
                defs GB_NET-$,#c9
                jp browser_module_call ; Agon-only: GB_NET is otherwise unused

; Private calls from the resident workspace, after the public ABI.
                assert $ == #80c0
                jp paint_guest
                jp guest_footer
                jp unsupported
                dw font_data
                assert $ == #80cb
; Synchronous resident service: no polling or worker dispatch while mapped.
; Save the live guest (or boot scratch) and restore it before returning to C.
fx_call         push af
                ld a,(#17e6)
                and 3
                cp 3
                jr nz,fx_slot
                xor a
fx_slot         ld (fx_restore+1),a
                call AG_SYSTEM+60
                pop af
                bit 7,a
                jr nz,module_load
                bit 6,a
                jr nz,module_cached
                push af
                ld a,3
                call AG_SYSTEM+63
                pop af
                call #4000
                push af
                ld a,3
                call AG_SYSTEM+60
fx_restore      ld a,0
                call AG_SYSTEM+63
                pop af
                ret
; $4a/$4b via fx_call select a validated driver in RAM. The caller checks
; the image-valid bit, set by the module only after its first disk load.
module_cached   and 15
                call AG_SYSTEM+63
                jr module_enter
module_load     pop hl
                call AG_SYSTEM+12
                cp 9
                jr nz,module_bad
module_enter    call #4000
                ld a,(#1704)
                jr module_result
module_bad      xor a
module_result   push af
                jr fx_restore
paint_guest     ld a,(AG_FILEMODE)
                or a
                jr z,chrome_done
                call AG_WM+15
chrome_done     jp window_title

; Little-endian rectangle in memory: x,y,w,h -> B,C,D,E.
unpack_rect     ld a,b
                ld b,c
                ld c,a
                ld a,d
                ld d,e
                ld e,a
                ret
window_title    ld a,5
                call #000f
                ld bc,(MW_RECT)
                ld de,(MW_RECT+2)
                call unpack_rect
                inc b
                inc c
                inc c
                inc c
                ld de,#0102           ; white font on black paper
                ld hl,(wnd_title)
                ld a,(hl)
                inc hl
                ld h,(hl)
                ld l,a
                push hl
                call title_right
                pop hl
                jp draw_text_limit

; First column reserved for the controls (leave a column of gutter).
title_right     ld a,(MW_RECT)
                ld hl,MW_RECT+2
                add a,(hl)
                sub 8
                ret

dir_first       call AG_FILES+6
                jr dir_result
dir_next        call AG_FILES+9
dir_result      ex de,hl
                ld a,h
                or l
                ret z
                scf
                ret
entry_name      call AG_FILES+12
                ex de,hl
                ret
no_read         ld bc,0
no_result       xor a
                ret
; GB_FSFREE: HL = free KiB (65535 means at least that), carry set only when
; MOS reports it. ffs_getfree is MOS 3; older MOS answers 23 (not
; implemented) and Fab's host-folder card an error. Unknown is not zero.
; MOS gives free clusters and the cluster size in 512-byte sectors.
fs_free         ld hl,free_drive
                ld de,free_clusters
                ld bc,free_sectors
                ld a,#a2
                db #49               ; RST.LIS 08h
                rst #08
                or a
                ret nz               ; OR cleared the carry
                ld bc,(free_sectors)
                ld a,(free_sectors+2)
                or b
                ret nz               ; a FAT cluster is 1..128 sectors
                ld a,c
                or a
                ret z
                cp 129
                ret nc
                dec a
                and c
                ret nz               ; and a power of two
                ld hl,(free_clusters)
                ld de,(free_clusters+2)
fs_scale        ld a,c               ; 2 sectors make 1 KiB
                cp 2
                jr z,fs_kib
                jr c,fs_half
                srl c                ; half the cluster, twice the count
                add hl,hl
                rl e
                rl d
                jr fs_scale
fs_half         srl d                ; 512-byte clusters
                rr e
                rr h
                rr l
fs_kib          ld a,d
                or e
                jr z,fs_known
                ld hl,#ffff
fs_known        scf
                ret
free_drive      db 0                 ; "": the current volume
free_clusters   ds 4
free_sectors    ds 4
clip_set        ld a,d
                cp 2
                jr c,clip_set_n
                ld de,512
clip_set_n      ld (ag_clip_count),de
                ld b,d
                ld c,e
                ld de,#3e00
                jr clip_move
clip_get        ex de,hl
                ld bc,(ag_clip_count)
                or a
                sbc hl,bc
                jr nc,clip_get_n
                add hl,bc
                ld b,h
                ld c,l
clip_get_n      ld hl,#3e00
clip_move       ld a,b
                or c
                ret z
                push bc
                ldir
                pop bc
                ret
clip_size       ld bc,(ag_clip_count)
                ret
ag_clip_count   dw 0
icon_full       ld e,0
                jr icon_draw
icon_half       ld e,1
icon_draw       ld (AG_ICON_ARGS),a
                ld a,b
                ld (AG_ICON_ARGS+1),a
                ld a,c
                ld (AG_ICON_ARGS+2),a
                ld a,e
                ld (AG_ICON_ARGS+3),a
                jp AG_FILES+30

; Window state and load requests are owned by the resident workspace.
guest_footer    ld a,(AG_FILEMODE)
                or a
                ld hl,app_setup
                jr z,footer
                cp 3
                ld hl,note_setup
                jr z,footer
                cp 10                 ; Shell types too, once its text is clicked
                jr z,footer
                cp 2
                ld hl,pic_setup
                jr z,footer
                cp 6
                ld hl,viewer_setup
                jr z,footer
                cp 5
                ld hl,xaos_setup
                jr z,footer
                cp 7
                ld hl,guest_setup
                jr z,footer
                cp 11                 ; icon editor: fixed-size guest controls
                jr z,footer
                ld hl,fm_setup
                jr footer
unsupported     ld hl,no_handler
footer          push hl
                inc hl
                inc hl
                ld a,(AG_VGA)
                or a
                ld a,29
                jr z,footer_row
                ld a,59
footer_row      ld (hl),a
                pop hl
                ld bc,42             ; TAB + 39 printable columns
                call send
                ld bc,0
                xor a
                ret

send            db #49                ; RST.LIS 18: Z80 caller -> MOS block output
                rst #18
                ret
close_label     db "X",0
app_setup       db 31,0,AG_STATUS_ROW," Calculator   Space: click  Esc: close "
app_setup_end
fm_setup        db 31,0,AG_STATUS_ROW," File Manager  V: view  Space: click   "
pic_setup       db 31,0,AG_STATUS_ROW," Picture preview            Esc: close "
note_setup      db 31,0,AG_STATUS_ROW," Click text to type   Esc: stop typing "
no_handler      db 31,0,AG_STATUS_ROW," Cannot open file on this Agon build   "
xaos_setup      db 31,0,AG_STATUS_ROW," XAOS   +/-: zoom  R: reset  Esc: close"
viewer_setup    db 31,0,AG_STATUS_ROW," Viewer   +/-: zoom         Esc: close "
                assert fm_setup+42 == pic_setup
                assert pic_setup+42 == note_setup
                assert note_setup+42 == no_handler
                assert no_handler+42 == xaos_setup
                assert xaos_setup+42 == viewer_setup
                assert viewer_setup+42 == $
guest_setup     db 31,0,AG_STATUS_ROW," Space: click  Ctrl-W: swap  Esc: close"
                assert guest_setup+42 == $
wnd_title       equ #17e4
                include "draw.asm"

; Browser helper: A=operation, HL=absolute .MOD path, result in A. fx_call
; stores the current guest before ag_load overwrites #4000. Only catalogue
; class 9 is entered, and fx_call restores the guest on load failure too.
browser_module_call
                bit 6,a
                jr nz,module_call_path
                ld (#1700),a
module_call_path
                xor a
                ld (#1704),a
                push hl
                ld a,#80
                jp fx_call
