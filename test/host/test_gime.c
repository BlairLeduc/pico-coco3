/* test_gime.c — the GIME's address decode and registers (gime.h,
 * design.md §6 M2), as XRoar 1.13's tcc1014_mem_cycle decodes, and the
 * machine's map over them: 128 KB mirroring, the ROM at A & $7FFF, the
 * constant page. Each rule beside a control that must fail.
 */

#include <string.h>

#include "bus.h"
#include "coco3.h"
#include "gime.h"
#include "test_util.h"

static uint8_t ram[COCO3_RAM_MAX];
static coco3_t m;

static void build(unsigned ram_k) {
    coco3_config_t cfg;
    coco3_config_default(&cfg);
    cfg.ram_k = ram_k;
    coco3_init(&m, &cfg, ram);
    static uint8_t rom[COCO3_ROM_SIZE];
    for (unsigned i = 0; i < sizeof rom; i++) rom[i] = (uint8_t)(i ^ (i >> 8));
    coco3_load_rom(&m, rom, sizeof rom);
    coco3_power_on(&m);
}

static unsigned sel(uint16_t a, unsigned *bank) { return gime_select(&m.gime, a, bank); }

static int test_decode(void) {
    build(512);
    unsigned b;
    /* MMU off: the top 64 KB, the ROM's halves as MC1 clear has them. */
    CHECK(sel(0x0000, &b) == GIME_SEL_RAM && b == 0x38, "$0000: bank %02X", b);
    CHECK(sel(0x7FFF, &b) == GIME_SEL_RAM && b == 0x3B, "$7FFF: bank %02X", b);
    CHECK(sel(0x8000, &b) == GIME_SEL_ROM && b == 0x3C, "$8000: bank %02X", b);
    CHECK(sel(0xBFFF, &b) == GIME_SEL_ROM && b == 0x3D, "$BFFF: bank %02X", b);
    CHECK(sel(0xC000, &b) == GIME_SEL_CART && b == 0x3E, "$C000 is not the cartridge's");
    CHECK(sel(0xFE00, &b) == GIME_SEL_CART, "$FE00 without MC3 is not the cartridge's");

    /* MC1 set: MC0 chooses all 32 KB. */
    gime_write(&m.gime, 0xFF90, GIME_INIT0_MC1);
    CHECK(sel(0xC000, &b) == GIME_SEL_ROM, "MC1, MC0 clear: $C000 not the internal ROM");
    gime_write(&m.gime, 0xFF90, GIME_INIT0_MC1 | GIME_INIT0_MC0);
    CHECK(sel(0x8000, &b) == GIME_SEL_CART, "MC1, MC0 set: $8000 not the cartridge's");
    /* Control: MC0 alone does nothing. */
    gime_write(&m.gime, 0xFF90, GIME_INIT0_MC0);
    CHECK(sel(0x8000, &b) == GIME_SEL_ROM && sel(0xC000, &b) == GIME_SEL_CART,
          "MC0 without MC1 moved the ROM");

    /* MC3: $FE00 is RAM in bank $3F, whatever the task or the ROM bits. */
    gime_write(&m.gime, 0xFF90, GIME_INIT0_MC3 | GIME_INIT0_MC1);
    CHECK(sel(0xFE00, &b) == GIME_SEL_RAM && b == 0x3F, "MC3: $FE00 bank %02X", b);
    CHECK(sel(0xFDFF, &b) == GIME_SEL_ROM, "MC3 reached below $FE00");

    /* TY: all RAM. */
    gime_write(&m.gime, 0xFFDF, 0);
    CHECK(sel(0x8000, &b) == GIME_SEL_RAM && b == 0x3C, "TY: $8000 is not RAM");
    gime_write(&m.gime, 0xFFDE, 0);
    CHECK(sel(0x8000, &b) == GIME_SEL_ROM, "TY cleared, $8000 is still RAM");

    /* The MMU: each task's registers, six bits. */
    for (unsigned i = 0; i < 16; i++) gime_write(&m.gime, (uint16_t)(0xFFA0 + i), (uint8_t)(0xC0 | i));
    CHECK(sel(0x2000, &b) == GIME_SEL_RAM && b == 0x39, "MMU off, the registers were used");
    gime_write(&m.gime, 0xFF90, GIME_INIT0_MMUEN);
    CHECK(sel(0x2000, &b) == GIME_SEL_RAM && b == 0x01, "task one, $2000: bank %02X", b);
    gime_write(&m.gime, 0xFF91, GIME_INIT1_TR);
    CHECK(sel(0x2000, &b) == GIME_SEL_RAM && b == 0x09, "task two, $2000: bank %02X", b);
    CHECK(sel(0xE000, &b) == GIME_SEL_RAM && b == 0x0F, "task two, $E000: bank %02X", b);
    CHECK(gime_read(&m.gime, 0xFFA9, 0xFF) == 0xC9, "$FFA9 read %02X, not the bus's top bits and 9",
          gime_read(&m.gime, 0xFFA9, 0xFF));
    CHECK(gime_read(&m.gime, 0xFF98, 0x5A) == 0x5A, "VMODE answered a read");
    return 0;
}

static int test_writes(void) {
    build(512);
    CHECK(gime_write(&m.gime, 0xFF90, GIME_INIT0_MMUEN), "MMUEN did not change the map");
    CHECK(!gime_write(&m.gime, 0xFF90, GIME_INIT0_MMUEN | GIME_INIT0_IEN),
          "IEN changed the map");
    CHECK(gime_write(&m.gime, 0xFFA3, 0x12), "a bank register did not change the map");
    CHECK(!gime_write(&m.gime, 0xFFA3, 0x12), "the same bank again changed the map");
    CHECK(!gime_write(&m.gime, 0xFFD9, 0) && gime_fast(&m.gime), "R1 not set");
    CHECK(!gime_write(&m.gime, 0xFFD8, 0) && !gime_fast(&m.gime), "R1 not cleared");
    CHECK(gime_write(&m.gime, 0xFFDF, 0), "TY did not change the map");
    /* RESET writes the registers zero, but not the banks. */
    gime_reset(&m.gime);
    CHECK(m.gime.reg[0] == 0 && m.gime.sam == 0 && m.gime.mmu[3] == 0x12,
          "RESET: INIT0 %02X SAM %04X bank 3 %02X", m.gime.reg[0], m.gime.sam, m.gime.mmu[3]);
    return 0;
}

static int test_map(void) {
    /* 128 KB answers to the low four bank bits: $30 and $00 are one. */
    build(128);
    bus_write(&m, 0x0100, 0xA5);                         /* bank $38 */
    CHECK(coco3_ram_index(&m, 0x0100) == 0x10100, "128 KB: $0100 at %X",
          (unsigned)coco3_ram_index(&m, 0x0100));
    bus_write(&m, 0xFFA0, 0x08);
    bus_write(&m, 0xFF90, GIME_INIT0_MMUEN | GIME_INIT0_MC3);
    CHECK(bus_read(&m, 0x0100) == 0xA5, "128 KB: bank $08 is not bank $38");
    /* Control: in 512 KB they are two. */
    build(512);
    bus_write(&m, 0x0100, 0xA5);
    bus_write(&m, 0xFFA0, 0x08);
    bus_write(&m, 0xFF90, GIME_INIT0_MMUEN | GIME_INIT0_MC3);
    CHECK(bus_read(&m, 0x0100) != 0xA5, "512 KB: bank $08 mirrored bank $38");

    /* The ROM at A & $7FFF whatever the bank: bank $3C mapped at $0000. */
    build(512);
    bus_write(&m, 0xFFA0, 0x3C);
    bus_write(&m, 0xFF90, GIME_INIT0_MMUEN | GIME_INIT0_MC1);
    CHECK(bus_read(&m, 0x0123) == m.rom[0x0123], "bank $3C at $0000 read %02X, not ROM[$0123]",
          bus_read(&m, 0x0123));
    bus_write(&m, 0x0123, (uint8_t)~m.rom[0x0123]);
    CHECK(bus_read(&m, 0x0123) == m.rom[0x0123], "a write to the ROM landed");
    /* The vectors from the ROM whatever the map. */
    CHECK(bus_read(&m, 0xFFFE) == m.rom[0x7FFE], "$FFFE is not ROM[$7FFE]");

    /* The constant page with MC3: one RAM byte from either task. */
    bus_write(&m, 0xFF90, GIME_INIT0_MMUEN | GIME_INIT0_MC3);
    bus_write(&m, 0xFFA7, 0x00);
    bus_write(&m, 0xFFAF, 0x01);
    bus_write(&m, 0xFE10, 0x77);
    bus_write(&m, 0xFF91, GIME_INIT1_TR);
    CHECK(bus_read(&m, 0xFE10) == 0x77, "the constant page changed with the task");
    CHECK(coco3_ram_index(&m, 0xFE10) == (0x3F << 13 | 0x1E10), "the constant page is not bank $3F");
    /* Control: below it, the task's own bank. */
    bus_write(&m, 0xFD10, 0x66);
    bus_write(&m, 0xFF91, 0);
    CHECK(bus_read(&m, 0xFD10) != 0x66, "$FD10 did not change with the task");

    /* A copy maps its own RAM. */
    static coco3_t c;
    static uint8_t ram2[COCO3_RAM_MAX];
    c.ram = ram2;
    coco3_copy(&c, &m);
    bus_write(&c, 0xFE10, 0x11);
    CHECK(bus_read(&m, 0xFE10) == 0x77 && bus_read(&c, 0xFE10) == 0x11,
          "the copy wrote the original's RAM");
    return 0;
}

int main(void) {
    if (test_decode()) return 1;
    if (test_writes()) return 1;
    if (test_map()) return 1;
    TEST_DONE();
}
