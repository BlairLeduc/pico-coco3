# pico-coco3: design

A **Tandy Color Computer 3** emulator for the **ClockworkPi PicoCalc**,
written in C against the Raspberry Pi Pico SDK. It is a member of the
pico-atom family, and a sibling of **pico-coco**, the CoCo 1/2 emulator,
from which it takes its 6809, its PIAs, its cartridge port and its port
layer. It is not pico-coco with a CoCo 3 added: that project serves the
CoCo 1/2 alone (pico-coco D6), and stays the faithful CoCo 1/2.

**Status: a sketch**, written 2026-11-30 from a conversation with the
owner about whether a CoCo 3 belongs in pico-coco or in a project of its
own. Nothing here is decided until the owner says so; nothing is built.
The owner settled §5's rows on 2026-12-02, and §4's bench ran on
2026-12-03.
The guest facts in it are written from memory and are to be settled from
primary sources before they become constants (§7).

Companion documents in this directory:

- `hardware-notes.md`: the authority on the PicoCalc. Cited as **HW §N**.
  Copied from pico-coco on 2026-11-30.
- `emulator-lessons.md`: what the Atom, the Ace, the Oric and the CoCo
  1/2 taught. Cited as **EL §N**. Copied from pico-coco on 2026-11-30.

Both are portable: they travel between the family's projects, cite each
other but never this file, and new facts about the PicoCalc go into them
written to stand alone.

The sibling projects are cited as **CoCo** (`pico-coco`, with its
`design.md` sections as **CoCo §N**), **Atom** (`pico-atom`) and **Oric**
(`pico-oric`). **XRoar** and **MAME** are tools and test oracles, never
source (CoCo D2, D8).

## 1. Why a project of its own

Asked by the owner on 2026-11-30: how hard is a CoCo 3, and should it go
in pico-coco or in a new project. The answer was a new project, for four
reasons:

1. **pico-coco serves one machine.** Its D6 was revised on 2026-11-16 to
   remove the Dragon and the PAL field so that its code serves the CoCo
   1/2's NTSC field alone, and its CLAUDE.md forbids adding another
   machine back.
2. **The CoCo 3 is not a superset of the CoCo 1/2.** Its GIME replaces
   the SAM and the VDG, the two parts at the centre of pico-coco's
   `coco.c`, and runs CoCo 1/2 software through a VDG mode of its own
   that differs from the MC6847 (to be settled, §7). Reworking `coco_t`,
   the field loop and `config.h` there would put a released v1.0 at risk
   for a machine it would then emulate less faithfully.
3. **Copying is the family's convention.** pico-coco was made by copying
   and adapting pico-atom's and pico-oric's files (CoCo §5). The cost,
   carrying later fixes to shared parts across by hand, is one the family
   already accepts.
4. **Budgets can be decided afresh.** pico-coco's D3 (one `pico2` image at
   150 MHz, no PSRAM) need not bind a machine whose memory may not fit in
   SRAM (§4).

## 2. How hard it is

About as large as the machine-specific half of pico-coco again. Most of
what was hard to get right there carries over nearly unchanged; what is
new is the GIME and everything that hangs from it.

### 2.1 What carries over from pico-coco

- **The MC6809 core**, its oracle (`test_mc6809_oracle`) and the trace
  diff. XRoar (from 1.0) and MAME both emulate the CoCo 3, so holding
  every instruction to a reference still works (to confirm for XRoar's
  pinned release, §7).
- **The two MC6821 PIAs.**
- **The cartridge port** (`cart.h`) and its kinds: the RS-DOS controller
  with the WD1793, JVC/DSK images, the Multi-Pak, the Orchestra-90, the
  Speech/Sound Cartridge, the Deluxe RS-232 Program Pak and the
  SmartWatch.
- **The tape**, both the trap and the signal, and the recorder.
- **The sound bus**: the CoCo 3 keeps the 6-bit DAC and the single bit
  (to confirm that its analogue side matches, §7).
- **The keyboard layer** (`keymatrix.c`, the PicoCalc's table, the
  `.map` layouts), and the port layer: LCD, audio, menu, settings, the SD
  card and its directories.
- **The test infrastructure**: `test_util.h`, the host build, the golden
  images, the archive runs, the soak and the SWD counters.

### 2.2 What is new

- **The GIME's MMU**: 8 KB pages, two tasks of eight task registers each,
  and constant RAM at the top of the map. pico-coco's page table already
  reaches memory through pointers, so a task register's write repoints a
  segment's pages and adds nothing to an access (sketched for the MOOH in
  CoCo §21.3).
- **The GIME's video**: a palette of 16 entries from 64 colours;
  graphics 256, 320, 512 and 640 pixels wide in 2, 4 or 16 colours; text
  of 32, 40, 64 or 80 columns with attributes; 192, 200 or 225 lines; and
  its own rendering of the CoCo 1/2's VDG modes. A new renderer, held to
  XRoar's or MAME's by picture.
- **The GIME's timer and interrupts**: its own IRQ and FIRQ sources
  alongside the PIAs', and a field whose shape is not pico-coco's fixed
  `config.h` constants.
- **1.79 MHz**: the double-speed poke doubles the CPU's cost. pico-coco
  runs at about 20-25 % of core 0 at 0.89 MHz (CoCo §9.3, measured on the
  owner's board), so expect 40-50 % before the GIME's rendering, under
  the family's 60 % goal with little room (an estimate, §6). The 60 % is
  a goal, the owner's guidance (2026-12-05), not a limit: it keeps room
  on core 0 for what later milestones add, so it is measured and watched,
  and a figure above it is a cost to weigh, not a failure.
- **The ROM**: one 32 KB image, Super Extended Color BASIC, found on the
  card by SHA-1 (CoCo D10).
- **The HD6309**, again: deferred in pico-coco (M15, 2026-11-22) because
  CoCo 1/2 software of the time did not use it. NitrOS-9 has 6309 builds
  and more CoCo 3 software knows of the chip, so the question is the
  owner's to reopen here, or to defer again.

## 3. The display: 640 pixels on a 320-wide panel

The PicoCalc's panel is 320×320 (HW §4). It is less of a problem than
it first looks:

- **320×200 and 320×225 in 16 colours**, the mode most CoCo 3 games use,
  fit the panel **1:1 and full width**, with no border.
- **256-wide modes** fit with a border, as pico-coco's 256×192 does
  (CoCo D11).
- **80-column text**, the main use of 640 (OS-9 Level 2, `WIDTH 80`), is
  drawn from the screen's character codes and attributes in a 4×8 font,
  not by squeezing pixels. Readable; not the GIME's own glyphs.
- **640-wide and 512-wide graphics** need a compromise: pixel pairs
  averaged (two-colour modes go grey), a 320-wide window panned across
  them, or both as a setting. To be chosen by looking at real titles.
- **Vertically**, 225 lines fit in 320 with room for the status line.

## 4. Memory: 128 KB and 512 KB

pico-coco measured 118,328 bytes of SRAM free at tier 2 (CoCo §21.2,
2026-11-21), with 64 KB of guest RAM.

- **128 KB fits in SRAM**, once buffers the CoCo 1/2 needed are freed or
  shrunk (CoCo §21.2 names about 97 KB of candidates). That is enough for
  Super Extended BASIC and most games.
- **512 KB needs PSRAM**, which revises pico-coco's D3. HW §2.4 lists
  PSRAM on the Plus 2 W; whether the owner's Plus 2 has it is to be
  checked on that board.
- **The risk is the XIP cache.** PSRAM shares the 16 KB XIP cache with
  every instruction fetched from flash (HW §2.4). The GIME can show a
  picture from anywhere in the 512 KB, so the renderer reads through it
  as well as the CPU, and OS-9 Level 2 spreads its working set over the
  whole map by design.

**The measurement that settles it comes first**, before any milestone,
and can be run in pico-coco where the bench already exists: CoCo §21.4,
M2's bench with the guest's RAM in PSRAM against the same image with it
in SRAM, in the same sitting, the board at 150 MHz, results to a file.
Three workloads: BASIC's boot; a loop over 64 KB; and, as the control
that must show the cost, pseudo-random accesses over the whole 512 KB.
If it is over the 60 % goal, the levers are more code in SRAM and 300 MHz.

**Measured 2026-12-03**, the owner's Pimoroni Pico Plus 2 W, pico-coco's
M2 bench extended on its branch `psram-bench` (commit `0436930`, results
in pico-coco's `out/psram-bench/`): tier 2, decoder out of line, one
image running each workload with the guest's RAM in SRAM and then in
PSRAM in the same boot, 5 to 19 passes per build, every pass's cycle and
instruction counts equal to the host's. PSRAM at 100 MHz (divider 3, RX
delay 3) at 300 MHz, verified at boot (HW §2.4); the rail at 1.20 V. The
estimate was "unknown". The workloads are `basic` and `mix` (CoCo §7.5)
and a new control, `scatter`: LFSR-addressed loads and stores over 64 KB,
with 8 KB blocks remapped at random over a 512 KB region every field.
BASIC's real boot was not run; `basic` stands in for it.

Host cycles per guest instruction, SRAM → PSRAM, and core 0's projected
share with the RAM in PSRAM at 0.895 and 1.79 MHz:

| Build | basic | mix | scatter | Worst share, 0.895 / 1.79 |
|---|---|---|---|---|
| 150 MHz, core 1 idle | 91.5 → 91.4 | 121.7 → 152.6 | 117.0 → 146.2 | 19.2 / 38.4 % (scatter) |
| 300 MHz, core 1 idle | 91.5 → 91.4 | 121.7 → 168.3 | 117.0 → 160.8 | 10.5 / 21.1 % (scatter) |
| 300 MHz, core 1 reading flash | 139.9 → 408.3 | 186.3 → 670.9 | 183.2 → 545.9 | 39.3 / **78.6 %** (mix) |

- **With core 1 idle, every workload is under the goal** at both clocks and both
  guest rates. The control shows the cost (+25 % at 150 MHz, +37 % at
  300), so the bench measures what it should.
- **With core 1 reading flash without pause**, a worst-case stand-in for
  the presenter, **PSRAM is over the 60 % goal at 1.79 MHz** (mix 78.6 %, scatter
  71.6 % at 300 MHz) and is under it at 0.895. Even `basic` costs 2.9× in
  PSRAM then: the shared XIP cache is the cost, not the guest's
  footprint.
- The same load slowed the SRAM runs by 23–53 %, because the CPU's cycle
  tables (768 bytes) are in flash. In SRAM, in a scratch build, they gave
  91.0 / 120.3 under the same load.
- The SRAM figures are 91.5 / 121.7 against M2's 88.1 / 113.3; v1.0's
  own bench in the same sitting gave 91.0 / 120.8, so the drift is
  pico-coco's tree and SDK since M2, not this change.

So 512 KB in PSRAM stands (§5, D3), on the condition that the real
presenter's contention for the XIP cache is measured with the GIME's
video before 512 KB is planned (§6). The first lever is applied: the
owner agreed on 2026-12-04 to move pico-coco's cycle tables into SRAM
(pico-coco branch `cycle-tables-sram`), and with them there the worst
case at 300 MHz is 63.4 % (mix) and 61.5 % (scatter) at 1.79 MHz, against
78.6 and 71.6 (HW §9.11). A real presenter evicted far less than the
worst case in pico-coco. The remaining levers: other hot read-only data
into SRAM, the presenter reading PSRAM past the cache (HW §9.3), and
128 KB in SRAM as the fallback.

**Measured with the real presenter, 2026-12-05** (M6, §6): the guest's
512 KB in PSRAM costs core 0 nothing measurable in BASIC's loops, at its
prompt or over a walk of 32 banks through the MMU, and 0.9 points
scrolling 80 columns; drawing on HSCREEN 2 at 1.79 MHz it costs 6 points
(55.6 % against 49.3 % in SRAM). The presenter adds nothing to that: with
it off, the same 56 %. The cost is core 0's own reads of PSRAM, the
picture's bytes and the drawing, not core 1's fetches, because the
presenter's hot path is in SRAM (M5) and reads only frames in SRAM. So
512 KB stands, with no lever yet needed. OS-9 Level 2, which spreads its
working set over the whole map, is the harder case, measured when it
boots (item 8).

## 5. Decisions to make

pico-coco's D1-D14 were settled for a CoCo 1/2. **The owner settled
each row for this project on 2026-12-02**: the "expected to stand" rows
are confirmed as they are, and the others are decided as the last
column says.

| pico-coco | What it says there | Here |
|---|---|---|
| D1 | A native emulator, not a port of XRoar | Confirmed |
| D2, D8 | A new CPU core held to XRoar's by an oracle; XRoar never copied | Confirmed; the GIME held the same way |
| D3 | One `pico2` image at 150 MHz, no PSRAM | **Replaced**: 300 MHz with PSRAM, for 512 KB (§4) and 1.79 MHz (§2.2), on the Plus 2 and Plus 2 W |
| D5 | The family's menu and `key = value` settings | Confirmed |
| D6 | The CoCo 1/2 only, NTSC at 60 Hz | **Replaced**: the CoCo 3 only, NTSC at 60 Hz |
| D9 | GPL-3.0 | Confirmed |
| D10 | ROMs from the card by SHA-1, none shipped, no flash writes | Confirmed |
| D11 | 256×192 at 1:1 at (32, 64) | **Replaced**: every mode centred at 1:1, except 640-wide modes, averaged to 320 (§3) |
| D12 | Undocumented opcodes run as the chip runs them | Confirmed |
| D14 | One branch and pull request per milestone | Confirmed |
| (M15) | The HD6309, deferred | **Required**: the HD6309, native mode included, held to MAME |

## 6. A first order of work

Not yet milestones; a sketch for the owner to cut. On 2026-12-02 the
owner agreed four stages, each of one or more milestones: (1) the PSRAM
bench and this document's decisions (items 1 below, done 2026-12-03);
(2) the skeleton, then the HD6309 in the CPU core held to MAME (item 2);
(3) the GIME and Super Extended BASIC on the board, with 512 KB in PSRAM
and the presenter's contention measured first (items 3 to 7); (4) disk,
cartridges and NitrOS-9 Level 2, the 6809 and 6309 builds (item 8).

1. **The PSRAM bench** (§4), run in pico-coco. It decides whether 512 KB
   is possible at all, and so the shape of D3 here.
2. **The skeleton**: the tree copied from pico-coco with the SAM and the
   VDG taken out, the host build and CI, and the copied modules' tests
   passing under this project's names.
3. **128 KB, the MMU and the ROM**: Super Extended BASIC booting on the
   host, every instruction held to XRoar's or MAME's by the trace diff.
4. **The GIME's interrupts and timer**, held the same way.
5. **The GIME's video**: its modes and palette, held to the reference's
   renderer by picture, then presented on the board (§3).
6. **1.79 MHz**, measured on the board against the 60 % goal.
7. **512 KB**, in PSRAM if §4 allows it.
8. **NitrOS-9 Level 2** booting from disk, and the cartridges brought
   across from pico-coco with their tests.

Every performance figure in this section and in §2 is an estimate until a
measurement replaces it; keep the estimate beside the measurement.

**M0, the skeleton** (item 2's first half, 2026-12-04, from pico-coco's
`main` at `46b87ff`, its v1.0 release; record in `docs/milestones.md`).
Only what the CPU needs and nothing that names the SAM, the VDG or the
CoCo 1/2's machine: the MC6809E and its tests (behaviour, and the oracle
against XRoar 1.13), the MC6821 and its test, the M2 bench and its test,
`hot.h` with the cycle tables in SRAM (HW §9.11), the build, the board at
300 MHz with its PSRAM verified (D3), the bench image, and CI. `coco3_t`
is the CPU and its page table; it owns no RAM until the MMU's milestone.
Everything else in pico-coco's core (the cartridges, the disk, the tape,
the sound, the settings, the menu's parts) comes across with the
milestone that first needs it, with its tests, rather than unused now.
The HD6309 is M1, item 2's second half.

**M1, the HD6309** (item 2's second half, 2026-12-04; record in
`docs/milestones.md`). `src/core/hd6309.c` includes `mc6809.c` with
`COCO3_HD6309` set and gets a second interpreter, `hd6309_run`, over the
same `mc6809_t`, which gains W, V, MD, the hidden M and a TFM's state.
The MC6809's build is unchanged instruction for instruction (only the
struct's offsets moved), so the 6309 costs the 6809 nothing at run time;
a machine runs one interpreter or the other. Native mode picks the other
half of each cycle table (printed from XRoar's HD6309 by
`test/host/xroar_hd6309_cycles.c`, two tables of 256 per page) and of
indexed mode's extra cycles, and stacks W with the entire state. The
6809's undocumented slots hold the 6309's opcodes, and every opcode the
6309 has not traps through $FFF0 with MD's IL set. A TFM moves its bytes
between steps of the run, three cycles each, so that a long one neither
stretches a slice nor holds off an interrupt, which breaks in between
two bytes and leaves PC on the TFM to start it again after RTI. The
oracle is XRoar's `hd6309.c` (D2, D8 allow XRoar or MAME; the stage
named MAME, but XRoar's 6309 carries hoglet67's and Tim Lindner's
measurements and builds behind the driver the 6809's oracle already
had), with one correction: its MULD sets N where it means Z (§7). The
cost is SRAM: at tier 2 the 6309's interpreter adds about 60 KB to the
6809's 46 (`.data`, 45,860 to 106,164 bytes in the bench image), which
§4's 512 KB in PSRAM leaves room for; its divisions stay in flash.

**M2, 128 KB, the MMU and the ROM** (item 3, stage 3's first milestone,
2026-12-05; record in `docs/milestones.md`). Stage 3 is cut as M2 (this),
M3 the GIME's interrupts and timer (item 4), M4 its video (item 5), M5
1.79 MHz on the board (item 6) and M6 512 KB in PSRAM (item 7).
`src/core/gime.c` holds the GIME's registers and its decode: the MMU's
two tasks of eight banks of 8 KB, 64 banks in all; with the MMU off the
top 64 KB, banks $38-$3F; the ROM in banks $3C-$3F as MC1 and MC0 choose,
read at the CPU's address & $7FFF whatever the bank; and with MC3 the
page at $FE00 always RAM from bank $3F (XRoar raises RAS there whatever
the ROM bits). `src/core/coco3.c` is the machine: pico-coco's page table
rebuilt from the decode on any write that moves it (only the 8 KB a bank
register moves, since 2026-12-24), so a mapped access
costs what it did; RAM is the caller's buffer, 128 KB (the bank's low
four bits, every bank mirrored) or 512 KB, so the board can put it in
PSRAM (§4); the PIAs at $FF00 and $FF20, with $FF10 and $FF30 unanswered;
and pico-coco's run loop and lazy HS with the GIME's line and field in
place of the VDG's: a line of 912 ticks, HS low for its first 80, FS
falling at a vertical-border point 225 ticks into a field's first line
(the mode's, from XRoar's table) and rising four lines on, 263 lines a
field, 314 with H50; the lines start 10 ticks after RESET, and after a
RESET FS waits a whole field to fall, as XRoar's. The double-speed bit
takes effect from the cycle of its own write. The GIME's interrupts,
timer and picture are kept as written for M3 and M4. Held by
`tools/trace/trace-coco3.sh`: on the owner's ROM, Super Extended BASIC's
boot to its prompt agrees with XRoar 1.13's coco3 instruction for
instruction for 600 fields (10 s), in 128 and 512 KB and on the HD6309;
on `synth-rom.py`'s stand-in, which needs no ROM, the same for the MMU,
the task switch, the constant page, the speed and HS's two edges
(`test_trace_synth` wherever XRoar is built). One fact from it beyond
pico-coco's: PIA1 PB1 reads the sound bus back as pico-coco's model has
it, which Super Extended BASIC tests at boot.

**M3, the GIME's interrupts and timer** (item 4, 2026-12-05; record in
`docs/milestones.md`). `gime.c` gains IRQENR and FIRQENR: each of the six
sources (TMR, HBORD, VBORD and the EI lines) is latched where its
register enables it, a read of $FF92 or $FF93 returns that side's
requests under the bus's top bits and clears them, a write drops the
requests it disables and latches at once a source it newly enables that
is asserted then (the timer at zero, an EI line high), and INIT0's IEN
and FEN gate the GIME's IRQ onto the CPU's IRQ beside PIA0, its FIRQ
onto FIRQ beside PIA1. `coco3.c` times them lazily, as it does HS: the
timer reaches zero n + 2 counts after $FF94 is written, the 1986 part's
offset (the 1987's, and which part is fitted, since 2026-12-21: §7), counting HS's falls or with TINS the 3.58 MHz clock, and reloads
from $FF94-$FF95 as they are each time, so $FF95 alone takes effect at
the next reload; HBORD at the end of the active area, 759 ticks into
the line or 825 in the 640-wide modes, by the mode at the line's
vertical-border point; VBORD by XRoar's vertical count, which steps at
each line's vertical-border point and now times FS too: seven lines of
sync from FS's fall, FS rising on the fourth, then the top border (36
lines, 34, 19, or 63, 59, 46 at 50 Hz, by LPF; 36 or 63 in the CoCo 1/2's
modes; none for LPF's third choice), by the mode as each line steps, then
the active area latched at the fall (192, 199, 225; since M23 by the line, §7), VBORD, and no border
again until the mode is written. EI1 is high while a row of PIA0 port A
is low. Two cycle facts from the trace: the GIME's register accesses
fall as their cycle begins, before that cycle's events (XRoar's
`tcc1014_mem_cycle` runs ahead of `cpu_cycle`), so a write that starts
the timer misses a line beginning in its own cycle; and the GIME samples
the EI lines there too, so an edge from a PIA write reaches the CPU a
cycle later. RESET writes $FF94 zero before $FF95 and so leaves the
timer to run once more from $FF95's old value; and FS now rises four
lines after RESET, where M2 left it low to the next fall. XRoar keeps
the GIME's pending line events across RESET, which this core does not
model. Held by `test_irq`, each rule beside a control, and by
`synth-rom.py`'s eight settings of the interrupts in the trace diff.

**M4, the GIME's picture** (item 5, on the host, 2026-12-05; record in
`docs/milestones.md`). Presenting it on the panel moves to M5, beside
the 1.79 MHz work, since §4 wants the real presenter's contention
measured there anyway. As pico-coco's VDG (CoCo §9.1) there is no
framebuffer: `coco3.c`, given a frame (`coco3_set_frame`), keeps for
each line from the end of the vertical sync what the GIME needs to draw
it, at the point XRoar draws it: the border latched at the line's
vertical-border point, and at its HBORD point the mode (INIT0, VMODE,
VRES, the VDG bits snooped from $FF22, the SAM's V), the row counter,
the palette, the timer's flip for blinking, and the bytes fetched, read
from RAM then. The address and row counter follow XRoar's: the address
reloads from VOFF at the end of the sync (in the CoCo 1/2's modes with
the SAM's F in bits 9-15), the row counter starts from VSC in the GIME's
modes when the active area begins, steps at each HBORD point, and a row
whose count is done moves the address on by its stride (256 with HVEN;
the chip's faults in it are in §7) at the next vertical-border point;
each fetch is 16 bits from the address plus the X offset, which wraps within 256 bytes. A frame
holds all a 50 Hz field's 307 lines, which fit the panel's 320 rows.
`src/core/video.c` draws a line as the pixel clock has it, a tick a
pixel, over 640 ticks centred on the active area (a 512-wide area has
64 ticks of border each side), in six-bit colours: the GIME's graphics
at every HRES and CRES, its text with and without attributes
(underline on the row's last line, blink by the timer), and the CoCo
1/2's text, semigraphics and graphics as XRoar's GIME draws them, its
artefact-free RGB picture. The character ROM is XRoar's, taken verbatim
as pico-coco took the MC6847's (`THIRD-PARTY.md`). The six-bit colour
is shown as the RGB monitor shows it, each gun two bits of four levels,
XRoar's until 2026-12-24 and Tandy's since (§7);
`tools/coco3-shot.c` writes a field as the panel will show it, each
pixel the average of two ticks (D11), so a 256-wide mode sits 1:1 in its
border and a 640-wide one is averaged. Not modelled: a register written
in the middle of a line drew the whole line here until 2026-12-21, and
since then shows where the chip shows it (§7); the composite monitor's
colours and MOCH's greys, until M18; the 1987 part's timings. Held by
`test_video_oracle`, which runs XRoar 1.13's GIME by itself beside this
core over 152 still scenes of each part and compares every line of a
field tick for tick, and by `test_video`, which has what real chips do otherwise than
XRoar (§7).

**M5, Super Extended BASIC on the board** (item 6, with M4's presenting,
2026-12-05; record in `docs/milestones.md`). The port layer comes from
pico-coco: the LCD, the southbridge and its keyboard, the card through
FatFs, the log ring that core 1 drains. Core 1 brings the panel up,
finds the ROM in `/coco/roms/` by the SHA-1 of a file's last 32 KB (the
owner's layout, 2026-12-05, shared with pico-coco; `coco3.ini` and
`snap3/` there are later milestones'), and presents; core 0 runs the
guest a field at a time on the timer, 128 KB in SRAM, and logs its load.
Frames pass between the cores through a pool of three, a field's whole
frame published when `coco3_run_field` returns, an older frame waiting
dropped and counted. `src/core/panel.c` draws a line for the panel: each
pixel the average of two ticks, through a table of the 64 by 64 pairs
(D11), the active area centred on the panel's 320 rows, and only the
rows whose line changed sent, found by a hash of the line (a border
line by its kind and colour alone, since its row counter, blink and
palette move each field and are not drawn). Beside the average, at the
owner's asking, a sub-pixel view for the 640-wide lines, by the
panel's stripes (red, green, blue from the left, §7): each stripe takes the third of
its pixel's two ticks it sits over, filtered (1, 2, 3, 2, 1) across five
stripes, which works through to six weights on the ticks about the
pixel; a line whose tick pairs are all equal stays 1:1, and Alt+V steps
the view. Since 2026-12-24 both views blend brightness and not codes:
blended in codes, thin white strokes on black all but vanished on this
panel's curve (HW §4.12). `PANEL_BLEND_GAMMA` sets the balance between
white on black and black on white. The owner looked at both views and
chose averaged as the default, 2026-12-05, the sub-pixel view kept behind Alt+V since which pleases
more may depend on what is shown; a BGR view, tried while the order was
unknown, was dropped. The keyboard's layer comes with its test, Ctrl as the CoCo 3's
CTRL and F1 and F2 as its own, the joysticks into `coco3.c`. Audio, the
menu, settings, cartridges and disks are later milestones'. Measured on
the Plus 2 W at 300 MHz (`docs/milestones.md`): core 0 at most 57 % of
wall scrolling 80 columns at 1.79 MHz, under the 60 % goal with little
room, and the presenter costs core 0 under half a point against a build
that does not draw (`PICO_COCO3_PRESENT=OFF`).

**M6, 512 KB in PSRAM** (item 7, 2026-12-05; record in
`docs/milestones.md`). The guest's RAM is the PSRAM's first 512 KB,
through the cached window, once the boot's check has passed (HW §2.4);
without it a 512 KB build does not start the guest and logs why. The
build chooses (`PICO_COCO3_RAM_K`): 512 in PSRAM, or 128 in SRAM as the
control, which CI builds too. Nothing else changes: the page table points
into the PSRAM's window as it pointed into SRAM, the line capture reads
the picture's bytes on core 0 into the frame in SRAM, and core 1 never
touches PSRAM. The 128 KB buffer leaves SRAM in the 512 KB build. On the
Plus 2 W at 300 MHz (§4, `docs/milestones.md`): BASIC boots to OK at the
same field, and core 0 is within a point of the SRAM control in every
workload but HSCREEN 2's drawing, 6 points over. The settings that will
choose 128 or 512 KB at run time are the menu's milestone.

**Stage 4, cut** (item 8; the owner agreed the cut, 2026-12-05). Three
milestones, each its own branch and pull request (D14):

- **M7, the cartridge port and the disk.** pico-coco's `cart.h`, its
  RS-DOS controller (the WD1793, the latch, JVC and DSK images) and
  their tests, wired to the GIME's decode: CTS for the cartridge's ROM,
  SCS, NMI and HALT. The CART line (PIA1 CB1 and the GIME's EI0) comes
  with the first cartridge that drives it, a ROM's autostart.
  Disk Extended BASIC held to XRoar's trace on the host, then booting
  and using a disk on the board, its tracks served from the card with
  the guest parked (CoCo §12.4).
- **M8, sound, the menu and settings.** The sound bus to the speaker,
  with core 1's refill deadline; `coco3.ini`, written through `.new`
  and a rename (D10); and the menu, which chooses at run time the RAM,
  the CPU and the disks in each drive. Without it no disk can be changed
  on the board, so it comes before OS-9 is run there.
- **M9, NitrOS-9 Level 2** from disk, on the MC6809 and the HD6309: the
  working set that spreads over the whole 512 KB map, so the PSRAM's
  real test (M6 left it unchecked), with core 0's load measured again
  against the 60 % goal.

Each copies only what it needs from pico-coco, with its tests, as M0
did. The other cartridges (the Multi-Pak, the Orchestra-90, the
Speech/Sound Cartridge, the RS-232 pak, the SmartWatch), the tape and
snapshots are not yet placed (stage 6 places all but the tape).

**Stage 5, the disk and the memory** (the owner agreed, 2026-12-05,
after M9 found the guest parked for the card). Two milestones, each its
own branch and pull request (D14):

- **M10, the disks in PSRAM.** Each image in a drive held whole in the
  PSRAM, after the guest's RAM: read from the card when it goes in, its
  tracks served from the copy, and the tracks written put back on the
  card by core 1 once the drive is quiet, and whenever the menu opens or
  the disk comes out. The copies are reached only through the PSRAM's
  uncached alias, so the guest's lines in the XIP cache are not evicted
  (HW §9.3). A track is still served between fields, now by core 0
  itself, without the card's latency or a wait for core 1. Measured with M9's workloads against M9's
  log: the guest's time against the wall, and the audio's underruns,
  under DCHECK.
- **M11, 2 MB.** The RAM 128 KB, 512 KB, 1 MB or 2 MB, the whole of
  the 256 blocks of 8 KB an 8-bit block number reaches, as the
  boards that extend the CoCo 3 do it, held to XRoar's memory extension
  by the trace; the page table built through a table of the blocks'
  places, so that a block may later live in SRAM if a measurement asks
  for it. The 128 KB SRAM build goes, as 128 KB is then a setting of the
  PSRAM build.

**M7, the cartridge port and the disk** (2026-12-05; record in
`docs/milestones.md`). `cart.h` is pico-coco's cut to one slot and two
kinds, empty and the RS-DOS controller, numbered as pico-coco numbers
them; `rsdos.c`, `wd1793.c`, `mfmdisk.c` and `jvc.c` come across
unchanged but for the names, the drives' sounds left for M8. The GIME
decodes the port as XRoar 1.13's `tcc1014.c` does: CTS where `gime.h`
already said (banks $3E-$3F, or $3C-$3F with MC1 and MC0), read fast
from the pool through the page table; SCS at $FF50-$FF5F always and at
$FF40-$FF4F only with INIT0's MC2, which Super Extended BASIC sets. The
pool is 16 KB, Disk BASIC's 8 KB and any 16 KB cartridge: 32 KB did not
leave the 128 KB control build room in SRAM, and the cartridge's A14,
which XRoar inverts, matters only to a 32 KB image, so it is not
modelled. With Disk BASIC 1.1 the CoCo 3 boots to DISK EXTENDED COLOR
BASIC 2.1 (Super Extended BASIC's patches over it), held instruction for
instruction to XRoar's coco3 with its RS-DOS cartridge and no disk for
600 fields (`trace-coco3.sh -cart rsdos`). On the board the controller
is fitted whenever Disk BASIC 1.1 is in `/coco/roms/` (its SHA-1, as
XRoar fits a DOS by default), and the disks go in at boot from
`/coco/coco3.ini`'s `boot_disk` to `boot_disk3`, pico-coco's keys, read
and never written until M8's settings. A track is served by core 1
between two fields while core 0 waits, guest time stopped, and the
pacing starts again after it (`dskio.c`, CoCo §12.4).

**M8, sound, the menu and settings** (2026-12-05; record in
`docs/milestones.md`). The sound is pico-coco's, cut to mono: `pcm.c`
box-filters the bus's level to 36,621 Hz (300 MHz over 8,192, PWM
divider 2), with the DC blocker and the drives' synthesised sounds, and
`audio.c` plays it through a chained DMA ring from a queue of 1,024
samples. Core 0 is paced on that queue, pushing each field's samples
after it; `PICO_COCO3_AUDIO=OFF` keeps the timer's pacing as the
control. While a track is served the queue is fed with the drives'
sounds. The settings are pico-coco's parser and rewrite with this
machine's keys (`ram`, `cpu`, `gime`, `volume`, `backlight`, `layout`, `view`,
`disk_sounds`, `boot_disk` to `boot_disk3`), read from
`/coco/coco3.ini` at boot and written through `/coco/coco3.new` and a
rename (D10). The menu is pico-coco's, cut to the pages this machine
has: Disks (a folder of `/coco/disks/` and a drive chosen by Left and
Right), Setup (the CPU and the RAM, taken at the next hard reset, the
640-wide view, the arrows, the backlight, the volume and the drives'
sounds), Soft reset, Hard reset, Save settings, About and Help, drawn
in the GIME's font, 40 by 26, white on blue. F3 opens Disks, where
pico-coco has snapshots. A hard reset is `coco3_reconfigure` and a
power-on: the ROMs live in a frame of the pool until the guest starts
(`handoff_boot_done`), so a power-on keeps the machine's copy of them
rather than loading them again. Two costs: core 1's stack is the whole
of SCRATCH_X, 4 KB, as the menu's card work went past the SDK's 2 KB
(hardware-notes.md §2.3); and the 128 KB control build keeps the HD6309
in flash (`PICO_COCO3_HD6309_FLASH`), as the sound left it 10 KB short
of SRAM.

**M9, NitrOS-9 Level 2** (2026-12-05; record in `docs/milestones.md`).
NitrOS-9 3.3.0's Level 2 boot disks for the CoCo 3, the 6809's and the
6309's, boot by DOS from Disk BASIC on the host with nothing added to the
machine: the kernel, its GIME windows and its clock run on M2 to M8's
core as they stand. `test_os9` (after pico-coco's) boots each disk on its
CPU in 512 and 128 KB, the 6309's on the MC6809E as the control, which
never reaches its shell; reads MFREE (416k and 424k free in 512 KB, 32k
and 40k in 128 KB); sets the date and reads it a minute of fields later
(the clock counts VBORD, sixty a second); formats, fills and reads a
disk in drive 1; and loads enough into memory to take blocks above
128 KB, then checks each module's CRC there with IDENT. The screen is read
from the frame, and `coco3_text_row` reads the same from the GIME's
registers and RAM, held to the frame's reading at every boot: the board's
UART dump uses it, so a run over the UART reads a NitrOS-9 window's 80
columns as it read BASIC's 32 (`tools/uart-screen.sh`), six rows a field
so as not to overrun the log's ring. In 128 KB the 6809's startup does
not ask the time (§7). XRoar was not an oracle here: headless, with
`-type DOS`, it halts on the boot track's first sector and never boots
(not looked into), so the host's evidence is the guest's own behaviour.
`tools/fetch-os9.sh` fetches the disks and `tools/board-m9.sh` runs them
on the board, where both booted from the card in 512 KB of PSRAM, and
core 0 was at most 51.0 % busy at 1.79 MHz (the HD6309's DISASM to the
80-column window), 22-26 % at the shell: under the 60 % goal on both
CPUs. While core 1 serves a track the guest stops (M7), so under DCHECK,
which moves between two tracks, it ran at 0.76-0.92 of real time and the
sound underran; a cache of more than one track is left for later.

**M10, the disks in PSRAM** (2026-12-05; record in `docs/milestones.md`).
Each image in a drive is read whole into a slot of the PSRAM when it goes
in, the slots from 2 MB up, after the room M11 will take; `dskimg.c`
holds an image in memory by the rules the card's image followed, and
`dskio.c` reaches the slots only through the uncached alias, so neither
core evicts the guest's lines (HW §9.3). Core 0 serves the controller's
requests itself between fields, in 0.4-1.6 ms on the board, against M9's
15-29 ms from the card and the wait for core 1 around them; a first
version that left the serving to core 1 still waited 8.5 ms a track on
average for core 1's other work, which is why core 0 serves. Core 1 puts
the changes back on the card 0.5 s after the drives go quiet, and all of
them when the menu opens or a disk comes out; what has not gone back is
lost to a power cut. Under DCHECK the guest now keeps 0.98-1.00 of real
time on both CPUs, against 0.76-0.92. The sound still underruns there,
because NitrOS-9's own fields run past the budget at 1.79 MHz, as they
did in M9, not because of the disk. Before M10, core 1 never touched the
PSRAM (M6); now it touches only the disks' slots, past the cache.

**M11, 2 MB** (2026-12-05 to 06; record in `docs/milestones.md`). The
RAM is 128 KB, 512 KB, 1 MB or 2 MB, from the settings and Setup, always
the PSRAM's first 2 MB. Past 512 KB the machine has XRoar 1.13's memory
extension (§7): two bits above the GIME's six from each bank register's
write, its own copies of MMUEN, MC3 and the task, and $FF9B for the
picture's 512 KB. Each 8 KB block of the 256 is reached through a table
of its places, which the page table and the picture read, so that a
block may later live in SRAM; the line capture finds a line's block once,
which a first version, a byte at a time, showed to cost core 0 four
points at NitrOS-9's shell. Held to XRoar by the trace at every size,
the stand-in ROM walking every block. NitrOS-9 3.3.0's Level 2 kernels
find 1 and 2 MB unchanged, on the host and on the board, and in 2 MB
core 0 is as busy as in 512 KB, 21-23 % at the shell, under M10's 22 %.
The 128 KB SRAM build is gone, and with it the HD6309 in flash.

**Stage 6, snapshots, the cartridges and a release** (the owner agreed,
2026-12-06, after M11 ended stage 5). Four milestones, each its own
branch and pull request (D14), from what pico-coco has that this tree
does not:

- **M12, snapshots.** pico-coco's save states (CoCo §12.5), their
  container and rules, made for this machine: the GIME, the memory
  extension, the HD6309 and up to 2 MB of RAM. The card writes at about
  a quarter of a megabyte a second (HW §9), so 2 MB saved whole would
  take several seconds; an 8 KB block that is all zero is left out of
  the file. Four slots on the card and a Snapshots page in the menu; a
  state for another RAM or CPU loads into a machine powered on as it.
- **M13, the cartridges.** pico-coco's M17: ROM cartridges from the
  card, with the CART line (PIA1 CB1 and the GIME's EI0) for an
  autostart, the Multi-Pak and the SmartWatch.
- **M14, the sound and RS-232 paks.** pico-coco's M18 and M19: the
  Orchestra-90, the Speech/Sound Cartridge and the Deluxe RS-232
  Program Pak.
- **M15, the release.** pico-coco's M16: the release build checked on
  a second board, a soak, and what a user needs to set up a card.

The tape is left out: CoCo 3 owners loaded from disk, not tape, so
the CoCo 3's software came on disk (the owner, 2026-12-06).

**M12, snapshots** (2026-12-06; record in `docs/milestones.md`).
pico-coco's container (CoCo §12.5), version 1 of this machine's own:
a header with a CRC-32, a state section of 1024 bytes walked by one
function that both writes and reads it, the media (four drives and the
cartridge, by path), and the RAM's 8 KB blocks, those all zero left out
and marked in a map. A load is two passes, the whole file checked, then
loaded: every field the code divides, indexes or loops by is held to
what a running machine keeps, reserved bytes and flags must be as the
walk writes them, and the ROM and the cartridge must be the boot's, by
SHA-1. A state for another RAM or CPU powers the machine on as it first.
What follows from other state is not saved but worked out on the load:
the interrupts, the cartridge's NMI and HALT, the track the disk
controller had in hand (asked for again), the drives' sound. Four slots
in `/coco/snaps3/`, not pico-coco's `/coco/snaps/`: the two share a card,
and on the first board run this one wrote over pico-coco's slot 1. The
Snapshots page is the menu's second row and F4. On the board a save
takes 0.25 s in 512 KB at BASIC (65 KB) and 0.35 s in 2 MB (82 KB), well
under the seconds the whole RAM would cost; a load 0.18 s, or 0.23-0.51 s
with the power-on.

**M13, the cartridges** (2026-12-06; record in `docs/milestones.md`).
pico-coco's port (CoCo §12.8) on the GIME's lines: CTS is banks $3E-$3F,
or $3C-$3F with MC1 and MC0, and the cartridge sees A14 inverted, so a
32 KB image has its first half at $C000 and its second at $8000 (§7);
SCS is $FF50-$FF5F, and $FF40-$FF4F with MC2. A ROM pak ties CART to
the Q clock: PIA1 CB1 sees an edge every cycle, and the GIME's EI0 is
held, latched again as soon as a read of $FF92 or $FF93 clears it (§7).
Super Extended BASIC starts such a pak at field 54. The Multi-Pak is
Tandy's 26-3024 as XRoar's `mpi.c` has it: $FF7F selects the CTS and SCS
slots, RESET puts both at the front switch, CART comes from the CTS slot
alone. The slots hold a ROM, the RS-DOS controller (one in the port) or
the SmartWatch, pico-coco's DS1216 at $FF58-$FF5F, given the DS3231's
time in the builds that read it (`rtc.c`). The pool is 32 KB, a pak's
image in a power of two of room, repeated, any other size padded with
$FF, read by core 1 straight from `/coco/carts/` into the machine with
the guest stopped. The settings take pico-coco's keys, `cart`, `slot1`
to `slot4` and `mpi_switch`, with `cart = rsdos` the default, so the
controller is fitted where Disk BASIC is on the card, as before; Setup
gains their rows at its end, taken at a hard reset, which now reads the
cartridges in, Alt+O through a park of its own. Snapshots are version 2:
the port's fields in the state section's reserved bytes, a path a slot
in the media, version 1 files still loaded; a state for another port
powers on with its own, its paks read again by name. The boot agrees
with XRoar for 600 fields with a Multi-Pak at each switch position, the
controller in slot 3 or 4, on both CPUs and in 2 MB. NitrOS-9 Level 2's
`clock2_bnb` reads the SmartWatch at $FF5C without selecting a slot, so
under it the SmartWatch must have the SCS slot to itself: it cannot share
a Multi-Pak with the disk controller (read off the module, 2026-12-06).

**M14, the sound and RS-232 paks** (2026-12-06; record in
`docs/milestones.md`). pico-coco's M18 and M19 (CoCo §12.9-§12.11), its
chips copied whole and its tests brought with them, as the master tick
is the same: the 6551 (`acia6551.c`), the AY-3-8912, the SP0256 and the
TMS7040 (`ay8912.c`, `sp0256.c`, `tms7000.c`) and the Speech/Sound
Cartridge that joins them (`ssc.c`). Three kinds join the port's: the
Orchestra-90, its two DACs at $FF7A and $FF7B beside the sound bus,
mono, or each to its own ear once they part (`pcm.c`), and its jacks'
network; the Speech/Sound Cartridge at $FF7D and $FF7E, heard through
the multiplexer's cartridge input, its two ROMs in the pool beside the
paks'; and the Deluxe RS-232 Program Pak, its 6551 at $FF68-$FF6B, its
/IRQ the CART line, its ROM in the window where the card has it. The
CoCo 3's CART reaches the GIME's EI0 as well as PIA1's CB1: the 6551's
line is an edge to CB1 as it falls, and held on EI0 while it is low, so
an IRQENR or FIRQENR write that enables EI0 then latches it at once (§7).
NitrOS-9 3.3.0's Level 2 `sc6551` takes the GIME's path. Each kind is
named in the settings and on Setup (`ssc`, `orch90`, `rs232`), its ROMs
found in `/coco/roms/` by SHA-1 at boot and read in when a slot is given
it; the Orchestra-90's and the pak's are known by SHA-1 in
`/coco/carts/` too. On the board the pak's line is UART0 on GP0/GP1, the
USB-C connector's, in every build, so the UART0 build's log moves to a
PIO UART on GP2/GP3 (HW §1.1). `stereo = off` gives both ears the
mono. Snapshots are version 3: the DACs in the state section, and a
section each for the Speech/Sound Cartridge and the pak; version 2
files still load. With the Orchestra-90 the trace parts from XRoar where
M13's pak did, at instruction 48,369, and both start it. Checked on
the owner's Plus 2 W on 2026-12-06: the owner heard the Orchestra-90's
overture and the Speech/Sound Cartridge's I CAN TALK; the pak's line
from the Mac was not driven there.

**M15, the menus** (2026-12-07; record in `docs/milestones.md`). The
owner's `docs/menus.md` (2026-12-07): the pages drawn as it draws them,
navigated as pico-coco's are. The main page is Disks, Snapshots, Setup,
Machine and About, then Soft Reset and Hard Reset, then Save Settings.
The function keys are F3 Disks, F4 Setup, F5 Machine, F8 Snapshots, F9
the screenshot (only logged until 2026-12-25; Screenshots, below) and F10 About;
F6 and F7 were nothing until 2026-12-25, and are now the guest's
SHIFT+F1 and SHIFT+F2. Disks is pico-coco's: a folder of `/coco/disks/`,
".." and Backspace up, Shift+Up and Shift+Down a screen, Tab along the
list and its buttons, and New Disk, an empty `name.dsk` made in the
folder and put in the drive for DSKINI (`dskio_new`). Snapshots has
eight slots, each with its machine and the day it was saved: FatFs
stamps files from the DS3231 where the build has one (`get_fattime`),
and a file stamped without a clock shows no date. Setup keeps what
changes at once: the arrows, Video, the 640-wide view, the backlight
and the volume. Video offered RGB alone, as the composite monitor's
colours were not modelled (M4; the owner, 2026-12-07), until M18. Machine stages
the CPU, the RAM and the port, one cartridge or a Multi-Pak's four
slots, the SmartWatch among a slot's choices as pico-coco's (the owner,
2026-12-07), and applies them by Apply and Hard Reset, which reads the
cartridges into the pool first and leaves the machine as it was if one
will not load; Esc leaves them unapplied. Under the cartridge, or the
slot last chosen, its own settings, which take effect at once: the
controller's drive sounds, the Orchestra-90's stereo and, new here,
its filter (`orch90_filter`, pico-coco's key), the jacks' network on or
off. About names the firmware, the chip, its clock, the southbridge and
the die's temperature, each ROM the boot found by SHA-1, and how the
settings file read. The board scripts of M8 and M11 to M14 drive the
old layout and are left as their milestones' records; `tools/board-m15.sh`
drives this one. The owner looked the menus over on the panel, in the
release build, on 2026-12-08.

**M16, the CoCo SDC** (2026-12-23; record in `docs/milestones.md`). The
owner had decided against it on 2026-12-05 and reopened it for a demo,
Dead Air, that streams from one. A cartridge kind, `sdc`, alone or in a
Multi-Pak slot (`sdc.h`), and a setting, `sdc_dir`, for the folder of the
PicoCalc's card that stands for the SD card in it: `/coco/sdc` unless set,
and nothing outside it can be named (`sdcname.h`). To a program that does
not know it, it is the RS-DOS controller; with $43 in $FF40 it takes the
commands of the CoCo SDC User Guide v4's chapter 7: sectors by LSN, streams of
512-byte blocks, mounting, new images, listings, folders, renaming and
deleting. `STARTUP.CFG` is followed at power-on.

The commands are carried out on core 1 (`sdcio.h`), so the guest reads
BUSY meanwhile, as it does while the real cartridge's processor works. A
request and its answers pass through the machine's struct without a lock,
and a stream is read ahead by 32 blocks, 16 KB, in PSRAM. SDC-DOS is
`sdc-dos.rom`, found by SHA-1 in `/coco/roms/`; Disk BASIC 1.1 is in the
second Flash bank where the cartridge pool has room.

What it does not do: program its Flash (the other banks read $FF), which
the owner does not want (2026-12-23); VDK images; a snapshot, which is refused with one fitted, as the files
a command has open are not state; and an RS-DOS controller beside it, as
they would be the same WD1793. The Disks page does not change its disks:
SDC-DOS mounts them.

**M17, the CoCo SDC's other images, and its folder chosen** (2026-12-23;
record in `docs/milestones.md`). The SD Card row on the Machine page opens
a page that goes through the folders of the whole card; the one chosen is
staged with the rest of the page. The images follow the User Guide's
chapter 6 (`dskimg_open_sdc`), known by what is in the file and its
length, not its name:

- **SDF** (`sdf.h`): each track's bytes as they are on the disk, with a
  table of its sectors, in single or double density. The WD1793 is given
  the table (`wd_table`), as a sector inside another's data cannot be found
  by reading the track, and gained single density, bad CRCs and deleted
  marks from it. One is made by `NEW+` or `NEW++` and formatted by DSKINI.
  Its sectors have LSNs too, 18 to a track.
- **A hard disk**, more than 2,880 sectors, a VHD among them. The WD1793
  sees its first 1,440 as one side of 80 tracks, held in PSRAM as a
  floppy is; the rest is read and written on the card at the command. A
  stream reads the card, so what is held goes back there before it.
- **A DSK** without a header has the guide's shape for its length: one side
  up to 720 sectors, two of 40 tracks up to 1,440, two of 80 up to 2,880.
  The Disk Controller's images keep the rules of M10.

A drive's slot in PSRAM grew from the longest JVC image to the longest SDF,
1,065,472 bytes; the slots now end at about 6.4 MB of the 8.

**M18, the composite monitor** (2026-12-23; record in
`docs/milestones.md`). The owner asked for one, from pico-coco's.
`composite.c` has the GIME's 64 composite colours and pico-coco's two ways
to draw artefacts (CoCo §9.5), and `panel.c` draws a line with them.

- **The colours are another palette**, not the RGB one encoded: an
  intensity and a hue (§7). `tools/composite-palette.py` works them out
  from the voltages XRoar has as measured, through its model of a set.
- **The set is turned up** (the owner, 2026-12-24, who found XRoar's dim).
  XRoar takes a gamma of 2.2 off and raises black to a dark grey; the RGB
  guns go to the panel with neither, so this has neither, and a contrast
  of 1.8. A colour that is then too bright for a gun is dimmed whole:
  clipped, it bleaches, and the first try showed BASIC's orange (38) as
  white. BASIC's eight colours have a mean lightness of L* 69, against 73
  for its RGB ones and 58 in XRoar (worked out for a screen of gamma 2.2,
  not measured on the panel). The phases are XRoar's, so that orange is a
  salmon, which the owner is content with; a tint of some 20 degrees would
  bring all eight nearer their names.
- **The colours are stronger than XRoar's** (the owner, 2026-12-24): their
  swing is the 0.50 V of Tandy's scope photograph (§7), and the decoding
  is NTSC's own, where XRoar's makes less of the differences in green and
  sets its axes 100 degrees apart. So the oracle no longer has XRoar's word
  for the 64 colours, only for what is drawn with them: its driver works
  them out a second time from the same voltages.
- **VMODE's MOCH and BPI count.** MOCH drops the burst: the GIME's modes
  put out greys, the CoCo 1/2's their colours' luminance, and there are no
  artefacts, as on a set with a colour killer (XRoar has it off by
  default). BPI inverts the burst: every hue turns half way round and the
  artefacts change phase. XRoar's two simulating renderers do that; the
  two followed here ignore it.
- **The artefacts are in every mode**, wherever pixels are black or white,
  as in XRoar, not in one mode as pico-coco's simple ones are: the CoCo 3
  has black and white in any mode, by its palette. *Full* is the default,
  as in XRoar and unlike pico-coco, since *simple* halves the resolution
  of black-and-white text.
- **No random phase**, which pico-coco has. A CoCo 1/2's VDG takes either
  clock edge at power-on; the CoCo 3's ROM instead swaps the colours by
  BPI when F1 is held through a reset (§7). The settings are `video = rgb |
  composite`, `artifacts = off | simple | full` and `artifact_phase = blue
  | red`; Setup has a row for each. RGB stays the default.
- **A 640-wide mode shows no artefacts**: XRoar's two renderers colour only
  pixels two ticks wide. A real set would colour 80-column text.
- PIA1's PB3, as an input, reads low with an RGB monitor and high with a
  composite one, by XRoar's coco3.c.
- pico-coco's correction for the panel's curve (HW §4.12) is not here:
  this project draws neither monitor's colours through it. Where two share
  a panel pixel in a 640- or 512-wide mode, they are blended by it, on
  both monitors (M5, 2026-12-24).

SRAM had 528 bytes to spare in M16's UART0 build, and this needs more. The
8 KB table of every two colours averaged went: a colour's guns packed in a
word add to the same average, exactly (`panel_average`), and both monitors
now share one loop. Later that day the packed words went too, for each
colour's pixel and brightnesses, so that a blend can follow the panel's
curve (M5).

**M19, the CoCo SDC's mounts, sooner** (2026-12-24; record in
`docs/milestones.md`). A mount read the whole image into its slot before it
answered, 150 ms for 161,280 bytes and 334 ms for 368,640 (HW §7.1), and the
owner found going from one image to the next in SDCX slow, long ones and
OS-9's most. It now answers with the first 4 KB in. The rest follows on
core 1, a piece a turn of its loop, and what is asked for sooner is read at
once (`dskio_sdc_need`).

- **A write waits for the whole image**, so one with changes to put back is
  always whole, and M10's putting back stands as it was.
- **Core 0 never reads the card.** A track the WD1793 wants that is not in
  yet is left waiting and named to core 1, which reads it next; the guest
  sees BUSY meanwhile.
- **The file is known by its length and its date** when it is opened again,
  so that another card with a file of the same name is an error, not a
  mixture of the two.
- **The card taken out early is now an error**: before, an image was safe
  from that once its mount had answered; now, once the rest is in, under a
  second later for the longest at M10's speed. The card is tried again
  every 5 s, and by each command that wants it.

The disks of an RS-DOS controller, which the menu and the boot put in, are
read whole as before.

**M22, the Games Master Cartridge** (2026-12-25; record in
`docs/milestones.md`). John Linville's: a banked ROM and an SN76489AN,
asked for by the owner. XRoar 1.13's `gmc.c` and `sn76489.c` are followed
where MAME's differ (§7).

- **The port has one at most**, a kind of its own (`CART_GMC`, `cart.h`).
  An even address in its SCS chooses the 16 KB bank and an odd one writes
  the chip; RESET chooses bank 0 and does not reach the chip. It starts as
  a ROM pak does.
- **Its ROM is not in the pool.** Up to 256 KB does not fit the SRAM, so
  the caller gives the memory (`cfg.banks`): on the board the last 256 KB
  of the PSRAM, read through the XIP cache as the guest's RAM is. A write
  to the bank remaps only the slots the cartridge is in.
- **The chip runs from event to event** (`sn76489.c`), brought up to a
  tick when it is written and before anything else moves the sound bus, as
  the AY-3-8912 is (M14). A tone too fast for the samples is its mean, so
  its attenuator can still be used as a DAC.
- **An image is known by its size or its name.** Over 32 KB it can be
  nothing else; at or under, the settings write `gmc:` before the file's
  name, which the menu's Games Master kind does.
- **Two voices in a Multi-Pak**, with a Speech/Sound Cartridge as well:
  the CTS slot's is heard if it is the Games Master Cartridge, else the
  Speech/Sound Cartridge. A simplification; XRoar gives the first slot
  that has sound.
- **Snapshots are version 5**: the bank and the chip in what version 4
  kept reserved. Versions 1 to 4 still load. The ROM is known by its
  SHA-1, as the others are.

**A bank register's write remaps its own 8 KB** (2026-12-24; record in
`docs/milestones.md`). Until then any write that moved the map rebuilt all
255 pages of it, from flash. Pac-Man (Nickolas Marentes, 1997) plays its
sampled sound from a timer FIRQ, 60 to 100 a field, and each pages the
samples in at $FFA2 and out again, so the map alone took over half of core
0's time and the game ran slow with its sound broken. `map_slot`
(`coco3.c`) decodes the one bank and fills its 32 pages, in SRAM; the
register of either task remaps its slot, as the memory extension keeps
the task apart from the GIME (M11). INIT0, INIT1 and TY still rebuild it
all.

Then the counting around it. Pac-Man polls $FF03, and each read had the
field's lines worked out twice and the CPU's four interrupt lines set
again. With a frame the field steps at every line, so `fs_due` keeps the
first tick anything happens at, dropped by any write to $FF90-$FF9F,
RESET, a frame given, a copy or a restored state; `update_irq` stops where
no line has moved; and a line of the picture that does not wrap is read a
word at a time.

Then the picture. The plan of rows to send (`panel.c`) hashed all a line
carries, and Pac-Man changes two things that do not show: its sound's FIRQ
flips the blink state, which only text with attributes has, and its dots
flash by one palette register, which most lines do not use. The hash now
takes the blink state only where text can blink, and of the palette only
the registers a line shows, by its bytes in 16 colours. A 16-colour line
320 or 256 wide with no writes in it is drawn straight from its bytes.

Then the Speech/Sound Cartridge, some 2.4 ms of a field on the owner's
PicoCalc: its 7040 was run up to each write to the PIAs. While it is proven
to be repeating itself with nothing sounding, it is left until its timer's
next interrupt or a byte written to it, past the end of a field if need be.

Then waiting for the button. While fire is held to start a game, Pac-Man
loops on $FF02 and $FF00, 4,800 accesses a field, and the five fields it
took ran at 22 ms each. An access now asks once whether anything is due
(`nothing_due`) before it brings the parts up; a masked interrupt held
leaves the CPU's check at once; and the keyboard is not scanned with no key
down.

The owner's PicoCalc reads its flash on one wire at 25 MHz (HW §3), so that a
miss costs 3.8 us. A build whose boot chose a faster read did not start on it,
and the flash is left as it is found (`docs/milestones.md`).

**Screenshots** (2026-12-25; record in `docs/milestones.md`). F9 parks the
guest between two fields and core 1 writes its last whole field to
`/coco/shots/SHOTnnnn.BMP` (`shot.c`, `shotio.c`), after pico-jupiter-ace's.

- **Not the panel's picture, as the siblings' is.** Its 640-wide modes are
  blended for the panel's curve or its stripes, which a computer's display
  shows wrong (`panel.h`). The file has every tick of 640, and each of 240
  lines twice: 640×480, in the monitor's colours. A composite monitor's
  artefacts are drawn as the panel has them, at 320.
- **8 bits a pixel, by a table**, 308,736 bytes. The guest is stopped while
  the card takes it, and a file of that size took 938 ms (HW §7.1); 24 bits
  would be three times as long. An RGB monitor's table is the 64 colours; a
  composite one's its three sets of 64 and the artefacts' colours.
- **Core 1 keeps the frame it last showed** until it takes another
  (`pool_take`), so that the one saved cannot be the one core 0 is filling.
  Core 0 still finds a frame at each claim, as it claims after it publishes.
- **The number is the one after the highest there**, and the file is
  renamed from `.NEW` once whole, so no picture is written over.
- The keys pressed meanwhile are the guest's, and nothing of its is changed.

**M20, the SDC-2** (planned 2026-12-25; **waiting for its ROM**). Darren
Atkinson's successor to the CoCo SDC. What is known is from the
[SDC-2 User Guide](https://atkware.short.gy/sdc2-user-guide), first version,
November 2026, linked from <http://cocosdc.blogspot.com/>, which on 2026-12-25
had neither its firmware nor SDC-DOS 2. It does not start until SDC-DOS 2
can be had: the ROM executed is what settles the guide (§7), and nothing here
is known to need an SDC-2. What it adds to the CoCo SDC of M16 to M19:

- **Four drives**, with the drive in bits 1-0 of new command codes: $1x reads a
  sector, $3x writes one, $6x is the commands that send a block. Bit 3 is
  the one-sided LSN and bit 2 the 8-bit transfer.
- **Long names**, to 39 characters. A page of a listing is four records of 64
  bytes, with dates, for sixteen of 16.
- **ROMs from the card, and no Flash**: SDC-DOS 2 and Disk BASIC 1.1 are
  built in ($C0 with `0` or `1`), and any image to 32 KB is named by `C:` and
  applied at an address from $8000 by $C0 with `@`, or `A` to start it.
  `STARTUP.CFG` gains `2`, `3`, `EB`, `PK` and `DD`, and is looked for in a
  folder for the SDC-2 before the root.
- **A clock**: $40-$42 read the time and date, $44-$46 set them, $49 and $4D are
  its drift. The SmartWatch's (M13) may serve: the host's time and an offset.
- **Firmware 2.15**, the first for the SDC-2.

To settle by the ROM, as the guide contradicts itself or is silent:

- Whether the old codes, $8x, $Ax and $Ex, still work. The guide's summary
  and its listings use them, its command tables the new ones.
- Whether a listing begun by $E0 still has records of 16 bytes, which SDCX 1.35
  would need.
- What $FF42 and $FF43 do. The guide still calls them the Flash's.
- Which commands SDC-DOS 2 uses that the guide leaves out, as 1.75 did
  with `e`.

To decide with the owner: a cartridge kind of its own beside `sdc`, so that
software for either has the one it knows, or one in place of the other.

**M21, the Symphony 12** (2026-12-25; record in
`docs/milestones.md`). Speech Systems' cartridge of twelve
voices: four AY-3-8912s behind an MC6821 at $FF60-$FF63, and no ROM.
pico-coco has none; it is new here (`sym12.c`), from the schematic in its
manual, on the PIA and the AY this project already had.

- **The PSGs count E**, so their pitch doubles with the CPU at 1.79 MHz.
  `retime` in `coco3.c` tells the board when the rate changes, to the
  cycle.
- **The four are run together, the earliest event first**, so that the
  levels reach `pcm.c` in time order, and only as far as something can be
  heard.
- **What is heard is its two jacks**, beside the sound bus and in stereo,
  whatever the multiplexer selects, as with the Orchestra-90; `stereo =
  off` gives both ears the mono. The copy it puts on the port's SND line
  is left out: added to the jacks in one speaker it would only double them.
- **It has the Multi-Pak's I/O to itself in any slot**, as it decodes its
  own four bytes outside SCS. One in the port at most. It is `sym12` in the
  settings.
- **Snapshots are version 4**, with a section for the board; version 3 and
  version 2 files still load.

**M23, the GIME held to real ones' reports** (2026-12-26; record in
`docs/milestones.md`). Luc Dion's GIME Twins has a model of both GIMEs and
the reports his programs wrote on a real CoCo 3 of each. The reports are the
oracle here, not the model: `test_gime_twins` makes the same accesses at the
same cycles and compares what they read. They are fetched at a pinned commit
(`tools/gime/fetch-gime-twins.sh`), as XRoar is, and are not in the tree.

- **The timer is a count, brought up to each access** (`timer_sync`), with a
  load pending or not, where it was only the tick it next expires at. So
  $FF91 and $FF95 leave it running, and $FF95 alone starts a stopped one.
- **The picture begins and ends on the lines the mode names**, compared as
  the line count comes to each, and a line passed over is missed. XRoar
  counts each stage from the last.
- **The 1987 part takes the screen's start as FS rises**, so a program that
  moves it in the top border sees it a field later than on the 1986.
- **The text blinks at every second expiry.**
- **`xroar_clock` keeps XRoar's timer and vertical count**, since the trace
  diff needs them: `v_step_xroar` and `timer_restart`.
- **Snapshots are version 6**, with the timer's count and the 1987's start
  of the screen; older files load, and have them worked out.

Not covered by the reports: pixels, colours, text and the CPU's speed, which
XRoar, GIMETORT and `test_video` hold; and the row width changed within a
line, which this core does not do as the 1986 part does.

**M24, the GIME as its die and its measurers have it** (2026-12-26; record
in `docs/milestones.md`). gime-die reads both GIMEs' gates off photographs
and makes a program of them that runs; Luc Dion's gime-measurements 1.7 and
Daniel Spears's gime-data measure working chips. Where a real chip and XRoar
differ, the chip is followed, and the oracle tests leave that scene out.
What each is, is a row of §7.

- **The CoCo 1/2's graphics have the dots a byte the SAM's V names**, so
  BASIC's `PMODE 0` and `PMODE 2` have eight, where they had four of twice
  the width. This is the one change an ordinary program shows.
- **A row in those modes counts from VSC, every row**, and the halves of a
  semigraphics block are a latch (`vid_count`), not a comparison.
- **$FF99 bit 4 works in those modes.**
- **The underline is on a line of its own by LPR**, not on a row's last.
- **A palette register read or written marks the picture on both parts**, for
  longer on the 1986, and by the CPU's speed. A change kept for a line now
  says which speed it was made at.
- **The bits nothing drives, of $FF80-$FFDF, are the byte of the cycle
  before** (`gime_bus`), which is not the ROM's last byte when `PEEK` reads.
- **Snapshots are version 7**, with the half a semigraphics row is in; older
  files load, in the upper half until the next row.

Left out, by the owner's decision: **overscan** (§7). The panel shows 320
pixels, all of them the active area's, so a picture past the borders would
not be seen on it.

## 7. Unverified facts

Everything about the guest in this sketch is written from memory, and
none of it is yet confirmed. To be settled from primary sources (the
GIME's documentation and schematics, or best, the real ROM executed on
the host harness) before it becomes a constant:

| Fact | Source so far | Confidence |
|---|---|---|
| The GIME's MMU: 8 KB pages, two tasks of eight registers, constant RAM | XRoar 1.13's TCC1014 decode, followed (M2, `gime.c`): six-bit banks, $38-$3F with the MMU off, the ROM in $3C-$3F by MC1/MC0 at A & $7FFF, $FE00-$FEFF from bank $3F with MC3; Super Extended BASIC's boot agrees with XRoar's through it, 2026-12-05. Not checked against Tandy's documentation | High |
| The GIME's modes: widths, colours, text columns, line counts | XRoar 1.13's TCC1014: bytes a row by HRES (16 to 160 graphics, 32 to 80 characters), the pixel clock's 512 or 640 ticks, rows of LPR's 1, 1, 2, 8, 9, 10, 11 lines or none; followed (M4) and held to it by `test_video_oracle`, 2026-12-05. Not checked against Tandy's documentation or a real part | Medium |
| The GIME's VDG-compatible modes differ from the MC6847's | XRoar 1.13's TCC1014: no artefact colours on RGB, the T1's lower case and inverse by GM0 and GM1, the border black but in text with GM2 and not GM1 ($12 or $26 by CSS), followed (M4) and held by `test_video_oracle`, 2026-12-05. Its rows and its dots a byte were followed too, and the chips differ in both (M24, below) | Medium |
| The double-speed poke gives 1.79 MHz | XRoar's GIME: R1 ($FFD9) halves a cycle to 8 ticks for every address, from the write's own cycle; followed and traced (M2). Run on the Plus 2 W in real time (M5, 2026-12-05): core 0 at 42.5 % of wall in a GOTO loop, 57 % scrolling 80 columns. Not timed against a real CoCo 3 | Medium |
| The CoCo 3's sound bus matches the CoCo 1/2's | Assumed, and followed as pico-coco's model: Super Extended BASIC's SOUND and PLAY drive it as the model predicts (`test_audio_rom`, M8, 2026-12-05), and the boot's PB1 feedback agrees with XRoar (M2). Not heard against a real CoCo 3 | Low |
| XRoar's pinned release emulates the CoCo 3 well enough to be an oracle | XRoar 1.13's coco3 boots Super Extended BASIC to OK, and this core's boot agrees with it for 600 fields (M2, 2026-12-05). Its GIME timings cite measurements of real parts; not checked here against a real CoCo 3 | Medium |
| The ROM is one 32 KB image | The owner's image, 32,768 bytes, CRC-32 b4c88d6c (XRoar's list), SHA-1 e0d82953fb6fd03768604933df1ce8bc51fc427d, boots on the host (M2, 2026-12-05) | High |
| Most CoCo 3 games use 320-wide 16-colour modes | Memory | Low |
| The owner's Plus 2 has PSRAM | The owner, 2026-12-02: the Plus 2 and Plus 2 W both have 8 MB. Not yet run on the Plus 2 | High |
| XRoar 1.13's HD6309 is the chip, cycle for cycle, in both modes | XRoar's `hd6309.c`, which cites hoglet67's and Tim Lindner's measurements of real chips; held by `test_hd6309_oracle`, M1, 2026-12-04. Its MULD sets N for a zero D where Z is meant, corrected in the oracle. The tables are not yet compared row by row with the datasheet or Burke's reference | Medium |
| A TFM ignores HALT, and reads its first byte's interrupt lines from before it started | XRoar's model, followed (M1); not measured | Low |
| An inter-register operation from DP at 16 bits reads M as the low byte; the bit operations' fourth register code reads 0 and writes CC | XRoar's model from hoglet67, followed (M1) | Medium |
| The GIME's line and field: 912 ticks, HS low 80, FS at the vertical-border point (225 ticks in the CoCo modes, text), 263 lines or 314 with H50, the lines starting 10 ticks after RESET | XRoar 1.13's 1986 TCC1014, followed (M2) and traced through the boot; XRoar measured them on real parts. These are the 1986 part's; the 1987's are in a row of their own | Medium |
| Super Extended BASIC reads PIA1 PB1, the single bit's feedback, at boot | The trace diff diverged there until PB1 followed pico-coco's sound model (M2, 2026-12-05) | High |
| XRoar's HD6309 powers on with D, X, Y, U, S, W and V all ones | XRoar's hd6309.c, followed for the trace (M2); XRoar notes it is not tested | Low |
| The GIME's interrupts: six sources latched where enabled, $FF92 and $FF93 read and clear them, a source enabled while asserted latched at once, IEN and FEN gating the outputs | XRoar 1.13's TCC1014, followed (M3) and held by the stand-in's trace, 2026-12-05. Not checked against Tandy's documentation or a real part | Medium |
| The GIME's timer: zero n + 2 counts after $FF94 is written on the 1986 part (n + 1 on the 1987), at line rate on HS's fall or every 4 ticks with TINS, reloading from the registers each time | XRoar 1.13, whose offsets cite measurements of real parts (its [sockgime] note); followed (M3). GIMESCOR on real parts of both agrees (below). From a count under way it is otherwise: GIME Twins' rows, below | High |
| RESET leaves the timer running once from $FF95's old value | An effect of the order XRoar's reset writes the registers in, followed so the trace agrees across a RESET (M3); likely not the chip | Low |
| HBORD at 759 or 825 ticks; VBORD after seven lines of sync, the top border and the active area, the borders 36, 34, 19 lines (63, 59, 46 at 50 Hz) by LPF | XRoar 1.13's tables, which it says it measured; followed (M3). As a register access sees it HBORD's interrupt is 8 ticks sooner (below). GIMETST1 on a real CoCo 3 counts VBORD at line 251 with LPF 3, which is 7 + 19 + 225. GIME Twins' reports have every one of these lines on both parts, but 201 lines, not 199, at 50 Hz (below); and Daniel Spears's logic analyser has HBORD 11.17 us before HS on a 1987, which is 752 ticks, to this table's 751 | High |
| The GIME's register accesses fall at the start of their cycle, before its events and before its lines reach the CPU; EI edges are sampled there | XRoar's order of `tcc1014_mem_cycle` then `cpu_cycle`; the stand-in's trace diverged by a line of the timer until it was followed (M3, 2026-12-05) | Medium |
| The six-bit colour on the RGB monitor: bits 5-3 the guns' high bits (R, G, B), bits 2-0 their low, at 0, 0.29, 0.69 and 1 of the swing | Tandy's Service Manual: the bits from p. 17; the levels off the scan of waveforms 3 to 5 (pp. 64, 65) by eye, the three guns within 0.02 of each other, 2026-12-24. Until then they were 0, 0.5, 0.8 and 1, from XRoar 1.13's coco3.c, which cites 0, 1, 1.6 and 2 V as measured. The manual (p. 25) has black at 0.8 V and full at 2.0 V, so its levels are at 0.8, 1.14, 1.6 and 2.0 V, and XRoar's look like the same with black taken as 0. MAME and VCC have even thirds. What a CM-8 makes of the voltages was not looked at | High |
| The GIME's character ROM is XRoar's font-gime.c | XRoar's table, taken verbatim (M4). All 128 characters are the same, dot for dot, as Sean Riddle's reading of the ROM off photographs of a 1987 die (gime-die's `rom/gimecharset.bin`), compared 2026-12-25. gime-die's findings say the 1986's ROM is the same; the readings of it published there have some tens of bits different, so that was not confirmed here | High; the 1986's Medium |
| A line's bytes are fetched at its HBORD point | XRoar renders the active area up to each register write and at HBORD; this core reads the whole line's at HBORD (M4), so a write to the picture's memory in mid-line is seen whole or not at all | Medium |
| A write in mid-line shows in the picture a fixed distance before the point its cycle begins at, by XRoar's place for the active area, since the picture leaves the chip later than that: a palette register's 19 ticks before, the mode's at the first byte from 21 before, BRDR's 8 before | Luc Dion's GIMETORT 0.3 on a real CoCo 3, from a photograph of its RGB monitor posted online (whose machine is not known), 2026-12-21, flattened by the test's own red marks (1.5 of its pixels RMS): 30 edges of the palette and CPU speed bands are within a tick. BRDR's, outside the marks, is within 4; XRoar takes BRDR only at the VB point. The 512-wide modes' palette is the same 19, from GIMETST1's captures on a 1987 part (below) | High; BRDR Medium |
| While a palette register is read or written the picture is that register's colour, whatever it should be: its old value, then its new. On the 1986 part it lasts the CPU's cycle, at 1.79 MHz 8 ticks, the first 2 of the old value, and at 0.89 MHz 16 and 6; on the 1987 three quarters of one, 6 and 2, and 12 and 4 | The 1986's at 1.79 MHz: the same photograph, whose eight writes that fall on black lines or the last each show it, one over a red mark of another register's too, and the last though it writes the value the register has (row 227, ticks 248 to 255 of the picture). The lengths, on both, and that reads do it: Luc Dion's gime-measurements 1.7 (section 12), and Daniel Spears's gime-data for the 1987. The ticks are from gime-die's model of each chip, run (M24, 2026-12-26). This row had the 1987 showing none, from GIMETST1's captures, whose white letters are whole across all five column edges; two people have since measured it on two chips and the gates have it, and why the captures do not show it is not known | High; the ticks at 0.89 MHz and on the 1987 Medium |
| HOFF is taken as the active area begins (185 ticks from HS in the 640-wide window), not at the VB point (163) where XRoar takes it | The same photograph: the scroll band shifts 11 lines, whose writes fall at 102 to 182 ticks, and not the twelfth, at 190. That it is the active area's start, and so 247 in the 512-wide modes, is inferred | High; 512-wide Low |
| On the 1986 part, VOFF is taken as the active area begins, not at the end of the vertical sync as XRoar takes it | The same photograph: the header is the screen whose VOFF is written 5 lines into the top border. Anywhere from there to the header's second row would show the same | Medium |
| The slow clock keeps its phase against the lines: a write to $FFD8 half a slow cycle out of it waits 8 ticks | The same photograph: the CPU speed band and the last palette write, 30 lines on, are 8 ticks later than without. The phase is the one RESET gives here (`COCO3_RESET_PHASE`). XRoar has no such wait, so `coco3-trace` turns it off (`xroar_clock`) | High |
| LPF counts in the CoCo 1/2's modes, 225 lines and all | Luc Dion's GIMETST1 on a real CoCo 3, from captures posted online, 2026-12-21: with VRES $60 in a CoCo 1/2 text mode it counts VBORD at line 251 and shows 19 rows. XRoar has 192 lines there whatever LPF says | High |
| VBORD is asserted from its point until the next field's active area begins, so enabling it in between latches it at once, as the timer at zero and the EI lines do | GIMETST1 enables it five lines after its point, for a window of 13 cycles, and is interrupted every field on a real CoCo 3 (3,138 counted). Its end was first assumed to be FS's fall; GIMESCOR (below) enables it on every line, and on both real parts it is latched down to the last line of the top border, 2026-12-25. XRoar 1.13 has an edge, so `coco3-trace` keeps one (`xroar_clock`); a later XRoar (its commit 6a739c30) has VBORD and HBORD as levels too | High |
| The 1987 GIME: HS low 72 ticks, the timer's offset 1, the vertical-border point at 133 to 139 ticks, the active area at 241 or 177 ticks in high resolution, 239 and 175 or 177 in low | XRoar 1.13's 1987 table, followed and held by the picture oracle and the trace. GIMETST1's captures are of one: their five column edges, flattened by the letters, are at 82, 170, 258, 346 and 434 ticks of the picture, within 0.5, which is this table with the 19 above (the 1986's would be 6 less), and the first column holds its own line's first write, not the line before's last. GIMETORT's photograph is of a 1986, by its timer band and its edges; the name in its header is fixed text. Both are read from the pictures' timing: nobody has looked at the chips | High for 512-wide high resolution, else Medium |
| From bytes of 4 ticks to bytes of 8 in mid-line, at byte n: n, the first half of n + 2, then n + 3 on | The same photograph: the width band's stripes and its displaced red marks, at 436, 564, 420 and 548 ticks as drawn. Changes between other widths, and at another phase of the fetch, are not known and are drawn as XRoar would | Medium |
| The CoCo 3's special keys share row PA6. PB0 is Enter, PB1 Clear, PB2 Esc/Break, PB3 Alt, PB4 Ctrl, PB5 F1, PB6 F2, and PB7 either Shift | [Tandy Color Computer 3 Service Manual, keyboard array](https://vtda.org/docs/computing/RadioShack-Tandy/26-3334_CoCo3ServiceManual.pdf#page=40), and XRoar's `dkbd.h` | High |
| Ctrl and Alt held through a power-on or the reset button show the ROM's picture of its authors. The ROM looks in the first two fields only | The real ROM executed on the host, 2026-12-18, MC6809E and HD6309: keys down from field 0 or 1 show it, from field 2 they do not; the picture looked at. `test_boot` holds it | High |
| The PicoCalc's panel has its stripes in RGB order | The owner's close-up photographs of the Plus 2 W's panel, 2026-12-05: red, green, blue from the left across the glass and at its edge, and text crisp by the RGB filter where BGR fringed (M5) | High |
| pico-coco's key replay timings suit Super Extended BASIC | Taken from pico-coco unchanged (M5); typing over the UART works, not swept here | Low |
| The GIME puts $FF40-$FF4F on SCS only with INIT0's MC2, $FF50-$FF5F always | XRoar 1.13's `tcc1014.c`, read 2026-12-05; Super Extended BASIC sets MC2, so the trace does not settle the other case | Medium |
| Disk BASIC 1.1, the CoCo 1/2's, is the CoCo 3's disk ROM, patched by Super Extended BASIC to 2.1 | Settled 2026-12-05 by the real ROMs executed on the host, held to XRoar for 600 fields, and on the board | High |
| In 128 KB, NitrOS-9 3.3.0's 6809 Level 2 startup reaches the shell without SETIME's prompt; the 6309's asks | The host (M9, 2026-12-05): typed again at the shell, the same startup asks the time, so at boot the 6809's larger kernel leaves too little beside sysgo and the startup's shell. Not seen on a real CoCo 3 or in XRoar, whose headless DOS boot stalled | Medium |
| Past 512 KB, a memory extension beside the GIME adds two bits to each bank register (bits 6-7 of a write to $FFA0-$FFAF), latching INIT0's MMUEN and MC3 and INIT1's task itself, gives the picture its 512 KB by bits 0-1 of $FF9B, and is not read back; 1 MB answers to bit 6 alone | XRoar 1.13's coco3.c, its optional DAT board (`readable-dat` off by default), read 2026-12-05 and followed (M11): held to it by the stand-in ROM's walk over every block at 128 KB to 2 MB, 2026-12-05, and NitrOS-9 3.3.0's Level 2 kernels, unchanged, find 1 MB and 2 MB on the host, and on the board (2 MB logged, 2026-12-05; 1 MB by the owner by hand, MFREE 928k as on the host, 2026-12-06). Not checked against any real board's documentation, whose designs differ | Medium |
| A ROM pak's CART line on the Q clock is an edge on PIA1 CB1 every cycle and EI0 held, latched again at once after a read of $FF92 or $FF93 clears it | CoCo §12.2 and XRoar 1.13's coco3.c (CART to CB1 and EI0), followed (M13). XRoar itself toggles the line every 100 ms instead (its cart.c says why), so the trace agrees only until BASIC enables CB1, instruction 48,369, 2026-12-06; both then start the pak, XRoar at instruction 197,693, this core at 179,487. Super Extended BASIC starts a pak at field 54 on the host. Not seen on a real CoCo 3 | Medium |
| The GIME presents the cartridge's CTS with A14 inverted: a 32 KB pak's first half at $C000, its second at $8000 | XRoar 1.13's coco3.c, read 2026-12-06 and followed (M13); `test_cart` runs a 32 KB image's second half at $8000 after MC1 and MC0. No real 32 KB pak tried | Medium |
| The Multi-Pak: $FF7F's bits 5-4 the CTS slot and 1-0 the SCS slot, read back as written, both set to the front switch by RESET; CART from the CTS slot, NMI and HALT from any | XRoar 1.13's mpi.c and pico-coco (CoCo §12.8), followed (M13); the boot agrees with XRoar with the switch at each slot, the controller in slot 3 or 4, 600 fields, 2026-12-06, though the boot does not write $FF7F. Not checked against Tandy's documentation | Medium |
| RESET does not reach the extension: its MMUEN, task and bits stay as they were, so after a RESET with them set the GIME's $38-$3F gain bank 0's top bits until INIT0 is written | XRoar 1.13's model, whose DAT state no reset clears; followed (M11) so the trace agrees; power-on clears it here. Likely a property of the board, not settled | Low |
| A cartridge's /IRQ on the CART line reaches the GIME's EI0 as a level, latched as it falls and again by an IRQENR or FIRQENR write that enables EI0 while it is low, as well as PIA1 CB1's edge | XRoar 1.13's coco3.c (CART to CB1 and EI0) and the GIME's level-sensitive latch as XRoar has it (§7's interrupts row), followed (M14). NitrOS-9 3.3.0's Level 2 `sc6551` receives at 9600 baud only through EI0 on the host (`test_os9`, the path planted out, 2026-12-06). Not seen on a real CoCo 3 | Medium |
| The Deluxe RS-232 Program Pak's 6551 at $FF68-$FF6B, the Speech/Sound Cartridge at $FF7D-$FF7E, the Orchestra-90's DACs at $FF7A (left) and $FF7B (right), the same on the CoCo 3 as the CoCo 1/2 | pico-coco's (CoCo §12.9-§12.11), from MAME's `coco_rs232.cpp`, `coco_ssc.cpp` and `coco_orch90.cpp`; the pak's own program and the Orchestra-90's run on Super Extended BASIC on the host (M14). Not tried on a real CoCo 3 | Medium |
| The Symphony 12: a 6821 at $FF60-$FF63, port A the data bus of four AY-3-8912s, port B a BC1 and BDIR pair for each, IC2's lowest; no interrupt line; no ROM | The schematic in its [owner's manual](https://colorcomputerarchive.com/repo/Documents/Manuals/Hardware/Symphony%2012%20(Speech%20Systems).pdf) (1 August 1985), read 2026-12-25, and followed (M21). MAME's `coco_sym12.cpp` agrees. Symphony XII v1.1 and its sound demo drive it on the host. Not tried on a real CoCo 3 | High |
| The Symphony 12's PSGs are clocked by E, so on a CoCo 3 they play an octave up at 1.79 MHz | The schematic, and the README of the Philharmonic 12, a modern copy. At 0.89 MHz Symphony XII's title tune is in tune with A = 440 Hz: medians of 1.5 and 1.6 cents sharp, 2026-12-25. MAME has a fixed clock. The doubling was not compared with a real one | High |
| The Symphony 12's first two PSGs are the left jack and its last two the right | MAME's routes. The schematic shows the pairs; which is the left is taken from MAME (M21) | Medium |
| A Symphony 12 side with six channels at 15 is as loud as the sound bus's full scale; the three channels tied together add linearly; the mono jumper is off | Estimates (M21): the divider and amplifier are on the schematic, but its volume is the listener's. A recording would settle the sum | Low |
| With a Symphony 12 fitted, $FF64-$FF67 read as $FF: Speech Systems' piano keyboard, its PIA there, with no key down | Symphony XII v1.1's code: it writes $FF66, reads $FF64 and takes $FF for no key (read and run on the host, 2026-12-25). What a real CoCo 3 without the keyboard reads there is not known; the bus as modelled here held eight keys down, and the manual does not warn of that. A choice (M21) | Medium |
| A Symphony 12 PSG's port B lines read as low while the PIA has them as inputs, so the PSGs are idle after RESET; two PSGs read at once give the AND of both | Assumed (M21). MAME gives the OR. No software seen to do either | Low |
| NitrOS-9 3.3.0 refuses a driver loaded after boot with error 207 when the system map's top free slot is empty: IOMan links the modules' block there, and the driver's storage, taken from the top, lands on it | Read off the system DAT image and block map at each call on the host, 2026-12-06, against 3.3.0's `fsrqmem.asm` (its re-marking `IFEQ 1`) and `fallimg.asm`; attaching the pipe device first, its storage in that slot, avoids it. A property of the guest, not checked on a real CoCo 3 | Medium |
| The CoCo SDC's registers, command mode, commands and status bits, and SDC-DOS in the first Flash bank | The [CoCo SDC User Guide v4](https://colorcomputerarchive.com/repo/Documents/Manuals/Hardware/CoCo%20SDC%20User%20Guide%20v4%20(Darren%20Atkinson).pdf), chapter 7, followed (M16); SDC-DOS 1.75 boots, lists, mounts, saves, copies and makes a disk through them, and Dead Air streams its data, on the host, 2026-12-23. No oracle: XRoar 1.13 has no command mode. Not compared with a real one | Medium |
| SDC-DOS 1.75's `DRIVE n,"X",NEW` asks for 40 cylinders and 0 sides, and gets a 40-track, one-sided image here | The parameters are the real ROM's, seen on the host (M16, 2026-12-23). The guide gives 0 cylinders for an unformatted 35-track disk and says nothing of 40 with 0, so the size is inferred | Low |
| A new CoCo SDC image is filled with $FF | Assumed (M16). Disk BASIC reads it as an empty disk, and saves to it on the host | Low |
| A CoCo SDC mount that fails leaves the drive's old disk in | Assumed (M16); the guide does not say | Low |
| SDC-DOS 1.75's command `e`, which the guide does not have, asks which drives hold an SDF: bit 0 of $FF4B drive 0, bit 1 drive 1. It uses the WD1793 for those, and sector commands for the rest | Read in the real ROM ($CB9E, $D145) and followed (M17, 2026-12-23): with it, DSKINI, COPY and RUN work on an SDF on the host; refused, as in M16, DSKINI gives ?IO ERROR. That the bits mean SDF and not something wider is inferred | Medium |
| The CoCo SDC's parameter registers read back what was written until an answer comes | SDC-DOS 1.75 adds in them ($D27B to $D2A0), a disk's place in a larger image; when they gave the last answer it read the FAT two sectors late (M17, 2026-12-23) | High |
| An SDF's offsets are of the byte after the mark; in the files here made by the converter a single-density ID's is one byte earlier | The guide has the first; the second is in every single-density track of the owner's FLEX images, one of which boots (M17, 2026-12-23) | High |
| An SDF's bad CRC flag is to be believed only if the bytes agree | The owner's KIDWRITE.SDF flags every sector of track 0, whose CRCs are all good, and its protection wants sector 19 of it: it calls the disk damaged if the flags are followed, and runs if not (M17, 2026-12-23). What the real cartridge does is not known | Medium |
| An image of more than 2,880 sectors is a hard disk to the CoCo SDC, its first 1,440 sectors one side of 80 tracks to the WD1793; a shorter one's shape is by its length | The User Guide v4, chapter 6, followed (M17). NitrOS-9's EOU 1.0.1 boots from a 134 MB one on the host, on both CPUs | High |
| The CoCo SDC takes a name in a path as a directory record has it: eleven characters, the name and extension padded with spaces, and no dot; or a dot and a padded extension | SDCX 1.35 mounts, renames and deletes by such names (read in its code at $37A3, $392A and $3A39, 2026-12-24), and its mounts were refused here until they were taken. The User Guide says only that names are 8.3. That the real cartridge takes them is inferred from a released program that depends on it | Medium |
| A CoCo SDC listing of a folder has `.` and `..` first, as folders, and the root's has neither | The User Guide v4's screens of `DIR` (its p. 11), a folder's and the root's, looked at 2026-12-24; SDC-DOS 1.75 shows the same here, and SDCX 1.35 goes up a folder by `..`. That a pattern leaves them out when it does not match them (`*.DSK`) is assumed | High |
| The CoCo SDC's firmware version reads as $0129 | This emulator's choice, $0124 until 2026-12-25 (M16). The SDC-2 User Guide's history (November 2026) goes on past the v4 guide's: 1.27's raw files, 8-bit writes and mounting by number are here, 1.28 mended a boot of the cartridge's own, and 1.29 passes over a hidden attribute on `.` and `..`, which are never given one here. SDC-DOS 1.75 was released with 1.27 and 1.29. VDK images, 1.15's, are still not here. No program here was seen to depend on it | Medium |
| A composite monitor shows a palette register's bits 5-4 as an intensity and 3-0 as a hue: 0 a grey, 1-15 a sixteenth of a cycle apart, with a gap of two between 11 and 12, and $3F white | XRoar 1.13's coco3.c, which cites voltages and phases measured at the port; followed (M18), `test_composite_oracle`. The set that decodes them is XRoar's model, a matter of taste. Not compared with a photograph | Medium |
| The composite signal is made whole inside the GIME, at pin 65; outside it are only two emitter followers (Q3, Q2) to the socket and the modulator. Bits 5-4 are the intensity and 3-0 the phase, and the colour reference is the 28.63636 MHz crystal over 8 | Tandy's Color Computer 3 Service Manual (26-3334), pp. 17, 36, 37, 96 and 103, read 2026-12-24. That a hue is a count of the crystal's half cycles, 16 to a colour cycle, is XRoar's inference from a scope, and fits | High |
| Its levels: white 0.75 V over blank, sync 0.34 below, the colours of intensities 0-2 centred on 0.11, 0.29 and 0.45 V and swinging 0.50 V, the burst 0.26 V | The manual's waveform 1 (p. 64), measured off the scan by eye, 2026-12-24, to about 0.02 V. XRoar's figures, which the palette uses, agree on white, sync and the centres (0.085, 0.29, 0.46); its swings are larger, 0.58 and 0.38 for the burst, but it then divides by 1.414, which leaves its colours about a fifth paler than the photograph's. The palette has the photograph's swing. Intensity 3's colours are not in the photograph | Medium |
| Which hue each phase is | Not in the manual but for greens at phase 2, which all agree on. XRoar's, MAME's and VCC's tables, compared 2026-12-24, have one order and differ by a tint: MAME's mostly 5 to 25 degrees from XRoar's, VCC's the same way. None says it was measured from a set. The manual's "medium magenta", $15, contradicts all three and the ROM's PALETTE CMP ($09) | Medium |
| MOCH drops the burst and, in the GIME's modes, leaves each colour's intensity as a grey; BPI inverts the burst, which turns every hue by 180 degrees and swaps the artefact colours | XRoar 1.13's tcc1014.c and ntsc.c, read 2026-12-23 and followed (M18). That a set shows no artefacts without a burst is its colour killer's doing, and sets differed. Not seen on a real CoCo 3 | Medium |
| F1 held through a reset swaps the artefact colours, by VMODE's BPI | The real ROM executed on the host, 2026-12-23: VMODE is $20 at BASIC's prompt with F1 held, $00 without. `test_boot` holds it | High |
| Which phase a real CoCo 3 powers on in, blue for the right-hand pixel of an even pair or red, and that it is always the same one | Assumed (M18): blue is XRoar's default for an NTSC machine, KBRW. A real one, or software that names its colours, would settle it | Low |
| PIA1's PB3, as an input, is low with an RGB monitor and high without | XRoar 1.13's coco3.c, followed (M18). No software here was seen to read it | Medium |
| **GIMESCOR** V0.5 (Luc Dion, 2026) scores a machine against results its author took from real CoCo 3s, one with a 1986 GIME and one with a 1987, and is the source of the eight rows that follow | The disk run on the host by `test_gimescor`, 2026-12-25: 2,467 of 2,576 on the 1987 and 2,462 on the 1986 before those rows were followed, 2,576 on both after. The owner's PicoCalc had the host's score before, and has 2,576 after. The results are the disk's own; no real machine was measured here | High |
| The 6809's undocumented DEC, the $xB opcodes, sets C unless the operand is 0: the carry of adding $FF | GIMESCOR's CPU part, 11 points. XRoar 1.13 has it the other way about, so `test_mc6809_oracle` allows for it | High |
| SYNC on the MC6809E ends one cycle after the poll that sees a line, not two | GIMESCOR: every count it takes from a SYNC was one more with XRoar's two. The HD6309's is left at XRoar's two, as no 6309 was measured | High; the 6309's Low |
| A PIA's interrupt reaches the CPU with its flag, no later than a cycle would show at either speed | GIMESCOR's counts from HS and FS to the handler. XRoar has the datasheet's greatest tRS3, 1 us, 14 ticks, kept under `xroar_clock` | High |
| A read of a PIA's data register in the 8 ticks from its C1 flag setting does not clear the flag, and the interrupt is still taken | GIMESCOR at 1.79 MHz: a loop reading the register never loses an interrupt on a real machine. The window is one fast cycle because that fits; that it is the same at 0.89 MHz, and for C2, is not known, and C2 is left as it was | High that none is lost, Medium for the window |
| HBORD's interrupt, and the HS that takes a zero written to the timer, come 8 ticks before their points as a register access sees them | GIMESCOR: fits both parts where 0 and 16 ticks each lose points. It may as well be the accesses that fall later in their cycle than XRoar has them; the picture, the counting timer and VBORD are left where they were | Medium |
| HBORD is asserted outside the active area, so enabling it there latches it at once | GIMESCOR enables it across the line on both parts. XRoar 1.13 has an edge (`xroar_clock`) | High |
| A zero written to the running timer interrupts: at line rate as HS next falls, on the 1987 part at once if HS is low already or the CPU is at 0.89 MHz, and with TINS at once | GIMESCOR, 38 points on the 1987 and 43 on the 1986. XRoar 1.13 stops the timer and interrupts nothing (`xroar_clock`). The slow CPU's is from GIME Twins' reports, 31 cases. Whether the blink counts it as an expiry was not measured: it does here since M23, as any other | High; the blink Low |
| The 1986 part's FS and VBORD come 4 ticks before XRoar's vertical-border point | GIMESCOR: any of 3 to 10 ticks fits the 1986's results, and none loses points; 4 is a choice within that, which GIME Twins' reports fit too. The picture's use of the point is not moved | High that it is sooner, Low for the 4 |
| The Games Master Cartridge decodes its SCS by A0 alone: even addresses the bank, odd the SN76489 | XRoar 1.13's `gmc.c`, followed (M22). MAME's `coco_gmc.cpp` has $FF40 and $FF41 only. The two differ only at $FF42-$FF5F, which no software here was seen to write. Not checked on a real one | Medium |
| Its ROM is in 16 KB banks, the number masked to the ROM's size, bank 0 after RESET | XRoar 1.13 and MAME agree; followed (M22), and held to XRoar by a trace of `tools/make-test-gmc.py`'s pak, 2026-12-25. The owner played a couple of games on the PicoCalc, the same day | High |
| Its SN76489AN has a 15-bit noise register, tapped at bits 0 and 1 | XRoar 1.13's `sn76489.c`, followed (M22), `test_sn76489_oracle`. MAME has 17 bits and other taps for the SN76489A. White noise from the two would be hard to tell apart by ear; the periodic noise's pitch would differ | Medium |
| The chip takes no byte for 32 of its clocks after the last, 8 us, and one sent sooner is lost | The datasheet's READY, and XRoar 1.13, followed (M22). MAME takes them all. The cartridge does not wire READY to the CPU, so a program must wait. `LDA #` and `STA $FF41` straight after another store is 7 cycles, 7.8 us at 0.89 MHz, and is lost by 0.2 us: a real one may be more forgiving. The couple of games the owner played had their music; one with notes missing is the sign to look here | Medium |
| It powers on with tone 1 at period 1, the others at 1,024 and every attenuation at 4, so it sounds until a program quiets it, and RESET does not reach it | XRoar 1.13, followed (M22); the SN76489AN has no reset pin. The state a real one powers on in is not known | Low |
| A row of 20 bytes shows 20 and moves the address on by 16, on both parts | Luc Dion's gime-measurements 1.6 (section 8), real chips of both, read 2026-12-25; gime-die reads the same in the 1986's adder. XRoar 1.13 has 20 | High |
| Where bits 3-7 of a row's address are 11011, the 1986 part moves on by 256 too little after a row of 40 bytes, and the 1987 by 256 too much after one of 32 | The same (sections 6 and 8), each on a real chip and absent from the other, and in both dies. `test_video` holds the first letters of 24 rows he read off each running gime-die's ROW32.BAS. XRoar has neither. BASIC's screens show neither: `WIDTH 40` has rows of 80 bytes, and rows of 32 meet it only from a start 24 bytes past a multiple of 32 | High; in the CoCo 1/2's modes, by the gates alone, Medium |
| Graphics with CRES 3 are palette register 0 throughout | The same (section 6), and the 1986 die. XRoar draws 16 colours | High |
| 16 colours in rows of 16 or 20 bytes: each byte's two pixels are 8 ticks wide, then 16 ticks of palette register 0, and no byte is lost | The same (section 8), which has the right half dark; that dark is register 0 is from the 1986 die, by way of VCC's commit 003d5af. XRoar stretches the pixels to 16 ticks, and in rows of 16 loses every other byte | High; register 0 Medium |
| **GIME Twins** 0.2 (Luc Dion, 2026) holds reports from two real CoCo 3s, one with a 1986 GIME and one with a 1987, and is the source of the rows that follow | `test_gime_twins`, 2026-12-26, against the reports, not his model. The timer: 123,774 of 135,720 samples before those rows were followed, 135,718 after; the two left are the 1986's, one in each of two cases where the clock goes from 3.58 MHz to HS as it runs, and his model misses them too. His rules were found on the same reports; what is held here is the reports | High |
| A change of TINS does not start the timer again; $FF95 alone changes only the register, and starts a stopped timer at its next clock, n + 2 to its first expiry; $FF94 copies a register that is not zero into the count at once, and so gives n + 1 from a count under way, on the 1986 part unless a load is pending | GIME Twins' reports. XRoar 1.13 starts it again from TINS and $FF94, with the part's offset, and never from $FF95 (`xroar_clock`) | High |
| A timer stopped at zero holds its output until a clock loads it again, so enabling TMR in between latches it | By GIME Twins' rules T3 and T6; its reports read the flag away first, so do not show it for the 1986 | Medium |
| The text's blink flips at every second expiry | His films of both machines, three counts on each, within 2 %; and gime-die reads it in the 1986's gates. XRoar flips at every one, and so did this core | High |
| The picture begins and ends on fixed lines from FS's fall, by LPF and H50 as each line comes: 43 to 235, 41 to 240 and 26 to 251, or at 50 Hz 70 to 262, 66 to 267 and 53 to 278. A line passed over is missed, and the picture, or the border, goes on, through FS too | The same reports: 22 modes, 15 modes, and 8 cases of writes within the field, on both parts. XRoar counts from the last stage, and has 199 lines at 50 Hz where this is 201 | High |
| H50 cleared after line 262 ends the field on the next line whose number less 2 has all of 261's bits, 319 at the latest | The 1986's die, by gime-die, through GIME Twins, whose author says it is not measured; taken for the 1987 too | Low |
| The 1987 part takes the screen's start as FS rises, on line 4, and VSC as the picture begins; the 1986 takes both there | The same reports, to the cycle, but the 1987's VSC, a cycle later than here. GIMETORT's title says GIME 1987 with it and said GIME 1986 before, on the host, 2026-12-26. That the SAM's F bits are taken with VOFF is assumed | High; the SAM's Medium |
| FS and VBORD come sooner after HS where graphics have wide dots: by half a CPU cycle for dots 4 times as wide as 640 to the line's, one and a half for wider and for settings past 640 | The same reports, 41 modes on both parts, and the logic by gime-die. It is HS that moves on the chip. Here FS moves, by 8 and 16 ticks, the whole cycles his programs counted. gime-die's gates make it 6 and 14; tried (M24), these fail his reports of the frame and the borders. Half cycles at this core's phase of the CPU would not show as they did. HBORD's edge can be a cycle out in those modes for it | High for the cycles counted, Low for the ticks |
| The serial input's interrupt, EI2, never happens here | Nothing drives the serial input in this machine (PIA1's PB0 reads low), and his survey without a wire has it never set. With one, the chip latches it as the line rises, or as it is enabled while high | High |
| At 0.89 MHz a new value, of a palette register or of the mode's, shows 4 ticks later in its cycle than at 1.79 MHz | gime-die's model of each chip, run (M24, 2026-12-26). GIMETORT's palette writes are all at 1.79 MHz, by its source, so the 19 ticks above hold for that speed only | Medium |
| The underline is on line 7, 8, 8, 9, 9 of a row at LPR 3 to 7, and on none at LPR 0 to 2 | gime-measurements 1.7 on both chips, Craig's LPRTEST on a 1986, and the gates, which `test_gime_measured` holds (M24, 2026-12-26). XRoar has it on the row's last line whatever LPR says, which is the same at LPR 3 and 4 only. BASIC's screens have LPR 3 | High |
| In the CoCo 1/2's modes the row counter starts every row from VSC, not from 0, and a row ends as the count has all of a mask's bits: 11 in text, and 2, 1 or 0 by the SAM's V in graphics (V 0 to 2, 3 and 4, 5 to 7). VSC $0F, which BASIC has, gives rows of 12, and of 3, 2 and 1; in text $0B gives 4, $07 4, $03 8 and $00 11 | The gates of both chips, and gime-measurements 1.7's rows (M24, 2026-12-26). In the GIME's modes VSC is for the first row alone, as before. XRoar has a table by VSC for text and nothing for graphics | High for text, Medium for graphics |
| The half of a semigraphics block is a latch: count 5 sets the lower, and only count 15 the upper again. So VSC $0F gives 6 lines and 6, $0B 2 and 2, and any under $0B the lower half alone | The gates of both chips, by way of the model run on 180 scenes of these modes, of which 122 had a dot that differed before M24 and none has after (2026-12-26) | Medium |
| The CoCo 1/2's graphics have two bits a dot at GM 0, and at GM 1 to 6 with an even V; else one, at GM 7 and with an odd V. GM0 set, two colours, of which a pair shows by its low bit; GM0 clear, four, and single bits take the bit after them as the high one | gime-measurements 1.7 measured V 6 and 7, and the gates have the rest (M24, 2026-12-26). BASIC's `PMODE 0` is GM 3 with V 3 and `PMODE 2` GM 5 with V 5, so each byte is eight dots; XRoar 1.13 has four for both, and so did this core. Looked at with BASIC's own `CIRCLE` and `LINE`, not on a real CoCo 3 | High |
| $FF99 bit 4 works in the CoCo 1/2's modes, on both chips: four times the bytes, so 64 characters to a row of text, blocks showing their left half alone, and in `PMODE 4` dots four times as wide, bit 7 of every second byte | gime-measurements 1.7, and Daniel Spears's sync there. He says that the 64 columns' letters lose every other dot, where the gates draw all eight, each half as wide; the gates are followed (M24, 2026-12-26) | High; the letters Medium |
| A bit no register drives, in $FF80-$FFDF, reads as the byte of the cycle before. After a dead cycle that is the ROM's last byte, $1B, on the 1987 part and 0 on the 1986; an indexed read with no offset, `PEEK`'s, has the byte after its instruction, so `PEEK(&HFF80)` is 126 on both | gime-measurements 1.7 for the values, and the gates for why (M24, 2026-12-26). `PRINT PEEK(65408)` on the host with the real ROM says 126, and said 27. On the 1986 a byte read from ROM leaves 0, which is inferred; with a cartridge in its slot he has 8 there, not 0, which this does not do. The rest of the addressing modes are as after a dead cycle. XRoar has the ROM's last byte always (`xroar_clock`) | High for those two reads, Low for others |
| **Overscan is not modelled.** $FF99 taken from 320 dots to 256 and back on each line misses the points where the active area ends, and the borders go. The 1987 part then goes on through the rows, each starting 28 bytes earlier, in 263 lines; the 1986 repeats the row and has 263 lines and one more for each it is done on. A pulse of the narrower width at the right cycle on the 1986 moves the line by 128 dots, or shortens the field | gime-measurements 1.7 on both chips, and the gates. Here such a program has its borders and its own rows. Left out by the owner's decision, 2026-12-26: the panel shows the active area's 320 pixels. The only programs known to do it are demonstrations | High that the chips do it |
