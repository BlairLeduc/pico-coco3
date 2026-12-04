/* bench.h — M2's workloads: the 6809 alone on a flat bus (CoCo §7.5,
 * CoCo §17), adapted from pico-oric's bench.
 *
 * Portable, like src/core/: no SDK header and no allocation. The host test
 * (test/host/test_bench.c) and the bench firmware (src/port/bench_main.c)
 * build and run the same programs, so the cycle and instruction counts the
 * board reports are the ones the host checked.
 *
 *   basic  Color BASIC's character fetch, in the direct page where the ROM
 *          copies it, walking a line of sums, and a floating-point add on
 *          unpacked accumulators: a stand-in for the ROM's interpreter
 *          until M3 runs the real one. Written to its shape, not copied.
 *   mix    a long straight line of random documented instructions, every
 *          addressing mode among them and indexed postbytes drawn from
 *          all the documented ones, the oracle's mix: a control that is
 *          not BASIC-shaped. Its code
 *          pages send writes to the slow path, which drops them, so a
 *          random store cannot rewrite it.
 *
 * The CPU's own run loop is what is timed (mc6809_run), in slices of one
 * NTSC field, the shape the machine's loop will have (CoCo §13.1).
 * Either workload also runs on the HD6309 (hd6309_run, design.md §6),
 * in emulation mode, where it must count as the MC6809 does, and in
 * native mode.
 * Only the bus is flat: the bench supplies the slow path (coco3.h).
 */
#ifndef PICO_COCO3_BENCH_H
#define PICO_COCO3_BENCH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "coco3.h"

/* One NTSC field: 262 lines of 57 cycles (CoCo §3.4, CoCo §18: medium).
 * The slice each mc6809_run call is given. */
#define BENCH_SLICE_CYCLES   (262u * 57u)

/* One timed run: 600 fields, ten seconds of an NTSC CoCo. */
#define BENCH_RUN_CYCLES     (600u * BENCH_SLICE_CYCLES)

/* The E clock the share of core 0 is projected at: the NTSC master
 * oscillator over 16, the SAM's rate 0 (CoCo §8.2, CoCo §13.2). */
#define BENCH_GUEST_HZ       (14318180.0 / 16.0)

/* The basic program's results. Each statement of its line stores its sum
 * as a packed five-byte float at BENCH_BASIC_RESULT + 5n; each pass of the
 * line adds one to the 16-bit count at BENCH_BASIC_PASSES. */
#define BENCH_BASIC_RESULT   0x0900u
#define BENCH_BASIC_PASSES   0x0910u
#define BENCH_BASIC_STMTS    3u

/* The mix: this many random instructions, then a jump back. */
#define BENCH_MIX_INSNS      4000u

/* What one timed run (BENCH_RUN_CYCLES) of each workload counts, as
 * test_bench measured them on the host. The firmware compares its own
 * counts with these, and they must be equal: the same code ran. */
#define BENCH_BASIC_RUN_CYCLES   8960403u
#define BENCH_BASIC_RUN_INSNS    2118076u
#define BENCH_MIX_RUN_CYCLES     8960403u
#define BENCH_MIX_RUN_INSNS      1760687u

/* The same on the HD6309 in native mode; in emulation mode the counts are
 * the MC6809's. */
#define BENCH_BASIC_NATIVE_RUN_CYCLES   8960400u
#define BENCH_BASIC_NATIVE_RUN_INSNS    2480255u
#define BENCH_MIX_NATIVE_RUN_CYCLES     8960405u
#define BENCH_MIX_NATIVE_RUN_INSNS      2075033u

/* Which interpreter runs the workload. */
typedef enum {
    BENCH_MC6809,           /* mc6809_run                          */
    BENCH_HD6309,           /* hd6309_run, emulation mode          */
    BENCH_HD6309_NATIVE,    /* hd6309_run, native mode (MD's NM)   */
} bench_cpu_t;

/* The machine, and the flat bus's RAM, which the page table points into:
 * the skeleton's machine owns no RAM yet (coco3.h). */
typedef struct {
    coco3_t  m;
    uint8_t  ram[COCO3_ADDR_SPACE];
    uint8_t  cpu;           /* bench_cpu_t; a load sets the MC6809 */
} bench_t;

/* Clear the machine, assemble the basic program, and point the CPU at it.
 * Every page takes the fast path. */
void bench_basic_load(bench_t *b);

/* Clear the machine, generate the mix from its fixed seed, and point the
 * CPU at it. */
void bench_mix_load(bench_t *b);

/* After a load: run it on `cpu` instead. */
void bench_set_cpu(bench_t *b, bench_cpu_t cpu);

/* Run in BENCH_SLICE_CYCLES slices, each slice's overshoot carried as debt
 * into the next, until at least `cycles` have passed; return the cycles
 * run. */
uint64_t bench_run(bench_t *b, uint64_t cycles);

#endif /* PICO_COCO3_BENCH_H */
