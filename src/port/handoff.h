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
#include "settings.h"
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

/* The ROMs off the card, left by core 1 before g_c1.ready. They are
 * read into the pool's first frame, which nothing uses until the guest
 * starts, and main copies them into the machine before then: 40 KB of
 * SRAM that the 128 KB control build needs (design.md §6 M7). */
typedef struct {
    roms_report_t report;
    uint8_t      *rom;          /* COCO3_ROM_SIZE, in g_pool.buf[0]       */
    uint8_t      *disk_rom;     /* COCO3_DISK_ROM_SIZE, after it          */
    unsigned      disks_in;   /* the boot's disks put in (dskio_boot)      */
    uint32_t      ready_us;
} boot_report_t;

extern boot_report_t g_boot;

/* Core 0, once the ROMs are in the machine: the frame they were read
 * into cleared, as .bss left it. The first field's frame is published
 * part-filled, and its unfilled lines must read as nothing, not as ROM
 * (core 1 faulted in panel_plan on them, 2026-12-05). */
void handoff_boot_done(void);

/* How core 1 draws 640-wide lines (panel.h's PANEL_ views): core 0's
 * Alt+V or the UART's GS steps it, and after the menu core 0 sets it
 * from g_ui; core 1 takes it before a present. */
extern volatile uint8_t g_view;

/* The settings in force, and what the menu asks of core 0, which applies
 * it when it has the machine back (EL §2.5; design.md §6 M8). Core 1
 * fills `set` from the card before g_c1.ready, and changes it only while
 * the guest is parked for the menu; core 0 reads it after. ram_k and cpu
 * are the machine's as it last powered on, core 0's, for the menu to
 * show what a hard reset would change. */
typedef struct {
    settings_t  set;
    bool        reset;      /* the RESET line                            */
    bool        power;      /* off and on, with set's RAM and CPU        */
    unsigned    ram_k;      /* running                                   */
    coco3_cpu_t cpu;
} ui_t;

extern ui_t g_ui;

/* The guest parked for the menu or pause (design.md §6 M8), as
 * pico-coco's park (CoCo §6): core 0, between two fields, names the
 * machine, the page and whether Alt was down, and then sets `why`; from
 * then on the machine and the keyboard are core 1's, until core 1 writes
 * PARK_NONE back. Core 0 keeps the audio queue fed with silence
 * meanwhile, and passes the UART's bytes on as keys (kbd_push_uart). */
#define PARK_NONE  0u
#define PARK_MENU  1u   /* Alt+M, Alt+H or a function key              */
#define PARK_PAUSE 2u   /* Alt+P                                       */
typedef struct {
    struct coco3_s  *m;
    unsigned         page;   /* KM_PAGE_ (keymatrix.h)                 */
    bool             alt;
    volatile uint8_t why;
} park_job_t;

extern park_job_t g_park;

/* A track for the disk controller (dskio.h, design.md §6 M7): core 0,
 * between two fields, names its machine and sets `pending`, and waits;
 * core 1 serves the request and clears it. While it is set the machine
 * is core 1's. The counts and times are core 1's. */
struct coco3_s;
typedef struct {
    struct coco3_s *m;
    bool     pending;
    bool     ok;
    uint32_t serves, failed;
    uint32_t last_us, max_us;
} disk_job_t;

extern volatile disk_job_t g_disk;

#endif /* PICO_COCO3_HANDOFF_H */
