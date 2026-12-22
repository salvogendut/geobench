; kernel/modules.asm - shared PAGE_DATA module dispatchers.

; k_ui (GB_UI #80AE): the paged dialog service (#142). The caller has marshalled its
; request into the low-RAM UI_* block; page in PAGE_DATA, load the GBUI module to
; DATA_MODTOP (#6000, above font+icons), raise UI_MODAL (so the dialog's own gb_poll
; loop doesn't dispatch top-bar clicks into the now-swapped-out app), CALL it to render
; + write UI_RES, then restore. Returns BC = UI_RES for the C trampoline. The dialog is
; modal: this call blocks until the user picks/cancels.
; run_data_module: the shared PAGE_DATA module loader (#238). HL = 11-byte module name.
; Save the caller's page and fs_load_* request, map PAGE_DATA, load the named module
; to DATA_MODTOP (#6000) from the boot drive, restore fs_load_* for the module's own
; operation, CALL it, restore the page. CF set = loaded (NC = missing). One copy
; instead of three (GB_UI + GB_NET + the floppy-write stub) - reclaims the resident
; bytes the net hook needs.
run_data_module
                ifdef PLATFORM_MSX
                ; MSX: the File Manager runs GBAPICK once per visible APP icon, and each
                ; disk load costs ~0.25 s on Nextor. Keep it while nothing else has
                ; replaced it in PAGE_DATA: it rebuilds its buffers on every call.
                push  hl
                ld    de,gbapick_modname
                ld    b,11
rdm_cmp         ld    a,(de)
                cp    (hl)
                jr    nz,rdm_other
                inc   de
                inc   hl
                djnz  rdm_cmp
                pop   de                      ; DE = name, as below
                ld    a,(rdm_apick)
                or    a
                jr    z,rdm_apload
                ld    a,(bank_cur)
                push  af
                LD_A_PAGE_DATA
                call  bank_set
                jr    rdm_call
rdm_other       pop   de
                xor   a
                ld    (rdm_apick),a           ; another module takes PAGE_DATA
                jr    rdm_go
rdm_apload      inc   a
                ld    (rdm_apick),a           ; cleared again below if the load fails
rdm_go
                endif
                if STORAGE_ALBIREO+STORAGE_M4
                xor   a                       ; all non-network users replace the overlay
rdm_net         ld    d,a                     ; zero or a fixed network module name tag
                else
                ifndef PLATFORM_MSX
                ex    de,hl
                endif
                endif
                ld    a,(bank_cur)
                ifdef CPC_NET_SELECT
                ld    (PN_CALLER),a           ; socket owner before the app is paged out
                endif
                push  af
                if STORAGE_ALBIREO+STORAGE_M4
                LD_A_PAGE_DATA
                call  bank_set
                ld    a,d
                or    a
                jr    z,rdm_load
                cp    0                       ; last successfully loaded network module
net_cached      equ   $-1
                jr    z,rdm_call
rdm_load        ld    (net_cached),a
                ex    de,hl
                endif
                ld    hl,(fs_load_max)
                push  hl
                ld    hl,(fs_load_dst)
                push  hl
                if (STORAGE_ALBIREO+STORAGE_M4)==0
                LD_A_PAGE_DATA
                call  bank_set
                endif
                ex    de,hl
                ifdef CPC_NET_SELECT
                call  copy_reqname
                else
                ld    de,fs_req_name          ; HL (name) -> fs_req_name
                ld    bc,11
                ldir
                endif
                ld    hl,#2000                ; load cap (8 KB window to #8000)
                ld    (fs_load_max),hl
                ld    hl,DATA_MODTOP          ; #6000
                ld    (fs_load_dst),hl
                call  fs_load_sys            ; module -> #6000 (boot drive, preserves browse dir)
                pop   de
                ld    (fs_load_dst),de
                pop   de
                ld    (fs_load_max),de
                jr    nc,rdm_miss
rdm_call        call  DATA_MODTOP            ; run it
                if STORAGE_ALBIREO+STORAGE_M4
                scf
rdm_return      pop   hl
                ld    a,h
                jp    bank_set                ; CPC bank_set preserves CF
rdm_miss        xor   a                       ; a failed load may have written a prefix
                ld    (net_cached),a
                jr    rdm_return
                else
                pop   af
                call  bank_set
                scf
                ret
rdm_miss
                ifdef PLATFORM_MSX
                xor   a
                ld    (rdm_apick),a           ; a failed load may have left a prefix
                endif
                pop   af
                call  bank_set
                or    a                       ; NC = missing
                ret
                endif

                if STORAGE_ALBIREO+STORAGE_M4  ; CH376 / M4SAVE storage requests share the UI transfer area
wm_ui_modal     defb  0                        ; private to the kernel, not part of the filename at #1702
                else
wm_ui_modal     equ   UI_MODAL
                endif
k_ui
                ld    hl,wm_ui_modal          ; modal: the dialog's gb_poll must not dispatch
                inc   (hl)
                rlca                          ; A bit 7 selects the Browser helper name that
                ld    hl,gbui_modname         ; BROWSER.APP placed in low RAM. Normal gb_ui
                jr    nc,kui_run               ; calls enter with A=0 (gblib enforces that).
                ld    hl,#3914
kui_run
                call  run_data_module
                ld    hl,wm_ui_modal
                dec   (hl)
                ld    a,(UI_RES)              ; missing module -> caller pre-set a cancel
                ld    c,a
                ret
gbui_modname    db    "GBUI    MOD"
                ifdef PLATFORM_MSX
gbapick_modname db    "GBAPICK MOD"
rdm_apick       db    0                       ; 1 = GBAPICK is loaded at DATA_MODTOP
                endif

; k_net (GB_NET #80BD): the paged networking module. Apps marshal an op + args
; into the GBNET_* low-RAM block; the kernel loads the module matching the card
; backend and returns BC = GBNET_RES. Albireo uses the W5100/Net4CPC module;
; M4 uses the M4ROM TCP command module.
k_net
                ifdef CPC_NET_SELECT
                ld    hl,GBNET_RES-1          ; GBNET_OP
                ld    a,(KCFG_PERRYNET)
                bit   7,(hl)                  ; opt-in: opposite of boot default for THIS call
                jr    z,kn_default
                res   7,(hl)
                xor   1
kn_default
                or    a
                endif
                ld    hl,gbnet_modname
                ifdef CPC_NET_SELECT
                jr    z,kn_run
                ld    hl,gbnetpn_modname
kn_run
                endif
                if STORAGE_ALBIREO+STORAGE_M4
                ld    a,l                     ; distinct tags (adjacent 11-byte names)
                call  rdm_net
                else
                call  run_data_module
                endif
                ifdef CPC_NET_SELECT
                jr    c,kn_result
                ld    hl,0
                ld    (GBNET_RES+1),hl        ; missing module: no stale receive length
                ld    (GBNET_RES),hl
kn_result
                endif
                ld    a,(GBNET_RES)
                ld    c,a
                ret
                ifdef CPC_NET_SELECT
gbnetpn_modname db    "GBNETPN MOD"
                endif
                if STORAGE_M4
gbnet_modname   db    "GBNETM4 MOD"
                else
gbnet_modname   db    "GBNET   MOD"
                endif
                if STORAGE_ALBIREO+STORAGE_M4
                assert (gbnet_modname & 255) != 0
                assert (gbnetpn_modname & 255) != 0
                endif
