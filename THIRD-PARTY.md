# Third-party material

Everything in this repository is this project's own work under the GPL-3.0 in
[`LICENSE`](LICENSE), with the exceptions below. Much of it is copied from
pico-coco, pico-atom and pico-oric, by the same author under the same
licence (pico-coco D9, confirmed here in `docs/design.md` §5); a copied file
that carries third-party material brings its entry here with it.

## The CoCo 3's ROM

Not in the tree, and not in the firmware (`docs/design.md` §5, D10).
`tools/trace/synth-rom.py` makes a stand-in of this project's own for the
trace diff; it holds nothing of Tandy's.

## Pico SDK import script — Raspberry Pi

`cmake/pico_sdk_import.cmake` is the Raspberry Pi Pico SDK's own
`external/pico_sdk_import.cmake`, copied as the SDK's instructions direct,
under the SDK's BSD-3-Clause licence. Copied from pico-coco.

## The PSRAM's timing arithmetic — Raspberry Pi

`psram_timing_set` in `src/port/board.c` computes the PSRAM's QMI divider,
RX delay, longest select and shortest deselect from `clk_sys` by the same
arithmetic as `psram_configure_params` in the Pico SDK's
`src/rp2_common/hardware_psram/psram.c` (SDK 2.3.1), Copyright (c) 2026
Raspberry Pi (Trading) Ltd., under the BSD-3-Clause licence below. The
function writes only those fields, and is this project's.

## The GIME's character ROM — XRoar

`src/core/gime_font.c` holds the GIME's internal 128-glyph character
generator, 12 rows a glyph, which its text modes and its CoCo 1/2 text
draw from (`docs/design.md` §6 M4). The table is taken **verbatim** from
XRoar's `src/tcc1014/font-gime.c` and is byte-identical to it (checked
against the pinned checkout, 2026-12-05, and by `test_video_oracle` on
every run); only the comment header differs. It is also, dot for dot, the
ROM Sean Riddle read off photographs of a 1987 GIME's die (`docs/design.md`
§7), which was compared and not copied. Taken as pico-coco took the
MC6847's and the MC6847T1's, as its owner chose there (2026-11-17), and
confirmed by the owner here (2026-12-05). XRoar is Ciaran Anscomb's, Copyright
2003-2026, under the GPL-3.0-or-later.

## The composite monitor's colours — XRoar

`src/core/composite.c` (`docs/design.md` §6 M18). Its artefact colours,
`art2` and `art5`, are the tables of XRoar's 2-bit and 5-bit cross-colour
renderers, `cmp_lut_2bit` and `cmp_lut_5bit` in `src/vo_render.c`, taken as
pico-coco has them and written as RGB565. Its 64 colours are worked out by
`tools/composite-palette.py` from the voltages XRoar's `src/coco3.c` records
as measured at a CoCo 3's composite port, by that file's model of the hues. Only the data was taken; the code that
uses it is this project's, held to XRoar's by `test_composite_oracle`,
whose driver, `test/host/xroar_render.c`, repeats those voltages. XRoar is
Ciaran Anscomb's, under the GPL-3.0-or-later, as this project is.

## PicoCalc LCD initialisation values — ClockworkPi

`src/port/lcd.c`, copied from pico-coco (M5, `docs/design.md` §6), which had
it from pico-oric, pico-jupiter-ace and pico-atom, sends the panel's gamma, power, VCOM,
frame-rate, inversion, display-function and manufacturer commands with the
parameter bytes used by ClockworkPi's own driver,
`Code/picocalc_helloworld/lcdspi/lcdspi.c` in
<https://github.com/clockworkpi/PicoCalc> at commit
`f91519806d4b2e0a62c4638a9f695cd5162c5479`. Only the register values were
taken — the driver around them is the family's own — and hardware-notes.md
§4.4 directs using them because generic controller defaults may not suit
this glass. The pixel format (`0x55`) and entry mode (`0x06`) differ from that
driver's 18-bit setup and come from hardware-notes.md §4.4 instead.

GitHub detects no licence file in that repository at that revision. The
southbridge reply layout in `src/port/southbridge.c` was likewise checked
against the same repository's keyboard firmware, but no code was taken from it.

## FatFs — ChaN

The firmware links FatFs R0.15 (with patch 1) for the SD card, as its
siblings do; the card files were copied from pico-coco's `src/port/` in M5. It is
**not in the tree**: CMake copies `ff.c`, `ff.h`, `ffunicode.c` and
`diskio.h` out of the Pico SDK's `lib/tinyusb/lib/fatfs/source/` into the
build directory at configure time. The one FatFs file in the repository is
`src/port/fatfs/ffconf.h`, which started as the SDK's copy and records in its
header which values were changed.

> FatFs — Generic FAT Filesystem Module
> Copyright (C) 2022, ChaN, all right reserved.
> <http://elm-chan.org/fsw/ff/>

FatFs's licence, from the header of `ff.c`, is reproduced in full:

```
Copyright (C) 2022, ChaN, all right reserved.

FatFs module is an open source software. Redistribution and use of FatFs in
source and binary forms, with or without modification, are permitted provided
that the following condition is met:

1. Redistributions of source code must retain the above copyright notice,
   this condition and the following disclaimer.

This software is provided by the copyright holder and contributors "AS IS"
and any warranties related to this software are DISCLAIMED.
The copyright owner or contributors be NOT LIABLE for any damages caused
by use of this software.
```

Its one condition applies to source, and `ffconf.h` carries the notice for
that reason. Binary redistribution has no condition in this version of the
licence; the notice is reproduced here anyway.

## XRoar, the reference and the oracles

Not in the tree, and in no image (`docs/design.md` §5, D2, D8).
`tools/trace/build-xroar.sh` clones it at the pinned release (1.13) into
the gitignored `reference/`. CMake compiles its `src/mc6809/mc6809.c` and
`portalib/delegate.c` from that checkout into `test_mc6809_oracle` alone,
through `test/host/xroar_cpu.c`, pico-coco's driver; and, with its
`src/mc6809/hd6309.c` besides, into `test_hd6309_oracle` and the
`xroar_hd6309_cycles` tool alone, through the same driver built for the
HD6309; and its `src/tcc1014/tcc1014.c`, `src/tcc1014/font-gime.c`,
`src/events.c` and `portalib/delegate.c` into `test_video_oracle` alone,
through `test/host/xroar_gime.c`, which runs XRoar's GIME by itself as
the picture's oracle (M4). `test_composite_oracle` has the same and
XRoar's renderer, `src/vo_render.c` with `ntsc.c`, `filter.c`,
`colourspace.c`, `messenger.c`, `ui.c` and portalib's `xmalloc.c`,
`intfuncs.c` and `slist.c`, through `test/host/xroar_render.c` (M18). `test_sn76489_oracle` alone
has its `src/sn76489.c` and `src/filter.c`, through `test/host/xroar_psg.c` (M22).
Built headless in the gitignored `out/xroar`, the whole of
XRoar runs beside `tools/trace/coco3-trace.c` for the trace diff
(`tools/trace/trace-coco3.sh`, M2), as a separate program. XRoar is
Ciaran Anscomb's, under the GPL-3.0-or-later.

**Thank you, and kudos, to Ciaran Anscomb.** XRoar is more than twenty
years of hard work, given away with its source, and this project stands
on it. The 6809, the HD6309 and the GIME here were measured against its
own, instruction by instruction and pixel by pixel, and much of what is
known here of the chip's timing was learnt from it. The few places where
a real CoCo 3 was found to differ could be found only because the rest
agrees.

## The GIME tests — Luc Dion

GIMETORT (0.3) and GIMETST1 are Luc Dion's stress tests for the CoCo 3's
GIME, and GIMESCOR (V0.5) scores a machine's CPU, GIME and PIAs against
results from real CoCo 3s of both GIMEs. None is in the tree or in the
firmware: they are run from their own disks, and the tests here that hold
what they taught are this project's own.

**Thank you, and kudos, to Luc Dion.** Writing these took a great deal of
hard work and a rare knowledge of the chip: they change its registers in
the middle of a line, counted to the cycle, and lay the answer out on the
screen where it can be measured. XRoar and MAME, as tried here, fail
GIMETORT and GIMETST1. GIMESCOR puts the real machine's own answers on a
disk, 2,576 points of them, for anyone without one to be measured by.
The writes within a line, the HBORD, VBORD and PIA interrupts, a zero
written to the timer, the end of SYNC, the CoCo 1/2 modes' line count and
the two GIMEs' differences are right here because of them
(`docs/design.md` §7, `docs/milestones.md`).

His [gime-measurements](https://github.com/Frozenbeefpie/gime-measurements)
(CC BY 4.0), taken from working chips of both kinds, gave the steps of
short rows, CRES 3 and the slow 16-colour modes. `test/host/test_video.c`
holds two lines of letters from it, and `test/host/test_gime_measured.c`
figures from its version 1.7: the underline, the CoCo 1/2's modes and what
an empty register reads. The same faults are read in the logic by
[gime-die](https://github.com/brazilofmux/gime-die) (MIT), from die
photographs by Sean Riddle, Erik Gavriluk and Roger Taylor. gime-die's
model of each chip, made from its gates, was built and run outside the tree
to compare the CoCo 1/2's modes and the palette's marks with, dot by dot.
No code of either is here.

His [GIME Twins](https://github.com/Frozenbeefpie/gime-twins) holds reports
from the same two machines, the timer's cycle by cycle (CC BY 4.0), and a
model of both chips (MIT). `test/host/test_gime_twins.c` replays the reports
on this project's GIME, from a checkout that
`tools/gime/fetch-gime-twins.sh` makes; they are not in the tree or the
firmware. The timer, the field's lines, the text's blink and the 1987's
start of the screen follow what they show, and his `SPEC.md`, which says it
in words, was read for it. None of his code is here. One figure in the test
is Daniel Spears's, measured on a 1987 of his own; his
[gime-data](https://github.com/coco-workshop/gime-data) (CC BY-SA 4.0) also
gave the 1987's palette marks.

## The BSD-3-Clause licence

The text that the notices above refer to, each holder in place of *the
copyright holder*:

```
Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are
met:

1. Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.

2. Redistributions in binary form must reproduce the above copyright
   notice, this list of conditions and the following disclaimer in the
   documentation and/or other materials provided with the distribution.

3. Neither the name of the copyright holder nor the names of its
   contributors may be used to endorse or promote products derived from
   this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
"AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A
PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED
TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF
LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING
NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

## PIO UART programs — Raspberry Pi pico-examples

`src/port/piouart.pio`, the development log's UART on PIO in the UART0
build (`docs/design.md` §6 M14), is adapted from the `uart_tx` and
`uart_rx_mini` programs of Raspberry Pi's pico-examples (`pio/uart_tx`
and `pio/uart_rx`): the same instructions, renamed, with comments of our
own; the C that loads them is our own. Copied from pico-coco.

> Copyright (c) 2020 Raspberry Pi (Trading) Ltd.
> SPDX-License-Identifier: BSD-3-Clause

The BSD-3-Clause licence's conditions: redistributions of source keep
the copyright notice, the conditions and the disclaimer; redistributions
in binary form reproduce them in the documentation; and neither the
holder's name nor its contributors' may endorse derived products without
permission. The software is provided as is, without warranty.

## The shell's return call — picocalc-shell

`third_party/picocalc-shell/picocalc_shell.h` is copied **verbatim** from
`include/picocalc_shell.h` in <https://github.com/BlairLeduc/picocalc-shell>
at commit `55f338ef6c3c1dc89291f1c9ae6f11d114f6ed97`, by way of pico-coco,
which took it at that commit from pico-oric. It is the call the main
menu's *Exit to Shell* makes to have UF2 Loader start the PicoCalc shell
from the card. Its comments' `design.md` references are the shell's.

> Copyright (c) 2026 Blair Leduc.
> SPDX-License-Identifier: GPL-3.0-or-later OR MIT

It is taken here under the GPL-3.0-or-later, this project's licence. To
update it, copy the file again unchanged and record the new commit above.
