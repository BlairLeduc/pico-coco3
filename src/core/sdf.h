/* sdf.h — the CoCo SDC's SDF disk images (design.md §6 M17): a floppy's
 * tracks as they are on the disk, for those that are not 18 sectors of
 * 256 bytes, or not by the rules.
 *
 * From the CoCo SDC User Guide v4, chapter 6: a header of 512 bytes, then
 * a record of 6,656 for each track, side by side within a cylinder. A
 * record is a table of up to 31 sectors in 256 bytes, the track's 6,250
 * bytes (mfmdisk.h's), and 150 unused. A single-density byte is there
 * twice, so that a track is as long in either.
 *
 * The table says where the sectors are: one with an ID inside another's
 * data cannot be found by reading the track. Its places are of the first
 * byte after a mark; but the converter's single-density IDs are one byte
 * earlier, at the mark's second half, and both are taken.
 *
 * It says too which CRCs are bad, and a sector is bad here if its bytes
 * agree: the converter marks a whole track so where the disk's reader took
 * the first sync byte for $14, though every CRC in it is good (KIDWRITE's
 * track 0, whose sector 19 its protection wants; design.md §7).
 */
#ifndef PICO_COCO3_SDF_H
#define PICO_COCO3_SDF_H

#include <stdbool.h>
#include <stdint.h>

#include "config.h"
#include "mfmdisk.h"

#define SDF_HEAD        512u
#define SDF_TRACK       6656u
#define SDF_TABLE       256u    /* a record's, before its track */
#define SDF_SECTORS     31u
#define SDF_MAX         (SDF_HEAD + COCO3_DISK_TRACKS_MAX * 2u * SDF_TRACK)
#define SDF_PARSE_LEN   8u

/* Whether a file that begins so is one. */
bool sdf_is(const uint8_t head[4]);

/* Its shape, from its first SDF_PARSE_LEN bytes and its length. NULL, or
 * why it is refused. */
const char *sdf_parse(const uint8_t *head, uint32_t size, uint8_t *tracks, uint8_t *sides,
                      bool *protect);

static inline uint32_t sdf_size(unsigned tracks, unsigned sides) {
    return SDF_HEAD + (uint32_t)tracks * sides * SDF_TRACK;
}

/* Bytes [at, at + n) of a new image, unformatted. */
void sdf_blank(uint8_t *p, uint32_t at, uint32_t n, unsigned tracks, unsigned sides);

/* A record's table as mfm_sector_t's, which count from the track's first
 * byte; how many. A sector out of the track is left out. */
unsigned sdf_table_get(const uint8_t table[SDF_TABLE], const uint8_t *trk,
                       mfm_sector_t out[COCO3_DISK_SECTORS_MAX]);
/* And back. */
void sdf_table_put(uint8_t table[SDF_TABLE], const mfm_sector_t *sec, unsigned n);

/* The sectors of a track the guest has just formatted, in the density it
 * was written in, their CRCs looked at. */
unsigned sdf_index(const uint8_t *trk, bool fm, mfm_sector_t out[COCO3_DISK_SECTORS_MAX]);

/* A sector's data field's CRC, over its mark and `size` bytes, as it
 * should be. */
uint16_t sdf_data_crc(const uint8_t *trk, const mfm_sector_t *s);

#endif /* PICO_COCO3_SDF_H */
