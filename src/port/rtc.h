/* rtc.h — the board's time, for the SmartWatch (design.md §6 M13).
 *
 * pico-coco's rtc.h (CoCo §12.7) without the shell's clock, which this
 * firmware does not take. From the first of these that has it:
 *
 *   1. a DS3231 on i2c0 at GP4 (SDA) and GP5 (SCL), 100 kHz, address
 *      $68 (hardware-notes.md §1.1), which holds UTC: in builds that
 *      leave those pins free, the release build and the UART0 one. Read
 *      at boot and once a minute, running on from the microsecond timer
 *      between; never written;
 *   2. none: 2000-01-01 00:00:00 at boot, running on.
 *
 * Core 1 only: rtc_init at bring-up, rtc_poll in its loop. g_clock is
 * what core 0 gives the SmartWatch before each field.
 */
#ifndef PICO_COCO3_RTC_H
#define PICO_COCO3_RTC_H

#include <stdint.h>

typedef enum { RTC_NONE, RTC_DS3231 } rtc_source_t;

typedef struct {
    volatile uint32_t     secs;     /* seconds from 2000-01-01 00:00:00  */
    volatile rtc_source_t source;
    volatile uint32_t     reads, errors;
} host_clock_t;

extern host_clock_t g_clock;

/* The stamp FatFs gives a file written without a clock (2. above):
 * 2026-01-01 00:00:00, ffconf.h's FF_NORTC_ date, packed as FAT packs
 * a date and time (get_fattime, in rtc.c). A file stamped so has no
 * known date (the Snapshots page, design.md §6 M15). */
#define RTC_FAT_UNSET ((uint32_t)(2026u - 1980u) << 25 | 1u << 21 | 1u << 16)

/* Find the time, as above. Returns where it came from. */
rtc_source_t rtc_init(void);
void rtc_poll(void);

#endif /* PICO_COCO3_RTC_H */
