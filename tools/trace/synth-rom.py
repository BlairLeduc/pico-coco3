#!/usr/bin/env python3
"""synth-rom.py — a 32 KB stand-in for Super Extended Color BASIC, for
the trace diff against XRoar without the owner's ROM (design.md §6 M2).

    tools/trace/synth-rom.py out/trace/synth.rom

A program of this project's own, hand-assembled here, that exercises what
M2 builds: the MMU's bank registers and both tasks, a read of a bank
register through the open bus, INIT0's ROM bits, the double-speed bit,
HS polled on PIA0 CA1 on either edge and FS taken as an IRQ on CB1, for as long as the
trace runs. tools/trace/trace-coco3.sh -synth gives it to both XRoar
(-extbas) and coco3-trace (-rom).
"""
import sys

ORG = 0x8000
rom = bytearray([0x12] * 0x8000)   # NOPs everywhere
pc = ORG
labels = {}
fixups = []


def emit(*bs):
    global pc
    for b in bs:
        rom[pc - ORG] = b & 0xFF
        pc += 1


def label(name):
    labels[name] = pc


def bra(op, name):
    """A short branch to a label, resolved at the end."""
    emit(op, 0)
    fixups.append((pc - 1, name))


def lda_i(v): emit(0x86, v)
def ldb_i(v): emit(0xC6, v)
def sta(a): emit(0xB7, a >> 8, a)
def stb(a): emit(0xF7, a >> 8, a)
def lda(a): emit(0xB6, a >> 8, a)
def ldb(a): emit(0xF6, a >> 8, a)
def ldx_i(v): emit(0x8E, v >> 8, v)


# Reset: S in bank $38, the PIAs, the MMU's two tasks.
label("reset")
emit(0x10, 0xCE, 0x10, 0x00)            # LDS #$1000
lda_i(0x05); sta(0xFF03)                # PIA0 CRB: data, FS IRQ on its fall
lda_i(0x04); sta(0xFF01)                # PIA0 CRA: data, HS flag only
ldx_i(0xFFA0)
lda_i(0x38)
label("fill")
emit(0xA7, 0x80)                        # STA ,X+
emit(0x4C)                              # INCA
emit(0x81, 0x40)                        # CMPA #$40
bra(0x26, "fill")                       # BNE
lda_i(0x38)
label("fill2")
emit(0xA7, 0x80)                        # STA ,X+  (task two, $FFA8-$FFAF)
emit(0x4C)
emit(0x81, 0x40)
bra(0x26, "fill2")
lda_i(0x40); sta(0xFF90)                # MMU on, CoCo 3 mode, MC1/MC0 clear
lda_i(0x00); sta(0xFFA2)                # task one: $4000 from bank $00
lda_i(0x55); sta(0x4000)
lda_i(0x01); sta(0xFFAA)                # task two: $4000 from bank $01
lda_i(0x01); sta(0xFF91)                # task two
lda_i(0xAA); sta(0x4000)
lda(0x4000)                             # $AA
lda_i(0x00); sta(0xFF91)                # task one
lda(0x4000)                             # $55
ldb(0xFFA2)                             # the bank register, top bits the bus
ldb(0xFF10)                             # nothing answers: the bus
lda_i(0x41); sta(0xFF90)                # MC1 clear: MC0 does nothing
lda(0x9000)                             # the internal ROM
lda(0xFE00)                             # $FE00 through task one
lda_i(0x48); sta(0xFF90)                # MC3: $FE00 from bank $3F
lda(0xFE00)
emit(0x1C, 0xEF)                        # ANDCC #$EF
ldb_i(0x00)

# The loop: count, poll HS, and change speed every $2000 counts.
label("main")
ldx_i(0x0000)
label("loop")
emit(0x30, 0x01)                        # LEAX 1,X
lda(0xFF01)
bra(0x2A, "nohs")                       # BPL
lda(0xFF00)                             # clear CA1's flag
label("nohs")
emit(0x8C, 0x08, 0x00)                  # CMPX #$0800
bra(0x26, "loop")                       # BNE
emit(0x53)                              # COMB
bra(0x2B, "fast")                       # BMI
sta(0xFFD8)                             # slow, and HS's fall
lda_i(0x04); sta(0xFF01)
bra(0x20, "main")
label("fast")
sta(0xFFD9)                             # fast, and HS's rise
lda_i(0x06); sta(0xFF01)
bra(0x20, "main")

# The IRQ: clear FS's flag and count fields.
pc = 0x8100
label("irq")
lda(0xFF02)
emit(0x7C, 0x01, 0x00)                  # INC $0100
emit(0x3B)                              # RTI

# The reset vector points at a JMP, so that $FFFF, the byte the open bus
# holds after a dead cycle, is not $00.
pc = 0x80C3
label("tramp")
emit(0x7E, 0x80, 0x00)                  # JMP reset

for at, name in fixups:
    off = labels[name] - (at + 1)
    assert -128 <= off < 128, name
    rom[at - ORG] = off & 0xFF

for v in range(0x7FF0, 0x8000, 2):
    rom[v] = 0x81; rom[v + 1] = 0x00    # every vector to the IRQ handler
rom[0x7FFE] = 0x80; rom[0x7FFF] = 0xC3  # RESET to the trampoline

with open(sys.argv[1], "wb") as f:
    f.write(rom)
