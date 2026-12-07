#!/usr/bin/env bash
# board-m13.sh — M13's check on the owner's Plus 2 W (design.md §6 M13):
# the cartridge port, chosen from Setup.
#
#   tools/board-m13.sh
#
#   1. The boot as the settings have it: the RS-DOS controller.
#   2. A Multi-Pak from Setup: the controller in slot 3, the SmartWatch
#      in slot 4, the switch at 3; Hard reset; Disk BASIC from slot 3,
#      and a BASIC program reading the SmartWatch through slot 4 (the
#      lines test_cart types), to set beside the log's DS3231 time.
#   3. The test pak in slot 1 and the switch at 1, Esc, then US, which
#      is Alt+O: the cartridges read in, off and on; the pak starts and
#      writes "M13 PAK RAN" on the screen.
#   4. That state saved to snapshot slot 3; the cartridge set back to the
#      controller and Hard reset, Disk BASIC; slot 3 loaded, which powers
#      on with the state's Multi-Pak, the pak read in again by its name.
#   5. Hard reset again: the settings' controller, Disk BASIC.
#
# First copy the test pak to the card: tools/make-test-pak.py writes it
# (this script does, to out/m13/M13TEST.ROM); it goes in /coco/carts/ as
# M13TEST.ROM. Disk BASIC 1.1 must be in /coco/roms/. Snapshot slot 3 is
# written over and left on the card; nothing is saved to /coco/coco3.ini.
#
# Over the UART (core0.c, menu.c): RS opens the menu, US is Alt+O, FS
# dumps the page or the guest's screen, ^P ^N ^B ^F are Up, Down, Left
# and Right, CR is Enter, ESC is Esc, \x84 is F4. Setup's cursor starts
# on the CPU's row each time the menu opens, and the port's rows are its
# last: the cartridge seven rows down, then slots 1 to 4 and the switch.
# Switch the PicoCalc on first; the Mac's display is kept awake
# (hardware-notes.md §2.7).
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
build="$root/build/uart0"

if command -v caffeinate >/dev/null 2>&1; then
    caffeinate -d -w $$ &
fi

mkdir -p "$root/out/m13"
python3 "$root/tools/make-test-pak.py" "$root/out/m13/M13TEST.ROM"
"$root/tools/build.sh" -DPICO_COCO3_UART_PORT=0 "$build" >/dev/null
log="$root/out/m13/carts-$(date +%Y%m%d-%H%M%S).log"
"$root/tools/uart-log.sh" 600 "$log" &
logger=$!
# The logger holds the port: stopped however the script ends.
trap 'kill "$logger" 2>/dev/null || true' EXIT
sleep 1
kill -0 "$logger" 2>/dev/null || { echo "board-m13.sh: the UART logger did not start" >&2; exit 1; }
"$root/tools/flash.sh" "$build/pico-coco3.elf"
type() { LC_ALL=C "$root/tools/uart-type.sh" "$1"; }
dump() { sleep "${1:-1}"; UART_TYPE_DELAY=0 "$root/tools/uart-type.sh" '\034'; sleep 2; }
mark() { echo "board-m13.sh: $1"; printf '  board-m13    : %s\n' "$1" >> "$log"; }
seen() { LC_ALL=C grep -aic "$1" "$log" || true; }

# The menu's Setup, its cursor on the CPU's row.
open_setup() { type '\036\016\016\r'; sleep 1; }
# Esc to the main page, its cursor on Setup; Hard reset two rows down.
hard_reset() { type '\033\016\016\r'; sleep 14; dump; }

# Right on the row until the page shows `name` on it, at most 40 steps
# (the dump draws the cursor's row inverse, a space as #):
# the images follow the words in /coco/carts/'s order, which the card's
# other images decide.
step_to() {
    local name="$1" n before pat
    pat="<[ #]${name// /[ #]}"
    for n in $(seq 1 40); do
        before="$(seen "$pat")"
        type '\006'; dump 0
        [ "$(seen "$pat")" -gt "$before" ] && return 0
    done
    mark "never reached $name"
    return 1
}

sleep 14; dump
mark "1. the boot: the settings' controller"

mark "2. a Multi-Pak: the controller in slot 3, the SmartWatch in slot 4, the switch at 3"
open_setup
type '\016\016\016\016\016\016\016'     # to the cartridge
step_to "Multi-Pak"
type '\016\016\016'; step_to "Disk controller"   # slot 3
type '\016'; step_to "XT-RTC clock"              # slot 4
type '\016\002'; dump 0                          # the switch, 4 to 3
hard_reset
type 'DIR\r'; sleep 4; dump
for line in \
    '10 M=PEEK(&HFF7F):POKE&HFF7F,(M AND&HF0)OR3:X=PEEK(&HFF5C)\r' \
    '20 FORK=1TO2:RESTORE:FORB=1TO4:READV:FORI=0TO7:X=PEEK(&HFF58+(V AND1)):V=INT(V/2):NEXTI,B,K\r' \
    '30 T$="":FORR=0TO7:V=0:FORI=0TO7:V=V+(PEEK(&HFF5C)AND1)*2^I:NEXTI:T$=T$+" "+HEX$(V):NEXTR\r' \
    '40 POKE&HFF7F,M:PRINTT$\r' \
    '50 DATA197,58,163,92\r'; do
    type "$line"; sleep 2
done
mark "the SmartWatch: hundredths, seconds, minutes, hours, day, date, month, year (BCD, the year from 1900)"
type 'RUN\r'; sleep 20; dump

mark "3. the test pak in slot 1, the switch at 1, then Alt+O"
open_setup
type '\016\016\016\016\016\016\016\016'   # to slot 1
step_to "M13TEST.ROM"
type '\016\016\016\016\002\002'; dump 0   # the switch, 3 to 1
type '\033\033'; sleep 2                  # out of the menu, the change not yet made
type '\037'; sleep 14; dump

mark "4. saved to snapshot slot 3; the controller alone; slot 3 loaded"
# The page opens on slot 1 after a flash, and on the slot last chosen
# after that; [Save] is left of [Load].
asked="$(seen 'Enter again to save over')"
type $'\x84'; sleep 1; type '\016\016\002\r'; sleep 2; dump 0
if [ "$(seen 'Enter again to save over')" -gt "$asked" ]; then type '\r'; fi
sleep 20; dump 0; type '\033'; sleep 2
open_setup
type '\016\016\016\016\016\016\016\002\002'; dump 0   # the cartridge, Multi-Pak to the controller
hard_reset
type $'\x84'; sleep 1; type '\r'; sleep 25; dump

mark "5. Hard reset: the settings' controller again"
type '\036\016\016\016\016\r'; sleep 14; dump
mark "done"

kill "$logger" 2>/dev/null || true
wait "$logger" 2>/dev/null || true
echo "board-m13.sh: $log"
grep -aE 'board-m13 |cartridge |cart  |clock |snapshot |power |park |M13 PAK|DISK EXTENDED| [0-9A-F]+ [0-9A-F]+ [0-9A-F]+ [0-9A-F]+ ' "$log" || true
