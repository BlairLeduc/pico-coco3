/* bus.h — guest memory dispatch (CoCo §8.1, EL §4.1).
 *
 * The fast path is one indexed load or store through the 256-entry page
 * table; everything else falls into bus_read_slow and bus_write_slow:
 * the machine's, once it has one, or a CPU-only test's or the
 * bench's own (coco3.h).
 */
#ifndef PICO_COCO3_BUS_H
#define PICO_COCO3_BUS_H

#include <stddef.h>
#include <stdint.h>

#include "coco3.h"

uint8_t bus_read_slow(coco3_t *m, uint16_t a);
void    bus_write_slow(coco3_t *m, uint16_t a, uint8_t v);

/* `at` is the cycle of the instruction the access falls on, from 1, or 0
 * outside an instruction's data (mc6809_t.io_at). Only the slow path
 * keeps it, so RAM pays nothing (CoCo §7.2, EL §4.3). */
static inline uint8_t bus_read_at(coco3_t *m, uint16_t a, uint32_t at) {
    const page_t *p = &m->page[a >> 8];
    if (__builtin_expect(p->read != NULL, 1)) return p->read[a & 0xFFu];
    m->cpu.io_at = (uint8_t)at;
    return bus_read_slow(m, a);
}

static inline void bus_write_at(coco3_t *m, uint16_t a, uint8_t v, uint32_t at) {
    page_t *p = &m->page[a >> 8];
    if (__builtin_expect(p->write != NULL, 1)) {
        p->write[a & 0xFFu] = v;
    } else {
        m->cpu.io_at = (uint8_t)at;
        bus_write_slow(m, a, v);
    }
}

/* A jump or a call to `target` (the CPU's JSR, BSR, LBSR and JMP): the
 * hook where pico-coco arms its trap on Color BASIC's tape routines
 * (CoCo §12.3). Empty until this project's tape arrives; the call sites
 * in the CPU stay so that the core is pico-coco's. */
static inline void bus_jump(coco3_t *m, uint16_t target) {
    (void)m;
    (void)target;
}

static inline uint8_t bus_read(coco3_t *m, uint16_t a) {
    return bus_read_at(m, a, 0);
}

static inline void bus_write(coco3_t *m, uint16_t a, uint8_t v) {
    bus_write_at(m, a, v, 0);
}

#endif /* PICO_COCO3_BUS_H */
