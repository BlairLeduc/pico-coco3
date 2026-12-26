/* panel.c — a frame as the panel shows it (panel.h). */

#include "panel.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

#include "hot.h"

#define RGB565(r, g, b) \
    ((uint16_t)((((r) & 0xF8u) << 8) | (((g) & 0xFCu) << 3) | ((b) >> 3)))
/* Three brightnesses as a pixel, through panel_t's code. */
#define CODE565(code, r, g, b) \
    ((uint16_t)(((code)[r] & 0xF800u) | ((code)[g] & 0x07E0u) | ((code)[b] & 0x001Fu)))

/* The light, 0 to 1, that the panel gives a gun of f, 0 to 1: the codes
 * measured to give a quarter, a half and three quarters of full light
 * (hardware-notes.md §4.12), joined as power segments, the first carried
 * down to black. One curve for all three guns, which measured alike. */
static double panel_light(double f) {
    static const double at[4] = { 0.74, 0.84, 0.90, 1.0 }, light[4] = { 0.25, 0.5, 0.75, 1.0 };
    if (f <= 0.0) return 0.0;
    unsigned s = f > at[2] ? 2u : f > at[1] ? 1u : 0u;
    return light[s] * pow(f / at[s], log(light[s + 1u] / light[s]) / log(at[s + 1u] / at[s]));
}

static double brightness(unsigned gun) {
    return 255.0 * pow(panel_light(gun / 255.0), 1.0 / PANEL_BLEND_GAMMA);
}

uint8_t panel_bright(uint8_t gun) { return (uint8_t)(brightness(gun) + 0.5); }

/* The way back from a brightness: the gun nearest to it. */
static void code_init(uint16_t code[256]) {
    unsigned gun = 0;
    double here = 0.0;               /* the brightness of gun */
    for (unsigned v = 0; v < 256u; v++) {
        while (gun < 255u) {
            double next = brightness(gun + 1u);
            if (next - v > v - here) break;
            here = next;
            gun++;
        }
        code[v] = RGB565(gun, gun, gun);
    }
}

void panel_init(panel_t *p) {
    memset(p, 0, sizeof *p);
    code_init(p->code);
    static const uint8_t vmode[PANEL_COLOURS] = { 0, 0, COMPOSITE_BPI, COMPOSITE_MOCH };
    for (unsigned k = 0; k < PANEL_COLOURS; k++) {
        const uint8_t (*from)[3] = composite_guns(vmode[k]);
        for (unsigned c = 0; c < 64u; c++) {
            uint8_t g[3];
            if (k == PANEL_RGB) video_rgb((uint8_t)c, &g[0], &g[1], &g[2]);
            else memcpy(g, from[c], 3);
            p->flat[k][c] = RGB565(g[0], g[1], g[2]);
            for (unsigned i = 0; i < 3u; i++) {
                p->bright[k][c][i] = panel_bright(g[i]);
                /* A level of the RGB monitor's that both colours have
                 * comes through a blend as itself, rounding or no. */
                if (k == PANEL_RGB) p->code[p->bright[k][c][i]] = RGB565(g[i], g[i], g[i]);
            }
        }
    }
    p->top = 0;
    p->view = PANEL_AVERAGE;
}

void panel_set_view(panel_t *p, unsigned view) {
    p->view = (uint8_t)(view < PANEL_VIEWS ? view : PANEL_AVERAGE);
    p->valid = false;
}

void panel_set_video(panel_t *p, bool composite, unsigned artefacts, bool red) {
    if (artefacts >= COMPOSITE_HOWS) artefacts = COMPOSITE_OFF;
    if (p->composite == composite && p->artefacts == artefacts && p->red == red) return;
    p->composite = composite;
    p->artefacts = (uint8_t)artefacts;
    p->red = red;
    p->valid = false;
}

const char *panel_view_name(unsigned view) {
    switch (view) {
    case PANEL_SUB_RGB: return "sub-pixel, RGB";
    default:            return "averaged";
    }
}

int panel_top(const panel_t *p, const video_frame_t *f) {
    int first = -1, last = -1;
    for (unsigned y = 0; y < f->lines; y++) {
        if (f->line[y].kind != VIDEO_ACTIVE) continue;
        if (first < 0) first = (int)y;
        last = (int)y;
    }
    if (first < 0) return p->top;
    return (first + last + 1) / 2 - (int)(COCO3_PANEL_H / 2u);
}

/* The palette registers an active line without writes shows: by its bytes
 * in 16 colours, else as many as its mode can reach. Register 0 always,
 * which stands for a byte not fetched. */
static inline unsigned colours_used(const video_line_t *l) {
    if ((l->init0 & 0x80u) || (!(l->vmode & 0x80u) && (l->vres & 1u))) return 0xFFFFu;
    if (!(l->vmode & 0x80u) || !(l->vres & 3u)) return 0x3u;
    if ((l->vres & 3u) == 1u) return 0xFu;
    unsigned used = 1u;
    uint32_t was = 0;
    for (unsigned i = 0; i < l->nbytes; i += 4u) {
        uint32_t w;
        memcpy(&w, l->data + i, 4);
        if (w == was) continue;   /* a run of one colour, or black */
        was = w;
        for (unsigned k = 0; k < 8u; k++, w >>= 4) used |= 1u << (w & 15u);
    }
    return used;
}

static inline uint32_t mix(uint32_t h, uint32_t w) {
    h ^= w * 0xCC9E2D51u;
    return ((h << 13) | (h >> 19)) * 5u + 0xE6546B64u;
}

/* A hash of what video_render shows of a line, never 0: 0 is a black
 * row's. A border line is drawn from its colour alone, and the writes
 * within it: the mode, the row counter, the timer's flip and the palette
 * it carries besides change from field to field without changing it
 * (seen on the board, M5). An active line has the flip only where its text
 * can blink, and only the palette registers it shows: Pac-Man's sound
 * flips the one some 60 to 100 times a field, and its dots flash by one
 * register, which each sent rows that had not changed (design.md §6). On a
 * composite monitor VMODE's BPI and MOCH change a border's colour, so
 * there they are read too. */
static inline uint32_t line_hash(const video_frame_t *f, const video_line_t *l, bool composite) {
    uint32_t h = 2166136261u;
    const video_change_t *c = video_changes(f, l);
    unsigned nc = c ? l->nchg : 0u;
    if (l->kind != VIDEO_ACTIVE) {
        h = mix(h, l->kind | (uint32_t)l->border << 8);
        if (composite) h = mix(h, l->vmode & (COMPOSITE_BPI | COMPOSITE_MOCH));
        /* Where in it a write shows. */
        if (nc) h = mix(h, video_window_tick(l));
    } else {
        bool blinks = nc || (!(l->init0 & 0x80u) && !(l->vmode & 0x80u) && (l->vres & 1u));
        h = mix(h, l->kind | (uint32_t)l->border << 8 | (uint32_t)l->init0 << 16 |
                   (uint32_t)l->vmode << 24);
        h = mix(h, l->vres | (uint32_t)l->pb << 8 | (uint32_t)l->sam_v << 16 | (uint32_t)l->row << 24);
        /* nc: nchg as the writes found count it */
        h = mix(h, (uint32_t)l->lower | (uint32_t)(blinks && l->blink) << 8 | (uint32_t)l->nbytes << 16 | nc << 24);
        h = mix(h, l->start | (uint32_t)l->y1987 << 8);
        unsigned used = nc ? 0xFFFFu : colours_used(l);
        for (unsigned i = 0; i < 16u; i++)
            if (used & (1u << i)) h = mix(h, i << 8 | l->palette[i]);
        for (unsigned i = 0; i < l->nbytes; i += 4u) {
            uint32_t w;
            memcpy(&w, l->data + i, 4);
            h = mix(h, w);
        }
    }
    for (unsigned i = 0; i < nc; i++)
        h = mix(h, c[i].at | (uint32_t)c[i].slow << 15 | (uint32_t)c[i].reg << 16 | (uint32_t)c[i].v << 24);
    return h ? h : 1u;
}

const video_line_t *COCO3_HOT2(panel_line)(const panel_t *p, const video_frame_t *f, unsigned y) {
    int r = p->top + (int)y;
    if (r < 0 || r >= (int)f->lines || f->line[r].kind == VIDEO_NONE) return NULL;
    return &f->line[r];
}

unsigned COCO3_HOT2(panel_plan)(panel_t *p, const video_frame_t *f, bool dirty[COCO3_PANEL_H]) {
    int top = panel_top(p, f);
    if (top != p->top) {
        p->top = top;
        p->valid = false;
    }
    unsigned n = 0;
    for (unsigned y = 0; y < COCO3_PANEL_H; y++) {
        const video_line_t *l = panel_line(p, f, y);
        uint32_t h = l ? line_hash(f, l, p->composite) : 0u;
        dirty[y] = !p->valid || h != p->hash[y];
        p->hash[y] = h;
        n += dirty[y];
    }
    p->valid = true;
    return n;
}

/* By sub-pixel (panel.h): stripe s of the line's 960, s = 3x + m, sits
 * over ticks [2s/3, 2s/3 + 2/3): the first of pixel x's two ticks, half
 * of each, or the second. Each stripe takes its own gun's brightness
 * there, filtered (1, 2, 3, 2, 1) over the five stripes about it. Worked
 * through, the five stripes reach the ticks t - 2 to t + 3 about pixel
 * x's first tick t, and the left-hand stripe is (1, 5, 8, 4, 0, 0)/18
 * of them, the middle (0, 2, 7, 7, 2, 0)/18 and the right-hand
 * (0, 0, 4, 8, 5, 1)/18; ticks past the line's ends are its end ticks.
 * Where those six ticks are one colour, the pixel is that colour, as
 * the filter would make it. */
static void COCO3_HOT2(subpixel_row)(const panel_t *p, unsigned k,
                                     const uint8_t px[COCO3_VIDEO_WIDTH],
                                     uint16_t out[COCO3_PANEL_W]) {
    const uint8_t (*bright)[3] = p->bright[k];
    const uint16_t *flat = p->flat[k], *code = p->code;
    /* The six ticks t - 2 to t + 3 slide on by two a pixel. */
    uint8_t c0 = px[0] & 63u, c1 = c0, c2 = px[0] & 63u, c3 = px[1] & 63u;
    uint8_t c4 = px[2] & 63u, c5 = px[3] & 63u;
    for (unsigned x = 0; x < COCO3_PANEL_W; x++) {
        if (x) {
            unsigned t = 2u * x;
            c0 = c2; c1 = c3; c2 = c4; c3 = c5;
            c4 = px[t + 2u < COCO3_VIDEO_WIDTH ? t + 2u : COCO3_VIDEO_WIDTH - 1u] & 63u;
            c5 = px[t + 3u < COCO3_VIDEO_WIDTH ? t + 3u : COCO3_VIDEO_WIDTH - 1u] & 63u;
        }
        if (c0 == c1 && c1 == c2 && c2 == c3 && c3 == c4 && c4 == c5) {
            out[x] = flat[c0];
            continue;
        }
        const uint8_t *g0 = bright[c0], *g1 = bright[c1], *g2 = bright[c2];
        const uint8_t *g3 = bright[c3], *g4 = bright[c4], *g5 = bright[c5];
        unsigned left = g0[0] + 5u * g1[0] + 8u * g2[0] + 4u * g3[0];
        unsigned mid = 2u * g1[1] + 7u * (g2[1] + g3[1]) + 2u * g4[1];
        unsigned right = 4u * g2[2] + 8u * g3[2] + 5u * g4[2] + g5[2];
        /* (acc + 9) / 18, exactly for every acc up to 18 x 255. */
        unsigned vl = ((left + 9u) * 3641u) >> 16;
        unsigned vm = ((mid + 9u) * 3641u) >> 16;
        unsigned vr = ((right + 9u) * 3641u) >> 16;
        out[x] = CODE565(code, vl, vm, vr);
    }
}

/* Is any pixel's pair of ticks two colours? */
static bool COCO3_HOT2(split_pairs)(const uint8_t px[COCO3_VIDEO_WIDTH]) {
    for (unsigned x = 0; x < COCO3_PANEL_W; x++)
        if (px[2u * x] != px[2u * x + 1u]) return true;
    return false;
}

unsigned COCO3_HOT2(panel_ticks)(panel_t *p, const video_frame_t *f, const video_line_t *l) {
    uint8_t *px = p->px;
    video_render(l, video_changes(f, l), px);
    if (!p->composite) return PANEL_RGB;
    unsigned k = (l->vmode & COMPOSITE_MOCH) ? PANEL_CMP_MONO
               : (l->vmode & COMPOSITE_BPI) ? PANEL_CMP_BPI : PANEL_CMP;
    /* With MOCH the GIME's own modes put out each intensity's grey,
     * and the rest their colours' luminance (XRoar's cmask). */
    if (l->kind == VIDEO_ACTIVE && k == PANEL_CMP_MONO && !(l->init0 & 0x80u)) {
        unsigned a0 = (COCO3_VIDEO_WIDTH - video_active_ticks(l)) / 2u;
        for (unsigned i = a0; i < COCO3_VIDEO_WIDTH - a0; i++) px[i] &= 0x30u;
    }
    return k;
}

void COCO3_HOT2(panel_artefacts)(const panel_t *p, const video_line_t *l,
                                 uint16_t out[COCO3_PANEL_W]) {
    const uint8_t *px = p->px;
    /* A 640-wide active area's neighbours are the border, outside px. */
    bool whole = l->kind == VIDEO_ACTIVE && video_active_ticks(l) == COCO3_VIDEO_WIDTH;
    composite_artefacts(px, l->vmode, p->artefacts, p->red,
                        whole ? l->border & 63u : px[0],
                        whole ? l->border & 63u : px[COCO3_VIDEO_WIDTH - 1u], out);
}

void COCO3_HOT2(panel_row)(panel_t *p, const video_frame_t *f, unsigned y,
               uint16_t out[COCO3_PANEL_W]) {
    const video_line_t *l = panel_line(p, f, y);
    if (!l) {
        memset(out, 0, COCO3_PANEL_W * sizeof out[0]);
        return;
    }
    const uint8_t *px = p->px;
    unsigned k = panel_ticks(p, f, l);
    bool active = l->kind == VIDEO_ACTIVE;
    if (p->view != PANEL_AVERAGE && active && split_pairs(px)) {
        subpixel_row(p, k, px, out);
    } else {
        const uint8_t (*bright)[3] = p->bright[k];
        const uint16_t *flat = p->flat[k], *code = p->code;
        for (unsigned x = 0; x < COCO3_PANEL_W; x++) {
            unsigned a = px[2u * x] & 63u, b = px[2u * x + 1u] & 63u;
            if (flat[a] == flat[b]) {
                out[x] = flat[a];
                continue;
            }
            const uint8_t *g = bright[a], *h = bright[b];
            out[x] = CODE565(code, (g[0] + h[0] + 1u) / 2u, (g[1] + h[1] + 1u) / 2u,
                             (g[2] + h[2] + 1u) / 2u);
        }
    }
    if (p->composite) panel_artefacts(p, l, out);
}
