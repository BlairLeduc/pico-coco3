/* core0.h — core 0's loop: the guest (design.md §6 M5). */
#ifndef PICO_COCO3_CORE0_H
#define PICO_COCO3_CORE0_H

#include "coco3.h"
#include "keymatrix.h"

/* Never returns. The machine is powered on. */
void core0_run(coco3_t *m, keymatrix_t *k);

#endif /* PICO_COCO3_CORE0_H */
