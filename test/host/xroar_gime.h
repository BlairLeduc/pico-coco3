/* xroar_gime.h — XRoar's GIME behind a plain interface, for the picture
 * oracle (design.md §6 M4).
 *
 * xroar_gime.c is the only file that includes XRoar's headers; it is
 * compiled against the pinned checkout tools/trace/build-xroar.sh makes,
 * with XRoar's tcc1014.c, font-gime.c, events.c and portalib's
 * delegate.c, and linked only into test_video_oracle (D2, D8). Nothing of
 * XRoar is in this tree.
 *
 * The GIME runs alone, with no CPU: a register write is a bus cycle of
 * its own, and time passes a cycle at a time between writes. Video RAM is
 * the caller's 512 KB, read as XRoar's coco3.c reads it.
 */
#ifndef PICO_COCO3_XROAR_GIME_H
#define PICO_COCO3_XROAR_GIME_H

#include <stdbool.h>
#include <stdint.h>

#define XG_LINE_TICKS 912u   /* XRoar's tSL                               */
#define XG_LINES      320u   /* enough for a field at 50 Hz              */

/* A field as XRoar's GIME drew it: line 0 is the one whose VB point is
 * the FS fall, each line XG_LINE_TICKS six-bit colours from the HS fall. */
typedef struct {
    unsigned lines;
    unsigned aa_x, aa_w;     /* the active area's tick and width          */
    uint8_t  px[XG_LINES][XG_LINE_TICKS];
    uint8_t  burst[XG_LINES];   /* 0 none, 1 normal, 2 inverted            */
} xg_field_t;

/* A 1986 GIME, reset, over `ram` (512 KB). */
void xg_open(const uint8_t *ram, bool y1987);
void xg_close(void);

/* The monitor a composite one, for which MOCH leaves greys. */
void xg_set_composite(bool on);

/* XRoar's character ROM, 128 characters of 12 rows. */
const uint8_t *xg_font(void);

/* A CPU write: one bus cycle at the current rate. */
void xg_write(uint16_t a, uint8_t v);

/* Runs `ticks` more of the 14.31818 MHz clock, or a little more. */
void xg_run_ticks(unsigned ticks);

/* Runs until `n` more fields have begun, then gives the last complete
 * one. */
const xg_field_t *xg_run_fields(unsigned n);

#endif /* PICO_COCO3_XROAR_GIME_H */
