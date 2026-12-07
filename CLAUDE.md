# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## What this repository is

A **Tandy Color Computer 3 emulator for the ClockworkPi PicoCalc**, to be
written in C against the Raspberry Pi Pico SDK, for the CoCo 3 only. The
guest is an MC6809E at 0.89 or 1.79 MHz with a GIME (MMU, video, timer
and interrupts in one part), two MC6821 PIAs, 128 or 512 KB of RAM,
Super Extended Color BASIC and a cartridge port. It is a member of the
pico-atom family and a sibling of **pico-coco** (the CoCo 1/2), from
which it takes its 6809, PIAs, cartridges and port layer
(`docs/design.md` §1, §2).

**Status: M14, the sound and RS-232 paks, 2026-12-06**
(`docs/design.md` §6, `docs/milestones.md`): on M1's CPU (the MC6809E and
the HD6309 from one source, each held to XRoar by its oracle),
`src/core/gime.c` is the GIME's MMU and interrupt registers and
`src/core/coco3.c` the machine, with the GIME's lines, field, timer and
interrupts timed lazily. Super Extended BASIC boots to OK on the host and
agrees with XRoar 1.13's coco3 instruction for instruction
(`tools/trace/trace-coco3.sh`), and a stand-in ROM holds the interrupts
the same way. The picture is caught a line at a time into a frame and
drawn by `src/core/video.c`, held to XRoar's GIME tick for tick by
`test_video_oracle`; `tools/coco3-shot.c` writes a field as an image.
On the board (M5), core 1 finds the ROM in `/coco/roms/` on the card by
SHA-1 and presents each field's changed rows through `src/core/panel.c`
(640 ticks averaged to 320 and centred, or by the panel's RGB stripes, Alt+V), while
core 0 runs the guest at 0.89 or 1.79 MHz from PSRAM (M6), under the
60 % goal (headroom for later work, watched but not a hard limit). M7
added the RS-DOS controller and disks served from the card; M8 the sound
bus on the speaker (core 0 paced on the audio queue), `/coco/coco3.ini`
and the menu (Alt+M), which chooses the RAM, the CPU and the disks.
M9 boots NitrOS-9 3.3.0's Level 2 disks on both CPUs, with no change to
the machine (`test_os9`; `tools/fetch-os9.sh` fetches the disks), core 0
at most 51 % busy on the board. M10 holds each disk image whole in the
PSRAM past the cache (`src/core/dskimg.c`), core 0 serving the tracks
itself and core 1 putting the changes back on the card once the drives
are quiet. M11 gives the guest 128 KB, 512 KB, 1 MB or 2 MB, all in
PSRAM, with XRoar's memory extension adding two bits to the GIME's bank
registers past 512 KB; each 8 KB block is reached through a table of
its places. M12 saves the machine to four slots on the card and loads
it back (`src/core/snapshot.c`, `src/port/snapio.c`; the menu's
Snapshots page, F4), into another RAM or CPU by powering on as the
state first. M13 adds the cartridge port: ROM paks from `/coco/carts/`
started by the CART line on the Q clock, the Multi-Pak and the
SmartWatch (`src/core/cart.c`, `src/port/carts.c`), chosen from Setup's
last rows or the settings' `cart`, `slot1`-`slot4` and `mpi_switch`, and
read in at a hard reset; checked on the board on 2026-12-06. M14 adds
pico-coco's sound and RS-232 paks: the Orchestra-90 (stereo, `stereo`),
the Speech/Sound Cartridge and the Deluxe RS-232 Program Pak, its 6551's
/IRQ on CART to CB1 and the GIME's EI0, its line UART0 on GP0/GP1 with
the UART0 build's log on PIO (`src/port/serial.c`, `piouart.c`); their
ROMs from `/coco/roms/` by SHA-1, snapshots version 3; checked on the
host, and on the board on 2026-12-06 (`tools/board-m14.sh`), heard by
the owner. Guest facts
in `design.md` are from memory until §7 says how they were settled.

**The PSRAM bench ran on 2026-12-03** (`docs/design.md` §4): 512 KB in
PSRAM meets the 60 % goal with core 1 idle, and is well over it at 1.79 MHz with core
1 contending for the XIP cache. With the real presenter (M6) it costs
core 0 under a point, or 6 points drawing on HSCREEN 2.

## The documents

| File | Authority on |
|---|---|
| `docs/design.md` | the **guest** and the shape of this project's code: the decisions to make, the order of work, the unverified facts |
| `docs/hardware-notes.md` | the **host**: PicoCalc wiring, protocols, timing, measured costs, quirks |
| `docs/emulator-lessons.md` | what pico-atom, pico-jupiter-ace, pico-oric and pico-coco taught about writing any emulator on the PicoCalc |

**Cross-references are load-bearing.** `design.md` writes `HW §N` for
hardware-notes, `EL §N` for emulator-lessons, `CoCo §N` for pico-coco's
design and plain `§N` for itself. Keep the section numbers accurate when
editing; add new sections at the end of a section rather than
renumbering. `hardware-notes.md` and `emulator-lessons.md` are
**portable**: they travel between projects (copied from pico-coco on
2026-11-30), so they may cite each other but never `design.md`, this
file or a source file. New facts about the PicoCalc belong in
`hardware-notes.md`, and what generalises in `emulator-lessons.md`, each
written to stand alone.

**Notation:** `$XXXX` is a guest address or value, in documents and
comments, as the 6809 world writes hex. `0x` is a host value, and is what
C code uses.

Documents are written in British spelling and in the plain, measured
style of the existing ones: say what was checked, on what, and when. The
CoCo's word is *disk*.

## The siblings

`../pico-coco` (CoCo 1/2), `../pico-atom` (Acorn Atom) and `../pico-oric`
(Oric) are emulators for the same hardware, by the same author, under the
same licence. pico-coco is the nearest and the latest; where it and an
older sibling both have a file, pico-coco's is the one taken.

- **Read the siblings, never edit them** from this project. The PSRAM
  bench (§4) is pico-coco's work, done there on its own branch.
- Rename `PICO_COCO_` → `PICO_COCO3_`, `COCO_` → `COCO3_` and `coco_` →
  `coco3_` (agreed by the owner, 2026-11-30). Change
  the `design.md §N` references in comments to this project's sections.
- **Bring the tests with it.** A copied module counts as reused only once
  its sibling's tests pass here under the new names.
- A copied file brings its `THIRD-PARTY.md` entry.
- Anything that moves into the core, or between the two cores, is
  searched for `sleep_` (EL §2.3).

## Settled and unsettled decisions

The owner settled `docs/design.md` §5 on 2026-12-02. Confirmed from
pico-coco: a native emulator, not a port (D1); the CPU and the GIME held
to XRoar or MAME by an oracle, neither ever copied into the tree (D2,
D8); the family's menu and settings (D5); GPL-3.0 (D9); ROMs from the SD
card by SHA-1, none shipped, no flash writes (D10); undocumented opcodes
as the chip runs them (D12); one branch and pull request per milestone
(D14). Replaced: **300 MHz with PSRAM** for 512 KB (D3); every mode
**centred at 1:1**, 640-wide modes averaged to 320 (D11); and the
**HD6309 is required**.

**XRoar and MAME are tools, never source.** Clone them into `reference/`
(gitignored); link them only into oracle tests that skip without the
checkout.

## Build and test

```sh
# host: src/core/ with the system compiler, no Pico SDK, under CTest
cmake -S . -B build/host -DPICO_COCO3_HOST=ON -DCMAKE_BUILD_TYPE=Debug
cmake --build build/host -j
ctest --test-dir build/host --output-on-failure

# the CPU and picture oracles need XRoar's checkout; re-run cmake after it
# (XROAR_UPSTREAM=https://github.com/stahta01/xroar.git where a proxy
# refuses XRoar's own server: the commit is pinned and checked)
tools/trace/build-xroar.sh --checkout-only

# the trace diff (design.md §6 M2): XRoar headless (needs xxd), the host
# build's coco3-trace, and the ROM in roms/ (COCO3_ROM names a clean image
# for XRoar); -synth uses a stand-in ROM and needs none
tools/trace/build-xroar.sh
tools/trace/trace-coco3.sh -fields 600            # -ram 128|512|1024|2048 (512), -cpu 6309
tools/trace/trace-coco3.sh -synth -fields 600
tools/trace/trace-coco3.sh -mpi 3 -mpi-rsdos 3 -fields 600   # a Multi-Pak, the controller in slot 3
tools/trace/trace-coco3.sh -cart orch90 -fields 600           # the Orchestra-90 (roms/orch90.rom)

# MAME's sp0256.cpp for test_sp0256's oracle; re-run cmake after it
tools/mame/fetch-mame.sh

# a field of the picture as the panel will show it (design.md §6 M4)
build/host/coco3-shot -type 'WIDTH 40\n' out/shot.ppm   # BASIC, the ROM in roms/
build/host/coco3-shot -card 2 out/card2.ppm              # a test card, no ROM

# firmware: the newest SDK and toolchain under ~/.pico-sdk, unless
# PICO_SDK_PATH names one that exists
tools/build.sh                                            # build/pico/pico-coco3.uf2
tools/build.sh -DPICO_COCO3_UART=OFF build/pico-release   # the build that ships
tools/build.sh -DPICO_COCO3_UART_PORT=0 build/uart0       # the owner's Plus 2 W, with its DS3231

# hardware: the Debug Probe's SWD and UART, the Mac's display kept awake
tools/board-run.sh                   # build, flash and log the skeleton, 60 s
tools/board-run.sh bench 120         # the bench image, 120 s; out/board/*.log
tools/board-m5.sh                    # core 0's load, the presenter on and off
tools/board-view.sh                  # the panel's views, WIDTH 80 left on screen
tools/board-m6.sh                    # core 0: 512 KB PSRAM, 128 KB SRAM, presenter off
tools/board-m8.sh                    # the menu over the UART (RS opens it), a SOUND, the HD6309
tools/board-m9.sh                    # NitrOS-9 on both CPUs, core 0's load under its workloads
tools/board-m11.sh                   # the same in 2 MB, set from Setup
tools/board-m12.sh                   # snapshots: save and load in 512 KB and 2 MB, across machines
tools/board-m13.sh                   # the port from Setup: a Multi-Pak, the SmartWatch, a test pak
tools/board-m14.sh                   # the RS-232 pak (RS232_PORT=/dev/cu.usbserial-*), Orchestra-90, SSC
tools/build.sh -DPICO_COCO3_PRESENT=OFF build/control   # core 1 draws nothing
# or by hand:
tools/uart-log.sh 60 out/m0/run.log &
tools/flash.sh build/uart0/pico-coco3.elf
```

Both targets build under `-Wall -Wextra -Werror`, and CI builds both on
every push, with and without the UART, and fails if an oracle skips.

- **No ROM is committed.** Host tests find ROMs in `roms/` by SHA-1 and
  **skip** without them. A skip is not a pass.
- **Tests use no framework**: `test_util.h` with `CHECK` and `TEST_DONE`,
  one binary per area, exit 77 for a skip. Assert behaviour by executing
  it, give a timing test a control that must fail, and plant bugs one at
  a time to show a test bites.
- **A golden image proves nothing until someone has looked at it.**
- Linux glibc's strict C11 hides `M_PI` and friends; compile new host
  code strictly before pushing.

## Architecture rules to carry over

From pico-coco, where each one was paid for:

- **`src/core/` never includes an SDK header and never allocates.** State
  lives in the machine's struct or in buffers sized in `config.h`.
  `src/port/` is the only place SDK headers belong.
- **The run function is the seam**: it runs whole instructions until at
  least the requested time has passed and returns the true count; the
  caller carries the debt. Never add a "run exactly N" variant.
- **Copy a machine with its copy function, never `=`**: the page table
  points into the struct, and with the GIME's MMU it will point into
  more of it.
- **The cartridge port is one interface** (pico-coco's `cart.h`): kinds
  in an enumeration and a union, no function pointers, so a machine still
  copies and saves whole.
- **Planting a bug: wait a second, touch the file when it is restored,
  and stop on a compiler error** (EL §3.3).

## Hardware invariants

From `hardware-notes.md` §10. Each one cost real debugging time on a
sibling:

- `spi_set_format()` and the `D/CX` write go **before** CS low (the 40 ns
  CS-high rule).
- Never touch the LCD from an interrupt handler, and never mask
  interrupts around a blit. Audio has a ~3.5 ms refill deadline.
- **Core 1 never calls `sleep_us`/`sleep_ms`**: their alarm IRQ runs on
  core 0, in the middle of the guest. Use `busy_wait_us_32` (HW §9.7).
- **Core 0 never calls `printf` once the guest runs.** It logs into a
  ring that core 1 drains.
- No flash writes: settings go to a text file on the card, written
  through `.new` and a rename.
- `main()` sets the core rail explicitly, because it survives a reset
  (HW §3).
- **PSRAM is verified before it is trusted**, and shares the XIP cache
  with flash code (HW §2.4).
- Keep a Mac's display awake while the Debug Probe is in use
  (`caffeinate -d`): a sleeping display wedges the probe (HW §2.7).

## Unverified constants

`docs/design.md` §7 lists every guest fact written from memory, with a
confidence for each. **Do not treat the design as authoritative for a
low or medium row.** Settle the row from a primary source (the GIME's
documentation, a schematic, or best, **the real ROM executed** on the
host harness), record in §7 how and when it was settled, then make it a
`#define`.

## Measurement discipline

Every performance figure in `design.md` is an estimate until a
measurement replaces it. Keep the estimate next to the measurement.
Measure each feature against a control build in the same sitting, and
write results to a file. "Built" and "done" are different words: a
milestone with a device step is done only once it has been checked on the
device.

## Comments

Comments cite the document next to any decision that looks arbitrary,
e.g. `(design.md §4)` or `(hardware-notes.md §2.4)`, rather than
restating the reasoning.
