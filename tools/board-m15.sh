#!/usr/bin/env bash
# board-m15.sh — M15's check on the owner's Plus 2 W (design.md §6 M15):
# the menus as docs/menus.md draws them, each page dumped into the log
# to set beside the owner's own look at the panel.
#
#   tools/board-m15.sh
#
#   1. The main page (RS), then each page its function key opens: F3
#      Disks, F4 Setup, F5 Machine, F8 Snapshots, F10 About; Esc from
#      each goes back to the guest.
#   2. Machine: Cartridge Slot to Multi-Pak, the switch and the four
#      slots shown, None while the port runs one cartridge; Esc, not
#      applied. Then CPU to the other, Apply and Hard Reset: the log's
#      power-on names it. Then back again, applied.
#   3. Setup: the backlight down a step and up again; Video to the other
#      monitor and back (M18).
#   4. Snapshots: slot 8 saved, its row shown with its date (the DS3231's
#      day, on the UART0 build) and deleted again.
#
# Over the UART (core0.c, menu.c): RS opens the menu, FS dumps the page,
# ^P ^N ^B ^F are Up, Down, Left and Right, CR is Enter, ESC is Esc, TAB
# is Tab, \x83-\x85 F3-F5, \x88 F8, \x90 F10. Nothing is saved to
# /coco/coco3.ini; slot 8 is written and deleted. Switch the PicoCalc on
# first; the Mac's display is kept awake (hardware-notes.md §2.7).
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
build="$root/build/uart0"

if command -v caffeinate >/dev/null 2>&1; then
    caffeinate -d -w $$ &
fi

mkdir -p "$root/out/m15"
"$root/tools/build.sh" -DPICO_COCO3_UART_PORT=0 "$build" >/dev/null
log="$root/out/m15/menus-$(date +%Y%m%d-%H%M%S).log"
"$root/tools/uart-log.sh" 600 "$log" &
logger=$!
# The logger holds the port: stopped however the script ends.
trap 'kill "$logger" 2>/dev/null || true' EXIT
sleep 1
kill -0 "$logger" 2>/dev/null || { echo "board-m15.sh: the UART logger did not start" >&2; exit 1; }
"$root/tools/flash.sh" "$build/pico-coco3.elf"
type() { LC_ALL=C "$root/tools/uart-type.sh" "$1"; }
dump() { sleep "${1:-1}"; UART_TYPE_DELAY=0 "$root/tools/uart-type.sh" '\034'; sleep 2; }
mark() { echo "board-m15.sh: $1"; printf '  board-m15    : %s\n' "$1" >> "$log"; }
seen() { LC_ALL=C grep -aic "$1" "$log" || true; }

sleep 14; dump
mark "1. each page"
type '\036'; dump; type '\033'; sleep 1
for k in $'\x83' $'\x84' $'\x85' $'\x88' $'\x90'; do
    type "$k"; dump; type '\033'; sleep 1
done

mark "2. Machine: a Multi-Pak shown, not applied"
type $'\x85'; sleep 1
type '\016\016\006'; dump 0      # Cartridge Slot: Multi-Pak
type '\016\016\016\016\016'; dump 0   # down to slot 4
type '\033'; sleep 1; dump 0     # Not applied: back to the guest
mark "2. Machine: the other CPU, applied"
type $'\x85'; sleep 1
type '\006'; dump 0              # CPU: the other
type '\t\t\r'; sleep 14; dump    # Tab to the button, Apply and Hard Reset
type $'\x85'; sleep 1
type '\006\t\t\r'; sleep 14; dump   # back again

mark "3. Setup: the backlight down and up, Video to and fro"
type $'\x84'; sleep 1
type '\016\016\016\016\016\002'; dump 0  # Backlight down
type '\006'; dump 0              # and up
type '\020\020\020\020\006'; dump 0   # Video: the other
type '\006'; dump 0              # and back
type '\033'; sleep 1

mark "4. Snapshots: slot 8 saved, shown with its date, deleted"
type $'\x88'; sleep 1
type '\016\016\016\016\016\016\016\002\r'; sleep 20; dump 0
asked="$(seen 'Enter again to delete')"
type '\006\006\r'; sleep 1; dump 0
if [ "$(seen 'Enter again to delete')" -gt "$asked" ]; then type '\r'; sleep 2; fi
dump 0; type '\033'; sleep 1
mark "done"

kill "$logger" 2>/dev/null || true
wait "$logger" 2>/dev/null || true
echo "board-m15.sh: $log"
grep -aE 'board-m15 |menu |machine |snapshot |power |  \|' "$log" || true
