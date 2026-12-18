/* kbd.h — southbridge key events, from core 1 to core 0 (CoCo §11.1).
 *
 * Core 1 owns the I2C bus and polls the FIFO; core 0 owns coco3_t and
 * feeds the events to keymatrix. Between them is a single-producer,
 * single-consumer ring, so neither core ever waits on the other.
 */
#ifndef PICO_COCO3_KBD_H
#define PICO_COCO3_KBD_H

#include <stdbool.h>
#include <stdint.h>

#include "keymatrix.h"

/* Core 1 probes only after reading the southbridge's version. */
bool kbd_probe_pkb2(uint8_t version);
bool kbd_has_pkb2(void);

/* Core 1, every kbd_guest_poll_us() for the guest and at 30 Hz for the
 * menu. The menu drains cooked FIFO events. With PKB2 the guest takes raw
 * events, and the bitmap four times a second to put lost ones right.
 * Returns events read. */
uint32_t kbd_guest_poll_us(void);
unsigned kbd_poll(void);
unsigned kbd_poll_guest(void);

/* Core 1, before it gives the guest to core 0, at power-on and after the
 * menu: with PKB2, the keys held now into the ring, so that a reset's
 * first field has them (keymatrix_sync_native). */
void kbd_handoff(void);

/* Core 0 feeds the guest. The menu takes cooked events with kbd_pop. */
void kbd_feed_guest(keymatrix_t *keys);

bool kbd_pop(uint8_t *state, uint8_t *code);

/* The UART's keys while the menu or pause has the keyboard (park.h):
 * core 0 pushes, core 1 pops, a ring of its own so that each ring keeps
 * one producer. Dropped when full. */
void kbd_push_uart(uint8_t state, uint8_t code);
bool kbd_pop_uart(uint8_t *state, uint8_t *code);

/* Events the ring had no room for. The ring holds more than the MCU's
 * FIFO, so this is zero unless core 0 stops draining. */
uint32_t kbd_overflows(void);

#endif /* PICO_COCO3_KBD_H */
