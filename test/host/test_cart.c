/* test_cart.c — ROM cartridges and the Multi-Pak with the real ROMs
 * (design.md §6 M13), pico-coco's test_cart (CoCo §12.2, §12.8) on
 * Super Extended BASIC. Skips without the owner's ROM (guest3.h); the
 * Multi-Pak's disk part without Disk BASIC 1.1 too.
 *
 *   - A cartridge of the test's own, three instructions at $C000 that
 *     leave a mark in RAM, is started by BASIC through the CART line;
 *     with the line not on the Q clock (the control) BASIC boots to OK
 *     instead and the mark is never left.
 *   - An 8 KB image repeats through the window; taken out, the window
 *     reads as an empty slot and BASIC boots.
 *   - A 32 KB image, started from its first half at $C000, switches to
 *     the 32 KB external ROM (MC1 and MC0) and runs on in its second
 *     half at $8000, where A14 inverted puts it (cart.h).
 *   - Through a Multi-Pak: the CART line from the CTS slot alone, and
 *     Disk BASIC from slot 4 and from slot 3, there formatting a disk;
 *     then a BASIC program reads the SmartWatch in slot 4, its SCS
 *     selected by $FF7F, the key sent by the addresses it PEEKs
 *     (smartwatch.h), as tools/board-m13.sh does on the board.
 *   - The Orchestra-90 CC (design.md §6 M14; CoCo §12.10), its ROM
 *     orch90.rom in roms/ (skipped without it): known by its SHA-1 and
 *     fitted with its DACs, it starts to its title, and S, ENTER, P,
 *     ENTER plays the William Tell Overture through them, heard beside
 *     the multiplexer; the ROM with one byte changed is a plain
 *     cartridge, whose port takes nothing at $FF7A; and a SmartWatch
 *     beside it in a Multi-Pak takes none of its DACs' writes. Planted
 *     in pico-coco, each failed (2026-11-24): the right DAC dropped from
 *     the mix, the bus not updated after a DAC's write (test_audio), and
 *     a slot of another kind taking the DACs' writes (here).
 */

#include <stdio.h>
#include <string.h>

#include "bus.h"
#include "disk_util.h"
#include "guest3.h"
#include "test_util.h"

static guest3_t g;
static const uint8_t *s_rom, *s_disk_rom;
static host_disk_t s_disk;
static host_disk_t *s_drives[COCO3_DISK_DRIVES];

static void serve(guest3_t *gg) {
    host_disk_serve(&gg->m, s_drives);
}

/* LDA #$5A; STA $0600; BRA * */
static const uint8_t mark_cart[] = { 0x86, 0x5A, 0xB7, 0x06, 0x00, 0x20, 0xFE };

static uint8_t mark(void) {
    int32_t i = coco3_ram_index(&g.m, 0x0600);
    return i < 0 ? 0 : g.m.ram[i];
}

static void build_with_cart(const uint8_t *img, size_t len, bool autostart) {
    coco3_config_t cfg;
    coco3_config_default(&cfg);
    coco3_init(&g.m, &cfg, g.ram);
    coco3_load_rom(&g.m, s_rom, COCO3_ROM_SIZE);
    coco3_load_cart(&g.m, img, len);
    coco3_cart_autostart(&g.m, 0, autostart);
    coco3_power_on(&g.m);   /* the ROMs loaded, then power on */
    keymatrix_init(&g.k);
    g.after_field = NULL;
}

static bool on_screen(const char *s) {
    for (int r = 0; r < 16; r++)
        if (strstr(guest3_row(&g.m, r), s)) return true;
    return false;
}

/* Fields until the mark is `v`, up to max; the field, or -1. */
static int until_mark(uint8_t v, int max) {
    for (int f = 0; f < max; f++) {
        guest3_fields(&g, 1);
        if (mark() == v) return f;
    }
    return -1;
}

static int own_cart(void) {
    static uint8_t img[0x2000];
    memset(img, 0x12, sizeof img);
    memcpy(img, mark_cart, sizeof mark_cart);

    build_with_cart(img, sizeof img, true);
    int started = until_mark(0x5A, 300);
    CHECK(started >= 0, "BASIC did not start the cartridge in 300 fields");
    CHECK(g.m.cpu.pc >= 0xC005u && g.m.cpu.pc <= 0xC006u, "PC %04X, not the cartridge's BRA *", g.m.cpu.pc);
    printf("own cartridge: started by field %d, INIT0 %02X\n", started, g.m.gime.reg[0]);

    /* The control: no Q clock on the line. */
    build_with_cart(img, sizeof img, false);
    CHECK(guest3_boot(&g, 600), "with no CART line BASIC did not boot");
    guest3_fields(&g, 60);
    CHECK(mark() != 0x5A, "the cartridge started with no CART line");

    /* The window: 8 KB repeated; then taken out. */
    CHECK(g.m.port.slot[0].rom_room == 0x2000u && cart_page(&g.m, 0xE000u)[0] == 0x86 &&
          cart_page(&g.m, 0xFE00u)[0] == 0x12, "8 KB not repeated through the window");
    coco3_cart_remove(&g.m, 0);
    coco3_power_on(&g.m);
    CHECK(!g.m.port.slot[0].rom && g.m.port.slot[0].kind == CART_NONE && !cart_page(&g.m, 0xC000u),
          "the slot still has a cartridge");
    CHECK(guest3_boot(&g, 600), "BASIC did not boot with the cartridge out");
    CHECK(mark() != 0x5A, "the mark after the cartridge was taken out");
    return 0;
}

/* A 32 KB image: LDA #$CF; STA $FF90 (INIT0 as BASIC leaves it, $CC,
 * with MC1 and MC0); JMP $8000; and at $8000, its second half, the mark
 * as $A5. */
static int cart_32k(void) {
    static uint8_t img[0x8000];
    memset(img, 0x12, sizeof img);
    static const uint8_t first[] = { 0x86, 0xCF, 0xB7, 0xFF, 0x90, 0x7E, 0x80, 0x00 };
    static const uint8_t second[] = { 0x86, 0xA5, 0xB7, 0x06, 0x00, 0x20, 0xFE };
    memcpy(img, first, sizeof first);
    memcpy(img + 0x4000, second, sizeof second);
    build_with_cart(img, sizeof img, true);
    int started = until_mark(0xA5, 300);
    CHECK(started >= 0, "the 32 KB cartridge's second half did not run");
    CHECK(g.m.cpu.pc >= 0x8005u && g.m.cpu.pc <= 0x8006u && (g.m.gime.reg[0] & 3u) == 3u,
          "PC %04X, INIT0 %02X", g.m.cpu.pc, g.m.gime.reg[0]);
    printf("32 KB cartridge: its second half ran by field %d\n", started);
    return 0;
}

/* The SmartWatch read from BASIC (smartwatch.h): slot 4's SCS selected,
 * the key opened, the 64 bits read, $FF7F put back. tools/board-m13.sh
 * types the same lines. */
static const char *const k_watch[] = {
    "10 M=PEEK(&HFF7F):POKE&HFF7F,(M AND&HF0)OR3:X=PEEK(&HFF5C)\r",
    "20 FORK=1TO2:RESTORE:FORB=1TO4:READV:FORI=0TO7:X=PEEK(&HFF58+(V AND1)):V=INT(V/2):NEXTI,B,K\r",
    "30 T$=\"\":FORR=0TO7:V=0:FORI=0TO7:V=V+(PEEK(&HFF5C)AND1)*2^I:NEXTI:T$=T$+\" \"+HEX$(V):NEXTR\r",
    "40 POKE&HFF7F,M:PRINTT$\r",
    "50 DATA197,58,163,92\r",
};

/* Through a Multi-Pak: the mark cartridge in slot 1 is started with the
 * switch at slot 1, and not with it at slot 2, an empty slot, where
 * BASIC boots to OK: CART reaches FIRQ from the CTS slot alone. Then
 * Disk BASIC from slot 4 beside it, and from slot 3 with the SmartWatch
 * in slot 4, as clock_bb wants them (CoCo §12.7). */
static int mpi_carts(void) {
    static uint8_t img[0x2000];
    memset(img, 0x12, sizeof img);
    memcpy(img, mark_cart, sizeof mark_cart);
    const uint8_t *imgs[4] = { img, NULL, NULL, NULL };
    const size_t lens[4] = { sizeof img, 0, 0, 0 };
    const cart_kind_t roms[4] = { CART_ROM, CART_NONE, CART_NONE, CART_NONE };

    guest3_build_mpi(&g, 512u, s_rom, NULL, roms, 0, imgs, lens);
    int started = until_mark(0x5A, 300);
    CHECK(started >= 0, "the Multi-Pak's slot 1 not started with the switch at 1");
    printf("mpi: slot 1's cartridge started by field %d\n", started);

    guest3_build_mpi(&g, 512u, s_rom, NULL, roms, 1, imgs, lens);
    CHECK(guest3_boot(&g, 600), "BASIC did not boot with the switch at an empty slot");
    guest3_fields(&g, 60);
    CHECK(mark() != 0x5A, "slot 1 started with the switch at slot 2");

    if (!s_disk_rom) {
        printf("mpi: no Disk BASIC 1.1, its part skipped\n");
        return 0;
    }
    const cart_kind_t disk4[4] = { CART_ROM, CART_NONE, CART_NONE, CART_RSDOS };
    guest3_build_mpi(&g, 512u, s_rom, s_disk_rom, disk4, 3, imgs, lens);
    CHECK(guest3_boot(&g, 600) && on_screen("DISK EXTENDED COLOR BASIC 2.1"),
          "Disk BASIC from slot 4 did not boot");
    CHECK(mark() != 0x5A, "slot 1 started with the switch at slot 4");

    const cart_kind_t disk3[4] = { CART_NONE, CART_NONE, CART_RSDOS, CART_SMARTWATCH };
    guest3_build_mpi(&g, 512u, s_rom, s_disk_rom, disk3, 2, NULL, NULL);
    CHECK(guest3_boot(&g, 600) && on_screen("DISK EXTENDED COLOR BASIC 2.1"),
          "Disk BASIC from slot 3 did not boot");
    /* The controller through slot 3: a new disk formatted and asked how
     * much is free, 68 granules on a 35-track disk. */
    host_disk_new(&s_disk);
    memset(s_drives, 0, sizeof s_drives);
    s_drives[0] = &s_disk;
    g.after_field = serve;
    host_disk_insert(&g.m, 0, &s_disk);
    guest3_fields(&g, 30);   /* BASIC at its prompt, as test_disk lets it */
    guest3_type(&g, "DSKINI0\r");
    int at = guest3_find_row(&g.m, "DSKINI0", 0);
    bool ok = false;
    for (int f = 0; f < 60 * 60 && at >= 0 && !ok; f++) {
        guest3_fields(&g, 1);
        ok = guest3_find_row(&g.m, "OK", at + 1) >= 0;
    }
    CHECK(ok, "DSKINI0 through slot 3: no OK");
    guest3_type(&g, "PRINT FREE(0)\r");
    guest3_fields(&g, 120);
    CHECK(on_screen(" 68"), "FREE(0) after DSKINI0 through slot 3 not 68");
    CHECK(s_disk.puts >= 35u, "DSKINI0 put %u tracks", s_disk.puts);
    g.after_field = NULL;
    host_disk_free(&s_disk);

    /* The SmartWatch through slot 4 from BASIC: 2026-12-06 12:34:56, a
     * Sunday, read as its eight registers in hex. */
    cart_clock_host(&g.m, 849875696u);
    for (unsigned i = 0; i < sizeof k_watch / sizeof k_watch[0]; i++) {
        guest3_type(&g, k_watch[i]);
        guest3_fields(&g, 30);   /* the line stored before the next key */
    }
    guest3_type(&g, "RUN\r");
    int row = -1;
    for (int f = 0; f < 60 * 30 && row < 0; f++) {
        guest3_fields(&g, 1);
        row = guest3_find_row(&g.m, " 0 56 34 12 1 6 12 C6", 0);
    }
    if (row < 0)
        for (int r = 0; r < 16; r++) printf("  |%s|\n", guest3_row(&g.m, r));
    CHECK(row >= 0, "the SmartWatch read from BASIC: not 0 56 34 12 1 6 12 C6");
    CHECK((g.m.port.scs | g.m.port.cts << 4) == 0x22u, "$FF7F not put back: %u %u",
          g.m.port.cts, g.m.port.scs);
    return 0;
}

static uint8_t orch_img[COCO3_CART_SIZE];
static size_t  orch_len;

/* Whether a field's samples, drained after it, ever vary. */
static bool field_heard(void) {
    static int16_t buf[4096];
    bool moved = false;
    size_t n;
    while ((n = coco3_audio_drain(&g.m, buf, 4096)) > 0)
        for (size_t i = 1; i < n; i++) moved |= buf[i] != buf[0];
    return moved;
}

static bool s_no_orch90;   /* its part skipped: the test is a skip */

static int orch90(void) {
    const uint8_t *img = guest3_find_image(CART_IMG_ORCH90);
    if (!img) {
        printf("orchestra-90: skip, no orch90.rom in roms/\n");
        s_no_orch90 = true;
        return 0;
    }
    orch_len = cart_images[CART_IMG_ORCH90].size;
    memcpy(orch_img, img, orch_len);

    build_with_cart(orch_img, orch_len, true);
    CHECK(g.m.port.slot[0].kind == CART_ORCH90 && g.m.port.slot[0].autostart,
          "orch90.rom is not known as the Orchestra-90");
    guest3_fields(&g, 200);
    CHECK(on_screen("ORCHESTRA-90/CC (TM)"), "the Orchestra-90's title is not on the screen");
    guest3_type(&g, " ");
    guest3_fields(&g, 120);
    CHECK(on_screen("/ WILLIAM TELL OVERTURE"), "no William Tell Overture after a key");
    guest3_type(&g, "S\r");
    guest3_fields(&g, 300);
    guest3_type(&g, "P\r");
    /* The player moves the DACs, and the multiplexer is not on the
     * cartridge: what is heard is beside it. */
    unsigned writes = 0, heard = 0;
    uint8_t last_l = g.m.port.slot[0].u.orch.left;
    (void)field_heard();
    for (int i = 0; i < 300; i++) {
        guest3_fields(&g, 1);
        heard += field_heard();
        writes += g.m.port.slot[0].u.orch.left != last_l;
        last_l = g.m.port.slot[0].u.orch.left;
    }
    CHECK(writes > 50u, "the left DAC moved in only %u of 300 fields of playing", writes);
    CHECK(heard > 50u, "the Orchestra-90 played and was heard in only %u of 300 fields", heard);
    printf("orchestra-90: the overture moved the left DAC in %u of 300 fields, heard in %u\n",
           writes, heard);

    /* The control: one byte changed is a ROM, not an Orchestra-90, and
     * its port takes nothing at $FF7A. */
    orch_img[orch_len - 1] ^= 0x01u;
    build_with_cart(orch_img, orch_len, true);
    orch_img[orch_len - 1] ^= 0x01u;
    CHECK(g.m.port.slot[0].kind == CART_ROM, "a changed image was still known as the Orchestra-90");
    bus_write(&g.m, 0xFF7A, 0x80);
    CHECK(g.m.port.slot[0].u.orch.left == 0 && cart_beside(&g.m) == 0, "a ROM cartridge took a DAC's write");

    /* Nor does a SmartWatch beside an Orchestra-90 in a Multi-Pak. */
    cart_kind_t kinds[COCO3_MPI_SLOTS] = { CART_NONE, CART_NONE, CART_NONE, CART_SMARTWATCH };
    const uint8_t *imgs[COCO3_MPI_SLOTS] = { orch_img, NULL, NULL, NULL };
    size_t lens[COCO3_MPI_SLOTS] = { orch_len, 0, 0, 0 };
    guest3_build_mpi(&g, 512, s_rom, NULL, kinds, 0, imgs, lens);
    smartwatch_t before = g.m.port.slot[3].u.clock;
    bus_write(&g.m, 0xFF7A, 0x5A);
    bus_write(&g.m, 0xFF7B, 0xA5);
    CHECK(g.m.port.slot[0].kind == CART_ORCH90 && g.m.port.slot[0].u.orch.left == 0x5A &&
          g.m.port.slot[0].u.orch.right == 0xA5, "the Orchestra-90 in slot 1 missed its DACs' writes");
    CHECK(memcmp(&before, &g.m.port.slot[3].u.clock, sizeof before) == 0,
          "the SmartWatch in slot 4 took the Orchestra-90's writes");
    return 0;
}

int main(void) {
    const char *dir = NULL;
    s_rom = guest3_find_rom(&dir);
    if (!s_rom) {
        printf("skip: no Super Extended BASIC in %s\n", dir);
        return TEST_SKIP_CODE;
    }
    s_disk_rom = guest3_find_disk_rom();
    own_cart();
    cart_32k();
    mpi_carts();
    orch90();
    if (!s_disk_rom && !test_failures) {
        printf("skip: no Disk BASIC 1.1, the Multi-Pak's disk part\n");
        return TEST_SKIP_CODE;
    }
    if (s_no_orch90 && !test_failures) {
        printf("skip: no orch90.rom, the Orchestra-90's part\n");
        return TEST_SKIP_CODE;
    }
    TEST_DONE();
}
