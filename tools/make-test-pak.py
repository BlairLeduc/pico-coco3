#!/usr/bin/env python3
"""make-test-pak.py — a ROM pak of this project's own for the board's
cartridge check (design.md §6 M13; tools/board-m13.sh).

    tools/make-test-pak.py out/m13/M13TEST.ROM

8 KB: at $C000, it writes "M13 PAK RAN" to the text screen at $0400, in
the VDG's codes (letters as they are, digits and space with bit 6 set,
as BASIC's own text is), and then waits there, BRA *. It does nothing a
started pak need not, so the screen says it was started and nothing
else.
"""
import sys

TEXT = "M13 PAK RAN"


def vdg(ch):
    c = ord(ch)
    return c if 0x40 <= c <= 0x5F else c + 0x40


code = bytes([
    0x8E, 0x04, 0x00,           # $C000 LDX  #$0400
    0x10, 0x8E, 0xC0, 0x11,     # $C003 LDY  #text
    0xA6, 0xA0,                 # $C007 LDA  ,Y+
    0x27, 0x04,                 # $C009 BEQ  $C00F
    0xA7, 0x80,                 # $C00B STA  ,X+
    0x20, 0xF8,                 # $C00D BRA  $C007
    0x20, 0xFE,                 # $C00F BRA  *
])
assert len(code) == 0x11
img = bytearray([0x12] * 0x2000)   # NOP to the end
img[:len(code)] = code
text = bytes(vdg(c) for c in TEXT) + b"\x00"
img[0x11:0x11 + len(text)] = text

if len(sys.argv) != 2:
    sys.exit("usage: make-test-pak.py OUT.ROM")
with open(sys.argv[1], "wb") as f:
    f.write(img)
