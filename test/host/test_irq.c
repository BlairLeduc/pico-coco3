/* test_irq.c — the GIME's interrupts and timer (gime.h, coco3.h,
 * design.md §6 M3): the timer at line rate and at 3.58 MHz, HBORD's and
 * VBORD's points, $FF92's acknowledgement, a source enabled while
 * asserted, the keyboard's EI1, the CPU's IRQ and FIRQ from the GIME,
 * and the timer RESET leaves, on a ROM of the test's own. Each rule beside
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

#define LINE COCO3_LINE_TICKS

/* NOPs everywhere; RESET to $8000, a loop with IRQ and FIRQ masked or
 * not; IRQ to $8100, which acknowledges the GIME's IRQ and counts in
 * $0100; FIRQ to $8120, which acknowledges its FIRQ and counts in
 * $0101. */
static void boot(bool unmask) {
    memset(rom, 0x12, sizeof rom);
    for (unsigned v = 0x7FF0; v < 0x8000; v += 2) { rom[v] = 0x81; rom[v + 1] = 0x00; }
    rom[0x7FF6] = 0x81; rom[0x7FF7] = 0x20;
    rom[0x7FFE] = 0x80; rom[0x7FFF] = 0x00;
    PUT(0x8000, 0x1C, unmask ? 0xAF : 0xFF,       /* ANDCC */
                0x12, 0x20, 0xFD);                /* 8002: NOP; BRA 8002 */
    PUT(0x8100, 0xB6, 0xFF, 0x92,                 /* LDA $FF92 */
                0x7C, 0x01, 0x00,                 /* INC $0100 */
                0x3B);                            /* RTI */
    PUT(0x8120, 0x7C, 0x01, 0x01,                 /* INC $0101 */
                0x7D, 0xFF, 0x93,                 /* TST $FF93 */
                0x3B);                            /* RTI */
    coco3_config_t cfg;
    coco3_config_default(&cfg);
    cfg.gime = part;
    coco3_init(&m, &cfg, ram);
    coco3_load_rom(&m, rom, sizeof rom);
    coco3_power_on(&m);
    coco3_run_field(&m);
}

/* Run until one of `bits` is requested on the GIME's IRQ side; the tick
 * it was seen, within an instruction of it, or 0 past `limit` ticks. */
static uint64_t until(unsigned bits, uint64_t limit) {
    uint64_t end = coco3_ticks(&m) + limit;
    while (!(m.gime.irq & bits)) {
        if (coco3_ticks(&m) > end) return 0;
        coco3_run(&m, 1u);
    }
    return coco3_ticks(&m);
}

static void timer(unsigned n, bool tins) {
    bus_write(&m, 0xFF91, tins ? GIME_INIT1_TINS : 0);
    bus_write(&m, 0xFF95, (uint8_t)n);
    bus_write(&m, 0xFF94, (uint8_t)(n >> 8));   /* the MSB starts it */
}

/* The time from one timer request to the 1+k'th, acknowledging each. */
static uint64_t periods(unsigned k) {
    (void)bus_read(&m, 0xFF92);
    (void)until(GIME_INT_TMR, 100000u * LINE);
    uint64_t t0 = coco3_ticks(&m), t = 0;
    for (unsigned i = 0; i < k; i++) {
        (void)bus_read(&m, 0xFF92);
        t = until(GIME_INT_TMR, 100000u * LINE);
        if (!t) return 0;
    }
    return t - t0;
}

/* ---- the timer -------------------------------------------------------- */

static int test_timer(void) {
    /* At line rate it reaches zero every n + 2 lines, on HS's fall. */
    boot(false);
    bus_write(&m, 0xFF92, GIME_INT_TMR);
    timer(5, false);
    uint64_t p = periods(10);
    CHECK(p >= 10u * 7u * LINE - 48u && p <= 10u * 7u * LINE + 48u,
          "line rate, 5: ten periods of %llu ticks, not 7 lines each",
          (unsigned long long)p);
    /* Control: 6 is a line longer, so the offset is two counts, not one. */
    timer(6, false);
    p = periods(10);
    CHECK(p >= 10u * 8u * LINE - 48u && p <= 10u * 8u * LINE + 48u,
          "line rate, 6: ten periods of %llu ticks, not 8 lines each",
          (unsigned long long)p);

    /* With TINS, every (n + 2) x 4 ticks: 40 periods of 100 are 16,320,
     * where an offset of one would make them 16,160. */
    timer(100, true);
    p = periods(40);
    CHECK(p >= 40u * 102u * 4u - 64u && p <= 40u * 102u * 4u + 64u,
          "TINS, 100: forty periods of %llu ticks, not 16,320", (unsigned long long)p);

    /* The LSB alone does not start it again; the next reload takes it. */
    timer(1000, true);
    (void)until(GIME_INT_TMR, 100000u);
    (void)bus_read(&m, 0xFF92);
    uint64_t t0 = coco3_ticks(&m);
    bus_write(&m, 0xFF95, 0x10);                  /* 1000 -> $310, 784 */
    uint64_t t1 = until(GIME_INT_TMR, 100000u);
    CHECK(t1 - t0 >= 1002u * 4u - 64u && t1 - t0 <= 1002u * 4u + 64u,
          "the LSB alone moved the count in progress: %llu ticks",
          (unsigned long long)(t1 - t0));
    (void)bus_read(&m, 0xFF92);
    p = until(GIME_INT_TMR, 100000u) - t1;
    CHECK(p >= 786u * 4u - 64u && p <= 786u * 4u + 64u,
          "the reload after the LSB alone: %llu ticks, not 3,144", (unsigned long long)p);

    /* A zero count stops it: nothing more is requested. */
    timer(0, false);
    (void)bus_read(&m, 0xFF92);
    CHECK(until(GIME_INT_TMR, 30u * LINE) == 0, "a zero count still requested");
    return 0;
}

/* ---- HBORD and VBORD -------------------------------------------------- */

/* Where in its line HBORD was seen: its point, plus up to an
 * instruction, plus the cycle before the CPU sees it. */
static unsigned hbord_at(void) {
    (void)bus_read(&m, 0xFF92);
    (void)until(GIME_INT_HBORD, 2u * LINE);
    (void)bus_read(&m, 0xFF92);
    uint64_t t = until(GIME_INT_HBORD, 2u * LINE);
    return (unsigned)((t - m.line0) % LINE);
}

static int test_borders(void) {
    boot(false);
    bus_write(&m, 0xFF92, GIME_INT_HBORD);
    unsigned at = hbord_at();
    CHECK(at >= 759u + 16u && at <= 759u + 16u + 48u,
          "HBORD %u ticks into the line, not after 759", at);
    /* Control: a 640-wide mode moves it to 825. */
    bus_write(&m, 0xFF99, 0x04);
    at = hbord_at();
    CHECK(at >= 825u + 16u && at <= 825u + 16u + 48u,
          "640 wide: HBORD %u ticks into the line, not after 825", at);
    /* The CoCo 1/2's modes take no width from VRES. */
    bus_write(&m, 0xFF90, GIME_INIT0_COCO);
    at = hbord_at();
    CHECK(at >= 759u + 16u && at <= 759u + 16u + 48u,
          "the CoCo modes: HBORD %u ticks into the line, not after 759", at);

    /* VBORD ends the picture: seven lines of sync, the top border's and the
     * active area's after FS falls. */
    static const struct { uint8_t init0, vmode, vres; unsigned line; } v[] = {
        { 0x00, 0x00, 0x00, 7u + 36u + 192u },    /* 192 lines */
        { 0x00, 0x00, 0x60, 7u + 19u + 225u },    /* 225 lines */
        { 0x00, 0x00, 0x20, 7u + 34u + 199u },    /* 199 lines */
        { 0x00, 0x08, 0x00, 7u + 63u + 192u },    /* 50 Hz */
        { 0x80, 0x00, 0x00, 7u + 36u + 192u },    /* the CoCo 1/2's modes */
        { 0x80, 0x00, 0x60, 7u + 19u + 225u },    /* and LPF in them (GIMETST1) */
    };
    for (unsigned i = 0; i < sizeof v / sizeof v[0]; i++) {
        boot(false);
        bus_write(&m, 0xFF90, v[i].init0);
        bus_write(&m, 0xFF98, v[i].vmode);
        bus_write(&m, 0xFF99, v[i].vres);
        bus_write(&m, 0xFF92, GIME_INT_VBORD);
        coco3_run_field(&m);                      /* the shape latches at FS's fall */
        (void)bus_read(&m, 0xFF92);
        uint64_t t = until(GIME_INT_VBORD, 400u * LINE);
        unsigned line = (unsigned)((t - m.line0) / LINE);
        CHECK(t && line == v[i].line, "mode %u: VBORD on line %u, not %u", i, line, v[i].line);
    }
    /* Control: LPF's fourth choice has no picture to end. */
    boot(false);
    bus_write(&m, 0xFF99, 0x40);
    bus_write(&m, 0xFF92, GIME_INT_VBORD);
    coco3_run_field(&m);
    (void)bus_read(&m, 0xFF92);
    CHECK(until(GIME_INT_VBORD, 3u * 263u * LINE) == 0, "VBORD with no picture");
    return 0;
}

/* To `off` ticks into line `n` of this field, or up to an instruction
 * past it. */
static void run_to(unsigned n, unsigned off) {
    uint64_t at = m.line0 + (uint64_t)n * LINE + off, now = coco3_ticks(&m);
    if (at > now) coco3_run(&m, (uint32_t)(at - now));
}

/* A write moves the line's points from the next point on, as XRoar takes
 * them: the vertical-border point as the line begins, the horizontal as
 * it reaches the vertical. */
static int test_mid_line(void) {
    boot(false);
    bus_write(&m, 0xFF92, GIME_INT_HBORD);
    run_to(100, 400);                             /* past this line's VB point */
    (void)bus_read(&m, 0xFF92);
    bus_write(&m, 0xFF99, 0x04);                  /* 640 wide */
    uint64_t t = until(GIME_INT_HBORD, LINE);
    unsigned at = (unsigned)((t - m.line0) % LINE);
    CHECK(t && at >= 759u + 16u && at <= 759u + 16u + 48u,
          "the line written in: HBORD %u ticks in, not after 759", at);
    /* Control: the next line takes the new width. */
    (void)bus_read(&m, 0xFF92);
    t = until(GIME_INT_HBORD, 2u * LINE);
    at = (unsigned)((t - m.line0) % LINE);
    CHECK(t && at >= 825u + 16u && at <= 825u + 16u + 48u,
          "the next line: HBORD %u ticks in, not after 825", at);

    /* VBORD on line 235 keeps that line's point, 225, though a write
     * before it would make it 161. */
    boot(false);
    bus_write(&m, 0xFF92, GIME_INT_VBORD);
    run_to(235, 100);
    bus_write(&m, 0xFF99, 0x04);
    t = until(GIME_INT_VBORD, 2u * LINE);
    at = (unsigned)((t - m.line0) % LINE);
    CHECK(t && at >= 225u + 16u && at <= 225u + 16u + 48u,
          "VBORD %u ticks into its line, not after 225", at);

    /* A shorter top border written after the line it would have ended on
     * takes effect from the next line: the picture begins on line 31, and
     * ends 192 lines on, though 7 + 19 is 26 (XRoar counts every line). */
    boot(false);
    bus_write(&m, 0xFF92, GIME_INT_VBORD);
    run_to(30, 500);
    bus_write(&m, 0xFF99, 0x60);
    t = until(GIME_INT_VBORD, 300u * LINE);
    unsigned line = (unsigned)((t - m.line0) / LINE);
    CHECK(t && line == 31u + 192u, "the border cut short: VBORD on line %u, not 223", line);
    /* Control: written before line 26, the picture begins there. */
    boot(false);
    bus_write(&m, 0xFF92, GIME_INT_VBORD);
    run_to(20, 500);
    bus_write(&m, 0xFF99, 0x60);
    t = until(GIME_INT_VBORD, 300u * LINE);
    line = (unsigned)((t - m.line0) / LINE);
    CHECK(t && line == 26u + 192u, "the border written early: VBORD on line %u, not 218", line);
    return 0;
}

/* VBORD is asserted from its point until FS falls: enabled late, as
 * GIMETST1 does, it is latched at once (design.md §7). */
static int test_vbord_late(void) {
    static const struct { unsigned line; bool latched; } v[] = {
        { 100u, false },                          /* in the picture */
        { 234u, false },
        { 240u, true }, { 262u, true },           /* below it */
        { 263u + 2u, false }, { 263u + 20u, false },   /* FS, and the top border */
    };
    for (unsigned i = 0; i < sizeof v / sizeof v[0]; i++) {
        for (unsigned side = 0; side < 2; side++) {
            boot(false);
            /* Past the fall, the GIME has first seen it asserted. */
            if (v[i].line > 263u) {
                run_to(240, 100);
                (void)bus_read(&m, 0xFF92);
                CHECK(m.gime.il & GIME_INT_VBORD, "VBORD not asserted on line 240");
                uint64_t was = m.line0;
                coco3_run(&m, (v[i].line - 240u) * LINE);
                CHECK(m.line0 != was, "line %u: FS has not fallen", v[i].line);
            } else {
                run_to(v[i].line, 100);
            }
            bus_write(&m, (uint16_t)(0xFF92u + side), GIME_INT_VBORD);
            unsigned got = side ? m.gime.firq : m.gime.irq;
            CHECK((got == GIME_INT_VBORD) == v[i].latched, "VBORD enabled on line %u: $%02X in $FF9%u",
                  v[i].line, got, 2u + side);
            if (!v[i].latched) continue;
            /* Read, it is not latched again until the next picture's end. */
            (void)bus_read(&m, (uint16_t)(0xFF92u + side));
            coco3_run(&m, 2u * LINE);
            CHECK(!(side ? m.gime.firq : m.gime.irq), "VBORD again two lines after its read");
        }
    }
    /* Control: as the trace against XRoar has it, an edge only. */
    boot(false);
    m.xroar_clock = true;
    run_to(240, 100);
    bus_write(&m, 0xFF92, GIME_INT_VBORD);
    CHECK(!m.gime.irq, "xroar_clock: VBORD latched late");
    return 0;
}

/* The 1987 part: the timer's offset is one count, HBORD is at 751 ticks
 * in the CoCo 1/2's modes and low resolution, 753 in high, and 817 in
 * the 640-wide; VBORD at 137. Then the 1986 again, by a power-on. */
static int test_1987(void) {
    part = COCO3_GIME_1987;
    boot(false);
    bus_write(&m, 0xFF92, GIME_INT_TMR);
    timer(5, false);
    uint64_t p = periods(10);
    CHECK(p >= 10u * 6u * LINE - 48u && p <= 10u * 6u * LINE + 48u,
          "1987, 5: ten periods of %llu ticks, not 6 lines each", (unsigned long long)p);
    timer(100, true);
    p = periods(40);
    CHECK(p >= 40u * 101u * 4u - 64u && p <= 40u * 101u * 4u + 64u,
          "1987, TINS, 100: forty periods of %llu ticks, not 16,160", (unsigned long long)p);
    static const struct { uint8_t init0, vmode, vres; unsigned hb; } v[] = {
        { 0x80, 0x00, 0x00, 751 }, { 0x00, 0x80, 0x00, 751 }, { 0x00, 0x80, 0x1A, 753 },
        { 0x00, 0x80, 0x1E, 817 }, { 0x00, 0x00, 0x04, 815 },
    };
    for (unsigned i = 0; i < sizeof v / sizeof v[0]; i++) {
        bus_write(&m, 0xFF90, v[i].init0);
        bus_write(&m, 0xFF98, v[i].vmode);
        bus_write(&m, 0xFF99, v[i].vres);
        CHECK(gime_hb_ticks(&m.gime) == v[i].hb, "1987, mode %u: HBORD at %u, not %u", i,
              gime_hb_ticks(&m.gime), v[i].hb);
        bus_write(&m, 0xFF92, GIME_INT_HBORD);
        unsigned at = hbord_at();
        CHECK(at >= v[i].hb + 16u && at <= v[i].hb + 16u + 48u, "1987, mode %u: HBORD seen at %u", i, at);
    }
    boot(false);
    bus_write(&m, 0xFF92, GIME_INT_VBORD);
    uint64_t t = until(GIME_INT_VBORD, 400u * LINE);
    unsigned at = (unsigned)((t - m.line0) % LINE);
    CHECK(t && at >= 137u + 16u && at <= 137u + 16u + 48u, "1987: VBORD at %u, not after 137", at);
    /* RESET keeps the part. */
    coco3_reset(&m);
    CHECK(m.gime.y1987 && gime_vb_ticks(&m.gime) == 137u, "RESET changed the GIME");
    m.cfg.gime = COCO3_GIME_1986;
    coco3_power_on(&m);
    CHECK(!m.gime.y1987 && gime_vb_ticks(&m.gime) == 225u, "a power-on did not take the 1986");
    part = COCO3_GIME_1986;
    return 0;
}

/* ---- the registers ---------------------------------------------------- */

static int test_registers(void) {
    boot(false);
    timer(3, false);
    bus_write(&m, 0xFF92, GIME_INT_TMR);
    (void)until(GIME_INT_TMR, 10u * LINE);
    /* $FF92 returns the requests under the bus's top bits, and clears them. */
    uint8_t v = bus_read(&m, 0xFF92);
    CHECK((v & 0x3Fu) == GIME_INT_TMR, "$FF92 read %02X", v);
    CHECK(m.gime.irq == 0, "the read left %02X", m.gime.irq);
    /* Control: a source not enabled is never latched. */
    bus_write(&m, 0xFF92, GIME_INT_HBORD);
    coco3_run(&m, 20u * LINE);
    CHECK(!(m.gime.irq & GIME_INT_TMR), "TMR latched while disabled");
    /* Disabling a source drops its request. */
    CHECK(m.gime.irq & GIME_INT_HBORD, "HBORD not latched");
    bus_write(&m, 0xFF92, 0);
    CHECK(m.gime.irq == 0, "disabling left %02X", m.gime.irq);

    /* Enabling TMR on a zero count latches it at once (XRoar's IRQENR). */
    timer(0, false);
    bus_write(&m, 0xFF92, GIME_INT_TMR);
    CHECK(m.gime.irq & GIME_INT_TMR, "TMR not latched on a zero count");
    /* Control: on a running count it waits. */
    bus_write(&m, 0xFF92, 0);
    timer(50, false);
    bus_write(&m, 0xFF92, GIME_INT_TMR);
    CHECK(!(m.gime.irq & GIME_INT_TMR), "TMR latched on a running count");
    return 0;
}

/* ---- EI1, the keyboard ------------------------------------------------ */

static int test_keyboard(void) {
    boot(false);
    bus_write(&m, 0xFF03, 0x00);                  /* PIA0 port B: columns out */
    bus_write(&m, 0xFF02, 0xFF);
    bus_write(&m, 0xFF03, 0x04);
    bus_write(&m, 0xFF02, 0xFE);                  /* column 0 low */
    bus_write(&m, 0xFF92, GIME_INT_EI1);
    coco3_run(&m, LINE);
    CHECK(!(m.gime.irq & GIME_INT_EI1), "EI1 with no key");
    /* Control: a key in a column driven high asserts nothing. */
    coco3_key_set(&m, 2, 1, true);
    coco3_run(&m, LINE);
    CHECK(!(m.gime.irq & GIME_INT_EI1), "EI1 from a column not driven");
    coco3_key_set(&m, 2, 1, false);
    coco3_key_set(&m, 2, 0, true);
    coco3_run(&m, 64u);
    CHECK(m.gime.irq & GIME_INT_EI1, "no EI1 from a key in the driven column");
    /* It is an edge: acknowledged, it stays clear with the key held... */
    (void)bus_read(&m, 0xFF92);
    coco3_run(&m, LINE);
    CHECK(!(m.gime.irq & GIME_INT_EI1), "EI1 again with the key held");
    /* ...but enabling it while asserted latches it. */
    bus_write(&m, 0xFF92, 0);
    bus_write(&m, 0xFF92, GIME_INT_EI1);
    CHECK(m.gime.irq & GIME_INT_EI1, "enabling EI1 with a key held latched nothing");
    return 0;
}

/* ---- the CPU's lines -------------------------------------------------- */

static int test_cpu(void) {
    /* TMR every 52 lines on FIRQ: about 50 in ten fields of 2,630 lines. */
    boot(true);
    timer(50, false);
    bus_write(&m, 0xFF93, GIME_INT_TMR);
    bus_write(&m, 0xFF90, GIME_INIT0_FEN);
    for (int f = 0; f < 10; f++) coco3_run_field(&m);
    unsigned firqs = bus_read(&m, 0x0101), irqs = bus_read(&m, 0x0100);
    CHECK(firqs >= 50u && firqs <= 51u && irqs == 0, "%u FIRQs, %u IRQs in ten fields", firqs, irqs);

    /* Control: FEN clear, the request is latched and no FIRQ taken. */
    boot(true);
    timer(50, false);
    bus_write(&m, 0xFF93, GIME_INT_TMR);
    for (int f = 0; f < 3; f++) coco3_run_field(&m);
    CHECK(bus_read(&m, 0x0101) == 0 && (m.gime.firq & GIME_INT_TMR),
          "FEN clear: %u FIRQs, requests %02X", bus_read(&m, 0x0101), m.gime.firq);
    /* Setting it takes the latched request at once. */
    bus_write(&m, 0xFF90, GIME_INIT0_FEN);
    coco3_run(&m, 200u);
    CHECK(bus_read(&m, 0x0101) == 1, "%u FIRQs once FEN was set", bus_read(&m, 0x0101));

    /* The same on IRQ with IEN. */
    boot(true);
    timer(50, false);
    bus_write(&m, 0xFF92, GIME_INT_TMR);
    bus_write(&m, 0xFF90, GIME_INIT0_IEN);
    for (int f = 0; f < 10; f++) coco3_run_field(&m);
    irqs = bus_read(&m, 0x0100);
    firqs = bus_read(&m, 0x0101);
    CHECK(irqs >= 50u && irqs <= 51u && firqs == 0, "%u IRQs, %u FIRQs in ten fields", irqs, firqs);
    return 0;
}

/* ---- RESET ------------------------------------------------------------ */

static int test_reset(void) {
    /* RESET writes $FF94 zero before $FF95, so the timer runs once more
     * from $FF95's old value: TMR, enabled at once, waits 16 + 2 lines. */
    boot(false);
    timer(16, false);
    coco3_reset(&m);
    bus_write(&m, 0xFF92, GIME_INT_TMR);
    CHECK(!(m.gime.irq & GIME_INT_TMR), "TMR latched at once after RESET");
    uint64_t t = until(GIME_INT_TMR, 40u * LINE);
    unsigned line = (unsigned)((t - m.lines_start) / LINE) + 1u;
    CHECK(t && line == 18u, "after RESET, TMR on line %u, not 18", line);
    /* ...then the count is zero, and it stops. */
    (void)bus_read(&m, 0xFF92);
    CHECK(until(GIME_INT_TMR, 40u * LINE) == 0, "the timer ran on after RESET");

    /* Control: with $FF95 zero, the count is zero from RESET. */
    boot(false);
    timer(0x100, false);
    coco3_reset(&m);
    bus_write(&m, 0xFF92, GIME_INT_TMR);
    CHECK(m.gime.irq & GIME_INT_TMR, "a zero $FF95: TMR not latched at once");
    return 0;
}

int main(void) {
    if (test_timer()) return 1;
    if (test_borders()) return 1;
    if (test_mid_line()) return 1;
    if (test_vbord_late()) return 1;
    if (test_1987()) return 1;
    if (test_registers()) return 1;
    if (test_keyboard()) return 1;
    if (test_cpu()) return 1;
    if (test_reset()) return 1;
    TEST_DONE();
}
