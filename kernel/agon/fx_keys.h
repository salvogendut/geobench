/* Retain taps during long VDP uploads without dispatching a guest or
 * re-entering the desktop while a temporary execution page is mapped. */
static void sample_keys(void) __naked {
__asm
    .db 0x5b
    push ix
    ld a,#8
    .db 0x49
    rst 0x08
    call 0x3b36
    .db 0x5b
    pop ix
    ret
__endasm;
}
