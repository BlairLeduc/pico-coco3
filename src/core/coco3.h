/* coco3.h — the machine (design.md §2).
 *
 * The skeleton's machine is what the CPU needs to run and no more: the
 * MC6809E and the page table it reaches memory through (CoCo §8.1, EL
 * §4.1). The GIME's MMU, which repoints the table a task register at a
 * time, its RAM and the ROM, the PIAs and the run loop arrive in the
 * milestones after it (design.md §6, items 3 to 5).
 *
 * A host test or the bench that runs the CPU alone on its own memory
 * supplies bus_read_slow and bus_write_slow itself (bus.h).
 *
 * Copy a machine with its copy function, never `=`, once it has one: the
 * page table points into memory the machine owns (CoCo §6, EL §2.2).
 */
#ifndef PICO_COCO3_COCO3_H
#define PICO_COCO3_COCO3_H

#include <stdint.h>

#include "config.h"
#include "mc6809.h"

/* Exactly two pointers, as the siblings' (EL §4.1). A NULL read pointer
 * sends the access to the slow path; a NULL write pointer sends a write
 * there, which is how ROM and I/O are told from RAM. */
typedef struct {
    const uint8_t *read;
    uint8_t       *write;
} page_t;

typedef struct coco3_s {
    mc6809_t cpu;
    page_t   page[COCO3_PAGE_COUNT];
} coco3_t;

#endif /* PICO_COCO3_COCO3_H */
