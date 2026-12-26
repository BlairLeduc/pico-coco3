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

#include "board.h"
#include "carts.h"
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
/* Core 1: the newest whole, or -1. It is core 1's until the next one is
 * taken, so that a screenshot has what the panel shows (core1.c); that
 * leaves core 0 a frame at each claim after a publish. */
int  pool_take(void);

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
    uint32_t poll_us;        /* in keyboard polls, since boot; wraps      */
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
    /* The port's cartridges, their ROMs in the machine's pool (carts.h):
     * core 1's at boot and while the guest is parked, core 0's power-on
     * registers them (design.md §6 M13). */
    port_media_t  port;
    /* The board as main found it, for the menu's About (design.md §6
     * M15): set before core 1 starts, never changed. */
    board_info_t  board;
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
 * the guest is parked for the menu; core 0 reads it after. ram_k, cpu and gime
 * are the machine's as it last powered on, core 0's, for the menu to
 * show what a hard reset would change. */
typedef struct {
    settings_t  set;
    bool        reset;      /* the RESET line                            */
    bool        power;      /* off and on, with set's RAM and CPU        */
    unsigned    ram_k;      /* running                                   */
    coco3_cpu_t cpu;
    coco3_gime_t gime;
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
#define PARK_POWER 3u   /* Alt+O: the settings' cartridges read in, then
                           off and on (design.md §6 M13)              */
#define PARK_SHOT  4u   /* F9: a screenshot to the card (shotio.h)     */
typedef struct {
    struct coco3_s  *m;
    unsigned         page;   /* KM_PAGE_ (keymatrix.h)                 */
    bool             alt;
    volatile uint8_t why;
} park_job_t;

extern park_job_t g_park;

#if PICO_COCO3_LOAD
#define LOAD_EVENTS 12u
#define LOAD_SRAM   600u
#define LOAD_FLASH  96u
/* The run since the menu or pause was last left: core 0 fills it as it
 * parks, and the menu's About shows it. */
typedef struct {
    uint32_t secs, speed, busy, core1;   /* the last three in thousandths */
    uint32_t mean_us, worst_us, over;    /* a field's work; those over 16.7 ms */
    uint32_t underruns, late, dropped;
    /* For the report (settingsio_load_report): the run's fields, where
     * their time went, and what the guest and the XIP cache did in them. */
    uint32_t fields;
    uint64_t busy_us, run_us, acc, miss, insns;
    uint32_t edges, slow_n, gap_n;
    struct { uint32_t ms, miss; uint16_t us, run_us; } slow[LOAD_EVENTS];
    struct { uint32_t ms, push_us; uint16_t samples, at; } gap[LOAD_EVENTS];
    /* Core 0 sampled by the audio's refill, 286 times a second: which
     * step of its loop it was in (AUDIO_AT_), and but for the wait in the
     * push, its code by 256 bytes of SRAM or 4 KB of flash. */
    volatile bool sampling;
    uint32_t samples, at[10], other;
    uint16_t sram[LOAD_SRAM], flash[LOAD_FLASH];
} load_t;
extern load_t g_load;
#endif

#endif /* PICO_COCO3_HANDOFF_H */
