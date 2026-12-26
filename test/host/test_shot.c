/* test_shot.c — screenshots (shot.h, shotio.h; design.md §6): pictures of
 * a machine of the test's own, saved by the port's file onto a card of the
 * host's (card_sim.h), then read back by a reader that knows only the BMP
 * format. No ROM is needed.
 *
 *   test_shot            check
 *   test_shot --write D  also leave each picture in D, to look at
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bus.h"
#include "card_sim.h"
#include "coco3.h"
#include "composite.h"
#include "panel.h"
#include "shot.h"
#include "shotio.h"
#include "test_util.h"

static uint8_t ram[COCO3_RAM_MAX];
static coco3_t m;
static video_frame_t f;
static panel_t p;
static bool dirty[COCO3_PANEL_H];
static uint16_t scratch[2][COCO3_PANEL_W];
static const char *s_write;

/* ---- a BMP reader ------------------------------------------------------- */

static uint32_t rd16(const uint8_t *b) { return (uint32_t)b[0] | (uint32_t)b[1] << 8; }
static uint32_t rd32(const uint8_t *b) { return rd16(b) | rd16(b + 2) << 16; }

typedef struct {
    uint32_t w, h;
    uint8_t  px[480][640][3];   /* red, green, blue, from the top left */
} image_t;
static image_t s_img;

static const char *decode(const uint8_t *b, size_t n, image_t *o) {
    if (n < 54 || b[0] != 'B' || b[1] != 'M') return "no magic";
    if (rd32(b + 2) != n) return "the file's size";
    uint32_t at = rd32(b + 10), info = rd32(b + 14);
    o->w = rd32(b + 18);
    o->h = rd32(b + 22);
    if (info != 40 || rd16(b + 26) != 1 || rd16(b + 28) != 8 || rd32(b + 30) != 0) return "the kind";
    if (o->w != 640 || o->h != 480) return "the shape";
    uint32_t colours = rd32(b + 46) ? rd32(b + 46) : 256u;
    if (14u + info + colours * 4u > at) return "the table overlaps the pixels";
    uint32_t row = (o->w + 3u) & ~3u;
    if (at + row * o->h != n) return "the pixels' size";
    for (uint32_t y = 0; y < o->h; y++)
        for (uint32_t x = 0; x < o->w; x++) {
            uint8_t i = b[at + (o->h - 1u - y) * row + x];
            if (i >= colours) return "a colour off the table";
            const uint8_t *e = b + 14u + info + 4u * i;
            o->px[y][x][0] = e[2], o->px[y][x][1] = e[1], o->px[y][x][2] = e[0];
        }
    return NULL;
}

/* ---- the pictures -------------------------------------------------------- */

static unsigned polls;
static void poll(void) { polls++; }
/* The card goes wrong with the file half written. */
static void poll_fail(void) { if (++polls == 60) g_card.fail = 1; }
static void poll_full(void) { if (++polls == 60) g_card.full = true; }

static const char *take(void (*fn)(void)) {
    polls = 0;
    return shotio_take(&p, &f, scratch, fn);
}

/* 640x225 in 4 colours: a byte's two bits a tick, so ticks differ within a
 * panel pixel; and 320x192 in 2, of alternate pixels, which make artefacts. */
static void scene(bool wide) {
    static uint8_t rom[COCO3_ROM_SIZE];
    memset(rom, 0x12, sizeof rom);
    rom[0] = 0x20, rom[1] = 0xFE;                     /* $8000: BRA $8000 */
    rom[0x7FFE] = 0x80, rom[0x7FFF] = 0x00;
    coco3_config_t cfg;
    coco3_config_default(&cfg);
    cfg.ram_k = 512;
    coco3_init(&m, &cfg, ram);
    coco3_load_rom(&m, rom, sizeof rom);
    coco3_power_on(&m);
    coco3_set_frame(&m, &f);
    (void)coco3_run_field(&m);
    for (unsigned i = 0; i < 0x9000u; i++)
        ram[0x60000u + i] = wide ? (uint8_t)(i * 37u + (i >> 5)) : (i / 40u) & 16u ? 0x55u : 0x33u;
    bus_write(&m, 0xFF90, 0x00);
    bus_write(&m, 0xFF98, 0x80);
    bus_write(&m, 0xFF99, wide ? 0x7D : 0x0C);
    bus_write(&m, 0xFF9A, 0x09);
    bus_write(&m, 0xFF9D, 0xC0);
    bus_write(&m, 0xFF9E, 0x00);
    static const uint8_t pal[2][4] = { { 0x00, 0x3F, 0x12, 0x24 }, { 0x00, 0x24, 0x12, 0x3F } };
    for (unsigned i = 0; i < 4; i++) bus_write(&m, (uint16_t)(0xFFB0u + i), pal[wide][i]);
    for (unsigned i = 0; i < 3; i++) (void)coco3_run_field(&m);
    (void)panel_plan(&p, &f, dirty);
}

static int load(const char *name, const char *keep) {
    char path[64];
    snprintf(path, sizeof path, SHOTIO_DIR "/%s", name);
    size_t n = 0;
    uint8_t *b = card_sim_read(path, &n);
    CHECK(b != NULL, "%s is not there", path);
    if (!b) return 0;
    const char *why = decode(b, n, &s_img);
    CHECK(!why, "%s: %s", path, why);
    if (s_write && keep) {
        char to[512];
        snprintf(to, sizeof to, "%s/%s.bmp", s_write, keep);
        FILE *o = fopen(to, "wb");
        CHECK(o && fwrite(b, 1, n, o) == n && fclose(o) == 0, "could not write %s", to);
    }
    free(b);
    return 0;
}

static bool there(const char *path) {
    size_t n;
    uint8_t *b = card_sim_read(path, &n);
    free(b);
    return b != NULL;
}

int main(int argc, char **argv) {
    if (argc == 3 && !strcmp(argv[1], "--write")) s_write = argv[2];
    CHECK(card_sim_new(), "no temporary folder");
    panel_init(&p);

    /* ---- names --------------------------------------------------------- */
    CHECK(shot_index("SHOT0001.BMP") == 1 && shot_index("shot0042.bmp") == 42, "either case");
    CHECK(shot_index("SHOT9999.BMP") == SHOT_LAST, "the last");
    CHECK(!shot_index("SHOT001.BMP") && !shot_index("SHOT00A1.BMP") && !shot_index("SHOT0001.NEW") &&
              !shot_index("SHOT0001.BMP.X") && !shot_index("SNAP0001.BMP"), "another name was taken");

    /* ---- an RGB monitor: every tick, each line twice --------------------- */
    /* By sub-pixel, which must not reach the file. */
    panel_set_view(&p, PANEL_SUB_RGB);
    scene(true);
    const char *said = take(poll);
    CHECK(!strcmp(said, " Saved /coco/shots/SHOT0001.BMP"), "said \"%s\"", said);
    CHECK(polls > 100, "the keyboard was polled %u times", polls);
    if (load("SHOT0001.BMP", "rgb640")) return 1;
    unsigned bad = 0, active = 0, split = 0, top = 480, foot = 0;
    for (unsigned y = 0; y < 480; y++) {
        static uint8_t t[COCO3_VIDEO_WIDTH];
        int at = p.top + 40 + (int)(y / 2u);
        memset(t, 0, sizeof t);
        if (at >= 0 && at < (int)f.lines && f.line[at].kind != VIDEO_NONE) {
            video_render(&f.line[at], video_changes(&f, &f.line[at]), t);
            if (f.line[at].kind == VIDEO_ACTIVE) {
                active++;
                if (y < top) top = y;
                foot = y;
            }
        }
        for (unsigned x = 0; x < 640; x++) {
            uint8_t want[3];
            video_rgb(t[x], &want[0], &want[1], &want[2]);
            bad += memcmp(want, s_img.px[y][x], 3) != 0;
            split += (x & 1u) && memcmp(s_img.px[y][x], s_img.px[y][x - 1u], 3) != 0;
        }
    }
    CHECK(bad == 0, "%u pixels are not the GIME's", bad);
    CHECK(active == 450 && split > 10000, "%u active rows, %u ticks apart", active, split);
    CHECK(top + foot >= 477 && top + foot <= 481, "rows %u to %u are not in the middle", top, foot);

    /* ---- a composite one: as the panel has it at 320 --------------------- */
    unsigned most = 0;
    for (unsigned how = COMPOSITE_OFF; how < COMPOSITE_HOWS; how++)
        for (unsigned v = 0; v < 6; v++) {
            bool red = v & 1u;
            static const uint8_t bits[3] = { 0, COMPOSITE_BPI, COMPOSITE_MOCH };
            panel_set_video(&p, true, how, red);
            scene(false);
            for (unsigned i = 0; i < f.lines; i++) f.line[i].vmode |= bits[v / 2u];
            CHECK(take(poll)[1] == 'S', "composite %u, %u: not saved", how, v);
            char name[16], keep[32];
            snprintf(name, sizeof name, "SHOT%04u.BMP", 2u + how * 6u + v);
            snprintf(keep, sizeof keep, "composite-%u-%u", how, v);
            if (load(name, keep)) return 1;
            bad = 0;
            for (unsigned y = 0; y < 480; y++) {
                static uint16_t row[COCO3_PANEL_W];
                panel_row(&p, &f, 40u + y / 2u, row);
                for (unsigned x = 0; x < 640; x++) {
                    const uint8_t *g = s_img.px[y][x];
                    bad += row[x / 2u] != ((g[0] >> 3) << 11 | (g[1] >> 2) << 5 | g[2] >> 3);
                }
            }
            CHECK(bad == 0, "composite %u, %u: %u pixels are not the panel's", how, v, bad);
        }

    /* The table has room for every artefact there is: all runs of black
     * and white, in both phases, with one header. */
    static uint8_t head[SHOT_HEAD], out[SHOT_W];
    shot_t s;
    panel_set_video(&p, true, COMPOSITE_FULL, false);
    shot_begin(&s, head, &p);
    for (unsigned how = COMPOSITE_SIMPLE; how < COMPOSITE_HOWS; how++)
        for (unsigned red = 0; red < 2; red++) {
            panel_set_video(&p, true, how, red);
            for (unsigned i = 0; i < f.lines; i++) {
                f.line[i].vmode &= (uint8_t)~(COMPOSITE_BPI | COMPOSITE_MOCH);
                for (unsigned k = 0; k < f.line[i].nbytes; k++)
                    f.line[i].data[k] = (uint8_t)((i * 40u + k) * 151u >> 3);
            }
            for (unsigned y = 0; y < SHOT_LINES; y++) shot_line(&s, &p, &f, y, scratch, out);
        }
    most = s.colours - 192u;
    CHECK(most >= 16 && most < 48, "%u artefact colours", most);

    /* ---- the card -------------------------------------------------------- */
    panel_set_video(&p, false, COMPOSITE_OFF, false);
    scene(true);
    /* The number after the highest, whatever is missing before it. */
    CHECK(card_sim_new() && card_sim_mkdir(SHOTIO_DIR), "a new card");
    CHECK(card_sim_write(SHOTIO_DIR "/shot0007.bmp", "x", 1), "7");
    CHECK(card_sim_write(SHOTIO_DIR "/SHOT0008.NEW", "x", 1), "8, cut short");
    CHECK(!strcmp(take(poll), " Saved /coco/shots/SHOT0008.BMP"), "not 8");
    CHECK(!there(SHOTIO_DIR "/SHOT0008.NEW"), "8's .NEW is still there");
    if (load("SHOT0008.BMP", NULL)) return 1;
    size_t n;
    uint8_t *b = card_sim_read(SHOTIO_DIR "/shot0007.bmp", &n);
    CHECK(b && n == 1, "7 was written over");
    free(b);
    /* Failures say so, and leave no picture. */
    said = take(poll_fail);
    CHECK(strstr(said, "card error") && !there(SHOTIO_DIR "/SHOT0009.BMP"), "a failure: \"%s\"", said);
    said = take(poll_full);
    CHECK(strstr(said, "full") && !there(SHOTIO_DIR "/SHOT0009.BMP") &&
              !there(SHOTIO_DIR "/SHOT0009.NEW"), "a full card: \"%s\"", said);
    g_card.full = false;
    CHECK(!strcmp(take(poll), " Saved /coco/shots/SHOT0009.BMP"), "9 after the failures");
    if (load("SHOT0009.BMP", NULL)) return 1;
    CHECK(card_sim_write(SHOTIO_DIR "/SHOT9999.BMP", "x", 1), "9999");
    said = take(poll);
    CHECK(strstr(said, "the last"), "past 9999: \"%s\"", said);
    g_card.out = true;
    said = take(poll);
    CHECK(strstr(said, "no card"), "no card: \"%s\"", said);

    TEST_DONE();
}
