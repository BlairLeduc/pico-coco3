/* test_boot.c — Super Extended Color BASIC boots to its prompt on the
 * host (design.md §6 M2): 128 and 512 KB, the MC6809 and the HD6309.
 * Needs the owner's ROM in roms/ (guest3.h); skips without it, and a
 * skip is not a pass. The trace diff holds the same boot against XRoar
 * instruction by instruction (tools/trace/trace-coco3.sh).
 */

#include <stdio.h>
#include <string.h>

#include "guest3.h"
#include "test_util.h"

static guest3_t g;

static int boot_one(const uint8_t *rom, unsigned ram_k, coco3_cpu_t cpu) {
    guest3_build(&g, ram_k, cpu, rom);
    bool ok = guest3_boot(&g, 600);
    if (!ok)
        for (int r = 0; r < 16; r++) fprintf(stderr, "|%s|\n", guest3_row(&g.m, r));
    CHECK(ok, "%u KB, %s: no OK in ten seconds", ram_k, cpu == COCO3_CPU_6309 ? "6309" : "6809");
    return 0;
}

static int native_editing(const uint8_t *rom) {
    if (boot_one(rom, 128, COCO3_CPU_6809)) return 1;
    keymatrix_native_event(&g.k, KEY_EV_PRESSED, PICOCALC_KEY_TAB);
    keymatrix_native_event(&g.k, KEY_EV_RELEASED, PICOCALC_KEY_TAB);
    guest3_fields(&g, 15);
    CHECK(guest3_find_row(&g.m, "OK", 0) < 0, "native Tab clears the BASIC screen");

    guest3_type(&g, "10 GOTO 10\nRUN\n");
    keymatrix_native_event(&g.k, KEY_EV_PRESSED, PICOCALC_KEY_ESC);
    keymatrix_native_event(&g.k, KEY_EV_RELEASED, PICOCALC_KEY_ESC);
    guest3_fields(&g, 15);
    CHECK(guest3_find_row(&g.m, "BREAK", 0) >= 0, "native Esc breaks a running BASIC program");
    return 0;
}

/* Ctrl and Alt held through a reset show the ROM's authors, a picture the
 * ROM draws and then waits at $41ED under (looked at through coco3-shot's
 * code, 2026-12-18). It looks at the keys in the first two fields only, so
 * they come as the port gives them: PKB2's bitmap before the first field. */
static int authors(const uint8_t *rom, bool held, bool power) {
    uint8_t image[KM_NATIVE_BYTES];
    memset(image, 0xFF, sizeof image);
    guest3_build(&g, 512, COCO3_CPU_6809, rom);
    if (!power) {
        CHECK(guest3_boot(&g, 600), "BASIC before the reset button");
        coco3_reset(&g.m);
    }
    if (held) image[0] = image[1] = 0x7Fu;
    keymatrix_sync_native(&g.k, image);
    guest3_fields(&g, 180);
    bool shown = g.m.cpu.pc >= 0x4000u && g.m.cpu.pc < 0x4400u;
    CHECK(shown == held, "%s, Ctrl+Alt %s: pc %04x", power ? "power-on" : "reset",
          held ? "held" : "up", g.m.cpu.pc);
    return 0;
}

/* F1 held through a reset swaps the artefact colours: Super Extended
 * BASIC sets VMODE's BPI, and the 32-column screen keeps it (design.md
 * §7). */
static int swap_colours(const uint8_t *rom, bool held) {
    guest3_build(&g, 512, COCO3_CPU_6809, rom);
    CHECK(guest3_boot(&g, 600), "BASIC before the reset button");
    coco3_reset(&g.m);
    if (held) keymatrix_native_event(&g.k, KEY_EV_PRESSED, PICOCALC_KEY_F1);
    guest3_fields(&g, 60);
    CHECK(guest3_find_row(&g.m, "OK", 0) >= 0, "BASIC after it");
    CHECK((g.m.gime.reg[8] & 0x20u) == (held ? 0x20u : 0u), "F1 %s: VMODE $%02X",
          held ? "held" : "up", g.m.gime.reg[8]);
    return 0;
}

int main(void) {
    const char *dir;
    const uint8_t *rom = guest3_find_rom(&dir);
    if (!rom) {
        printf("SKIP: no Super Extended Color BASIC (CRC-32 %08x) in %s\n", GUEST3_ROM_CRC, dir);
        return 77;
    }
    if (native_editing(rom)) return 1;
    for (int i = 0; i < 4; i++)
        if (authors(rom, i & 1, i & 2)) return 1;
    if (swap_colours(rom, false) || swap_colours(rom, true)) return 1;
    if (boot_one(rom, 512, COCO3_CPU_6809)) return 1;
    if (boot_one(rom, 512, COCO3_CPU_6309)) return 1;
    TEST_DONE();
}
