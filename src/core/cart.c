/* cart.c — the cartridge port and the Multi-Pak (cart.h, design.md §6
 * M13), pico-coco's cart.c (CoCo §12.8) with the CoCo 3's window and
 * without M14's kinds. */

#include "cart.h"

#include <string.h>

#include "coco3.h"
#include "hot.h"

#define MPI_REG         0xFF7Fu
#define SMARTWATCH_LOW  0x58u    /* $FF58-$FF5F on SCS (CoCo §12.7)        */

const uint8_t coco3_disk_rom_sha1[20] = {
    0x10, 0xbd, 0xc5, 0xaa, 0x2d, 0x7d, 0x7f, 0x20, 0x5f, 0x67,
    0xb4, 0x7b, 0x19, 0x00, 0x3a, 0x4b, 0xd8, 0x9d, 0xef, 0xd1,
};

/* ---- set-up ------------------------------------------------------------ */

void cart_init(coco3_t *m) {
    cart_port_t *p = &m->port;
    const coco3_config_t *cfg = &m->cfg;
    memset(p, 0, sizeof *p);
    p->mpi = cfg->cart == CART_MPI;
    p->rsdos_slot = -1;
    for (unsigned s = 0; s < COCO3_MPI_SLOTS; s++) {
        cart_kind_t k = CART_NONE;
        if (p->mpi) k = cfg->slot[s];
        else if (s == 0) k = cfg->cart;
        if (k == CART_MPI || k >= CART_KINDS) k = CART_NONE;   /* not in a slot */
        if (k == CART_RSDOS) {
            if (p->rsdos_slot >= 0) k = CART_NONE;   /* one controller (cart.h) */
            else p->rsdos_slot = (int8_t)s;
        }
        p->slot[s].kind = k;
        if (k == CART_SMARTWATCH) smartwatch_init(&p->slot[s].u.clock);
    }
    if (p->rsdos_slot >= 0) wd_init(&p->dk.fdc);
    p->switch_slot = p->mpi ? (uint8_t)(cfg->mpi_switch & 3u) : 0u;
    p->cts = p->scs = p->switch_slot;
}

/* ---- ROMs -------------------------------------------------------------- */

static bool pow2(size_t n) { return n && (n & (n - 1u)) == 0; }

uint32_t cart_room(size_t len) {
    if (len == 0 || len > COCO3_CART_SIZE) return 0;
    if (!pow2(len)) return COCO3_CART_SIZE;
    return len < COCO3_PAGE_SIZE ? COCO3_PAGE_SIZE : (uint32_t)len;
}

void cart_pool_finish(uint8_t *room, size_t len) {
    uint32_t r = cart_room(len);
    if (!r) return;
    if (pow2(len)) {
        for (uint32_t k = (uint32_t)len; k < r; k += (uint32_t)len) memcpy(room + k, room, len);
    } else {
        memset(room + len, 0xFF, r - len);
    }
}

/* Slot s's bookkeeping for an image already whole at `at`: an empty
 * slot becomes a ROM; one the configuration fitted stays what it is. */
static void take(coco3_t *m, cart_t *c, uint32_t at, uint32_t room) {
    cart_port_t *p = &m->port;
    c->rom_at = at;
    c->rom_room = room;
    c->rom = true;
    if (c->kind == CART_NONE) c->kind = CART_ROM;
    /* A ROM pak ties CART to the Q clock (CoCo §12.2); the controller's
     * does not, and Disk BASIC is started by BASIC's look at $C000. */
    c->autostart = c->kind == CART_ROM;
    if (at + room > p->pool_used) p->pool_used = at + room;
}

bool cart_rom_placed(coco3_t *m, unsigned s, uint32_t at, size_t len) {
    uint32_t room = cart_room(len);
    if (s >= COCO3_MPI_SLOTS || !room || at > COCO3_CART_POOL - room) return false;
    take(m, &m->port.slot[s], at, room);
    return true;
}

bool cart_load_rom(coco3_t *m, unsigned s, const uint8_t *data, size_t len) {
    cart_port_t *p = &m->port;
    uint32_t room = cart_room(len);
    if (s >= COCO3_MPI_SLOTS || !room) return false;
    cart_t *c = &p->slot[s];
    /* The slot's own room again if it is large enough; if it is the
     * pool's last, it is given back first, so the new image takes what
     * it needs from there (pico-coco kept a last room's old length). */
    uint32_t at, was = p->pool_used;
    bool last = c->rom && c->rom_at + c->rom_room == p->pool_used;
    if (last) p->pool_used = c->rom_at;
    if (c->rom && !last && c->rom_room >= room) {
        at = c->rom_at;
    } else {
        if (p->pool_used + room > COCO3_CART_POOL) {
            p->pool_used = was;
            return false;
        }
        at = p->pool_used;
    }
    memcpy(&m->cart[at], data, len);
    cart_pool_finish(&m->cart[at], len);
    take(m, c, at, room);
    return true;
}

void cart_remove_rom(coco3_t *m, unsigned s) {
    cart_port_t *p = &m->port;
    if (s >= COCO3_MPI_SLOTS) return;
    cart_t *c = &p->slot[s];
    if (c->rom && c->rom_at + c->rom_room == p->pool_used) p->pool_used = c->rom_at;
    if (c->kind == CART_ROM) c->kind = CART_NONE;
    c->rom = false;
    c->autostart = false;
    c->rom_at = c->rom_room = 0;
}

const uint8_t *cart_page(const coco3_t *m, uint16_t a) {
    const cart_t *c = &m->port.slot[m->port.cts];
    if (!c->rom) return NULL;
    /* A14 inverted, then the image repeating through the window
     * (cart.h): only a 32 KB room can tell. */
    uint32_t off = ((uint32_t)a ^ 0x4000u) & ~(COCO3_PAGE_SIZE - 1u) & (c->rom_room - 1u);
    return &m->cart[c->rom_at + off];
}

/* ---- the I/O page ------------------------------------------------------ */

/* Slot c's answer on SCS, or `bus`. */
static uint8_t COCO3_HOT1(scs_read)(coco3_t *m, cart_t *c, uint16_t a, uint8_t bus, uint64_t now) {
    switch (c->kind) {
    case CART_RSDOS:
        return rsdos_read(m, c, a, bus, now);
    case CART_SMARTWATCH:
        return (a & 0xFFu) >= SMARTWATCH_LOW ? smartwatch_read(&c->u.clock, a, bus) : bus;
    default:
        return bus;
    }
}

uint8_t COCO3_HOT1(cart_io_read)(coco3_t *m, uint16_t a, bool scs, uint8_t bus, uint64_t now) {
    cart_port_t *p = &m->port;
    if (scs) return scs_read(m, &p->slot[p->scs], a, bus, now);
    if (p->mpi && a == MPI_REG) return (uint8_t)(p->cts << 4 | p->scs);
    return bus;
}

void COCO3_HOT1(cart_io_write)(coco3_t *m, uint16_t a, bool scs, uint8_t v, uint64_t now) {
    cart_port_t *p = &m->port;
    if (scs) {
        cart_t *c = &p->slot[p->scs];
        if (c->kind == CART_RSDOS) rsdos_write(m, c, a, v, now);
        return;
    }
    if (p->mpi && a == MPI_REG) {
        uint8_t cts = (uint8_t)((v >> 4) & 3u);
        p->scs = v & 3u;
        if (cts != p->cts) {
            p->cts = cts;
            coco3_cart_selected(m);
        }
    }
}

/* ---- RESET, events and lines ------------------------------------------ */

void cart_reset_select(coco3_t *m) {
    cart_port_t *p = &m->port;
    p->cts = p->scs = p->switch_slot;
}

void cart_reset(coco3_t *m) {
    cart_port_t *p = &m->port;
    for (unsigned s = 0; s < COCO3_MPI_SLOTS; s++) {
        cart_t *c = &p->slot[s];
        /* The SmartWatch keeps its state: the DS1216 does not see RESET. */
        if (c->kind != CART_RSDOS) c->nmi = c->halt = false;
    }
    if (p->rsdos_slot >= 0) rsdos_reset(m, &p->slot[p->rsdos_slot]);   /* sets the lines */
    else cart_lines(m);
}

void COCO3_HOT1(cart_run)(coco3_t *m, uint64_t now) {
    cart_port_t *p = &m->port;
    if (p->rsdos_slot >= 0) rsdos_run(m, &p->slot[p->rsdos_slot], now);
}

void COCO3_HOT1(cart_lines)(coco3_t *m) {
    const cart_port_t *p = &m->port;
    bool nmi = false, halt = false;
    for (unsigned s = 0; s < COCO3_MPI_SLOTS; s++) {
        nmi |= p->slot[s].nmi;
        halt |= p->slot[s].halt;
    }
    mc6809_set_nmi(&m->cpu, nmi);
    mc6809_set_halt(&m->cpu, halt);
}

void cart_restored(coco3_t *m) {
    cart_port_t *p = &m->port;
    if (p->rsdos_slot >= 0) rsdos_lines(m, &p->slot[p->rsdos_slot]);
    else cart_lines(m);
}

cart_t *cart_rsdos(coco3_t *m) {
    return m->port.rsdos_slot >= 0 ? &m->port.slot[m->port.rsdos_slot] : NULL;
}

const cart_t *cart_rsdos_c(const coco3_t *m) {
    return m->port.rsdos_slot >= 0 ? &m->port.slot[m->port.rsdos_slot] : NULL;
}

cart_t *cart_smartwatch(coco3_t *m) {
    for (unsigned s = 0; s < COCO3_MPI_SLOTS; s++)
        if (m->port.slot[s].kind == CART_SMARTWATCH) return &m->port.slot[s];
    return NULL;
}

void cart_clock_host(coco3_t *m, uint32_t seconds_since_2000) {
    for (unsigned s = 0; s < COCO3_MPI_SLOTS; s++)
        if (m->port.slot[s].kind == CART_SMARTWATCH)
            smartwatch_set_host(&m->port.slot[s].u.clock, seconds_since_2000);
}
