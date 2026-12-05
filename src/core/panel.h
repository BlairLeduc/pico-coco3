/* panel.h — a frame as the PicoCalc's panel shows it (design.md §3,
 * §6 M5, D11).
 *
 * The panel is 320 pixels wide and the GIME's line 640 ticks of its pixel
 * clock (video.h), so each panel pixel is two ticks averaged, colour by
 * colour, in RGB565: a 320-wide mode at 1:1, a 640-wide one averaged, a
 * 256-wide one at 1:1 inside its border. Rows are the frame's lines one
 * for one, placed so that the active area is centred on the panel's 320
 * rows; a row the field has no line for is black.
 *
 * A line whose ticks differ within a pair (a 640- or 512-wide mode) may
 * instead be drawn by the panel's sub-pixels, as ClearType draws text:
 * each panel pixel's red, green and blue stripes take the third of its
 * two ticks they sit over, filtered across five neighbouring stripes
 * (1, 2, 3, 2, 1) to tame the colour fringes. Which way round the
 * stripes run on the PicoCalc's glass is not known (design.md §7), so
 * both orders are offered, to be chosen by looking (the owner, M5). A
 * line whose pairs are all equal is drawn 1:1 in every view.
 *
 * Core 1 presents a frame by the rows that changed since the last: a
 * row's line is hashed as the frame holds it (video_line_t: everything
 * video_render draws from), so an unchanged row is neither drawn nor
 * sent. Here, not in the port, so the host can hold it to the picture
 * coco3-shot writes.
 */
#ifndef PICO_COCO3_PANEL_H
#define PICO_COCO3_PANEL_H

#include <stdbool.h>
#include <stdint.h>

#include "config.h"
#include "video.h"

/* How a 640-wide line is brought to 320 (panel_set_view). */
#define PANEL_AVERAGE    0u   /* each pair of ticks averaged (D11)      */
#define PANEL_SUB_RGB    1u   /* by sub-pixel, red stripe leftmost      */
#define PANEL_SUB_BGR    2u   /* by sub-pixel, blue stripe leftmost     */
#define PANEL_VIEWS      3u

typedef struct {
    uint8_t  view;
    /* Each six-bit colour's guns, 0-255 (video_rgb). */
    uint8_t  gun[64][3];
    /* Two six-bit colours averaged, as RGB565. */
    uint16_t pair[64][64];
    /* The frame line at the panel's top row: negative where the field's
     * first line is lower down. Kept while a frame has no active line. */
    int      top;
    /* Each row as last planned: its line's hash, 0 for a black row. */
    bool     valid;
    uint32_t hash[COCO3_PANEL_H];
    /* Scratch for panel_row, here rather than on core 1's 2 KB stack:
     * a line's ticks, and each gun's intensity over each stripe. */
    uint8_t  px[COCO3_VIDEO_WIDTH];
    uint16_t in[3][3u * COCO3_PANEL_W];
} panel_t;

void panel_init(panel_t *p);

/* The panel's top line for `f`: its active area centred, or `top` as it
 * was where `f` has none. */
int  panel_top(const panel_t *p, const video_frame_t *f);

/* Plan the present of `f`: set dirty[y] for each panel row to send, and
 * return how many. The hashes then describe `f`, as the panel will once
 * they are sent. */
unsigned panel_plan(panel_t *p, const video_frame_t *f, bool dirty[COCO3_PANEL_H]);

/* Panel row y of `f` as COCO3_PANEL_W RGB565 pixels, by p->top. */
void panel_row(panel_t *p, const video_frame_t *f, unsigned y,
               uint16_t out[COCO3_PANEL_W]);

/* Choose the view; the next plan sends every row. */
void panel_set_view(panel_t *p, unsigned view);
const char *panel_view_name(unsigned view);

/* Force the next plan to send every row. */
static inline void panel_invalidate(panel_t *p) { p->valid = false; }

#endif /* PICO_COCO3_PANEL_H */
