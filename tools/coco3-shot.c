/* coco3-shot.c — a field of the GIME's picture as an image (design.md
 * §6 M4, D11).
 *
 *   coco3-shot [-fields N] [-type TEXT] [-card N] [-bin FILE] [-wide]
 *              [-ram 128|512|1024|2048] [-composite] [-artifacts off|simple|full]
 *              [-phase blue|red] out.ppm
 *
 * Boots a CoCo 3 on the owner's ROM (found as test/host/guest3.c finds
 * it), types TEXT ("\n" for ENTER) once BASIC says OK, loads FILE (a
 * LOADM binary) and runs it from its exec address, runs N more fields,
 * and writes the last whole field as a binary PPM the way the panel will
 * show it: 320 pixels a line, each the average of two ticks of the pixel
 * clock (so a 256-wide mode sits at 1:1 inside its border and a 640-wide
 * one is averaged), one row a line from the end of the vertical sync, in
 * the RGB monitor's colours, or with -composite as the panel shows a
 * composite one's, its artefacts full unless said (composite.h), in the
 * panel's RGB565 and a 640-wide mode blended for the panel's curve, which
 * a computer's display shows too bright (panel.h). -card draws a test card of the tool's own on
 * a stand-in ROM instead, and needs no image:
 *
 *   1  320x225 graphics, 16 colours: the palette's bars over a ramp
 *   2  80-column text with attributes: the character set in every colour
 *   3  the CoCo 1/2's 32-column text and semigraphics, CSS 0
 *   4  640x192 graphics, 4 colours: one-tick stripes, averaged
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bus.h"
#include "guest3.h"
#include "panel.h"
#include "video.h"

static guest3_t g;
static video_frame_t frame;

/* ---- typing ----------------------------------------------------------- */

/* The CoCo 3's matrix: the row is PIA0's PA bit, the column its PB bit. */
static bool key_of(char ch, int *row, int *col, bool *shift) {
    static const char unshifted[] = "@ABCDEFGHIJKLMNOPQRSTUVWXYZ....\x20" "01234567" "89:;,-./";
    static const char shifted[]   = "................................" ".!\"#$%&'" "()*+<=>?";
    *shift = false;
    if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 'a' + 'A');
    if (ch == '\n') { *row = 6; *col = 0; return true; }
    for (int i = 0; i < 48; i++) {
        if (unshifted[i] == ch && ch != '.') { *row = i / 8; *col = i % 8; return true; }
        if (shifted[i] == ch && ch != '.') { *row = i / 8; *col = i % 8; *shift = true; return true; }
    }
    if (ch == '.') { *row = 5; *col = 6; return true; }
    return false;
}

static void fields(unsigned n) {
    for (unsigned i = 0; i < n; i++) coco3_run_field(&g.m);
}

static void type(const char *s) {
    for (; *s; s++) {
        int row, col;
        bool shift;
        if (!key_of(*s, &row, &col, &shift)) {
            fprintf(stderr, "coco3-shot: no key for '%c'\n", *s);
            continue;
        }
        if (shift) coco3_key_set(&g.m, 6, 7, true);
        coco3_key_set(&g.m, row, col, true);
        fields(4);
        coco3_key_set(&g.m, row, col, false);
        if (shift) coco3_key_set(&g.m, 6, 7, false);
        /* After ENTER, time for BASIC to take the line in: a key pressed
         * while it tokenises a long one is lost. */
        fields(*s == '\n' ? 30u : 4u);
    }
}

/* ---- the test cards --------------------------------------------------- */

static void pal(const uint8_t p[16]) {
    for (unsigned i = 0; i < 16; i++) bus_write(&g.m, (uint16_t)(0xFFB0u + i), p[i]);
}

/* The RGB monitor's 16 colours: black, the six primaries and secondaries
 * dark and bright, greys. */
static const uint8_t rgb16[16] = { 0x00, 0x04, 0x02, 0x01, 0x06, 0x05, 0x03, 0x07,
                                   0x38, 0x24, 0x12, 0x09, 0x36, 0x2D, 0x1B, 0x3F };

static void card(unsigned n) {
    static uint8_t rom[COCO3_ROM_SIZE];
    memset(rom, 0x12, sizeof rom);
    rom[0x0000] = 0x20; rom[0x0001] = 0xFE;           /* $8000: BRA $8000 */
    rom[0x7FFE] = 0x80; rom[0x7FFF] = 0x00;
    guest3_build(&g, 512, COCO3_CPU_6809, rom);
    coco3_run_field(&g.m);
    uint8_t *ram = g.ram;
    const uint32_t base = 0x60000u;                   /* VOFF $C000 */
    switch (n) {
    case 1:
    default:
        for (unsigned y = 0; y < 225; y++)
            for (unsigned x = 0; x < 160; x++) {
                unsigned c = y < 150 ? x / 10u : (x * 16u / 160u + y / 15u) & 15u;
                ram[base + y * 160u + x] = (uint8_t)((c << 4) | c);
            }
        bus_write(&g.m, 0xFF90, 0x00);
        bus_write(&g.m, 0xFF98, 0x80);
        bus_write(&g.m, 0xFF99, 0x7E);                /* LPF 225, HRES 7, CRES 2 */
        bus_write(&g.m, 0xFF9A, 0x00);
        bus_write(&g.m, 0xFF9D, 0xC0);
        bus_write(&g.m, 0xFF9E, 0x00);
        pal(rgb16);
        break;
    case 2:
        for (unsigned i = 0; i < 80u * 24u; i++) {
            unsigned row = i / 80u;
            ram[base + 2u * i] = (uint8_t)(0x20u + (i % 96u));
            ram[base + 2u * i + 1u] = (uint8_t)((((row & 7u) ^ 7u) << 3) | ((row >> 3) & 7u) |
                                                (row == 20u ? 0x40u : 0u));
        }
        bus_write(&g.m, 0xFF90, 0x00);
        bus_write(&g.m, 0xFF98, 0x03);                /* text, 8 lines a row */
        bus_write(&g.m, 0xFF99, 0x15);                /* 80 columns, attributes */
        bus_write(&g.m, 0xFF9A, 0x12);
        bus_write(&g.m, 0xFF9D, 0xC0);
        bus_write(&g.m, 0xFF9E, 0x00);
        pal(rgb16);
        break;
    case 3: {
        static const char msg[] = "PICO-COCO3: THE GIME'S PICTURE";
        for (unsigned i = 0; i < 512; i++) ram[0x70400u + i] = (uint8_t)(i & 0xFFu);
        for (unsigned i = 0; msg[i]; i++) ram[0x70400u + i] = (uint8_t)(msg[i] & 0x3Fu);
        static const uint8_t coco[16] = { 0x12, 0x36, 0x09, 0x24, 0x3F, 0x1B, 0x2D, 0x26,
                                          0x00, 0x12, 0x00, 0x3F, 0x00, 0x12, 0x00, 0x26 };
        bus_write(&g.m, 0xFF90, 0x80);                /* the CoCo 1/2's modes */
        bus_write(&g.m, 0xFF9C, 0x0F);                /* VSC: rows of 12 lines */
        bus_write(&g.m, 0xFF9D, 0xE0);                /* VOFF's top bits: $70000 */
        bus_write(&g.m, 0xFF23, 0x00);
        bus_write(&g.m, 0xFF22, 0xF8);
        bus_write(&g.m, 0xFF23, 0x04);
        bus_write(&g.m, 0xFF22, 0x00);
        bus_write(&g.m, 0xFFC9, 0);                   /* the SAM's F: $0400 */
        pal(coco);
        break;
    }
    case 4:
        for (unsigned y = 0; y < 192; y++)
            for (unsigned x = 0; x < 160; x++)
                ram[base + y * 160u + x] = y < 64 ? 0x1Bu : y < 128 ? 0x55u : 0xE4u;
        bus_write(&g.m, 0xFF90, 0x00);
        bus_write(&g.m, 0xFF98, 0x80);
        bus_write(&g.m, 0xFF99, 0x1D);                /* HRES 7, CRES 1: 640x4 */
        bus_write(&g.m, 0xFF9A, 0x09);
        bus_write(&g.m, 0xFF9D, 0xC0);
        bus_write(&g.m, 0xFF9E, 0x00);
        pal((const uint8_t[16]){ 0x00, 0x24, 0x12, 0x3F });
        break;
    }
}

/* ---- a machine-code program ----------------------------------------- */

/* A Disk BASIC binary (LOADM's format: segments of 00 len addr data, then
 * FF 00 00 exec) written through the CPU's map, then run from its exec
 * address, as LOADM and EXEC would. */
static int load_bin(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); return 1; }
    static uint8_t buf[65536 + 5];
    size_t n = fread(buf, 1, sizeof buf, f);
    fclose(f);
    for (size_t i = 0; i + 5 <= n;) {
        unsigned len = ((unsigned)buf[i + 1] << 8) | buf[i + 2];
        unsigned addr = ((unsigned)buf[i + 3] << 8) | buf[i + 4];
        if (buf[i] == 0xFFu) {
            g.m.cpu.pc = (uint16_t)addr;
            return 0;
        }
        if (buf[i] != 0x00u || i + 5 + len > n) break;
        for (unsigned k = 0; k < len; k++) bus_write(&g.m, (uint16_t)(addr + k), buf[i + 5 + k]);
        i += 5 + len;
    }
    fprintf(stderr, "coco3-shot: %s is not a LOADM binary\n", path);
    return 1;
}

/* ---- the image -------------------------------------------------------- */

static bool wide;   /* -wide: a pixel a tick, not the panel's average */

static bool composite, red;
static unsigned artefacts = COMPOSITE_FULL;

static int write_ppm(const char *path) {
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); return 1; }
    fprintf(f, "P6\n%u %u\n255\n", COCO3_VIDEO_WIDTH / (wide ? 1u : 2u), (unsigned)frame.lines);
    static uint8_t out[COCO3_VIDEO_WIDTH];
    if (composite) {
        static panel_t p;
        static uint16_t row[COCO3_PANEL_W];
        panel_init(&p);   /* its top row the frame's first line */
        panel_set_video(&p, true, artefacts, red);
        for (unsigned y = 0; y < frame.lines; y++) {
            panel_row(&p, &frame, y, row);
            for (unsigned x = 0; x < COCO3_PANEL_W; x++) {
                unsigned r = row[x] >> 11, gr = (row[x] >> 5) & 63u, b = row[x] & 31u;
                uint8_t px[3] = { (uint8_t)(r << 3 | r >> 2), (uint8_t)(gr << 2 | gr >> 4),
                                  (uint8_t)(b << 3 | b >> 2) };
                fwrite(px, 1, 3, f);
            }
        }
        return fclose(f) ? 1 : 0;
    }
    for (unsigned y = 0; y < frame.lines; y++) {
        video_render(&frame.line[y], video_changes(&frame, &frame.line[y]), out);
        for (unsigned x = 0; wide && x < COCO3_VIDEO_WIDTH; x++) {
            uint8_t px[3];
            video_rgb(out[x], &px[0], &px[1], &px[2]);
            fwrite(px, 1, 3, f);
        }
        for (unsigned x = 0; !wide && x < COCO3_VIDEO_WIDTH; x += 2u) {
            uint8_t r0, g0, b0, r1, g1, b1;
            video_rgb(out[x], &r0, &g0, &b0);
            video_rgb(out[x + 1u], &r1, &g1, &b1);
            uint8_t px[3] = { (uint8_t)((r0 + r1 + 1u) / 2u), (uint8_t)((g0 + g1 + 1u) / 2u),
                              (uint8_t)((b0 + b1 + 1u) / 2u) };
            fwrite(px, 1, 3, f);
        }
    }
    return fclose(f) ? 1 : 0;
}

int main(int argc, char **argv) {
    unsigned n = 30, ram_k = 512, card_n = 0;
    const char *text = NULL, *out = NULL, *bin = NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-fields") && i + 1 < argc) n = (unsigned)atoi(argv[++i]);
        else if (!strcmp(argv[i], "-type") && i + 1 < argc) text = argv[++i];
        else if (!strcmp(argv[i], "-card") && i + 1 < argc) card_n = (unsigned)atoi(argv[++i]);
        else if (!strcmp(argv[i], "-bin") && i + 1 < argc) bin = argv[++i];
        else if (!strcmp(argv[i], "-wide")) wide = true;
        else if (!strcmp(argv[i], "-composite")) composite = true;
        else if (!strcmp(argv[i], "-artifacts") && i + 1 < argc) {
            const char *how = argv[++i];
            artefacts = !strcmp(how, "off") ? COMPOSITE_OFF
                      : !strcmp(how, "simple") ? COMPOSITE_SIMPLE : COMPOSITE_FULL;
        }
        else if (!strcmp(argv[i], "-phase") && i + 1 < argc) red = !strcmp(argv[++i], "red");
        else if (!strcmp(argv[i], "-ram") && i + 1 < argc) ram_k = (unsigned)atoi(argv[++i]);
        else if (argv[i][0] != '-' && !out) out = argv[i];
        else {
            fprintf(stderr, "usage: %s [-fields N] [-type TEXT] [-card N] [-bin FILE] [-wide] [-ram 128|512|1024|2048] [-composite] [-artifacts off|simple|full] [-phase blue|red] out.ppm\n",
                    argv[0]);
            return 2;
        }
    }
    if (!out) {
        fprintf(stderr, "coco3-shot: no output file\n");
        return 2;
    }
    if (composite && wide) {
        fprintf(stderr, "coco3-shot: -composite is the panel's picture, not -wide's\n");
        return 2;
    }
    if (card_n) {
        card(card_n);
    } else {
        const char *dir = "";
        const uint8_t *rom = guest3_find_rom(&dir);
        if (!rom) {
            fprintf(stderr, "coco3-shot: no CoCo 3 ROM in %s\n", dir);
            return 77;
        }
        guest3_build(&g, ram_k, COCO3_CPU_6809, rom);
        if (!guest3_boot(&g, 600)) {
            fprintf(stderr, "coco3-shot: BASIC did not say OK\n");
            return 1;
        }
        if (text) {
            static char buf[1024];
            size_t k = 0;
            for (const char *p = text; *p && k + 1 < sizeof buf; p++) {
                if (p[0] == '\\' && p[1] == 'n') { buf[k++] = '\n'; p++; }
                else buf[k++] = *p;
            }
            buf[k] = 0;
            type(buf);
        }
        if (bin && load_bin(bin)) return 1;
    }
    coco3_set_frame(&g.m, &frame);
    fields(n < 2 ? 2 : n);
    return write_ppm(out);
}
