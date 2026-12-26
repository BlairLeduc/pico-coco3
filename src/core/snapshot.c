/* snapshot.c — our own save states (design.md §6 M12, M13; the format
 * is in snapshot.h). pico-coco's container and rules, with the CoCo 3's
 * fields, written by one walk. */

#include "snapshot.h"

#include <string.h>

#include "mc6809.h"
#include "sha1.h"
#include "smartwatch.h"
#include "wd1793.h"

static const uint8_t magic[8] = { 'C', 'O', 'C', 'O', '3', 'S', 'N', 'P' };

/* The version being read (read_header): its media hold the drives' paths
 * and one slot's in version 1, each slot's in version 2, and version 1's
 * section has nothing of version 2's port (port_plausible). */
static unsigned s_version = SNAP_VERSION;

/* ---- CRC-32 ---------------------------------------------------------- */

/* By a table, built on first use: the payload is up to 2 MB, read twice
 * by a save and twice by a load, on core 1 with the guest parked. */
static uint32_t s_crc_table[256];

uint32_t snapshot_crc32(uint32_t crc, const uint8_t *p, size_t n) {
    if (!s_crc_table[1]) {
        for (uint32_t i = 0; i < 256u; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
            s_crc_table[i] = c;
        }
    }
    crc = ~crc;
    while (n--) crc = (crc >> 8) ^ s_crc_table[(crc ^ *p++) & 0xFFu];
    return ~crc;
}

/* ---- little-endian fields ---------------------------------------------- */

static void put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v) { put16(p, (uint16_t)v); put16(p + 2, (uint16_t)(v >> 16)); }
static void put64(uint8_t *p, uint64_t v) { put32(p, (uint32_t)v); put32(p + 4, (uint32_t)(v >> 32)); }
static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t get32(const uint8_t *p) { return get16(p) | ((uint32_t)get16(p + 2) << 16); }
static uint64_t get64(const uint8_t *p) { return get32(p) | ((uint64_t)get32(p + 4) << 32); }

/* ---- the state, as the file has it ------------------------------------- */

/* What a state holds, apart from the RAM: the machine's fields copied
 * here on a save and back on a load, and walked to and from the section
 * by one function, so that a field cannot be written one way and read
 * another. A copy, not the machine, so that a file is checked before
 * anything in the machine changes. */
typedef struct {
    /* What a power-on chooses, the ROMs' hashes, and the field's shape,
     * the build's (config.h). */
    uint16_t ram_k;
    uint8_t  cpu_kind;
    bool     rom_present;
    uint8_t  rom_hash[SHA1_DIGEST_LEN];
    /* The port: each slot's kind, whether it has a ROM, and its ROM's
     * hash; slot 0's where version 1 had the cartridge's, the rest at
     * the section's end (snapshot.h). */
    uint8_t  slot_kind[SNAP_SLOTS];
    bool     slot_rom[SNAP_SLOTS];
    uint8_t  slot_hash[SNAP_SLOTS][SHA1_DIGEST_LEN];
    uint32_t line_ticks;
    uint16_t lines_60, lines_50, hs_low;
    uint8_t  fs_low, sync_lines, reset_phase, timer_offset, timer_ticks;

    /* The CPU, but its lines and attention, which follow from the rest
     * (coco3_restored), and the run's own, io_at and run_limit. */
    mc6809_t cpu;
    gime_t   gime;
    mc6821_t pia0, pia1;

    /* Time, the lines, the field, the timer and the picture (coco3.h). */
    uint64_t tick0, cyc0;
    uint8_t  tpc;
    uint64_t line0, lines_start, hs_seen;
    uint32_t v_next, v_base, v_active_lines;
    bool     v_sync, v_active, v_no_border;
    uint32_t field_lines;
    uint64_t field_start;
    uint32_t fields;
    uint64_t lat_start;
    uint16_t lat_vb, lat_hb;
    bool     lat_vb_set, lat_hb_set;
    uint64_t gime_seen, vbord_due, tmr_due, il1_due;
    bool     il1_level, blink;
    uint32_t vid_b;
    uint8_t  vid_row;
    bool     vid_advance, vid_lower;
    uint16_t vid_stride, vid_xoff;
    uint8_t  vid_border;
    uint64_t vid_hb_due;
    uint32_t vid_hb_line;
    bool     vid_new_frame;
    uint64_t irq_due[COCO3_PIA_PORTS];
    uint32_t sound_level, sound_edges;
    bool     sound_fed;

    /* The memory extension, but its mask, which is the RAM's. */
    bool     ext_mmuen, ext_mc3;
    uint8_t  ext_task;
    uint8_t  ext_bank[16];
    uint32_t ext_vbase;

    /* The RS-DOS controller between commands: its latch and lines, the
     * WD1793's registers, which drive and side the latch selects, each
     * drive's head, when the head unloads, and which track the chip had in
     * hand, asked for again on a load (wd_restored). The disks are the
     * port's, and the lines it drives follow from the rest (rsdos.c). */
    uint8_t  dk_latch;
    bool     dk_halt_enable, dk_intrq, dk_nmi;
    uint8_t  fdc_status, fdc_track, fdc_sector, fdc_data, fdc_cmd;
    bool     fdc_intrq, fdc_drq, fdc_type1, fdc_hold_intrq, fdc_index_intrq, fdc_step_in;
    uint64_t fdc_head_until;
    uint8_t  fdc_drive, fdc_side;
    uint8_t  fdc_cyl[COCO3_DISK_DRIVES];
    bool     buf_had;
    uint8_t  buf_drive, buf_side, buf_cyl;

    /* Version 2's port: the Multi-Pak, its switch and $FF7F's fields; and
     * each SmartWatch's set, seconds ahead of the host's clock, and how
     * many sets made it (smartwatch.h), zero in any other slot. */
    bool     mpi;
    uint8_t  mpi_switch, cts, scs;
    uint64_t sw_offset[SNAP_SLOTS];
    uint32_t sw_sets[SNAP_SLOTS];

    /* Version 3's: each Orchestra-90's DACs, zero in any other slot
     * (CoCo §12.10). */
    uint8_t  orch_l[SNAP_SLOTS], orch_r[SNAP_SLOTS];

    /* Version 5's: the Games Master Cartridge's bank and its chip, zero
     * without one (cart.h, sn76489.h). */
    uint8_t   gmc_bank;
    sn76489_t psg;

    /* Version 6's: the timer's count, and the start of the screen. */
    uint64_t tmr_at;
    uint16_t tmr_count;
    bool     tmr_pend, blink_half;
    uint32_t vid_start;
} st_t;

typedef struct {
    uint8_t *b;
    unsigned at;
    bool     out;
    unsigned len;            /* the section's                              */
} walk_t;

/* A walk past the section stops there, and leaves `at` past its end,
 * which test_snapshot checks never happens (snapshot_state_used). */
static void w_bytes(walk_t *w, void *p, unsigned n) {
    if (w->at + n > w->len) {
        w->at = w->len + 1u;
        return;
    }
    if (w->out) memcpy(w->b + w->at, p, n);
    else memcpy(p, w->b + w->at, n);
    w->at += n;
}
static void w_u8(walk_t *w, uint8_t *v) { w_bytes(w, v, 1); }
/* A bool as 0 or 1; a byte other than these reads as 2, which no bool
 * holds, for plausible() to refuse. */
static void w_bool(walk_t *w, bool *v) {
    uint8_t x = *v ? 1u : 0u;
    w_u8(w, &x);
    if (!w->out) *v = x != 0;
}
static void w_u16(walk_t *w, uint16_t *v) {
    uint8_t x[2] = { 0, 0 };
    if (w->out) put16(x, *v);
    w_bytes(w, x, 2);
    if (!w->out) *v = get16(x);
}
static void w_u32(walk_t *w, uint32_t *v) {
    uint8_t x[4] = { 0, 0, 0, 0 };
    if (w->out) put32(x, *v);
    w_bytes(w, x, 4);
    if (!w->out) *v = get32(x);
}
static void w_u64(walk_t *w, uint64_t *v) {
    uint8_t x[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
    if (w->out) put64(x, *v);
    w_bytes(w, x, 8);
    if (!w->out) *v = get64(x);
}

static void w_i16(walk_t *w, int16_t *v) {
    uint16_t x = (uint16_t)*v;
    w_u16(w, &x);
    if (!w->out) *v = (int16_t)x;
}
static void w_i64(walk_t *w, int64_t *v) {
    uint64_t x = (uint64_t)*v;
    w_u64(w, &x);
    if (!w->out) *v = (int64_t)x;
}
static void w_i8(walk_t *w, int8_t *v) {
    uint8_t x = (uint8_t)*v;
    w_u8(w, &x);
    if (!w->out) *v = (int8_t)x;
}

static void port_walk(walk_t *w, mc6821_port_t *p) {
    w_u8(w, &p->out); w_u8(w, &p->ddr); w_u8(w, &p->cr); w_u8(w, &p->in);
    w_bool(w, &p->c1); w_bool(w, &p->c2); w_bool(w, &p->irq_out);
}

static void st_walk(walk_t *w, st_t *s) {
    w_u16(w, &s->ram_k); w_u8(w, &s->cpu_kind); w_u8(w, &s->slot_kind[0]);
    w_bool(w, &s->rom_present); w_bool(w, &s->slot_rom[0]);
    w_bytes(w, s->rom_hash, SHA1_DIGEST_LEN);
    w_bytes(w, s->slot_hash[0], SHA1_DIGEST_LEN);
    w_u32(w, &s->line_ticks);
    w_u16(w, &s->lines_60); w_u16(w, &s->lines_50); w_u16(w, &s->hs_low);
    w_u8(w, &s->fs_low); w_u8(w, &s->sync_lines); w_u8(w, &s->reset_phase);
    w_u8(w, &s->timer_offset); w_u8(w, &s->timer_ticks);

    mc6809_t *c = &s->cpu;
    w_u16(w, &c->pc); w_u16(w, &c->x); w_u16(w, &c->y); w_u16(w, &c->u); w_u16(w, &c->s);
    w_u8(w, &c->a); w_u8(w, &c->b); w_u8(w, &c->dp); w_u8(w, &c->cc);
    w_u16(w, &c->w); w_u16(w, &c->v); w_u8(w, &c->md); w_u8(w, &c->m);
    w_u8(w, &c->tfm_src); w_u8(w, &c->tfm_dst); w_u8(w, &c->tfm_form);
    w_u64(w, &c->cycles); w_u64(w, &c->instructions);
    w_bool(w, &c->nmi_line); w_bool(w, &c->nmi_pending); w_bool(w, &c->nmi_armed);
    w_bool(w, &c->halt);
    w_u8(w, &c->wait); w_u8(w, &c->latch); w_u8(w, &c->active); w_bool(w, &c->stale);
    w_u32(w, &c->undoc_count); w_u16(w, &c->undoc_pc); w_u16(w, &c->undoc_op);

    gime_t *g = &s->gime;
    w_bytes(w, g->reg, sizeof g->reg);
    w_bytes(w, g->mmu, sizeof g->mmu);
    w_bytes(w, g->palette, sizeof g->palette);
    w_u16(w, &g->sam);
    w_u8(w, &g->irq); w_u8(w, &g->firq); w_u8(w, &g->il); w_bool(w, &g->tmr_zero);
    w_bool(w, &g->pb_ddr); w_u8(w, &g->pb);

    port_walk(w, &s->pia0.a); port_walk(w, &s->pia0.b);
    port_walk(w, &s->pia1.a); port_walk(w, &s->pia1.b);

    w_u64(w, &s->tick0); w_u64(w, &s->cyc0); w_u8(w, &s->tpc);
    w_u64(w, &s->line0); w_u64(w, &s->lines_start); w_u64(w, &s->hs_seen);
    w_u32(w, &s->v_next); w_u32(w, &s->v_base); w_u32(w, &s->v_active_lines);
    w_bool(w, &s->v_sync); w_bool(w, &s->v_active); w_bool(w, &s->v_no_border);
    w_u32(w, &s->field_lines); w_u64(w, &s->field_start); w_u32(w, &s->fields);
    w_u64(w, &s->lat_start); w_u16(w, &s->lat_vb); w_u16(w, &s->lat_hb);
    w_bool(w, &s->lat_vb_set); w_bool(w, &s->lat_hb_set);
    w_u64(w, &s->gime_seen); w_u64(w, &s->vbord_due); w_u64(w, &s->tmr_due);
    w_u64(w, &s->il1_due); w_bool(w, &s->il1_level); w_bool(w, &s->blink);
    w_u32(w, &s->vid_b); w_u8(w, &s->vid_row); w_bool(w, &s->vid_advance);
    w_u16(w, &s->vid_stride); w_u16(w, &s->vid_xoff); w_u8(w, &s->vid_border);
    w_u64(w, &s->vid_hb_due); w_u32(w, &s->vid_hb_line); w_bool(w, &s->vid_new_frame);
    for (unsigned i = 0; i < COCO3_PIA_PORTS; i++) w_u64(w, &s->irq_due[i]);
    w_u32(w, &s->sound_level); w_u32(w, &s->sound_edges); w_bool(w, &s->sound_fed);

    w_bool(w, &s->ext_mmuen); w_bool(w, &s->ext_mc3); w_u8(w, &s->ext_task);
    w_bytes(w, s->ext_bank, sizeof s->ext_bank);
    w_u32(w, &s->ext_vbase);

    w_u8(w, &s->dk_latch);
    w_bool(w, &s->dk_halt_enable); w_bool(w, &s->dk_intrq); w_bool(w, &s->dk_nmi);
    w_u8(w, &s->fdc_status); w_u8(w, &s->fdc_track); w_u8(w, &s->fdc_sector);
    w_u8(w, &s->fdc_data); w_u8(w, &s->fdc_cmd);
    w_bool(w, &s->fdc_intrq); w_bool(w, &s->fdc_drq); w_bool(w, &s->fdc_type1);
    w_bool(w, &s->fdc_hold_intrq); w_bool(w, &s->fdc_index_intrq); w_bool(w, &s->fdc_step_in);
    w_u64(w, &s->fdc_head_until);
    w_u8(w, &s->fdc_drive); w_u8(w, &s->fdc_side);
    w_bytes(w, s->fdc_cyl, sizeof s->fdc_cyl);
    w_bool(w, &s->buf_had);
    w_u8(w, &s->buf_drive); w_u8(w, &s->buf_side); w_u8(w, &s->buf_cyl);

    /* Version 2: what version 1 left reserved, zero there. */
    w_bool(w, &s->mpi); w_u8(w, &s->mpi_switch); w_u8(w, &s->cts); w_u8(w, &s->scs);
    for (unsigned i = 1; i < SNAP_SLOTS; i++) {
        w_u8(w, &s->slot_kind[i]); w_bool(w, &s->slot_rom[i]);
        w_bytes(w, s->slot_hash[i], SHA1_DIGEST_LEN);
    }
    for (unsigned i = 0; i < SNAP_SLOTS; i++) {
        w_u64(w, &s->sw_offset[i]); w_u32(w, &s->sw_sets[i]);
    }

    /* Version 3: what version 2 left reserved, zero there. */
    for (unsigned i = 0; i < SNAP_SLOTS; i++) {
        w_u8(w, &s->orch_l[i]); w_u8(w, &s->orch_r[i]);
    }

    /* Version 5: what version 4 left reserved, zero there. */
    sn76489_t *psg = &s->psg;
    w_u8(w, &s->gmc_bank);
    for (unsigned i = 0; i < 8u; i++) w_u16(w, &psg->reg[i]);
    w_u8(w, &psg->sel); w_u8(w, &psg->out); w_bool(w, &psg->pre); w_u16(w, &psg->lfsr);
    for (unsigned i = 0; i < 4u; i++) w_u16(w, &psg->left[i]);
    w_u64(w, &psg->at); w_u32(w, &psg->frac); w_u64(w, &psg->ready);

    /* Version 6: what version 5 left reserved, zero there. */
    w_u64(w, &s->tmr_at); w_u16(w, &s->tmr_count); w_bool(w, &s->tmr_pend);
    w_bool(w, &s->blink_half); w_u32(w, &s->vid_start);

    /* Version 7: what version 6 left reserved, zero there. */
    w_bool(w, &s->vid_lower);
}

unsigned snapshot_state_used(void) {
    static st_t t;
    static uint8_t b[SNAP_STATE_LEN];
    walk_t w = { b, 0, true , SNAP_STATE_LEN };
    st_walk(&w, &t);
    return w.at;
}

/* ---- the machine to and from the state --------------------------------- */

/* A slot's image as CTS shows it: its room in the pool, which repeats
 * through the window (cart_page), so that Disk BASIC's is the SHA-1 the
 * card knows it by (coco3_disk_rom_sha1). Zero with no ROM, whatever the
 * pool holds. */
static void cart_hash(const coco3_t *m, const cart_t *c, uint8_t out[SHA1_DIGEST_LEN]) {
    memset(out, 0, SHA1_DIGEST_LEN);
    if (c->rom && c->rom_room &&
        (c->kind == CART_GMC || c->rom_at <= COCO3_CART_POOL - c->rom_room))
        sha1(cart_rom_bytes(m, c), c->rom_room, out);
}

/* What a power-on chooses, the hashes and the field's shape. */
static void machine_of(const coco3_t *m, st_t *s) {
    const cart_port_t *p = &m->port;
    s->ram_k = (uint16_t)m->cfg.ram_k;
    s->cpu_kind = (uint8_t)m->cfg.cpu;
    s->rom_present = m->rom_present;
    memset(s->rom_hash, 0, SHA1_DIGEST_LEN);
    if (m->rom_present) sha1(m->rom, COCO3_ROM_SIZE, s->rom_hash);
    s->mpi = p->mpi;
    s->mpi_switch = p->switch_slot;
    for (unsigned i = 0; i < SNAP_SLOTS; i++) {
        s->slot_kind[i] = (uint8_t)p->slot[i].kind;
        s->slot_rom[i] = p->slot[i].rom;
        cart_hash(m, &p->slot[i], s->slot_hash[i]);
    }
    s->line_ticks = COCO3_LINE_TICKS;
    s->lines_60 = COCO3_FIELD_LINES;
    s->lines_50 = COCO3_FIELD_LINES_50;
    s->hs_low = (uint16_t)gime_hs_low(&m->gime);     /* with timer_offset, which GIME */
    s->fs_low = COCO3_FS_LOW_LINES;
    s->sync_lines = COCO3_SYNC_LINES;
    s->reset_phase = COCO3_RESET_PHASE;
    s->timer_offset = (uint8_t)gime_timer_offset(&m->gime);
    s->timer_ticks = COCO3_TIMER_TICKS;
}

static void st_from(const coco3_t *m, st_t *s) {
    memset(s, 0, sizeof *s);
    machine_of(m, s);
    s->cpu = m->cpu;
    s->cpu.irq = s->cpu.firq = s->cpu.attn = s->cpu.io_at = 0;
    s->cpu.run_limit = 0;
    s->gime = m->gime;
    s->pia0 = m->pia0;
    s->pia1 = m->pia1;
    s->tick0 = m->tick0; s->cyc0 = m->cyc0; s->tpc = (uint8_t)m->tpc;
    s->line0 = m->line0; s->lines_start = m->lines_start; s->hs_seen = m->hs_seen;
    s->v_next = m->v_next; s->v_base = m->v_base; s->v_active_lines = m->v_active_lines;
    s->v_sync = m->v_sync; s->v_active = m->v_active; s->v_no_border = m->v_no_border;
    s->field_lines = m->field_lines; s->field_start = m->field_start; s->fields = m->fields;
    s->lat_start = m->lat_start; s->lat_vb = m->lat_vb; s->lat_hb = m->lat_hb;
    s->lat_vb_set = m->lat_vb_set; s->lat_hb_set = m->lat_hb_set;
    s->gime_seen = m->gime_seen; s->vbord_due = m->vbord_due; s->tmr_due = m->tmr_due;
    s->il1_due = m->il1_due; s->il1_level = m->il1_level; s->blink = m->blink;
    s->vid_b = m->vid_b; s->vid_row = m->vid_row; s->vid_advance = m->vid_advance;
    s->vid_lower = m->vid_lower;
    s->vid_stride = m->vid_stride; s->vid_xoff = m->vid_xoff; s->vid_border = m->vid_border;
    s->vid_hb_due = m->vid_hb_due; s->vid_hb_line = m->vid_hb_line;
    s->vid_new_frame = m->vid_new_frame;
    s->tmr_at = m->tmr_at; s->tmr_count = m->tmr_count; s->tmr_pend = m->tmr_pend;
    s->blink_half = m->blink_half; s->vid_start = m->vid_start;
    memcpy(s->irq_due, m->irq_due, sizeof s->irq_due);
    s->sound_level = m->sound_level; s->sound_edges = m->sound_edges; s->sound_fed = m->sound_fed;
    s->ext_mmuen = m->ext.mmuen; s->ext_mc3 = m->ext.mc3; s->ext_task = m->ext.task;
    memcpy(s->ext_bank, m->ext.bank, sizeof s->ext_bank);
    s->ext_vbase = m->ext.vbase;

    s->cts = m->port.cts;
    s->scs = m->port.scs;
    for (unsigned i = 0; i < SNAP_SLOTS; i++) {
        const cart_t *c = &m->port.slot[i];
        if (c->kind == CART_ORCH90) {
            s->orch_l[i] = c->u.orch.left;
            s->orch_r[i] = c->u.orch.right;
        }
        if (c->kind != CART_SMARTWATCH) continue;
        s->sw_offset[i] = (uint64_t)c->u.clock.offset;
        s->sw_sets[i] = c->u.clock.sets;
    }
    if (m->port.gmc_slot >= 0) {
        s->gmc_bank = m->port.bank;
        s->psg = m->port.psg;
    }
    if (m->port.rsdos_slot >= 0) {
        const rsdos_t *d = &m->port.dk;
        const wd1793_t *f = &d->fdc;
        s->dk_latch = d->latch;
        s->dk_halt_enable = d->halt_enable; s->dk_intrq = d->intrq; s->dk_nmi = d->nmi;
        s->fdc_status = f->status; s->fdc_track = f->track; s->fdc_sector = f->sector;
        s->fdc_data = f->data; s->fdc_cmd = f->cmd;
        s->fdc_intrq = f->intrq; s->fdc_drq = f->drq; s->fdc_type1 = f->type1;
        s->fdc_hold_intrq = f->hold_intrq; s->fdc_index_intrq = f->index_intrq;
        s->fdc_step_in = f->step_in;
        s->fdc_head_until = f->head_until;
        s->fdc_drive = f->drive; s->fdc_side = f->side;
        for (unsigned i = 0; i < COCO3_DISK_DRIVES; i++) s->fdc_cyl[i] = f->drv[i].cyl;
        if (f->buf_ok && !f->buf_void) {
            s->buf_had = true;
            s->buf_drive = f->buf_drive; s->buf_side = f->buf_side; s->buf_cyl = f->buf_cyl;
        }
    }
}

/* Into a machine that is the state's already (compatible): the RAM aside,
 * which the load reads straight into it. */
static void st_to(const st_t *s, coco3_t *m) {
    mc6809_t *c = &m->cpu;
    *c = s->cpu;
    m->gime = s->gime;
    m->cfg.gime = s->gime.y1987 ? COCO3_GIME_1987 : COCO3_GIME_1986;
    m->pia0 = s->pia0;
    m->pia1 = s->pia1;
    m->tick0 = s->tick0; m->cyc0 = s->cyc0; m->tpc = s->tpc;
    m->line0 = s->line0; m->lines_start = s->lines_start; m->hs_seen = s->hs_seen;
    m->v_next = s->v_next; m->v_base = s->v_base; m->v_active_lines = s->v_active_lines;
    m->v_sync = s->v_sync; m->v_active = s->v_active; m->v_no_border = s->v_no_border;
    m->field_lines = s->field_lines; m->field_start = s->field_start; m->fields = s->fields;
    m->lat_start = s->lat_start; m->lat_vb = s->lat_vb; m->lat_hb = s->lat_hb;
    m->lat_vb_set = s->lat_vb_set; m->lat_hb_set = s->lat_hb_set;
    m->gime_seen = s->gime_seen; m->vbord_due = s->vbord_due; m->tmr_due = s->tmr_due;
    m->il1_due = s->il1_due; m->il1_level = s->il1_level; m->blink = s->blink;
    m->vid_b = s->vid_b; m->vid_row = s->vid_row; m->vid_advance = s->vid_advance;
    m->vid_lower = s->vid_lower;
    m->vid_stride = s->vid_stride; m->vid_xoff = s->vid_xoff; m->vid_border = s->vid_border;
    m->vid_hb_due = s->vid_hb_due; m->vid_hb_line = s->vid_hb_line;
    m->vid_new_frame = s->vid_new_frame;
    m->tmr_at = s->tmr_at; m->tmr_count = s->tmr_count; m->tmr_pend = s->tmr_pend;
    m->blink_half = s->blink_half; m->vid_start = s->vid_start;
    if (s_version < 6u) coco3_state_before_m23(m);
    m->vid_log_n = 0; m->vid_last_ok = false;
    memcpy(m->irq_due, s->irq_due, sizeof m->irq_due);
    m->sound_level = s->sound_level; m->sound_edges = s->sound_edges; m->sound_fed = s->sound_fed;
    m->ext.mmuen = s->ext_mmuen; m->ext.mc3 = s->ext_mc3; m->ext.task = s->ext_task;
    memcpy(m->ext.bank, s->ext_bank, sizeof m->ext.bank);
    m->ext.vbase = s->ext_vbase;

    /* The port's kinds and ROMs are the machine's already (compatible);
     * $FF7F's fields and each SmartWatch's set are put back, the key
     * shut (smartwatch.h), the host's time the machine's own. */
    cart_port_t *p = &m->port;
    p->cts = s->cts;
    p->scs = s->scs;
    for (unsigned i = 0; i < SNAP_SLOTS; i++) {
        cart_t *c = &p->slot[i];
        if (c->kind != CART_RSDOS) c->nmi = c->halt = false;
        if (c->kind == CART_ORCH90) {
            c->u.orch.left = s->orch_l[i];
            c->u.orch.right = s->orch_r[i];
        }
        if (c->kind != CART_SMARTWATCH) continue;
        uint32_t host = c->u.clock.host;
        smartwatch_init(&c->u.clock);
        c->u.clock.host = host;
        c->u.clock.offset = (int64_t)s->sw_offset[i];
        c->u.clock.sets = s->sw_sets[i];
    }
    if (p->gmc_slot >= 0) {
        /* The averaging and the wiring are the machine's own. */
        uint16_t avg = p->psg.avg;
        p->bank = s->gmc_bank;
        p->psg = s->psg;
        p->psg.avg = avg;
        p->psg.attached = true;
    }
    if (p->rsdos_slot >= 0) {
        rsdos_t *d = &m->port.dk;
        wd1793_t *f = &d->fdc;
        d->latch = s->dk_latch;
        d->halt_enable = s->dk_halt_enable; d->intrq = s->dk_intrq; d->nmi = s->dk_nmi;
        f->status = s->fdc_status; f->track = s->fdc_track; f->sector = s->fdc_sector;
        f->data = s->fdc_data; f->cmd = s->fdc_cmd;
        f->intrq = s->fdc_intrq; f->drq = s->fdc_drq; f->type1 = s->fdc_type1;
        f->hold_intrq = s->fdc_hold_intrq; f->index_intrq = s->fdc_index_intrq;
        f->step_in = s->fdc_step_in;
        f->head_until = s->fdc_head_until;
        f->drive = s->fdc_drive; f->side = s->fdc_side;
        for (unsigned i = 0; i < COCO3_DISK_DRIVES; i++) {
            uint8_t cyl = s->fdc_cyl[i], last = f->drv[i].type.tracks ? f->drv[i].type.tracks - 1u : 0u;
            f->drv[i].cyl = cyl < last ? cyl : last;
        }
        wd_restored(f, coco3_ticks(m), s->buf_had, s->buf_drive, s->buf_side, s->buf_cyl);
    }
    /* NMI and HALT, from the controller's latch and chip, follow in
     * coco3_restored (cart_restored). */
}

/* ---- the media ---------------------------------------------------------- */

/* A path into its field, NUL-padded; one too long for the field is
 * written empty, which a port never keeps (COCO3_PATH_MAX). */
static void put_path(uint8_t *p, const char *path) {
    memset(p, 0, COCO3_PATH_MAX);
    size_t n = strlen(path);
    if (n < COCO3_PATH_MAX) memcpy(p, path, n);
}

static void media_encode(const snap_media_t *md, uint8_t out[SNAP_MEDIA_LEN]) {
    memset(out, 0, SNAP_MEDIA_LEN);
    if (!md) return;
    for (unsigned d = 0; d < SNAP_DRIVES; d++) put_path(out + d * COCO3_PATH_MAX, md->disk[d]);
    for (unsigned i = 0; i < SNAP_SLOTS; i++)
        put_path(out + (SNAP_DRIVES + i) * COCO3_PATH_MAX, md->cart[i]);
}


static unsigned media_paths(void) {
    return SNAP_DRIVES + (s_version >= 2u ? SNAP_SLOTS : 1u);
}

static unsigned media_len(void) {
    return s_version >= 2u ? SNAP_MEDIA_LEN : SNAP_MEDIA_LEN_1;
}

static unsigned fixed_len(unsigned version) {
    return SNAP_STATE_LEN + (version >= 3u ? SNAP_SSC_LEN + SNAP_RS232_LEN : 0u) +
           (version >= 4u ? SNAP_SYM12_LEN : 0u) +
           (version >= 2u ? SNAP_MEDIA_LEN : SNAP_MEDIA_LEN_1) + SNAP_MAP_LEN;
}

static bool zero(const uint8_t *p, size_t n) {
    while (n--)
        if (*p++) return false;
    return true;
}

/* Every path ends inside its field, and the reserved bytes are zero. */
static bool media_plausible(const uint8_t in[SNAP_MEDIA_LEN]) {
    unsigned n = media_paths();
    for (unsigned i = 0; i < n; i++)
        if (!memchr(in + i * COCO3_PATH_MAX, 0, COCO3_PATH_MAX)) return false;
    return zero(in + n * COCO3_PATH_MAX, 16u);
}

static void media_decode(const uint8_t in[SNAP_MEDIA_LEN], snap_media_t *md) {
    memset(md, 0, sizeof *md);
    for (unsigned d = 0; d < SNAP_DRIVES; d++) memcpy(md->disk[d], in + d * COCO3_PATH_MAX, COCO3_PATH_MAX);
    for (unsigned i = 0; i + SNAP_DRIVES < media_paths(); i++)
        memcpy(md->cart[i], in + (SNAP_DRIVES + i) * COCO3_PATH_MAX, COCO3_PATH_MAX);
}

/* ---- the RAM's blocks ---------------------------------------------------- */

static unsigned blocks_of(unsigned ram_k) {
    return ram_k / (COCO3_BANK_SIZE / 1024u);
}

static bool map_bit(const uint8_t *map, unsigned b) {
    return (map[b >> 3] >> (b & 7u)) & 1u;
}

static unsigned popcount(const uint8_t *map) {
    unsigned n = 0;
    for (unsigned i = 0; i < SNAP_MAP_LEN; i++)
        for (uint8_t v = map[i]; v; v &= (uint8_t)(v - 1u)) n++;
    return n;
}

/* The map of m's blocks that are not all zero. */
static void map_of(const coco3_t *m, uint8_t map[SNAP_MAP_LEN]) {
    memset(map, 0, SNAP_MAP_LEN);
    unsigned n = blocks_of(m->cfg.ram_k);
    for (unsigned b = 0; b < n; b++) {
        const uint8_t *p = m->ram + (size_t)b * COCO3_BANK_SIZE;
        for (unsigned i = 0; i < COCO3_BANK_SIZE; i += 4u) {
            uint32_t v;
            memcpy(&v, p + i, sizeof v);
            if (v) {
                map[b >> 3] |= (uint8_t)(1u << (b & 7u));
                break;
            }
        }
    }
}

/* ---- plausibility --------------------------------------------------------- */

/* A signed distance between two tick counts. */
static int64_t dist(uint64_t a, uint64_t b) {
    return (int64_t)(a - b);
}

/* Ticks a boundary can stand past the point it was due at: the longest
 * instruction with an interrupt's entry, or a TFM's step, at the slow
 * rate, with room to spare. A field is a long way from it. */
#define SLACK_TICKS 4096
/* The longest field, 50 Hz's, with a line before and after. */
#define FIELD_SPAN  ((int64_t)(COCO3_FIELD_LINES_MOST + 2u) * COCO3_LINE_TICKS)

static bool near(uint64_t t, uint64_t now, int64_t before, int64_t after) {
    int64_t d = dist(t, now);
    return d >= -before && d <= after;
}

#define C_MD_KNOWN (HD6309_MD_NM | HD6309_MD_FM | HD6309_MD_IL | HD6309_MD_D0)
#define LINES_ALL  (MC6809_LINE_IRQ | MC6809_LINE_FIRQ | MC6809_LINE_NMI)

static bool has_rsdos(const st_t *s) {
    for (unsigned i = 0; i < SNAP_SLOTS; i++)
        if (s->slot_kind[i] == CART_RSDOS) return true;
    return false;
}

/* The Games Master Cartridge's bank and chip as sn76489.c keeps them, its
 * next step within one of the state's time, or all zero without one. */
static bool gmc_plausible(const st_t *s, bool fitted) {
    const sn76489_t *c = &s->psg;
    if (!fitted) {
        static const sn76489_t none;
        return !s->gmc_bank && !memcmp(c->reg, none.reg, sizeof c->reg) && !c->sel && !c->out && !c->pre &&
               !c->lfsr && !memcmp(c->left, none.left, sizeof c->left) && !c->at && !c->frac && !c->ready;
    }
    if (s->gmc_bank >= COCO3_BANKED_MAX / COCO3_BANK_ROM || c->sel > 7u || c->out > 15u) return false;
    for (unsigned i = 0; i < 8u; i++)
        if (c->reg[i] > ((i & 1u) ? 0x0Fu : 0x3FFu)) return false;
    for (unsigned i = 0; i < 4u; i++)
        if (!c->left[i] || c->left[i] > PSG_PERIOD_MAX) return false;
    if (!c->lfsr || c->lfsr > 0x7FFFu || c->frac >= PSG_STEP_DEN) return false;
    uint64_t now = s->tick0 + (s->cpu.cycles - s->cyc0) * s->tpc;
    return near(c->at, now, 0, PSG_STEP_NUM / PSG_STEP_DEN + 1u) &&
           (c->ready <= now || near(c->ready, now, 0, PSG_READY_TICKS));
}

/* The port as cart.c keeps it: each slot a kind it can hold, a ROM where
 * the kind takes one, a hash just where there is a ROM, one controller
 * at most, a SmartWatch's set only in a SmartWatch's slot and no further
 * ahead or behind than its calendar reaches; without a Multi-Pak, slot 0
 * alone and $FF7F's fields zero. */
static bool port_plausible(const st_t *s) {
    if (s->mpi_switch > 3u || s->cts > 3u || s->scs > 3u) return false;
    if (!s->mpi && (s->mpi_switch | s->cts | s->scs)) return false;
    unsigned controllers = 0, sscs = 0, paks = 0, syms = 0, gmcs = 0;
    const int64_t reach = SMARTWATCH_LAST - SMARTWATCH_FIRST;
    for (unsigned i = 0; i < SNAP_SLOTS; i++) {
        uint8_t k = s->slot_kind[i];
        bool rom = s->slot_rom[i];
        if (k >= CART_KINDS || k == CART_MPI || k == CART_SDC) return false;
        if (!s->mpi && i > 0 && k != CART_NONE) return false;
        /* A ROM pak has its image; the controller, an Orchestra-90, the
         * RS-232 pak and the Games Master Cartridge may have theirs or not (cart.h); the rest have none,
         * the SSC's ROMs being off CTS. */
        bool may = k == CART_ROM || k == CART_RSDOS || k == CART_ORCH90 || k == CART_RS232 ||
                   k == CART_GMC;
        if ((k == CART_ROM && !rom) || (rom && !may)) return false;
        if (rom == zero(s->slot_hash[i], SHA1_DIGEST_LEN)) return false;
        controllers += k == CART_RSDOS;
        sscs += k == CART_SSC;
        paks += k == CART_RS232;
        syms += k == CART_SYM12;
        gmcs += k == CART_GMC;
        int64_t off = (int64_t)s->sw_offset[i];
        if (k != CART_SMARTWATCH && (off || s->sw_sets[i])) return false;
        if (off < -reach || off > reach) return false;
        if (k != CART_ORCH90 && (s->orch_l[i] | s->orch_r[i])) return false;
    }
    if (controllers > 1u || sscs > 1u || paks > 1u || syms > 1u || gmcs > 1u) return false;
    if (!gmc_plausible(s, gmcs != 0)) return false;
    /* Version 4 knew the kinds before the Games Master Cartridge's, and
     * version 3 those before the Symphony 12's. */
    if (s_version < 5u && gmcs) return false;
    if (s_version < 4u && syms) return false;
    /* Version 2 knew the kinds before the Orchestra-90's (cart.h). */
    if (s_version < 3u) {
        for (unsigned i = 0; i < SNAP_SLOTS; i++)
            if (s->slot_kind[i] > CART_SMARTWATCH) return false;
    }
    /* Version 1 knew one cartridge, empty or the controller, and left the
     * rest of this reserved, zero. */
    if (s_version < 2u) {
        if (s->mpi || (s->slot_kind[0] != CART_NONE && s->slot_kind[0] != CART_RSDOS)) return false;
        for (unsigned i = 0; i < SNAP_SLOTS; i++)
            if (s->sw_offset[i] || s->sw_sets[i]) return false;
    }
    return true;
}

/* The bools as walked: a byte that was neither 0 nor 1 read true, and
 * written back would read 1, so each is checked in the section itself
 * (bools_ok). Here, every field the code divides, indexes, loops or waits
 * by is in the range a running machine keeps it in: a file passes its CRC
 * whoever wrote it, and the machine trusts its fields (EL §8.5). */
static bool plausible(const st_t *s) {
    unsigned ram_k = s->ram_k;
    if (ram_k != 128u && ram_k != 512u && ram_k != 1024u && ram_k != 2048u) return false;
    if (s->cpu_kind > COCO3_CPU_6309) return false;
    if (!s->rom_present && !zero(s->rom_hash, SHA1_DIGEST_LEN)) return false;
    if (!port_plausible(s)) return false;

    /* The CPU: a wait it can be in, a TFM only on the HD6309 and with
     * registers it names, the 6309's mode bits only on it. */
    const mc6809_t *c = &s->cpu;
    bool h = s->cpu_kind == COCO3_CPU_6309;
    if (c->wait > (h ? HD6309_TFM : MC6809_HCF)) return false;
    if (c->tfm_src > 4u || c->tfm_dst > 4u || c->tfm_form > 3u) return false;
    if ((c->md & ~C_MD_KNOWN) || (!h && (c->md || c->w || c->v || c->m))) return false;
    if ((c->latch | c->active) & ~LINES_ALL) return false;

    /* The GIME's six-bit registers, its sources, and the extension's bits
     * within the RAM's: none to 512 KB. */
    const gime_t *g = &s->gime;
    for (unsigned i = 0; i < 16u; i++)
        if ((g->mmu[i] | g->palette[i]) & ~0x3Fu) return false;
    if ((g->irq | g->firq | g->il) & ~0x3Fu) return false;
    uint8_t mask = ram_k >= 2048u ? 0xC0u : ram_k >= 1024u ? 0x40u : 0u;
    if (s->ext_task != 0u && s->ext_task != 8u) return false;
    for (unsigned i = 0; i < 16u; i++)
        if (s->ext_bank[i] & ~mask) return false;
    if (s->ext_vbase & ~((uint32_t)mask << 13)) return false;
    if (!mask && (s->ext_mmuen || s->ext_mc3 || s->ext_task)) return false;

    /* The ticks a cycle takes are the GIME's rate's (coco3.c's retime). */
    if (s->tpc != ((g->sam & GIME_SAM_R1) ? 8u : 16u)) return false;
    if (s->sound_level > COCO3_SOUND_LEVEL_MAX) return false;

    /* The field's shape is checked against the build's (compatible);
     * here, only that the arithmetic on it is sound. */
    if (s->line_ticks != COCO3_LINE_TICKS) return true;   /* SNAP_OTHER_FIELD, later */

    /* Now, from the cycle count: no further from cyc0 than 2^48 cycles,
     * years of guest time. */
    if (s->cyc0 > c->cycles || c->cycles - s->cyc0 > ((uint64_t)1 << 48)) return false;
    uint64_t now = s->tick0 + (c->cycles - s->cyc0) * s->tpc;

    /* The field and its lines: the count since FS's last fall no more
     * than a field (so that neither a field's fall nor a catch-up a line
     * at a time is far off), the line's base about now, HS, the GIME and
     * the line to be caught accounted to about now, and each event due,
     * or none, near now. */
    if (s->field_lines != 0u && s->field_lines != COCO3_FIELD_LINES &&
        s->field_lines != COCO3_FIELD_LINES_50)
        return false;
    if (s->v_next > COCO3_FIELD_LINES_MOST + 1u || s->v_base > s->v_next) return false;
    if (s->vid_hb_line > COCO3_FIELD_LINES_MOST + 1u || s->vid_row > 15u) return false;
    if (s->lat_vb >= COCO3_LINE_TICKS || s->lat_hb >= COCO3_LINE_TICKS) return false;
    if (!near(s->field_start, now, FIELD_SPAN + SLACK_TICKS, 0)) return false;
    if (!near(s->line0, now, FIELD_SPAN + SLACK_TICKS, COCO3_RESET_PHASE + COCO3_LINE_TICKS)) return false;
    if (s->lines_start > s->line0 + COCO3_LINE_TICKS) return false;
    if (!near(s->hs_seen, now, FIELD_SPAN, SLACK_TICKS)) return false;
    if (!near(s->gime_seen, now, FIELD_SPAN, SLACK_TICKS)) return false;
    if (s->vbord_due && !near(s->vbord_due, now, FIELD_SPAN, SLACK_TICKS)) return false;
    if (s->il1_due && !near(s->il1_due, now, SLACK_TICKS, SLACK_TICKS)) return false;
    if (s->vid_hb_due && !near(s->vid_hb_due, now, 2 * COCO3_LINE_TICKS, 2 * COCO3_LINE_TICKS))
        return false;
    /* The timer: never, or no further than its longest count, by lines. */
    if (s->tmr_due != UINT64_MAX &&
        !near(s->tmr_due, now, FIELD_SPAN,
              (int64_t)(0xFFFu + s->timer_offset + 1u) * COCO3_LINE_TICKS))
        return false;
    if (s_version < 7u && s->vid_lower) return false;
    /* Its count, no older than its next expiry's longest, nor past it. */
    if (s_version < 6u) {
        if (s->tmr_at || s->tmr_count || s->tmr_pend || s->blink_half || s->vid_start) return false;
    } else {
        if (s->tmr_count > 0xFFFu + 1u || s->vid_start >= COCO3_RAM_GIME) return false;
        if (s->tmr_due != UINT64_MAX &&
            s->tmr_due - s->tmr_at > (uint64_t)(0xFFFu + 2u) * COCO3_LINE_TICKS)
            return false;   /* past it wraps, and is refused too */
    }
    for (unsigned i = 0; i < COCO3_PIA_PORTS; i++)
        if (s->irq_due[i] && !near(s->irq_due[i], now, FIELD_SPAN, SLACK_TICKS)) return false;

    /* The cartridge, between commands: not busy, a drive and side the
     * latch can select, heads within the drives' reach, and the head's
     * unloading no later than a command's end could have put it. Without
     * the controller, all of it zero. */
    if (has_rsdos(s)) {
        if ((s->fdc_status & WD_ST_BUSY) || s->fdc_drive >= COCO3_DISK_DRIVES || s->fdc_side > 1u)
            return false;
        for (unsigned i = 0; i < COCO3_DISK_DRIVES; i++)
            if (s->fdc_cyl[i] >= COCO3_DISK_TRACKS_MAX) return false;
        if (dist(s->fdc_head_until, now) > (int64_t)(16u * WD_REV_TICKS)) return false;
        if (s->buf_had && (s->buf_drive >= COCO3_DISK_DRIVES || s->buf_side > 1u ||
                           s->buf_cyl >= COCO3_DISK_TRACKS_MAX))
            return false;
    } else {
        static const uint8_t no_cyl[COCO3_DISK_DRIVES];
        if (s->dk_latch || s->dk_halt_enable || s->dk_intrq || s->dk_nmi || s->fdc_status ||
            s->fdc_track || s->fdc_sector || s->fdc_data || s->fdc_cmd || s->fdc_intrq ||
            s->fdc_drq || s->fdc_type1 || s->fdc_hold_intrq || s->fdc_index_intrq ||
            s->fdc_step_in || s->fdc_head_until || s->fdc_drive || s->fdc_side ||
            memcmp(s->fdc_cyl, no_cyl, sizeof no_cyl) || s->buf_had || s->buf_drive ||
            s->buf_side || s->buf_cyl)
            return false;
    }
    return true;
}

/* ---- the Speech/Sound Cartridge and the RS-232 pak (version 3) ---------- */

/* Their sections, field by field, pico-coco's (CoCo §12.5): one walk that
 * writes or reads each, so the two cannot part. Byte 0 is 1 with the
 * cartridge: the SSC live, its ROMs present, or the pak's 6551 fitted;
 * the rest zero without. */
/* Room to walk one section into, and to write one again: shared, since
 * the calls run one at a time (snapshot.h), and SRAM is short. Whoever
 * reads a section into s_try clears it first. */
static union {
    ssc_t   ssc;
    acia_t  acia;
    sym12_t sym12;
} s_try;
static uint8_t s_again[SNAP_SSC_LEN];
_Static_assert(SNAP_RS232_LEN <= sizeof s_again && SNAP_SYM12_LEN <= sizeof s_again &&
               SNAP_STATE_LEN <= sizeof s_again, "the longest section");

/* An AY: the Speech/Sound Cartridge's, or one of the Symphony 12's. */
static void ay_walk(walk_t *w, ay8912_t *a) {
    w_bytes(w, a->reg, sizeof a->reg);
    w_u8(w, &a->addr); w_bool(w, &a->selected); w_u8(w, &a->mode); w_bool(w, &a->driving);
    w_u8(w, &a->bus_out); w_u8(w, &a->port_a_in); w_u32(w, &a->writes); w_u32(w, &a->env_starts);
    w_u64(w, &a->t);
    for (unsigned g = 0; g < AY_GEN_COUNT; g++) { w_i64(w, &a->next[g]); w_u32(w, &a->per[g]); }
    w_u8(w, &a->tone_out); w_u8(w, &a->noise_pre); w_u32(w, &a->rng);
    w_i8(w, &a->env_step); w_u8(w, &a->env_attack);
    w_bool(w, &a->env_hold); w_bool(w, &a->env_alt); w_bool(w, &a->env_holding);
    w_u8(w, &a->stepped); w_u8(w, &a->averaged); w_u16(w, &a->avg_tp); w_bool(w, &a->avg_off);
    w_u32(w, &a->events);
}

static void ssc_walk(walk_t *w, ssc_t *s) {
    tms7000_t *c = &s->cpu;
    w_u16(w, &c->pc); w_u8(w, &c->sp); w_u8(w, &c->st);
    w_bytes(w, c->rf, sizeof c->rf);
    w_u8(w, &c->iocnt0); w_u8(w, &c->t1_reload); w_u8(w, &c->t1_ctl); w_u8(w, &c->t1_dec);
    w_u8(w, &c->t1_pre); w_u8(w, &c->t1_capture); w_u8(w, &c->t1_phase);
    w_bytes(w, c->latch, sizeof c->latch);
    w_bytes(w, c->ddr, sizeof c->ddr);
    for (unsigned i = 0; i < 3u; i++) w_bool(w, &c->line[i]);
    w_bool(w, &c->idle);
    w_u64(w, &c->cycles); w_u64(w, &c->instructions); w_u32(w, &c->illegal);

    w_bytes(w, s->ram, sizeof s->ram);
    w_u8(w, &s->porta); w_u8(w, &s->portb); w_u8(w, &s->portc); w_u8(w, &s->portd);
    w_bool(w, &s->busy); w_u8(w, &s->reset_line);
    w_u64(w, &s->cycle0); w_u64(w, &s->sp_next); w_u32(w, &s->sp_frac);
    w_u32(w, &s->ay_level); w_u32(w, &s->level); w_u32(w, &s->allophones);

    ay_walk(w, &s->ay);

    sp0256_t *p = &s->sp;
    w_u32(w, &p->pc); w_u32(w, &p->stack); w_u32(w, &p->page); w_u8(w, &p->mode);
    w_bool(w, &p->halted); w_bool(w, &p->lrq); w_bool(w, &p->sby); w_u16(w, &p->ald);
    w_bool(w, &p->silent);
    w_i16(w, &p->rpt); w_i16(w, &p->cnt); w_u16(w, &p->per); w_u16(w, &p->rng);
    w_i16(w, &p->amp); w_bool(w, &p->interp);
    for (unsigned i = 0; i < 6u; i++) {
        w_i16(w, &p->b_coef[i]); w_i16(w, &p->f_coef[i]);
        w_i16(w, &p->z[i][0]); w_i16(w, &p->z[i][1]);
    }
    w_bytes(w, p->r, sizeof p->r);
    w_i16(w, &p->out); w_u32(w, &p->samples); w_u32(w, &p->allophones);
}

static void ring_walk(walk_t *w, acia_ring_t *r) {
    w_bytes(w, r->buf, sizeof r->buf);
    w_u16(w, &r->head); w_u16(w, &r->tail); w_u32(w, &r->lost);
}

/* The 6551 and its two rings: the characters on their way to and from
 * the line are the machine's. */
static void acia_walk(walk_t *w, acia_t *a) {
    w_u8(w, &a->control); w_u8(w, &a->command); w_u8(w, &a->status);
    w_u8(w, &a->tdr); w_u8(w, &a->rdr); w_u8(w, &a->irq_src);
    w_bool(w, &a->tx_busy); w_u8(w, &a->tx_shift); w_u64(w, &a->tx_end); w_u64(w, &a->tx_next);
    w_bool(w, &a->rx_busy); w_u8(w, &a->rx_shift); w_u64(w, &a->rx_end);
    w_u64(w, &a->due); w_u32(w, &a->frame);
    ring_walk(w, &a->tx);
    ring_walk(w, &a->rx);
}

unsigned snapshot_ssc_used(void) {
    walk_t w = { s_again, 1, true, SNAP_SSC_LEN };
    ssc_walk(&w, &s_try.ssc);
    return w.at;
}

unsigned snapshot_rs232_used(void) {
    walk_t w = { s_again, 1, true, SNAP_RS232_LEN };
    acia_walk(&w, &s_try.acia);
    return w.at;
}

/* The Symphony 12's (version 4), likewise: byte 0 is 1 with one fitted. */
static void sym12_walk(walk_t *w, sym12_t *s) {
    mc6821_port_t *port[2] = { &s->pia.a, &s->pia.b };
    for (unsigned i = 0; i < 2u; i++) {
        mc6821_port_t *p = port[i];
        w_u8(w, &p->out); w_u8(w, &p->ddr); w_u8(w, &p->cr); w_u8(w, &p->in);
        w_bool(w, &p->c1); w_bool(w, &p->c2); w_bool(w, &p->irq_out);
    }
    w_u8(w, &s->bus); w_u8(w, &s->lines); w_u8(w, &s->tpc);
    w_u64(w, &s->tick0); w_u64(w, &s->cyc0);
    for (unsigned i = 0; i < SYM12_CHIPS; i++) ay_walk(w, &s->ay[i]);
}

unsigned snapshot_sym12_used(void) {
    walk_t w = { s_again, 1, true, SNAP_SYM12_LEN };
    sym12_walk(&w, &s_try.sym12);
    return w.at;
}

static void sym12_encode(const coco3_t *m, uint8_t b[SNAP_SYM12_LEN]) {
    memset(b, 0, SNAP_SYM12_LEN);
    if (m->port.sym12_slot < 0) return;
    b[0] = 1;
    walk_t w = { b, 1, true, SNAP_SYM12_LEN };
    sym12_walk(&w, (sym12_t *)&m->port.sym12);
}

static void ssc_encode(const coco3_t *m, uint8_t b[SNAP_SSC_LEN]) {
    memset(b, 0, SNAP_SSC_LEN);
    if (!cart_ssc_live(&m->port)) return;
    b[0] = 1;
    walk_t w = { b, 1, true, SNAP_SSC_LEN };
    ssc_walk(&w, (ssc_t *)&m->port.ssc);
}

static void acia_encode(const coco3_t *m, uint8_t b[SNAP_RS232_LEN]) {
    memset(b, 0, SNAP_RS232_LEN);
    if (m->port.rs232_slot < 0) return;
    b[0] = 1;
    walk_t w = { b, 1, true, SNAP_RS232_LEN };
    acia_walk(&w, (acia_t *)&m->port.acia);
}

/* A section walked again, writing, gives back the same bytes: every
 * bool 0 or 1, and what the walk does not reach zero. */
static bool walk_exact(const uint8_t *b, unsigned len, void (*walk)(walk_t *, void *), void *t) {
    memset(s_again, 0, len);
    s_again[0] = 1;
    walk_t w = { s_again, 1, true, len };
    walk(&w, t);
    return w.at <= len && memcmp(s_again, b, len) == 0;
}

static void ssc_walk_v(walk_t *w, void *t) { ssc_walk(w, t); }
static void acia_walk_v(walk_t *w, void *t) { acia_walk(w, t); }
static void sym12_walk_v(walk_t *w, void *t) { sym12_walk(w, t); }

/* Could a running cartridge have had this at tick `now`? Its clocks near
 * now, as ssc_run leaves them; the counts it indexes and divides by in
 * range. The rest, a CPU's registers and RAM, any value will do. */
static bool ssc_plausible(const uint8_t b[SNAP_SSC_LEN], uint64_t now) {
    if (b[0] > 1u) return false;
    if (!b[0]) return zero(b + 1, SNAP_SSC_LEN - 1u);
    memset(&s_try, 0, sizeof s_try);
    walk_t w = { (uint8_t *)b, 1, false, SNAP_SSC_LEN };
    ssc_walk(&w, &s_try.ssc);
    if (!walk_exact(b, SNAP_SSC_LEN, ssc_walk_v, &s_try.ssc)) return false;
    const ssc_t *t = &s_try.ssc;
    if (t->cpu.t1_phase >= 8u || t->sp_frac >= SSC_SP_TICKS_DEN) return false;
    if (t->cycle0 > now) return false;
    uint64_t cpu_at = t->cycle0 + t->cpu.cycles * SSC_TICKS_PER_CYCLE;
    if (!near(cpu_at, now, 1024, 1024)) return false;
    if (!near(t->sp_next, now, 0, (int64_t)(2u * SSC_SP_TICKS_NUM / SSC_SP_TICKS_DEN))) return false;
    if (dist(t->cycle0 + t->ay.t * SSC_TICKS_PER_AY, now) > 64) return false;
    for (unsigned g = 0; g < AY_GEN_COUNT; g++)
        if (!t->ay.per[g]) return false;
    if (t->sp.rpt < -1 || t->sp.cnt < -1) return false;
    return true;
}

/* Could a running 6551 have had this at tick `now`? Every event it waits
 * for within a character of now, as acia_run leaves it, its frame its
 * registers', its rings no fuller than they hold, and its IRQ bit its
 * sources'. */
static bool acia_plausible(const uint8_t b[SNAP_RS232_LEN], uint64_t now) {
    if (b[0] > 1u) return false;
    if (!b[0]) return zero(b + 1, SNAP_RS232_LEN - 1u);
    memset(&s_try, 0, sizeof s_try);
    walk_t w = { (uint8_t *)b, 1, false, SNAP_RS232_LEN };
    acia_walk(&w, &s_try.acia);
    if (!walk_exact(b, SNAP_RS232_LEN, acia_walk_v, &s_try.acia)) return false;
    const acia_t *t = &s_try.acia;
    if (t->frame != acia_frame_ticks(t->control, t->command)) return false;
    if (t->irq_src & ~3u) return false;
    if (((t->status & ACIA_SR_IRQ) != 0) != (t->irq_src != 0)) return false;
    if (t->status & (ACIA_SR_DCD | ACIA_SR_DSR | ACIA_SR_PARITY | ACIA_SR_FRAMING)) return false;
    if ((uint16_t)(t->tx.head - t->tx.tail) > COCO3_SERIAL_RING ||
        (uint16_t)(t->rx.head - t->rx.tail) > COCO3_SERIAL_RING)
        return false;
    int64_t fr = (int64_t)t->frame;
    if (t->tx_busy && !near(t->tx_end, now, -1, fr)) return false;
    if (t->rx_busy && !near(t->rx_end, now, -1, fr)) return false;
    if (dist(t->tx_next, now) > fr) return false;
    if (t->due != UINT64_MAX && !near(t->due, now, -1, fr)) return false;
    return true;
}

/* Could a running Symphony 12 have had this at tick `now`, E at tpc ticks
 * a cycle? Its clock the machine's, each PSG whole up to now, as
 * sym12_settle leaves it, and every generator due within its period: one
 * far behind would be stepped event by event all the way. */
static bool sym12_plausible(const uint8_t b[SNAP_SYM12_LEN], uint64_t now, uint32_t tpc) {
    if (b[0] > 1u) return false;
    if (!b[0]) return zero(b + 1, SNAP_SYM12_LEN - 1u);
    memset(&s_try, 0, sizeof s_try);
    walk_t w = { (uint8_t *)b, 1, false, SNAP_SYM12_LEN };
    sym12_walk(&w, &s_try.sym12);
    if (!walk_exact(b, SNAP_SYM12_LEN, sym12_walk_v, &s_try.sym12)) return false;
    const sym12_t *t = &s_try.sym12;
    if (t->tpc != tpc || t->tick0 > now || t->cyc0 > now) return false;
    uint64_t c = sym12_cycle(t, now);
    int64_t k0 = (int64_t)((c + AY_TICK_CYCLES - 1u) / AY_TICK_CYCLES);
    for (unsigned i = 0; i < SYM12_CHIPS; i++) {
        const ay8912_t *a = &t->ay[i];
        if (a->t != c || a->addr >= AY_REG_COUNT || a->mode > AY_BUS_LATCH) return false;
        if (a->env_step < 0 || a->env_step > 15 || a->rng == 0 || a->rng > 0x1FFFFu) return false;
        if (a->tone_out > 7u || a->noise_pre > 1u || a->env_attack > 15u) return false;
        for (unsigned g = 0; g < AY_GEN_COUNT; g++) {
            if (!a->per[g] || a->per[g] > 2u * 0xFFFFu) return false;
            if (g == AY_GEN_ENV && a->env_holding) continue;
            if (a->next[g] < k0 || a->next[g] > k0 + (int64_t)a->per[g]) return false;
        }
    }
    return true;
}

/* Every byte the walk read as a bool is 0 or 1: the walk is run again
 * over the section, writing, and must give back the same bytes; and the
 * reserved part is zero. */
static bool section_exact(const uint8_t st[SNAP_STATE_LEN], const st_t *s) {
    memset(s_again, 0, SNAP_STATE_LEN);
    walk_t w = { s_again, 0, true , SNAP_STATE_LEN };
    st_walk(&w, (st_t *)s);
    return memcmp(s_again, st, SNAP_STATE_LEN) == 0;
}

/* The field's shape, the build's (config.h), and either GIME's. */
static bool same_field(const st_t *s) {
    return s->line_ticks == COCO3_LINE_TICKS && s->lines_60 == COCO3_FIELD_LINES &&
           s->lines_50 == COCO3_FIELD_LINES_50 && s->hs_low == gime_hs_low(&s->gime) &&
           s->fs_low == COCO3_FS_LOW_LINES && s->sync_lines == COCO3_SYNC_LINES &&
           s->reset_phase == COCO3_RESET_PHASE && s->timer_offset == gime_timer_offset(&s->gime) &&
           s->timer_ticks == COCO3_TIMER_TICKS;
}

/* ---- the stream -------------------------------------------------------- */

static uint8_t s_st[SNAP_STATE_LEN];
static uint8_t s_ssc[SNAP_SSC_LEN];
static uint8_t s_acia[SNAP_RS232_LEN];
static uint8_t s_sym12[SNAP_SYM12_LEN];
static uint8_t s_media[SNAP_MEDIA_LEN];
static uint8_t s_map[SNAP_MAP_LEN];
static uint8_t s_piece[1024];
static st_t    s_state, s_mine;

_Static_assert(COCO3_BANK_SIZE % sizeof s_piece == 0, "a block is whole pieces");

snap_status_t snapshot_save(const coco3_t *m, const snap_media_t *media, snap_write_fn write,
                            void *ctx) {
    if (m->port.sdc_slot >= 0) return SNAP_SDC;
    /* Not while the disk controller has a command or a written track in
     * hand: neither is state (rsdos.h). */
    if (coco3_disk_busy(m)) return SNAP_BUSY;

    /* A cartridge with a voice and the Symphony 12 may have been left
     * behind (ssc.h, sn76489.h, sym12.h), which changes nothing but where
     * their clocks stand. */
    cart_voices_run((coco3_t *)m, coco3_ticks(m));
    if (m->port.sym12_slot >= 0) sym12_settle(&((coco3_t *)m)->port.sym12, coco3_ticks(m));
    st_from(m, &s_state);
    memset(s_st, 0, sizeof s_st);
    walk_t w = { s_st, 0, true , SNAP_STATE_LEN };
    st_walk(&w, &s_state);
    ssc_encode(m, s_ssc);
    acia_encode(m, s_acia);
    sym12_encode(m, s_sym12);
    media_encode(media, s_media);
    map_of(m, s_map);
    unsigned n = blocks_of(m->cfg.ram_k), count = popcount(s_map);

    /* The CRC goes in the header, ahead of what it covers; the machine is
     * the buffer, and nothing changes it in between. */
    uint32_t crc = snapshot_crc32(0, s_st, SNAP_STATE_LEN);
    crc = snapshot_crc32(crc, s_ssc, SNAP_SSC_LEN);
    crc = snapshot_crc32(crc, s_acia, SNAP_RS232_LEN);
    crc = snapshot_crc32(crc, s_sym12, SNAP_SYM12_LEN);
    crc = snapshot_crc32(crc, s_media, SNAP_MEDIA_LEN);
    crc = snapshot_crc32(crc, s_map, SNAP_MAP_LEN);
    for (unsigned b = 0; b < n; b++)
        if (map_bit(s_map, b)) crc = snapshot_crc32(crc, m->ram + (size_t)b * COCO3_BANK_SIZE, COCO3_BANK_SIZE);

    uint8_t hdr[SNAP_HEADER_LEN];
    memcpy(hdr, magic, sizeof magic);
    put16(hdr + 8, SNAP_VERSION);
    _Static_assert(SNAP_FIXED_LEN == SNAP_STATE_LEN + SNAP_SSC_LEN + SNAP_RS232_LEN + SNAP_SYM12_LEN +
                   SNAP_MEDIA_LEN + SNAP_MAP_LEN, "version 4's");
    put16(hdr + 10, SNAP_HEADER_LEN);
    put32(hdr + 12, SNAP_FIXED_LEN + count * COCO3_BANK_SIZE);
    put32(hdr + 16, crc);

    if (!write(ctx, hdr, sizeof hdr)) return SNAP_IO;
    if (!write(ctx, s_st, SNAP_STATE_LEN)) return SNAP_IO;
    if (!write(ctx, s_ssc, SNAP_SSC_LEN)) return SNAP_IO;
    if (!write(ctx, s_acia, SNAP_RS232_LEN)) return SNAP_IO;
    if (!write(ctx, s_sym12, SNAP_SYM12_LEN)) return SNAP_IO;
    if (!write(ctx, s_media, SNAP_MEDIA_LEN)) return SNAP_IO;
    if (!write(ctx, s_map, SNAP_MAP_LEN)) return SNAP_IO;
    for (unsigned b = 0; b < n; b++) {
        if (!map_bit(s_map, b)) continue;
        for (uint32_t off = 0; off < COCO3_BANK_SIZE; off += 4096u)
            if (!write(ctx, m->ram + (size_t)b * COCO3_BANK_SIZE + off, 4096u)) return SNAP_IO;
    }
    return SNAP_OK;
}

/* The header: the blocks the payload's length says it holds into
 * *blocks. */
static snap_status_t read_header(snap_read_fn read, void *ctx, uint32_t *crc, unsigned *blocks) {
    uint8_t hdr[SNAP_HEADER_LEN];
    if (!read(ctx, hdr, sizeof hdr)) return SNAP_IO;
    if (memcmp(hdr, magic, sizeof magic) != 0) return SNAP_NOT_SNAPSHOT;
    unsigned v = get16(hdr + 8);
    if (v > SNAP_VERSION) return SNAP_NEWER;
    uint32_t len = get32(hdr + 12), fixed = fixed_len(v);
    if (v == 0 || get16(hdr + 10) != SNAP_HEADER_LEN || len < fixed ||
        (len - fixed) % COCO3_BANK_SIZE || (len - fixed) > COCO3_RAM_MAX)
        return SNAP_NOT_SNAPSHOT;
    s_version = v;
    *crc = get32(hdr + 16);
    *blocks = (len - fixed) / COCO3_BANK_SIZE;
    return SNAP_OK;
}

/* The state, the SSC's and the pak's sections (zero before version 3),
 * the Symphony 12's (before version 4),
 * the media and the map, the CRC run over them; and the state walked
 * into s_state. False on a short read. */
static bool read_fixed(snap_read_fn read, void *ctx, uint32_t *crc) {
    memset(s_media, 0, sizeof s_media);
    memset(s_ssc, 0, sizeof s_ssc);
    memset(s_acia, 0, sizeof s_acia);
    memset(s_sym12, 0, sizeof s_sym12);
    if (!read(ctx, s_st, SNAP_STATE_LEN)) return false;
    *crc = snapshot_crc32(0, s_st, SNAP_STATE_LEN);
    if (s_version >= 3u) {
        if (!read(ctx, s_ssc, SNAP_SSC_LEN) || !read(ctx, s_acia, SNAP_RS232_LEN)) return false;
        *crc = snapshot_crc32(*crc, s_ssc, SNAP_SSC_LEN);
        *crc = snapshot_crc32(*crc, s_acia, SNAP_RS232_LEN);
    }
    if (s_version >= 4u) {
        if (!read(ctx, s_sym12, SNAP_SYM12_LEN)) return false;
        *crc = snapshot_crc32(*crc, s_sym12, SNAP_SYM12_LEN);
    }
    if (!read(ctx, s_media, media_len())) return false;
    if (!read(ctx, s_map, SNAP_MAP_LEN)) return false;
    *crc = snapshot_crc32(*crc, s_media, media_len());
    *crc = snapshot_crc32(*crc, s_map, SNAP_MAP_LEN);
    memset(&s_state, 0, sizeof s_state);
    walk_t w = { s_st, 0, false, SNAP_STATE_LEN };
    st_walk(&w, &s_state);
    /* The part, which the section has as its HS and its timer (same_field):
     * the states made before the 1987 part was here are the 1986's. */
    s_state.gime.y1987 = s_state.hs_low == 72u;
    return true;
}

/* The fixed part's shape: the map names `blocks` blocks, all within the
 * state's RAM. */
static bool shape_ok(unsigned blocks) {
    if (popcount(s_map) != blocks) return false;
    unsigned ram_k = s_state.ram_k;
    unsigned n = ram_k <= 2048u ? blocks_of(ram_k) : 0u;
    for (unsigned b = n; b < COCO3_BLOCKS; b++)
        if (map_bit(s_map, b)) return false;
    return true;
}

static void info_of(const st_t *s, snap_info_t *info) {
    if (!info) return;
    memset(info, 0, sizeof *info);
    info->ram_k = s->ram_k;
    info->cpu = s->cpu_kind == COCO3_CPU_6309 ? COCO3_CPU_6309 : COCO3_CPU_6809;
    info->gime = s->gime.y1987 ? COCO3_GIME_1987 : COCO3_GIME_1986;
    info->rom_present = s->rom_present;
    info->rom_known = s->rom_present && memcmp(s->rom_hash, coco3_rom_sha1, SHA1_DIGEST_LEN) == 0;
    info->mpi = s->mpi;
    info->mpi_switch = s->mpi_switch & 3u;
    for (unsigned i = 0; i < SNAP_SLOTS; i++) {
        uint8_t k = s->slot_kind[i];
        info->slot[i] = k < CART_KINDS && k != CART_MPI ? (cart_kind_t)k : CART_NONE;
        info->slot_rom[i] = s->slot_rom[i];
        if (k == CART_RSDOS)
            info->rsdos_known = s->slot_rom[i] &&
                                memcmp(s->slot_hash[i], coco3_disk_rom_sha1, SHA1_DIGEST_LEN) == 0;
    }
    info->blocks = popcount(s_map);
}

/* Would this state resume on this machine? Could a machine have written
 * it first; then the field, which is the build's: a state refused for
 * anything after it resumes on a machine powered on as its info says.
 * Then the ROM, the RAM, and the CPU and the port. */
static snap_status_t compatible(const coco3_t *m) {
    const st_t *s = &s_state;
    if (!section_exact(s_st, s) || !plausible(s)) return SNAP_NOT_SNAPSHOT;
    if (!same_field(s)) return SNAP_OTHER_FIELD;
    memset(&s_mine, 0, sizeof s_mine);
    machine_of(m, &s_mine);
    if (s->rom_present != s_mine.rom_present ||
        memcmp(s->rom_hash, s_mine.rom_hash, SHA1_DIGEST_LEN) != 0)
        return SNAP_OTHER_ROM;
    if (s->ram_k != s_mine.ram_k) return SNAP_OTHER_RAM;
    if (s->cpu_kind != s_mine.cpu_kind || s->mpi != s_mine.mpi || s->mpi_switch != s_mine.mpi_switch ||
        memcmp(s->slot_kind, s_mine.slot_kind, sizeof s->slot_kind) != 0 ||
        memcmp(s->slot_rom, s_mine.slot_rom, sizeof s->slot_rom) != 0 ||
        memcmp(s->slot_hash, s_mine.slot_hash, sizeof s->slot_hash) != 0)
        return SNAP_OTHER_MACHINE;
    /* The bank within the ROM, which is the machine's too. */
    for (unsigned i = 0; i < SNAP_SLOTS; i++)
        if (s->slot_kind[i] == CART_GMC && s->gmc_bank &&
            s->gmc_bank >= m->port.slot[i].rom_room / COCO3_BANK_ROM)
            return SNAP_NOT_SNAPSHOT;
    /* The Speech/Sound Cartridge, live in both or in neither, and the
     * pak's 6551, fitted in both or neither (its kind says so already);
     * then their clocks near the state's time. */
    if ((s_ssc[0] != 0) != cart_ssc_live(&m->port)) return SNAP_OTHER_MACHINE;
    if ((s_acia[0] != 0) != (m->port.rs232_slot >= 0)) return SNAP_NOT_SNAPSHOT;
    if ((s_sym12[0] != 0) != (m->port.sym12_slot >= 0)) return SNAP_NOT_SNAPSHOT;
    uint64_t now = s->tick0 + (s->cpu.cycles - s->cyc0) * s->tpc;
    if (!ssc_plausible(s_ssc, now) || !acia_plausible(s_acia, now) ||
        !sym12_plausible(s_sym12, now, s->tpc))
        return SNAP_NOT_SNAPSHOT;
    return SNAP_OK;
}

snap_status_t snapshot_peek(snap_read_fn read, void *ctx, snap_info_t *info) {
    uint32_t want;
    unsigned blocks;
    snap_status_t r = read_header(read, ctx, &want, &blocks);
    if (r != SNAP_OK) return r;
    if (!read(ctx, s_st, SNAP_STATE_LEN)) return SNAP_IO;
    memset(&s_state, 0, sizeof s_state);
    walk_t w = { s_st, 0, false, SNAP_STATE_LEN };
    st_walk(&w, &s_state);
    memset(s_map, 0, sizeof s_map);
    info_of(&s_state, info);
    if (info) info->blocks = blocks;
    return SNAP_OK;
}

snap_status_t snapshot_check(const coco3_t *m, snap_read_fn read, void *ctx, snap_info_t *info,
                             snap_media_t *media) {
    uint32_t want, crc;
    unsigned blocks;
    snap_status_t r = read_header(read, ctx, &want, &blocks);
    if (r != SNAP_OK) return r;
    if (!read_fixed(read, ctx, &crc)) return SNAP_IO;
    for (unsigned b = 0; b < blocks; b++) {
        for (uint32_t left = COCO3_BANK_SIZE; left; left -= sizeof s_piece) {
            if (!read(ctx, s_piece, sizeof s_piece)) return SNAP_IO;
            crc = snapshot_crc32(crc, s_piece, sizeof s_piece);
        }
    }
    if (crc != want) return SNAP_CORRUPT;
    if (!shape_ok(blocks) || !media_plausible(s_media)) return SNAP_NOT_SNAPSHOT;
    info_of(&s_state, info);
    if (media) media_decode(s_media, media);
    return compatible(m);
}

snap_status_t snapshot_load(coco3_t *m, snap_read_fn read, void *ctx) {
    uint32_t want, crc;
    unsigned blocks;
    snap_status_t r = read_header(read, ctx, &want, &blocks);
    if (r != SNAP_OK) return r;
    if (!read_fixed(read, ctx, &crc)) return SNAP_IO;
    if (!shape_ok(blocks) || !media_plausible(s_media)) return SNAP_NOT_SNAPSHOT;
    r = compatible(m);
    if (r != SNAP_OK) return r;

    /* From here the machine changes. snapshot_check has read these same
     * bytes and found them whole; a read failing now, or bytes that no
     * longer pass the CRC, is the card failing between the passes, and
     * leaves a machine that needs a power-on. The CRC is run over the RAM
     * as it lands, before the state is put in. A block the file leaves
     * out is zero. */
    unsigned n = blocks_of(m->cfg.ram_k);
    for (unsigned b = 0; b < n; b++) {
        uint8_t *p = m->ram + (size_t)b * COCO3_BANK_SIZE;
        if (!map_bit(s_map, b)) {
            memset(p, 0, COCO3_BANK_SIZE);
            continue;
        }
        if (!read(ctx, p, COCO3_BANK_SIZE)) return SNAP_TORN;
        crc = snapshot_crc32(crc, p, COCO3_BANK_SIZE);
    }
    if (crc != want) return SNAP_TORN;
    st_to(&s_state, m);
    cart_port_t *p = &m->port;
    if (s_ssc[0]) {
        walk_t w = { s_ssc, 1, false, SNAP_SSC_LEN };
        ssc_walk(&w, &p->ssc);
        p->ssc.attached = true;
        p->ssc.quiet_until = 0;
    }
    if (s_acia[0]) {
        walk_t w = { s_acia, 1, false, SNAP_RS232_LEN };
        acia_walk(&w, &p->acia);
    }
    if (s_sym12[0]) {
        walk_t w = { s_sym12, 1, false, SNAP_SYM12_LEN };
        sym12_walk(&w, &p->sym12);   /* the rest is cart_restored's */
    }
    coco3_restored(m);
    return SNAP_OK;
}

const char *snapshot_status_str(snap_status_t st) {
    switch (st) {
    case SNAP_OK:            return "OK";
    case SNAP_IO:            return "read or write failed";
    case SNAP_NOT_SNAPSHOT:  return "not a save state";
    case SNAP_NEWER:         return "from a newer version";
    case SNAP_CORRUPT:       return "damaged (CRC)";
    case SNAP_OTHER_FIELD:   return "another field's timing";
    case SNAP_OTHER_ROM:     return "for another ROM";
    case SNAP_OTHER_RAM:     return "for another RAM size";
    case SNAP_OTHER_MACHINE: return "for another CPU or cartridges";
    case SNAP_BUSY:          return "the disk is busy";
    case SNAP_SDC:           return "not with a CoCo SDC fitted";
    case SNAP_NO_ROM:        return "a ROM it needs is missing";
    case SNAP_TORN:          return "cut short while loading";
    }
    return "?";
}
