/* sym12.h — Speech Systems' Symphony 12 (design.md §6 M21): twelve voices
 * from four AY-3-8912s behind an MC6821, with no ROM.
 *
 * From the schematic in its owner's manual (R. R. Parry, 1 August 1985;
 * the Color Computer Archive's scan, read 2026-12-25):
 *
 *   $FF60-$FF63  the PIA, "completely decoded", outside SCS
 *   port A       the four PSGs' data bus, DA0-DA7
 *   port B       two lines a PSG, BC1 then BDIR, IC2's on PB0 and PB1 to
 *                IC5's on PB6 and PB7; BC2 is tied high, so a pair is a
 *                bus mode as ay8912.h numbers them
 *   RESET        to all five chips
 *   E            the PSGs' clock. The CoCo 3's E doubles at 1.79 MHz, and
 *                their pitch, noise and envelopes with it
 *   the PIA's CA1 to CB2, IRQA and IRQB  not drawn, so not connected
 *
 * Each PSG's three channels are tied together. IC2 and IC3 are the left
 * jack, IC4 and IC5 the right, each through a 1:11 divider and an LM386
 * whose coupling capacitors have their corners under 5 Hz: nothing to
 * filter. A third path mixes both onto the cartridge port's SND line, for
 * the TV; the board has a jumper that ties the two sides, left off here.
 *
 * What is heard is the jacks', as the Orchestra-90's (cart.h): beside the
 * sound bus, in stereo, whatever the multiplexer selects. SND's copy is
 * not added to it, since both would come out of the one speaker.
 *
 * Time. The PSGs count E, and their sound is wanted in ticks. While E's
 * rate holds, cycle c is tick0 + (c - cyc0) x tpc; sym12_retime moves the
 * pair when the rate changes. The four are run together, the earliest
 * event first, so that the levels go to the machine in time order.
 */
#ifndef PICO_COCO3_SYM12_H
#define PICO_COCO3_SYM12_H

#include <stdbool.h>
#include <stdint.h>

#include "ay8912.h"
#include "mc6821.h"

#define SYM12_FIRST  0xFF60u
#define SYM12_LAST   0xFF63u
#define SYM12_CHIPS  4u

/* Speech Systems' piano keyboard, sold beside it, has a PIA of its own at
 * $FF64-$FF67. Symphony XII looks for it unasked and takes any bit of
 * $FF64 that is low for a key held, so the four read as a keyboard with no
 * key down (design.md §7). Nothing else of it is modelled. */
#define SYM12_PIANO_FIRST 0xFF64u
#define SYM12_PIANO_LAST  0xFF67u
#define SYM12_PIANO_IDLE  0xFFu

/* A side's level, two PSGs with every channel at 15. */
#define SYM12_SIDE_MAX (2u * AY_LEVEL_MAX)

typedef struct {
    mc6821_t pia;
    ay8912_t ay[SYM12_CHIPS];
    uint8_t  bus, lines;     /* ports A and B as the PSGs last saw them    */
    uint8_t  tpc;            /* ticks a cycle of E: 16, or 8               */
    uint64_t tick0, cyc0;    /* the tick at cycle cyc0 of E (above)        */
    int64_t  due;            /* the PSGs' next event that can be heard, in
                              * their ticks of 8 cycles; INT64_MAX: none   */
    uint32_t left, right;    /* to SYM12_SIDE_MAX                          */
} sym12_t;

/* RESET, or power on, at tick `now` with E at tpc ticks a cycle. A sample
 * is num/den ticks, for the tones too fast for one (ay8912.h). */
void sym12_reset(sym12_t *s, uint64_t now, unsigned tpc, uint32_t num, uint32_t den);

/* The 6809's access to PIA register `reg`, 0 to 3, at tick `now`. */
uint8_t sym12_read(sym12_t *s, unsigned reg, uint64_t now);
void    sym12_write(sym12_t *s, unsigned reg, uint8_t v, uint64_t now);

/* Every level up to tick `now` told to the machine. Cheap when nothing is
 * due, so it is called before anything else moves the sound. */
void sym12_run(sym12_t *s, uint64_t now);

/* E is tpc ticks a cycle from tick `at`; its first cycle at that rate
 * begins at tick `from`, later where the clock waits for its phase. Also
 * for a sample's new length, E as it was. */
void sym12_retime(sym12_t *s, uint64_t at, uint64_t from, unsigned tpc, uint32_t num, uint32_t den);

/* Each PSG brought whole up to tick `now`, not only what can be heard,
 * for a save state: it changes nothing that is heard. */
void sym12_settle(sym12_t *s, uint64_t now);

/* What the rest is worked out from, after a state is restored. */
void sym12_restored(sym12_t *s, uint32_t num, uint32_t den);

/* The cycle of E at tick t, from tick0 on. */
static inline uint64_t sym12_cycle(const sym12_t *s, uint64_t t) {
    return t > s->tick0 ? s->cyc0 + (t - s->tick0) / s->tpc : s->cyc0;
}

/* The machine's (coco3.c): `left` and `right` are as they now stand from
 * tick `at`. */
void sym12_level_changed(sym12_t *s, uint64_t at);

#endif /* PICO_COCO3_SYM12_H */
