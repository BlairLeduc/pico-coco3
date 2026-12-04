# Milestone log

What each milestone verified, on which board, on what date, and what was
not checked, newest first. `design.md` §6 holds the order of work; this
file keeps the record (EL §14.3).

## M0: the skeleton

On branch `claude/project-thread-97532n`, 2026-12-04 (`design.md` §6).
**Built and checked on the host; not yet checked on the board.**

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

**Not checked:** anything on the board. `tools/board-run.sh` (added
2026-12-04) does the device step in one command. The step is: flash
`build/uart0/pico-coco3.elf` on the Plus 2 W and read the banner (clk_sys
300 MHz, rail ~1,200 mV, flash QMI divider 6) and the PSRAM's passes (8 MB,
0 bad words, m1 timing with divider 3 and RX delay 3), warm, for a few
minutes; and the bench image, whose counts must print `=`.
