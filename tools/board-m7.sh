#!/usr/bin/env bash
# board-m7.sh — M7's check on the owner's Plus 2 W (design.md §6 M7):
# Disk Extended BASIC using a disk from the card, every screen dumped to
# the log, which goes to out/m7/<time>.log.
#
#   tools/board-m7.sh
#
# Needs on the card: Super Extended BASIC and Disk BASIC 1.1 in
# /coco/roms/; /coco/coco3.ini with the line
#     boot_disk = M7TEST.DSK
# and /coco/disks/M7TEST.DSK, an empty file (0 bytes), which DSKINI
# formats. The UART0 build is flashed, then driven over the UART
# (uart-type.sh): DSKINI0; a program SAVEd, LOADed, LISTed and RUN; the
# same at 1.79 MHz; then a reset over SWD, after which the disk's
# directory and the program must still be there, read back from the
# card. The heartbeat's disk line counts the waits for the card. Switch
# the PicoCalc on first; the Mac's display is kept awake
# (hardware-notes.md §2.7).
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
build="$root/build/uart0"

if command -v caffeinate >/dev/null 2>&1; then
    caffeinate -d -w $$ &
fi

"$root/tools/build.sh" -DPICO_COCO3_UART_PORT=0 "$build" >/dev/null
mkdir -p "$root/out/m7"
log="$root/out/m7/$(date +%Y%m%d-%H%M%S).log"
"$root/tools/uart-log.sh" 300 "$log" &
logger=$!
sleep 1
"$root/tools/flash.sh" "$build/pico-coco3.elf"
type() { "$root/tools/uart-type.sh" "$1"; }
screen() { sleep "${1:-2}"; "$root/tools/uart-screen.sh"; }

sleep 10; screen
type 'DSKINI0\r'; sleep 60; screen 1
type 'DIR\r'; screen 5
type '10 PRINT "HELLO"\r20 FOR I=1 TO 3:PRINT I*7:NEXT\r'
type 'SAVE"PROG"\r'; screen 8
type 'NEW\r'; type 'LOAD"PROG"\r'; screen 8
type 'LIST\r'; type 'RUN\r'; screen 3
type 'POKE65497,0\r'
type 'SAVE"FAST"\r'; screen 8
type 'NEW\r'; type 'LOAD"FAST"\r'; type 'RUN\r'; screen 8
type 'POKE65496,0\r'
type 'DIR\r'; screen 8

# The reset over SWD: the machine and the controller start again, and the
# disk is read back from the card.
openocd="$(command -v openocd || ls -d "$HOME"/.pico-sdk/openocd/*/openocd 2>/dev/null | sort -V | tail -n1)"
"$openocd" -s "$(dirname "$openocd")/scripts" -f interface/cmsis-dap.cfg -f target/rp2350.cfg \
    -c "adapter speed 5000" -c "init" -c "reset run" -c "exit" >/dev/null 2>&1
sleep 10
type 'DIR\r'; screen 8
type 'LOAD"PROG"\r'; type 'RUN\r'; screen 8

wait "$logger" || true
echo "board-m7.sh: $log"
grep -aE 'firmware|cartridge|disk  |boot |perf ' "$log" || true
