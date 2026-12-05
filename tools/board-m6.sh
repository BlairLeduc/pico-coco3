#!/usr/bin/env bash
# board-m6.sh — M6's measurement on the owner's Plus 2 W (design.md §6 M6):
# core 0's load with the guest's 512 KB in PSRAM, against 128 KB in SRAM
# as the control and PSRAM with the presenter off, in one sitting, each
# log to a file.
#
#   tools/board-m6.sh                  # all three, out/m6/<build>-<time>.log
#   tools/board-m6.sh build/uart0      # one
#
# Each build is flashed, BASIC is left at its prompt, then driven over the
# UART (uart-type.sh), 20 s each, four heartbeats: a GOTO loop at 0.89 MHz;
# the same at 1.79 MHz; 80 columns scrolling; HSCREEN 2 drawn on by
# random lines (the picture fetched from the high banks); and a walk over
# 32 banks mapped in turn at $4000 by the MMU, touching a byte in 64 of
# each (in 128 KB they fold onto 8). Super Extended BASIC reads a keyword
# run on to a variable's letter or an &H literal's digits as part of
# them (?SN ERROR), so those keep their spaces; typing the long lines at
# 4 characters a second fills most of the 280 s capture. Needs the ROM in /coco/roms/ on the
# card. Switch the PicoCalc on first; the Mac's display is kept awake
# (hardware-notes.md §2.7).
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
builds=("$@")
[ ${#builds[@]} -gt 0 ] || builds=(build/uart0 build/sram128 build/nopresent)

if command -v caffeinate >/dev/null 2>&1; then
    caffeinate -d -w $$ &
fi

for b in "${builds[@]}"; do
    case "$b" in
        *nopresent) opts=(-DPICO_COCO3_UART_PORT=0 -DPICO_COCO3_RAM_K=512 -DPICO_COCO3_PRESENT=OFF) ;;
        *sram128)   opts=(-DPICO_COCO3_UART_PORT=0 -DPICO_COCO3_RAM_K=128 -DPICO_COCO3_PRESENT=ON) ;;
        *)          opts=(-DPICO_COCO3_UART_PORT=0 -DPICO_COCO3_RAM_K=512 -DPICO_COCO3_PRESENT=ON) ;;
    esac
    "$root/tools/build.sh" "${opts[@]}" "$root/$b" >/dev/null
    log="$root/out/m6/$(basename "$b")-$(date +%Y%m%d-%H%M%S).log"
    "$root/tools/uart-log.sh" 280 "$log" &
    logger=$!
    sleep 1
    "$root/tools/flash.sh" "$root/$b/pico-coco3.elf"
    sleep 20; "$root/tools/uart-screen.sh"
    sleep 15
    "$root/tools/uart-type.sh" '10 GOTO 10\rRUN\r'; sleep 20
    "$root/tools/uart-type.sh" '\033'
    "$root/tools/uart-type.sh" 'POKE65497,0\rRUN\r'; sleep 20
    "$root/tools/uart-type.sh" '\033'
    "$root/tools/uart-type.sh" 'WIDTH80\r10 PRINT"PICO-COCO3 ";:GOTO10\rRUN\r'; sleep 20
    "$root/tools/uart-type.sh" '\033'
    "$root/tools/uart-type.sh" 'WIDTH32\rNEW\r10 HSCREEN2\r20 HCOLOR RND(15):HLINE(RND(320)-1,RND(192)-1)-(RND(320)-1,RND(192)-1),PSET:GOTO20\rRUN\r'; sleep 20
    "$root/tools/uart-type.sh" '\033'
    "$root/tools/uart-type.sh" 'HSCREEN0\rNEW\r10 FORB=0TO55:IF B AND 8 THEN 30\r20 POKE&HFFA2,B:FORA=&H4000 TO &H5FFF STEP 128:POKEA,PEEK(A)+1AND255:NEXT\r30 NEXT:POKE&HFFA2,&H3A:GOTO10\rRUN\r'; sleep 20
    "$root/tools/uart-type.sh" '\033'
    "$root/tools/uart-type.sh" 'POKE&HFFA2,&H3A\r'
    "$root/tools/uart-screen.sh"
    wait "$logger" || true
    echo "board-m6.sh: $log"
    grep -aE 'firmware|psram|guest |rom  |boot |perf |present ' "$log" || true
done
