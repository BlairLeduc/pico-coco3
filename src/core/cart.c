/* cart.c — the cartridge port (cart.h, design.md §6 M7), from
 * pico-coco's cart.c with its Multi-Pak and other kinds left out. */

#include "cart.h"

#include <string.h>

#include "coco3.h"
#include "hot.h"

const uint8_t coco3_disk_rom_sha1[20] = {
    0x10, 0xbd, 0xc5, 0xaa, 0x2d, 0x7d, 0x7f, 0x20, 0x5f, 0x67,
    0xb4, 0x7b, 0x19, 0x00, 0x3a, 0x4b, 0xd8, 0x9d, 0xef, 0xd1,
};

void cart_init(coco3_t *m, cart_kind_t kind) {
    cart_port_t *p = &m->port;
    memset(p, 0, sizeof *p);
    if (kind != CART_RSDOS) kind = CART_NONE;
    p->slot.kind = kind;
    if (kind == CART_RSDOS) wd_init(&p->dk.fdc);
}

/* ---- the ROM ----------------------------------------------------------- */

static bool pow2(size_t n) { return n && (n & (n - 1u)) == 0; }

uint32_t cart_room(size_t len) {
    if (len == 0 || len > COCO3_CART_POOL) return 0;
    if (!pow2(len)) return COCO3_CART_POOL;
    return len < COCO3_PAGE_SIZE ? COCO3_PAGE_SIZE : (uint32_t)len;
}

bool cart_load_rom(coco3_t *m, const uint8_t *data, size_t len) {
    uint32_t room = cart_room(len);
    if (!room || room > COCO3_CART_POOL) return false;
    memcpy(m->cart, data, len);
    if (pow2(len)) {
        for (uint32_t k = (uint32_t)len; k < room; k += (uint32_t)len) memcpy(m->cart + k, m->cart, len);
    } else {
        memset(m->cart + len, 0xFF, room - len);
    }
    m->port.slot.rom = true;
    m->port.slot.rom_room = room;
    return true;
}

const uint8_t *cart_page(const coco3_t *m, uint16_t a) {
    const cart_t *c = &m->port.slot;
    if (!c->rom) return NULL;
    /* The image repeats through the window (cart.h). */
    uint32_t off = (uint32_t)a & ~(COCO3_PAGE_SIZE - 1u) & (c->rom_room - 1u);
    return &m->cart[off];
}

/* ---- SCS ---------------------------------------------------------------- */

uint8_t COCO3_HOT1(cart_io_read)(coco3_t *m, uint16_t a, uint8_t bus, uint64_t now) {
    cart_t *c = &m->port.slot;
    if (c->kind == CART_RSDOS) return rsdos_read(m, c, a, bus, now);
    return bus;
}

void COCO3_HOT1(cart_io_write)(coco3_t *m, uint16_t a, uint8_t v, uint64_t now) {
    cart_t *c = &m->port.slot;
    if (c->kind == CART_RSDOS) rsdos_write(m, c, a, v, now);
}

/* ---- RESET, events and lines ------------------------------------------ */

void cart_reset(coco3_t *m) {
    cart_t *c = &m->port.slot;
    if (c->kind == CART_RSDOS) {
        rsdos_reset(m, c);   /* sets the lines */
    } else {
        c->nmi = c->halt = false;
        cart_lines(m);
    }
}

void COCO3_HOT1(cart_run)(coco3_t *m, uint64_t now) {
    cart_t *c = &m->port.slot;
    if (c->kind == CART_RSDOS) rsdos_run(m, c, now);
}

void COCO3_HOT1(cart_lines)(coco3_t *m) {
    const cart_t *c = &m->port.slot;
    mc6809_set_nmi(&m->cpu, c->nmi);
    mc6809_set_halt(&m->cpu, c->halt);
}

cart_t *cart_rsdos(coco3_t *m) {
    return m->port.slot.kind == CART_RSDOS ? &m->port.slot : NULL;
}

const cart_t *cart_rsdos_c(const coco3_t *m) {
    return m->port.slot.kind == CART_RSDOS ? &m->port.slot : NULL;
}
