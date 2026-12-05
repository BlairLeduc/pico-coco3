/* gime.h — the GIME's registers and its address decode (design.md §2.2,
 * §6 M2).
 *
 * The TCC1014, held to XRoar 1.13's tcc1014.c by the trace diff (D2, D8;
 * XRoar is a tool, never source). This file is the part of the chip the
 * CPU's map depends on: INIT0 and INIT1, the MMU's sixteen bank
 * registers and the SAM-compatible bits at $FFC0-$FFDF, with the other
 * registers kept as written for the milestones that use them (the
 * interrupts and the timer, M3; the video, M4). The lines and the field
 * are coco3.c's, since they are the machine's time.
 *
 * Every field is plain data, so the machine copies and saves whole.
 */
#ifndef PICO_COCO3_GIME_H
#define PICO_COCO3_GIME_H

#include <stdbool.h>
#include <stdint.h>

/* INIT0, $FF90. */
#define GIME_INIT0_COCO   0x80u   /* CoCo 1/2 compatible                     */
#define GIME_INIT0_MMUEN  0x40u   /* the MMU on                              */
#define GIME_INIT0_IEN    0x20u   /* the GIME's IRQ on (M3)                  */
#define GIME_INIT0_FEN    0x10u   /* the GIME's FIRQ on (M3)                 */
#define GIME_INIT0_MC3    0x08u   /* $FE00-$FEFF constant, from bank $3F     */
#define GIME_INIT0_MC2    0x04u   /* $FF40-$FF4F to the cartridge            */
#define GIME_INIT0_MC1    0x02u   /* the ROM map, with MC0                   */
#define GIME_INIT0_MC0    0x01u

/* INIT1, $FF91. */
#define GIME_INIT1_TINS   0x20u   /* the timer from the 3.58 MHz clock (M3)  */
#define GIME_INIT1_TR     0x01u   /* task two                                */

/* The SAM-compatible register, $FFC0-$FFDF: bit n set by a write to
 * $FFC0 + 2n + 1 and cleared by one to $FFC0 + 2n. V is bits 0-2, F
 * bits 3-9, R1 bit 12 and TY bit 15; the others do nothing on the GIME
 * (XRoar's update_from_sam_register). */
#define GIME_SAM_R1       0x1000u
#define GIME_SAM_TY       0x8000u

/* What answers a CPU address below $FF00 (gime_decode). */
#define GIME_SEL_RAM      0u
#define GIME_SEL_ROM      1u      /* the internal ROM, at A & $7FFF          */
#define GIME_SEL_CART     2u      /* the cartridge's ROM, CTS                */

typedef struct {
    uint8_t  reg[16];       /* $FF90-$FF9F as last written               */
    uint8_t  mmu[16];       /* $FFA0-$FFAF, six bits each                */
    uint8_t  palette[16];   /* $FFB0-$FFBF, six bits each (M4)           */
    uint16_t sam;           /* $FFC0-$FFDF                               */
} gime_t;

/* The RESET line: every register written zero (XRoar's tcc1014_reset). */
void gime_reset(gime_t *g);

static inline bool gime_mmu_on(const gime_t *g) { return (g->reg[0] & GIME_INIT0_MMUEN) != 0; }
static inline bool gime_coco(const gime_t *g) { return (g->reg[0] & GIME_INIT0_COCO) != 0; }
static inline bool gime_ty(const gime_t *g) { return (g->sam & GIME_SAM_TY) != 0; }
static inline bool gime_fast(const gime_t *g) { return (g->sam & GIME_SAM_R1) != 0; }

/* What answers a CPU address below $FF00, and in which 8 KB bank of 64:
 * through the task's register with the MMU on, else the top 64 KB's,
 * $38-$3F. In banks $3C-$3F with TY clear the ROM answers as MC1 and
 * MC0 choose, the internal 16 KB and the cartridge's 16 KB (MC1 clear),
 * or all 32 KB from one; elsewhere RAM. With MC3 set, $FE00-$FEFF is RAM
 * in bank $3F whatever the task and the ROM bits (XRoar's
 * tcc1014_mem_cycle, which raises RAS there). */
unsigned gime_select(const gime_t *g, uint16_t a, unsigned *bank);

/* A write to $FF90-$FFDF. Returns true when the CPU's map may have
 * changed (INIT0, INIT1, a bank register, TY), so the page table is
 * rebuilt. */
bool gime_write(gime_t *g, uint16_t a, uint8_t v);

/* Whether a read of `a` in $FF90-$FFDF is answered, and with which low
 * bits; `bus` is what the data bus held, whose top two bits the GIME
 * does not drive (XRoar's *CPUD). Only $FF92, $FF93 (M3), the bank
 * registers and the palette are readable. */
uint8_t gime_read(const gime_t *g, uint16_t a, uint8_t bus);

/* The vertical-border point of a line, in ticks from its HS fall: the
 * moment FS changes, by the mode as the line begins (XRoar's tHS_VB for
 * the 1986 GIME). */
unsigned gime_vb_ticks(const gime_t *g);

#endif /* PICO_COCO3_GIME_H */
