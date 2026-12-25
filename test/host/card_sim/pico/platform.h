/* Host stand-in for pico/platform.h (card_sim.h): the port's card work
 * is core 1's. */
#ifndef PICO_COCO3_SIM_CARD_PLATFORM_H
#define PICO_COCO3_SIM_CARD_PLATFORM_H

/* card_sim.c's: 1, but while a test does core 0's work. */
extern unsigned sim_core;
static inline unsigned get_core_num(void) { return sim_core; }
static inline void tight_loop_contents(void) { }

#endif
