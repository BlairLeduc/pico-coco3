/* test_gmc_pak.c — what tools/make-test-gmc.py's pak shows and plays
 * (design.md §6 M22). The trace diff cannot hear: a byte the SN76489 was
 * not ready for is ignored by XRoar's chip and by this one alike, and the
 * traces agree over a silent pak. So its sound is measured here: the
 * eight notes by their crossings, in order, then the noise, twice round.
 *
 *   test_gmc_pak M22TEST.ROM
 */
#include <stdio.h>
#include <string.h>

#include "bus.h"
#include "coco3.h"
#include "test_util.h"

static uint8_t s_ram[COCO3_RAM_MAX], s_banks[COCO3_BANKED_MAX];
static uint8_t s_img[COCO3_BANKED_MAX], s_basic[COCO3_ROM_SIZE];
static coco3_t s_m;
static int16_t s_pcm[4096];

/* A field: its swing, and its rises half way up, one from the field
 * before's last sample among them. */
static int field(unsigned *rises) {
    coco3_run_field(&s_m);
    size_t n = coco3_audio_drain(&s_m, s_pcm, sizeof s_pcm / sizeof s_pcm[0]);
    int lo = 32767, hi = -32768;
    for (size_t i = 0; i < n; i++) {
        if (s_pcm[i] < lo) lo = s_pcm[i];
        if (s_pcm[i] > hi) hi = s_pcm[i];
    }
    static int last;
    *rises = 0;
    for (size_t i = 0; i < n; i++) {
        *rises += last < (lo + hi) / 2 && s_pcm[i] >= (lo + hi) / 2;
        last = s_pcm[i];
    }
    return hi - lo;
}

int main(int argc, char **argv) {
    static const double note[8] = { 523.25, 587.33, 659.26, 698.46, 783.99, 880.0, 987.77, 1046.5 };
    FILE *f = argc == 2 ? fopen(argv[1], "rb") : NULL;
    if (!f) return 1;
    size_t len = fread(s_img, 1, sizeof s_img, f);
    fclose(f);

    /* In BASIC's place: LDA #$04 ; STA $FF90 ; JMP $C000. */
    static const uint8_t boot[] = { 0x86, 0x04, 0xB7, 0xFF, 0x90, 0x7E, 0xC0, 0x00 };
    memcpy(s_basic, boot, sizeof boot);
    s_basic[COCO3_ROM_SIZE - 2u] = 0x80;
    coco3_config_t cfg;
    coco3_config_default(&cfg);
    cfg.banks = s_banks;
    coco3_init(&s_m, &cfg, s_ram);
    s_m.pcm.dc_block = false;
    coco3_load_rom(&s_m, s_basic, sizeof s_basic);
    CHECK(coco3_load_cart(&s_m, s_img, len), "the pak was refused");
    coco3_power_on(&s_m);

    /* Whole fields within one note, by the bank it came from; the noise
     * is the time its attenuator is up. */
    for (unsigned round = 0; round < 2u; round++) {
        for (unsigned b = 0; b < 8u; b++) {
            unsigned r, fields = 0, rises = 0, wait = 0;
            int swing = 0;
            while (s_m.port.bank != b || s_m.port.psg.reg[7] != 15u || wait < 2u) {
                (void)field(&r);
                CHECK(++wait < 60u, "round %u: no note from bank %u", round, b);
            }
            (void)field(&r);
            for (; fields < 10u; fields++) {
                int s = field(&r);
                if (!fields || s < swing) swing = s;
                rises += r;
            }
            CHECK(s_m.port.bank == b, "round %u: bank %u's note was cut short", round, b);
            double hz = rises / (10.0 * COCO3_FIELD_TICKS / COCO3_TICK_HZ);
            /* A rise either way is 6 Hz, and the period rounds by up to 4;
             * the nearest two notes are 39 apart. */
            if (!round) printf("bank %u: %.0f Hz, wanted %.0f, swing %d\n", b, hz, note[b], swing);
            CHECK(swing > 3000, "round %u: bank %u is silent, swing %d", round, b, swing);
            CHECK(hz > note[b] - 10.0 && hz < note[b] + 10.0, "round %u: bank %u: %.0f Hz, not %.0f",
                  round, b, hz, note[b]);
        }
        unsigned r, wait = 0;
        while (s_m.port.psg.reg[7] == 15u) {
            (void)field(&r);
            CHECK(++wait < 60u, "round %u: no noise", round);
        }
        (void)field(&r);
        int s = field(&r);
        CHECK(s > 1500 && s_m.port.psg.reg[1] == 15u, "round %u: the noise's swing %d", round, s);
    }
    static const char want[] = "GMC BANKS 01234567 OK";
    for (uint16_t i = 0; want[i]; i++) {
        unsigned c = (unsigned char)want[i], v = c >= 0x40u ? c : c + 0x40u;
        unsigned got = bus_read(&s_m, (uint16_t)(0x0400u + i));
        CHECK(got == v, "the screen's character %u: $%02X, not $%02X", i, got, v);
    }
    TEST_DONE();
}
