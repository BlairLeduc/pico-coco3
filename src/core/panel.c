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
 * there, filtered (1, 2, 3, 2, 1) over the five stripes about it. Worked
 * through, the five stripes reach the ticks t - 2 to t + 3 about pixel
 * x's first tick t, and the left-hand stripe is (1, 5, 8, 4, 0, 0)/18
 * of them, the middle (0, 2, 7, 7, 2, 0)/18 and the right-hand
 * (0, 0, 4, 8, 5, 1)/18; ticks past the line's ends are its end ticks.
 * Where those six ticks are one colour, the pixel is that colour, as
 * the filter would make it. */
static void subpixel_row(const panel_t *p, const uint8_t px[COCO3_VIDEO_WIDTH],
                         uint16_t out[COCO3_PANEL_W]) {
    static const uint8_t w[3][6] = {
        { 1, 5, 8, 4, 0, 0 }, { 0, 2, 7, 7, 2, 0 }, { 0, 0, 4, 8, 5, 1 },
    };
    const bool bgr = p->view == PANEL_SUB_BGR;
    const int last = (int)COCO3_VIDEO_WIDTH - 1;
    for (unsigned x = 0; x < COCO3_PANEL_W; x++) {
        int t = 2 * (int)x;
        uint8_t c[6];
        bool same = true;
        for (int j = 0; j < 6; j++) {
            int k = t - 2 + j;
            c[j] = px[k < 0 ? 0 : k > last ? last : k] & 63u;
            same = same && c[j] == c[0];
        }
        if (same) {
            out[x] = p->pair[c[0]][c[0]];
            continue;
        }
        unsigned v[3];
        for (unsigned m = 0; m < 3u; m++) {
            unsigned g = bgr ? 2u - m : m;   /* the gun of stripe m */
            unsigned acc = 0;
            for (unsigned j = 0; j < 6u; j++) acc += w[m][j] * p->gun[c[j]][g];
            v[g] = (acc + 9u) / 18u;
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
