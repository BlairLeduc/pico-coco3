/* test_gmc.c — the Games Master Cartridge in the port (cart.h, design.md
 * §6 M22): its banks, its chip on the sound bus, its save states, and its
 * ROMs read off the card by the board's own carts.c (card_sim). No ROM of
 * anybody's: each bank here holds its own number, and its page's. The chip
 * itself is held to XRoar's by test_sn76489_oracle.
 *
 *   - $FF40 chooses the bank at $C000, and at $8000 with the window at 32
 *     KB, wrapping at the ROM's size; RESET chooses bank 0; the pages are
 *     those a whole map would give, and RAM and BASIC's ROM stay put.
 *   - $FF41 sounds: a tone's pitch by its crossings, through the
 *     multiplexer's cartridge input alone (the control has it on the DAC),
 *     and a fast tone's attenuator plays a wave as a DAC would.
 *   - Beside a Symphony 12, whose sound is not the multiplexer's, the two
 *     together are the sum of each alone, through writes to both and
 *     changes of the CPU's speed; and so with a Speech/Sound Cartridge
 *     heard and this one sounding unheard.
 *   - Without a Games Master Cartridge neither address does anything; in a
 *     Multi-Pak only its own slot's SCS reaches it.
 *   - One in the port at most, and only with memory for its ROM.
 *   - A state taken in a tune goes on alike in another machine; another
 *     ROM, a bank past the ROM's end and the kind in a version 4 file are
 *     refused.
 *   - Off the card: by "gmc:" and by its size alone, beside another
 *     cartridge in a Multi-Pak, and why one will not load.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sdc_host.h"
#include "snap_util.h"
#include "test_util.h"

static uint8_t s_ram[COCO3_RAM_MAX], s_ram2[COCO3_RAM_MAX];
static uint8_t s_banks[COCO3_BANKED_MAX], s_banks2[COCO3_BANKED_MAX];
static uint8_t s_rom[COCO3_BANKED_MAX + 1u];
static coco3_t s_m2;
static mem_t   s_file;

/* Byte 0 of each page the bank and byte 1 the page within it. */
static void fill_rom(void) {
    for (uint32_t i = 0; i < sizeof s_rom; i++) s_rom[i] = (uint8_t)(i * 31u >> 3);
    for (uint32_t p = 0; p < COCO3_BANKED_MAX / 256u; p++) {
        s_rom[p * 256u] = (uint8_t)(p / 64u);
        s_rom[p * 256u + 1u] = (uint8_t)(p % 64u);
    }
}

/* A program at $C000 of nothing: BRA *. Its bank and page after it. */
static void build(coco3_t *m, uint8_t *ram, uint8_t *banks, const cart_kind_t slot[4], unsigned at,
                  size_t len) {
    static uint8_t basic[COCO3_ROM_SIZE];
    memset(basic, 0x12, sizeof basic);
    basic[0x0000] = 0x20, basic[0x0001] = 0xFE;           /* $8000 BRA * */
    basic[COCO3_ROM_SIZE - 2u] = 0x80;                    /* RESET       */
    coco3_config_t cfg;
    coco3_config_default(&cfg);
    cfg.banks = banks;
    if (slot) {
        cfg.cart = CART_MPI;
        cfg.mpi_switch = (uint8_t)at;
        memcpy(cfg.slot, slot, sizeof cfg.slot);
    }
    coco3_init(m, &cfg, ram);
    m->pcm.dc_block = false;
    coco3_load_rom(m, basic, sizeof basic);
    if (len && !coco3_load_slot_rom(m, slot ? at : 0, s_rom, len)) fprintf(stderr, "the ROM was refused\n");
    coco3_power_on(m);
}

/* The bank and page shown at address a, or -1 where they are not a page's. */
static int shown(uint16_t a) {
    return bus_read(&s_m, a) << 8 | bus_read(&s_m, (uint16_t)(a + 1u));
}

/* Every page where a whole map puts it. */
static bool map_whole(void) {
    static page_t was[COCO3_PAGE_COUNT];
    memcpy(was, s_m.page, sizeof was);
    coco3_cart_selected(&s_m);
    return !memcmp(was, s_m.page, sizeof was);
}

static int test_banks(void) {
    static const size_t len[] = { 0x10000u, 0x20000u, 0x40000u, 0x8001u };
    for (unsigned i = 0; i < 4u; i++) {
        build(&s_m, s_ram, s_banks, NULL, 0, len[i]);
        unsigned banks = cart_banked_room(len[i]) / COCO3_BANK_ROM;
        CHECK(banks == (i == 3u ? 4u : len[i] / COCO3_BANK_ROM), "%zu bytes: %u banks", len[i], banks);
        CHECK(s_m.port.slot[0].kind == CART_GMC && cart_on_q(&s_m.port) && s_m.port.pool_used == 0,
              "%zu bytes: kind %d", len[i], (int)s_m.port.slot[0].kind);
        bus_write(&s_m, 0xFF90, 0x04);   /* MC2, as BASIC has it */
        for (unsigned v = 0; v < 256u; v += 5u) {
            unsigned b = v & (banks - 1u);
            bus_write(&s_m, 0xFF40, (uint8_t)v);
            bool in = (b + 1u) * COCO3_BANK_ROM <= len[i];
            if (in) {
                CHECK(shown(0xC000) == (int)(b << 8), "bank $%02X: %04X", v, shown(0xC000));
                CHECK(shown(0xFD00) == (int)(b << 8 | 0x3D), "bank $%02X's page $3D: %04X", v, shown(0xFD00));
            } else if (b * COCO3_BANK_ROM > len[i]) {
                CHECK(shown(0xC000) == 0xFFFF, "past the image: %04X", shown(0xC000));
            }
            CHECK(map_whole(), "bank $%02X: a page is not a whole map's", v);
        }
        CHECK(bus_read(&s_m, 0x8000) == 0x20, "BASIC's ROM went");
    }
    build(&s_m, s_ram, s_banks, NULL, 0, 0x20000u);
    bus_write(&s_m, 0xFF90, 0x04);
    /* The odd address is not the bank's; A0 alone is decoded. */
    bus_write(&s_m, 0xFF40, 3);
    bus_write(&s_m, 0xFF41, 0x9F);
    CHECK(shown(0xC000) == 0x300, "$FF41 moved the bank: %04X", shown(0xC000));
    bus_write(&s_m, 0xFF5E, 6);
    CHECK(shown(0xC000) == 0x600, "$FF5E: %04X", shown(0xC000));
    coco3_run(&s_m, 200u);
    bus_write(&s_m, 0xFF5F, 0x9C);
    CHECK(s_m.port.psg.reg[1] == 12u && shown(0xC000) == 0x600, "$FF5F: attenuation %u", s_m.port.psg.reg[1]);
    /* 32 KB of window: the bank in both halves. And under the MMU. */
    bus_write(&s_m, 0xFF90, 0x07);
    CHECK(shown(0x8000) == 0x600 && shown(0xBF00) == 0x63F && shown(0xC000) == 0x600,
          "32 KB: %04X, %04X", shown(0x8000), shown(0xC000));
    for (unsigned s = 0; s < 8u; s++) bus_write(&s_m, (uint16_t)(0xFFA0u + s), 0x38u + s);
    bus_write(&s_m, 0xFFA2, 0x3E);
    bus_write(&s_m, 0xFF90, 0x44);
    bus_write(&s_m, 0xFF40, 5);
    CHECK(shown(0x4000) == 0x500 && map_whole(), "bank $3E in slot 2: %04X", shown(0x4000));
    coco3_reset(&s_m);
    CHECK(shown(0xC000) == 0, "RESET left bank %u", s_m.port.bank);

    /* $FF40 is SCS only with MC2. */
    bus_write(&s_m, 0xFF90, 0x00);
    bus_write(&s_m, 0xFF40, 2);
    CHECK(shown(0xC000) == 0, "$FF40 without MC2");
    /* The control: a ROM pak has no banks. */
    build(&s_m, s_ram, s_banks, NULL, 0, 0x8000u);
    bus_write(&s_m, 0xFF90, 0x04);
    int was = shown(0xC000);
    bus_write(&s_m, 0xFF40, 1);
    CHECK(s_m.port.slot[0].kind == CART_ROM && shown(0xC000) == was, "a 32 KB ROM pak changed banks");
    return 0;
}

/* ---- the sound ----------------------------------------------------------- */

#define SAMPLES 40000u
static int16_t s_pcm[SAMPLES], s_pcm2[SAMPLES];

static size_t fields(coco3_t *m, unsigned n, int16_t *out) {
    size_t got = 0;
    for (unsigned f = 0; f < n; f++) {
        coco3_run_field(m);
        got += coco3_audio_drain(m, out + got, SAMPLES - got);
    }
    return got;
}

/* The multiplexer to source `src` (the DAC 0, the cartridge 2), and on. */
static void mux(coco3_t *m, unsigned src) {
    bus_write(m, 0xFF01, src & 1u ? 0x3C : 0x34);
    bus_write(m, 0xFF03, src & 2u ? 0x3C : 0x34);
    bus_write(m, 0xFF23, 0x3C);
}

/* A byte to the chip, and time for it to be ready again. */
static void psg(coco3_t *m, uint8_t v) {
    bus_write(m, 0xFF41, v);
    coco3_run(m, 200u);
}

static void tone(coco3_t *m, unsigned c, unsigned period, unsigned atten) {
    psg(m, (uint8_t)(0x80u | c << 5 | (period & 15u)));
    psg(m, (uint8_t)(period >> 4));
    psg(m, (uint8_t)(0x90u | c << 5 | atten));
}

static void hush(coco3_t *m) {
    for (unsigned c = 0; c < 4u; c++) psg(m, (uint8_t)(0x9Fu | c << 5));
}

static void spread(const int16_t *p, size_t n, int *lo, int *hi) {
    *lo = 32767, *hi = -32768;
    for (size_t i = 0; i < n; i++) {
        if (p[i] < *lo) *lo = p[i];
        if (p[i] > *hi) *hi = p[i];
    }
}

static int test_sound(void) {
    build(&s_m, s_ram, s_banks, NULL, 0, 0x10000u);
    bus_write(&s_m, 0xFF90, 0x04);
    mux(&s_m, 2);
    hush(&s_m);
    (void)fields(&s_m, 1, s_pcm);
    int lo, hi;
    size_t n = fields(&s_m, 4, s_pcm);
    spread(s_pcm, n, &lo, &hi);
    CHECK(lo == hi, "silence moves: %d to %d", lo, hi);

    /* Period 284 is 440.1 Hz: 60 fields' rises, half way up. */
    tone(&s_m, 0, 284, 0);
    (void)fields(&s_m, 1, s_pcm);
    n = fields(&s_m, 60, s_pcm);
    spread(s_pcm, n, &lo, &hi);
    unsigned rises = 0;
    for (size_t i = 1; i < n; i++) rises += s_pcm[i - 1] < (lo + hi) / 2 && s_pcm[i] >= (lo + hi) / 2;
    double secs = 60.0 * COCO3_FIELD_TICKS / COCO3_TICK_HZ, hz = rises / secs;
    printf("period 284: %.1f Hz, a quarter of the scale %d high\n", hz, hi - lo);
    CHECK(hz > 438.5 && hz < 441.5, "%.1f Hz", hz);
    CHECK(abs(hi - lo - PCM_FULL_SCALE / 4) < 20, "the swing %d, not a quarter of %d", hi - lo, PCM_FULL_SCALE);
    int loud = hi - lo;
    psg(&s_m, 0x95);   /* 10 dB down */
    (void)fields(&s_m, 1, s_pcm);
    n = fields(&s_m, 4, s_pcm);
    spread(s_pcm, n, &lo, &hi);
    CHECK(abs((hi - lo) * 1000 / loud - 316) < 4, "10 dB down is %d of %d", hi - lo, loud);

    /* The controls: the multiplexer on the DAC, and on the input nothing
     * is wired to, the chip still sounding. */
    psg(&s_m, 0x90);
    for (unsigned src = 0; src < 4u; src += 3u) {
        mux(&s_m, src);
        (void)fields(&s_m, 1, s_pcm);
        n = fields(&s_m, 4, s_pcm);
        spread(s_pcm, n, &lo, &hi);
        CHECK(lo == hi, "heard through source %u: %d to %d", src, lo, hi);
    }

    /* A tone past hearing is its mean, and its attenuator a DAC. */
    mux(&s_m, 2);
    tone(&s_m, 0, 1, 0);
    (void)fields(&s_m, 1, s_pcm);
    n = fields(&s_m, 4, s_pcm);
    spread(s_pcm, n, &lo, &hi);
    int full = lo;
    CHECK(lo == hi, "125 kHz moves: %d to %d", lo, hi);
    psg(&s_m, 0x9F);
    (void)fields(&s_m, 1, s_pcm);
    n = fields(&s_m, 4, s_pcm);
    CHECK(abs(full - s_pcm[n - 1] - PCM_FULL_SCALE / 8) < 20, "its mean %d over silence", full - s_pcm[n - 1]);

    /* RESET leaves the chip sounding; a power-on does not leave its tone. */
    tone(&s_m, 0, 284, 0);
    coco3_reset(&s_m);
    CHECK(s_m.port.psg.reg[0] == 284u && s_m.port.psg.reg[1] == 0u, "RESET reached the chip");
    coco3_power_on(&s_m);
    CHECK(s_m.port.psg.reg[0] == 1u && s_m.port.psg.reg[1] == 4u, "a power-on did not");
    return 0;
}

static int test_port(void) {
    /* In slot 2 of a Multi-Pak, beside a ROM pak in slot 1. */
    const cart_kind_t kinds[4] = { CART_NONE, CART_GMC, CART_NONE, CART_NONE };
    build(&s_m, s_ram, s_banks, kinds, 1, 0x4000u);   /* a small one, its slot says */
    CHECK(s_m.port.slot[1].kind == CART_GMC && s_m.port.slot[1].rom, "slot 2's kind %d", (int)s_m.port.slot[1].kind);
    CHECK(coco3_load_slot_rom(&s_m, 1, s_rom, 0x20000u), "a larger ROM in its place");
    CHECK(coco3_load_slot_rom(&s_m, 0, s_rom + 0x4000, 0x2000u) && s_m.port.slot[0].kind == CART_ROM,
          "a ROM pak beside it");
    bus_write(&s_m, 0xFF90, 0x04);
    bus_write(&s_m, 0xFF40, 5);
    CHECK(shown(0xC000) == 0x500, "slot 2: %04X", shown(0xC000));
    bus_write(&s_m, 0xFF7F, 0x10);   /* CTS slot 2, SCS slot 1 */
    bus_write(&s_m, 0xFF40, 3);
    uint16_t reg = s_m.port.psg.reg[1];
    bus_write(&s_m, 0xFF41, 0x9F);
    CHECK(shown(0xC000) == 0x500 && s_m.port.psg.reg[1] == reg, "slot 1's SCS reached slot 2");
    bus_write(&s_m, 0xFF7F, 0x01);   /* and the other way about */
    bus_write(&s_m, 0xFF40, 2);
    CHECK(shown(0xC000) == 0x100, "slot 1's ROM: %04X", shown(0xC000));
    bus_write(&s_m, 0xFF7F, 0x11);
    CHECK(shown(0xC000) == 0x200, "the bank chosen while out of the window: %04X", shown(0xC000));

    /* One at most; and none in another kind's slot. */
    CHECK(!coco3_load_slot_rom(&s_m, 2, s_rom, 0x10000u), "a second one");
    CHECK(shown(0xC000) == 0x200, "the second's ROM went over the first's");
    coco3_cart_remove(&s_m, 1);
    CHECK(s_m.port.gmc_slot == -1 && s_m.port.slot[1].kind == CART_NONE && s_m.port.pool_used == 0x2000u,
          "taken out: slot %d, %u of the pool", s_m.port.gmc_slot, (unsigned)s_m.port.pool_used);
    CHECK(coco3_load_slot_rom(&s_m, 0, s_rom, 0x10000u) && s_m.port.gmc_slot == 0 && !s_m.port.pool_used,
          "one in the ROM pak's place");
    const cart_kind_t disk[4] = { CART_RSDOS, CART_GMC, CART_GMC, CART_NONE };
    build(&s_m, s_ram, s_banks, disk, 1, 0x4000u);
    CHECK(s_m.port.gmc_slot == 1 && s_m.port.slot[2].kind == CART_NONE, "two by the configuration");
    CHECK(!coco3_load_slot_rom(&s_m, 0, s_rom, 0x10000u), "64 KB for the disk controller");
    CHECK(!coco3_load_slot_rom(&s_m, 1, s_rom, COCO3_BANKED_MAX + 1u), "over 256 KB");
    build(&s_m, s_ram, NULL, NULL, 0, 0);
    CHECK(!coco3_load_cart(&s_m, s_rom, 0x10000u) && s_m.port.slot[0].kind == CART_NONE, "no memory for it");
    return 0;
}

/* ---- beside a Symphony 12 -------------------------------------------------- */

/* v into register r of the Symphony 12's first PSG (test_sym12). */
static void sym(coco3_t *m, unsigned r, uint8_t v) {
    bus_write(m, 0xFF60, (uint8_t)r);
    bus_write(m, 0xFF62, 3);
    bus_write(m, 0xFF62, 0);
    bus_write(m, 0xFF60, v);
    bus_write(m, 0xFF62, 2);
    bus_write(m, 0xFF62, 0);
}

/* v into register r of the Speech/Sound Cartridge's AY, at its own time. */
static void ay_reg(unsigned r, uint8_t v) {
    ay8912_t *a = &s_m.port.ssc.ay;
    ay8912_bus(a, AY_BUS_LATCH, (uint8_t)r, a->t);
    ay8912_bus(a, AY_BUS_INACTIVE, 0, a->t);
    ay8912_bus(a, AY_BUS_WRITE, v, a->t);
    ay8912_bus(a, AY_BUS_INACTIVE, 0, a->t);
}

/* 40 fields of both chips written at random ticks, the CPU's speed changed
 * among them; `on` bit 0 lets the Games Master Cartridge be heard and bit 1
 * the Symphony 12, the writes and their ticks the same whichever. With
 * `other` a Speech/Sound Cartridge has CTS, its AY played by hand, so the
 * Games Master Cartridge sounds unheard: bit 0 is that AY's then. */
static size_t both(unsigned on, bool other, int16_t *out) {
    const cart_kind_t k[4] = { CART_GMC, CART_SYM12, CART_SSC, CART_NONE };
    static const uint8_t none[TMS7000_ROM_SIZE > SP0256_ROM_SIZE ? TMS7000_ROM_SIZE : SP0256_ROM_SIZE];
    build(&s_m, s_ram, s_banks, k, 0, 0x10000u);
    if (other && !coco3_load_ssc_roms(&s_m, none, none)) return 0;
    if (other) coco3_reset(&s_m);   /* which starts its chips */
    bus_write(&s_m, 0xFF90, 0x04);
    if (other) bus_write(&s_m, 0xFF7F, 0x20);   /* CTS slot 3, SCS slot 1 */
    mux(&s_m, 2);
    hush(&s_m);
    bus_write(&s_m, 0xFF60, 0xFF);
    bus_write(&s_m, 0xFF61, 4);
    bus_write(&s_m, 0xFF62, 0xFF);
    bus_write(&s_m, 0xFF63, 4);
    bus_write(&s_m, 0xFF61, 0);
    bus_write(&s_m, 0xFF60, 0xFF);
    bus_write(&s_m, 0xFF61, 4);
    bus_write(&s_m, 0xFF63, 0);
    bus_write(&s_m, 0xFF62, 0xFF);
    bus_write(&s_m, 0xFF63, 4);
    sym(&s_m, 7, 0x3E);
    if (other) {
        cart_voices_run(&s_m, coco3_ticks(&s_m));
        ay_reg(7, 0x3E);
        ay_reg(0, 0x55);
        ay_reg(8, on & 1u ? 15u : 0u);
    }
    uint32_t r = 12345u;
    size_t n = 0;
    (void)fields(&s_m, 1, out);
    for (unsigned f = 0; f < 40u; f++) {
        for (unsigned i = 0; i < 6u; i++) {
            r = r * 1103515245u + 12345u;
            unsigned v = r >> 12;
            switch (i) {
            case 0: psg(&s_m, (uint8_t)(0x80u | (v & 15u))); psg(&s_m, (uint8_t)(4u + (v >> 4 & 15u))); break;
            case 1: psg(&s_m, (uint8_t)(0x90u | ((on & 1u) || other ? v & 7u : 15u))); break;
            case 2: sym(&s_m, 0, (uint8_t)(v | 0x40u)); break;
            case 3: sym(&s_m, 8, on & 2u ? (uint8_t)(8u + (v & 7u)) : 0u); break;
            default: bus_write(&s_m, i == 4u ? 0xFFD9 : 0xFFD8, 0); break;
            }
            coco3_run(&s_m, 200u + (v >> 8 & 0x3FFFu));
        }
        n += fields(&s_m, 1, out + n);
    }
    return n;
}

static int16_t s_x[4][SAMPLES];

static int test_beside(void) {
    for (unsigned other = 0; other < 2u; other++) {
        size_t n[4];
        for (unsigned on = 0; on < 4u; on++) n[on] = both(on, other != 0, s_x[on]);
        int worst = 0, lo, hi;
        for (unsigned on = 1; on < 3u; on++) {
            spread(s_x[on], n[on], &lo, &hi);
            CHECK(n[on] == n[0] && hi - lo > 2000, "chip %u alone: %d", on, hi - lo);
        }
        spread(s_x[0], n[0], &lo, &hi);
        CHECK(n[3] == n[0] && hi - lo < 4, "%zu samples, not %zu; silence moves %d", n[3], n[0], hi - lo);
        for (size_t i = 0; i < n[0]; i++) {
            int d = abs(s_x[3][i] - (s_x[1][i] + s_x[2][i] - s_x[0][i]));
            if (d > worst) worst = d;
        }
        printf("%s beside a Symphony 12: %zu samples, %d from the sum of the two alone\n",
               other ? "a Speech/Sound Cartridge, and ours unheard," : "ours", n[0], worst);
        /* Each of the four is rounded; a tick out of place is 25. */
        CHECK(worst <= 6, "together %d from the sum", worst);
    }
    return 0;
}

/* ---- save states ----------------------------------------------------------- */

static void put_version(unsigned v) {
    s_file.buf[8] = (uint8_t)v;
    uint32_t crc = snapshot_crc32(0, s_file.buf + SNAP_HEADER_LEN, s_file.len - SNAP_HEADER_LEN);
    for (unsigned i = 0; i < 4u; i++) s_file.buf[16 + i] = (uint8_t)(crc >> (8u * i));
}

static int test_state(void) {
    build(&s_m, s_ram, s_banks, NULL, 0, 0x20000u);
    bus_write(&s_m, 0xFF90, 0x04);
    mux(&s_m, 2);
    tone(&s_m, 0, 284, 2);
    tone(&s_m, 1, 97, 4);
    tone(&s_m, 2, 3, 8);
    psg(&s_m, 0xE7);
    psg(&s_m, 0xF1);
    bus_write(&s_m, 0xFF40, 7);
    (void)fields(&s_m, 5, s_pcm);
    coco3_run(&s_m, 12345u);
    bus_write(&s_m, 0xFF41, 0x93);   /* and not ready again yet */
    CHECK(mem_save(&s_file, &s_m, NULL) == SNAP_OK, "saved");

    build(&s_m2, s_ram2, s_banks2, NULL, 0, 0x20000u);
    (void)fields(&s_m2, 3, s_pcm2);
    snap_info_t info;
    CHECK(mem_check(&s_file, &s_m2, &info, NULL) == SNAP_OK && info.slot[0] == CART_GMC && info.slot_rom[0],
          "checked");
    CHECK(mem_load(&s_file, &s_m2) == SNAP_OK, "loaded");
    CHECK(s_m2.port.bank == 7u && cart_page(&s_m2, 0xC000) == s_banks2 + 7u * COCO3_BANK_ROM, "the bank");
    CHECK(snap_same(&s_m, &s_m2, "a tune, straight after"), "-");
    snap_sound_start(&s_m);
    size_t a = fields(&s_m, 30, s_pcm), b = fields(&s_m2, 30, s_pcm2);
    CHECK(snap_same(&s_m, &s_m2, "a tune, 30 fields on"), "-");
    CHECK(snap_same_sound(s_pcm, a, s_pcm2, b, "a tune"), "-");

    /* Another ROM, and none. */
    s_banks2[0x1FFFF] ^= 1u;
    CHECK(mem_check(&s_file, &s_m2, NULL, NULL) == SNAP_OTHER_MACHINE, "another ROM");
    s_banks2[0x1FFFF] ^= 1u;
    CHECK(mem_check(&s_file, &s_m2, NULL, NULL) == SNAP_OK, "its own again");
    build(&s_m2, s_ram2, s_banks2, NULL, 0, 0);
    CHECK(mem_check(&s_file, &s_m2, NULL, NULL) == SNAP_OTHER_MACHINE, "an empty port");
    build(&s_m2, s_ram2, s_banks2, NULL, 0, 0x20000u);
    put_version(4u);
    CHECK(mem_check(&s_file, &s_m2, NULL, NULL) == SNAP_NOT_SNAPSHOT, "in version 4");
    put_version(5u);
    CHECK(mem_check(&s_file, &s_m2, NULL, NULL) == SNAP_OK, "in version 5 again");

    /* What no chip holds, each alone. */
#define POISON(set, back, what) do { \
        set; \
        CHECK(mem_save(&s_file, &s_m, NULL) == SNAP_OK, "-"); \
        CHECK(mem_check(&s_file, &s_m2, NULL, NULL) == SNAP_NOT_SNAPSHOT, "%s was taken", what); \
        back; \
    } while (0)
    POISON(s_m.port.bank = 8u, s_m.port.bank = 7u, "a bank past the ROM's end");
    POISON(s_m.port.psg.left[1] += 2000u, s_m.port.psg.left[1] -= 2000u, "a counter past its period");
    uint16_t lfsr = s_m.port.psg.lfsr;
    POISON(s_m.port.psg.lfsr = 0u, s_m.port.psg.lfsr = lfsr, "an empty shift register");
    POISON(s_m.port.psg.at += 100000u, s_m.port.psg.at -= 100000u, "a chip ahead of its machine");
    CHECK(mem_save(&s_file, &s_m, NULL) == SNAP_OK && mem_check(&s_file, &s_m2, NULL, NULL) == SNAP_OK,
          "and without them");
    return 0;
}

/* ---- off the card ------------------------------------------------------------ */

static const char *port_of(const char *cart, const char *slot2, const char *slot4) {
    settings_t st;
    settings_default(&st);
    snprintf(st.cart, sizeof st.cart, "%s", cart);
    snprintf(st.slot[1], sizeof st.slot[1], "%s", slot2);
    snprintf(st.slot[3], sizeof st.slot[3], "%s", slot4);
    st.mpi_switch = 4;
    carts_from_settings(&g_boot.port, &st);
    (void)storage_mount();   /* as the boot has it */
    const char *why = carts_load(&g_boot.port, &g_boot.report);
    storage_unmount();
    coco3_config_t cfg;
    coco3_config_default(&cfg);
    port_power_on(s_ram, &cfg);
    bus_write(&s_m, 0xFF90, 0x04);
    return why;
}

static int test_card(void) {
    CHECK(card_sim_new() && card_sim_mkdir(CARTS_DIR), "no temporary folder");
    CHECK(card_sim_write(CARTS_DIR "/BIG.ROM", s_rom, 0x20000u), "-");
    CHECK(card_sim_write(CARTS_DIR "/SMALL.ROM", s_rom + 0x8000, 0x8000u), "-");
    CHECK(card_sim_write(CARTS_DIR "/ODD.ROM", s_rom, 0x9000u), "-");
    CHECK(card_sim_write(CARTS_DIR "/HUGE.ROM", s_rom, COCO3_BANKED_MAX + 1u), "-");
    g_cart_banks = s_banks;
    memset(&s_m, 0, sizeof s_m);

    const char *why = port_of("BIG.ROM", "", "");
    bus_write(&s_m, 0xFF40, 7);
    CHECK(!why && s_m.port.slot[0].kind == CART_GMC && shown(0xC000) == 0x700, "BIG.ROM: %s, %04X",
          why ? why : "in", shown(0xC000));
    why = port_of("GMC:SMALL.ROM", "", "");
    bus_write(&s_m, 0xFF40, 1);
    CHECK(!why && s_m.port.slot[0].kind == CART_GMC && shown(0xC000) == 0x300, "gmc:SMALL.ROM: %s, %04X",
          why ? why : "in", shown(0xC000));
    CHECK(!strcmp(carts_label("gmc:SMALL.ROM"), "SMALL.ROM"), "its label %s", carts_label("gmc:SMALL.ROM"));
    why = port_of("SMALL.ROM", "", "");
    CHECK(!why && s_m.port.slot[0].kind == CART_ROM && s_m.port.gmc_slot < 0, "SMALL.ROM alone: %s", why ? why : "in");
    why = port_of("ODD.ROM", "", "");
    bus_write(&s_m, 0xFF40, 3);
    CHECK(!why && shown(0xC000) == 0xFFFF, "ODD.ROM's bank 3: %s, %04X", why ? why : "in", shown(0xC000));

    why = port_of("mpi", "SMALL.ROM", "gmc:BIG.ROM");
    bus_write(&s_m, 0xFF40, 4);
    CHECK(!why && s_m.port.gmc_slot == 3 && s_m.port.pool_used == 0x8000u && shown(0xC000) == 0x400,
          "in a Multi-Pak: %s, slot %d", why ? why : "in", s_m.port.gmc_slot);
    bus_write(&s_m, 0xFF7F, 0x13);
    CHECK(shown(0x8000 + 0x4000) == 0x200, "SMALL.ROM beside it: %04X", shown(0xC000));

    why = port_of("mpi", "BIG.ROM", "gmc:SMALL.ROM");
    CHECK(why && strstr(why, "ONE GAMES MASTER") && s_m.port.gmc_slot == 1, "two: %s", why ? why : "in");
    CHECK(s_banks[COCO3_BANK_ROM] == 1u, "the second's ROM went over the first's");
    why = port_of("gmc:GONE.ROM", "", "");
    CHECK(why && strstr(why, "NOT ON THE CARD") && s_m.port.slot[0].kind == CART_NONE, "%s", why ? why : "in");
    why = port_of("HUGE.ROM", "", "");
    CHECK(why && strstr(why, "OVER 256K") && s_m.port.slot[0].kind == CART_NONE, "%s", why ? why : "in");
    static dirlist_t l;
    (void)storage_mount();
    CHECK(carts_list(&l) && l.n == 3u, "%u images listed", l.n);
    g_cart_banks = NULL;
    why = port_of("BIG.ROM", "", "");
    CHECK(why && strstr(why, "NO PSRAM"), "%s", why ? why : "in");
    return 0;
}

int main(void) {
    fill_rom();
    if (!dskio_init(true, SIM_PSRAM)) return 1;
    int (*const t[])(void) = { test_banks, test_sound, test_beside, test_port, test_state, test_card };
    for (unsigned i = 0; i < sizeof t / sizeof t[0]; i++)
        if (t[i]()) return 1;
    TEST_DONE();
}
