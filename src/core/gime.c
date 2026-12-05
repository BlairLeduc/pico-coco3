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
    /* The bank registers keep what they had: XRoar's reset writes only
     * the sixteen registers at $FF90, the palette and the SAM's. */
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

bool COCO3_HOT1(gime_write)(gime_t *g, uint16_t a, uint8_t v) {
    if (a < 0xFFA0u) {
        unsigned r = a & 15u;
        uint8_t was = g->reg[r];
        g->reg[r] = v;
        /* INIT0's MMU, constant page and ROM bits; INIT1's task. */
        if (r == 0u) return ((was ^ v) & (GIME_INIT0_MMUEN | GIME_INIT0_MC3 |
                                          GIME_INIT0_MC1 | GIME_INIT0_MC0)) != 0;
        if (r == 1u) return ((was ^ v) & GIME_INIT1_TR) != 0;
        return false;
    }
    if (a < 0xFFB0u) {
        uint8_t was = g->mmu[a & 15u];
        g->mmu[a & 15u] = v & 0x3Fu;
        return was != g->mmu[a & 15u];
    }
    if (a < 0xFFC0u) {
        g->palette[a & 15u] = v & 0x3Fu;
        return false;
    }
    uint16_t bit = (uint16_t)(1u << ((a >> 1) & 15u));
    uint16_t was = g->sam;
    if (a & 1u) g->sam |= bit;
    else        g->sam &= (uint16_t)~bit;
    return ((was ^ g->sam) & GIME_SAM_TY) != 0;
}

uint8_t COCO3_HOT1(gime_read)(const gime_t *g, uint16_t a, uint8_t bus) {
    /* M3: $FF92 and $FF93 read the interrupts' state and clear it;
     * without the GIME's interrupts it is none. */
    if (a == 0xFF92u || a == 0xFF93u) return (uint8_t)(bus & ~0x3Fu);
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
