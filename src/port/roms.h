/* roms.h — Super Extended Color BASIC off the card (design.md §2, §6 M5;
 * CoCo D10).
 *
 * The CoCo 3's one 32 KB image, found in /coco/roms/, the directory
 * pico-coco reads (the owner, 2026-12-05), by its SHA-1 whatever the
 * file is called; an image after a header of up to 256 bytes, as some
 * tools write it, is found by its last 32 KB. None is shipped. Core 1
 * only, with the guest not yet started.
 */
#ifndef PICO_COCO3_ROMS_H
#define PICO_COCO3_ROMS_H

#include <stdbool.h>
#include <stdint.h>

#include "config.h"

#define ROMS_DIR "/coco/roms"

typedef enum {
    ROMS_NO_CARD,      /* the slot is empty                          */
    ROMS_NO_VOLUME,    /* a card, but no FAT volume on it             */
    ROMS_NOT_FOUND,    /* no file there has the image                 */
    ROMS_FOUND,
} roms_state_t;

typedef struct {
    roms_state_t state;
    int      fresult;              /* the mount's FRESULT              */
    unsigned looked;               /* files of a plausible size hashed */
    char     name[256];            /* the file it came from (FF_MAX_LFN) */
    uint32_t us;                   /* the whole job                    */
} roms_report_t;

/* Mount, look, load and unmount. */
void roms_load(uint8_t rom[COCO3_ROM_SIZE], roms_report_t *r);

const char *roms_state_str(roms_state_t s);

#endif /* PICO_COCO3_ROMS_H */
