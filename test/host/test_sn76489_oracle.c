/* test_sn76489_oracle.c — the Games Master Cartridge's chip against
 * XRoar 1.13's (xroar_psg.h, design.md §6 M22): the same bytes at the
 * same ticks to both, and their levels compared after every step of the
 * chip's clock, or after a longer wait, which is where our run takes the
 * counters toggle by toggle and XRoar's a step at a time.
 *
 * Random programs: bytes that choose every register, with short periods,
 * long ones and 0, every noise and its clock from the third tone, and
 * bytes too soon after the last, which the chip ignores. XRoar brings its
 * chip up to a write before it (gmc.c's sound_update), and so does this.
 *
 * The control has ours take every byte however soon: it must differ.
 *
 * Then ours alone, against itself: with the fast tones averaged, and run
 * at other times, every counter and output ends the same.
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "sn76489.h"
#include "test_util.h"
#include "xroar_psg.h"

void sn76489_level_changed(sn76489_t *s, uint64_t at) { (void)s; (void)at; }

/* Our amplitudes are even and a little under XRoar's, by 2.07 at most
 * (attenuation 1), and four are summed; the smallest is 652. */
#define CLOSE 8.5f

static uint32_t s_rng = 1u;
static uint32_t rnd(uint32_t n) {
    s_rng = s_rng * 1664525u + 1013904223u;
    return (uint32_t)(((uint64_t)s_rng * n) >> 32);
}

/* A byte worth sending: a latch most often, its data small half the time. */
static uint8_t some_byte(void) {
    uint32_t k = rnd(8);
    if (k < 5u) return (uint8_t)(0x80u | rnd(128));
    if (k == 5u) return (uint8_t)(0xE0u | rnd(8));
    return (uint8_t)(k == 6u ? rnd(2) : rnd(128));
}

/* One program of `writes` bytes; the levels compared that differ. */
static unsigned program(unsigned writes, bool deaf, unsigned long *seen, unsigned *ignored) {
    static sn76489_t c;
    memset(&c, 0, sizeof c);
    sn76489_init(&c, 0);
    xp_open();
    /* A latch first: XRoar's first tone counts from 1 with 0 in its
     * register, ours has the 1 there. */
    uint32_t t = 0;
    unsigned bad = 0;
    for (unsigned w = 0; w < writes; w++) {
        uint8_t v = w ? some_byte() : 0x80u;
        if (deaf) c.ready = 0;
        if (!sn76489_write(&c, v, t)) ++*ignored;
        xp_write(t, v);
        /* Too soon for the next, or a few steps, or a long wait in one or
         * a step at a time. Never under a step, for xp_level. */
        uint32_t k = rnd(8), hops = 1u, hop = 58u + rnd(100);
        if (k < 3u) hops = 1u + rnd(300), hop = 58u;
        else if (k == 3u) hop = 58u + rnd(250000);
        else if (k < 6u) hops = 1u + rnd(20), hop = 58u + rnd(4000);
        for (uint32_t i = 0; i < hops; i++) {
            t += hop;
            sn76489_run(&c, t);
            float x = xp_level(t) * (float)PSG_LEVEL_MAX;
            ++*seen;
            if (fabsf(x - (float)c.level) > CLOSE) {
                if (!bad && !deaf)
                    fprintf(stderr, "write %u ($%02X), tick %u: %u, XRoar's %.1f\n", w, v, t,
                            (unsigned)c.level, (double)x);
                bad++;
            }
        }
        if (t > 2000000000u) break;
    }
    return bad;
}

static int test_xroar(void) {
    unsigned long seen = 0;
    unsigned ignored = 0;
    for (unsigned i = 0; i < 200u; i++) {
        s_rng = 1000u + i;
        unsigned bad = program(400u, false, &seen, &ignored);
        CHECK(!bad, "program %u: %u levels differ from XRoar's", i, bad);
    }
    CHECK(ignored > 1000u, "only %u bytes came too soon", ignored);
    printf("%lu levels compared, %u bytes ignored by both\n", seen, ignored);
    unsigned wrong = 0;
    for (unsigned i = 0; i < 20u; i++) {
        s_rng = 1000u + i;
        wrong += program(400u, true, &seen, &ignored) != 0;
    }
    CHECK(wrong >= 18u, "the control, every byte taken, differed in only %u of 20", wrong);
    return 0;
}

static bool same(const sn76489_t *a, const sn76489_t *b) {
    return !memcmp(a->reg, b->reg, sizeof a->reg) && a->sel == b->sel && a->out == b->out &&
           a->pre == b->pre && a->lfsr == b->lfsr && !memcmp(a->left, b->left, sizeof a->left) &&
           a->at == b->at && a->frac == b->frac && a->ready == b->ready;
}

static int test_lazy(void) {
    static sn76489_t a, b;
    for (unsigned i = 0; i < 100u; i++) {
        s_rng = 5000u + i;
        memset(&a, 0, sizeof a);
        sn76489_init(&a, 0);
        b = a;
        sn76489_set_average(&b, 91636352u, 234375u);   /* the pcm's nominal (config.h) */
        CHECK(b.avg == 7u, "periods below %u averaged, not 7", b.avg);
        uint64_t t = 0;
        for (unsigned w = 0; w < 400u; w++) {
            uint8_t v = some_byte();
            (void)sn76489_write(&a, v, t);
            (void)sn76489_write(&b, v, t);
            uint64_t next = t + 1u + rnd(rnd(4) ? 3000 : 600000);
            while (t < next) {
                t += 1u + rnd(5000);
                if (t > next) t = next;
                sn76489_run(&a, t);
            }
            sn76489_run(&b, t);
            CHECK(same(&a, &b), "program %u, write %u: the two part", i, w);
        }
    }
    return 0;
}

int main(void) {
    if (test_xroar()) return 1;
    if (test_lazy()) return 1;
    TEST_DONE();
}
