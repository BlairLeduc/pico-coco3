---
name: board-runs
description: Run, flash and log the firmware on the PicoCalc through the Debug Probe (SWD and UART); the tools/board-*.sh scripts for each milestone's device checks.
---

# Running on the board

Keep the Mac's display awake while the Debug Probe is in use
(`caffeinate -d`): a sleeping display wedges the probe (HW §2.7). Logs land
in `out/board/`.

```sh
# hardware: the Debug Probe's SWD and UART, the Mac's display kept awake
tools/board-run.sh                   # build, flash and log the skeleton, 60 s
tools/board-run.sh bench 120         # the bench image, 120 s; out/board/*.log
tools/board-m5.sh                    # core 0's load, the presenter on and off
tools/board-view.sh                  # the panel's views, WIDTH 80 left on screen
tools/board-m6.sh                    # core 0: 512 KB PSRAM, 128 KB SRAM, presenter off
tools/board-m8.sh                    # the menu over the UART (RS opens it), a SOUND, the HD6309
tools/board-m9.sh                    # NitrOS-9 on both CPUs, core 0's load under its workloads
tools/board-m11.sh                   # the same in 2 MB, set from Setup
tools/board-m12.sh                   # snapshots: save and load in 512 KB and 2 MB, across machines
tools/board-m13.sh                   # the port from Setup: a Multi-Pak, the SmartWatch, a test pak
tools/board-m14.sh                   # the RS-232 pak (RS232_PORT=/dev/cu.usbserial-*), Orchestra-90, SSC
tools/board-kbd.py a.elf b.elf      # the keyboard polls and dropped frames of two images, over SWD, no UART
tools/build.sh -DPICO_COCO3_PRESENT=OFF build/control   # core 1 draws nothing
# or by hand:
tools/uart-log.sh 60 out/m0/run.log &
tools/flash.sh build/uart0/pico-coco3.elf
```
