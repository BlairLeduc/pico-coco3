/* dskio.h — disk images in /coco/disks/ on the card (design.md §6 M7,
 * M10), pico-coco's dskio.h (CoCo §12.4) cut to M7, from pico-oric's
 * discio.h.
 *
 * The WD1793 in the core knows each drive's type and holds one raw
 * track; when a command needs another, or has written to the one it
 * holds, it posts a request (wd1793.h) and waits, busy, as a drive does
 * while its head settles. This serves it from the image, held whole in
 * the PSRAM since it went in (dskimg.h): the written track's sectors
 * taken back, then the wanted track built from the image's sectors, or
 * an unformatted one where the image has none. Core 0 serves its own
 * requests between two fields (core0.c), in about a millisecond, with
 * no card in the way and no wait for core 1 (design.md §6 M10).
 *
 * The images live after the guest's RAM, a slot a drive, reached only
 * past the XIP cache (board.h's BOARD_PSRAM_NOCACHE), so neither serving
 * a track nor putting one back evicts the guest's lines
 * (hardware-notes.md §9.3). What a track written changed goes back to the card later, on
 * core 1: once the drives have been quiet for DSKIO_QUIET_US, a few
 * pieces a turn (dskio_idle); and all of it when the menu opens
 * (dskio_flush) and when the disk comes out (dskio_insert). A power cut
 * loses what has not gone back, and one while a piece goes back leaves
 * the file part-written, as a floppy is when the power fails during a
 * write. Pieces go back in place, as M7 wrote its tracks; an image made
 * two-sided is rewritten whole, so a cut then can leave it unreadable.
 *
 * Images are JVC, .dsk or .jvc. A file with the read-only attribute is a
 * write-protected disk. A track written beyond the image's end grows
 * it, the tracks between filled with zeros; a side the image does not
 * have makes a one-sided image two-sided (jvc.h).
 *
 * The disks go in at boot from the settings' boot_disk and boot_disk1
 * to boot_disk3 (settings.h), and the menu changes them (design.md §6
 * M8).
 */
#ifndef PICO_COCO3_DSKIO_H
#define PICO_COCO3_DSKIO_H

#include <stdbool.h>
#include <stdint.h>

#include "coco3.h"
#include "config.h"
#include "dirlist.h"
#include "dskimg.h"
#include "jvc.h"
#include "settings.h"

#define DSKIO_DIR  COCO3_DISK_DIR

/* The put-back's pace (dskio_idle): the drives quiet this long first,
 * so that a run of writes goes back after it rather than between them;
 * this many pieces, each a side of a track, a turn of core 1's loop, so
 * that its presents wait tens of milliseconds at most; and a failed card
 * tried again this much later. Estimates (design.md §6 M10). */
#define DSKIO_QUIET_US   500000u
#define DSKIO_PARTS_TURN      4u
#define DSKIO_RETRY_US  5000000u

/* The PSRAM's slots for the images, before core 1 starts: false, and no
 * disk will go in, unless the PSRAM verified and has room after the
 * guest's (design.md §6 M10). */
bool dskio_init(bool psram_ok, uint32_t psram_bytes);

/* The request coco3_disk_request names, put and got, from the images in
 * the PSRAM: core 0's, between two fields, or core 1's while core 0 is
 * parked. False if a drive it names is empty, or the track written is
 * to a write-protected disk, in which case the track read is unformatted
 * (wd_served). One whose track is still on the card, or that writes to
 * an image not all in yet, is left waiting for core 1 (dskio_sdc_load),
 * and true. The time taken is in *us. */
bool dskio_serve(coco3_t *m, uint32_t *us);

/* Core 1's loop, between its other work: once the drives have been quiet
 * for DSKIO_QUIET_US, a few of the pieces written put back on the card,
 * which this mounts. A card that fails is tried again DSKIO_RETRY_US
 * later. Core 1's; never while the menu is open. */
void dskio_idle(void);

/* The folder's images (.dsk and .jvc) and its folders into *l, sorted
 * (dirlist.h): as many as it holds, l->total counting them all. The
 * card must be mounted. False if the folder cannot be read. */
bool dskio_list(const char *dir, dirlist_t *l);
/* Its folders alone, likewise. */
bool dskio_folders(const char *dir, dirlist_t *l);

/* A written track the controller has in hand taken into its image
 * (wd_flush), and every image's changes put back on the card. The card
 * must be mounted, and core 0 waiting. */
void dskio_flush(coco3_t *m);

/* Put an image in a drive, 0 to 3, read whole into the drive's slot;
 * NULL or "" empties it, the changes to the one that was there put back
 * on the card first. An image in
 * another drive is refused, as a disk is in one drive at a time. The
 * card must be mounted, and core 0 waiting or not yet running. m is the
 * machine to tell, or NULL at boot, before it exists. A bare name is in
 * DSKIO_DIR. Returns NULL, or why the disk did not go in: the drive is
 * then empty, unless the card failed to take the changes of the disk
 * already there, which then stays in (dskio_inserted). */
const char *dskio_insert(coco3_t *m, unsigned drive, const char *path);
const char *dskio_inserted(unsigned drive);   /* "" when none           */
bool        dskio_protected(unsigned drive);

/* A new disk for a drive, name.dsk in `dir` (DSKIO_DIR or a folder in
 * it): empty, no tracks at all, for DSKINI to format, as a new floppy
 * is; then put in that drive (pico-coco's; design.md §6 M15). name is
 * the menu's, up to COCO3_MEDIA_NAME_MAX characters; a disk of that name
 * already there is refused. The card must be mounted, and core 0
 * parked. NULL, or why not. dskio_next_name gives the menu its first
 * offer for `dir`, DISKnn, the first number free; "" if none is. */
const char *dskio_new(coco3_t *m, unsigned drive, const char *dir, const char *name);
void        dskio_next_name(const char *dir, char out[COCO3_MEDIA_NAME_MAX + 1]);

/* The drives into a machine just powered on. */
void dskio_attach(coco3_t *m);

/* The settings' boot disks, each put in its drive (dskio_insert, with no
 * machine yet), and where one does not go in, why, as the settings'
 * problem (settingsio_fail). The card must be mounted. Returns the disks
 * in. */
unsigned dskio_boot(const settings_t *set);

/* ---- the CoCo SDC's (sdcio.h, design.md §6 M16) -------------------------
 *
 * Its two drives are the first two here when what is mounted is a disk
 * image that fits, or the first tracks of a hard disk, whose other
 * sectors stay on the card (dskio_sdc_hard). All core 1's, while the
 * guest runs: the guest has a command posted then, and its own disk
 * controller at rest.
 *
 * An image by the CoCo SDC's rules (dskimg_open_sdc) into its drive, as
 * dskio_insert with no machine to tell.
 *
 * It goes in with its first DSKIO_PIECE alone, so that a mount takes no
 * longer for a long image (M19). The rest is read behind it, a piece a
 * turn of core 1's loop (dskio_sdc_load), and what is asked for before
 * then at once (dskio_sdc_need). A write waits for all of it, so an image
 * with changes to put back is always whole. The card must be mounted for
 * these.
 *
 * A logical sector (dskimg.h), and the file's bytes as they are: how many
 * were copied, 0 at the end. */
const char *dskio_sdc_insert(unsigned drive, const char *path);
/* Bytes [at, at + len) of its image in the PSRAM. False if the card
 * failed. */
bool     dskio_sdc_need(unsigned drive, uint32_t at, uint32_t len);
/* Whether some of it is still to come; whether there is a piece to read
 * now; it read, false if the card
 * failed; and the card given up for DSKIO_RETRY_US, in which the WD1793's
 * tracks not yet read are unformatted ones. */
bool     dskio_sdc_loading(unsigned drive);
bool     dskio_sdc_load_due(void);
bool     dskio_sdc_load(void);
void     dskio_sdc_load_later(void);
bool     dskio_sdc_hard(unsigned drive);
bool     dskio_sdc_sdf(unsigned drive);
/* What the guest has written put back on the card, which must be mounted.
 * False if it failed. */
bool     dskio_sdc_flush(unsigned drive);
lsn_t    dskio_lsn_read(unsigned drive, uint32_t lsn, bool one_side, uint8_t buf[256]);
lsn_t    dskio_lsn_write(unsigned drive, uint32_t lsn, bool one_side, const uint8_t buf[256]);
uint32_t dskio_image_size(unsigned drive);
uint32_t dskio_image_read(unsigned drive, uint32_t at, uint8_t *to, uint32_t len);

/* COCO3_SDC_FIFO bytes of the PSRAM after the images, past the cache, for
 * the cartridge's answers; NULL without it. */
uint8_t *dskio_sdc_fifo(void);

/* DSKIO_PIECE bytes of SRAM the card can read whole sectors into: core
 * 1's until it next calls anything here. */
#define DSKIO_PIECE 4096u
uint8_t *dskio_piece(void);

/* Tracks read and written since boot, written tracks no image could
 * keep, requests failed and the longest served, the pieces put back on the card and those still to go, and the
 * times the card failed one, for the heartbeat. */
uint32_t dskio_tracks(bool written);
uint32_t dskio_lost(void);
uint32_t dskio_failed(void);
uint32_t dskio_longest_us(void);
uint32_t dskio_put_back(void);
uint32_t dskio_to_put_back(void);
uint32_t dskio_back_failed(void);

#endif /* PICO_COCO3_DSKIO_H */
