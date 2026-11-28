        .module fx_entry
        .globl _fx_dispatch
        .area _CODE
        jp _fx_dispatch
_fx_dopen::
        ld a,#0x91
        jr mos
_fx_dread::
        ld a,#0x93
        jr mos
_fx_dclose::
        ld a,#0x92
mos:    .db 0x49
        rst 0x08
        ret
