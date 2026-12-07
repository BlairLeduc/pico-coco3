/* roms.h — Super Extended Color BASIC off the card (design.md §2, §6 M5;
 * CoCo D10), and Disk BASIC 1.1 beside it (§6 M7).
 *
 * The CoCo 3's one 32 KB image, found in /coco/roms/, the directory
 * pico-coco reads (the owner, 2026-12-05), by its SHA-1 whatever the
 * file is called; an image after a header of up to 256 bytes, as some
 * tools write it, is found by its last 32 KB. Disk BASIC 1.1, the RS-DOS
 * controller's 8 KB (coco3_disk_rom_sha1), is looked for in the same
 * directory, a file of exactly its size; without it the port is empty.
 * So are the other cartridges' images the port knows by SHA-1
 * (cart_images, design.md §6 M14): the Orchestra-90's, the RS-232 pak's
 * and the Speech/Sound Cartridge's two, whose names are noted for
 * carts_load to read when a slot is given one. None is shipped. Core 1
 * only, with the guest not yet started.
 */
#ifndef PICO_COCO3_ROMS_H
#define PICO_COCO3_ROMS_H

#include <stdbool.h>
#include <stdint.h>

#include "cart.h"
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
    /* Each cartridge image found, and its file; CART_IMG_DISK's bytes
     * are read in as well. */
    bool     img_found[CART_IMGS];
    char     img_name[CART_IMGS][256];
    uint32_t us;                   /* the whole job                    */
} roms_report_t;

/* Mount, look, load and unmount. */
void roms_load(uint8_t rom[COCO3_ROM_SIZE], uint8_t disk[COCO3_DISK_ROM_SIZE], roms_report_t *r);

const char *roms_state_str(roms_state_t s);

#endif /* PICO_COCO3_ROMS_H */
