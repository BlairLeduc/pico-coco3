/* cart.h — what plugs into the cartridge port (design.md §6 M7, M13),
 * pico-coco's cart.h (CoCo §12.8) with the CoCo 3's lines.
 *
 * The machine sees the port only through this: coco3.c calls the
 * functions here rather than any kind's own. The kinds are an
 * enumeration and their states a union, dispatched by a switch, with no
 * function pointers: a machine is copied by coco3_copy and written whole
 * into a save state, and an enumeration survives both where a pointer
 * would not. Nothing here allocates.
 *
 * The lines a cartridge sees on the CoCo 3, as the GIME decodes them
 * (XRoar 1.13's tcc1014.c, its S output):
 *   CTS   the cartridge's ROM: banks $3E-$3F, or $3C-$3F with INIT0's MC1
 *         and MC0 set (gime.h). The cartridge sees the CPU's address with
 *         A14 inverted (XRoar's coco3.c), so a 32 KB image shows its
 *         first half at $C000 and its second at $8000; a smaller image
 *         repeats through the window and cannot tell
 *   SCS   $FF50-$FF5F always, and $FF40-$FF4F with INIT0's MC2 set
 *   the rest of the I/O page, $FF60-$FF8F, which a cartridge decodes for
 *         itself: the Multi-Pak's register
 * and the lines it drives:
 *   CART  PIA1 CB1 and the GIME's EI0 (XRoar's coco3.c, cart_firq); a
 *         ROM's is tied to the Q clock (CoCo §12.2), an edge every cycle
 *   NMI, HALT  onto the CPU
 *
 * The port is four slots. Without a Multi-Pak only slot 0 is used, and
 * CTS and SCS both reach it. With one (Tandy's 26-3024, as XRoar's
 * mpi.c has it, CoCo §12.8):
 *   $FF7F write   bits 5-4 the CTS slot, bits 1-0 the SCS slot; the
 *                 front switch no longer counts
 *   $FF7F read    the register as written, the other bits clear
 *   CTS           to the CTS slot only;  SCS to the SCS slot only
 *   the rest of the I/O page  to every slot
 *   CART          from the CTS slot only;  NMI and HALT from any slot
 *   RESET         to every slot; both fields set to the switch's slot
 *
 * The kinds a slot holds, numbered as pico-coco's, so that M14's keep
 * theirs:
 *   CART_NONE        empty: its lines read the bus
 *   CART_ROM         a ROM on CTS, which autostarts
 *   CART_RSDOS       the RS-DOS controller (rsdos.h): Disk BASIC's ROM, a
 *                    WD1793 and a latch on SCS; its CART line is not on
 *                    Q. One in the port at most: its chips are the
 *                    port's, `dk`, and a second is fitted empty
 *   CART_SMARTWATCH  a DS1216 on SCS at $FF58-$FF5F (smartwatch.h,
 *                    CoCo §12.7)
 * CART_MPI is a Multi-Pak, and only ever the port's.
 *
 * The slots' ROMs are in coco3_t.cart, the pool of COCO3_CART_POOL bytes
 * (config.h): each in a power of two of room, at least a page, repeated
 * through the window as the chip ignores the address lines above it; an
 * image of any other size has the whole window, followed by $FF (CoCo
 * §12.2).
 */
#ifndef PICO_COCO3_CART_H
#define PICO_COCO3_CART_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "config.h"
#include "rsdos.h"
#include "smartwatch.h"

struct coco3_s;

typedef enum {
    CART_NONE,
    CART_ROM,
    CART_RSDOS,
    CART_SMARTWATCH,
    CART_MPI,
    CART_KINDS
} cart_kind_t;

typedef struct cart_s {
    cart_kind_t kind;        /* never CART_MPI                            */
    bool        rom;         /* an image on CTS, at rom_at in the pool    */
    bool        autostart;   /* its CART line on the Q clock (CoCo §12.2) */
    bool        nmi, halt;   /* the lines it drives, as it last set them  */
    uint32_t    rom_at;      /* its room in the pool: where, and how much */
    uint32_t    rom_room;
    union {
        smartwatch_t clock;  /* CART_SMARTWATCH                           */
    } u;
} cart_t;

typedef struct {
    bool     mpi;            /* a Multi-Pak: four slots, else slot 0      */
    uint8_t  cts, scs;       /* the slots selected, 0 to 3                */
    uint8_t  switch_slot;    /* the front switch, 0 to 3                  */
    int8_t   rsdos_slot;     /* the RS-DOS controller's, or -1            */
    uint32_t pool_used;      /* of coco3_t.cart                           */
    cart_t   slot[COCO3_MPI_SLOTS];
    rsdos_t  dk;             /* the RS-DOS controller's chips             */
} cart_port_t;

/* Disk BASIC 1.1, the RS-DOS controller's ROM, 8 KB: its SHA-1, as the
 * board looks for it on the card and the host tests in roms/ (pico-coco's
 * romset.c, design.md §6 M7). */
#define COCO3_DISK_ROM_SIZE 0x2000u
extern const uint8_t coco3_disk_rom_sha1[20];

/* The port's cartridges from the configuration (coco3.h), for coco3_init
 * and coco3_set_port: the slots' states cleared, the pool left. */
void cart_init(struct coco3_s *m);

/* A ROM image into slot `s` (0 without a Multi-Pak): an empty slot
 * becomes a CART_ROM, which autostarts; the RS-DOS controller's does
 * not. False if it does not fit the pool or the window. */
bool cart_load_rom(struct coco3_s *m, unsigned s, const uint8_t *data, size_t len);

/* The room an image of len bytes takes in the pool (above), 0 if it is
 * too big for the window or empty. */
uint32_t cart_room(size_t len);

/* An image of len bytes at the start of its room made whole there: $FF
 * after it, or itself repeated to fill a power-of-two room. */
void cart_pool_finish(uint8_t *room, size_t len);

/* Slot s's ROM taken as the len bytes already at `at` in the pool, which
 * cart_pool_finish made whole: an empty slot becomes a CART_ROM. False
 * if the room is outside the pool. */
bool cart_rom_placed(struct coco3_s *m, unsigned s, uint32_t at, size_t len);

/* Slot s's ROM taken out; a CART_ROM leaves it empty. */
void cart_remove_rom(struct coco3_s *m, unsigned s);

/* The pool's page for CPU address a in the cartridge's window, from the
 * CTS slot's ROM, or NULL with none, for the page table (coco3.c). */
const uint8_t *cart_page(const struct coco3_s *m, uint16_t a);

/* Whether the GIME puts address a, in $FF40-$FF5F, on SCS. */
static inline bool cart_scs(uint8_t init0, uint16_t a) {
    unsigned off = a & 0xFFu;
    return off - 0x40u < 0x20u && (off >= 0x50u || (init0 & 0x04u));
}

/* An access to SCS, or to the rest of the I/O page from $FF60 to $FF8F,
 * at tick now; `bus` is what an address nothing drives reads, and a
 * read returns it unless a cartridge answers. `scs` is cart_scs's
 * answer for the address. */
uint8_t cart_io_read(struct coco3_s *m, uint16_t a, bool scs, uint8_t bus, uint64_t now);
void    cart_io_write(struct coco3_s *m, uint16_t a, bool scs, uint8_t v, uint64_t now);

/* RESET's first part, before the page table is built again: the
 * Multi-Pak's slots back to its switch. */
void cart_reset_select(struct coco3_s *m);

/* RESET's second part: each cartridge's own. */
void cart_reset(struct coco3_s *m);

/* The tick of the port's next event, UINT64_MAX for none; the run loop
 * stops there and calls cart_run (CoCo §6). */
static inline uint64_t cart_due(const cart_port_t *p) {
    return p->rsdos_slot >= 0 ? p->dk.fdc.due : UINT64_MAX;
}

/* The cartridges' events up to tick now, and the lines they move. */
void cart_run(struct coco3_s *m, uint64_t now);

/* The port's NMI and HALT onto the CPU: any slot's. */
void cart_lines(struct coco3_s *m);

/* The lines worked out again from the cartridges' state, after a state
 * is restored (coco3_restored). */
void cart_restored(struct coco3_s *m);

/* Whether the CTS slot's CART line is tied to the Q clock. */
static inline bool cart_on_q(const cart_port_t *p) {
    const cart_t *c = &p->slot[p->cts];
    return c->rom && c->autostart;
}

/* The RS-DOS controller's slot, or NULL. */
cart_t       *cart_rsdos(struct coco3_s *m);
const cart_t *cart_rsdos_c(const struct coco3_s *m);

/* The first SmartWatch's slot, or NULL. */
cart_t       *cart_smartwatch(struct coco3_s *m);

/* The host's time to every SmartWatch fitted, given by the port before
 * each field (smartwatch_set_host). */
void cart_clock_host(struct coco3_s *m, uint32_t seconds_since_2000);

/* Called by the port when the CTS slot changes: the page table and the
 * CART line again (coco3.c). */
void coco3_cart_selected(struct coco3_s *m);

#endif /* PICO_COCO3_CART_H */
