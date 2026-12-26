/* main.c — bring-up, then the two cores' loops (design.md §6 M5).
 *
 * Core 0 owns the CPU and the machine; core 1 owns the LCD, the
 * southbridge, the card and the log's way out (CoCo §6). main() sets the
 * clock to 300 MHz with the PSRAM verified (D3), logs the banner, paints
 * the stacks, starts core 1 and waits while it brings up the panel and
 * finds Super Extended BASIC on the card (roms.h); then loads it, powers
 * the CoCo 3 on with 512 KB in PSRAM (design.md §6 M6), or 128 KB in
 * SRAM in the control build, and becomes core 0's loop. Without the ROM,
 * or in a 512 KB build without verified PSRAM, core 0 waits and logs
 * why.
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "hardware/sync.h"
#include "pico/multicore.h"
#include "pico/binary_info.h"
#include "pico/stdlib.h"

#if PICO_COCO3_AUDIO
#include "audio.h"
#endif
#include "board.h"
#include "carts.h"
#include "coco3.h"
#include "core0.h"
#include "core1.h"
#include "dskio.h"
#include "handoff.h"
#include "keymatrix.h"
#include "log.h"
#include "piouart.h"
#include "pico_coco3_version.h"
#include "roms.h"
#include "rtc.h"
#include "settingsio.h"

bi_decl(bi_program_version_string(PICO_COCO3_VERSION));
bi_decl(bi_program_description("Tandy Color Computer 3 emulator for PicoCalc"));

/* The guest lives in .bss, not the heap: src/core/ has no allocator, and
 * static is what makes the memory budget a link-time fact. Its RAM is
 * the PSRAM's first 2 MB, verified at boot, whatever size the settings
 * choose (design.md §4, §6 M11). */
static coco3_t     g_coco;
static keymatrix_t g_keys;
/* The cartridges' ROMs, read straight in by core 1 (carts.h). */
uint8_t *const g_cart_pool = g_coco.cart;
/* A Games Master Cartridge's, in the PSRAM, set before core 1 starts. */
uint8_t *g_cart_banks;
static board_info_t g_board;

int main(void) {
    /* The clock first, so the UART's divider is worked out from the
     * clock that stays. */
    bool clocks_ok = board_init_clocks();
    stdio_init_all();
#if PICO_COCO3_LOG_PIO
    /* UART0 is the RS-232 pak's: the log on PIO, on the same pins
     * (piouart.h, design.md §6 M14). */
    piouart_init(PICO_COCO3_LOG_TX, PICO_COCO3_LOG_RX, 115200u);
#endif
    board_temp_init();
    board_identify(&g_board);
    g_boot.board = g_board;

    /* Core 1 is not running yet, so printf may block. */
    board_log_banner(&g_board);
    printf("  firmware     : %s (M16)\n", PICO_COCO3_VERSION);
    if (!clocks_ok) printf("  WARNING: clk_sys is not at 300 MHz (design.md §5, D3)\n");
    board_psram_t ps;
    board_psram_check(&ps);
    /* The disks' images after the guest's RAM (dskio.h, design.md §6
     * M10). */
    bool disks_ok = dskio_init(ps.ok, ps.bytes);
    if (ps.ok && ps.bytes >= CARTS_BANKS_AT + COCO3_BANKED_MAX)
        g_cart_banks = (uint8_t *)(BOARD_PSRAM_BASE + CARTS_BANKS_AT);
    printf("  psram        : %s, %lu bytes, %lu bad words, %lu us%s%s\n",
           ps.ok ? "ok" : "FAILED", (unsigned long)ps.bytes, (unsigned long)ps.bad,
           (unsigned long)ps.us, ", the guest's RAM",
           disks_ok ? ", the disks" : ", no disks");

    board_stacks_paint();
    keymatrix_init(&g_keys);
    handoff_init();

    multicore_launch_core1(core1_main);
    while (!g_c1.ready) sleep_ms(1);
    __dmb();

#if PICO_COCO3_AUDIO
    /* After the LCD, which claims DMA channel 0 (audio.h). The ring
     * plays silence until the first field's samples are pushed. */
    audio_init();
#endif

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

    if (!ps.ok || ps.bytes < COCO3_RAM_MAX) {
        if (!ps.ok)
            log_printf("  guest        : not started; the PSRAM did not verify, and the "
                       "guest's RAM needs it\n");
        else
            log_printf("  guest        : not started; the PSRAM has %lu bytes, and the "
                       "guest's RAM needs %lu\n", (unsigned long)ps.bytes,
                       (unsigned long)COCO3_RAM_MAX);
        for (;;) sleep_ms(1000);
    }
    uint8_t *ram = (uint8_t *)BOARD_PSRAM_BASE;
    /* The settings' RAM and CPU (settings.h), which core 1 read off the
     * card before g_c1.ready. */
    coco3_config_t cfg;
    coco3_config_default(&cfg);
    cfg.ram_k = coco3_ram_k(g_ui.set.ram_k);
    cfg.cpu = g_ui.set.cpu;
    cfg.gime = g_ui.set.gime;
    cfg.banks = g_cart_banks;
    /* The port is the settings', which core 1 read into the pool, which
     * coco3_init leaves; core0_power_on fits it (carts.h). */
    coco3_init(&g_coco, &cfg, ram);
#if PICO_COCO3_AUDIO
    uint32_t rate_num, rate_den;
    audio_rate(&rate_num, &rate_den);
    coco3_audio_set_rate(&g_coco, rate_num, rate_den);
#endif
    coco3_load_rom(&g_coco, g_boot.rom, COCO3_ROM_SIZE);   /* load, then power on */
    handoff_boot_done();
    core0_power_on(&g_coco, cfg.ram_k, cfg.cpu, cfg.gime);
    char port[96];
    carts_describe(&g_boot.port, port, sizeof port);
    log_printf("  cartridge    : %s; %u KB of the pool used\n", port,
               (unsigned)(g_coco.port.pool_used / 1024u));
    if (r->img_found[CART_IMG_DISK])
        log_printf("  disks        : Disk BASIC 1.1 from %s, %u disk%s in (%s)%s\n", r->img_name[CART_IMG_DISK],
                   g_boot.disks_in, g_boot.disks_in == 1 ? "" : "s", SETTINGSIO_PATH,
                   cart_rsdos(&g_coco) ? "" : "; no controller fitted");
    else
        log_printf("  disks        : none; Disk BASIC 1.1 is not in %s\n", ROMS_DIR);
    /* M14's images, for the kinds that name them (carts.h). */
    for (unsigned i = CART_IMG_DISK + 1u; i < CART_IMGS; i++)
        log_printf("  cart rom     : %s %s%s\n", cart_images[i].file,
                   r->img_found[i] ? "from " : "not in " ROMS_DIR, r->img_found[i] ? r->img_name[i] : "");
    log_printf("  clock        : %s, %lu s from 2000\n",
               g_clock.source == RTC_DS3231 ? "the DS3231" : "none, from 2000-01-01",
               (unsigned long)g_clock.secs);
    log_printf("  guest        : CoCo 3, %u KB in PSRAM, %s, the %s GIME, %lu ticks a field, hot code in SRAM "
               "to tier %u\n", g_ui.ram_k, g_ui.cpu == COCO3_CPU_6309 ? "HD6309" : "MC6809E",
               settings_gime_str(g_ui.gime),
               (unsigned long)COCO3_FIELD_TICKS, (unsigned)PICO_COCO3_RAM_TIER);

#if PICO_COCO3_AUDIO
    log_printf("  audio        : PWM GP26/GP27, %lu/%lu Hz, %lu ticks per %lu samples, the "
               "drives' sounds %s, volume %u; core 0 paced on the queue\n", (unsigned long)rate_num,
               (unsigned long)rate_den, (unsigned long)g_coco.pcm.num,
               (unsigned long)g_coco.pcm.den, g_ui.set.disk_sounds ? "on" : "off",
               g_ui.set.volume);
#else
    log_printf("  audio        : off; pacing on the microsecond timer\n");
#endif

    core0_run(&g_coco, &g_keys);
}
