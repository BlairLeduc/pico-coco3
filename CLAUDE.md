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

**Status: a sketch, 2026-11-30.** There is no code. `docs/design.md`
says why this is a project of its own, what carries over from pico-coco,
what is new, and what has to be decided first. **Nothing in it is
decided until the owner says so**, and every guest fact in it is from
memory (§7).

**The first step is a measurement, not code** (`docs/design.md` §4):
pico-coco's M2 bench with the guest's RAM in PSRAM against SRAM, which
decides whether 512 KB is possible at all. It is run in pico-coco, where
the bench exists.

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

pico-coco's D1-D14 were settled for the CoCo 1/2, and `docs/design.md`
§5 lists each as expected to stand, to revisit or replaced. None is
assumed here until the owner confirms it. Expected to stand: a native
emulator, not a port (D1); the CPU and the GIME held to XRoar or MAME by
an oracle, neither ever copied into the tree (D2, D8); the family's menu
and settings (D5); GPL-3.0 (D9); ROMs from the SD card by SHA-1, none
shipped, no flash writes (D10); undocumented opcodes as the chip runs
them (D12); one branch and pull request per milestone (D14). To revisit:
150 MHz and no PSRAM (D3), the picture's placement (D11), and the
HD6309.

**XRoar and MAME are tools, never source.** Clone them into `reference/`
(gitignored); link them only into oracle tests that skip without the
checkout.

## Build and test

Nothing builds yet. When the skeleton is copied from pico-coco
(`docs/design.md` §6), it brings pico-coco's shape: a host build of
`src/core/` under CTest with no Pico SDK, a firmware build with
`tools/build.sh`, both under `-Wall -Wextra -Werror`, CI building both on
every push. Add the commands here once they work.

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
