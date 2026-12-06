#!/usr/bin/env python3
"""synth-rom.py — a 32 KB stand-in for Super Extended Color BASIC, for
the trace diff against XRoar without the owner's ROM (design.md §6 M2,
M3).

    tools/trace/synth-rom.py out/trace/synth.rom

A program of this project's own, hand-assembled here. For M2: the MMU's
bank registers and both tasks, a read of a bank register through the
open bus, INIT0's ROM bits, the double-speed bit, HS polled on PIA0 CA1
on either edge and FS taken as an IRQ on CB1. For M3, a table of eight
settings of the GIME's interrupts, one taken every eight changes of
speed: the timer at line rate and at 3.58 MHz, its MSB written before
and after its LSB and its LSB alone, a zero count enabled; HBORD on
FIRQ; VBORD in the 192- and 225-line modes, at 50 Hz and in the CoCo
1/2's modes; requests latched with IEN off and taken when it is set; and
EI1, the keyboard's line, from PIA0 PA0 made an output low and an input
again with each change of speed. The IRQ handler keeps $FF92's requests
at $0102, the FIRQ handler $FF93's at $0106.
tools/trace/trace-coco3.sh -synth gives it to both XRoar (-extbas) and
coco3-trace (-rom), for as long as the trace runs.
"""
import sys

ORG = 0x8000
rom = bytearray([0x12] * 0x8000)   # NOPs everywhere
used = bytearray(0x8000)
pc = ORG
labels = {}
fixups = []
words = []


def emit(*bs):
    global pc
    for b in bs:
        assert not used[pc - ORG], "overlap at $%04X" % pc
        rom[pc - ORG] = b & 0xFF
        used[pc - ORG] = 1
        pc += 1


def label(name):
    labels[name] = pc


def bra(op, name):
    """A short branch to a label, resolved at the end."""
    emit(op, 0)
    fixups.append((pc - 1, name))


def word(name):
    """A 16-bit address of a label, resolved at the end."""
    emit(0, 0)
    words.append((pc - 2, name))


def lda_i(v): emit(0x86, v)
def ldb_i(v): emit(0xC6, v)
def sta(a): emit(0xB7, a >> 8, a)
def stb(a): emit(0xF7, a >> 8, a)
def lda(a): emit(0xB6, a >> 8, a)
def ldb(a): emit(0xF6, a >> 8, a)
def ldx_i(v): emit(0x8E, v >> 8, v)


# The IRQ: FS's flag on PIA0 cleared, the GIME's requests kept, a count.
pc = 0x8100
label("irq")
lda(0xFF02)
lda(0xFF92)
sta(0x0102)
emit(0x7C, 0x01, 0x00)                  # INC $0100
emit(0x3B)                              # RTI

# The FIRQ: the GIME's requests kept, A saved.
pc = 0x8120
label("firq")
emit(0x34, 0x02)                        # PSHS A
lda(0xFF93)
sta(0x0106)
emit(0x35, 0x02)                        # PULS A
emit(0x3B)                              # RTI

# The reset vector points at a JMP, so that $FFFF, the byte the open bus
# holds after a dead cycle, is not $00.
pc = 0x80C3
label("tramp")
emit(0x7E)                              # JMP reset
word("reset")

# Reset: S in bank $38, the PIAs, the MMU's two tasks.
pc = 0x8200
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
# M11: every block number at $4000 through $FFA2, all eight bits, each
# block's first byte its own number; then each read back into B, so the
# trace sees where the RAM mirrors and where the ROM answers ($3C-$3F
# and their images above, as the GIME decodes six bits).
emit(0x4F)                              # CLRA
label("bwrite")
sta(0xFFA2)
sta(0x4000)
emit(0x4C)                              # INCA
bra(0x26, "bwrite")                     # BNE
label("bread")
sta(0xFFA2)
ldb(0x4000)
emit(0x4C)                              # INCA
bra(0x26, "bread")                      # BNE: $FFA2 is $00 again
lda_i(0xC5); sta(0xFFAA)                # task two: $4000 from block $C5
lda_i(0x01); sta(0xFF91)
ldb(0x4000)
lda_i(0x00); sta(0xFF91)
lda_i(0x81); sta(0xFFAA)                # back to $01, through the top bits
lda_i(0x01); sta(0xFFAA)
lda_i(0x5A); sta(0xFE01)                # MC3: bank $3F of the first 512 KB,
lda_i(0xFF); sta(0xFFA7)                # whatever $FFA7's top bits
ldb(0xFE01)
lda_i(0x40); sta(0xFF90)                # MC3 off: $FE01 from block $FF
ldb(0xFE01)
lda_i(0x3F); sta(0xFFA7)
lda_i(0x48); sta(0xFF90)
lda_i(0x03); sta(0xFF9B)                # the picture's 512 KB, then back
lda_i(0x00); sta(0xFF9B)
ldb_i(0x00)
emit(0xBD); word("apply")               # JSR apply: the first setting
emit(0x1C, 0xAF)                        # ANDCC #$AF: IRQ and FIRQ
ldb_i(0x00)

# The loop: count, poll HS, and change speed every $800 counts.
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
lda_i(0x00); sta(0xFF01)                # PIA0 DDRA: PA0 an input again,
lda_i(0x00); sta(0xFF00)                # so EI1 falls
lda_i(0x04); sta(0xFF01)
bra(0x20, "next")
label("fast")
sta(0xFFD9)                             # fast, and HS's rise
lda_i(0x02); sta(0xFF01)                # PIA0 DDRA: PA0 an output, low,
lda_i(0x01); sta(0xFF00)                # so EI1 rises
lda_i(0x06); sta(0xFF01)
label("next")
emit(0x7C, 0x01, 0x04)                  # INC $0104
lda(0x0104)
emit(0x84, 0x07)                        # ANDA #$07
bra(0x26, "main")                       # BNE
emit(0x34, 0x04)                        # PSHS B
ldb(0x0105)
emit(0x5C)                              # INCB
emit(0xC4, 0x07)                        # ANDB #$07
stb(0x0105)
emit(0xBD); word("apply")               # JSR apply
emit(0x35, 0x04)                        # PULS B
emit(0x7E); word("main")                # JMP main

# apply: setting B of the table, a list of (address, value) to $0000.
label("apply")
emit(0x58)                              # LSLB
emit(0x8E); word("settings")            # LDX #settings
emit(0xAE, 0x85)                        # LDX B,X
label("aloop")
emit(0x10, 0xAE, 0x81)                  # LDY ,X++
bra(0x27, "adone")                      # BEQ
emit(0xA6, 0x80)                        # LDA ,X+
emit(0xA7, 0xA4)                        # STA ,Y
bra(0x20, "aloop")
label("adone")
emit(0x39)                              # RTS

# The settings. INIT0 keeps the MMU on and MC3 ($48); $30 adds IEN and
# FEN.
SETTINGS = [
    # 0: the timer at line rate, 5 (LSB first): TMR on IRQ; VBORD on FIRQ.
    [(0xFF90, 0x78), (0xFF91, 0x00), (0xFF95, 0x05), (0xFF94, 0x00),
     (0xFF92, 0x20), (0xFF93, 0x08), (0xFF98, 0x00), (0xFF99, 0x00)],
    # 1: TMR off while TINS starts it again from 5 (28 ticks), then at
    # 3.58 MHz from $823, MSB first, so it starts from the old LSB, $805.
    [(0xFF92, 0x00), (0xFF93, 0x00), (0xFF91, 0x20), (0xFF94, 0x08),
     (0xFF95, 0x23), (0xFF92, 0x20)],
    # 2: HBORD on FIRQ, every line; the timer stopped, its count zero.
    [(0xFF92, 0x00), (0xFF93, 0x10), (0xFF91, 0x00), (0xFF95, 0x00),
     (0xFF94, 0x00)],
    # 3: TMR enabled on a zero count, EI1, and VBORD in 225 lines.
    [(0xFF93, 0x00), (0xFF99, 0x60), (0xFF92, 0x2A)],
    # 4: IEN off: HBORD and VBORD latch unseen; 50 Hz.
    [(0xFF90, 0x58), (0xFF92, 0x18), (0xFF98, 0x08), (0xFF99, 0x00)],
    # 5: IEN on again, the latched requests at once; the CoCo 1/2's
    # modes, graphics; the timer at 3.58 MHz, $FFF.
    [(0xFF90, 0xF8), (0xFF92, 0x08), (0xFF98, 0x80), (0xFF95, 0xFF),
     (0xFF94, 0x0F), (0xFF91, 0x20)],
    # 6: 640 wide, 199 lines; HBORD on FIRQ.
    [(0xFF90, 0x78), (0xFF98, 0x00), (0xFF99, 0x3C), (0xFF93, 0x10)],
    # 7: TINS cleared, so the timer starts again at line rate from $FFF;
    # its LSB alone, taken at the next reload; TMR on FIRQ.
    [(0xFF93, 0x20), (0xFF92, 0x00), (0xFF99, 0x00), (0xFF91, 0x00),
     (0xFF95, 0x03)],
]

label("settings")
for i in range(len(SETTINGS)):
    word("set%d" % i)
for i, s in enumerate(SETTINGS):
    label("set%d" % i)
    for a, v in s:
        emit(a >> 8, a, v)
    emit(0, 0)

for at, name in fixups:
    off = labels[name] - (at + 1)
    assert -128 <= off < 128, name
    rom[at - ORG] = off & 0xFF
for at, name in words:
    rom[at - ORG] = labels[name] >> 8
    rom[at - ORG + 1] = labels[name] & 0xFF

for v in range(0x7FF0, 0x8000, 2):
    rom[v] = 0x81; rom[v + 1] = 0x00    # every vector to the IRQ handler
rom[0x7FF6] = 0x81; rom[0x7FF7] = 0x20  # but FIRQ's
rom[0x7FFE] = 0x80; rom[0x7FFF] = 0xC3  # RESET to the trampoline

with open(sys.argv[1], "wb") as f:
    f.write(rom)
