/* video.c — drawing a line of the GIME's picture (video.h).
 *
 * Written from XRoar 1.13's tcc1014.c, read 2026-12-05, which is the
 * oracle (D2, D8): its render_scanline and update_from_gime_registers,
 * whose behaviour this follows in code of its own. The character ROM is
 * XRoar's data (gime_font.c). test_video_oracle holds this file to
 * XRoar's GIME line by line.
 */

#include "video.h"

#include "hot.h"

#include <string.h>

extern const uint8_t gime_font[1536];

/* The palette registers the CoCo 1/2's modes use (XRoar's TCC1014_*
 * colours): the eight VDG colours, the two-colour graphics' pairs by
 * CSS, and the text's dark and bright by CSS. */
enum {
    PAL_GREEN = 0, PAL_WHITE = 4,
    PAL_RG0_0 = 8, PAL_RG0_1 = 9, PAL_RG1_0 = 10, PAL_RG1_1 = 11,
    PAL_DARK_GREEN = 12, PAL_BRIGHT_GREEN = 13, PAL_DARK_ORANGE = 14, PAL_BRIGHT_ORANGE = 15,
};

/* The VDG bits as $FF22 carries them. */
#define PB_AG   0x80u
#define PB_GM2  0x40u
#define PB_GM1  0x20u
#define PB_GM0  0x10u
#define PB_CSS  0x08u

static inline bool coco_mode(uint8_t init0) { return (init0 & 0x80u) != 0; }

/* The pixels a byte's four bits make, by resolution: 32, 16, 8 or 4
 * ticks a byte (XRoar's resolution 0-3). */
static unsigned resolution(uint8_t init0, uint8_t vmode, uint8_t vres, uint8_t pb, uint8_t sam_v) {
    unsigned hres = (vres >> 2) & 7u;
    if (coco_mode(init0)) return (!(pb & PB_AG) || !(sam_v & 1u)) ? 1u : 0u;
    if (vmode & 0x80u) return hres >> 1;
    return (hres & 4u) ? 2u : 1u;
}

static unsigned active_ticks(uint8_t init0, uint8_t vres) {
    return (!coco_mode(init0) && (vres & 0x04u)) ? 640u : 512u;
}

unsigned video_active_ticks(const video_line_t *l) {
    return active_ticks(l->init0, l->vres);
}

unsigned video_line_bytes(uint8_t init0, uint8_t vmode, uint8_t vres, uint8_t pb, uint8_t sam_v) {
    unsigned n = active_ticks(init0, vres) / (32u >> resolution(init0, vmode, vres, pb, sam_v));
    /* Text with attributes fetches a character and its attribute. */
    if (!coco_mode(init0) && !(vmode & 0x80u) && (vres & 1u)) n *= 2u;
    return n;
}

/* Rows of 1, 2, 3, 8, 9, 10, 11 lines and none by LPR; 12, 3, 2 by the
 * SAM's V in the VDG's graphics; 12 down to 1 by VSC in its text. */
static const uint8_t lpr_mask[8] = { 0, 1, 2, 8, 9, 10, 11, 16 };
static const uint8_t sam_v_mask[8] = { 3, 3, 3, 2, 2, 1, 1, 1 };
static const uint8_t vsc_mask[16] = { 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 4, 3, 2, 1, 12 };

unsigned video_rowmask(uint8_t init0, uint8_t vmode, uint8_t pb, uint8_t sam_v, uint8_t vsc) {
    if (!coco_mode(init0)) return lpr_mask[vmode & 7u];
    return (pb & PB_AG) ? sam_v_mask[sam_v & 7u] : vsc_mask[vsc & 15u];
}

/* Bytes a row by HRES: graphics, and text's characters. */
static const uint8_t bpr_gfx[8] = { 16, 20, 32, 40, 64, 80, 128, 160 };
static const uint8_t bpr_text[8] = { 32, 40, 32, 40, 64, 80, 64, 80 };

unsigned video_stride(uint8_t init0, uint8_t vmode, uint8_t vres, uint8_t pb, uint8_t sam_v,
                      uint8_t hoff) {
    if (hoff & 0x80u) return 256u;
    unsigned hres = (vres >> 2) & 7u;
    if (coco_mode(init0)) return (!(pb & PB_AG) || !(sam_v & 1u)) ? 32u : 16u;
    if (vmode & 0x80u) return bpr_gfx[hres];
    return (unsigned)bpr_text[hres] << (vres & 1u);
}

void COCO3_HOT2(video_render)(const video_line_t *l, uint8_t out[COCO3_VIDEO_WIDTH]) {
    memset(out, l->border, COCO3_VIDEO_WIDTH);
    if (l->kind != VIDEO_ACTIVE) return;

    const uint8_t *pal = l->palette;
    bool coco = coco_mode(l->init0);
    unsigned res = resolution(l->init0, l->vmode, l->vres, l->pb, l->sam_v);
    unsigned aa = active_ticks(l->init0, l->vres);
    unsigned hres = (l->vres >> 2) & 7u, cres = l->vres & 3u;
    bool bp = (l->vmode & 0x80u) != 0;
    /* The 16-colour modes of 16 bytes a row lose each fetch's second
     * byte (XRoar clears its cache). */
    bool lose_odd = !coco && bp && hres == 0u && cres >= 2u;
    uint8_t *px = out + (COCO3_VIDEO_WIDTH - aa) / 2u;
    uint8_t *end = px + aa;
    unsigned at = 0;

    while (px < end) {
        unsigned g, fg = 0, bg = 0, cg = 0;
        enum { SG, CG, RG, RG2, C3 } how = RG;
        if (coco) {
            uint8_t v = at < l->nbytes ? l->data[at] : 0;
            at++;
            unsigned frow = l->row & 15u;
            if (l->pb & PB_AG) {
                g = v;
                fg = (l->pb & PB_CSS) ? PAL_RG1_1 : PAL_RG0_1;
                bg = (l->pb & PB_CSS) ? PAL_RG1_0 : PAL_RG0_0;
                cg = (l->pb & PB_CSS) ? PAL_WHITE : PAL_GREEN;
                if (l->pb & PB_GM0)
                    how = (res || (l->pb & 0x70u) == 0x70u) ? RG : RG2;
                else
                    how = CG;
            } else if (v & 0x80u) {
                /* Semigraphics: four blocks, the colour in bits 4-6. */
                g = frow < 6u ? (unsigned)v >> 2 : v;
                fg = (v >> 4) & 7u;
                bg = PAL_RG0_0;
                how = SG;
            } else {
                bool inv = ((v & 0x40u) != 0) ^ ((l->pb & PB_GM1) != 0);
                unsigned c = v & 0x7Fu;
                if (c < 0x20u) {
                    c |= (l->pb & PB_GM0) ? 0x60u : 0x40u;
                    inv ^= (l->pb & PB_GM0) != 0;
                } else if (c >= 0x60u) {
                    c ^= 0x40u;
                }
                g = gime_font[c * 12u + frow];
                if (inv) g = ~g & 0xFFu;
                fg = (l->pb & PB_CSS) ? PAL_BRIGHT_ORANGE : PAL_BRIGHT_GREEN;
                bg = (l->pb & PB_CSS) ? PAL_DARK_ORANGE : PAL_DARK_GREEN;
                how = RG;
            }
        } else {
            uint8_t v = at < l->nbytes ? l->data[at] : 0;
            if (lose_odd && (at & 1u)) v = 0;
            at++;
            unsigned frow = (l->row + 1u) & 15u;
            if (frow > 11u) frow = 0;
            how = C3;
            if (bp) {
                g = v;
            } else {
                g = gime_font[(v & 0x7Fu) * 12u + frow];
                if (cres & 1u) {
                    uint8_t attr = at < l->nbytes ? l->data[at] : 0;
                    at++;
                    fg = 8u | ((attr >> 3) & 7u);
                    bg = attr & 7u;
                    if ((attr & 0x80u) && l->blink) fg = bg;
                    if ((attr & 0x40u) && (frow & l->rowmask) == l->rowmask) g = 0xFFu;
                } else {
                    fg = 1;
                    bg = 0;
                }
            }
        }

        /* Two halves of four bits each. */
        for (int half = 0; half < 2; half++) {
            uint8_t c[4];
            switch (how) {
            case SG:
                c[0] = c[1] = c[2] = c[3] = pal[(g & 0x02u) ? fg : bg];
                g <<= 1;
                break;
            case CG:
                c[0] = c[1] = pal[cg + ((g >> 6) & 3u)];
                c[2] = c[3] = pal[cg + ((g >> 4) & 3u)];
                g <<= 4;
                break;
            case RG:
                for (int i = 0; i < 4; i++) c[i] = pal[(g & (0x80u >> i)) ? fg : bg];
                g <<= 4;
                break;
            case RG2:
                c[0] = c[1] = pal[(g & 0x40u) ? fg : bg];
                c[2] = c[3] = pal[(g & 0x10u) ? fg : bg];
                g <<= 4;
                break;
            case C3:
            default:
                if (bp) {
                    if (cres == 0u) {
                        for (int i = 0; i < 4; i++) c[i] = pal[(g >> (7 - i)) & 1u];
                    } else if (cres == 1u) {
                        c[0] = c[1] = pal[(g >> 6) & 3u];
                        c[2] = c[3] = pal[(g >> 4) & 3u];
                    } else {
                        c[0] = c[1] = c[2] = c[3] = pal[(g >> 4) & 15u];
                    }
                } else {
                    for (int i = 0; i < 4; i++) c[i] = pal[(g & (0x80u >> i)) ? fg : bg];
                }
                g <<= 4;
                break;
            }
            for (int i = 0; i < 4; i++) c[i] &= 0x3Fu;
            /* 4, 2, 1 or half a tick each: the fourth draws c0 and c2. */
            switch (res) {
            case 0:
                for (int i = 0; i < 4; i++) { memset(px, c[i], 4); px += 4; }
                break;
            case 1:
                for (int i = 0; i < 4; i++) { px[0] = px[1] = c[i]; px += 2; }
                break;
            case 2:
                for (int i = 0; i < 4; i++) *px++ = c[i];
                break;
            default:
                *px++ = c[0];
                *px++ = c[2];
                break;
            }
        }
    }
}
