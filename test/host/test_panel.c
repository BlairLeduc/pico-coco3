/* test_panel.c — a frame as the panel shows it (panel.h, design.md §6
 * M5): each panel pixel two ticks averaged in brightness;
 * the active area centred at 60 and 50 Hz; and only the rows that
 * changed planned, beside the controls that must send them all.
 */

#include <string.h>

#include "bus.h"
#include "coco3.h"
#include "panel.h"
#include "test_util.h"
#include "video.h"

static uint8_t ram[COCO3_RAM_MAX];
static uint8_t rom[COCO3_ROM_SIZE];
static coco3_t m;
static video_frame_t frame;
static panel_t p;
static bool dirty[COCO3_PANEL_H];
static uint16_t row[COCO3_PANEL_W];
static uint8_t ticks[COCO3_VIDEO_WIDTH];

#define RGB565(r, g, b) \
    ((uint16_t)((((r) & 0xF8u) << 8) | (((g) & 0xFCu) << 3) | ((b) >> 3)))
#define R5(v) (((v) >> 11) & 31u)
#define G6(v) (((v) >> 5) & 63u)
#define B5(v) ((v) & 31u)
/* Three brightnesses as a pixel. */
#define CODE(q, r, g, b) \
    ((uint16_t)(((q).code[r] & 0xF800u) | ((q).code[g] & 0x07E0u) | ((q).code[b] & 0x001Fu)))

static void boot(void) {
    memset(rom, 0x12, sizeof rom);
    rom[0x0000] = 0x20; rom[0x0001] = 0xFE;           /* $8000: BRA $8000 */
    rom[0x7FFE] = 0x80; rom[0x7FFF] = 0x00;
    coco3_config_t cfg;
    coco3_config_default(&cfg);
    cfg.ram_k = 512;
    coco3_init(&m, &cfg, ram);
    coco3_load_rom(&m, rom, sizeof rom);
    coco3_power_on(&m);
    coco3_set_frame(&m, &frame);
}

/* 640x192 in four colours over a ramp of bytes, every tick its own: the
 * averaging has something to do. */
static void mode640(uint8_t vres_lpf) {
    for (unsigned i = 0; i < 0x8000u; i++) ram[0x60000u + i] = (uint8_t)(i * 37u + (i >> 7));
    bus_write(&m, 0xFF90, 0x00);
    bus_write(&m, 0xFF98, 0x80);
    bus_write(&m, 0xFF99, (uint8_t)(vres_lpf | 0x1Du));   /* HRES 7, CRES 1: 640 */
    bus_write(&m, 0xFF9A, 0x09);
    bus_write(&m, 0xFF9D, 0xC0);
    bus_write(&m, 0xFF9E, 0x00);
    static const uint8_t pal[4] = { 0x00, 0x24, 0x12, 0x3F };
    for (unsigned i = 0; i < 4; i++) bus_write(&m, (uint16_t)(0xFFB0u + i), pal[i]);
    for (unsigned i = 0; i < 3; i++) (void)coco3_run_field(&m);
}

static int first_active(void) {
    for (unsigned r = 0; r < frame.lines; r++)
        if (frame.line[r].kind == VIDEO_ACTIVE) return (int)r;
    return -1;
}

/* What the plan leaves out: whatever is changed of a line, in any mode, a
 * row that draws otherwise is sent; and in the modes games use, one that
 * draws the same because only the timer's flip or a colour it does not
 * show moved, is not. */
static uint32_t rs = 99u;
static unsigned rnd(void) {
    rs = rs * 1664525u + 1013904223u;
    return rs >> 16;
}

static int test_plan(void) {
    static video_frame_t f;
    static panel_t q;
    static uint16_t a[COCO3_PANEL_W], b[COCO3_PANEL_W];
    panel_init(&q);
    unsigned drawn = 0, sent = 0, flips = 0, unseen = 0, kinds[4] = { 0 };
    for (unsigned t = 0; t < 60000u; t++) {
        memset(&f, 0, sizeof f);
        f.lines = 1;
        video_line_t *l = &f.line[0];
        l->kind = (rnd() & 7u) ? VIDEO_ACTIVE : VIDEO_BORDER;
        l->border = rnd() & 63u;
        l->init0 = (rnd() & 3u) ? 0u : 0x80u;
        l->vmode = (uint8_t)rnd();
        l->vres = (uint8_t)rnd();
        l->pb = (uint8_t)rnd();
        l->sam_v = rnd() & 7u;
        l->row = rnd() & 15u;
        l->lower = rnd() & 1u;
        l->blink = rnd() & 1u;
        l->start = 185;
        l->y1987 = rnd() & 1u;
        l->nbytes = (uint8_t)video_line_bytes(l->init0, l->vmode, l->vres, l->pb, l->sam_v);
        for (unsigned i = 0; i < 16u; i++) l->palette[i] = rnd() & 63u;
        unsigned few = rnd();                       /* some lines of few colours */
        for (unsigned i = 0; i < l->nbytes; i++) l->data[i] = (uint8_t)(rnd() & ((few & 1u) ? 0x33u : 0xFFu));
        if (!(rnd() & 7u)) {
            l->nchg = 1;
            f.nchg = 1;
            video_pool(&f)[0] = (video_change_t){ .at = rnd() % 900u, .slow = rnd() & 1u,
                                                  .reg = (uint8_t)(rnd() % VIDEO_REGS),
                                                  .v = (uint8_t)(rnd() & 63u) };
        }
        panel_set_video(&q, t & 1u, COMPOSITE_FULL, false);
        q.top = 0;
        q.valid = false;
        (void)panel_plan(&q, &f, dirty);
        int top = q.top;
        q.top = 0;
        panel_row(&q, &f, 0, a);
        q.top = top;
        unsigned what = rnd() % 16u;
        switch (what) {
        case 0:  l->blink = !l->blink; break;
        case 1: case 2: case 3: l->palette[rnd() & 15u] ^= (uint8_t)(1u << rnd() % 6u); break;
        case 4: case 5: if (l->nbytes) l->data[rnd() % l->nbytes] ^= (uint8_t)(1u << (rnd() & 7u)); break;
        case 6:  l->border ^= (uint8_t)(1u << rnd() % 6u); break;
        case 7:  l->vmode ^= (uint8_t)(1u << (rnd() & 7u)); break;
        case 8:  l->vres ^= (uint8_t)(1u << (rnd() & 7u)); break;
        case 9:  l->pb ^= (uint8_t)(1u << (rnd() & 7u)); break;
        case 10: l->row = (l->row + 1u) & 15u; break;
        case 11: l->lower = !l->lower; break;
        case 12: l->init0 ^= 0x80u; break;
        case 13: l->y1987 = !l->y1987; break;
        case 14: if (l->nchg) video_pool(&f)[0].slow ^= 1u; break;
        default:
            if (l->nchg) video_pool(&f)[0].v ^= 1u;
            else l->sam_v ^= 1u;
            break;
        }
        (void)panel_plan(&q, &f, dirty);
        unsigned y = (unsigned)(0 - q.top);
        bool d = q.top <= 0 && y < COCO3_PANEL_H && dirty[y];
        q.top = 0;
        panel_row(&q, &f, 0, b);
        bool differ = memcmp(a, b, sizeof a) != 0;
        CHECK(!differ || d, "trial %u: change %u drew another row and was not sent (vmode %02X vres %02X init0 %02X)",
              t, what, l->vmode, l->vres, l->init0);
        drawn += differ;
        sent += d;
        kinds[what == 0u ? 0 : what <= 3u ? 1 : what <= 5u ? 2 : 3] += differ;
        bool bp = !(l->init0 & 0x80u) && (l->vmode & 0x80u) && l->kind == VIDEO_ACTIVE && !l->nchg;
        if (bp && what == 0u) { flips++; CHECK(!d, "trial %u: a graphics line sent for the timer's flip", t); }
        if (bp && what >= 1u && what <= 3u && !differ && (few & 1u) && (l->vres & 3u) >= 2u)
            unseen += !d;
    }
    CHECK(drawn > 10000u && sent < 50000u && flips > 500u && unseen > 500u && kinds[0] > 20u &&
              kinds[1] > 1000u && kinds[2] > 1000u && kinds[3] > 1000u,
          "too few of a kind: %u drawn, %u sent, %u flips, %u unseen, %u %u %u %u", drawn, sent, flips,
          unseen, kinds[0], kinds[1], kinds[2], kinds[3]);
    return 0;
}

int main(void) {
    if (test_plan()) return 1;
    panel_init(&p);

    /* Every colour alone is its guns, on each monitor. */
    static const uint8_t vmode[PANEL_COLOURS] = { 0, 0, COMPOSITE_BPI, COMPOSITE_MOCH };
    for (unsigned k = 0; k < PANEL_COLOURS; k++)
        for (unsigned c = 0; c < 64; c++) {
            uint8_t g[3];
            memcpy(g, composite_guns(vmode[k])[c], 3);
            if (k == PANEL_RGB) video_rgb((uint8_t)c, &g[0], &g[1], &g[2]);
            CHECK(p.flat[k][c] == RGB565(g[0], g[1], g[2]), "monitor %u colour %02X: %04X", k, c,
                  p.flat[k][c]);
            for (unsigned i = 0; i < 3; i++)
                CHECK(p.bright[k][c][i] == panel_bright(g[i]), "monitor %u colour %02X gun %u", k, c, i);
            /* The RGB monitor's levels come back through a blend exactly. */
            if (k == PANEL_RGB)
                CHECK(CODE(p, p.bright[k][c][0], p.bright[k][c][1], p.bright[k][c][2]) == p.flat[k][c],
                      "colour %02X does not come back", c);
        }
    /* Brightness: black and full are themselves, neither way falls, and
     * a gun comes back as itself where the panel is not near black. */
    CHECK(panel_bright(0) == 0 && panel_bright(255) == 255, "the ends");
    CHECK(p.code[0] == 0 && p.code[255] == 0xFFFFu, "the ends, back: %04X %04X", p.code[0], p.code[255]);
    for (unsigned v = 1; v < 256; v++) {
        CHECK(panel_bright((uint8_t)v) >= panel_bright((uint8_t)(v - 1u)), "gun %u falls", v);
        CHECK(G6(p.code[v]) >= G6(p.code[v - 1]), "brightness %u falls", v);
        int back = (int)R5(p.code[panel_bright((uint8_t)v)]) - (int)(v >> 3);
        CHECK(v < 64 || (back >= -1 && back <= 1), "gun %u comes back %d out", v, back);
    }

    boot();
    mode640(0x00);
    unsigned lines = frame.lines;
    int fa = first_active();
    CHECK(fa > 0, "an active line");

    /* Centred: the active area's middle on the panel's. */
    int top = panel_top(&p, &frame);
    int la = fa;
    for (unsigned r = 0; r < frame.lines; r++)
        if (frame.line[r].kind == VIDEO_ACTIVE) la = (int)r;
    CHECK(la - fa + 1 == 192, "%d active lines", la - fa + 1);
    CHECK((fa - top) + (la - top) == (int)COCO3_PANEL_H - 1 ||
              (fa - top) + (la - top) == (int)COCO3_PANEL_H,
          "active %d-%d on rows %d-%d", fa, la, fa - top, la - top);

    /* Every row: two ticks averaged in brightness. */
    unsigned n = panel_plan(&p, &frame, dirty);
    CHECK(n == COCO3_PANEL_H, "the first plan sends %u rows", n);
    unsigned bad = 0, black = 0;
    for (unsigned y = 0; y < COCO3_PANEL_H; y++) {
        panel_row(&p, &frame, y, row);
        int r = p.top + (int)y;
        if (r < 0 || r >= (int)lines) {
            for (unsigned x = 0; x < COCO3_PANEL_W; x++) bad += row[x] != 0;
            black++;
            continue;
        }
        video_render(&frame.line[r], video_changes(&frame, &frame.line[r]), ticks);
        for (unsigned x = 0; x < COCO3_PANEL_W; x++) {
            uint8_t r0, g0, b0, r1, g1, b1;
            video_rgb(ticks[2 * x], &r0, &g0, &b0);
            video_rgb(ticks[2 * x + 1], &r1, &g1, &b1);
            uint16_t want = CODE(p, (panel_bright(r0) + panel_bright(r1) + 1u) / 2u,
                                 (panel_bright(g0) + panel_bright(g1) + 1u) / 2u,
                                 (panel_bright(b0) + panel_bright(b1) + 1u) / 2u);
            if (row[x] != want && !bad++)
                fprintf(stderr, "row %u x %u: %04X, want %04X\n", y, x, row[x], want);
        }
    }
    CHECK(bad == 0, "%u pixels differ", bad);
    CHECK(black == COCO3_PANEL_H - lines, "%u black rows, %u lines", black, lines);
    /* Control: a row read as every other tick is not the average. */
    {
        int r = fa;
        video_render(&frame.line[r], video_changes(&frame, &frame.line[r]), ticks);
        panel_row(&p, &frame, (unsigned)(r - p.top), row);
        unsigned differ = 0;
        for (unsigned x = 0; x < COCO3_PANEL_W; x++) {
            uint8_t rr, gg, bb;
            video_rgb(ticks[2 * x], &rr, &gg, &bb);
            differ += row[x] != RGB565(rr, gg, bb);
        }
        CHECK(differ > 0, "the control: every other tick drew the same row");
    }

    /* The same field again: nothing to send. One byte of the picture
     * changed: its line's row alone. */
    for (unsigned i = 0; i < 1; i++) (void)coco3_run_field(&m);
    n = panel_plan(&p, &frame, dirty);
    CHECK(n == 0, "an unchanged field sends %u rows", n);
    ram[0x60000u + 10u * 160u + 5u] ^= 0xFFu;
    (void)coco3_run_field(&m);
    n = panel_plan(&p, &frame, dirty);
    unsigned want = (unsigned)(fa + 10 - p.top);
    CHECK(n == 1 && dirty[want], "one byte: %u rows, row %u %s", n, want,
          dirty[want] ? "among them" : "not");
    /* A border line's row counter, timer flip and palette are not drawn:
     * no row to send; its colour is. */
    {
        int b = -1;
        for (unsigned r = 0; r < frame.lines && b < 0; r++)
            if (frame.line[r].kind == VIDEO_BORDER && (int)r - p.top >= 0) b = (int)r;
        CHECK(b >= 0, "a border line on the panel");
        video_line_t keep = frame.line[b];
        frame.line[b].row ^= 5u;
        frame.line[b].blink = !frame.line[b].blink;
        frame.line[b].palette[3] ^= 0x15u;
        frame.line[b].vmode ^= 0x08u;
        n = panel_plan(&p, &frame, dirty);
        CHECK(n == 0, "a border line's mode and counters: %u rows", n);
        frame.line[b].border ^= 0x3Fu;
        n = panel_plan(&p, &frame, dirty);
        CHECK(n == 1 && dirty[b - p.top], "a border line's colour: %u rows", n);
        frame.line[b] = keep;
        (void)panel_plan(&p, &frame, dirty);
    }
    /* A palette entry: every active row. */
    bus_write(&m, 0xFFB1, 0x09);
    (void)coco3_run_field(&m);
    n = panel_plan(&p, &frame, dirty);
    CHECK(n >= 192u, "the palette: %u rows", n);
    /* Control: invalidated, every row. */
    panel_invalidate(&p);
    n = panel_plan(&p, &frame, dirty);
    CHECK(n == COCO3_PANEL_H, "invalidated: %u rows", n);

    /* 50 Hz: more lines, still centred. */
    bus_write(&m, 0xFF98, 0x88);
    for (unsigned i = 0; i < 3; i++) (void)coco3_run_field(&m);
    fa = first_active();
    top = panel_top(&p, &frame);
    CHECK(frame.lines > lines, "50 Hz: %u lines", frame.lines);
    CHECK(fa - top >= 60 && fa - top <= 70, "50 Hz: the active area starts on row %d", fa - top);

    /* A frame with no active line keeps the last place. */
    p.top = 17;
    video_frame_t *f = &frame;
    for (unsigned r = 0; r < f->lines; r++)
        if (f->line[r].kind == VIDEO_ACTIVE) f->line[r].kind = VIDEO_BORDER;
    CHECK(panel_top(&p, f) == 17, "no active line: top %d", panel_top(&p, f));

    /* ---- sub-pixel views ---------------------------------------------- */
    {
        static video_frame_t hf;
        static panel_t q;
        static uint16_t a[COCO3_PANEL_W], b[COCO3_PANEL_W];
        panel_init(&q);
        memset(&hf, 0, sizeof hf);
        hf.lines = 1;
        video_line_t *l = &hf.line[0];
        l->kind = VIDEO_ACTIVE;
        l->vmode = 0x80;
        l->vres = 0x14;                               /* HRES 5, CRES 0: 640x2 */
        l->palette[0] = 0x00;
        l->palette[1] = 0x3F;
        l->nbytes = (uint8_t)video_line_bytes(0, l->vmode, l->vres, 0, 0);
        CHECK(l->nbytes == 80, "640x2: %u bytes", l->nbytes);
        q.top = 0;
        #define ROW(view, out) do { panel_set_view(&q, (view)); panel_row(&q, &hf, 0, (out)); } while (0)

        /* Pairs all equal: drawn 1:1 whatever the view. */
        memset(l->data, 0xF0, l->nbytes);
        ROW(PANEL_AVERAGE, a);
        ROW(PANEL_SUB_RGB, b);
        CHECK(memcmp(a, b, sizeof a) == 0, "equal pairs: the RGB view differs");

        /* One white tick, the first or the second of pixel 160's: the
         * average cannot tell them apart; by sub-pixel, the first leans
         * to the left-hand stripe's gun and the second to the right's. */
        uint16_t first[2], second[2];
        for (unsigned t = 0; t < 2; t++) {
            memset(l->data, 0, l->nbytes);
            l->data[40] = t ? 0x40u : 0x80u;          /* tick 320 or 321 */
            ROW(PANEL_AVERAGE, a);
            first[0] = t ? first[0] : a[160];
            second[0] = a[160];
            ROW(PANEL_SUB_RGB, b);
            (t ? second : first)[1] = b[160];
        }
        CHECK(first[0] == second[0], "the average told the ticks apart");
        CHECK(first[1] != second[1], "RGB: the two ticks drew the same");
        CHECK(R5(first[1]) > B5(first[1]) && B5(second[1]) > R5(second[1]),
              "RGB: the first tick red-leaning %04X, the second blue %04X", first[1], second[1]);

        /* Ticks alternating white and black: by sub-pixel, the filter
         * leaves a neutral grey, the average's (no fringe in the plain). */
        memset(l->data, 0xAA, l->nbytes);
        ROW(PANEL_AVERAGE, a);
        ROW(PANEL_SUB_RGB, b);
        unsigned fringe = 0;
        for (unsigned x = 1; x + 1 < COCO3_PANEL_W; x++) fringe += b[x] != a[x];
        CHECK(fringe == 0, "alternating ticks: %u pixels fringed (%04X against %04X)", fringe,
              b[100], a[100]);
        /* That grey is the code for a half to the power PANEL_BLEND_GAMMA,
         * 18 % of full light: a little under the 23 of 31 measured at 25 %
         * (hardware-notes.md §4.12), and well over a plain mean's 15. */
        CHECK(R5(a[100]) == 21 || R5(a[100]) == 22, "black and white: %04X", a[100]);
        CHECK(R5(a[100]) == B5(a[100]) && G6(a[100]) >> 1 == R5(a[100]), "not grey: %04X", a[100]);
        CHECK(strcmp(panel_view_name(PANEL_SUB_RGB), "sub-pixel, RGB") == 0, "names");
        CHECK(strcmp(panel_view_name(PANEL_AVERAGE), "averaged") == 0, "names");
        panel_set_view(&q, PANEL_VIEWS);
        CHECK(q.view == PANEL_AVERAGE, "a view out of range: %u, not averaged", q.view);

        /* The closed form against the definition (panel.c): stripes over
         * thirds of the two ticks, filtered (1, 2, 3, 2, 1), on random
         * 640-wide lines of four colours, away from the line's ends. */
        l->vres = 0x1D;                               /* HRES 7, CRES 1: 640x4 */
        l->nbytes = (uint8_t)video_line_bytes(0, l->vmode, l->vres, 0, 0);
        uint32_t seed = 12345u;
        unsigned off = 0;
        for (unsigned trial = 0; trial < 40; trial++) {
            for (unsigned i = 0; i < 16; i++) {
                seed = seed * 1103515245u + 12345u;
                l->palette[i] = (uint8_t)((seed >> 16) & 63u);
            }
            for (unsigned i = 0; i < l->nbytes; i++) {
                seed = seed * 1103515245u + 12345u;
                l->data[i] = (uint8_t)(seed >> 16);
                if (trial & 1u) l->data[i] &= 0x11u;  /* runs of one colour too */
            }
            ROW(PANEL_SUB_RGB, b);
            video_render(l, NULL, ticks);
            static unsigned in[3][960];
            for (unsigned x = 0; x < 320; x++)
                for (unsigned c = 0; c < 3; c++) {
                    unsigned g0 = q.bright[PANEL_RGB][ticks[2 * x] & 63][c];
                    unsigned g1 = q.bright[PANEL_RGB][ticks[2 * x + 1] & 63][c];
                    in[c][3 * x] = 2 * g0;
                    in[c][3 * x + 1] = g0 + g1;
                    in[c][3 * x + 2] = 2 * g1;
                }
            for (unsigned x = 1; x + 1 < 320; x++) {
                unsigned v[3];
                for (unsigned m = 0; m < 3; m++) {
                    unsigned c = m;
                    static const unsigned w5[5] = { 1, 2, 3, 2, 1 };
                    unsigned acc = 0;
                    for (int j = -2; j <= 2; j++) acc += w5[j + 2] * in[c][3 * x + m + j];
                    v[c] = (acc + 9) / 18;
                }
                uint16_t want = CODE(q, v[0], v[1], v[2]);
                if (b[x] != want && !off++)
                    fprintf(stderr, "trial %u x %u: %04X, want %04X\n", trial, x, b[x], want);
            }
        }
        CHECK(off == 0, "the closed form differs from the stripes in %u pixels", off);
    }

    TEST_DONE();
}
