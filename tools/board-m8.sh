#!/usr/bin/env bash
# board-m8.sh — M8's check on the owner's Plus 2 W (design.md §6 M8):
# the menu driven over the UART and each page dumped to the log, the
# settings saved to the card, the machine switched off and on as an
# HD6309 and back, and the sound bus heard. The log goes to
# out/m8/menu-<time>.log.
#
#   tools/board-m8.sh
#
# Over the UART (core0.c, menu.c): RS opens the menu at its main page,
# FS dumps the page (or the guest's screen outside the menu), ^P ^N ^B
# ^F are Up, Down, Left and Right, CR is Enter, ESC is Esc, and \x83 is
# F3, the Disks page. Needs M7's card: the ROMs in /coco/roms/ and
# /coco/coco3.ini naming a boot disk. Save settings rewrites that file,
# its lines kept (settings.h). Switch the PicoCalc on first; the Mac's
# display is kept awake (hardware-notes.md §2.7).
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
build="$root/build/uart0"

if command -v caffeinate >/dev/null 2>&1; then
    caffeinate -d -w $$ &
fi

"$root/tools/build.sh" -DPICO_COCO3_UART_PORT=0 "$build" >/dev/null
mkdir -p "$root/out/m8"
log="$root/out/m8/menu-$(date +%Y%m%d-%H%M%S).log"
"$root/tools/uart-log.sh" 200 "$log" &
logger=$!
sleep 1
"$root/tools/flash.sh" "$build/pico-coco3.elf"
type() { LC_ALL=C "$root/tools/uart-type.sh" "$1"; }
dump() { sleep "${1:-1}"; UART_TYPE_DELAY=0 "$root/tools/uart-type.sh" '\034'; sleep 1; }

sleep 12; dump
# A tone of about 3.5 s with a heartbeat to itself: a park starts the
# heartbeat's window again, and what the window had is not counted.
type 'SOUND200,60\r'; sleep 8

# The main page, Setup, Save settings, Disks; then back to the guest.
type '\036'; dump
type '\016\r'; dump
type '\033\016\016\016\r'; dump
type '\020\020\020\020\r'; dump
type '\033\020\r'; dump
type '\033\033'; dump

# Off and on as an HD6309 (Setup's CPU, then Hard reset), and back.
type '\036\016\016\r\006'; dump
type '\033\016\016\r'; sleep 10; dump
type 'PRINT 2+2\r'; dump
type '\036\016\016\r\006\033\016\016\r'; sleep 10; dump

# F3: the Disks page straight from the guest, and Esc straight back.
type $'\x83'; dump
type '\033'; dump 2

wait "$logger" || true
echo "board-m8.sh: $log"
grep -aE 'menu |park |power |settings|heartbeat|audio  ' "$log" || true
