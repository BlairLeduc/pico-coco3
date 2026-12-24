/* Host stand-in for hardware/xip_cache.h (card_sim.h): no cache. */
#ifndef PICO_COCO3_SIM_CARD_XIP_H
#define PICO_COCO3_SIM_CARD_XIP_H

#include <stdint.h>

#define XIP_BASE 0x10000000u
static inline void xip_cache_clean_range(uintptr_t at, uintptr_t n) { (void)at; (void)n; }
static inline void xip_cache_invalidate_range(uintptr_t at, uintptr_t n) { (void)at; (void)n; }

#endif
