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
every run); only the comment header differs. Taken as pico-coco took the
MC6847's and the MC6847T1's, as its owner chose there (2026-11-17), and
confirmed by the owner here (2026-12-05). XRoar is Ciaran Anscomb's, Copyright
2003-2026, under the GPL-3.0-or-later.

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
the picture's oracle (M4). Built headless in the gitignored `out/xroar`, the whole of
XRoar runs beside `tools/trace/coco3-trace.c` for the trace diff
(`tools/trace/trace-coco3.sh`, M2), as a separate program. XRoar is
Ciaran Anscomb's, under the GPL-3.0-or-later.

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
