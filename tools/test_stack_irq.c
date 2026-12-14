/* Run with the neighbouring 1984 Z80 core:
 * cc -I../1984/src tools/test_stack_irq.c ../1984/src/z80.c -o /tmp/test_stack_irq
 * /tmp/test_stack_irq
 * Inject an IM1 interrupt at every boundary of the one-byte ABI stack read. */
#include "z80.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
int g_debug_enabled, cpc_frame_count;
static unsigned char memory[65536];
static u8 read_byte(void *ctx, u16 a) { (void)ctx; return memory[a]; }
static void write_byte(void *ctx, u16 a, u8 v) { (void)ctx; memory[a] = v; }

static unsigned check(const unsigned char *code, unsigned n, unsigned steps)
{
    unsigned irq, failures = 0;
    for (irq = 0; irq <= steps; irq++) {
        Z80 cpu;
        Z80Bus bus = {.mem_read = read_byte, .mem_write = write_byte};
        unsigned i;
        memset(memory, 0, sizeof memory);
        memcpy(memory + 0x4000, code, n);
        memory[0x38] = 0xed; memory[0x39] = 0x4d; /* RETI */
        memory[0x8000] = 3; /* lone argument */
        memory[0x8001] = 0x78; memory[0x8002] = 0x56; /* caller's live stack */
        z80_init(&cpu);
        cpu.pc = 0x4000; cpu.sp = 0x8000; cpu.im = 1;
        cpu.iff1 = cpu.iff2 = 1;
        for (i = 0; i <= steps; i++) {
            if (i == irq) {
                u16 pc = cpu.pc;
                z80_interrupt(&cpu, 0xff);
                z80_step(&cpu, &bus);
                assert(cpu.int_accepted);
                z80_step(&cpu, &bus);
                assert(cpu.pc == pc);
            }
            if (i < steps) z80_step(&cpu, &bus);
        }
        assert(cpu.a == 3 && cpu.sp == 0x8001);
        if (memory[0x8001] != 0x78 || memory[0x8002] != 0x56) failures++;
    }
    return failures;
}

int main(void)
{
    const unsigned char old[] = {0xe1, 0x3b, 0x7d}; /* POP HL; DEC SP; LD A,L */
    const unsigned char fixed[] = {0x21, 0, 0, 0x39, 0x7e, 0x33};
    assert(check(old, sizeof old, 3) == 1);
    assert(check(fixed, sizeof fixed, 4) == 0);
    puts("Stack byte read: old IRQ corruption reproduced; fixed boundaries pass");
    return 0;
}
