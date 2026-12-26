/* test_gime_measured.c — the GIME where it was measured to differ from
 * XRoar 1.13, which the oracles follow (design.md §6 M24, §7): the line an
 * underline is on, and in the CoCo 1/2's modes the rows by VSC, the halves
 * of a semigraphics block, the dots of a byte by GM and the SAM's V, and
 * VRES bit 4; and what a register that is not there reads.
 *
 * What is wanted is from Luc Dion's gime-measurements 1.7 (CC BY 4.0),
 * sections 9 and 14, taken on a real 1986 GIME and a real 1987, which were
 * alike in all of it; LPR 0 to 2 are from the 1986 alone (gime-die's
 * hwtest), and the readings of $FF80 from gime-die's LEFTOVER.BAS on both.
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

#define ROM_LAST 0x1Bu                  /* $FFFF's byte in the real ROM     */

static void boot(coco3_gime_t part) {
    memset(rom, 0x12, sizeof rom);
    rom[0x001B] = 0x20; rom[0x001C] = 0xFE;           /* $801B: BRA * */
    rom[0x7FFE] = 0x80; rom[0x7FFF] = ROM_LAST;
    coco3_config_t cfg;
    coco3_config_default(&cfg);
    cfg.gime = part;
    coco3_init(&m, &cfg, ram);
    coco3_load_rom(&m, rom, sizeof rom);
    coco3_power_on(&m);
    coco3_set_frame(&m, &frame);
}

/* A CoCo 1/2 mode, its page at 0: $FF22's bits, the SAM's V, $FF9C and
 * $FF99; palette register i of colour i. */
static void coco(coco3_gime_t part, uint8_t pb, unsigned v, uint8_t vsc, uint8_t vres) {
    boot(part);
    bus_write(&m, 0xFF90, 0x80);
    bus_write(&m, 0xFF99, vres);
    bus_write(&m, 0xFF9C, vsc);
    bus_write(&m, 0xFF23, 0x00);
    bus_write(&m, 0xFF22, 0xF8);
    bus_write(&m, 0xFF23, 0x04);
    bus_write(&m, 0xFF22, pb);
    for (unsigned b = 0; b < 3; b++) bus_write(&m, (uint16_t)(0xFFC0u + 2u * b + ((v >> b) & 1u)), 0);
    for (unsigned i = 0; i < 16; i++) bus_write(&m, (uint16_t)(0xFFB0u + i), (uint8_t)i);
}

static void run(void) { for (unsigned i = 0; i < 3; i++) (void)coco3_run_field(&m); }

/* Line `y` of the picture, drawn; its record. */
static const video_line_t *line(unsigned y) {
    for (unsigned r = 0; r < frame.lines; r++) {
        const video_line_t *l = &frame.line[r];
        if (l->kind != VIDEO_ACTIVE || y--) continue;
        video_render(l, video_changes(&frame, l), out);
        return l;
    }
    return NULL;
}

/* The line of each row an underline is on, by LPR; none for 0 to 2. */
static int test_underline(coco3_gime_t part) {
    static const int want[8] = { -1, -1, -1, 7, 8, 8, 9, 9 };
    static const unsigned lines[8] = { 1, 1, 2, 8, 9, 10, 11, 192 };
    for (unsigned k = 0; k < 9; k++) {
        /* Last, LPR 4 with VSC 3: it takes three lines off the first row,
         * and none off the next. */
        unsigned lpr = k < 8u ? k : 4u, vsc = k < 8u ? 0u : 3u;
        boot(part);
        for (unsigned a = 0; a < 0x8000u; a += 2) {   /* spaces, underlined, 5 on 2 */
            ram[a] = 0x20;
            ram[a + 1u] = 0x40 | (5u << 3) | 2u;
        }
        bus_write(&m, 0xFF90, 0x00);
        bus_write(&m, 0xFF9C, (uint8_t)vsc);
        bus_write(&m, 0xFF98, (uint8_t)lpr);
        bus_write(&m, 0xFF99, 0x15);
        for (unsigned i = 0; i < 16; i++) bus_write(&m, (uint16_t)(0xFFB0u + i), (uint8_t)i);
        run();
        for (unsigned y = 0; y < 192u; y++) {
            CHECK(line(y) != NULL, "LPR %u: no line %u", lpr, y);
            /* With no limit the counter still wraps at 16. */
            unsigned at = lpr == 7u ? y % 16u : (y + vsc) % lines[lpr];
            bool ul = (int)at == want[lpr];
            CHECK(out[320] == (ul ? 13u : 2u), "part %u, LPR %u, line %u: colour %u", part, lpr, y, out[320]);
        }
    }
    return 0;
}

/* The rows' lines in graphics by $FF9C, for three lines a row, two and
 * one, from memory that holds each row's number. */
static int test_rows(coco3_gime_t part) {
    static const uint8_t three[4] = { 2, 1, 1, 3 }, two[4] = { 1, 2, 1, 2 };
    for (unsigned v = 0; v < 8; v++)
        for (unsigned vsc = 0; vsc < 16; vsc++) {
            coco(part, 0xF0, v, (uint8_t)vsc, 0);
            unsigned bytes = (v & 1u) ? 16u : 32u;
            for (unsigned a = 0; a < 0x4000u; a++) ram[a] = (uint8_t)(a / bytes);
            run();
            unsigned per = v < 3u ? three[vsc & 3u] : v < 5u ? two[vsc & 3u] : 1u;
            for (unsigned y = 0; y < 192u; y++) {
                const video_line_t *l = line(y);
                CHECK(l && l->nbytes == bytes && l->data[0] == (uint8_t)(y / per),
                      "part %u, V %u, VSC %u, line %u: row %u, not %u", part, v, vsc, y,
                      l ? l->data[0] : 999u, y / per);
            }
        }
    return 0;
}

/* The text's rows by $FF9C, and which half of a semigraphics block each
 * line shows: upper or lower, from the second row on. */
static int test_halves(coco3_gime_t part) {
    static const struct { uint8_t vsc; const char *row; } t[] = {
        { 0x0F, "UUUUUULLLLLL" }, { 0x00, "LLLLLLLLLLL" }, { 0x01, "LLLLLLLLLL" },
        { 0x03, "LLLLLLLL" }, { 0x07, "LLLL" }, { 0x0B, "UULL" }, { 0x0C, "ULL" },
        { 0x0D, "LL" }, { 0x0E, "U" },
    };
    for (unsigned i = 0; i < sizeof t / sizeof t[0]; i++) {
        coco(part, 0x00, 0, t[i].vsc, 0);
        unsigned n = (unsigned)strlen(t[i].row);
        for (unsigned a = 0; a < 0x4000u; a++)        /* the upper blocks lit, a colour a row */
            ram[a] = (uint8_t)(0x8Cu | ((a / 32u) & 7u) << 4);
        run();
        for (unsigned y = n; y < 192u; y++) {
            unsigned want = t[i].row[y % n] == 'U' ? (y / n) & 7u : 8u;
            CHECK(line(y) != NULL, "no line %u", y);
            CHECK(out[66] == want && out[575] == want, "part %u, VSC %X, line %u: colour %u, not %u",
                  part, t[i].vsc, y, out[66], want);
        }
    }
    /* BASIC's $0F has a blank line above a letter's eight; $00 none. */
    for (unsigned k = 0; k < 2u; k++) {
        coco(part, 0x00, 0, k ? 0x00 : 0x0F, 0);
        memset(ram, 0x40 | 0x05, 0x4000);             /* E, whose top is a bar */
        run();
        unsigned n = k ? 11u : 12u, first = n;
        for (unsigned y = 0; y < n; y++) {
            CHECK(line(n + y) != NULL, "no line %u", n + y);
            bool ink = memchr(out + 64, 13, 16) != NULL && memchr(out + 64, 12, 16) != NULL;
            if (ink && first == n) first = y;
        }
        CHECK(first == (k ? 0u : 1u), "part %u, VSC %u: the letter from line %u", part, k ? 0u : 15u, first);
    }
    return 0;
}

/* The dots of a byte, $1B, by GM and V: how many ticks each and their
 * palette registers. V 6 and 7 were measured; that the others go by V's
 * low bit is by gime-die's gates, and by BASIC, whose PMODE 0 and 2 are GM
 * 3 on V 3 and GM 5 on V 5, eight dots a byte. GM 2, 4 and 6 on an odd V
 * give a dot twice the next bit and its own. */
static int test_dots(coco3_gime_t part) {
    static const struct { uint8_t gm; const char *even, *odd; } t[] = {
        { 0, "0123", "0123" },
        { 1, "8989", "88899899" }, { 3, "8989", "88899899" }, { 5, "8989", "88899899" },
        { 2, "0123", "00231231" }, { 4, "0123", "00231231" }, { 6, "0123", "00231231" },
        { 7, "88899899", "88899899" },
    };
    for (unsigned v = 0; v < 8; v++)
        for (unsigned i = 0; i < 8u; i++) {
            const char *want = (v & 1u) ? t[i].odd : t[i].even;
            unsigned n = (unsigned)strlen(want), ticks = ((v & 1u) ? 32u : 16u) / n;
            coco(part, (uint8_t)(0x80u | t[i].gm << 4), v, 0x0F, 0);
            memset(ram, 0x1B, 0x4000);
            run();
            CHECK(line(10) != NULL, "no picture");
            for (unsigned x = 0; x < 512u; x++) {
                unsigned c = (unsigned)(want[x / ticks % n] - '0');
                CHECK(out[64u + x] == c, "part %u, GM %u, V %u, tick %u: %u, not %u", part, t[i].gm, v, x,
                      out[64u + x], c);
            }
        }
    return 0;
}

/* VRES bit 4: PMODE 4 is 64 dots a line, bit 7 of the first of each two
 * bytes, and a row moves on by 128; the text has 64 characters a row, and
 * a block shows its left half. */
static int test_bit4(coco3_gime_t part) {
    coco(part, 0xF0, 6, 0x0F, 0x10);
    for (unsigned a = 0; a < 0x8000u; a++) ram[a] = (uint8_t)((a * 0x9E37u) >> 8);
    run();
    for (unsigned y = 0; y < 192u; y++) {
        CHECK(line(y) != NULL, "no line %u", y);
        for (unsigned x = 0; x < 512u; x++) {
            unsigned want = 8u + (ram[y * 128u + x / 8u * 2u] >> 7);
            CHECK(out[64u + x] == want, "part %u, PMODE 4, line %u, tick %u: %u", part, y, x, out[64u + x]);
        }
    }
    coco(part, 0x00, 0, 0x0F, 0x10);
    for (unsigned a = 0; a < 0x4000u; a++)            /* $8A: the left blocks lit; $85: the right */
        ram[a] = (uint8_t)(((a & 1u) ? 0x85u : 0x8Au) | ((a / 64u) & 7u) << 4);
    run();
    for (unsigned y = 0; y < 192u; y++) {
        const video_line_t *l = line(y);
        CHECK(l && l->nbytes == 64u, "%u characters", l ? l->nbytes : 0u);
        for (unsigned x = 0; x < 512u; x++) {
            unsigned want = (x / 8u & 1u) ? 8u : (y / 12u) & 7u;
            CHECK(out[64u + x] == want, "part %u, blocks, line %u, tick %u: %u, not %u", part, y, x,
                  out[64u + x], want);
        }
    }
    char text[80];
    memset(ram, 0x41, 0x4000);
    CHECK(coco3_text_row(&m, 3, text, sizeof text) && strlen(text) == 64u, "%u columns as text",
          (unsigned)strlen(text));
    return 0;
}

/* $FF80 read by `code`, at `at`, with X at `x`; what A holds after. */
static uint8_t reads(uint16_t at, const uint8_t *code, size_t n, uint16_t x) {
    if (at < 0x8000u) memcpy(ram + 0x70000u + at, code, n);
    else              memcpy(rom + (at - 0x8000u), code, n), coco3_load_rom(&m, rom, sizeof rom);
    m.cpu.pc = at;
    m.cpu.x = x;
    m.cpu.a = 0x55;
    (void)coco3_run(&m, 1);
    return m.cpu.a;
}

static int test_bus(coco3_gime_t part) {
    static const uint8_t peek[] = { 0xA6, 0x84, 0x7E };          /* LDA ,X    then a JMP */
    static const uint8_t ext[]  = { 0xB6, 0xFF, 0x80, 0x7E };    /* LDA $FF80 */
    static const uint8_t off[]  = { 0xA6, 0x01, 0x7E };          /* LDA 1,X   */
    static const uint8_t inc[]  = { 0xA6, 0x80, 0x7E };          /* LDA ,X+   */
    bool y87 = part == COCO3_GIME_1987;
    boot(part);
    unsigned dead = y87 ? ROM_LAST : 0u;
    unsigned v = reads(0x2000, peek, sizeof peek, 0xFF80);
    CHECK(v == 0x7Eu, "part %u: PEEK(&HFF80) from RAM $%02X", part, v);
    v = reads(0x2000, ext, sizeof ext, 0);
    CHECK(v == dead, "part %u: LDA $FF80 $%02X", part, v);
    v = reads(0x2000, off, sizeof off, 0xFF7F);
    CHECK(v == dead, "part %u: LDA 1,X $%02X", part, v);
    v = reads(0x2000, inc, sizeof inc, 0xFF80);
    CHECK(v == dead, "part %u: LDA ,X+ $%02X", part, v);
    v = reads(0x9000, peek, sizeof peek, 0xFF80);
    CHECK(v == (y87 ? 0x7Eu : 0u), "part %u: LDA ,X from ROM $%02X", part, v);
    /* A bank register drives six bits of the eight. */
    bus_write(&m, 0xFFA0, 0x38);
    v = reads(0x2000, peek, sizeof peek, 0xFFA0);
    CHECK(v == (0x38u | 0x40u), "part %u: a bank register $%02X", part, v);
    /* What the GIME does not answer is the board's bus, as it was. */
    v = reads(0x2000, peek, sizeof peek, 0xFF10);
    CHECK(v == ROM_LAST, "part %u: $FF10 $%02X", part, v);
    /* The trace's machine has XRoar's. */
    m.xroar_clock = true;
    v = reads(0x2000, peek, sizeof peek, 0xFF80);
    CHECK(v == ROM_LAST, "part %u: as XRoar $%02X", part, v);
    return 0;
}

int main(void) {
    static const coco3_gime_t parts[2] = { COCO3_GIME_1986, COCO3_GIME_1987 };
    for (unsigned p = 0; p < 2; p++)
        if (test_underline(parts[p]) || test_rows(parts[p]) || test_halves(parts[p]) ||
            test_dots(parts[p]) || test_bit4(parts[p]) || test_bus(parts[p]))
            return 1;
    TEST_DONE();
}
