/* video.h — the GIME's picture (design.md §3, §6 M4).
 *
 * As pico-coco's VDG (CoCo §9.1), there is no decoded framebuffer: the
 * machine keeps, for each line of a field, what the GIME needs to draw
 * it (the mode, the palette, the border and the bytes it fetched), and
 * a line is drawn from that when it is shown. coco3.c fills a frame as
 * the lines pass, at the points XRoar 1.13's tcc1014.c draws them (the
 * oracle, D2, D8): a line's bytes are read at its horizontal-border
 * point, where XRoar renders its active area.
 *
 * A line is drawn as the GIME's pixel clock has it, a tick a pixel, over
 * 640 ticks centred on its active area: all of a 640-wide mode's, and a
 * 512-wide mode's with 64 ticks of border each side. Each pixel is a
 * six-bit palette colour. The presenter takes two ticks to a panel pixel
 * (design.md §3, D11).
 *
 * Every field is plain data, so a frame copies whole.
 */
#ifndef PICO_COCO3_VIDEO_H
#define PICO_COCO3_VIDEO_H

#include <stdbool.h>
#include <stdint.h>

#include "config.h"

/* A line of the frame. */
#define VIDEO_NONE    0u   /* not drawn: before the first sync ended      */
#define VIDEO_BORDER  1u   /* the border's colour throughout              */
#define VIDEO_ACTIVE  2u   /* the picture, between borders                */

typedef struct {
    uint8_t kind;
    uint8_t border;             /* six bits, latched at the VB point      */
    /* The mode as the line is drawn: INIT0, VMODE, VRES, the VDG bits the
     * GIME snooped from $FF22, and the SAM's V. */
    uint8_t init0, vmode, vres, pb, sam_v;
    uint8_t row;                /* the character row counter, 0-15        */
    uint8_t rowmask;            /* the row count's mask, for underline    */
    bool    blink;              /* the timer's flip, for blinking text    */
    uint8_t nbytes;             /* the bytes fetched, in fetch order      */
    uint8_t palette[16];
    uint8_t data[COCO3_VIDEO_LINE_BYTES];
} video_line_t;

/* A field's lines, from the one where the vertical sync ends. */
typedef struct {
    uint16_t     lines;         /* how many were reached                  */
    uint32_t     field;         /* the machine's field count at its start */
    video_line_t line[COCO3_FRAME_LINES];
} video_frame_t;

/* The pixel clock's points that frame a line, by the mode (XRoar's '86
 * tables): the active area's ticks (512 or 640) and the bytes a line
 * fetches. */
unsigned video_active_ticks(const video_line_t *l);
unsigned video_line_bytes(uint8_t init0, uint8_t vmode, uint8_t vres, uint8_t pb,
                          uint8_t sam_v);

/* The character row counter's mask: a row ends when the counter's
 * masked bits are all set (XRoar's rowmask; LPR's in the GIME's modes,
 * the SAM's V or VSC's in the CoCo 1/2's). */
unsigned video_rowmask(uint8_t init0, uint8_t vmode, uint8_t pb, uint8_t sam_v, uint8_t vsc);

/* The address a row of the picture moves on by: 256 with HVEN, else the
 * row's bytes. */
unsigned video_stride(uint8_t init0, uint8_t vmode, uint8_t vres, uint8_t pb, uint8_t sam_v,
                      uint8_t hoff);

/* The line's COCO3_VIDEO_WIDTH pixels, six-bit colours, centred on its
 * active area. */
void video_render(const video_line_t *l, uint8_t out[COCO3_VIDEO_WIDTH]);

/* The six-bit colour as an RGB monitor shows it: RGBrgb, each gun's two
 * bits a level of four, in the ratio of the voltages XRoar cites as
 * measured, 0, 1, 1.6 and 2 V, white at full (design.md §7). */
static inline void video_rgb(uint8_t c, uint8_t *r, uint8_t *g, uint8_t *b) {
    static const uint8_t lv[4] = { 0, 128, 204, 255 };
    *r = lv[((c >> 4) & 2u) | ((c >> 2) & 1u)];
    *g = lv[((c >> 3) & 2u) | ((c >> 1) & 1u)];
    *b = lv[((c >> 2) & 2u) | (c & 1u)];
}

#endif /* PICO_COCO3_VIDEO_H */
