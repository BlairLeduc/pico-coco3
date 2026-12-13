/* Drive the port's real poller and ring with scripted southbridge replies. */
#include <stdio.h>
#include <string.h>

#include "kbd.h"
#include "southbridge.h"
#include "test_util.h"

static uint8_t cfg = 0xD2;
static uint8_t fifo[2];
static unsigned sig_reads, cfg_writes, discarded, matrix_reads;
static bool fail_write, good_signature = true;
static uint8_t mods, arrows = 0xFF;
static keymatrix_t keys;

sb_status_t sb_read(uint8_t reg, uint8_t reply[2]) {
    if (reg == SB_REG_CFG) {
        reply[0] = 0;
        reply[1] = cfg;
    } else if (reg == SB_REG_FIF) {
        memcpy(reply, fifo, 2);
        memset(fifo, 0, 2);
    } else {
        return SB_REFUSED;
    }
    return SB_OK;
}

sb_status_t sb_read_bytes(uint8_t reg, uint8_t *reply, size_t len) {
    if (reg == SB_REG_SIG && len == 4) {
        sig_reads++;
        memcpy(reply, good_signature ? "PKB2" : "PKB1", len);
    } else if (reg == SB_REG_EVT && len == SB_EVT_LEN) {
        bool pending = fifo[0] != 0;
        memset(reply, 0, len);
        reply[0] = pending;
        discarded += pending;
        memset(fifo, 0, sizeof fifo);
    } else if (reg == SB_REG_MTX && len == SB_MTX_LEN) {
        matrix_reads++;
        memset(reply, 0xFF, len);
        reply[0] = SB_REG_MTX;
        reply[9] = arrows;
        reply[10] = mods;
    } else {
        return SB_REFUSED;
    }
    return SB_OK;
}

sb_status_t sb_write(uint8_t reg, uint8_t value, uint8_t reply[2]) {
    if (reg != SB_REG_CFG) return SB_REFUSED;
    cfg = value;
    cfg_writes++;
    if (fail_write) return SB_TIMEOUT;  /* MCU applied it, host missed the reply. */
    reply[0] = 0;
    reply[1] = value;
    return SB_OK;
}

static void queue(uint8_t state, uint8_t code) {
    fifo[0] = state;
    fifo[1] = code;
}

int main(void) {
    uint8_t state, code;

    CHECK(!kbd_probe_pkb2(0), "stock version uses legacy FIFO");
    CHECK(sig_reads == 0, "stock firmware gets no long reads");
    good_signature = false;
    CHECK(!kbd_probe_pkb2(0x20), "version alone does not enable PKB2");
    queue(KEY_EV_PRESSED, PICOCALC_KEY_PAGE_UP);
    CHECK(kbd_poll_guest() == 1 && cfg_writes == 0 && matrix_reads == 0,
          "legacy gameplay polls without touching CFG or MTX");
    kbd_feed_guest(&keys);
    CHECK(keys.queue[keys.q_head].code == PICOCALC_KEY_PAGE_UP &&
          !keys.queue[keys.q_head].native, "legacy input retains its cooked code");

    keymatrix_init(&keys);
    good_signature = true;
    CHECK(kbd_probe_pkb2(0x20), "probe identifies the replacement");
    queue(KEY_EV_PRESSED, PICOCALC_KEY_PAGE_UP);
    fail_write = true;
    CHECK(kbd_poll_guest() == 0 && matrix_reads == 0 && fifo[0] != 0,
          "a failed CFG reply defers FIFO interpretation");
    fail_write = false;
    CHECK(kbd_poll_guest() == 0 && cfg == 0x52 && discarded == 1 && matrix_reads == 1,
          "entering the guest clears cooked translation and drops pending input");
    kbd_feed_guest(&keys);
    CHECK(keys.q_len == 0 && keys.native_sampled, "initial released bitmap delivered");

    queue(KEY_EV_PRESSED, 'B');
    CHECK(kbd_poll_guest() == 1, "raw FIFO still delivers short taps");
    kbd_feed_guest(&keys);
    CHECK(keys.q_len == 1 && keys.queue[keys.q_head].native && keys.queue[keys.q_head].code == 'B',
          "guest receives a tagged raw event");

    keymatrix_init(&keys);
    CHECK(kbd_poll_guest() == 0, "released starting sample");
    kbd_feed_guest(&keys);
    mods = 0x0Bu;
    arrows = 0xF7u;
    CHECK(kbd_poll_guest() == 0, "bitmap can recover missing FIFO presses");
    kbd_feed_guest(&keys);
    CHECK(keys.q_len == 4 && keys.native_mods == 0x0Bu,
          "both Shifts, Alt and Left recovered from the bitmap");

    queue(KEY_EV_PRESSED, 'C');
    CHECK(kbd_poll_guest() == 1, "raw event left in the ring when opening menu");
    queue(KEY_EV_PRESSED, 'D');
    CHECK(kbd_poll() == 0 && cfg == 0xD2 && discarded == 2,
          "entering the menu restores cooked configuration and discards pending raw FIFO");
    CHECK(!kbd_pop(&state, &code), "menu ignores raw events and samples left in the ring");
    queue(KEY_EV_PRESSED, PICOCALC_KEY_PAGE_DOWN);
    CHECK(kbd_poll() == 1 && kbd_pop(&state, &code) && code == PICOCALC_KEY_PAGE_DOWN,
          "menu sees cooked Page Down");
    TEST_DONE();
}
