#!/usr/bin/env bash
# M14 on the board (design.md §6 M14): the sound and RS-232 paks, each
# chosen from Setup and read in at a hard reset.
#
#   tools/board-m14.sh
#
# 0. the boot: the images it found in /coco/roms/
# 1. the Deluxe RS-232 Program Pak: EXEC &HC000, its menu, BREAK to its
#    terminal at 300 baud 8N1; with RS232_PORT naming the Mac's side of
#    the PicoCalc's USB-C serial (a CH340C, /dev/cu.usbserial-* or
#    /dev/cu.wchusbserial*), a line from the Mac shown and keys typed
#    sent back, which the log's "rs232 heard" line shows
# 2. the Orchestra-90, stereo on: its title, and its overture to listen
#    to, a DAC to each ear
# 3. the Speech/Sound Cartridge: the manual's program says I CAN TALK,
#    to listen to
# 4. saved to snapshot slot 3 with the Speech/Sound Cartridge in; the
#    controller alone; slot 3 loaded, which powers on as the cartridge
# 5. Hard reset: the settings' controller again
#
# Steps 2 and 3 are heard, not logged: the owner listens.
#
# The four images go in /coco/roms/ with Super Extended BASIC and Disk
# BASIC 1.1 (roms/README.md): pic-7040-510.bin, sp0256-al2.bin,
# orch90.rom and rs232.rom, by SHA-1 whatever they are called. Snapshot
# slot 3 is written over and left on the card; nothing is saved to
# /coco/coco3.ini.
#
# Over the UART (core0.c, menu.c): RS opens the menu, FS dumps the page
# or the guest's screen, ^P ^N ^B ^F are Up, Down, Left and Right, CR is
# Enter, ESC is Esc (BREAK to the guest), \x84 is F4. Setup's cursor
# starts on the CPU's row each time the menu opens; the cartridge is
# seven rows down, and stereo, the last row, one up. The UART0 build's
# log is on PIO, the hardware UART0 the pak's (piouart.h). Switch the
# PicoCalc on first; the Mac's display is kept awake (hardware-notes.md
# §2.7).
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
build="$root/build/uart0"

if command -v caffeinate >/dev/null 2>&1; then
    caffeinate -d -w $$ &
fi

mkdir -p "$root/out/m14"
"$root/tools/build.sh" -DPICO_COCO3_UART_PORT=0 "$build" >/dev/null
log="$root/out/m14/paks-$(date +%Y%m%d-%H%M%S).log"
"$root/tools/uart-log.sh" 600 "$log" &
logger=$!
# The logger holds the port: stopped however the script ends.
trap 'kill "$logger" 2>/dev/null || true' EXIT
sleep 1
kill -0 "$logger" 2>/dev/null || { echo "board-m14.sh: the UART logger did not start" >&2; exit 1; }
"$root/tools/flash.sh" "$build/pico-coco3.elf"
type() { LC_ALL=C "$root/tools/uart-type.sh" "$1"; }
dump() { sleep "${1:-1}"; UART_TYPE_DELAY=0 "$root/tools/uart-type.sh" '\034'; sleep 2; }
mark() { echo "board-m14.sh: $1"; printf '  board-m14    : %s\n' "$1" >> "$log"; }
seen() { LC_ALL=C grep -aic "$1" "$log" || true; }

# The menu's Setup, its cursor on the CPU's row.
open_setup() { type '\036\016\016\r'; sleep 1; }
# Esc to the main page, its cursor on Setup; Hard reset two rows down.
hard_reset() { type '\033\016\016\r'; sleep 14; dump; }

# Right on the row until the page shows `name` on it, at most 40 steps
# (the dump draws the cursor's row inverse, a space as #).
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

# From the CPU's row, the cartridge row set to `name`, then a hard reset.
pick() {
    type '\016\016\016\016\016\016\016'     # to the cartridge
    step_to "$1"
    hard_reset
}
fit() { open_setup; pick "$1"; }

sleep 14; dump
mark "0. the boot: the cartridge images found"
grep -a 'cart rom' "$log" || true

mark "1. the RS-232 pak: its program's menu, then its terminal at 300 baud"
fit "RS-232 pak"
type 'EXEC &HC000\r'; sleep 3; dump
type '\033'; sleep 2; dump               # BREAK to the terminal
if [ -n "${RS232_PORT:-}" ]; then
    stty -f "$RS232_PORT" 300 cs8 -cstopb -parenb raw clocal
    exec 3<>"$RS232_PORT"
    printf 'HELLO FROM THE MAC\r' >&3
    sleep 2; dump
    cat <&3 > "$root/out/m14/rs232-in.txt" &
    reader=$!
    type 'hi pak'; sleep 3
    kill "$reader" 2>/dev/null || true
    exec 3>&-
    heard="$(cat "$root/out/m14/rs232-in.txt")"
    mark "rs232 heard \"$heard\" (want \"HI PAK\")"
else
    mark "no RS232_PORT: the line not driven from the Mac"
fi

mark "2. the Orchestra-90, stereo on: its title; listen for the overture in both ears"
open_setup
before="$(seen 'Stereo[ #]*<[ #]Off')"
type '\020'; dump 0                      # stereo, the last row
if [ "$(seen 'Stereo[ #]*<[ #]Off')" -gt "$before" ]; then type '\006'; dump 0; fi
type '\016'                              # down, round to the CPU's row
pick "Orchestra-90"
sleep 20; dump

mark "3. the Speech/Sound Cartridge: listen for I CAN TALK"
fit "Speech/Sound"
for line in \
    '10 X=&HFF00:Y=&HFF7E\r' \
    '20 POKE X+1,52:POKE X+3,63:POKE X+35,60\r' \
    '30 A$="I CAN TALK "\r' \
    '40 FOR I=1 TO LEN(A$)\r' \
    '50 IF (PEEK(Y) AND 128)=0 THEN 50\r' \
    '60 POKE Y,ASC(MID$(A$,I,1)):NEXT I\r' \
    '70 IF (PEEK(Y) AND 128)=0 THEN 70\r' \
    '80 POKE Y,13\r'; do
    type "$line"; sleep 2
done
type 'RUN\r'; sleep 10; dump

mark "4. saved to snapshot slot 3; the controller alone; slot 3 loaded"
# [Save] is left of [Load]; the page opens on the slot last chosen.
asked="$(seen 'Enter again to save over')"
type $'\x84'; sleep 1; type '\016\016\002\r'; sleep 2; dump 0
if [ "$(seen 'Enter again to save over')" -gt "$asked" ]; then type '\r'; fi
sleep 20; dump 0; type '\033'; sleep 2
fit "Disk controller"
type $'\x84'; sleep 1; type '\r'; sleep 25; dump

mark "5. Hard reset: the settings' controller again"
type '\036\016\016\016\016\r'; sleep 14; dump
mark "done"

kill "$logger" 2>/dev/null || true
wait "$logger" 2>/dev/null || true
echo "board-m14.sh: $log"
grep -aE 'board-m14 |cartridge |cart  |cart rom |rs-232 |snapshot |power |ORCHESTRA|DELUXE RS-232|DISK EXTENDED' "$log" || true
