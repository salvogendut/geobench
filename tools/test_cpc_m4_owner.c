#include "z80.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static u8 ram[65536], module[0x2000], packet[256];
static unsigned packet_len, packets, closes, io_accesses;
int g_debug_enabled, cpc_frame_count;

static u8 mem_read(void *ctx, u16 addr) { (void)ctx; return ram[addr]; }
static void mem_write(void *ctx, u16 addr, u8 val) { (void)ctx; ram[addr] = val; }
static u8 io_read(void *ctx, u16 port)
{
    (void)ctx; (void)port;
    assert(!"unexpected M4 input");
    return 0;
}
static void io_write(void *ctx, u16 port, u8 val)
{
    unsigned cmd, i;
    u8 was_closed;
    (void)ctx;
    io_accesses++;
    if (port == 0xfc00) {
        assert(packet_len >= 3 && packet_len == (unsigned)packet[0] + 1);
        cmd = packet[1] | (unsigned)packet[2] << 8;
        was_closed = ram[0x3110] == 3;
        assert(cmd == 0x4331 || cmd == 0x4333 || cmd == 0x4335);
        packets++;
        ram[0x3001] = packet[1];
        ram[0x3002] = packet[2];
        ram[0x3003] = cmd == 0x4335 ? 0 : 1; /* status / M4 socket slot */
        if (cmd == 0x4335) {
            assert(packet[4] == 240 && packet[5] == 0);
            ram[0x3004] = 240; ram[0x3005] = 0;
            for (i = 0; i < 240; i++) ram[0x3006 + i] = (u8)i;
            ram[0x3112] = ram[0x3113] = 0;
        }
        ram[0x3110] = cmd == 0x4333 || (cmd == 0x4335 && was_closed) ? 3 : 0;
        if (cmd == 0x4333) closes++;
        packet_len = 0;
    } else if (port == 0xdf00 || (port >> 8) == 0x7f) {
        return;
    } else {
        assert((port & 255) == 0 && packet_len < sizeof packet);
        packet[packet_len++] = val;
    }
}

static unsigned call(u8 caller, u8 op)
{
    Z80 cpu;
    Z80Bus bus = {mem_read, mem_write, io_read, io_write, 0, 0, 0};
    unsigned cycles = 0;
    memcpy(ram + 0x6000, module, sizeof module);
    ram[0x133e] = caller;
    ram[0x1490] = op;
    ram[0x149c] = 0x5a; /* file I/O reuses the result byte between calls */
    ram[0x7ff0] = ram[0x7ff1] = 0;
    z80_init(&cpu);
    cpu.sp = 0x7ff0;
    cpu.pc = 0x6000;
    do {
        cycles += z80_step(&cpu, &bus);
        assert(cycles < 5000000);
    } while (cpu.pc != 0);
    return cycles;
}

int main(int argc, char **argv)
{
    FILE *f;
    long size;
    unsigned before, cycles, i;
    if (argc != 2) { fprintf(stderr, "usage: %s GBNETM4.RAW\n", argv[0]); return 2; }
    f = fopen(argv[1], "rb");
    assert(f);
    assert(!fseek(f, 0, SEEK_END));
    size = ftell(f);
    assert(size > 0 && size < (long)sizeof module);
    rewind(f);
    assert(fread(module, 1, (size_t)size, f) == (size_t)size);
    fclose(f);

    ram[0x14ff] = 0x80; /* skip firmware SCR_GET_MODE */
    ram[0xff02] = 0; ram[0xff03] = 0x30; /* response block */
    ram[0xff06] = 0; ram[0xff07] = 0x31; /* socket-info block */
    ram[0x1437] = 3;
    ram[0x1438] = 0xc5; ram[0x1439] = 0xc6; ram[0x143a] = 0xc7;
    ram[0x1440] = ram[0x1441] = ram[0x1442] = 1;

    call(0xc5, 1);
    assert(ram[0x1491] == 1 && !packets);
    call(0xc5, 2);
    assert(ram[0x1491] == 1 && ram[0x149c] == 1 && ram[0x1440] == 3);
    before = io_accesses;
    call(0xc6, 6);
    assert(ram[0x1491] == 0 && io_accesses == before && ram[0x1440] == 3);
    call(0xc6, 5);
    assert(ram[0x1491] == 5 && io_accesses == before);
    call(0xc5, 1);
    assert(ram[0x1491] == 1 && ram[0x149c] == 1 && io_accesses == before);
    call(0xc5, 6);
    assert(ram[0x1491] == 1 && closes == 1 && ram[0x1440] == 1);

    call(0xc6, 2);
    assert(ram[0x1491] == 1 && ram[0x1441] == 3);
    ram[0x1441] = 0; /* app exits without close */
    ram[0x1441] = 1; /* its bank is reused */
    before = closes;
    call(0xc7, 2);
    assert(ram[0x1491] == 1 && closes == before + 1 && ram[0x1442] == 3);
    ram[0x3110] = 3; /* peer closed after filling M4ROM's RX buffer */
    ram[0x3112] = 240; ram[0x3113] = 0;
    before = packets;
    call(0xc7, 7);
    assert(ram[0x1491] == 1 && ram[0x1492] == 240 && packets == before);
    ram[0x149a] = 240; ram[0x149b] = 0;
    cycles = call(0xc7, 5);
    assert(ram[0x1491] == 1 && ram[0x1492] == 240 && !ram[0x1493]);
    for (i = 0; i < 240; i++) assert(ram[0x2200 + i] == (u8)i);
    call(0xc7, 5);
    assert(ram[0x1491] == 3 && !ram[0x1492]);
    call(0xc7, 6);
    assert(ram[0x1442] == 1);
    printf("CPC M4 ownership/reclaim passed; 240-byte receive %u Z80 cycles, %.0f driver bytes/s at 4 MHz\n",
           cycles, 240.0 * 4000000.0 / cycles);
    return 0;
}
