#!/bin/sh
# Trace the same boot under XRoar and this core, and diff them
# (CoCo §15.2, EL §11.4, design.md §6 M2).
#
#   tools/trace/trace-coco3.sh [-ram 128|512|1024|2048] [-cpu 6309] [-gime 1986|1987] [-fields N] [-synth] [-from PC]
#                              [-cart rsdos|orch90 | -cart-rom FILE | -gmc FILE] [-mpi SWITCH [-mpi-rsdos SLOT]]
#
# -cart rsdos fits the RS-DOS controller in both, Disk BASIC 1.1 from
# roms/ (XRoar finds it there as disk11), with no disk (design.md §6 M7).
# -cart orch90 fits the Orchestra-90: XRoar's of that name, and here its
# ROM, roms/orch90.rom, which the port knows by its SHA-1 (design.md §6
# M14).
# -gmc fits FILE as a Games Master Cartridge in both (design.md §6 M22),
# such as tools/make-test-gmc.py's; -cart-rom as a ROM pak.
# -from PC (four hex digits) compares from each trace's first instruction
# there: a pak's own code, since the two take the interrupts pending as
# BASIC first unmasks them in another order where a pak starts itself.
# -mpi fits a Multi-Pak in both, its switch at SWITCH, 1 to 4 (XRoar's
# -mpi-slot, 0 to 3), and -mpi-rsdos the controller in its slot SLOT
# (design.md §6 M13).
# -synth runs synth-rom.py's stand-in for the ROM in both, which needs no
# image of the owner's.
# The machine is XRoar's coco3 (NTSC), or coco3h with -cpu 6309, with the
# 1987 GIME, or the 1986 with -gime 1986. Needs XRoar built headless (tools/trace/build-xroar.sh) and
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

ram=512; cpu=6809; gime=1987; fields=300; synth=0; cart=""; mpi=""; mpi_rsdos=""; pak=""; ptype=rom; from=""
while [ $# -gt 0 ]; do
    case "$1" in
        -ram) ram="$2"; shift 2 ;;
        -cpu) cpu="$2"; shift 2 ;;
        -gime) gime="$2"; shift 2 ;;
        -fields) fields="$2"; shift 2 ;;
        -synth) synth=1; shift ;;
        -cart) cart="$2"; shift 2 ;;
        -cart-rom) pak="$2"; shift 2 ;;
        -gmc) pak="$2"; ptype=gmc; shift 2 ;;
        -from) from="$2"; shift 2 ;;
        -mpi) mpi="$2"; shift 2 ;;
        -mpi-rsdos) mpi_rsdos="$2"; shift 2 ;;
        *) echo "trace-coco3.sh: unknown argument $1" >&2; exit 2 ;;
    esac
done

[ -x "$xroar" ] || { echo "no XRoar at $xroar: tools/trace/build-xroar.sh" >&2; exit 1; }
[ -x "$ours" ] || { echo "no coco3-trace at $ours: build the host tree" >&2; exit 1; }

machine=coco3; [ "$cpu" = 6309 ] && machine=coco3h
tag="$machine-gime$gime-ram$ram${cart:+-$cart}${mpi:+-mpi$mpi}${mpi_rsdos:+-rsdos$mpi_rsdos}${pak:+-pak$ptype}"
xrom="${COCO3_ROM:-}"; orom=""
if [ "$synth" = 1 ]; then
    tag="$tag-synth"; xrom="$out/$tag.rom"; orom="$xrom"
    python3 "$root/tools/trace/synth-rom.py" "$xrom"
fi
# XRoar's timeout is in emulated seconds; give it a second more than ours.
secs=$(( fields / 60 + 2 ))

# Paths go in as words of their own, spaces and all.
if [ -n "$mpi" ]; then
    set -- -machine "$machine" -ram "$ram"
    # The pak's profile first, then the Multi-Pak's, which -mpi-load-cart
    # fills (XRoar's xroar.c).
    [ -z "$pak" ] || set -- "$@" -cart pak -cart-type "$ptype" -cart-rom "$pak" -cart-autorun
    set -- "$@" -cart mpi -mpi-slot $(( mpi - 1 ))
    [ -z "$pak" ] || set -- "$@" -mpi-load-cart 0=pak
    [ -z "$mpi_rsdos" ] || set -- "$@" -mpi-load-cart "$(( mpi_rsdos - 1 ))=rsdos"
elif [ -n "$pak" ]; then
    set -- -machine "$machine" -ram "$ram" -cart pak -cart-type "$ptype" -cart-rom "$pak" -cart-autorun
elif [ -n "$cart" ]; then
    set -- -machine "$machine" -ram "$ram" -cart "$cart"
else
    set -- -machine "$machine" -ram "$ram" -no-machine-cart
fi
[ -z "$xrom" ] || set -- "$@" -extbas "$xrom"
# After -machine, whose profile it changes.
set -- "$@" -vdg-type "gime$gime"
"$xroar" "$@" \
    -rompath "$roms" -ram-init clear -ui null -ao null -trace \
    -timeout "$secs" > "$out/$tag.xroar" 2>&1 || true
set -- -ram "$ram" -cpu "$cpu" -gime "$gime" -fields "$fields"
if [ "$cart" = orch90 ]; then
    set -- "$@" -cart-rom "$roms/orch90.rom"
elif [ -n "$cart" ]; then
    set -- "$@" -cart "$cart"
fi
if [ "$ptype" = gmc ]; then set -- "$@" -gmc "$pak"
elif [ -n "$pak" ]; then set -- "$@" -cart-rom "$pak"; fi
[ -z "$mpi" ] || set -- "$@" -mpi "$mpi"
[ -z "$mpi_rsdos" ] || set -- "$@" -mpi-rsdos "$mpi_rsdos"
[ -z "$orom" ] || set -- "$@" -rom "$orom"
"$ours" "$@" > "$out/$tag.ours" 2> "$out/$tag.screen"
python3 "$root/tools/trace/trace-diff.py" "$out/$tag.xroar" "$out/$tag.ours" ${from:+"$from"}
