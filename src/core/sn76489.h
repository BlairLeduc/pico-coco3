/* sn76489.h — the SN76489AN, the Games Master Cartridge's sound chip
 * (cart.h, design.md §6 M22).
 *
 * Three square waves and a noise, each with an attenuator of 2 dB a step,
 * written a byte at a time and never read. A byte with bit 7 set latches
 * a register, bits 6-4, and gives its low four bits; one without gives
 * the latched register's high six, or an attenuator's four:
 *
 *   0, 2, 4  a tone's period, ten bits, 0 being 1,024
 *   6        the noise: bit 2 white or periodic; bits 1-0 its clock, a
 *            half period of 16, 32 or 64 steps, or with 3 the third tone
 *   1, 3, 5, 7  the attenuators, 15 being off
 *
 * The chip steps at its clock over 16, 250 kHz from the cartridge's
 * 4 MHz. A tone's counter counts down a step at a time and toggles its
 * output as it reaches 0, then starts again from the period, so a period
 * written takes effect at the next toggle. The noise is a 15-bit shift
 * register, its output bit 0, shifted as its clock rises, bit 14 taking
 * bit 0, XOR bit 1 if white; writing register 6 starts it again at $4000.
 * An output is its amplitude or nothing, never below, and the four are
 * summed.
 *
 * The chip takes a byte 32 of its clocks after the last, and ignores one
 * sooner. It has no reset pin: RESET leaves it sounding, and at power-on
 * it holds what XRoar's author found (sn76489_init).
 *
 * All of it is XRoar 1.13's model, which cites the datasheet, SMS Power's
 * notes and measurements, followed here and held to it step by step
 * (test_sn76489_oracle; design.md §7). Its code is not used.
 *
 * Time is the machine's tick. The sound is brought up to date lazily, as
 * the AY's (ay8912.h): from toggle to toggle, at a write, when something
 * else moves the sound bus, and at the field's end. A tone nobody can
 * hear is caught up at once; so is one that toggles faster than the
 * samples come, for which its mean, half its amplitude, stands in: a
 * program playing samples through an attenuator sets one so.
 */
#ifndef PICO_COCO3_SN76489_H
#define PICO_COCO3_SN76489_H

#include <stdbool.h>
#include <stdint.h>

/* A step in master ticks: COCO3_TICK_HZ x 16 / 4,000,000. */
#define PSG_STEP_NUM   1431818u
#define PSG_STEP_DEN     25000u
/* From a byte taken to the next that will be: more than 114 ticks, the 8
 * us of 32 clocks, as XRoar has it. */
#define PSG_READY_TICKS    115u

#define PSG_PERIOD_MAX    1024u
#define PSG_LFSR_START  0x4000u
/* The four at full volume. Amplitudes are even, so that half of one is
 * exact. */
#define PSG_LEVEL_MAX    65535u

typedef struct {
    uint16_t reg[8];
    uint8_t  sel;          /* the register latched                       */
    uint8_t  out;          /* bits 0-2 the tones' outputs, 3 the noise's */
    bool     pre;          /* the noise's own clock, before the shifter  */
    uint16_t lfsr;
    uint16_t left[4];      /* steps to each counter's next toggle, 1 and
                            * up; the noise's stands while tone 3 clocks
                            * it                                         */
    uint64_t at;           /* the tick of the next step, not yet run     */
    uint32_t frac;         /* its fraction, in 1/PSG_STEP_DEN            */
    uint64_t ready;        /* a byte before this tick is ignored         */

    /* Worked out from those, or the wiring: not state. */
    uint32_t level;        /* the sum, to PSG_LEVEL_MAX                  */
    uint16_t avg;          /* a period below this is averaged; 0 none    */
    bool     attached;     /* in a machine's port, which hears it        */
} sn76489_t;

/* Power on at tick `now`: the first tone at its highest, the others at
 * their lowest, all four at 8 dB down, as XRoar has them. `avg` and
 * `attached` are kept. */
void sn76489_init(sn76489_t *s, uint64_t now);

/* Bring the sound up to tick `now`. */
void sn76489_run(sn76489_t *s, uint64_t now);

/* A byte written at tick `now`: false if the chip was not ready for it. */
bool sn76489_write(sn76489_t *s, uint8_t v, uint64_t now);

/* Average tones that toggle within a sample of num/den ticks. */
void sn76489_set_average(sn76489_t *s, uint32_t num, uint32_t den);

/* `level` from the rest, after a state is restored. */
void sn76489_restored(sn76489_t *s);

/* The amplitude of attenuation a, 0 to 15. */
uint32_t sn76489_amplitude(unsigned a);

/* The machine's (coco3.c): the level is now s->level, from tick `at`. */
void sn76489_level_changed(sn76489_t *s, uint64_t at);

#endif /* PICO_COCO3_SN76489_H */
