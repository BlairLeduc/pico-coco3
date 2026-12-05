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

typedef struct {
    /* Two six-bit colours averaged, as RGB565. */
    uint16_t pair[64][64];
    /* The frame line at the panel's top row: negative where the field's
     * first line is lower down. Kept while a frame has no active line. */
    int      top;
    /* Each row as last planned: its line's hash, 0 for a black row. */
    bool     valid;
    uint32_t hash[COCO3_PANEL_H];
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
void panel_row(const panel_t *p, const video_frame_t *f, unsigned y,
               uint16_t out[COCO3_PANEL_W]);

/* Force the next plan to send every row. */
static inline void panel_invalidate(panel_t *p) { p->valid = false; }

#endif /* PICO_COCO3_PANEL_H */
