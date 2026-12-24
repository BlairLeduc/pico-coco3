/* snapio.h — our save states on the card, /coco/snaps3/SLOTn.SAV
 * (design.md §6 M12; eight slots since M15), pico-coco's snapio (CoCo §12.5) with this
 * machine's media: the four drives and the port's slots (M13).
 *
 * Core 1 only, with the guest parked for the menu and the card mounted
 * (menu.h), like all card work. A save writes SLOTn.NEW, closes it,
 * removes SLOTn.SAV and renames the new file into place: a rename alone
 * is not proof against a power cut (hardware-notes.md §7.1), so the
 * recovery is on the load side. A load checks SLOTn.SAV whole (header,
 * CRC, machine, ROMs; snapshot.h) and if it is missing or damaged falls
 * back to a whole SLOTn.NEW, which is what an interrupted publish leaves.
 * Nothing changes in the machine or the drives until a file has passed.
 *
 * The guest's RAM is read and written through the machine's own pointer,
 * the PSRAM's cached alias, as core 0 reaches it: the guest is parked,
 * so the lines it evicts cost only their refetch when it runs again, and
 * a write through the uncached alias would leave the cache's copy stale.
 *
 * A state for another RAM or CPU loads into a machine powered on as it
 * (EL §8.5): snapio_check names it, snapio_power_on switches the machine
 * off and on as it, and snapio_load loads the file the check passed. The
 * ROM is the boot's, and a state for another is refused. A state for
 * another port is powered on with the state's (design.md §6 M13): its
 * kinds, and its ROM paks read from /coco/carts/ by the names the state
 * kept; a load then refuses a ROM whose bytes are not the state's.
 */
#ifndef PICO_COCO3_SNAPIO_H
#define PICO_COCO3_SNAPIO_H

#include <stdbool.h>
#include <stdint.h>

#include "coco3.h"
#include "snapshot.h"

/* Eight, the owner's (docs/menus.md, design.md §6 M15). */
#define SNAPIO_SLOTS 8u
/* Not pico-coco's /coco/snaps: the two share a card, and their states
 * are not each other's (design.md §6 M12). */
#define SNAPIO_DIR   "/coco/snaps3"

/* *us is the wall time the save took, *bytes the file's length.
 * SNAP_SDC with a CoCo SDC fitted, and SNAP_BUSY, before the card is touched, while the disk controller has a
 * command or a written track in hand. */
snap_status_t snapio_save(const coco3_t *m, unsigned slot, uint32_t *us, uint32_t *bytes);

/* The first pass over the slot: fills *info as snapshot_check does, and
 * sets *recovered when the slot was its .NEW. SNAP_OK, or one that
 * snapshot_other_machine names, for a state that is whole; then
 * snapio_load may follow, after snapio_power_on for the second kind. */
snap_status_t snapio_check(const coco3_t *m, unsigned slot, snap_info_t *info, bool *recovered);

/* For a state refused as another machine: NULL, with the machine
 * switched off and on with the state's RAM and CPU, its disks back in
 * (core0_power_on), and its port's cartridges read in; or why it cannot
 * be, with *st the refusal: another ROM than the boot's, or a cartridge
 * the card does not have, which leaves the port as it was. */
const char   *snapio_power_on(coco3_t *m, const snap_info_t *info, snap_status_t *st);

/* The second pass, over the file the last snapio_check passed, and the
 * state's disks put back in their drives. *changed is set when it failed
 * after the machine had begun to change (SNAP_TORN): the machine must
 * then be powered on again rather than resumed. Any other refusal leaves
 * it as it was. */
snap_status_t snapio_load(coco3_t *m, bool *changed);

/* What the menu should say about the last load's disks: one that has
 * gone, which does not stop the load and leaves its drive empty; "" for
 * nothing. */
const char   *snapio_said(void);

/* Whether the slot holds a state, its .SAV or a .NEW left by a save cut
 * off, and if so its machine and blocks into *info (snapshot_peek), or
 * info->ram_k 0 when the file cannot be read as one; and the day it was
 * written into *date, as FAT packs it, 0 for none known. */
bool          snapio_exists(unsigned slot, snap_info_t *info, uint16_t *date);
bool          snapio_delete(unsigned slot);

#endif /* PICO_COCO3_SNAPIO_H */
