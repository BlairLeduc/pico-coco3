/* Host stand-in for pico/platform.h (card_sim.h): the port's card work
 * is core 1's. */
#ifndef PICO_COCO3_SIM_CARD_PLATFORM_H
#define PICO_COCO3_SIM_CARD_PLATFORM_H

static inline unsigned get_core_num(void) { return 1u; }
static inline void tight_loop_contents(void) { }

#endif
