# Milestone log

What each milestone verified, on which board, on what date, and what was
not checked, newest first. `design.md` §6 holds the order of work; this
file keeps the record (EL §14.3).

## M24: the GIME as its die and its measurers have it

On branch `m24-gime-measured`, 2026-12-26. **Done: checked on the host,
and by the owner on the PicoCalc.** Asked for by the owner, who found the notes on the 1986 GIME's die. `design.md` §6 has its shape, and §7
a row for each fact. Overscan is left out, by the owner's decision.

- **BASIC's `PMODE 0` and `PMODE 2` were wrong, and had been since M4**: four
  dots a byte, twice as wide, where the chip has eight. XRoar 1.13 has the
  same, so the oracle agreed. Circles and lines drawn in both by the real ROM
  were looked at, and are right.
- Also followed: the underline's line by LPR, rows by VSC in the CoCo 1/2's
  modes, their semigraphics' halves, $FF99 bit 4 in them, the marks of
  palette reads and writes on both parts, and what $FF80-$FFDF read where
  nothing drives them.
- gime-die's model of each chip was built outside the tree and run on 180
  scenes of the CoCo 1/2's modes, every dot compared. 122 differed before,
  none after. The model is a reading of the gates, not a chip.
- `test_gime_measured` holds the figures, on both parts. All six of its
  parts fail on main's core.
- Forty-eight bugs were planted, one at a time. 45 were caught; the other
  three showed gaps, for which cases were added, and are caught now.
- `test_video_oracle` and `test_composite_oracle` leave out the scenes where
  the chip differs from XRoar 1.13: an underline but at LPR 3 and 4, VSC but
  $0F, and the CoCo 1/2's graphics whose dots differ.
- All 64 host tests pass on the Mac and none skips, GIMESCOR's and GIME
  Twins' reports among them. The traces agree with XRoar: the real ROM's
  over 600 fields, and the stand-in's over 300 on both parts.
- Snapshots are version 7. Files of versions 1 to 6 load.
- The firmware links in all three builds. The development build has 4,476
  bytes of SRAM free, 2,080 fewer than before: 1.8 KB is code that runs
  from SRAM, most of it `video_render`, and the rest alignment.
- The owner ran the release build, `v1.11-1-g1faa6a6-dirty`, on the PicoCalc
  and reports that it works.

Not measured on the device: the load, with a larger `video_render` on core 1
and a little more work for each line on core 0. No probe was attached.

## v1.11: the GIME held to real ones' reports

On `main` at d15b577, 2026-12-26. **Done: released as v1.11, and the owner
reports that it works on the PicoCalc.** It has M23, the entry below, and
nothing else since v1.10.

- All 63 host tests pass on the Mac and none skips, with the ROMs, GIMESCOR's
  disk, XRoar 1.13 and GIME Twins' reports all present. CI passes.
- The release's file was built from the tag, so that it reports `v1.11`,
  and the one downloaded from GitHub is the same byte for byte.
- Its notes say that a snapshot saved by it does not load in v1.10 or
  earlier.

Not measured on the device: the load, which that build does not report.

## M23: the GIME held to real ones' reports

On branch `m23-gime-twins`, 2026-12-26. **Done: checked on the host,
and by the owner on the PicoCalc.** Asked for by the owner, who found Luc
Dion's GIME Twins 0.2: reports from a real CoCo 3 of each GIME, and a model
of them. `design.md` §6 has its shape, and §7 a row for each fact.

- `test_gime_twins` replays the reports in eight parts, one a control. It was
  written before anything was changed, and failed: the timer matched in 591
  of 754 cases, and the borders' lines, the writes within a field, the
  screen's start and the blink were wrong. Now it matches all but two
  samples of 135,720, which his model misses too, and in every other report
  but one figure, the 1987's last write to $FF9C, a cycle out there as here.
- Fixed: the blink, twice too fast; the timer's $FF91, $FF94, $FF95 and, on
  the 1987 with a slow CPU, its zero; 201 lines at 50 Hz, not 199; $FF98 and
  $FF99 written within a field; the 1987's start of the screen; and FS by
  the dots' width. The serial interrupt was thought missing and is not: with
  nothing wired to the input the real ones never set it.
- GIMETORT, run on the host from its own disk, names the chip in its title
  by when the screen's start is taken. The 1987 now says GIME 1987 in green,
  as his photograph does, where it said GIME 1986 in red; no other line of
  its picture moved, on either part.
- Thirty-one bugs were planted, one at a time. The first 27 left four: one
  only moved the blink's phase, one was in a check that another made
  needless, now removed, and two showed gaps, for which cases were added.
  Those four again, as bugs that bite, are caught.
- GIMESCOR V0.5, from its own disk, still gives all 2,576 points on each
  GIME, and its control, XRoar's model, still loses some. With the disk and
  the ROMs in `roms/`, all 63 host tests pass on the Mac and none skips.
- The synthetic traces agree with XRoar 1.13 as before, on both parts.
  `test_video_oracle` leaves 199 lines at 50 Hz to `test_video`.
- Snapshots are version 6. Files of versions 1 to 5 load, made in the tests
  from version 6's.
- The firmware links in all three builds. The development build has 6,556
  bytes of SRAM free, 64 fewer than before.
- The owner ran the release build, `v1.10-1-g857adaf`, on the PicoCalc and
  reports that it works.

Not measured on the device: the load, which that build does not report. The
rules taken from the die alone (§7) are not measured by anyone.

## Screenshots

On branch `t3/save-screenshots`, 2026-12-25. **Done: checked on the
host, and by the owner on the PicoCalc.** Asked for by the owner. F9 (Shift+F4)
saves the guest's screen to `/coco/shots/SHOTnnnn.BMP`. `design.md` §6 has
its shape, and why it is not the panel's picture.

- `test_shot` runs the port's own `shotio.c` on the host's card and reads
  the files back with a BMP reader of its own. In RGB every pixel is the
  GIME's, 640×225 in four colours; in composite, 18 settings of artefacts,
  phase, BPI and MOCH are each the panel's picture. It holds the numbering
  and the failures: no card, a full one, an error half way, and SHOT9999.
- Nineteen bugs were planted one at a time. `test_shot` caught 18; the
  other, MOCH's greys in `panel.c`, changes both pictures alike, and
  `test_composite` catches it.
- Pictures were looked at, opened by macOS: BASIC in 80 columns in RGB and
  in 32 on a composite monitor, from the real ROM, and artefacts from the
  test's own.
- `panel.c` was parted so that both pictures are drawn from the same lines;
  `test_composite_oracle` and `test_video_oracle` pass on XRoar 1.13.
- The firmware links in all three builds and with the presenter off. The
  development build has 6,620 bytes of SRAM free, 888 fewer than before.
- The owner ran the release build, `v1.9-1-g76b860e-dirty`, on the PicoCalc
  and reports that it works, that the screenshots look good, and that
  Pac-Man, whose margin of speed is thin, had no problems.

Not measured on the device: how long the guest stops, about a second by
HW §7.1, and the load and frames dropped, now that core 1 keeps a frame.
A full card and a composite monitor's picture were checked on the host only.

## v1.9: the GIME's row faults

On `main` at 23c19cb, 2026-12-25. **Done: released as v1.9, and the owner
reports that it works on the PicoCalc.** It has the entry below, and
nothing else since v1.8.

- The owner ran Pac-Man on it, with the 1987 GIME. Its margin of speed is
  thin (below), so it is the program to show a slower picture.
- 51 of the 54 host tests pass on the Mac, the synthetic traces among them.
  The three GIMESCOR tests skipped, without the disk. CI passes, where those
  that need a ROM skip. The release firmware links, with the options of the
  build the owner tried before the merge.
- The release's file was built from the tag, so that it reports `v1.9`,
  and the one downloaded from GitHub is the same byte for byte.

Not checked on the device: the 1986 GIME's changes, which the release's
notes say, and the load, which that build does not report. Pac-Man is not
known to use any of the modes that changed.

## The GIME's row faults, CRES 3 and slow 16 colours

On branch `gime-row-faults`, 2026-12-25. **Done: checked on the host, and
by the owner on the PicoCalc with the 1987 GIME.** Asked for by the owner,
after a commit to VCC's font led to its sources: Luc Dion's
gime-measurements 1.6, taken from real chips, and gime-die, which reads the
logic off photographs of the dies. In four things this core followed XRoar
1.13 and the chip does otherwise, and the chip is taken: the step of a row
of 20 bytes, a carry wrong in rows of 40 bytes on the 1986 and of 32 on the
1987, CRES 3, and 16 colours in rows of 16 or 20 bytes. `design.md` §7 has a row for each. No program is known
here that shows any of them.

- The font needed no change. It is the 1987 die's ROM dot for dot, which
  raises its row in §7.
- `test_video` holds the two parts to the first letters of 24 rows that
  Luc Dion read off a real chip of each, and the rest to addresses worked
  out by hand. Twenty-two bugs were planted one at a time: 20 are caught,
  three of them only after cases were added, and two change only how
  fast a CRES 3 line is drawn.
- `test_video_oracle` and `test_composite_oracle` leave those graphics to
  `test_video`, and draw the rows whose step differs with HVEN, which steps
  both by 256: 152 scenes on each part, and 1,128, all the same as XRoar's.
- The other host tests pass. GIMESCOR's three skipped, without the disk.
- The firmware links in all three builds, `.data` 784 bytes smaller than
  `main`'s with the UART and on UART0. Its load was not measured.
- The owner ran the release build on the PicoCalc and reports that it works
  on the 1987 GIME. They were given ROW32.BAS's screen to type in, whose 8th
  row is G there and D on the 1986, and Pac-Man to try for speed; which of
  them were run was not recorded. The 1986 was not checked on the device.

## M22: the Games Master Cartridge

On branch `t3/add-gmc-support`, 2026-12-25. **Done: checked on the
host, and by the owner on the PicoCalc, but not timed there.** The test
pak shows its eight banks right and its scale and noise are heard, and
the owner played a couple of games and heard their music; which ones was
not recorded. Asked for by the owner. `design.md` §6 has its shape and §7
what is not certain. It is M22, as M20 is planned as the SDC-2 and M21 is
the Symphony 12's, on which it was then reworked.

- `src/core/sn76489.c` is new; `cart.c`, `coco3.c` and `snapshot.c` have
  the cartridge, and `carts.c` and the Machine page read it in and choose
  it.
- `test_sn76489_oracle` holds the chip to XRoar 1.13's: 200 programs of
  400 random bytes, 4,751,293 levels compared, the 10,121 bytes sent too
  soon ignored by both. Its control, every byte taken, differs. The two
  have amplitudes rounded differently, so up to 8.5 parts of 65,536 are
  allowed; the smallest wrong output would be 652.
- `test_gmc` holds the banks, the sound through the multiplexer with two
  controls, the Multi-Pak, the snapshot and the ROMs off the card.
- `tools/make-test-gmc.py` writes a pak of this project's own: it shows
  each bank's digit, then plays a scale with a note from each. From its
  first instruction it agrees with XRoar (`trace-coco3.sh -gmc FILE -from
  0e00`): 1,293,335 instructions alone, as many in a Multi-Pak with the
  disk controller, and 1,293,336 on the HD6309 and the 1986 GIME. A byte
  changed in bank 3 of ours alone was found.
- **The pak's first version played no notes**, which the owner found on the
  PicoCalc: the message and the noise, and no scale. It sent each note's
  attenuator 7 cycles after its period, 112 ticks where the chip wants
  115, so the byte was lost and the tone stayed off. XRoar loses it too,
  so the traces agreed: they compare instructions, and cannot hear. The
  pak now waits, and `test_gmc_pak` measures its eight notes and the
  noise; it fails on the first version. The emulator did not change.
- `-from` is there because the two take the interrupts pending at a pak's
  autostart in another order. A plain ROM pak does the same on `main`.
- Twenty-eight bugs were planted one at a time. All were caught but one,
  which changes nothing: placing the ROM sets the kind it left out. Two
  were missed at first, the chip at another odd address and the
  multiplexer's unused input, and are tested now.
- `test_snapshot` found the new pointer in the configuration left unset by
  `coco3_config_default`, before it could reach a board.
- **Reworked onto M21**, which had taken snapshot version 4 and the next
  kind's number. This is version 5, and versions 1 to 4 still load. A file
  saved by the build the owner first tried, a version 4 of this branch's
  own, does not.
- With a Symphony 12 beside it the two must reach the PCM in time order.
  `test_gmc` holds 40 fields of both, with the CPU's speed changing, to the
  sum of each alone: 5 of 32,768 apart, by rounding. The same with a
  Speech/Sound Cartridge heard and this one sounding unheard: 1. Five
  faults of order were planted, and each is out by 2,700 or more. One was on
  `main` already: a change of the CPU's speed ran the Symphony 12 ahead
  of a Speech/Sound Cartridge, whose sound since its last catch-up was
  then lost. It is mended here.
- On `main` at bcb61e6, 52 of the 54 host tests pass on the Mac, GIMESCOR's
  three and `test_os9` among them. The two synthetic traces skipped, for want
  of a headless XRoar in this checkout; all four of theirs, and the test
  pak's three, were run by hand with another checkout's, and agree.
- The firmware links in all three builds. UART0 has 5,440 bytes of SRAM to
  spare; before M21 freed some it had 24.

The owner's first check was of a build on v1.7. The reworked one, the
release build at ed1c1ee, was given to them with three things to try: a game
with its music, a Symphony 12 song, and a snapshot saved and loaded with the
cartridge in. They report that it all works on the PicoCalc.

Not measured: what it costs core 0. Not recorded as tried on the device: the
cartridge in a Multi-Pak.

## M21: the Symphony 12

On branch `t3/symphony-12-cartridge-support`, 2026-12-25. **Done:
checked on the host, and by the owner on the PicoCalc, but not timed
there.** The owner heard static from the MUSICA files with the first
build, and reports that the second works, and that a song chosen for its
twelve voices sounds good; which one was not recorded. Speech Systems'
twelve-voice cartridge, on Machine and in the settings as `sym12`
(`design.md` §6, and §7 for what is taken on trust).

- Symphony XII v1.1 (DEL Software) runs from its disk under Disk BASIC,
  the cartridge in a Multi-Pak's slot 1 and the controller in slot 4. Its
  title picture was looked at, and its title tune sounds all four PSGs in
  both ears, 1.5 cents from equal temperament at the median in one ear and
  1.6 in the other. Its sound demo's explosion plays, in the left ear. Nothing
  was tried at 1.79 MHz.
- The first build left the synthesizer with eight notes held down, before
  and between songs. Symphony XII polls Speech Systems' piano keyboard at
  $FF64, sold separately, and any bit low there is a key; the empty bus
  gave it $1B. $FF64-$FF67 now read as a keyboard with no key down
  (`design.md` §7). The owner's static went with it.
- All nine MUSICA files on the disk then play on the host, each to within
  4 cents of equal temperament at the median in both ears, with silence
  before them, and SHIFT+O stops the title tune and a song. A song moves
  the levels some 60 to 90 times a field, so the PSGs are not much of core
  0's work then.
- Ten songs from other MUSICA disks, in drive 1, play in tune on the host
  too. A MUSICA song has four parts, each played as a note and up to two
  harmonics. FINLANDI, on Musica Vol 100's disk 3, has all twelve voices
  sounding in over 99 % of the fields of its first 40 seconds. No `.SYM`
  file, which holds twelve voices of its own, was found to try.
- `test_sym12` needs no ROM. It holds six random scripts of register
  writes, four of them with 25 to 39 changes of speed, to an independent
  model within 2 LSB; and the ears, the mono, the pitch at both speeds,
  RESET, twelve voices at full level over the sound bus, an Orchestra-90
  beside it, every slot, and snapshots of version 4 and 3. 19 bugs were
  planted one at a time: 15 were caught at first, and all 19 once the test
  was made stricter. A 20th, the piano keyboard's answer taken out, was
  caught too.
- The first firmware overflowed SRAM by 5,096 bytes in the development
  build and 3,028 in the release, where `main` had 336 bytes to spare in
  the first. The snapshot code's scratch copies now share one buffer, and
  the development build has 5,752 bytes free.
- 45 of the 51 host tests pass on the Mac and none fails; the two synthetic
  traces, the three GIMESCOR tests and `test_os9` skipped, without a
  headless XRoar or their disks. The three firmware builds link.

Not measured: what it costs core 0. Four PSGs with fast noise on each is
the worst case, and by estimate could take up to some 45 % of the core.

## v1.7: the real CoCo 3's interrupts, and the menu keys

On `main` at 0eba696, 2026-12-25. **Done: released as v1.7, and the owner
reports that it works on the PicoCalc.** It has the two entries below.

- The owner ran GIMESCOR and Pac-Man on the release's own file, after it was
  published; v1.6's was run before. With the 1987 GIME, GIMESCOR gives the
  full score, 2,576.
- 47 of the 50 host tests pass on the Mac, the two synthetic traces among
  them. The three GIMESCOR tests skipped, without the disk; their runs are
  in its entry below. CI passes, where those that need a ROM skip. The
  release firmware links, with v1.6's options.
- The release's file was built from the tag, so that it reports `v1.7`,
  and the one downloaded from GitHub is the same byte for byte.

Not checked on the device: GIMESCOR with the 1986 GIME on v1.7, and the
chords fixed for stock keyboard firmware (below), which the release's notes
say.

## Menu keys: Tab on the main page, and F1, F2 and Esc with modifiers

On branch `t3/fix-menu-function-keys`, 2026-12-25. **Done: checked on the
host, and the owner reports that it works on the PicoCalc with PKB2.**
Not checked on the device: stock keyboard firmware, whose Shift+F1,
Shift+F2, Alt+F1, Alt+F2 and Alt+Esc are held by `test_keymap` alone. Not
recorded: which chords were tried.

- Tab and Shift+Tab step between the main page's groups, as on Setup. The
  menu's keys have no host test.
- Alt with F3, F4 or F5 does nothing, where it opened the page. From
  pause it resumes, as any other key does.
- Shift+F1 and Shift+F2, which stock keyboard firmware sends as F6 and F7,
  are the guest's SHIFT+F1 and SHIFT+F2; they were dropped. Under stock
  firmware Alt+F1 and Alt+F2 now hold the guest's ALT, a field ahead of
  the key; the guest saw the key alone. Alt+Esc, which was dropped, is
  ALT+BREAK in the same way. Ctrl, and all three with PKB2,
  already worked. `test_keymap` holds each.
- The README says what PKB2 is and where to get it.
- 45 of the 50 host tests pass on the Mac; the two synthetic traces and the
  three GIMESCOR tests skipped, without a headless XRoar or the disk. The
  firmware links with the UART and without.

## GIMESCOR: the real CoCo 3's interrupts, where XRoar's differ

On branch `t3/gimescor-perfect-score`, 2026-12-25. **Done: checked on
the host, and by the owner on the PicoCalc, where it scores 2,576 and
Pac-Man plays fine.** Luc Dion's GIMESCOR V0.5
compares a machine with results taken from real CoCo 3s of both GIMEs. The
owner found that it gave less than a perfect score here, the same on the
PicoCalc as on the host.

| | 1987 GIME | 1986 GIME |
|---|---:|---:|
| Before | 2,467 | 2,462 |
| After | 2,576 | 2,576 |
| Of | 2,576 | 2,576 |

The points lost on the 1987 were the PIAs' interrupts and SYNC (48), a
zero written to the timer (38), HBORD and VBORD as levels (12) and the
undocumented DEC's carry (11). In each this core followed XRoar 1.13, and
the real machine is taken over it; `design.md` §7 has a row for each, with
what is measured and what is only a fit.

- `test_gimescor` runs the disk's full test on each GIME, 1.2 seconds of a
  release build, and with XRoar's timing put back (`xroar_clock`) as the
  control, which scores 2,480. It skips without the disk, which is not
  shipped, so CI does not run it.
- `test_irq` and `test_mc6809_behaviour` hold the same rules without the
  disk. Sixteen bugs were planted one at a time, and those two caught
  every one; the disk caught all but the blink's flip.
- XRoar's trace still agrees, `xroar_clock` on: the real ROM's for 600
  fields on the 1987, 2,189,155 instructions, and 300 on the 1986; the
  stand-in's for 600 on each GIME and on the HD6309 in 128 KB.
- `test_mc6809_oracle` allows for the DEC's carry and SYNC's cycle, where
  XRoar is now known to differ. `test_snapshot`'s control, a machine
  restored a cycle out, is held at 11 fields and not 150: HBORD's FIRQs
  bring the ROM's two back into step by about the 45th.
- The firmware links: without the UART, with it, and on UART0. The first
  attempt did not with the UART, 1,704 bytes over: `c1_edge` had been
  inlined in each of its callers in SRAM. It is one copy now, and the
  writes to $FF92 and $FF93 are in flash, so `.data` is 104 bytes larger
  than before, 1,000 short of the next 2 KB that `.bss` is aligned to.
- The owner ran the release build, without the UART, on the PicoCalc:
  GIMESCOR scores 2,576, and Pac-Man, whose margin is thin (below), plays
  fine, though each read of a PIA now does a little more. Not recorded:
  which GIME was fitted, and the load, which that build does not report.

## v1.6: Pac-Man at full speed

On `main` at e1c029a, 2026-12-25. **Done: released as v1.6, and the owner
reports that it works on the PicoCalc.** It has the entry below.

- The owner ran the release's own file before it was published. The runs in
  the entry below were of builds with the load report on, which is off here.
- All 47 host tests pass on the Mac, none skipped, and CI passes, where
  those that need a ROM skip. The release firmware links, with v1.5's
  options.
- The release's file was built from the tag, so that it reports `v1.6`,
  and the one downloaded from GitHub is the same byte for byte.

Not recorded: what was run on v1.6 itself, and whether a snapshot from v1.5
was among it. The snapshot's format did not change.

## Pac-Man's speed: the map a slot at a time, less counting, and fewer rows sent

On branch `mmu-slot-remap`, 2026-12-24. **Done: checked on the host,
and by the owner on the PicoCalc, 2026-12-25 (below).**
The owner found that Pac-Man (Nickolas Marentes, 1997) plays slow on the
PicoCalc at 300 MHz, with stuttering sound. With the first step it plays
much better and still stutters. `design.md` §6 has the steps.

Core 0's work for a field, in millions of instructions, over 20 fields of
each. The core was built for the M33 with the release's options and run in
an emulator (Unicorn), from states saved on the host; a field is 5 million
cycles at 300 MHz.

| Workload, 1.79 MHz | v1.5 | The map | And the counting |
|---|---:|---:|---:|
| Pac-Man, the tune before a game | 4.82 | 2.53 | 1.78 |
| Pac-Man, in play | 3.89-3.92 | 1.80-1.83 | 1.42-1.43 |
| Pac-Man, a page of text, no sound | 2.64 | 2.64 | 1.95 |
| GOTO loop | 1.68 | 1.68 | 1.32 |
| Idle at the prompt | 1.28 | 1.28 | 1.11 |

Instructions are not cycles, and the first estimate from them, that the
first step would be enough, was wrong. M6 measured the last two at 42.5 %
and 31.7 % of core 0, 1.24 times the first column's share, but those two
hardly miss the XIP cache. Pac-Man, with the cache modelled at 16 KB in
two ways, misses 4,500 to 5,500 times a field in PSRAM, some 4,500 of them
the picture's 36,000 bytes; what a miss costs while core 1 runs from flash
is not known here.

- The picture, the sound and the RAM after those 20 fields are the same
  in all three, by a hash, in all eight states run.
- Pac-Man's own sound is even: over 2,400 fields of play on the host its
  FIRQs come 60, 86 or 102 a field, as its timer has them, with none lost.
- `test_machine` has 60,000 random writes to the bank registers, INIT0,
  INIT1, $FF9B and TY, in 128 KB, 512 KB and 2 MB with a cartridge and
  RESETs among them, and holds every page to the decode after each. Seven
  bugs were planted in the first step one at a time and all were caught.
- `test_raster` runs two machines side by side through 60,000 random steps
  of mode writes, RESETs, frames and restored states, one keeping `fs_due`
  and the other working it out each time, and holds a line's bytes to RAM
  at every HOFF. Ten bugs were planted in the second step: eight were
  caught by the host tests, and two, not dropping `fs_due` at RESET or with
  a new frame, change nothing, as the tick kept is then never late.
- The real ROM's trace agrees with XRoar's for 600 fields in 512 KB,
  2,189,155 instructions, after each step; the stand-in's, for 300 in
  2 MB, after the first and the third.
- All 47 host tests pass on the Mac, none skipped, and the firmware
  builds link.

**The picture, the third step.** The owner's PicoCalc, with the second
step, over 50 seconds: speed 99.9 %, core 0 at 79.3 %, core 1 at 71.8 %, a
field 13.3 ms and at worst 23.5, 6 over a field's 16.7, 938 samples of the
sound missing, no refill late, and **933 frames lost** of some 3,000: near a
third of the pictures were never shown.

On the host, over 2,400 fields of play, 17.6 lines a field had other bytes
than the field before, and 75.4 rows were sent. The rest were the sound's
FIRQ, which flips the text's blink state on every line though a graphics
line shows none of it, and the flashing dots' palette register, which sent
all 225 rows. The plan now hashes only what a line shows, and sends 18.3
rows a field, with one field of the 2,400 over 100 rows where there were
868. With it the owner's PicoCalc, over 48 seconds: speed 99.9 %, core 0 at
80.0 %, core 1 at 18.2 % (71.8 %), a field 13.4 ms and at worst 22.9, 8
over 16.7, and **23 frames lost** (933). **1,378 samples of the sound were
missing** (938), so the sound still breaks up, about 38 ms in all.

**What core 0's 13.4 ms are.** The owner's machine is the HD6309, 512 KB,
the 1987 GIME and a Multi-Pak on slot 4 with the Orchestra-90, a SmartWatch,
the Speech/Sound Cartridge and the CoCo SDC. `-DPICO_COCO3_LOAD=ON` now also
writes `/coco/load.txt` as About opens, with core 0 sampled 286 times a
second, the cache's misses, and each slow field and gap. The owner's two
runs of the third step, both in play:

| | MC6809, no cartridges | All of the above |
|---|---:|---:|
| Length, s | 81 | 93 |
| Core 0, % | 61.9 | 80.7 |
| A field, ms | 10.4 | 13.5 |
| The worst, ms | 12.7 | 15.5 |
| Samples of the sound missing | 0 | 0 |
| XIP cache misses a field | 5,753 | 6,641 |

So neither breaks the sound up in play. The gaps above were probably in
loading or the tune, which these runs leave out; that is not shown yet. Of
the 3.1 ms between the two, about 2.4 are the interpreter of the
Speech/Sound Cartridge's TMS7040, by the samples. An earlier count on the
host put the whole setup at 1.53 million instructions a field against 1.42,
and so missed it.

**The fourth step, the cartridge.** The game writes the PIA the cartridge's
sound switch is on, and each write in the field ran the 7040 up to that
moment. The 7040 is now left behind while it is proven to be repeating
itself with nothing sounding, until its timer's next interrupt or a byte
written to it (`ssc_run_unless_quiet`); the end of the field still runs it
up. On the owner's PicoCalc, all of the above fitted, 79 s of play: core 0
at 79.0 %, a field 13.3 ms, the 7040's interpreter some 1.5 ms of it (2.4).
**921 samples of the sound were missing, in one burst** of five fields at 22
to 23 ms, 12.4 s in.

- `test_ssc` holds a machine left behind to one that is not, by its samples,
  sound edges and level under 64 writes a field, and holds the time it is
  left to the timer and to a byte written. Four bugs were planted and all
  were caught, two only once the last of those checks was added.

**The burst** is the fire button. On the host, held, it doubles a field's
work: the game waits for its release in a loop on $FF02 and $FF00, 1,600
times a field. That the burst was a press is inferred from its length and
its cost.

**The flash.** The same run found the flash read on one wire at 25 MHz
(`hardware-notes.md` §3), which had been suspected. A first remedy, four
wires if the part's QE bit was set, found it clear and did nothing.

**The fifth step, the loop.**

- *The loop.* Three tests that end early where nothing can change
  (`design.md` §6). In the emulated M33 a field with the button held is 3.04
  million instructions, from 3.56; play 1.46, from 1.50; the GOTO loop 1.32,
  from 1.39; the picture, the sound and the RAM the same, by a hash.
- `test_irq` runs 300 programs of random instructions on the PIAs' and the
  GIME's registers on two machines, one of which cannot take the short way.
  Eleven bugs were planted in it and ten were caught; the other, not noting
  how far the GIME has been seen to, changes nothing, as a run stops at the
  point it would matter. None had been caught before that test was written.
  Four were planted in the CPU's check and all were caught, one only by a
  test added for it, HALT with a masked IRQ waiting.
- All 47 host tests pass, none skipped; the real ROM's trace agrees with
  XRoar's for 600 fields on each CPU, and the stand-in's for 300 in 2 MB;
  the four firmware builds link.

On the owner's PicoCalc, all fitted, 140 s: core 0 at 69.2 %, a field 11.6 ms
(another length and stretch of play than before, so not a like comparison),
and **1,049 samples missing in two bursts**, of about seven fields and six at
20 to 21 ms. Both have the button's cost and length. The samples showed 5 %
of core 0's running time in `bring_up`, which the fifth step had made a
function of its own, outside SRAM, with the GIME's catch-up in it.

**The sixth step, less from flash.**

- `bring_up`, `gime_catch_up` and the picture's three small functions asked
  at every line are in SRAM. The HD6309's illegal-opcode trap, 728 bytes,
  went to flash to make room.
- The Speech/Sound Cartridge is left behind at a field's end too while it is
  quiet, for some four fields at a time, its timer's period; at most 17. A
  snapshot brings it up first, and one read in takes no promise of quiet.
- In the emulated M33 a field with the button held misses the cache 179 times
  in flash, from 468, and one of play 260; the instructions are much as they
  were, and the picture, the sound and the RAM the same, by a hash.
- `test_ssc` holds the cartridge left behind to stepping, by its state, its
  speech and a tone the AY goes on with, and saves and loads it left behind.
  Eight bugs were planted and all were caught, two only once the tests for
  them were added.
- All 47 host tests pass, none skipped, the three traces above agree again,
  and the four firmware builds link.

On the owner's PicoCalc, all fitted, 200 s: core 0 at 61.6 %, a field 10.3 ms.
The first press lost nothing and the second 69 samples; the button held for
some seconds, on purpose, ran at 17.0 to 17.7 ms a field and lost 14,798. The
owner heard no stutter in play.

**The seventh step, the button held.** The
CPU no longer leaves its instructions for a line that is masked (`attn` holds
each line at its mask's bit), and a write to PIA0's data that moves no pin
does not work out the keyboard's interrupt, nor the sound. The field with the
button held is 2.60 million instructions in the emulated M33, from 3.03, the
picture, sound and RAM the same, by a hash. Over 1,500 random programs, 600,000
steps, the core before and after gave the same samples and registers. Seven
bugs were planted: four were caught by the tests as they were, two by tests
added for them, and the other only wastes time. All 47 host tests pass, none
skipped, the three traces agree, and the four firmware builds link.

On the owner's PicoCalc, all fitted, 150 s: speed 100.0 %, core 0 at 56.0 %,
core 1 at 13.0 %, a field 9.4 ms and at worst 19.1, 7 over 16.7, 62 frames
lost, and **no sample of the sound missing**. The owner: the best version, and
it "feels like it is running and sounds at full speed". The owner held
the button down in this run, so the held button no longer loses sound; how
long a field of it takes on the board was not picked out.

**The opening tune** sounds scratchy to the owner. The game has it so: 6,056
samples a second of 32 levels, set on the DAC without a filter. On the host
the emulator's samples follow the values written to 33 dB, and the bands of
the spectrum agree to 0.1 dB, so nothing measurable is added there.

**The flash's change, tried and taken out.** The boot tried `EBh`, `BBh` and
`0Bh` at 75 MHz and kept the first that read 2,048 words of the program right
at three RX delays. On the owner's PicoCalc, 2026-12-25, that build started to
a black screen with no menu. The cause is not known. The check read the flash
alone, before the PSRAM on the same wires was used, and with QE clear the
flash's fourth wire is its HOLD, which nothing drives in a read on one or two
wires; that is a guess. The flash is left as it is found, slow, until a board
with a probe can show what happens.

The third step's own checks:

- `test_panel` changes 60,000 random lines one way each, on both monitors,
  and any row that then draws otherwise must be sent. It also holds the
  plan to sending nothing for the blink state on a graphics line. Seven
  bugs were planted in the hash and all were caught. One of two in the new
  drawing of 16-colour lines was caught, by the picture oracle; the other
  took out a check of the line's length that no mode of the GIME fails.
- All 47 host tests pass, none skipped, both traces above agree again, and the four firmware builds link.

`-DPICO_COCO3_LOAD=ON`, off in the build that ships, puts on About the
speed, both cores' load, the longest field and the sound's gaps since the
menu was last left, for a board with no probe on it.

## v1.5: SDCX, and the CoCo SDC's mounts sooner

On `main` at 0727e6f, 2026-12-24. **Done: released as v1.5, and the owner
reports that it runs on the PicoCalc.** It has the two entries below, the
CoCo SDC's padded names with `..`, and M19.

- The owner had checked both on the PicoCalc before the merge, the second
  with the release build of 43267e3. Only documents changed between that
  and the release.
- All 47 host tests pass on the Mac, none skipped, and CI passes, where
  those that need a ROM skip. The release firmware links, with v1.4's
  options.
- The release's file was built from the tag, so that it reports `v1.5`,
  and the one downloaded from GitHub is the same byte for byte.

Not recorded: what was run on v1.5 itself. Not measured: a mount's time on
the board, or the load on either core.

## M19: the CoCo SDC's mounts, sooner

On branch `sdc-lazy-mount`, 2026-12-24, over `sdc-padded-names`. **Done:
checked on the host, and by the owner on the PicoCalc, but not timed
there.** The
owner found going between images in SDCX slow on the PicoCalc, by their
length, and OS-9's disks slow too. A mount read the whole image before it
answered; now it reads 4 KB, and the rest follows (`design.md` §6).

- SDCX 1.35 on the host, with a card that takes no time, has what it shows
  of a disk 4 or 5 fields after the key. By then 40 KB had been read of a
  720 KB NitrOS-9 disk and of a 360 KB one, and 52 KB of a 157 KB Disk
  BASIC one, counting what came in behind; before, it was all of each.
  Those at M7's 1.1 MB/s would be some 40 to 50 ms, for 150 to 650: an
  estimate, until it is timed on the board.
- `test_sdc` has a far sector, a far track by the WD1793, a stream and a
  write asked for before they are in; a transfer that fails; the card out
  and back; another file of the same name; and an SDF. Its machine now
  serves the WD1793 as core 0, where the simulated port had always been
  core 1. 13 bugs were planted one at a time: it caught ten, and the other
  three once the test was made stricter.
- All 47 host tests pass on the Mac, none skipped, and the three firmware
  builds link.

On the PicoCalc, with the release build of 43267e3, the owner reports that
all four things asked for work: scrolling through images of different
sizes, quickly too; booting an OS-9 disk as soon as it is selected; saving
to a disk just mounted, and finding it there once mounted again; and a
demo that streams from the card. Which programs were used was not
recorded. The host cannot show the two cores at once, so this is the only
check of that.

Not measured: a mount's time on the board, before or after.

## The CoCo SDC's padded names, and `..`

On branch `sdc-padded-names`, 2026-12-24. **Done: checked on the host, and
by the owner on the PicoCalc.** The owner found that SDCX 1.35, the CoCo SDC
Explorer, calls every disk INVALID DISK. It sends a name back as the
listing's record has it, `M:WITCHSDCDSK` or `M:SDCX    DSK`, and
`sdcname.c` took only `WITCHSDC.DSK`. Every path now takes both
(`design.md` §7).

Inside a folder SDCX also had no `..` to go back up by: FatFs passes over
`.` and `..`, and so did the listing. They now come first in every folder
but the root, as the User Guide's screens have them.

- SDCX itself, on the host, lists the files of the two disks tried,
  WITCHSDC.DSK and its own; before, it said INVALID DISK for both.
  It enters a folder, shows `..`, and goes back up by it. SDC-DOS 1.75's
  `DIR"GAMES/"` shows both, as the guide's picture does.
- `test_sdc` mounts, renames and deletes by padded names, and
  has `.` and `..` listed once each, over two pages, and not in the root.
  Eleven bugs were planted one at a time, six in the names and five in
  the listing, and it caught each.
- On the PicoCalc, with the release build of 742165f, the owner reports
  that SDCX lists a disk's files and runs it, goes into a folder and back
  by `..`, and renames, deletes and creates disks (Shift-N, Shift-X and
  Shift-C). SDCX's last three were not run on the host.
- All 47 host tests pass on the Mac, none skipped, and the release
  firmware links.

A name of eleven characters without a dot is now always read this way, so
a long name of that length, which is not 8.3, no longer finds its file.

## v1.4: the CoCo SDC, composite and 80 columns together

On `main` at 78e8d6f, 2026-12-24. **Done: released as v1.4, and the owner
reports that it runs on the PicoCalc with a Plus 2.** It has M16, M17, M18
and the 80-column contrast below, which until then had each been on the
board without all of the others.

- Before the merge the owner ran the release build of 4409f25, whose tree
  is the same as 78e8d6f's, on the Plus 2, and reports that all three
  things asked for work: the CoCo SDC with an image; the CoCo SDC with a
  composite monitor, on something that loads or streams a lot; and 80
  columns with the CoCo SDC fitted, in both views. Which programs were
  used was not recorded.
- All 47 host tests pass on the Mac, none skipped, and CI passes, where
  those that need a ROM skip. The three firmware builds link.
- The release's file was built again from the tag, so that it reports
  `v1.4`. The one on the card is the one downloaded from GitHub, compared
  byte for byte with the build.

One bug was found by CI, whose GCC refused a line of `carts.c` that the
Mac's Clang takes. The boot finds a ROM by its SHA-1 under any name, but
the path to read a cartridge's was built in a buffer for a setting's path,
so a name over 132 characters was cut short and the ROM reported missing;
v1.3 has it too. `test_sdc_rom` now gives SDC-DOS a name of 208
characters, and fails without the mend.

Not measured: the load on either core with all of it in, as the PicoCalc
on the Debug Probe is out of order.

## 80 columns, white on black

On branch `claude/80-column-contrast`, 2026-12-24. **Done: checked on the
host, and by the owner on a PicoCalc with a Plus 2, where both views look
right in both polarities.** The owner looked first at a build from before
M18 was merged under it, then at the release build of 132c3d5, and found
that it looks the same, that 80 columns scroll at a similar speed in both
views, and that a composite monitor's 80 columns look the same too.

The owner found 80 columns by sub-pixel easy to read in black on white
and not in white on black. The filter averaged codes, and the panel gives
half a code about 4 % of full light (HW §4.12). Both views now blend
brightness and go back through the panel's curve (`panel.c`), averaged at
the owner's asking too. This touches every 512- and 640-wide mode, text
and graphics, on the RGB and the composite monitor; flat colours,
artefacts and narrower modes are unchanged. Black on white is lighter
than it was: the two polarities are now about equal.

- All 44 host tests pass, none skipped. `test_composite_oracle` still finds
  every pixel equal to XRoar's, two that share a panel pixel now being
  blended by brightness.
- Six bugs were planted on top of M18 and five caught. The sixth, a
  brightness taken back to the gun below and not the nearest, moves a gun
  by one of 255 at most.
- M18's packed guns could not be blended by a curve, so each colour is
  kept as its pixel and its three brightnesses, in about the same SRAM.
- On the Pimoroni Pico Plus 2, over SWD, before the merge: 80 columns
  scrolling at 1.79 MHz, 8 s of each, against a build of 635afb8, core 1
  presenting by sub-pixel 54.0 % of wall against 50.7 %, 5.4 frames
  dropped a second against 4.0.

Not measured: the averaged view's time on core 1 as it is here, whose loop
looks up a pair of different colours where M18's added two words. The
PicoCalc on the Debug Probe was out of order, so its speed was judged by
eye alone.

## M18: the composite monitor

On branch `t3/add-composite-monitor-support`, 2026-12-23. **Done:
checked on the host, for speed on the PicoCalc, and by the owner there on
2026-12-24, who tested games with artefact colours, composite colours and
RGB, and found that they look great.** That was the final colours, in the
build made before the move to `main` described below.
Setup's Video row, or `video = composite`, shows the picture as a
composite monitor would, with artefacts off, simple or full (`design.md`
§6 M18). It was written on top of M16, the CoCo SDC, and moved to `main`
without it on 2026-12-24, where the tests and the builds were run again;
the board's figures are from before the move.

- `test_composite_oracle` draws XRoar 1.13's GIME through XRoar's own
  composite renderer and compares it with `panel_row`: 1,176 scenes,
  96,206,848 pixels, all equal, of which the artefacts coloured 2,674,604.
  It leaves out the first four pixels of a 640-wide line, where XRoar's
  five-bit window starts on something else; `test_composite` covers them.
- 42 of the 44 tests ran, and pass. The two synthetic traces were skipped by
  CTest, with no headless XRoar in the worktree, and run by hand with one
  from another checkout: both GIMEs agree.
- 21 bugs were planted and all were caught.
- The real ROM with F1 held through a reset sets VMODE to $20 at BASIC's
  prompt, and $00 without. Looked at in the 32-column screen only.
- Pictures from `coco3-shot` were looked at: BASIC in RGB and composite, a
  `PMODE 4` screen with solid orange and blue, a circle with its fringes,
  and test cards 1 and 4.
- The three firmware builds link without a warning. The UART0 build has
  about 7 KB more SRAM free than M16's, which had 528 bytes: the 8 KB
  table of averaged colours went. That changes the RGB path too.

**Brighter, 2026-12-24.** The owner found XRoar's composite picture dim, so
the set is turned up until BASIC's eight colours are nearly as light on
average as on RGB, L* 69 against 73 (`design.md` §6 M18). The first try
matched it by clipping, and the owner saw orange, colour 8, as white on
it: the test had looked at the average alone. Colours are now dimmed
whole instead. The oracle's set is set likewise and all 96,206,848 pixels
are still equal. Later that day the colours were made stronger, by the
swing in Tandy's scope photograph and NTSC's own decoding, and the oracle
run again. `test_composite` compares the lightness and wants none
of the eight bleached; it fails with a contrast of 1.2, and with the
dimming taken out. Only the table
changed, so the times below, taken before it, stand. Bars of the eight
colours and BASIC's screen were looked at beside RGB's.

**The RGB levels, 2026-12-24.** Checking them at the owner's request found
the middle two too bright: 0.5 and 0.8 of full, from XRoar, where the scope
photographs in Tandy's Service Manual have 0.29 and 0.69 (`design.md` §7).
They now follow the photographs. Of BASIC's eight colours only orange
changes, from $FF8000 to $FF4B00; games' darker shades change more.

On the PicoCalc, over SWD, the UART0 build beside M16's in one
sitting, the guest at 1.79 MHz, windows of 10 s:

| Core 1, time a row sent | Before | RGB | off | simple | full |
|---|---|---|---|---|---|
| A loop of `CLS` in colours | 77.2-77.7 us | 77.3 us | 77.3 us | 77.2 us | 77.5 us |
| `PMODE 4`, `PCLS1:PCLS0`, black and white | 81.0 us | 81.1 us | 81.0 us | 81.1 us | 83.0 us |

- So full artefacts cost about 2 % on a screen all black and white, and
  the rest nothing that shows. That screen ran at 59 to 60 presents a
  second either way. It ran for 80 s without a reset, with no I2C errors.
- The settings written into RAM were read back from the panel's own state.
- One run of the older build's second loop was thrown out: its rows a present
  fell from 70 to 17, so it was not running the program. It was repeated.

Not checked: each Setup row on the board, one by one; `board-m15.sh`, whose menu steps were changed for them; a real CoCo 3 on a
composite set.

A trap: two sessions used one Debug Probe at once. The board's clock ran
backwards and the counters stopped, which looked like a crash of the new
firmware and did not happen again with the probe to itself. The battery was
at 16 %, so that is not ruled out as the cause. Look for another `openocd`
before believing such a thing.

## M17: SDF images, hard disks, and the folder chosen

On branch `claude/coco-sdc`, built 2026-12-23. **Done, 2026-12-24:
checked on the host, and by the owner on the PicoCalc, where an SDF and
hard disks work.**
What it does is in `design.md` §6 M17.

On the host, with the real SDC-DOS 1.75 and the port's own card code:

- `DRIVE 1,"GAMES/MADE.SDF",NEW++`, `DSKINI1`, a `COPY` to it and a `RUN`
  from it work, and the file is right on the card (`test_sdc_rom`).
- The owner's images, copies of them, by hand and with the screen looked
  at: FLEX504.SDF, its tracks in both densities, boots FLEX and lists
  both drives; KIDWRITE.SDF passes its protection and runs; 68SDC.VHD, 134
  MB, boots NitrOS-9 EOU 1.0.1 to its shell, on the 6809 and, from
  63SDC.VHD, on the 6309. The BLACKSITE and Midnight Witch demos show
  their titles, with no command failed.
- All 45 tests pass, none skipped, and the new ones pass with the
  address and undefined-behaviour sanitizers. Of 44 bugs planted, 34 were
  caught at once or once the plant compiled, nine after a test was
  mended, and one makes no difference there (a file closed before a
  stream).

One real bug was found by the ROM: the parameter registers did not read
back, and SDC-DOS does its sums in them. After a DSKINI of an SDF, the
next command on drive 0 failed. It would also have sent a disk's number
in a larger image to the wrong sectors.

On the Pimoroni Pico Plus 2, over SWD: the larger slots fit, and the
panel had 59 frames a second for 17 s with no track failing. The folder
page was worked by keys written into the UART's ring, and read back from
its text: a folder that is not there falls back to the nearest that is,
the whole card can be gone through, a long list scrolls, and the folder
chosen is staged. Nothing was applied or saved.

On the PicoCalc, 2026-12-24, the owner reports that FLEX504.SDF and
68SDC.VHD both work, and that NitrOS-9 boots from two 31 MB `.dsk`
images: `nos9l2.dsk`, and `nos9l263.dsk` on the HD6309 once repaired. As
given out (2014) the second restarts for ever at NITROS9 BOOT, here and
on the host: its boot track has REL and Krn but no Boot, and the image
has no Boot for the SDC anywhere. With the one from `nos9l2.dsk` put
between them, which fills the track exactly, it boots; `nos9l2.dsk`
with its Boot taken out fails in the same way.

Not checked: the time a far sector takes on the board; a hard disk
whose file is in more than 31 pieces, which is slower; a real CoCo SDC.

## M16: the CoCo SDC

On branch `claude/coco-sdc`, 2026-12-23. **Checked on the host, Dead Air
included, and by the owner on the PicoCalc, where the demo runs.**
It reverses the decision of 2026-12-05 (M9, below) not to emulate one
(`design.md` §6 M16).

On the host, with the port's own card code run on a folder of the Mac's:

- SDC-DOS 1.75 signs on with the cartridge alone and in a Multi-Pak's
  slot 4. `DIR -`, `DRIVE 0,"BLANK"`, `SAVE`, `RUN`, `DRIVE 1,...,NEW` and
  `COPY` work, and the files are right on the card afterwards.
- Dead Air ran for 20 seconds, 791 blocks streamed; its title and a scene
  were looked at.
- All 44 tests pass, none skipped. Of 25 bugs planted, 22 were caught at
  once and three after `test_sdc` was mended. The test found one real bug:
  `STARTUP.CFG` was passed over if the card's first access failed.

On the Pimoroni Pico Plus 2, over SWD:

- The firmware boots with the settings and ROMs already on the card. That
  card has no SDC-DOS, so the cartridge was tried with a throwaway build
  that carried the ROM. Its banner showed, and a 6809 program streamed a
  161,280-byte image in 1.326 s: **122 KB/s**, where Dead Air needs about
  11. The longest command took 26.4 ms.
- The audio's underrun count did not rise after the stream. It was 7,851
  samples, and 9,131 in the ordinary build without a stream, so it is the
  boot's.

Not checked: the notice on Disks; a real CoCo SDC.

Two traps. Attaching GDB lets OpenOCD probe the flash, which upsets the
QMI and so the PSRAM, and the guest then faults, in the release before
this one too: read memory through OpenOCD instead. And the archive's
SDC-DOS files are LOADM files, 16,394 bytes for the 16,384 of the ROM,
so both forms are accepted.

## GIMETST1, and the 1987 GIME

On branch `claude/gime-test1`, 2026-12-21. **Checked on the host, and by
the owner on the PicoCalc, where GIMETST1 and GIMETORT both work as
expected.** Luc Dion's GIMETST1 writes palette register 0 six times a line, steps its
colours from a VBORD FIRQ, and counts lines and polls. Its colours stood
still, its end screen lacked rows 17 to 19 and its third count was 235,
not 251. MAME and XRoar fail it too, so captures of a real CoCo 3,
posted online, were the oracle (`design.md` §7 has each fact).

- VBORD stays asserted until FS falls, so the test, which enables it
  five lines late, is interrupted, and the colours move.
- LPF counts in the CoCo 1/2's modes: 225 lines, 19 rows, and 251.
- A frame keeps over 2,000 more writes in a 60 Hz field, in the lines
  such a field does not reach, for no more RAM. With 512 the six columns
  stopped less than half way down.
- **The captures are of a 1987 GIME**, GIMETORT's photograph of a 1986, by
  their timing; the chips themselves were not seen.
  The machine can now be either: the 1987 by default, the 1986 by GIME on
  the Machine page or `gime = 1986`. A snapshot brings its own, and those
  made before this are the 1986's.
- The owner has no 1986 GIME to compare with. The 1986 part rests on
  XRoar's table and that one photograph.

The DATA line reads 01982 01982 00251, as captured (the fourth count is
of the fields the first screen was shown for). The column edges are at the
captures' ticks, every letter whole across them. GIMETORT on the 1986 is
the same picture as before but for 8 ticks of one line (below). The picture oracle and the
synthetic ROM's trace agree with XRoar on both parts, and so does the
real ROM's trace over 300 fields. Of ten bugs planted, eight were caught
at once and two after their tests were mended.

A review by GPT-6.3-Astra found five faults, each confirmed and mended
the same day. The 1986 part's flash was lost where a palette register is
written the value it has: GIMETORT's photograph shows one, in its last
line, and now so does the picture. A frame given part way down a 50 Hz
field could show writes as lines, and kept an index into the frame
before's (neither met in the firmware, which gives frames as FS falls).
The panel's hash missed a border write that moved with the mode. The
Machine page named the GIME from before a snapshot's load. `test_raster`
holds all but the last, which is the menu's and was not run on a board.

On the board over SWD, 8 s of each, the 1987 part, before the review: at BASIC's prompt 59.2
presents a second and 8.7 % of core 1 presenting. With a loop writing the
palette without stopping, now kept on every line, 39.3 presents a second
at 78 % of core 1 (43.0 and 75 % when 512 were kept), and 16.7 frames
dropped a second.

## GIMETORT: writes within a line

On branch `claude/gime-raster`, 2026-12-21. **Checked on the host, and by
the owner on the PicoCalc, where the test looks right.** Luc Dion's
GIMETORT 0.3 changes the palette, the border, HOFF, the colour mode,
the CPU's speed and the width within lines counted to the cycle. Every
band failed: a line was drawn by one state of the registers. XRoar fails
it too, so the oracle was a photograph of a real CoCo 3's monitor,
posted online, flattened onto the picture's 640 ticks by the test's red marks
(`design.md` §7 has each fact it settled).

- A frame keeps the writes that fall within its lines (`video.h`, up to
  512) and `video_render` draws each where the chip shows it. A line
  without any is drawn as before. The three frames take 9.8 KB more.
- HOFF and VOFF are taken as the active area begins, and the slow clock
  keeps its phase.
- `coco3-shot` has `-bin`, a LOADM file to run, and `-wide`, a pixel a
  tick.

Against the photograph the edges of the palette and CPU speed bands are
within a tick, the scroll band shifts the same 11 lines, the timer's six
lines are the same, and the width band's red marks are at the same
ticks. The border band changes only the border, which a 640-wide mode
has none of on the panel. `test_raster` holds all this without the disk,
and failed for each of six bugs planted.

On the board over SWD, 8 s of each: at BASIC's prompt 58.7 presents a
second and 8.5 % of core 1 presenting, against `main`'s 58.5 and 8.3 %.
With a loop at 1.79 MHz writing a palette register every 10 cycles,
which changes 228 rows a field and fills the frame's 512 writes, 43.0
presents a second at 75 % of core 1, and 16 frames dropped a second.
`main` was not measured under it: the loop did not seem to start there.

## Exit to Shell

On branch `claude/exit-to-shell`, 2026-12-21. **Checked by the owner
on the Plus 2**, the release build started from the shell off the card:
Exit to Shell returned to the shell. The main menu has Exit to Shell under Save Settings,
as pico-coco's has: `picocalc_shell_exit()` from
`third_party/picocalc-shell/picocalc_shell.h` (THIRD-PARTY.md) has UF2
Loader's stage3 load the shell from the card. The disks are already
back on the card, since the menu flushes them when it opens; the card
is unmounted and the reboot made between key polls. Started without the
loader, or with no card, the item says so and does nothing; that path
was not checked on a board. Both firmware builds, with and without the
UART, build clean.

## Keys held since the menu

On branch `claude/held-keys`, 2026-12-18. **Checked on the host, and
by the owner on the PicoCalc.** With PKB2, a key held at a power-on or on leaving
the menu, such as the Enter that chose Hard Reset, reached the guest by
its auto-repeat. `keymatrix_native_event` now drops its events until it
goes up; Shift, Ctrl and Alt pass as before. `test_keymap` holds it, and
failed with the check taken out. Stock firmware gives no bitmap to tell a
held key by, and is as before.

## The PKB2 polls

On branch `claude/pkb2-poll`, 2026-12-18. **Checked on the host and
measured on the board; Ctrl+Alt at a reset checked by the owner.**

- `src/port/kbd.c`: with PKB2 the guest's FIFO is polled at 60 Hz, not
  30, and the bitmap read every fifteenth poll, not every one
  (hardware-notes.md §6.4). Stock firmware is polled as before.
- `src/core/keymatrix.c`: the bitmap covers all 67 keys, not the
  modifiers and arrows alone, and puts a key right only when two samples
  disagree with its events and none came between.
- Shift, Ctrl and Alt held at a power-on or on leaving the menu reach the
  guest's first field (`kbd_handoff`), so Ctrl+Alt shows the picture of
  the ROM's authors, which the owner found did not display
  (`design.md` §7). `test_boot` runs it on the ROM, with the keys up as
  the control, and the owner saw it on the PicoCalc, 2026-12-18.
- The heartbeat has a `keyboard` line: the polls, their mean time and
  their share of core 1. `tools/board-kbd.py` compares two images by the
  same counters over SWD, and types its programs the same way.

**Checked on the host, 2026-12-17**, on the owner's Mac: thirty-nine of
the forty tests pass and `test_trace_synth` skips. `test_keymap` loses
each key's press and release in turn, and holds the events that arrive
after the sample that showed them; `test_pkb2` holds the cadence. Two bugs
planted in the two-sample rule each failed a test. The firmware builds
under `-Werror` as the UART0 build and without the UART.

**Measured on the board, 2026-12-18**, over SWD, the branch against
`main` with only the counters added, in turn and twice: a poll 17.9 ms
before and 5.7 ms after, core 1's polls 53 % of it idle and 33 %, and
frames dropped 16 a second and 6 with the whole text screen changing, 8
and 1 with 80 columns scrolling. The table is in hardware-notes.md §6.4.

**Not checked:** which of the owner's boards this was, the other keys
by hand in any detail, a lost event on real hardware, and stock keyboard firmware with this
build. The UART log was silent on both UARTs, so nothing was read from it.

## M15: the menus

On branch `claude/m15-menus`, 2026-12-08 (`design.md` §6 M15).
**Checked on the host, and by the owner on the panel.**

- `src/port/menu.c` rewritten to the owner's `docs/menus.md`: the main
  page, Disks, Snapshots, Setup, Machine, About and the keys, navigated
  as pico-coco's (Tab and Shift+Tab, Shift+Up and Shift+Down,
  Backspace up a folder, Esc back).
- `src/core/keymap_picocalc.c`: F3 Disks, F4 Setup, F5 Machine, F8
  Snapshots, F9 the screenshot request (still logged as not in this
  firmware), F10 About; F6 and F7 bind nothing.
- `src/core/settings.c`: `orch90_filter`, on by default, as pico-coco's;
  core 0 sets the PCM's network from it each field.
- `src/port/dskio.c`: `dskio_new` and `dskio_next_name`, pico-coco's.
- `src/port/snapio.c`: eight slots, and each one's FAT date;
  `src/port/rtc.c` gives FatFs the DS3231's time (`get_fattime`,
  pico-coco's), `FF_FS_NORTC` 0.
- `src/port/handoff.h`: the board's identity in `g_boot`, for About.
- `tools/board-m15.sh`: each page dumped, a Multi-Pak staged and left,
  the CPU applied both ways, slot 8 saved and deleted.

**Checked on the host, 2026-12-07**, on the owner's Mac: all
thirty-nine tests pass, none skipped. `test_keymap` holds the new
function keys (F8 Snapshots, F9 the screenshot and its release after
Shift, F6 and F7 nothing); `test_settings` the new key; `test_disk` an
empty image parsed as a DSK of no tracks, the file New Disk makes. The
firmware builds under `-Werror` with the UART, without it, and as the
UART0 build.

**Checked by the owner, 2026-12-08**, on the owner's PicoCalc: the
release build (`81f6416-dirty`, without the UART) started from the
card's `bin/coco3.uf2` by UF2 Loader, the menus looked over on the
panel and approved.

**Not checked:** `tools/board-m15.sh` has not run, so no page dump is
in a log, and New Disk, the dates and Apply's power-on are checked only
as far as the owner's look went. The board scripts of M8 and
M11 to M14 drive the old menu and no longer reach their rows.

## M14: the sound and RS-232 paks

On branch `claude/m14-sound-rs232`, 2026-12-06 (`design.md` §6 M14).
**Checked on the host and on the owner's Plus 2 W at 300 MHz.**

- From pico-coco (its M18 and M19), renamed and otherwise whole, as the
  master tick is the same, each with its tests: `src/core/acia6551.c`
  (the 6551), `ay8912.c`, `sp0256.c`, `tms7000.c` and `ssc.c` (the
  Speech/Sound Cartridge), and pico-coco's `pcm.c`, which adds the
  Orchestra-90's side channel and the jacks' network. MAME's
  `sp0256.cpp` is fetched into `reference/mame` for `test_sp0256`'s
  oracle (`tools/mame/`), never copied into the tree.
- `src/core/cart.c`: three kinds after the Multi-Pak's, `CART_ORCH90`,
  `CART_SSC` and `CART_RS232`, one cartridge and one pak in the port.
  The Orchestra-90's DACs at $FF7A and $FF7B; the SSC at $FF7D and
  $FF7E, its two ROMs in the pool; the pak's 6551 at $FF68-$FF6B. An
  image whose SHA-1 is the Orchestra-90's or the pak's becomes that
  kind (`cart_images`, which holds Disk BASIC's too).
- `coco3.c`: the 6551's /IRQ on the CART line. CB1 sees its fall; the
  GIME's `il` keeps its level beside the Q clock's, so EI0 is latched as
  it falls and again by an IRQENR or FIRQENR write while it is low. The
  SSC's level is the multiplexer's cartridge input, and the SSC runs to
  the bus's time when the guest reads PB1 or writes the PIAs where it
  is heard. The Orchestra-90's DACs are mono beside the bus, or a pair.
- `src/core/snapshot.c`: version 3. Each Orchestra-90's DACs in the
  state section, then a section for the SSC (3,072 bytes, 2,608 used)
  and one for the pak (640, 575 used), each walked by one function
  that writes and reads it and held to what a running cartridge keeps.
  Version 2 files load; one naming a kind it did not know is refused.
- `src/core/settings.c`: `stereo`, on by default, as pico-coco's; the
  kinds' names in `cart` and `slot1`-`slot4`.
- The port: `roms.c` notes each cartridge image in `/coco/roms/` by
  SHA-1 at boot, hashed a piece at a time, and `carts.c` reads them into
  the pool when a slot is given its kind; without `rs232.rom` the pak is
  its 6551 alone. Setup steps through the three kinds, and stereo is its
  last row. `audio.c` pushes stereo pairs; core 0 drains in stereo once
  the Orchestra-90's ears part with the setting on. `serial.c` is the
  pak's line on UART0, GP0/GP1, in every build; the UART0 build's log
  moves to a PIO UART on GP2/GP3 (`piouart.c`, `log.c`, `main.c`).
  `snapio.c` powers on as a state's kinds.
- `tools/trace/trace-coco3.sh -cart orch90`; `tools/fetch-os9.sh` also
  fetches the 6809's 80-track disk; `tools/board-m14.sh`.

**Checked on the host, 2026-12-06**, on the owner's Mac: all
thirty-nine tests pass, seven of them new (`test_acia`, `test_ay8912`,
`test_sp0256`, `test_tms7000`, `test_ssc`, `test_rs232`,
`test_orchnet`), none skipped.

- `test_ssc`: the manual's program on Super Extended BASIC, 512 KB:
  sixteen allophones spoken and heard in 33 fields; unheard with the
  multiplexer on the DAC (the control); in a Multi-Pak beside Disk BASIC;
  a state taken mid-sentence runs on alike.
- `test_rs232`, on a ROM of its own: every character back, by FIRQ, on
  the PIA's path and the GIME's; the pak off the CTS slot raises
  nothing until $FF7F selects it; EI0 enabled while the line is low;
  snapshots and RESET. With the pak's ROM and Super Extended BASIC, its
  program's menu and terminal at 300 baud, a line each way.
- `test_os9`: NitrOS-9 3.3.0 Level 2 from the 6809's 80-track disk in a
  Multi-Pak, the pak in slot 1 and the controller in slot 4. `sc6551`
  and `t2_sc6551`, merged and loaded: ECHO's line reaches the host, and
  LIST /T2 shows the host's line, sent at 9600 baud; with the pak in
  slot 2 (the control) it hears nothing. Level 2 takes the line through
  the GIME's EI0. Its attach failed with error 207 until the pipe device
  was attached first: a property of 3.3.0's kernel, read off its DAT
  image and block map at each call (`design.md` §7).
- `test_cart`: the Orchestra-90 by its SHA-1, autostarted by BASIC; its
  overture moved the left DAC in 96 of 300 fields and was heard in 270.
- `test_audio`: nine stereo runs against the model; the ears swapped
  (the control) differ by 26,598. `test_orchnet`: the jacks' network.
  `test_audio_port`: stereo pairs each in their own ear, mono in both.
- `test_snapshot`: a version 3 save with the two new sections cut out
  loads as version 2, and the media are found past the sections.
- The trace diff with the Orchestra-90 against XRoar 1.13 parts at
  instruction 48,369, where BASIC enables CB1, as M13's pak did; both
  then start the cartridge, this core at trace line 179,485 and XRoar at
  197,692, and the screen shows ORCHESTRA-90/CC at 600 fields.
- Planted, one at a time, each caught:
  - in `test_rs232`, the GIME's path alone: EI0 not latched as the line
    falls; `cart_q` dropping the 6551's level from `il` (missed at
    first, until `test_enable_low` was added);
  - in `test_os9`, the line kept from the GIME's EI0 failed it, kept
    from CB1 it passed, both failed. At a character a field all three
    passed, the clock's poll of the IRQ table serving the 6551, so the
    host now sends at the line's rate;
  - in `test_audio_port`, the stereo pair's ears swapped.
- The UART0, UART1 and release firmware build under `-Werror`: 360,816,
  360,796 and 358,728 bytes of `.bss`, from M13's 329 KB: the SSC, the
  stereo buffers, the snapshot sections' two buffers and the serial
  rings.

**Checked on the board, 2026-12-06**, on the owner's Plus 2 W (UART0,
the log on PIO), 512 KB and the MC6809E, by `tools/board-m14.sh` (log
`out/m14/paks-20261206-202404.log`), the four images in `/coco/roms/`:

- The boot found all four by SHA-1 ("cart rom" for `orch90.rom`,
  `rs232.rom`, `pic-7040-510.bin` and `sp0256-al2.bin`) and came up on
  the settings' controller, Disk Extended Color BASIC 2.1.
- The RS-232 pak from Setup and Hard reset: EXEC &HC000 showed DELUXE
  RS-232 PROGRAM PAK, and the UART followed the 6551 to 300 baud, 8N1
  ("300 on the UART"). The run had no `RS232_PORT`, so no byte crossed
  the line from the Mac: the line itself is checked only on the host
  (`test_rs232`, `test_os9`).
- The Orchestra-90 with stereo on: ORCHESTRA-90/CC on the screen, and
  the owner heard its overture, which sounded right. Core 0 was at most
  47.0 % busy, in this step; 37.7 % in the others.
- The Speech/Sound Cartridge: the manual's program typed in and RUN,
  and the owner heard I CAN TALK.
- That state saved to snapshot slot 3 (54,980 bytes, 0.86 s); the
  controller alone and Hard reset; slot 3 loaded (0.23 s), powering on
  as the state's 512 KB MC6809E. Hard reset once more: the settings'
  controller, Disk BASIC.
- No late refills, PCM overflows, slips or lost keys. The audio queue
  ran dry for 6,400 to 9,500 samples at each power-on, the guest
  parked, as at M13's boot (7,466); nothing between them.

The pull request's review found four faults, each pico-coco's as well,
fixed after the board's run:

- Two or more Orchestra-90s in a Multi-Pak summed their differences
  past what `pcm.c`'s ears have room for, and four overflowed them.
  `cart_side` now holds the sum to one cartridge's span, as
  `cart_beside` holds the mono's. `test_audio`'s `test_many_orch`
  fails with the hold planted out: the side four times one's, and the
  ears wrapped to within 2 of each other.
- Core 0 set the UART's format when the guest changed it, beside core
  1's interrupt on the same UART, and the SDK waits 15 bit times of the
  old rate for each of the rate and the format: about 100 ms of core 0
  on leaving 300 baud. Core 0 now passes the format to core 1 in one
  word, and core 1 sets it with the UART's interrupt held off.
- 50 to 134.5 baud are beyond the UART's divider, which ran the line
  fast. Below its least rate, about 143 baud, the line is now off both
  ways, and the log says so.
- `test_cart` passed without `orch90.rom`, and `test_sp0256` without
  `sp0256-al2.bin`; both now skip, as their other parts do.

It also asked that each ear be clipped after its side, not the mono
before: with the bus at full scale and one DAC full, the other ear
falls to half. Not changed: `pcm.c`'s arithmetic is bounded at the full
scale, and the Orchestra-90's player leaves the bus quiet. The two
serial changes are checked by the builds, not yet on the board.

## M13: the cartridges

On branch `claude/m13-cartridges`, 2026-12-06 (`design.md` §6 M13).
**Checked on the host and on the owner's Plus 2 W at 300 MHz.**

- `src/core/cart.c`: pico-coco's port (CoCo §12.8) on the GIME's lines.
  Four slots, slot 0 alone without a Multi-Pak; kinds `CART_ROM`,
  `CART_RSDOS` and `CART_SMARTWATCH`, numbered as pico-coco's. $FF7F
  selects the CTS and SCS slots and reads back; RESET puts both at the
  front switch. The pool, `coco3_t.cart`, is 32 KB: an image in a power
  of two of room, at least a page, repeated through the window; any
  other size has the whole window, padded with $FF. The window shows
  the CTS slot's image with A14 inverted. A reload into the pool's last
  room gives the room back first; pico-coco kept the old length.
- `coco3.c`: a ROM pak's CART line on the Q clock. PIA1 CB1 gets an edge
  every cycle, armed again after a port B read, a CRB write, RESET or a
  change of CTS slot; the GIME's EI0 is held, latched again after a read
  of $FF92 or $FF93. `coco3_init` leaves the pool, so the port can read
  ROMs straight into it; `coco3_set_port` fits a port without touching
  the rest.
- `src/core/smartwatch.c`: pico-coco's DS1216, unchanged but for names.
- `src/core/snapshot.c`: version 2. The port's fields go in the state
  section's former reserved bytes: the Multi-Pak, its switch, CTS and
  SCS, slots 2 to 4's kinds, ROM flags and SHA-1s, and each SmartWatch's
  offset and count of sets. The media hold a path a slot. Each field is
  held to what a running port keeps (`port_plausible`), and another port
  is another machine. Version 1 files still load, and one that carries
  version 2's fields or a kind M12 did not have is refused.
- `src/core/settings.c`: pico-coco's `cart`, `slot1` to `slot4` and
  `mpi_switch`; `cart = rsdos` by default, so the controller is fitted
  where Disk BASIC is on the card, as before.
- `src/port/carts.c`: pico-coco's, with this machine's kinds. Core 1
  reads each slot's ROM straight into the pool, at boot and with the
  guest parked: images from `/coco/carts/`, and Disk BASIC from its
  file in `/coco/roms/`, checked again by SHA-1. Core 0's power-on fits
  the port and registers the ROMs where they lie. A slot that fails is
  emptied, and its reason goes to the menu's status row.
- `src/port/rtc.c`: pico-coco's, without the shell's clock. The DS3231
  on i2c0 is read at boot and once a minute, in the release and UART0
  builds; core 0 gives the time to each SmartWatch before a field.
- `menu.c`: Setup's last rows are the cartridge, slots 1 to 4 and the
  switch. Each steps through None, the disk controller, the SmartWatch,
  the Multi-Pak (the cartridge's row only) and the images in
  `/coco/carts/`. They take effect at a hard reset, which now reads the
  cartridges in. Alt+O parks the guest for that read (`PARK_POWER`), and
  US over the UART does the same. Snapshots carry each slot's name, and
  a state for another port powers on with its own.
- `tools/trace/trace-coco3.sh`: `-mpi SWITCH`, `-mpi-rsdos SLOT` and
  `-cart-rom FILE`, in both XRoar and this core.
  `tools/make-test-pak.py` writes a pak of this project's own;
  `tools/board-m13.sh` runs the board's check.

**Checked on the host, 2026-12-06**, on the owner's Mac: all
thirty-two tests pass, three of them new (`test_mpi`,
`test_smartwatch` and `test_cart`).

- `test_mpi`, with ROMs of its own: CTS and SCS each to their slot, the
  SmartWatch in slot 3 once $FF7F is $13, CART from the CTS slot alone
  on EI0 and CB1 (with a control that has autostart off), NMI and HALT
  from any slot, RESET to the switch, no $FF7F without a Multi-Pak, one
  controller, the pool's rooms and the 32 KB window's halves.
- `test_cart`, on the owner's ROMs: BASIC starts a pak of the test's own
  at field 54, and with the line off Q (the control) boots to OK
  instead. An 8 KB image repeats through the window, and taken out
  leaves BASIC to boot. A 32 KB image's second half runs at $8000. In a
  Multi-Pak, slot 1's pak starts only with the switch at slot 1. Disk
  BASIC boots from slot 4, and from slot 3, where DSKINI0 formats a disk
  with 68 granules free. A BASIC program then reads the SmartWatch in
  slot 4 through $FF7F, the time set to the second.
- `test_snapshot`: a Multi-Pak machine, with $FF7F moved and a
  SmartWatch set a year back, is the same machine after a load and 150
  fields on. Four kinds of other port are refused as another machine.
  Nine poisoned port fields are refused as not a state. Version 1 files
  with no cartridge and with the controller load and meet; version 1
  files with a Multi-Pak, a ROM pak or a SmartWatch are refused.
- `test_settings`: the new keys parsed, refused out of range, saved and
  read back.
- `test_disk`: its port test now has a 32 KB image's halves swapped,
  padding with $FF, and the refusal past 32 KB.
- The trace diff against XRoar 1.13: the boot agrees for 600 fields
  (2.18 to 2.19 million instructions) with a Multi-Pak:
  - its switch at slot 4 with the controller there;
  - at 3 with it there, on both CPUs;
  - at 1 with it in 4;
  - at 2 with nothing;
  - at 4 in 2 MB.

  Each shows the BASIC it should. With a ROM pak the traces part at
  instruction 48,369, where BASIC enables CB1, because XRoar toggles the
  line every 100 ms (its `cart.c`). Both then start the pak.
- Planted, one at a time, each caught:
  - test_mpi's eight, listed in its header;
  - in the snapshot: CTS not restored, a SmartWatch's set not saved,
    the switch not compared, two controllers allowed, version 1's one
    slot unchecked, version 1's slot path dropped, EI0 not put back, the
    slots' hashes not compared;
  - SCS read from the CTS slot (`test_cart`'s SmartWatch read).

  Version 1's check bit only once the test tried a ROM pak and a
  SmartWatch: the first poisons were refused earlier, for fields version
  1 cannot hold.
- The UART0, UART1 and release firmware build under `-Werror`: 329 KB
  of `.bss`, the pool's extra 16 KB included.

**Checked on the board, 2026-12-06**, on the owner's Plus 2 W (UART0,
its DS3231 on i2c0), 512 KB and the MC6809E, by `tools/board-m13.sh`
(log `out/m13/carts-20261206-180529.log`), the test pak on the card as
`/coco/carts/M13TEST.ROM`:

- The boot from the settings: "Disk controller; 8 KB of the pool used",
  the DS3231 read at 849,913,504 s from 2000 (23:05:04 UTC), and Disk
  Extended Color BASIC 2.1.
- From Setup, a Multi-Pak, the controller in slot 3, the SmartWatch in
  slot 4 and the switch at 3, then Hard reset: Disk BASIC from slot 3.
  `test_cart`'s BASIC program read the SmartWatch through slot 4 as
  " 0 33 7 23 1 6 12 C6", 23:07:33 on Sunday 6 December, about two and a
  half minutes after the boot's reading.
- The test pak in slot 1 and the switch at 1, the menu left without a
  reset, then US (Alt+O): the cartridges read in 42 ms with the guest
  parked, power off and on, and "M13 PAK RAN" on the screen.
- That state saved to snapshot slot 3 (51,268 bytes, 0.43 s); the
  cartridge set back to the controller alone and Hard reset, Disk
  BASIC; slot 3 loaded (0.24 s), which powered on with the state's
  Multi-Pak and read the pak in by its name: "M13 PAK RAN" again.
- Hard reset once more: the settings' controller, Disk BASIC.

The script's first runs failed on its own faults, not the firmware's:
the dump draws the cursor's row inverse, a space as `#`, which its
match now allows; and a logger left by a failed run held the port, so
it now stops its logger on any exit and refuses to go on without one.

The SmartWatch alone in the port read only $FF at first: the
cartridge's configuration kept only kinds with a ROM (found in the pull
request's review). Fixed, and checked the same evening by a script of
the moment like `board-m13.sh`'s first steps (log
`out/m13/sw-20261206-191457.log`): the SmartWatch chosen from Setup,
Hard reset, and the same program without its $FF7F lines read
" 0 26 16 0 2 7 12 C6", 00:16:26 on Monday 7 December, about two minutes
after the DS3231's reading at 849,917,672 s (00:14:32 UTC).

**Not checked:** core 0's load with a Multi-Pak or a pak; the 6309 and
2 MB on the board with the port (the host trace covers them). Real
paks from the card.
OS-9 Level One's `clock_bb`, which reads the SmartWatch from slot 4. And
under NitrOS-9 Level 2, `clock2_bnb` with the disk controller in the
same Multi-Pak, which cannot work (design.md §6 M13).

## M12: snapshots

On branch `claude/m12-snapshots`, 2026-12-06 (`design.md` §6 M12).
**Checked on the host and on the owner's Plus 2 W at 300 MHz.**

- `src/core/snapshot.c`: the format, "COCO3SNP" version 1. A 20-byte
  header (magic, version, lengths, CRC-32 of the payload); a 1024-byte
  state section; the media, four drives' paths and the cartridge's; a
  map of the 256 blocks; the blocks not all zero. The state is copied
  into a plain struct and walked by `st_walk`, which writes and reads,
  so a field cannot be written one way and read another; the bytes it
  does not fill are reserved and written zero.
- The check, before anything changes: the CRC and lengths; the section
  walked again and compared, which refuses a flag that is not 0 or 1 and
  a reserved byte that is not zero; every field the code divides,
  indexes, loops or waits by held to what a running machine keeps
  (`plausible`); the field's shape; the ROM and the cartridge by SHA-1;
  then the RAM and the CPU, which a caller may power on as. The load
  zeroes the blocks the file leaves out and reads the rest into the RAM.
- `coco3_restored` works out what is not saved: the page table, the
  interrupt lines, the cartridge's NMI and HALT (`rsdos_lines`), the
  track the controller had in hand asked for again (`wd_restored`), the
  drives' motor sound, the sound restarted at the restored tick; keys
  released and joysticks centred.
- `src/port/snapio.c`: four slots, `/coco/snaps3/SLOTn.SAV`, written
  through `.NEW` and a rename, a `.NEW` taken when the `.SAV` is missing
  or damaged; the keyboard polled during a long file (hardware-notes.md
  §6.1); the disks put back after the load, every changing drive emptied
  before any is filled. Refused while the controller has a command or a
  written track in hand. `menu.c`: the Snapshots page, the main page's
  second row and F4 (Setup is now F5's alone), with Save, Load and
  Delete, and Enter again to save over a slot or delete one.
- The board scripts' way to Setup moves a row down (`board-m8.sh`,
  `board-m9.sh`, `board-m11.sh`).

**Checked on the host, 2026-12-06**, on the owner's Mac: all
twenty-nine tests pass.

- `test_snapshot`, on a stand-in ROM that flips tasks, steps the DAC,
  changes speed, waits in CWAI and runs TFM, on five machines (512 KB
  6809; 2 MB 6809 with RS-DOS; 128 KB 6309; 2 MB 6309 with RS-DOS; 1 MB
  6309): a state saved at a field's end, part-way through fields, inside
  CWAI, inside TFM and at 1.79 MHz is the same machine straight after
  the load and 150 fields on, field for field (`snap_same`), sample for
  sample and frame for frame. The control, one cycle added, must differ
  150 fields on, and does. Refused, each by its own status: damage to
  the header, the CRC, the map, a reserved byte, a flag of 2, a path
  without its end, a cut file, 28 fields poisoned one at a time, a busy
  controller, another field shape, another ROM, RAM, CPU and cartridge;
  a state cut during the load is TORN. A held NMI and a held HALT come
  back.
- `test_snapshot_rom`, on the owner's ROMs: BASIC in 512 KB playing
  SOUND; BASIC in 2 MB on the HD6309 in WIDTH 80 poking block $C5,
  refused by a 512 KB machine as another RAM and loaded once it is
  powered on as the state; Disk BASIC reading a directory over and over,
  saved between commands with a track in hand. Each must still be
  running, with no BASIC error on the screen, 150 fields on. The first
  version's program stopped at ?FC (`SOUND I AND 63+100` is a tone of 0
  at I=4) and still passed; the error check, added after the board run
  showed it, fails on that program.
- Planted, one at a time, each caught: in `coco3_restored`, no new map,
  no `update_irq`, no `pcm_restart`; the load forgetting the timer's due
  tick, the picture's row, the extension's banks, the sound's level and
  the cartridge's lines; the walk dropping the HD6309's W and a kept
  point's flag; the save forgetting the IL1's due tick; every block
  taken as zero, blocks left out not zeroed, the map's count unchecked;
  `wd_restored` left out (caught by `test_snapshot_rom`); the tick-rate
  check, the CPU's comparison and `section_exact`. An explicit call to
  work out the CPU's attention, planted out, changed nothing: the
  cartridge's lines already do it, and it was removed.

**Checked on the board, 2026-12-06**, the owner's Plus 2 W through the
Debug Probe, the UART0 build at `96706a8` plus this branch's tree,
`tools/board-m12.sh`, log `out/m12/snaps-20261206-121323.log`
(gitignored).

| | File | Time |
|---|---|---|
| Save, 512 KB, MC6809E, BASIC | 67,268 bytes | 0.25 s |
| Save, 2 MB, HD6309, WIDTH 80 | 83,652 bytes | 0.35 s |
| Load, 512 KB into 512 KB | | 0.18 s |
| Load, 2 MB into 512 KB MC6809E, powered on as it | | 0.51 s |
| Load, 512 KB into 2 MB HD6309, powered on as it | | 0.23 s |

- The first save of a run, into a new folder, took 1.08 s.
- Slot 1 loaded twice in the run, once over its own machine and once
  over the 2 MB state, showed the same count at the same field, 25 s
  on each time (344 at field 3938 and 3936, 414-415 at 4356-4359).
- The 2 MB state loaded into a machine that had been 512 KB went on
  counting, block $C5 read back as written.
- The empty slot 4 was refused. The audio queue's gaps came only at the
  three power-ons, as in M11's logs; none after a load.
- The first run's programs stopped at errors, BASIC's ?FC and a line's
  first character lost while BASIC took in the one before (the script
  now waits after each line); its saves and loads worked, with the same
  times. It found pico-coco's states in the same folder on the same card:
  its slot 1 was written over, and the slots moved to `/coco/snaps3/`.

**Not checked:** a save and load on the board with the disk in use (the
host only); a save or load cut by a power cut, the `.NEW` recovery
(the host's stream only); what Setup shows after a load into another
machine, and what Save settings then writes.

## M11: 2 MB

On branch `claude/m11-2mb`, 2026-12-05 to 06 (`design.md` §6 M11).
**Checked on the host and on the owner's Plus 2 W at 300 MHz.**

- `src/core/coco3.c`: the RAM 128 KB, 512 KB, 1 MB or 2 MB, and past
  512 KB the memory extension as XRoar 1.13's coco3 has it (its DAT
  board): bits 6-7 of each bank register's write, its own copies of
  INIT0's MMUEN and MC3 and of INIT1's task, and bits 0-1 of $FF9B for
  the picture's 512 KB. Its two bits are zero with the MMU off and in the
  constant page; RESET leaves it, power-on clears it; it is never read
  back. The GIME still decides ROM or RAM from its own six bits.
- Every 8 KB block is reached through `block[256]`, its place, built
  from the RAM's size (a block past it is its mirror) at init, at a
  reconfigure and in a copy. The page table and the picture read through
  it; the line capture finds a line's block once, not a byte at a time.
- The settings take `ram = 1024` and `2048`, and Setup steps through the
  four sizes. The 128 KB SRAM build is gone (`PICO_COCO3_RAM_K`, its CI
  step, the HD6309 in flash that it needed, and `board-m6.sh`'s
  `sram128`): 128 KB is a setting of the one build, in PSRAM.

**Checked on the host, 2026-12-05**, on the owner's Mac: all
twenty-seven tests pass.

- `test_gime` holds the extension, each rule beside a control: blocks
  $C1 and $01 apart in 2 MB, $C1 on $41 in 1 MB and on $01 in 512 KB;
  task two; the MMU off and the constant page in the first 512 KB; the
  GIME's six bits read back; the extension through a RESET, and cleared
  at power-on; $FF9B's 512 KB in `coco3_text_row` and in the frame,
  for a line in one block, one crossing into the next and one wrapping
  at the 512 KB's end; a copy's blocks in its own RAM. Planted, one at
  a time, each caught: MMUEN ignored, MC3 ignored, the task ignored, no
  new map on a write that moved only the extension, power-on keeping it,
  a copy keeping the original's blocks, $FF9B ignored (in the frame's
  fast path and its slow path), and the fast path taken across a block.
  Not caught: the 1 MB mask dropped from a bank register's bits, which
  the block table's mirror makes the same.
- The trace diff at 128, 512, 1024 and 2048 KB, BASIC's boot and the
  stand-in ROM, which now writes every block number at $4000 and reads
  each back, takes task two and the constant page with the top bits
  set, and writes $FF9B: every run agrees with XRoar for 600 fields, the
  HD6309's at 2 MB too. The 512 KB and 2 MB traces differ from each
  other in 720 lines; MC3 ignored by the extension, planted, diverged at
  the constant page's read.
- `test_os9`: NitrOS-9 3.3.0's Level 2 kernels, unchanged, find the RAM:
  MFREE 1952k (6809) and 1960k (6309) in 2 MB, 928k in 1 MB, 1536k and
  512k more than in 512 KB. In 2 MB, eight 56k SLEEPs take more than the
  first 512 KB has free, and the fourteen utilities loaded after them
  take 21 blocks above it, every CRC checking under IDENT. The top bit
  dropped from the map, planted, left NitrOS-9 928k in 2 MB.

**Checked on the board, 2026-12-05 to 06**, the owner's Plus 2 W
through the Debug Probe, the UART0 build at `eb99df0` plus this
branch's tree, logs in `out/m11/` and `out/m9/` (gitignored).
`tools/board-m11.sh` sets 2 MB from Setup and runs M9's workloads, the
SLEEPs at 56k; `board-m9.sh` is the 512 KB control.

- In 2 MB both CPUs boot NitrOS-9 from the card. MFREE: 1952k (6809),
  1960k (6309); 1424k and 1432k with the SLEEPs and utilities in, free
  from block $4D up, so the work reached 616 KB. IDENT checks Asm's and
  Backup's CRCs there each time (`os9-2mb-20261205-234735.log`).
- The first build fetched the picture a byte at a time through the
  table: at the shell core 0 was 26.0 % busy in 512 KB and in 2 MB
  alike, against M10's 22 %. So the cost was the build, not the size;
  finding the block once a line removed it. Then, in one sitting:

  | Shell+, core 0 busy | MC6809E | HD6309 |
  |---|---|---|
  | M10's build, 512 KB (`control-m10-os9-20261205-233234.log`) | 22.0 % | 22.1 % |
  | This build, 512 KB (`os9-20261205-231722.log`) | 20.7 % | 21.0 % |
  | This build, 2 MB | 20.7-22.8 % | 21.0-22.6 % |

  DISASM to the window peaked at 39.8-41.0 % (6809) and 50.3-52.6 %
  (6309) in the three; DCHECK at 36.8-40.7 %, with rt at 0.961-0.986.
  The 2 MB memory workload peaks at 40.5-40.7 %, against 31-33 % in
  512 KB, and the HD6309's rt fell to 0.908 there, but its SLEEPs take
  56k each, so it is not the same work.
- In 1 MB NitrOS-9 works, as the owner checked by hand on the same
  board, 2026-12-06: MFREE 928k, as on the host. No log was kept.

**Not checked:** a program other than NitrOS-9 that uses more than 512
KB, or the picture shown from above 512 KB, on the board (both on the
host only); core 0's load in 1 MB, not logged; the extension's behaviour on any real board,
whose designs differ (`design.md` §7); the sound's underruns against
M10's, not counted.

## M10: the disks in PSRAM

On branch `claude/m10-disk-cache`, 2026-12-05 (`design.md` §6 M10),
from M9's branch while M9's pull request was open. **Checked on the host
and on the owner's Plus 2 W at 300 MHz.**

- `src/core/dskimg.c`: a disk image held whole in memory, the file's
  bytes as on the card. A track is built from it, and a written track
  taken back into it, by the rules `dskio.c` followed on the card: a
  write past the end grows it with zeros between, and the second side
  of a one-sided image makes it two-sided. What a write changed is kept
  a side of a track at a time, and the header apart, until it is put
  back.
- `src/port/dskio.c`: each image read whole into a slot of the PSRAM
  when it goes in, the slots after the room M11's 2 MB will take
  (`0x200000`, four of 724 KB), reached only through the uncached alias
  (`BOARD_PSRAM_NOCACHE`). Core 0 serves the controller's request itself,
  between fields, from the slot; the card is no longer read for a track.
  Core 1 puts the changes back on the card once the drives have been
  quiet for 0.5 s, four sides of a track a turn of its loop, all of them
  when the menu opens or the disk comes out. A spinlock that leaves
  interrupts on covers what both cores touch: core 0 taking a written
  track into an image, and core 1 copying a piece of one out. A piece is
  cleaned before it goes, so a write meanwhile marks it again. Without the
  PSRAM no disk goes in ("NO PSRAM"), in the 128 KB build as in the 512.
- The core 1 handoff for tracks (`g_disk`) is gone. The heartbeat's disk
  line now counts the tracks core 0 served and the wall time they took,
  and the pieces put back, still to go and failed.

**Checked on the host, 2026-12-05**, on the owner's Mac: all
twenty-seven tests pass. `test_dskimg` reads and writes tracks, grows an
image past its end, keeps a track with ten of eighteen sectors, loses
one with none, makes a DSK and an OS-9 image two-sided, and puts every
change back into a model of the card's file, written from the file's
end as `dskio.c` writes it, which must then equal the image byte for
byte. The slot is filled with junk first, as a slot holds what the last
image left. Planted, one at a time, each caught: no zeros between the
old end and a write past it; a one-sided image widened from the first
track rather than the last; the second side's zeros cut to half; the
header never put back; and a piece marked twice counted twice.

**Checked on the board, 2026-12-05**, the owner's Plus 2 W through the
Debug Probe, the UART0 build at `b535125` plus this branch's tree.
Logs in `out/m9/` and `out/m7/` (gitignored).

- `tools/board-m9.sh`, M9's workloads, first with core 1 serving from
  the PSRAM (`os9-20261205-201848.log`): a track took at most 1.1 ms to
  serve, but core 0 waited 8.5 ms a track on average, for core 1 to
  finish a present, a keyboard poll or a piece put back. DCHECK ran at
  rt 0.943-0.968. So core 0 now serves its own tracks.
- Then with core 0 serving (`os9-20261205-203622.log`, the record):
  each of 398 requests served in 0.4-1.6 ms (37 us for track 64, past
  the image's end, built unformatted). A disk read into the PSRAM in 150 ms
  (M7TEST.DSK, 161,280 bytes) and 334 ms (the 6809's boot disk, 368,640
  bytes), about 1.1 MB/s. NitrOS-9 writes to its boot disk (track
  0, side 1 of track 38 and track 39, 45 tracks written in all), and
  each change went back in 21-26 ms a piece, 0.5 s after the drive went
  quiet. No track failed and no write was lost.

  | Workload | MC6809E | HD6309 | M9 |
  |---|---|---|---|
  | Shell+ idle, core 0 busy | 22.0 % | 22.2 % | 22.2-25.7 % |
  | DISASM to the window | 22.2-40.5 % | 22.4-50.7 % | 38.2-51.0 % |
  | SLEEPs and loads | 22.0-33.4 % | 22.2-32.3 % | 23.3-33.8 % |
  | DCHECK `/d0` | 25.7-38.4 % | 26.1-41.9 % | 35.0-49.8 % |
  | DCHECK, the lowest rt | 0.986 | 0.979 | 0.76 |

  M9's busy figures under DCHECK counted the wait for the card as core
  0's work; these do not, as there is no wait.
- **The sound still underruns under DCHECK**, 869-3,867 samples in most
  of its heartbeats. Each gap is reported "in the field": the guest's own
  fields running 14-28 ms of wall, three or four in a row, where 16.7 ms
  is the budget. M9's log shows the same gaps before any track was
  served. So it is core 0's speed at 1.79 MHz while NitrOS-9 works, and
  not the disk; not looked into.
- `tools/board-m7.sh` (`20261205-205206.log`): DSKINI of M7TEST.DSK, two
  programs SAVEd, then the board reset over SWD. DIR then listed both
  programs, read back from the card, so the changes reached it before
  the reset. The 35 sides of DSKINI's tracks went back a piece at a time
  as it formatted. The RUN typed after each LOAD lost its first keys, as
  in M7: keys typed while LOAD reads are lost, as on a real CoCo.

**Not checked:** a power cut with changes still to go back (they are
lost, by design, up to 0.5 s after the drive goes quiet and as long as
the put-back takes); the card taken out mid-session (the put-back is
tried again every 5 s); an image made two-sided on the board; the
HD6309 writing a disk other than by DCHECK; the 128 KB control build on
the board; disks in drives 1-3 on the board.

## M9: NitrOS-9 Level 2

On branch `claude/m9-nitros9`, 2026-12-05 (`design.md` §6 M9).
**Checked on the host and on the owner's Plus 2 W at 300 MHz, and used
there by the owner.** NitrOS-9 needed no change to the machine: what
M9 adds is the means to check it.

- `test/host/test_os9.c`: NitrOS-9 3.3.0's Level 2 boot disks for the
  CoCo 3, the 6809's and the 6309's (found by SHA-1, as the ROMs are;
  `tools/fetch-os9.sh` fetches them), booted by DOS from Disk BASIC, each
  on its CPU in 512 and 128 KB, and the 6309's on the MC6809E as the
  control that must not reach its shell. Then MFREE, the clock a minute of
  fields after the date is set, FORMAT and COPY to a disk in drive 1, and
  eight SLEEPs and fourteen utilities loaded, enough to take blocks above
  128 KB, each module's CRC then checked there with IDENT.
- `coco3_text_rows` and `coco3_text_row` (`coco3.c`): the screen's text
  read from the GIME's registers and RAM, in the VDG's 32 columns or a
  GIME window's 40 or 80, held to the frame's reading at every boot of
  `test_os9`. The board's screen dump (FS over the UART) uses it, six rows
  a field so as not to overrun the log's ring.
- `src/port/core0.c`: the heartbeat's busy time now starts again after a
  park. Until now the menu's or pause's time was counted as core 0's work
  for the window it ended in, which read 112-182 % in M8's logs and in
  this milestone's first run; nothing in M8's record quoted such a figure.
- `tools/uart-log.sh` appends to the log it has emptied, so that a
  script's own marks land between the board's lines rather than under
  them (`board-m9.sh`'s first two runs lost theirs that way).
- `tools/board-m9.sh`: each disk put in drive 0 from the Disks page, DOS,
  the date, then the workloads below, on the MC6809E and then the HD6309.

**Checked on the host, 2026-12-05**, on the owner's Mac with the ROMs and
the disks: all twenty-six tests pass; `test_os9` takes about 12 s. Both
CPUs boot in both sizes; MFREE reads 416k (6809) and 424k (6309) in 512
KB, 32k and 40k in 128 KB; after 3,600 fields `date -t` is within two
seconds of the time set; the disk FORMATted in drive 1 is 40 tracks, two
sides, and reads back what was copied to it; loading drops MFREE by at
least 96k and leaves at least sixteen blocks above 128 KB holding
something, and IDENT finds every module's CRC good there. In 128 KB the
6809's startup does not ask the time (`design.md` §7). Planted, one at a
time, each caught:
the MMU ignoring the task register (no boot); `coco3_text_row` reading a
GIME window without its attribute bytes (`text_rows_agree`, all four
boots); VBORD dropped one field in thirty (the clock, both CPUs); RAM
blocks $10-$1F aliased onto $00-$0F in the fast map (MFREE, the clock and
the SLEEPs, in 512 KB).

**Checked on the board, 2026-12-05**, the owner's Plus 2 W through the
Debug Probe, the UART0 build at `d43cfdf` plus this branch's tree, 512 KB
in PSRAM, the guest at 1.79 MHz once NitrOS-9 is up. Logs in `out/m9/`
(gitignored): `os9-20261205-185252.log` (the first run: keys typed while
the controller held HALT were lost, as on a real CoCo, so the memory
workload's commands came out garbled) and `os9-20261205-190335.log` (the
record: each command typed with the drive idle, every one taken).

- Both disks were chosen from the Disks page over the UART and booted by
  DOS; each took the date at SETIME and reached Shell+. DISASM of the
  kernel scrolled the 80-column window; eight SLEEPs and six utilities
  loaded; MFREE then read 272k (MC6809E) and 280k (HD6309); DCHECK of
  `/d0` ran until the 30 s were up, at "Building allocation map work
  file". No track failed and no sector was lost; 341 tracks were read
  from the card in 15-29 ms each (median 26 ms), and the longest the
  controller saw since boot was 56 ms.
- Core 0 busy, as a share of wall, each heartbeat's five seconds:

  | Workload | MC6809E | HD6309 |
  |---|---|---|
  | Disk BASIC at OK, 0.89 MHz | 24.9-25.0 % | 24.9-25.0 % |
  | NitrOS-9's boot | 33.2-47.6 % | 34.7-48.4 % |
  | Shell+ idle | 22.2-25.7 % | 22.4-25.7 % |
  | DISASM to the window | 38.2-40.9 % | 39.7-51.0 % |
  | SLEEPs and loads | 23.3-33.8 % | 23.7-33.1 % |
  | DCHECK `/d0` | 36.7-46.9 % | 35.0-49.8 % |

  The highest, 51.0 %, is under the 60 % goal. The HD6309's DISASM runs
  fewer instructions than the MC6809E's in each five seconds at more host
  cycles each (437-564 against 335-347); not looked into.
- **The guest falls behind the wall while tracks are served.** Each
  heartbeat with card waits ran at rt 0.87-0.99 for a few tracks, and
  DCHECK, alternating between tracks 0 and 3, at 0.76-0.92, with up to
  968 ms of each five seconds spent waiting (21 tracks). NitrOS-9's
  clock, which counts fields, loses that time. The sound queue underran
  in most of those heartbeats, up to 6,437 samples of five seconds, and
  in five without a wait, up to 1,709, each just after one with waits or
  at rt 0.99 itself (beside M8's underrun at power-on); not looked into. M7's design stops the guest while core 1
  serves a track; a cache of more than the current track would spare
  DCHECK most of its waits. Left for later.

**Used by the owner, 2026-12-05**, on the Plus 2 W with the panel and
keyboard: both disks booted and worked as expected. A disk from the
owner's CoCo SDC collection (a NitrOS-9 game) failed at boot: its OS9Boot
uses the CoCo SDC's drivers, which fail on the FD-502's controller as on
a real CoCo 3. The owner decided not to emulate the CoCo SDC for now, and
to run NitrOS-9 software from floppy builds.

**Not checked:** XRoar as an oracle for NitrOS-9 (headless, with
`-type DOS`, it stalls on the boot track's first sector; not looked
into); IDENT's CRCs on the board (the host's test only); the 128 KB
control build and the HD6309's native-mode Level 2 features beyond the
boot and these utilities; a real CoCo 3 beside it; NitrOS-9 from a disk
in drive 1 or a hard disk; `uart-log.sh`'s append, changed after the
record's run.

## M8: sound, the menu and settings

On branch `claude/m8-sound-menu`, 2026-12-05 (`design.md` §6 M8).
**Built, checked on the host and on the owner's Plus 2 W at 300 MHz,
and used there by the owner.**

- `src/core/pcm.c`, `drivesnd.c`, `pwmshape.h` and `src/port/audio.c`
  from pico-coco, cut to mono: the bus's level box-filtered to 36,621 Hz,
  the DC blocker and the drives' sounds, a chained DMA ring from a queue
  of 1,024. Core 0 pushes each field's samples and is paced on the
  queue; `PICO_COCO3_AUDIO=OFF` keeps the timer as the control. The
  drives' sounds play on while a track is served.
- `src/core/settings.c` (pico-coco's parser and rewrite, this machine's
  keys), `dirlist.c`, `src/port/settingsio.c`: `/coco/coco3.ini`, read at
  boot, written through `/coco/coco3.new` and a rename. `dskio_boot`
  takes the settings' disks; `dskio_list` lists a folder.
- `src/port/menu.c`: the main page, Disks, Setup, About, Help and pause,
  in the GIME's font, 40 by 26; core 0 parks between fields for it
  (`g_park`) and applies what it changed (`g_ui`) after. Alt+O and Hard
  reset power on with the settings' RAM and CPU through
  `coco3_reconfigure`; F3 opens Disks. Over the UART, RS opens the menu,
  FS dumps its page, and ^P ^N ^B ^F are the arrows. `tools/board-m8.sh`.
- Core 1's stack is the whole 4 KB of SCRATCH_X
  (`PICO_CORE1_STACK_SIZE=0x1000`); the 128 KB control build keeps the
  HD6309 in flash (`PICO_COCO3_HD6309_FLASH`), as the sound left it
  10,236 bytes short of SRAM.

**Checked on the host, 2026-12-05**, on the owner's Mac with the ROMs:
all twenty-five tests pass. `test_audio` holds the PCM to a model of the
bus for scripts at 0.89 and 1.79 MHz, each beside a control a cycle
late that must fail; `test_audio_rom` holds Super Extended BASIC's SOUND
and PLAY to it; `test_drivesnd` hears DIR's 17 steps. `test_settings`,
`test_dirlist` and `test_machine`'s new part (512 KB as an MC6809E, then
128 KB as an HD6309 running LDW and STW, then back, the ROM never loaded
again). Planted, one at a time, each caught: the `cpu` key matching every
line (three checks); `coco3_reconfigure` not setting the CPU.

**Checked on the board, 2026-12-05**, the owner's Plus 2 W through the
Debug Probe, the UART0 build at `c6d43d6` plus this branch's tree, 512
KB in PSRAM, M7's card. Logs in `out/m8/` (gitignored):
`audio-20261205-152831.log`, `menu-20261205-154340.log`,
`menu-20261205-154907.log` and `menu-20261205-155311.log`.

- Sound: 36,621-36,624 Hz consumed against 36,621 nominal, the queue at
  900-1,024, no late refills, and no underrun once BASIC is at OK. Core
  0 busy at the prompt 24.8 % of wall (M7: 23.3 %, timer-paced).
- At boot, and after every power-on, the first second of fields takes
  14-19 ms of wall each (core 0 72 % busy), and the queue underruns,
  6,058 samples at boot and 7,338 after each power-on, while Super
  Extended BASIC starts cold. It is silence. M7's timer-paced boot was
  slow there as well (rt 0.976); the cause is not yet looked into.
- The menu, driven over the UART: every page drew, and its dump matched
  what was asked. Save settings wrote `/coco/coco3.ini`, 37 bytes, its
  `boot_disk` line kept. Disks listed `/coco/disks/` with M7TEST.DSK in
  drive 0. Setup's CPU to HD6309 and Hard reset powered on as an HD6309,
  BASIC at OK at field 29 and `PRINT 2+2` giving 4; and back to the
  MC6809E. F3 opened Disks and Esc went straight back to the guest.
  Opening and closing the menu underran nothing (core 0 feeds the queue
  silence while parked); a power-on's RAM clear, 28 ms of wall,
  underran about 1,130 samples, before the slow first second.
- `SOUND200,60` made 10,497 changes of the bus in its five seconds
  (`menu-20261205-155311.log`).
- Core 1's stack reached **2,440 bytes** in the menu, past the SDK's
  2,048: the first run showed 2,048 of 2,048, the paint all gone. With
  4 KB the same run peaks at 2,440 of 4,096. Core 0 at 1,452 of 2,048.

**Used by the owner, 2026-12-05**, on the Plus 2 W with the panel and
keyboard, the branch's firmware: CoCo 3 demonstration programs ran
"quite well", with disks changed from the menu between them; games ran;
and OS-9 Level 2 booted and ran. No log was taken, and which CPU and
which OS-9 build were not recorded, so this is a first sight of M9's
work, not its record: M9 still measures core 0's load under OS-9
against the 60 % goal, on both CPUs.

**Not checked:** each of pause and its backlight, Alt+O and the
backlight and volume settings on its own (the owner's use went through
the menu, not item by item); the sound held to a real CoCo 3's; the 128
KB control build and `PICO_COCO3_AUDIO=OFF` on the board; a card
without `coco3.ini`; the Plus 2.

## M7: the cartridge port and the disk

On branch `claude/m7-disk`, 2026-12-05 (`design.md` §6 M7).
**Built, checked on the host and on the owner's Plus 2 W at 300 MHz.**

- `src/core/cart.c`/`.h`: pico-coco's port cut to one slot, empty or the
  RS-DOS controller, its ROM read fast from a 16 KB pool through the
  page table; CTS and SCS as the GIME decodes them, SCS's $FF40-$FF4F
  only with MC2. `rsdos.c`, `wd1793.c`, `mfmdisk.c`, `jvc.c` from
  pico-coco, renamed, without the drives' sounds. `coco3.c` stops its
  slices at the controller's events and resets the port with RESET.
- `test_disk`: pico-coco's mfm, jvc and wd1793 parts unchanged; a port
  part (the window by MC1 and MC0, mirroring and $FF fill, SCS by MC2,
  RESET); Disk BASIC on the CoCo 3 in 128 KB, 512 KB and on the HD6309,
  then DSKINI, SAVE, LOAD, LIST, RUN, KILL, the same at 1.79 MHz,
  BACKUP 0 TO 1, ?WP ERROR on a protected disk, a disk swapped, and the
  machine's copy. `guest3.c` types and serves disks between fields.
- `tools/trace/`: `-cart rsdos` in both halves of the trace diff.
- `src/port/dskio.c` from pico-coco, cut to serving, inserting and
  `/coco/coco3.ini`'s `boot_disk` keys; `roms.c` finds Disk BASIC 1.1 by
  SHA-1 beside the ROM; core 1 serves a track while core 0 waits between
  fields. `tools/board-m7.sh`.

**Checked on the host, 2026-12-05**, on the owner's Mac with the ROMs:
all eighteen tests pass. The trace with the RS-DOS cartridge and no disk
agrees with XRoar 1.13's coco3 for 600 fields in 512 KB, 128 KB and on
the HD6309 (2,184,275 instructions each); without it, 2,193,658 as
before. DSKINI0 takes 39.8 s of guest time, 71 tracks read, 35 written,
and its track 0 is byte for byte the one `mfm_build_track` builds.
Planted, one at a time, each caught: SCS ignoring MC2; the run loop not
stopping at the controller's events (DSKINI wrote nothing; the test
crashed, exit 139); RESET not reaching the port (caught only after a
RESET case was added: the latch's HALT held the CPU); the window
without the A14 inversion, since removed (`design.md` §6 M7).

**Checked on the board, 2026-12-05**, the owner's Plus 2 W through the
Debug Probe, the UART0 build at `e645a95` plus this branch's tree, 512 KB
in PSRAM. Logs in `out/m7/` (gitignored): `20261205-144918.log` and
`after-reset-run-20261205-145453.log`. On the card: Disk BASIC 1.1 in
`/coco/roms/`, `coco3.ini` with `boot_disk = M7TEST.DSK`, and that disk
empty, 0 bytes (the owner, 2026-12-05).

- DISK EXTENDED COLOR BASIC 2.1 boots to OK at field 29 (M6: 23, with no
  cartridge). Core 0 idle at the prompt 23.3 % of wall (M6: 22.8 %).
- DSKINI0 formats the empty disk on the card, 35 tracks written and read
  back; SAVE, NEW, LOAD, LIST and RUN give HELLO, 7, 14, 21; the same at
  1.79 MHz; DIR lists PROG and FAST. After a reset over SWD the image
  reads back as 35 tracks, DIR lists both, and LOAD and RUN give HELLO
  again. No track failed and no sector was lost.
- A track read takes 15-27 ms of wall on the card, a track put back and
  the next read 37-83 ms. Formatting, the waits came to 238-431 ms in
  each five seconds, and core 0 busy, those waits included, 31-39 %.
- Two faults found on the way, fixed: core 1 faulted in `panel_plan` at
  boot (a precise bus fault at `0x20082054`, read off core 1's stacked
  frame over SWD), because the frame the ROMs were read into was
  published part-filled with ROM bytes in its unfilled lines; it is now
  cleared once the ROMs are copied out (`handoff_boot_done`). And the
  FatFs objects in `roms.c` were made static before that was found, as
  hardware-notes.md §2.3 advises; core 1 now peaks at 804 of 2,048 bytes,
  where the firmware on the board before the first flash (likely M6's, not
  confirmed) last read 1,928.
- The screen dumps came back with corrupt runs in places, as in M6, and
  keys typed while LOAD reads are lost, as on a real CoCo; the RUN after
  the reset was typed again by hand.

**Not checked:** the HD6309, the 128 KB control build and BACKUP on the
board; ?WP ERROR on the board; core 0's load reading a disk at 1.79 MHz;
the card taken out mid-session; the Plus 2.

## M6: 512 KB in PSRAM

On branch `claude/m6-psram-1796487949`, 2026-12-05 (`design.md` §6).
**Built, checked on the host and on the owner's Plus 2 W at 300 MHz.**

- `src/port/main.c`: the guest's RAM is the PSRAM's first 512 KB once
  the boot's check has passed, or with `PICO_COCO3_RAM_K=128` the 128 KB
  SRAM buffer, the control; a 512 KB build without verified PSRAM logs
  why and does not start the guest. CI builds both.
- `tools/board-m6.sh`: core 0's load in the 512 KB build, the 128 KB
  control and the 512 KB build with the presenter off, in one sitting,
  over seven workloads.

**Checked, 2026-12-05, on the owner's Mac and Plus 2 W** at 82c2e96,
through a session on the Mac. Host: all seventeen tests pass with the
ROM; the real ROM's trace agrees with XRoar's for 600 fields in 512 KB,
128 KB and 512 KB on the HD6309 (2,193,658 instructions each). Board:
the PSRAM verifies (8 MB, 0 bad words, 34.6 ms), and BASIC boots to OK
at field 23 in each build, about 45 ms later after reset from PSRAM.
Core 0 busy and core 1 presenting, as shares of wall time; 299 presents
in each five seconds, none dropped, rt 0.999 to 1.001 throughout:

| Workload | 512 KB PSRAM | 128 KB SRAM | PSRAM, presenter off |
|---|---|---|---|
| Idle at the prompt, 0.89 MHz | 22.8 % / 8.2 % | 22.8 % / 8.2 % | 23.0 % |
| GOTO loop, 0.89 MHz | 28.2 % / 7.5 % | 28.2 % / 7.5 % | 28.3 % |
| GOTO loop, 1.79 MHz | 42.5 % / 7.5 % | 42.5 % / 7.5 % | 42.6 % |
| `WIDTH 80` scrolling, 1.79 MHz | 56.3 % / 31 % | 55.5 % / 31 % | 56.2 % |
| `HSCREEN 2`, random lines, 1.79 MHz | 55.2–55.9 % / 20 % | 49.0–49.5 % / 20 % | 55.7–56.1 % |
| Idle at the prompt, 1.79 MHz | 31.7 % / 9.1 % | 31.6 % / 9.1 % | 32.0 % |
| 32 banks walked through $FFA2, 1.79 MHz | 30.7 % / 7.6 % | 30.6 % / 7.6 % | 30.8 % |

PSRAM costs core 0 under a point except while BASIC draws on HSCREEN 2,
6 points; the presenter-off build is the same there, so the cost is core
0's own PSRAM reads and writes, not core 1. All under the 60 % goal.
The bank walk proves the MMU over 32 banks in PSRAM, but BASIC's own
work dominates it: it is no stress test.

The first run of the script typed the bank walk without spaces BASIC
needs (`IFBAND8`, `&H4000TO`) and got ?SN ERROR, and its capture ended
before the last workload; both fixed in the script, the figures above
from the corrected program. Screen dumps taken a second after a BREAK
came back with a few corrupt lines in every build, SRAM's too: the
capture's, not the firmware's.

**Not checked:** OS-9 Level 2, the working set that spreads over the
whole map (item 8); the HD6309 on the board in 512 KB; the panel during
HSCREEN 2, not looked at; the Plus 2.

## M5: Super Extended BASIC on the board

On branch `claude/m5-board-1796477618`, 2026-12-05 (`design.md` §6).
**Built, checked on the host and on the owner's Plus 2 W at 300 MHz.**

- `src/port/`: pico-coco's LCD, southbridge, keyboard, card (FatFs) and
  log ring; `roms.c` finds the ROM in `/coco/roms/` by SHA-1;
  `handoff.c` the pool of three frames; `core1.c` brings up the panel,
  loads the ROM (a page saying what it found when it finds none) and
  presents the rows that changed; `core0.c` runs the guest a field at a
  time on the timer and logs its load every five seconds.
- `src/core/panel.c`: tick pairs averaged to 320 (D11), the active area
  centred, dirty rows by a hash of the line, and a sub-pixel view for
  640-wide lines beside the average, stepped by Alt+V or GS over the
  UART; averaged is the default, by the owner's choice. The view and the filter are in SRAM with
  `video_render`.
- `src/core/keymatrix.c`, the PicoCalc's map and the layouts, from
  pico-coco with `test_keymap`: Ctrl as CTRL, F1 and F2 the CoCo 3's
  own; the joysticks into `coco3.c`; `sha1.c` with `test_sha1`.
- `test_panel`: averaging, centring, dirty rows, the border's hash,
  50 Hz, the sub-pixel views and their closed form against the stripes.
- `tools/board-m5.sh` (the load with the presenter on and off in one
  sitting), `tools/board-view.sh` (the views), `uart-type.sh` and
  `uart-screen.sh` from pico-coco.

**Checked, 2026-12-05, on the owner's Plus 2 W** at 300 MHz through a
session on the Mac, at de5b01e. Super Extended BASIC boots from the card
to OK in 23 fields (0.42 s) and runs in real time throughout. Core 0's
load, as a share of wall time:

| Workload | Core 0 |
|---|---:|
| Idle at the prompt, 0.89 MHz | 22.7 % |
| GOTO loop, 0.89 MHz | 28.3 % |
| GOTO loop, 1.79 MHz | 42.5 % |
| `WIDTH 80` scrolling a listing, 1.79 MHz | 56.7 % to 57.2 % |

Under the 60 % goal (a goal for headroom, not a limit; §2), with little room. The control
build (`PICO_COCO3_PRESENT=OFF`, core 1 taking frames without drawing
them) puts the presenter's cost to core 0 at 0.4 points at most. Core 1
scrolling 80 columns: 32 % of wall averaged; 48 % by sub-pixel, dropping
0 to 3 frames in 300 (75 % and a quarter dropped before the filter was
worked through and moved to SRAM). All seventeen host tests pass on the
Mac with the ROM; the real ROM's traces agree with XRoar's for 600
fields on the 6809 and 6309 (2,193,658 instructions). The owner looked
at the panel: the 640-wide screen centred and legible averaged. With
both orders on offer, the owner's close-ups showed the panel's stripes
run red, green, blue, the RGB filter crisp and the BGR one fringed; the
BGR view was then dropped.

Planted bugs, one at a time, each caught: the pair table's average, the
line hash ignoring the bytes, the CTRL key's column, a byte of the
ROM's digest, the border hashed by its row counter, a filter weight,
the BGR view's order, a weight of the closed form.

**Not checked:** why a prompt at rest still sends about 12 rows a field
(likely the cursor's blink); 512 KB in PSRAM (M6) with the presenter's
contention; the Plus 2; key replay timings swept on Super Extended BASIC.
The heartbeat's key count covers the PicoCalc's keyboard only, not the
UART's.

## M4: the GIME's picture

On branch `claude/m4-gime-video-1796439220`, 2026-12-05 (`design.md` §6).
**Built and checked on the host. Presenting it on the panel is M5's,
with the 1.79 MHz work on the board.**

- `src/core/coco3.c`: each line of a field caught from the end of the
  vertical sync into a caller's frame (`coco3_set_frame`) at XRoar's
  points: the border at the vertical-border point, the mode, palette,
  row counter, blink and bytes at HBORD; the video address and row
  counter as XRoar's, VOFF, VSC, the SAM's F, the X offset, HVEN.
- `src/core/video.c`: a line drawn over 640 ticks of the pixel clock,
  centred on its active area, for every mode of the GIME and of the CoCo
  1/2; `src/core/gime_font.c`, XRoar's character ROM verbatim.
- `test_video_oracle`: XRoar 1.13's GIME run by itself
  (`test/host/xroar_gime.c`) beside this core, 162 still scenes, every
  line of the third field compared tick for tick: graphics at every HRES
  and CRES by LPF, text at every HRES with and without attributes by LPR
  and VSC, blinking with the timer's flip set, the X offset, HVEN and
  VOFF, 50 Hz by LPF; the CoCo 1/2's text and semigraphics by GM and
  CSS, VSC, graphics by GM, CSS and the SAM's V. CI fails if it skips.
- `test_video`: the monitor's levels, a 512-wide line's border, the
  attributes, the frame's lines and active area by LPF and field rate, a
  copied machine keeping its own frame.
- `tools/coco3-shot.c`: a field as a PPM the way the panel will show it,
  320 wide, tick pairs averaged; four test cards of its own without a
  ROM, or BASIC's screen after typing.

**Checked, 2026-12-05, in a cloud container**: all fourteen host tests
pass, `test_boot` skipping for want of the ROM; `test_video_oracle`
agrees with XRoar in all 162 scenes; strict C11 builds of the new code.
Planted bugs, one at a time, each caught by the oracle: the GIME's
font row unshifted, the CoCo text border's colours swapped, the 16-byte
modes' second bytes kept, VSC 15's row mask, HVEN's stride, VSC ignored
in the GIME's modes, blink always on, blink inverted, the flip not
caught, RG2's second bit, the SAM's F a bit low; and by `test_video`:
the centring, a copy taking the original's frame, the attribute's
foreground. The four test cards, looked at: 320x225 in 16 colours,
80 columns with attributes, the CoCo 1/2's text and semigraphics, and
640x192 stripes averaged.

**Checked, 2026-12-05, on the owner's Mac** through a session there, at
7d331a6: all fourteen host tests pass, `test_boot`, both CPU oracles and
`test_video_oracle` (162 scenes) among them. `coco3-shot` on VCC+'s
clean image, looked at: the boot screen (32x16 text, the banner, OK and
the cursor, in a black border); `WIDTH 40` legible; `WIDTH 80` readable
but soft, as averaging pairs makes it; `HSCREEN 2` with `HCLS 1` and an
`HCIRCLE` drawn round. That run lost the first key after an ENTER while
BASIC took in a long line, a fault of the tool's typing, since fixed.
The picture sits 36 lines below the end of the sync and 28 above the
next field's, the GIME's own geometry; centring it on the panel is the
presenter's (M5).

**Not checked:** a register written in mid-line (not split, design.md
§6 M4); BASIC's `RGB` command changed no colour seen in `WIDTH 40`, not
yet compared with XRoar; the composite monitor; anything on the board. The firmware does
not yet give the core a frame, so it draws nothing.

## M3: the GIME's interrupts and timer

On branch `claude/m3-gime-irq-1796436715`, 2026-12-05 (`design.md` §6).
**Built and checked on the host, in a cloud container and on the owner's
Mac. No device step: the board's turn is M5.**

- `src/core/gime.c`: IRQENR and FIRQENR, the requests latched where
  enabled, $FF92 and $FF93 read and cleared, a source enabled while
  asserted latched at once, the snoop of PIA1 at $FF22. `src/core/coco3.c`:
  the GIME's IRQ and FIRQ beside the PIAs'; the timer at line rate and
  at 3.58 MHz; HBORD; XRoar's vertical count, which times FS and VBORD;
  EI1 from the keyboard's rows; the GIME's register accesses at the start
  of their cycle; the timer RESET leaves.
- `test_irq`: the timer's periods at line rate (5 and 6, the control that
  fixes the offset at two) and with TINS (forty periods of 100), $FF95
  alone taken at the next reload, a zero count stopping it; HBORD at 759,
  825 in a 640-wide mode and 759 again in the CoCo modes; VBORD's line in
  192, 225 and 199 lines, at 50 Hz and in the CoCo modes, and none for
  LPF's third choice; a write in mid-line keeping that line's points; a
  shorter border written late taking effect from the next line; $FF92's
  read and clear, disabled sources, TMR on a zero count; EI1 from a key
  in a driven column and not from one in another, as an edge, and
  latched when enabled with the key held; the CPU's FIRQ and IRQ from the
  timer, gated by FEN and IEN; the timer after RESET.
- `tools/trace/synth-rom.py`: eight settings of the interrupts, one every
  eight changes of speed, with handlers that acknowledge the GIME on IRQ
  and FIRQ.

**Checked, 2026-12-05, in a cloud container**: all twelve host tests
pass, `test_boot` skipping for want of the ROM; strict C11 builds of the
new code; the firmware's UART0 build is clean. `trace-coco3.sh -synth`
agrees with XRoar for 600 fields (2,428,974 instructions, each setting
taken three times), on the HD6309 and in 128 KB. Planted bugs, one at a
time: a timer offset of one, HBORD at 759 in the 640-wide modes, six
lines of sync, no latch on enabling, $FF92's read not clearing, no GIME
FIRQ (`test_irq`, the trace); RESET's timer from zero, the lines' points
taken by the mode now, the border's skipped lines not stepped
(`test_irq`); EI1 sampled a cycle late, the GIME's accesses at the end of
their cycle (the trace alone).

**Checked, 2026-12-05, on the owner's Mac** through a session there, at
07f954c: all twelve host tests pass, `test_boot` and both CPU oracles
among them. With VCC+'s clean image, the boot trace agrees with XRoar
for 600 fields, 2,193,658 instructions, in 512 KB, in 128 KB and on the
HD6309, as at M2: BASIC's boot enables none of the GIME's interrupts.
The screen at the end: the banner, OK and the cursor. The stand-in's
trace agrees for 600 fields there too.

**Not checked:** the GIME's picture (M4); the serial input, EI2, and the
cartridge's, EI0, which nothing drives yet; anything on the board.

## M2: 128 KB, the MMU and the ROM

On branch `claude/m2-gime-mmu-1796430799`, 2026-12-05 (`design.md` §6).
**Built and checked on the host, in a cloud container and on the owner's
Mac. No device step: the board's turn is M5.**

- `src/core/gime.c`: the GIME's registers and decode, from XRoar 1.13's
  `tcc1014.c`. `src/core/coco3.c`: the machine, its page table over the
  MMU, RAM the caller's (128 or 512 KB), the 32 KB ROM, the PIAs, PB1's
  feedback from pico-coco's sound model, and the run loop with the
  GIME's HS and FS on PIA0. `src/core/bus.c`, the slow path.
- `tools/trace/coco3-trace.c` and `trace-coco3.sh`, the trace diff
  against XRoar's coco3 and coco3h, and `trace-diff.py` from pico-coco,
  now reading the HD6309's lines too. `tools/trace/synth-rom.py`, a
  stand-in ROM of this project's own. `build-xroar.sh` names XRoar's
  embedded ROM array as its `rom.c` expects in an out-of-tree build, and
  skips the manual, which wants makeinfo.
- `test_gime`: the decode, the registers' writes and RESET, 128 KB's
  mirroring, the ROM at A & $7FFF, the constant page, a copy's own RAM.
  `test_machine`: the first FS fall at tick 1,147, fields of 263 lines
  and 314 with H50, 263 HS flags and one FS interrupt a field at either
  speed, twice the cycles at double speed, HS's level across every phase
  of the line, and FS after RESET. `test_boot`: the ROM to OK in 128 and
  512 KB and on the HD6309, a skip without the image.
  `test_trace_synth`: the stand-in's trace, where XRoar is built.

**Checked, 2026-12-05, in a cloud container** (as M1's; XRoar 1.13 built
headless from the GitHub mirror): all eleven host tests pass, `test_boot`
skipping for want of the ROM; `trace-coco3.sh -synth` agrees with XRoar
for 600 fields (2,924,833 instructions), and for 300 in 128 KB and on the
HD6309. The firmware's UART0 build is clean. Planted bugs, one at a time:
the constant page left to the ROM bits (`test_gime`, the trace); a field
of 262 lines (`test_machine`, the trace); FS at 221 ticks in text modes
(`test_machine`, the trace); HS low for 64 ticks (`test_machine`, the
trace); the double speed from the writing instruction's first cycle (the
trace alone).

**Checked, 2026-12-05, on the owner's Mac** through a session there, with
the owner's image (`roms/coco3.rom`, the 32 KB ROM after a two-byte
header, which `guest3.c` accepts; XRoar given VCC+'s clean copy): all ten
host tests pass, `test_boot` among them, and both CPU oracles. The boot
trace first diverged at instruction 49,033, `LDA $FF22`, where XRoar read
PB1 high; with PB1's feedback it agrees for 600 fields, 2,193,658
instructions, in 512 KB, in 128 KB and on the HD6309. The screen at the
end: the banner, OK and the cursor.

**Not checked:** typing through the trace (XRoar's -type breakpoints in
a ROM BASIC runs from RAM); the cartridge port; the GIME's interrupts,
timer and picture (M3, M4); anything on the board.

## M1: the HD6309

On branch `claude/project-thread-97532n`, 2026-12-04 (`design.md` §6).
**Built and checked on the host, and the bench checked on the board,
2026-12-04.**

- `src/core/hd6309.c` builds `mc6809.c` again with `COCO3_HD6309` set:
  `hd6309_run`, `hd6309_step` and `hd6309_reset` over the same
  `mc6809_t`, which gains W, V, MD, the hidden M and a TFM's registers as
  codes. The MC6809's object code is unchanged but for the struct's
  offsets: `arm-none-eabi-objdump -d` of `mc6809.c.o` before and after,
  15,707 lines each, differs only in field offsets; 44,044 bytes of text
  both.
- The 6309's cycle tables, emulation and native, printed from XRoar's
  HD6309 by `test/host/xroar_hd6309_cycles.c`, with SYNC and CWAI added
  by hand and the four indexed OIM-group entries corrected for that
  tool's postbyte (it places it where the immediate byte goes).
- `test_hd6309_oracle`: `test_mc6809_oracle.c` built with
  `ORACLE_HD6309` against XRoar 1.13's `hd6309.c`, every register, W, V,
  MD and M included, with MD drawn at random so each opcode runs in both
  modes. Besides the 6809's sections (HCF excepted, which the 6309 does
  not have), `test_tfm` breaks 17,325 TFMs with a line change between two
  bytes. XRoar's division-by-zero trap ends no instruction, so the test
  runs both on through the handler's first instruction; and XRoar's MULD
  sets N where it means Z, which the test corrects (`design.md` §7).
- `test_hd6309_behaviour`: a 1,000-byte TFM in slices of 1 to 3,500
  cycles, 3,006 cycles each way; one broken by IRQ, in both modes, its
  frame and stacked PC, and the copy whole after RTI; the trap, MD's IL
  and D0, BITMD; LDMD's effect on a NOP's cycles; RESET in a TFM. Each
  with a control.
- The bench runs both workloads on the HD6309 too: in emulation mode
  they count exactly as on the MC6809 (8,960,403 cycles; 2,118,076 and
  1,760,687 instructions), which holds the 6309's emulation-mode tables
  to the 6809's over those programs; in native mode basic runs 2,480,255
  instructions (17.1 % more in the same guest time) and the mix 2,075,033
  (17.9 %). The bench image reports them as `basic e`, `mix e`, `basic n`
  and `mix n`.

**Checked, 2026-12-04, in a cloud container** (Ubuntu 24.04, GCC 13.3,
CMake 3.28; Arm GNU 13.2.Rel1 and Pico SDK 2.3.1). XRoar's own server is
refused by the container's proxy, so `reference/xroar` was cloned from
the GitHub mirror `stahta01/xroar`, which holds the pinned commit
`af501b71` (`XROAR_UPSTREAM` in `build-xroar.sh` now names it):

- All seven host tests pass under `-Wall -Wextra -Werror`;
  `test_mc6809_oracle` unchanged at 5,826,262 comparisons in 1.1 s,
  `test_hd6309_oracle` 7,121,605 comparisons in 1.6 s.
- Planted bugs, one at a time, each caught by `test_hd6309_oracle`: the
  native extra cycle of `,R+` at 2; a TFM byte at 2 cycles (also caught by
  `test_hd6309_behaviour`); W not stacked in native mode (likewise);
  CMPR to CC leaving the comparison's flags; a TFM's first byte reading
  the lines now rather than before it; DIVD leaving $FE in M.
- The firmware, development, release and UART0 builds, clean. At tier 2
  the bench image's `.data`, which holds what is copied to SRAM, grows
  from 45,860 to 106,164 bytes: `hd6309_run` 33,128, its `page2` 11,706
  and `page3` 8,842, beside the 6809's 31,862, 4,960 and 3,260. DIVD and
  DIVQ are left in flash.

**Checked on the board, 2026-12-04**, on the owner's
PicoCalc with its Pimoroni Pico Plus 2 W (module id 7458DC82A89AAC12),
the bench image at `cf02815` run for 120 s with `tools/board-run.sh bench
120` from a Mac. Log in `out/board/` (gitignored):
`pico-coco3-bench-20261204-185625.log`. The
banner as M0's: 300 MHz, ~1,200 mV, SRAM tier 2. The image is 138,888
bytes of text, no data and 70,332 of bss by `arm-none-eabi-size`.

- 28 passes, the last cut short by the capture: all 164 result lines
  `= host`, no warning. The counts on every pass are the host's above.
  Times vary by 1 µs between passes (up to 10 µs on the first). The die
  read 20-21 °C.

| Run | µs | Host cycles per instruction | Core 0 at 0.8949 MHz |
|---|---|---|---|
| basic (MC6809) | 643,879 | 91.2 | 6.4 % |
| mix (MC6809) | 710,138 | 121.0 | 7.1 % |
| basic e | 662,365 | 93.8 | 6.6 % |
| mix e | 718,237 | 122.4 | 7.2 % |
| basic n | 775,875 | 93.8 | 7.7 % |
| mix n | 846,863 | 122.4 | 8.5 % |

- The 6309 in emulation mode runs the same instructions as the 6809 2.9 %
  slower on basic and 1.1 % on the mix. In native mode the cost per
  instruction is emulation mode's; it takes longer only because native
  mode fits about 17 % more instructions into the same guest time. At
  1.79 MHz the worst, mix n, would be about 17 % of core 0.
- The MC6809's runs are 1.0 % slower on basic than M0's (637,227 µs,
  90.3 host cycles per instruction) and 0.06 % on the mix, though its
  instructions are unchanged but for the struct's offsets. A layout
  effect in SRAM or flash is the likeliest cause; not chased.
- The image printed no PSRAM line of its own: the bench does not check
  it, and the one line before the banner is the previous image's.

**Not checked:** the cycle tables row by row against the datasheet;
MAME's 6309 as a second opinion; the 6809's 1 % on basic against M0.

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
