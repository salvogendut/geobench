#include "z80.h"
#include "w5100.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static u8 ram[65536], chip[65536];
static u16 chip_addr;
static unsigned closes, io_accesses, stuck_recv;
int g_debug_enabled, cpc_frame_count;

static u8 mem_read(void *ctx, u16 addr) { (void)ctx; return ram[addr]; }
static void mem_write(void *ctx, u16 addr, u8 val) { (void)ctx; ram[addr] = val; }
static u8 io_read(void *ctx, u16 port)
{
    (void)ctx;
    io_accesses++;
    if (port == W51MR) return 3;
    assert(port == W51DAT);
    return chip[chip_addr++];
}
static void io_write(void *ctx, u16 port, u8 val)
{
    (void)ctx;
    io_accesses++;
    if (port == W51HAD) chip_addr = (u16)((chip_addr & 255) | ((u16)val << 8));
    else if (port == W51LAD) chip_addr = (u16)((chip_addr & 0xff00) | val);
    else {
        assert(port == W51DAT);
        if (chip_addr == S0_CR) {
            if (val == SCMD_OPEN) chip[S0_SR] = SSTAT_INIT;
            if (val == SCMD_RECV && stuck_recv) chip[S0_CR] = 1;
            if (val == SCMD_DISCON || val == SCMD_CLOSE) {
                chip[S0_SR] = SSTAT_CLOSED;
                closes++;
            }
        } else chip[chip_addr] = val;
        chip_addr++;
    }
}

static unsigned call(u8 caller, u8 op)
{
    Z80 cpu;
    Z80Bus bus = {mem_read, mem_write, io_read, io_write, 0, 0, 0};
    unsigned cycles = 0;
    ram[0x133e] = caller;
    ram[0x1490] = op;
    ram[0x7ff0] = ram[0x7ff1] = 0;
    z80_init(&cpu);
    cpu.sp = 0x7ff0;
    cpu.pc = 0x6000;
    do {
        cycles += z80_step(&cpu, &bus);
        assert(cycles < 2000000);
    } while (cpu.pc != 0);
    return cycles;
}

int main(int argc, char **argv)
{
    FILE *f;
    long size;
    unsigned before, cycles, i;
    if (argc != 2) { fprintf(stderr, "usage: %s GBNET.RAW\n", argv[0]); return 2; }
    f = fopen(argv[1], "rb");
    assert(f);
    assert(!fseek(f, 0, SEEK_END));
    size = ftell(f);
    assert(size > 0 && size < 0x2000);
    rewind(f);
    assert(fread(ram + 0x6000, 1, (size_t)size, f) == (size_t)size);
    fclose(f);

    ram[0x1437] = 3;
    ram[0x1438] = 0xc5; ram[0x1439] = 0xc6; ram[0x143a] = 0xc7;
    ram[0x1440] = ram[0x1441] = ram[0x1442] = 1;

    call(0xc5, 1);
    assert(ram[0x1491] == 1);
    call(0xc5, 2);
    assert(ram[0x1491] == 1 && ram[0x1440] == 3);
    before = io_accesses;
    call(0xc5, 1);
    assert(ram[0x1491] == 1 && io_accesses == before && ram[0x1440] == 3);

    before = io_accesses;
    call(0xc6, 6);
    assert(ram[0x1491] == 0 && io_accesses == before && ram[0x1440] == 3);
    call(0xc6, 5);
    assert(ram[0x1491] == 5 && io_accesses == before);
    call(0xc6, 2);
    assert(ram[0x1491] == 0 && io_accesses == before);

    call(0xc5, 6);
    assert(ram[0x1491] == 1 && ram[0x1440] == 1);
    call(0xc6, 2);
    assert(ram[0x1491] == 1 && ram[0x1441] == 3);

    ram[0x1441] = 0; /* owner exits without closing */
    ram[0x1441] = 1; /* app page reused */
    before = closes;
    call(0xc6, 1);
    assert(ram[0x1491] == 1 && closes > before);
    call(0xc6, 2);
    assert(ram[0x1491] == 1 && ram[0x1441] == 3);

    chip[S0_SR] = SSTAT_ESTABLISHED;
    cycles = call(0xc6, 5);
    assert(ram[0x1491] == 2); /* idle receive; no bytes pending */
    printf("CPC W5100 ownership passed; idle receive %u Z80 cycles\n", cycles);
    chip[S0_RX_RSR0] = 2;
    for (i = 0; i < 512; i++) chip[S0_RX_BASE + i] = (u8)i;
    ram[0x149a] = 0;
    ram[0x149b] = 2;
    cycles = call(0xc6, 5);
    assert(ram[0x1491] == 1 && ram[0x1492] == 0 && ram[0x1493] == 2);
    for (i = 0; i < 512; i++) assert(ram[0x2200 + i] == (u8)i);
    printf("CPC W5100 512-byte receive: %u Z80 cycles, %.0f driver bytes/s at 4 MHz\n",
           cycles, 512.0 * 4000000.0 / cycles);
    stuck_recv = 1;
    cycles = call(0xc6, 5);
    assert(ram[0x1491] == 5 && !ram[0x1492] && !ram[0x1493]);
    assert(cycles < 2000000); /* a stuck command must not hang the desktop */
    return 0;
}
