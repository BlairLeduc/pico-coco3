/* core0.h — core 0's loop: the guest (design.md §6 M5, M8). */
#ifndef PICO_COCO3_CORE0_H
#define PICO_COCO3_CORE0_H

#include "coco3.h"
#include "keymatrix.h"

/* The RAM the build can give the guest for the settings' `want`. */
unsigned core0_ram_k(unsigned want);

/* Switch the machine off and on with a RAM and a CPU, the ROMs as
 * loaded and the disks back in their drives; g_ui says what now runs. */
void core0_power_on(coco3_t *m, unsigned ram_k, coco3_cpu_t cpu);

/* Never returns. The machine is powered on. */
void core0_run(coco3_t *m, keymatrix_t *k);

#endif /* PICO_COCO3_CORE0_H */
