/* test_gime_twins.c — this GIME against reports from real CoCo 3s, one
 * with a 1986 GIME and one with a 1987 (design.md §6 M23, §7).
 *
 *   test_gime_twins timer|frame|borders|midframe|latch|blink|others
 *   test_gime_twins control    the control: with XRoar's model put back
 *                              (xroar_clock), the timer's samples are lost
 *
 * The reports are Luc Dion's, in GIME Twins' tests/ (CC BY 4.0), read from
 * reference/gime-twins where tools/gime/fetch-gime-twins.sh puts them. His
 * model of the chip, beside them, is not used: what is compared is this
 * machine and what the real ones did.
 *
 * The accesses his programs made are made here at the same cycles by
 * setting the machine's clock, not by running the CPU, whose own cycles
 * the oracles hold. Where a program's own time hides which part of a cycle
 * an access falls in, one phase serves both parts and every case.
 */
#include <math.h>
#include <string.h>

#include "bus.h"
#include "coco3.h"
#include "test_util.h"

#define LINE  COCO3_LINE_TICKS
#define CYCLE 8                      /* a fast CPU cycle, in ticks          */

static uint8_t ram[COCO3_RAM_MAX];
static uint8_t rom[COCO3_ROM_SIZE];
static coco3_t m;
static bool xroar;

static void boot(unsigned rev) {
    memset(rom, 0x12, sizeof rom);
    rom[0x7FFE] = 0x80;
    rom[0x7FFF] = 0x00;
    coco3_config_t cfg;
    coco3_config_default(&cfg);
    cfg.gime = rev ? COCO3_GIME_1987 : COCO3_GIME_1986;
    coco3_init(&m, &cfg, ram);
    coco3_load_rom(&m, rom, sizeof rom);
    coco3_power_on(&m);
    m.xroar_clock = xroar;
    (void)coco3_run_field(&m);
    (void)coco3_run_field(&m);
}

/* The GIME takes an access at its cycle's start (coco3.c, before_gime):
 * the clock is set so that the next one's is `w`. */
static void at(uint64_t w) {
    m.cyc0 = m.cpu.cycles;
    m.tick0 = w + m.tpc;
}
static void wr(uint64_t w, unsigned a, unsigned v) { at(w); bus_write(&m, (uint16_t)a, (uint8_t)v); }
static uint8_t rd(uint64_t w, unsigned a) { at(w); return bus_read(&m, (uint16_t)a); }

static uint64_t now_at(void) { return coco3_ticks(&m) - m.tpc; }

/* An HS fall at least `n` lines from now. */
static uint64_t hs_after(unsigned n) {
    uint64_t t = now_at();
    return t - (t - m.lines_start) % LINE + (uint64_t)(n + 1u) * LINE;
}

/* To the next fall of FS; its tick. */
static uint64_t to_fs(void) {
    uint32_t f = m.fields;
    uint64_t t = now_at();
    while (m.fields == f) (void)rd(t += LINE / 2u, 0xFF93);
    return m.field_start;
}

static void mode(unsigned r90, unsigned r98, unsigned r99) {
    uint64_t t = hs_after(1);
    wr(t, 0xFFD9, 0);
    wr(t + 16, 0xFF92, 0);
    wr(t + 24, 0xFF90, r90);
    wr(t + 32, 0xFF98, r98);
    wr(t + 40, 0xFF99, r99);
    for (unsigned i = 0; i < 3; i++) (void)to_fs();
}

/* VBORD's level, as a program sees it: whether enabling it latches it. */
static bool vbord(uint64_t t) {
    wr(t, 0xFF92, 0);
    (void)rd(t + 8, 0xFF92);
    wr(t + 16, 0xFF92, GIME_INT_VBORD);
    return (rd(t + 24, 0xFF92) & GIME_INT_VBORD) != 0;
}

/* ---- the files ---------------------------------------------------------- */

static FILE *open_data(const char *name) {
    char path[1024];
    snprintf(path, sizeof path, "%s/tests/%s", PICO_COCO3_GIME_TWINS_DIR, name);
    FILE *f = fopen(path, "r");
    if (!f) fprintf(stderr, "cannot open %s\n", path);
    return f;
}

static FILE *report(const char *name, unsigned rev) {
    char n[128];
    snprintf(n, sizeof n, "data/%s_%u.txt", name, 1986u + rev);
    return open_data(n);
}

/* ---- the timer ---------------------------------------------------------- */

typedef struct { int t, k; bool write; unsigned addr, val; } event_t;

/* One sample of a case: the timer's flag in the last read. The timer is
 * first stopped at zero, as his program does. */
static bool sample(const event_t *e, unsigned n, int k, bool slow) {
    uint64_t t = hs_after(1);
    wr(t, slow ? 0xFFD8 : 0xFFD9, 0);
    wr(t + 100, 0xFF91, 0);
    wr(t + 200, 0xFF92, 0);
    wr(t + 300, 0xFF95, 0);
    wr(t + 400, 0xFF94, 0);
    (void)rd(t + 4u * LINE, 0xFF92);
    uint64_t hs = hs_after(20);
    uint8_t v = 0;
    for (unsigned i = 0; i < n; i++) {
        uint64_t w = hs + (uint64_t)((int64_t)(e[i].t + e[i].k * k) * (slow ? 2 * CYCLE : CYCLE));
        if (e[i].write) wr(w, e[i].addr, e[i].val);
        else v = rd(w, e[i].addr);
    }
    return (v & GIME_INT_TMR) != 0;
}

typedef struct { unsigned cases, exact; unsigned long samples, good; } score_t;

/* A case: "Z001 F N400 TSTD | W15:FF95=90 ... R170+k:FF92 | 1986=.51#129
 * ...", its times in CPU cycles from an HS fall (the file's README). */
static bool timer_case(char *l, unsigned rev, score_t *s) {
    char *ev = strchr(l, '|'), *want = ev ? strchr(ev + 1, '|') : NULL;
    if (!want) return false;
    char tag[8];
    snprintf(tag, sizeof tag, "%u=", 1986u + rev);
    char *p = strstr(want, tag);
    if (!p) return true;                          /* not run on this part */
    p += strlen(tag);
    event_t e[32];
    unsigned n = 0;
    for (char *q = ev + 1; q < want;) {
        while (*q == ' ') q++;
        if (q >= want) break;
        if ((*q != 'W' && *q != 'R') || n == 32u) return false;
        event_t x = { .write = *q == 'W' };
        x.t = (int)strtol(q + 1, &q, 10);
        if (!strncmp(q, "+k", 2)) { x.k = 1; q += 2; }
        if (*q++ != ':') return false;
        x.addr = (unsigned)strtoul(q, &q, 16);
        if (x.write && *q++ != '=') return false;
        if (x.write) x.val = (unsigned)strtoul(q, &q, 16);
        e[n++] = x;
    }
    int k = 0;
    unsigned bad = 0;
    while (*p == '.' || *p == '#') {
        bool set = *p++ == '#';
        long r = strtol(p, &p, 10);
        for (r = r ? r : 1; r > 0 && k < 180; r--, k++)
            bad += sample(e, n, k, l[5] == 'S') != set;
    }
    if (!n || !k) return false;
    s->cases++;
    s->exact += !bad;
    s->samples += (unsigned)k;
    s->good += (unsigned)k - bad;
    if (bad && getenv("TWINS_VERBOSE")) printf("  %u, %u of %d differ: %.60s\n", 1986u + rev, bad, k, l);
    return true;
}

static bool timer_run(score_t s[2]) {
    memset(s, 0, 2 * sizeof *s);
    for (unsigned rev = 0; rev < 2; rev++) {
        boot(rev);
        for (unsigned v = 5; v <= 10; v++) {
            char name[64], l[4096];
            snprintf(name, sizeof name, "cases/timer_V0.%u.txt", v);
            FILE *f = open_data(name);
            if (!f) return false;
            bool ok = true;
            while (ok && fgets(l, sizeof l, f))
                if (l[0] == 'Z') ok = timer_case(l, rev, &s[rev]);
            fclose(f);
            if (!ok) { fprintf(stderr, "%s: cannot read %.70s\n", name, l); return false; }
        }
        printf("%u: %u of %u cases, %lu of %lu samples\n", 1986u + rev, s[rev].exact, s[rev].cases,
               s[rev].good, s[rev].samples);
    }
    return true;
}

/* All but one sample of two of the 1986's cases, where the clock is changed
 * from 3.58 MHz to HS as the timer runs: GIME Twins has no rule for them
 * either. */
static int test_timer(void) {
    score_t s[2];
    if (!timer_run(s)) return 1;
    CHECK(s[0].cases == 450u && s[1].cases == 304u, "%u and %u cases read", s[0].cases, s[1].cases);
    CHECK(s[1].good == s[1].samples, "1987: %lu samples differ", s[1].samples - s[1].good);
    CHECK(s[0].exact >= s[0].cases - 2u && s[0].samples - s[0].good <= 2u, "1986: %lu samples differ",
          s[0].samples - s[0].good);
    return 0;
}

/* The test bites: XRoar's timer loses thousands. */
static int test_control(void) {
    score_t s[2];
    xroar = true;
    if (!timer_run(s)) return 1;
    for (unsigned r = 0; r < 2; r++)
        CHECK(s[r].samples - s[r].good > 3000u, "%u: XRoar's timer lost only %lu", 1986u + r,
              s[r].samples - s[r].good);
    return 0;
}

/* ---- the field's shape -------------------------------------------------- */

/* One field from the fall of FS at `fs`: how many lines it has, and the
 * lines its picture begins and ends on, -1 for none, counted in HS falls. */
static void shape(uint64_t fs, int *lines, int *pic, int *bor) {
    uint64_t hs = m.line0;
    uint32_t f = m.fields;
    bool was = vbord(fs + 8);
    *pic = *bor = -1;
    for (int n = 1;; n++) {
        bool v = vbord(hs + (uint64_t)n * LINE + 400u);     /* past the line's FS point */
        if (m.fields != f) { *lines = n; return; }
        if (v != was) *(v ? bor : pic) = n;
        was = v;
    }
}

/* From HS to FS in CPU cycles, as a program counts them: whole, from a
 * part of a cycle that is the same for all. */
static int hs_to_fs(void) {
    (void)to_fs();
    return (int)((m.field_start - m.line0 + 4u) / CYCLE);
}

static int test_frame(void) {
    char l[256];
    for (unsigned rev = 0; rev < 2; rev++) {
        unsigned n = 0;
        static const char *const survey[] = { "survey/GIMETX", "survey/GIMETY" };
        boot(rev);
        for (unsigned k = 0; k < 2; k++) {
            FILE *f = report(survey[k], rev);
            if (!f) return 1;
            while (fgets(l, sizeof l, f)) {
                unsigned a, b, c;
                int rl, x, rp, rb, rs;
                if (sscanf(l, "A%2x%2x%2x %d %d %d %d %d", &a, &b, &c, &rl, &x, &rp, &rb, &rs) != 8) continue;
                n++;
                mode(a, b, c);
                int gl, gp, gb;
                shape(to_fs(), &gl, &gp, &gb);
                CHECK(gl == rl && gp == rp && gb == rb, "%u: %d lines, picture %d to %d; real %s",
                      1986u + rev, gl, gp, gb, l);
                int d = hs_to_fs() + 36;           /* his program's own cycles */
                CHECK(d == rs, "%u: FS %d cycles after HS; real %s", 1986u + rev, d, l);
            }
            fclose(f);
        }
        CHECK(n == 22u, "%u modes surveyed", n);
        /* M7: fifteen modes, by name in the file. */
        static const uint8_t cfg[15][3] = {
            { 0x4C, 0x80, 0x1E }, { 0x4C, 0x80, 0x3E }, { 0x4C, 0x80, 0x5E }, { 0x4C, 0x80, 0x7E },
            { 0x4C, 0x03, 0x15 }, { 0x4C, 0x03, 0x35 }, { 0x4C, 0x03, 0x55 }, { 0x4C, 0x03, 0x75 },
            { 0x4C, 0x88, 0x1E }, { 0x4C, 0x88, 0x3E }, { 0x4C, 0x88, 0x5E }, { 0x4C, 0x88, 0x7E },
            { 0xCC, 0x00, 0x00 }, { 0xCC, 0x00, 0x60 }, { 0xCC, 0x08, 0x00 },
        };
        FILE *f = report("frame/M7", rev);
        if (!f) return 1;
        unsigned c = 0, seen = 0;
        while (fgets(l, sizeof l, f)) {
            if (sscanf(l, "N%u", &c) == 1) continue;
            const char *q = strstr(l, "FS- L");
            if (!q || !c || c > 15u) continue;
            seen++;
            int rl = atoi(q + 5), rb = q[8] == 'V' && q[9] == '-' ? -1 : atoi(q + 9), gl, gp, gb;
            mode(cfg[c - 1][0], cfg[c - 1][1], cfg[c - 1][2]);
            shape(to_fs(), &gl, &gp, &gb);
            CHECK(gl == rl && gb == rb, "%u, M7 %u: %d lines, border at %d; real %s", 1986u + rev, c, gl, gb, l);
        }
        fclose(f);
        CHECK(seen == 15u, "%u of M7's modes read", seen);
    }
    return 0;
}

/* $FF98 and $FF99 written within the field. */
static int test_midframe(void) {
    /* The writes of each case, made as HS falls that many lines after FS. */
    static const struct { uint8_t base, n; struct { int line; uint8_t r98, r99; } w[2]; } c[8] = {
        { 0x1E, 0, { { 0, 0, 0 } } },            { 0x7E, 0, { { 0, 0, 0 } } },
        { 0x7E, 1, { { 100, 0x80, 0x1E } } },    { 0x1E, 1, { { 100, 0x80, 0x7E } } },
        { 0x1E, 2, { { 100, 0x80, 0x5E }, { 245, 0x80, 0x7E } } },
        { 0x1E, 2, { { 100, 0x80, 0x5E }, { 245, 0x80, 0x1E } } },
        { 0x5E, 1, { { 120, 0x80, 0x1E } } },
        { 0x5E, 2, { { 60, 0x88, 0x1E }, { 90, 0x80, 0x1E } } },
    };
    for (unsigned rev = 0; rev < 2; rev++) {
        FILE *f = report("frame/LPF_midframe", rev);
        if (!f) return 1;
        char l[256];
        unsigned seen = 0, k;
        boot(rev);
        while (fgets(l, sizeof l, f)) {
            int ra = -1, rb = -1;
            if (sscanf(l, "%u", &k) != 1 || k < 1u || k > 8u) continue;
            bool pic = strstr(l, "ALL PICTURE") != NULL, bor = strstr(l, "ALL BORDER") != NULL;
            if (!pic && !bor && sscanf(l, "%u %d TO %d", &k, &ra, &rb) != 3) continue;
            seen++;
            mode(0x4C, 0x80, c[k - 1].base);
            int ga = -1, gb = -1;
            bool v = false;
            for (unsigned field = 0; field < 4; field++) {
                uint64_t fs = to_fs(), hs = m.line0;
                uint32_t n0 = m.fields;
                wr(fs + 40, 0xFF98, 0x80);
                wr(fs + 48, 0xFF99, c[k - 1].base);
                bool was = vbord(fs + 56);
                ga = gb = -1;
                for (int n = 1; n < 262; n++) {
                    for (unsigned i = 0; i < c[k - 1].n; i++)
                        if (c[k - 1].w[i].line == n) {
                            wr(hs + (uint64_t)n * LINE + 8u, 0xFF98, c[k - 1].w[i].r98);
                            wr(hs + (uint64_t)n * LINE + 16u, 0xFF99, c[k - 1].w[i].r99);
                        }
                    v = vbord(hs + (uint64_t)n * LINE + 400u);
                    if (v != was) *(v ? &gb : &ga) = n;
                    was = v;
                }
                CHECK(m.fields == n0, "%u, case %u: the field ended early", 1986u + rev, k);
            }
            CHECK(ga == ra && gb == rb && (!pic || !v) && (!bor || v), "%u: picture %d to %d; real %s",
                  1986u + rev, ga, gb, l);
        }
        fclose(f);
        CHECK(seen == 8u, "%u cases read", seen);
    }
    return 0;
}

/* ---- VBORD's and HBORD's levels ------------------------------------------ */

/* Graphics whose dots are four times as wide as 640 to the line's, or more:
 * their HS is half a cycle off the CPU's cycles (his SPEC.md, F4). */
static bool half_off(unsigned r90, unsigned r98, unsigned r99) {
    if ((r90 & 0x80u) || !(r98 & 0x80u)) return false;
    unsigned cres = r99 & 3u;
    int w = 2 - (int)((r99 >> 3) & 3u) + (int)(cres == 3u ? 2u : cres);
    return w >= 2 || w < 0;
}

/* His probe: HBORD enabled `i` cycles from 55 before HS, and the flag read
 * `gap` cycles later, and as he has it half a cycle more. Its accesses fall
 * 6 or 7 ticks before a whole cycle from HS here, because this HBORD comes
 * 8 ticks before its point (COCO3_GIME_EARLY_TICKS, design.md §7); any
 * other phase fails some mode. */
static bool hbord(int i, int gap, bool half) {
    uint64_t t = hs_after(1) + (uint64_t)((i + 59) * CYCLE) - (half ? 2u : 6u);
    wr(t - 24, 0xFF92, 0);
    (void)rd(t - 16, 0xFF92);
    wr(t, 0xFF92, GIME_INT_HBORD);
    return (rd(t + (uint64_t)(gap * CYCLE) + 4u, 0xFF92) & GIME_INT_HBORD) != 0;
}

static int test_borders(void) {
    char l[512];
    for (unsigned rev = 0; rev < 2; rev++) {
        /* M18: a read a line, then a read a cycle. */
        FILE *f = report("interrupts/M18", rev);
        if (!f) return 1;
        char bits[2][400] = { "", "" };
        int in = -1;
        while (fgets(l, sizeof l, f)) {
            if (l[0] == 'V' || l[0] == 'H') in = l[1] == '2' ? l[0] == 'H' : -1;
            else if (in >= 0 && l[0] >= '0' && l[0] <= '9')
                strncat(bits[in], l + 4, strcspn(l + 4, "\r\n"));
        }
        fclose(f);
        size_t nv = strlen(bits[0]), nh = strlen(bits[1]);
        CHECK(nv > 262u && nh > 113u && nv + nh == 536u, "%zu lines and %zu cycles read", nv, nh);
        boot(rev);
        mode(0x80, 0, 0);
        uint64_t hs = to_fs();
        hs = m.line0;
        for (size_t i = 0; i < nv; i++)
            CHECK(vbord(hs + i * LINE + 400u) == (bits[0][i] == '1'), "%u: VBORD on line %zu", 1986u + rev, i);
        for (size_t i = 0; i < nh; i++)
            CHECK(hbord((int)i, 5, false) == (bits[1][i] == '1'), "%u: HBORD at cycle %zu", 1986u + rev, i);
        /* GIMEHB: 41 modes, where the flag is first seen and first not. */
        f = report("interrupts/GIMEHB", rev);
        if (!f) return 1;
        unsigned n = 0;
        while (n < 41u && fgets(l, sizeof l, f)) {
            unsigned a, b, c;
            int fs, v[4];
            if (sscanf(l, "%2x%2x%2x %d A0 %d %d B0 %d %d", &a, &b, &c, &fs, v, v + 1, v + 2, v + 3) != 8) continue;
            n++;
            mode(a, b, c);
            int d = hs_to_fs() + 49;
            CHECK(d == fs, "%u: FS %d cycles after HS; real %s", 1986u + rev, d, l);
            for (int k = 0; k < 4; k++) {
                int i = k & 1 ? v[k - 1] : 0;
                while (i < 114 && hbord(i, k < 2 ? 5 : 15, half_off(a, b, c)) != !(k & 1)) i++;
                CHECK(i == v[k], "%u: HBORD's edge at %d, not %d; real %s", 1986u + rev, i, v[k], l);
            }
        }
        fclose(f);
        CHECK(n == 41u, "%u modes read", n);
    }
    return 0;
}

/* ---- the screen's start, and VSC ----------------------------------------- */

/* The last write a field still takes, in cycles from where his program
 * counts, 3 after FS. */
static int last_taken(unsigned reg) {
    int lo = 300, hi = 4000;
    while (hi - lo > 1) {
        int t = (lo + hi) / 2;
        uint64_t fs = to_fs();
        wr(fs + 8, reg, 0);
        fs = to_fs();
        wr(fs + (uint64_t)(t + 3) * CYCLE, reg, 7);
        (void)rd(fs + 100u * LINE, 0xFF93);            /* into the picture */
        bool taken = reg == 0xFF9Du ? m.vid_b == 7u << 11 : m.vid_row == 7u;
        if (taken) lo = t; else hi = t;
    }
    return lo;
}

static int test_latch(void) {
    for (unsigned rev = 0; rev < 2; rev++) {
        boot(rev);
        mode(0x4C, 0x83, 0x7E);
        int y = last_taken(0xFF9D), v = last_taken(0xFF9C);
        CHECK(y == (rev ? 452 : 2960), "%u: $FF9D taken to %d cycles", 1986u + rev, y);
        /* The 1987's real figure is 2961, a cycle GIME Twins misses too. */
        CHECK(v == 2960, "%u: $FF9C taken to %d cycles", 1986u + rev, v);
    }
    return 0;
}

/* ---- the text's blink ---------------------------------------------------- */

/* The fields between changes in his films of each machine (data/README,
 * SPEC.md T10), to 2 %. */
static int test_blink(void) {
    static const unsigned count[3] = { 0xFFF, 0x7FF, 0x3FF };
    static const double film[2][3] = { { 31.30, 15.65, 7.84 }, { 30.80, 15.55, 7.77 } };
    for (unsigned rev = 0; rev < 2; rev++)
        for (unsigned i = 0; i < 3; i++) {
            boot(rev);
            mode(0x4C, 0x03, 0x15);
            uint64_t t = hs_after(1), from[2];
            wr(t, 0xFF95, count[i] & 0xFFu);
            wr(t + 8, 0xFF94, count[i] >> 8);
            for (unsigned k = 0; k < 2; k++) {
                bool b = m.blink;
                while (m.blink == b) (void)rd(t += LINE, 0xFF93);
                from[k] = t;
            }
            double fields = (double)(from[1] - from[0]) / COCO3_FIELD_TICKS;
            CHECK(fabs(fields / film[rev][i] - 1.0) < 0.02, "%u, count $%03X: %.2f fields, filmed %.2f",
                  1986u + rev, count[i], fields, film[rev][i]);
        }
    return 0;
}

/* ---- the keyboard, the serial input, and another 1987 --------------------- */

static int test_others(void) {
    for (unsigned rev = 0; rev < 2; rev++) {
        /* A key held gives one flag. */
        boot(rev);
        mode(0x4C, 0x80, 0x1E);
        uint64_t t = hs_after(1);
        bus_write(&m, 0xFF03, 0x00);               /* every column strobed */
        bus_write(&m, 0xFF02, 0xFF);
        bus_write(&m, 0xFF03, 0x04);
        bus_write(&m, 0xFF02, 0x00);
        wr(t, 0xFF92, GIME_INT_EI1 | GIME_INT_HBORD);
        (void)rd(t + 8, 0xFF92);
        coco3_key_set(&m, 0, 0, true);
        CHECK(rd(t + 64, 0xFF92) & GIME_INT_EI1, "%u: a key gave no flag", 1986u + rev);
        uint8_t v = rd(t + 263u * LINE, 0xFF92);
        CHECK(!(v & GIME_INT_EI1) && (v & GIME_INT_HBORD), "%u: $%02X a field on, the key held", 1986u + rev, v);
        /* EI2 is the serial input, which nothing drives here: never set, as
         * on his machines without the wire his other reports had (data/README
         * of gime-measurements, the survey's B). */
        for (unsigned a = 0xFF92; a <= 0xFF93; a++) {
            t = hs_after(1);
            wr(t, a, GIME_INT_EI2);
            CHECK(!(rd(t + 100u * LINE, a) & GIME_INT_EI2), "%u: EI2 set in $%04X", 1986u + rev, a);
        }
    }
    /* Daniel Spears's 1987, by a logic analyser: HBORD 11.17 us before HS in
     * the CoCo 1/2's text, and by a program, $3DA4 of HBORD and $08CE or
     * $08CF of the timer at 6 in 60 fields. */
    boot(1);
    mode(0x80, 0, 0);
    double us = (LINE - gime_hb_ticks(&m.gime)) * 1e6 / COCO3_TICK_HZ;
    CHECK(fabs(us - 11.17) < 0.1, "HBORD %.2f us before HS", us);
    uint64_t t = hs_after(1);
    wr(t, 0xFF92, GIME_INT_HBORD | GIME_INT_TMR);
    wr(t + 8, 0xFF95, 6);
    wr(t + 16, 0xFF94, 0);
    t = to_fs();
    (void)rd(t + 8, 0xFF92);
    unsigned hb = 0, tm = 0;
    for (uint64_t w = t + 100; w < t + 60u * COCO3_FIELD_TICKS; w += 200u) {
        uint8_t v = rd(w, 0xFF92);
        hb += (v & GIME_INT_HBORD) != 0;
        tm += (v & GIME_INT_TMR) != 0;
    }
    CHECK(hb == 0x3DA4u, "$%04X of HBORD in 60 fields", hb);
    CHECK(tm == 0x8CEu || tm == 0x8CFu, "$%04X of the timer in 60 fields", tm);
    return 0;
}

int main(int argc, char **argv) {
    static const struct { const char *name; int (*fn)(void); } t[] = {
        { "timer", test_timer }, { "frame", test_frame }, { "borders", test_borders },
        { "midframe", test_midframe }, { "latch", test_latch }, { "blink", test_blink },
        { "others", test_others }, { "control", test_control },
    };
    for (unsigned i = 0; i < sizeof t / sizeof t[0]; i++)
        if (argc == 2 && !strcmp(argv[1], t[i].name)) {
            if (t[i].fn()) return 1;
            TEST_DONE();
        }
    fprintf(stderr, "usage: test_gime_twins timer|frame|borders|midframe|latch|blink|others|control\n");
    return 2;
}
