/* rtc.c — the board's time (rtc.h, design.md §6 M13), pico-coco's
 * without the shell's clock. */

#include "rtc.h"

#include "pico/stdlib.h"
#include "smartwatch.h"
#include "ff.h"

#if PICO_COCO3_DS3231
#include "hardware/gpio.h"
#include "hardware/i2c.h"

#define RTC_I2C        i2c0
#define RTC_PIN_SDA    4
#define RTC_PIN_SCL    5
#define RTC_ADDR       0x68u
#define RTC_HZ         100000u
#define RTC_TIMEOUT_US 5000u
#endif

#define RTC_EVERY_US   60000000u   /* the DS3231 read again once a minute */

host_clock_t g_clock;

static uint32_t s_base;          /* seconds at s_base_us                  */
static uint64_t s_base_us;
#if PICO_COCO3_DS3231
static uint64_t s_next_us;

static unsigned unbcd(uint8_t b) { return (b >> 4) * 10u + (b & 0x0Fu); }

/* Registers 0-6: seconds, minutes, hours, day, date, month and century,
 * year; BCD. The hours in 12-hour mode have bit 6 set and PM in bit 5.
 * Nothing outside 2000-2059, or not a date, is taken. */
static bool read_ds3231(uint32_t *secs) {
    uint8_t reg = 0, r[7];
    if (i2c_write_timeout_us(RTC_I2C, RTC_ADDR, &reg, 1, true, RTC_TIMEOUT_US) != 1 ||
        i2c_read_timeout_us(RTC_I2C, RTC_ADDR, r, 7, false, RTC_TIMEOUT_US) != 7) {
        g_clock.errors++;
        return false;
    }
    unsigned h;
    if (r[2] & 0x40u) {
        h = unbcd(r[2] & 0x1Fu) % 12u + ((r[2] & 0x20u) ? 12u : 0u);
    } else {
        h = unbcd(r[2] & 0x3Fu);
    }
    smartwatch_time_t t = {
        .year = (uint16_t)(2000u + unbcd(r[6]) + ((r[5] & 0x80u) ? 100u : 0u)),
        .month = (uint8_t)unbcd(r[5] & 0x1Fu),
        .day = (uint8_t)unbcd(r[4] & 0x3Fu),
        .hour = (uint8_t)h,
        .minute = (uint8_t)unbcd(r[1] & 0x7Fu),
        .second = (uint8_t)unbcd(r[0] & 0x7Fu),
    };
    if (t.year > 2059u || !smartwatch_valid(&t)) {
        g_clock.errors++;
        return false;
    }
    g_clock.reads++;
    *secs = (uint32_t)smartwatch_seconds(&t);
    return true;
}
#endif

static void publish(uint64_t now) {
    g_clock.secs = s_base + (uint32_t)((now - s_base_us) / 1000000u);
}

rtc_source_t rtc_init(void) {
    s_base = 0;
    s_base_us = time_us_64();
    g_clock.source = RTC_NONE;
#if PICO_COCO3_DS3231
    s_next_us = s_base_us + RTC_EVERY_US;
    i2c_init(RTC_I2C, RTC_HZ);
    gpio_set_function(RTC_PIN_SDA, GPIO_FUNC_I2C);
    gpio_set_function(RTC_PIN_SCL, GPIO_FUNC_I2C);
    gpio_pull_up(RTC_PIN_SDA);
    gpio_pull_up(RTC_PIN_SCL);
    uint32_t secs;
    if (read_ds3231(&secs)) {
        s_base = secs;
        s_base_us = time_us_64();
        g_clock.source = RTC_DS3231;
    }
#endif
    publish(time_us_64());
    return g_clock.source;
}

void rtc_poll(void) {
    uint64_t now = time_us_64();
#if PICO_COCO3_DS3231
    if (g_clock.source == RTC_DS3231 && now >= s_next_us) {
        s_next_us = now + RTC_EVERY_US;
        uint32_t secs;
        if (read_ds3231(&secs)) {
            s_base = secs;
            s_base_us = time_us_64();
            now = s_base_us;
        }
    }
#endif
    publish(now);
}

/* FatFs's clock (ffconf.h), pico-coco's: the DS3231's UTC running on,
 * worked out afresh since the menu does not poll; without it,
 * RTC_FAT_UNSET. Core 1, as all card work. */
DWORD get_fattime(void) {
    if (g_clock.source != RTC_DS3231) return RTC_FAT_UNSET;
    uint32_t secs = s_base + (uint32_t)((time_us_64() - s_base_us) / 1000000u);
    smartwatch_time_t t;
    smartwatch_civil(secs, &t);
    if (t.year < 1980u) return RTC_FAT_UNSET;
    return (DWORD)(t.year - 1980u) << 25 | (DWORD)t.month << 21 | (DWORD)t.day << 16 |
           (DWORD)t.hour << 11 | (DWORD)t.minute << 5 | (DWORD)(t.second / 2u);
}
