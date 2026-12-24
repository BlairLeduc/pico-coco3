/* dskimg.h — a disk image held whole in memory (design.md §6 M10).
 *
 * The file's bytes as they are on the card, header and all, in a buffer
 * the caller gives: on the board a slot of the PSRAM reached past the
 * XIP cache, on the host an array. A track the controller wants is built
 * from it (mfmdisk.h), and a track it has written is taken back into it,
 * by the rules the card's image followed before it (jvc.h): a write past
 * the end grows the image, the bytes between zeros, and a write to the
 * second side of a one-sided image makes it two-sided.
 *
 * What a write changed is remembered a side of a track at a time, and
 * the header apart, until the port has put it back on the card
 * (dskimg_next, dskimg_clean). The port writes from where the file ends,
 * if that is before the side, so the file grows as the image did.
 */
#ifndef PICO_COCO3_DSKIMG_H
#define PICO_COCO3_DSKIMG_H

#include <stdbool.h>
#include <stdint.h>

#include "config.h"
#include "jvc.h"

/* The longest image: a header, and both sides of every track the heads
 * reach, each side the most a track holds. */
#define DSKIMG_MAX \
    (JVC_HEADER_MAX + COCO3_DISK_TRACKS_MAX * 2u * COCO3_DISK_TRACK_DATA_MAX)

/* Sides of tracks that may need putting back, and the header. */
#define DSKIMG_SIDES (COCO3_DISK_TRACKS_MAX * 2u)
#define DSKIMG_HEAD  DSKIMG_SIDES   /* dskimg_next's number for the header */

typedef struct {
    uint8_t   *data;       /* the file's bytes, DSKIMG_MAX of room      */
    uint32_t   size;       /* the file's length                         */
    jvc_geom_t geom;
    uint8_t    dirty[(DSKIMG_SIDES + 1u + 7u) / 8u];
    uint32_t   ndirty;
} dskimg_t;

/* An image of `size` bytes already in data, its shape g (jvc_parse);
 * nothing to put back. */
void dskimg_open(dskimg_t *d, uint8_t *data, uint32_t size, const jvc_geom_t *g);

/* Side h of track c into the controller's raw track, or an unformatted
 * one where the image has none. scratch holds COCO3_DISK_TRACK_DATA_MAX
 * bytes: the side is copied into it first, as the PSRAM is slow to read
 * a byte at a time. */
void dskimg_get(const dskimg_t *d, unsigned h, unsigned c, uint8_t *trk, uint8_t *scratch);

/* The sectors of a written track, side h of track c, into the image.
 * Returns how many the image kept: 0 when the track holds none of its
 * shape (the write is then lost, as the card's image lost it). */
unsigned dskimg_put(dskimg_t *d, unsigned h, unsigned c, const uint8_t *trk, uint8_t *scratch);

/* The image as the CoCo SDC's logical sectors (sdc.h): 256 bytes each,
 * from the end of the header, whatever the shape. one_side counts them
 * as if a two-sided image had its first side alone. False past the end of
 * the image, which a write does not grow; a last sector cut short reads
 * as zeros, and is filled out by a write. */
bool dskimg_lsn_read(const dskimg_t *d, uint32_t lsn, bool one_side, uint8_t buf[256]);
bool dskimg_lsn_write(dskimg_t *d, uint32_t lsn, bool one_side, const uint8_t buf[256]);

/* The first part to put back, from `from` (0 to start): a side's number
 * (c * sides + h) or DSKIMG_HEAD, with the bytes [*at, *at + *len) of the
 * image that hold it. False when none is left from there. */
bool dskimg_next(const dskimg_t *d, unsigned from, unsigned *part, uint32_t *at, uint32_t *len);

/* A part about to be put back, or one to put back again: when the card
 * fails it, or when the image may change while it goes (dskio.c cleans
 * it first, so a write meanwhile marks it again). */
void dskimg_clean(dskimg_t *d, unsigned part);
void dskimg_mark(dskimg_t *d, unsigned part);

#endif /* PICO_COCO3_DSKIMG_H */
