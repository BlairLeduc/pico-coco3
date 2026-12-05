/* main.c — bring-up, then the two cores' loops (design.md §6 M5).
 *
 * Core 0 owns the CPU and the machine; core 1 owns the LCD, the
 * southbridge, the card and the log's way out (CoCo §6). main() sets the
 * clock to 300 MHz with the PSRAM verified (D3), logs the banner, paints
 * the stacks, starts core 1 and waits while it brings up the panel and
 * finds Super Extended BASIC on the card (roms.h); then loads it, powers
 * the CoCo 3 on with 128 KB in SRAM, and becomes core 0's loop. Without
 * the ROM, core 1 shows a page that says so, and core 0 waits.
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "hardware/sync.h"
#include "pico/multicore.h"
#include "pico/stdlib.h"

#include "board.h"
#include "coco3.h"
#include "core0.h"
#include "core1.h"
#include "handoff.h"
#include "keymatrix.h"
#include "log.h"
#include "pico_coco3_version.h"
#include "roms.h"

/* The guest lives in .bss, not the heap: src/core/ has no allocator, and
 * static is what makes the memory budget a link-time fact. 512 KB in
 * PSRAM is M6's (design.md §4). */
static coco3_t     g_coco;
static uint8_t     g_ram[COCO3_RAM_SMALL];
static keymatrix_t g_keys;
static board_info_t g_board;

int main(void) {
    /* The clock first, so the UART's divider is worked out from the
     * clock that stays. */
    bool clocks_ok = board_init_clocks();
    stdio_init_all();
    board_temp_init();
    board_identify(&g_board);

    /* Core 1 is not running yet, so printf may block. */
    board_log_banner(&g_board);
    printf("  firmware     : %s (M5)\n", PICO_COCO3_VERSION);
    if (!clocks_ok) printf("  WARNING: clk_sys is not at 300 MHz (design.md §5, D3)\n");
    board_psram_t ps;
    board_psram_check(&ps);
    printf("  psram        : %s, %lu bytes, %lu bad words, %lu us (unused until M6)\n",
           ps.ok ? "ok" : "FAILED", (unsigned long)ps.bytes, (unsigned long)ps.bad,
           (unsigned long)ps.us);

    board_stacks_paint();
    keymatrix_init(&g_keys);
    handoff_init();

    multicore_launch_core1(core1_main);
    while (!g_c1.ready) sleep_ms(1);
    __dmb();

    /* From here on core 0 logs through the ring core 1 drains. */
    log_printf("  i2c          : %lu Hz, southbridge version %ld\n",
               (unsigned long)g_c1.i2c_hz, (long)g_c1.sb_version);
    log_printf("  lcd          : spi %lu Hz, lcd_init %lu us\n", (unsigned long)g_c1.spi_hz,
               (unsigned long)g_c1.lcd_us);
    const roms_report_t *r = &g_boot.report;
    log_printf("  rom          : %s%s%s, %u files of its size looked at, %lu us (mount %d)\n",
               roms_state_str(r->state), r->state == ROMS_FOUND ? ", " : "",
               r->state == ROMS_FOUND ? r->name : "", r->looked, (unsigned long)r->us,
               r->fresult);
    if (r->state != ROMS_FOUND) {
        log_printf("  guest        : not started; turn off and on with the ROM in %s\n",
                   ROMS_DIR);
        for (;;) sleep_ms(1000);
    }

    coco3_config_t cfg;
    coco3_config_default(&cfg);
    cfg.ram_k = 128;
    coco3_init(&g_coco, &cfg, g_ram);
    coco3_load_rom(&g_coco, g_boot.rom, COCO3_ROM_SIZE);   /* load, then power on */
    coco3_power_on(&g_coco);
    log_printf("  guest        : CoCo 3, %u KB in SRAM, %s, %lu ticks a field, hot code in SRAM "
               "to tier %u\n", cfg.ram_k, cfg.cpu == COCO3_CPU_6309 ? "HD6309" : "MC6809E",
               (unsigned long)COCO3_FIELD_TICKS, (unsigned)PICO_COCO3_RAM_TIER);

    core0_run(&g_coco, &g_keys);
}
