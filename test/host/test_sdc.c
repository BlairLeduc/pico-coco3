/* test_sdc.c — the CoCo SDC (design.md §6 M16): its registers through
 * the bus (sdc.h), and its commands carried out by the port's own files
 * on a card of the test's (card_sim.h). No ROM from the card. What each
 * should say is the User Guide's chapter 7.
 *
 * Planted one at a time, each failed this test (2026-12-23):
 *   - sdc.c: a bank changed without the map; $FF43 without the data
 *     register's bits; a command taken while BUSY; the responses gone with
 *     command mode; a stream not stopped, and one with no end; an older
 *     request's answers taken; the 8-bit option not looked at; the WD1793
 *     not told of a disk ejected
 *   - sdcname.c: `..` at the root let by
 *   - dskimg.c: one side's count, or the header, not looked at; a sector
 *     written and not marked
 *   - sdcio.c: a file in both drives; a locked disk written; a sector
 *     written and the WD1793 left its old track; the volume mounted by
 *     another unseen; no second try after a failure; a listing begun
 *     again; the last block not filled out; the next of a set the lowest;
 *     a raw file not synced; the settings' disks not put back
 *   - cart.c: the bank kept through RESET; snapshot.c: a state saved
 * and of M17's, the same day:
 *   - sdc.c: a parameter that does not read back; a deleted sector not
 *     said to be while its bytes are taken; rsdos.c: the density not told
 *   - dskio.c: a hard disk not known for one; an SDF's own protection; its
 *     table not given to the WD1793; dskimg.c: a write by number unmarked
 *   - sdcio.c: a hard disk's near sectors from the card, or its far ones
 *     not, or it grown, not put in the WD1793's drive, or not put back; a
 *     stream begun without what is held; its count of sectors; `e`'s mask;
 *     an SDF's attribute, twice; one left out of a set, or cut short and
 *     taken; a sector with a bad CRC withheld; a raw file with a map
 * One made no difference: the file closed before a hard disk's stream.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sdc_host.h"
#include "sdcname.h"
#include "snapshot.h"
#include "test_util.h"

static uint8_t s_ram[COCO3_RAM_MAX];
static coco3_config_t s_cfg;

/* A machine with the cartridge alone, or in slot 3 of a Multi-Pak, its
 * switch at 1, and the card as it stands. No ROM: carts_load is
 * test_sdc_rom's. */
static void fit(bool mpi) {
    memset(&g_boot, 0, sizeof g_boot);
    g_boot.port.mpi = mpi;
    strcpy(g_boot.port.slot[mpi ? 2 : 0].name, CARTS_SDC);
    /* Stand-ins for its ROMs, as carts_load would leave them. */
    memset(s_m.cart, 0xD0, 0x4000);
    memset(s_m.cart + 0x4000, 0xD1, 0x2000);
    g_boot.port.slot[mpi ? 2 : 0].len = 0x4000;
    g_boot.port.sdc_bank1 = true;
    g_boot.port.sdc_bank1_at = 0x4000;
    port_power_on(s_ram, &s_cfg);
    bus_write(&s_m, 0xFF90, 0x04);   /* MC2: SCS at $FF40, as BASIC sets it */
    if (mpi) bus_write(&s_m, 0xFF7F, 0x22);
}

/* Sector n of a disk of the test's: its number in each word. */
static void fill(uint8_t *p, uint32_t sectors, uint8_t mark) {
    for (uint32_t i = 0; i < sectors * 256u; i++)
        p[i] = (uint8_t)(i & 1u ? i >> 8 : (i >> 16) ^ mark);
}

static int new_card(void) {
    static uint8_t img[1440u * 256u];
    CHECK(card_sim_new(), "no temporary folder");
    CHECK(card_sim_mkdir("/coco/sdc/GAMES/SET"), "folders");
    CHECK(card_sim_mkdir("/coco/sdc/EMPTY"), "folders");
    fill(img, 1440, 0);
    CHECK(card_sim_write("/coco/sdc/ONE.DSK", img, 630u * 256u), "ONE");
    fill(img, 1440, 0x40);
    img[256u * 1440u - 1u] = 0;
    /* Two sides of 40 tracks, a two-byte header. */
    static uint8_t two[2u + sizeof img];
    two[0] = 18, two[1] = 2;
    memcpy(two + 2, img, sizeof img);
    CHECK(card_sim_write("/coco/sdc/GAMES/TWO.JVC", two, sizeof two), "TWO");
    for (int i = 1; i <= 3; i++) {
        char p[64];
        snprintf(p, sizeof p, "/coco/sdc/GAMES/SET/PART%d.DSK", i == 3 ? 7 : i);
        img[0] = (uint8_t)i;
        CHECK(card_sim_write(p, img, 630u * 256u), "%s", p);
    }
    /* 5 KB and a half: 10 blocks and a part. */
    CHECK(card_sim_write("/coco/sdc/MUSIC.DAT", img, 5300), "MUSIC");
    /* Outside the folder. */
    CHECK(card_sim_write("/coco/SECRET.DSK", img, 630u * 256u), "SECRET");
    return 0;
}

/* ---- the names --------------------------------------------------------------- */

static int test_names(void) {
    static const struct { const char *cwd, *in, *out; } t[] = {
        { "", "A.DSK", "A.DSK" },       { "G", "A.DSK", "G/A.DSK" },
        { "G", "/A.DSK", "A.DSK" },     { "G/H", "../A", "G/A" },
        { "G/H", "../../A", "A" },      { "G", "..", "" },
        { "G", "./A/", "G/A" },         { "", "/", "" },
        { "", "..", NULL },             { "G", "../../A", NULL },
        { "", "/../coco3.ini", NULL },  { "", "A/../../B", NULL },
        { "", "A\\..\\B", NULL },       { "", "0:/A", NULL },
        { "", "A//B", "A/B" },          { "", "A/*.DSK", "A/*.DSK" },
        /* As a listing's record has them, which SDCX 1.35 sends back. */
        { "", "WITCHSDCDSK", "WITCHSDC.DSK" }, { "G", "ONE     DSK", "G/ONE.DSK" },
        { "", "GAMES      /ONE     C  ", "GAMES/ONE.C" }, { "", "GAMES.   ", "GAMES" },
        { "", "/ONE     DSK", "ONE.DSK" }, { "", "ONE.C  ", "ONE.C" },
        { "G/H", "..         ", "G" },  { "", "..         ", NULL },
        { "G", ".          /A", "G/A" }, { "", "ONE  DSK", "ONE  DSK" },
        { "", "MY GAME DSK", "MY GAME DSK" }, { "", "ELEVEN*****", "ELEVEN*****" },
    };
    char out[32];
    for (unsigned i = 0; i < sizeof t / sizeof t[0]; i++) {
        bool ok = sdc_path(t[i].cwd, t[i].in, out, sizeof out);
        CHECK(ok == (t[i].out != NULL), "%s from %s: %d", t[i].in, t[i].cwd, ok);
        if (ok && t[i].out) CHECK(!strcmp(out, t[i].out), "%s from %s: %s", t[i].in, t[i].cwd, out);
    }
    CHECK(!sdc_path("", "0123456789012345678901234567890123", out, sizeof out), "too long");
    CHECK(sdc_path("", "0123456789012345678901234567890", out, sizeof out), "31 fit");

    static const struct { const char *pat, *name; bool m; } w[] = {
        { "*.*", "A.B", true },     { "*", "A.B", true },       { "", "A.B", true },
        { "CH*", "CHESS.DSK", true }, { "CH*", "CAVE.DSK", false }, { "*.DSK", "A.DAT", false },
        { "*.dsk", "a.DSK", true }, { "A?C", "ABC.X", true },   { "A?C", "ABBC.X", false },
        { "A", "A.DSK", true },     { "A", "AB.DSK", false },   { "A.", "A.DSK", false },
        { "*.", "A", true },
    };
    for (unsigned i = 0; i < sizeof w / sizeof w[0]; i++) {
        uint8_t p[11], n[11];
        CHECK(sdc_pattern(w[i].pat, p) && sdc_name83(w[i].name, n), "%s, %s", w[i].pat, w[i].name);
        CHECK(sdc_match(p, n) == w[i].m, "%s against %s", w[i].pat, w[i].name);
    }
    uint8_t n[11];
    CHECK(!sdc_name83("TOOLONGNAME.A", n) && !sdc_name83("A.LONG", n) && !sdc_name83("A.B.C", n) &&
          !sdc_name83(".A", n) && !sdc_name83("A*", n), "not 8.3");

    char cfg[] = "; a remark\r\n 0 = ONE.DSK \r\n1=\n2=NO\nd=GAMES\n1=TWO";
    char *at = cfg, *v;
    CHECK(sdc_startup(&at, &v) == '0' && !strcmp(v, "ONE.DSK"), "0: %s", v);
    CHECK(sdc_startup(&at, &v) == '1' && !strcmp(v, ""), "1: %s", v);
    CHECK(sdc_startup(&at, &v) == 'D' && !strcmp(v, "GAMES"), "D: %s", v);
    CHECK(sdc_startup(&at, &v) == '1' && !strcmp(v, "TWO"), "1: %s", v);
    CHECK(sdc_startup(&at, &v) == 0, "the end");
    return 0;
}

/* ---- the registers -------------------------------------------------------------- */

static int test_registers(void) {
    if (new_card()) return 1;
    fit(false);
    /* Found as software finds it: bits 6 and 5 of the data register come
     * back in the control register. */
    bus_write(&s_m, 0xFF42, 0x64);
    CHECK((bus_read(&s_m, 0xFF43) & 0x60) == 0x60 && bus_read(&s_m, 0xFF42) == 0x64, "$FF43 %02X",
          bus_read(&s_m, 0xFF43));
    bus_write(&s_m, 0xFF42, 0x04);
    CHECK((bus_read(&s_m, 0xFF43) & 0x60) == 0, "$FF43 %02X", bus_read(&s_m, 0xFF43));

    /* The banks on CTS, and RESET. */
    CHECK(bus_read(&s_m, 0xC000) == 0xD0, "bank 0: %02X", bus_read(&s_m, 0xC000));
    bus_write(&s_m, 0xFF43, 1);
    CHECK(bus_read(&s_m, 0xFF43) == 1 && bus_read(&s_m, 0xC000) == 0xD1 && bus_read(&s_m, 0xDFFF) == 0xD1 &&
          bus_read(&s_m, 0xE000) == 0xFF, "bank 1: %02X %02X", bus_read(&s_m, 0xC000), bus_read(&s_m, 0xE000));
    bus_write(&s_m, 0xFF43, 5);
    CHECK(bus_read(&s_m, 0xC000) == 0xFF, "bank 5 not erased: %02X", bus_read(&s_m, 0xC000));
    coco3_reset(&s_m);
    CHECK(bus_read(&s_m, 0xC000) == 0xD0, "RESET left bank %u", s_m.port.sdc.bank);
    bus_write(&s_m, 0xFF90, 0x04);

    /* Outside command mode the WD1793 answers, and its registers are not
     * the commands'. */
    bus_write(&s_m, 0xFF49, 0x5A);
    CHECK(bus_read(&s_m, 0xFF49) == 0x5A, "the track register: %02X", bus_read(&s_m, 0xFF49));
    CHECK(sdc_do(0xC0, 'V', 0, NULL, NULL) == 0, "the version");
    CHECK(s_resp[1] == 0x01 && s_resp[2] == 0x29, "version %02X%02X", s_resp[1], s_resp[2]);
    CHECK(bus_read(&s_m, 0xFF4B) == 0x29, "the responses gone with command mode");
    bus_write(&s_m, 0xFF4A, 7);
    CHECK(bus_read(&s_m, 0xFF49) == 0x5A && bus_read(&s_m, 0xFF4A) == 7, "the WD1793 not back: %02X %02X",
          bus_read(&s_m, 0xFF49), bus_read(&s_m, 0xFF4A));

    /* A parameter reads back, not the last answer: SDC-DOS adds in them. */
    bus_write(&s_m, 0xFF40, SDC_LATCH);
    for (unsigned i = 0; i < 3; i++) bus_write(&s_m, (uint16_t)(0xFF49 + i), (uint8_t)(0x81 + i));
    CHECK(bus_read(&s_m, 0xFF49) == 0x81 && bus_read(&s_m, 0xFF4A) == 0x82 && bus_read(&s_m, 0xFF4B) == 0x83,
          "a parameter does not read back: %02X", bus_read(&s_m, 0xFF4B));

    CHECK(sdc_do(0xC0, 'z', 0, NULL, NULL) & SDC_FAILED, "no such query");
    CHECK(sdc_do(0x70, 0, 0, NULL, NULL) & SDC_FAILED, "no such command");
    CHECK(sdc_do(0xD0, 0, 0, NULL, NULL) == 0, "an abort with nothing to stop");

    /* No state with one fitted. */
    CHECK(snapshot_save(&s_m, NULL, NULL, NULL) == SNAP_SDC, "a state was saved");
    return 0;
}

/* BUSY until core 1 has been, and a second command then is not taken. */
static int test_busy(void) {
    if (new_card()) return 1;
    fit(false);
    bus_write(&s_m, 0xFF40, SDC_LATCH);
    CHECK(bus_read(&s_m, 0xFF48) == SDC_BUSY, "its power-on: %02X", bus_read(&s_m, 0xFF48));
    core1_turn();
    CHECK(bus_read(&s_m, 0xFF48) == 0, "after it: %02X", bus_read(&s_m, 0xFF48));
    bus_write(&s_m, 0xFF49, 'V');
    bus_write(&s_m, 0xFF48, 0xC0);
    CHECK(bus_read(&s_m, 0xFF48) == SDC_BUSY, "posted: %02X", bus_read(&s_m, 0xFF48));
    bus_write(&s_m, 0xFF49, 'z');
    bus_write(&s_m, 0xFF48, 0xC0);
    core1_turn();
    CHECK(bus_read(&s_m, 0xFF48) == 0 && bus_read(&s_m, 0xFF4B) == 0x29, "the first is not the one answered");
    /* RESET with a sector on its way to the card: it gets there. */
    uint8_t b[256];
    memset(b, 0xA5, sizeof b);
    CHECK(sdc_say(0xE0, 0, 0, "M:ONE.DSK") == 0, "mount");
    bus_write(&s_m, 0xFF40, SDC_LATCH);
    for (unsigned i = 0; i < 3; i++) bus_write(&s_m, (uint16_t)(0xFF49 + i), i == 2 ? 9 : 0);
    bus_write(&s_m, 0xFF48, 0xA0);
    CHECK(bus_read(&s_m, 0xFF48) == (SDC_BUSY | SDC_READY), "ready for the sector");
    for (unsigned i = 0; i < 256; i++) bus_write(&s_m, i & 1 ? 0xFF4B : 0xFF4A, b[i]);
    coco3_reset(&s_m);
    bus_write(&s_m, 0xFF90, 0x04);
    uint8_t got[256];
    CHECK(sdc_do(0x80, 0, 9, NULL, got) == 0 && !memcmp(got, b, 256), "the sector was lost to RESET");
    return 0;
}

/* ---- the disks -------------------------------------------------------------------- */

static bool sector_is(const uint8_t *b, uint32_t n, uint8_t mark) {
    return b[1] == (uint8_t)n && b[2] == (uint8_t)((n >> 8) ^ mark) && b[255] == (uint8_t)n;
}

/* The WD1793's read of a sector, by the bus and with HALT unused. */
static bool fdc_read_in(uint8_t latch, unsigned drive, unsigned track, unsigned sector, uint8_t out[256]) {
    bus_write(&s_m, 0xFF40, (uint8_t)(latch | (1u << drive)));
    bus_write(&s_m, 0xFF4B, (uint8_t)track);
    bus_write(&s_m, 0xFF48, 0x17);
    for (int i = 0; i < 400 && (bus_read(&s_m, 0xFF48) & 1u); i++) {
        core1_turn();
        s_m.cpu.cycles += 5000;
    }
    bus_write(&s_m, 0xFF4A, (uint8_t)sector);
    bus_write(&s_m, 0xFF48, 0x80);
    unsigned n = 0;
    for (int i = 0; i < 400000 && n < 256u; i++) {
        uint8_t st = bus_read(&s_m, 0xFF48);
        if (st & 2u) out[n++] = bus_read(&s_m, 0xFF4B);
        else if (!(st & 1u)) break;
        if (coco3_disk_request(&s_m)) core1_turn();
        s_m.cpu.cycles += 20;
    }
    bus_write(&s_m, 0xFF48, 0xD0);
    bus_write(&s_m, 0xFF40, 0);
    return n == 256u;
}

static bool fdc_read(unsigned drive, unsigned track, unsigned sector, uint8_t out[256]) {
    return fdc_read_in(0x28, drive, track, sector, out);
}

static int test_disks(void) {
    if (new_card()) return 1;
    fit(true);
    uint8_t b[256], w[256];
    CHECK(sdc_do(0x80, 0, 0, NULL, b) == (SDC_FAILED | SDC_NOT_FOUND), "a sector of no disk");
    CHECK(sdc_do(0xC0, 'I', 0, NULL, b) == SDC_FAILED, "no disk's entry");
    CHECK(sdc_say(0xE0, 0, 0, "M:NONE.DSK") == (SDC_FAILED | SDC_NOT_FOUND), "no such file");
    CHECK(sdc_say(0xE0, 0, 0, "M:one") == 0, "without its extension");
    CHECK(sdc_do(0x80, 0, 517, NULL, b) == 0 && sector_is(b, 517, 0), "sector 517: %02X %02X", b[1], b[2]);
    memset(b, 0, sizeof b);
    CHECK(sdc_do(0x84, 0, 300, NULL, b) == 0 && sector_is(b, 300, 0), "a byte at a time: %02X", b[1]);
    CHECK(sdc_do(0x80, 0, 630, NULL, b) == (SDC_FAILED | SDC_NOT_FOUND), "past the end");
    CHECK(sdc_do(0x80, 1, 0, NULL, b) == (SDC_FAILED | SDC_NOT_FOUND), "sector 65536");
    CHECK(sdc_do(0xC0, 'Q', 0, NULL, NULL) == 0 && s_resp[0] == 0 && s_resp[1] == 2 && s_resp[2] == 0x76,
          "630 sectors: %02X%02X%02X", s_resp[0], s_resp[1], s_resp[2]);
    CHECK(sdc_do(0xC0, 'I', 0, NULL, b) == 0 && !memcmp(b, "ONE     DSK\0", 12) && b[28] == 0 &&
          b[29] == 0x76 && b[30] == 2 && b[31] == 0, "its entry: %.11s", (char *)b);

    /* The same disk through the WD1793, and what a command writes seen by
     * it though it held the track. */
    CHECK(fdc_read(0, 1, 3, b) && sector_is(b, 20, 0), "the WD1793's track 1 sector 3: %02X", b[1]);
    memset(w, 0x3C, sizeof w);
    CHECK(sdc_do(0xA0, 0, 20, w, NULL) == 0, "a sector written");
    CHECK(fdc_read(0, 1, 3, b) && !memcmp(b, w, 256), "the WD1793 has the old one: %02X", b[1]);

    /* In use, by either name; the first drive's own is not. */
    CHECK(sdc_say(0xE1, 0, 0, "M:/ONE.DSK") == (SDC_FAILED | SDC_IN_USE), "in both drives");
    CHECK(sdc_say(0xE0, 0, 0, "X:ONE.DSK") == (SDC_FAILED | SDC_IN_USE), "deleted while mounted");
    CHECK(sdc_say(0xE0, 0, 0, "M:/ONE.DSK") == 0, "again in its own");

    /* Ejected, what was written is on the card. */
    CHECK(coco3_disk_fdc(&s_m)->drv[0].loaded, "the WD1793 has no disk");
    memset(w, 0x3D, sizeof w);
    CHECK(sdc_do(0xA0, 0, 20, w, NULL) == 0, "written again");
    (void)storage_mount();     /* the menu has been, and left nothing mounted */
    storage_unmount();
    CHECK(sdc_say(0xE0, 0, 0, "M:") == 0 && sdc_do(0x80, 0, 0, NULL, b) != 0, "ejected");
    CHECK(!coco3_disk_fdc(&s_m)->drv[0].loaded, "the WD1793 still has it");
    size_t n;
    uint8_t *f = card_sim_read("/coco/sdc/ONE.DSK", &n);
    CHECK(f && n == 630u * 256u && !memcmp(f + 20u * 256u, w, 256), "not on the card");
    CHECK(f && sector_is(f + 19u * 256u, 19, 0) && sector_is(f + 21u * 256u, 21, 0), "its neighbours");
    free(f);

    /* Two sides, a header, and a count of one side's sectors. */
    CHECK(sdc_say(0xE1, 0, 0, "M:GAMES/TWO.JVC") == 0, "two sides");
    CHECK(sdc_do(0x81, 0, 18, NULL, b) == 0 && sector_is(b, 18, 0x40), "18 is side 1: %02X", b[1]);
    CHECK(sdc_do(0x83, 0, 18, NULL, b) == 0 && sector_is(b, 36, 0x40), "18 is track 1: %02X", b[1]);
    CHECK(sdc_do(0x83, 0, 17, NULL, b) == 0 && sector_is(b, 17, 0x40), "17 is 17: %02X", b[1]);

    /* Locked. */
    CHECK(card_sim_lock("/coco/sdc/ONE.DSK"), "chmod");
    CHECK(sdc_say(0xE0, 0, 0, "M:ONE.DSK") == 0, "a locked disk");
    CHECK(sdc_do(0xA0, 0, 20, w, NULL) == (SDC_FAILED | SDC_PROTECTED), "written though locked");
    CHECK(sdc_do(0xC0, 'I', 0, NULL, b) == 0 && b[11] == 1, "not shown locked: %02X", b[11]);
    return 0;
}

/* A set, by its folder and by its numbers. */
static int test_set(void) {
    if (new_card()) return 1;
    fit(false);
    uint8_t b[256];
    static const struct { uint8_t code, p; uint16_t x; unsigned st; uint8_t is; } t[] = {
        { 0xC0, '+', 0, 0, 2 },       { 0xC0, '+', 0, 0, 3 },       { 0xC0, '+', 0, 0, 1 },
        { 0xD0, '#', 0x0700, 0, 3 },  { 0xD0, '#', 0, 0, 1 },
        { 0xD0, '#', 0x0400, SDC_FAILED | SDC_NOT_FOUND, 1 },
    };
    CHECK(sdc_say(0xE0, 0, 0, "M:GAMES/SET") == 0, "a folder");
    CHECK(sdc_do(0x80, 0, 0, NULL, b) == 0 && b[0] == 1, "its first: %u", b[0]);
    for (unsigned i = 0; i < sizeof t / sizeof t[0]; i++) {
        unsigned st = sdc_do(t[i].code, t[i].p, t[i].x, NULL, NULL);
        CHECK(st == t[i].st, "step %u: %02X", i, st);
        CHECK(sdc_do(0x80, 0, 0, NULL, b) == 0 && b[0] == t[i].is, "step %u: disk %u", i, b[0]);
    }
    CHECK(sdc_say(0xE1, 0, 0, "M:EMPTY") == (SDC_FAILED | SDC_NOT_FOUND), "an empty folder");
    return 0;
}

/* ---- the files --------------------------------------------------------------------- */

static int test_files(void) {
    if (new_card()) return 1;
    fit(false);
    uint8_t b[256];
    CHECK(sdc_do(0xC0, '>', 0, NULL, b) == (SDC_FAILED | SDC_MISC), "a page of no listing");
    CHECK(sdc_do(0xC0, 'C', 0, NULL, b) == (SDC_FAILED | SDC_NOT_FOUND), "the root's name");
    CHECK(sdc_say(0xE0, 0, 0, "D:GAMES") == 0, "a folder");
    CHECK(sdc_do(0xC0, 'C', 0, NULL, b) == 0 && !memcmp(b, "GAMES      \x10", 12), "its name: %.11s", (char *)b);
    CHECK(sdc_say(0xE0, 0, 0, "D:NONE") == (SDC_FAILED | SDC_NOT_FOUND), "no folder");
    CHECK(sdc_say(0xE0, 0, 0, "D:TWO.JVC") == (SDC_FAILED | SDC_NOT_FOUND), "a file");

    /* The way out, every way. */
    static const char *const out[] = {
        "D:../..", "M:../../SECRET.DSK", "M:/../SECRET.DSK", "L:../../*.*", "X:../../SECRET.DSK",
        "K:../../NEW", "N:../../NEW.DSK", "m:../../SECRET.DSK",
    };
    for (unsigned i = 0; i < sizeof out / sizeof out[0]; i++)
        CHECK(sdc_say(0xE0, 0, 0, out[i]) == (SDC_FAILED | SDC_INVALID), "%s got out", out[i]);
    CHECK(sdc_say(0xE0, 0, 0, "D:..") == 0, "up");

    /* Listed: sixteen to a page, a Mac's shadows left out, a long name
     * by its short one. */
    for (int i = 0; i < 20; i++) {
        char p[64];
        snprintf(p, sizeof p, "/coco/sdc/EMPTY/F%02d.TXT", i);
        CHECK(card_sim_write(p, "abc", (size_t)(i ? 3 : 0)), "%s", p);
    }
    CHECK(card_sim_write("/coco/sdc/EMPTY/._F00.TXT", "x", 1), "a shadow");
    CHECK(card_sim_write("/coco/sdc/EMPTY/A long name.txt", "abcd", 4), "a long name");
    bool seen[20] = { false }, lng = false;
    unsigned names = 0;
    CHECK(sdc_say(0xE0, 0, 0, "L:EMPTY/*.TXT") == 0, "a listing");
    for (int page = 0; page < 2; page++) {
        CHECK(sdc_do(0xC0, '>', 0, NULL, b) == 0, "page %d", page);
        for (unsigned i = 0; i < 16; i++) {
            const uint8_t *r = b + i * 16;
            if (!r[0]) {
                CHECK(page == 1 && i == 5, "ends at %d:%u", page, i);
                break;
            }
            names++;
            if (!memcmp(r, "ALONGN~1TXT", 11)) lng = r[15] == 4;
            else if (r[0] == 'F') {
                unsigned k = (unsigned)(r[1] - '0') * 10u + (unsigned)(r[2] - '0');
                CHECK(k < 20 && !seen[k] && r[15] == (k ? 3 : 0) && !r[12], "%.11s twice, or its size", r);
                if (k < 20) seen[k] = true;
            }
        }
        /* A mount between pages, which uses the card: the listing goes
         * on from its place. */
        if (!page) CHECK(sdc_say(0xE0, 0, 0, "M:ON*") == 0, "a mount between pages");
    }
    CHECK(names == 21 && lng, "%u names", names);
    CHECK(sdc_say(0xE0, 0, 0, "L:GAMES/") == 0 && sdc_do(0xC0, '>', 0, NULL, b) == 0, "a folder's all");
    static const uint8_t dots[32] = ".          \x10\0\0\0\0..         \x10";
    CHECK(!memcmp(b, dots, 32), "`.` and `..` first");
    CHECK((!memcmp(b + 32, "SET        \x10", 12) && !memcmp(b + 48, "TWO     JVC\0", 12)) ||
          (!memcmp(b + 48, "SET        \x10", 12) && !memcmp(b + 32, "TWO     JVC\0", 12)), "not its two");
    CHECK(!b[64], "more than two");
    /* Its place found again counts them, and the root has neither. */
    CHECK(sdc_say(0xE0, 0, 0, "L:EMPTY/*.*") == 0 && sdc_do(0xC0, '>', 0, NULL, b) == 0 && !memcmp(b, dots, 32),
          "a longer one's");
    names = 16;
    CHECK(sdc_say(0xE0, 0, 0, "M:ON*") == 0 && sdc_do(0xC0, '>', 0, NULL, b) == 0 && b[0] != '.', "its second page");
    for (unsigned i = 0; i < 16u && b[i * 16u]; i++) names++;
    CHECK(names == 23, "%u names with the two", names);
    CHECK(sdc_say(0xE0, 0, 0, "L:*.*") == 0 && sdc_do(0xC0, '>', 0, NULL, b) == 0 && b[0] && b[0] != '.', "the root's");

    /* Made, renamed, deleted. */
    CHECK(sdc_say(0xE0, 0, 0, "K:NEWDIR") == 0 && sdc_say(0xE0, 0, 0, "K:NEWDIR") == (SDC_FAILED | SDC_IN_USE),
          "a folder made once");
    CHECK(sdc_say(0xE0, 0, 0, "K:NO/NEW") == (SDC_FAILED | SDC_NOT_FOUND), "in no folder");
    CHECK(sdc_say(0xE0, 0, 0, "X:EMPTY") == (SDC_FAILED | SDC_IN_USE), "a folder with files");
    CHECK(sdc_say(0xE0, 0, 0, "X:NEWDIR") == 0 && sdc_say(0xE0, 0, 0, "D:NEWDIR") != 0, "deleted");
    uint8_t rn[256] = "R:MUSIC.DAT\0GAMES/TUNE.DAT";
    CHECK(sdc_do(0xE0, 0, 0, rn, NULL) == 0, "renamed");
    size_t n;
    uint8_t *f = card_sim_read("/coco/sdc/GAMES/TUNE.DAT", &n);
    CHECK(f && n == 5300, "not under its new name");
    free(f);

    /* The same with names as the listing gives them. */
    CHECK(sdc_say(0xE0, 0, 0, "D:GAMES      ") == 0 && sdc_say(0xE0, 0, 0, "M:TWO     JVC") == 0 &&
          sdc_do(0x80, 0, 5, NULL, b) == 0 && b[1] == 5, "a padded name mounted");
    CHECK(sdc_say(0xE0, 0, 0, "M:") == 0 && sdc_say(0xE0, 0, 0, "D:/") == 0, "back");
    uint8_t rp[256] = "R:GAMES/TUNE    DAT\0GAMES/AIR.DAT", rf[256] = "R:OLDDIR     \0NEWNAME.   ";
    CHECK(sdc_do(0xE0, 0, 0, rp, NULL) == 0 && sdc_say(0xE0, 0, 0, "X:GAMES/AIR     DAT") == 0 &&
          sdc_say(0xE0, 0, 0, "X:GAMES/AIR.DAT") == (SDC_FAILED | SDC_NOT_FOUND), "renamed and deleted");
    CHECK(sdc_say(0xE0, 0, 0, "K:OLDDIR") == 0 && sdc_do(0xE0, 0, 0, rf, NULL) == 0 &&
          sdc_say(0xE0, 0, 0, "X:NEWNAME") == 0, "a folder renamed");

    /* New disks: a DSK of 630 sectors, one that is there left alone. */
    CHECK(sdc_say(0xE1, 0, 0, "N:FRESH.DSK") == 0 && sdc_do(0x81, 0, 629, NULL, b) == 0 && b[0] == 0xFF &&
          sdc_do(0x81, 0, 630, NULL, b) != 0, "a new disk");
    CHECK(sdc_say(0xE1, 0, 0, "N:GAMES/TWO.JVC") == 0 && sdc_do(0x81, 0, 5, NULL, b) == 0 && b[1] == 5,
          "an old one written over");
    CHECK(sdc_say(0xE1, 40, 0, "N:FORTY.DSK") == 0 && sdc_do(0x81, 0, 719, NULL, b) == 0 &&
          sdc_do(0x81, 0, 720, NULL, b) != 0, "40 tracks, as SDC-DOS asks");
    CHECK(sdc_say(0xE1, 35, 0x0300, "N:NEW.SDF") == SDC_FAILED &&
          sdc_say(0xE1, 0, 0x0100, "N:NEW.SDF") == SDC_FAILED &&
          !card_sim_read("/coco/sdc/NEW.SDF", &n), "three sides, or no tracks");
    return 0;
}

/* ---- SDF images (design.md §6 M17) -------------------------------------------- */

/* A track of 18 sectors from the WD1793, each filled with v. */
static bool fdc_format(unsigned drive, uint8_t v) {
    static uint8_t t[7000];
    unsigned p = 0;
    memset(t, 0x4E, sizeof t);
    p = 16;
    for (unsigned i = 1; i <= 18; i++) {
        static const uint8_t mark[] = { 0, 0, 0, 0, 0, 0, 0, 0, 0xF5, 0xF5, 0xF5 };
        memcpy(t + p, mark, sizeof mark), p += sizeof mark;
        const uint8_t id[] = { 0xFE, 0, 0, (uint8_t)i, 1, 0xF7 };
        memcpy(t + p, id, sizeof id), p += sizeof id + 22u;
        memset(t + p, 0, 4), p += 4;
        memcpy(t + p, mark, sizeof mark), p += sizeof mark;
        t[p++] = 0xFB;
        memset(t + p, v, 256), p += 256;
        t[p++] = 0xF7, p += 24;
    }
    bus_write(&s_m, 0xFF40, (uint8_t)(0x28u | (1u << drive)));
    bus_write(&s_m, 0xFF48, 0x03);
    for (int i = 0; i < 400 && (bus_read(&s_m, 0xFF48) & 1u); i++) core1_turn(), s_m.cpu.cycles += 5000;
    bus_write(&s_m, 0xFF48, 0xF4);
    unsigned n = 0;
    uint8_t st = 1;
    for (int i = 0; i < 400000 && (st & 1u); i++) {
        st = bus_read(&s_m, 0xFF48);
        if ((st & 2u) && n < sizeof t) bus_write(&s_m, 0xFF4B, t[n++]);
        if (coco3_disk_request(&s_m)) core1_turn();
        s_m.cpu.cycles += 20;
    }
    bus_write(&s_m, 0xFF40, 0);
    return n >= 6200u && !(st & 0x44u);
}

static int test_sdf(void) {
    if (new_card()) return 1;
    fit(false);
    uint8_t b[256], w[256];
    size_t n;
    CHECK(sdc_do(0xC0, 'e', 0, NULL, NULL) == 0 && s_resp[2] == 0, "a mask of none: %02X", s_resp[2]);
    CHECK(sdc_say(0xE1, 40, 0x0200, "N:GAMES/NEW.SDF") == 0, "made");
    CHECK(sdc_do(0xC0, 'e', 0, NULL, NULL) == 0 && s_resp[2] == 2, "the mask: %02X", s_resp[2]);
    CHECK(sdc_do(0xC1, 'I', 0, NULL, b) == 0 && b[11] == 4, "its attributes: %02X", b[11]);
    CHECK(sdc_say(0xE0, 0, 0, "L:GAMES/*.SDF") == 0 && sdc_do(0xC0, '>', 0, NULL, b) == 0 && b[11] == 4,
          "in a listing: %02X", b[11]);
    CHECK(sdc_do(0x81, 0, 3, NULL, b) == (SDC_FAILED | SDC_NOT_FOUND), "a sector before it is formatted");
    CHECK(fdc_format(1, 0x5E), "formatted");
    CHECK(sdc_do(0x81, 0, 3, NULL, b) == 0 && b[0] == 0x5E && b[255] == 0x5E, "sector 3: %02X", b[0]);
    CHECK(sdc_do(0x81, 0, 18, NULL, b) == (SDC_FAILED | SDC_NOT_FOUND), "the second side");
    memset(w, 0x77, sizeof w);
    CHECK(sdc_do(0xA1, 0, 3, w, NULL) == 0 && fdc_read(1, 0, 4, b) && !memcmp(b, w, 256), "seen by the WD1793");
    CHECK(sdc_say(0xE1, 0, 0, "M:") == 0 && sdc_do(0xC0, 'e', 0, NULL, NULL) == 0 && s_resp[2] == 0, "ejected");
    uint8_t *f = card_sim_read("/coco/sdc/GAMES/NEW.SDF", &n);
    CHECK(f && n == 512u + 80u * 6656u && !memcmp(f, "SDF1\x28\x02\0", 7) && f[512] == 18, "on the card");
    if (!f) return 1;

    /* A bad CRC and a deleted mark: the guide's status, and the bytes. */
    uint8_t *e = f + 512 + 8 + 8 * 5;
    f[512 + ((e[2] | e[3] << 8) & 0x3FFF) + 9] ^= 1;
    e[3] |= 0x80;
    e[8 + 3] |= 0x40;
    CHECK(card_sim_write("/coco/sdc/GAMES/ODD.SDF", f, n), "ODD");
    CHECK(sdc_say(0xE1, 0, 0, "M:GAMES/ODD.SDF") == 0, "mounted");
    memset(b, 0, sizeof b);
    CHECK(sdc_do(0x81, 0, 5, NULL, b) == SDC_BAD_DATA && b[0] == 0x5E && b[9] == 0x5F, "bad: %02X", b[9]);
    CHECK(sdc_do(0x81, 0, 6, NULL, b) == SDC_DELETED && b[0] == 0x5E, "deleted");
    /* Said while the bytes are still to be taken. */
    bus_write(&s_m, 0xFF40, SDC_LATCH);
    for (unsigned i = 0; i < 3; i++) bus_write(&s_m, (uint16_t)(0xFF49 + i), i == 2 ? 6 : 0);
    bus_write(&s_m, 0xFF48, 0x81);
    CHECK(sdc_wait(SDC_READY) == (SDC_BUSY | SDC_READY | SDC_DELETED), "deleted, before its bytes");
    bus_write(&s_m, 0xFF40, 0);
    CHECK(sdc_do(0xA1, 0, 5, w, NULL) == 0 && sdc_do(0x81, 0, 5, NULL, b) == 0, "mended");
    CHECK(sdc_say(0xE1, 0, 0, "M:") == 0 && sdc_say(0xE1, 0, 0, "M:GAMES/ODD.SDF") == 0 &&
          sdc_do(0x81, 0, 5, NULL, b) == 0 && !memcmp(b, w, 256), "mended on the card: %02X", b[0]);
    /* The latch's density: a double-density sector is not there in single. */
    CHECK(fdc_read(1, 0, 6, b) && !fdc_read_in(0x08, 1, 0, 6, b), "the density is not the latch's");

    /* Read-only by its header; and one that is not whole. Its last track,
     * a copy of the first, is asked for before it has come off the card. */
    f[6] = 1;
    memcpy(f + 512u + 79u * 6656u, f + 512, 6656);
    CHECK(card_sim_write("/coco/sdc/GAMES/LOCK.SDF", f, n), "LOCK");
    CHECK(sdc_say(0xE1, 0, 0, "M:GAMES/LOCK.SDF") == 0, "mounted");
    CHECK(sdc_do(0x81, 0, 79u * 18u + 3u, NULL, b) == 0 && !memcmp(b, w, 256) && dskio_sdc_loading(1),
          "its last track's: %02X", b[0]);
    CHECK(sdc_do(0xA1, 0, 3, w, NULL) == (SDC_FAILED | SDC_PROTECTED), "written though read-only");
    CHECK(card_sim_write("/coco/sdc/GAMES/CUT.SDF", f, n - 512u), "CUT");
    free(f);
    CHECK(sdc_say(0xE1, 0, 0, "M:GAMES/CUT.SDF") == SDC_FAILED, "one cut short");

    /* In a set. */
    CHECK(sdc_say(0xE1, 35, 0x0100, "N:EMPTY/GAME1.SDF") == 0 &&
          sdc_say(0xE1, 35, 0x0100, "N:EMPTY/GAME2.SDF") == 0, "two");
    CHECK(sdc_say(0xE1, 0, 0, "M:EMPTY") == 0 && sdc_do(0xC1, '+', 0, NULL, NULL) == 0 &&
          sdc_do(0xC1, 'I', 0, NULL, b) == 0 && !memcmp(b, "GAME2   SDF", 11), "a set: %.11s", (char *)b);
    return 0;
}

/* ---- hard disks ---------------------------------------------------------------- */

static unsigned block(uint8_t out[512], bool bytes);
static void stream_from(uint8_t code, uint32_t at);

static int test_hard(void) {
    if (new_card()) return 1;
    enum { SECTORS = 70000 };   /* past 65,535: three bytes of a number */
    uint8_t *img = malloc(SECTORS * 256u), b[512], w[256];
    CHECK(img != NULL, "memory");
    if (!img) return 1;
    fill(img, SECTORS, 0);
    CHECK(card_sim_write("/coco/sdc/HARD.VHD", img, SECTORS * 256u), "HARD");
    fit(false);
    CHECK(sdc_say(0xE0, 0, 0, "M:HARD.VHD") == 0, "mounted");
    CHECK(sdc_do(0xC0, 'Q', 0, NULL, NULL) == 0 && s_resp[0] == 1 && s_resp[1] == 0x11 && s_resp[2] == 0x70,
          "70,000 sectors: %02X%02X%02X", s_resp[0], s_resp[1], s_resp[2]);
    CHECK(sdc_do(0xC0, 'I', 0, NULL, b) == 0 && b[28] == 0 && b[29] == 0x70 && b[30] == 0x11 && b[31] == 1, "its size");
    static const uint32_t at[] = { 0, 1439, 1440, 2881, 65536, SECTORS - 1u, 1440 };
    for (unsigned i = 0; i < sizeof at / sizeof at[0]; i++) {
        memset(b, 0xEE, sizeof b);
        CHECK(sdc_do(0x80, (uint8_t)(at[i] >> 16), (uint16_t)at[i], NULL, b) == 0 &&
              !memcmp(b, img + at[i] * 256u, 256), "sector %u", (unsigned)at[i]);
    }
    CHECK(sdc_do(0x80, 1, SECTORS - 65536, NULL, b) == (SDC_FAILED | SDC_NOT_FOUND), "past the end");
    memset(w, 0x99, sizeof w);
    CHECK(sdc_do(0xA0, 1, SECTORS - 65536, w, NULL) == (SDC_FAILED | SDC_NOT_FOUND), "grown");

    /* The WD1793 has the first 1,440 sectors, as one side of 80 tracks. */
    CHECK(fdc_read(0, 34, 18, b) && !memcmp(b, img + 629u * 256u, 256), "track 34, sector 18");
    CHECK(sdc_do(0xA0, 0, 629, w, NULL) == 0 && fdc_read(0, 34, 18, b) && !memcmp(b, w, 256), "written, seen");

    /* A stream has what was written, near and far, though the near is
     * only held; and the block across the two. */
    memset(img + 629u * 256u, 0x99, 256);
    memset(w, 0x9A, sizeof w);
    CHECK(sdc_do(0xA0, 0, 1439, w, NULL) == 0, "the last held");
    memset(img + 1439u * 256u, 0x9A, 256);
    memset(w, 0x9B, sizeof w);
    CHECK(sdc_do(0xA0, 0, 1440, w, NULL) == 0, "the first not");
    memset(img + 1440u * 256u, 0x9B, 256);
    static const uint32_t from[] = { 314, 719, 720 };
    for (unsigned i = 0; i < 3; i++) {
        stream_from(0x90, from[i]);
        for (unsigned k = 0; k < 3; k++)
            CHECK((block(b, false) & SDC_READY) && !memcmp(b, img + (from[i] + k) * 512u, 512), "block %u",
                  (unsigned)from[i] + k);
        bus_write(&s_m, 0xFF48, 0xD0);
        CHECK(sdc_wait(0) == 0, "stopped");
        /* Written after a stream has had the file open. */
        w[0] = (uint8_t)i;
        CHECK(sdc_do(0xA0, 0, (uint16_t)(629 + i), w, NULL) == 0, "written after a stream");
        memcpy(img + (629u + i) * 256u, w, 256);
    }
    CHECK(sdc_say(0xE0, 0, 0, "M:") == 0, "ejected");
    size_t n;
    uint8_t *f = card_sim_read("/coco/sdc/HARD.VHD", &n);
    CHECK(f && n == SECTORS * 256u && !memcmp(f, img, n), "the card is not as it was written");
    free(f);

    /* A DSK's shape by its length: 1,440 sectors are two sides of 40. */
    CHECK(card_sim_write("/coco/sdc/TWO.DSK", img, 1440u * 256u), "TWO");
    CHECK(sdc_say(0xE0, 0, 0, "M:TWO.DSK") == 0 && fdc_read(0, 1, 3, b) && !memcmp(b, img + 38u * 256u, 256),
          "track 1 is the third side");
    CHECK(sdc_do(0x82, 0, 20, NULL, b) == 0 && !memcmp(b, img + 38u * 256u, 256), "by one side's count");
    free(img);
    return 0;
}

/* An image comes off the card behind its mount (dskio.h, M19). */
static int test_behind(void) {
    enum { SECTORS = 2880 };
    static uint8_t img[SECTORS * 256u], other[SECTORS * 256u];
    uint8_t b[512], w[256];
    if (new_card()) return 1;
    fill(img, SECTORS, 0);
    fill(other, SECTORS, 0x20);
    CHECK(card_sim_write("/coco/sdc/LONG.DSK", img, sizeof img), "LONG");
    CHECK(card_sim_write("/coco/sdc/NEXT.DSK", other, sizeof other), "NEXT");
    fit(false);

    /* A mount and a far sector are a few pieces; the next one leaves the
     * rest of the first where it is. */
    g_card.got = 0;
    CHECK(sdc_say(0xE0, 0, 0, "M:LONG.DSK") == 0 && sdc_do(0x80, 0, 2800, NULL, b) == 0 && sector_is(b, 2800, 0),
          "a far sector at once: %02X", b[1]);
    CHECK(dskio_sdc_loading(0) && g_card.got < 65536u, "%u bytes for it", g_card.got);
    CHECK(sdc_say(0xE0, 0, 0, "M:NEXT.DSK") == 0 && sdc_do(0x80, 0, 1000, NULL, b) == 0 && sector_is(b, 1000, 0x20),
          "the next has the last's: %02X", b[2]);
    CHECK(g_card.got < 131072u, "%u bytes for both", g_card.got);

    /* The WD1793 waits for its track, on core 0; a stream too. */
    CHECK(fdc_read(0, 70, 5, b) && sector_is(b, 70 * 36 + 4, 0x20), "the head there first");
    g_card.got = 0;
    CHECK(sdc_say(0xE0, 0, 0, "M:LONG.DSK") == 0 && fdc_read(0, 70, 5, b) && sector_is(b, 70 * 36 + 4, 0),
          "track 70: %02X", b[1]);
    CHECK(dskio_sdc_loading(0) && g_card.got < 500000u, "it waited for those before it: %u bytes", g_card.got);
    stream_from(0x90, 1300);
    for (unsigned k = 0; k < 40; k++)
        CHECK((block(b, false) & SDC_READY) && !memcmp(b, img + (1300u + k) * 512u, 512), "block %u", k);
    bus_write(&s_m, 0xFF48, 0xD0);
    CHECK(sdc_wait(0) == 0, "stopped");

    /* All in, the card is not wanted. */
    for (int i = 0; i < 400 && dskio_sdc_loading(0); i++) core1_turn();
    CHECK(!dskio_sdc_loading(0) && !memcmp(sim_psram + 0x200000u, img, sizeof img), "the whole of it");

    /* One that does not end with a piece. */
    fill(other, SECTORS, 0x40);
    CHECK(card_sim_write("/coco/sdc/SHORT.DSK", other, 630u * 256u), "SHORT");
    CHECK(sdc_say(0xE0, 0, 0, "M:SHORT.DSK") == 0, "a short one");
    for (int i = 0; i < 400 && dskio_sdc_loading(0); i++) core1_turn();
    CHECK(!memcmp(sim_psram + 0x200000u, other, 630u * 256u), "the whole of that");
    fill(other, SECTORS, 0x20);

    /* Written while it comes in: nothing else of it changes. */
    memset(w, 0x5A, sizeof w);
    CHECK(sdc_say(0xE0, 0, 0, "M:NEXT.DSK") == 0 && sdc_do(0xA0, 0, 2001, w, NULL) == 0, "written");
    CHECK(sdc_say(0xE0, 0, 0, "M:") == 0, "ejected");
    memcpy(other + 2001u * 256u, w, 256);
    size_t n;
    uint8_t *f = card_sim_read("/coco/sdc/NEXT.DSK", &n);
    CHECK(f && n == sizeof other && !memcmp(f, other, n), "the card is not as it was written");
    free(f);

    /* A transfer that fails once, behind and in front. */
    CHECK(sdc_say(0xE0, 0, 0, "M:LONG.DSK") == 0, "again");
    g_card.fail = 1;
    core1_turn();
    CHECK(!g_card.fail && dskio_sdc_loading(0), "a piece behind");
    g_card.fail = 1;
    CHECK(sdc_do(0x80, 0, 2700, NULL, b) == 0 && sector_is(b, 2700, 0), "after a failure: %02X", b[1]);

    /* The card out: an error and no hang, by either way, and what is in
     * is still read. Back, all is well. */
    g_card.out = true;
    CHECK(sdc_do(0x80, 0, 2500, NULL, b) == (SDC_FAILED | SDC_MISC), "read with no card");
    for (int i = 0; i < 3; i++) core1_turn();
    CHECK(!fdc_read(0, 60, 5, b), "a track with no card");
    g_card.out = false;
    CHECK(sdc_do(0x80, 0, 2500, NULL, b) == 0 && sector_is(b, 2500, 0), "back: %02X", b[1]);
    g_card.us += DSKIO_RETRY_US;
    for (int i = 0; i < 400 && dskio_sdc_loading(0); i++) core1_turn();
    CHECK(!dskio_sdc_loading(0) && fdc_read(0, 61, 5, b) && sector_is(b, 61 * 36 + 4, 0), "the rest: %02X", b[1]);

    /* Another card, with another file of its name: never the two mixed. */
    CHECK(sdc_say(0xE0, 0, 0, "M:NEXT.DSK") == 0 && dskio_sdc_loading(0), "mounted");
    g_card.out = true;
    core1_turn();
    CHECK(card_sim_write("/coco/sdc/NEXT.DSK", img, sizeof img - 256u), "another");
    g_card.out = false;
    CHECK(sdc_do(0x80, 0, 2400, NULL, b) == (SDC_FAILED | SDC_MISC), "the other file's sector");
    CHECK(sdc_say(0xE0, 0, 0, "M:NEXT.DSK") == 0 && sdc_do(0x80, 0, 2400, NULL, b) == 0 && sector_is(b, 2400, 0),
          "mounted afresh: %02X", b[2]);

    /* An SDF's far track, by its number and by the WD1793. */
    CHECK(sdc_say(0xE1, 80, 0x0200, "N:LONG.SDF") == 0 && dskio_sdc_loading(1), "an SDF");
    CHECK(sdc_do(0x81, 0, 2879, NULL, b) == (SDC_FAILED | SDC_NOT_FOUND) && dskio_sdc_loading(1), "of no sector");
    return 0;
}

/* Raw blocks: a file made, grown a sector at a time, and read back. */
static int test_raw(void) {
    if (new_card()) return 1;
    fit(false);
    uint8_t b[256], w[256];
    CHECK(sdc_say(0xE1, 0, 0, "n:RAW.DAT") == 0, "made");
    for (unsigned i = 0; i < 3; i++) {
        memset(w, (int)(0x11u * (i + 1u)), sizeof w);
        CHECK(sdc_do(0xA1, 0, (uint16_t)i, w, NULL) == 0, "sector %u", i);
    }
    CHECK(sdc_do(0xA1, 0, 9, w, NULL) == (SDC_FAILED | SDC_NOT_FOUND), "a gap");
    /* The volume mounted by something else between two commands. */
    CHECK(storage_mount() == 0, "the menu's mount");
    storage_unmount();
    CHECK(sdc_do(0x81, 0, 1, NULL, b) == 0 && b[0] == 0x22, "after the menu: %02X", b[0]);
    /* A transfer that fails once. */
    g_card.fail = 1;
    CHECK(sdc_do(0x81, 0, 2, NULL, b) == 0 && b[0] == 0x33, "after a failure: %02X", b[0]);
    /* The card out, then in. */
    g_card.out = true;
    CHECK(sdc_do(0x81, 0, 2, NULL, b) == (SDC_FAILED | SDC_MISC), "read with no card");
    g_card.out = false;
    CHECK(sdc_do(0x81, 0, 0, NULL, b) == 0 && b[0] == 0x11, "after it went back: %02X", b[0]);
    size_t n;
    uint8_t *f = card_sim_read("/coco/sdc/RAW.DAT", &n);
    CHECK(f && n == 768, "its size: %zu", n);
    free(f);
    return 0;
}

/* ---- the stream --------------------------------------------------------------------- */

/* A block, polled for READY as strmtest does. */
static unsigned block(uint8_t out[512], bool bytes) {
    unsigned st = sdc_wait(SDC_READY);
    for (unsigned i = 0; i < 512u && (st & SDC_READY); i++)
        out[i] = bus_read(&s_m, bytes || (i & 1u) ? 0xFF4B : 0xFF4A);
    return st;
}

static void stream_from(uint8_t code, uint32_t at) {
    bus_write(&s_m, 0xFF40, SDC_LATCH);
    (void)sdc_wait(0);
    for (unsigned i = 0; i < 3; i++) bus_write(&s_m, (uint16_t)(0xFF49 + i), (uint8_t)(at >> (16 - 8 * i)));
    bus_write(&s_m, 0xFF48, code);
}

static int test_stream(void) {
    if (new_card()) return 1;
    static uint8_t big[4000u * 512u];
    for (uint32_t i = 0; i < sizeof big; i++) big[i] = (uint8_t)(i * 7u ^ i >> 9);
    CHECK(card_sim_write("/coco/sdc/BIG.DAT", big, sizeof big), "BIG");
    fit(false);
    uint8_t b[512];
    size_t n;
    uint8_t *f = card_sim_read("/coco/sdc/MUSIC.DAT", &n);
    CHECK(f, "MUSIC");
    /* To its end: the part block filled with zeros, then not BUSY. */
    CHECK(sdc_say(0xE1, 0, 0, "m:MUSIC.DAT") == 0, "mounted raw");
    for (int way = 0; way < 2; way++) {
        stream_from(way ? 0x95 : 0x91, 3);
        for (unsigned k = 3; k < 11; k++) {
            unsigned st = block(b, way);
            unsigned have = k == 10 ? 5300u - 5120u : 512u;
            CHECK(st == (SDC_BUSY | SDC_READY), "block %u: %02X", k, st);
            CHECK(!memcmp(b, f + k * 512u, have), "block %u's bytes", k);
            for (unsigned i = have; i < 512u; i++) CHECK(b[i] == 0, "block %u is not filled out", k);
        }
        CHECK(sdc_wait(0) == 0, "the end: %02X", sdc_wait(0));
        bus_write(&s_m, 0xFF40, 0);
    }
    free(f);
    stream_from(0x91, 11);
    CHECK(block(b, false) & SDC_FAILED, "begun past the end");
    stream_from(0x90, 0);
    CHECK(block(b, false) & SDC_FAILED, "from an empty drive");

    /* Stopped, and begun elsewhere, with blocks of the first still ready:
     * none of them comes through. A fault of the card's on the way. */
    CHECK(sdc_say(0xE1, 0, 0, "m:BIG.DAT") == 0, "BIG");
    static const uint32_t from[] = { 0, 3000, 17, 3999 };
    for (unsigned t = 0; t < 4; t++) {
        uint32_t was = sdcio_blocks();
        stream_from(0x91, from[t]);
        for (uint32_t k = from[t]; k < from[t] + 60u && k < 4000u; k++) {
            if (k == from[t] + 20u) g_card.fail = 1;
            if (k == from[t] + 40u) (void)storage_mount();
            CHECK((block(b, false) & SDC_READY) && !memcmp(b, big + k * 512u, 512), "stream %u block %u", t, k);
        }
        for (int i = 0; i < 10; i++) core1_turn();   /* as many read ahead as will go */
        if (t & 1u) {
            bus_write(&s_m, 0xFF48, 0xD0);
            CHECK(sdc_wait(0) == 0, "stopped");
        } else {
            (void)bus_read(&s_m, 0xFF4A);            /* part of a block, */
            bus_write(&s_m, 0xFF40, 0);              /* and the mode left */
        }
        for (int i = 0; i < 20; i++) core1_turn(), (void)bus_read(&s_m, 0xFF48);
        CHECK(sdcio_blocks() - was <= 60u + COCO3_SDC_SLOTS, "it went on: %u blocks", (unsigned)(sdcio_blocks() - was));
    }
    CHECK(sdc_do(0xC0, 'V', 0, NULL, NULL) == 0 && s_resp[2] == 0x29, "a command after it");
    /* A disk image streams too, from what is held of it. */
    CHECK(sdc_say(0xE0, 0, 0, "M:ONE.DSK") == 0, "ONE");
    stream_from(0x90, 5);
    CHECK((block(b, false) & SDC_READY) && sector_is(b, 10, 0) && sector_is(b + 256, 11, 0), "an image's blocks");
    bus_write(&s_m, 0xFF48, 0xD0);
    return 0;
}

/* ---- the power-on ---------------------------------------------------------------------- */

static int test_startup(void) {
    if (new_card()) return 1;
    CHECK(card_sim_mkdir("/coco/disks"), "disks");
    CHECK(card_sim_copy(card_sim_path("/coco/SECRET.DSK"), "/coco/disks/MINE.DSK"), "MINE");
    static const char cfg[] = "D=GAMES\r\n0=TWO.JVC\r\n1=/ONE.DSK\r\n";
    CHECK(card_sim_write("/coco/sdc/STARTUP.CFG", cfg, sizeof cfg - 1u), "the file");
    fit(false);
    uint8_t b[256];
    CHECK(sdc_do(0x80, 0, 7, NULL, b) == 0 && sector_is(b, 7, 0x40), "drive 0");
    CHECK(sdc_do(0x81, 0, 7, NULL, b) == 0 && sector_is(b, 7, 0), "drive 1");
    CHECK(sdc_do(0xC0, 'C', 0, NULL, b) == 0 && !memcmp(b, "GAMES", 5), "its folder");
    /* Another folder is another card. */
    strcpy(g_ui.set.sdc_dir, "/coco/sdc/GAMES");
    fit(false);
    CHECK(sdc_do(0x80, 0, 7, NULL, b) != 0, "the old card's disk is still in");
    CHECK(sdc_say(0xE0, 0, 0, "M:TWO.JVC") == 0 && sdc_say(0xE0, 0, 0, "M:../ONE.DSK") != 0, "its root");
    /* Taken out, the settings' disks are back in the drives. */
    strcpy(g_ui.set.boot_disk[0], "MINE.DSK");
    memset(&g_boot.port, 0, sizeof g_boot.port);
    strcpy(g_boot.port.slot[0].name, CARTS_RSDOS);
    g_boot.port.slot[0].len = COCO3_DISK_ROM_SIZE;
    (void)storage_mount();
    sdcio_port(&g_boot.port, &g_ui.set);
    storage_unmount();
    port_power_on(s_ram, &s_cfg);
    CHECK(!coco3_sdc(&s_m) && !strcmp(dskio_inserted(0), "/coco/disks/MINE.DSK"), "drive 0 has %s",
          dskio_inserted(0));
    settings_default(&g_ui.set);
    return 0;
}

int main(void) {
    settings_default(&g_ui.set);
    coco3_config_default(&s_cfg);
    if (!dskio_init(true, SIM_PSRAM)) return 1;
    int (*const t[])(void) = { test_names, test_registers, test_busy, test_disks, test_set, test_files,
                               test_sdf, test_hard, test_behind, test_raw, test_stream, test_startup };
    for (unsigned i = 0; i < sizeof t / sizeof t[0]; i++)
        if (t[i]()) return 1;
    TEST_DONE();
}
