/* test_video_oracle.c — the GIME's picture against XRoar's (video.h,
 * design.md §6 M4).
 *
 * For each scene, the same RAM and the same register writes go to our
 * machine and to XRoar 1.13's GIME (xroar_gime.h), both run three
 * fields, and every line of the last whole field is compared tick for
 * tick: our line, drawn by video_render, against the 640 ticks of
 * XRoar's centred on its active area. The scenes cover the GIME's
 * graphics at every HRES and CRES, its text with and without attributes,
 * LPR, LPF, VSC, the offsets and HVEN, 50 Hz, the border and the palette,
 * and the CoCo 1/2's text, semigraphics and graphics by the VDG's bits,
 * CSS, the SAM's V and F. The scenes are still: a register written in
 * the middle of a line is not split here (XRoar's is; design.md §6 M4).
 * What real chips do otherwise than XRoar (design.md §7) is test_video's:
 * CRES 3, 16 colours in rows of 16 or 20 bytes, and the steps of rows of
 * 20 bytes and, on the 1986, of 40, which are drawn here with HVEN. So
 * is what test_gime_measured has: the underline but at LPR 3 and 4, and in
 * the CoCo 1/2's modes VSC but $0F, and in graphics every GM but 0, 7 and,
 * with the SAM's V even, 2, 4 and 6.
 * Skips without XRoar's checkout. ORACLE_VERBOSE=1 prints each scene's
 * lines and how much of its picture changes, to show it is not empty.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bus.h"
#include "coco3.h"
#include "test_util.h"
#include "video.h"
#include "xroar_gime.h"

extern const uint8_t gime_font[1536];

static uint8_t ram[COCO3_RAM_MAX];
static uint8_t xram[512u * 1024u];
static uint8_t rom[COCO3_ROM_SIZE];
static coco3_t m;
static video_frame_t frame;
static coco3_gime_t part;

static uint32_t seed;
static uint8_t rnd(void) {
    seed = seed * 1103515245u + 12345u;
    return (uint8_t)(seed >> 16);
}

/* RESET to $8000, which branches to itself: the CPU touches nothing. */
static void open_both(uint32_t s) {
    memset(rom, 0x12, sizeof rom);
    rom[0x0000] = 0x20; rom[0x0001] = 0xFE;
    rom[0x7FFE] = 0x80; rom[0x7FFF] = 0x00;
    coco3_config_t cfg;
    coco3_config_default(&cfg);
    cfg.ram_k = 512;
    cfg.gime = part;
    coco3_init(&m, &cfg, ram);
    coco3_load_rom(&m, rom, sizeof rom);
    coco3_power_on(&m);
    seed = s;
    for (size_t i = 0; i < sizeof xram; i++) xram[i] = rnd();
    memcpy(ram, xram, sizeof xram);
    xg_open(xram, part == COCO3_GIME_1987);
    coco3_set_frame(&m, &frame);
}

static void w(uint16_t a, uint8_t v) {
    bus_write(&m, a, v);
    xg_write(a, v);
}

/* $FF22's VDG bits, through the PIA's data register. */
static void vdg(uint8_t v) {
    w(0xFF23, 0x00);
    w(0xFF22, 0xF8);
    w(0xFF23, 0x04);
    w(0xFF22, v);
}

static void sam_v(unsigned v) {
    for (unsigned b = 0; b < 3; b++) w((uint16_t)(0xFFC0u + 2u * b + ((v >> b) & 1u)), 0);
}

static void sam_f(unsigned f) {
    for (unsigned b = 0; b < 7; b++) w((uint16_t)(0xFFC6u + 2u * b + ((f >> b) & 1u)), 0);
}

static void palette(void) {
    for (unsigned i = 0; i < 16; i++) w((uint16_t)(0xFFB0u + i), rnd() & 0x3Fu);
}

static unsigned scenes, failed;

/* Runs both and compares the last whole field. */
static void compare(const char *name) {
    for (unsigned i = 0; i < 3; i++) (void)coco3_run_field(&m);
    const xg_field_t *x = xg_run_fields(3);
    scenes++;
    unsigned bad = 0, lines = 0;
    static uint8_t out[COCO3_VIDEO_WIDTH];
    for (unsigned r = 0; r < frame.lines && r + COCO3_SYNC_LINES < x->lines; r++) {
        const video_line_t *l = &frame.line[r];
        const uint8_t *xp = x->px[r + COCO3_SYNC_LINES];
        video_render(l, video_changes(&frame, l), out);
        unsigned x0 = x->aa_x - (COCO3_VIDEO_WIDTH - x->aa_w) / 2u;
        lines++;
        if (l->kind == VIDEO_ACTIVE && video_active_ticks(l) != x->aa_w) {
            if (!bad++) printf("  %s: row %u: active area %u ticks, XRoar's %u\n",
                               name, r, video_active_ticks(l), x->aa_w);
            continue;
        }
        for (unsigned i = 0; i < COCO3_VIDEO_WIDTH; i++) {
            if (out[i] != xp[x0 + i]) {
                if (!bad++) printf("  %s: row %u (%s) tick %u: $%02X, XRoar's $%02X\n", name, r,
                                   l->kind == VIDEO_ACTIVE ? "active" : "border", i,
                                   out[i], xp[x0 + i]);
                break;
            }
        }
    }
    if (getenv("ORACLE_VERBOSE")) {
        unsigned act = 0, diff = 0;
        for (unsigned r = 0; r < frame.lines; r++) {
            if (frame.line[r].kind != VIDEO_ACTIVE) continue;
            act++;
            const uint8_t *xp = x->px[r + COCO3_SYNC_LINES];
            for (unsigned i = 1; i < XG_LINE_TICKS; i++) diff += xp[i] != xp[i - 1];
        }
        printf("  %s: %u lines, %u active, %u xroar lines, aa %u+%u, %u changes\n", name, lines,
               act, x->lines, x->aa_x, x->aa_w, diff);
    }
    if (lines < 200u) {
        printf("  %s: only %u lines compared\n", name, lines);
        bad++;
    }
    if (bad) failed++;
    xg_close();
}

/* ---- the GIME's modes -------------------------------------------------- */

static void gime_mode(const char *what, unsigned s, uint8_t vmode, uint8_t vres,
                      uint8_t vsc, uint8_t hoff, uint8_t y_hi, uint8_t y_lo) {
    char name[96];
    snprintf(name, sizeof name, "%s VMODE $%02X VRES $%02X VSC %u HOFF $%02X Y $%02X%02X",
             what, vmode, vres, vsc, hoff, y_hi, y_lo);
    open_both(s);
    unsigned lpr = vmode & 7u;
    if (!(vmode & 0x80u) && (vres & 1u) && lpr != 3u && lpr != 4u)
        for (size_t i = 1; i < sizeof xram; i += 2) ram[i] = xram[i] &= 0xBFu;   /* no underline */
    w(0xFF90, 0x00);
    w(0xFF98, vmode);
    w(0xFF99, vres);
    w(0xFF9A, rnd() & 0x3Fu);
    w(0xFF9C, vsc);
    w(0xFF9D, y_hi);
    w(0xFF9E, y_lo);
    w(0xFF9F, hoff);
    palette();
    compare(name);
}

static int gime_modes(void) {
    unsigned s = 1;
    /* Graphics: every HRES and CRES, by LPF and LPR. */
    for (unsigned hres = 0; hres < 8; hres++)
        for (unsigned cres = 0; cres < 4; cres++) {
            unsigned lpf = (hres + cres) % 4u == 2u ? 0u : (hres + cres) % 4u;
            unsigned sd = s++;
            if (cres == 3u || (cres == 2u && hres < 2u)) continue;
            bool step = hres == 1u || (hres == 3u && part == COCO3_GIME_1986);
            gime_mode("graphics", sd, (uint8_t)(0x80u | ((hres + cres) & 7u)),
                      (uint8_t)((lpf << 5) | (hres << 2) | cres), 0, step ? 0x80 : 0, 0xC0, 0x00);
        }
    /* Text: every HRES, with and without attributes, by LPR and VSC. */
    for (unsigned hres = 0; hres < 8; hres++)
        for (unsigned cres = 0; cres < 2; cres++)
            for (unsigned lpr = 0; lpr < 8; lpr += 3)
                gime_mode("text", s++, (uint8_t)lpr, (uint8_t)((hres << 2) | cres),
                          (uint8_t)((hres * 5u + lpr) & 15u),
                          part == COCO3_GIME_1986 && !cres && (hres == 1u || hres == 3u) ? 0x80 : 0,
                          0xD8, 0x00);
    /* Blinking: the timer's flip set, by one expiry at line rate in XRoar,
     * and here by two (design.md §7), the second the zero that stops the
     * timer before the field is compared. */
    for (unsigned hres = 0; hres < 8; hres += 5) {
        open_both(s++);
        w(0xFF90, 0x00);
        w(0xFF98, 0x03);
        w(0xFF99, (uint8_t)((hres << 2) | 1u));
        w(0xFF9D, 0xD8);
        w(0xFF9E, 0x00);
        palette();
        w(0xFF95, 0x40);
        w(0xFF94, 0x00);
        (void)coco3_run(&m, 100u * COCO3_LINE_TICKS);
        xg_run_ticks(100u * COCO3_LINE_TICKS);
        w(0xFF94, 0x00);
        w(0xFF95, 0x00);
        w(0xFF94, 0x00);
        compare(hres ? "text blink 80" : "text blink 32");
        CHECK(m.blink, "the timer's flip set");
    }
    for (unsigned lpr = 0; lpr < 8; lpr++)
        gime_mode("text LPR", s++, (uint8_t)lpr, 0x15, 3, 0, 0xD8, 0x00);
    /* The offsets: X with and without HVEN, Y. */
    gime_mode("graphics X", s++, 0x80, 0x1E, 0, 0x25, 0xC0, 0x00);
    gime_mode("graphics HVEN", s++, 0x80, 0x1E, 0, 0x80, 0xC0, 0x00);
    gime_mode("graphics HVEN X", s++, 0x80, 0x1E, 0, 0xB3, 0xC0, 0x00);
    gime_mode("text HVEN X", s++, 0x03, 0x15, 0, 0x91, 0xD8, 0x00);
    gime_mode("graphics Y", s++, 0x80, 0x1E, 0, 0, 0x12, 0x37);
    /* 50 Hz, by LPF; LPF 1 is test_video's, 201 lines on the chip where
     * XRoar has 199 (design.md §7). */
    for (unsigned lpf = 0; lpf < 4; lpf += 3)
        gime_mode("50 Hz", s++, 0x88, (uint8_t)((lpf << 5) | 0x1A), 0, 0, 0xC0, 0x00);
    return 0;
}

/* ---- the CoCo 1/2's modes ---------------------------------------------- */

static void coco_mode(const char *what, unsigned s, uint8_t pb, unsigned v, unsigned f,
                      uint8_t vsc, uint8_t init0) {
    char name[96];
    snprintf(name, sizeof name, "%s $FF22 $%02X V %u F $%02X VSC %u", what, pb, v, f, vsc);
    open_both(s);
    w(0xFF90, init0);
    w(0xFF98, 0x00);
    w(0xFF99, 0x00);
    w(0xFF9C, vsc);
    w(0xFF9D, 0x00);
    w(0xFF9E, 0x00);
    vdg(pb);
    sam_v(v);
    sam_f(f);
    palette();
    compare(name);
}

static void coco_modes(void) {
    unsigned s = 1000;
    /* Text and semigraphics, by GM and CSS. */
    for (unsigned gm = 0; gm < 8; gm++)
        for (unsigned css = 0; css < 2; css++)
            coco_mode("text", s++, (uint8_t)((gm << 4) | (css << 3)), 0, 2, 0x0F, 0x80);
    /* Graphics: GM by CSS and the SAM's V. */
    for (unsigned v = 0; v < 8; v++)
        for (unsigned gm = 0; gm < 8; gm++)
            for (unsigned css = 0; css < 2; css++) {
                if (gm != 7u && ((gm & 1u) || (gm && (v & 1u)))) continue;
                coco_mode("graphics", s++, (uint8_t)(0x80u | (gm << 4) | (css << 3)), v, 0x0E, 0x0F, 0x80);
            }
    /* 50 Hz in the CoCo's modes is H50 of VMODE: not set above. */
}

int main(void) {
    for (unsigned i = 0; i < 1536u; i++) {
        if (gime_font[i] != xg_font()[i]) {
            CHECK(gime_font[i] == xg_font()[i], "gime_font byte %u differs from XRoar's font_gime", i);
            break;
        }
    }
    for (unsigned p = 0; p < 2; p++) {
        part = p ? COCO3_GIME_1986 : COCO3_GIME_1987;
        unsigned was = scenes, bad = failed;
        if (gime_modes()) return 1;
        coco_modes();
        printf("the %s GIME: %u scenes, %u failed\n", p ? "1986" : "1987", scenes - was, failed - bad);
    }
    CHECK(scenes > 100u, "%u scenes", scenes);
    CHECK(failed == 0u, "%u of %u scenes differ from XRoar's", failed, scenes);
    TEST_DONE();
}
