/* sn76489.c — the SN76489AN (sn76489.h, design.md §6 M22). */

#include "sn76489.h"

#include <string.h>

#define TONE3 2u
#define NOISE 3u

/* 2 x round(8,191 x 10^(-a/10)): a quarter of the full scale, and 2 dB a
 * step below it. */
static const uint16_t k_amp[16] = {
    16382u, 13012u, 10336u, 8210u, 6522u, 5180u, 4114u, 3268u,
    2596u, 2062u, 1638u, 1302u, 1034u, 822u, 652u, 0u,
};

uint32_t sn76489_amplitude(unsigned a) {
    return k_amp[a & 15u];
}

static inline unsigned atten(const sn76489_t *s, unsigned c) { return s->reg[c * 2u + 1u]; }

static inline uint32_t period(const sn76489_t *s, unsigned c) {
    if (c < NOISE) return s->reg[c * 2u] ? s->reg[c * 2u] : PSG_PERIOD_MAX;
    return 16u << (s->reg[6] & 3u);   /* not asked for with 3 */
}

static inline bool by_tone3(const sn76489_t *s) { return (s->reg[6] & 3u) == 3u; }

static inline bool averaged(const sn76489_t *s, unsigned c) { return period(s, c) < s->avg; }

static uint32_t mix(const sn76489_t *s) {
    uint32_t sum = (s->out & (1u << NOISE)) ? k_amp[atten(s, NOISE)] : 0u;
    for (unsigned c = 0; c < NOISE; c++) {
        if (averaged(s, c)) sum += k_amp[atten(s, c)] / 2u;
        else if (s->out & (1u << c)) sum += k_amp[atten(s, c)];
    }
    return sum;
}

static void relevel(sn76489_t *s, uint64_t at) {
    uint32_t v = mix(s);
    if (v == s->level) return;
    s->level = v;
    if (s->attached) sn76489_level_changed(s, at);
}

/* Time forward n steps, at most PSG_PERIOD_MAX, which keeps the product
 * in 32 bits. */
static inline void forward(sn76489_t *s, uint32_t n) {
    uint32_t u = n * PSG_STEP_NUM + s->frac;
    s->at += u / PSG_STEP_DEN;
    s->frac = u % PSG_STEP_DEN;
}

/* Tone c's counter through n steps at once. */
static void catch_up(sn76489_t *s, unsigned c, uint32_t n) {
    if (n < s->left[c]) {
        s->left[c] = (uint16_t)(s->left[c] - n);
        return;
    }
    uint32_t per = period(s, c), past = n - s->left[c];
    if (!(past / per & 1u)) s->out ^= (uint8_t)(1u << c);
    s->left[c] = (uint16_t)(per - past % per);
}

static void shift(sn76489_t *s) {
    unsigned in = (s->reg[6] & 4u) ? s->lfsr ^ s->lfsr >> 1 : s->lfsr;
    s->lfsr = (uint16_t)(s->lfsr >> 1 | (in & 1u) << 14);
    s->out = (uint8_t)((s->out & ~(1u << NOISE)) | (s->lfsr & 1u) << NOISE);
}

void sn76489_run(sn76489_t *s, uint64_t now) {
    if (now <= s->at) return;
    /* The steps whose tick is before now: a step at `now` itself comes
     * after what is done then. */
    uint64_t d = now - s->at;
    uint32_t todo = d < 100000u
        ? ((uint32_t)d * PSG_STEP_DEN - s->frac + PSG_STEP_NUM - 1u) / PSG_STEP_NUM
        : (uint32_t)((d * PSG_STEP_DEN - s->frac + PSG_STEP_NUM - 1u) / PSG_STEP_NUM);
    const uint32_t all = todo;

    /* The counters run toggle by toggle; the tones not among them are
     * caught up at the end. */
    unsigned stepped = by_tone3(s) ? 1u << TONE3 : 1u << NOISE;
    for (unsigned c = 0; c < NOISE; c++)
        if (atten(s, c) != 15u && !averaged(s, c)) stepped |= 1u << c;

    while (todo) {
        uint32_t n = PSG_PERIOD_MAX;
        for (unsigned c = 0; c < 4u; c++)
            if ((stepped & (1u << c)) && s->left[c] < n) n = s->left[c];
        if (n > todo) {
            for (unsigned c = 0; c < 4u; c++)
                if (stepped & (1u << c)) s->left[c] = (uint16_t)(s->left[c] - todo);
            forward(s, todo);
            break;
        }
        forward(s, n - 1u);   /* to the step that toggles */
        bool clock = false;
        for (unsigned c = 0; c < 4u; c++) {
            if (!(stepped & (1u << c))) continue;
            s->left[c] = (uint16_t)(s->left[c] - n);
            if (s->left[c]) continue;
            s->left[c] = (uint16_t)period(s, c);
            if (c == NOISE) {
                s->pre = !s->pre;
                clock = s->pre;
            } else {
                s->out ^= (uint8_t)(1u << c);
                if (c == TONE3 && by_tone3(s)) clock = (s->out & (1u << TONE3)) != 0;
            }
        }
        if (clock) shift(s);
        relevel(s, s->at);
        forward(s, 1u);
        todo -= n;
    }
    for (unsigned c = 0; c < NOISE; c++)
        if (!(stepped & (1u << c))) catch_up(s, c, all);
}

bool sn76489_write(sn76489_t *s, uint8_t v, uint64_t now) {
    if (now < s->ready) return false;
    s->ready = now + PSG_READY_TICKS;
    sn76489_run(s, now);
    if (v & 0x80u) s->sel = (v >> 4) & 7u;
    uint16_t *r = &s->reg[s->sel];
    if (s->sel & 1u) *r = v & 0x0Fu;
    else if (v & 0x80u) *r = (uint16_t)((*r & 0x3F0u) | (v & 0x0Fu));
    else *r = (uint16_t)((v & 0x3Fu) << 4 | (*r & 0x0Fu));
    /* The shifter's output holds until its next clock. */
    if (s->sel == 6u) s->lfsr = PSG_LFSR_START;
    relevel(s, now);
    return true;
}

void sn76489_init(sn76489_t *s, uint64_t now) {
    uint16_t avg = s->avg;
    bool attached = s->attached;
    memset(s, 0, sizeof *s);
    s->avg = avg;
    s->attached = attached;
    s->reg[0] = 1u;
    s->reg[1] = s->reg[3] = s->reg[5] = s->reg[7] = 4u;
    s->left[0] = 1u;
    s->left[1] = s->left[2] = PSG_PERIOD_MAX;
    s->left[NOISE] = 16u;
    s->lfsr = PSG_LFSR_START;
    s->at = now;
    s->ready = now;
    s->level = mix(s);
}

void sn76489_restored(sn76489_t *s) {
    s->level = mix(s);
}

void sn76489_set_average(sn76489_t *s, uint32_t num, uint32_t den) {
    /* The shortest period whose toggles are a sample apart or more. */
    uint64_t step = (uint64_t)den * PSG_STEP_NUM;
    uint64_t n = ((uint64_t)num * PSG_STEP_DEN + step - 1u) / step;
    s->avg = (uint16_t)(n > PSG_PERIOD_MAX ? PSG_PERIOD_MAX : n);
    s->level = mix(s);
}
