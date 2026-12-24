/* sdc.c — the CoCo SDC cartridge (sdc.h, design.md §6 M16). */

#include "sdc.h"

#include <string.h>

#include "cart.h"
#include "coco3.h"
#include "rsdos.h"

/* What the command in hand is doing. */
enum {
    PH_IDLE,    /* nothing; `status` is how the last one ended           */
    PH_DRAIN,   /* until the port has finished with the last request, and
                   the WD1793's written track has gone back; then `after` */
    PH_RECV,    /* taking 256 bytes from the guest                       */
    PH_WAIT,    /* posted: for slot k                                    */
    PH_SEND,    /* giving the guest the block                            */
};
enum { AFTER_NOTHING, AFTER_POST, AFTER_RECV };

#define SEND_BYTES 256u

static uint32_t tag_of(uint32_t seq, uint32_t k) {
    return seq << 8 | (k & 0xFFu);
}
_Static_assert(COCO3_SDC_SLOTS <= 128u, "a slot's number is told from its last by 8 bits");

void sdc_init(sdc_t *s) {
    memset(s, 0, sizeof *s);
    s->bank1_at = SDC_NO_BANK;
}

sdc_t *coco3_sdc(coco3_t *m) {
    return m->port.sdc_slot >= 0 ? &m->port.sdc : NULL;
}

/* ---- the machine's side ------------------------------------------------ */

static void finish(sdc_t *s, uint8_t status, const uint8_t resp[3]) {
    s->phase = PH_IDLE;
    s->stream = false;
    s->status = status;
    if (resp) memcpy(s->resp, resp, sizeof s->resp);
}

/* The disks an answer says have changed, into the WD1793's drives. */
static void drives(coco3_t *m, const sdc_reply_t *r) {
    for (unsigned d = 0; d < COCO3_DISK_DRIVES; d++) {
        if (!((r->changed >> d) & 1u)) continue;
        if ((r->loaded >> d) & 1u) coco3_disk_insert(m, d, (r->protect >> d) & 1u);
        else coco3_disk_eject(m, d);
    }
}

/* Slot k's answer, if it is there: its disks taken in, its bytes into
 * the block. */
static bool take(coco3_t *m, sdc_t *s, sdc_reply_t *r) {
    unsigned i = s->k % COCO3_SDC_SLOTS;
    if (atomic_load_explicit(&s->tag[i], memory_order_acquire) != tag_of(s->seq, s->k)) return false;
    *r = s->reply[i];
    drives(m, r);
    if (r->len) memcpy(s->block, s->fifo + i * COCO3_SDC_BLOCK, r->len);
    s->k++;
    atomic_store_explicit(&s->taken, s->k, memory_order_release);
    return true;
}

static void post(sdc_t *s, uint8_t code) {
    s->req.code = code;
    memcpy(s->req.p, s->p, sizeof s->req.p);
    s->k = 0;
    s->phase = PH_WAIT;
    atomic_store_explicit(&s->taken, 0, memory_order_relaxed);
    s->seq = (s->seq + 1u) & 0xFFFFFFu;
    if (!s->seq) s->seq = 1u;   /* 0 is a slot never filled */
    atomic_store_explicit(&s->posted, s->seq, memory_order_release);
}

/* A track the guest wrote through the WD1793 goes back into its image
 * before a command looks at the image (coco3_disk_flush). True once no
 * such track is in hand. */
static bool fdc_clean(coco3_t *m) {
    const wd1793_t *f = &m->port.dk.fdc;
    if (f->buf_dirty && !f->buf_void && !f->req.put) coco3_disk_flush(m);
    return !f->req.put && !(f->buf_dirty && !f->buf_void);
}

void sdc_poll(coco3_t *m) {
    sdc_t *s = &m->port.sdc;
    sdc_reply_t r;
    if (s->phase == PH_WAIT) {
        if (!take(m, s, &r)) return;
        if (!r.len) {
            finish(s, r.status, r.resp);
            return;
        }
        s->phase = PH_SEND;
        s->pos = 0;
        s->len = r.len;
        s->last = r.last;
        s->status = r.status;
        memcpy(s->resp, r.resp, sizeof s->resp);
    } else if (s->phase == PH_DRAIN) {
        /* The order matters: finished with first, then the answers it
         * left, whose disks count even if nobody waited for them. */
        bool done = atomic_load_explicit(&s->done, memory_order_acquire) == s->seq;
        while (take(m, s, &r)) { }
        if (!done) return;
        if (s->after == AFTER_POST) {
            if (fdc_clean(m)) post(s, s->code);
        } else if (s->after == AFTER_RECV) {
            s->phase = PH_RECV;
            s->pos = 0;
        } else {
            finish(s, 0, NULL);
        }
    }
}

static void drain(coco3_t *m, sdc_t *s, uint8_t after) {
    if (s->stream) atomic_store_explicit(&s->stop, s->seq, memory_order_release);
    s->stream = false;
    s->phase = PH_DRAIN;
    s->after = after;
    sdc_poll(m);
}

static void command(coco3_t *m, sdc_t *s, uint8_t v) {
    if (!s->fifo) {
        finish(s, SDC_FAILED | SDC_MISC, NULL);
        return;
    }
    /* One command at a time; a stream is ended by any. */
    if (s->phase == PH_DRAIN || (s->phase == PH_WAIT && !s->stream)) return;
    bool streaming = s->stream;
    s->code = v;
    s->bytes = (v & 0x04u) != 0;
    s->status = 0;
    switch (v & 0xF0u) {
    case 0x80u:
    case 0xC0u:
        drain(m, s, AFTER_POST);
        break;
    case 0x90u:
        drain(m, s, AFTER_POST);
        s->stream = true;
        break;
    case 0xA0u:
        drain(m, s, AFTER_RECV);
        break;
    case 0xE0u:
        s->bytes = false;   /* the option is the sectors' */
        drain(m, s, AFTER_RECV);
        break;
    case 0xD0u:
        /* The abort, or Mount Disk in Set. A parameter register may hold
         * anything when a stream is aborted. */
        drain(m, s, !streaming && s->p[0] == '#' ? AFTER_POST : AFTER_NOTHING);
        break;
    default:
        finish(s, SDC_FAILED, NULL);
        break;
    }
}

/* Command mode left, or RESET: whatever was passing is dropped, but a
 * command posted is carried out. */
static void leave(coco3_t *m, sdc_t *s) {
    s->cmd = false;
    if (s->stream) drain(m, s, AFTER_NOTHING);
    else if (s->phase == PH_RECV || s->phase == PH_SEND) s->phase = PH_IDLE;
}

static uint8_t status(coco3_t *m, sdc_t *s) {
    sdc_poll(m);
    switch (s->phase) {
    case PH_IDLE: return s->status;
    case PH_RECV: return SDC_BUSY | SDC_READY;
    case PH_SEND: return SDC_BUSY | SDC_READY | (s->status & SDC_DELETED);
    default:      return SDC_BUSY;
    }
}

/* The byte a data register shows, and the place it moves to: a pair is
 * $FF4A's then $FF4B's, and the option's bytes are all $FF4B's. */
static uint8_t *data(sdc_t *s, unsigned reg) {
    if (s->bytes) return reg == 3u ? &s->block[s->pos] : NULL;
    return &s->block[(s->pos & ~1u) | (reg == 3u)];
}

static bool moved(sdc_t *s, unsigned reg, unsigned len) {
    if (reg == 3u) s->pos = (uint16_t)(s->pos + (s->bytes ? 1u : 2u));
    return s->pos >= len;
}

uint8_t sdc_read(coco3_t *m, cart_t *c, uint16_t a, uint8_t bus, uint64_t now) {
    sdc_t *s = &m->port.sdc;
    unsigned off = a & 0xFFu;
    if (off == 0x42u) return s->flash_data;
    if (off == 0x43u) return (uint8_t)((s->flash_data & 0xF8u) | s->bank);
    if (off < 0x48u || off > 0x4Bu) return bus;
    if (!s->cmd && !s->held) return rsdos_read(m, c, a, bus, now);
    unsigned reg = off - 0x48u;
    if (reg == 0) return status(m, s);
    if (s->cmd && s->phase == PH_SEND && reg >= 2u) {
        const uint8_t *p = data(s, reg);
        uint8_t v = p ? *p : s->resp[1];
        if (moved(s, reg, s->len)) {
            if (s->last) finish(s, s->status, NULL);
            else s->phase = PH_WAIT;   /* a stream's next block */
        }
        return v;
    }
    return s->resp[reg - 1u];
}

void sdc_write(coco3_t *m, cart_t *c, uint16_t a, uint8_t v, uint64_t now) {
    sdc_t *s = &m->port.sdc;
    unsigned off = a & 0xFFu;
    if (off == 0x40u) {
        if (v == SDC_LATCH) {
            if (!s->cmd) s->status = 0;   /* the last command's is not this one's */
            s->cmd = true;
            s->held = false;
            return;
        }
        if (s->cmd) {
            leave(m, s);
            s->held = true;
        }
        rsdos_write(m, c, a, v, now);
        return;
    }
    if (off == 0x42u) {
        s->flash_data = v;
        return;
    }
    if (off == 0x43u) {
        if ((v & 7u) == s->bank) return;
        s->bank = v & 7u;
        coco3_cart_selected(m);
        return;
    }
    if (off < 0x48u || off > 0x4Bu) return;
    if (!s->cmd) {
        s->held = false;
        rsdos_write(m, c, a, v, now);
        return;
    }
    unsigned reg = off - 0x48u;
    if (reg == 0) {
        command(m, s, v);
        return;
    }
    if (s->phase == PH_RECV && reg >= 2u) {
        uint8_t *p = data(s, reg);
        if (p) *p = v;
        if (moved(s, reg, SEND_BYTES)) drain(m, s, AFTER_POST);
        return;
    }
    /* Read back until an answer comes: SDC-DOS does its sums in them
     * ($D27B, a disk's place in a larger image; design.md §7). */
    s->p[reg - 1u] = s->resp[reg - 1u] = v;
}

void sdc_reset(coco3_t *m) {
    sdc_t *s = &m->port.sdc;
    leave(m, s);
    s->held = false;
    s->flash_data = 0;
}

bool coco3_sdc_attach(coco3_t *m, uint8_t fifo[COCO3_SDC_FIFO]) {
    sdc_t *s = coco3_sdc(m);
    if (!s) return false;
    s->fifo = fifo;
    if (fifo) post(s, SDC_INIT);
    return true;
}

/* ---- the port's side ---------------------------------------------------- */

const sdc_req_t *sdc_io_request(sdc_t *s) {
    uint32_t p = atomic_load_explicit(&s->posted, memory_order_acquire);
    return p != atomic_load_explicit(&s->done, memory_order_relaxed) ? &s->req : NULL;
}

/* posted does not change until done has caught up with it, so it names
 * the request in hand. */
static uint32_t in_hand(sdc_t *s) {
    return atomic_load_explicit(&s->posted, memory_order_relaxed);
}

bool sdc_io_stopped(sdc_t *s) {
    return atomic_load_explicit(&s->stop, memory_order_acquire) == in_hand(s);
}

bool sdc_io_room(sdc_t *s, uint32_t k) {
    return k - atomic_load_explicit(&s->taken, memory_order_acquire) < COCO3_SDC_SLOTS;
}

uint8_t *sdc_io_data(sdc_t *s, uint32_t k) {
    return s->fifo + k % COCO3_SDC_SLOTS * COCO3_SDC_BLOCK;
}

void sdc_io_reply(sdc_t *s, uint32_t k, const sdc_reply_t *r) {
    unsigned i = k % COCO3_SDC_SLOTS;
    s->reply[i] = *r;
    atomic_store_explicit(&s->tag[i], tag_of(in_hand(s), k), memory_order_release);
}

void sdc_io_done(sdc_t *s) {
    atomic_store_explicit(&s->done, in_hand(s), memory_order_release);
}
