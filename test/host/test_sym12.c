/* test_sym12.c — the Symphony 12 in a CoCo 3 (sym12.h, design.md §6 M21).
 *
 * No ROM: a machine whose 6809 loops in a ROM of the test's, the
 * cartridge's registers written between instructions.
 *   - the PIA at $FF60-$FF63 and nowhere else, there only with the
 *     cartridge; each PSG's registers written and read back through it, by
 *     its own pair of lines; two read at once; RESET;
 *   - the sound held to an independent model (ay_model.h), four of them
 *     stepped a cycle of E at a time from the register writes alone and
 *     box-filtered in ticks, each ear within 2 LSB, over random scripts,
 *     with E's rate changed and changed back in the middle of them. The
 *     control, the same writes with one cycle moved, is not;
 *   - IC2 and IC3 on the left, IC4 and IC5 on the right, the mono half of
 *     both; the pitch twice as high at 1.79 MHz;
 *   - all twelve voices full and in step, over a bus at rest away from 0,
 *     not cut short; the Orchestra-90's network beside it does not touch it;
 *   - one in the port at most, in any slot of a Multi-Pak;
 *   - a save state (snapshot.h) taken in mid-note at either
 *     speed: the two run on alike; its fields no running machine keeps are
 *     refused; version 4 and 3 files load, and a version 3 one that names a Symphony 12 is
 *     refused.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ay_model.h"
#include "bus.h"
#include "coco3.h"
#include "snap_util.h"
#include "test_util.h"

static coco3_t g, h;
static uint8_t ram_g[COCO3_RAM_MAX], ram_h[COCO3_RAM_MAX], rom[COCO3_ROM_SIZE];
static mem_t   snap;

#define OUT_MAX 80000u
static int16_t out_a[2u * OUT_MAX], out_b[2u * OUT_MAX], out_x[2u * OUT_MAX];

static uint32_t rng_state;
static uint32_t rnd(uint32_t n) {
    rng_state = rng_state * 1103515245u + 12345u;
    return (rng_state >> 8) % n;
}

/* $FF63..$FF60 as BASIC's programs set it up: both ports outputs. */
static void pia_open(coco3_t *m) {
    bus_write(m, 0xFF61, 0);
    bus_write(m, 0xFF60, 0xFF);
    bus_write(m, 0xFF61, 4);
    bus_write(m, 0xFF63, 0);
    bus_write(m, 0xFF62, 0xFF);
    bus_write(m, 0xFF63, 4);
    bus_write(m, 0xFF62, 0);
}

static void machine(coco3_t *m, uint8_t *ram, const cart_kind_t k[COCO3_MPI_SLOTS], cart_kind_t one) {
    memset(rom, 0x12, sizeof rom);
    rom[0x2000] = 0x20;   /* $A000: BRA * */
    rom[0x2001] = 0xFE;
    rom[0x7FFE] = 0xA0;
    rom[0x7FFF] = 0x00;
    coco3_config_t cfg;
    coco3_config_default(&cfg);
    cfg.ram_k = 128;
    cfg.cart = k ? CART_MPI : one;
    for (unsigned s = 0; k && s < COCO3_MPI_SLOTS; s++) cfg.slot[s] = k[s];
    coco3_init(m, &cfg, ram);
    coco3_load_rom(m, rom, sizeof rom);
    coco3_power_on(m);
}

/* v into register r of every PSG whose bit is in `chips`. */
static void psg(coco3_t *m, unsigned chips, unsigned r, uint8_t v) {
    uint8_t latch = 0, write = 0;
    for (unsigned i = 0; i < SYM12_CHIPS; i++) {
        if (!(chips >> i & 1u)) continue;
        latch |= (uint8_t)(3u << (2u * i));
        write |= (uint8_t)(2u << (2u * i));
    }
    bus_write(m, 0xFF60, (uint8_t)r);
    bus_write(m, 0xFF62, latch);
    bus_write(m, 0xFF62, 0);
    bus_write(m, 0xFF60, v);
    bus_write(m, 0xFF62, write);
    bus_write(m, 0xFF62, 0);
}

/* Register r of the PSGs in `chips`, port A turned round for it. */
static uint8_t psg_read(coco3_t *m, unsigned chips, unsigned r) {
    uint8_t latch = 0, read = 0;
    for (unsigned i = 0; i < SYM12_CHIPS; i++) {
        if (!(chips >> i & 1u)) continue;
        latch |= (uint8_t)(3u << (2u * i));
        read |= (uint8_t)(1u << (2u * i));
    }
    bus_write(m, 0xFF60, (uint8_t)r);
    bus_write(m, 0xFF62, latch);
    bus_write(m, 0xFF62, 0);
    bus_write(m, 0xFF61, 0);
    bus_write(m, 0xFF60, 0);
    bus_write(m, 0xFF61, 4);
    bus_write(m, 0xFF62, read);
    uint8_t v = bus_read(m, 0xFF60);
    bus_write(m, 0xFF62, 0);
    bus_write(m, 0xFF61, 0);
    bus_write(m, 0xFF60, 0xFF);
    bus_write(m, 0xFF61, 4);
    return v;
}

static size_t drain(coco3_t *m, int16_t *dst, size_t n) {
    size_t k;
    while (n < OUT_MAX && (k = coco3_audio_drain_stereo(m, dst + 2u * n, OUT_MAX - n)) > 0) n += k;
    return n;
}

static size_t play(coco3_t *m, int fields, int16_t *dst) {
    size_t n = 0;
    while (fields--) {
        coco3_run_field(m);
        n = drain(m, dst, n);
    }
    return n;
}

static int spread(const int16_t *p, size_t n, unsigned ear) {
    int lo = 32767, hi = -32768;
    for (size_t i = 0; i < n; i++) {
        int v = p[2u * i + ear];
        if (v < lo) lo = v;
        if (v > hi) hi = v;
    }
    return hi - lo;
}

static unsigned rises(const int16_t *p, size_t n, unsigned ear) {
    unsigned c = 0;
    for (size_t i = 1; i < n; i++) c += p[2u * i - 2u + ear] < 0 && p[2u * i + ear] >= 0;
    return c;
}

/* ---- the registers ------------------------------------------------------ */

static int test_registers(void) {
    machine(&g, ram_g, NULL, CART_NONE);
    pia_open(&g);
    uint8_t bare = bus_read(&g, 0xFF61);
    CHECK(bare != 4u, "$FF61 answers %02X with no cartridge", bare);
    CHECK(bus_read(&g, 0xFF64) == bare, "$FF64 answers with no cartridge");

    machine(&g, ram_g, NULL, CART_SYM12);
    pia_open(&g);
    CHECK(bus_read(&g, 0xFF61) == 4u && bus_read(&g, 0xFF63) == 4u, "the PIA's control registers");
    bus_write(&g, 0xFF65, 0x3F);
    bus_write(&g, 0xFF71, 0x3F);
    bus_write(&g, 0xFF5F, 0x3F);
    CHECK(bus_read(&g, 0xFF61) == 4u, "decoded past $FF63 or before $FF60");
    /* The piano keyboard's PIA: no key down, and nothing past it. */
    CHECK(bare != 0xFFu, "the bare bus is $FF, so this would show nothing");
    for (uint16_t p = 0xFF64; p <= 0xFF67; p++)
        CHECK(bus_read(&g, p) == 0xFFu, "a piano key held at $%04X", p);
    CHECK(bus_read(&g, 0xFF68) == bare && bus_read(&g, 0xFF5F) == bare, "$FF68 or $FF5F answers");

    /* Each PSG its own values, each read back alone. */
    for (unsigned i = 0; i < SYM12_CHIPS; i++)
        for (unsigned r = 0; r < 14u; r++) psg(&g, 1u << i, r, (uint8_t)(0x11u * i + 7u * r + 1u));
    for (unsigned i = 0; i < SYM12_CHIPS; i++)
        for (unsigned r = 0; r < 14u; r++) {
            uint8_t want = (uint8_t)(0x11u * i + 7u * r + 1u) & model_mask[r];
            uint8_t got = psg_read(&g, 1u << i, r);
            CHECK(got == want, "PSG %u register %u reads %02X, not %02X", i, r, got, want);
        }
    CHECK(psg_read(&g, 0, 0) == 0xFFu, "the bus with no PSG on it");
    psg(&g, 1, 0, 0xF5);
    psg(&g, 8, 0, 0x3F);
    CHECK(psg_read(&g, 9, 0) == 0x35u, "two PSGs reading at once");
    /* An address with a high nibble is another chip's (ay8912.h). */
    psg(&g, 1, 0x10, 0x77);
    CHECK(psg_read(&g, 1, 0) == 0xF5u, "register $10 written as 0");

    /* The same shape strobed twice starts the envelope twice, for the
     * lines went to rest between; held, once. */
    psg(&g, 4, 13, 9);
    uint32_t starts = g.port.sym12.ay[2].env_starts;
    for (unsigned i = 0; i < 2u; i++) {
        bus_write(&g, 0xFF62, 0x20);
        bus_write(&g, 0xFF62, 0x20);
        bus_write(&g, 0xFF62, 0);
    }
    CHECK(g.port.sym12.ay[2].env_starts == starts + 2u, "the envelope started %u times",
          (unsigned)(g.port.sym12.ay[2].env_starts - starts));

    uint64_t irqs = g.cpu.irq | g.cpu.firq;
    CHECK(irqs == 0, "an interrupt from it");
    coco3_reset(&g);
    CHECK(bus_read(&g, 0xFF61) == 0, "RESET left the PIA");
    pia_open(&g);
    CHECK(psg_read(&g, 1, 0) == 0 && psg_read(&g, 8, 8) == 0, "RESET left the PSGs");
    return 0;
}

/* ---- the sound against the model ---------------------------------------- */

typedef struct { uint64_t cycle, tick; unsigned tpc; } anchor_t;
typedef struct { uint64_t cycle; uint8_t chip, reg, val; } note_t;
static note_t   notes[40000];
static size_t   n_notes;
static anchor_t anchors[64];
static size_t   n_anchors;

/* What each ear should hear: four models from the writes' cycles, E's
 * cycles placed in ticks by the anchors, up to n samples. */
static size_t render(uint64_t cycle0, uint64_t cycle1, uint32_t num, uint32_t den, int16_t *out) {
    static model_t s[SYM12_CHIPS];
    for (unsigned i = 0; i < SYM12_CHIPS; i++) model_reset(&s[i]);
    double acc[2] = { 0, 0 }, level[2] = { 0, 0 };
    const double sample = (double)num / den;
    uint64_t k = 0;             /* samples ended                           */
    size_t wi = 0, ai = 0, n = 0;
    double at = 0;              /* ticks accounted for                     */
    for (uint64_t c = cycle0; c <= cycle1; c++) {
        while (ai + 1u < n_anchors && anchors[ai + 1u].cycle <= c) ai++;
        double t = (double)(anchors[ai].tick + (c - anchors[ai].cycle) * anchors[ai].tpc);
        for (;;) {              /* the level held from `at` to t           */
            double end = (double)(k + 1u) * num / den;
            double to = end <= t ? end : t;
            for (unsigned e = 0; e < 2u; e++) acc[e] += level[e] * (to - at);
            at = to;
            if (end > t) break;
            for (unsigned e = 0; e < 2u; e++) {
                double v = acc[e] / sample * PCM_FULL_SCALE;
                if (n < OUT_MAX) out[2u * n + e] = (int16_t)(v + 0.5 > 32767.0 ? 32767.0 : v + 0.5);
                acc[e] = 0;
            }
            n++;
            k++;
        }
        while (wi < n_notes && notes[wi].cycle <= c) {
            model_write(&s[notes[wi].chip], notes[wi].reg, notes[wi].val);
            wi++;
        }
        if (((c - cycle0) & 7u) == 0)
            for (unsigned i = 0; i < SYM12_CHIPS; i++) model_tick(&s[i]);
        level[0] = (double)(model_level(&s[0]) + model_level(&s[1])) / (2.0 * AY_LEVEL_MAX);
        level[1] = (double)(model_level(&s[2]) + model_level(&s[3])) / (2.0 * AY_LEVEL_MAX);
    }
    return n;
}

static void anchor(void) {
    anchors[n_anchors++] = (anchor_t){ g.cpu.cycles, coco3_ticks(&g), g.tpc };
}

static int worst(const int16_t *a, const int16_t *b, size_t n) {
    int w = 0;
    for (size_t i = 0; i < 2u * n; i++) {
        int d = abs(a[i] - b[i]);
        if (d > w) w = d;
    }
    return w;
}

static int test_model(void) {
    for (unsigned script = 0; script < 6u; script++) {
        rng_state = 1000u + script;
        bool speeds = script >= 2u;
        machine(&g, ram_g, NULL, CART_SYM12);
        g.pcm.dc_block = false;
        for (unsigned i = 0; i < SYM12_CHIPS; i++) g.port.sym12.ay[i].avg_off = true;
        n_notes = n_anchors = 0;
        uint64_t cycle0 = g.cpu.cycles;
        anchor();
        pia_open(&g);
        size_t n = 0;
        uint64_t end = coco3_ticks(&g) + 40u * COCO3_FIELD_TICKS;
        while (coco3_ticks(&g) < end) {
            (void)coco3_run(&g, 16u + rnd(rnd(20) ? 3000u : 150000u));
            if (speeds && rnd(60) == 0 && n_anchors < 60u) {
                bus_write(&g, g.tpc == 16u ? 0xFFD9 : 0xFFD8, 0);
                anchor();
            }
            unsigned chip = rnd(4), r = rnd(14);
            uint8_t v = (uint8_t)rnd(256);
            if (r < 6u) v = (uint8_t)((r & 1u) ? (rnd(3) ? 0 : rnd(16)) : rnd(4) ? rnd(60) : rnd(256));
            if (r == 12u) v = (uint8_t)(rnd(6) ? 0 : rnd(4));
            psg(&g, 1u << chip, r, v);
            notes[n_notes++] = (note_t){ g.cpu.cycles, (uint8_t)chip, (uint8_t)r, v };
            n = drain(&g, out_a, n);
        }
        n = drain(&g, out_a, n);
        CHECK(g.pcm.overflow == 0, "samples lost");
        size_t want = render(cycle0, g.cpu.cycles, g.pcm.num, g.pcm.den, out_b);
        CHECK(n > 20000u && want >= n, "%zu samples, the model's %zu", n, want);
        int d = worst(out_a, out_b, n);
        CHECK(d <= 2, "script %u: %d LSB from the model", script, d);
        CHECK(!speeds || n_anchors > 2u, "script %u never changed speed", script);
        printf("model: script %u, %zu writes, %zu speeds, %zu samples: %d LSB\n", script, n_notes,
               n_anchors, n, d);
        /* The control: a write in the middle a tick of the PSGs later. */
        for (size_t i = n_notes / 2u; i < n_notes; i++) notes[i].cycle += 8u;
        (void)render(cycle0, g.cpu.cycles, g.pcm.num, g.pcm.den, out_b);
        CHECK(worst(out_a, out_b, n) > 50, "the control agrees too");
    }
    return 0;
}

/* ---- the ears, the pitch and the headroom -------------------------------- */

/* A tone of period tp, volume v, on channel A of `chips`. */
static void tone(coco3_t *m, unsigned chips, unsigned tp, uint8_t v) {
    psg(m, chips, 0, (uint8_t)tp);
    psg(m, chips, 1, (uint8_t)(tp >> 8));
    psg(m, chips, 7, 0x3E);
    psg(m, chips, 8, v);
}

static int test_ears(void) {
    for (unsigned i = 0; i < SYM12_CHIPS; i++) {
        machine(&g, ram_g, NULL, CART_SYM12);
        pia_open(&g);
        tone(&g, 1u << i, 100, 15);
        (void)play(&g, 20, out_a);
        size_t n = play(&g, 20, out_a);
        int l = spread(out_a, n, 0), r = spread(out_a, n, 1);
        int heard = i < 2u ? l : r, other = i < 2u ? r : l;
        CHECK(heard > 4000 && other <= 2, "PSG %u: left %d, right %d", i, l, r);
        /* 895 kHz / 1,600: 559 Hz, over a third of a second. */
        unsigned slow = rises(out_a, n, i < 2u ? 0u : 1u);
        CHECK(slow >= 185u && slow <= 189u, "%u cycles in 20 fields", slow);
        bus_write(&g, 0xFFD9, 0);
        (void)play(&g, 4, out_a);
        n = play(&g, 20, out_a);
        unsigned fast = rises(out_a, n, i < 2u ? 0u : 1u);
        CHECK(fast >= 2u * slow - 3u && fast <= 2u * slow + 3u, "%u cycles at 1.79 MHz, %u at 0.89",
              fast, slow);
    }
    /* The mono, for a machine heard without stereo: half of it. */
    machine(&g, ram_g, NULL, CART_SYM12);
    pia_open(&g);
    tone(&g, 1, 100, 15);
    int16_t mono[COCO3_AUDIO_BUF_LEN];
    int lo = 0, hi = 0;
    for (int f = 0; f < 40; f++) {
        coco3_run_field(&g);
        size_t n = coco3_audio_drain(&g, mono, COCO3_AUDIO_BUF_LEN);
        for (size_t i = 0; f > 20 && i < n; i++) {
            if (mono[i] < lo) lo = mono[i];
            if (mono[i] > hi) hi = mono[i];
        }
    }
    CHECK(hi - lo > 2300 && hi - lo < 3300, "the mono's spread %d", hi - lo);
    /* RESET with a channel held high, and it is quiet. */
    psg(&g, 1, 7, 0x3F);
    CHECK(g.sound_out > g.sound_level, "a channel held high makes no level");
    coco3_reset(&g);
    CHECK(g.sound_out == g.sound_level && g.sound_side == 0, "RESET left %u and %d in the pcm",
          (unsigned)(g.sound_out - g.sound_level), (int)g.sound_side);
    (void)play(&g, 60, out_a);
    size_t n = play(&g, 5, out_a);
    CHECK(spread(out_a, n, 0) <= 2, "sound after RESET");
    return 0;
}

static void chord(coco3_t *m) {
    psg(m, 15, 7, 0x3F);
    for (unsigned c = 0; c < 3u; c++) psg(m, 15, 2u * c, 200);
    for (unsigned c = 0; c < 3u; c++) psg(m, 15, 8u + c, 15);
    psg(m, 15, 7, 0x38);
}

static int test_headroom(void) {
    int alone = 0;
    for (unsigned k = 0; k < 2u; k++) {
        machine(&g, ram_g, NULL, CART_SYM12);
        if (k) {   /* the multiplexer on the DAC, at its fullest */
            bus_write(&g, 0xFF21, 0);
            bus_write(&g, 0xFF20, 0xFC);
            bus_write(&g, 0xFF21, 4);
            bus_write(&g, 0xFF20, 0xFC);
            bus_write(&g, 0xFF01, 0x34);
            bus_write(&g, 0xFF03, 0x34);
            bus_write(&g, 0xFF23, 0x3C);
            CHECK(g.sound_level > COCO3_SOUND_LEVEL_MAX / 2u, "the bus is at %u", (unsigned)g.sound_level);
        }
        pia_open(&g);
        chord(&g);
        (void)play(&g, 40, out_a);
        size_t n = play(&g, 20, out_a);
        int l = spread(out_a, n, 0), r = spread(out_a, n, 1);
        if (!k) alone = l;
        CHECK(l == r && l > 30000, "twelve voices: left %d, right %d", l, r);
        CHECK(abs(l - alone) <= 60, "cut short over the DAC's level: %d, not %d", l, alone);
    }
    return 0;
}

/* An Orchestra-90 in the next slot, its DACs at rest off 0, so that its
 * network runs (pcm.h): the Symphony 12 as without it. */
static int test_orch90(void) {
    static const cart_kind_t k[COCO3_MPI_SLOTS] = { CART_ORCH90, CART_SYM12, CART_NONE, CART_NONE };
    size_t n = 0;
    for (unsigned with = 0; with < 2u; with++) {
        machine(&g, ram_g, k, CART_NONE);
        if (with) {
            bus_write(&g, 0xFF7A, 90);
            bus_write(&g, 0xFF7B, 40);
        }
        (void)play(&g, 60, out_x);
        pia_open(&g);
        tone(&g, 1, 300, 15);
        tone(&g, 4, 470, 12);
        n = play(&g, 60, with ? out_b : out_a);
        CHECK(g.pcm.beside_on == (with != 0), "the network's gate");
    }
    int d = worst(out_a, out_b, n);
    CHECK(d <= 3, "the Orchestra-90's network changed it by %d", d);
    return 0;
}

static int test_slots(void) {
    static const cart_kind_t k[COCO3_MPI_SLOTS] = { CART_NONE, CART_NONE, CART_SYM12, CART_SYM12 };
    machine(&g, ram_g, k, CART_NONE);
    CHECK(g.port.sym12_slot == 2 && g.port.slot[3].kind == CART_NONE, "two of them");
    for (unsigned s = 0; s < COCO3_MPI_SLOTS; s++) {
        bus_write(&g, 0xFF7F, (uint8_t)(0x11u * s));
        pia_open(&g);
        psg(&g, 1, 0, (uint8_t)(s + 5u));
        CHECK(psg_read(&g, 1, 0) == s + 5u, "not reached with slot %u selected", s + 1u);
    }
    return 0;
}

/* ---- save states --------------------------------------------------------- */

static void tune(coco3_t *m) {
    pia_open(m);
    for (unsigned i = 0; i < SYM12_CHIPS; i++) {
        for (unsigned r = 0; r < 6u; r++)
            psg(m, 1u << i, r, (uint8_t)((r & 1u) ? i & 1u : 40u + 17u * i + 5u * r));
        psg(m, 1u << i, 6, (uint8_t)(3u + i));
        psg(m, 1u << i, 7, (uint8_t)(i == 2u ? 0x30 : 0x38));
        for (unsigned r = 8; r < 11u; r++) psg(m, 1u << i, r, (uint8_t)(r == 9u ? 16u : 12u));
        psg(m, 1u << i, 11, (uint8_t)(200u + i));
        psg(m, 1u << i, 13, (uint8_t)(i == 3u ? 9u : 10u + 2u * i));
    }
}

static size_t put32(uint8_t *p, uint32_t v) {
    for (unsigned i = 0; i < 4u; i++) p[i] = (uint8_t)(v >> (8u * i));
    return 4u;
}

/* The file as version 3 had it: without the Symphony 12's section. */
static void to_version3(mem_t *m) {
    const size_t at = SNAP_HEADER_LEN + SNAP_STATE_LEN + SNAP_SSC_LEN + SNAP_RS232_LEN;
    memmove(m->buf + at, m->buf + at + SNAP_SYM12_LEN, m->len - at - SNAP_SYM12_LEN);
    m->len -= SNAP_SYM12_LEN;
    m->buf[8] = 3;
    (void)put32(m->buf + 12, (uint32_t)(m->len - SNAP_HEADER_LEN));
    mem_recrc(m);
}

/* A field of g's no running machine keeps, set, saved and put back. */
#define REFUSED(set, back, what)                                                       \
    do {                                                                               \
        set;                                                                           \
        CHECK(mem_save(&snap, &g, NULL) == SNAP_OK, "-");                              \
        back;                                                                          \
        CHECK(mem_check(&snap, &h, NULL, NULL) == SNAP_NOT_SNAPSHOT, "%s passed", what); \
    } while (0)

static int test_snapshot(void) {
    CHECK(snapshot_sym12_used() <= SNAP_SYM12_LEN, "its section is %u bytes", snapshot_sym12_used());
    static const cart_kind_t k[COCO3_MPI_SLOTS] = { CART_NONE, CART_SYM12, CART_NONE, CART_NONE };
    for (unsigned fast = 0; fast < 2u; fast++) {
        machine(&g, ram_g, k, CART_NONE);
        (void)play(&g, 3, out_a);
        if (fast) bus_write(&g, 0xFFD9, 0);
        tune(&g);
        bus_write(&g, 0xFF62, 0x40);   /* IC5 left reading */
        (void)play(&g, 17, out_a);
        coco3_run(&g, 4567u);
        CHECK(mem_save(&snap, &g, NULL) == SNAP_OK, "-");
        machine(&h, ram_h, k, CART_NONE);
        pia_open(&h);
        tone(&h, 6, 77, 15);
        (void)play(&h, 5, out_a);
        CHECK(mem_check(&snap, &h, NULL, NULL) == SNAP_OK, "-");
        CHECK(mem_load(&snap, &h) == SNAP_OK, "-");
        CHECK(snap_same(&g, &h, "a Symphony 12, straight after"), "-");
        CHECK(g.sound_out == h.sound_out && g.sound_side == h.sound_side, "its levels");
        snap_sound_start(&g);
        g.pcm.dc_block = h.pcm.dc_block = false;   /* the port's state, not the machine's */
        size_t na = play(&g, 100, out_a), nb = play(&h, 100, out_b);
        CHECK(na == nb && spread(out_a, na, 0) > 2000 && !memcmp(out_a, out_b, 4u * na),
              "its sound parted, by %d", worst(out_a, out_b, na < nb ? na : nb));
        sym12_settle(&g.port.sym12, coco3_ticks(&g));
        sym12_settle(&h.port.sym12, coco3_ticks(&h));
        CHECK(snap_same(&g, &h, "a Symphony 12, 100 fields on"), "-");
    }
    /* What no running machine keeps. */
    sym12_t *s = &g.port.sym12;
    REFUSED(s->ay[1].per[0] = 0, s->ay[1].per[0] = 1, "a period of 0");
    machine(&g, ram_g, k, CART_NONE);
    tune(&g);
    (void)play(&g, 3, out_a);
    sym12_settle(s, coco3_ticks(&g));
    sym12_t keep = *s;
    REFUSED(s->ay[3].next[4] += 1000000, *s = keep, "an event far ahead");
    REFUSED(s->ay[2].rng = 0, *s = keep, "a noise register of 0");
    REFUSED(s->ay[2].addr = 16, *s = keep, "register 16");
    REFUSED(s->ay[0].env_step = 16, *s = keep, "an envelope past its steps");
    REFUSED(s->tpc = 8, *s = keep, "E at another rate");
    REFUSED(s->ay[0].t += 100, *s = keep, "a PSG ahead of the machine");
    CHECK(mem_save(&snap, &g, NULL) == SNAP_OK && mem_check(&snap, &h, NULL, NULL) == SNAP_OK,
          "the control is refused");
    /* The same as version 4 had it, which lacks only the Games Master
     * Cartridge's bytes, zero here, and version 6's. */
    snap_before_v6(&snap, &g);
    snap.buf[8] = 4;
    mem_recrc(&snap);
    CHECK(mem_load(&snap, &h) == SNAP_OK && snap_same(&g, &h, "version 4"), "a version 4 file");
    to_version3(&snap);
    CHECK(mem_check(&snap, &h, NULL, NULL) == SNAP_NOT_SNAPSHOT, "a Symphony 12 in version 3");

    machine(&h, ram_h, NULL, CART_NONE);
    CHECK(mem_check(&snap, &h, NULL, NULL) == SNAP_NOT_SNAPSHOT, "the same, into a machine without");
    machine(&h, ram_h, k, CART_NONE);

    machine(&g, ram_g, NULL, CART_NONE);
    (void)play(&g, 5, out_a);
    CHECK(mem_save(&snap, &g, NULL) == SNAP_OK, "-");
    CHECK(mem_check(&snap, &h, NULL, NULL) == SNAP_OTHER_MACHINE, "a state without one, into one with");
    snap_before_v6(&snap, &g);
    to_version3(&snap);
    machine(&h, ram_h, NULL, CART_NONE);
    CHECK(mem_load(&snap, &h) == SNAP_OK && snap_same(&g, &h, "version 3"), "a version 3 file");
    return 0;
}

int main(void) {
    if (test_registers() || test_model() || test_ears() || test_headroom() || test_orch90() ||
        test_slots() || test_snapshot())
        return 1;
    TEST_DONE();
}
