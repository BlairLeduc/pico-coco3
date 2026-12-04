# Milestone log

What each milestone verified, on which board, on what date, and what was
not checked, newest first. `design.md` §6 holds the order of work; this
file keeps the record (EL §14.3).

## M0: the skeleton

On branch `claude/project-thread-97532n`, 2026-12-04 (`design.md` §6).
**Built and checked on the host, and checked on the board, 2026-12-04.**

Copied from pico-coco's `main` at `46b87ff` (its v1.0 release), renamed
`PICO_COCO_` → `PICO_COCO3_`, `COCO_` → `COCO3_` and `coco_` → `coco3_`,
and every `design.md §N` in a copied comment made `CoCo §N`, since it
names pico-coco's section:

- `src/core/`: `mc6809.c`/`.h` unchanged but for the names and the
  cycle tables marked `COCO3_HOT2_DATA`, a new macro in `hot.h` that puts
  a table in SRAM at tier 2 (the owner agreed, 2026-12-04;
  hardware-notes.md §9.11); `mc6821.c`/`.h`; `bus.h` with the tape trap's
  hook left empty; `config.h` cut to the address space; `coco3.h`, the
  CPU and its page table only.
- `src/bench/`: the M2 bench, its RAM moved from the machine into
  `bench_t`, since `coco3_t` owns none.
- `src/port/`: `board.c` at 300 MHz (the sequence from pico-atom's
  `board.c`), the PSRAM's QMI timing set again for that clock
  (`psram_timing_set`, the SDK's arithmetic) and a check of the PSRAM
  (`board_psram_check`, hardware-notes.md §2.4); `main.c`, the skeleton's
  image, which reports the board and repeats the check every ten
  seconds; `bench_main.c` at 300 MHz.
- The build: `PICO_BOARD` is `pimoroni_pico_plus2_rp2350`, so that the
  SDK sets up the 8 MB PSRAM on GPIO 47 before `main`; the Plus 2 and the
  Plus 2 W are both RP2350B with that PSRAM, and the W's radio is unused.
  `tools/build.sh`, `flash.sh`, `uart-log.sh`, `trace/build-xroar.sh` and
  CI, which fails if the CPU oracle skips.

**Checked, 2026-12-04, in a cloud container** (Ubuntu 24.04, GCC 13.3,
CMake 3.28; Arm GNU 13.2.Rel1 and Pico SDK 2.3.1, as CI pins):

- The host build under `-Wall -Wextra -Werror`, strict C11: four tests
  pass (`test_skeleton`, `test_mc6809_behaviour`, `test_bench`,
  `test_mc6821`), and `test_mc6809_oracle` **skipped**, because the
  container's proxy refused XRoar's server. In CI on the same commit
  (`de3d324`, 2026-12-04), with XRoar 1.13's checkout, all five passed,
  the oracle in 1.6 s, and both firmware builds succeeded.
- `test_bench`'s cycle and instruction counts equal pico-coco's for the
  same programs (`bench.h` unchanged).
- A planted bug, LSRA at 3 cycles instead of 2 in `cycles_p1`: `test_bench`
  failed, `test_mc6809_behaviour` passed (it does not count that opcode's
  cycles), and restored, all passed.
- The firmware, development and release builds, clean. `arm-none-eabi-nm`
  puts `cycles_p1`-`cycles_p3`, `mc6809_run` and `ea_indexed` at
  `0x2000xxxx`, in SRAM. `arm-none-eabi-size`: the skeleton image 24,168
  text and 1,136 bss (release 22,328 and 1,120); the bench 72,540 and
  70,316.

**Checked on the board, 2026-12-04**, on the owner's PicoCalc with its
Pimoroni Pico Plus 2 W (RP2350B rev 2, module id 7458DC82A89AAC12) through
the Debug Probe, UART0 on GP2/GP3, firmware at `07a6370`, each image run
for 120 s with `tools/board-run.sh` from a Mac. Logs in `out/board/`
(gitignored): `pico-coco3-20261204-170257.log` and
`pico-coco3-bench-20261204-170531.log`.

- The banner: clk_sys and clk_peri 300,000,000 Hz, core rail ~1,200 mV,
  flash QMI clkdiv 6 with rxdelay 4 (50,000 kHz), SRAM tier 2, no warning.
- The PSRAM: 13 passes, every one ok, 8,388,608 bytes and 0 bad words,
  34,610-34,644 µs a pass, m1 timing `0x604a4303` throughout, which is
  clkdiv 3 and rxdelay 3. The die went from 17 °C at the first pass to
  20 °C by the eighth and held there; the board was cool, so this is not
  the warm soak the step asked for.
- The bench (its banner reads `07a6370-dirty`: the tree held only the
  `board-run.sh` fix below, no firmware source changed): 89 passes, all
  177 result lines `= host`. basic: 8,960,403 guest cycles, 2,118,076
  instructions in 637,227 µs, 90.3 host cycles per instruction (4.230
  guest cycles per instruction), core 0 at 6.4 % for a 0.8949 MHz guest;
  mix: 1,760,687 instructions in 709,726 µs, 120.9 host cycles per
  instruction (5.089), core 0 at 7.1 %. Times vary by 1 µs between
  passes. The die read 20-21 °C.
- `tools/board-run.sh` needed one fix on its first run on a Mac: the
  capture begins with NUL bytes from the UART, so `grep` called the log
  binary, printed no lines and could not see a `FAILED`. It now greps
  with `-a`.

**Not checked:** the PSRAM warm, for more than two minutes; the bench
with its RAM in PSRAM (`design.md` §4, run in pico-coco).
