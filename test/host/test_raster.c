/* test_raster.c — writes that change the GIME's picture within a line
 * (video.h, design.md §7), as Luc Dion's GIMETORT and a photograph of its
 * screen on a CoCo 3 place them. The disk and the photograph are not
 * ours to ship: these are small guest programs of the test's own, run in
 * RAM, whose writes fall at ticks the test reads back.
 */

#include <string.h>

#include "bus.h"
#include "coco3.h"
#include "test_util.h"
#include "video.h"

static uint8_t ram[COCO3_RAM_MAX], rom[COCO3_ROM_SIZE];
static coco3_t m;
static video_frame_t frame;
static uint8_t out[COCO3_VIDEO_WIDTH];

/* 320x192 in 16 colours (HRES 7, CRES 2) at $60000, all `fill`, black
 * border, palette register i of colour i; the CPU fast, in a program at
 * $2000. */
static void boot(uint8_t fill, const uint8_t *prog, size_t n) {
    memset(rom, 0x12, sizeof rom);
    rom[0] = 0x20; rom[1] = 0xFE;
    rom[0x7FFE] = 0x80; rom[0x7FFF] = 0x00;
    coco3_config_t cfg;
    coco3_config_default(&cfg);
    coco3_init(&m, &cfg, ram);
    coco3_load_rom(&m, rom, sizeof rom);
    coco3_power_on(&m);
    coco3_set_frame(&m, &frame);
    (void)coco3_run_field(&m);
    bus_write(&m, 0xFF90, 0x00);
    bus_write(&m, 0xFF98, 0x80);
    bus_write(&m, 0xFF99, 0x1E);
    bus_write(&m, 0xFF9A, 0x00);
    bus_write(&m, 0xFF9D, 0xC0);
    bus_write(&m, 0xFF9E, 0x00);
    bus_write(&m, 0xFF9F, 0x00);
    for (unsigned i = 0; i < 16; i++) bus_write(&m, (uint16_t)(0xFFB0u + i), (uint8_t)i);
    memset(ram + 0x60000, fill, 0x10000);
    for (size_t i = 0; i < n; i++) bus_write(&m, (uint16_t)(0x2000u + i), prog[i]);
    bus_write(&m, 0xFFD9, 0);
    m.cpu.pc = 0x2000;
    for (unsigned i = 0; i < 3; i++) (void)coco3_run_field(&m);
}

/* The first line of the picture with a write to `reg` between ticks lo
 * and hi, and the write. */
static const video_line_t *find(unsigned reg, unsigned lo, unsigned hi, const video_change_t **c) {
    for (unsigned r = 0; r < frame.lines; r++) {
        const video_line_t *l = &frame.line[r];
        const video_change_t *ch = video_changes(&frame, l);
        if (l->kind != VIDEO_ACTIVE || !ch || l->nchg != 1u) continue;
        if (ch->reg == reg && ch->at >= lo && ch->at < hi) { *c = ch; return l; }
    }
    return NULL;
}

int main(void) {
    const video_change_t *c = NULL;

    /* Palette register 8 written 1 and 2 by turns, the loop not a line's
     * length: the picture of register 8 changes 204 ticks after the
     * line's start and the write's, and from 2 before until 6 after a
     * picture of register 0 shows register 8 instead. */
    static const uint8_t pal8[] = {
        0x86, 0x01, 0xB7, 0xFF, 0xB8,       /* LDA #1   STA $FFB8 */
        0x8E, 0x00, 0x15, 0x30, 0x1F, 0x26, 0xFC,
        0x86, 0x02, 0xB7, 0xFF, 0xB8,
        0x8E, 0x00, 0x15, 0x30, 0x1F, 0x26, 0xFC,
        0x20, 0xE6,
    };
    boot(0x88, pal8, sizeof pal8);
    const video_line_t *l = find(8, 400, 600, &c);
    CHECK(l != NULL, "no line with a palette write in it");
    if (l) {
        unsigned x = c->at - 204u;
        video_render(l, c, out);
        CHECK(out[x - 1u] == l->palette[8] && out[x] == c->v && out[639] == c->v &&
              out[0] == l->palette[8] && l->palette[8] != c->v,
              "tick %u: %u then %u, line began %u, wrote %u", c->at, out[x - 1u], out[x],
              l->palette[8], c->v);
    }
    boot(0x00, pal8, sizeof pal8);
    l = find(8, 400, 600, &c);
    CHECK(l != NULL, "no line with a palette write in it");
    if (l) {
        unsigned x = c->at - 204u, lit = 0;
        video_render(l, c, out);
        for (unsigned i = 0; i < COCO3_VIDEO_WIDTH; i++) lit += out[i] != 0;
        CHECK(lit == 8u && out[x - 2u] == l->palette[8] && out[x - 1u] == l->palette[8] &&
              out[x] == c->v && out[x + 5u] == c->v,
              "a flash of %u ticks, %u then %u", lit, out[x - 1u], out[x]);
        /* The control: without the write there is none. */
        video_render(l, NULL, out);
        lit = 0;
        for (unsigned i = 0; i < COCO3_VIDEO_WIDTH; i++) lit += out[i] != 0;
        CHECK(lit == 0u, "lit %u ticks with no write", lit);
    }
    CHECK(frame.nchg < COCO3_VIDEO_CHANGES, "%u writes kept", frame.nchg);

    /* A border shows a write as its cycle ends; a 512-wide line's, whose
     * border is in the window. */
    video_line_t b;
    memset(&b, 0, sizeof b);
    b.kind = VIDEO_ACTIVE;
    b.vmode = 0x80;
    b.vres = 0x1A;   /* HRES 6 */
    b.border = 7;
    b.nchg = 1;
    video_change_t bc = { (uint16_t)(video_window_tick(0, b.vres) + 30u), VIDEO_R_BORDER, 9 };
    video_render(&b, &bc, out);
    CHECK(out[21] == 7 && out[22] == 9 && out[63] == 9 && out[64] == 0 && out[576] == 9,
          "border %u %u %u %u %u", out[21], out[22], out[63], out[64], out[576]);

    /* Bytes of 4 ticks to bytes of 8 at byte n: n, the first half of
     * n + 2, then n + 3 on. Each byte here is its own number, twice. */
    video_line_t w;
    memset(&w, 0, sizeof w);
    w.kind = VIDEO_ACTIVE;
    w.vmode = 0x80;
    w.vres = 0x1E;
    w.nbytes = COCO3_VIDEO_LINE_BYTES;
    for (unsigned i = 0; i < 16; i++) w.palette[i] = (uint8_t)i;
    for (unsigned i = 0; i < w.nbytes; i++) w.data[i] = (uint8_t)((i & 15u) * 0x11u);
    w.nchg = 1;
    video_change_t wc = { (uint16_t)(185u + 21u + 320u), VIDEO_R_VRES, 0x16 };   /* byte 80 */
    video_render(&w, &wc, out);
    CHECK(out[319] == 15 && out[320] == 0 && out[327] == 0 && out[328] == 2 && out[331] == 2 &&
          out[332] == 3 && out[339] == 3 && out[340] == 4,
          "width: %u %u %u %u %u %u %u %u", out[319], out[320], out[327], out[328], out[331],
          out[332], out[339], out[340]);

    /* HOFF written on each line at a tick that drifts: taken by the line
     * where the write is before the active area's start, 185 here. */
    static const uint8_t hoff[] = {
        0x86, 0x04, 0xB7, 0xFF, 0x9F,       /* LDA #4   STA $FF9F */
        0x20, 0xFE,
    };
    for (unsigned at = 170; at < 200; at += 5) {
        boot(0x00, hoff, sizeof hoff);
        bus_write(&m, 0xFF9F, 0x00);
        (void)coco3_run_field(&m);
        /* To a line of the picture, then to the write's cycle. */
        uint32_t line = 0;
        while (!m.v_active || line < 60u) { (void)coco3_run(&m, COCO3_LINE_TICKS); line++; }
        uint64_t now;
        do {
            (void)coco3_run(&m, 1);
            now = (coco3_ticks(&m) - m.line0) % COCO3_LINE_TICKS;
        } while (now + 6u * 8u < at || now + 6u * 8u >= at + 24u);
        m.cpu.pc = 0x2000;                  /* its STA's write 6 cycles on */
        (void)coco3_run(&m, 7u * 8u);
        unsigned wt = (unsigned)now + 6u * 8u;
        CHECK((m.vid_xoff == 8u) == (wt < 185u), "HOFF at %u: offset %u", wt, m.vid_xoff);
    }

    /* VOFF written in the top border is this field's. */
    boot(0x00, hoff, sizeof hoff);
    bus_write(&m, 0xFF9F, 0x00);
    memset(ram + 0x68000, 0x33, 0x8000);
    (void)coco3_run_field(&m);
    while (m.v_sync || m.v_active || m.v_no_border) (void)coco3_run(&m, COCO3_LINE_TICKS);
    bus_write(&m, 0xFF9D, 0xD0);
    while (!m.v_active) (void)coco3_run(&m, COCO3_LINE_TICKS);
    CHECK((m.vid_b & 0x78000u) == 0x68000u, "the picture from $%05X", m.vid_b);

    /* The slow clock keeps RESET's phase: from any fast cycle, a slow one
     * ends 16n ticks from it; and some of these had to wait. */
    static const uint8_t nops[] = { 0x12, 0x12, 0x21, 0xFE, 0x12, 0x21, 0xFE, 0xB7, 0xFF, 0xD8,
                                    0x12, 0xB7, 0xFF, 0xD9, 0x21, 0xFE, 0x20, 0xEE };
    boot(0x00, nops, sizeof nops);
    unsigned slow = 0, odd = 0;
    for (unsigned i = 0; i < 2000; i++) {
        uint32_t was = m.tpc;
        (void)coco3_run(&m, 1);
        uint64_t t = coco3_ticks(&m) - m.line0 + COCO3_RESET_PHASE + 16u * COCO3_FIELD_TICKS;
        if (m.tpc == 16u) {
            slow++;
            CHECK((t & 15u) == 0u, "a slow cycle ends %u ticks out", (unsigned)(t & 15u));
        } else if (was == 8u) {
            odd += (t & 15u) != 0u;
        }
    }
    CHECK(slow > 50u && odd > 50u, "%u slow, %u fast out of its phase", slow, odd);
    TEST_DONE();
}
