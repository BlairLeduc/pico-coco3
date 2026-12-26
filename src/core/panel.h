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
 * (1, 2, 3, 2, 1) to tame the colour fringes. The stripes run red,
 * green, blue from the left (design.md §7). A line whose pairs are all
 * equal is drawn 1:1 in every view.
 *
 * Both views blend brightness, not codes. The panel gives half a code
 * about 4 % of full light (hardware-notes.md §4.12), so a thin white
 * stroke on black, blended in codes, all but vanished, where a black one
 * on white stayed dark. Blended by PANEL_BLEND_GAMMA and put back through
 * the panel's curve, the two are alike to the eye. A flat colour is
 * unchanged, and so is any line whose pairs are all equal. coco3-shot's
 * RGB picture averages codes, for a computer's display, which needs none
 * of this.
 *
 * The colours are the RGB monitor's (video_rgb), or a composite one's
 * with its artefacts (composite.h, panel_set_video).
 *
 * Core 1 presents a frame by the rows that changed since the last: a
 * row's line is hashed as the frame holds it (video_line_t: everything
 * video_render draws from), so an unchanged row is neither drawn nor
 * sent. Here, not in the port, so the host can test it.
 */
#ifndef PICO_COCO3_PANEL_H
#define PICO_COCO3_PANEL_H

#include <stdbool.h>
#include <stdint.h>

#include "composite.h"
#include "config.h"
#include "video.h"

/* How a 640-wide line is brought to 320 (panel_set_view). */
#define PANEL_AVERAGE    0u   /* each pair of ticks averaged (D11)      */
#define PANEL_SUB_RGB    1u   /* by sub-pixel: the panel's stripes run   */
                              /* red, green, blue (design.md §7)         */
#define PANEL_VIEWS      2u

/* Ticks are blended as light to the power 1 / this: brightness. Lower
 * strengthens white on black and weakens black on white, higher the
 * reverse. At 2.5 a stroke one tick wide has about the same contrast
 * either way by the panel's measured curve: 3.7:1 by sub-pixel, 4.6:1
 * averaged. The owner found both right on the panel, 2026-12-24. */
#define PANEL_BLEND_GAMMA 2.5

/* The sets of colours: the RGB monitor's (video_rgb), and a composite
 * one's by a line's burst: as it is, inverted, or none (composite.h). */
#define PANEL_RGB        0u
#define PANEL_CMP        1u
#define PANEL_CMP_BPI    2u
#define PANEL_CMP_MONO   3u
#define PANEL_COLOURS    4u

typedef struct {
    uint8_t  view;
    /* The monitor: composite, how its artefacts are drawn
     * (COMPOSITE_*), and their phase. */
    bool     composite;
    uint8_t  artefacts;
    bool     red;
    /* Each six-bit colour on each monitor (PANEL_RGB and on): as RGB565,
     * and its guns' brightnesses (panel_bright), which the views blend;
     * and a brightness back to the gun that gives it, as RGB565 with all
     * three alike. */
    uint16_t flat[PANEL_COLOURS][64];
    uint8_t  bright[PANEL_COLOURS][64][3];
    uint16_t code[256];
    /* The frame line at the panel's top row: negative where the field's
     * first line is lower down. Kept while a frame has no active line. */
    int      top;
    /* Each row as last planned: its line's hash, 0 for a black row. */
    bool     valid;
    uint32_t hash[COCO3_PANEL_H];
    /* Scratch for panel_row, a line's ticks, here rather than on core
     * 1's 2 KB stack. */
    uint8_t  px[COCO3_VIDEO_WIDTH];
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

/* What panel_row draws from, for a screenshot too (shot.h): the frame's
 * line at panel row y, NULL for a black row; its ticks into p->px, by
 * six-bit colour, and the set they are of, PANEL_RGB and on; and a
 * composite monitor's artefacts over `out`, from those ticks. */
const video_line_t *panel_line(const panel_t *p, const video_frame_t *f, unsigned y);
unsigned panel_ticks(panel_t *p, const video_frame_t *f, const video_line_t *l);
void panel_artefacts(const panel_t *p, const video_line_t *l, uint16_t out[COCO3_PANEL_W]);

/* The brightness, 0-255, that the panel gives a gun: what the views blend.
 * Not for a hot path: panel_init makes the tables with it. */
uint8_t panel_bright(uint8_t gun);

/* Choose the view; the next plan sends every row. */
void panel_set_view(panel_t *p, unsigned view);
const char *panel_view_name(unsigned view);

/* Choose the monitor (composite.h); the next plan sends every row if
 * anything changes. */
void panel_set_video(panel_t *p, bool composite, unsigned artefacts, bool red);

/* Force the next plan to send every row. */
static inline void panel_invalidate(panel_t *p) { p->valid = false; }

#endif /* PICO_COCO3_PANEL_H */
