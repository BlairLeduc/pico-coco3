#!/usr/bin/env bash
# board-m11.sh — M11's check on the owner's Plus 2 W (design.md §6 M11):
# the RAM set to 2 MB from Setup, then NitrOS-9 Level 2 booted from the
# card on the MC6809E and on the HD6309, with board-m9.sh's workloads and
# core 0's load logged, so the two logs compare. The log goes to
# out/m11/os9-2mb-<time>.log.
#
#   tools/board-m11.sh
#
# Needs board-m9.sh's card: the ROMs in /coco/roms/, Disk BASIC 1.1 among
# them, and NitrOS-9 3.3.0's two Level 2 boot disks in /coco/disks/ under
# their release names (tools/fetch-os9.sh). Nothing is saved to
# /coco/coco3.ini; the machine is left an MC6809E in 512 KB.
#
# The memory workload differs from M9's in one way: each SLEEP takes 56k
# (`#56k`), 448k in all, more than the first 512 KB has free, so the
# utilities loaded after it land above 512 KB, and MFREE shows the 2 MB
# (1952k free at boot on the 6809, 1960k on the 6309, as test_os9 has it).
#
# Over the UART (core0.c, menu.c): RS opens the menu, FS dumps the page
# or the guest's screen, ^P ^N ^B ^F are Up, Down, Left and Right, CR is
# Enter, ESC is Esc, \x83 is F3. Setup's cursor starts on the CPU's row
# each time Setup is entered. Switch the PicoCalc on first; the Mac's display is
# kept awake (hardware-notes.md §2.7).
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
build="$root/build/uart0"

if command -v caffeinate >/dev/null 2>&1; then
    caffeinate -d -w $$ &
fi

"$root/tools/build.sh" -DPICO_COCO3_UART_PORT=0 "$build" >/dev/null
mkdir -p "$root/out/m11"
log="$root/out/m11/os9-2mb-$(date +%Y%m%d-%H%M%S).log"
"$root/tools/uart-log.sh" 900 "$log" &
logger=$!
sleep 1
"$root/tools/flash.sh" "$build/pico-coco3.elf"
type() { LC_ALL=C "$root/tools/uart-type.sh" "$1"; }
dump() { sleep "${1:-1}"; UART_TYPE_DELAY=0 "$root/tools/uart-type.sh" '\034'; sleep 2; }
mark() { echo "board-m11.sh: $1"; printf '  board-m11    : %s\n' "$1" >> "$log"; }

# board-m9.sh's: the disk whose name starts with $1 into drive 0.
pick_disk() {
    type $'\x83'; dump
    local page moves
    page="$(LC_ALL=C awk '/#PICO-COCO3:#DISKS/ { n = 0; delete r } /^  \|/ { r[n++] = $0 } END { for (i = 0; i < n; i++) print r[i] }' "$log")"
    moves="$(printf '%s\n' "$page" | LC_ALL=C awk -v want="$1" '
        /#\/coco\/disks/ { on = 1; i = 0; next }
        /\[Eject\]/ { on = 0 }
        on { sub(/^  \|/, ""); if (substr($0, 1, 1) == "#") cur = i;
             name = $0; gsub(/#/, " ", name); sub(/^ +/, "", name);
             if (index(name, want) == 1) at = i; i++ }
        END { if (at == "" || cur == "") print "none"; else print at - cur }')"
    if [ "$moves" = none ]; then
        mark "no $1 on the Disks page"
        type '\033'
        return 1
    fi
    local k=$moves
    while [ "$k" -gt 0 ]; do type '\016'; k=$((k - 1)); done
    while [ "$k" -lt 0 ]; do type '\020'; k=$((k + 1)); done
    type '\r'; dump
    type '\033'; sleep 1
}

boot_os9() {
    type 'DOS\r'; sleep 45; dump
    type "$(date '+%Y/%m/%d %H:%M:%S')\r"; sleep 5
    type 'tmode pau=0\r'; dump 3
}

cmd() { type "$1\r"; sleep "${2:-6}"; }

workloads() {
    mark "$1: idle at the shell"; cmd 'mfree' 3; dump; sleep 17
    mark "$1: disasm"; cmd 'disasm -m krn' 10; dump 0; sleep 10; type '\005'; sleep 3
    mark "$1: memory"
    for _ in 1 2 3 4 5 6 7 8; do cmd 'sleep 30000 #56k&' 6; done
    for u in asm dcheck ded disasm debug backup; do cmd "load $u" 8; done
    cmd 'mfree' 3; dump
    cmd 'ident -s -m asm' 4; cmd 'ident -s -m backup' 4; dump; sleep 2
    mark "$1: dcheck"; cmd 'dcheck /d0' 30; dump
    mark "$1: done"
}

# Setup (the menu's third row, under Snapshots since M12), from the CPU's row to the RAM's, and
# Right twice: 512 KB to 2 MB. Then Hard reset, two rows below Setup.
sleep 14; dump
type '\036\016\016\r'; type '\016\006\006'; dump
type '\033\016\016\r'; sleep 12; dump
mark "2 MB: BASIC"
if pick_disk nos96809l2v030300coco3_40d; then
    boot_os9
    workloads "MC6809E, 2 MB"
fi

# Setup's CPU to the HD6309, Hard reset; the RAM stays 2 MB.
type '\036\016\016\r\006'; dump; type '\033\016\016\r'; sleep 12; dump
if pick_disk nos96309l2v030300coco3_40d; then
    boot_os9
    workloads "HD6309, 2 MB"
fi

# Back to the MC6809E in 512 KB, with BASIC.
type '\036\016\016\r\006\016\002\002'; dump; type '\033\016\016\r'; sleep 12; dump

kill "$logger" 2>/dev/null || true
wait "$logger" 2>/dev/null || true
echo "board-m11.sh: $log"
grep -aE 'board-m11 |guest |power |disk  |perf |present |heartbeat' "$log" || true
