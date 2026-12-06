#!/bin/sh
# Trace the same boot under XRoar and this core, and diff them
# (CoCo §15.2, EL §11.4, design.md §6 M2).
#
#   tools/trace/trace-coco3.sh [-ram 128|512|1024|2048] [-cpu 6309] [-fields N] [-synth]
#                              [-cart rsdos]
#
# -cart rsdos fits the RS-DOS controller in both, Disk BASIC 1.1 from
# roms/ (XRoar finds it there as disk11), with no disk (design.md §6 M7).
# -synth runs synth-rom.py's stand-in for the ROM in both, which needs no
# image of the owner's.
# The machine is XRoar's coco3 (NTSC, the 1986 GIME), or coco3h with
# -cpu 6309. Needs XRoar built headless (tools/trace/build-xroar.sh) and
# the host build's coco3-trace (build/host/coco3-trace, or COCO3_TRACE).
# The ROM comes from roms/ (PICO_COCO3_ROMS) for both, or for XRoar
# from COCO3_ROM, a clean 32 KB image, where roms/ holds one with a
# header that XRoar would load as it stands. Traces and the diff
# go to out/trace/.
set -eu

root="$(cd "$(dirname "$0")/../.." && pwd)"
xroar="${XROAR:-$root/out/xroar/src/xroar}"
ours="${COCO3_TRACE:-$root/build/host/coco3-trace}"
roms="${PICO_COCO3_ROMS:-$root/roms}"
out="$root/out/trace"
mkdir -p "$out"

ram=512; cpu=6809; fields=300; synth=0; cart=""
while [ $# -gt 0 ]; do
    case "$1" in
        -ram) ram="$2"; shift 2 ;;
        -cpu) cpu="$2"; shift 2 ;;
        -fields) fields="$2"; shift 2 ;;
        -synth) synth=1; shift ;;
        -cart) cart="$2"; shift 2 ;;
        *) echo "trace-coco3.sh: unknown argument $1" >&2; exit 2 ;;
    esac
done

[ -x "$xroar" ] || { echo "no XRoar at $xroar: tools/trace/build-xroar.sh" >&2; exit 1; }
[ -x "$ours" ] || { echo "no coco3-trace at $ours: build the host tree" >&2; exit 1; }

machine=coco3; [ "$cpu" = 6309 ] && machine=coco3h
tag="$machine-ram$ram${cart:+-$cart}"
xrom="${COCO3_ROM:-}"; orom=""
if [ "$synth" = 1 ]; then
    python3 "$root/tools/trace/synth-rom.py" "$out/synth.rom"
    xrom="$out/synth.rom"; orom="$out/synth.rom"; tag="$tag-synth"
fi
# XRoar's timeout is in emulated seconds; give it a second more than ours.
secs=$(( fields / 60 + 2 ))

# Paths go in as words of their own, spaces and all.
if [ -n "$cart" ]; then
    set -- -machine "$machine" -ram "$ram" -cart "$cart"
else
    set -- -machine "$machine" -ram "$ram" -no-machine-cart
fi
[ -z "$xrom" ] || set -- "$@" -extbas "$xrom"
"$xroar" "$@" \
    -rompath "$roms" -ram-init clear -ui null -ao null -trace \
    -timeout "$secs" > "$out/$tag.xroar" 2>&1 || true
set -- -ram "$ram" -cpu "$cpu" -fields "$fields"
[ -z "$cart" ] || set -- "$@" -cart "$cart"
[ -z "$orom" ] || set -- "$@" -rom "$orom"
"$ours" "$@" > "$out/$tag.ours" 2> "$out/$tag.screen"
python3 "$root/tools/trace/trace-diff.py" "$out/$tag.xroar" "$out/$tag.ours"
