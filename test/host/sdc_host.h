/* sdc_host.h — a CoCo SDC with its card on the host (design.md §6 M16):
 * the port's own dskio.c, sdcio.c and carts.c over card_sim, and the
 * commands as CommSDC sends them, through the bus. Header-only, as
 * snap_util.h is. */
#ifndef PICO_COCO3_TEST_SDC_HOST_H
#define PICO_COCO3_TEST_SDC_HOST_H

#include <string.h>

#include "bus.h"
#include "card_sim.h"
#include "carts.h"
#include "dskio.h"
#include "handoff.h"
#include "sdcio.h"
#include "settings.h"
#include "storage.h"

/* What core0.c and handoff.c hold on the board. */
ui_t          g_ui;
boot_report_t g_boot;
#ifndef s_m   /* a test on the ROM has its guest's (guest3.h) */
static coco3_t s_m;
#endif
uint8_t *const g_cart_pool = s_m.cart;
uint8_t       *g_cart_banks;   /* a test's that has a Games Master's ROM */

/* A core 1 turn, and time for a disk's changes to be due. */
static inline void core1_turn(void) {
    g_card.us += 1000;
    uint32_t us;
    sim_core = 0;   /* core 0's, between two fields */
    if (coco3_disk_request(&s_m)) (void)dskio_serve(&s_m, &us);
    sim_core = 1;
    dskio_idle();
    sdcio_poll();
    coco3_disk_flush(&s_m);
}

/* The port powered on as core0_power_on does (core0.c). */
static inline void port_power_on(uint8_t *ram, const coco3_config_t *base) {
    coco3_config_t cfg = *base;
    cfg.banks = g_cart_banks;
    sdcio_detach();
    carts_config(&g_boot.port, &cfg);
    if (!s_m.ram) coco3_init(&s_m, &cfg, ram);
    coco3_set_port(&s_m, &cfg);
    (void)carts_place(&g_boot.port, &s_m);
    coco3_power_on(&s_m);
    if (coco3_sdc(&s_m)) sdcio_attach(&s_m);
    else dskio_attach(&s_m);
}

/* ---- CommSDC -------------------------------------------------------------- */

static uint8_t s_resp[3];

/* The status once it is not BUSY, or READY; a turn of core 1 to a read.
 * 0xFF00 if neither came. */
static inline unsigned sdc_wait(uint8_t until) {
    for (unsigned i = 0; i < 2000u; i++) {
        uint8_t v = bus_read(&s_m, 0xFF48);
        if (!(v & SDC_BUSY) || (v & until)) return v;
        core1_turn();
    }
    return 0xFF00u;
}

/* A command, its block sent or taken; the status it ends with. */
static inline unsigned sdc_do(uint8_t code, uint8_t b, uint16_t x, const uint8_t *send, uint8_t *take) {
    bus_write(&s_m, 0xFF40, SDC_LATCH);
    (void)sdc_wait(0);
    bus_write(&s_m, 0xFF49, b);
    bus_write(&s_m, 0xFF4A, (uint8_t)(x >> 8));
    bus_write(&s_m, 0xFF4B, (uint8_t)x);
    bus_write(&s_m, 0xFF48, code);
    unsigned st;
    if (send || take) {
        st = sdc_wait(SDC_READY);
        bool bytes = (code & 4u) != 0;
        for (unsigned i = 0; i < 256u && (st & SDC_READY); i++) {
            uint16_t a = bytes || (i & 1u) ? 0xFF4B : 0xFF4A;
            if (send) bus_write(&s_m, a, send[i]);
            else take[i] = bus_read(&s_m, a);
        }
    }
    st = sdc_wait(0);
    for (unsigned i = 0; i < 3u; i++) s_resp[i] = bus_read(&s_m, (uint16_t)(0xFF49u + i));
    bus_write(&s_m, 0xFF40, 0);
    return st;
}

/* One with a string for its block. */
static inline unsigned sdc_say(uint8_t code, uint8_t b, uint16_t x, const char *text) {
    uint8_t block[256] = { 0 };
    memcpy(block, text, strlen(text));
    return sdc_do(code, b, x, block, NULL);
}

#endif /* PICO_COCO3_TEST_SDC_HOST_H */
