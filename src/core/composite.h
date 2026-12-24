/* composite.h — the GIME's picture on a composite monitor (design.md §6
 * M18).
 *
 * The GIME's composite output is not its RGB one encoded: a palette
 * register's six bits are there an intensity (bits 5-4) and a hue (bits
 * 3-0), 0 a grey, so the same register shows another colour. VMODE's
 * MOCH drops the colour burst, and the picture is in greys; its BPI
 * inverts the burst, which turns every hue half way round.
 *
 * Black and white side by side show artefact colours as well: a 320- or
 * 256-wide mode's pixel is half a cycle of the subcarrier. The two ways
 * to draw them, and their colours, are pico-coco's (its mc6847.c, CoCo
 * §9.5), which are XRoar's 2-bit and 5-bit renderers. The phase says
 * which colour is which, and BPI swaps it: Super Extended BASIC does so
 * when F1 is held through a reset (design.md §7).
 *
 * A 640-wide mode's pixels, a quarter of a cycle, are given their own
 * colours alone: neither renderer of XRoar's colours them.
 */
#ifndef PICO_COCO3_COMPOSITE_H
#define PICO_COCO3_COMPOSITE_H

#include <stdbool.h>
#include <stdint.h>

#include "config.h"

/* How the artefacts are drawn, as the settings number them. */
#define COMPOSITE_OFF     0u
#define COMPOSITE_SIMPLE  1u   /* a pair of pixels at a time              */
#define COMPOSITE_FULL    2u   /* each by the five about it               */
#define COMPOSITE_HOWS    3u

/* VMODE's bits, $FF98. */
#define COMPOSITE_BPI     0x20u
#define COMPOSITE_MOCH    0x10u

/* The 64 colours, each gun 0-255, for a line of this VMODE. */
const uint8_t (*composite_guns(uint8_t vmode))[3];

/* The artefacts of a line of six-bit colours, two ticks a pixel, drawn
 * over `out`, which has the line in its own colours: only pixels the
 * artefacts colour are changed. `left` and `right` are the colours
 * beside the line's ends; `red` is the phase where, with BPI clear, the
 * right-hand pixel of an even pair alone is red, else blue. Nothing is
 * drawn with MOCH set: a set without a burst decodes no colour. */
void composite_artefacts(const uint8_t px[COCO3_VIDEO_WIDTH], uint8_t vmode, unsigned how,
                         bool red, uint8_t left, uint8_t right, uint16_t out[COCO3_PANEL_W]);

#endif /* PICO_COCO3_COMPOSITE_H */
