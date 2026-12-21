/* panel.c — a frame as the panel shows it (panel.h). */

#include "panel.h"

#include <string.h>

#include <stddef.h>

#include "hot.h"

#define RGB565(r, g, b) \
    ((uint16_t)((((r) & 0xF8u) << 8) | (((g) & 0xFCu) << 3) | ((b) >> 3)))

void panel_init(panel_t *p) {
    memset(p, 0, sizeof *p);
    for (unsigned a = 0; a < 64u; a++)
        for (unsigned b = 0; b < 64u; b++) {
            uint8_t r0, g0, b0, r1, g1, b1;
            video_rgb((uint8_t)a, &r0, &g0, &b0);
            video_rgb((uint8_t)b, &r1, &g1, &b1);
            /* Rounded as coco3-shot rounds, so the two agree. */
            p->pair[a][b] = RGB565((r0 + r1 + 1u) / 2u, (g0 + g1 + 1u) / 2u, (b0 + b1 + 1u) / 2u);
        }
    for (unsigned c = 0; c < 64u; c++) video_rgb((uint8_t)c, &p->gun[c][0], &p->gun[c][1], &p->gun[c][2]);
    p->top = 0;
    p->view = PANEL_AVERAGE;
}

void panel_set_view(panel_t *p, unsigned view) {
    p->view = (uint8_t)(view < PANEL_VIEWS ? view : PANEL_AVERAGE);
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

/* FNV-1a over what video_render reads of a line, never 0: 0 is a black
 * row's. A border line is drawn from its colour alone, and the writes
 * within it: the mode, the row counter, the timer's flip and the palette
 * it carries besides change from field to field without changing it
 * (seen on the board, M5). */
static uint32_t line_hash(const video_frame_t *f, const video_line_t *l) {
    uint32_t h = 2166136261u;
    const video_change_t *c = video_changes(f, l);
    unsigned nc = c ? l->nchg : 0u;
    if (l->kind != VIDEO_ACTIVE) {
        h = (h ^ l->kind) * 16777619u;
        h = (h ^ l->border) * 16777619u;
        /* Where in it a write shows. */
        if (nc) h = (h ^ video_window_tick(l)) * 16777619u;
    } else {
        const uint8_t *b = (const uint8_t *)l;
        size_t n = offsetof(video_line_t, data) + l->nbytes;
        for (size_t i = 0; i < n; i++) {
            /* nchg as the writes found count it */
            uint8_t v = i == offsetof(video_line_t, nchg) ? (uint8_t)nc : b[i];
            h = (h ^ v) * 16777619u;
        }
    }
    for (unsigned i = 0; i < nc; i++) {
        h = (h ^ (c[i].at & 0xFFu)) * 16777619u;
        h = (h ^ (c[i].at >> 8)) * 16777619u;
        h = (h ^ c[i].reg) * 16777619u;
        h = (h ^ c[i].v) * 16777619u;
    }
    return h ? h : 1u;
}

static const video_line_t *row_line(const panel_t *p, const video_frame_t *f, unsigned y) {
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
        const video_line_t *l = row_line(p, f, y);
        uint32_t h = l ? line_hash(f, l) : 0u;
        dirty[y] = !p->valid || h != p->hash[y];
        p->hash[y] = h;
        n += dirty[y];
    }
    p->valid = true;
    return n;
}

/* By sub-pixel (panel.h): stripe s of the line's 960, s = 3x + m, sits
 * over ticks [2s/3, 2s/3 + 2/3): the first of pixel x's two ticks, half
 * of each, or the second. Each stripe takes its own gun's intensity
 * there, filtered (1, 2, 3, 2, 1) over the five stripes about it. Worked
 * through, the five stripes reach the ticks t - 2 to t + 3 about pixel
 * x's first tick t, and the left-hand stripe is (1, 5, 8, 4, 0, 0)/18
 * of them, the middle (0, 2, 7, 7, 2, 0)/18 and the right-hand
 * (0, 0, 4, 8, 5, 1)/18; ticks past the line's ends are its end ticks.
 * Where those six ticks are one colour, the pixel is that colour, as
 * the filter would make it. */
static void COCO3_HOT2(subpixel_row)(const panel_t *p, const uint8_t px[COCO3_VIDEO_WIDTH],
                                     uint16_t out[COCO3_PANEL_W]) {
    const uint8_t (*gun)[3] = p->gun;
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
            out[x] = p->pair[c0][c0];
            continue;
        }
        const uint8_t *g0 = gun[c0], *g1 = gun[c1], *g2 = gun[c2];
        const uint8_t *g3 = gun[c3], *g4 = gun[c4], *g5 = gun[c5];
        unsigned left = g0[0] + 5u * g1[0] + 8u * g2[0] + 4u * g3[0];
        unsigned mid = 2u * g1[1] + 7u * (g2[1] + g3[1]) + 2u * g4[1];
        unsigned right = 4u * g2[2] + 8u * g3[2] + 5u * g4[2] + g5[2];
        /* (acc + 9) / 18, exactly for every acc up to 18 x 255. */
        unsigned vl = ((left + 9u) * 3641u) >> 16;
        unsigned vm = ((mid + 9u) * 3641u) >> 16;
        unsigned vr = ((right + 9u) * 3641u) >> 16;
        out[x] = RGB565(vl, vm, vr);
    }
}

void COCO3_HOT2(panel_row)(panel_t *p, const video_frame_t *f, unsigned y,
               uint16_t out[COCO3_PANEL_W]) {
    const video_line_t *l = row_line(p, f, y);
    if (!l) {
        memset(out, 0, COCO3_PANEL_W * sizeof out[0]);
        return;
    }
    uint8_t *px = p->px;
    video_render(l, video_changes(f, l), px);
    if (p->view != PANEL_AVERAGE && l->kind == VIDEO_ACTIVE) {
        for (unsigned x = 0; x < COCO3_PANEL_W; x++) {
            if (px[2u * x] != px[2u * x + 1u]) {
                subpixel_row(p, px, out);
                return;
            }
        }
    }
    for (unsigned x = 0; x < COCO3_PANEL_W; x++)
        out[x] = p->pair[px[2u * x] & 63u][px[2u * x + 1u] & 63u];
}
