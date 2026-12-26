/* gime.c — the GIME's registers and its address decode (gime.h).
 *
 * Written from XRoar 1.13's tcc1014.c, read 2026-12-05, which is the
 * oracle (D2, D8): its decode in tcc1014_mem_cycle and its register
 * writes. Nothing of XRoar is copied.
 */

#include "gime.h"

#include <string.h>

#include "config.h"
#include "hot.h"

void gime_reset(gime_t *g) {
    memset(g->reg, 0, sizeof g->reg);
    memset(g->palette, 0, sizeof g->palette);
    g->sam = 0;
    /* Writing IRQENR and FIRQENR zero drops every request. */
    g->irq = g->firq = 0;
    /* The bank registers keep what they had: XRoar's reset writes only
     * the sixteen registers at $FF90, the palette and the SAM's. The
     * snoop of $FF22 keeps its DDR bit and loses the mode's. Which part
     * it is, y1987, stays. */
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
        case 4u: case 5u:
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

unsigned COCO3_HOT1(gime_snoop)(gime_t *g, uint16_t a, uint8_t v) {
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

/* XRoar's two parts, 1986 then 1987 (design.md §7). tHS_VB, by high
 * resolution (HRES bit 2), 640-wide (HRES bit 0) and graphics (VMODE's
 * BP); in the CoCo 1/2's modes both HRES bits count as clear. */
static const uint8_t vb_ticks[2][2][2][2] = {
    { { { 225, 221 }, { 161, 157 } }, { { 227, 227 }, { 163, 163 } } },
    { { { 137, 133 }, { 137, 133 } }, { { 139, 139 }, { 139, 139 } } },
};

/* tHS + tBP + tLB: the active area's start, by the same three. */
static const uint8_t aa_start[2][2][2][2] = {
    { { { 247, 247 }, { 185, 185 } }, { { 247, 247 }, { 185, 185 } } },
    { { { 239, 239 }, { 175, 177 } }, { { 241, 241 }, { 177, 177 } } },
};

static inline unsigned by_mode(const gime_t *g, const uint8_t t[2][2][2][2]) {
    unsigned hres = gime_coco(g) ? 0u : (g->reg[9] >> 2) & 7u;
    return t[g->y1987][(hres >> 2) & 1u][hres & 1u][(g->reg[8] & 0x80u) ? 1u : 0u];
}

unsigned COCO3_HOT1(gime_vb_ticks)(const gime_t *g) { return by_mode(g, vb_ticks); }

unsigned COCO3_HOT1(gime_fs_ticks)(const gime_t *g) {
    unsigned t;
    if (gime_coco(g) || !(g->reg[8] & 0x80u)) {
        t = gime_vb_ticks(g);
    } else {
        /* XRoar has graphics of low resolution 4 or 6 ticks sooner than the
         * rest; on the chip it is the dots' width that counts, 2^w of 640
         * to the line's, CRES 3 as 16 colours, and more than 640 to a line
         * as the widest. */
        unsigned cres = g->reg[9] & 3u;
        int w = 2 - (int)((g->reg[9] >> 3) & 3u) + (int)(cres == 3u ? 2u : cres);
        t = vb_ticks[g->y1987][1][(g->reg[9] >> 2) & 1u][1];
        if (w == 2) t -= COCO3_FS_EARLY_WIDE;
        else if (w > 2 || w < 0) t -= COCO3_FS_EARLY_WIDER;
    }
    return g->y1987 ? t : t - COCO3_FS_EARLY_1986;
}

unsigned COCO3_HOT1(gime_aa_ticks)(const gime_t *g) { return by_mode(g, aa_start); }

/* The active area is 640 ticks in the 40-byte modes, or 512. */
unsigned COCO3_HOT1(gime_hb_ticks)(const gime_t *g) {
    return gime_aa_ticks(g) + (!gime_coco(g) && (g->reg[9] & 0x04u) ? 640u : 512u);
}

/* By LPF, VRES bits 5-6: 192, 199, none or 225 lines, but 201 where 199
 * would be at 50 Hz (design.md §7, M23). LPF counts in the CoCo 1/2's modes
 * too, where XRoar has 192 lines whatever it says (GIMETST1). */
static const uint16_t first_line[2][4] = {
    { 43, 41, GIME_LINES_FOREVER, 26 },
    { 70, 66, GIME_LINES_FOREVER, 53 },
};
static const uint16_t end_line[2][4] = {
    { 235, 240, GIME_LINES_FOREVER, 251 },
    { 262, 267, GIME_LINES_FOREVER, 278 },
};

static inline unsigned h50(const gime_t *g) { return (g->reg[8] >> 3) & 1u; }

unsigned COCO3_HOT1(gime_first_line)(const gime_t *g) { return first_line[h50(g)][(g->reg[9] >> 5) & 3u]; }

unsigned COCO3_HOT1(gime_end_line)(const gime_t *g) { return end_line[h50(g)][(g->reg[9] >> 5) & 3u]; }

unsigned COCO3_HOT1(gime_last_line)(const gime_t *g, unsigned n) {
    unsigned bits = h50(g) ? COCO3_FIELD_LINES_50 - 2u : COCO3_FIELD_LINES - 2u;
    if (n <= bits + 2u) return bits + 2u;
    unsigned c = n - 2u;                       /* the chip's count is 2 behind */
    while ((c & bits) != bits) c++;
    return c + 2u;
}

unsigned gime_top_border(const gime_t *g) {
    unsigned l = gime_first_line(g);
    return l == GIME_LINES_FOREVER ? l : l - COCO3_SYNC_LINES;
}

unsigned gime_active_lines(const gime_t *g) {
    unsigned l = gime_end_line(g);
    return l == GIME_LINES_FOREVER ? l : l - gime_first_line(g);
}
