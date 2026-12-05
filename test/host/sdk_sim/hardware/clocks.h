/* Host stand-in for hardware/clocks.h (sdk_sim.h): clk_sys at 300 MHz,
 * this firmware's clock (design.md §5, D3), so the PWM's divider is 2. */
#ifndef PICO_COCO3_SIM_CLOCKS_H
#define PICO_COCO3_SIM_CLOCKS_H

#include "sdk_sim.h"

enum { clk_sys = 5 };

static inline uint32_t clock_get_hz(int clk) {
    (void)clk;
    return 300000000u;
}

#endif
