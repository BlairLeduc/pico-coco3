/* test_machine.c — the CoCo 3's time (coco3.h, design.md §6 M2): the
 * GIME's field and lines as the PIAs see them, FS as an IRQ, the double
 * speed, and RESET's phase, on a ROM of the test's own. Each rule beside
 * a control that must fail. The trace diff holds the same against XRoar
 * instruction by instruction (tools/trace/trace-coco3.sh -synth).
 */

#include <string.h>

#include "bus.h"
#include "coco3.h"
#include "test_util.h"

static uint8_t ram[COCO3_RAM_MAX];
static uint8_t rom[COCO3_ROM_SIZE];
static coco3_t m;
/* The part boot() fits: the figures below are the 1986 GIME's, and the
 * 1987's are checked apart. */
static coco3_gime_t part = COCO3_GIME_1986;

#define PUT(a, ...) do { const uint8_t b_[] = { __VA_ARGS__ }; \
                         memcpy(&rom[(a) - 0x8000u], b_, sizeof b_); } while (0)

/* NOPs everywhere, RESET to $8000, IRQ to $8100: an RTI that clears FS's
 * flag and counts in $0100. */
static void base_rom(void) {
    memset(rom, 0x12, sizeof rom);
    for (unsigned v = 0x7FF0; v < 0x8000; v += 2) { rom[v] = 0x81; rom[v + 1] = 0x00; }
    rom[0x7FFE] = 0x80; rom[0x7FFF] = 0x00;
    PUT(0x8100, 0xB6, 0xFF, 0x02,         /* LDA $FF02 */
                0x7C, 0x01, 0x00,         /* INC $0100 */
                0x3B);                    /* RTI */
}

static void boot(void) {
    coco3_config_t cfg;
    coco3_config_default(&cfg);
    cfg.gime = part;
    coco3_init(&m, &cfg, ram);
    coco3_load_rom(&m, rom, sizeof rom);
    coco3_power_on(&m);
}

/* ---- the field -------------------------------------------------------- */

static int test_field(void) {
    base_rom();
    PUT(0x8000, 0x20, 0xFE);                      /* BRA * */
    boot();
    /* The first field begins as FS falls on line 1, at its vertical-border
     * point: RESET's phase, a line, and 225 ticks less the 1986 part's 4
     * (design.md §7). */
    coco3_run_field(&m);
    CHECK(m.field_start == 10u + 912u + 221u, "the first FS fell at tick %llu",
          (unsigned long long)m.field_start);
    for (int f = 0; f < 5; f++) {
        uint64_t s = m.field_start;
        coco3_run_field(&m);
        CHECK(m.field_start - s == 263u * 912u, "a field of %llu ticks, not 263 lines",
              (unsigned long long)(m.field_start - s));
    }
    /* Control: H50 makes the next field 314 lines. */
    bus_write(&m, 0xFF98, 0x08);
    coco3_run_field(&m);
    uint64_t s = m.field_start;
    coco3_run_field(&m);
    CHECK(m.field_start - s == 314u * 912u, "H50: a field of %llu ticks",
          (unsigned long long)(m.field_start - s));
    return 0;
}

/* ---- HS and FS on PIA0 ------------------------------------------------ */

/* Count HS's flags in $0200 (16 bits), polling CA1; with FS's IRQ on or
 * off. */
static void hs_rom(bool fs_irq, bool fast) {
    base_rom();
    PUT(0x8000, 0x10, 0xCE, 0x10, 0x00,           /* LDS #$1000 */
                0x86, fs_irq ? 0x05 : 0x04,       /* LDA #$05: CB1 IRQ on its fall */
                0xB7, 0xFF, 0x03,                 /* STA $FF03 */
                0x86, 0x04, 0xB7, 0xFF, 0x01,     /* CA1 flag only */
                0x1C, 0xEF,                       /* ANDCC #$EF */
                0xB7, 0xFF, fast ? 0xD9 : 0xD8,   /* the rate */
                0xB6, 0xFF, 0x01,                 /* 8013: LDA $FF01 */
                0x2A, 0xFB,                       /* BPL 8013 */
                0xB6, 0xFF, 0x00,                 /* LDA $FF00 */
                0xBE, 0x02, 0x00,                 /* LDX $0200 */
                0x30, 0x01,                       /* LEAX 1,X */
                0xBF, 0x02, 0x00,                 /* STX $0200 */
                0x20, 0xEE);                      /* BRA 8013 */
}

static unsigned word(uint16_t a) { return (unsigned)(bus_read(&m, a) << 8) | bus_read(&m, (uint16_t)(a + 1u)); }

static int test_lines(void) {
    hs_rom(true, false);
    boot();
    coco3_run_field(&m);
    coco3_run_field(&m);
    unsigned h0 = word(0x0200), f0 = bus_read(&m, 0x0100);
    for (int f = 0; f < 10; f++) coco3_run_field(&m);
    unsigned hs = word(0x0200) - h0, fs = bus_read(&m, 0x0100) - f0;
    CHECK(hs >= 2629u && hs <= 2631u, "%u HS flags in ten fields, not 2630", hs);
    CHECK(fs == 10u, "%u FS interrupts in ten fields", fs);

    /* Control: the double speed changes neither count. */
    hs_rom(true, true);
    boot();
    coco3_run_field(&m);
    coco3_run_field(&m);
    h0 = word(0x0200);
    f0 = bus_read(&m, 0x0100);
    uint64_t c0 = m.cpu.cycles;
    for (int f = 0; f < 10; f++) coco3_run_field(&m);
    hs = word(0x0200) - h0;
    fs = bus_read(&m, 0x0100) - f0;
    uint64_t cyc = m.cpu.cycles - c0;
    CHECK(hs >= 2629u && hs <= 2631u && fs == 10u, "fast: %u HS, %u FS", hs, fs);
    CHECK(cyc >= 2u * 10u * 263u * 912u / 16u - 16u && cyc <= 2u * 10u * 263u * 912u / 16u + 16u,
          "fast: %llu cycles in ten fields, not twice 149,910",
          (unsigned long long)cyc);

    /* Control: with CB1's interrupt off, none. */
    hs_rom(false, false);
    boot();
    for (int f = 0; f < 5; f++) coco3_run_field(&m);
    CHECK(bus_read(&m, 0x0100) == 0, "FS interrupted with CB1's interrupt off");
    return 0;
}

/* HS's level as PIA0 CA1 has it, sampled across lines: low for the 80
 * ticks after each line's start, high for the rest. */
static int test_hs_level(void) {
    base_rom();
    /* A loop of 5 cycles, 80 ticks, so the samples move through every
     * phase of the line a cycle can fall on: 912 and 80 share only 16. */
    PUT(0x8000, 0x12, 0x20, 0xFD);                /* NOP; BRA $8000 */
    boot();
    coco3_run_field(&m);
    unsigned lows = 0, highs = 0;
    for (int i = 0; i < 4000; i++) {
        coco3_run(&m, 37u);
        (void)bus_read(&m, 0xFF01);               /* brings HS up to now */
        uint64_t t = coco3_ticks(&m);
        bool high = (t - m.line0) % 912u >= 80u;
        CHECK(m.pia0.a.c1 == high, "tick %llu, %u into its line: CA1 %d",
              (unsigned long long)t, (unsigned)((t - m.line0) % 912u), m.pia0.a.c1);
        if (high) highs++; else lows++;
    }
    /* Control: the samples saw both levels, in about HS's proportion. */
    CHECK(lows > 4000u * 60u / 912u && highs > lows, "%u low, %u high", lows, highs);
    return 0;
}

/* ---- RESET ------------------------------------------------------------ */

static int test_reset(void) {
    hs_rom(true, false);
    boot();
    for (int f = 0; f < 3; f++) coco3_run_field(&m);
    /* RESET starts the GIME's lines again, and its count as if FS had
     * just fallen: FS rises four lines on, and falls when the count
     * reaches a whole field (XRoar's lF is kept). */
    uint64_t r = coco3_ticks(&m);
    coco3_reset(&m);
    CHECK(!m.pia0.b.c1, "RESET left CB1 high");
    unsigned f0 = m.fields;
    coco3_run_field(&m);
    CHECK(m.fields == f0 + 1u, "no field after RESET");
    uint64_t fall = m.field_start - r;
    CHECK(fall >= 10u + 263u * 912u + 225u - 16u && fall <= 10u + 263u * 912u + 225u + 16u,
          "FS fell %llu ticks after RESET, not a field and a line's 225",
          (unsigned long long)fall);
    return 0;
}

/* ---- another RAM and CPU (design.md §6 M8) ------------------------------- */

/* LDW #$1234, STW $0300, BRA *: the HD6309's, which the MC6809E does not
 * run as such. The ROM goes on running after coco3_reconfigure without
 * being loaded again, as the menu's Hard reset needs. */
static int test_reconfigure(void) {
    base_rom();
    PUT(0x8000, 0x10, 0x86, 0x12, 0x34,   /* LDW #$1234 */
                0x10, 0xB7, 0x03, 0x00,   /* STW $0300  */
                0x20, 0xFE);              /* BRA *      */
    boot();
    CHECK(m.ram_mask == COCO3_RAM_GIME - 1u, "512 KB to begin with");
    coco3_run_field(&m);
    /* Control: the MC6809E stores no $1234. */
    int32_t at = coco3_ram_index(&m, 0x0300);
    CHECK(at >= 0 && !(m.ram[at] == 0x12 && m.ram[at + 1] == 0x34), "the 6809 ran LDW");

    coco3_reconfigure(&m, 128u, COCO3_CPU_6309);
    coco3_power_on(&m);
    CHECK(m.ram_mask == COCO3_RAM_SMALL - 1u && m.cfg.ram_k == 128u, "not 128 KB");
    coco3_run_field(&m);
    at = coco3_ram_index(&m, 0x0300);
    CHECK(at >= 0 && m.ram[at] == 0x12 && m.ram[at + 1] == 0x34,
          "the HD6309 did not store W: $%02X%02X", m.ram[at], m.ram[at + 1]);

    coco3_reconfigure(&m, 512u, COCO3_CPU_6809);
    coco3_power_on(&m);
    CHECK(m.ram_mask == COCO3_RAM_GIME - 1u, "not 512 KB again");
    CHECK(m.ram[at] == 0 && m.ram[at + 1] == 0, "power-on did not clear the RAM");
    coco3_run_field(&m);
    CHECK(!(m.ram[at] == 0x12 && m.ram[at + 1] == 0x34), "the 6809 again ran LDW");
    return 0;
}

/* ---- the page table ---------------------------------------------------- */

/* Every page where the decode puts it now: a bank register's write remaps
 * its own 8 KB only, so whatever it leaves behind shows here. */
static int map_agrees(const char *when, int step) {
    for (unsigned p = 0; p < 256u; p++) {
        uint16_t a = (uint16_t)(p << 8);
        unsigned bank;
        const uint8_t *r = NULL, *w = NULL;
        if (p != COCO3_IO_PAGE) {
            int32_t i = coco3_ram_index(&m, a);
            unsigned sel = gime_select(&m.gime, a, &bank);
            if (i >= 0) r = w = &m.ram[i];
            else r = sel == GIME_SEL_ROM ? &m.rom[a & 0x7FFFu] : cart_page(&m, a);
        }
        CHECK(m.page[p].read == r && m.page[p].write == w,
              "%s, step %d: page $%02X is not where the GIME decodes it", when, step, p);
    }
    return 0;
}

static uint32_t rnd_s = 1u;
static unsigned rnd(void) {
    rnd_s = rnd_s * 1664525u + 1013904223u;
    return rnd_s >> 16;
}

static int test_map(void) {
    static uint8_t pak[0x4000];
    base_rom();
    for (unsigned i = 0; i < 3u; i++) {
        coco3_config_t cfg;
        coco3_config_default(&cfg);
        cfg.ram_k = i == 0u ? 128u : i == 1u ? 512u : 2048u;
        coco3_init(&m, &cfg, ram);
        coco3_load_rom(&m, rom, sizeof rom);
        coco3_load_cart(&m, pak, sizeof pak);
        coco3_power_on(&m);
        if (map_agrees("power-on", 0)) return 1;
        unsigned moved = 0, others = 0;
        for (int s = 1; s <= 20000; s++) {
            unsigned k = rnd() % 32u;
            uint8_t v = (uint8_t)rnd();
            page_t was[256];
            memcpy(was, m.page, sizeof was);
            if (k < 24u) {
                /* Half of them in the ROMs' and the constant page's banks. */
                if (k & 1u) v |= 0x3Cu;
                bus_write(&m, (uint16_t)(0xFFA0u + rnd() % 16u), v);
                if (memcmp(was, m.page, sizeof was)) moved++;
            } else {
                static const uint16_t at[8] = { 0xFF90, 0xFF90, 0xFF91, 0xFF9B,
                                                0xFFDE, 0xFFDF, 0xFFDE, 0xFF90 };
                bus_write(&m, at[k - 24u], (uint8_t)(k == 24u ? v | 0x48u : v));
                if (memcmp(was, m.page, sizeof was)) others++;
            }
            if (s % 997 == 0) coco3_reset(&m);   /* the extension keeps its own latches */
            if (map_agrees(i == 0u ? "128 KB" : i == 1u ? "512 KB" : "2 MB", s)) return 1;
        }
        CHECK(moved > 1000u && others > 500u, "only %u bank writes and %u others moved the map",
              moved, others);
    }
    return 0;
}

int main(void) {
    if (test_field()) return 1;
    if (test_lines()) return 1;
    if (test_hs_level()) return 1;
    if (test_reset()) return 1;
    if (test_reconfigure()) return 1;
    if (test_map()) return 1;
    TEST_DONE();
}
