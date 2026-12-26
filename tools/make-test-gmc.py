#!/usr/bin/env python3
"""make-test-gmc.py — a Games Master Cartridge of this project's own, for
the trace diff against XRoar and the board's check (design.md §6 M22).

    tools/make-test-gmc.py out/m22/M22TEST.ROM

128 KB, eight banks of 16 KB. Bank 0 starts as a ROM pak does, copies a
program to $0E00 and runs it there, since the banks change under $C000.
It writes "GMC BANKS " to the text screen and, for each bank in turn,
the digit that bank alone holds, then "OK", or "NO" where a bank's first
byte is not its last's (each bank is written with its own number at both
ends). Then, for ever, it takes a note from each bank and plays them on
the chip's first tone, C5 up to C6, a quarter of a second each, and
after them a burst of white noise: eight banks in order are a scale, and
a wrong one is a wrong note.
"""
import sys

BANKS, BANK, RAM = 8, 0x4000, 0x0E00
NOTES = [523.25, 587.33, 659.26, 698.46, 783.99, 880.0, 987.77, 1046.5]
CLOCK = 4000000 / 32
TAG, NOTE, LAST = 0xDF00, 0xDF01, 0xDFFF

code, labels, fixes = bytearray(), {}, []


def e(*bs):
    code.extend(b & 0xFF for b in bs)


def w(op, a):
    e(*op, a >> 8, a)


def label(n):
    labels[n] = len(code)


def br(op, n):
    e(op, 0)
    fixes.append((len(code) - 1, n))


def psg(v):
    e(0x86, v)
    w((0xB7,), 0xFF41)          # LDA #v ; STA $FF41
    e(0x12, 0x12)               # NOP NOP: 8 us and more between bytes


def text(s):
    for ch in s:
        c = ord(ch)
        e(0x86, c if 0x40 <= c <= 0x5F else c + 0x40)
        e(0xA7, 0x80)           # STA ,X+


w((0x8E,), 0x0400)              # LDX #$0400
text("GMC BANKS ")
e(0x5F)                         # CLRB, the bank
e(0x4F, 0x1F, 0x8B)             # CLRA ; TFR A,DP: the bad ones at $F0
e(0x0F, 0xF0)                   # CLR <$F0
label("bank")
w((0xF7,), 0xFF40)              # STB $FF40
w((0xB6,), TAG)                 # LDA TAG
e(0xA7, 0x80)                   # STA ,X+
w((0xB1,), LAST)                # CMPA LAST
br(0x27, "same")                # BEQ
e(0x0C, 0xF0)                   # INC <$F0
label("same")
e(0x5C, 0xC1, BANKS)            # INCB ; CMPB #BANKS
br(0x26, "bank")                # BNE
e(0x86, 0x60, 0xA7, 0x80)       # a space
e(0x0D, 0xF0)                   # TST <$F0
br(0x26, "bad")
text("OK")
br(0x20, "sound")
label("bad")
text("NO")
label("sound")
for v, a in ((0x34, 0xFF01), (0x3C, 0xFF03), (0x3C, 0xFF23)):
    e(0x86, v)                  # the multiplexer to the cartridge, and on
    w((0xB7,), a)
for v in (0x9F, 0xBF, 0xDF, 0xFF, 0xE5):
    psg(v)                      # all quiet; white noise at N/1024
label("tune")
e(0x5F)                         # CLRB
label("note")
w((0xF7,), 0xFF40)              # STB $FF40
w((0xB6,), NOTE)                # LDA NOTE
w((0xB7,), 0xFF41)              # STA $FF41
w((0xB6,), NOTE + 1)            # LDA NOTE+1
e(0x12, 0x12)
w((0xB7,), 0xFF41)              # STA $FF41
e(0x12, 0x12)                   # or the next is too soon, and is lost
psg(0x92)                       # tone 1 at -4 dB
br(0x8D, "wait")                # BSR
psg(0x9F)
e(0x5C, 0xC1, BANKS)            # INCB ; CMPB #BANKS
br(0x26, "note")
psg(0xF4)                       # noise at -8 dB
br(0x8D, "wait")
psg(0xFF)
br(0x8D, "wait")
br(0x20, "tune")
label("wait")                   # a quarter of a second at 0.89 MHz
w((0x10, 0x8E), 28000)          # LDY #28000
label("w1")
e(0x31, 0x3F)                   # LEAY -1,Y
br(0x26, "w1")                  # BNE
e(0x39)                         # RTS

for at, n in fixes:
    d = labels[n] - (at + 1)
    assert -128 <= d <= 127, n
    code[at] = d & 0xFF

# Every register is set before $0E00, so that two traces from there agree
# however the pak was started.
END = 0xC020 + ((len(code) + 1) & ~1)
copy = bytes([
    0x1A, 0x50,                 # $C000 ORCC #$50
    0x10, 0xCE, 0x0D, 0xF0,     # $C002 LDS #$0DF0
    0xCE, 0x00, 0x00,           # $C006 LDU #0
    0x8E, 0xC0, 0x20,           # $C009 LDX #$C020
    0x10, 0x8E, RAM >> 8, RAM & 0xFF,     # LDY #RAM
    0xEC, 0x81,                 # $C010 LDD ,X++
    0xED, 0xA1,                 # $C012 STD ,Y++
    0x8C, END >> 8, END & 0xFF, # $C014 CMPX #END
    0x25, 0xF7,                 # $C017 BLO $C010
    0x7E, RAM >> 8, RAM & 0xFF, # $C019 JMP RAM
])
assert len(copy) <= 0x20

img = bytearray()
for b in range(BANKS):
    bank = bytearray((b * 37 + i * 11 + (i >> 8)) & 0xFF for i in range(BANK))
    if b == 0:
        bank[:len(copy)] = copy
        bank[0x20:0x20 + len(code)] = code
    n = round(CLOCK / NOTES[b])
    bank[TAG - 0xC000] = bank[LAST - 0xC000] = 0x70 + b     # the digit
    bank[NOTE - 0xC000] = 0x80 | (n & 15)
    bank[NOTE + 1 - 0xC000] = n >> 4
    img += bank

if len(sys.argv) != 2:
    sys.exit("usage: make-test-gmc.py OUT.ROM")
with open(sys.argv[1], "wb") as f:
    f.write(img)
