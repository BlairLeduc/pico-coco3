/* main.c — the skeleton's image (design.md §6, M0).
 *
 * The board brought up as the emulator will run on it: 300 MHz with the
 * core rail at 1.20 V, and the PSRAM verified before anything trusts it
 * (design.md §5 D3, hardware-notes.md §2.4, §3). Both are reported over
 * the debug UART, and the check repeats every ten seconds with the die's
 * temperature, so that a soak shows whether the timing holds warm. The
 * emulator grows into this file from M2 on.
 */
#include <stdbool.h>
#include <stdio.h>

#include "pico/stdlib.h"

#include "board.h"
#include "pico_coco3_version.h"

static board_info_t g_board;

static void report(unsigned pass, const board_psram_t *r) {
    printf("psram pass %u: %s, %lu bytes, %lu bad words, %lu us, m1 timing 0x%08lx, die %d C\n",
           pass, r->ok ? "ok" : "FAILED", (unsigned long)r->bytes, (unsigned long)r->bad,
           (unsigned long)r->us, (unsigned long)r->timing, board_temp_c());
}

int main(void) {
    bool clocks_ok = board_init_clocks();
    stdio_init_all();
    board_temp_init();
    board_identify(&g_board);

    board_log_banner(&g_board);
    printf("  firmware     : %s (M0 skeleton)\n", PICO_COCO3_VERSION);
    printf("  SRAM tier    : %d\n", PICO_COCO3_RAM_TIER);
    if (!clocks_ok)
        printf("  WARNING: clk_sys is not at 300 MHz (design.md §5, D3)\n");

    board_psram_t r;
    for (unsigned pass = 1;; pass++) {
        board_psram_check(&r);
        report(pass, &r);
        busy_wait_ms(10000);
    }
}
