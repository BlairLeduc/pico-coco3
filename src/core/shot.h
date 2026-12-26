/* shot.h — a screenshot as a BMP file (design.md §6, Screenshots).
 *
 * For a computer's display, so not the panel's 320 pixels, whose blends
 * suit the panel alone (panel.h): every tick of the GIME's pixel clock is
 * a pixel, 640 a line, and each line is two rows, near a monitor's shape.
 * 240 lines about the middle of the active area, which hold the tallest,
 * 225. The colours are those of the monitor set, with a composite one's
 * artefacts, which are 320 a line.
 *
 * Eight bits a pixel, by a table: a third of the bytes of 24, and the
 * guest waits while the card takes them. An RGB monitor's table is the
 * GIME's 64 colours. A composite one's is its three sets of 64
 * (composite.h) and then the artefacts' colours, added as they are met, so
 * the header is whole only after the last row. The header is padded to
 * whole sectors, which the card takes fastest; the format gives the
 * pixels' place, so any reader finds them. Rows are stored bottom-up.
 *
 * Adapted from pico-jupiter-ace's shot.c. No allocation: the caller owns
 * every buffer.
 */
#ifndef PICO_COCO3_SHOT_H
#define PICO_COCO3_SHOT_H

#include <stdbool.h>
#include <stdint.h>

#include "config.h"
#include "panel.h"
#include "video.h"

#define SHOT_W      COCO3_VIDEO_WIDTH
#define SHOT_LINES  240u
#define SHOT_H      (2u * SHOT_LINES)
#define SHOT_HEAD   1536u
#define SHOT_BYTES  (SHOT_HEAD + SHOT_W * SHOT_H)

/* The files' names, SHOTnnnn.BMP, from 0001 to SHOT_LAST. */
#define SHOT_LAST   9999u

typedef struct {
    uint8_t *head;      /* SHOT_HEAD bytes, the caller's              */
    unsigned colours;   /* in its table                               */
} shot_t;

/* The header, for the monitor `p` is set to. */
void shot_begin(shot_t *s, uint8_t head[SHOT_HEAD], const panel_t *p);

/* Line y of the picture, 0 to SHOT_LINES - 1 from the top, as `p` places
 * `f` (panel_plan). The file has it twice. May add to the header's table. */
void shot_line(shot_t *s, panel_t *p, const video_frame_t *f, unsigned y,
               uint16_t scratch[2][COCO3_PANEL_W], uint8_t out[SHOT_W]);

/* n from a name SHOTnnnn.BMP, in either case, or 0 for any other name. */
unsigned shot_index(const char *name);

#endif /* PICO_COCO3_SHOT_H */
