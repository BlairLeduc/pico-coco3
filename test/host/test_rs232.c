/* test_rs232.c — the Deluxe RS-232 Program Pak in a CoCo 3 (cart.h,
 * acia6551.h, design.md §6 M14; CoCo §12.11): its 6551 at $FF68-$FF6B,
 * its /IRQ on the CART line to PIA1 CB1 and the GIME's EI0, and the
 * port's rings. pico-coco's test_rs232 on the CoCo 3, with a ROM of the
 * test's own in place of Super Extended BASIC, no ROM from the card. The
 * ROM's first 16 KB is at $8000 after RESET (gime.h), its vectors at
 * $FFF0:
 *
 *   reset   the 6551 at 9600 baud, 8N1, DTR on and its receiver's
 *           interrupt; then the CART line's path to FIRQ, by `path`:
 *           PIA1 CB1 enabled on a falling edge (pico-coco's, and
 *           NitrOS-9's sc6551 on a CoCo 1 or 2), or the GIME's EI0 in
 *           FIRQENR with INIT0's FEN; FIRQ unmasked; then a loop
 *   FIRQ    the status read (IRQ cleared), and with RDRF the character
 *           read, sent back and counted at $0400; PIA1 port B and the
 *           GIME's FIRQENR read (their flags cleared); RTI
 *
 * or, `path` none, neither enable: the 6551's line waits low for a
 * FIRQENR write, which latches EI0 from its level at once.
 *
 * Checked: on either path, every character from the line comes back, in
 * order, each by the FIRQ, no faster than the line's rate; the pak in a
 * Multi-Pak slot other than CTS raises nothing, as the Multi-Pak takes
 * CART from the CTS slot alone, and its interrupt arrives once $FF7F
 * selects it, on either path; a save state taken with characters in
 * flight runs on alike in another machine, and one taken without a pak
 * will not load into one with it; RESET clears the chip. With the pak's
 * ROM in roms/ (rs232.rom), it is known by its SHA-1 and its slot becomes
 * the pak; and with Super Extended BASIC, its program, EXEC &HC000, shows
 * its menu, and its terminal at 300 baud shows a line from the host and
 * sends the keys typed.
 *
 * Planted one at a time in pico-coco (2026-11-25), each failed: CART
 * taken from the pak in any slot, not the CTS slot alone; the receive
 * ring left out of the save state; RESET not reaching the 6551. And
 * here (design.md §6 M14), each failed the GIME's path alone: EI0 not
 * latched as the line falls (coco3_cart_line); cart_q dropping the
 * 6551's level from the GIME's `il`, which a FIRQENR write enabling EI0
 * with the line low then misses.
 */
#include <stdio.h>
#include <string.h>

#include "bus.h"
#include "coco3.h"
#include "guest3.h"
#include "snap_util.h"
#include "test_util.h"

static coco3_t s_m, s_n;
static uint8_t s_ram_m[COCO3_RAM_MAX], s_ram_n[COCO3_RAM_MAX];
static uint8_t s_rom[COCO3_ROM_SIZE];
static mem_t s_snap;

enum { PATH_PIA, PATH_GIME, PATH_NONE };

static void rom_put(uint16_t at, const uint8_t *b, size_t n) {
    memcpy(&s_rom[at - 0x8000u], b, n);
}

/* The ROM for a path: the reset's set-up differs in its CART line's
 * enables alone. */
static void make_rom(unsigned path) {
    static const uint8_t reset[] = {
        0x10, 0xCE, 0x7F, 0x00,       /* LDS  #$7F00                       */
        0x86, 0x1E, 0xB7, 0xFF, 0x6B, /* LDA  #$1E; STA $FF6B   9600 8N1    */
        0x86, 0x09, 0xB7, 0xFF, 0x6A, /* LDA  #$09; STA $FF6A   DTR, RX IRQ */
    };
    static const uint8_t pia[] = {
        0x86, 0x05, 0xB7, 0xFF, 0x23, /* LDA  #$05; STA $FF23   CB1 IRQ, fall */
    };
    static const uint8_t gime[] = {
        0x86, 0x04, 0xB7, 0xFF, 0x23, /* LDA  #$04; STA $FF23   CB1 off      */
        0x86, 0x01, 0xB7, 0xFF, 0x93, /* LDA  #$01; STA $FF93   FIRQENR: EI0 */
        0x86, 0x10, 0xB7, 0xFF, 0x90, /* LDA  #$10; STA $FF90   INIT0: FEN   */
    };
    static const uint8_t run[] = {
        0x1C, 0xAF,                   /* ANDCC #$AF                        */
        0x20, 0xFE,                   /* BRA  *                            */
    };
    static const uint8_t firq[] = {
        0x34, 0x02,                   /* PSHS A                            */
        0xB6, 0xFF, 0x69,             /* LDA  $FF69                        */
        0x85, 0x08,                   /* BITA #$08                         */
        0x27, 0x09,                   /* BEQ  done                         */
        0xB6, 0xFF, 0x68,             /* LDA  $FF68                        */
        0xB7, 0xFF, 0x68,             /* STA  $FF68                        */
        0x7C, 0x04, 0x00,             /* INC  $0400                        */
        0xB6, 0xFF, 0x22,             /* done: LDA $FF22                   */
        0xB6, 0xFF, 0x93,             /* LDA  $FF93                        */
        0x35, 0x02,                   /* PULS A                            */
        0x3B,                         /* RTI                               */
    };
    memset(s_rom, 0x12, sizeof s_rom);   /* NOPs */
    uint16_t at = 0x8000u;
    rom_put(at, reset, sizeof reset);
    at = (uint16_t)(at + sizeof reset);
    if (path == PATH_PIA) {
        rom_put(at, pia, sizeof pia);
        at = (uint16_t)(at + sizeof pia);
    } else if (path == PATH_GIME) {
        rom_put(at, gime, sizeof gime);
        at = (uint16_t)(at + sizeof gime);
    }
    rom_put(at, run, sizeof run);
    rom_put(0x8040, firq, sizeof firq);
    /* The vectors, from the ROM's last bytes whatever the map (coco3.c). */
    s_rom[0x7FF6] = 0x80; s_rom[0x7FF7] = 0x40;
    s_rom[0x7FFE] = 0x80; s_rom[0x7FFF] = 0x00;
}

/* A CoCo 3 with the pak alone in the port, or in slot `pak` of a
 * Multi-Pak whose switch is at `sw`. */
static void build(coco3_t *m, uint8_t *ram, bool mpi, unsigned pak, unsigned sw) {
    coco3_config_t cfg;
    coco3_config_default(&cfg);
    if (mpi) {
        cfg.cart = CART_MPI;
        cfg.mpi_switch = (uint8_t)sw;
        cfg.slot[pak] = CART_RS232;
    } else {
        cfg.cart = CART_RS232;
    }
    coco3_init(m, &cfg, ram);
    coco3_load_rom(m, s_rom, sizeof s_rom);
    coco3_power_on(m);
}

static void fields(coco3_t *m, int n) {
    for (int i = 0; i < n; i++) (void)coco3_run_field(m);
}

static uint8_t count(coco3_t *m) { return bus_read(m, 0x0400); }

static int take(coco3_t *m, uint8_t *out, int max) {
    int n = 0, c;
    while (n < max && (c = coco3_serial_get(m)) >= 0) out[n++] = (uint8_t)c;
    return n;
}

static const char k_msg[] = "THE QUICK BROWN FOX, 0123456789!";

static int test_echo(unsigned path) {
    const char *how = path == PATH_PIA ? "PIA1 CB1" : "the GIME's EI0";
    make_rom(path);
    build(&s_m, s_ram_m, false, 0, 0);
    fields(&s_m, 2);
    CHECK(coco3_serial(&s_m) != NULL, "no 6551");
    CHECK(coco3_serial(&s_m)->command == 0x09 && coco3_serial(&s_m)->control == 0x1E,
          "the program did not set the 6551 up: %02X %02X", coco3_serial(&s_m)->command,
          coco3_serial(&s_m)->control);
    CHECK(count(&s_m) == 0, "%s: a FIRQ before a character", how);
    size_t n = strlen(k_msg);
    uint64_t t0 = coco3_ticks(&s_m);
    for (size_t i = 0; i < n; i++) CHECK(coco3_serial_put(&s_m, (uint8_t)k_msg[i]), "put %zu", i);
    /* 32 characters at 9600 baud, ten bits each: 33 ms, two fields. */
    uint64_t need = (uint64_t)n * 10u * COCO3_TICK_HZ / 9600u;
    uint8_t got[64];
    int k = 0;
    while (coco3_ticks(&s_m) - t0 < need - COCO3_FIELD_TICKS / 2u) {
        (void)coco3_run(&s_m, COCO3_FIELD_TICKS / 4u);
        k += take(&s_m, got + k, (int)sizeof got - k);
    }
    CHECK(k < (int)n, "%s: %d characters back in %llu ticks, faster than the line", how, k,
          (unsigned long long)(coco3_ticks(&s_m) - t0));
    fields(&s_m, 4);
    k += take(&s_m, got + k, (int)sizeof got - k);
    CHECK(k == (int)n && memcmp(got, k_msg, n) == 0, "%s: %d characters back: %.*s", how, k, k,
          (const char *)got);
    CHECK(count(&s_m) == n, "%s: %u FIRQs counted, not %zu", how, count(&s_m), n);
    CHECK(!s_m.port.cart_low && !acia_irq(coco3_serial(&s_m)), "%s: CART left low", how);
    printf("%s: %zu characters echoed by the FIRQ, no faster than 9600 baud\n", how, n);
    return 0;
}

static int test_mpi_cts(unsigned path) {
    const char *how = path == PATH_PIA ? "PIA1 CB1" : "the GIME's EI0";
    make_rom(path);
    /* The pak in slot 2 (index 1), the switch at slot 1: its interrupt
     * does not reach the CART line. */
    build(&s_m, s_ram_m, true, 1, 0);
    fields(&s_m, 2);
    coco3_serial_put(&s_m, 'Z');
    fields(&s_m, 2);
    CHECK(count(&s_m) == 0, "%s: a FIRQ from a slot other than CTS", how);
    CHECK(coco3_serial(&s_m)->status & ACIA_SR_RDRF, "the character not received");
    CHECK(acia_irq(coco3_serial(&s_m)) && !s_m.port.cart_low, "the pak's IRQ: %d, CART %d",
          acia_irq(coco3_serial(&s_m)), s_m.port.cart_low);
    /* $FF7F's CTS to slot 2: its line, low, reaches CB1 as an edge and
     * the GIME's EI0 as asserted. */
    bus_write(&s_m, 0xFF7F, 0x11);
    fields(&s_m, 1);
    CHECK(count(&s_m) == 1, "%s: no FIRQ once the pak was selected: %u", how, count(&s_m));
    CHECK(coco3_serial_get(&s_m) == 'Z', "the character not echoed");
    /* And with the switch at its slot from the start. */
    build(&s_m, s_ram_m, true, 1, 1);
    fields(&s_m, 2);
    coco3_serial_put(&s_m, 'Y');
    fields(&s_m, 2);
    CHECK(count(&s_m) == 1 && coco3_serial_get(&s_m) == 'Y', "%s: the switch's slot: no echo", how);
    return 0;
}

/* An enable written while the line is low (gime.h): FIRQENR latches EI0
 * at once from the level the GIME keeps, even after a read of PIA1's
 * port B, which looks at the CART line's Q again (cart_q). With no path
 * enabled by the ROM, the 6551's interrupt waits on the line. */
static int test_enable_low(void) {
    make_rom(PATH_NONE);
    build(&s_m, s_ram_m, false, 0, 0);
    fields(&s_m, 2);
    coco3_serial_put(&s_m, 'L');
    fields(&s_m, 2);
    CHECK(s_m.port.cart_low && !(s_m.gime.firq & GIME_INT_EI0), "the line not low, or EI0 latched unasked");
    (void)bus_read(&s_m, 0xFF22);
    bus_write(&s_m, 0xFF93, GIME_INT_EI0);
    CHECK(s_m.gime.firq & GIME_INT_EI0, "FIRQENR's enable missed the line held low");
    (void)bus_read(&s_m, 0xFF93);
    CHECK(!(s_m.gime.firq & GIME_INT_EI0), "the read of FIRQENR did not clear EI0");
    return 0;
}

static int test_snapshot(void) {
    make_rom(PATH_GIME);
    build(&s_m, s_ram_m, false, 0, 0);
    fields(&s_m, 2);
    for (size_t i = 0; i < strlen(k_msg); i++) coco3_serial_put(&s_m, (uint8_t)k_msg[i]);
    (void)coco3_run_field(&s_m);   /* half the characters in flight */
    CHECK(s_m.port.acia.rx.head != s_m.port.acia.rx.tail, "nothing left in flight");
    CHECK(mem_save(&s_snap, &s_m, NULL) == SNAP_OK, "save");
    coco3_t *saved = &s_n;
    s_n.ram = s_ram_n;   /* coco3_copy keeps dst's RAM */
    coco3_copy(saved, &s_m);
    /* Into a machine doing something else: the pak's, run further. */
    build(&s_m, s_ram_m, false, 0, 0);
    fields(&s_m, 9);
    coco3_serial_put(&s_m, '#');
    CHECK(mem_check(&s_snap, &s_m, NULL, NULL) == SNAP_OK, "check");
    CHECK(mem_load(&s_snap, &s_m) == SNAP_OK, "load");
    CHECK(snap_same(saved, &s_m, "straight after"), "not the saved machine");
    fields(saved, 3);
    fields(&s_m, 3);
    CHECK(snap_same(saved, &s_m, "three fields on"), "the two parted");
    uint8_t a[64], b[64];
    int na = take(saved, a, 64), nb = take(&s_m, b, 64);
    CHECK(na == nb && memcmp(a, b, (size_t)na) == 0, "the characters sent after differ");
    /* A state with no pak will not load into a machine with one, nor the
     * reverse. */
    coco3_config_t cfg;
    coco3_config_default(&cfg);
    coco3_init(&s_n, &cfg, s_ram_n);
    coco3_load_rom(&s_n, s_rom, sizeof s_rom);
    coco3_power_on(&s_n);
    fields(&s_n, 2);
    CHECK(mem_check(&s_snap, &s_n, NULL, NULL) == SNAP_OTHER_MACHINE, "the pak's state into a CoCo 3 without one");
    CHECK(mem_save(&s_snap, &s_n, NULL) == SNAP_OK, "save without a pak");
    CHECK(mem_check(&s_snap, &s_m, NULL, NULL) == SNAP_OTHER_MACHINE, "a state without a pak into one with it");
    /* An event far from the state's time is refused: the 6551's due
     * moved an hour on. Its section follows the state's and the SSC's;
     * after its byte 0, six registers, tx_busy, tx_shift, tx_end,
     * tx_next, rx_busy, rx_shift and rx_end come before the due. */
    CHECK(mem_save(&s_snap, &s_m, NULL) == SNAP_OK, "save again");
    unsigned at = SNAP_HEADER_LEN + SNAP_STATE_LEN + SNAP_SSC_LEN + 1u + 6u + 1u + 1u + 8u + 8u +
                  1u + 1u + 8u + 7u;
    s_snap.buf[at] ^= 0x01u;   /* the due's top byte */
    mem_recrc(&s_snap);
    CHECK(mem_check(&s_snap, &s_m, NULL, NULL) == SNAP_NOT_SNAPSHOT, "a 6551 due far off accepted");
    return 0;
}

static int test_reset(void) {
    make_rom(PATH_PIA);
    build(&s_m, s_ram_m, false, 0, 0);
    fields(&s_m, 2);
    coco3_serial_put(&s_m, 'Q');
    (void)coco3_run(&s_m, 100);
    coco3_reset(&s_m);
    const acia_t *a = coco3_serial(&s_m);
    CHECK(a->status == ACIA_SR_TDRE && a->command == 0 && a->control == 0, "RESET left the 6551 %02X %02X %02X",
          a->status, a->command, a->control);
    CHECK(!s_m.port.cart_low && s_m.pia1.b.c1, "RESET left CART low");
    return 0;
}

static int test_rom(void) {
    const uint8_t *pak = guest3_find_image(CART_IMG_RS232);
    const char *dir;
    const uint8_t *rom = guest3_find_rom(&dir);
    if (!pak) {
        printf("rs232.rom not in %s: its SHA-1 not checked (skipped)\n", dir);
        return 0;
    }
    coco3_config_t cfg;
    coco3_config_default(&cfg);
    coco3_init(&s_m, &cfg, s_ram_m);
    CHECK(coco3_load_cart(&s_m, pak, cart_images[CART_IMG_RS232].size), "the ROM");
    CHECK(s_m.port.slot[0].kind == CART_RS232 && s_m.port.rs232_slot == 0 && !s_m.port.slot[0].autostart,
          "the pak's ROM not known: kind %d", (int)s_m.port.slot[0].kind);
    if (!rom) {
        printf("no Super Extended BASIC in %s: the pak's program not run (skipped)\n", dir);
        return 0;
    }
    /* Its program, from Super Extended BASIC: EXEC &HC000, its menu,
     * BREAK to its terminal, 300 baud 8N1 as it starts; a line from the
     * host shown, and keys typed sent. */
    static guest3_t g;
    coco3_init(&g.m, &cfg, g.ram);
    coco3_load_rom(&g.m, rom, COCO3_ROM_SIZE);
    coco3_load_cart(&g.m, pak, cart_images[CART_IMG_RS232].size);
    coco3_power_on(&g.m);
    keymatrix_init(&g.k);
    g.after_field = NULL;
    CHECK(guest3_boot(&g, 300), "Super Extended BASIC did not start beside the pak");
    guest3_type(&g, "EXEC &HC000\r");
    guest3_fields(&g, 60);
    CHECK(guest3_find_row(&g.m, "DELUXE RS-232 PROGRAM PAK", 0) >= 0 &&
          guest3_find_row(&g.m, "B: BAUD RATE: 300", 0) >= 0, "the pak's menu");
    guest3_press(&g, PICOCALC_KEY_ESC, false);   /* BREAK */
    guest3_fields(&g, 30);
    const acia_t *a = coco3_serial(&g.m);
    CHECK(a->control == 0x16 && a->command == 0x09 && acia_baud(a) == 300u,
          "the terminal's 6551: control %02X command %02X", a->control, a->command);
    for (const char *p = "HELLO FROM THE HOST\r"; *p; p++) {
        CHECK(coco3_serial_put(&g.m, (uint8_t)*p), "put");
        guest3_fields(&g, 1);
    }
    guest3_fields(&g, 20);
    CHECK(guest3_find_row(&g.m, "HELLO FROM THE HOST", 0) >= 0, "the host's line not shown");
    guest3_type(&g, "hi pak");
    guest3_fields(&g, 30);
    char out[64];
    int n = 0, c;
    while ((c = coco3_serial_get(&g.m)) >= 0 && n < (int)sizeof out - 1) out[n++] = (char)c;
    out[n] = 0;
    CHECK(!strcmp(out, "HI PAK"), "the terminal sent \"%s\"", out);
    printf("the pak's program: its menu, its terminal at 300 baud, a line each way\n");
    return 0;
}

int main(void) {
    for (unsigned path = PATH_PIA; path <= PATH_GIME; path++) {
        if (test_echo(path)) return 1;
        if (test_mpi_cts(path)) return 1;
    }
    if (test_enable_low()) return 1;
    if (test_snapshot()) return 1;
    if (test_reset()) return 1;
    if (test_rom()) return 1;
    TEST_DONE();
}
