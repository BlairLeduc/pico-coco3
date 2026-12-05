/* handoff.h — what the two cores share (design.md §6 M5).
 *
 * Pico-coco's handoff (CoCo §6), cut to M5's needs: a pool of frames
 * with every transition under one SIO spinlock, the ROM core 1 found on
 * the card, and the counters each core keeps for the other's log. Each
 * counter is a 32-bit word with one writer.
 */
#ifndef PICO_COCO3_HANDOFF_H
#define PICO_COCO3_HANDOFF_H

#include <stdbool.h>
#include <stdint.h>

#include "config.h"
#include "roms.h"
#include "video.h"

/* Three frames: one core 0 fills, one core 1 shows, and the newest
 * whole one waiting, so neither core ever waits on the other. A frame
 * published over one still waiting replaces it, and the older is
 * counted as dropped. */
#define POOL_FRAMES 3u

typedef struct {
    video_frame_t buf[POOL_FRAMES];
    uint8_t       state[POOL_FRAMES];
    uint32_t      dropped;
} frame_pool_t;

extern frame_pool_t g_pool;

void handoff_init(void);

int  pool_claim(void);          /* core 0: a frame to fill, or -1 */
void pool_publish(int i);       /* core 0: it is whole            */
int  pool_take(void);           /* core 1: the newest whole, or -1 */
void pool_release(int i);       /* core 1: shown                  */

/* Core 1's, read by core 0. */
typedef struct {
    bool     ready;          /* bring-up finished, the fields below valid */
    uint32_t i2c_hz, spi_hz;
    int32_t  sb_version;     /* SB_REG_VER's byte, -1 if unread           */
    uint32_t presents;
    uint32_t rows;           /* panel rows sent, since boot               */
    uint32_t last_us;        /* the last present                          */
    uint32_t max_us;         /* the longest since boot                    */
    uint32_t busy_us;        /* presenting, since boot                    */
    uint32_t polls;
    uint32_t key_events;
    uint32_t poll_max_us;
    uint32_t lcd_us;         /* lcd_init                                  */
    uint32_t start_us;       /* core 1 started, since boot                */
} core1_stats_t;

extern volatile core1_stats_t g_c1;

/* The ROM off the card, left by core 1 before g_c1.ready. */
typedef struct {
    roms_report_t report;
    uint8_t       rom[COCO3_ROM_SIZE];
    uint32_t      ready_us;
} boot_report_t;

extern boot_report_t g_boot;

/* How core 1 draws 640-wide lines (panel.h's PANEL_ views): core 0's
 * Alt+V or the UART's GS steps it, core 1 takes it before a present. */
extern volatile uint8_t g_view;

#endif /* PICO_COCO3_HANDOFF_H */
