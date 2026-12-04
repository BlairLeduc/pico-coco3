#!/usr/bin/env bash
# board-run.sh — build, flash and log in one step: the device check of a
# milestone on the owner's Plus 2 W through the Debug Probe
# (hardware-notes.md §2.7; CLAUDE.md: write the numbers to a file).
#
#   tools/board-run.sh                  # the skeleton's image, 60 s of log
#   tools/board-run.sh bench 120        # the bench image, 120 s
#   tools/board-run.sh pico-coco3 0     # until Ctrl-C
#
# Builds the UART0 variant (build/uart0, the Plus 2 W's DS3231 holds
# GP4/GP5) if anything changed, starts the UART capture first so the
# banner is in it, flashes over SWD, waits, and prints the lines that
# matter. The log goes to out/board/<image>-<date>-<time>.log. The Mac's
# display is kept awake throughout: a sleeping display wedges the probe
# (hardware-notes.md §2.7). Switch the PicoCalc on first.
set -euo pipefail

image="${1:-pico-coco3}"
secs="${2:-60}"
case "$image" in
    pico-coco3|skeleton) image=pico-coco3 ;;
    bench|pico-coco3-bench) image=pico-coco3-bench ;;
    *) echo "board-run.sh: image is pico-coco3 or bench, not $image" >&2; exit 2 ;;
esac

root="$(cd "$(dirname "$0")/.." && pwd)"
build="$root/build/uart0"
log="$root/out/board/$image-$(date +%Y%m%d-%H%M%S).log"

# Keep the display awake for as long as this script runs (macOS only).
if command -v caffeinate >/dev/null 2>&1; then
    caffeinate -d -w $$ &
fi

if [ -f "$build/CMakeCache.txt" ]; then
    "$root/tools/build.sh" "$build" >/dev/null
else
    "$root/tools/build.sh" -DPICO_COCO3_UART_PORT=0 "$build" >/dev/null
fi
echo "board-run.sh: built $build/$image.elf"

# The capture runs a little longer than the wait, so the last lines land.
cap=$(( secs > 0 ? secs + 5 : 0 ))
"$root/tools/uart-log.sh" "$cap" "$log" &
logger=$!
trap 'kill "$logger" 2>/dev/null || true' INT TERM
sleep 1

"$root/tools/flash.sh" "$build/$image.elf"

wait "$logger" || true

echo
echo "board-run.sh: $log"
# The banner, and the lines each image reports by. -a: the capture often
# starts with NUL bytes from the UART, and grep would call the log binary.
grep -aE 'pico-coco3 —|clocks|flash, core|firmware|WARNING|psram pass|bench ' "$log" || {
    echo "board-run.sh: nothing recognisable in the log; is the probe's UART on GP2/GP3?" >&2
    exit 1
}
if grep -aqE 'FAILED|NOT =|WARNING' "$log"; then
    echo "board-run.sh: FAILED, see above" >&2
    exit 1
fi
echo "board-run.sh: ok"
