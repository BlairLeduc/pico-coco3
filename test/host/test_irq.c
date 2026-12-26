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

    /* A zero count stops it: one request as HS takes it (test_timer_zero),
     * and nothing more. */
    timer(0, false);
    coco3_run(&m, 2u * LINE);
    CHECK(bus_read(&m, 0xFF92) & GIME_INT_TMR, "no request as the count was made zero");
    CHECK(until(GIME_INT_TMR, 30u * LINE) == 0, "a zero count still requested");
    return 0;
}

static void run_to(unsigned n, unsigned off);

/* What the real timers do that XRoar's does not (GIME Twins' reports,
 * design.md §7), each beside XRoar's as the control. */
static int test_timer_state(void) {
    for (unsigned k = 0; k < 4u; k++) {
        part = k & 1u ? COCO3_GIME_1987 : COCO3_GIME_1986;
        bool xr = k >= 2u;
        const char *who = xr ? "xroar_clock" : k ? "1987" : "1986";
        /* The LSB alone starts a stopped timer: n + 2 lines, both parts. */
        boot(false);
        m.xroar_clock = xr;
        bus_write(&m, 0xFF92, GIME_INT_TMR);
        timer(0, false);
        coco3_run(&m, 3u * LINE);
        run_to(100, 400);
        bus_write(&m, 0xFF95, 5);
        coco3_run(&m, 2u * LINE);
        (void)bus_read(&m, 0xFF92);
        uint64_t t = until(GIME_INT_TMR, 20u * LINE);
        CHECK(xr ? t == 0 : (t - m.line0) / LINE == 107u, "%s: the LSB alone, on line %u", who,
              (unsigned)((t - m.line0) / LINE));
        /* The clock's change does not start the count again: 100 less 40
         * lines, then the rest at 3.58 MHz. */
        boot(false);
        m.xroar_clock = xr;
        run_to(10, 400);
        bus_write(&m, 0xFF92, GIME_INT_TMR);
        timer(100, false);
        coco3_run(&m, 40u * LINE);
        (void)bus_read(&m, 0xFF92);
        uint64_t from = coco3_ticks(&m);
        bus_write(&m, 0xFF91, GIME_INIT1_TINS);
        t = until(GIME_INT_TMR, 2u * LINE);
        CHECK(t && (t - from < 64u * 4u + 64u) == !xr, "%s: after the clock's change, %u ticks", who,
              (unsigned)(t - from));
        /* The MSB written again while it runs: n + 1 lines on both. */
        boot(false);
        m.xroar_clock = xr;
        bus_write(&m, 0xFF92, GIME_INT_TMR);
        timer(200, false);
        run_to(100, 400);
        (void)bus_read(&m, 0xFF92);
        timer(5, false);
        coco3_run(&m, 2u * LINE);
        (void)bus_read(&m, 0xFF92);
        t = until(GIME_INT_TMR, 20u * LINE);
        unsigned want = 106u + (k == 2u ? 1u : 0u);
        CHECK((t - m.line0) / LINE == want, "%s: the MSB again, on line %u, not %u", who,
              (unsigned)((t - m.line0) / LINE), want);
        /* The text's blink flips at every second expiry. */
        boot(false);
        m.xroar_clock = xr;
        timer(5, false);
        unsigned flips = 0;
        uint32_t half = 0;
        for (unsigned i = 0; i < 7u * 6u * 20u; i++) {
            bool b = m.blink;
            coco3_run(&m, LINE);
            flips += b != m.blink;
            half += m.blink;
        }
        unsigned per = 2u * (k & 1u ? 6u : 7u), all = 7u * 6u * 20u;
        CHECK(flips >= all / per - 1u && flips <= all / per + 1u, "%s: %u flips in %u lines", who, flips, all);
        CHECK(half > all / 3u && half < 2u * all / 3u, "%s: set for %u lines of %u", who, half, all);
    }
    part = COCO3_GIME_1986;
    return 0;
}

/* A zero written to a running timer interrupts, as GIMESCOR has it on a
 * real CoCo 3 (design.md §7): at line rate as HS next falls, or on the
 * 1987 part at once where HS is low already. */
static int test_timer_zero(void) {
    for (unsigned k = 0; k < 2u; k++) {
        part = k ? COCO3_GIME_1987 : COCO3_GIME_1986;
        static const unsigned at[] = { 8u, 40u, 100u, 500u, 880u };
        for (unsigned i = 0; i < sizeof at / sizeof at[0]; i++) {
            boot(false);
            bus_write(&m, 0xFFD9, 0);         /* 1.79 MHz */
            bus_write(&m, 0xFF92, GIME_INT_TMR);
            timer(200, false);
            run_to(100, at[i]);
            (void)bus_read(&m, 0xFF92);
            timer(0, false);
            unsigned in = (unsigned)((coco3_ticks(&m) - m.line0) % LINE);
            bool now = k && in <= 72u;   /* the write is 8 ticks back, and the GIME 8 early */
            coco3_run(&m, 32u);
            CHECK(!!(m.gime.irq & GIME_INT_TMR) == (now || in > 880u), "%s, zero at %u: $%02X soon after",
                  k ? "1987" : "1986", in, m.gime.irq);
            coco3_run(&m, LINE);
            CHECK(bus_read(&m, 0xFF92) & GIME_INT_TMR, "%s, zero at %u: no request in a line",
                  k ? "1987" : "1986", in);
            CHECK(until(GIME_INT_TMR, 10u * LINE) == 0, "zero at %u: requested again", in);
        }
        /* With TINS, the 3.58 MHz clock takes it. */
        boot(false);
        bus_write(&m, 0xFF92, GIME_INT_TMR);
        timer(4000, true);
        run_to(100, 400);
        (void)bus_read(&m, 0xFF92);
        timer(0, true);
        coco3_run(&m, 32u);
        CHECK(m.gime.irq & GIME_INT_TMR, "TINS: a zero written requested nothing");
        /* At 0.89 MHz the 1987 part takes it at once wherever HS is
         * (GIME Twins' reports); the 1986 waits. */
        boot(false);
        bus_write(&m, 0xFF92, GIME_INT_TMR);
        timer(200, false);
        run_to(100, 500);
        (void)bus_read(&m, 0xFF92);
        timer(0, false);
        coco3_run(&m, 32u);
        CHECK(!!(m.gime.irq & GIME_INT_TMR) == (k != 0), "%s, slow: $%02X soon after a zero",
              k ? "1987" : "1986", m.gime.irq);
    }
    part = COCO3_GIME_1986;
    /* Control: XRoar's requests nothing. */
    boot(false);
    m.xroar_clock = true;
    bus_write(&m, 0xFF92, GIME_INT_TMR);
    timer(200, false);
    (void)bus_read(&m, 0xFF92);
    timer(0, false);
    CHECK(until(GIME_INT_TMR, 10u * LINE) == 0, "xroar_clock: a zero written requested");
    return 0;
}

/* ---- HBORD and VBORD -------------------------------------------------- */

/* Where in its line HBORD was seen: 8 ticks before its point
 * (COCO3_GIME_EARLY_TICKS, design.md §7), plus up to an instruction,
 * plus the cycle before the CPU sees it. */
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
    CHECK(at >= 759u - 8u + 16u && at <= 759u - 8u + 16u + 48u,
          "HBORD %u ticks into the line, not after 759", at);
    /* Control: a 640-wide mode moves it to 825. */
    bus_write(&m, 0xFF99, 0x04);
    at = hbord_at();
    CHECK(at >= 825u - 8u + 16u && at <= 825u - 8u + 16u + 48u,
          "640 wide: HBORD %u ticks into the line, not after 825", at);
    /* The CoCo 1/2's modes take no width from VRES. */
    bus_write(&m, 0xFF90, GIME_INIT0_COCO);
    at = hbord_at();
    CHECK(at >= 759u - 8u + 16u && at <= 759u - 8u + 16u + 48u,
          "the CoCo modes: HBORD %u ticks into the line, not after 759", at);

    /* VBORD ends the picture: seven lines of sync, the top border's and the
     * active area's after FS falls. */
    static const struct { uint8_t init0, vmode, vres; unsigned line; } v[] = {
        { 0x00, 0x00, 0x00, 7u + 36u + 192u },    /* 192 lines */
        { 0x00, 0x00, 0x60, 7u + 19u + 225u },    /* 225 lines */
        { 0x00, 0x00, 0x20, 7u + 34u + 199u },    /* 199 lines */
        { 0x00, 0x08, 0x00, 7u + 63u + 192u },    /* 50 Hz */
        { 0x00, 0x08, 0x20, 7u + 59u + 201u },    /* and 201 lines there */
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
    CHECK(t && at >= 759u - 8u + 16u && at <= 759u - 8u + 16u + 48u,
          "the line written in: HBORD %u ticks in, not after 759", at);
    /* Control: the next line takes the new width. */
    (void)bus_read(&m, 0xFF92);
    t = until(GIME_INT_HBORD, 2u * LINE);
    at = (unsigned)((t - m.line0) % LINE);
    CHECK(t && at >= 825u - 8u + 16u && at <= 825u - 8u + 16u + 48u,
          "the next line: HBORD %u ticks in, not after 825", at);

    /* VBORD on line 235 keeps that line's point, 225 less the 1986
     * part's 4 (design.md §7), though a write before it would make it 157. */
    boot(false);
    bus_write(&m, 0xFF92, GIME_INT_VBORD);
    run_to(235, 100);
    bus_write(&m, 0xFF99, 0x04);
    t = until(GIME_INT_VBORD, 2u * LINE);
    at = (unsigned)((t - m.line0) % LINE);
    CHECK(t && at >= 221u + 16u && at <= 221u + 16u + 48u,
          "VBORD %u ticks into its line, not after 221", at);

    /* A shorter top border written after the line the picture would have
     * begun on misses it: none this field, and the next begins on 26 and
     * ends on 251 (design.md §7, M23). XRoar begins it on the next line. */
    boot(false);
    bus_write(&m, 0xFF92, GIME_INT_VBORD);
    run_to(30, 500);
    bus_write(&m, 0xFF99, 0x60);
    uint32_t field = m.fields;
    t = until(GIME_INT_VBORD, 600u * LINE);
    unsigned line = (unsigned)((t - m.line0) / LINE);
    CHECK(t && line == 251u && m.fields == field + 1u, "the border cut short: VBORD on line %u, %u fields on",
          line, m.fields - field);
    /* Control: written before line 26, the picture begins there. */
    boot(false);
    bus_write(&m, 0xFF92, GIME_INT_VBORD);
    run_to(20, 500);
    bus_write(&m, 0xFF99, 0x60);
    t = until(GIME_INT_VBORD, 300u * LINE);
    line = (unsigned)((t - m.line0) / LINE);
    CHECK(t && line == 251u, "the border written early: VBORD on line %u, not 251", line);
    /* A picture whose end is missed goes on through FS. */
    boot(false);
    bus_write(&m, 0xFF99, 0x60);
    run_to(100, 500);
    bus_write(&m, 0xFF99, 0x40);
    field = m.fields;
    coco3_run(&m, 300u * LINE);
    CHECK(m.fields == field + 1u && m.v_active && !(m.gime.il & GIME_INT_VBORD), "no picture through FS");
    bus_write(&m, 0xFF99, 0x60);
    run_to(252, 500);
    CHECK(!m.v_active, "the picture did not end on line 251");
    /* Nor does a line after the end's end it, stepping every line for a
     * frame or only those that count. */
    for (unsigned k = 0; k < 2u; k++) {
        static video_frame_t f;
        boot(false);
        coco3_set_frame(&m, k ? &f : NULL);
        bus_write(&m, 0xFF99, 0x60);
        coco3_run_field(&m);
        run_to(240, 500);
        bus_write(&m, 0xFF99, 0x00);              /* 235 has gone by */
        run_to(260, 500);
        CHECK(m.v_active, "%s: line 235 taken after it", k ? "a frame" : "no frame");
        run_to(100, 0);
        coco3_run_field(&m);
        run_to(236, 0);
        CHECK(!m.v_active, "%s: the next 235 missed", k ? "a frame" : "no frame");
        coco3_set_frame(&m, NULL);
    }

    /* H50 cleared within a field of 314 lines: it ends on 263, or past it
     * on the next line whose count less 2 has all of 261's bits. */
    static const struct { unsigned at, lines; } h[] = {
        { 100u, 263u }, { 261u, 263u }, { 280u, 281u }, { 313u, COCO3_FIELD_LINES_MOST },
    };
    for (unsigned i = 0; i < sizeof h / sizeof h[0]; i++) {
        boot(false);
        bus_write(&m, 0xFF98, 0x08);
        coco3_run_field(&m);
        coco3_run_field(&m);
        run_to(h[i].at, 500);
        bus_write(&m, 0xFF98, 0x00);
        uint64_t was = m.field_start;
        coco3_run_field(&m);
        CHECK((m.field_start - was) / LINE == h[i].lines, "H50 cleared on line %u: a field of %u lines", h[i].at,
              (unsigned)((m.field_start - was) / LINE));
    }
    return 0;
}

/* VBORD is asserted from its point to the next picture: enabled late, as
 * GIMETST1 and GIMESCOR do, it is latched at once (design.md §7). */
static int test_vbord_late(void) {
    static const struct { unsigned line; bool latched; } v[] = {
        { 100u, false },                          /* in the picture */
        { 234u, false },
        { 240u, true }, { 262u, true },           /* below it */
        { 263u + 2u, true }, { 263u + 42u, true },     /* FS, and the top border */
        { 263u + 44u, false },                    /* the picture again */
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

/* HBORD is asserted outside the active area: enabled there it is latched
 * at once, and in it not until the area ends (GIMESCOR, design.md §7). */
static int test_hbord_late(void) {
    static const struct { unsigned off; bool latched; } v[] = {
        { 100u, true }, { 200u, true }, { 300u, false }, { 600u, false }, { 800u, true },
    };
    for (unsigned i = 0; i < sizeof v / sizeof v[0]; i++) {
        for (unsigned side = 0; side < 4; side++) {
            boot(false);
            m.xroar_clock = side >= 2u;   /* the control: an edge alone */
            run_to(100, v[i].off);
            bus_write(&m, (uint16_t)(0xFF92u + (side & 1u)), GIME_INT_HBORD);
            unsigned got = side & 1u ? m.gime.firq : m.gime.irq;
            CHECK(got == (v[i].latched && side < 2u ? GIME_INT_HBORD : 0u),
                  "HBORD enabled at %u: $%02X (%u)", v[i].off, got, side);
            CHECK(!(m.gime.il & GIME_INT_HBORD), "HBORD's level kept");
        }
    }
    /* Where it begins, to a fast cycle: 8 ticks before the point. */
    unsigned held = 0, clear = 0;
    for (unsigned off = 700; off < 790u; off += 4u) {
        boot(false);
        bus_write(&m, 0xFFD9, 0);                     /* 1.79 MHz */
        run_to(100, off);
        unsigned w = (unsigned)((coco3_ticks(&m) - m.line0) % LINE) - 8u;   /* the write's cycle */
        bus_write(&m, 0xFF92, GIME_INT_HBORD);
        bool want = w + 8u >= 759u;
        CHECK(!!m.gime.irq == want, "HBORD enabled at %u: $%02X", w, m.gime.irq);
        if (want) held++; else clear++;
    }
    CHECK(held > 0 && clear > 0, "HBORD's edge not crossed: %u, %u", held, clear);
    return 0;
}

/* A PIA's interrupt reaches the CPU with its flag, not XRoar's 1 us later,
 * and a read of its data as the flag sets does not lose it (GIMESCOR,
 * design.md §7). FS's fall is tried against every phase of a loop of
 * reads, 5 cycles each. */
static int test_pia(void) {
    for (unsigned k = 0; k < 2u; k++) {
        unsigned lost = 0, seen = 0;
        for (unsigned d = 0; d < 10u; d++) {
            boot(false);
            m.xroar_clock = k != 0;
            bus_write(&m, 0xFFD9, 0);                 /* 1.79 MHz */
            bus_write(&m, 0xFF03, 0x05);              /* CB1 on its fall, IRQ on */
            (void)bus_read(&m, 0xFF02);
            uint64_t fs = m.line0 + 263u * LINE + 221u, now = coco3_ticks(&m);
            coco3_run(&m, (uint32_t)(fs - now - 160u));
            /* NOPs, 2 cycles, for the phase, then LDA $FF02 across the fall. */
            static const uint8_t prog[] = { 0xB6, 0xFF, 0x02 };
            for (unsigned i = 0; i < 48u; i++)
                bus_write(&m, (uint16_t)(0x0200u + i), i < d % 5u ? 0x12u : prog[(i - d % 5u) % 3u]);
            m.cpu.pc = 0x0200u;
            m.cpu.cc &= (uint8_t)~0x10u;
            bus_write(&m, 0x0100, 0);
            for (unsigned i = 0; i < 16u && m.cpu.pc < 0x022Cu; i++) coco3_run(&m, 1u);
            if (m.cpu.pc >= 0x8000u) seen++; else lost++;
        }
        CHECK(k ? lost > 0u : lost == 0u, "%s: %u of 10 of FS's interrupts lost to a read, %u taken",
              k ? "xroar_clock" : "ours", lost, seen);
    }
    /* The flag outlives a read in the cycle it sets, and no later one. */
    unsigned kept = 0, cleared = 0;
    for (unsigned back = 0; back < 160u; back += 8u) {
        boot(false);
        bus_write(&m, 0xFFD9, 0);
        bus_write(&m, 0xFF03, 0x05);
        (void)bus_read(&m, 0xFF02);
        uint64_t fs = m.line0 + 263u * LINE + 221u;
        /* A run of NOPs, 2 cycles, and before it for every other one the
         * BRA, 3, so that every cycle is tried. */
        coco3_run(&m, (uint32_t)(fs - 1000u - coco3_ticks(&m)));
        if (back & 8u) { m.cpu.pc = 0x8003; coco3_run(&m, 1u); }
        m.cpu.pc = 0x9000;
        coco3_run(&m, (uint32_t)(fs + 80u - back - coco3_ticks(&m)));
        uint64_t w = coco3_ticks(&m);
        if (w < fs) continue;
        (void)bus_read(&m, 0xFF02);
        bool flag = (m.pia0.b.cr & MC6821_CR_IRQ1) != 0;
        CHECK(flag == (w - fs < 8u), "FS's flag %s by a read %u ticks after it",
              flag ? "kept" : "cleared", (unsigned)(w - fs));
        if (flag) kept++; else cleared++;
    }
    CHECK(kept > 0 && cleared > 0, "no read as the flag sets: %u kept, %u cleared", kept, cleared);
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
        CHECK(at >= v[i].hb - 8u + 16u && at <= v[i].hb - 8u + 16u + 48u, "1987, mode %u: HBORD seen at %u", i, at);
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
    coco3_run(&m, 2u * LINE);                     /* HS takes the zero */
    bus_write(&m, 0xFF92, GIME_INT_TMR);
    CHECK(m.gime.irq & GIME_INT_TMR, "TMR not latched on a zero count");
    /* Control: on a running count it waits. */
    bus_write(&m, 0xFF92, 0);
    timer(50, false);
    coco3_run(&m, 2u * LINE);                     /* a clock has loaded it */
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
    /* And the strobe alone moves it: the key's column let go, then taken
     * low again with the key still held. */
    bus_write(&m, 0xFF02, 0xFF);
    coco3_run(&m, 64u);
    (void)bus_read(&m, 0xFF92);
    coco3_run(&m, 64u);
    CHECK(!(m.gime.irq & GIME_INT_EI1), "EI1 with the key's column not driven");
    bus_write(&m, 0xFF02, 0xFE);
    coco3_run(&m, 64u);
    CHECK(m.gime.irq & GIME_INT_EI1, "no EI1 from a strobe with a key held");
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

/* ---- asking when nothing is due ---------------------------------------- */

static uint32_t s_seed = 0x2545F491u;
static uint32_t rnd(uint32_t n) {
    s_seed ^= s_seed << 13;
    s_seed ^= s_seed >> 17;
    s_seed ^= s_seed << 5;
    return s_seed % n;
}

/* Programs of random instructions on the PIAs' and the GIME's registers,
 * with random waits, keys and masks, on two machines: one with a frame,
 * whose accesses stop at once where nothing is due (before_io), and one
 * without, which knows no next line (fs_due) and so brings every part up at
 * every access. What each reads goes to RAM, and all of it is compared. */
static int test_polling(void) {
    static uint8_t ram_b[COCO3_RAM_MAX];
    static coco3_t b;
    static video_frame_t frame;
    static const uint8_t regs[] = { 0x00, 0x01, 0x02, 0x03, 0x00, 0x01, 0x02, 0x03, 0x20, 0x21, 0x22,
                                    0x23, 0x91, 0x92, 0x93, 0x94, 0x95 };
    static const uint8_t rmw[] = { 0x7F, 0x7C, 0x73, 0x7D, 0xB6, 0xB6, 0xFC };   /* CLR INC COM TST LDA LDA LDD */
    unsigned irqs = 0;
    for (unsigned trial = 0; trial < 300u; trial++) {
        coco3_gime_t was = part;
        part = trial & 1u ? COCO3_GIME_1987 : COCO3_GIME_1986;
        boot(true);
        part = was;
        unsigned at = 0x8200u;
        /* A stack, the GIME's interrupts on in half, unmasked, to the program. */
        PUT(0x8000, 0x10, 0xCE, 0x04, 0x00, 0x86, trial & 2u ? 0x30 : 0x00, 0xB7, 0xFF, 0x90,
                    0x1C, 0xAF, 0x7E, 0x82, 0x00);
        /* The handlers take the PIAs' flags too, the data registers chosen
         * and the interrupts off, or they would never end. */
        for (unsigned h = 0; h < 2u; h++) {
            unsigned a = h ? 0x8140u : 0x8100u;
            PUT(a, 0x34, 0x02, 0x86, 0x34, 0xB7, 0xFF, 0x01, 0xB7, 0xFF, 0x03, 0xB7, 0xFF, 0x21, 0xB7, 0xFF, 0x23,
                   0xB6, 0xFF, 0x00, 0xB6, 0xFF, 0x02, 0xB6, 0xFF, 0x20, 0xB6, 0xFF, 0x22,
                   0xB6, 0xFF, (uint8_t)(0x92u + h), 0x7C, 0x01, (uint8_t)h, 0x35, 0x02, 0x3B);
        }
        rom[0x7FF6] = 0x81;
        rom[0x7FF7] = 0x40;
        while (at < 0x9000u) {
            uint8_t r = regs[rnd(sizeof regs)];
            switch (rnd(8u)) {
            case 0: case 1:                              /* LDA #, STA the register */
                PUT(at, 0x86, (uint8_t)rnd(256u), 0xB7, 0xFF, r);
                at += 5u;
                break;
            case 2: case 3: case 4:                      /* asked, and kept */
                PUT(at, rmw[rnd(sizeof rmw)], 0xFF, r, 0xB7, 0x02, (uint8_t)rnd(256u));
                at += 6u;
                break;
            case 5:                                      /* MUL, a long one */
                PUT(at, 0x3D);
                at += 1u;
                break;
            case 6:                                      /* ANDCC or ORCC */
                if (rnd(2u)) PUT(at, 0x1C, 0xAF);
                else PUT(at, 0x1A, 0x50);
                at += 2u;
                break;
            default:                                     /* a wait: LDB #, DECB, BNE */
                PUT(at, 0xC6, (uint8_t)(1u + rnd(30u)), 0x5A, 0x26, 0xFD);
                at += 5u;
            }
        }
        PUT(at, 0x7E, 0x82, 0x00);
        coco3_load_rom(&m, rom, sizeof rom);
        coco3_reset(&m);
        b.ram = ram_b;
        coco3_copy(&b, &m);
        coco3_load_rom(&b, rom, sizeof rom);
        coco3_reset(&b);
        coco3_reset(&m);
        const uint8_t *low = ram + coco3_ram_index(&m, 0);
        coco3_set_frame(&b, NULL);
        coco3_set_frame(&m, &frame);
        for (unsigned i = 0; i < 400u; i++) {
            uint8_t keys[COCO3_KEY_COLS] = { 0 };
            if (rnd(3u) == 0) keys[rnd(COCO3_KEY_COLS)] = (uint8_t)(1u << rnd(7u));
            coco3_keys_set(&m, keys);
            coco3_keys_set(&b, keys);
            uint32_t ticks = 1u + rnd(4000u);
            uint32_t ta = coco3_run(&m, ticks), tb = coco3_run(&b, ticks);
            CHECK(ta == tb && m.cpu.pc == b.cpu.pc && m.cpu.cycles == b.cpu.cycles &&
                  m.cpu.instructions == b.cpu.instructions && m.cpu.cc == b.cpu.cc && m.cpu.a == b.cpu.a &&
                  m.cpu.b == b.cpu.b && m.cpu.s == b.cpu.s,
                  "program %u, step %u: the CPU at $%04X and $%04X, %llu and %llu cycles", trial, i, m.cpu.pc,
                  b.cpu.pc, (unsigned long long)m.cpu.cycles, (unsigned long long)b.cpu.cycles);
            CHECK(m.cpu.irq == b.cpu.irq && m.cpu.firq == b.cpu.firq && m.gime.irq == b.gime.irq &&
                  m.gime.firq == b.gime.firq && m.gime.il == b.gime.il && m.tmr_due == b.tmr_due &&
                  m.il1_due == b.il1_due && m.vbord_due == b.vbord_due &&
                  m.pia0.a.cr == b.pia0.a.cr && m.pia0.b.cr == b.pia0.b.cr &&
                  m.sound_edges == b.sound_edges,
                  "program %u, step %u: the interrupts or the PIAs differ", trial, i);
            CHECK(memcmp(low, ram_b + (low - ram), 0x400u) == 0, "program %u, step %u: something read differs", trial, i);
        }
        irqs += low[0x100] + low[0x101];
    }
    CHECK(irqs > 3000u, "%u interrupts taken in all: too few to prove anything", irqs);

    /* A key in every place still reads low, in its own column alone. */
    boot(false);
    bus_write(&m, 0xFF03, 0x00);
    bus_write(&m, 0xFF02, 0xFF);
    bus_write(&m, 0xFF03, 0x04);
    bus_write(&m, 0xFF01, 0x04);
    for (unsigned c = 0; c < COCO3_KEY_COLS; c++) {
        uint8_t keys[COCO3_KEY_COLS] = { 0 };
        keys[c] = 0x08;
        coco3_keys_set(&m, keys);
        for (unsigned k = 0; k < COCO3_KEY_COLS; k++) {
            bus_write(&m, 0xFF02, (uint8_t)~(1u << k));
            uint8_t v = bus_read(&m, 0xFF00) & 0x7Fu;
            CHECK(v == (k == c ? 0x77u : 0x7Fu), "a key in column %u, column %u strobed: $%02X", c, k, v);
        }
    }
    return 0;
}

int main(void) {
    if (test_timer()) return 1;
    if (test_timer_zero() || test_timer_state()) return 1;
    if (test_borders()) return 1;
    if (test_mid_line()) return 1;
    if (test_vbord_late()) return 1;
    if (test_hbord_late()) return 1;
    if (test_pia()) return 1;
    if (test_1987()) return 1;
    if (test_registers()) return 1;
    if (test_keyboard()) return 1;
    if (test_cpu()) return 1;
    if (test_reset()) return 1;
    if (test_polling()) return 1;
    TEST_DONE();
}
