#!/usr/bin/env bash
# uart-screen.sh — ask the firmware for the guest's screen as text
# (design.md §6 M5). From pico-coco.
#
#   tools/uart-log.sh 10 out/screen.log &
#   tools/uart-screen.sh
#
# Sends FS (0x1C), which no key sends; core 0 logs the screen's text as
# the GIME shows it (dump_screen in src/port/core0.c, coco3_text_row):
# BASIC's 32 columns, its WIDTH 40 and 80, or a NitrOS-9 window, and
# nothing in a graphics mode. Start uart-log.sh first: this only writes.
set -euo pipefail
UART_TYPE_DELAY=0 exec "$(dirname "$0")/uart-type.sh" '\034'
