/* cart.h — what plugs into the cartridge port (design.md §6 M7), from
 * pico-coco's cart.h (CoCo §12.8), cut to what M7 needs.
 *
 * The machine sees the port only through this: coco3.c calls the
 * functions here rather than any kind's own. The kinds are an
 * enumeration and their states a union or the port's own fields,
 * dispatched by a switch, with no function pointers: a machine is copied
 * by coco3_copy whole, and an enumeration survives that where a pointer
 * would not. Nothing here allocates.
 *
 * The lines a cartridge sees on the CoCo 3, as the GIME decodes them
 * (XRoar 1.13's tcc1014.c, its S output):
 *   CTS   the cartridge's ROM: banks $3E-$3F, or $3C-$3F with INIT0's MC1
 *         and MC0 set (gime.h). The cartridge sees the CPU's address
 *         with A14 inverted (XRoar's coco3.c), which only a 32 KB image
 *         would show, its first half at $C000 and its second at $8000;
 *         the pool holds 16 KB at most, so the inversion is not made
 *   SCS   $FF50-$FF5F always, and $FF40-$FF4F with INIT0's MC2 set
 * and the lines it drives:
 *   NMI, HALT  onto the CPU
 *   CART       PIA1 CB1 and the GIME's EI0; no kind here drives it yet
 *
 * The kinds:
 *   CART_NONE   empty: its lines read the bus
 *   CART_RSDOS  the RS-DOS controller (rsdos.h): Disk BASIC's ROM, a
 *               WD1793 and a latch on SCS; its CART line is not on Q
 *
 * One slot: pico-coco's Multi-Pak gives it four, and comes with the
 * cartridges that need it, as do a plain ROM's autostart on the Q clock
 * and the other kinds (design.md §6, stage 4). The numbering is
 * pico-coco's, so a kind added later keeps its number.
 *
 * The ROM is in coco3_t.cart, the pool of COCO3_CART_POOL bytes, 16 KB:
 * in a power of two of room, at least a page, repeated through the
 * window as the chip ignores the address lines above it; an image of any
 * other size has the whole pool, followed by $FF (CoCo §12.2).
 */
#ifndef PICO_COCO3_CART_H
#define PICO_COCO3_CART_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "config.h"
#include "rsdos.h"

struct coco3_s;

typedef enum {
    CART_NONE = 0,
    CART_RSDOS = 2,
    CART_KINDS
} cart_kind_t;

typedef struct cart_s {
    cart_kind_t kind;
    bool        rom;         /* an image on CTS, in the pool              */
    bool        nmi, halt;   /* the lines it drives, as it last set them  */
    uint32_t    rom_room;    /* its room in the pool                      */
} cart_t;

typedef struct {
    cart_t   slot;
    rsdos_t  dk;             /* the RS-DOS controller's chips             */
} cart_port_t;

/* Disk BASIC 1.1, the RS-DOS controller's ROM, 8 KB: its SHA-1, as the
 * board looks for it on the card and the host tests in roms/ (pico-coco's
 * romset.c, design.md §6 M7). */
#define COCO3_DISK_ROM_SIZE 0x2000u
extern const uint8_t coco3_disk_rom_sha1[20];

/* The port's cartridge from the configuration (coco3.h), for coco3_init,
 * after the machine is cleared. */
void cart_init(struct coco3_s *m, cart_kind_t kind);

/* A ROM image onto CTS. False if it is empty or larger than the pool. */
bool cart_load_rom(struct coco3_s *m, const uint8_t *data, size_t len);

/* The room an image of len bytes takes in the pool (above), 0 if it is
 * too big for the pool or empty. */
uint32_t cart_room(size_t len);

/* The pool's page for CPU address a in the cartridge's window, or NULL
 * with no ROM, for the page table (coco3.c). */
const uint8_t *cart_page(const struct coco3_s *m, uint16_t a);

/* An access to SCS at tick now; `bus` is what an address nothing drives
 * reads, and a read returns it unless the cartridge answers. */
uint8_t cart_io_read(struct coco3_s *m, uint16_t a, uint8_t bus, uint64_t now);
void    cart_io_write(struct coco3_s *m, uint16_t a, uint8_t v, uint64_t now);

/* Whether the GIME puts address a, in $FF40-$FF5F, on SCS. */
static inline bool cart_scs(uint8_t init0, uint16_t a) {
    unsigned off = a & 0xFFu;
    return off - 0x40u < 0x20u && (off >= 0x50u || (init0 & 0x04u));
}

/* RESET: the cartridge's own. */
void cart_reset(struct coco3_s *m);

/* The tick of the port's next event, UINT64_MAX for none; the run loop
 * stops there and calls cart_run (CoCo §6). */
static inline uint64_t cart_due(const cart_port_t *p) {
    return p->slot.kind == CART_RSDOS ? p->dk.fdc.due : UINT64_MAX;
}

/* The cartridge's events up to tick now, and the lines they move. */
void cart_run(struct coco3_s *m, uint64_t now);

/* The port's NMI and HALT onto the CPU. */
void cart_lines(struct coco3_s *m);

/* The RS-DOS controller's slot, or NULL. */
cart_t       *cart_rsdos(struct coco3_s *m);
const cart_t *cart_rsdos_c(const struct coco3_s *m);

#endif /* PICO_COCO3_CART_H */
