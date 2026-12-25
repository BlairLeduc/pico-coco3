/* cart.c — the cartridge port and the Multi-Pak (cart.h, design.md §6
 * M13, M14), pico-coco's cart.c (CoCo §12.8) with the CoCo 3's window. */

#include "cart.h"

#include <string.h>

#include "coco3.h"
#include "hot.h"
#include "sha1.h"

#define MPI_REG         0xFF7Fu
#define SMARTWATCH_LOW  0x58u    /* $FF58-$FF5F on SCS (CoCo §12.7)        */
#define ORCH90_LEFT     0xFF7Au  /* CoCo §12.10                            */
#define ORCH90_RIGHT    0xFF7Bu

/* The owner's images; pico-coco's romset.c has the same (roms/README.md). */
const cart_img_info_t cart_images[CART_IMGS] = {
    [CART_IMG_DISK] = { "disk11.rom", 8192u,
        { 0x10, 0xbd, 0xc5, 0xaa, 0x2d, 0x7d, 0x7f, 0x20, 0x5f, 0x67,
          0xb4, 0x7b, 0x19, 0x00, 0x3a, 0x4b, 0xd8, 0x9d, 0xef, 0xd1 } },
    /* MAME's and XRoar's image and the archive's .ccc (CoCo §12.10). */
    [CART_IMG_ORCH90] = { "orch90.rom", 8192u,
        { 0x6a, 0x20, 0xfe, 0xe9, 0xc7, 0x0b, 0x36, 0xa6, 0x43, 0x5a,
          0xc8, 0x37, 0x8f, 0x31, 0xd5, 0xb6, 0x26, 0x01, 0x7d, 0xf0 } },
    /* MAME's coco_rs232 set, CRC-32 $D990E1F9 (CoCo §12.11). */
    [CART_IMG_RS232] = { "rs232.rom", 4096u,
        { 0x3f, 0xad, 0x25, 0xf3, 0x46, 0x2a, 0x0b, 0x58, 0x1b, 0x9c,
          0x18, 0x2a, 0xc1, 0x1a, 0xd9, 0x0c, 0x8f, 0xa0, 0x8c, 0xb6 } },
    /* MAME's coco_ssc set (CoCo §12.9). */
    [CART_IMG_SSC_PIC] = { "pic-7040-510.bin", 4096u,
        { 0x7c, 0x17, 0xdc, 0xbc, 0x21, 0x75, 0x75, 0x35, 0xce, 0x0b,
          0x3a, 0x9e, 0x1c, 0xe5, 0xca, 0x61, 0x31, 0x9d, 0x36, 0x06 } },
    [CART_IMG_SSC_AL2] = { "sp0256-al2.bin", 2048u,
        { 0xe6, 0x0f, 0xcb, 0x5f, 0xa1, 0x6f, 0xf3, 0xf3, 0xb6, 0x9d,
          0x36, 0xc7, 0xa6, 0xe9, 0x55, 0x74, 0x4d, 0x3f, 0xea, 0xfc } },
    /* SDC-DOS 1.75, distributed with firmware 1.27 and 1.29. */
    [CART_IMG_SDC] = { "sdc-dos.rom", 16384u,
        { 0x16, 0xe1, 0x10, 0x74, 0x39, 0x14, 0xe0, 0x68, 0x2e, 0xc2,
          0x1e, 0x5d, 0x90, 0x54, 0x76, 0xfb, 0x1e, 0xec, 0x17, 0x4e } },
};

/* SDC-DOS's earlier releases, as the CoCo SDC card's image of 2026-04-03
 * has them. */
static const uint8_t k_sdcdos[][SHA1_DIGEST_LEN] = {
    /* 1.6, with firmware 1.21 */
    { 0xb3, 0x9c, 0xb4, 0xe2, 0x0c, 0x01, 0x11, 0x24, 0x93, 0x52,
      0xc7, 0x46, 0xe1, 0x34, 0x61, 0xe1, 0xb1, 0x31, 0xd1, 0x81 },
    /* 1.5, with 1.20 */
    { 0x26, 0x43, 0x10, 0x3f, 0x92, 0x59, 0x8f, 0xcc, 0xe7, 0xee,
      0xa5, 0xa9, 0x0d, 0xf8, 0x4f, 0x46, 0x5b, 0xa3, 0x5e, 0x3a },
    /* 1.4, with 1.16 */
    { 0xbf, 0x2f, 0xdd, 0x0e, 0x9e, 0x48, 0xbe, 0xd3, 0x99, 0xaf,
      0xf8, 0x8c, 0xfe, 0x19, 0xc5, 0xcf, 0xf4, 0x13, 0x22, 0x86 },
    /* 1.3, with 1.16 */
    { 0x91, 0xeb, 0xd6, 0x81, 0x0d, 0x08, 0x5c, 0x49, 0x6b, 0xf6,
      0x72, 0xd8, 0xcb, 0xf7, 0x9c, 0x41, 0xb0, 0xd8, 0x8d, 0x67 },
    /* 1.2, with 1.15 and 1.16 */
    { 0xca, 0x62, 0xdd, 0x05, 0x96, 0x9f, 0x25, 0x30, 0x6a, 0x15,
      0xae, 0xc1, 0x45, 0xb9, 0x23, 0x5f, 0x12, 0xee, 0x22, 0x0d },
};

uint32_t cart_image_skip(const uint8_t head[5], size_t file_len) {
    if (file_len <= CART_LOADM_HEAD + CART_LOADM_TAIL) return 0;
    size_t len = file_len - CART_LOADM_HEAD - CART_LOADM_TAIL;
    if (head[0] || (size_t)(head[1] << 8 | head[2]) != len) return 0;
    for (unsigned i = 0; i < CART_IMGS; i++)
        if (len == cart_images[i].size) return CART_LOADM_HEAD;
    return 0;
}

cart_img_t cart_image_of(const uint8_t h[20], size_t len) {
    for (unsigned i = 0; i < CART_IMGS; i++)
        if (len == cart_images[i].size && !memcmp(h, cart_images[i].sha1, SHA1_DIGEST_LEN))
            return (cart_img_t)i;
    if (len == cart_images[CART_IMG_SDC].size)
        for (unsigned i = 0; i < sizeof k_sdcdos / sizeof k_sdcdos[0]; i++)
            if (!memcmp(h, k_sdcdos[i], SHA1_DIGEST_LEN)) return CART_IMG_SDC;
    return CART_IMGS;
}

/* ---- set-up ------------------------------------------------------------ */

/* The Games Master Cartridge into slot s, its chip as at power-on. */
static void gmc_fit(coco3_t *m, unsigned s) {
    cart_port_t *p = &m->port;
    p->gmc_slot = (int8_t)s;
    p->bank = 0;
    memset(&p->psg, 0, sizeof p->psg);
    sn76489_init(&p->psg, coco3_ticks(m));
    sn76489_set_average(&p->psg, m->pcm.num, m->pcm.den);
    p->psg.attached = true;
}

void cart_init(coco3_t *m) {
    cart_port_t *p = &m->port;
    const coco3_config_t *cfg = &m->cfg;
    memset(p, 0, sizeof *p);
    p->mpi = cfg->cart == CART_MPI;
    p->rsdos_slot = -1;
    p->sdc_slot = -1;
    p->ssc_slot = -1;
    p->rs232_slot = -1;
    p->sym12_slot = -1;
    p->gmc_slot = -1;
    for (unsigned s = 0; s < COCO3_MPI_SLOTS; s++) {
        cart_kind_t k = CART_NONE;
        if (p->mpi) k = cfg->slot[s];
        else if (s == 0) k = cfg->cart;
        if (k == CART_MPI || k >= CART_KINDS) k = CART_NONE;   /* not in a slot */
        if (k == CART_RSDOS || k == CART_SDC) {
            if (p->rsdos_slot >= 0) k = CART_NONE;   /* one controller (cart.h) */
            else p->rsdos_slot = (int8_t)s;
            if (k == CART_SDC) p->sdc_slot = (int8_t)s;
        }
        if (k == CART_SSC) {
            if (p->ssc_slot >= 0) k = CART_NONE;     /* one cartridge (cart.h) */
            else p->ssc_slot = (int8_t)s;
        }
        if (k == CART_RS232) {
            if (p->rs232_slot >= 0) k = CART_NONE;   /* one 6551 (cart.h) */
            else p->rs232_slot = (int8_t)s;
        }
        if (k == CART_SYM12) {
            if (p->sym12_slot >= 0) k = CART_NONE;   /* one set of chips (cart.h) */
            else p->sym12_slot = (int8_t)s;
        }
        if (k == CART_GMC) {
            if (p->gmc_slot >= 0) k = CART_NONE;     /* one chip (cart.h) */
            else gmc_fit(m, s);
        }
        p->slot[s].kind = k;
        if (k == CART_SMARTWATCH) smartwatch_init(&p->slot[s].u.clock);
    }
    if (p->rsdos_slot >= 0) wd_init(&p->dk.fdc);
    sdc_init(&p->sdc);
    if (p->rs232_slot >= 0) acia_init(&p->acia, 0);
    if (p->sym12_slot >= 0) sym12_reset(&p->sym12, 0, m->tpc, m->pcm.num, m->pcm.den);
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

/* Slot s's bookkeeping for an image of len bytes already whole at `at`:
 * an empty slot becomes a ROM, or an Orchestra-90 or the RS-232 pak by
 * its SHA-1; one the configuration fitted stays one, whatever its ROM. */
static void take(coco3_t *m, cart_t *c, uint32_t at, uint32_t room, size_t len) {
    cart_port_t *p = &m->port;
    int8_t s = (int8_t)(c - p->slot);
    c->rom_at = at;
    c->rom_room = room;
    c->rom = true;
    if (c->kind == CART_NONE || c->kind == CART_ROM) {
        uint8_t h[SHA1_DIGEST_LEN];
        sha1(&m->cart[at], len, h);
        /* The Orchestra-90's ROM, Tandy's 26-3143 (CoCo §12.10); the
         * Deluxe RS-232 Program Pak's, 26-2226, if the port has no 6551
         * yet (CoCo §12.11). */
        cart_img_t id = cart_image_of(h, len);
        if (id == CART_IMG_ORCH90) {
            c->kind = CART_ORCH90;
        } else if (id == CART_IMG_RS232 && p->rs232_slot < 0) {
            c->kind = CART_RS232;
            p->rs232_slot = s;
            acia_init(&p->acia, coco3_ticks(m));
        } else {
            c->kind = CART_ROM;
        }
    }
    /* A ROM pak and the Orchestra-90 tie CART to the Q clock (CoCo
     * §12.2; MAME's coco_orch90.cpp); the RS-232 pak's is its 6551's
     * /IRQ (MAME's coco_rs232.cpp); the controller's is neither, and
     * Disk BASIC is started by BASIC's look at $C000. */
    c->autostart = c->kind == CART_ROM || c->kind == CART_ORCH90;
    if (at + room > p->pool_used) p->pool_used = at + room;
}

bool cart_rom_placed(coco3_t *m, unsigned s, uint32_t at, size_t len) {
    uint32_t room = cart_room(len);
    if (s >= COCO3_MPI_SLOTS || !room || at > COCO3_CART_POOL - room) return false;
    if (m->port.gmc_slot == (int)s) return false;   /* its ROM is not the pool's */
    take(m, &m->port.slot[s], at, room, len);
    return true;
}

/* ---- the Games Master Cartridge's ROM (cart.h) ---- */

uint32_t cart_banked_room(size_t len) {
    if (len == 0 || len > COCO3_BANKED_MAX) return 0;
    uint32_t r = COCO3_BANK_ROM;
    while (r < len) r *= 2u;
    return r;
}

void cart_banked_finish(uint8_t *room, size_t len) {
    uint32_t r = cart_banked_room(len);
    if (!r) return;
    if (pow2(len)) {
        for (uint32_t k = (uint32_t)len; k < r; k += (uint32_t)len) memcpy(room + k, room, len);
    } else {
        memset(room + len, 0xFF, r - len);
    }
}

/* Whether slot s may take one: it has the port's, or could. */
static bool gmc_may(const coco3_t *m, unsigned s, size_t len) {
    const cart_port_t *p = &m->port;
    if (s >= COCO3_MPI_SLOTS || !m->cfg.banks || !cart_banked_room(len)) return false;
    if (p->gmc_slot == (int)s) return true;
    return p->gmc_slot < 0 && (p->slot[s].kind == CART_NONE || p->slot[s].kind == CART_ROM);
}

bool cart_banked_placed(coco3_t *m, unsigned s, size_t len) {
    if (!gmc_may(m, s, len)) return false;
    if (m->port.gmc_slot < 0) {
        cart_remove_rom(m, s);   /* a ROM pak's room given back */
        gmc_fit(m, s);
    }
    cart_t *c = &m->port.slot[s];
    c->kind = CART_GMC;
    c->rom = c->autostart = true;
    c->rom_at = 0;
    c->rom_room = cart_banked_room(len);
    m->port.bank = 0;
    return true;
}

const uint8_t *cart_rom_bytes(const coco3_t *m, const cart_t *c) {
    return c->kind == CART_GMC ? m->cfg.banks : &m->cart[c->rom_at];
}

bool cart_load_rom(coco3_t *m, unsigned s, const uint8_t *data, size_t len) {
    cart_port_t *p = &m->port;
    if (cart_banked_len(len) || (p->gmc_slot >= 0 && p->gmc_slot == (int)s)) {
        if (!gmc_may(m, s, len)) return false;
        memcpy(m->cfg.banks, data, len);
        cart_banked_finish(m->cfg.banks, len);
        return cart_banked_placed(m, s, len);
    }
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
    take(m, c, at, room, len);
    return true;
}

bool cart_sdc_bank1(coco3_t *m, uint32_t at) {
    cart_port_t *p = &m->port;
    if (p->sdc_slot < 0 || at > COCO3_CART_POOL - COCO3_DISK_ROM_SIZE) return false;
    p->sdc.bank1_at = at;
    if (at + COCO3_DISK_ROM_SIZE > p->pool_used) p->pool_used = at + COCO3_DISK_ROM_SIZE;
    return true;
}

void cart_remove_rom(coco3_t *m, unsigned s) {
    cart_port_t *p = &m->port;
    if (s >= COCO3_MPI_SLOTS) return;
    cart_t *c = &p->slot[s];
    if (c->rom && c->kind != CART_GMC && c->rom_at + c->rom_room == p->pool_used)
        p->pool_used = c->rom_at;
    if (c->kind == CART_RS232) p->rs232_slot = -1;
    if (c->kind == CART_GMC) p->gmc_slot = -1;
    if (c->kind == CART_ROM || c->kind == CART_ORCH90 || c->kind == CART_RS232 ||
        c->kind == CART_GMC) {
        c->kind = CART_NONE;
        memset(&c->u, 0, sizeof c->u);
    }
    c->rom = false;
    c->autostart = false;
    c->rom_at = c->rom_room = 0;
}

/* The CoCo SDC's Flash where nothing is programmed. */
#define FF8  0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF
#define FF64 FF8, FF8, FF8, FF8, FF8, FF8, FF8, FF8
static const uint8_t k_erased[COCO3_PAGE_SIZE] = { FF64, FF64, FF64, FF64 };

const uint8_t *cart_page(const coco3_t *m, uint16_t a) {
    const cart_t *c = &m->port.slot[m->port.cts];
    if (c->kind == CART_SDC && m->port.sdc.bank) {
        const sdc_t *s = &m->port.sdc;
        uint32_t off = a & 0x3F00u;   /* a bank is 16 KB; Disk BASIC is 8 */
        if (s->bank != 1u || s->bank1_at == SDC_NO_BANK || off >= COCO3_DISK_ROM_SIZE) return k_erased;
        return &m->cart[s->bank1_at + off];
    }
    if (!c->rom) return NULL;
    if (c->kind == CART_GMC) return m->cfg.banks + m->port.bank * COCO3_BANK_ROM + (a & 0x3F00u);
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
    case CART_SDC:
        return sdc_read(m, c, a, bus, now);
    case CART_SMARTWATCH:
        return (a & 0xFFu) >= SMARTWATCH_LOW ? smartwatch_read(&c->u.clock, a, bus) : bus;
    default:
        return bus;
    }
}

static inline const uint8_t *ssc_rom(const coco3_t *m) { return &m->cart[m->port.ssc_rom_at]; }
static inline const uint8_t *ssc_al2(const coco3_t *m) { return &m->cart[m->port.ssc_al2_at]; }

static inline bool acia_at(uint16_t a) { return (uint16_t)(a - ACIA_FIRST) <= ACIA_LAST - ACIA_FIRST; }

uint8_t COCO3_HOT1(cart_io_read)(coco3_t *m, uint16_t a, bool scs, uint8_t bus, uint64_t now) {
    cart_port_t *p = &m->port;
    if (scs) return scs_read(m, &p->slot[p->scs], a, bus, now);
    if (p->mpi && a == MPI_REG) return (uint8_t)(p->cts << 4 | p->scs);
    /* The rest of the page reaches every slot: the Speech/Sound
     * Cartridge's two addresses, the 6551's four and the Symphony 12's
     * four. The Orchestra-90's
     * DACs are written only. */
    if ((a == SSC_RESET || a == SSC_DATA) && cart_ssc_live(p))
        return ssc_read(&p->ssc, ssc_rom(m), ssc_al2(m), a, now);
    if (cart_sym12_at(p, a)) return sym12_read(&p->sym12, a & 3u, now);
    if (cart_piano_at(p, a)) return SYM12_PIANO_IDLE;
    if (acia_at(a) && p->rs232_slot >= 0) {
        uint8_t v = acia_read(&p->acia, a, now);
        coco3_cart_line(m, now);   /* a status read clears IRQ */
        return v;
    }
    return bus;
}

/* The Games Master Cartridge's two registers (cart.h). The chip's sound
 * reaches the bus by itself. Out of line, so that the hot code round it
 * keeps out of the SRAM what few writes reach. */
static void __attribute__((noinline)) gmc_write(coco3_t *m, const cart_t *c, uint16_t a, uint8_t v, uint64_t now) {
    cart_port_t *p = &m->port;
    if (a & 1u) {
        (void)sn76489_write(&p->psg, v, now);
        return;
    }
    if (!c->rom) return;
    uint8_t bank = (uint8_t)(v & (c->rom_room / COCO3_BANK_ROM - 1u));
    if (bank == p->bank) return;
    p->bank = bank;
    if (p->gmc_slot == p->cts) coco3_cart_banked(m);
}

/* $FF7F, seldom written, and out of line for the same reason. True where
 * the sound may have moved. */
static bool __attribute__((noinline)) mpi_write(coco3_t *m, uint8_t v, uint64_t now) {
    cart_port_t *p = &m->port;
    uint8_t cts = (uint8_t)((v >> 4) & 3u);
    p->scs = v & 3u;
    if (cts == p->cts) return false;
    /* With two voices, CTS says which is heard (cart_voice). */
    bool two = p->gmc_slot >= 0 && cart_ssc_live(p);
    if (two) cart_voices_run(m, now);
    p->cts = cts;
    coco3_cart_selected(m);
    return two;
}

bool COCO3_HOT1(cart_io_write)(coco3_t *m, uint16_t a, bool scs, uint8_t v, uint64_t now) {
    cart_port_t *p = &m->port;
    if (scs) {
        cart_t *c = &p->slot[p->scs];
        if (c->kind == CART_RSDOS) rsdos_write(m, c, a, v, now);
        else if (c->kind == CART_SDC) sdc_write(m, c, a, v, now);
        else if (c->kind == CART_GMC) gmc_write(m, c, a, v, now);
        return false;
    }
    if ((a == SSC_RESET || a == SSC_DATA) && cart_ssc_live(p)) {
        ssc_write(&p->ssc, ssc_rom(m), ssc_al2(m), a, v, now);
        return false;   /* its sound reaches the bus by itself */
    }
    if (cart_sym12_at(p, a)) {
        sym12_write(&p->sym12, a & 3u, v, now);
        return false;   /* its sound reaches the pcm by itself */
    }
    if (acia_at(a) && p->rs232_slot >= 0) {
        acia_write(&p->acia, a, v, now);
        coco3_cart_line(m, now);
        return false;
    }
    if (a == ORCH90_LEFT || a == ORCH90_RIGHT) {
        /* Every slot sees the rest of the page (cart.h). */
        bool moved = false;
        for (unsigned s = 0; s < COCO3_MPI_SLOTS; s++) {
            cart_t *c = &p->slot[s];
            if (c->kind != CART_ORCH90) continue;
            uint8_t *dac = a == ORCH90_LEFT ? &c->u.orch.left : &c->u.orch.right;
            moved |= *dac != v;
            *dac = v;
        }
        return moved;
    }
    if (p->mpi && a == MPI_REG) return mpi_write(m, v, now);
    return false;
}

uint32_t COCO3_HOT1(cart_beside)(const coco3_t *m) {
    uint32_t sum = 0;
    for (unsigned s = 0; s < COCO3_MPI_SLOTS; s++) {
        const cart_t *c = &m->port.slot[s];
        if (c->kind == CART_ORCH90) sum += (uint32_t)c->u.orch.left + c->u.orch.right;
    }
    if (!sum) return 0;
    /* (L + R) / 2 over 255 of the full scale: a lone DAC at 255 is half
     * of it. */
    uint32_t level = sum * (COCO3_SOUND_LEVEL_MAX / 2u) / 255u;
    return level > COCO3_SOUND_LEVEL_MAX ? COCO3_SOUND_LEVEL_MAX : level;
}

int32_t COCO3_HOT1(cart_side)(const coco3_t *m) {
    int32_t diff = 0;
    for (unsigned s = 0; s < COCO3_MPI_SLOTS; s++) {
        const cart_t *c = &m->port.slot[s];
        if (c->kind == CART_ORCH90) diff += (int32_t)c->u.orch.left - (int32_t)c->u.orch.right;
    }
    /* Two or more Orchestra-90s in a Multi-Pak are held to one's span,
     * half the full scale, as cart_beside holds their sum to the full
     * scale: pcm.c's ear() has room for no more (its side times its
     * scale under 2^62). */
    if (diff > 255) diff = 255;
    if (diff < -255) diff = -255;
    /* Rounded to the nearest, so that each ear, the mono and this
     * together, stays within a level of its own (pcm.h). */
    int32_t v = diff * (int32_t)(COCO3_SOUND_LEVEL_MAX / 2u);
    return (v + (v < 0 ? -127 : 127)) / 255;
}

/* The jacks' network (cart.h), from Tandy's schematic E (CoCo §12.10,
 * §18): the ladder's output resistance, R of its R-2R, the 10 kOhm
 * networks R9 and R8; C11 and C13 0.1 uF; C12 and C14 0.047 uF; R5 and
 * R4 10 kOhm into the op-amp's inverting input, a virtual ground. C10
 * and C9, and whatever the jack drives, only shape the response below a
 * few hertz, where the pcm's DC blocker works, and are left out. Node
 * analysis gives H(s) = s C11 / (s^2 Rs C11 C12 + s (C11 + C12 + Rs C11 /
 * R5) + 1 / R5): a band-pass with corners near 70 Hz and 770 Hz. */
#define NET_RS   10e3
#define NET_C11  0.1e-6
#define NET_C12  0.047e-6
#define NET_R5   10e3

void cart_net(coco3_t *m) {
    pcm_set_net(&m->pcm, NET_C11, NET_RS * NET_C11 * NET_C12,
                NET_C11 + NET_C12 + NET_RS * NET_C11 / NET_R5, 1.0 / NET_R5);
}

/* ---- RESET, events and lines ------------------------------------------ */

void cart_reset_select(coco3_t *m) {
    cart_port_t *p = &m->port;
    p->cts = p->scs = p->switch_slot;
    p->sdc.bank = 0;   /* the CoCo SDC's switches, all off */
    p->bank = 0;
}

void cart_power_on(coco3_t *m) {
    if (m->port.gmc_slot >= 0) sn76489_init(&m->port.psg, coco3_ticks(m));
}

void cart_voices_run(coco3_t *m, uint64_t now) {
    if (m->port.gmc_slot >= 0) sn76489_run(&m->port.psg, now);
    if (cart_ssc_live(&m->port)) ssc_run(&m->port.ssc, ssc_rom(m), ssc_al2(m), now);
}

void cart_voices_before(coco3_t *m, uint64_t now) {
    if (m->port.gmc_slot >= 0) sn76489_run(&m->port.psg, now);
    if (cart_ssc_live(&m->port)) ssc_run_unless_quiet(&m->port.ssc, ssc_rom(m), ssc_al2(m), now);
}

void cart_voices_rate(coco3_t *m) {
    if (m->port.gmc_slot >= 0) sn76489_set_average(&m->port.psg, m->pcm.num, m->pcm.den);
    if (cart_ssc_live(&m->port))
        ay8912_set_average(&m->port.ssc.ay, m->pcm.num, m->pcm.den * SSC_TICKS_PER_AY);
}

static bool ssc_take(coco3_t *m, uint32_t rom_at, uint32_t al2_at) {
    cart_port_t *p = &m->port;
    if (p->ssc_slot < 0) return false;
    if (rom_at > COCO3_CART_POOL - TMS7000_ROM_SIZE || al2_at > COCO3_CART_POOL - SP0256_ROM_SIZE)
        return false;
    p->ssc_rom_at = rom_at;
    p->ssc_al2_at = al2_at;
    p->ssc_roms = true;
    uint32_t end = (rom_at > al2_at ? rom_at + TMS7000_ROM_SIZE : al2_at + SP0256_ROM_SIZE);
    if (end > p->pool_used) p->pool_used = end;
    return true;
}

bool cart_load_ssc(coco3_t *m, const uint8_t *rom, const uint8_t *al2) {
    cart_port_t *p = &m->port;
    if (p->ssc_slot < 0) return false;
    uint32_t at = p->ssc_roms ? p->ssc_rom_at : p->pool_used;
    if (at > COCO3_CART_POOL - TMS7000_ROM_SIZE - SP0256_ROM_SIZE) return false;
    memcpy(&m->cart[at], rom, TMS7000_ROM_SIZE);
    memcpy(&m->cart[at + TMS7000_ROM_SIZE], al2, SP0256_ROM_SIZE);
    return ssc_take(m, at, at + TMS7000_ROM_SIZE);
}

bool cart_ssc_placed(coco3_t *m, uint32_t rom_at, uint32_t al2_at) {
    return ssc_take(m, rom_at, al2_at);
}

void cart_reset(coco3_t *m) {
    cart_port_t *p = &m->port;
    /* RESET reaches the Speech/Sound Cartridge's chips, all of them, as
     * MAME resets its devices. */
    if (cart_ssc_live(p)) {
        ssc_init(&p->ssc, ssc_rom(m), coco3_ticks(m));
        p->ssc.attached = true;
        ay8912_set_average(&p->ssc.ay, m->pcm.num, m->pcm.den * SSC_TICKS_PER_AY);
    }
    if (p->sym12_slot >= 0)
        sym12_reset(&p->sym12, coco3_ticks(m), m->tpc, m->pcm.num, m->pcm.den);
    for (unsigned s = 0; s < COCO3_MPI_SLOTS; s++) {
        cart_t *c = &p->slot[s];
        /* The SmartWatch keeps its state: the DS1216 does not see RESET. */
        if ((int)s != p->rsdos_slot) c->nmi = c->halt = false;
    }
    if (p->rsdos_slot >= 0) rsdos_reset(m, &p->slot[p->rsdos_slot]);   /* sets the lines */
    else cart_lines(m);
    if (p->sdc_slot >= 0) sdc_reset(m);
    /* RESET reaches the 6551's RES: the hardware reset, its /IRQ high.
     * A CART line not on Q is high, pulled up, whichever slot is CTS,
     * so the 6551's first interrupt is an edge once it reaches CB1. */
    if (p->rs232_slot >= 0) {
        acia_init(&p->acia, coco3_ticks(m));
        p->cart_low = false;
        if (!cart_on_q(p)) m->pia1.b.c1 = true;
    }
}

void COCO3_HOT1(cart_run)(coco3_t *m, uint64_t now) {
    cart_port_t *p = &m->port;
    if (p->rsdos_slot >= 0) rsdos_run(m, &p->slot[p->rsdos_slot], now);
    if (p->rs232_slot >= 0 && p->acia.due <= now) {
        acia_run(&p->acia, now);
        coco3_cart_line(m, now);
    }
}

bool cart_serial_put(coco3_t *m, uint8_t c, uint64_t now) {
    cart_port_t *p = &m->port;
    if (p->rs232_slot < 0) return false;
    return acia_rx_put(&p->acia, c, now);
}

int cart_serial_get(coco3_t *m) {
    cart_port_t *p = &m->port;
    return p->rs232_slot >= 0 ? acia_tx_get(&p->acia) : -1;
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
    if (p->sym12_slot >= 0) sym12_restored(&p->sym12, m->pcm.num, m->pcm.den);
    p->cart_low = cart_line_low(p);   /* PIA1's CB1 is in the state */
    if (p->gmc_slot >= 0) sn76489_restored(&p->psg);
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
