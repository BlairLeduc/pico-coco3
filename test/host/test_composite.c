/* test_composite.c — a composite monitor's picture (composite.h, design.md
 * §6 M18), without XRoar: what each setting and VMODE bit does, the
 * edges of a 640-wide line, which rows a change sends, and the monitor's
 * sense line. test_composite_oracle holds the colours to XRoar's.
 */

#include <math.h>
#include <string.h>

#include "bus.h"
#include "coco3.h"
#include "panel.h"
#include "test_util.h"

static uint8_t ram[COCO3_RAM_MAX];
static coco3_t m;
static video_frame_t f;
static panel_t p;
static bool dirty[COCO3_PANEL_H];
static uint16_t row[COCO3_PANEL_W], other[COCO3_PANEL_W];

#define BLUE  0x041Fu   /* 0080FF */
#define RED   0xFC00u   /* FF8000 */
#define WHITE 0xFFFFu

/* 320 pixels in two colours: HRES 3, CRES 0, a byte `v` throughout. */
static video_line_t *line320(uint8_t v) {
    memset(&f, 0, sizeof f);
    f.lines = 1;
    video_line_t *l = &f.line[0];
    l->kind = VIDEO_ACTIVE;
    l->vmode = 0x80;
    l->vres = 0x0C;
    l->palette[1] = 63;
    l->nbytes = (uint8_t)video_line_bytes(0, l->vmode, l->vres, 0, 0);
    memset(l->data, v, l->nbytes);
    return l;
}

static void draw(unsigned how, bool red, uint16_t *out) {
    panel_set_video(&p, true, how, red);
    p.top = 0;
    panel_row(&p, &f, 0, out);
}

static unsigned count(uint16_t c) {
    unsigned n = 0;
    for (unsigned x = 0; x < COCO3_PANEL_W; x++) n += row[x] == c;
    return n;
}

/* A colour's CIE lightness, 0 to 100, on a screen of gamma 2.2. */
static double lightness(unsigned r, unsigned g, unsigned b) {
    double y = 0.2126 * pow(r / 255.0, 2.2) + 0.7152 * pow(g / 255.0, 2.2) +
               0.0722 * pow(b / 255.0, 2.2);
    return y > 0.008856 ? 116.0 * cbrt(y) - 16.0 : 903.3 * y;
}

int main(void) {
    panel_init(&p);

    /* ---- a pixel in two, right-hand ones lit: blue, or red ------------ */
    video_line_t *l = line320(0x55);
    CHECK(l->nbytes == 40 && video_active_ticks(l) == 640, "a 320-wide line: %u bytes", l->nbytes);
    draw(COMPOSITE_SIMPLE, false, row);
    CHECK(count(BLUE) == 320, "simple, blue phase: %u blue", count(BLUE));
    draw(COMPOSITE_SIMPLE, true, row);
    CHECK(count(RED) == 320, "simple, red phase: %u red", count(RED));
    draw(COMPOSITE_FULL, false, row);
    CHECK(count(BLUE) >= 316, "full, blue phase: %u blue", count(BLUE));
    draw(COMPOSITE_FULL, true, row);
    CHECK(count(RED) >= 316, "full, red phase: %u red", count(RED));
    /* Controls: off, and an RGB monitor, show the pixels. */
    draw(COMPOSITE_OFF, false, row);
    CHECK(count(0) == 160 && count(WHITE) == 160, "off: %u black, %u white", count(0),
          count(WHITE));
    panel_set_video(&p, false, COMPOSITE_FULL, false);
    panel_row(&p, &f, 0, row);
    CHECK(count(0) == 160 && count(WHITE) == 160, "RGB: %u black, %u white", count(0),
          count(WHITE));

    /* ---- BPI swaps the phase; MOCH leaves no colour ------------------- */
    for (unsigned how = COMPOSITE_SIMPLE; how <= COMPOSITE_FULL; how++) {
        l->vmode = 0x80 | COMPOSITE_BPI;
        draw(how, false, row);
        l->vmode = 0x80;
        draw(how, true, other);
        CHECK(!memcmp(row, other, sizeof row), "BPI is not the other phase (%u)", how);
        l->vmode = 0x80 | COMPOSITE_MOCH;
        draw(how, false, row);
        CHECK(count(0) == 160 && count(WHITE) == 160, "MOCH: artefacts drawn (%u)", how);
    }
    /* With MOCH a colour is its intensity's grey in the GIME's modes, and
     * its own luminance in the CoCo 1/2's. */
    l->palette[1] = 0x12;
    memset(l->data, 0xFF, l->nbytes);
    draw(COMPOSITE_FULL, false, row);
    const uint8_t (*mono)[3] = composite_guns(COMPOSITE_MOCH);
    CHECK((row[9] & 0xF800u) == ((unsigned)(mono[0x10][0] & 0xF8u) << 8), "MOCH: %04X", row[9]);
    CHECK(mono[0x10][0] != mono[0x12][0], "the grey and the luminance are one");
    l->vmode = 0x80;

    /* ---- a 640-wide mode, and the edges ------------------------------- */
    l = line320(0x55);
    l->vres = 0x14;                                   /* HRES 5: 640 */
    l->nbytes = 80;
    memset(l->data, 0x55, l->nbytes);
    draw(COMPOSITE_FULL, false, row);
    draw(COMPOSITE_OFF, false, other);
    CHECK(!memcmp(row, other, sizeof row), "a tick alone made an artefact");
    /* The border counts as the end pixels' neighbour: black throughout but
     * for a white border fringes them, and in no other pixel. */
    l = line320(0x00);
    l->border = 63;
    draw(COMPOSITE_FULL, false, row);
    CHECK(row[0] != 0 && row[319] != 0, "a white border: ends %04X %04X", row[0], row[319]);
    unsigned inside = 0;
    for (unsigned x = 2; x < 318; x++) inside += row[x] != 0;
    CHECK(inside == 0, "a white border reached %u pixels inside", inside);
    /* One of another colour beside them keeps its own, and theirs. */
    l->border = 0x12;
    draw(COMPOSITE_FULL, false, row);
    CHECK(row[0] == 0 && row[319] == 0, "a green border: ends %04X %04X", row[0], row[319]);

    /* ---- the 640-wide view -------------------------------------------- */
    l = line320(0);
    l->vres = 0x14;
    l->nbytes = 80;
    memset(l->data, 0, l->nbytes);
    l->data[40] = 0x40;                               /* tick 321 alone */
    panel_set_view(&p, PANEL_AVERAGE);
    draw(COMPOSITE_FULL, false, row);
    panel_set_view(&p, PANEL_SUB_RGB);
    draw(COMPOSITE_FULL, false, other);
    CHECK(memcmp(row, other, sizeof row), "the sub-pixel view is the average");
    panel_set_view(&p, PANEL_AVERAGE);

    /* ---- as bright as an RGB monitor ----------------------------------
     * BASIC's eight colours (PALETTE CMP, RGB; Super Extended BASIC's
     * tables), by the mean of their lightness, CIE L*. */
    static const uint8_t cmp8[8] = { 18, 36, 11, 7, 63, 31, 9, 38 };
    static const uint8_t rgb8[8] = { 18, 54, 9, 36, 63, 27, 45, 38 };
    double lc = 0, lr = 0;
    for (unsigned i = 0; i < 8; i++) {
        const uint8_t *g = composite_guns(0)[cmp8[i]];
        uint8_t r[3];
        video_rgb(rgb8[i], &r[0], &r[1], &r[2]);
        lc += lightness(g[0], g[1], g[2]) / 8;
        lr += lightness(r[0], r[1], r[2]) / 8;
    }
    /* And none but buff is bleached, as orange (38) once was, to FFEDE5. */
    for (unsigned i = 0; i < 8; i++) {
        const uint8_t *g = composite_guns(0)[cmp8[i]];
        unsigned most = g[0] > g[1] ? g[0] : g[1], least = g[0] < g[1] ? g[0] : g[1];
        if (g[2] > most) most = g[2];
        if (g[2] < least) least = g[2];
        CHECK(cmp8[i] == 63 ? least == 255 : most - least > 100, "colour %u: %02X%02X%02X",
              cmp8[i], g[0], g[1], g[2]);
    }
    CHECK(fabs(lc - lr) < 7.0, "BASIC's colours: L* %.1f, on RGB %.1f", lc, lr);
    const uint8_t (*g0)[3] = composite_guns(0);
    CHECK(g0[0][0] == 0 && g0[63][0] == 255 && g0[48][0] == 255, "black %u, white %u %u",
          g0[0][0], g0[63][0], g0[48][0]);
    CHECK(g0[16][0] > 0x40 && g0[32][0] > g0[16][0] + 0x40 && g0[32][0] < 0xF8,
          "the greys: %u %u", g0[16][0], g0[32][0]);

    /* ---- which rows are sent ------------------------------------------ */
    memset(&f, 0, sizeof f);
    f.lines = 262;
    for (unsigned y = 0; y < 262; y++) {
        f.line[y].kind = y >= 30 && y < 230 ? VIDEO_ACTIVE : VIDEO_BORDER;
        f.line[y].vmode = 0x80;
        f.line[y].border = 0x12;
    }
    panel_set_video(&p, true, COMPOSITE_FULL, false);
    (void)panel_plan(&p, &f, dirty);
    CHECK(panel_plan(&p, &f, dirty) == 0, "nothing changed");
    panel_set_video(&p, true, COMPOSITE_FULL, false);
    CHECK(panel_plan(&p, &f, dirty) == 0, "the same monitor again");
    static const struct { bool cmp; unsigned how; bool red; } change[] = {
        { true, COMPOSITE_SIMPLE, false }, { true, COMPOSITE_SIMPLE, true }, { false, 1, true },
    };
    for (unsigned i = 0; i < 3; i++) {
        panel_set_video(&p, change[i].cmp, change[i].how, change[i].red);
        CHECK(panel_plan(&p, &f, dirty) == COCO3_PANEL_H, "change %u of the monitor", i);
    }
    /* A border line's BPI and MOCH: seen on a composite monitor alone. */
    f.line[5].vmode ^= COMPOSITE_BPI;
    CHECK(panel_plan(&p, &f, dirty) == 0, "RGB: a border's BPI sent");
    panel_set_video(&p, true, COMPOSITE_FULL, false);
    (void)panel_plan(&p, &f, dirty);
    f.line[5].vmode ^= COMPOSITE_BPI;
    CHECK(panel_plan(&p, &f, dirty) == 1, "composite: a border's BPI not sent");
    f.line[5].vmode ^= COMPOSITE_MOCH;
    CHECK(panel_plan(&p, &f, dirty) == 1, "composite: a border's MOCH not sent");
    f.line[5].vmode ^= 0x08u;
    CHECK(panel_plan(&p, &f, dirty) == 0, "composite: a border's H50 sent");

    /* ---- PB3: an RGB monitor pulls it low ------------------------------ */
    coco3_config_t cfg;
    coco3_config_default(&cfg);
    coco3_init(&m, &cfg, ram);
    coco3_power_on(&m);
    bus_write(&m, 0xFF23, 0x00);
    bus_write(&m, 0xFF22, 0xF0);                      /* PB3 an input */
    bus_write(&m, 0xFF23, 0x04);
    CHECK(!(bus_read(&m, 0xFF22) & 0x08u), "RGB: PB3 high");
    m.composite = true;
    CHECK(bus_read(&m, 0xFF22) & 0x08u, "composite: PB3 low");
    /* As an output it is CSS, whatever the monitor. */
    bus_write(&m, 0xFF23, 0x00);
    bus_write(&m, 0xFF22, 0xF8);
    bus_write(&m, 0xFF23, 0x04);
    bus_write(&m, 0xFF22, 0x00);
    CHECK(!(bus_read(&m, 0xFF22) & 0x08u), "PB3 as an output");

    TEST_DONE();
}
