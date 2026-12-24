/* storage.h — the FAT volume on the SD card (CoCo §12.6).
 *
 * Core 1 only, and only at a defined application boundary with the
 * guest paused: card write latency can exceed both the field and the
 * audio deadline (§6). Each piece of card work mounts, does its job
 * and unmounts, so a card swapped between two of them is simply a new
 * card. The CoCo SDC's work is the exception (sdcio.h): it leaves the
 * volume mounted, with a file open, while the guest runs, until somebody
 * else mounts it.
 */
#ifndef PICO_COCO3_STORAGE_H
#define PICO_COCO3_STORAGE_H

#include <stdbool.h>

/* FatFs's FRESULT, 0 on success. */
int  storage_mount(void);
void storage_unmount(void);

/* Another number each time the volume is mounted or unmounted, from 0 at
 * power-on: files opened under one are no good under the next. */
unsigned storage_generation(void);

#endif /* PICO_COCO3_STORAGE_H */
