/* test_video.c — the GIME's picture without the oracle (video.h, coco3.h,
 * design.md §6 M4): the RGB monitor's levels, a line centred on its
 * active area, the frame's lines by field rate and LPF, a blinking and an
 * underlined attribute, and a copied machine keeping its own frame. Each
 * beside a control that must fail. test_video_oracle holds every mode to
 * XRoar's GIME.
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

static void boot(void) {
    memset(rom, 0x12, sizeof rom);
    rom[0x0000] = 0x20; rom[0x0001] = 0xFE;           /* $8000: BRA $8000 */
    rom[0x7FFE] = 0x80; rom[0x7FFF] = 0x00;
    coco3_config_t cfg;
    coco3_config_default(&cfg);
    coco3_init(&m, &cfg, ram);
    coco3_load_rom(&m, rom, sizeof rom);
    coco3_power_on(&m);
    coco3_set_frame(&m, &frame);
}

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

int main(void) {
    /* The monitor's levels: each gun's high bit in 5-3, its low in 2-0. */
    uint8_t r, g, b;
    video_rgb(0x3F, &r, &g, &b);
    CHECK(r == 255 && g == 255 && b == 255, "white %u %u %u", r, g, b);
    video_rgb(0x20, &r, &g, &b);
    CHECK(r == 204 && g == 0 && b == 0, "R1 %u %u %u", r, g, b);
    video_rgb(0x04, &r, &g, &b);
    CHECK(r == 128 && g == 0 && b == 0, "R0 %u %u %u", r, g, b);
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
    l.rowmask = 8;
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
    /* 50 Hz. The field it is written in has 263 lines and a top border
     * of 46, so its active area runs on into the next, as XRoar's does. */
    bus_write(&m, 0xFF98, 0x88);
    for (int i = 0; i < 3; i++) coco3_run_field(&m);
    CHECK(frame.lines == COCO3_FIELD_LINES_50 - COCO3_SYNC_LINES, "%u lines", frame.lines);
    CHECK(first_active(&frame) == 46 && active_lines(&frame) == 225,
          "50 Hz LPF 3: from %u, %u", first_active(&frame), active_lines(&frame));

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
