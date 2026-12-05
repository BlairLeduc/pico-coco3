/* coco3.h — the machine (design.md §2, §6 M2).
 *
 * The CPU (an MC6809E or an HD6309), the page table it reaches memory
 * through (CoCo §8.1, EL §4.1), the GIME's registers and MMU, 128 or
 * 512 KB of RAM, the 32 KB ROM, the two PIAs and the keyboard matrix,
 * and the run loop that times them in oscillator ticks, with the GIME's
 * HS and FS on the PIA0 lines that BASIC counts. The GIME's own
 * interrupts and timer are M3; its picture M4; the cartridge port,
 * the tape and the sound the milestones after (design.md §6).
 *
 * The bus's slow path is bus.c's, and it decodes this machine. A host
 * test or the bench that runs the CPU alone on its own memory supplies
 * bus_read_slow and bus_write_slow itself and uses none of the machine's
 * functions, so bus.c is never linked into it.
 *
 * Load the ROM, then power on (CoCo §13.3): coco3_init, coco3_load_rom,
 * coco3_power_on, in that order.
 *
 * Copy a machine with coco3_copy, never `=`: the page table points into
 * the struct (CoCo §6, EL §2.2).
 */
#ifndef PICO_COCO3_COCO3_H
#define PICO_COCO3_COCO3_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "config.h"
#include "gime.h"
#include "mc6809.h"
#include "mc6821.h"

/* Exactly two pointers, as the siblings' (EL §4.1). A NULL read pointer
 * sends the access to the slow path; a NULL write pointer sends a write
 * there, which is how ROM and I/O are told from RAM. */
typedef struct {
    const uint8_t *read;
    uint8_t       *write;
} page_t;

typedef enum { COCO3_CPU_6809 = 0, COCO3_CPU_6309 = 1 } coco3_cpu_t;

typedef struct {
    unsigned    ram_k;     /* 128 or 512                                  */
    coco3_cpu_t cpu;
} coco3_config_t;

/* The CPU's interrupt sources (mc6809.h). */
#define COCO3_IRQ_PIA0   0x01u
#define COCO3_FIRQ_PIA1  0x01u

typedef struct coco3_s {
    mc6809_t cpu;
    page_t   page[COCO3_PAGE_COUNT];

    coco3_config_t cfg;
    gime_t    gime;
    mc6821_t  pia0, pia1;

    /* Pressed keys: per column, a bit per row. */
    uint8_t  keys[COCO3_KEY_COLS];

    /* Time, in oscillator ticks: the tick count at the CPU cycle count
     * cyc0, and the ticks a cycle takes from there. */
    uint64_t tick0, cyc0;
    uint32_t tpc;

    /* The GIME's lines: line n's HS falls at line0 + n x COCO3_LINE_TICKS,
     * for n from 1 (the first falls a line after RESET). */
    uint64_t line0;
    uint64_t hs_seen;          /* HS edges are accounted up to here      */
    uint64_t hs_change;        /* HS's next change of level after it, or
                                * 0 to work it out; not state            */

    /* FS: its next edge, on line fs_line at that line's vertical-border
     * point, falling or rising; the lines the field it began has; and
     * the tick it last fell, where the field began. */
    uint32_t fs_line;
    bool     fs_rising;
    uint32_t field_lines;
    uint64_t field_start;
    uint32_t fields;

    uint64_t irq_due[COCO3_PIA_PORTS]; /* PIA0 A, B, PIA1 A, B: a rise due */
    uint64_t due_first;        /* the first of them, UINT64_MAX for none,
                                * or 0 to work it out; not state         */

    /* The sound bus's level, to COCO3_SOUND_LEVEL_MAX, for PB1's feedback,
     * and whether XRoar's sound has fed it back yet (coco3.c). */
    uint32_t sound_level;
    bool     sound_fed;

    uint32_t ram_mask;         /* RAM's size less one                     */
    bool     rom_present;

    /* The trace driver's hook (tools/trace/coco3-trace.c): when set, each
     * run slice is one step, an instruction, an interrupt's entry or a
     * cycle of a wait, and the hook is called after it. NULL in the
     * emulator. */
    void   (*step_hook)(struct coco3_s *m);
    void    *hook_ctx;

    /* RAM is the caller's, ram_k KB of it (coco3_init): on the board
     * 512 KB is in PSRAM, outside the struct (design.md §4). */
    uint8_t *ram;
    uint8_t  rom[COCO3_ROM_SIZE];
} coco3_t;

/* 512 KB and an MC6809, as XRoar's coco3. */
void     coco3_config_default(coco3_config_t *cfg);

/* Every field cleared, the configuration taken, the page table built
 * over `ram`, which holds cfg->ram_k KB and is the caller's. Load the
 * ROM next, then power on. */
void     coco3_init(coco3_t *m, const coco3_config_t *cfg, uint8_t *ram);

/* Super Extended Color BASIC, 32 KB. False for any other length. */
bool     coco3_load_rom(coco3_t *m, const uint8_t *data, size_t len);

/* RAM cleared (CoCo §13.3), then RESET. */
void     coco3_power_on(coco3_t *m);

/* The RESET line: the CPU, both PIAs and the GIME. */
void     coco3_reset(coco3_t *m);

/* Whole instructions until at least `ticks` have passed; returns the true
 * count, and the caller carries the overshoot (CoCo §6, EL §2.2). */
uint32_t coco3_run(coco3_t *m, uint32_t ticks);

/* To the next fall of FS, where a field begins, and past any boundary
 * already there. Returns the ticks run. */
uint32_t coco3_run_field(coco3_t *m);

/* The time now, in ticks. */
uint64_t coco3_ticks(const coco3_t *m);

/* Where a CPU address below $FF00 is in RAM through the MMU as it is
 * now, or -1 where it is ROM or the cartridge. */
int32_t  coco3_ram_index(const coco3_t *m, uint16_t a);

/* A key, by the matrix's own row and column. */
void     coco3_key_set(coco3_t *m, int row, int col, bool down);

/* The machine's copy: never `=`, since the page table points into the
 * struct and the RAM (CoCo §6, EL §2.2). dst keeps its own RAM, which
 * takes src's bytes and must be as large. */
void     coco3_copy(coco3_t *dst, const coco3_t *src);

/* The slow path's decode, for bus.c. */
uint8_t  coco3_slow_read(coco3_t *m, uint16_t a);
void     coco3_slow_write(coco3_t *m, uint16_t a, uint8_t v);

#endif /* PICO_COCO3_COCO3_H */
