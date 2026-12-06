#!/usr/bin/env bash
# board-m9.sh — M9's check on the owner's Plus 2 W (design.md §6 M9):
# NitrOS-9 Level 2 booted from the card on the MC6809E and then on the
# HD6309, in 512 KB of PSRAM, and core 0's load logged at the shell and
# under work. The log goes to out/m9/os9-<time>.log.
#
#   tools/board-m9.sh
#
# Needs the card of M7 and M8 (the ROMs in /coco/roms/, Disk BASIC 1.1
# among them) and NitrOS-9 3.3.0's two Level 2 boot disks in
# /coco/disks/ under their release names, as tools/fetch-os9.sh writes
# them: nos96809l2v030300coco3_40d_1.dsk and nos96309l2v030300coco3_40d_1.dsk.
#
# Each disk is put in drive 0 from the Disks page (F3): the page is
# dumped, and the script counts the rows from the highlighted entry to the
# disk's. Nothing is saved to /coco/coco3.ini; the machine is left an
# MC6809E. For each CPU, about 20 s of each workload, each heartbeat's
# five seconds logged:
#
#   idle      the shell's prompt
#   disasm    DISASM of the kernel in memory to the window: the CPU and
#             the 80-column window scrolling
#   memory    eight SLEEPs in the background and utilities loaded, MFREE
#             (each typed with the drive idle: the controller halts the
#             CPU while a sector moves, and keys typed then are lost)
#   dcheck    DCHECK of the boot disk: the disk's tracks served from the
#             card, the guest parked between fields (design.md §6 M7)
#
# Over the UART (core0.c, menu.c): RS opens the menu, FS dumps the page
# or the guest's screen, ^P ^N are Up and Down, CR is Enter, ESC is Esc,
# \x83 is F3. Switch the PicoCalc on first; the Mac's display is kept
# awake (hardware-notes.md §2.7).
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
build="$root/build/uart0"

if command -v caffeinate >/dev/null 2>&1; then
    caffeinate -d -w $$ &
fi

"$root/tools/build.sh" -DPICO_COCO3_UART_PORT=0 "$build" >/dev/null
mkdir -p "$root/out/m9"
log="$root/out/m9/os9-$(date +%Y%m%d-%H%M%S).log"
"$root/tools/uart-log.sh" 900 "$log" &
logger=$!
sleep 1
"$root/tools/flash.sh" "$build/pico-coco3.elf"
type() { LC_ALL=C "$root/tools/uart-type.sh" "$1"; }
dump() { sleep "${1:-1}"; UART_TYPE_DELAY=0 "$root/tools/uart-type.sh" '\034'; sleep 2; }
mark() { echo "board-m9.sh: $1"; printf '  board-m9     : %s\n' "$1" >> "$log"; }

# The disk whose name starts with $1 into drive 0, from the Disks page:
# the rows between the folder's title and [Eject], the highlighted one
# starting with '#'.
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

# DOS, and the date at SETIME's prompt; the shell's prompt dumped.
boot_os9() {
    type 'DOS\r'; sleep 45; dump
    type "$(date '+%Y/%m/%d %H:%M:%S')\r"; sleep 5
    type 'tmode pau=0\r'; dump 3
}

# The controller halts the CPU while a sector moves, and keys typed then
# are lost, as on a real CoCo: each command is typed with the drive idle,
# and the next waits out the disk work it starts (`settle` seconds).
cmd() { type "$1\r"; sleep "${2:-6}"; }

workloads() {
    mark "$1: idle at the shell"; sleep 20
    mark "$1: disasm"; cmd 'disasm -m krn' 10; dump 0; sleep 10; type '\005'; sleep 3
    mark "$1: memory"
    for _ in 1 2 3 4 5 6 7 8; do cmd 'sleep 30000&' 6; done
    for u in asm dcheck ded disasm debug backup; do cmd "load $u" 8; done
    cmd 'mfree' 3; dump; sleep 5
    mark "$1: dcheck"; cmd 'dcheck /d0' 30; dump
    mark "$1: done"
}

sleep 14; dump
if pick_disk nos96809l2v030300coco3_40d; then
    boot_os9
    workloads "MC6809E"
fi

# Setup's CPU to the HD6309, and Hard reset; the drive keeps its disk.
type '\036\016\016\r\006'; type '\033\016\016\r'; sleep 12; dump
if pick_disk nos96309l2v030300coco3_40d; then
    boot_os9
    workloads "HD6309"
fi

# Back to the MC6809E, with BASIC.
type '\036\016\016\r\006'; type '\033\016\016\r'; sleep 12; dump

kill "$logger" 2>/dev/null || true
wait "$logger" 2>/dev/null || true
echo "board-m9.sh: $log"
grep -aE 'board-m9 |guest |disk  |perf |present |heartbeat' "$log" || true
