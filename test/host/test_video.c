/* test_video.c — the GIME's picture without the oracle (video.h, coco3.h,
 * design.md §6 M4): the RGB monitor's levels, a line centred on its
 * active area, the frame's lines by field rate and LPF, a blinking and an
 * underlined attribute, and a copied machine keeping its own frame; and
 * where real chips differ from XRoar (design.md §7), the row's step by
 * part and the slow and CRES 3 graphics (test_gime_measured has the rest). Each beside a control that must
 * fail. test_video_oracle holds every other mode to XRoar's GIME.
 */

#include <string.h>

#include "bus.h"
#include "coco3.h"
#include "test_util.h"
#include "video.h"

static uint8_t ram[COCO3_RAM_MAX];
static uint8_t rom[COCO3_ROM_SIZE];
static coco3_t m;
static video_frame_t frame, other;
static uint8_t out[COCO3_VIDEO_WIDTH];

static void boot_part(coco3_gime_t part) {
    memset(rom, 0x12, sizeof rom);
    rom[0x0000] = 0x20; rom[0x0001] = 0xFE;           /* $8000: BRA $8000 */
    rom[0x7FFE] = 0x80; rom[0x7FFF] = 0x00;
    coco3_config_t cfg;
    coco3_config_default(&cfg);
    cfg.gime = part;
    coco3_init(&m, &cfg, ram);
    coco3_load_rom(&m, rom, sizeof rom);
    coco3_power_on(&m);
    coco3_set_frame(&m, &frame);
}

static void boot(void) { boot_part(COCO3_GIME_1987); }

static unsigned first_active(const video_frame_t *f) {
    for (unsigned r = 0; r < f->lines; r++)
        if (f->line[r].kind == VIDEO_ACTIVE) return r;
    return ~0u;
}

static unsigned active_lines(const video_frame_t *f) {
    unsigned n = 0;
    for (unsigned r = 0; r < f->lines; r++) n += f->line[r].kind == VIDEO_ACTIVE;
    return n;
}

/* The first byte of each of 24 rows, a line each, or of text at LPR 3
 * eight lines each, from memory that holds in each `run` bytes one letter:
 * 256, or the 80 of a line that WIDTH 40 printed. */
static void rows(coco3_gime_t part, uint8_t init0, uint8_t vmode, uint8_t vres, uint8_t hoff, uint8_t y_lo,
                 unsigned per, unsigned run, char got[25]) {
    boot_part(part);
    for (unsigned a = 0; a < 0x4000u; a++) ram[a] = (uint8_t)('A' + a / run);
    bus_write(&m, 0xFF90, init0);
    bus_write(&m, 0xFF98, vmode);
    bus_write(&m, 0xFF99, vres);
    bus_write(&m, 0xFF9C, (init0 & 0x80u) ? 0x0F : 0x00);   /* 12 lines a row, as BASIC */
    bus_write(&m, 0xFF9D, 0x00);
    bus_write(&m, 0xFF9E, y_lo);
    bus_write(&m, 0xFF9F, hoff);
    for (int i = 0; i < 3; i++) coco3_run_field(&m);
    unsigned r0 = first_active(&frame);
    for (unsigned i = 0; i < 24u; i++)
        got[i] = r0 + i * per < frame.lines ? (char)frame.line[r0 + i * per].data[0] : 0;
    got[24] = 0;
}

static int test_steps(void) {
    static const struct {
        const char *what;
        coco3_gime_t part;
        uint8_t vres, hoff, y_lo, run;                /* run 0: 256 */
        const char *want;
    } t[] = {
        /* The letters Luc Dion read off a real chip of each kind running
         * gime-die's ROW32.BAS (gime-measurements 1.6, section 8). */
        { "ROW32, 1986", COCO3_GIME_1986, 0x00, 0, 3, 80, "AABBBCCDDDEEFFFGGHHHIIJJ" },
        { "ROW32, 1987", COCO3_GIME_1987, 0x00, 0, 3, 80, "AABBBCCGGHHHIIJMNNNOOPPT" },
        /* Control: an ordinary screen never shows it. */
        { "32 bytes aligned, 1987", COCO3_GIME_1987, 0x00, 0, 0, 0, "AAAAAAAABBBBBBBBCCCCCCCC" },
        /* From 16, row 5 is at 216, $D8: the next at 0 or at 256. */
        { "40 bytes, 1986", COCO3_GIME_1986, 0x04, 0, 2, 0, "AAAAAAAAAAAAABBBBBBCCCCC" },
        { "40 bytes, 1987", COCO3_GIME_1987, 0x04, 0, 2, 0, "AAAAAABBBBBBBCCCCCCDDDDD" },
        /* From 8, row 5 is at 208, $D0, which is not it; row 18, 728, is. */
        { "40 bytes from 8, 1986", COCO3_GIME_1986, 0x04, 0, 1, 0, "AAAAAAABBBBBBCCCCCCCCCCC" },
        { "40 bytes and HVEN, 1986", COCO3_GIME_1986, 0x04, 0x80, 3, 0, "ABCDEFGHIJKLMNOPQRSTUVWX" },
        { "32 bytes and HVEN, 1987", COCO3_GIME_1987, 0x00, 0x80, 3, 0, "ABCDEFGHIJKLMNOPQRSTUVWX" },
        { "80 bytes, 1986", COCO3_GIME_1986, 0x05, 0, 3, 0, "AAABBBBCCCDDDEEEFFFGGGGH" },
    };
    for (unsigned i = 0; i < sizeof t / sizeof t[0]; i++) {
        char got[25], text[8];
        rows(t[i].part, 0x00, 0x03, t[i].vres, t[i].hoff, t[i].y_lo, 8, t[i].run ? t[i].run : 256u, got);
        CHECK(!strcmp(got, t[i].want), "%s: %s, not %s", t[i].what, got, t[i].want);
        for (unsigned r = 0; r < 24u; r++) {          /* the screen as text agrees */
            CHECK(coco3_text_row(&m, r, text, sizeof text) && text[0] == got[r],
                  "%s: text row %u is %s", t[i].what, r, text);
        }
    }
    /* The CoCo 1/2's text, rows of 32 bytes too and 16 of 12 lines: that
     * the chip does it here as well is by its gates, not measured. */
    for (unsigned p = 0; p < 2; p++) {
        const char *want = p ? "AAAAAAABCCCCCCCD" : "AAAAAAAABBBBBBBB";
        char got[25], text[8];
        rows(p ? COCO3_GIME_1987 : COCO3_GIME_1986, 0x80, 0x00, 0x00, 0, 3, 12, 256, got);
        for (unsigned r = 0; r < 16u; r++) {
            CHECK(got[r] == want[r], "CoCo text, part %u, row %u: %c", p, r, got[r]);
            CHECK(coco3_text_row(&m, r, text, sizeof text) && text[0] == want[r],
                  "CoCo text, part %u, row %u as text: %s", p, r, text);
        }
    }
    /* Rows of 20 bytes show 20 and move by 16, on both; of 16, by 16. */
    for (unsigned p = 0; p < 2; p++)
        for (unsigned hres = 0; hres < 2; hres++) {
            char got[25];
            rows(p ? COCO3_GIME_1987 : COCO3_GIME_1986, 0x00, 0x80, (uint8_t)(hres << 2), 0, 0, 1, 256, got);
            CHECK(!strcmp(got, "AAAAAAAAAAAAAAAABBBBBBBB"), "HRES %u: %s", hres, got);
            unsigned n = frame.line[first_active(&frame)].nbytes;
            CHECK(n == (hres ? 20u : 16u), "HRES %u: %u bytes", hres, n);
        }
    return 0;
}

/* 16 colours where a byte has 32 ticks: two pixels of 8, then palette
 * register 0 for 16; and CRES 3, register 0 throughout at every HRES. */
static int test_slow(void) {
    video_line_t l;
    memset(&l, 0, sizeof l);
    l.kind = VIDEO_ACTIVE;
    l.vmode = 0x80;
    l.border = 0x3F;
    for (unsigned i = 0; i < 16; i++) l.palette[i] = (uint8_t)(0x10u + i);
    for (unsigned i = 0; i < sizeof l.data; i++) l.data[i] = (uint8_t)(i * 37u + 0x5Bu);
    /* A write that moves nothing, to draw by the other way as well. */
    const video_change_t same = { .at = 300, .reg = VIDEO_R_PB, .v = 0 };
    for (unsigned w = 0; w < 2; w++)
        for (unsigned hres = 0; hres < 8; hres++)
            for (unsigned cres = 2; cres < 4; cres++) {
                l.vres = (uint8_t)((hres << 2) | cres);
                l.nbytes = (uint8_t)video_line_bytes(0, l.vmode, l.vres, 0, 0);
                l.nchg = (uint8_t)w;
                video_render(&l, w ? &same : NULL, out);
                unsigned aa = video_active_ticks(&l), a0 = (COCO3_VIDEO_WIDTH - aa) / 2u;
                unsigned per = aa / l.nbytes;
                for (unsigned x = 0; x < COCO3_VIDEO_WIDTH; x++) {
                    unsigned want = 0x3F;
                    if (x >= a0 && x < a0 + aa) {
                        unsigned v = l.data[(x - a0) / per], at = (x - a0) % per;
                        unsigned px = per == 32u ? 8u : per / 2u;
                        want = 0x10u + (cres == 3u || at >= 2u * px ? 0u : at < px ? v >> 4 : v & 15u);
                    }
                    CHECK(out[x] == want, "HRES %u CRES %u, %u writes, tick %u: %02X, not %02X",
                          hres, cres, w, x, out[x], want);
                }
            }
    return 0;
}

int main(void) {
    if (test_steps() || test_slow()) return 1;
    /* The monitor's levels: each gun's high bit in 5-3, its low in 2-0. */
    uint8_t r, g, b;
    video_rgb(0x3F, &r, &g, &b);
    CHECK(r == 255 && g == 255 && b == 255, "white %u %u %u", r, g, b);
    video_rgb(0x20, &r, &g, &b);
    CHECK(r == 176 && g == 0 && b == 0, "R1 %u %u %u", r, g, b);
    video_rgb(0x04, &r, &g, &b);
    CHECK(r == 75 && g == 0 && b == 0, "R0 %u %u %u", r, g, b);
    video_rgb(0x12, &r, &g, &b);
    CHECK(r == 0 && g == 255 && b == 0, "G1 G0 %u %u %u", r, g, b);
    video_rgb(0x09, &r, &g, &b);
    CHECK(r == 0 && g == 0 && b == 255, "B1 B0 %u %u %u", r, g, b);

    /* A 512-wide line has 64 ticks of border each side; a 640-wide one
     * none. */
    video_line_t l;
    memset(&l, 0, sizeof l);
    l.kind = VIDEO_ACTIVE;
    l.border = 0x07;
    l.vmode = 0x80;
    l.vres = 0x10;                                    /* HRES 4: 512, 2 colours */
    l.palette[1] = 0x3F;
    l.nbytes = (uint8_t)video_line_bytes(0, l.vmode, l.vres, 0, 0);
    memset(l.data, 0xFF, sizeof l.data);
    CHECK(l.nbytes == 64, "%u bytes", l.nbytes);
    video_render(&l, NULL, out);
    CHECK(out[63] == 0x07 && out[64] == 0x3F && out[575] == 0x3F && out[576] == 0x07,
          "512 centred: %02X %02X %02X %02X", out[63], out[64], out[575], out[576]);
    l.vres = 0x14;                                    /* HRES 5: 640 */
    l.nbytes = (uint8_t)video_line_bytes(0, l.vmode, l.vres, 0, 0);
    video_render(&l, NULL, out);
    CHECK(l.nbytes == 80 && out[0] == 0x3F && out[639] == 0x3F, "640: %u %02X", l.nbytes, out[0]);
    l.kind = VIDEO_BORDER;                            /* control: no picture */
    video_render(&l, NULL, out);
    CHECK(out[0] == 0x07 && out[320] == 0x07, "border line %02X", out[320]);

    /* Attributes: underline on the row's last line only; blink takes the
     * foreground to the background only while the flip is set. */
    memset(&l, 0, sizeof l);
    l.kind = VIDEO_ACTIVE;
    l.vmode = 0x03;                                   /* LPR 3: 8 lines */
    l.vres = 0x01;                                    /* 32 columns, attributes */
    for (unsigned i = 0; i < 16; i++) l.palette[i] = (uint8_t)(0x10u + i);
    l.nbytes = (uint8_t)video_line_bytes(0, l.vmode, l.vres, 0, 0);
    CHECK(l.nbytes == 64, "%u bytes", l.nbytes);
    l.data[0] = 0x20;                                 /* a space */
    l.data[1] = 0x40 | (5u << 3) | 2u;                /* underline, fg 5, bg 2 */
    l.row = 7;                                        /* drawn as row 8 */
    video_render(&l, NULL, out);
    CHECK(out[64] == 0x10 + 8 + 5, "underlined: %02X", out[64]);
    l.row = 6;                                        /* control */
    video_render(&l, NULL, out);
    CHECK(out[64] == 0x10 + 2, "not underlined: %02X", out[64]);
    l.row = 7;
    l.data[1] = 0x80 | 0x40 | (5u << 3) | 2u;
    l.blink = true;
    video_render(&l, NULL, out);
    CHECK(out[64] == 0x10 + 2, "blinked: %02X", out[64]);
    l.blink = false;                                  /* control */
    video_render(&l, NULL, out);
    CHECK(out[64] == 0x10 + 8 + 5, "unblinked: %02X", out[64]);

    /* The frame: all a field's lines from the end of the sync, the active
     * area from the top border on, by LPF and the field rate. */
    boot();
    bus_write(&m, 0xFF90, 0x00);
    bus_write(&m, 0xFF98, 0x80);
    bus_write(&m, 0xFF99, 0x00);
    for (int i = 0; i < 3; i++) coco3_run_field(&m);
    CHECK(frame.lines == COCO3_FIELD_LINES - COCO3_SYNC_LINES, "%u lines", frame.lines);
    CHECK(first_active(&frame) == 36 && active_lines(&frame) == 192,
          "60 Hz LPF 0: from %u, %u", first_active(&frame), active_lines(&frame));
    bus_write(&m, 0xFF99, 0x60);                      /* LPF 3: 225 lines */
    for (int i = 0; i < 2; i++) coco3_run_field(&m);
    CHECK(first_active(&frame) == 19 && active_lines(&frame) == 225,
          "60 Hz LPF 3: from %u, %u", first_active(&frame), active_lines(&frame));
    /* 50 Hz, once the field it is written in has passed. */
    bus_write(&m, 0xFF98, 0x88);
    for (int i = 0; i < 3; i++) coco3_run_field(&m);
    CHECK(frame.lines == COCO3_FIELD_LINES_50 - COCO3_SYNC_LINES, "%u lines", frame.lines);
    CHECK(first_active(&frame) == 46 && active_lines(&frame) == 225,
          "50 Hz LPF 3: from %u, %u", first_active(&frame), active_lines(&frame));

    bus_write(&m, 0xFF99, 0x20);                      /* LPF 1: 201 there */
    for (int i = 0; i < 2; i++) coco3_run_field(&m);
    CHECK(first_active(&frame) == 59 && active_lines(&frame) == 201,
          "50 Hz LPF 1: from %u, %u", first_active(&frame), active_lines(&frame));

    /* A copy keeps its own frame and leaves the original's alone. */
    static coco3_t copy;
    static uint8_t ram2[COCO3_RAM_MAX];
    coco3_config_t cfg;
    coco3_config_default(&cfg);
    coco3_init(&copy, &cfg, ram2);
    coco3_set_frame(&copy, &other);
    coco3_copy(&copy, &m);
    CHECK(copy.frame == &other && m.frame == &frame, "frames %p %p", (void *)copy.frame,
          (void *)m.frame);
    memset(&frame, 0, sizeof frame);
    coco3_run_field(&copy);
    coco3_run_field(&copy);
    CHECK(frame.lines == 0 && other.lines > 0, "the copy drew into %u and %u", frame.lines,
          other.lines);

    TEST_DONE();
}
