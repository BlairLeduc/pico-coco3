/* snap_util.h — what test_snapshot and test_snapshot_rom share: a
 * stream in memory, and the comparison of two machines (design.md §6
 * M12; CoCo §12.5; EL §8.5). From pico-coco's, with the CoCo 3's fields.
 *
 * The comparison reads coco3_t, not the format, so a field the format
 * leaves out shows as a difference rather than as two equal omissions.
 * It covers every field that is machine state: what is not (the PCM,
 * which the sound is compared through, the keys and joysticks, the frame
 * and the trace hook, which are the caller's, the counters for the
 * heartbeat) is named where it is skipped.
 */
#ifndef PICO_COCO3_TEST_SNAP_UTIL_H
#define PICO_COCO3_TEST_SNAP_UTIL_H

#include <stdio.h>
#include <string.h>

#include "coco3.h"
#include "snapshot.h"

typedef struct {
    uint8_t buf[SNAP_FILE_MAX + 16u];
    size_t  len, pos;
    size_t  fail_at;     /* fail the call that would cross this; 0 never */
} mem_t;

static inline bool mem_write(void *ctx, const uint8_t *src, size_t n) {
    mem_t *s = ctx;
    if (s->len + n > sizeof s->buf) return false;
    if (s->fail_at && s->len + n > s->fail_at) return false;
    memcpy(s->buf + s->len, src, n);
    s->len += n;
    return true;
}

static inline bool mem_read(void *ctx, uint8_t *dst, size_t n) {
    mem_t *s = ctx;
    if (s->pos + n > s->len) return false;
    if (s->fail_at && s->pos + n > s->fail_at) return false;
    memcpy(dst, s->buf + s->pos, n);
    s->pos += n;
    return true;
}

static inline snap_status_t mem_save(mem_t *s, const coco3_t *m, const snap_media_t *md) {
    s->len = 0;
    return snapshot_save(m, md, mem_write, s);
}

static inline snap_status_t mem_check(mem_t *s, const coco3_t *m, snap_info_t *info,
                                      snap_media_t *md) {
    s->pos = 0;
    return snapshot_check(m, mem_read, s, info, md);
}

static inline snap_status_t mem_load(mem_t *s, coco3_t *m) {
    s->pos = 0;
    return snapshot_load(m, mem_read, s);
}

/* The payload's CRC again, after a test has changed a byte of it on
 * purpose (snapshot.h's header). */
static inline void mem_recrc(mem_t *s) {
    uint32_t crc = snapshot_crc32(0, s->buf + SNAP_HEADER_LEN, s->len - SNAP_HEADER_LEN);
    for (unsigned i = 0; i < 4; i++) s->buf[16 + i] = (uint8_t)(crc >> (8 * i));
}

/* The sound, compared sample for sample: a restore starts the sample
 * grid at the restored tick (coco3_restored), so the original's grid is
 * started there too, after draining what it had made, and the DC
 * blocker is off in both, its state being the port's and not the
 * machine's. */
#define SNAP_SOUND_MAX (160u * 800u)

static inline void snap_sound_start(coco3_t *m) {
    int16_t scratch[COCO3_AUDIO_BUF_LEN];
    pcm_advance(&m->pcm, (uint32_t)coco3_ticks(m));
    while (coco3_audio_drain(m, scratch, COCO3_AUDIO_BUF_LEN)) {}
    pcm_restart(&m->pcm, (uint32_t)coco3_ticks(m));
}

/* After a field: what it made, onto out at *n. */
static inline void snap_sound_take(coco3_t *m, int16_t *out, size_t *n) {
    int16_t scratch[COCO3_AUDIO_BUF_LEN];
    size_t k;
    while ((k = coco3_audio_drain(m, scratch, COCO3_AUDIO_BUF_LEN)) != 0) {
        if (out && *n + k <= SNAP_SOUND_MAX) memcpy(out + *n, scratch, k * sizeof scratch[0]);
        *n += k;
    }
}

static inline bool snap_same_sound(const int16_t *a, size_t na, const int16_t *b, size_t nb,
                                   const char *what) {
    if (na != nb || na > SNAP_SOUND_MAX) {
        fprintf(stderr, "    %s: %zu samples vs %zu\n", what, na, nb);
        return false;
    }
    for (size_t i = 0; i < na; i++) {
        if (a[i] != b[i]) {
            fprintf(stderr, "    %s: sample %zu of %zu: %d vs %d\n", what, i, na, a[i], b[i]);
            return false;
        }
    }
    return true;
}

#define SNAP_DIFF(cond, ...) \
    do { if (cond) { fprintf(stderr, "    %s: ", what); fprintf(stderr, __VA_ARGS__); \
                     fputc('\n', stderr); return false; } } while (0)

#define SNAP_U64(x) ((unsigned long long)(x))

static inline bool snap_same_port(const mc6821_port_t *p, const mc6821_port_t *q) {
    return p->out == q->out && p->ddr == q->ddr && p->cr == q->cr && p->in == q->in &&
           p->c1 == q->c1 && p->c2 == q->c2 && p->irq_out == q->irq_out;
}

/* A page's pointer as a place: into the machine's RAM, as an offset there
 * with 1 << 30 added, or into the struct, as an offset from it. */
static inline long long snap_place(const coco3_t *m, const uint8_t *p) {
    if (!p) return -1;
    if (p >= m->ram && p <= m->ram + m->ram_mask) return (1ll << 30) + (p - m->ram);
    if (m->cfg.banks && p >= m->cfg.banks && p < m->cfg.banks + COCO3_BANKED_MAX)
        return (1ll << 31) + (p - m->cfg.banks);
    return (const uint8_t *)p - (const uint8_t *)m;
}

/* Every byte of machine state the same. */
static inline bool snap_same(const coco3_t *a, const coco3_t *b, const char *what) {
    SNAP_DIFF(a->cfg.ram_k != b->cfg.ram_k || a->cfg.cpu != b->cfg.cpu || a->cfg.cart != b->cfg.cart,
              "the configuration: %u/%u KB", a->cfg.ram_k, b->cfg.ram_k);
    SNAP_DIFF(a->ram_mask != b->ram_mask, "the RAM's mask");
    for (size_t i = 0; i <= a->ram_mask; i++)
        SNAP_DIFF(a->ram[i] != b->ram[i], "RAM $%06zX %02X vs %02X", i, a->ram[i], b->ram[i]);

    const mc6809_t *x = &a->cpu, *y = &b->cpu;
    SNAP_DIFF(x->pc != y->pc || x->x != y->x || x->y != y->y || x->u != y->u || x->s != y->s ||
              x->a != y->a || x->b != y->b || x->dp != y->dp || x->cc != y->cc,
              "CPU PC %04X/%04X S %04X/%04X A %02X/%02X B %02X/%02X CC %02X/%02X",
              x->pc, y->pc, x->s, y->s, x->a, y->a, x->b, y->b, x->cc, y->cc);
    SNAP_DIFF(x->w != y->w || x->v != y->v || x->md != y->md || x->m != y->m,
              "the HD6309's W %04X/%04X V %04X/%04X MD %02X/%02X M %02X/%02X",
              x->w, y->w, x->v, y->v, x->md, y->md, x->m, y->m);
    SNAP_DIFF(x->tfm_src != y->tfm_src || x->tfm_dst != y->tfm_dst || x->tfm_form != y->tfm_form,
              "the TFM's registers");
    SNAP_DIFF(x->cycles != y->cycles, "cycles %llu vs %llu", SNAP_U64(x->cycles), SNAP_U64(y->cycles));
    SNAP_DIFF(x->instructions != y->instructions, "instructions %llu vs %llu",
              SNAP_U64(x->instructions), SNAP_U64(y->instructions));
    SNAP_DIFF(x->irq != y->irq || x->firq != y->firq || x->nmi_line != y->nmi_line ||
              x->nmi_pending != y->nmi_pending || x->nmi_armed != y->nmi_armed ||
              x->halt != y->halt, "interrupt lines IRQ %02X/%02X FIRQ %02X/%02X",
              x->irq, y->irq, x->firq, y->firq);
    SNAP_DIFF(x->wait != y->wait || x->latch != y->latch || x->active != y->active ||
              x->stale != y->stale || x->attn != y->attn,
              "wait %u/%u latch %02X/%02X active %02X/%02X stale %d/%d attn %u/%u",
              x->wait, y->wait, x->latch, y->latch, x->active, y->active, x->stale, y->stale,
              x->attn, y->attn);
    SNAP_DIFF(x->undoc_count != y->undoc_count || x->undoc_pc != y->undoc_pc ||
              x->undoc_op != y->undoc_op, "undocumented opcodes");

    const gime_t *g = &a->gime, *k = &b->gime;
    for (unsigned i = 0; i < 16u; i++) {
        SNAP_DIFF(g->reg[i] != k->reg[i], "GIME $FF%02X %02X vs %02X", 0x90u + i, g->reg[i], k->reg[i]);
        SNAP_DIFF(g->mmu[i] != k->mmu[i], "bank $FF%02X %02X vs %02X", 0xA0u + i, g->mmu[i], k->mmu[i]);
        SNAP_DIFF(g->palette[i] != k->palette[i], "palette %u", i);
    }
    SNAP_DIFF(g->sam != k->sam, "SAM bits %04X vs %04X", g->sam, k->sam);
    SNAP_DIFF(g->irq != k->irq || g->firq != k->firq || g->il != k->il || g->tmr_zero != k->tmr_zero,
              "GIME requests IRQ %02X/%02X FIRQ %02X/%02X IL %02X/%02X", g->irq, k->irq,
              g->firq, k->firq, g->il, k->il);
    SNAP_DIFF(g->pb_ddr != k->pb_ddr || g->pb != k->pb, "the GIME's snoop of $FF22");

    SNAP_DIFF(!snap_same_port(&a->pia0.a, &b->pia0.a), "PIA0 A");
    SNAP_DIFF(!snap_same_port(&a->pia0.b, &b->pia0.b), "PIA0 B");
    SNAP_DIFF(!snap_same_port(&a->pia1.a, &b->pia1.a), "PIA1 A");
    SNAP_DIFF(!snap_same_port(&a->pia1.b, &b->pia1.b), "PIA1 B");

    SNAP_DIFF(coco3_ticks(a) != coco3_ticks(b), "ticks %llu vs %llu", SNAP_U64(coco3_ticks(a)),
              SNAP_U64(coco3_ticks(b)));
    SNAP_DIFF(a->tick0 != b->tick0 || a->cyc0 != b->cyc0 || a->tpc != b->tpc, "the clock's base");
    SNAP_DIFF(a->line0 != b->line0 || a->lines_start != b->lines_start, "the lines' base");
    SNAP_DIFF(a->hs_seen != b->hs_seen, "HS seen %llu vs %llu", SNAP_U64(a->hs_seen), SNAP_U64(b->hs_seen));
    SNAP_DIFF(a->v_next != b->v_next || a->v_base != b->v_base || a->v_active_lines != b->v_active_lines ||
              a->v_sync != b->v_sync || a->v_active != b->v_active || a->v_no_border != b->v_no_border ||
              a->field_lines != b->field_lines, "the vertical count: next %u/%u base %u/%u",
              (unsigned)a->v_next, (unsigned)b->v_next, (unsigned)a->v_base, (unsigned)b->v_base);
    SNAP_DIFF(a->field_start != b->field_start || a->fields != b->fields, "field start %llu/%llu, %u/%u",
              SNAP_U64(a->field_start), SNAP_U64(b->field_start), (unsigned)a->fields, (unsigned)b->fields);
    SNAP_DIFF(a->lat_start != b->lat_start || a->lat_vb != b->lat_vb || a->lat_hb != b->lat_hb ||
              a->lat_vb_set != b->lat_vb_set || a->lat_hb_set != b->lat_hb_set, "the points kept");
    SNAP_DIFF(a->gime_seen != b->gime_seen || a->vbord_due != b->vbord_due, "GIME seen, VBORD due");
    SNAP_DIFF(a->tmr_due != b->tmr_due, "the timer due %llu vs %llu", SNAP_U64(a->tmr_due),
              SNAP_U64(b->tmr_due));
    SNAP_DIFF(a->tmr_at != b->tmr_at || a->tmr_count != b->tmr_count || a->tmr_pend != b->tmr_pend ||
              a->blink_half != b->blink_half || a->vid_start != b->vid_start,
              "the timer's count %u/%u or the screen's start", a->tmr_count, b->tmr_count);
    SNAP_DIFF(a->il1_due != b->il1_due || a->il1_level != b->il1_level || a->blink != b->blink,
              "EI1 and BLINK");
    SNAP_DIFF(a->vid_b != b->vid_b || a->vid_row != b->vid_row || a->vid_lower != b->vid_lower || a->vid_advance != b->vid_advance ||
              a->vid_stride != b->vid_stride || a->vid_xoff != b->vid_xoff ||
              a->vid_border != b->vid_border || a->vid_new_frame != b->vid_new_frame,
              "the picture's counters: address %05X/%05X", (unsigned)a->vid_b, (unsigned)b->vid_b);
    SNAP_DIFF(a->vid_hb_due != b->vid_hb_due || a->vid_hb_line != b->vid_hb_line,
              "the line to be caught: %llu/%llu", SNAP_U64(a->vid_hb_due), SNAP_U64(b->vid_hb_due));
    for (unsigned i = 0; i < COCO3_PIA_PORTS; i++)
        SNAP_DIFF(a->irq_due[i] != b->irq_due[i], "rise due on port %u: %llu vs %llu", i,
                  SNAP_U64(a->irq_due[i]), SNAP_U64(b->irq_due[i]));
    SNAP_DIFF(a->sound_fed != b->sound_fed || a->sound_level != b->sound_level ||
              a->sound_edges != b->sound_edges, "sound level %u/%u edges %u/%u",
              (unsigned)a->sound_level, (unsigned)b->sound_level, (unsigned)a->sound_edges,
              (unsigned)b->sound_edges);
    SNAP_DIFF(a->rom_present != b->rom_present ||
              (a->rom_present && memcmp(a->rom, b->rom, sizeof a->rom) != 0), "the ROM");

    SNAP_DIFF(a->ext.mask != b->ext.mask || a->ext.mmuen != b->ext.mmuen || a->ext.mc3 != b->ext.mc3 ||
              a->ext.task != b->ext.task || a->ext.vbase != b->ext.vbase ||
              memcmp(a->ext.bank, b->ext.bank, sizeof a->ext.bank) != 0, "the memory extension");
    for (unsigned i = 0; i < COCO3_BLOCKS; i++)
        SNAP_DIFF(a->block[i] - a->ram != b->block[i] - b->ram, "block $%02X's place", i);

    /* The port (cart.h): the Multi-Pak, $FF7F's fields, and each slot,
     * its ROM in the pool and its SmartWatch, the key shut (a load shuts
     * it, smartwatch.h). */
    const cart_port_t *pa = &a->port, *pb = &b->port;
    SNAP_DIFF(pa->mpi != pb->mpi || pa->cts != pb->cts || pa->scs != pb->scs ||
              pa->switch_slot != pb->switch_slot || pa->rsdos_slot != pb->rsdos_slot ||
              pa->pool_used != pb->pool_used, "the port: mpi %d/%d, CTS %u/%u, SCS %u/%u",
              pa->mpi, pb->mpi, pa->cts, pb->cts, pa->scs, pb->scs);
    for (unsigned s = 0; s < COCO3_MPI_SLOTS; s++) {
        const cart_t *p = &pa->slot[s], *q = &pb->slot[s];
        SNAP_DIFF(p->kind != q->kind || p->rom != q->rom || p->autostart != q->autostart ||
                  p->rom_at != q->rom_at || p->rom_room != q->rom_room || p->nmi != q->nmi ||
                  p->halt != q->halt, "slot %u: kind %d/%d", s, (int)p->kind, (int)q->kind);
        SNAP_DIFF(p->rom && memcmp(cart_rom_bytes(a, p), cart_rom_bytes(b, q), p->rom_room) != 0,
                  "slot %u's ROM", s);
        if (p->kind == CART_SMARTWATCH) {
            const smartwatch_t *x = &p->u.clock, *y = &q->u.clock;
            SNAP_DIFF(x->offset != y->offset || x->sets != y->sets || x->host != y->host ||
                      x->open != y->open || x->key != y->key || x->bit != y->bit,
                      "slot %u's SmartWatch: offset %lld/%lld", s, (long long)x->offset,
                      (long long)y->offset);
        }
    }

    /* The RS-DOS controller, and the chip's track in hand, which is not
     * state but is fetched again (wd_restored) and must be the same. */
    if (pa->rsdos_slot >= 0) {
        const rsdos_t *d = &a->port.dk, *e = &b->port.dk;
        const wd1793_t *f = &d->fdc, *h = &e->fdc;
        SNAP_DIFF(d->latch != e->latch || d->halt_enable != e->halt_enable || d->intrq != e->intrq ||
                  d->nmi != e->nmi, "the latch %02X/%02X", d->latch, e->latch);
        SNAP_DIFF(f->status != h->status || f->track != h->track || f->sector != h->sector ||
                  f->data != h->data || f->cmd != h->cmd || f->intrq != h->intrq || f->drq != h->drq,
                  "the WD1793's registers: status %02X/%02X", f->status, h->status);
        SNAP_DIFF(f->type1 != h->type1 || f->hold_intrq != h->hold_intrq ||
                  f->index_intrq != h->index_intrq || f->step_in != h->step_in ||
                  f->head_until != h->head_until || f->phase != h->phase || f->due != h->due ||
                  f->index_due != h->index_due,
                  "the WD1793's command state: phase %u/%u", f->phase, h->phase);
        SNAP_DIFF(f->drive != h->drive || f->side != h->side, "the drive selected");
        for (unsigned i = 0; i < COCO3_DISK_DRIVES; i++)
            SNAP_DIFF(f->drv[i].cyl != h->drv[i].cyl || f->drv[i].loaded != h->drv[i].loaded ||
                      f->drv[i].protect != h->drv[i].protect, "drive %u", i);
        SNAP_DIFF(f->buf_ok != h->buf_ok || f->buf_drive != h->buf_drive || f->buf_side != h->buf_side ||
                  f->buf_cyl != h->buf_cyl || f->nsec != h->nsec ||
                  (f->buf_ok && memcmp(f->buf, h->buf, sizeof f->buf) != 0) ||
                  f->req.get != h->req.get || f->req.put != h->req.put, "the track in hand");
    }

    /* M14's (design.md §6 M14): each Orchestra-90's DACs; the
     * Speech/Sound Cartridge, its chips' registers, RAM and clocks; and
     * the RS-232 pak's 6551 and its rings (acia6551.h). */
    for (unsigned s = 0; s < COCO3_MPI_SLOTS; s++)
        if (pa->slot[s].kind == CART_ORCH90)
            SNAP_DIFF(pa->slot[s].u.orch.left != pb->slot[s].u.orch.left ||
                      pa->slot[s].u.orch.right != pb->slot[s].u.orch.right,
                      "slot %u's Orchestra-90 DACs", s);
    SNAP_DIFF(pa->ssc_slot != pb->ssc_slot || pa->ssc_roms != pb->ssc_roms,
              "the Speech/Sound Cartridge: slot %d/%d", pa->ssc_slot, pb->ssc_slot);
    if (cart_ssc_live(pa)) {
        const ssc_t *p = &pa->ssc, *q = &pb->ssc;
        SNAP_DIFF(p->cpu.pc != q->cpu.pc || p->cpu.sp != q->cpu.sp || p->cpu.st != q->cpu.st ||
                  p->cpu.cycles != q->cpu.cycles || memcmp(p->cpu.rf, q->cpu.rf, sizeof p->cpu.rf) != 0,
                  "the TMS7040: PC %04X/%04X", p->cpu.pc, q->cpu.pc);
        SNAP_DIFF(memcmp(p->ram, q->ram, sizeof p->ram) != 0 || p->busy != q->busy ||
                  p->cycle0 != q->cycle0 || p->sp_next != q->sp_next || p->level != q->level,
                  "the SSC's board: level %u/%u", (unsigned)p->level, (unsigned)q->level);
        SNAP_DIFF(memcmp(p->ay.reg, q->ay.reg, sizeof p->ay.reg) != 0 || p->ay.t != q->ay.t ||
                  p->ay.rng != q->ay.rng, "the AY");
        SNAP_DIFF(p->sp.pc != q->sp.pc || p->sp.lrq != q->sp.lrq || p->sp.sby != q->sp.sby ||
                  p->sp.samples != q->sp.samples, "the SP0256: PC %X/%X", (unsigned)p->sp.pc,
                  (unsigned)q->sp.pc);
    }
    /* M21's, the Symphony 12: its PIA, and each PSG as sym12_settle leaves
     * it. */
    SNAP_DIFF(pa->sym12_slot != pb->sym12_slot, "the Symphony 12: slot %d/%d", pa->sym12_slot,
              pb->sym12_slot);
    if (pa->sym12_slot >= 0) {
        const sym12_t *p = &pa->sym12, *q = &pb->sym12;
        SNAP_DIFF(memcmp(&p->pia, &q->pia, sizeof p->pia) != 0 || p->bus != q->bus ||
                  p->lines != q->lines || p->tpc != q->tpc || p->tick0 != q->tick0 ||
                  p->cyc0 != q->cyc0 || p->due != q->due || p->left != q->left || p->right != q->right,
                  "its board: levels %u/%u", (unsigned)p->left, (unsigned)q->left);
        for (unsigned i = 0; i < SYM12_CHIPS; i++) {
            const ay8912_t *x = &p->ay[i], *y = &q->ay[i];
            SNAP_DIFF(memcmp(x->reg, y->reg, sizeof x->reg) != 0 || x->addr != y->addr ||
                      x->selected != y->selected || x->mode != y->mode || x->t != y->t ||
                      memcmp(x->next, y->next, sizeof x->next) != 0 ||
                      memcmp(x->per, y->per, sizeof x->per) != 0 || x->tone_out != y->tone_out ||
                      x->noise_pre != y->noise_pre || x->rng != y->rng || x->env_step != y->env_step ||
                      x->env_attack != y->env_attack || x->env_holding != y->env_holding ||
                      x->stepped != y->stepped || x->averaged != y->averaged || x->level != y->level,
                      "its PSG %u", i);
        }
    }
    SNAP_DIFF(pa->gmc_slot != pb->gmc_slot || pa->bank != pb->bank,
              "the Games Master Cartridge: slot %d/%d, bank %u/%u", pa->gmc_slot, pb->gmc_slot,
              pa->bank, pb->bank);
    if (pa->gmc_slot >= 0) {
        const sn76489_t *p = &pa->psg, *q = &pb->psg;
        SNAP_DIFF(memcmp(p->reg, q->reg, sizeof p->reg) != 0 || p->sel != q->sel || p->out != q->out ||
                  p->pre != q->pre || p->lfsr != q->lfsr || memcmp(p->left, q->left, sizeof p->left) != 0 ||
                  p->at != q->at || p->frac != q->frac || p->ready != q->ready || p->level != q->level,
                  "the SN76489: level %u/%u", (unsigned)p->level, (unsigned)q->level);
    }
    SNAP_DIFF(pa->rs232_slot != pb->rs232_slot || pa->cart_low != pb->cart_low,
              "the RS-232 pak: slot %d/%d, CART %d/%d", pa->rs232_slot, pb->rs232_slot,
              pa->cart_low, pb->cart_low);
    if (pa->rs232_slot >= 0) {
        const acia_t *p = &pa->acia, *q = &pb->acia;
        SNAP_DIFF(p->control != q->control || p->command != q->command || p->status != q->status ||
                  p->tdr != q->tdr || p->rdr != q->rdr || p->irq_src != q->irq_src,
                  "the 6551's registers: status %02X/%02X", p->status, q->status);
        SNAP_DIFF(p->tx_busy != q->tx_busy || p->tx_shift != q->tx_shift || p->tx_end != q->tx_end ||
                  p->tx_next != q->tx_next || p->rx_busy != q->rx_busy || p->rx_shift != q->rx_shift ||
                  p->rx_end != q->rx_end || p->due != q->due || p->frame != q->frame,
                  "the 6551's characters in hand");
        const acia_ring_t *r[2][2] = { { &p->tx, &q->tx }, { &p->rx, &q->rx } };
        for (unsigned i = 0; i < 2; i++)
            SNAP_DIFF(r[i][0]->head != r[i][1]->head || r[i][0]->tail != r[i][1]->tail ||
                      r[i][0]->lost != r[i][1]->lost ||
                      memcmp(r[i][0]->buf, r[i][1]->buf, sizeof r[i][0]->buf) != 0,
                      "the 6551's %s ring", i ? "receive" : "transmit");
    }

    /* The page table, each pointer as a place in its own machine. */
    for (unsigned pg = 0; pg < COCO3_PAGE_COUNT; pg++) {
        SNAP_DIFF(snap_place(a, a->page[pg].read) != snap_place(b, b->page[pg].read) ||
                  snap_place(a, a->page[pg].write) != snap_place(b, b->page[pg].write),
                  "page $%02X", pg);
    }
    return true;
}

/* A file just saved from `from`, less what version 6 added to its state, as
 * versions before it had it: for a test to give an older number, which it
 * does with the CRC. `from` is brought to what such a file loads as. */
static inline void snap_before_v6(mem_t *m, coco3_t *from) {
    memset(m->buf + SNAP_HEADER_LEN + snapshot_state_used() - SNAP_V6_LEN - SNAP_V7_LEN, 0,
           SNAP_V6_LEN + SNAP_V7_LEN);
    coco3_state_before_m23(from);
    from->vid_lower = false;
}

#endif /* PICO_COCO3_TEST_SNAP_UTIL_H */
