/* sym12.c — the Symphony 12's board (sym12.h, design.md §6 M21). */

#include "sym12.h"

#include <string.h>

#include "hot.h"

/* The sides from the PSGs' levels, told to the machine if they moved. */
static void COCO3_HOT1(mix)(sym12_t *s, uint64_t at) {
    uint32_t l = s->ay[0].level + s->ay[1].level;
    uint32_t r = s->ay[2].level + s->ay[3].level;
    if (l == s->left && r == s->right) return;
    s->left = l;
    s->right = r;
    sym12_level_changed(s, at);
}

static void COCO3_HOT1(schedule)(sym12_t *s) {
    int64_t due = INT64_MAX;
    for (unsigned i = 0; i < SYM12_CHIPS; i++) {
        int64_t n = ay8912_next(&s->ay[i]);
        if (n < due) due = n;
    }
    s->due = due;
}

void COCO3_HOT1(sym12_run)(sym12_t *s, uint64_t now) {
    if (s->due == INT64_MAX || now < s->tick0) return;
    /* Events before the cycle now begun, as ay8912_advance takes them. */
    uint64_t end = sym12_cycle(s, now);
    while (s->due != INT64_MAX && (uint64_t)s->due * AY_TICK_CYCLES < end) {
        int64_t e = s->due;
        for (unsigned i = 0; i < SYM12_CHIPS; i++)
            if (ay8912_next(&s->ay[i]) == e) ay8912_step(&s->ay[i], e);
        mix(s, s->tick0 + ((uint64_t)e * AY_TICK_CYCLES - s->cyc0) * s->tpc);
        schedule(s);
    }
}

/* The ports onto the PSGs' pins at cycle c. Port A is pulled up in the
 * PIA where it is an input; port B is not, and an undriven line is taken
 * as low, so that RESET leaves the PSGs inactive. */
static void COCO3_HOT1(drive)(sym12_t *s, uint64_t now) {
    uint8_t bus = mc6821_out(&s->pia.a);
    uint8_t lines = (uint8_t)(s->pia.b.out & s->pia.b.ddr);
    if (bus == s->bus && lines == s->lines) return;
    uint64_t c = sym12_cycle(s, now);
    for (unsigned i = 0; i < SYM12_CHIPS; i++) {
        unsigned mode = lines >> (2u * i) & 3u, was = s->lines >> (2u * i) & 3u;
        if (mode || was) ay8912_bus(&s->ay[i], (ay_bus_t)mode, bus, c);
    }
    s->bus = bus;
    s->lines = lines;
    mix(s, now);
    schedule(s);
}

uint8_t sym12_read(sym12_t *s, unsigned reg, uint64_t now) {
    sym12_run(s, now);
    /* The bus as the PSGs asked to read drive it, high where none does;
     * two at once pull it low between them. */
    uint8_t in = 0xFFu;
    uint64_t c = sym12_cycle(s, now);
    for (unsigned i = 0; i < SYM12_CHIPS; i++) {
        if ((s->lines >> (2u * i) & 3u) != AY_BUS_READ) continue;
        ay8912_bus(&s->ay[i], AY_BUS_READ, s->bus, c);
        if (s->ay[i].driving) in &= s->ay[i].bus_out;
    }
    s->pia.a.in = in;
    s->pia.b.in = 0;
    return mc6821_read(&s->pia, reg);
}

void COCO3_HOT1(sym12_write)(sym12_t *s, unsigned reg, uint8_t v, uint64_t now) {
    sym12_run(s, now);
    mc6821_write(&s->pia, reg, v);
    drive(s, now);
}

static void set_average(sym12_t *s, uint32_t num, uint32_t den) {
    for (unsigned i = 0; i < SYM12_CHIPS; i++) {
        ay8912_set_average(&s->ay[i], num, den * s->tpc);
        /* A tone may have gone from its steps to its mean, or back. */
        s->ay[i].level = ay8912_level(&s->ay[i]);
    }
    schedule(s);
}

void sym12_retime(sym12_t *s, uint64_t at, uint64_t from, unsigned tpc, uint32_t num, uint32_t den) {
    sym12_run(s, at);
    s->cyc0 = sym12_cycle(s, at);
    s->tick0 = from;
    s->tpc = (uint8_t)tpc;
    set_average(s, num, den);
    mix(s, at);
}

void sym12_reset(sym12_t *s, uint64_t now, unsigned tpc, uint32_t num, uint32_t den) {
    uint32_t was = s->left | s->right;
    memset(s, 0, sizeof *s);
    s->tick0 = now;
    s->tpc = (uint8_t)tpc;
    s->bus = 0xFFu;
    for (unsigned i = 0; i < SYM12_CHIPS; i++) {
        s->ay[i].polled = true;
        ay8912_reset(&s->ay[i], 0);
    }
    set_average(s, num, den);
    if (was) sym12_level_changed(s, now);
}

void sym12_settle(sym12_t *s, uint64_t now) {
    sym12_run(s, now);
    uint64_t c = sym12_cycle(s, now);
    for (unsigned i = 0; i < SYM12_CHIPS; i++) ay8912_advance(&s->ay[i], c);
}

void sym12_restored(sym12_t *s, uint32_t num, uint32_t den) {
    for (unsigned i = 0; i < SYM12_CHIPS; i++) s->ay[i].polled = true;
    set_average(s, num, den);
    s->left = s->ay[0].level + s->ay[1].level;
    s->right = s->ay[2].level + s->ay[3].level;
}
