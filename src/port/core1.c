/* core1.c — core 1's loop (design.md §6 M5), pico-coco's cut to M5.
 *
 * Bring-up in hardware-notes.md §10's order: the southbridge, the LCD,
 * then Super Extended BASIC off the card (roms.h), with a page that says
 * what is missing when it is not there. Then the loop: present the
 * newest frame by the rows that changed (panel.h), pump the log, and
 * poll the keyboard at 30 Hz. Never sleep_us here (hardware-notes.md
 * §9.7).
 */

#include "core1.h"

#include <stdio.h>
#include <string.h>

#include "hardware/sync.h"
#include "pico/stdlib.h"

#include "dskio.h"
#include "handoff.h"
#include "kbd.h"
#include "lcd.h"
#include "log.h"
#include "menu.h"
#include "panel.h"
#include "roms.h"
#include "rtc.h"
#include "sd.h"
#include "sdcio.h"
#include "serial.h"
#include "settingsio.h"
#include "shotio.h"
#include "southbridge.h"
#include "storage.h"

extern const uint8_t gime_font[1536];

static panel_t  s_panel;
static uint16_t s_row[2][COCO3_PANEL_W];
static bool     s_dirty[COCO3_PANEL_H];
static int      s_shown = -1;   /* the pool's frame on the panel          */
static uint32_t s_next_poll;    /* the guest's keyboard                   */

/* What a screenshot came to, on a row of text_line's below the picture,
 * and until when. The guest runs on behind it. */
#define NOTE_ROW 24u
#define NOTE_US  2000000u
static bool     s_note;
static uint32_t s_note_until;

/* ---- the missing-ROM page ---------------------------------------------- */

/* A line of text in the GIME's own font, 8x12, from column 0 of a 40. */
static void text_line(unsigned row, const char *s, uint16_t fg, uint16_t bg) {
    unsigned y0 = 16u + row * 12u;
    lcd_blit_begin(0, y0, COCO3_PANEL_W, 12);
    for (unsigned r = 0; r < 12u; r++) {
        uint16_t *px = s_row[r & 1u];
        const char *p = s;
        for (unsigned c = 0; c < 40u; c++) {
            uint8_t ch = (uint8_t)(*p ? *p++ : ' ');
            uint8_t g = gime_font[(ch & 0x7Fu) * 12u + r];
            for (unsigned b = 0; b < 8u; b++) px[c * 8u + b] = (g & (0x80u >> b)) ? fg : bg;
        }
        lcd_blit_row(px, COCO3_PANEL_W);
    }
    lcd_blit_end();
}

static void rom_page(const roms_report_t *r) {
    const uint16_t white = 0xFFFFu, blue = 0x001Fu;
    lcd_fill(0, 0, COCO3_PANEL_W, COCO3_PANEL_H, blue);
    text_line(0, " PICO-COCO3", white, blue);
    text_line(2, " Super Extended Color BASIC was not", white, blue);
    text_line(3, " found:", white, blue);
    char line[48];
    snprintf(line, sizeof line, " %s.", roms_state_str(r->state));
    text_line(5, line, white, blue);
    text_line(7, " Copy the CoCo 3's 32 KB ROM image to", white, blue);
    text_line(8, " /coco/roms/ on the card, under any", white, blue);
    text_line(9, " name, and turn the PicoCalc off and", white, blue);
    text_line(10, " on again.", white, blue);
}

/* ---- the present ------------------------------------------------------- */

/* The frame's changed rows, in runs: a window is opened to the panel's
 * foot at a run's first row and closed after its last, which the
 * controller allows (the RAM write ends with CS). Rows are drawn into
 * one buffer while the other is on the wire (hardware-notes.md §4.6). */
static unsigned present(const video_frame_t *f) {
    unsigned n = panel_plan(&s_panel, f, s_dirty);
    if (!n) return 0;
    unsigned b = 0;
    bool open = false;
    for (unsigned y = 0; y < COCO3_PANEL_H; y++) {
        if (!s_dirty[y]) {
            if (open) lcd_blit_end();
            open = false;
            continue;
        }
        panel_row(&s_panel, f, y, s_row[b]);
        if (!open) {
            lcd_blit_begin(0, y, COCO3_PANEL_W, COCO3_PANEL_H - y);
            open = true;
        }
        lcd_blit_row(s_row[b], COCO3_PANEL_W);
        b ^= 1u;
    }
    if (open) lcd_blit_end();
    return n;
}

/* A frame of the pool's onto the panel. */
static void show(int i) {
    uint32_t ts = time_us_32();
    if (g_view != s_panel.view) panel_set_view(&s_panel, g_view);
    /* The monitor: `set` is this core's while the menu is up, and
     * nobody's to change after (handoff.h). */
    panel_set_video(&s_panel, g_ui.set.composite != 0u, g_ui.set.artefacts,
                    g_ui.set.artefact_red != 0u);
#if PICO_COCO3_PRESENT
    unsigned rows = present(&g_pool.buf[i]);
#else
    /* The control (design.md §6 M5): frames taken and not shown, so
     * core 0's load can be told from the presenter's. */
    unsigned rows = 0;
    (void)present;
#endif
    s_shown = i;
    uint32_t us = time_us_32() - ts;
    g_c1.presents++;
    g_c1.rows += rows;
    g_c1.busy_us += us;
    g_c1.last_us = us;
    if (us > g_c1.max_us) g_c1.max_us = us;
}

/* The keyboard, when it is due. One poll is an I2C transaction of ~4.8 ms
 * (hardware-notes.md §6.1; CoCo §11.1); it also feeds the stock MCU's
 * 2.5 s bus watchdog. */
static void poll_keys(void) {
    uint32_t now = time_us_32();
    if ((int32_t)(now - s_next_poll) < 0) return;
    s_next_poll = now + kbd_guest_poll_us();
    g_c1.key_events += g_boot.report.state == ROMS_FOUND ? kbd_poll_guest() : kbd_poll();
    uint32_t us = time_us_32() - now;
    if (us > g_c1.poll_max_us) g_c1.poll_max_us = us;
    g_c1.poll_us += us;
    g_c1.polls++;
}

/* The guest's last whole field, shown first if it is still waiting, to
 * the card (shotio.h). Keys pressed meanwhile are the guest's; the UART's,
 * which core 0 sends for a menu, are nobody's. */
static void take_shot(void) {
    int i = pool_take();
    if (i >= 0) show(i);
    if (s_shown < 0) return;
    const char *said = shotio_take(&s_panel, &g_pool.buf[s_shown], s_row, poll_keys);
    text_line(NOTE_ROW, said, 0xFFFFu, 0x001Fu);
    s_note = true;
    s_note_until = time_us_32() + NOTE_US;
    uint8_t st, c;
    while (kbd_pop_uart(&st, &c)) { }
}

/* The settings' backlight, or the panel's own where they leave it
 * (settings.h): register values step by 16, 16-240 (hardware-notes.md
 * §6). */
static void apply_backlight(settings_t *st) {
    uint8_t r[2];
    if (st->backlight) {
        (void)sb_write(SB_REG_BKL, (uint8_t)(st->backlight * 16u), NULL);
    } else if (sb_read(SB_REG_BKL, r) == SB_OK && r[1] >= 16u) {
        st->backlight = r[1] / 16u > 15u ? 15u : r[1] / 16u;
    }
}

/* The guest parked for the menu, pause or a screenshot (handoff.h): the
 * machine and the keyboard are core 1's until PARK_NONE goes back; then
 * the guest's picture is drawn again whole, but after a screenshot, which
 * leaves it there. */
static void serve_park(void) {
    uint8_t why = g_park.why;
    if (why == PARK_NONE) return;
    __dmb();
    coco3_t *m = (coco3_t *)g_park.m;
    if (why == PARK_POWER) {
        /* Alt+O: the settings' cartridges off the card into the pool,
         * which the power-on registers; without a card, those in it
         * stay (design.md §6 M13). */
        if (sd_present() && storage_mount() == 0) {
            const char *err = carts_from_card(&g_boot.port, &g_ui.set, &g_boot.report);
            if (err) settingsio_fail("cart", err);
            sdcio_port(&g_boot.port, &g_ui.set);
            storage_unmount();
        }
        g_ui.power = true;
    } else if (why == PARK_MENU) {
        menu_run(m, g_park.page, g_park.alt);
    } else if (why == PARK_SHOT) {
        take_shot();
    } else {
        bool alt;
        int page = pause_run(g_park.alt, &alt);
        if (page >= 0) menu_run(m, (unsigned)page, alt);
    }
    if (why != PARK_SHOT) panel_invalidate(&s_panel);
    kbd_handoff();
    __dmb();
    g_park.why = PARK_NONE;
}

void core1_main(void) {
    g_c1.start_us = time_us_32();

    /* 1. The southbridge first: a dead bus is the first thing to know
     *    about (hardware-notes.md §10). */
    g_c1.i2c_hz = sb_init();
    uint8_t r[2];
    if (sb_read(SB_REG_VER, r) == SB_OK) {
        g_c1.sb_version = r[1];
        if (kbd_probe_pkb2(r[1])) log_core1("  keyboard     : PKB2 native guest input\n");
    }

    /* 2. The LCD. lcd_init busy-waits through the panel's reset rather
     *    than sleeping, as nothing on core 1 sleeps (hardware-notes.md
     *    §9.7). */
    uint32_t t0 = time_us_32();
    g_c1.spi_hz = lcd_init();
    g_c1.lcd_us = time_us_32() - t0;
    panel_init(&s_panel);
    /* The RS-232 pak's UART, its interrupt on this core (serial.h). */
    serial_init();

    /* 3. The ROMs; then the settings (settingsio.h), the cartridges they
     *    name, straight into the machine's pool, which coco3_init leaves
     *    (carts.h), and with Disk BASIC the disks (dskio.h). */
    roms_load(g_boot.rom, g_boot.disk_rom, &g_boot.report);
    if (g_boot.report.state != ROMS_FOUND) rom_page(&g_boot.report);
    if (sd_present() && storage_mount() == 0) {
        settingsio_load(&g_ui.set);
        if (g_boot.report.state == ROMS_FOUND) {
            const char *err = carts_from_card(&g_boot.port, &g_ui.set, &g_boot.report);
            if (err) settingsio_fail("cart", err);
        }
        /* A CoCo SDC mounts its own (sdcio.h). */
        if (g_boot.report.state == ROMS_FOUND && g_boot.report.img_found[CART_IMG_DISK] &&
            !carts_has(&g_boot.port, CART_SDC))
            g_boot.disks_in = dskio_boot(&g_ui.set);
        storage_unmount();
    } else {
        settingsio_none(&g_ui.set);
    }
    apply_backlight(&g_ui.set);

    /* 4. The time, for a SmartWatch (rtc.h). */
    (void)rtc_init();

    /* 5. The keys held through the power-on, for the guest's first field. */
    if (g_boot.report.state == ROMS_FOUND) kbd_handoff();

    g_boot.ready_us = time_us_32();
    __dmb();
    g_c1.ready = true;

    s_next_poll = time_us_32();
    for (;;) {
        int i = pool_take();
        if (i >= 0) show(i);

        serve_park();
        if (s_note && (int32_t)(time_us_32() - s_note_until) >= 0) {
            s_note = false;
            panel_invalidate(&s_panel);
        }
        /* The disks' changes back to the card once the drives are quiet
         * (dskio.h). After serve_park, on the same core: never while the
         * menu, which serve_park runs, has the card. */
        dskio_idle();
        /* The CoCo SDC's commands, likewise. */
        sdcio_poll();
        rtc_poll();
        log_pump();
        serial_pump();

        poll_keys();

        if (i < 0) busy_wait_us_32(20);
    }
}
