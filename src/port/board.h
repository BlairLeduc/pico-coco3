/* board.h — clocks, the PSRAM and board identification (design.md §4,
 * §5 D3; CoCo §4).
 *
 * hardware-notes.md §2.1: record physical board identity separately from
 * the SDK build target. A banner saying board=pico2 identifies
 * compilation settings, not the installed module.
 */
#ifndef PICO_COCO3_BOARD_H
#define PICO_COCO3_BOARD_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    const char *sdk_board;      /* what we were compiled for            */
    const char *sdk_platform;
    char        unique_id[17];  /* physical: the module's flash id      */
    const char *chip;           /* physical: RP2350A or B, by package   */
    uint8_t     chip_version;   /* physical: RP2350 revision, 0 if n/a  */
    uint32_t    clk_sys_hz;
    uint32_t    clk_peri_hz;
    uint32_t    qmi_timing;     /* flash XIP's, as the clock left it     */
    uint32_t    flash_rfmt, flash_rcmd; /* its read format and command, as found:
                                 * 03h on one wire is slow (hardware-notes.md §3) */
    unsigned    vreg_mv;        /* the core rail, as set                 */
} board_info_t;

/* Set clk_sys to 300 MHz with the core rail at 1.20 V, the flash's and
 * the PSRAM's QMI timing set for it, and put clk_peri on it (design.md
 * §5 D3, hardware-notes.md §3). Call it first in main(), before any
 * peripheral is brought up: every one derives its rate from the clock it
 * finds. Returns false if the PLL would not take it. */
bool board_init_clocks(void);

/* The PSRAM, as the SDK set it up before main (8 MB on CS1, GPIO 47, by
 * the board header) and as the check found it. */
typedef struct {
    bool     ok;            /* set up, and every word read back          */
    uint32_t bytes;         /* its size, 0 if the SDK found none         */
    uint32_t bad;           /* words that read back wrong                */
    uint32_t us;            /* the check's time                          */
    uint32_t timing;        /* qmi_hw->m[1].timing when checked          */
} board_psram_t;

/* Verify the PSRAM before anything trusts it (hardware-notes.md §2.4): a
 * word at every power-of-two offset and 16,384 pseudo-random ones over
 * the whole part, written, forced through the XIP cache, read back, then
 * the same inverted. Destroys its contents. True if every word held. */
bool board_psram_check(board_psram_t *r);

/* The PSRAM's cached window: CS1, after the 16 MB flash window. Only
 * once board_psram_check has passed (hardware-notes.md §2.4). */
#define BOARD_PSRAM_BASE 0x11000000u

/* The same, past the XIP cache: a read or write here neither allocates
 * nor evicts a line (hardware-notes.md §9.3). Memory reached here must
 * never be reached through the cached window, or a line there goes
 * stale. */
#ifndef BOARD_PSRAM_NOCACHE   /* the host tests' is an array (card_sim) */
#define BOARD_PSRAM_NOCACHE 0x15000000u
#endif

/* The die temperature, hardware-notes.md §8.1: init once, then whole
 * degrees C, uncalibrated, averaged over sixteen conversions. Core 1's. */
void board_temp_init(void);
int  board_temp_c(void);

void board_identify(board_info_t *info);

/* Each core's stack: its size and the most of it ever used, in bytes. */
typedef struct {
    uint32_t size[2], used[2];
} board_stack_t;

/* Paint core 1's whole stack and core 0's below the caller (CoCo §16,
 * hardware-notes.md §2.3). Call from main(), before core 1 starts. */
void board_stacks_paint(void);

/* The high-water marks: read the paint. Either core may call it. */
void board_stack_use(board_stack_t *s);
void board_log_banner(const board_info_t *info);

#endif /* PICO_COCO3_BOARD_H */
