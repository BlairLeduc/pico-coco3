/* handoff.c — what the two cores share (handoff.h). */

#include "handoff.h"

#include <string.h>

#include "hardware/sync.h"

enum { FREE, FILLING, WAITING, SHOWING };

frame_pool_t g_pool;
volatile core1_stats_t g_c1;
boot_report_t g_boot;
volatile uint8_t g_view;
ui_t g_ui;
park_job_t g_park;
#if PICO_COCO3_LOAD
load_t g_load;
#endif

static spin_lock_t *s_lock;

void handoff_init(void) {
    s_lock = spin_lock_init(spin_lock_claim_unused(true));
    for (unsigned i = 0; i < POOL_FRAMES; i++) g_pool.state[i] = FREE;
    g_c1.sb_version = -1;
    settings_default(&g_ui.set);
    g_boot.rom = (uint8_t *)&g_pool.buf[0];
    g_boot.disk_rom = g_boot.rom + COCO3_ROM_SIZE;
}

void handoff_boot_done(void) {
    memset(&g_pool.buf[0], 0, sizeof g_pool.buf[0]);
    g_boot.rom = g_boot.disk_rom = NULL;
}

_Static_assert(sizeof(video_frame_t) >= COCO3_ROM_SIZE + COCO3_DISK_ROM_SIZE,
               "the ROMs fit a frame until the guest starts");

int pool_claim(void) {
    uint32_t irq = spin_lock_blocking(s_lock);
    int got = -1;
    for (unsigned i = 0; i < POOL_FRAMES && got < 0; i++)
        if (g_pool.state[i] == FREE) got = (int)i;
    if (got >= 0) g_pool.state[got] = FILLING;
    spin_unlock(s_lock, irq);
    return got;
}

void pool_publish(int i) {
    uint32_t irq = spin_lock_blocking(s_lock);
    for (unsigned j = 0; j < POOL_FRAMES; j++) {
        if (g_pool.state[j] == WAITING) {
            g_pool.state[j] = FREE;
            g_pool.dropped++;
        }
    }
    g_pool.state[i] = WAITING;
    spin_unlock(s_lock, irq);
}

int pool_take(void) {
    uint32_t irq = spin_lock_blocking(s_lock);
    int got = -1;
    for (unsigned i = 0; i < POOL_FRAMES && got < 0; i++)
        if (g_pool.state[i] == WAITING) got = (int)i;
    if (got >= 0) {
        /* The last one shown is done with. */
        for (unsigned i = 0; i < POOL_FRAMES; i++)
            if (g_pool.state[i] == SHOWING) g_pool.state[i] = FREE;
        g_pool.state[got] = SHOWING;
    }
    spin_unlock(s_lock, irq);
    return got;
}
