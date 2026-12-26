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

/* A write that moved the picture within a line: in a cycle begun `at`
 * ticks after the line's HS fall, register `reg` took `v`. The registers
 * are the palette's sixteen and the mode's, as the line keeps them. When
 * each reaches the picture is config.h's COCO3_VIDEO_LAG_*, from a
 * photograph of the chip (design.md §7): XRoar, the oracle elsewhere,
 * draws a write at once and the border's only at the VB point. A palette
 * register read is kept too, with the value it has, for the mark that
 * leaves (M24). */
#define VIDEO_R_PALETTE  0u    /* 0-15                                    */
#define VIDEO_R_INIT0   16u
#define VIDEO_R_VMODE   17u
#define VIDEO_R_VRES    18u
#define VIDEO_R_BORDER  19u    /* BRDR, in the GIME's modes               */
#define VIDEO_R_PB      20u
#define VIDEO_R_SAM_V   21u
#define VIDEO_REGS      22u

typedef struct {
    uint16_t at : 15;
    uint16_t slow : 1;          /* the CPU at 0.89 MHz: `at` has
                                 * COCO3_VIDEO_SLOW_TICKS added, and a
                                 * palette register's mark is longer      */
    uint8_t  reg, v;
} video_change_t;

typedef struct {
    uint8_t kind;
    uint8_t border;             /* six bits, latched at the VB point      */
    /* The mode as the line is drawn: INIT0, VMODE, VRES, the VDG bits the
     * GIME snooped from $FF22, and the SAM's V. */
    uint8_t init0, vmode, vres, pb, sam_v;
    uint8_t row;                /* the character row counter, 0-15        */
    bool    lower;              /* the lower half of the CoCo 1/2's
                                 * semigraphics blocks (coco3.c)          */
    bool    blink;              /* the timer's flip, for blinking text    */
    uint8_t nbytes;             /* the bytes fetched, in fetch order      */
    uint8_t nchg;               /* the writes within it, in time order    */
    /* The part's (gime.h): where the active area starts, in ticks from the
     * line's HS fall, and which it is, for a palette register's mark. */
    uint8_t start;
    bool    y1987;
    uint8_t palette[16];
    uint8_t data[COCO3_VIDEO_LINE_BYTES];
    /* Where its writes are in the frame's chg; last, so that a line's
     * hash (panel.c) is of what it shows, not where that is kept. The
     * state above is the line's as it began. */
    uint16_t chg0;
} video_line_t;

/* A field's lines, from the one where the vertical sync ends, and the
 * writes within them, which in a 60 Hz field begin where its lines end. */
#define VIDEO_CHANGES_60                                                               \
    (COCO3_VIDEO_CHANGES + (COCO3_FRAME_LINES - COCO3_FRAME_LINES_60) *                \
                               sizeof(video_line_t) / sizeof(video_change_t))
typedef struct {
    uint16_t       lines;       /* how many were reached                  */
    uint32_t       field;       /* the machine's field count at its start */
    uint16_t       nchg;        /* chg's entries in use                   */
    bool           tall;        /* a 50 Hz field's: chg_50 is the pool    */
    union {
        struct {
            video_line_t   line[COCO3_FRAME_LINES];
            video_change_t chg_50[COCO3_VIDEO_CHANGES];
        };
        struct {
            video_line_t   line_60[COCO3_FRAME_LINES_60];
            video_change_t chg_60[VIDEO_CHANGES_60];
        };
    };
} video_frame_t;

static inline unsigned video_pool_size(const video_frame_t *f) {
    return f->tall ? COCO3_VIDEO_CHANGES : (unsigned)VIDEO_CHANGES_60;
}

static inline video_change_t *video_pool(video_frame_t *f) {
    return f->tall ? f->chg_50 : f->chg_60;
}

/* A line's writes, in the frame that holds it. */
static inline const video_change_t *video_changes(const video_frame_t *f, const video_line_t *l) {
    if (!l->nchg || l->chg0 + l->nchg > f->nchg) return (const video_change_t *)0;
    return &(f->tall ? f->chg_50 : f->chg_60)[l->chg0];
}

/* The pixel clock's points that frame a line, by the mode (XRoar's '86
 * tables): the active area's ticks (512 or 640) and the bytes a line
 * fetches. */
unsigned video_active_ticks(const video_line_t *l);
unsigned video_line_bytes(uint8_t init0, uint8_t vmode, uint8_t vres, uint8_t pb,
                          uint8_t sam_v);

/* The character row counter's mask: a row ends when the counter's
 * masked bits are all set: by LPR in the GIME's modes, and in the CoCo
 * 1/2's by the SAM's V in graphics, the same always in text. The next row
 * counts from 0 in the first, from VSC in the second (design.md §7, M24). */
unsigned video_rowmask(uint8_t init0, uint8_t vmode, uint8_t pb, uint8_t sam_v);

/* The address a row of the picture moves on by: 256 with HVEN, else the
 * row's bytes, but 16 for a row of 20 (design.md §7). */
unsigned video_stride(uint8_t init0, uint8_t vmode, uint8_t vres, uint8_t pb, uint8_t sam_v,
                      uint8_t hoff);

/* The address of the row after the one at `b`, by that stride. Where bits
 * 3-7 of `b` are 11011 the adder's carry into bit 8 is wrong: missed by
 * the 1986 GIME in rows of 40 bytes, and made by the 1987, which mends
 * that, in rows of 32 (design.md §7). */
uint32_t video_next_row(uint32_t b, unsigned stride, bool y1987);

/* Where a line's COCO3_VIDEO_WIDTH ticks begin, from its HS fall: they
 * are centred on its active area. */
unsigned video_window_tick(const video_line_t *l);

/* The line's COCO3_VIDEO_WIDTH pixels, six-bit colours, centred on its
 * active area, with the l->nchg writes at `chg` (video_changes). */
void video_render(const video_line_t *l, const video_change_t *chg,
                  uint8_t out[COCO3_VIDEO_WIDTH]);

/* The six-bit colour as an RGB monitor shows it: RGBrgb, each gun's two
 * bits a level of four, as measured off the scope photographs in Tandy's
 * Service Manual: 0, 0.29, 0.69 and 1 of the swing (design.md §7). */
static inline void video_rgb(uint8_t c, uint8_t *r, uint8_t *g, uint8_t *b) {
    static const uint8_t lv[4] = { 0, 75, 176, 255 };
    *r = lv[((c >> 4) & 2u) | ((c >> 2) & 1u)];
    *g = lv[((c >> 3) & 2u) | ((c >> 1) & 1u)];
    *b = lv[((c >> 2) & 2u) | (c & 1u)];
}

#endif /* PICO_COCO3_VIDEO_H */
