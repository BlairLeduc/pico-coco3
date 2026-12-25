/* board.c — clocks, the PSRAM and board identification (design.md §4,
 * §5 D3; CoCo §4). */

#include "board.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "hardware/adc.h"
#include "hardware/clocks.h"
#include "hardware/vreg.h"
#include "pico/stdlib.h"
#include "pico/unique_id.h"
#include "hardware/psram.h"
#include "hardware/sync.h"
#include "hardware/xip_cache.h"

#if PICO_RP2350
#include "hardware/structs/qmi.h"
#include "hardware/structs/sysinfo.h"
#endif

/* 300 MHz, the owner's choice for this project (design.md §5, D3): the
 * other point where the SPI divider gives the panel its full 75 MHz
 * (hardware-notes.md §3), and the clock the PSRAM bench measured
 * (design.md §4). */
#define BOARD_MHZ_BOOT 150u
#define BOARD_MHZ      300u

/* The PSRAM's limits the SDK's runtime init sets it up by
 * (hardware/psram.h): the APS6404's 133 MHz, 8 us longest select, 18 ns
 * shortest deselect. */
#define PSRAM_MAX_HZ        133000000u
#define PSRAM_MAX_SELECT_NS      8000u
#define PSRAM_MIN_DESELECT_NS      18u

/* What must not run from flash and runs once, at boot, runs from the
 * stack, as crt0 runs a boot stage 2, so that it keeps no SRAM: gathered
 * in a section of its own, which the linker bounds, copied whole and
 * entered there. Such a function calls nothing, as a branch out would not
 * reach (the build's listing was read for that). */
#define ONCE(name) __attribute__((noinline, used, aligned(4), section("flash_once"))) name
extern const uint32_t __start_flash_once[], __stop_flash_once[];
#define ONCE_WORDS 64u

static void __attribute__((noinline)) run_once(void (*fn)(uintptr_t), uintptr_t arg) {
    uint32_t code[ONCE_WORDS];
    size_t n = (size_t)(__stop_flash_once - __start_flash_once);
    if (n > ONCE_WORDS) panic("flash_once is %u words", (unsigned)n);
    memcpy(code, __start_flash_once, n * sizeof code[0]);
    __dsb();
    __isb();
    ((void (*)(uintptr_t))((uintptr_t)code + ((uintptr_t)fn - (uintptr_t)__start_flash_once)))(arg);
}

/* Flash XIP runs off clk_sys through the QMI's divider, and the bootrom
 * chose it for 150 MHz. Scale it, and the RX delay, which is in half
 * clk_sys cycles, by the same factor, so the flash sees at 300 MHz
 * exactly the timing it had at 150 (hardware-notes.md §3). From SRAM,
 * with interrupts off: nothing may fetch from flash while its timing
 * changes. Taken from pico-atom's board.c. */
static void ONCE(flash_timing_scale)(uintptr_t mul) {
    uint32_t irq = save_and_disable_interrupts();
    uint32_t t = qmi_hw->m[0].timing;
    uint32_t div = (t & QMI_M0_TIMING_CLKDIV_BITS) >> QMI_M0_TIMING_CLKDIV_LSB;
    uint32_t rx = (t & QMI_M0_TIMING_RXDELAY_BITS) >> QMI_M0_TIMING_RXDELAY_LSB;
    div *= mul;
    rx *= mul;
    if (div > 255u) div = 255u;
    if (rx > 7u) rx = 7u;
    t &= ~(QMI_M0_TIMING_CLKDIV_BITS | QMI_M0_TIMING_RXDELAY_BITS);
    t |= div << QMI_M0_TIMING_CLKDIV_LSB | rx << QMI_M0_TIMING_RXDELAY_LSB;
    qmi_hw->m[0].timing = t;
    /* The write lands before anything after it is fetched from flash. */
    __dsb();
    __isb();
    restore_interrupts(irq);
}

/* The PSRAM's QMI timing was computed from clk_sys once, before main, at
 * 150 MHz, and at 300 MHz three of its fields are wrong in the unsafe
 * direction: the part then returns occasional bad data rather than
 * faulting (hardware-notes.md §3). Compute them again for the clock now
 * running, by the SDK's arithmetic in hardware_psram's
 * psram_configure_params (THIRD-PARTY.md), and write only those fields.
 * At 300 MHz: divider 3 (100 MHz) and RX delay 3, as the PSRAM bench ran
 * (hardware-notes.md §9.11). From SRAM, with interrupts off. */
static void __no_inline_not_in_flash_func(psram_timing_set)(uint32_t hz) {
    uint32_t div = (hz + PSRAM_MAX_HZ - 1u) / PSRAM_MAX_HZ;
    if (div == 1u && hz > 100000000u) div = 2u;
    uint32_t rx = div;
    if (hz / div > 100000000u) rx += 1u;
    uint32_t period_fs = (uint32_t)(1000000000000000ull / hz);
    uint32_t max_select = (uint32_t)(((uint64_t)PSRAM_MAX_SELECT_NS * 1000000ull) /
                                     (64ull * (uint64_t)period_fs));
    uint32_t min_deselect = (PSRAM_MIN_DESELECT_NS * 1000000u + (period_fs - 1u)) / period_fs -
                            (div + 1u) / 2u;

    uint32_t irq = save_and_disable_interrupts();
    uint32_t t = qmi_hw->m[1].timing;
    t &= ~(QMI_M1_TIMING_CLKDIV_BITS | QMI_M1_TIMING_RXDELAY_BITS |
           QMI_M1_TIMING_MAX_SELECT_BITS | QMI_M1_TIMING_MIN_DESELECT_BITS);
    t |= div << QMI_M1_TIMING_CLKDIV_LSB | rx << QMI_M1_TIMING_RXDELAY_LSB |
         max_select << QMI_M1_TIMING_MAX_SELECT_LSB |
         min_deselect << QMI_M1_TIMING_MIN_DESELECT_LSB;
    qmi_hw->m[1].timing = t;
    __dsb();
    __isb();
    restore_interrupts(irq);
}

bool board_init_clocks(void) {
    /* From 150, at power-on, before anything else is running. The rail
     * goes up first and settles, so it is never the lower of the two
     * while the clock is the higher; it survives a reset, so it is set
     * explicitly on every boot (hardware-notes.md §3). */
    if (clock_get_hz(clk_sys) != BOARD_MHZ * 1000000u) {
        if (clock_get_hz(clk_sys) != BOARD_MHZ_BOOT * 1000000u &&
            !set_sys_clock_khz(BOARD_MHZ_BOOT * 1000u, false)) {
            return false;
        }
        vreg_set_voltage(VREG_VOLTAGE_1_20);
        busy_wait_us_32(1000);
        run_once(flash_timing_scale, BOARD_MHZ / BOARD_MHZ_BOOT);
        if (!set_sys_clock_khz(BOARD_MHZ * 1000u, false)) {
            /* The flash stays slower than it need be; the rail stays up.
             * Neither is a fault, and the caller says the clock failed. */
            return false;
        }
    } else {
        vreg_set_voltage(VREG_VOLTAGE_1_20);
    }
    if (psram_is_available()) psram_timing_set(clock_get_hz(clk_sys));

    /* set_sys_clock_pll otherwise parks clk_peri on the 48 MHz USB PLL,
     * and clk_peri does not follow clk_sys by default. Every derived
     * clock is re-applied by its own driver after this returns
     * (hardware-notes.md §3). */
    clock_configure(clk_peri,
                    0,
                    CLOCKS_CLK_PERI_CTRL_AUXSRC_VALUE_CLK_SYS,
                    clock_get_hz(clk_sys),
                    clock_get_hz(clk_sys));
    return true;
}

/* ---- The PSRAM (hardware-notes.md §2.4) ------------------------------ */

#define PSRAM_BASE BOARD_PSRAM_BASE

/* A 32-bit xorshift: the same sequence on every pass. */
static uint32_t xs32(uint32_t *s) {
    uint32_t x = *s;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return *s = x;
}

/* The offset of word i of the check: word 0, every power-of-two word
 * offset, then PSRAM_CHECK_RANDOM pseudo-random ones over the whole part.
 * Word 0 is where a guest's RAM starts, so it is checked by name. */
#define PSRAM_WORD0 0x5A5AC3C3u
#define PSRAM_CHECK_RANDOM 16384u

static void psram_round_trip(void) {
    xip_cache_clean_all();
    xip_cache_invalidate_all();
}

/* One pass: write pattern ^ inv at each offset, force a round trip,
 * read back; the count of words that differ. */
static uint32_t psram_pass(volatile uint32_t *w, uint32_t words, uint32_t inv) {
    uint32_t bad = 0, seed;
    w[0] = PSRAM_WORD0 ^ inv;
    for (uint32_t o = 1; o < words; o <<= 1) w[o] = (o * 0x9E3779B1u) ^ inv;
    seed = 0x2545F491u;
    for (uint32_t i = 0; i < PSRAM_CHECK_RANDOM; i++) {
        uint32_t o = xs32(&seed) & (words - 1u);
        w[o] = o ^ 0xA5A5A5A5u ^ inv;
    }
    psram_round_trip();
    /* A random offset may land on word 0 or a power of two and overwrite
     * it: check the random ones first, in the order written, and the
     * others only where no random write fell. */
    seed = 0x2545F491u;
    for (uint32_t i = 0; i < PSRAM_CHECK_RANDOM; i++) {
        uint32_t o = xs32(&seed) & (words - 1u);
        if (w[o] != (o ^ 0xA5A5A5A5u ^ inv)) bad++;
    }
    uint32_t v0 = w[0];
    if (v0 != (PSRAM_WORD0 ^ inv) && v0 != (0xA5A5A5A5u ^ inv)) bad++;
    for (uint32_t o = 1; o < words; o <<= 1) {
        uint32_t v = w[o];
        if (v != ((o * 0x9E3779B1u) ^ inv) && v != (o ^ 0xA5A5A5A5u ^ inv)) bad++;
    }
    return bad;
}

bool board_psram_check(board_psram_t *r) {
    memset(r, 0, sizeof(*r));
    r->timing = qmi_hw->m[1].timing;
    if (!psram_is_available()) return false;
    r->bytes = (uint32_t)psram_get_size();
    if (r->bytes == 0u || (r->bytes & (r->bytes - 1u)) != 0u) return false;

    uint64_t t0 = time_us_64();
    volatile uint32_t *w = (volatile uint32_t *)PSRAM_BASE;
    uint32_t words = r->bytes / 4u;
    r->bad = psram_pass(w, words, 0u);
    r->bad += psram_pass(w, words, 0xFFFFFFFFu);
    r->us = (uint32_t)(time_us_64() - t0);
    r->ok = r->bad == 0u;
    return r->ok;
}

/* The die's sensor (hardware-notes.md §8.1). Its ADC input is the last:
 * 4 on the QFN-60 RP2350A, 8 on the QFN-80 RP2350B. The SDK takes that
 * from the board header, and this build says pico2 on a Plus 2 W, whose
 * RP2350B would put input 4 on a floating GPIO that reads as a plausible
 * number. So the package decides, read off the chip. */
static unsigned s_temp_input;

void board_temp_init(void) {
    adc_init();   /* touches no GPIO: the audio PWM on GP26/27 is safe */
    adc_set_temp_sensor_enabled(true);
#if PICO_RP2350
    s_temp_input = (sysinfo_hw->package_sel & SYSINFO_PACKAGE_SEL_BITS) ? 4u : 8u;
#else
    s_temp_input = 4u;
#endif
}

int board_temp_c(void) {
    /* Written directly, not with adc_select_input, whose parameter check
     * is the board header's channel count. */
    hw_write_masked(&adc_hw->cs, s_temp_input << ADC_CS_AINSEL_LSB, ADC_CS_AINSEL_BITS);
    uint32_t sum = 0;
    for (unsigned i = 0; i < 16u; i++) sum += adc_read();   /* ~32 us */
    /* The datasheet's formula, uncalibrated, over the 3.3 V reference:
     * whole degrees are as much as it can say (hardware-notes.md §8.1). */
    float v = (float)sum * (3.3f / 4096.0f / 16.0f);
    float t = 27.0f - (v - 0.706f) / 0.001721f;
    return (int)(t + (t >= 0.0f ? 0.5f : -0.5f));
}

void board_identify(board_info_t *info) {
    memset(info, 0, sizeof(*info));

    info->sdk_board = PICO_BOARD;
#if PICO_RP2350
    info->sdk_platform = "rp2350";
    info->chip = (sysinfo_hw->package_sel & SYSINFO_PACKAGE_SEL_BITS) ? "RP2350A" : "RP2350B";
    info->chip_version = (uint8_t)((sysinfo_hw->chip_id >> 28) & 0xFu);
#elif PICO_RP2040
    info->sdk_platform = "rp2040";
    info->chip = "RP2040";
    info->chip_version = 0;
#else
    info->sdk_platform = "unknown";
    info->chip = "unknown";
    info->chip_version = 0;
#endif

    pico_get_unique_board_id_string(info->unique_id, sizeof(info->unique_id));

    info->clk_sys_hz  = clock_get_hz(clk_sys);
    info->clk_peri_hz = clock_get_hz(clk_peri);
#if PICO_RP2350
    info->qmi_timing  = qmi_hw->m[0].timing;
    info->flash_rfmt  = qmi_hw->m[0].rfmt;
    info->flash_rcmd  = qmi_hw->m[0].rcmd;
    info->vreg_mv     = 550u + 50u * (unsigned)vreg_get_voltage();
#endif
}

void board_log_banner(const board_info_t *info) {
    printf("\npico-coco3 — Tandy Color Computer 3 for the PicoCalc\n");
    /* Build target and physical identity, reported separately and
     * labelled as such (hardware-notes.md §2.1). */
    printf("  build target : board=%s platform=%s\n",
           info->sdk_board, info->sdk_platform);
    printf("  module       : id=%s chip_rev=%u\n",
           info->unique_id, info->chip_version);
#if PICO_RP2350
    /* Which ADC input the die's sensor is (board_temp_init). */
    printf("  package      : %s, temperature on ADC input %u\n",
           (sysinfo_hw->package_sel & SYSINFO_PACKAGE_SEL_BITS) ? "QFN-60 (RP2350A)"
                                                                 : "QFN-80 (RP2350B)",
           (sysinfo_hw->package_sel & SYSINFO_PACKAGE_SEL_BITS) ? 4u : 8u);
#endif
    printf("  clocks       : clk_sys=%lu Hz clk_peri=%lu Hz\n",
           (unsigned long)info->clk_sys_hz, (unsigned long)info->clk_peri_hz);
#if PICO_RP2350
    unsigned div = (info->qmi_timing & QMI_M0_TIMING_CLKDIV_BITS) >> QMI_M0_TIMING_CLKDIV_LSB;
    printf("  flash, core  : QMI clkdiv %u rxdelay %lu (%lu kHz), core rail ~%u mV\n", div,
           (unsigned long)((info->qmi_timing & QMI_M0_TIMING_RXDELAY_BITS) >>
                           QMI_M0_TIMING_RXDELAY_LSB),
           (unsigned long)(div ? info->clk_sys_hz / div / 1000u : 0u), info->vreg_mv);
#endif
}

/* ---- The two stacks (CoCo §16, hardware-notes.md §2.3) ----------- */

/* The SDK's linker script: core 0's stack at the top of SCRATCH_Y, core
 * 1's at the top of SCRATCH_X, each [bottom, top). */
extern uint32_t __StackBottom, __StackTop, __StackOneBottom, __StackOneTop;

#define STACK_PAINT 0xC0C0C0C0u

void board_stacks_paint(void) {
    /* Core 1 is not running: its stack is all paint. */
    for (uint32_t *p = &__StackOneBottom; p < &__StackOneTop; p++) *p = STACK_PAINT;
    /* Core 0's, from the bottom to a margin below this frame. */
    uint32_t *limit = (uint32_t *)((uintptr_t)__builtin_frame_address(0) - 256u);
    for (uint32_t *p = &__StackBottom; p < limit; p++) *p = STACK_PAINT;
}

/* The paint left above the bottom: what the deepest use has not reached. */
static uint32_t untouched(const uint32_t *bottom, const uint32_t *top) {
    const uint32_t *p = bottom;
    while (p < top && *p == STACK_PAINT) p++;
    return (uint32_t)((const uint8_t *)p - (const uint8_t *)bottom);
}

void board_stack_use(board_stack_t *s) {
    s->size[0] = (uint32_t)((uint8_t *)&__StackTop - (uint8_t *)&__StackBottom);
    s->size[1] = (uint32_t)((uint8_t *)&__StackOneTop - (uint8_t *)&__StackOneBottom);
    s->used[0] = s->size[0] - untouched(&__StackBottom, &__StackTop);
    s->used[1] = s->size[1] - untouched(&__StackOneBottom, &__StackOneTop);
}
