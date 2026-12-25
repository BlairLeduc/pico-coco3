/* cart.h — what plugs into the cartridge port (design.md §6 M7, M13, M14, M22),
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
 *         ROM's is tied to the Q clock (CoCo §12.2), an edge every cycle;
 *         the RS-232 pak's is its 6551's /IRQ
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
 * The kinds a slot holds, numbered as pico-coco's:
 *   CART_NONE        empty: its lines read the bus
 *   CART_ROM         a ROM on CTS, which autostarts
 *   CART_RSDOS       the RS-DOS controller (rsdos.h): Disk BASIC's ROM, a
 *                    WD1793 and a latch on SCS; its CART line is not on
 *                    Q. One in the port at most: its chips are the
 *                    port's, `dk`, and a second is fitted empty
 *   CART_SMARTWATCH  a DS1216 on SCS at $FF58-$FF5F (smartwatch.h,
 *                    CoCo §12.7)
 *   CART_ORCH90      the Orchestra-90 CC (CoCo §12.10): its ROM on CTS,
 *                    which autostarts, and two 8-bit DACs written at
 *                    $FF7A (left) and $FF7B (right), outside SCS, whose
 *                    sound is beside the multiplexer, as XRoar's orch90.c
 *                    has it. A ROM whose SHA-1 is the cartridge's makes
 *                    its slot one; the configuration may fit one too, for
 *                    the tests, which have no Tandy ROM
 *   CART_SSC         the Speech/Sound Cartridge (ssc.h, CoCo §12.9): a
 *                    TMS7040, an AY and an SP0256 on $FF7D and $FF7E,
 *                    outside SCS. One in the port at most, as RS-DOS: its
 *                    state is the port's, `ssc`, its two ROMs in the pool,
 *                    and without them it is fitted silent
 *   CART_RS232       the Deluxe RS-232 Program Pak (acia6551.h, CoCo
 *                    §12.11): a 6551 at $FF68-$FF6B, outside SCS, whose
 *                    /IRQ is its CART line, and its ROM on CTS, which
 *                    does not autostart. One in the port at most: its
 *                    chip is the port's, `acia`. A ROM whose SHA-1 is the
 *                    pak's makes its slot one; the configuration may fit
 *                    one without
 *   CART_SDC         the CoCo SDC (sdc.h, design.md §6 M16): the RS-DOS
 *                    controller's chips, `dk`, and its own registers on
 *                    SCS at $FF40-$FF4F, with SDC-DOS on CTS, in banks,
 *                    and as the controller's not on Q. It or the RS-DOS
 *                    controller, one in the port at most
 *   CART_SYM12       Speech Systems' Symphony 12 (sym12.h, design.md §6
 *                    M21): four AYs behind a PIA at $FF60-$FF63, outside
 *                    SCS, no ROM and no interrupt, whose sound is beside
 *                    the multiplexer as the Orchestra-90's is. One in the
 *                    port at most: its chips are the port's, `sym12`
 *   CART_GMC         John Linville's Games Master Cartridge (design.md §6
 *                    M22): a ROM of 16 KB banks on CTS, which autostarts,
 *                    and on SCS, decoded by A0 alone as XRoar's gmc.c
 *                    has it, two registers written only: even, $FF40, the
 *                    bank, 0 after RESET; odd, $FF41, an SN76489AN
 *                    (sn76489.h), whose sound is the multiplexer's
 *                    cartridge input. The banks are Tandy's of RoboCop
 *                    and Predator, which run in it. Any image over 32 KB
 *                    is one, and a smaller where its slot says so. One in
 *                    the port at most: its chip is the port's, `psg`, and
 *                    its ROM has the one room there is, cfg.banks
 * CART_MPI is a Multi-Pak, and only ever the port's. The kinds after it
 * were added after pico-coco's save states had numbered the first five.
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

#include "acia6551.h"
#include "config.h"
#include "rsdos.h"
#include "sdc.h"
#include "smartwatch.h"
#include "sn76489.h"
#include "ssc.h"
#include "sym12.h"

struct coco3_s;

typedef enum {
    CART_NONE,
    CART_ROM,
    CART_RSDOS,
    CART_SMARTWATCH,
    CART_MPI,
    CART_ORCH90,
    CART_SSC,
    CART_RS232,
    CART_SDC,
    CART_SYM12,
    CART_GMC,
    CART_KINDS
} cart_kind_t;

typedef struct cart_s {
    cart_kind_t kind;        /* never CART_MPI                            */
    bool        rom;         /* an image on CTS, at rom_at in the pool, or
                              * in cfg.banks for CART_GMC                 */
    bool        autostart;   /* its CART line on the Q clock (CoCo §12.2) */
    bool        nmi, halt;   /* the lines it drives, as it last set them  */
    uint32_t    rom_at;      /* its room in the pool: where, and how much */
    uint32_t    rom_room;
    union {
        smartwatch_t clock;  /* CART_SMARTWATCH                           */
        struct {             /* CART_ORCH90: the DACs as last written     */
            uint8_t left, right;
        } orch;
    } u;
} cart_t;

typedef struct {
    bool     mpi;            /* a Multi-Pak: four slots, else slot 0      */
    uint8_t  cts, scs;       /* the slots selected, 0 to 3                */
    uint8_t  switch_slot;    /* the front switch, 0 to 3                  */
    int8_t   rsdos_slot;     /* the RS-DOS controller's or CoCo SDC's, or -1 */
    int8_t   sdc_slot;       /* the CoCo SDC's, or -1                     */
    uint32_t pool_used;      /* of coco3_t.cart                           */
    cart_t   slot[COCO3_MPI_SLOTS];
    rsdos_t  dk;             /* the RS-DOS controller's chips             */
    sdc_t    sdc;            /* the CoCo SDC's own                        */
    int8_t   ssc_slot;       /* the Speech/Sound Cartridge's, or -1       */
    bool     ssc_roms;       /* its two ROMs are in the pool              */
    uint32_t ssc_rom_at;     /* the TMS7040's 4 KB, in the pool           */
    uint32_t ssc_al2_at;     /* the SP0256-AL2's 2 KB                     */
    ssc_t    ssc;
    int8_t   rs232_slot;     /* the Deluxe RS-232 Program Pak's, or -1    */
    bool     cart_low;       /* the CART line from the CTS slot's 6551    */
    acia_t   acia;
    int8_t   sym12_slot;     /* the Symphony 12's, or -1                  */
    sym12_t  sym12;
    int8_t   gmc_slot;       /* the Games Master Cartridge's, or -1       */
    uint8_t  bank;           /* the bank it shows, within its ROM         */
    sn76489_t psg;
} cart_port_t;

/* The cartridges' ROMs the port knows by SHA-1, as the board looks for
 * them in /coco/roms/ and the host tests in roms/ (pico-coco's romset.c;
 * roms/README.md): Disk BASIC 1.1 (design.md §6 M7), and M14's. */
typedef enum {
    CART_IMG_DISK,           /* disk11.rom, the RS-DOS controller's       */
    CART_IMG_ORCH90,         /* orch90.rom, the Orchestra-90's            */
    CART_IMG_RS232,          /* rs232.rom, the Deluxe RS-232 Program Pak's */
    CART_IMG_SSC_PIC,        /* pic-7040-510.bin, the SSC's TMS7040       */
    CART_IMG_SSC_AL2,        /* sp0256-al2.bin, its SP0256-AL2            */
    CART_IMG_SDC,            /* sdc-dos.rom, the CoCo SDC's, any version  */
    CART_IMGS
} cart_img_t;

typedef struct {
    const char *file;        /* its usual name, for the menu and the log  */
    uint32_t    size;
    uint8_t     sha1[20];
} cart_img_info_t;

extern const cart_img_info_t cart_images[CART_IMGS];

/* A file that is an image as LOADM has it, as some of SDC-DOS's releases
 * are given out: five bytes first, a zero, its length and its address,
 * and five after. Returns the bytes before the image, from the file's
 * first five and its length: 0 for an image alone. */
#define CART_LOADM_HEAD 5u
#define CART_LOADM_TAIL 5u
uint32_t cart_image_skip(const uint8_t head[5], size_t file_len);

/* The image of len bytes whose SHA-1 is h, or CART_IMGS. SDC-DOS has been
 * released often, and each release is CART_IMG_SDC: cart_images has the
 * last one's SHA-1. */
cart_img_t cart_image_of(const uint8_t h[20], size_t len);

#define COCO3_DISK_ROM_SIZE 0x2000u
#define coco3_disk_rom_sha1 (cart_images[CART_IMG_DISK].sha1)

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

/* Disk BASIC's 8 KB, already whole at `at` in the pool, as the CoCo SDC's
 * bank 1. False without one, or outside the pool. */
bool cart_sdc_bank1(struct coco3_s *m, uint32_t at);

/* Slot s's ROM taken out; a CART_ROM leaves it empty. */
void cart_remove_rom(struct coco3_s *m, unsigned s);

/* The room an image of len bytes takes in cfg.banks: a power of two of
 * whole banks; 0 if it is empty or too big. And one at its start made
 * whole there, as cart_pool_finish does. */
uint32_t cart_banked_room(size_t len);
void     cart_banked_finish(uint8_t *room, size_t len);

/* Whether an image of len bytes can only be a banked one: more than the
 * window shows. */
static inline bool cart_banked_len(size_t len) { return len > COCO3_CART_SIZE; }

/* Slot s's ROM taken as the len bytes already whole in cfg.banks: an
 * empty slot becomes a CART_GMC. False without cfg.banks, or if the port
 * has one in another slot, or this slot has another kind. cart_load_rom
 * does as much for an image from elsewhere. */
bool cart_banked_placed(struct coco3_s *m, unsigned s, size_t len);

/* The bytes of slot c's image: in the pool, or cfg.banks. */
const uint8_t *cart_rom_bytes(const struct coco3_s *m, const cart_t *c);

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
 * answer for the address. A write returns true if it moved the port's
 * sound (cart_beside). */
uint8_t cart_io_read(struct coco3_s *m, uint16_t a, bool scs, uint8_t bus, uint64_t now);
bool    cart_io_write(struct coco3_s *m, uint16_t a, bool scs, uint8_t v, uint64_t now);

/* The level the port's cartridges add to the sound bus beside the
 * multiplexer, to COCO3_SOUND_LEVEL_MAX (config.h): an Orchestra-90's two
 * DACs, mixed to one channel, each at full scale reaching half of it
 * (CoCo §12.10). */
uint32_t cart_beside(const struct coco3_s *m);

/* Their stereo, as the pcm's side channel takes it (pcm.h): half the
 * difference of the left and right DACs, in the same units, so that the
 * left ear hears the bus and the left DAC at full scale, the right the
 * bus and the right; 0 without an Orchestra-90. */
int32_t cart_side(const struct coco3_s *m);

/* The Symphony 12's two jacks beside those: its mono, half the sum of its
 * sides, each side at full scale reaching COCO3_SOUND_LEVEL_MAX, and half
 * their difference (sym12.h); 0 without one. The scale is an estimate
 * (design.md §7). */
static inline uint32_t cart_sym12_side(uint32_t v) {
    return v * COCO3_SOUND_LEVEL_MAX / SYM12_SIDE_MAX;
}
static inline uint32_t cart_sym12_mono(const cart_port_t *p) {
    if (p->sym12_slot < 0) return 0;
    return (cart_sym12_side(p->sym12.left) + cart_sym12_side(p->sym12.right)) / 2u;
}
static inline int32_t cart_sym12_stereo(const cart_port_t *p) {
    if (p->sym12_slot < 0) return 0;
    return ((int32_t)cart_sym12_side(p->sym12.left) - (int32_t)cart_sym12_side(p->sym12.right)) / 2;
}

/* An Orchestra-90's jacks' network (CoCo §12.10), from Tandy's schematic
 * E: each ladder, 10 kOhm seen from its output, through C11 (C13) into a
 * node held by C12 (C14) to ground and R5 (R4) to the summing op-amp's
 * virtual ground, the jack beyond it. Given to the pcm (pcm_set_net). */
void cart_net(struct coco3_s *m);

/* The machine powered on: the Games Master Cartridge's chip, which RESET
 * does not reach. Before RESET, with the ticks at 0. */
void cart_power_on(struct coco3_s *m);

/* RESET's first part, before the page table is built again: the
 * Multi-Pak's slots back to its switch, and the banks to their first. */
void cart_reset_select(struct coco3_s *m);

/* RESET's second part: each cartridge's own. */
void cart_reset(struct coco3_s *m);

/* The tick of the port's next event, UINT64_MAX for none; the run loop
 * stops there and calls cart_run (CoCo §6). */
static inline uint64_t cart_due(const cart_port_t *p) {
    uint64_t d = p->rsdos_slot >= 0 ? p->dk.fdc.due : UINT64_MAX;
    if (p->rs232_slot >= 0 && p->acia.due < d) d = p->acia.due;
    return d;
}

/* The cartridges' events up to tick now, and the lines they move. */
void cart_run(struct coco3_s *m, uint64_t now);

/* The Speech/Sound Cartridge's two ROMs into the pool, after the slots'
 * (cart.h): the TMS7040's 4 KB and the SP0256-AL2's 2 KB. False if the
 * port has none or the pool has no room. cart_ssc_placed takes them
 * where they already lie. */
bool cart_load_ssc(struct coco3_s *m, const uint8_t *rom, const uint8_t *al2);
bool cart_ssc_placed(struct coco3_s *m, uint32_t rom_at, uint32_t al2_at);

/* The Speech/Sound Cartridge, if one is fitted with its ROMs: its state,
 * and the cartridge brought up to tick `now` (ssc_run). */
static inline bool cart_ssc_live(const cart_port_t *p) {
    return p->ssc_slot >= 0 && p->ssc_roms;
}

/* The multiplexer's cartridge input: the Speech/Sound Cartridge, or the
 * Games Master Cartridge's chip. In a port with both the one heard is the
 * Games Master Cartridge while it has CTS, and the other otherwise, a
 * simplification: a Multi-Pak has one sound line for its slots, and no
 * program is known to use both. */
static inline bool cart_voiced(const cart_port_t *p) {
    return p->gmc_slot >= 0 || cart_ssc_live(p);
}
static inline uint32_t cart_voice(const cart_port_t *p) {
    if (p->gmc_slot >= 0 && (p->gmc_slot == p->cts || !cart_ssc_live(p))) return p->psg.level;
    return p->ssc.level;
}
_Static_assert(PSG_LEVEL_MAX == SSC_LEVEL_MAX, "one scale for both");
/* Both brought up to tick `now`; and before something else moves or reads
 * the sound bus, the Speech/Sound Cartridge left behind while it is quiet
 * (ssc_run_unless_quiet). */
void cart_voices_run(struct coco3_s *m, uint64_t now);
void cart_voices_before(struct coco3_s *m, uint64_t now);
/* Tones and samples matched to the pcm's rate, once it is known. */
void cart_voices_rate(struct coco3_s *m);

/* The Symphony 12, if one is fitted, brought up to tick `now`, before
 * anything else moves the sound (sym12_run). */
static inline void cart_sym12_run(cart_port_t *p, uint64_t now) {
    if (p->sym12_slot >= 0) sym12_run(&p->sym12, now);
}
static inline bool cart_sym12_at(const cart_port_t *p, uint16_t a) {
    return p->sym12_slot >= 0 && (uint16_t)(a - SYM12_FIRST) <= SYM12_LAST - SYM12_FIRST;
}
/* Its piano keyboard's, which is not fitted (sym12.h). */
static inline bool cart_piano_at(const cart_port_t *p, uint16_t a) {
    return p->sym12_slot >= 0 &&
           (uint16_t)(a - SYM12_PIANO_FIRST) <= SYM12_PIANO_LAST - SYM12_PIANO_FIRST;
}

/* The CART line a 6551 drives, low while its IRQ is: the CTS slot's
 * alone reaches PIA1 CB1 and the GIME's EI0 (above). */
static inline bool cart_line_low(const cart_port_t *p) {
    return p->rs232_slot >= 0 && p->rs232_slot == p->cts && acia_irq(&p->acia);
}

/* The Deluxe RS-232 Program Pak's line, for the port: a character from
 * it at tick now (false if the ring is full), the next sent (-1 for
 * none), and the pak's 6551, NULL without one. */
bool cart_serial_put(struct coco3_s *m, uint8_t c, uint64_t now);
int  cart_serial_get(struct coco3_s *m);
static inline const acia_t *cart_acia(const cart_port_t *p) {
    return p->rs232_slot >= 0 ? &p->acia : NULL;
}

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

/* The RS-DOS controller's slot, or the CoCo SDC's, or NULL. */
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

/* Called by the port when the CTS slot shows another bank: the pages of
 * the cartridge's window again, and nothing else (coco3.c). */
void coco3_cart_banked(struct coco3_s *m);

/* Called by the port when a cartridge's CART line may have moved: PIA1
 * CB1 and the GIME's EI0 to cart_line_low's level, at tick now
 * (coco3.c). */
void coco3_cart_line(struct coco3_s *m, uint64_t now);

#endif /* PICO_COCO3_CART_H */
