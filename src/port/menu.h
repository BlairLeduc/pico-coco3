/* menu.h — the emulator's menu and pause (design.md §6 M8; CoCo §14;
 * EL §10).
 *
 * Core 1, with the guest parked (handoff.h's g_park): the machine is
 * core 1's for as long as either lasts, and so is the keyboard: core 1
 * polls the southbridge and takes the events itself, and the UART's from
 * core 0 (kbd_pop_uart). What the menu changes for core 0 (the volume,
 * the view, the arrows, the disks' sounds, a reset, a power-on with
 * another RAM or CPU) goes through g_ui, which core 0 applies when it has
 * the machine back (EL §2.5). The backlight and the disks are core 1's,
 * and change at once.
 *
 * The menu is a page of text drawn on the panel in the GIME's own font,
 * 40 cells by 26 rows of 8 by 12 pixels, white on blue, as the
 * missing-ROM page is: the CoCo 3's WIDTH 40, where pico-coco's is the
 * VDG's 32 in capitals. Its pages are the owner's docs/menus.md (design.md
 * §6 M15): Disks, Snapshots, Setup, Machine, About and the keys.
 */
#ifndef PICO_COCO3_MENU_H
#define PICO_COCO3_MENU_H

#include <stdbool.h>

#include "coco3.h"

/* Run the menu until it is closed. `page` is KM_PAGE_MAIN or the page a
 * function key or Alt+H asked for, which closing then returns from to
 * the guest. `alt` is whether Alt was down when it was asked for, so
 * that Alt+M closes it only as a chord. The panel is the menu's until it
 * returns; the caller then redraws the guest's picture whole. */
void menu_run(coco3_t *m, unsigned page, bool alt);

/* Pause: the guest's last picture stays, and the backlight is dimmed.
 * Any key resumes and is not typed; a modifier alone does not, nor does
 * the pause chord's own repeat. Alt+M, Alt+H and the function keys go to
 * the menu instead: returns -1 to resume, or the page, with whether Alt
 * was down in *alt. */
int pause_run(bool alt_held, bool *alt);

#endif /* PICO_COCO3_MENU_H */
