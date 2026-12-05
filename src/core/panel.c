/* panel.c — a frame as the panel shows it (panel.h). */

#include "panel.h"

#include <string.h>

#include <stddef.h>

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
    case PANEL_SUB_BGR: return "sub-pixel, BGR";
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
 * row's. A border line is drawn from its colour alone: the mode, the row
 * counter, the timer's flip and the palette it carries besides change
 * from field to field without changing it (seen on the board, M5). */
static uint32_t line_hash(const video_line_t *l) {
    uint32_t h = 2166136261u;
    if (l->kind != VIDEO_ACTIVE) {
        h = (h ^ l->kind) * 16777619u;
        h = (h ^ l->border) * 16777619u;
        return h ? h : 1u;
    }
    const uint8_t *b = (const uint8_t *)l;
    size_t n = offsetof(video_line_t, data) + l->nbytes;
    for (size_t i = 0; i < n; i++) h = (h ^ b[i]) * 16777619u;
    return h ? h : 1u;
}

static const video_line_t *row_line(const panel_t *p, const video_frame_t *f, unsigned y) {
    int r = p->top + (int)y;
    if (r < 0 || r >= (int)f->lines || f->line[r].kind == VIDEO_NONE) return NULL;
    return &f->line[r];
}

unsigned panel_plan(panel_t *p, const video_frame_t *f, bool dirty[COCO3_PANEL_H]) {
    int top = panel_top(p, f);
    if (top != p->top) {
        p->top = top;
        p->valid = false;
    }
    unsigned n = 0;
    for (unsigned y = 0; y < COCO3_PANEL_H; y++) {
        const video_line_t *l = row_line(p, f, y);
        uint32_t h = l ? line_hash(l) : 0u;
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
 * there, filtered over the five stripes about it. */
static void subpixel_row(panel_t *p, const uint8_t px[COCO3_VIDEO_WIDTH],
                         uint16_t out[COCO3_PANEL_W]) {
    static const uint8_t order[2][3] = { { 0, 1, 2 }, { 2, 1, 0 } };
    const uint8_t *ord = order[p->view == PANEL_SUB_BGR];
    /* Each gun's intensity, doubled, over each stripe. */
    uint16_t (*in)[3u * COCO3_PANEL_W] = p->in;
    for (unsigned x = 0; x < COCO3_PANEL_W; x++) {
        const uint8_t *a = p->gun[px[2u * x] & 63u], *b = p->gun[px[2u * x + 1u] & 63u];
        for (unsigned c = 0; c < 3u; c++) {
            in[c][3u * x] = (uint16_t)(2u * a[c]);
            in[c][3u * x + 1u] = (uint16_t)(a[c] + b[c]);
            in[c][3u * x + 2u] = (uint16_t)(2u * b[c]);
        }
    }
    const int last = 3 * (int)COCO3_PANEL_W - 1;
    for (unsigned x = 0; x < COCO3_PANEL_W; x++) {
        unsigned v[3];
        for (unsigned m = 0; m < 3u; m++) {
            unsigned c = ord[m];
            int s0 = 3 * (int)x + (int)m;
            static const uint8_t w[5] = { 1, 2, 3, 2, 1 };
            unsigned acc = 0;
            for (int j = -2; j <= 2; j++) {
                int s = s0 + j;
                s = s < 0 ? 0 : s > last ? last : s;
                acc += w[j + 2] * in[c][s];
            }
            v[c] = (acc + 9u) / 18u;   /* the weights' 9, the doubling's 2 */
        }
        out[x] = RGB565(v[0], v[1], v[2]);
    }
}

void panel_row(panel_t *p, const video_frame_t *f, unsigned y,
               uint16_t out[COCO3_PANEL_W]) {
    const video_line_t *l = row_line(p, f, y);
    if (!l) {
        memset(out, 0, COCO3_PANEL_W * sizeof out[0]);
        return;
    }
    uint8_t *px = p->px;
    video_render(l, px);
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
