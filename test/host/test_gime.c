/* test_gime.c — the GIME's address decode and registers (gime.h,
 * design.md §6 M2), as XRoar 1.13's tcc1014_mem_cycle decodes, and the
 * machine's map over them: 128 KB mirroring, the ROM at A & $7FFF, the
 * constant page; and the memory extension past 512 KB (design.md §6 M11),
 * as XRoar 1.13's coco3 has it. Each rule beside a control that must fail.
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
#define MAPS(a, v) ((gime_write(&m.gime, (a), (v)) & GIME_W_MAP) != 0)
    CHECK(MAPS(0xFF90, GIME_INIT0_MMUEN), "MMUEN did not change the map");
    CHECK(!MAPS(0xFF90, GIME_INIT0_MMUEN | GIME_INIT0_IEN), "IEN changed the map");
    CHECK(MAPS(0xFFA3, 0x12), "a bank register did not change the map");
    CHECK(!MAPS(0xFFA3, 0x12), "the same bank again changed the map");
    CHECK(!MAPS(0xFFD9, 0) && gime_fast(&m.gime), "R1 not set");
    CHECK(!MAPS(0xFFD8, 0) && !gime_fast(&m.gime), "R1 not cleared");
    CHECK(MAPS(0xFFDF, 0), "TY did not change the map");
#undef MAPS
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

/* The block $0000 is in, through the MMU and the extension. */
static unsigned block0(void) { return (unsigned)coco3_ram_index(&m, 0x0000) >> 13; }

static int test_ext(void) {
    /* 2 MB: bits 6-7 of a bank register's write pick the 512 KB. */
    build(2048);
    CHECK(m.ram_mask == COCO3_RAM_MAX - 1u, "2 MB: mask %X", (unsigned)m.ram_mask);
    bus_write(&m, 0xFF90, GIME_INIT0_MMUEN);
    bus_write(&m, 0xFFA0, 0xC1);
    CHECK(block0() == 0xC1, "2 MB: $FFA0 = $C1 put block %02X at $0000", block0());
    bus_write(&m, 0x0010, 0x5A);
    CHECK(ram[0xC1u << 13 | 0x10] == 0x5A, "the write did not land in block $C1");
    bus_write(&m, 0xFFA0, 0x01);
    CHECK(block0() == 0x01 && bus_read(&m, 0x0010) != 0x5A, "block $01 is block $C1");
    /* The GIME reads back its own six bits, the bus's top two. */
    bus_write(&m, 0xFFA0, 0x81);
    CHECK(bus_read(&m, 0xFFA0) == ((m.rom[COCO3_ROM_SIZE - 1u] & 0xC0u) | 0x01u),
          "$FFA0 read %02X: the extension answered", bus_read(&m, 0xFFA0));
    /* Task two's registers through INIT1. */
    bus_write(&m, 0xFFA8, 0x42);
    bus_write(&m, 0xFF91, GIME_INIT1_TR);
    CHECK(block0() == 0x42, "task two: block %02X", block0());
    bus_write(&m, 0xFF91, 0);
    CHECK(block0() == 0x81, "task one again: block %02X", block0());
    /* MMU off: the top 64 KB of the first 512, whatever the registers. */
    bus_write(&m, 0xFF90, 0);
    CHECK(block0() == 0x38, "MMU off: block %02X", block0());
    /* The constant page: bank $3F of the first 512. */
    bus_write(&m, 0xFFA7, 0xC7);
    bus_write(&m, 0xFF90, GIME_INIT0_MMUEN | GIME_INIT0_MC3);
    CHECK(coco3_ram_index(&m, 0xFE10) == (0x3F << 13 | 0x1E10), "MC3: $FE10 at %X",
          (unsigned)coco3_ram_index(&m, 0xFE10));
    CHECK(coco3_ram_index(&m, 0xFD10) == (0xC7 << 13 | 0x1D10), "MC3 reached $FD10: %X",
          (unsigned)coco3_ram_index(&m, 0xFD10));

    /* RESET does not reach the extension, as XRoar's DAT has it: with
     * its MMUEN still set, the GIME's $38 gains bank 0's top bits. */
    bus_write(&m, 0xFF90, GIME_INIT0_MMUEN);
    coco3_reset(&m);
    CHECK(!gime_mmu_on(&m.gime) && block0() == 0xB8, "after RESET: block %02X", block0());
    /* Power-on clears it. */
    coco3_power_on(&m);
    CHECK(block0() == 0x38, "after power-on: block %02X", block0());

    /* 1 MB answers to bit 6 alone. */
    build(1024);
    bus_write(&m, 0xFF90, GIME_INIT0_MMUEN);
    bus_write(&m, 0xFFA0, 0xC1);
    CHECK(block0() == 0x41, "1 MB: $C1 is block %02X", block0());
    CHECK((unsigned)coco3_ram_index(&m, 0x0000) == 0x41u << 13, "1 MB: not at 520 KB");
    /* Control: 512 KB has no extension. */
    build(512);
    bus_write(&m, 0xFF90, GIME_INIT0_MMUEN);
    bus_write(&m, 0xFFA0, 0xC1);
    CHECK(block0() == 0x01, "512 KB: $C1 is block %02X", block0());
    bus_write(&m, 0xFF9B, 0x03);
    CHECK(m.ext.vbase == 0, "512 KB: $FF9B moved the picture");
    /* 128 KB: the low four bits still. */
    build(128);
    bus_write(&m, 0xFF90, GIME_INIT0_MMUEN);
    bus_write(&m, 0xFFA0, 0xF1);
    CHECK((unsigned)coco3_ram_index(&m, 0x0000) == 0x01u << 13, "128 KB: $F1 at %X",
          (unsigned)coco3_ram_index(&m, 0x0000));

    /* The picture from the 512 KB $FF9B names: a GIME text mode at $0000,
     * a character a byte. */
    build(2048);
    ram[0x000000] = 'A';
    ram[0x080000] = 'B';
    ram[0x180000] = 'D';
    bus_write(&m, 0xFF98, 0x00);
    bus_write(&m, 0xFF99, 0x00);
    bus_write(&m, 0xFF9D, 0x00);
    bus_write(&m, 0xFF9E, 0x00);
    char row[100];
    CHECK(coco3_text_row(&m, 0, row, sizeof row) && row[0] == 'A', "$FF9B = 0: '%s'", row);
    bus_write(&m, 0xFF9B, 0x03);
    CHECK(coco3_text_row(&m, 0, row, sizeof row) && row[0] == 'D', "$FF9B = 3: '%s'", row);
    bus_write(&m, 0xFF9B, 0x01);
    CHECK(coco3_text_row(&m, 0, row, sizeof row) && row[0] == 'B', "$FF9B = 1: '%s'", row);
    /* Control: in 1 MB $FF9B's bit 1 is not wired. */
    build(1024);
    ram[0x000000] = 'A';
    ram[0x080000] = 'B';
    bus_write(&m, 0xFF98, 0x00);
    bus_write(&m, 0xFF99, 0x00);
    bus_write(&m, 0xFF9B, 0x03);
    CHECK(coco3_text_row(&m, 0, row, sizeof row) && row[0] == 'B', "1 MB, $FF9B = 3: '%s'", row);

    /* The frame caught from the same 512 KB: a line starting in one
     * block, one whose 256 bytes cross into the next, and one that wraps
     * from the 512 KB's end to its start, as the GIME's 19 bits do; and
     * one whose horizontal offset carries it round its 256 bytes. */
    static const uint32_t starts[] = { 0x0000u, 0x1FF8u, 0x7FFF8u, 0x0000u };
    static const uint8_t hoff[] = { 0x00u, 0x00u, 0x00u, 0xF8u };
    for (unsigned s = 0; s < 4u; s++) {
        build(2048);
        uint32_t y = starts[s];
        for (unsigned k = 0; k < 32u; k++) {
            uint32_t a = y + ((hoff[s] * 2u + k) & 0xFFu);
            ram[a & 0x7FFFFu] = 'a';
            ram[0x180000u + (a & 0x7FFFFu)] = (uint8_t)('A' + k % 26u);
            ram[0x180000u + ((y + 0x100u + k) & 0x7FFFFu)] = 'b';
        }
        bus_write(&m, 0xFF90, GIME_INIT0_MMUEN);
        bus_write(&m, 0xFF9F, hoff[s]);
        bus_write(&m, 0xFF98, 0x00);
        bus_write(&m, 0xFF99, 0x00);
        bus_write(&m, 0xFF9D, (uint8_t)(y >> 11));
        bus_write(&m, 0xFF9E, (uint8_t)(y >> 3));
        bus_write(&m, 0xFF9B, 0x03);
        static video_frame_t f;
        coco3_set_frame(&m, &f);
        coco3_run_field(&m);
        coco3_run_field(&m);
        const video_line_t *l = NULL;
        for (unsigned r = 0; r < f.lines && !l; r++)
            if (f.line[r].kind == VIDEO_ACTIVE && f.line[r].nbytes) l = &f.line[r];
        CHECK(l != NULL, "Y $%05X: no active line", (unsigned)y);
        bool same = true;
        for (unsigned k = 0; k < 32u && k < l->nbytes; k++)
            same = same && l->data[k] == (uint8_t)('A' + k % 26u);
        CHECK(same, "Y $%05X: the frame's line not from $FF9B's 512 KB: %.8s", (unsigned)y,
              (const char *)l->data);
        coco3_set_frame(&m, NULL);
    }

    /* A copy places its blocks in its own RAM. */
    build(2048);
    bus_write(&m, 0xFF90, GIME_INIT0_MMUEN);
    bus_write(&m, 0xFFA0, 0xC1);
    bus_write(&m, 0x0010, 0x77);
    static coco3_t c;
    static uint8_t ram2[COCO3_RAM_MAX];
    c.ram = ram2;
    coco3_copy(&c, &m);
    bus_write(&c, 0x0010, 0x11);
    CHECK(bus_read(&m, 0x0010) == 0x77 && ram2[0xC1u << 13 | 0x10] == 0x11,
          "the copy's block $C1 is the original's");
    return 0;
}

int main(void) {
    if (test_decode()) return 1;
    if (test_writes()) return 1;
    if (test_map()) return 1;
    if (test_ext()) return 1;
    TEST_DONE();
}
