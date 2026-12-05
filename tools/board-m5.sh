#!/usr/bin/env bash
# board-m5.sh — M5's measurement on the owner's Plus 2 W (design.md §6 M5):
# core 0's load at 0.89 and 1.79 MHz with the presenter on, and with it
# off as the control, in one sitting, each log to a file.
#
#   tools/board-m5.sh                  # both builds, out/m5/<build>-<time>.log
#   tools/board-m5.sh build/uart0      # one
#
# Each build is flashed, BASIC is left at its prompt, then driven over the
# UART (uart-type.sh): a GOTO loop at 0.89 MHz, the same after the
# double-speed poke, then 80 columns scrolling at 1.79 MHz; 20 s each,
# four heartbeats. Needs the ROM in /coco/roms/ on the card. Switch the
# PicoCalc on first; the Mac's display is kept awake (hardware-notes.md
# §2.7).
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
builds=("$@")
[ ${#builds[@]} -gt 0 ] || builds=(build/uart0 build/nopresent)

if command -v caffeinate >/dev/null 2>&1; then
    caffeinate -d -w $$ &
fi

for b in "${builds[@]}"; do
    case "$b" in
        *nopresent) opts=(-DPICO_COCO3_UART_PORT=0 -DPICO_COCO3_PRESENT=OFF) ;;
        *)          opts=(-DPICO_COCO3_UART_PORT=0) ;;
    esac
    "$root/tools/build.sh" "${opts[@]}" "$root/$b" >/dev/null
    log="$root/out/m5/$(basename "$b")-$(date +%Y%m%d-%H%M%S).log"
    "$root/tools/uart-log.sh" 140 "$log" &
    logger=$!
    sleep 1
    "$root/tools/flash.sh" "$root/$b/pico-coco3.elf"
    sleep 20; "$root/tools/uart-screen.sh"
    sleep 20
    "$root/tools/uart-type.sh" '10 GOTO 10\rRUN\r'; sleep 20
    "$root/tools/uart-type.sh" '\033'
    "$root/tools/uart-type.sh" 'POKE65497,0\rRUN\r'; sleep 20
    "$root/tools/uart-type.sh" '\033'
    "$root/tools/uart-type.sh" 'WIDTH80\r10 PRINT"PICO-COCO3 ";:GOTO10\rRUN\r'; sleep 20
    "$root/tools/uart-type.sh" '\033'
    wait "$logger" || true
    echo "board-m5.sh: $log"
    grep -aE 'firmware|rom  |boot |perf |present ' "$log" || true
done
