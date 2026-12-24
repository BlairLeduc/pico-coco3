/* xroar_render.h — XRoar's composite renderers, a line at a time, for the
 * composite oracle (test_composite_oracle.c, design.md §6 M18).
 *
 * pico-coco's driver, set up as XRoar's coco3.c sets up a CoCo 3. As
 * xroar_gime.h: the oracle sees only this header, and xroar_render.c is
 * compiled with XRoar's include paths and linked with its vo_render.c
 * and what that needs from the pinned checkout (D2, D8).
 */
#ifndef PICO_COCO3_XROAR_RENDER_H
#define PICO_COCO3_XROAR_RENDER_H

#include <stdint.h>

/* XRoar's renderers (its -ccr), as the oracle uses them. */
typedef enum { XR_CCR_NONE, XR_CCR_SIMPLE, XR_CCR_5BIT } xr_ccr_t;

/* One line of the GIME's 912 six-bit ticks (xroar_gime.h) through XRoar's
 * renderer: the active area at tick `aa_x`, `aa_w` ticks wide; `burst`
 * as XRoar's GIME gives it, 0 none, 1 normal, 2 inverted; the TV input
 * KBRW (`krbw` 0) or KRBW (1). The 640 ticks centred on the active area
 * come back as R, G, B. The set has
 * composite.c's brightness, not XRoar's, and has its colour killer on. Its 2-bit and
 * 5-bit renderers ignore an inverted burst, which its two simulating ones
 * decode with every hue half way round (ntsc.c's boff), so here the set's
 * hue is turned by 180 degrees and the phase swapped, the same thing. */
void xr_render_line(xr_ccr_t ccr, int krbw, unsigned burst, const uint8_t line[912],
                    unsigned aa_x, unsigned aa_w, uint8_t out[640][3]);

#endif /* PICO_COCO3_XROAR_RENDER_H */
