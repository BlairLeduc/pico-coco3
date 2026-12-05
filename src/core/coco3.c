/* coco3.c — the machine (coco3.h, design.md §6 M2).
 *
 * The run loop, the interrupts and the lazy HS are pico-coco's coco.c
 * (CoCo §8.3, §13), with the SAM and the VDG taken out and the GIME's
 * lines and field in their place: XRoar 1.13's coco3.c and tcc1014.c,
 * read 2026-12-05, are the oracle, held by the trace diff
 * (tools/trace/trace-coco3.sh). Nothing of XRoar is copied.
 */

#include "coco3.h"

#include <string.h>

#include "bus.h"
#include "hot.h"

void coco3_config_default(coco3_config_t *cfg) {
    cfg->ram_k = 512;
    cfg->cpu = COCO3_CPU_6809;
}

/* ---- the map ---------------------------------------------------------- */

int32_t COCO3_HOT1(coco3_ram_index)(const coco3_t *m, uint16_t a) {
    unsigned bank;
    if (gime_select(&m->gime, a, &bank) != GIME_SEL_RAM) return -1;
    return (int32_t)((((uint32_t)bank << 13) | (a & (COCO3_BANK_SIZE - 1u))) & m->ram_mask);
}

/* Every page below $FF00 from the GIME's decode: RAM reads and writes
 * fast, the internal ROM reads fast at A & $7FFF (XRoar's rombank_d8 on
 * the CPU's address, whatever the bank), and the cartridge's ROM and a
 * write to ROM take the slow path. $FFxx is always slow. */
static void map(coco3_t *m) {
    for (unsigned p = 0; p < COCO3_IO_PAGE; p++) {
        page_t *pg = &m->page[p];
        uint16_t a = (uint16_t)(p << 8);
        unsigned bank;
        switch (gime_select(&m->gime, a, &bank)) {
        case GIME_SEL_RAM: {
            uint32_t i = (((uint32_t)bank << 13) | (a & (COCO3_BANK_SIZE - 1u))) & m->ram_mask;
            pg->read = &m->ram[i];
            pg->write = &m->ram[i];
            break;
        }
        case GIME_SEL_ROM:
            pg->read = m->rom_present ? &m->rom[a & (COCO3_ROM_SIZE - 1u)] : NULL;
            pg->write = NULL;
            break;
        default:
            pg->read = NULL;
            pg->write = NULL;
            break;
        }
    }
    m->page[COCO3_IO_PAGE].read = NULL;
    m->page[COCO3_IO_PAGE].write = NULL;
}

/* ---- time ------------------------------------------------------------- */

uint64_t COCO3_HOT1(coco3_ticks)(const coco3_t *m) {
    return m->tick0 + (m->cpu.cycles - m->cyc0) * m->tpc;
}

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
    m->tpc = gime_fast(&m->gime) ? 8u : 16u;
    /* The slice was sized in cycles at the old rate: end it after this
     * instruction, so the run recomputes it in ticks (coco3_run). */
    mc6809_stop(&m->cpu);
}

/* ---- interrupts ------------------------------------------------------- */

/* PIA0's two outputs on IRQ, PIA1's on FIRQ; the GIME's own are M3. */
static void update_irq(coco3_t *m) {
    mc6809_set_irq(&m->cpu, COCO3_IRQ_PIA0, mc6821_irq(&m->pia0.a) || mc6821_irq(&m->pia0.b));
    mc6809_set_firq(&m->cpu, COCO3_FIRQ_PIA1, mc6821_irq(&m->pia1.a) || mc6821_irq(&m->pia1.b));
}

/* The PIAs' outputs rise tRS3 after an enabled edge: 1 us, 14 ticks as
 * XRoar counts it (CoCo §18). Each port's pending rise is a tick, or 0,
 * and the first edge's stands, as XRoar's event does. */
#define TRS3_TICKS 14u

static mc6821_port_t *pia_port(coco3_t *m, unsigned i) {
    switch (i) {
    case 0:  return &m->pia0.a;
    case 1:  return &m->pia0.b;
    case 2:  return &m->pia1.a;
    default: return &m->pia1.b;
    }
}

/* C1 of port `i` takes `level` at tick `t`. */
static void c1_edge(coco3_t *m, unsigned i, bool level, uint64_t t) {
    if (mc6821_set_c1(pia_port(m, i), level) && !m->irq_due[i]) {
        m->irq_due[i] = t + TRS3_TICKS;
        if (m->irq_due[i] < m->due_first) m->due_first = m->irq_due[i];
        mc6809_stop(&m->cpu);   /* a new stop point for the slice (coco3_run) */
    }
}

static uint64_t next_due(coco3_t *m) {
    if (m->due_first) return m->due_first;
    uint64_t d = UINT64_MAX;
    for (unsigned i = 0; i < COCO3_PIA_PORTS; i++)
        if (m->irq_due[i] && m->irq_due[i] < d) d = m->irq_due[i];
    m->due_first = d;
    return d;
}

static void raise_due(coco3_t *m, uint64_t t) {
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
 * from line 1 begins and rises COCO3_HS_LOW_TICKS on; before line 1 it
 * is low, as RESET left the PIA's C1. */

/* Where `t` falls in its line, for t at or after line 1's start. Inside
 * this field the difference fits 32 bits, which the M33 divides in
 * hardware (CoCo's line_tick). */
static inline uint32_t line_tick(const coco3_t *m, uint64_t t) {
    uint64_t d = t - m->line0;
    uint64_t f = m->field_start > m->line0 ? m->field_start - m->line0 : 0;
    f -= f % COCO3_LINE_TICKS;
    if (d >= f && d - f <= UINT32_MAX) return (uint32_t)(d - f) % COCO3_LINE_TICKS;
    return (uint32_t)(d % COCO3_LINE_TICKS);
}

static bool hs_level(const coco3_t *m, uint64_t t) {
    if (t < m->line0 + COCO3_LINE_TICKS) return false;
    return line_tick(m, t) >= COCO3_HS_LOW_TICKS;
}

/* The first HS edge after `t` of the kind CA1 is set to take. */
static uint64_t hs_next_edge(const coco3_t *m, uint64_t t) {
    uint32_t off = (m->pia0.a.cr & MC6821_CR_C1_RISE) ? COCO3_HS_LOW_TICKS : 0u;
    uint64_t first = m->line0 + COCO3_LINE_TICKS + off;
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
    if (t < m->line0 + COCO3_LINE_TICKS) {
        m->hs_change = m->line0 + COCO3_LINE_TICKS + COCO3_HS_LOW_TICKS;
    } else {
        uint32_t in = line_tick(m, t);
        m->hs_change = t - in + (in < COCO3_HS_LOW_TICKS ? COCO3_HS_LOW_TICKS : COCO3_LINE_TICKS);
    }
}

/* ---- FS, on PIA0 CB1 -------------------------------------------------- */

/* Its next edge's tick: at the vertical-border point of its line, by the
 * mode now (XRoar takes the mode as the line begins; gime.h). */
static uint64_t fs_edge_tick(const coco3_t *m) {
    return m->line0 + (uint64_t)m->fs_line * COCO3_LINE_TICKS + gime_vb_ticks(&m->gime);
}

/* Every FS edge up to `t`: a fall begins a field of 263 lines, or 314
 * with H50 set, as the field begins (XRoar's do_vb_irq); a rise follows
 * COCO3_FS_LOW_LINES lines on. */
static void COCO3_HOT1(fs_catch_up)(coco3_t *m, uint64_t t) {
    for (;;) {
        uint64_t e = fs_edge_tick(m);
        if (e > t) return;
        if (m->fs_rising) {
            c1_edge(m, 1, true, e);
            m->sound_fed = true;   /* XRoar's sound updates at FS's rise */
            m->fs_line += m->field_lines - COCO3_FS_LOW_LINES;
            m->fs_rising = false;
        } else {
            c1_edge(m, 1, false, e);
            m->field_start = e;
            m->fields++;
            m->field_lines = (m->gime.reg[8] & 0x08u) ? COCO3_FIELD_LINES_50 : COCO3_FIELD_LINES;
            m->fs_line += COCO3_FS_LOW_LINES;
            m->fs_rising = true;
        }
    }
}

static void bring_up(coco3_t *m, uint64_t t) {
    hs_catch_up(m, t);
    fs_catch_up(m, t);
    raise_due(m, t);
}

/* When the slow-path access now being made falls: the instruction began
 * at the CPU's count, and the access is at the end of cycle io_at of it
 * (bus.h). */
static uint64_t access_tick(const coco3_t *m) {
    return coco3_ticks(m) + (uint64_t)(m->cpu.io_at & ~MC6809_IO_LAST) * m->tpc;
}

/* Before a PIA access: everything up to it, and if it is the instruction's
 * last cycle, the CPU decides at the boundary on the lines as they stood
 * at that cycle's start (mc6809.h). */
static void COCO3_HOT1(before_pia)(coco3_t *m) {
    uint64_t t = access_tick(m);
    if (m->cpu.io_at & MC6809_IO_LAST) {
        bring_up(m, t - m->tpc);
        update_irq(m);
        mc6809_lines_late(&m->cpu);
    }
    bring_up(m, t);
}

/* ---- the PIAs' pins --------------------------------------------------- */

/* PIA0 port A: the keyboard's rows, low where a pressed key's column is
 * driven low; PA7 the joystick comparator, the sticks centred and the
 * DAC compared as XRoar's coco3.c does (CoCo §11.4). */
#define JOY_CENTRE 32767u

static uint8_t pia0a_pins(coco3_t *m) {
    uint8_t cols_low = (uint8_t)~mc6821_out(&m->pia0.b);
    uint8_t rows = 0x7Fu;
    for (unsigned c = 0; c < COCO3_KEY_COLS; c++)
        if (cols_low & (1u << c)) rows &= (uint8_t)~m->keys[c];
    unsigned dac = (((unsigned)mc6821_out(&m->pia1.a) & 0xFCu) | 2u) << 8;
    return (uint8_t)(rows | (JOY_CENTRE >= dac ? 0x80u : 0u));
}

/* Port B has no pull-ups: an input nothing drives reads low. The CoCo
 * 3's PB6 is a keyboard column like the others; only PIA1 PB2 is tied
 * to it (XRoar's keyboard_update; CoCo §18). */
static uint8_t pia0b_pins(const coco3_t *m) {
    (void)m;
    return 0x00u;
}

/* ---- the sound bus's level, for PB1 ---------------------------------- */

/* Where each control line stands, as XRoar's PIA has it: an output set by
 * hand drives its level; otherwise the A side reads high, having pull-ups,
 * and the B side low (CoCo §10, §18). */
static bool ca2_level(const mc6821_port_t *a) {
    return (a->cr & MC6821_CR_C2_OUT) ? mc6821_c2_out(a) : true;
}

static bool cb2_level(const mc6821_port_t *b) {
    return (b->cr & MC6821_CR_C2_OUT) ? mc6821_c2_out(b) : false;
}

/* The bus's level by source and by the single bit: pico-coco's model of
 * XRoar's measured voltages, in hundredths of a volt (CoCo §10, §18: low),
 * which XRoar's coco3 shares. Index 0 the single bit disabled, 1 enabled
 * and low, 2 enabled and high; the sources are PIA0 CB2 and CA2 as a
 * number: the DAC, the tape, the cartridge and a fourth. Only PB1's
 * feedback uses it until the sound's milestone. */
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
 * 126ths: the DAC's six bits doubled, the idle tape at its middle, no
 * cartridge. */
static uint32_t sound_level_now(const coco3_t *m) {
    const mc6821_port_t *pb = &m->pia1.b;
    bool sbs = (pb->ddr & 0x02u) != 0;
    bool sbs_high = (pb->out & 0x02u) != 0;
    unsigned s = sbs ? (sbs_high ? 2u : 1u) : 0u;
    if (cb2_level(pb)) {
        unsigned src = (cb2_level(&m->pia0.b) ? 2u : 0u) | (ca2_level(&m->pia0.a) ? 1u : 0u);
        unsigned in = 0;
        if (src == SOURCE_DAC) in = ((unsigned)mc6821_out(&m->pia1.a) >> 2) * 2u;
        else if (src == SOURCE_TAPE) in = 63u;
        return (uint32_t)sound_gain[src][s] * in + (uint32_t)sound_offset[src][s] * 126u;
    }
    if (sbs) return (uint32_t)sbs_offset[sbs_high] * 126u;
    return m->sound_level;
}

/* After a write that can move the bus. XRoar's sound updates, and feeds
 * PB1 back, at each FS rise and when the single bit or the multiplexer
 * is first enabled (CoCo §10). */
static void update_sound(coco3_t *m) {
    const mc6821_port_t *pb = &m->pia1.b;
    if ((pb->ddr & 0x02u) || cb2_level(pb)) m->sound_fed = true;
    m->sound_level = sound_level_now(m);
}

/* PIA1 port B: PB2 high where PIA0 drives PB6 high as an output (XRoar
 * reads it through PIA0's col_source, which an input does not drive);
 * PB1, the single bit set as an input, reads the bus back inverted, high
 * while it is under 0.3 of its full scale, once XRoar's sound has fed it
 * back, and low before; PB0, the serial input, low. */
static uint8_t pia1b_pins(const coco3_t *m) {
    uint8_t in = (m->sound_fed && m->sound_level < COCO3_SOUND_PB1_LOW) ? 0x02u : 0x00u;
    if (m->pia0.b.out & m->pia0.b.ddr & 0x40u) in |= 0x04u;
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

static uint8_t io_read(coco3_t *m, uint16_t a) {
    unsigned off = a & 0xFFu;
    unsigned reg = a & 3u;
    /* $FF00-$FF0F is PIA0 and $FF20-$FF2F PIA1; $FF10 and $FF30 answer
     * nothing on the CoCo 3 (XRoar's decode). */
    if (off < 0x40u && !(off & 0x10u)) {
        before_pia(m);
        uint8_t v;
        if (!(off & 0x20u)) {
            if (reg == 0u) m->pia0.a.in = pia0a_pins(m);
            if (reg == 2u) m->pia0.b.in = pia0b_pins(m);
            v = mc6821_read(&m->pia0, reg);
        } else {
            if (reg == 2u) m->pia1.b.in = pia1b_pins(m);
            m->pia1.a.in = 0xFEu;   /* PA0, the cassette's comparator: no tape */
            v = mc6821_read(&m->pia1, reg);
        }
        update_irq(m);
        return v;
    }
    if (off >= 0x90u && off < 0xE0u) return gime_read(&m->gime, a, open_bus(m));
    if (off >= 0xE0u)   /* the vectors, from the ROM whatever the map */
        return m->rom_present ? m->rom[a & (COCO3_ROM_SIZE - 1u)] : open_bus(m);
    return open_bus(m);   /* the cartridge's $FF40-$FF5F, and the unused */
}

static void io_write(coco3_t *m, uint16_t a, uint8_t v) {
    unsigned off = a & 0xFFu;
    unsigned reg = a & 3u;
    if (off < 0x40u && !(off & 0x10u)) {
        before_pia(m);
        mc6821_write((off & 0x20u) ? &m->pia1 : &m->pia0, reg, v);
        update_sound(m);
        update_irq(m);
        if (reg & 1u) mc6809_stop(&m->cpu);   /* C1's enable moves the slice's end */
        return;
    }
    if (off >= 0x90u && off < 0xE0u) {
        bool fast = gime_fast(&m->gime);
        if (gime_write(&m->gime, a, v)) map(m);
        if (gime_fast(&m->gime) != fast) retime(m);
        /* VMODE and VRES move FS's point in the line. */
        if (off == 0x98u || off == 0x99u || off == 0x90u) mc6809_stop(&m->cpu);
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

void coco3_init(coco3_t *m, const coco3_config_t *cfg, uint8_t *ram) {
    memset(m, 0, sizeof *m);
    m->cfg = *cfg;
    m->ram = ram;
    m->ram_mask = (cfg->ram_k >= 512u ? COCO3_RAM_MAX : COCO3_RAM_SMALL) - 1u;
    m->tpc = 16u;
    m->field_lines = COCO3_FIELD_LINES;
    mc6809_init(&m->cpu);
    map(m);
}

bool coco3_load_rom(coco3_t *m, const uint8_t *data, size_t len) {
    if (len != COCO3_ROM_SIZE) return false;
    memcpy(m->rom, data, len);
    m->rom_present = true;
    map(m);
    return true;
}

/* XRoar's coco3_reset: the PIAs, their C1s low; the GIME, whose lines
 * begin again COCO3_RESET_PHASE ticks on, and whose FS falls when its
 * line count reaches the field's lines (XRoar's lF, 0 at power-on, so
 * line 1 then); and the CPU. */
static void reset_lines(coco3_t *m, uint32_t fall_line) {
    mc6821_reset(&m->pia0);
    mc6821_reset(&m->pia1);
    m->pia0.a.c1 = m->pia0.b.c1 = m->pia1.a.c1 = m->pia1.b.c1 = false;
    gime_reset(&m->gime);
    map(m);
    m->cpu.io_at = 0;
    retime(m);
    uint64_t t = coco3_ticks(m);
    m->line0 = t + COCO3_RESET_PHASE;
    m->fs_line = fall_line;
    m->fs_rising = false;
    memset(m->irq_due, 0, sizeof m->irq_due);
    m->due_first = 0;
    m->hs_seen = t;
    m->hs_change = 0;
    update_irq(m);
    update_sound(m);   /* the bus holds what it had: nothing drives it */
    if (m->cfg.cpu == COCO3_CPU_6309) hd6309_reset(m);
    else mc6809_reset(m);
}

void coco3_reset(coco3_t *m) {
    reset_lines(m, m->field_lines);
}

void coco3_power_on(coco3_t *m) {
    memset(m->ram, 0, (size_t)m->ram_mask + 1u);   /* XRoar's -ram-init clear */
    memset(m->keys, 0, sizeof m->keys);
    memset(m->gime.mmu, 0, sizeof m->gime.mmu);
    mc6809_init(&m->cpu);
    if (m->cfg.cpu == COCO3_CPU_6309) {
        /* XRoar's HD6309 powers on with every register but CC and DP
         * all ones, where its MC6809 measured zero (design.md §7). */
        mc6809_t *c = &m->cpu;
        c->a = c->b = 0xFFu;
        c->x = c->y = c->u = c->s = c->w = c->v = 0xFFFFu;
    }
    m->tick0 = m->cyc0 = 0;
    m->field_start = 0;
    m->fields = 0;
    m->field_lines = COCO3_FIELD_LINES;
    m->sound_fed = false;
    m->sound_level = 0;   /* XRoar's bus starts at 0 */
    reset_lines(m, 1u);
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
        update_irq(m);
        if (now >= target) break;
        uint64_t stop = target;
        if (m->pia0.a.cr & MC6821_CR_C1_IRQ) {
            uint64_t e = hs_next_edge(m, now);
            if (e < stop) stop = e;
        }
        uint64_t fs = fs_edge_tick(m);
        if (fs < stop) stop = fs;
        uint64_t due = next_due(m);
        if (due != UINT64_MAX && due + m->tpc < stop) stop = due + m->tpc;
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
    }
    return (uint32_t)(coco3_ticks(m) - start);
}

uint32_t COCO3_HOT2(coco3_run_field)(coco3_t *m) {
    uint64_t start = coco3_ticks(m);
    uint32_t f = m->fields;
    while (m->fields == f) {
        uint64_t now = coco3_ticks(m);
        uint64_t e = fs_edge_tick(m);
        (void)coco3_run(m, e > now ? (uint32_t)(e - now) : 1u);
    }
    return (uint32_t)(coco3_ticks(m) - start);
}

void coco3_key_set(coco3_t *m, int row, int col, bool down) {
    if (row < 0 || row >= COCO3_KEY_ROWS || col < 0 || col >= COCO3_KEY_COLS) return;
    if (down) m->keys[col] |= (uint8_t)(1u << row);
    else      m->keys[col] &= (uint8_t)~(1u << row);
}

void coco3_copy(coco3_t *dst, const coco3_t *src) {
    uint8_t *ram = dst->ram;
    memcpy(dst, src, sizeof *dst);
    dst->ram = ram;
    memcpy(dst->ram, src->ram, (size_t)src->ram_mask + 1u);
    map(dst);
}
