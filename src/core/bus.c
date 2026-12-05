/* bus.c — the slow path, for the machine (CoCo §8.1).
 *
 * Only these two functions, so that a test or the bench that supplies its
 * own never pulls this file in (coco3.h). The decode is coco3.c's.
 */

#include "bus.h"

#include "hot.h"

uint8_t COCO3_HOT1(bus_read_slow)(coco3_t *m, uint16_t a) {
    return coco3_slow_read(m, a);
}

void COCO3_HOT1(bus_write_slow)(coco3_t *m, uint16_t a, uint8_t v) {
    coco3_slow_write(m, a, v);
}
