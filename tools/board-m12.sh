#!/usr/bin/env bash
# board-m12.sh — M12's check on the owner's Plus 2 W (design.md §6 M12):
# save states to the card and back, from the Snapshots page (F4).
#
#   tools/board-m12.sh
#
#   1. BASIC in 512 KB on the MC6809E, a program counting and playing
#      SOUND, saved to slot 1; left running on, then slot 1 loaded, and
#      the count is back where it was saved.
#   2. The machine set to 2 MB and the HD6309 from Setup, BASIC in WIDTH
#      80 poking a block above 512 KB, saved to slot 2.
#   3. Setup back to 512 KB and the MC6809E; slot 2 loaded, which powers
#      the machine on as 2 MB and the HD6309 first; then slot 1 loaded,
#      back to 512 KB and the MC6809E. Slot 4, empty, refused.
#
# The log goes to out/m12/snaps-<time>.log, with each save's bytes and
# time and each load's time (menu.c's "snapshot" lines). Slots 1 and 2
# are written over and left on the card, in /coco/snaps3/; slot 4 must be
# empty. Nothing is saved to /coco/coco3.ini; the machine is left an
# MC6809E in 512 KB.
#
# Over the UART (core0.c, menu.c): RS opens the menu, FS dumps the page
# or the guest's screen, ^P ^N ^B ^F are Up, Down, Left and Right, CR is
# Enter, ESC is Esc, \x84 is F4. The Snapshots page opens on the last
# slot chosen, with [Load] chosen; Esc on a page F4 opened closes the
# menu. Switch the PicoCalc on first; the Mac's display is kept awake
# (hardware-notes.md §2.7).
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
build="$root/build/uart0"

if command -v caffeinate >/dev/null 2>&1; then
    caffeinate -d -w $$ &
fi

"$root/tools/build.sh" -DPICO_COCO3_UART_PORT=0 "$build" >/dev/null
mkdir -p "$root/out/m12"
log="$root/out/m12/snaps-$(date +%Y%m%d-%H%M%S).log"
"$root/tools/uart-log.sh" 600 "$log" &
logger=$!
sleep 1
"$root/tools/flash.sh" "$build/pico-coco3.elf"
type() { LC_ALL=C "$root/tools/uart-type.sh" "$1"; }
dump() { sleep "${1:-1}"; UART_TYPE_DELAY=0 "$root/tools/uart-type.sh" '\034'; sleep 2; }
mark() { echo "board-m12.sh: $1"; printf '  board-m12    : %s\n' "$1" >> "$log"; }

# The page's slot is the firmware's, from one opening to the next.
slot=0
to_slot() {
    while [ "$slot" -ne "$1" ]; do type '\016'; slot=$(((slot + 1) % 4)); done
}

# F4, the slot, [Save] (left of [Load]) and Enter; Enter again if the
# page asks, the slot being in use. Then Esc, back to the guest.
save() {
    mark "save slot $(($1 + 1))"
    type $'\x84'; sleep 1; to_slot "$1"; type '\002\r'; dump 1
    local asks
    asks="$(LC_ALL=C grep -ac 'Enter again to save over' "$log" || true)"
    if [ "${asks:-0}" -gt "${asked:-0}" ]; then
        asked=$asks
        type '\r'
    fi
    sleep 20; dump 0
    type '\033'; sleep 2
}
asked=0

# F4, the slot and Enter on [Load]: the menu closes on the guest.
load() {
    mark "load slot $(($1 + 1))"
    type $'\x84'; sleep 1; to_slot "$1"; type '\r'; sleep 25; dump
}

# Setup, two rows down, its cursor on the CPU's row; then Hard reset, two
# rows below Setup.
setup() { type "\\036\\016\\016\\r$1"; dump; type '\033\016\016\r'; sleep 12; dump; }

sleep 14; dump
mark "512 KB, MC6809E: a program counting and playing"
type '10 I=I+1:PRINT I:SOUND (I AND 63)+100,1:GOTO 10\r'; sleep 2
type 'RUN\r'; sleep 5; dump
save 0
mark "running on"; sleep 15; dump 0
load 0
mark "after the load"; dump 5

mark "2 MB, HD6309: WIDTH 80, block \$C5"
setup '\006\016\006\006'
type 'WIDTH 80\r'; sleep 2
type '10 B=PEEK(&HFFA2):POKE&HFFA2,&HC5:POKE&H4000,I AND 255:J=PEEK(&H4000):POKE&HFFA2,B\r'; sleep 2
type '20 I=I+1:PRINT I;J;:GOTO 10\r'; sleep 2
type 'RUN\r'; sleep 5; dump
save 1

mark "512 KB, MC6809E, from Setup"
setup '\006\016\002\002'
load 1
mark "after the load: 2 MB, HD6309"; dump 5
load 0
mark "after the load: 512 KB, MC6809E"; dump 5
mark "slot 4, empty"
type $'\x84'; sleep 1; to_slot 3; type '\r'; dump 3; type '\033'; sleep 2
mark "done"

kill "$logger" 2>/dev/null || true
wait "$logger" 2>/dev/null || true
echo "board-m12.sh: $log"
grep -aE 'board-m12 |snapshot |power |guest |perf |heartbeat' "$log" || true
