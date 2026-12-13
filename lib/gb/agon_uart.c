#include "agon_uart.h"

static unsigned char uart_cfg[8];
static volatile unsigned long mos_clock;

static void uart_open_hw(void) __naked
{
__asm
    .db 0x5b
    push ix
    .db 0x5b,0xdd,0x21          ; LD.LIL IX,uart_cfg (clear IXU)
    .dw _uart_cfg
    .db 0
    ld a,#0x15                    ; mos_uopen, no RX interrupt
    .db 0x49
    rst 0x08
    .db 0x5b
    pop ix
    ret
__endasm;
}

unsigned char gb_agon_uart_open(unsigned long baud)
{
    uart_cfg[0] = (unsigned char)baud;
    uart_cfg[1] = (unsigned char)(baud >> 8);
    uart_cfg[2] = (unsigned char)(baud >> 16);
    uart_cfg[3] = 8;
    uart_cfg[4] = 1;
    uart_cfg[5] = 0;
    uart_cfg[6] = 0;
    uart_cfg[7] = 0;
    uart_open_hw();
    return 1;
}

void gb_agon_uart_close(void) __naked
{
__asm
    ld a,#0x16                    ; mos_uclose
    .db 0x49
    rst 0x08
    ret
__endasm;
}

unsigned int gb_agon_uart_read(void) __naked
{
__asm
    .db 0xed,0x38,0xd5            ; IN0 A,(UART1 LSR): data ready
    and #1
    jr z,00001$
    .db 0xed,0x38,0xd0            ; IN0 A,(UART1 RBR)
    ld e,a
    ld d,#0
    ret
00001$:
    ld de,#0xffff
    ret
__endasm;
}

unsigned char gb_agon_uart_write(unsigned char byte) __naked
{
    (void)byte;
__asm
    ld c,a
    ld de,#0xffff
00001$:
    .db 0xed,0x38,0xd5            ; IN0 A,(UART1 LSR): TX holding register empty
    bit 5,a
    jr nz,00002$
    dec de
    ld a,d
    or e
    jr nz,00001$
    xor a
    ret
00002$:
    ld a,c
    .db 0xed,0x39,0xd0            ; OUT0 (UART1 THR),A
    ld a,#1
    ret
__endasm;
}

static void read_mos_clock(void) __naked
{
__asm
    .db 0x5b
    push ix
    ld a,#8                       ; mos_sysvars: IXU points to sysvar_time
    .db 0x49
    rst 0x08
00001$:
    .db 0x5b
    ld a,0 (ix)
    ld (_mos_clock),a
    .db 0x5b
    ld a,1 (ix)
    ld (_mos_clock+1),a
    .db 0x5b
    ld a,2 (ix)
    ld (_mos_clock+2),a
    .db 0x5b
    ld a,3 (ix)
    ld (_mos_clock+3),a
    .db 0x5b
    ld a,0 (ix)
    ld hl,#_mos_clock
    cp (hl)
    jr nz,00001$
    .db 0x5b
    pop ix
    ret
__endasm;
}

unsigned long gb_agon_uart_clock(void)
{
    read_mos_clock();
    return mos_clock;
}
