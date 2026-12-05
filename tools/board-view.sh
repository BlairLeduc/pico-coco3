#!/usr/bin/env bash
# board-view.sh — the panel's views measured on the owner's Plus 2 W
# (panel.h, design.md §6 M5): 80 columns scrolling at 1.79 MHz, 20 s in
# each view, averaged, sub-pixel RGB, sub-pixel BGR and averaged again,
# stepped by GS over the UART; then the scroll stopped and LISTed, the
# board left in WIDTH 80 for the views to be compared by eye (Alt+V).
# The log goes to out/m5/view-<time>.log. Switch the PicoCalc on first.
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
if command -v caffeinate >/dev/null 2>&1; then
    caffeinate -d -w $$ &
fi
"$root/tools/build.sh" -DPICO_COCO3_UART_PORT=0 "$root/build/uart0" >/dev/null
log="$root/out/m5/view-$(date +%Y%m%d-%H%M%S).log"
"$root/tools/uart-log.sh" 130 "$log" &
logger=$!
sleep 1
"$root/tools/flash.sh" "$root/build/uart0/pico-coco3.elf"
sleep 15
"$root/tools/uart-type.sh" 'POKE65497,0\rWIDTH80\r10 PRINT"PICO-COCO3 SUB-PIXEL TEST ";:GOTO10\rRUN\r'
sleep 20
for _ in 1 2 3; do
    UART_TYPE_DELAY=0 "$root/tools/uart-type.sh" '\035'
    sleep 20
done
"$root/tools/uart-type.sh" '\033'
"$root/tools/uart-type.sh" 'LIST\r'
wait "$logger" || true
echo "board-view.sh: $log"
grep -aE 'uart  |perf |present ' "$log" || true
