/* test_sdc_rom.c — SDC-DOS on the CoCo SDC (design.md §6 M16), with the
 * owner's ROMs and the port's own files on a card of the test's: its
 * banner, the card's listing, a disk mounted from BASIC and one from
 * STARTUP.CFG, a BASIC program saved and read back, Disk BASIC from the
 * Flash's bank 1's bytes; and Dead Air's demo, which streams from the
 * card, where reference/DEADAIR-DEMO is.
 *
 * With a path as its argument it leaves the demo's picture there, a PPM,
 * after argv[2] seconds of it (20).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "guest3.h"

static guest3_t g;
#define s_m g.m
#include "sdc_host.h"

#include "panel.h"
#include "test_util.h"

static const uint8_t *s_rom;

/* Core 1, three turns a field, as its loop makes while it presents. */
static void turn(guest3_t *u) {
    (void)u;
    for (int i = 0; i < 3; i++) {
        g_card.us += 4000;
        core1_turn();
    }
}

static const char *power_on(bool mpi) {
    static roms_report_t r;
    memset(&r, 0, sizeof r);
    r.img_found[CART_IMG_SDC] = r.img_found[CART_IMG_DISK] = true;
    strcpy(r.img_name[CART_IMG_SDC], "SDCDOS.ROM");
    strcpy(r.img_name[CART_IMG_DISK], "DISK11.ROM");
    guest3_build(&g, 512, COCO3_CPU_6809, s_rom);
    g.after_field = turn;
    settings_default(&g_ui.set);
    if (mpi) {
        strcpy(g_ui.set.cart, "mpi");
        strcpy(g_ui.set.slot[3], "sdc");
    } else {
        strcpy(g_ui.set.cart, "sdc");
    }
    (void)storage_mount();
    const char *why = carts_from_card(&g_boot.port, &g_ui.set, &r);
    storage_unmount();
    coco3_config_t cfg = g.m.cfg;
    port_power_on(g.ram, &cfg);
    return why;
}

static int row_with(const char *s) {
    for (int r = 0; r < 16; r++)
        if (strstr(guest3_row(&g.m, r), s)) return r;
    return -1;
}

static void screen(void) {
    for (int r = 0; r < 16; r++) fprintf(stderr, "    |%s|\n", guest3_row(&g.m, r));
}

#define SEES(what, text) do { \
        bool there = false; \
        for (int i_ = 0; i_ < 600 && !there; i_ += 10) { \
            guest3_fields(&g, 10); \
            there = row_with(text) >= 0; \
        } \
        if (!there) screen(); \
        CHECK(there, "%s: no \"%s\"", what, text); \
    } while (0)

static int test_dos(const uint8_t *disk) {
    static uint8_t blank[630u * 256u];
    memset(blank, 0xFF, sizeof blank);
    CHECK(card_sim_mkdir("/coco/sdc/GAMES"), "folders");
    CHECK(card_sim_write("/coco/sdc/BLANK.DSK", blank, sizeof blank), "BLANK");
    CHECK(card_sim_write("/coco/sdc/GAMES/OTHER.DSK", blank, sizeof blank), "OTHER");
    for (int mpi = 0; mpi < 2; mpi++) {
        const char *why = power_on(mpi);
        CHECK(!why, "the port: %s", why ? why : "");
        CHECK(g_boot.port.sdc_bank1 && !memcmp(g.m.cart + g_boot.port.sdc_bank1_at, disk, COCO3_DISK_ROM_SIZE),
              "Disk BASIC is not in bank 1");
        CHECK(guest3_boot(&g, 600), "no OK");
        if (!mpi) screen();
        CHECK(row_with("SDC") >= 0, "SDC-DOS's banner");
        guest3_type(&g, "CLS\rDIR -\r");
        SEES("the card", "BLANK");
        CHECK(row_with("GAMES") >= 0 && row_with("ERROR") < 0, "the card's folder");
    }
    guest3_type(&g, "CLS\rDRIVE 0,\"BLANK\"\r10 PRINT 6*7\rSAVE\"ANSWER\"\rNEW\rDIR\r");
    SEES("its directory", "ANSWER   BAS");
    guest3_type(&g, "CLS\rRUN\"ANSWER\"\r");
    SEES("the program", "42");
    guest3_type(&g, "CLS\rDRIVE 1,\"GAMES/NEWONE\",NEW\rCOPY\"ANSWER/BAS\"TO\"ANSWER/BAS:1\"\r");
    guest3_fields(&g, 300);
    guest3_type(&g, "DIR1\r");
    SEES("a new disk", "ANSWER   BAS");
    CHECK(row_with("ERROR") < 0, "an error");
    /* On the card, once the drives have been quiet. */
    guest3_fields(&g, 120);
    size_t n;
    uint8_t *f = card_sim_read("/coco/sdc/BLANK.DSK", &n);
    CHECK(f && n == sizeof blank && !memcmp(f + (17u * 18u + 2u) * 256u, "ANSWER  BAS", 11), "not on the card");
    free(f);
    return 0;
}

static int shot(const char *path) {
    static video_frame_t frame;
    static panel_t panel;
    static bool dirty[COCO3_PANEL_H];
    static uint16_t row[COCO3_PANEL_W];
    memset(&frame, 0, sizeof frame);
    coco3_set_frame(&g.m, &frame);
    guest3_fields(&g, 1);
    memset(&frame, 0, sizeof frame);
    coco3_set_frame(&g.m, &frame);
    guest3_fields(&g, 1);
    coco3_set_frame(&g.m, NULL);
    panel_init(&panel);
    (void)panel_plan(&panel, &frame, dirty);
    FILE *f = fopen(path, "wb");
    CHECK(f, "%s", path);
    if (!f) return 1;
    fprintf(f, "P6\n%u %u\n255\n", (unsigned)COCO3_PANEL_W, (unsigned)COCO3_PANEL_H);
    for (unsigned y = 0; y < COCO3_PANEL_H; y++) {
        panel_row(&panel, &frame, y, row);
        for (unsigned x = 0; x < COCO3_PANEL_W; x++) {
            uint16_t p = row[x];
            fputc((p >> 11) << 3, f);
            fputc((p >> 5 & 63) << 2, f);
            fputc((p & 31) << 3, f);
        }
    }
    fclose(f);
    return 0;
}

/* The demo as its folder is given out: STARTUP.CFG mounts its disk,
 * SDC-DOS runs AUTOEXEC.BAS, and its program mounts and streams the
 * data's file. */
static int test_demo(const char *picture, int seconds) {
    const char *dir = PICO_COCO3_SOURCE_DIR "/reference/DEADAIR-DEMO/";
    static const char *const files[] = { "STARTUP.CFG", "DEADAIR.DSK", "DEADAIR.DAT" };
    CHECK(card_sim_mkdir("/coco/sdc/DEADAIR"), "its folder");
    for (unsigned i = 0; i < 3; i++) {
        char from[512], to[64];
        snprintf(from, sizeof from, "%s%s", dir, files[i]);
        snprintf(to, sizeof to, "/coco/sdc/DEADAIR/%s", files[i]);
        if (!card_sim_copy(from, to)) {
            printf("no %s: the demo is not run\n", from);
            return 0;
        }
    }
    CHECK(!power_on(false), "the port");
    strcpy(g_ui.set.sdc_dir, "/coco/sdc/DEADAIR");
    uint32_t was = sdcio_blocks(), failed = sdcio_failures();
    guest3_fields(&g, 60 * seconds);
    printf("Dead Air: %u s, %u blocks streamed, %u commands failed\n", (unsigned)seconds,
           (unsigned)(sdcio_blocks() - was), (unsigned)(sdcio_failures() - failed));
    CHECK(sdcio_blocks() - was > 100u, "it does not stream: %u blocks", (unsigned)(sdcio_blocks() - was));
    if (picture) return shot(picture);
    return 0;
}

int main(int argc, char **argv) {
    (void)s_resp, (void)sdc_do, (void)sdc_say;
    const char *dir;
    s_rom = guest3_find_rom(&dir);
    const uint8_t *sdc = guest3_find_image(CART_IMG_SDC), *disk = guest3_find_disk_rom();
    if (!s_rom || !sdc || !disk) {
        printf("skip: Super Extended BASIC, Disk BASIC 1.1 and SDC-DOS are not all in %s\n", dir);
        return TEST_SKIP_CODE;
    }
    if (!dskio_init(true, SIM_PSRAM) || !card_sim_new() || !card_sim_mkdir("/coco/roms") ||
        !card_sim_write("/coco/roms/SDCDOS.ROM", sdc, 16384) ||
        !card_sim_write("/coco/roms/DISK11.ROM", disk, COCO3_DISK_ROM_SIZE))
        return 1;
    if (argc < 2 && test_dos(disk)) return 1;
    if (test_demo(argc > 1 ? argv[1] : NULL, argc > 2 ? atoi(argv[2]) : 20)) return 1;
    TEST_DONE();
}
