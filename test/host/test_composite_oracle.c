/* test_composite_oracle.c — a composite monitor's picture against XRoar's
 * (composite.h, design.md §6 M18).
 *
 * As test_video_oracle: the same RAM and register writes to our machine
 * and to XRoar 1.13's GIME, here told its monitor is composite. Each line
 * of the last field XRoar's GIME drew goes on through XRoar's composite
 * renderer (xroar_render.h), its pairs of ticks averaged as the panel's
 * are, and is compared pixel for pixel with panel_row's. The scenes are
 * the GIME's modes and the CoCo 1/2's, with palettes thick with black and
 * white, and each is drawn with the artefacts off, simple and full, in
 * both phases, by VMODE's BPI and MOCH.
 *
 * Two differences are allowed for. Our set is not adjusted as
 * XRoar's starts, so the driver sets its controls to ours (xroar_render.c). And XRoar
 * starts its 5-bit window as if a line's first two pixels were
 * border, which in a 640-wide area they are not: the four pixels that
 * see those two are left to test_composite.
 */

#include <stdio.h>
#include <string.h>

#include "bus.h"
#include "coco3.h"
#include "panel.h"
#include "test_util.h"
#include "xroar_gime.h"
#include "xroar_render.h"

static uint8_t ram[COCO3_RAM_MAX];
static uint8_t xram[512u * 1024u];
static uint8_t rom[COCO3_ROM_SIZE];
static coco3_t m;
static video_frame_t frame;
static panel_t p;

static uint32_t seed;
static uint8_t rnd(void) {
    seed = seed * 1103515245u + 12345u;
    return (uint8_t)(seed >> 16);
}

static void open_both(uint32_t s) {
    memset(rom, 0x12, sizeof rom);
    rom[0x0000] = 0x20; rom[0x0001] = 0xFE;           /* $8000: BRA $8000 */
    rom[0x7FFE] = 0x80; rom[0x7FFF] = 0x00;
    coco3_config_t cfg;
    coco3_config_default(&cfg);
    cfg.ram_k = 512;
    coco3_init(&m, &cfg, ram);
    coco3_load_rom(&m, rom, sizeof rom);
    coco3_power_on(&m);
    seed = s;
    for (size_t i = 0; i < sizeof xram; i++) xram[i] = rnd();
    memcpy(ram, xram, sizeof xram);
    xg_open(xram, m.cfg.gime == COCO3_GIME_1987);
    xg_set_composite(true);
    coco3_set_frame(&m, &frame);
}

static void w(uint16_t a, uint8_t v) {
    bus_write(&m, a, v);
    xg_write(a, v);
}

/* Mostly black and white; the other greys and any colour among them. */
static uint8_t shade(void) {
    static const uint8_t c[4] = { 0, 63, 48, 0 };
    uint8_t r = rnd();
    return (r & 7u) == 7u ? rnd() & 63u : (r & 7u) == 6u ? rnd() & 0x30u : c[r & 3u];
}

static unsigned scenes, failed, coloured, pixels;
static uint8_t bright[256];   /* panel_bright, a table for speed */

#define RGB565(r, g, b) \
    ((uint16_t)((((r) & 0xF8u) << 8) | (((g) & 0xFCu) << 3) | ((b) >> 3)))

static void compare(const char *name) {
    for (unsigned i = 0; i < 3; i++) (void)coco3_run_field(&m);
    const xg_field_t *x = xg_run_fields(3);
    unsigned bad = 0;
    for (unsigned view = 0; view < 6; view++) {
        unsigned how = view / 2u, red = view & 1u;
        panel_set_video(&p, true, how, red);
        p.top = 0;
        scenes++;
        for (unsigned r = 0; r < frame.lines && r + COCO3_SYNC_LINES < x->lines; r++) {
            static uint16_t row[COCO3_PANEL_W];
            static uint8_t xr[640][3], plain[640][3];
            const uint8_t *line = x->px[r + COCO3_SYNC_LINES];
            unsigned burst = x->burst[r + COCO3_SYNC_LINES];
            panel_row(&p, &frame, r, row);
            xr_render_line((xr_ccr_t)how, (int)red, burst, line, x->aa_x, x->aa_w, xr);
            xr_render_line(XR_CCR_NONE, (int)red, burst, line, x->aa_x, x->aa_w, plain);
            unsigned first = how == COMPOSITE_FULL && x->aa_w == 640u ? 4u : 0u;
            for (unsigned i = first; i < COCO3_PANEL_W; i++) {
                const uint8_t *a = xr[2u * i], *b = xr[2u * i + 1u];
                uint16_t want = RGB565(a[0], a[1], a[2]);
                if (want != RGB565(b[0], b[1], b[2]))   /* blended by brightness (panel.h) */
                    want = (uint16_t)((p.code[(bright[a[0]] + bright[b[0]] + 1u) / 2u] & 0xF800u) |
                                      (p.code[(bright[a[1]] + bright[b[1]] + 1u) / 2u] & 0x07E0u) |
                                      (p.code[(bright[a[2]] + bright[b[2]] + 1u) / 2u] & 0x001Fu));
                pixels++;
                coloured += memcmp(a, plain[2u * i], 3) != 0;
                if (row[i] != want && !bad++)
                    printf("  %s, %u %s: row %u pixel %u: %04X, XRoar's %04X\n", name, how,
                           red ? "red" : "blue", r, i, row[i], want);
            }
        }
    }
    if (bad) failed++;
    xg_close();
}

/* The GIME's modes: `flags` BPI and MOCH, on VMODE. */
static void gime_mode(unsigned s, uint8_t vmode, uint8_t vres, uint8_t flags) {
    char name[64];
    snprintf(name, sizeof name, "VMODE $%02X VRES $%02X", vmode | flags, vres);
    open_both(s);
    w(0xFF90, 0x00);
    w(0xFF98, vmode | flags);
    w(0xFF99, vres);
    /* A row of 20 bytes steps by 16 here, as the chip's does (design.md
     * §7), and XRoar's by 20: HVEN steps both by 256. */
    w(0xFF9F, (vmode & 0x80u) && (vres & 0x1Cu) == 0x04u ? 0x80 : 0x00);
    w(0xFF9A, shade());
    w(0xFF9D, 0xC0);
    w(0xFF9E, 0x00);
    for (unsigned i = 0; i < 16; i++) w((uint16_t)(0xFFB0u + i), shade());
    compare(name);
}

static void coco_mode(unsigned s, uint8_t pb, unsigned v, uint8_t flags) {
    char name[64];
    snprintf(name, sizeof name, "$FF22 $%02X VMODE $%02X", pb, flags);
    open_both(s);
    w(0xFF90, 0x80);
    w(0xFF98, flags);
    w(0xFF99, 0x00);
    w(0xFF9C, 0x0F);                                  /* as BASIC: the rest is not XRoar's (M24) */
    w(0xFF9D, 0x00);
    w(0xFF9E, 0x00);
    w(0xFF23, 0x00);
    w(0xFF22, 0xF8);
    w(0xFF23, 0x04);
    w(0xFF22, pb);
    for (unsigned b = 0; b < 3; b++) w((uint16_t)(0xFFC0u + 2u * b + ((v >> b) & 1u)), 0);
    w(0xFFC9, 0);
    for (unsigned i = 0; i < 16; i++) w((uint16_t)(0xFFB0u + i), shade());
    compare(name);
}

int main(void) {
    static const uint8_t flags[4] = { 0, COMPOSITE_BPI, COMPOSITE_MOCH,
                                      COMPOSITE_BPI | COMPOSITE_MOCH };
    /* Every colour, by every burst, as XRoar's renderer has it. */
    panel_init(&p);
    for (unsigned g = 0; g < 256; g++) bright[g] = panel_bright((uint8_t)g);
    for (unsigned f = 0; f < 4; f++) {
        unsigned burst = (flags[f] & COMPOSITE_MOCH) ? 0u : (flags[f] & COMPOSITE_BPI) ? 2u : 1u;
        static uint8_t line[912], out[640][3];
        for (unsigned c = 0; c < 64; c++) {
            memset(line, (int)c, sizeof line);
            xr_render_line(XR_CCR_NONE, 0, burst, line, 200, 512, out);
            const uint8_t *g = composite_guns(flags[f])[c];
            CHECK(!memcmp(g, out[320], 3), "colour %u, VMODE $%02X: %u %u %u, XRoar's %u %u %u", c,
                  flags[f], g[0], g[1], g[2], out[320][0], out[320][1], out[320][2]);
        }
    }

    unsigned s = 1;
    for (unsigned f = 0; f < 4; f++) {
        for (unsigned hres = 0; hres < 8; hres++) {
            for (unsigned cres = 0; cres < 3; cres++, s++)
                /* 16 colours in 16 or 20 bytes differ from XRoar's too,
                 * and are test_video's. */
                if (cres < 2u || hres > 1u)
                    gime_mode(s, 0x80, (uint8_t)(hres << 2 | cres), flags[f]);
            gime_mode(s++, 0x03, (uint8_t)(hres << 2 | (hres >> 1 & 1u)), flags[f]);
        }
        /* GM2-GM0, then CSS, on V 6 or, for GM 0 and 7, 7 as well: XRoar's
         * odd GMs, and even ones on an odd V, are not the chip's (M24). */
        for (unsigned gm = 0; gm < 16; gm++) {
            if ((gm >> 1) != 7u && (gm >> 1 & 1u)) continue;
            coco_mode(s++, (uint8_t)(0x80u | gm << 3), 6, flags[f]);
            if ((gm >> 1) % 7u == 0u) coco_mode(s++, (uint8_t)(0x80u | gm << 3), 7, flags[f]);
        }
        coco_mode(s++, 0x00, 0, flags[f]);
    }
    printf("%u scenes, %u of %u pixels coloured by the artefacts\n", scenes, coloured, pixels);
    /* The scenes are not empty: 2.7 million, 2026-12-23. */
    CHECK(coloured > 2000000u, "only %u of %u pixels have artefacts", coloured, pixels);
    CHECK(failed == 0u, "%u modes differ from XRoar's", failed);
    TEST_DONE();
}
