/* video.c — drawing a line of the GIME's picture (video.h).
 *
 * Written from XRoar 1.13's tcc1014.c, read 2026-12-05, which is the
 * oracle (D2, D8): its render_scanline and update_from_gime_registers,
 * whose behaviour this follows in code of its own, but for what was since
 * measured on real chips (design.md §7). The character ROM is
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
 * ticks a byte (XRoar's resolution 0-3). VRES bit 4 counts in the CoCo
 * 1/2's modes too, four times as many bytes (design.md §7, M24). */
static unsigned resolution(uint8_t init0, uint8_t vmode, uint8_t vres, uint8_t pb, uint8_t sam_v) {
    unsigned hres = (vres >> 2) & 7u;
    if (coco_mode(init0)) {
        if (!(pb & PB_AG)) return (hres & 4u) ? 2u : 1u;
        return ((hres & 4u) ? 2u : 0u) + ((sam_v & 1u) ? 0u : 1u);
    }
    if (vmode & 0x80u) return hres >> 1;
    return (hres & 4u) ? 2u : 1u;
}

static unsigned active_ticks(uint8_t init0, uint8_t vres) {
    return (!coco_mode(init0) && (vres & 0x04u)) ? 640u : 512u;
}

unsigned video_active_ticks(const video_line_t *l) {
    return active_ticks(l->init0, l->vres);
}

unsigned COCO3_HOT1(video_line_bytes)(uint8_t init0, uint8_t vmode, uint8_t vres, uint8_t pb, uint8_t sam_v) {
    unsigned n = active_ticks(init0, vres) >> (5u - resolution(init0, vmode, vres, pb, sam_v));
    /* Text with attributes fetches a character and its attribute. */
    if (!coco_mode(init0) && !(vmode & 0x80u) && (vres & 1u)) n *= 2u;
    return n;
}

/* Rows of 1, 1, 2, 8, 9, 10, 11 lines and none by LPR; and from VSC $0F,
 * as BASIC has it, of 3, 2 or 1 by the SAM's V in the VDG's graphics, and
 * of 12 in its text. */
static const uint8_t COCO3_HOT2_DATA(lpr_mask)[8] = { 0, 1, 2, 8, 9, 10, 11, 16 };
static const uint8_t COCO3_HOT2_DATA(sam_v_mask)[8] = { 2, 2, 2, 1, 1, 0, 0, 0 };

unsigned COCO3_HOT1(video_rowmask)(uint8_t init0, uint8_t vmode, uint8_t pb, uint8_t sam_v) {
    if (!coco_mode(init0)) return lpr_mask[vmode & 7u];
    return (pb & PB_AG) ? sam_v_mask[sam_v & 7u] : 11u;
}

/* The line of a row an underline is on, by LPR; 16 for none (design.md §7,
 * M24). */
static const uint8_t COCO3_HOT2_DATA(underline)[8] = { 16, 16, 16, 7, 8, 8, 9, 9 };

/* What a row moves the address on by, by HRES: graphics, and text's
 * characters. A row of 20 bytes moves it by 16 (design.md §7). */
static const uint8_t COCO3_HOT2_DATA(bpr_gfx)[8] = { 16, 16, 32, 40, 64, 80, 128, 160 };
static const uint8_t COCO3_HOT2_DATA(bpr_text)[8] = { 32, 40, 32, 40, 64, 80, 64, 80 };

unsigned COCO3_HOT1(video_stride)(uint8_t init0, uint8_t vmode, uint8_t vres, uint8_t pb, uint8_t sam_v,
                      uint8_t hoff) {
    if (hoff & 0x80u) return 256u;
    unsigned hres = (vres >> 2) & 7u;
    if (coco_mode(init0)) return 16u << resolution(init0, vmode, vres, pb, sam_v);
    if (vmode & 0x80u) return bpr_gfx[hres];
    return (unsigned)bpr_text[hres] << (vres & 1u);
}

uint32_t COCO3_HOT1(video_next_row)(uint32_t b, unsigned stride, bool y1987) {
    if ((b & 0xF8u) == 0xD8u) {
        if (stride == 40u && !y1987) b -= 256u;
        if (stride == 32u && y1987) b += 256u;
    }
    return b + stride;
}

unsigned video_window_tick(const video_line_t *l) {
    return l->start - (COCO3_VIDEO_WIDTH - active_ticks(l->init0, l->vres)) / 2u;
}

/* The line's registers as they stand at a point of it: the palette, then
 * VIDEO_R_INIT0 on, as video.h numbers them; the border is apart. */
typedef struct {
    uint8_t r[VIDEO_REGS];
    /* What the mode makes of them (derive). */
    bool coco, bp;
    unsigned res, hres, cres, ticks;   /* ticks: a byte's */
} vstate_t;

static void derive(vstate_t *s) {
    uint8_t init0 = s->r[VIDEO_R_INIT0], vmode = s->r[VIDEO_R_VMODE], vres = s->r[VIDEO_R_VRES];
    s->coco = coco_mode(init0);
    s->res = resolution(init0, vmode, vres, s->r[VIDEO_R_PB], s->r[VIDEO_R_SAM_V]);
    s->hres = (vres >> 2) & 7u;
    s->cres = vres & 3u;
    s->bp = (vmode & 0x80u) != 0;
    s->ticks = 32u >> s->res;
}

/* Where a write shows, in the window that begins `win` ticks into the
 * line; negative before it. */
static int shows(const video_change_t *c, unsigned win) {
    int lag = c->reg < VIDEO_R_INIT0       ? COCO3_VIDEO_LAG_PALETTE
              : c->reg == VIDEO_R_BORDER ? COCO3_VIDEO_LAG_BORDER
                                         : COCO3_VIDEO_LAG_MODE;
    return (int)c->at - (int)win - lag;
}

/* The mode's writes that show by `pos` made; returns where the next one
 * does. */
static int remode(vstate_t *s, const video_change_t *chg, unsigned n, unsigned *ci,
                  unsigned win, int pos) {
    bool any = false;
    for (; *ci < n; (*ci)++) {
        const video_change_t *c = &chg[*ci];
        if (c->reg < VIDEO_R_INIT0 || c->reg == VIDEO_R_BORDER || c->reg >= VIDEO_REGS) continue;
        if (shows(c, win) > pos) break;
        s->r[c->reg] = c->v;
        any = true;
    }
    if (any) derive(s);
    return *ci < n ? shows(&chg[*ci], win) : INT32_MAX;
}

/* A line with writes in it: the active area, drawn as palette registers,
 * into colours, and the border, each by the writes to it. While a
 * palette register is read or written the GIME shows that register,
 * whatever the picture asks for, its old colour and then its new: for the
 * whole CPU cycle on the 1986 part, three quarters of it on the 1987
 * (design.md §7, M24). By part and slow: the ticks before the new colour,
 * and in all. */
static const uint8_t COCO3_HOT2_DATA(marks)[2][2][2] = {
    { { 2, 8 }, { 6, 16 } },
    { { 2, 6 }, { 4, 12 } },
};
static void COCO3_HOT2(colour)(const video_line_t *l, const video_change_t *chg, unsigned win,
                               unsigned a0, unsigned a1, uint8_t out[COCO3_VIDEO_WIDTH]) {
    uint8_t pal[16];
    memcpy(pal, l->palette, sizeof pal);
    unsigned x = a0;
    for (unsigned i = 0; i < l->nchg; i++) {
        const video_change_t *c = &chg[i];
        if (c->reg >= VIDEO_R_INIT0) continue;
        int at = shows(c, win);
        const uint8_t *k = marks[l->y1987][c->slow];
        for (; x < a1 && (int)x < at - k[0]; x++) out[x] = pal[out[x] & 15u] & 0x3Fu;
        for (; x < a1 && (int)x < at; x++) out[x] = pal[c->reg] & 0x3Fu;
        pal[c->reg] = c->v;
        for (; x < a1 && (int)x < at - k[0] + k[1]; x++)
            out[x] = c->v & 0x3Fu;
    }
    for (; x < a1; x++) out[x] = pal[out[x] & 15u] & 0x3Fu;

    uint8_t b = l->border & 0x3Fu;
    unsigned i = 0;
    for (x = 0; x < COCO3_VIDEO_WIDTH; x++) {
        if (x == a0) x = a1;
        if (x >= COCO3_VIDEO_WIDTH) break;
        for (; i < l->nchg; i++) {
            if (chg[i].reg != VIDEO_R_BORDER) continue;
            if (shows(&chg[i], win) > (int)x) break;
            b = chg[i].v & 0x3Fu;
        }
        out[x] = b;
    }
}

void COCO3_HOT2(video_render)(const video_line_t *l, const video_change_t *chg,
                              uint8_t out[COCO3_VIDEO_WIDTH]) {
    vstate_t s;
    memcpy(s.r, l->palette, 16);
    s.r[VIDEO_R_INIT0] = l->init0;
    s.r[VIDEO_R_VMODE] = l->vmode;
    s.r[VIDEO_R_VRES] = l->vres;
    s.r[VIDEO_R_PB] = l->pb;
    s.r[VIDEO_R_SAM_V] = l->sam_v;
    derive(&s);
    /* A line with writes in it is drawn as palette registers, and
     * coloured after. */
    unsigned n = chg ? l->nchg : 0u, ci = 0;
    unsigned win = video_window_tick(l);
    if (n) for (unsigned i = 0; i < 16u; i++) s.r[i] = (uint8_t)i;

    /* The active area is placed by the mode the line began in, as the
     * GIME takes its timing points at the line's VB point. */
    unsigned aa = active_ticks(l->init0, l->vres);
    unsigned a0 = (COCO3_VIDEO_WIDTH - aa) / 2u, a1 = a0 + aa;
    if (l->kind != VIDEO_ACTIVE) a0 = a1 = COCO3_VIDEO_WIDTH;
    if (!n) memset(out, l->border & 0x3Fu, a0);
    int next = n ? remode(&s, chg, n, &ci, win, (int)a0) : INT32_MAX;
    unsigned pos = a0, at = 0, widen = 0;
    const uint8_t *pal = s.r;

    /* CRES 3 is palette register 0 throughout (design.md §7). */
    if (!n && a0 < a1 && !s.coco && s.bp && s.cres == 3u) {
        memset(out + pos, pal[0] & 0x3Fu, a1 - pos);
        pos = a1;
    }

    /* 16 colours at two ticks a pixel, 320 or 256 wide, and no writes:
     * most games' lines, drawn straight. */
    if (!n && pos < a1 && !s.coco && s.bp && s.cres == 2u && s.ticks == 4u &&
        l->nbytes * 4u >= aa) {
        for (; pos < a1; pos += 4u) {
            uint8_t v = l->data[at++];
            uint32_t w = (pal[v >> 4] & 0x3Fu) * 0x101u | (pal[v & 15u] & 0x3Fu) * 0x1010000u;
            memcpy(out + pos, &w, 4);
        }
    }

    while (pos < a1) {
        if ((int)pos >= next) {
            unsigned was = s.ticks;
            next = remode(&s, chg, n, &ci, win, (int)pos);
            /* From a byte every 4 ticks to one every 8, the picture is
             * the next byte, the first half of the one two on, then
             * those after it: GIMETORT's width band, the one change of
             * width seen (design.md §7). */
            widen = !s.coco && s.bp && was == 4u && s.ticks == 8u ? 2u : 0u;
        }
        uint8_t tmp[32];
        bool clip = pos + s.ticks > COCO3_VIDEO_WIDTH;
        uint8_t *px = clip ? tmp : out + pos;
        unsigned g, fg = 0, bg = 0, cg = 0;
        enum { SG, CG, CG1, RG, RG2, C3 } how = RG;
        uint8_t pb = s.r[VIDEO_R_PB];
        if (s.coco) {
            uint8_t v = at < l->nbytes ? l->data[at] : 0;
            at++;
            unsigned frow = (l->row + 1u) & 15u;
            if (frow > 11u) frow = 0;
            if (pb & PB_AG) {
                /* Two bits a dot or one by the SAM's V, but for GM 0 and 7,
                 * whatever $FF22 says of the colours (design.md §7, M24). */
                unsigned gm = (pb >> 4) & 7u;
                bool pairs = gm == 0u || (gm != 7u && !(s.r[VIDEO_R_SAM_V] & 1u));
                g = v;
                fg = (pb & PB_CSS) ? PAL_RG1_1 : PAL_RG0_1;
                bg = (pb & PB_CSS) ? PAL_RG1_0 : PAL_RG0_0;
                cg = (pb & PB_CSS) ? PAL_WHITE : PAL_GREEN;
                if (pb & PB_GM0) how = pairs ? RG2 : RG;
                else             how = pairs ? CG : CG1;
                if (s.res == 3u && !pairs) {
                    /* PMODE 4 with VRES bit 4: a dot outlasts its byte, and
                     * the first of each two bytes shows, its bit 7. */
                    unsigned i = (at - 1u) & ~1u;
                    g = i < l->nbytes && (l->data[i] & 0x80u) ? 0xFFu : 0u;
                }
            } else if (v & 0x80u) {
                /* Semigraphics: four blocks, the colour in bits 4-6. */
                g = l->lower ? v : (unsigned)v >> 2;
                /* VRES bit 4 shows the left half twice. */
                if (s.res == 2u) g = (g & 2u) | (g >> 1 & 1u);
                fg = (v >> 4) & 7u;
                bg = PAL_RG0_0;
                how = SG;
            } else {
                bool inv = ((v & 0x40u) != 0) ^ ((pb & PB_GM1) != 0);
                unsigned c = v & 0x7Fu;
                if (c < 0x20u) {
                    c |= (pb & PB_GM0) ? 0x60u : 0x40u;
                    inv ^= (pb & PB_GM0) != 0;
                } else if (c >= 0x60u) {
                    c ^= 0x40u;
                }
                g = gime_font[c * 12u + frow];
                if (inv) g = ~g & 0xFFu;
                fg = (pb & PB_CSS) ? PAL_BRIGHT_ORANGE : PAL_BRIGHT_GREEN;
                bg = (pb & PB_CSS) ? PAL_DARK_ORANGE : PAL_DARK_GREEN;
                how = RG;
            }
        } else {
            uint8_t v = at < l->nbytes ? l->data[at] : 0;
            at++;
            unsigned frow = (l->row + 1u) & 15u;
            if (frow > 11u) frow = 0;
            how = C3;
            if (s.bp) {
                g = v;
            } else {
                g = gime_font[(v & 0x7Fu) * 12u + frow];
                if (s.cres & 1u) {
                    uint8_t attr = at < l->nbytes ? l->data[at] : 0;
                    at++;
                    fg = 8u | ((attr >> 3) & 7u);
                    bg = attr & 7u;
                    if ((attr & 0x80u) && l->blink) fg = bg;
                    if ((attr & 0x40u) && (l->row & 15u) == underline[s.r[VIDEO_R_VMODE] & 7u]) g = 0xFFu;
                } else {
                    fg = 1;
                    bg = 0;
                }
            }
        }

        /* Two halves of four bits each. */
        uint8_t *p = px;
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
            case CG1:
                /* A dot's colour is its bit and the next, that one the
                 * higher, 0 after the byte's last. */
                for (int i = 0; i < 4; i++)
                    c[i] = pal[cg + ((g >> (7 - i)) & 1u) + ((g >> (6 - i)) & 1u) * 2u];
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
                if (s.bp) {
                    if (s.cres == 0u) {
                        for (int i = 0; i < 4; i++) c[i] = pal[(g >> (7 - i)) & 1u];
                    } else if (s.cres == 1u) {
                        c[0] = c[1] = pal[(g >> 6) & 3u];
                        c[2] = c[3] = pal[(g >> 4) & 3u];
                    } else if (s.cres == 3u) {
                        c[0] = c[1] = c[2] = c[3] = pal[0];
                    } else if (s.res == 0u) {
                        /* No pixel is wider than 8 ticks: the byte's two
                         * fill half its place, and register 0 the rest
                         * (design.md §7). */
                        c[0] = c[1] = pal[half ? 0u : (g >> 4) & 15u];
                        c[2] = c[3] = pal[half ? 0u : g & 15u];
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
            switch (s.res) {
            case 0:
                for (int i = 0; i < 4; i++) { memset(p, c[i], 4); p += 4; }
                break;
            case 1:
                for (int i = 0; i < 4; i++) { p[0] = p[1] = c[i]; p += 2; }
                break;
            case 2:
                for (int i = 0; i < 4; i++) *p++ = c[i];
                break;
            default:
                *p++ = c[0];
                *p++ = c[2];
                break;
            }
        }
        if (clip) memcpy(out + pos, tmp, COCO3_VIDEO_WIDTH - pos);
        /* A byte the mode's change left across the active area's end is
         * cut there by the border. */
        pos += widen == 1u ? s.ticks / 2u : s.ticks;
        if (widen == 2u) at++;
        if (widen) widen--;
    }
    if (n) colour(l, chg, win, a0, a1, out);
    else   memset(out + a1, l->border & 0x3Fu, COCO3_VIDEO_WIDTH - a1);
}
