/* xroar_hd6309_cycles.c — XRoar's HD6309 cycle counts, opcode by opcode,
 * in emulation and native mode, printed as the core's tables.
 *
 * A tool, not a test: built only with XRoar's checkout, never run by
 * CTest. Each opcode runs once from a fixed state chosen to take the
 * table's path: the indexed postbyte ,X; PSH and PUL with no registers;
 * RTI with E clear; a long branch not taken; TFR and EXG D,X; a TFM with
 * W zero; a division of a small positive number by 1. What varies with
 * the data is added by the core, and the oracle holds both (D2,
 * design.md §6). SYNC and CWAI wait, and are left to the oracle's own
 * tests; their entries print as 0.
 */

#include <stdio.h>
#include <string.h>

#include "xroar_cpu.h"

static uint8_t mem[65536];

static uint8_t rd(uint16_t a) { return mem[a]; }
static void wr(uint16_t a, uint8_t v) { mem[a] = v; }

static bool has_indexed(unsigned page, uint8_t lo) {
    if (page == 0 && lo >= 0x30 && lo <= 0x33) return true;
    uint8_t hi = lo & 0xF0u;
    return hi == 0xA0u || hi == 0xE0u || hi == 0x60u;
}

static unsigned count1(unsigned page, uint8_t lo, bool native, uint8_t cc) {
    if (page == 0 && (lo == 0x10 || lo == 0x11 || lo == 0x13 || lo == 0x3C)) return 0;
    memset(mem, 0x01, sizeof mem);
    uint16_t pc = 0x4000;
    uint16_t a = pc;
    if (page) mem[a++] = page == 1 ? 0x10 : 0x11;
    mem[a++] = lo;
    /* The postbyte: ,X if indexed, and for TFR, EXG, TFM and the
     * inter-register operations, registers 0 and 1. */
    mem[a] = has_indexed(page, lo) ? 0x84 : 0x01;
    if (page == 0 && (lo == 0x34 || lo == 0x35 || lo == 0x36 || lo == 0x37)) mem[a] = 0x00;
    if (page == 2 && lo >= 0x38 && lo <= 0x3B) mem[a] = 0x12;
    mem[0x3000] = 0x00;                 /* RTI's CC from S: E clear */
    mem[0xFFF0] = 0x50;                 /* the vectors, away from the code */
    for (unsigned v = 0xFFF0; v < 0x10000; v += 2) { mem[v] = 0x50; mem[v + 1] = 0x00; }

    xr_regs_t r = {0};
    r.cc = cc;
    r.a = 0x00; r.b = 0x10;             /* D = 16 */
    r.x = 0x2000; r.y = 0x2100; r.u = 0x2200; r.s = 0x3000;
    r.pc = pc;
    r.w = 0; r.v = 0;
    r.md = native ? 0x01 : 0x00;
    r.nmi_armed = false;
    xr_load(&r, false, false, false);
    return (unsigned)xr_run(400, true);
}

/* The fewest over three CCs, each with F and I set, so that every
 * conditional branch is not taken in one of them. */
static unsigned count(unsigned page, uint8_t lo, bool native) {
    static const uint8_t ccs[3] = { 0x50, 0x5F, 0x58 };
    unsigned best = ~0u;
    for (int i = 0; i < 3; i++) {
        unsigned n = count1(page, lo, native, ccs[i]);
        if (n < best) best = n;
    }
    return best;
}

int main(void) {
    xr_hooks_t h = { rd, wr, NULL, NULL };
    xr_open(&h);
    static const char *names[3] = { "p1", "p2", "p3" };
    for (unsigned page = 0; page < 3; page++) {
        for (int native = 0; native < 2; native++) {
            printf("/* %s, %s */\n", names[page], native ? "native" : "emulation");
            printf("/*      x0  x1  x2  x3  x4  x5  x6  x7  x8  x9  xA  xB  xC  xD  xE  xF */\n");
            for (unsigned row = 0; row < 16; row++) {
                printf("/*%Xx*/ ", row);
                for (unsigned col = 0; col < 16; col++)
                    printf("%3u,", count(page, (uint8_t)(row * 16 + col), native != 0));
                printf("\n");
            }
        }
    }
    return 0;
}
