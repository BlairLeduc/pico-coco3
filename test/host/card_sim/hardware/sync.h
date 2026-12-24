/* Host stand-in for hardware/sync.h (card_sim.h): one thread. */
#ifndef PICO_COCO3_SIM_CARD_SYNC_H
#define PICO_COCO3_SIM_CARD_SYNC_H

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>

typedef bool spin_lock_t;
static inline int spin_lock_claim_unused(bool required) { (void)required; return 0; }
static inline spin_lock_t *spin_lock_init(int n) { static spin_lock_t l; (void)n; l = false; return &l; }
/* Taken twice on one core is a hang on the board. */
static inline void spin_lock_unsafe_blocking(spin_lock_t *l) { assert(!*l); *l = true; }
static inline void spin_unlock_unsafe(spin_lock_t *l) { assert(*l); *l = false; }
static inline void __dmb(void) { }

#endif
