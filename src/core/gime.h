/* gime.h — the GIME's registers and its address decode (design.md §2.2,
 * §6 M2).
 *
 * The TCC1014, held to XRoar 1.13's tcc1014.c by the trace diff (D2, D8;
 * XRoar is a tool, never source). This file is the part of the chip the
 * CPU's map depends on: INIT0 and INIT1, the MMU's sixteen bank
 * registers and the SAM-compatible bits at $FFC0-$FFDF; the interrupts'
 * enables, their latched state and its acknowledgement at $FF92 and
 * $FF93 (M3); and the mode as it moves the line's timing points. The
 * other registers are kept as written for the video (M4). The lines, the
 * field and the timer are coco3.c's, since they are the machine's time.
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
#define GIME_INIT0_IEN    0x20u   /* the GIME's IRQ on                       */
#define GIME_INIT0_FEN    0x10u   /* the GIME's FIRQ on                      */
#define GIME_INIT0_MC3    0x08u   /* $FE00-$FEFF constant, from bank $3F     */
#define GIME_INIT0_MC2    0x04u   /* $FF40-$FF4F to the cartridge            */
#define GIME_INIT0_MC1    0x02u   /* the ROM map, with MC0                   */
#define GIME_INIT0_MC0    0x01u

/* INIT1, $FF91. */
#define GIME_INIT1_TINS   0x20u   /* the timer from the 3.58 MHz clock       */
#define GIME_INIT1_TR     0x01u   /* task two                                */

/* The SAM-compatible register, $FFC0-$FFDF: bit n set by a write to
 * $FFC0 + 2n + 1 and cleared by one to $FFC0 + 2n. V is bits 0-2, F
 * bits 3-9, R1 bit 12 and TY bit 15; the others do nothing on the GIME
 * (XRoar's update_from_sam_register). */
#define GIME_SAM_R1       0x1000u
#define GIME_SAM_TY       0x8000u

/* The interrupt sources, as bits of IRQENR ($FF92), FIRQENR ($FF93) and
 * of what a read of either returns. EI2 is the serial input, EI1 the
 * keyboard (a row of PIA0 port A low), EI0 the cartridge's CART line. */
#define GIME_INT_TMR      0x20u
#define GIME_INT_HBORD    0x10u
#define GIME_INT_VBORD    0x08u
#define GIME_INT_EI2      0x04u
#define GIME_INT_EI1      0x02u
#define GIME_INT_EI0      0x01u

/* What a write to $FF90-$FFDF moved (gime_write). */
#define GIME_W_MAP        0x01u   /* the CPU's map: rebuild the page table   */
#define GIME_W_TIMER      0x02u   /* the timer starts again (INIT1's TINS
                                   * changed, or $FF94 written)              */
#define GIME_W_BORDER     0x04u   /* the top border's length is taken again
                                   * from the mode (XRoar's
                                   * update_from_gime_registers)             */
#define GIME_W_IRQ        0x08u   /* the IRQ or FIRQ output may have moved   */

/* What answers a CPU address below $FF00 (gime_decode). */
#define GIME_SEL_RAM      0u
#define GIME_SEL_ROM      1u      /* the internal ROM, at A & $7FFF          */
#define GIME_SEL_CART     2u      /* the cartridge's ROM, CTS                */

typedef struct {
    uint8_t  reg[16];       /* $FF90-$FF9F as last written               */
    uint8_t  mmu[16];       /* $FFA0-$FFAF, six bits each                */
    uint8_t  palette[16];   /* $FFB0-$FFBF, six bits each (M4)           */
    uint16_t sam;           /* $FFC0-$FFDF                               */

    /* The interrupts: each source's request, latched as it happens where
     * IRQENR or FIRQENR enables it, until a read of that register (XRoar's
     * irq_state and firq_state). The outputs are these where INIT0's IEN
     * and FEN allow. */
    uint8_t  irq, firq;
    /* What IRQENR and FIRQENR take as asserted when a write enables a
     * source: the EI lines' levels as the GIME last sampled them, VBORD
     * from the end of the picture to the next one's first line, HBORD,
     * outside a line's active area, only while such a write is made
     * (design.md §7), and whether the timer's count is zero. */
    uint8_t  il;
    bool     tmr_zero;

    /* The GIME snoops PIA1's port B at $FF22, where $FF23's bit 2 last
     * written was set (the VDG modes' bits, M4). */
    bool     pb_ddr;
    uint8_t  pb;

    /* The part: the 1987 GIME, not the 1986 (design.md §7). They differ in
     * where a line's points are, HS's length, the timer's offset, and
     * what a palette write shows. */
    bool     y1987;
} gime_t;

/* The RESET line: every register written zero, the palette and the
 * SAM's too, and with them the interrupts' requests (XRoar's
 * tcc1014_reset). The bank registers keep what they had. */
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

/* A write to $FF90-$FFDF; returns what it moved, GIME_W_*. A write to
 * IRQENR or FIRQENR drops the requests it disables, and latches at once
 * any source it newly enables that is asserted now (XRoar's
 * tcc1014_write_register). */
unsigned gime_write(gime_t *g, uint16_t a, uint8_t v);

/* A write to PIA1 at `a`, which the GIME snoops at $FF22 and $FF23 only,
 * not their mirrors. Returns GIME_W_BORDER where it moved the mode. */
unsigned gime_snoop(gime_t *g, uint16_t a, uint8_t v);

/* A read of `a` in $FF90-$FFDF: the value, where `bus` is what the data
 * bus held, whose top two bits the GIME does not drive (XRoar's *CPUD).
 * Only $FF92 and $FF93, the bank registers and the palette answer; a
 * read of $FF92 or $FF93 returns that register's requests and clears
 * them. */
uint8_t gime_read(gime_t *g, uint16_t a, uint8_t bus);

/* Interrupt sources `v` happen: each is latched where enabled (XRoar's
 * SET_INTERRUPT). */
static inline void gime_interrupt(gime_t *g, unsigned v) {
    g->irq |= (uint8_t)(v & g->reg[2]);
    g->firq |= (uint8_t)(v & g->reg[3]);
}

static inline bool gime_irq_out(const gime_t *g) {
    return (g->reg[0] & GIME_INIT0_IEN) && (g->irq & 0x3Fu);
}

static inline bool gime_firq_out(const gime_t *g) {
    return (g->reg[0] & GIME_INIT0_FEN) && (g->firq & 0x3Fu);
}

/* The sources whose happening would move an output now. */
static inline unsigned gime_live(const gime_t *g) {
    return ((g->reg[0] & GIME_INIT0_IEN) ? g->reg[2] : 0u) |
           ((g->reg[0] & GIME_INIT0_FEN) ? g->reg[3] : 0u);
}

/* HS's low time, and how many counts after its value the timer reaches
 * zero (XRoar's timer_offset, which cites a measurement of its own). */
static inline unsigned gime_hs_low(const gime_t *g) { return g->y1987 ? 72u : 80u; }
static inline unsigned gime_timer_offset(const gime_t *g) { return g->y1987 ? 1u : 2u; }

/* The timer's reload, 12 bits from $FF94 and $FF95. */
static inline unsigned gime_timer_reload(const gime_t *g) {
    return ((g->reg[4] & 0x0Fu) << 8) | g->reg[5];
}

/* The vertical-border point of a line, in ticks from its HS fall: the
 * moment FS changes, by the mode as the line begins (XRoar's tHS_VB). */
unsigned gime_vb_ticks(const gime_t *g);

/* The same as real CoCo 3s have it, for FS, VBORD and the vertical count:
 * the 1986 part's sooner, and both parts' where dots are wide (config.h,
 * design.md §7). */
unsigned gime_fs_ticks(const gime_t *g);

/* The horizontal-border point, where HBORD happens: the end of the active
 * area, by the mode at the line's vertical-border point (XRoar's
 * tHS_RB). */
unsigned gime_hb_ticks(const gime_t *g);

/* Where the active area starts, 512 or 640 ticks before that. */
unsigned gime_aa_ticks(const gime_t *g);

/* The field's vertical shape by the mode now. The chip compares its line
 * count, from FS's fall, with these on every line: the picture begins on
 * the one and ends on the other, and one passed over is missed (design.md
 * §7, M23). GIME_LINES_FOREVER where LPF chooses none. */
#define GIME_LINES_FOREVER 65535u
unsigned gime_first_line(const gime_t *g);
unsigned gime_end_line(const gime_t *g);

/* The first line from `n` on which the field ends, by H50 now: 263 or 314
 * after FS's fall, and past it, with H50 cleared late, the next whose
 * count has all of 261's bits, as gime-die reads the 1986's. */
unsigned gime_last_line(const gime_t *g, unsigned n);

/* The lines of the top border after the sync, and of the active area. */
unsigned gime_top_border(const gime_t *g);
unsigned gime_active_lines(const gime_t *g);

#endif /* PICO_COCO3_GIME_H */
