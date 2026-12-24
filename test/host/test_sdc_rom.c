/* test_sdc_rom.c — SDC-DOS on the CoCo SDC (design.md §6 M16), with the
 * owner's ROMs and the port's own files on a card of the test's: its
 * banner, the card's listing, a disk mounted from BASIC and one from
 * STARTUP.CFG, a BASIC program saved and read back, Disk BASIC from the
 * Flash's bank 1's bytes; and Dead Air's demo, which streams from the
 * card, where reference/DEADAIR-DEMO is.
 *
 * With a path as its argument it leaves the demo's picture there, a PPM,
 * after argv[2] seconds of it (20).
 *
 * And by hand, with files of the host's as the card:
 *   test_sdc_rom -card <picture> <seconds> <text typed, \n for Enter, \w to wait> <file>...
 * RAM and the CPU by COCO3_RAM (512) and COCO3_CPU=6309.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "guest3.h"

static guest3_t g;
#define s_m g.m
#include "sdc_host.h"

#include "panel.h"
#include "sdf.h"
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

/* SDC-DOS's file, by a name longer than a setting's path may be: a ROM is
 * found by its SHA-1 whatever it is called, and must then be read. */
#define FIFTY    "SDC-DOS under a name as long as a card will allow -"
#define SDC_FILE FIFTY FIFTY FIFTY FIFTY ".ROM"

static const char *power_on(bool mpi) {
    static roms_report_t r;
    memset(&r, 0, sizeof r);
    r.img_found[CART_IMG_SDC] = r.img_found[CART_IMG_DISK] = true;
    strcpy(r.img_name[CART_IMG_SDC], SDC_FILE);
    strcpy(r.img_name[CART_IMG_DISK], "DISK11.ROM");
    const char *ram = getenv("COCO3_RAM"), *cpu = getenv("COCO3_CPU");
    guest3_build(&g, ram ? (unsigned)atoi(ram) : 512u,
                 cpu && !strcmp(cpu, "6309") ? COCO3_CPU_6309 : COCO3_CPU_6809, s_rom);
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
    /* An SDF, made and formatted: by the WD1793, as SDC-DOS asks which
     * drives have one. */
    guest3_type(&g, "CLS\rDRIVE 1,\"GAMES/MADE.SDF\",NEW++\rDSKINI1\r");
    for (int i = 0; i < 60 && row_with("GRANULES") < 0; i++) guest3_fields(&g, 60);
    SEES("formatted", "68 GRANULES AVAILABLE");
    guest3_type(&g, "CLS\rCOPY\"ANSWER/BAS:0\"TO\"ANSWER/BAS:1\"\r");
    guest3_fields(&g, 600);
    guest3_type(&g, "RUN\"ANSWER/BAS:1\"\r");
    SEES("run from it", "42");
    guest3_type(&g, "DRIVE 1,UNLOAD\r");
    guest3_fields(&g, 120);
    size_t sn;
    uint8_t *sf = card_sim_read("/coco/sdc/GAMES/MADE.SDF", &sn);
    CHECK(sf && sn == sdf_size(40, 2) && sf[SDF_HEAD] == 18 && sf[SDF_HEAD + 68 * SDF_TRACK] == 18 &&
          sf[SDF_HEAD + 70 * SDF_TRACK] == 0, "35 tracks of its first side, on the card");
    free(sf);
    guest3_type(&g, "CLS\rDRIVE 1,\"GAMES/NEWONE\",NEW\rCOPY\"ANSWER/BAS:0\"TO\"ANSWER/BAS:1\"\r");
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

static int by_hand(const char *picture, int seconds, const char *typed, char **file, int n) {
    CHECK(card_sim_mkdir("/coco/sdc"), "its folder");
    for (int i = 0; i < n; i++) {
        char to[300];
        const char *b = strrchr(file[i], '/');
        snprintf(to, sizeof to, "/coco/sdc/%s", b ? b + 1 : file[i]);
        CHECK(card_sim_copy(file[i], to), "%s", file[i]);
    }
    CHECK(!power_on(false) && guest3_boot(&g, 600), "no OK");
    char text[512];
    size_t k = 0;
    for (const char *t = typed; *t && k + 1 < sizeof text; t++) {
        if (t[0] == '\\' && t[1] == 'w') {   /* ten seconds, for what was typed */
            text[k] = 0;
            guest3_type(&g, text);
            guest3_fields(&g, 600);
            k = 0, t++;
        } else if (t[0] == '\\' && t[1] == 'n') {
            text[k++] = '\r', t++;
        } else {
            text[k++] = *t;
        }
    }
    text[k] = 0;
    guest3_type(&g, text);
    guest3_fields(&g, 60 * seconds);
    screen();
    fprintf(stderr, "PC %04X, %u commands, %u failed\n", g.m.cpu.pc, (unsigned)sdcio_commands(),
            (unsigned)sdcio_failures());
    return shot(picture);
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
        !card_sim_write("/coco/roms/" SDC_FILE, sdc, 16384) ||
        !card_sim_write("/coco/roms/DISK11.ROM", disk, COCO3_DISK_ROM_SIZE))
        return 1;
    if (argc > 5 && !strcmp(argv[1], "-card"))
        return by_hand(argv[2], atoi(argv[3]), argv[4], argv + 5, argc - 5);
    if (argc < 2 && test_dos(disk)) return 1;
    if (test_demo(argc > 1 ? argv[1] : NULL, argc > 2 ? atoi(argv[2]) : 20)) return 1;
    TEST_DONE();
}
