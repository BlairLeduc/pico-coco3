/* kbd.c — southbridge key events to core 0 (CoCo §11.1). */

#include "kbd.h"

#include <string.h>

#include "hardware/sync.h"

#include "config.h"
#include "southbridge.h"

#define SB_FIFO_DEPTH 31u   /* hardware-notes.md §6.1 */
#define PKB2_FIFO_READS 3u
#define KBD_NATIVE 0x10u   /* ring tag on a raw FIFO event */
#define KBD_SAMPLE 0x80u   /* ring tag on a bitmap sample */

/* Power of two, so the indices can run free and wrap by mask. */
#define RING COCO3_KEY_RING
_Static_assert(RING >= COCO3_KEY_EVENT_QUEUE && (RING & (RING - 1u)) == 0,
               "the ring must hold a full queue and be a power of two");

static uint16_t          s_ring[RING];
static volatile uint32_t s_head;       /* written by core 1 only */
static volatile uint32_t s_tail;       /* written by core 0 only */
static volatile uint32_t s_overflows;
static bool s_pkb2;
static uint8_t s_cooked_cfg;
static enum { MODE_UNKNOWN, MODE_COOKED, MODE_NATIVE } s_mode;

bool kbd_probe_pkb2(uint8_t version) {
    uint8_t sig[4], cfg[2];
    s_mode = MODE_UNKNOWN;
    s_pkb2 = version == 0x20u &&
             sb_read_bytes(SB_REG_SIG, sig, sizeof sig) == SB_OK &&
             memcmp(sig, "PKB2", sizeof sig) == 0 &&
             sb_read(SB_REG_CFG, cfg) == SB_OK && cfg[0] == 0;
    if (s_pkb2) s_cooked_cfg = cfg[1] | SB_CFG_USE_MODS | SB_CFG_REPORT_MODS;
    return s_pkb2;
}

bool kbd_has_pkb2(void) {
    return s_pkb2;
}

static bool set_mode(bool native) {
    if (!s_pkb2) return true;
    if (s_mode == (native ? MODE_NATIVE : MODE_COOKED)) return true;
    uint8_t cfg = native ? (uint8_t)(s_cooked_cfg & ~SB_CFG_USE_MODS) : s_cooked_cfg;
    uint8_t reply[2];
    s_mode = MODE_UNKNOWN;
    if (sb_write(SB_REG_CFG, cfg, reply) != SB_OK || reply[0] != 0 || reply[1] != cfg)
        return false;

    /* The shared FIFO can have events from the previous mode. Drain it
     * without sending them to the new consumer. */
    for (unsigned i = 0; i <= SB_FIFO_DEPTH / SB_EVT_MAX; i++) {
        uint8_t batch[SB_EVT_LEN];
        if (sb_read_bytes(SB_REG_EVT, batch, sizeof batch) != SB_OK) return false;
        if (batch[0] < SB_EVT_MAX) {
            s_mode = native ? MODE_NATIVE : MODE_COOKED;
            return true;
        }
        if (batch[0] > SB_EVT_MAX) return false;
    }
    return false;
}

static bool push(uint8_t state, uint8_t code) {
    uint32_t head = s_head;
    if (head - s_tail >= RING) return false;
    s_ring[head % RING] = (uint16_t)(state << 8 | code);
    __dmb();                    /* the entry lands before the index moves */
    s_head = head + 1u;
    return true;
}

static unsigned poll_fifo(unsigned limit, uint8_t tag, bool *empty) {
    unsigned n = 0;
    *empty = false;
    for (; n < limit; n++) {
        uint8_t r[2];
        if (sb_read(SB_REG_FIF, r) != SB_OK) break;
        if (r[0] == 0 && r[1] == 0) {
            *empty = true;
            break;
        }
        if (r[0] < KEY_EV_PRESSED || r[0] > KEY_EV_RELEASED) continue;
        if (!push(r[0] | tag, r[1])) s_overflows++;
    }
    return n;
}

unsigned kbd_poll(void) {
    bool empty;
    return set_mode(false) ? poll_fifo(SB_FIFO_DEPTH, 0, &empty) : 0;
}

unsigned kbd_poll_guest(void) {
    if (!s_pkb2) return kbd_poll();
    if (!set_mode(true)) return 0;

    bool empty;
    unsigned n = poll_fifo(PKB2_FIFO_READS, KBD_NATIVE, &empty);
    if (empty) {
        /* Only sample after the FIFO empties, as in pico-coco. */
        uint8_t r[SB_MTX_LEN];
        if (sb_read_bytes(SB_REG_MTX, r, sizeof r) == SB_OK && r[0] == SB_REG_MTX) {
            uint8_t arrows = (uint8_t)(r[9] ^ 0xFFu);
            push(KBD_SAMPLE, (uint8_t)((arrows << 4) | (r[10] & 0x0Fu)));
        }
    }
    return n;
}

static bool pop(uint8_t *state, uint8_t *code) {
    uint32_t tail = s_tail;
    if (tail == s_head) return false;
    __dmb();                    /* read the entry after seeing the index */
    uint16_t e = s_ring[tail % RING];
    __dmb();                    /* and finish reading before freeing it */
    s_tail = tail + 1u;
    *state = (uint8_t)(e >> 8);
    *code  = (uint8_t)e;
    return true;
}

bool kbd_pop(uint8_t *state, uint8_t *code) {
    while (pop(state, code))
        if (*state < KBD_NATIVE) return true;
    return false;
}

void kbd_feed_guest(keymatrix_t *keys) {
    uint8_t state, code;
    while (pop(&state, &code)) {
        if (state == KBD_SAMPLE) keymatrix_sync_native(keys, code);
        else if (state & KBD_NATIVE) keymatrix_native_event(keys, state & ~KBD_NATIVE, code);
        else if (!s_pkb2) keymatrix_event(keys, state, code);
    }
}

static uint16_t          s_uring[RING];
static volatile uint32_t s_uhead;      /* written by core 0 only */
static volatile uint32_t s_utail;      /* written by core 1 only */

void kbd_push_uart(uint8_t state, uint8_t code) {
    uint32_t head = s_uhead;
    if (head - s_utail >= RING) return;
    s_uring[head % RING] = (uint16_t)(state << 8 | code);
    __dmb();
    s_uhead = head + 1u;
}

bool kbd_pop_uart(uint8_t *state, uint8_t *code) {
    uint32_t tail = s_utail;
    if (tail == s_uhead) return false;
    __dmb();
    uint16_t e = s_uring[tail % RING];
    __dmb();
    s_utail = tail + 1u;
    *state = (uint8_t)(e >> 8);
    *code  = (uint8_t)e;
    return true;
}

uint32_t kbd_overflows(void) {
    return s_overflows;
}
