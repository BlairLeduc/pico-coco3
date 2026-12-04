/* test_hd6309_behaviour.c — what test_hd6309_oracle cannot see of the
 * HD6309 (design.md §6): a TFM across the run's slices, a TFM broken by
 * an interrupt and started again after RTI, the traps and MD's bits, LDMD
 * changing the cycle tables, and RESET in the middle of a TFM. Each rule
 * stands beside a control that must fail.
 *
 * The machine is 64 KB of RAM on the page table's fast path.
 */

#include <stdio.h>
#include <string.h>

#include "bus.h"
#include "coco3.h"
#include "mc6809.h"
#include "test_util.h"

static uint8_t ram[65536];

uint8_t bus_read_slow(coco3_t *m, uint16_t a) { (void)m; return ram[a]; }
void bus_write_slow(coco3_t *m, uint16_t a, uint8_t v) { (void)m; ram[a] = v; }

#define PUT(a, ...) do { const uint8_t b_[] = { __VA_ARGS__ }; memcpy(&ram[(a)], b_, sizeof b_); } while (0)

/* NOPs everywhere, RESET to `start`, S at $7F00, and the vectors: IRQ to
 * $E000, the trap to $E800. */
static void boot(coco3_t *m, uint16_t start, bool native) {
    memset(m, 0, sizeof *m);
    for (unsigned p = 0; p < COCO3_PAGE_COUNT; p++) {
        m->page[p].read = &ram[p * COCO3_PAGE_SIZE];
        m->page[p].write = &ram[p * COCO3_PAGE_SIZE];
    }
    ram[0xFFFE] = (uint8_t)(start >> 8); ram[0xFFFF] = (uint8_t)start;
    ram[0xFFF8] = 0xE0; ram[0xFFF9] = 0x00;
    ram[0xFFF0] = 0xE8; ram[0xFFF1] = 0x00;
    mc6809_init(&m->cpu);
    hd6309_reset(m);
    m->cpu.s = 0x7F00;
    m->cpu.nmi_armed = true;
    if (native) m->cpu.md = HD6309_MD_NM;
}

static void fill(void) {
    memset(ram, 0x12, sizeof ram);
    for (unsigned i = 0; i < 1000; i++) ram[0x2000 + i] = (uint8_t)(i * 7u + 3u);
}

static bool copied(void) {
    return memcmp(&ram[0x2000], &ram[0x4000], 1000) == 0;
}

static coco3_t ma;

/* A TFM over 1000 bytes: its registers set, at $1000. */
static void tfm_at_1000(coco3_t *m, bool native) {
    PUT(0x1000, 0x11, 0x38, 0x12);                /* TFM X+,Y+ */
    boot(m, 0x1000, native);
    m->cpu.x = 0x2000;
    m->cpu.y = 0x4000;
    m->cpu.w = 1000;
}

/* ---- a TFM across slices --------------------------------------------- */

static int test_tfm_slices(void) {
    static const uint32_t slices[] = { 1, 2, 7, 100, 3500 };
    for (unsigned i = 0; i < sizeof slices / sizeof slices[0]; i++) {
        fill();
        tfm_at_1000(&ma, false);
        uint64_t total = 0;
        while (ma.cpu.pc < 0x1003u && total < 200000u) total += hd6309_run(&ma, slices[i]);
        /* Past the end only by NOPs, two cycles each. */
        uint64_t at_end = total - 2u * (uint64_t)(ma.cpu.pc - 0x1003u);
        CHECK(copied(), "slices of %u: the bytes were not copied", slices[i]);
        CHECK(at_end == 6u + 3u * 1000u, "slices of %u: the TFM took %llu cycles, not 3006",
              slices[i], (unsigned long long)at_end);
        CHECK(ma.cpu.w == 0 && ma.cpu.x == 0x2000u + 1000u && ma.cpu.y == 0x4000u + 1000u &&
              (ma.cpu.cc & MC6809_CC_Z),
              "slices of %u: W=%04X X=%04X Y=%04X CC=%02X", slices[i], ma.cpu.w, ma.cpu.x,
              ma.cpu.y, ma.cpu.cc);
    }

    /* Control: the TFM is not one instruction to the run; run(1) is its
     * six cycles to start. */
    fill();
    tfm_at_1000(&ma, false);
    CHECK(hd6309_run(&ma, 1) == 6u, "run(1) over a TFM did not return its 6 cycles");
    CHECK(ma.cpu.wait == HD6309_TFM && ma.cpu.pc == 0x1000u, "the TFM did not wait at its address");
    CHECK(!copied(), "run(1) copied every byte");
    return 0;
}

/* ---- a TFM broken by IRQ --------------------------------------------- */

static int test_tfm_irq(bool native) {
    fill();
    PUT(0xE000, 0x3B);                            /* the handler: RTI */
    tfm_at_1000(&ma, native);
    ma.cpu.cc = 0;                                /* IRQ unmasked */
    while (ma.cpu.w > 500u) hd6309_run(&ma, 7);
    mc6809_set_irq(&ma.cpu, 1, true);
    int guard = 0;
    while (ma.cpu.pc != 0xE000u && guard++ < 10) hd6309_step(&ma);
    CHECK(ma.cpu.pc == 0xE000u, "IRQ not taken during a TFM (PC=%04X)", ma.cpu.pc);
    uint16_t frame = native ? 14u : 12u;
    CHECK(ma.cpu.s == 0x7F00u - frame, "the entry stacked %u bytes, not %u",
          0x7F00u - ma.cpu.s, frame);
    uint16_t stacked = (uint16_t)((ram[ma.cpu.s + frame - 2u] << 8) | ram[ma.cpu.s + frame - 1u]);
    CHECK(stacked == 0x1000u, "the entry stacked PC=%04X, not the TFM's $1000", stacked);
    CHECK(ma.cpu.w > 400u && ma.cpu.w < 500u, "W=%u: the TFM ran on past the IRQ", ma.cpu.w);
    mc6809_set_irq(&ma.cpu, 1, false);
    uint64_t total = 0;
    while (ma.cpu.pc != 0x1003u && total < 10000u) total += hd6309_step(&ma);
    CHECK(copied(), "%s: the bytes were not all copied after RTI", native ? "native" : "emulation");
    CHECK(ma.cpu.w == 0, "W=%u after the TFM", ma.cpu.w);

    /* Control: masked, the IRQ is not taken. */
    fill();
    tfm_at_1000(&ma, native);
    ma.cpu.cc = MC6809_CC_I;
    while (ma.cpu.w > 500u) hd6309_run(&ma, 7);
    mc6809_set_irq(&ma.cpu, 1, true);
    total = 0;
    while (ma.cpu.pc < 0x1003u && total < 10000u) {
        total += hd6309_step(&ma);
        CHECK(ma.cpu.pc != 0xE000u, "a masked IRQ was taken during a TFM");
        if (ma.cpu.pc == 0xE000u) break;
    }
    mc6809_set_irq(&ma.cpu, 1, false);
    CHECK(copied(), "masked: the bytes were not copied");
    return 0;
}

/* ---- the traps and MD ------------------------------------------------ */

static int test_traps(void) {
    for (int native = 0; native < 2; native++) {
        memset(ram, 0x12, sizeof ram);
        PUT(0x1000, 0x15);                        /* not an HD6309 opcode */
        PUT(0xE800, 0x11, 0x3C, 0x40,             /* BITMD #$40: IL, Z clear */
                    0x11, 0x3C, 0x40);            /* again: Z set */
        boot(&ma, 0x1000, native != 0);
        uint32_t n = hd6309_step(&ma);
        uint16_t frame = native ? 14u : 12u;
        CHECK(ma.cpu.pc == 0xE800u && (ma.cpu.md & HD6309_MD_IL), "$15 did not trap: PC=%04X MD=%02X",
              ma.cpu.pc, ma.cpu.md);
        CHECK(n == (native ? 22u : 20u), "the trap took %u cycles", n);
        CHECK(ma.cpu.s == 0x7F00u - frame, "the trap stacked %u bytes", 0x7F00u - ma.cpu.s);
        uint16_t stacked = (uint16_t)((ram[ma.cpu.s + frame - 2u] << 8) | ram[ma.cpu.s + frame - 1u]);
        CHECK(stacked == 0x1001u, "the trap stacked PC=%04X, not the byte after it", stacked);
        CHECK((ma.cpu.cc & (MC6809_CC_F | MC6809_CC_I)) == (MC6809_CC_F | MC6809_CC_I),
              "the trap left CC=%02X", ma.cpu.cc);
        hd6309_step(&ma);
        CHECK(!(ma.cpu.cc & MC6809_CC_Z) && !(ma.cpu.md & HD6309_MD_IL), "BITMD: CC=%02X MD=%02X",
              ma.cpu.cc, ma.cpu.md);
        hd6309_step(&ma);
        CHECK(ma.cpu.cc & MC6809_CC_Z, "BITMD of a clear IL left Z clear");

        /* Control: the MC6809 runs $15 as HCF, and does not trap. */
        boot(&ma, 0x1000, false);
        mc6809_step(&ma);
        CHECK(ma.cpu.wait == MC6809_HCF && ma.cpu.pc == 0x1001u, "the MC6809 trapped $15");
    }

    /* DIVD by zero: D0, and the trap. */
    memset(ram, 0x12, sizeof ram);
    PUT(0x1000, 0x11, 0x8D, 0x00);                /* DIVD #0 */
    boot(&ma, 0x1000, false);
    hd6309_step(&ma);
    CHECK(ma.cpu.pc == 0xE800u && (ma.cpu.md & HD6309_MD_D0) && !(ma.cpu.md & HD6309_MD_IL),
          "DIVD #0: PC=%04X MD=%02X", ma.cpu.pc, ma.cpu.md);
    return 0;
}

/* ---- LDMD and the tables; RESET ------------------------------------- */

static int test_modes(void) {
    memset(ram, 0x12, sizeof ram);
    PUT(0x1000, 0x12, 0x11, 0x3D, 0x01, 0x12,     /* NOP; LDMD #1; NOP */
                0x11, 0x3D, 0x00, 0x12);          /* LDMD #0; NOP */
    boot(&ma, 0x1000, false);
    CHECK(hd6309_step(&ma) == 2u, "NOP in emulation mode is not 2 cycles");
    CHECK(hd6309_step(&ma) == 5u, "LDMD is not 5 cycles");
    CHECK(ma.cpu.md == HD6309_MD_NM, "LDMD #1 left MD=%02X", ma.cpu.md);
    CHECK(hd6309_step(&ma) == 1u, "NOP in native mode is not 1 cycle");
    hd6309_step(&ma);
    CHECK(hd6309_step(&ma) == 2u, "LDMD #0 did not return to emulation mode");

    /* RESET ends a TFM, and clears MD. */
    fill();
    tfm_at_1000(&ma, true);
    ma.cpu.md |= HD6309_MD_FM;
    hd6309_run(&ma, 100);
    CHECK(ma.cpu.wait == HD6309_TFM, "the TFM was not under way");
    hd6309_reset(&ma);
    CHECK(ma.cpu.wait == MC6809_RUNNING && ma.cpu.md == 0 && ma.cpu.pc == 0x1000u,
          "RESET left wait=%u MD=%02X PC=%04X", ma.cpu.wait, ma.cpu.md, ma.cpu.pc);
    /* Control: the MC6809's reset leaves MD alone. */
    ma.cpu.md = HD6309_MD_NM;
    mc6809_reset(&ma);
    CHECK(ma.cpu.md == HD6309_MD_NM, "mc6809_reset cleared MD");
    return 0;
}

int main(void) {
    if (test_tfm_slices()) return 1;
    if (test_tfm_irq(false)) return 1;
    if (test_tfm_irq(true)) return 1;
    if (test_traps()) return 1;
    if (test_modes()) return 1;
    TEST_DONE();
}
