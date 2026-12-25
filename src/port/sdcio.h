/* sdcio.h — the CoCo SDC's card (sdc.h, design.md §6 M16): the commands
 * the cartridge posts, carried out on the PicoCalc's.
 *
 * What the CoCo SDC takes for its SD card is a folder of the PicoCalc's,
 * the settings' sdc_dir, and no path reaches outside it (sdcname.h). Core
 * 1 serves a command between a present and the next, while the guest runs
 * and reads BUSY; a stream is served a few blocks a turn, ahead of the
 * guest.
 *
 * Its two drives hold a disk image or a file of raw blocks:
 *
 *   - an image dskio.h can hold goes into its drive 0 or 1, whole, and is
 *     the WD1793's disk too, as the cartridge emulates one. What is
 *     written goes back to the card once the drives are quiet, as M10's
 *     disks do;
 *   - a hard disk's image, anything larger, has its first 1,440 sectors
 *     there as the WD1793's disk, and the rest read and written on the
 *     card, by logical sector; the stream reads the card (M17);
 *   - a file mounted raw (m:) is on the card alone, and the WD1793 has no
 *     disk, as the guide has it.
 *
 * SDF images are among the first (sdf.h). VDK images are not supported.
 * The volume stays mounted between two commands, as mounting it takes the
 * card through its reset each time; whenever something else has mounted
 * it, the menu or a disk put back, it is mounted again and the file opened
 * again.
 */
#ifndef PICO_COCO3_SDCIO_H
#define PICO_COCO3_SDCIO_H

#include <stdbool.h>
#include <stdint.h>

#include "carts.h"
#include "coco3.h"
#include "settings.h"

/* Core 1's loop: the command posted, if there is one, or some of the
 * stream's blocks. Never while the menu is open, which has the card. */
void sdcio_poll(void);

/* Around a power-on, on the core that does it: core 1 stops looking at
 * the machine, and is waited for; then the cartridge in the new port, if
 * it has one, is powered on (SDC_INIT). */
void sdcio_detach(void);
void sdcio_attach(coco3_t *m);

/* Core 1, with the port the next power-on will fit and the card mounted:
 * where a CoCo SDC is being taken out, its disks come out of the drives
 * and the settings' go back in (dskio_boot). */
void sdcio_port(const port_media_t *pm, const settings_t *set);

/* Commands carried out and failed, blocks streamed, and the longest
 * command's time, for the heartbeat. */
uint32_t sdcio_commands(void);
uint32_t sdcio_failures(void);
uint32_t sdcio_blocks(void);
uint32_t sdcio_longest_us(void);

#endif /* PICO_COCO3_SDCIO_H */
