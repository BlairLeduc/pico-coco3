/* Host stand-in for pico/time.h (card_sim.h): the test's clock. */
#ifndef PICO_COCO3_SIM_CARD_TIME_H
#define PICO_COCO3_SIM_CARD_TIME_H

#include <stdint.h>

#include "card_sim.h"

static inline uint32_t time_us_32(void) { return g_card.us; }

#endif
