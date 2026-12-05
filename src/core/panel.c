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
    p->top = 0;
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

void panel_row(const panel_t *p, const video_frame_t *f, unsigned y,
               uint16_t out[COCO3_PANEL_W]) {
    const video_line_t *l = row_line(p, f, y);
    if (!l) {
        memset(out, 0, COCO3_PANEL_W * sizeof out[0]);
        return;
    }
    uint8_t px[COCO3_VIDEO_WIDTH];
    video_render(l, px);
    for (unsigned x = 0; x < COCO3_PANEL_W; x++)
        out[x] = p->pair[px[2u * x] & 63u][px[2u * x + 1u] & 63u];
}
