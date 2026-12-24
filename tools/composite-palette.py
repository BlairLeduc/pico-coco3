#!/usr/bin/env python3
"""composite-palette.py: src/core/composite.c's colours (design.md §6 M18).

The GIME's composite output, as XRoar 1.13's coco3.c models it from
voltages measured at the port: each of four intensities has a grey, and
two levels its colour swings between; each of 15 hues is a sixteenth of
the subcarrier's cycle, with a gap of two between 11 and 12. The swing is
SWING of XRoar's, as Tandy's own scope photograph has it (the CoCo 3's
Service Manual, waveform 1: 0.50 V where XRoar has 0.58). The set decodes
it as NTSC says, and is brighter than XRoar's, so that BASIC's colours are
about as light as on RGB (design.md §6 M18):

  - no gamma and black at no volts, as the RGB monitor's guns have it, and
    a contrast of GAIN;
  - a colour too bright for a gun is dimmed whole, not clipped, which would
    bleach it: BASIC's orange went white.

test_composite_oracle holds the table to XRoar, set the same way.

  tools/composite-palette.py > table
"""
import math

PEAK = 0.75
GAIN = 1.8
SWING = 0.862
LEVELS = [(0.00, -0.21, 0.38), (0.17, 0.00, 0.58), (0.38, 0.17, 0.75), (0.75, 0.38, 0.75)]


def screen(v):
    return int(min(max(v, 0.0), 1.0) * 255.0)


def ybr(c):
    grey, low, high = (v / PEAK for v in LEVELS[c >> 4])
    p = c & 15
    if p == 0 or c == 63:
        return grey, 0.0, 0.0
    hue = 2 * math.pi * ((p + (p >= 12) + 9) % 16) / 16 + 2 * math.pi * 15 / 1600
    a = (high - low) / 2 * SWING
    return (high + low) / 2, a * math.sin(hue) / 0.493, a * math.cos(hue) / 0.877


def colour(c, turn):
    y, b, r = ybr(c)
    b, r = b * turn, r * turn          # the burst inverted: every hue half way round
    guns = [v * GAIN for v in (y + r, y - 0.194 * b - 0.509 * r, y + b)]
    most = max(guns)
    if most > 1.0:
        guns = [v * 1.0001 / most for v in guns]      # over 1 by a hair: 255, not 254
    return tuple(screen(v) for v in guns)


def mono(c):
    return (screen(ybr(c)[0] * GAIN),) * 3


for name, f in (("the burst as it is", lambda c: colour(c, 1)),
                ("the burst inverted (BPI)", lambda c: colour(c, -1)),
                ("no burst (MOCH): luminance", mono)):
    print("    {   /* %s */" % name)
    for row in range(0, 64, 4):
        cells = [f(c) for c in range(row, row + 4)]
        print("        " + " ".join("{ 0x%02X, 0x%02X, 0x%02X }," % c for c in cells))
    print("    },")
