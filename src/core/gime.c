/* gime.c — the GIME's registers and its address decode (gime.h).
 *
 * Written from XRoar 1.13's tcc1014.c, read 2026-12-05, which is the
 * oracle (D2, D8): its decode in tcc1014_mem_cycle and its register
 * writes. Nothing of XRoar is copied.
 */

#include "gime.h"

#include <string.h>

#include "hot.h"

void gime_reset(gime_t *g) {
    memset(g->reg, 0, sizeof g->reg);
    memset(g->palette, 0, sizeof g->palette);
    g->sam = 0;
    /* Writing IRQENR and FIRQENR zero drops every request. */
    g->irq = g->firq = 0;
    /* The bank registers keep what they had: XRoar's reset writes only
     * the sixteen registers at $FF90, the palette and the SAM's. The
     * snoop of $FF22 keeps its DDR bit and loses the mode's. */
    g->pb = 0;
}

unsigned COCO3_HOT1(gime_select)(const gime_t *g, uint16_t a, unsigned *bank) {
    uint8_t init0 = g->reg[0];
    unsigned seg = a >> 13;
    if (a >= 0xFE00u && (init0 & GIME_INIT0_MC3)) {
        *bank = 0x3Fu;
        return GIME_SEL_RAM;
    }
    unsigned b = 0x38u | seg;
    if (init0 & GIME_INIT0_MMUEN) b = g->mmu[((g->reg[1] & GIME_INIT1_TR) ? 8u : 0u) | seg];
    *bank = b;
    if (gime_ty(g) || b < 0x3Cu) return GIME_SEL_RAM;
    if (!(init0 & GIME_INIT0_MC1)) return b >= 0x3Eu ? GIME_SEL_CART : GIME_SEL_ROM;
    return (init0 & GIME_INIT0_MC0) ? GIME_SEL_CART : GIME_SEL_ROM;
}

/* IRQENR or FIRQENR written: requests it disables dropped, and sources
 * it newly enables that are asserted now latched. */
static uint8_t enable(const gime_t *g, uint8_t req, uint8_t was, uint8_t v) {
    unsigned now = (g->tmr_zero ? GIME_INT_TMR : 0u) | g->il;
    return (uint8_t)((req & v) | (now & (was ^ v) & v));
}

unsigned COCO3_HOT1(gime_write)(gime_t *g, uint16_t a, uint8_t v) {
    if (a < 0xFFA0u) {
        unsigned r = a & 15u;
        uint8_t was = g->reg[r];
        g->reg[r] = v;
        switch (r) {
        case 0u: {
            /* INIT0's MMU, constant page and ROM bits move the map; IEN
             * and FEN the outputs. */
            unsigned w = GIME_W_BORDER | GIME_W_IRQ;
            if ((was ^ v) & (GIME_INIT0_MMUEN | GIME_INIT0_MC3 | GIME_INIT0_MC1 | GIME_INIT0_MC0))
                w |= GIME_W_MAP;
            return w;
        }
        case 1u:
            return (((was ^ v) & GIME_INIT1_TR) ? GIME_W_MAP : 0u) |
                   (((was ^ v) & GIME_INIT1_TINS) ? GIME_W_TIMER : 0u);
        case 2u:
            g->irq = enable(g, g->irq, was, v);
            return GIME_W_IRQ;
        case 3u:
            g->firq = enable(g, g->firq, was, v);
            return GIME_W_IRQ;
        case 4u:
            /* The MSB starts the timer again; the LSB waits for it. */
            return GIME_W_TIMER;
        case 8u: case 9u: case 10u: case 12u: case 15u:
            return GIME_W_BORDER;
        default:
            return 0u;
        }
    }
    if (a < 0xFFB0u) {
        uint8_t was = g->mmu[a & 15u];
        g->mmu[a & 15u] = v & 0x3Fu;
        return was != g->mmu[a & 15u] ? GIME_W_MAP : 0u;
    }
    if (a < 0xFFC0u) {
        g->palette[a & 15u] = v & 0x3Fu;
        return 0u;
    }
    uint16_t bit = (uint16_t)(1u << ((a >> 1) & 15u));
    uint16_t was = g->sam;
    if (a & 1u) g->sam |= bit;
    else        g->sam &= (uint16_t)~bit;
    return GIME_W_BORDER | (((was ^ g->sam) & GIME_SAM_TY) ? GIME_W_MAP : 0u);
}

unsigned gime_snoop(gime_t *g, uint16_t a, uint8_t v) {
    if (a == 0xFF23u) {
        g->pb_ddr = (v & 0x04u) != 0;
    } else if (a == 0xFF22u && g->pb_ddr) {
        g->pb = v & 0xF8u;
        return GIME_W_BORDER;
    }
    return 0u;
}

uint8_t COCO3_HOT1(gime_read)(gime_t *g, uint16_t a, uint8_t bus) {
    if (a == 0xFF92u) {
        uint8_t v = (uint8_t)((bus & ~0x3Fu) | g->irq);
        g->irq = 0;
        return v;
    }
    if (a == 0xFF93u) {
        uint8_t v = (uint8_t)((bus & ~0x3Fu) | g->firq);
        g->firq = 0;
        return v;
    }
    if (a >= 0xFFA0u && a < 0xFFB0u) return (uint8_t)((bus & ~0x3Fu) | g->mmu[a & 15u]);
    if (a >= 0xFFB0u && a < 0xFFC0u) return (uint8_t)((bus & ~0x3Fu) | g->palette[a & 15u]);
    return bus;
}

/* XRoar's tHS_VB for the 1986 GIME, by high resolution (HRES bit 2),
 * 640-wide (HRES bit 0) and graphics (VMODE's BP); in the CoCo 1/2's
 * modes both HRES bits count as clear. */
static const uint8_t vb_ticks[2][2][2] = {
    { { 225, 221 }, { 161, 157 } },
    { { 227, 227 }, { 163, 163 } },
};

unsigned COCO3_HOT1(gime_vb_ticks)(const gime_t *g) {
    unsigned hres = (g->reg[9] >> 2) & 7u;
    unsigned hr2 = gime_coco(g) ? 0u : (hres >> 2) & 1u;
    unsigned hr0 = gime_coco(g) ? 0u : hres & 1u;
    unsigned bp = (g->reg[8] & 0x80u) ? 1u : 0u;
    return vb_ticks[hr2][hr0][bp];
}

/* tHS + tBP + tLB + tAA of XRoar's '86 table: 759 for the 32-byte
 * modes and 825 for the 40-byte, in either resolution and either kind. */
unsigned COCO3_HOT1(gime_hb_ticks)(const gime_t *g) {
    unsigned hr0 = gime_coco(g) ? 0u : (g->reg[9] >> 2) & 1u;
    return hr0 ? 825u : 759u;
}

/* By LPF, VRES bits 5-6: 192, 199, none or 225 lines; XRoar's measured
 * borders, at 60 and 50 Hz. The CoCo 1/2's modes are 192 lines under a
 * border of 36, or 63 with H50. */
static const uint16_t top_border[2][4] = {
    { 36, 34, GIME_LINES_FOREVER, 19 },
    { 63, 59, GIME_LINES_FOREVER, 46 },
};
static const uint16_t active_lines[4] = { 192, 199, GIME_LINES_FOREVER, 225 };

unsigned gime_top_border(const gime_t *g) {
    unsigned h50 = (g->reg[8] & 0x08u) ? 1u : 0u;
    if (gime_coco(g)) return h50 ? 63u : 36u;
    return top_border[h50][(g->reg[9] >> 5) & 3u];
}

unsigned gime_active_lines(const gime_t *g) {
    if (gime_coco(g)) return 192u;
    return active_lines[(g->reg[9] >> 5) & 3u];
}
