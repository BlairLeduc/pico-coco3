/* coco3.c — the machine (coco3.h, design.md §6 M2, M3).
 *
 * The run loop, the interrupts and the lazy HS are pico-coco's coco.c
 * (CoCo §8.3, §13), with the SAM and the VDG taken out and the GIME's
 * lines and field in their place: XRoar 1.13's coco3.c and tcc1014.c,
 * read 2026-12-05, are the oracle, held by the trace diff
 * (tools/trace/trace-coco3.sh). Nothing of XRoar is copied.
 */

#include "coco3.h"

#include <stddef.h>
#include <string.h>

#include "bus.h"
#include "hot.h"

void coco3_config_default(coco3_config_t *cfg) {
    cfg->ram_k = 512;
    cfg->cpu = COCO3_CPU_6809;
    cfg->gime = COCO3_GIME_1987;
    cfg->cart = CART_NONE;
    for (unsigned i = 0; i < COCO3_MPI_SLOTS; i++) cfg->slot[i] = CART_NONE;
    cfg->mpi_switch = COCO3_MPI_SLOTS - 1u;   /* slot 4, as Tandy's own */
    cfg->banks = NULL;
}

/* ---- the RAM and the memory extension (design.md §6 M11) -------------- */

unsigned coco3_ram_k(unsigned k) {
    return k >= 2048u ? 2048u : k >= 1024u ? 1024u : k >= 512u ? 512u : 128u;
}

/* The RAM's size from `ram_k`, and each block's place in it: a block past
 * the size is its mirror, as the address lines above it are not wired
 * (XRoar's RAM_ORG and its banks of 512 KB). */
static void size_ram(coco3_t *m, unsigned ram_k) {
    m->cfg.ram_k = coco3_ram_k(ram_k);
    m->ram_mask = (uint32_t)m->cfg.ram_k * 1024u - 1u;
    m->ext.mask = m->cfg.ram_k >= 2048u ? 0xC0u : m->cfg.ram_k >= 1024u ? 0x40u : 0u;
    for (unsigned b = 0; b < COCO3_BLOCKS; b++)
        m->block[b] = &m->ram[((uint32_t)b << 13) & m->ram_mask];
}

/* The extension's two bits for a RAM access at `a`, below $FF00: none
 * with its MMUEN clear or in the constant page with its MC3 set, which
 * the GIME gives as $38-$3F and $3F (XRoar's read_byte and write_byte). */
static inline unsigned ext_bits(const coco3_t *m, uint16_t a) {
    if (!m->ext.mmuen || (m->ext.mc3 && a >= 0xFE00u)) return 0;
    return m->ext.bank[m->ext.task | (a >> 13)];
}

/* A write to $FF90-$FFDF, as the extension latches it, where the RAM is
 * over 512 KB. True if it moved the CPU's map. */
static bool ext_write(coco3_t *m, unsigned off, uint8_t v) {
    if (!m->ext.mask) return false;
    bool was_mmuen = m->ext.mmuen, was_mc3 = m->ext.mc3;
    uint8_t was;
    switch (off) {
    case 0x90u:
        m->ext.mmuen = (v & GIME_INIT0_MMUEN) != 0;
        m->ext.mc3 = (v & GIME_INIT0_MC3) != 0;
        return m->ext.mmuen != was_mmuen || m->ext.mc3 != was_mc3;
    case 0x91u:
        was = m->ext.task;
        m->ext.task = (v & GIME_INIT1_TR) ? 8u : 0u;
        return m->ext.task != was;
    case 0x9Bu:
        m->ext.vbase = (uint32_t)(((unsigned)v << 6) & m->ext.mask) << 13;
        return false;
    default:
        if (off < 0xA0u || off >= 0xB0u) return false;
        was = m->ext.bank[off & 15u];
        m->ext.bank[off & 15u] = (uint8_t)(v & m->ext.mask);
        return m->ext.bank[off & 15u] != was;
    }
}

/* A byte of the picture at the GIME's 19-bit address `a`, in the 512 KB
 * the extension gives it (XRoar's fetch_vram). */
static inline uint8_t vram(const coco3_t *m, uint32_t a) {
    uint32_t i = (m->ext.vbase | (a & (COCO3_RAM_GIME - 1u))) & m->ram_mask;
    return m->block[i >> 13][i & (COCO3_BANK_SIZE - 1u)];
}

/* ---- the map ---------------------------------------------------------- */

int32_t COCO3_HOT1(coco3_ram_index)(const coco3_t *m, uint16_t a) {
    unsigned bank;
    if (gime_select(&m->gime, a, &bank) != GIME_SEL_RAM) return -1;
    const uint8_t *p = m->block[bank | ext_bits(m, a)] + (a & (COCO3_BANK_SIZE - 1u));
    return (int32_t)(p - m->ram);
}

/* A page below $FF00 from the GIME's decode: RAM reads and writes fast,
 * the internal ROM reads fast at A & $7FFF (XRoar's rombank_d8 on the
 * CPU's address, whatever the bank), the cartridge's ROM reads fast from
 * the pool (cart_page), and an empty port and a write to ROM take the
 * slow path. */
static inline void map_page(coco3_t *m, unsigned p) {
    page_t *pg = &m->page[p];
    uint16_t a = (uint16_t)(p << 8);
    unsigned bank;
    pg->read = NULL;
    pg->write = NULL;
    switch (gime_select(&m->gime, a, &bank)) {
    case GIME_SEL_RAM:
        pg->read = pg->write = m->block[bank | ext_bits(m, a)] + (a & (COCO3_BANK_SIZE - 1u));
        break;
    case GIME_SEL_ROM:
        if (m->rom_present) pg->read = &m->rom[a & (COCO3_ROM_SIZE - 1u)];
        break;
    case GIME_SEL_CART:
        pg->read = cart_page(m, a);
        break;
    default:
        break;
    }
}

/* The 8 KB of the CPU's map a bank register moves, in either task: slot
 * 0-7. All of it is one bank, decoded once, but for $FE00, which MC3 may
 * hold apart, and $FF00, which stays slow. A game whose sound pages its
 * samples in and out by a FIRQ writes a bank register some 200 times a
 * field, so this is SRAM's, and only the slot's (design.md §6). */
static void COCO3_HOT1(map_slot)(coco3_t *m, unsigned slot) {
    unsigned p = slot * COCO3_SLOT_PAGES, end = p + COCO3_SLOT_PAGES, bank;
    uint16_t a = (uint16_t)(p << 8);
    if (slot == 7u) {
        end = 0xFEu;
        map_page(m, 0xFEu);
    }
    if (gime_select(&m->gime, a, &bank) == GIME_SEL_RAM) {
        uint8_t *r = m->block[bank | ext_bits(m, a)];
        for (; p < end; p++, r += COCO3_PAGE_SIZE) m->page[p].read = m->page[p].write = r;
    } else {
        for (; p < end; p++) map_page(m, p);
    }
}

/* The whole map; $FFxx is always slow. */
static void map(coco3_t *m) {
    for (unsigned s = 0; s < 8u; s++) map_slot(m, s);
    m->page[COCO3_IO_PAGE].read = NULL;
    m->page[COCO3_IO_PAGE].write = NULL;
}

/* ---- time ------------------------------------------------------------- */

uint64_t COCO3_HOT1(coco3_ticks)(const coco3_t *m) {
    return m->tick0 + (m->cpu.cycles - m->cyc0) * m->tpc;
}

static inline bool cart_heard(const coco3_t *m);

/* The ticks a cycle takes: 16, or 8 with R1 set. The GIME's rate does
 * not depend on the address, unlike the SAM's (XRoar's
 * tcc1014_mem_cycle). */
static void retime(coco3_t *m) {
    /* From a write to $FFD8 or $FFD9, the access's own cycle is at the
     * new rate and those before it at the old (XRoar takes the rate after
     * the write, as its cycle ends). Outside an instruction io_at is 0. */
    uint32_t before = m->cpu.io_at & ~MC6809_IO_LAST;
    if (before) before--;
    m->tick0 = coco3_ticks(m) + (uint64_t)before * m->tpc;
    m->cyc0 = m->cpu.cycles + before;
    uint64_t at = m->tick0;
    uint32_t was = m->tpc;
    m->tpc = gime_fast(&m->gime) ? 8u : 16u;
    /* The slow clock keeps the phase RESET gave it against the lines: a
     * write to $FFD8 half a slow cycle out of it takes 8 ticks more
     * (GIMETORT's CPU speed band and what follows it, design.md §7;
     * XRoar has no such wait). */
    if (m->tpc > was && !m->xroar_clock)
        m->tick0 += (m->line0 - COCO3_RESET_PHASE - m->tick0) & 15u;
    /* The Symphony 12's PSGs run on E (sym12.h), and are brought up to the
     * change: a voice the bus hears beside them first, for the pcm's order. */
    if (m->port.sym12_slot >= 0) {
        if (cart_heard(m)) cart_voices_before(m, at);
        sym12_retime(&m->port.sym12, at, m->tick0, m->tpc, m->pcm.num, m->pcm.den);
    }
    /* The slice was sized in cycles at the old rate: end it after this
     * instruction, so the run recomputes it in ticks (coco3_run). */
    mc6809_stop(&m->cpu);
}

/* ---- interrupts ------------------------------------------------------- */

/* PIA0's two outputs and the GIME's IRQ on IRQ, PIA1's and the GIME's
 * FIRQ on FIRQ (XRoar's cpu_cycle). */
static void COCO3_HOT1(update_irq)(coco3_t *m) {
    bool pia0 = mc6821_irq(&m->pia0.a) || mc6821_irq(&m->pia0.b);
    bool pia1 = mc6821_irq(&m->pia1.a) || mc6821_irq(&m->pia1.b);
    bool girq = gime_irq_out(&m->gime), gfirq = gime_firq_out(&m->gime);
    /* Most calls move nothing: a program polling a PIA makes thousands a
     * field, and the CPU's attention stands while its lines do. */
    unsigned irq = (pia0 ? COCO3_IRQ_PIA0 : 0u) | (girq ? COCO3_IRQ_GIME : 0u);
    unsigned firq = (pia1 ? COCO3_FIRQ_PIA1 : 0u) | (gfirq ? COCO3_FIRQ_GIME : 0u);
    if (irq == m->cpu.irq && firq == m->cpu.firq) return;
    mc6809_set_irq(&m->cpu, COCO3_IRQ_PIA0, pia0);
    mc6809_set_irq(&m->cpu, COCO3_IRQ_GIME, girq);
    mc6809_set_firq(&m->cpu, COCO3_FIRQ_PIA1, pia1);
    mc6809_set_firq(&m->cpu, COCO3_FIRQ_GIME, gfirq);
}

/* The PIAs' outputs rise with an enabled edge: a real CoCo 3's IRQ is no
 * later than a cycle would show, at either speed (GIMESCOR, design.md §7).
 * XRoar has them tRS3 later, 1 us, 14 ticks (CoCo §18), and xroar_clock
 * keeps that. Each port's pending rise is a tick, or 0, and the first
 * edge's stands, as XRoar's event does. */
#define TRS3_TICKS 14u

static mc6821_port_t *pia_port(coco3_t *m, unsigned i) {
    switch (i) {
    case 0:  return &m->pia0.a;
    case 1:  return &m->pia0.b;
    case 2:  return &m->pia1.a;
    default: return &m->pia1.b;
    }
}

/* C1 of port `i` takes `level` at tick `t`. One copy, not one in each
 * caller: SRAM is short (hot.h). */
static void __attribute__((noinline)) COCO3_HOT1(c1_edge)(coco3_t *m, unsigned i, bool level, uint64_t t) {
    mc6821_port_t *p = pia_port(m, i);
    bool was = (p->cr & MC6821_CR_IRQ1) != 0;
    bool raise = mc6821_set_c1(p, level);
    if (!was && (p->cr & MC6821_CR_IRQ1)) m->pia_edge[i] = t;
    if (raise && !m->irq_due[i]) {
        m->irq_due[i] = t + (m->xroar_clock ? TRS3_TICKS : 0u);
        if (m->irq_due[i] < m->due_first) m->due_first = m->irq_due[i];
        mc6809_stop(&m->cpu);   /* a new stop point for the slice (coco3_run) */
    }
}

/* The CART line (cart.h). A ROM's, tied to the Q clock, reaches PIA1
 * CB1 as an edge every cycle (CoCo §12.2), so its flag is set again a
 * cycle after anything clears it: a read of port B's data, RESET, or a
 * change of CB1's polarity. XRoar toggles the line every 100 ms instead
 * (its cart.c), and BASIC, which waits for the flag, cannot tell. The
 * same line is the GIME's EI0, which XRoar's GIME edge-detects as each
 * cycle begins (tcc1014_mem_cycle): on Q it takes an edge every cycle,
 * so EI0 is asserted where the enables have it, and latched again as
 * soon as a read of $FF92 or $FF93 clears it (design.md §7). The GIME's
 * `il` keeps the line's level for a write that enables EI0. */
static void COCO3_HOT1(cart_q)(coco3_t *m, uint64_t t) {
    bool q = cart_on_q(&m->port);
    bool line = q || m->port.cart_low;   /* or a 6551's (coco3_cart_line) */
    m->gime.il = (uint8_t)((m->gime.il & ~GIME_INT_EI0) | (line ? GIME_INT_EI0 : 0u));
    if (!q) return;
    bool active = (m->pia1.b.cr & MC6821_CR_C1_RISE) != 0;
    c1_edge(m, 3, !active, t);
    c1_edge(m, 3, active, t);
}

static uint64_t next_due(coco3_t *m) {
    if (m->due_first) return m->due_first;
    uint64_t d = UINT64_MAX;
    for (unsigned i = 0; i < COCO3_PIA_PORTS; i++)
        if (m->irq_due[i] && m->irq_due[i] < d) d = m->irq_due[i];
    m->due_first = d;
    return d;
}

static void COCO3_HOT1(raise_due)(coco3_t *m, uint64_t t) {
    if (t < next_due(m)) return;
    for (unsigned i = 0; i < COCO3_PIA_PORTS; i++)
        if (m->irq_due[i] && m->irq_due[i] <= t) {
            mc6821_raise_c1(pia_port(m, i));   /* only C1s are wired */
            m->irq_due[i] = 0;
        }
    m->due_first = 0;
}

/* ---- HS, on PIA0 CA1 -------------------------------------------------- */

/* Brought up to date lazily (CoCo §8.3, EL §4.3). HS falls as each line
 * from line 1 begins and rises gime_hs_low ticks on; before line 1 it
 * is low, as RESET left the PIA's C1. */

/* Where `t` falls in its line. line0 moves to each field's first line,
 * so the distance fits 32 bits, which the M33 divides in hardware
 * (CoCo's line_tick); a tick before line0 counts back. */
static inline uint32_t mod_line(uint64_t d) {
    return d <= UINT32_MAX ? (uint32_t)d % COCO3_LINE_TICKS : (uint32_t)(d % COCO3_LINE_TICKS);
}

static inline uint32_t line_tick(const coco3_t *m, uint64_t t) {
    if (t >= m->line0) return mod_line(t - m->line0);
    uint32_t r = mod_line(m->line0 - t);
    return r ? COCO3_LINE_TICKS - r : 0u;
}

static bool hs_level(const coco3_t *m, uint64_t t) {
    if (t < m->lines_start) return false;
    return line_tick(m, t) >= gime_hs_low(&m->gime);
}

/* The first HS edge after `t` of the kind CA1 is set to take. */
static uint64_t hs_next_edge(const coco3_t *m, uint64_t t) {
    uint32_t off = (m->pia0.a.cr & MC6821_CR_C1_RISE) ? gime_hs_low(&m->gime) : 0u;
    uint64_t first = m->lines_start + off;
    if (t < first) return first;
    uint32_t in = line_tick(m, t);
    uint32_t past = in >= off ? in - off : in + COCO3_LINE_TICKS - off;
    return t - past + COCO3_LINE_TICKS;
}

static void COCO3_HOT1(hs_catch_up)(coco3_t *m, uint64_t t) {
    if (t <= m->hs_seen) return;
    if (t < m->hs_change) {
        m->hs_seen = t;
        return;
    }
    uint64_t e = hs_next_edge(m, m->hs_seen);
    if (e <= t) {
        bool active = (m->pia0.a.cr & MC6821_CR_C1_RISE) != 0;
        c1_edge(m, 0, !active, e);
        c1_edge(m, 0, active, e);
    }
    c1_edge(m, 0, hs_level(m, t), t);
    m->hs_seen = t;
    if (t < m->lines_start) {
        m->hs_change = m->lines_start + gime_hs_low(&m->gime);
    } else {
        uint32_t in = line_tick(m, t);
        m->hs_change = t - in + (in < gime_hs_low(&m->gime) ? gime_hs_low(&m->gime) : COCO3_LINE_TICKS);
    }
}

/* ---- the line's timing points ---------------------------------------- */

static inline uint32_t vb_now(const coco3_t *m) {
    return m->xroar_clock ? gime_vb_ticks(&m->gime) : gime_fs_ticks(&m->gime);
}

/* The vertical-border point of the line beginning at tick `l`, and its
 * horizontal-border point, by the mode now, or as a write within that
 * line kept them (coco3.h). */
static uint32_t vb_of(const coco3_t *m, uint64_t l) {
    return (m->lat_vb_set && l == m->lat_start) ? m->lat_vb : vb_now(m);
}

static uint32_t hb_of(const coco3_t *m, uint64_t l) {
    return (m->lat_hb_set && l == m->lat_start) ? m->lat_hb : gime_hb_ticks(&m->gime);
}

/* Before a write at `w` that moves the points: XRoar takes the
 * vertical-border point as the line begins and the horizontal as it
 * reaches the vertical, so the line `w` falls in keeps what it had. */
static void keep_points(coco3_t *m, uint64_t w) {
    if (w < m->lines_start) return;   /* no line has begun */
    uint64_t l = w - line_tick(m, w);
    if (!m->lat_vb_set || m->lat_start != l) {
        m->lat_start = l;
        m->lat_vb = (uint16_t)vb_now(m);
        m->lat_vb_set = true;
        m->lat_hb_set = false;
    }
    if (!m->lat_hb_set && w >= l + vb_of(m, l)) {
        m->lat_hb = (uint16_t)gime_hb_ticks(&m->gime);
        m->lat_hb_set = true;
    }
}

/* The first horizontal-border point after `t`, on a line from line 1. */
static uint64_t hb_next(const coco3_t *m, uint64_t t) {
    uint64_t l = t < m->lines_start ? m->lines_start : t - line_tick(m, t);
    uint64_t e = l + hb_of(m, l);
    if (e <= t) {
        l += COCO3_LINE_TICKS;
        e = l + hb_of(m, l);
    }
    return e;
}

/* ---- the field: FS on PIA0 CB1, and VBORD ----------------------------- */

static uint64_t line_at(const coco3_t *m, uint32_t n) {
    return m->line0 + (uint64_t)n * COCO3_LINE_TICKS;
}

/* The next line on which XRoar's vertical count does anything (its
 * do_vb_irq, which steps on every line). */
static uint32_t v_line_xroar(const coco3_t *m) {
    uint32_t n = m->field_lines, c;
    if (m->v_sync) {
        c = m->v_base + (m->v_next <= m->v_base + COCO3_FS_LOW_LINES ? COCO3_FS_LOW_LINES
                                                                       : COCO3_SYNC_LINES);
    } else if (!m->v_active) {
        unsigned b = m->v_no_border ? GIME_LINES_FOREVER : gime_top_border(&m->gime);
        c = b == GIME_LINES_FOREVER ? UINT32_MAX : m->v_base + (b ? b : 1u);
    } else {
        c = m->v_base + (m->v_active_lines ? m->v_active_lines : 1u);
    }
    if (c < n) n = c;
    return n < m->v_next ? m->v_next : n;
}

/* The next line on which the vertical count does anything, from v_next. */
static uint32_t v_line(const coco3_t *m) {
    uint32_t from = m->v_next;
    if (m->frame) return from;        /* the picture steps every line */
    if (m->xroar_clock) return v_line_xroar(m);
    if (!m->field_lines) return from;
    uint32_t n = gime_last_line(&m->gime, from);
    if (m->v_sync) {
        uint32_t rise = from > COCO3_FS_LOW_LINES ? from : COCO3_FS_LOW_LINES;
        if (rise < n) n = rise;
    }
    uint32_t c = m->v_active ? gime_end_line(&m->gime) : gime_first_line(&m->gime);
    return c >= from && c < n ? c : n;
}

/* Its tick: that line's vertical-border point. */
static uint64_t v_tick(const coco3_t *m) {
    uint64_t l = line_at(m, v_line(m));
    return l + vb_of(m, l);
}

/* ---- the picture ------------------------------------------------------ */

static unsigned vid_rowmask(const coco3_t *m) {
    const gime_t *g = &m->gime;
    return video_rowmask(g->reg[0], g->reg[8], g->pb, (uint8_t)(g->sam & 7u));
}

/* The row counter at `row`. With it goes the half a semigraphics block is
 * in, a latch: count 5 sets the lower, and only count 15 the upper again,
 * so with VSC under 11 every line is of the lower (design.md §7, M24). It
 * works in the CoCo 1/2's text and at LPR 6. */
static void vid_count(coco3_t *m, unsigned row) {
    const gime_t *g = &m->gime;
    bool on = gime_coco(g) ? !(g->pb & 0x80u) : (g->reg[8] & 7u) == 6u;
    m->vid_row = (uint8_t)(row & 15u);
    m->vid_lower = on && m->vid_row != 15u && ((m->vid_row & 5u) == 5u || m->vid_lower);
}

/* At a line's VB point, before the field counts it (XRoar's do_vb_irq):
 * in the picture, a row whose count is done moves the address on; the
 * offset, the stride and the border are taken for the line. */
static void vid_vb(coco3_t *m) {
    const gime_t *g = &m->gime;
    bool coco = gime_coco(g);
    if (m->v_active) {
        unsigned mask = vid_rowmask(m);
        if ((m->vid_row & mask) == mask) {
            vid_count(m, coco ? g->reg[12] : 0u);
            m->vid_advance = true;
        }
        if (!coco && (g->reg[8] & 7u) == 7u) m->vid_advance = false;   /* XRoar's, for BOINK */
        if (m->vid_advance) m->vid_b = video_next_row(m->vid_b, m->vid_stride, g->y1987);
    }
    m->vid_xoff = (uint16_t)((g->reg[15] & 0x7Fu) << 1);
    m->vid_stride = (uint16_t)video_stride(g->reg[0], g->reg[8], g->reg[9], g->pb,
                                           (uint8_t)(g->sam & 7u), g->reg[15]);
    if (!coco) {
        m->vid_border = g->reg[10] & 0x3Fu;
    } else if (!(g->pb & 0x80u)) {
        /* The VDG's text: its border black, or in the text modes the
         * T1 colours GM2 without GM1 gives. */
        bool text = !(g->pb & 0x20u) && (g->pb & 0x40u);
        m->vid_border = text ? ((g->pb & 0x08u) ? 0x26u : 0x12u) : 0u;
    } else {
        m->vid_border = g->palette[(g->pb & 0x08u) ? 11u : 9u];
    }
}

/* The screen's start, from VOFF (or the SAM's F). The 1986 part takes it
 * as the active area begins, so that a write in the top border is that
 * field's (GIMETORT's header); the 1987 as FS rises, and shows it from the
 * next picture on (design.md §7). */
static uint32_t vid_voff(const gime_t *g) {
    uint32_t y = ((uint32_t)g->reg[13] << 11) | ((uint32_t)g->reg[14] << 3);
    if (gime_coco(g)) y = (y & 0x701FFu) | ((uint32_t)((g->sam >> 3) & 0x7Fu) << 9);
    return y;
}

/* ---- the screen as text (coco3_text_row) ------------------------------- */

static bool text_mode(const gime_t *g) {
    return gime_coco(g) ? !(g->pb & 0x80u) : !(g->reg[8] & 0x80u);
}

unsigned coco3_text_rows(const coco3_t *m) {
    const gime_t *g = &m->gime;
    if (!text_mode(g)) return 0;
    if (gime_coco(g)) return 16u;
    /* From 0, the counter ends a row at the first count with its masked
     * bits all set: `mask` lines, or one; a mask of 16 never ends one. A
     * row the field cuts short is still shown: WIDTH 40's 25th is 7 of 8. */
    unsigned lines = gime_active_lines(g), mask = vid_rowmask(m);
    if (lines == GIME_LINES_FOREVER || mask > 15u) return 0;
    unsigned per = mask ? mask : 1u;
    return (lines + per - 1u) / per;
}

bool coco3_text_row(const coco3_t *m, unsigned r, char *out, unsigned size) {
    const gime_t *g = &m->gime;
    if (size) out[0] = 0;
    if (size < 2u || r >= coco3_text_rows(m)) return false;
    uint32_t y = vid_voff(g);
    unsigned n = 0;
    if (gime_coco(g)) {
        unsigned cols = (g->reg[9] & 0x10u) ? 64u : 32u;
        while (r--) y = video_next_row(y, cols, g->y1987);
        for (unsigned c = 0; c < cols && n + 1u < size; c++) {
            uint8_t v = vram(m, y + c), ch = v & 0x3Fu;
            ch = ch < 0x20u ? (uint8_t)(ch + 0x40u) : ch;
            out[n++] = (v & 0x80u) ? '#' : (char)ch;
        }
    } else {
        uint8_t sam_v = (uint8_t)(g->sam & 7u);
        unsigned step = (g->reg[9] & 1u) ? 2u : 1u;
        unsigned cols = video_line_bytes(g->reg[0], g->reg[8], g->reg[9], g->pb, sam_v) / step;
        unsigned stride = video_stride(g->reg[0], g->reg[8], g->reg[9], g->pb, sam_v, g->reg[15]);
        bool hven = (g->reg[15] & 0x80u) != 0;
        unsigned x = hven ? (unsigned)(g->reg[15] & 0x7Fu) << 1 : 0u;
        uint32_t row = y;
        while (r--) row = video_next_row(row, stride, g->y1987);
        for (unsigned c = 0; c < cols && n + 1u < size; c++) {
            unsigned off = x + c * step;
            uint32_t a = hven ? (row & ~0xFFu) | ((row + off) & 0xFFu) : row + off;
            uint8_t ch = vram(m, a) & 0x7Fu;
            out[n++] = ch >= 0x20u && ch < 0x7Fu ? (char)ch : '.';
        }
    }
    while (n && out[n - 1u] == ' ') n--;
    out[n] = 0;
    return true;
}

/* The picture begins: its start, and the row counter from VSC. */
static void vid_begin(coco3_t *m) {
    const gime_t *g = &m->gime;
    m->vid_b = g->y1987 && !m->xroar_clock ? m->vid_start : vid_voff(g);
    unsigned row = g->reg[12] & 15u;
    if (!gime_coco(g)) {
        unsigned mask = vid_rowmask(m);
        if ((row & mask) == mask) row = 0;
    }
    vid_count(m, row);
}

/* The registers a line is drawn by, as video.h numbers them: the
 * border is BRDR in the GIME's modes, else what the VB point took. */
static void vid_regs(const coco3_t *m, uint8_t r[VIDEO_REGS]) {
    const gime_t *g = &m->gime;
    memcpy(r, g->palette, 16);
    r[VIDEO_R_INIT0] = g->reg[0];
    r[VIDEO_R_VMODE] = g->reg[8];
    r[VIDEO_R_VRES] = g->reg[9];
    r[VIDEO_R_BORDER] = gime_coco(g) ? m->vid_border : (uint8_t)(g->reg[10] & 0x3Fu);
    r[VIDEO_R_PB] = g->pb;
    r[VIDEO_R_SAM_V] = (uint8_t)(g->sam & 7u);
}

/* A field with more lines than 60 Hz has, whose frame needs them all. */
static bool field_tall(const coco3_t *m) { return m->field_lines > COCO3_FIELD_LINES; }

/* A write at `w` that took the registers from `was` to what they are
 * now: each that moved is kept for its line (video.h), holding the value
 * it replaced until the line is caught, or, in the right border of the
 * line caught last, what it now is. `mark` is the palette register read or
 * written, kept though it did not move, since the access itself shows
 * (design.md §7), or VIDEO_REGS for none. */
static void COCO3_HOT1(vid_log)(coco3_t *m, uint64_t w, const uint8_t was[VIDEO_REGS], unsigned mark) {
    video_frame_t *f = m->frame;
    if (w < m->lines_start) return;
    uint8_t now[VIDEO_REGS];
    vid_regs(m, now);
    uint64_t l = w - line_tick(m, w);
    bool slow = !gime_fast(&m->gime);
    unsigned pos = (unsigned)(w - l) + (slow ? COCO3_VIDEO_SLOW_TICKS : 0u);
    if (m->vid_log_n && (m->vid_log_line != l || m->vid_log0 + m->vid_log_n != f->nchg)) {
        /* Those of a line never caught. */
        if (m->vid_log0 + m->vid_log_n == f->nchg) f->nchg = m->vid_log0;
        m->vid_log_n = 0;
    }
    bool caught = m->vid_last_ok && l == m->vid_last_line;
    for (unsigned i = 0; i < VIDEO_REGS; i++) {
        if (was[i] == now[i] && i != mark) continue;
        if (f->nchg >= video_pool_size(f)) return;
        if (caught) {
            video_line_t *cl = &f->line[m->vid_last_r];
            if (pos >= video_window_tick(cl) + COCO3_VIDEO_WIDTH +
                           COCO3_VIDEO_LAG_MODE ||
                cl->nchg == 255u || cl->chg0 + cl->nchg != f->nchg)
                return;
            video_pool(f)[f->nchg++] = (video_change_t){ .at = (uint16_t)(pos & 0x7FFFu), .slow = slow, .reg = (uint8_t)i, .v = now[i] };
            cl->nchg++;
            continue;
        }
        /* Before the line shows, the write is only how it begins. */
        if (pos <= COCO3_VIDEO_FIRST_TICK + COCO3_VIDEO_LAG_BORDER) return;
        if (!m->vid_log_n) {
            m->vid_log_line = l;
            m->vid_log0 = f->nchg;
        }
        if (m->vid_log_n == 255u) return;
        video_pool(f)[f->nchg++] = (video_change_t){ .at = (uint16_t)(pos & 0x7FFFu), .slow = slow, .reg = (uint8_t)i, .v = was[i] };
        m->vid_log_n++;
    }
}

/* At a line's HB point: the line is caught, its bytes read from RAM as
 * they are now (XRoar renders the active area here), and the row
 * counter moves on (do_hb_irq). The registers are the line's as it
 * began, its writes within it undone, which then hold what each wrote;
 * where one moved the mode, every byte a line can fetch is read. */
static void vid_hb(coco3_t *m) {
    uint32_t hb_tick = line_tick(m, m->vid_hb_due);
    uint64_t start = m->vid_hb_due - hb_tick;
    m->vid_hb_due = 0;
    video_frame_t *f = m->frame;
    if (f && !m->v_sync && m->vid_hb_line >= COCO3_SYNC_LINES &&
        m->vid_hb_line - COCO3_SYNC_LINES <
            ((m->vid_new_frame ? field_tall(m) : f->tall) ? COCO3_FRAME_LINES
                                                          : COCO3_FRAME_LINES_60)) {
        unsigned r = m->vid_hb_line - COCO3_SYNC_LINES;
        if (m->vid_new_frame) {
            f->lines = 0;
            f->field = m->fields;
            /* The writes kept for this line move to the pool's start,
             * which is where this field's lines leave it. */
            const video_change_t *pool = video_pool(f);
            f->tall = field_tall(m);
            if (m->vid_log_n && m->vid_log0 + m->vid_log_n == f->nchg) {
                const video_change_t *kept = pool + m->vid_log0;
                memmove(video_pool(f), kept, m->vid_log_n * sizeof *kept);
                m->vid_log0 = 0;
                f->nchg = m->vid_log_n;
            } else {
                m->vid_log_n = 0;
                f->nchg = 0;
            }
            m->vid_new_frame = false;
        }
        /* Lines missed, by a frame given part way down a field. */
        for (unsigned i = f->lines; i < r; i++) {
            f->line[i].kind = VIDEO_NONE;
            f->line[i].nchg = 0;
        }
        video_line_t *l = &f->line[r];
        uint8_t st[VIDEO_REGS];
        vid_regs(m, st);
        unsigned nchg = 0;
        bool remode = false;
        if (m->vid_log_n && m->vid_log_line == start &&
            m->vid_log0 + m->vid_log_n == f->nchg) {
            nchg = m->vid_log_n;
            for (unsigned i = nchg; i--;) {
                video_change_t *c = &video_pool(f)[m->vid_log0 + i];
                uint8_t v = st[c->reg];
                st[c->reg] = c->v;
                c->v = v;
                remode |= c->reg >= VIDEO_R_INIT0 && c->reg != VIDEO_R_BORDER;
            }
            l->chg0 = m->vid_log0;
        } else if (m->vid_log_n && m->vid_log0 + m->vid_log_n == f->nchg) {
            f->nchg = m->vid_log0;
        }
        m->vid_log_n = 0;
        l->nchg = (uint8_t)nchg;
        if (!nchg) l->chg0 = f->nchg;
        m->vid_last_ok = true;
        m->vid_last_line = start;
        m->vid_last_r = (uint16_t)r;
        l->kind = m->v_active ? VIDEO_ACTIVE : VIDEO_BORDER;
        l->border = st[VIDEO_R_BORDER];
        l->init0 = st[VIDEO_R_INIT0];
        l->vmode = st[VIDEO_R_VMODE];
        l->vres = st[VIDEO_R_VRES];
        l->pb = st[VIDEO_R_PB];
        l->sam_v = st[VIDEO_R_SAM_V];
        l->row = m->vid_row;
        l->lower = m->vid_lower;
        l->blink = m->blink;
        l->y1987 = m->gime.y1987;
        l->start = (uint8_t)(hb_tick - (hb_tick >= 800u ? 640u : 512u));
        memcpy(l->palette, st, sizeof l->palette);
        l->nbytes = 0;
        if (m->v_active) {
            unsigned n = remode ? COCO3_VIDEO_LINE_BYTES
                                : video_line_bytes(l->init0, l->vmode, l->vres, l->pb, l->sam_v);
            /* The line's bytes are in the 256 from vid_b: where those are
             * in one block, its place is found once, not a byte at a time
             * (design.md §6 M11). */
            uint32_t b = m->vid_b, i = (m->ext.vbase | (b & (COCO3_RAM_GIME - 1u))) & m->ram_mask;
            if (!(b & 1u) && (i & (COCO3_BANK_SIZE - 1u)) + 0x100u <= COCO3_BANK_SIZE) {
                const uint8_t *p = m->block[i >> 13] + (i & (COCO3_BANK_SIZE - 1u));
                unsigned x = m->vid_xoff & 0xFEu;
                /* A word at a time where the line does not wrap: the
                 * picture is the most of what core 0 reads from PSRAM. */
                if (x + n <= 0x100u && !(n & 3u)) {
                    for (unsigned k = 0; k < n; k += 4u) {
                        uint32_t w;
                        memcpy(&w, p + x + k, 4);
                        memcpy(l->data + k, &w, 4);
                    }
                } else for (unsigned k = 0; k < n; k += 2u) {
                    unsigned o = (x + k) & 0xFEu;
                    l->data[k] = p[o];
                    l->data[k + 1u] = p[o + 1u];
                }
            } else {
                for (unsigned k = 0; k < n; k += 2u) {
                    uint32_t a = (b + ((m->vid_xoff + k) & 0xFFu)) & ~1u;
                    l->data[k] = vram(m, a);
                    l->data[k + 1u] = vram(m, a + 1u);
                }
            }
            l->nbytes = (uint8_t)n;
        }
        if (r + 1u > f->lines) f->lines = (uint16_t)(r + 1u);
    } else {
        m->vid_last_ok = false;
    }
    m->vid_advance = false;
    if (m->v_active) {
        unsigned mask = vid_rowmask(m);
        vid_count(m, m->vid_row + 1u);
        if ((m->vid_row & mask) == mask) m->vid_advance = true;
    }
}

/* FS falls on line n, at tick e, and the next field's count begins. */
static uint32_t v_fall(coco3_t *m, uint32_t n, uint64_t e) {
    const gime_t *g = &m->gime;
    c1_edge(m, 1, false, e);
    m->field_start = e;
    m->fields++;
    m->field_lines = (g->reg[8] & 0x08u) ? COCO3_FIELD_LINES_50 : COCO3_FIELD_LINES;
    unsigned a = gime_active_lines(g);
    m->v_active_lines = a == 201u ? 199u : a;   /* XRoar's, at 50 Hz too */
    m->v_sync = true;
    m->v_no_border = false;
    m->line0 = line_at(m, n);
    m->v_base = 0;
    m->v_next = 1;
    m->vid_new_frame = true;
    return 0;
}

static void v_begin(coco3_t *m) {
    m->v_active = true;
    m->gime.il &= (uint8_t)~GIME_INT_VBORD;
    vid_begin(m);
}

static void v_end(coco3_t *m, uint64_t e) {
    m->vbord_due = e;          /* VBORD, which gime_catch_up takes */
    m->v_active = false;
}

/* XRoar's step, for xroar_clock (coco3.h). */
static uint32_t v_step_xroar(coco3_t *m, uint32_t n, uint64_t e) {
    uint32_t lc = n - m->v_base;
    if (n >= m->field_lines) return v_fall(m, n, e);
    if (m->v_sync) {
        if (lc == COCO3_FS_LOW_LINES) {
            c1_edge(m, 1, true, e);
            m->sound_fed = true;   /* XRoar's sound updates at FS's rise */
        } else if (lc >= COCO3_SYNC_LINES) {
            m->v_sync = false;
            m->v_base = n;
        }
    } else if (!m->v_active) {
        unsigned b = m->v_no_border ? GIME_LINES_FOREVER : gime_top_border(&m->gime);
        if (b != GIME_LINES_FOREVER && lc >= b) {
            v_begin(m);
            m->v_base = n;
        }
    } else if (lc >= m->v_active_lines) {
        v_end(m, e);
        m->v_no_border = true;     /* XRoar's lTB of 65535 */
        m->v_base = n;
    }
    return n;
}

/* Line n's step at tick e. Lines count from the last fall, or from RESET
 * before one, as XRoar's scanline does; at a fall line0 moves to it. The
 * picture begins and ends on the lines the mode names now, wherever the
 * last one did (design.md §7, M23). */
static uint32_t v_step(coco3_t *m, uint32_t n, uint64_t e) {
    const gime_t *g = &m->gime;
    m->v_next = n + 1u;
    if (m->frame) vid_vb(m);
    if (m->xroar_clock) return v_step_xroar(m, n, e);
    if (!m->field_lines || gime_last_line(g, n) == n) return v_fall(m, n, e);
    if (m->v_sync && n >= COCO3_FS_LOW_LINES) {
        c1_edge(m, 1, true, e);
        m->v_sync = false;
        m->sound_fed = true;   /* XRoar's sound updates at FS's rise */
        m->vid_start = vid_voff(g);
    }
    if (!m->v_active) {
        if (n == gime_first_line(g)) v_begin(m);
    } else if (n == gime_end_line(g)) {
        v_end(m, e);
    }
    return n;
}

/* With a frame, every line steps, so nothing here moves before the next
 * line's points: fs_due is the first of them, until a write moves them. */
static void COCO3_HOT1(fs_catch_up)(coco3_t *m, uint64_t t) {
    if (t < m->fs_due) return;
    for (;;) {
        uint32_t n = v_line(m);
        uint64_t l = line_at(m, n);
        uint64_t e = l + vb_of(m, l);
        if (m->vid_hb_due && m->vid_hb_due <= t && m->vid_hb_due < e) {
            vid_hb(m);
            continue;
        }
        if (e > t) {
            m->fs_due = !m->frame ? 0u : m->vid_hb_due && m->vid_hb_due < e ? m->vid_hb_due : e;
            break;
        }
        uint32_t i = v_step(m, n, e);
        if (m->frame) {
            m->vid_hb_due = l + hb_of(m, l);
            m->vid_hb_line = i;
        }
    }
    /* The lines between stepped too, doing nothing by the mode as it
     * was: a later write takes effect from the first line still to come. */
    if (t >= m->line0) {
        uint64_t d = t - m->line0;
        uint32_t n = d <= UINT32_MAX ? (uint32_t)d / COCO3_LINE_TICKS
                                     : (uint32_t)(d / COCO3_LINE_TICKS);
        uint64_t l = line_at(m, n);
        if (l + vb_of(m, l) <= t) n++;
        if (n > m->v_next) m->v_next = n;
    }
}

/* ---- the GIME's interrupts and timer ----------------------------------- */

/* The timer, as GIME Twins' reports from real parts have it (design.md §7,
 * M23). Its clock is HS's fall, or with TINS the 3.58 MHz clock, 4 ticks,
 * and is never started again. At each clock it loads its count if it is to
 * (tmr_pend), else counts down, else, at zero, expires: the 1987 part loads
 * at once and so has a period of n + 1, the 1986 at the next clock, n + 2.
 * With its register zero as it expires it stops, its output held, until the
 * register is not. Only an access or an expiry looks at it: the count is
 * brought up to an access by timer_sync, and tmr_due worked out again. */

/* The clocks after `a`, up to and at `b`, by TINS now. */
static uint32_t timer_clocks(const coco3_t *m, uint64_t a, uint64_t b) {
    if (b <= a) return 0;
    if (m->gime.reg[1] & GIME_INIT1_TINS)
        return (uint32_t)(b / COCO3_TIMER_TICKS) - (uint32_t)(a / COCO3_TIMER_TICKS);
    if (b < m->lines_start) return 0;
    if (a < m->lines_start) return (uint32_t)(b - m->lines_start) / COCO3_LINE_TICKS + 1u;
    return (line_tick(m, a) + (uint32_t)(b - a)) / COCO3_LINE_TICKS;
}

/* The count as it stands at `w`, before which it has not expired. */
static void timer_sync(coco3_t *m, uint64_t w) {
    gime_t *g = &m->gime;
    if (m->tmr_due != UINT64_MAX) {
        uint32_t k = timer_clocks(m, m->tmr_at, w);
        if (k && m->tmr_pend) {
            m->tmr_count = (uint16_t)gime_timer_reload(g);
            m->tmr_pend = false;
            g->tmr_zero = false;
            k--;
        }
        m->tmr_count = (uint16_t)(k < m->tmr_count ? m->tmr_count - k : 0u);
    }
    m->tmr_at = w;
}

/* When it next expires, from tmr_at. */
static void timer_schedule(coco3_t *m) {
    const gime_t *g = &m->gime;
    unsigned n = gime_timer_reload(g);
    if (g->tmr_zero && (!n || m->xroar_clock)) {
        m->tmr_due = UINT64_MAX;
        return;
    }
    uint32_t c = !m->tmr_pend ? m->tmr_count + 1u : n ? n + 2u : 1u;
    uint64_t w = m->tmr_at;
    if (g->reg[1] & GIME_INIT1_TINS) {
        m->tmr_due = (w / COCO3_TIMER_TICKS + c) * COCO3_TIMER_TICKS;
    } else {
        uint64_t first = w < m->lines_start ? m->lines_start
                                            : w - line_tick(m, w) + COCO3_LINE_TICKS;
        m->tmr_due = first + (uint64_t)(c - 1u) * COCO3_LINE_TICKS;
    }
}

/* XRoar's schedule_timer: zero n + 2 clocks on, or n + 1 on the 1987 part,
 * whatever it was doing, and a zero stops it and interrupts nothing. For
 * xroar_clock, and for RESET, whose effect is XRoar's (design.md §7). */
static void timer_restart(coco3_t *m, uint64_t w, unsigned n) {
    m->tmr_at = w;
    m->gime.tmr_zero = n == 0u;
    m->tmr_pend = n == 0u;
    m->tmr_count = (uint16_t)(n ? n + gime_timer_offset(&m->gime) - 1u : 0u);
    if (n) {
        /* The register is zero already at a RESET: not from it. */
        uint8_t hi = m->gime.reg[4], lo = m->gime.reg[5];
        m->gime.reg[4] = (uint8_t)(n >> 8);
        m->gime.reg[5] = (uint8_t)n;
        timer_schedule(m);
        m->gime.reg[4] = hi;
        m->gime.reg[5] = lo;
    } else {
        m->tmr_due = UINT64_MAX;
    }
}

/* $FF91, $FF94 or $FF95 written at `w`, up to which timer_sync has brought
 * the count. The clock's change and the LSB leave the count alone; the MSB
 * copies a register that is not zero into it, and on the 1987 part starts
 * it with that. A zero stops it at its next clock, which interrupts, and
 * at line rate on the 1987 part at once if the CPU is slow or HS is low.
 * That HS is seen COCO3_GIME_EARLY_TICKS early (GIMESCOR). */
static void timer_written(coco3_t *m, uint64_t w, unsigned off) {
    gime_t *g = &m->gime;
    unsigned n = gime_timer_reload(g);
    if (m->xroar_clock) {
        if (off != 0x95u) timer_restart(m, w, n);
        return;
    }
    if (off == 0x94u && n) {
        m->tmr_count = (uint16_t)n;
        if (g->y1987) m->tmr_pend = g->tmr_zero = false;
    }
    bool stop = off == 0x94u && !n && !g->tmr_zero;
    if (stop) m->tmr_count = 0;
    timer_schedule(m);
    if (stop && !(g->reg[1] & GIME_INIT1_TINS)) {
        uint32_t in = line_tick(m, w + COCO3_GIME_EARLY_TICKS);
        bool now = g->y1987 && (!gime_fast(g) || in <= gime_hs_low(g));
        m->tmr_due = now ? w + 1u : w - in + COCO3_LINE_TICKS;
    }
}

/* It expired at tmr_due, at or before `t`, and every reload since: it loads
 * from the registers as they are, and the text's blink flips at every
 * second one. */
static void timer_expire(coco3_t *m, uint64_t t) {
    gime_t *g = &m->gime;
    unsigned n = gime_timer_reload(g);
    uint32_t times = 1u;
    if (!n) {
        m->tmr_at = m->tmr_due;
        m->tmr_due = UINT64_MAX;
        m->tmr_count = 0;
        m->tmr_pend = g->tmr_zero = true;
    } else {
        uint32_t per = (n + gime_timer_offset(g)) *
                       ((g->reg[1] & GIME_INIT1_TINS) ? COCO3_TIMER_TICKS : COCO3_LINE_TICKS);
        uint64_t d = t - m->tmr_due;
        uint64_t k = d <= UINT32_MAX ? (uint32_t)d / per : d / per;
        times += (uint32_t)k;
        m->tmr_at = m->tmr_due + k * per;
        m->tmr_due = m->tmr_at + per;
        g->tmr_zero = false;   /* it may have started since it was seen */
        m->tmr_pend = !g->y1987 && !m->xroar_clock;
        m->tmr_count = (uint16_t)(m->tmr_pend ? 0u : n + gime_timer_offset(g) - 1u);
    }
    times += m->blink_half ? 1u : 0u;
    m->blink_half = times & 1u;
    if (times & 2u) m->blink = !m->blink;
}

void coco3_state_before_m23(coco3_t *m) {
    m->blink_half = false;
    m->tmr_at = m->gime_seen;
    m->tmr_pend = m->gime.tmr_zero;
    m->tmr_count = 0;
    if (m->tmr_due != UINT64_MAX) {
        uint32_t k = timer_clocks(m, m->tmr_at, m->tmr_due);
        m->tmr_count = (uint16_t)(k ? k - 1u : 0u);
    }
    m->vid_start = vid_voff(&m->gime);
}

/* The keyboard's line, EI1, as XRoar has it: high while any row of PIA0
 * port A is low, the joystick's comparator aside. */
static uint8_t pia0a_pins(coco3_t *m);

static void il1_update(coco3_t *m, uint64_t t) {
    bool level = ((mc6821_out(&m->pia0.a) & pia0a_pins(m)) | 0x80u) != 0xFFu;
    bool was = m->il1_due ? m->il1_level : (m->gime.il & GIME_INT_EI1) != 0;
    if (level == was) return;
    m->il1_level = level;
    /* The GIME samples it as the next cycle begins, before that cycle's
     * lines reach the CPU (XRoar's tcc1014_mem_cycle). */
    if (!m->il1_due) {
        m->il1_due = t + 1u;
        mc6809_stop(&m->cpu);
    }
}

/* HBORD's interrupt comes a little before the horizontal-border point,
 * and is asserted from there to the next line's active area, so that a
 * write enabling it meanwhile latches it (GIMESCOR, design.md §7). */
static uint32_t hbord_early(const coco3_t *m) {
    return m->xroar_clock ? 0u : COCO3_GIME_EARLY_TICKS;
}

static uint64_t hbord_next(const coco3_t *m, uint64_t t) {
    uint32_t early = hbord_early(m);
    return hb_next(m, t + early) - early;
}

static bool hbord_level(const coco3_t *m, uint64_t w) {
    if (m->xroar_clock || w < m->lines_start) return false;
    uint64_t l = w - line_tick(m, w);
    uint32_t in = (uint32_t)(w - l) + COCO3_GIME_EARLY_TICKS, hb = hb_of(m, l);
    return in < hb - (hb >= 800u ? 640u : 512u) || in >= hb;
}

/* IRQENR or FIRQENR written at `w`. Kept from its caller, which is in
 * SRAM (hot.h). */
static unsigned __attribute__((noinline)) enable_write(coco3_t *m, uint64_t w, uint16_t a, uint8_t v) {
    if (hbord_level(m, w)) m->gime.il |= GIME_INT_HBORD;
    unsigned r = gime_write(&m->gime, a, v);
    m->gime.il &= (uint8_t)~GIME_INT_HBORD;
    return r;
}

/* Every GIME interrupt up to `t`. */
static void __attribute__((noinline)) COCO3_HOT1(gime_catch_up)(coco3_t *m, uint64_t t) {
    if (t <= m->gime_seen) return;
    gime_t *g = &m->gime;
    unsigned v = 0;
    if (m->vbord_due && m->vbord_due <= t) {
        v |= GIME_INT_VBORD;
        /* Asserted until the next picture begins, which may have passed
         * too: GIMETST1 enables it five lines late and is interrupted, and
         * GIMESCOR on every line down to it (design.md §7). */
        if (!m->v_active && !m->xroar_clock) g->il |= GIME_INT_VBORD;
        m->vbord_due = 0;
    }
    if (((g->reg[2] | g->reg[3]) & GIME_INT_HBORD) && hbord_next(m, m->gime_seen) <= t)
        v |= GIME_INT_HBORD;
    if (m->tmr_due <= t) {
        v |= GIME_INT_TMR;
        timer_expire(m, t);
    }
    /* Stopped but starting: its output falls as a clock loads it. */
    if (g->tmr_zero && m->tmr_due != UINT64_MAX) timer_sync(m, t);
    if (m->il1_due && m->il1_due <= t) {
        if (m->il1_level && !(g->il & GIME_INT_EI1)) v |= GIME_INT_EI1;
        g->il = (uint8_t)((g->il & ~GIME_INT_EI1) | (m->il1_level ? GIME_INT_EI1 : 0u));
        m->il1_due = 0;
    }
    if (v) gime_interrupt(g, v);
    m->gime_seen = t;
}

/* The first GIME interrupt that would move an output, or UINT64_MAX. */
static uint64_t gime_next(const coco3_t *m) {
    unsigned live = gime_live(&m->gime);
    uint64_t d = UINT64_MAX;
    if (!live) return d;
    if ((live & GIME_INT_VBORD) && m->vbord_due) d = m->vbord_due;
    if ((live & GIME_INT_TMR) && m->tmr_due < d) d = m->tmr_due;
    if (live & GIME_INT_HBORD) {
        uint64_t e = hbord_next(m, m->gime_seen);
        if (e < d) d = e;
    }
    if ((live & GIME_INT_EI1) && m->il1_due && m->il1_due < d) d = m->il1_due;
    return d;
}

/* Whether nothing falls by `t`, by the first test each of bring_up's four
 * makes: they would only note that they had been asked. A program polling
 * a PIA asks thousands of times a field, and nearly always it is so. */
static inline bool nothing_due(const coco3_t *m, uint64_t t) {
    return t < m->hs_change && t < m->fs_due && t < m->due_first && t < m->tmr_due &&
           (!m->vbord_due || t < m->vbord_due) && (!m->il1_due || t < m->il1_due) &&
           !((m->gime.reg[2] | m->gime.reg[3]) & GIME_INT_HBORD);
}

static inline void seen_to(coco3_t *m, uint64_t t) {
    if (t > m->hs_seen) m->hs_seen = t;
    if (t > m->gime_seen) m->gime_seen = t;
}

static void __attribute__((noinline)) COCO3_HOT1(bring_up)(coco3_t *m, uint64_t t) {
    hs_catch_up(m, t);
    fs_catch_up(m, t);
    raise_due(m, t);
    gime_catch_up(m, t);
}

/* When the slow-path access now being made falls: the instruction began
 * at the CPU's count, and the access is at the end of cycle io_at of it
 * (bus.h). */
static uint64_t access_tick(const coco3_t *m) {
    return coco3_ticks(m) + (uint64_t)(m->cpu.io_at & ~MC6809_IO_LAST) * m->tpc;
}

/* Before an access to a PIA: everything up to it, and if it is the
 * instruction's last cycle, the CPU decides at the boundary on the lines
 * as they stood at that cycle's start (mc6809.h). */
static void COCO3_HOT1(before_io)(coco3_t *m) {
    uint64_t t = access_tick(m);
    if (nothing_due(m, t)) {   /* nor a cycle sooner */
        if (m->cpu.io_at & MC6809_IO_LAST) {
            update_irq(m);
            mc6809_lines_late(&m->cpu);
        }
        seen_to(m, t);
        return;
    }
    if (m->cpu.io_at & MC6809_IO_LAST) {
        bring_up(m, t - m->tpc);
        update_irq(m);
        mc6809_lines_late(&m->cpu);
    }
    bring_up(m, t);
}

/* Before an access to the GIME's registers, which XRoar makes as the
 * cycle begins, before that cycle's events and before its lines reach the
 * CPU (tcc1014_mem_cycle, then cpu_cycle): everything up to the cycle's
 * start, which is the access's tick, returned. */
static uint64_t COCO3_HOT1(before_gime)(coco3_t *m) {
    uint64_t w = access_tick(m) - m->tpc;
    bring_up(m, w);
    if (m->cpu.io_at & MC6809_IO_LAST) {
        update_irq(m);
        mc6809_lines_late(&m->cpu);
    }
    return w;
}

/* ---- the PIAs' pins --------------------------------------------------- */

/* PIA0 port A: the keyboard's rows, low where a pressed key's column is
 * driven low, and PA7 the joystick comparator (CoCo §11.4): the axis
 * PIA0's CA2 chooses, of the stick its CB2 chooses, against the DAC,
 * high when the axis is at the DAC's level or above. A stick's button
 * pulls its row low whatever the columns: the right's PA0, the left's
 * PA1. As XRoar has them. Where each control line stands, as XRoar's
 * PIA has it: an output set by hand drives its level; otherwise the A
 * side reads high, having pull-ups, and the B side low (CoCo §10, §18). */
static bool ca2_level(const mc6821_port_t *a) {
    return (a->cr & MC6821_CR_C2_OUT) ? mc6821_c2_out(a) : true;
}

static bool cb2_level(const mc6821_port_t *b) {
    return (b->cr & MC6821_CR_C2_OUT) ? mc6821_c2_out(b) : false;
}

static uint8_t COCO3_HOT1(pia0a_pins)(coco3_t *m) {
    uint8_t cols_low = (uint8_t)~mc6821_out(&m->pia0.b);
    uint8_t rows = 0x7Fu;
    uint32_t down[2];   /* mostly no key is, and a game asks thousands of times */
    _Static_assert(sizeof down == sizeof m->keys, "a byte a column");
    memcpy(down, m->keys, sizeof down);
    if (down[0] | down[1])
        for (unsigned c = 0; c < COCO3_KEY_COLS; c++)
            if (cols_low & (1u << c)) rows &= (uint8_t)~m->keys[c];
    rows &= (uint8_t)~(m->joy_buttons & 3u);
    unsigned stick = cb2_level(&m->pia0.b), axis = ca2_level(&m->pia0.a);
    unsigned dac = (((unsigned)mc6821_out(&m->pia1.a) & 0xFCu) | 2u) << 8;
    return (uint8_t)(rows | (m->joy_axis[stick][axis] >= dac ? 0x80u : 0u));
}

/* Port B has no pull-ups: an input nothing drives reads low. The CoCo
 * 3's PB6 is a keyboard column like the others; only PIA1 PB2 is tied
 * to it (XRoar's keyboard_update; CoCo §18). */
static uint8_t pia0b_pins(const coco3_t *m) {
    (void)m;
    return 0x00u;
}

/* ---- the sound bus's level, for PB1 ---------------------------------- */

/* The bus's level by source and by the single bit: pico-coco's model of
 * XRoar's measured voltages, in hundredths of a volt (CoCo §10, §18: low),
 * which XRoar's coco3 shares. Index 0 the single bit disabled, 1 enabled
 * and low, 2 enabled and high; the sources are PIA0 CB2 and CA2 as a
 * number: the DAC, the tape, the cartridge and a fourth. PB1's feedback
 * reads it, and the PCM hears it (design.md §6 M8). */
enum { SOURCE_DAC, SOURCE_TAPE, SOURCE_CART, SOURCE_NONE };
static const uint16_t sound_gain[4][3] = {
    { 450u, 284u, 340u }, { 50u, 40u, 50u }, { 470u, 284u, 340u }, { 470u, 284u, 340u },
};
static const uint16_t sound_offset[4][3] = {
    { 20u, 18u, 130u }, { 205u, 160u, 235u }, { 0u, 18u, 130u }, { 0u, 18u, 130u },
};
static const uint16_t sbs_offset[2] = { 0u, 390u };

/* The level the bus takes from the pins now, to COCO3_SOUND_LEVEL_MAX;
 * with nothing driving it, it holds what it had. Each source's input in
 * 126ths: the DAC's six bits doubled, the idle tape at its middle, the
 * Speech/Sound or Games Master Cartridge's level where one is fitted, else
 * nothing. */
static uint32_t COCO3_HOT1(sound_level_now)(const coco3_t *m) {
    const mc6821_port_t *pb = &m->pia1.b;
    bool sbs = (pb->ddr & 0x02u) != 0;
    bool sbs_high = (pb->out & 0x02u) != 0;
    unsigned s = sbs ? (sbs_high ? 2u : 1u) : 0u;
    if (cb2_level(pb)) {
        unsigned src = (cb2_level(&m->pia0.b) ? 2u : 0u) | (ca2_level(&m->pia0.a) ? 1u : 0u);
        unsigned in = 0;
        if (src == SOURCE_DAC) in = ((unsigned)mc6821_out(&m->pia1.a) >> 2) * 2u;
        else if (src == SOURCE_TAPE) in = 63u;
        else if (src == SOURCE_CART && cart_voiced(&m->port)) {
            /* The cartridge's level, finer than the 126ths (cart_voice). */
            return (uint32_t)((uint64_t)sound_gain[src][s] * 126u * cart_voice(&m->port) / SSC_LEVEL_MAX) +
                   (uint32_t)sound_offset[src][s] * 126u;
        }
        return (uint32_t)sound_gain[src][s] * in + (uint32_t)sound_offset[src][s] * 126u;
    }
    if (sbs) return (uint32_t)sbs_offset[sbs_high] * 126u;
    return m->sound_level;
}

/* After a write that can move the bus: the level, and the PCM's from
 * the tick at the start of the writing instruction (EL §6.1). XRoar's
 * sound updates, and feeds PB1 back, at each FS rise and when the single
 * bit or the multiplexer is first enabled (CoCo §10). */
/* What the PCM hears: the bus and, beside the multiplexer, the
 * cartridges' own sound (cart_beside, CoCo §12.10), to the full scale;
 * and beside those, past it, a Symphony 12's (sym12.h). */
typedef struct {
    uint32_t out;      /* the mono                                         */
    int32_t  beside;   /* the part of it for the jacks' network (pcm.h)    */
    int32_t  side;     /* the stereo                                       */
    int32_t  dry;      /* the part of it that is not for the network       */
} heard_t;

static inline heard_t heard(const coco3_t *m, uint32_t bus) {
    uint32_t out = bus + cart_beside(m);
    if (out > COCO3_SOUND_LEVEL_MAX) out = COCO3_SOUND_LEVEL_MAX;
    heard_t h = { out, (int32_t)(out - bus), cart_side(m), 0 };
    if (m->port.sym12_slot >= 0) {
        h.out += cart_sym12_mono(&m->port);
        int32_t side = h.side + cart_sym12_stereo(&m->port);
        /* Neither ear below 0 or past twice the full scale (pcm.h), which
         * only an Orchestra-90 cut short above could make one. */
        int32_t top = (int32_t)(2u * COCO3_SOUND_LEVEL_MAX - h.out);
        if ((int32_t)h.out < top) top = (int32_t)h.out;
        if (side > top) side = top;
        if (side < -top) side = -top;
        h.dry = side - h.side;
        h.side = side;
    }
    return h;
}

/* It given to the PCM whole, at tick `at`. */
static void sound_give(coco3_t *m, uint32_t at) {
    heard_t h = heard(m, m->sound_level);
    m->sound_out = h.out;
    m->sound_side = h.side;
    pcm_set_level(&m->pcm, at, h.out);
    pcm_set_side(&m->pcm, at, h.side);
    pcm_set_beside(&m->pcm, at, h.beside);
    pcm_set_dry(&m->pcm, at, h.dry);
}

/* The bus moved to `level` at tick `at`, or the cartridges' sound beside
 * it did: the pcm's mono and side levels from there, if either changed. */
static inline void sound_stamp(coco3_t *m, uint32_t at, uint32_t level) {
    heard_t h = heard(m, level);
    if (level == m->sound_level && h.out == m->sound_out && h.side == m->sound_side) return;
    if (h.out != m->sound_out) pcm_set_level(&m->pcm, at, h.out);
    if (h.side != m->sound_side) pcm_set_side(&m->pcm, at, h.side);
    /* The cartridges' part of it, as clipped, for their network (pcm.h). */
    pcm_set_beside(&m->pcm, at, h.beside);
    pcm_set_dry(&m->pcm, at, h.dry);
    m->sound_level = level;
    m->sound_out = h.out;
    m->sound_side = h.side;
    m->sound_edges++;
}

static void COCO3_HOT1(update_sound)(coco3_t *m) {
    const mc6821_port_t *pb = &m->pia1.b;
    if ((pb->ddr & 0x02u) || cb2_level(pb)) m->sound_fed = true;
    cart_sym12_run(&m->port, coco3_ticks(m));   /* its levels before this one */
    sound_stamp(m, (uint32_t)coco3_ticks(m), sound_level_now(m));
}

/* Whether the bus hears the cartridge now: the multiplexer enabled and
 * set to it. Only then must a cartridge with a voice be brought up to
 * a tick before something else moves the bus; otherwise its levels move
 * nothing, and it runs on in long stretches, cheaply (ssc.c). */
static inline bool cart_heard(const coco3_t *m) {
    return cart_voiced(&m->port) && cb2_level(&m->pia1.b) && cb2_level(&m->pia0.b) &&
           !ca2_level(&m->pia0.a);
}

/* The level of a cartridge the multiplexer can choose moved at tick `at`.
 * One that is not heard moves nothing, and leaves the Symphony 12 where it
 * is: of two such, one is run to a tick before the other, whose levels
 * must still find the pcm behind them. */
static void voice_moved(coco3_t *m, uint64_t at) {
    uint32_t level = sound_level_now(m);
    if (level == m->sound_level) return;
    cart_sym12_run(&m->port, at);
    sound_stamp(m, (uint32_t)at, level);
}

/* The Speech/Sound Cartridge's level moved at tick `at` (ssc.h): the bus
 * from there, if the multiplexer has it. The cartridge is brought up to
 * a tick before anything else moves the bus (cart_voices_run), so `at` is
 * never behind the pcm. */
void ssc_level_changed(ssc_t *s, uint64_t at) {
    coco3_t *m = (coco3_t *)((char *)s - offsetof(cart_port_t, ssc) - offsetof(coco3_t, port));
    voice_moved(m, at);
}

/* The Symphony 12's levels moved at tick `at` (sym12.h), the bus as it
 * was. Whatever moves the bus brings the PSGs up to its tick first. */
void COCO3_HOT1(sym12_level_changed)(sym12_t *s, uint64_t at) {
    coco3_t *m = (coco3_t *)((char *)s - offsetof(cart_port_t, sym12) - offsetof(coco3_t, port));
    sound_stamp(m, (uint32_t)at, m->sound_level);
}

/* The same for the Games Master Cartridge's chip (sn76489.h). */
void sn76489_level_changed(sn76489_t *s, uint64_t at) {
    coco3_t *m = (coco3_t *)((char *)s - offsetof(cart_port_t, psg) - offsetof(coco3_t, port));
    voice_moved(m, at);
}

void coco3_audio_set_rate(coco3_t *m, uint32_t rate_num, uint32_t rate_den) {
    uint32_t now = (uint32_t)coco3_ticks(m);
    cart_sym12_run(&m->port, coco3_ticks(m));
    pcm_advance(&m->pcm, now);
    /* What is waiting and the DC blocker stay as they are, so the change
     * makes no step. */
    pcm_set_rate(&m->pcm, now, COCO3_SOUND_LEVEL_MAX, COCO3_TICK_HZ, rate_num, rate_den);
    cart_voices_run(m, coco3_ticks(m));
    cart_voices_rate(m);
    if (m->port.sym12_slot >= 0)
        sym12_retime(&m->port.sym12, coco3_ticks(m), coco3_ticks(m), m->tpc, m->pcm.num, m->pcm.den);
}

size_t coco3_audio_drain(coco3_t *m, int16_t *dst, size_t max) {
    return pcm_drain(&m->pcm, dst, max);
}

size_t coco3_audio_drain_stereo(coco3_t *m, int16_t *dst, size_t max) {
    return pcm_drain_stereo(&m->pcm, dst, max);
}

/* PIA1 port B: PB2 high where PIA0 drives PB6 high as an output (XRoar
 * reads it through PIA0's col_source, which an input does not drive);
 * PB1, the single bit set as an input, reads the bus back inverted, high
 * while it is under 0.3 of its full scale, once XRoar's sound has fed it
 * back, and low before; PB3 low with an RGB monitor, high with a
 * composite one; PB0, the serial input, low. */
static uint8_t pia1b_pins(const coco3_t *m) {
    uint8_t in = (m->sound_fed && m->sound_level < COCO3_SOUND_PB1_LOW) ? 0x02u : 0x00u;
    if (m->pia0.b.out & m->pia0.b.ddr & 0x40u) in |= 0x04u;
    if (m->composite) in |= 0x08u;
    return in;
}

/* ---- the I/O page ----------------------------------------------------- */

/* What an address nothing drives reads: the data bus as the last cycle
 * left it. As in pico-coco, the cycle before a direct or extended data
 * access is a dead one with $FFFF on the address bus, so the bus holds
 * the ROM's byte there (CoCo §8.1, §18). */
static uint8_t open_bus(const coco3_t *m) {
    return m->rom_present ? m->rom[COCO3_ROM_SIZE - 1u] : 0xFFu;
}

/* What the GIME puts on the bus for the bits no register of its $FF80-$FFDF
 * drives: whatever its own wires hold, which is the byte of the cycle
 * before (design.md §7, M24). That is the dead cycle's, but for an indexed
 * read with no offset, whose cycle before reads the byte after the
 * instruction: PEEK's, a $7E in RAM. The 1986 part keeps only what came
 * through it, from RAM, and else reads 0. */
static uint8_t peek(const coco3_t *m, uint16_t a) {
    const uint8_t *p = m->page[a >> 8].read;
    return p ? p[a & 0xFFu] : 0xFFu;
}

static uint8_t gime_bus(const coco3_t *m) {
    if (m->xroar_clock) return open_bus(m);
    uint16_t pc = m->cpu.pc;
    uint8_t op = peek(m, (uint16_t)(pc - 2u)) >> 4;
    if ((peek(m, (uint16_t)(pc - 1u)) & 0x9Fu) == 0x84u && (op == 0x6u || op == 0xAu || op == 0xEu)) {
        unsigned bank;
        if (!m->gime.y1987 && gime_select(&m->gime, pc, &bank) != GIME_SEL_RAM) return 0;
        return peek(m, pc);
    }
    return m->gime.y1987 ? open_bus(m) : 0u;
}

/* Register `reg` of the PIA whose A side is port `base`. A read of a data
 * register as its C1 flag sets does not clear it, so the interrupt is
 * still taken: on a real CoCo 3 at 1.79 MHz none is lost to such a read
 * (GIMESCOR, design.md §7), and POLCAT, which reads $FF02 all the time,
 * loses the fewer of BASIC's for it. */
static uint8_t pia_read(coco3_t *m, unsigned base, unsigned reg) {
    mc6821_t *pia = base ? &m->pia1 : &m->pia0;
    unsigned i = base + (reg >> 1);
    mc6821_port_t *p = pia_port(m, i);
    bool set = (p->cr & MC6821_CR_IRQ1) != 0, out = p->irq_out;
    uint8_t v = mc6821_read(pia, reg);
    if (set && !(reg & 1u) && (p->cr & MC6821_CR_DATA) && !m->xroar_clock &&
        access_tick(m) - m->pia_edge[i] < COCO3_PIA_RACE_TICKS) {
        p->cr |= MC6821_CR_IRQ1;
        p->irq_out = out;
    }
    return v;
}

/* Before an access to the Symphony 12, which brings its levels up to it:
 * the voice's the bus hears beside it first, if any, so that the pcm has
 * both in order. */
static inline void sym12_after_voices(coco3_t *m, uint16_t a) {
    if (cart_sym12_at(&m->port, a) && cart_heard(m)) cart_voices_before(m, access_tick(m));
}

static uint8_t io_read(coco3_t *m, uint16_t a) {
    unsigned off = a & 0xFFu;
    unsigned reg = a & 3u;
    /* $FF00-$FF0F is PIA0 and $FF20-$FF2F PIA1; $FF10 and $FF30 answer
     * nothing on the CoCo 3 (XRoar's decode). */
    if (off < 0x40u && !(off & 0x10u)) {
        before_io(m);
        uint8_t v;
        if (!(off & 0x20u)) {
            if (reg == 0u) m->pia0.a.in = pia0a_pins(m);
            if (reg == 2u) m->pia0.b.in = pia0b_pins(m);
            v = pia_read(m, 0u, reg);
        } else {
            if (reg == 2u && cart_heard(m)) cart_voices_before(m, access_tick(m));   /* PB1 */
            if (reg == 2u) m->pia1.b.in = pia1b_pins(m);
            m->pia1.a.in = 0xFEu;   /* PA0, the cassette's comparator: no tape */
            v = pia_read(m, 2u, reg);
            if (reg == 2u) cart_q(m, access_tick(m) + m->tpc);
        }
        update_irq(m);
        return v;
    }
    if (off == 0x92u || off == 0x93u) {
        (void)before_gime(m);
        uint8_t v = gime_read(&m->gime, a, gime_bus(m));
        if (cart_on_q(&m->port)) gime_interrupt(&m->gime, GIME_INT_EI0);   /* cart_q */
        update_irq(m);
        return v;
    }
    if (off >= 0x90u && off < 0xE0u) {
        if (m->frame && off >= 0xB0u && off < 0xC0u) {   /* a palette register shows (video.h) */
            uint64_t w = before_gime(m);
            uint8_t was[VIDEO_REGS];
            vid_regs(m, was);
            vid_log(m, w, was, off & 15u);
        }
        return gime_read(&m->gime, a, gime_bus(m));
    }
    if (off >= 0xE0u)   /* the vectors, from the ROM whatever the map */
        return m->rom_present ? m->rom[a & (COCO3_ROM_SIZE - 1u)] : open_bus(m);
    /* SCS, and the rest of the page to $FF8F, the cartridges' (cart.h):
     * the bus unless one answers. */
    if (off >= 0x40u && off < 0x90u) {
        sym12_after_voices(m, a);
        return cart_io_read(m, a, cart_scs(m->gime.reg[0], a),
                            off < 0x80u ? open_bus(m) : gime_bus(m), access_tick(m));
    }
    return open_bus(m);   /* the unused */
}

static void io_write(coco3_t *m, uint16_t a, uint8_t v) {
    unsigned off = a & 0xFFu;
    unsigned reg = a & 3u;
    if (off < 0x40u && !(off & 0x10u)) {
        before_io(m);
        /* A cartridge with a voice brought up to the write where it
         * can move the bus: PIA0's CA2 and CB2 choose the multiplexer's
         * source and PIA1's CB2 enables it, so a control register's
         * write, or anything of PIA1's while the bus hears it. A data
         * write to PIA0, the keyboard's strobe, cannot, and the
         * Orchestra-90's menu, which leaves the multiplexer on the
         * cartridge, strobes on every pass (CoCo §12.9). */
        if (cart_voiced(&m->port) && ((reg & 1u) || ((off & 0x20u) && cart_heard(m))))
            cart_voices_before(m, access_tick(m));
        unsigned pins0 = 0;
        bool data0 = !(off & 0x21u);
        if (data0) pins0 = (unsigned)mc6821_out(&m->pia0.a) << 8 | mc6821_out(&m->pia0.b);
        mc6821_write((off & 0x20u) ? &m->pia1 : &m->pia0, reg, v);
        if (off & 0x20u) {
            uint8_t was[VIDEO_REGS];
            if (m->frame) vid_regs(m, was);
            if (gime_snoop(&m->gime, a, v)) {
                m->v_no_border = false;
                if (m->frame) vid_log(m, access_tick(m) - m->tpc, was, VIDEO_REGS);
            }
            if (reg == 3u) cart_q(m, access_tick(m) + m->tpc);
        } else if (!data0 ||
                   pins0 != ((unsigned)mc6821_out(&m->pia0.a) << 8 | mc6821_out(&m->pia0.b))) {
            il1_update(m, access_tick(m));   /* the keys and buttons call it themselves */
        }
        if (!data0) update_sound(m);   /* PIA0's data is not on the sound bus */
        update_irq(m);
        if (reg & 1u) mc6809_stop(&m->cpu);   /* C1's enable moves the slice's end */
        return;
    }
    if (off >= 0x90u && off < 0xE0u) {
        uint64_t w = before_gime(m);
        bool fast = gime_fast(&m->gime);
        if (off == 0x90u || off == 0x98u || off == 0x99u) keep_points(m, w);
        if (off < 0xA0u) m->fs_due = 0;   /* the mode moves the points */
        if (off == 0x91u || off == 0x94u || off == 0x95u) timer_sync(m, w);
        bool ext = ext_write(m, off, v);
        /* The registers that draw the picture, which a write can move
         * within a line (video.h). */
        bool vid = m->frame && (off == 0x90u || (off >= 0x98u && off <= 0x9Au) ||
                                (off >= 0xB0u && off < 0xC6u));
        uint8_t was[VIDEO_REGS];
        if (vid) vid_regs(m, was);
        unsigned r = (off == 0x92u || off == 0x93u) ? enable_write(m, w, a, v)
                                                    : gime_write(&m->gime, a, v);
        if (vid) vid_log(m, w, was, off >= 0xB0u && off < 0xC0u ? off & 15u : VIDEO_REGS);
        uint64_t l0 = m->vid_hb_due ? m->vid_hb_due - line_tick(m, m->vid_hb_due) : UINT64_MAX;
        if (off == 0x9Fu && w >= l0) {
            /* HOFF is taken as the active area begins, after the VB
             * point took the rest (vid_vb): GIMETORT's scroll band
             * places it there, where XRoar has the VB point
             * (design.md §7). */
            uint32_t hb = hb_of(m, l0);
            if (w - l0 < hb - (hb >= 800u ? 640u : 512u))
                m->vid_xoff = (uint16_t)((v & 0x7Fu) << 1);
        }
        if ((r & GIME_W_MAP) || ext) {
            if (off >= 0xA0u && off < 0xB0u) map_slot(m, off & 7u);
            else map(m);
        }
        if (r & GIME_W_TIMER) timer_written(m, w, off);
        if (r & GIME_W_BORDER) m->v_no_border = false;
        if (r & GIME_W_IRQ) update_irq(m);
        if (gime_fast(&m->gime) != fast) retime(m);
        /* The timing points, the field's shape, the timer and the
         * enables all move the slice's end. */
        if (r || ext || off < 0xA0u) mc6809_stop(&m->cpu);
        return;
    }
    if (off >= 0x40u && off < 0x90u) {
        sym12_after_voices(m, a);
        if (cart_io_write(m, a, cart_scs(m->gime.reg[0], a), v, access_tick(m))) update_sound(m);
    }
}

/* ---- the slow path (bus.c) -------------------------------------------- */

uint8_t COCO3_HOT1(coco3_slow_read)(coco3_t *m, uint16_t a) {
    if ((a >> 8) == COCO3_IO_PAGE) return io_read(m, a);
    return open_bus(m);   /* the cartridge's ROM, an empty port */
}

void COCO3_HOT1(coco3_slow_write)(coco3_t *m, uint16_t a, uint8_t v) {
    if ((a >> 8) == COCO3_IO_PAGE) io_write(m, a, v);
    /* A write to ROM or to an empty cartridge goes nowhere. */
}

/* ---- the machine ------------------------------------------------------ */

/* CRC $B4C88D6C, as XRoar and MAME know it; checked against the owner's
 * image by test_sha1. */
const uint8_t coco3_rom_sha1[20] = {
    0xe0, 0xd8, 0x29, 0x53, 0xfb, 0x6f, 0xd0, 0x37, 0x68, 0x60,
    0x49, 0x33, 0xdf, 0x1c, 0xe8, 0xbc, 0x51, 0xfc, 0x42, 0x7d,
};

static void joysticks_centre(coco3_t *m) {
    for (unsigned s = 0; s < COCO3_JOYSTICKS; s++)
        m->joy_axis[s][0] = m->joy_axis[s][1] = COCO3_JOY_CENTRE;
    m->joy_buttons = 0;
}

void coco3_init(coco3_t *m, const coco3_config_t *cfg, uint8_t *ram) {
    /* Everything but the pool, where the port may already have read the
     * slots' ROMs (coco3_slot_rom_placed; CoCo §12.8). */
    _Static_assert(offsetof(coco3_t, cart) + COCO3_CART_POOL == sizeof(coco3_t), "the pool is last");
    memset(m, 0, offsetof(coco3_t, cart));
    m->cfg = *cfg;
    m->ram = ram;
    size_ram(m, cfg->ram_k);
    m->gime.y1987 = cfg->gime == COCO3_GIME_1987;
    m->tpc = 16u;
    m->field_lines = COCO3_FIELD_LINES;
    joysticks_centre(m);
    mc6809_init(&m->cpu);
    pcm_init(&m->pcm, 0, COCO3_SOUND_LEVEL_MAX, COCO3_TICK_HZ, 0, 0);
    cart_net(m);
    cart_init(m);
    map(m);
}

void coco3_reconfigure(coco3_t *m, unsigned ram_k, coco3_cpu_t cpu) {
    m->cfg.cpu = cpu;
    size_ram(m, ram_k);
    map(m);
}

void coco3_set_port(coco3_t *m, const coco3_config_t *cfg) {
    m->cfg.cart = cfg->cart;
    memcpy(m->cfg.slot, cfg->slot, sizeof m->cfg.slot);
    m->cfg.mpi_switch = cfg->mpi_switch;
    m->cfg.banks = cfg->banks;
    cart_init(m);
    map(m);
}

bool coco3_load_cart(coco3_t *m, const uint8_t *data, size_t len) {
    return coco3_load_slot_rom(m, 0, data, len);
}

bool coco3_load_slot_rom(coco3_t *m, unsigned s, const uint8_t *data, size_t len) {
    if (!cart_load_rom(m, s, data, len)) return false;
    map(m);
    return true;
}

bool coco3_slot_rom_placed(coco3_t *m, unsigned s, uint32_t at, size_t len) {
    if (!cart_rom_placed(m, s, at, len)) return false;
    map(m);
    return true;
}

bool coco3_banked_placed(coco3_t *m, unsigned s, size_t len) {
    if (!cart_banked_placed(m, s, len)) return false;
    map(m);
    return true;
}

bool coco3_load_ssc_roms(coco3_t *m, const uint8_t *rom, const uint8_t *al2) {
    return cart_load_ssc(m, rom, al2);
}

bool coco3_sdc_bank1_placed(coco3_t *m, uint32_t at) {
    if (!cart_sdc_bank1(m, at)) return false;
    map(m);
    return true;
}

bool coco3_ssc_roms_placed(coco3_t *m, uint32_t rom_at, uint32_t al2_at) {
    return cart_ssc_placed(m, rom_at, al2_at);
}

bool coco3_serial_put(coco3_t *m, uint8_t c) {
    uint64_t now = coco3_ticks(m);
    bool ok = cart_serial_put(m, c, now);
    coco3_cart_line(m, now);
    return ok;
}

int coco3_serial_get(coco3_t *m) {
    return cart_serial_get(m);
}

const acia_t *coco3_serial(const coco3_t *m) {
    return cart_acia(&m->port);
}

void coco3_cart_remove(coco3_t *m, unsigned s) {
    cart_remove_rom(m, s);
    map(m);
}

void coco3_cart_autostart(coco3_t *m, unsigned s, bool on) {
    if (s < COCO3_MPI_SLOTS) m->port.slot[s].autostart = on && m->port.slot[s].rom;
}

void coco3_cart_selected(coco3_t *m) {
    map(m);
    cart_q(m, coco3_ticks(m) + m->tpc);
    /* A Q line newly selected is an edge for EI0 (cart_q). */
    if (cart_on_q(&m->port)) {
        gime_interrupt(&m->gime, GIME_INT_EI0);
        update_irq(m);
    }
    coco3_cart_line(m, coco3_ticks(m));
}

/* A game may change banks many times a field: only the slots of the map
 * the cartridge is in. */
void coco3_cart_banked(coco3_t *m) {
    unsigned bank;
    for (unsigned s = 0; s < 8u; s++)
        if (gime_select(&m->gime, (uint16_t)(s << 13), &bank) == GIME_SEL_CART) map_slot(m, s);
}

/* A 6551's /IRQ on the CART line (cart.h): CB1 follows it, so its
 * falling edge sets the flag a polarity of 0 selects, which NitrOS-9's
 * sc6551 enables for FIRQ (CoCo §12.11); and the GIME's EI0 is asserted
 * as the line falls, latched where IRQENR or FIRQENR enables it, its
 * level kept for an enable written while it is low. */
void coco3_cart_line(coco3_t *m, uint64_t now) {
    bool low = cart_line_low(&m->port);
    if (low == m->port.cart_low) return;
    m->port.cart_low = low;
    c1_edge(m, 3, !low, now);
    bool line = low || cart_on_q(&m->port);
    m->gime.il = (uint8_t)((m->gime.il & ~GIME_INT_EI0) | (line ? GIME_INT_EI0 : 0u));
    if (low) gime_interrupt(&m->gime, GIME_INT_EI0);
    update_irq(m);
}

bool coco3_load_rom(coco3_t *m, const uint8_t *data, size_t len) {
    if (len != COCO3_ROM_SIZE) return false;
    memcpy(m->rom, data, len);
    m->rom_present = true;
    map(m);
    return true;
}

/* XRoar's coco3_reset: the PIAs, their C1s low; the GIME, whose lines
 * begin again COCO3_RESET_PHASE ticks on, and whose count starts again
 * at FS's fall, so that FS rises four lines on and falls when the count
 * reaches the field's lines (XRoar's lF, 0 at power-on, so line 1 then;
 * it keeps whether the picture had begun); and the CPU. RESET writes
 * $FF94 zero before $FF95, so the timer starts from $FF95's old value
 * (XRoar's tcc1014_reset). */
static void reset_lines(coco3_t *m) {
    cart_reset_select(m);
    mc6821_reset(&m->pia0);
    mc6821_reset(&m->pia1);
    m->pia0.a.c1 = m->pia0.b.c1 = m->pia1.a.c1 = m->pia1.b.c1 = false;
    unsigned lsb = m->gime.reg[5];
    gime_reset(&m->gime);
    map(m);
    m->cpu.io_at = 0;
    retime(m);
    uint64_t t = coco3_ticks(m);
    m->line0 = t + COCO3_RESET_PHASE;
    m->lines_start = m->line0 + COCO3_LINE_TICKS;
    m->fs_due = 0;
    m->v_next = 1;
    m->v_base = 0;
    m->v_sync = true;
    m->v_no_border = false;
    m->lat_vb_set = m->lat_hb_set = false;
    m->gime_seen = t;
    m->vbord_due = 0;
    m->il1_due = 0;
    m->vid_hb_due = 0;
    timer_restart(m, t, lsb);
    memset(m->irq_due, 0, sizeof m->irq_due);
    m->due_first = 0;
    m->hs_seen = t;
    m->hs_change = 0;
    cart_q(m, t + m->tpc);   /* the CART line, from the switch's slot */
    update_irq(m);
    update_sound(m);   /* the bus holds what it had: nothing drives it */
    if (m->cfg.cpu == COCO3_CPU_6309) hd6309_reset(m);
    else mc6809_reset(m);
    cart_reset(m);   /* RESET reaches the port; it sets NMI and HALT */
}

void coco3_reset(coco3_t *m) {
    reset_lines(m);
}

void coco3_power_on(coco3_t *m) {
    memset(m->ram, 0, (size_t)m->ram_mask + 1u);   /* XRoar's -ram-init clear */
    memset(m->keys, 0, sizeof m->keys);
    joysticks_centre(m);
    memset(m->gime.mmu, 0, sizeof m->gime.mmu);
    uint8_t mask = m->ext.mask;
    memset(&m->ext, 0, sizeof m->ext);
    m->ext.mask = mask;
    m->gime.y1987 = m->cfg.gime == COCO3_GIME_1987;
    mc6809_init(&m->cpu);
    if (m->cfg.cpu == COCO3_CPU_6309) {
        /* XRoar's HD6309 powers on with every register but CC and DP
         * all ones, where its MC6809 measured zero (design.md §7). */
        mc6809_t *c = &m->cpu;
        c->a = c->b = 0xFFu;
        c->x = c->y = c->u = c->s = c->w = c->v = 0xFFFFu;
    }
    m->tick0 = m->cyc0 = 0;
    cart_power_on(m);
    m->field_start = 0;
    m->fields = 0;
    m->field_lines = 0;
    m->v_active = false;
    m->v_active_lines = 0;
    m->gime.reg[5] = 0;
    m->gime.il = 0;
    m->gime.pb_ddr = false;
    m->il1_level = false;
    m->blink = m->blink_half = false;
    m->vid_b = m->vid_start = 0x60400u;   /* XRoar's GIME at power-on */
    m->vid_row = 0;
    m->vid_advance = false;
    m->vid_hb_due = 0;
    m->sound_fed = false;
    m->sound_level = 0;   /* XRoar's bus starts at 0 */
    m->sound_edges = 0;
    /* The tick count starts again, and the next sample with it; the
     * drives fall silent, their motors stopped. */
    pcm_restart(&m->pcm, 0);
    sound_give(m, 0);
    drivesnd_motor(&m->pcm.drive, false);
    drivesnd_quiet(&m->pcm.drive);
    reset_lines(m);
}

static uint32_t cpu_run(coco3_t *m, uint32_t cycles) {
    return m->cfg.cpu == COCO3_CPU_6309 ? hd6309_run(m, cycles) : mc6809_run(m, cycles);
}

uint32_t COCO3_HOT2(coco3_run)(coco3_t *m, uint32_t ticks) {
    uint64_t start = coco3_ticks(m), target = start + ticks;
    for (;;) {
        uint64_t now = coco3_ticks(m);
        /* A rise already due when the run starts, or after an edge set
         * between runs, is seen at this boundary. */
        if (now >= m->tpc) raise_due(m, now - m->tpc);
        fs_catch_up(m, now);
        if (now >= m->tpc) gime_catch_up(m, now - m->tpc);
        update_irq(m);
        if (now >= target) break;
        uint64_t stop = target;
        if (m->pia0.a.cr & MC6821_CR_C1_IRQ) {
            uint64_t e = hs_next_edge(m, now);
            if (e < stop) stop = e;
        }
        if (m->fs_due) {
            if (m->fs_due < stop) stop = m->fs_due;
        } else {
            uint64_t fs = v_tick(m);
            if (fs < stop) stop = fs;
            if (m->vid_hb_due && m->vid_hb_due < stop) stop = m->vid_hb_due;
        }
        uint64_t due = next_due(m);
        if (due != UINT64_MAX && due + m->tpc < stop) stop = due + m->tpc;
        due = gime_next(m);
        if (due != UINT64_MAX && due + m->tpc < stop) stop = due + m->tpc;
        /* The cartridge's next event (cart.h): for the disk controller,
         * a byte ready, which ends a HALT, or INTRQ, which is the NMI
         * (rsdos.h). Its events run at their own ticks (wd1793.h). */
        uint64_t cart_at = cart_due(&m->port);
        if (cart_at <= now) {
            cart_run(m, now);
            continue;
        }
        if (cart_at < stop) stop = cart_at;
        if (stop <= now) stop = now + 1u;
        uint32_t left = (uint32_t)(stop - now);
        uint32_t cycles = left / m->tpc + (left % m->tpc != 0u);
        if (__builtin_expect(m->step_hook != NULL, 0)) {
            (void)cpu_run(m, 1u);
            m->step_hook(m);
        } else {
            (void)cpu_run(m, cycles);
        }
        hs_catch_up(m, coco3_ticks(m));
        if (cart_due(&m->port) <= coco3_ticks(m)) cart_run(m, coco3_ticks(m));
    }
    return (uint32_t)(coco3_ticks(m) - start);
}

uint32_t COCO3_HOT2(coco3_run_field)(coco3_t *m) {
    uint64_t start = coco3_ticks(m);
    uint32_t f = m->fields;
    while (m->fields == f) {
        uint64_t now = coco3_ticks(m);
        uint64_t e = v_tick(m);
        (void)coco3_run(m, e > now ? (uint32_t)(e - now) : 1u);
    }
    /* The cartridges' voices up to here, once a field unless the bus hears
     * them sooner, the Speech/Sound Cartridge left behind while it is quiet
     * (ssc.h); then the field's samples, for the port to drain (design.md
     * §6 M8). */
    if (cart_voiced(&m->port)) cart_voices_before(m, coco3_ticks(m));
    cart_sym12_run(&m->port, coco3_ticks(m));
    if (m->port.sdc_slot >= 0) sdc_poll(m);
    pcm_advance(&m->pcm, (uint32_t)coco3_ticks(m));
    return (uint32_t)(coco3_ticks(m) - start);
}

void coco3_set_frame(coco3_t *m, video_frame_t *f) {
    if (f && !m->frame) {
        /* The field has been counted only where it changes: step from the
         * line now. */
        fs_catch_up(m, coco3_ticks(m));
    }
    m->frame = f;
    m->fs_due = 0;
    m->vid_log_n = 0;
    m->vid_log0 = 0;
    m->vid_last_ok = false;
    if (f) {
        /* Nothing in it yet: its lines may hold another field's writes. */
        f->lines = 0;
        f->nchg = 0;
        f->tall = field_tall(m);
    }
    if (!f) m->vid_hb_due = 0;
}

void coco3_key_set(coco3_t *m, int row, int col, bool down) {
    if (row < 0 || row >= COCO3_KEY_ROWS || col < 0 || col >= COCO3_KEY_COLS) return;
    if (down) m->keys[col] |= (uint8_t)(1u << row);
    else      m->keys[col] &= (uint8_t)~(1u << row);
    il1_update(m, coco3_ticks(m));
}

void coco3_keys_set(coco3_t *m, const uint8_t keys[COCO3_KEY_COLS]) {
    memcpy(m->keys, keys, sizeof m->keys);
    il1_update(m, coco3_ticks(m));
}

void coco3_joystick_set(coco3_t *m, unsigned stick, int x, int y, bool fire) {
    if (stick >= COCO3_JOYSTICKS) return;
    m->joy_axis[stick][0] = x < 0 ? 0u : x > 0 ? 65535u : COCO3_JOY_CENTRE;
    m->joy_axis[stick][1] = y < 0 ? 0u : y > 0 ? 65535u : COCO3_JOY_CENTRE;
    if (fire) m->joy_buttons |= (uint8_t)(1u << stick);
    else      m->joy_buttons &= (uint8_t)~(1u << stick);
    il1_update(m, coco3_ticks(m));
}

/* JOYSTK reads place p when the axis is at or above the DAC's level for
 * p, (p << 10) | 512 (pia0a_pins), and below p + 1's: p << 10 | 1023 is
 * the middle of that step. */
_Static_assert(COCO3_JOY_CENTRE == ((31u << 10) | 1023u), "the centre is place 31's middle");
_Static_assert(COCO3_JOY_PLACES == 64u, "JOYSTK's six bits");

void coco3_joystick_put(coco3_t *m, unsigned stick, unsigned axis, unsigned place) {
    if (stick >= COCO3_JOYSTICKS || axis > 1u) return;
    if (place >= COCO3_JOY_PLACES) place = COCO3_JOY_PLACES - 1u;
    m->joy_axis[stick][axis] = (uint16_t)((place << 10) | 1023u);
}

unsigned coco3_joystick_place(const coco3_t *m, unsigned stick, unsigned axis) {
    if (stick >= COCO3_JOYSTICKS || axis > 1u) return 0;
    return m->joy_axis[stick][axis] >> 10;
}

/* After a state's fields are put back (snapshot.c): what is worked out
 * from them rather than kept. The page table and the blocks from the
 * GIME, the extension, the RAM's size and the CTS slot; EI0's level from
 * the CART line; the CPU's lines from the PIAs,
 * the GIME and the cartridge, and its attention from those (an explicit
 * mc6809_attn, planted out, changed nothing: cart_lines works it out);
 * the keys
 * released, which are not state; and the sound's sample grid started
 * again at the restored tick, at the restored level, the drives quiet
 * but their motor as the latch has it (pico-coco's coco_restored). A
 * frame given to this machine is kept; without one, no line is due to be
 * caught (coco3_set_frame). */
void coco3_restored(coco3_t *m) {
    size_ram(m, m->cfg.ram_k);
    map(m);
    m->hs_change = 0;
    m->fs_due = 0;
    m->due_first = 0;
    memset(m->pia_edge, 0, sizeof m->pia_edge);
    m->cpu.io_at = 0;
    m->cpu.run_limit = 0;
    if (!m->frame) m->vid_hb_due = 0;
    memset(m->keys, 0, sizeof m->keys);
    joysticks_centre(m);
    m->cpu.irq = m->cpu.firq = 0;
    /* EI0's level is the CART line's, from the port (cart_q): Q, or a
     * 6551's IRQ. */
    bool line = cart_on_q(&m->port) || cart_line_low(&m->port);
    m->gime.il = (uint8_t)((m->gime.il & ~GIME_INT_EI0) | (line ? GIME_INT_EI0 : 0u));
    update_irq(m);
    cart_restored(m);   /* NMI and HALT, which work the CPU's attention out */
    uint32_t now = (uint32_t)coco3_ticks(m);
    coco3_disk_restored(m);
    drivesnd_quiet(&m->pcm.drive);
    pcm_restart(&m->pcm, now);
    sound_give(m, now);
}

void coco3_copy(coco3_t *dst, const coco3_t *src) {
    uint8_t *ram = dst->ram;
    video_frame_t *frame = dst->frame;
    memcpy(dst, src, sizeof *dst);
    dst->ram = ram;
    dst->fs_due = 0;
    dst->frame = frame;   /* the frame, like the RAM, is the caller's */
    memcpy(dst->ram, src->ram, (size_t)src->ram_mask + 1u);
    size_ram(dst, src->cfg.ram_k);
    map(dst);
}
