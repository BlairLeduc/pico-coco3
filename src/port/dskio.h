/* dskio.h — disk images in /coco/disks/ on the card (design.md §6 M7),
 * pico-coco's dskio.h (CoCo §12.4) cut to M7, from pico-oric's discio.h.
 *
 * The WD1793 in the core knows each drive's type and holds one raw
 * track; when a command needs another, or has written to the one it
 * holds, it posts a request (wd1793.h) and waits, busy, as a drive does
 * while its head settles. This serves it from the image file: the
 * written track's sectors put back, then the wanted track built from the
 * image's sectors (jvc.h, mfmdisk.h), or an unformatted one where the
 * image has none. Core 1 only, with core 0 waiting at a field boundary
 * (core0.c): card latency can outlast the field (hardware-notes.md
 * §7.1).
 *
 * Images are JVC, .dsk or .jvc. A file with the read-only attribute is a
 * write-protected disk. A track written beyond the image's end grows
 * the file, the tracks between filled with zeros; a side the image does
 * not have makes a one-sided image two-sided (jvc.h).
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
#include "jvc.h"
#include "settings.h"

#define DSKIO_DIR  COCO3_DISK_DIR

/* The request coco3_disk_request names, put and got: mounts the card,
 * does the work and unmounts. False if the card failed it, in which case
 * the track read is unformatted and the track written is lost
 * (wd_served). The time taken is in *us. */
bool dskio_serve(coco3_t *m, uint32_t *us);

/* The folder's images (.dsk and .jvc) and its folders into *l, sorted
 * (dirlist.h): as many as it holds, l->total counting them all. The
 * card must be mounted. False if the folder cannot be read. */
bool dskio_list(const char *dir, dirlist_t *l);

/* A written track the controller has in hand put back now (wd_flush).
 * The card must be mounted, and core 0 waiting. */
void dskio_flush(coco3_t *m);

/* Put an image in a drive, 0 to 3; NULL or "" empties it. An image in
 * another drive is refused, as a disk is in one drive at a time. The
 * card must be mounted, and core 0 waiting or not yet running. m is the
 * machine to tell, or NULL at boot, before it exists. A bare name is in
 * DSKIO_DIR. Returns NULL, or why the disk did not go in, and the drive
 * is then empty. */
const char *dskio_insert(coco3_t *m, unsigned drive, const char *path);
const char *dskio_inserted(unsigned drive);   /* "" when none           */
bool        dskio_protected(unsigned drive);

/* The drives into a machine just powered on. */
void dskio_attach(coco3_t *m);

/* The settings' boot disks, each put in its drive (dskio_insert, with no
 * machine yet), and where one does not go in, why, as the settings'
 * problem (settingsio_fail). The card must be mounted. Returns the disks
 * in. */
unsigned dskio_boot(const settings_t *set);

/* Tracks read and written since boot, and written sectors no image could
 * keep, for the heartbeat. */
uint32_t dskio_tracks(bool written);
uint32_t dskio_lost(void);

#endif /* PICO_COCO3_DSKIO_H */
