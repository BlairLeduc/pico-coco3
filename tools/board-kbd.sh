#!/usr/bin/env bash
# board-kbd.sh — what the keyboard polls take from core 1, and the frames
# left to it (hardware-notes.md §6.4), on the owner's Plus 2 W with PKB2.
#
#   tools/board-kbd.sh before.elf after.elf    # out/kbd/<n>-<dir>-<time>.log
#
# Each image is flashed, then driven over the UART: BASIC idle at its
# prompt, the whole text screen changing colour every time round a loop,
# and 80 columns scrolling, both at 1.79 MHz, 20 s each. Name the images
# in turn (a b a b) to tell the change from the drift of a sitting. Touch
# no key while it runs. Build them with -DPICO_COCO3_UART_PORT=0. The ROM
# must be in /coco/roms/ and the PicoCalc switched on.
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
[ $# -gt 0 ] || { sed -n '2,13p' "$0" | sed 's/^# \{0,1\}//'; exit 2; }

if command -v caffeinate >/dev/null 2>&1; then
    caffeinate -d -w $$ &
fi

n=0
for elf in "$@"; do
    n=$((n + 1))
    log="$root/out/kbd/$n-$(basename "$(dirname "$elf")")-$(date +%Y%m%d-%H%M%S).log"
    "$root/tools/uart-log.sh" 115 "$log" &
    logger=$!
    sleep 1
    # No capture means another session has the port, and the board with it:
    # stop before the flash, not after.
    [ -e "$log" ] && kill -0 "$logger" 2>/dev/null || { echo "board-kbd.sh: no capture; nothing flashed" >&2; exit 1; }
    "$root/tools/flash.sh" "$elf" >/dev/null 2>&1 || { echo "board-kbd.sh: flash failed" >&2; kill "$logger"; exit 1; }
    sleep 12; "$root/tools/uart-screen.sh"
    echo "== idle" >>"$log"; sleep 20
    "$root/tools/uart-type.sh" 'POKE65497,0\r10 CLSRND(8):GOTO10\rRUN\r'
    echo "== cls" >>"$log"; sleep 20
    "$root/tools/uart-type.sh" '\033'
    "$root/tools/uart-type.sh" 'NEW\rWIDTH80\r10 PRINT"PICO-COCO3 ";:GOTO10\rRUN\r'
    echo "== scroll" >>"$log"; sleep 20
    "$root/tools/uart-type.sh" '\033'
    wait "$logger" || true
    echo "board-kbd.sh: $log"
    grep -aE '^==|keyboard  |present  ' "$log" || true
done
