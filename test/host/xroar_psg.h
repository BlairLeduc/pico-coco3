/* xroar_psg.h — XRoar's SN76489 behind a plain interface, for
 * test_sn76489_oracle (design.md §6 M22). xroar_psg.c is compiled against
 * the pinned checkout, with its sn76489.c, and linked only into that test
 * (D2, D8); nothing of XRoar is in this tree. */
#ifndef PICO_COCO3_XROAR_PSG_H
#define PICO_COCO3_XROAR_PSG_H

#include <stdint.h>

/* A new chip as XRoar's gmc.c has it: 4 MHz, and 14.31818 MHz ticks. */
void  xp_open(void);
void  xp_write(uint32_t tick, uint8_t v);
/* Its level at `tick`, 0 to 1. XRoar gives the unfiltered level only once
 * a step has run since the last call: ask at least 58 ticks apart. */
float xp_level(uint32_t tick);

#endif /* PICO_COCO3_XROAR_PSG_H */
