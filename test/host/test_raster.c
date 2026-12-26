/* test_raster.c — writes that change the GIME's picture within a line
 * (video.h, design.md §7), as Luc Dion's GIMETORT and a photograph of its
 * screen on a CoCo 3 place them. The disk and the photograph are not
 * ours to ship: these are small guest programs of the test's own, run in
 * RAM, whose writes fall at ticks the test reads back.
 */

#include <string.h>

#include "bus.h"
#include "coco3.h"
#include "panel.h"
#include "snap_util.h"
#include "test_util.h"
#include "video.h"

static uint8_t ram[COCO3_RAM_MAX], rom[COCO3_ROM_SIZE];
static coco3_t m;
/* The part boot() fits: the figures below are the 1986 GIME's, and the
 * 1987's are checked apart. */
static coco3_gime_t part = COCO3_GIME_1986;
static video_frame_t frame;
static uint8_t out[COCO3_VIDEO_WIDTH];

/* 320x192 in 16 colours (HRES 7, CRES 2) at $60000, all `fill`, black
 * border, palette register i of colour i; the CPU fast, in a program at
 * $2000. */
static void boot(uint8_t fill, const uint8_t *prog, size_t n) {
    memset(rom, 0x12, sizeof rom);
    rom[0] = 0x20; rom[1] = 0xFE;
    rom[0x7FFE] = 0x80; rom[0x7FFF] = 0x00;
    coco3_config_t cfg;
    coco3_config_default(&cfg);
    cfg.gime = part;
    coco3_init(&m, &cfg, ram);
    coco3_load_rom(&m, rom, sizeof rom);
    coco3_power_on(&m);
    coco3_set_frame(&m, &frame);
    (void)coco3_run_field(&m);
    bus_write(&m, 0xFF90, 0x00);
    bus_write(&m, 0xFF98, 0x80);
    bus_write(&m, 0xFF99, 0x1E);
    bus_write(&m, 0xFF9A, 0x00);
    bus_write(&m, 0xFF9D, 0xC0);
    bus_write(&m, 0xFF9E, 0x00);
    bus_write(&m, 0xFF9F, 0x00);
    for (unsigned i = 0; i < 16; i++) bus_write(&m, (uint16_t)(0xFFB0u + i), (uint8_t)i);
    memset(ram + 0x60000, fill, 0x10000);
    for (size_t i = 0; i < n; i++) bus_write(&m, (uint16_t)(0x2000u + i), prog[i]);
    bus_write(&m, 0xFFD9, 0);
    m.cpu.pc = 0x2000;
    for (unsigned i = 0; i < 3; i++) (void)coco3_run_field(&m);
}

/* The first line of the picture with a write to `reg` between ticks lo
 * and hi, and the write. */
static const video_line_t *find(unsigned reg, unsigned lo, unsigned hi, const video_change_t **c) {
    for (unsigned r = 0; r < frame.lines; r++) {
        const video_line_t *l = &frame.line[r];
        const video_change_t *ch = video_changes(&frame, l);
        if (l->kind != VIDEO_ACTIVE || !ch || l->nchg != 1u) continue;
        if (ch->reg == reg && ch->at >= lo && ch->at < hi) { *c = ch; return l; }
    }
    return NULL;
}

/* Register 8 written without stopping, 13 writes a line. A 60 Hz field
 * keeps them all, to the picture's last line, in the lines it does not
 * reach (GIMETST1 makes 1,152 a field); a 50 Hz one, which reaches every
 * line, keeps COCO3_VIDEO_CHANGES and spoils no line with them. */
static int test_many(void) {
    static const uint8_t dense[] = {
        0x86, 0x01, 0xC6, 0x02,             /* LDA #1   LDB #2 */
        0xB7, 0xFF, 0xB8, 0xF7, 0xFF, 0xB8, /* STA $FFB8   STB $FFB8 */
        0x12, 0x12, 0x12,
        0x20, 0xF5,
    };
    for (unsigned tall = 0; tall < 2; tall++) {
        boot(0x88, dense, sizeof dense);
        bus_write(&m, 0xFF98, tall ? 0x88 : 0x80);
        bus_write(&m, 0xFF99, 0x7E);                  /* 225 lines */
        bus_write(&m, 0xFF9A, 0x15);
        for (unsigned i = 0; i < 3; i++) (void)coco3_run_field(&m);
        unsigned want = tall ? COCO3_FRAME_LINES : COCO3_FRAME_LINES_60;
        CHECK(frame.tall == (tall != 0) && frame.lines == want, "%u lines, not %u", frame.lines, want);
        unsigned with = 0, active = 0;
        for (unsigned r = 0; r < frame.lines; r++) {
            const video_line_t *l = &frame.line[r];
            CHECK(l->border == 0x15 && l->palette[5] == 5, "line %u: border %u, colour 5 %u", r,
                  l->border, l->palette[5]);
            if (l->kind != VIDEO_ACTIVE) continue;
            active++;
            for (unsigned i = 0; i < l->nbytes; i++)
                CHECK(l->data[i] == 0x88, "line %u: byte %u is $%02X", r, i, l->data[i]);
            const video_change_t *ch = video_changes(&frame, l);
            if (!ch) continue;
            with++;
            for (unsigned i = 0; i < l->nchg; i++)
                CHECK(ch[i].reg == 8 && (ch[i].v == 1 || ch[i].v == 2) &&
                          (!i || ch[i].at > ch[i - 1u].at),
                      "line %u: write %u is %u to %u", r, i, ch[i].v, ch[i].reg);
        }
        CHECK(active == 225u, "%u lines of picture", active);
        if (tall) CHECK(frame.nchg == COCO3_VIDEO_CHANGES && with < 100u, "%u writes on %u lines",
                        frame.nchg, with);
        else CHECK(frame.nchg > 1152u && with == 225u, "%u writes on %u lines", frame.nchg, with);
    }
    return 0;
}

/* The 1987 part, as GIMETST1's captures show it (design.md §7): the same
 * delay from an active area that starts 8 ticks sooner here (177, not
 * 185), 6 in a 512-wide mode (241, not 247). The register written shows
 * for three quarters of a cycle, a quarter of it its old value
 * (gime-measurements 1.7, section 12). */
static int test_1987(void) {
    static const uint8_t pal8[] = {
        0x86, 0x01, 0xB7, 0xFF, 0xB8, 0x8E, 0x00, 0x15, 0x30, 0x1F, 0x26, 0xFC,
        0x86, 0x02, 0xB7, 0xFF, 0xB8, 0x8E, 0x00, 0x15, 0x30, 0x1F, 0x26, 0xFC,
        0x20, 0xE6,
    };
    const video_change_t *c = NULL;
    part = COCO3_GIME_1987;
    for (unsigned narrow = 0; narrow < 2; narrow++) {
        boot(0x88, pal8, sizeof pal8);
        if (narrow) bus_write(&m, 0xFF99, 0x1A);
        for (unsigned i = 0; i < 2; i++) (void)coco3_run_field(&m);
        const video_line_t *l = find(8, 400, 600, &c);
        CHECK(l != NULL, "1987: no line with a palette write in it");
        if (!l) return 1;
        unsigned x = c->at - (narrow ? 241u - 64u : 177u) - 19u;
        video_render(l, c, out);
        CHECK(out[x - 1u] == l->palette[8] && out[x] == c->v && l->palette[8] != c->v,
              "1987, narrow %u, tick %u: %u then %u", narrow, c->at, out[x - 1u], out[x]);
    }
    boot(0x00, pal8, sizeof pal8);
    const video_line_t *l = find(8, 400, 600, &c);
    CHECK(l != NULL, "1987: no line with a palette write in it");
    if (l) {
        unsigned lit = 0;
        video_render(l, c, out);
        for (unsigned i = 0; i < COCO3_VIDEO_WIDTH; i++) lit += out[i] != 0;
        unsigned x = c->at - 177u - 19u;
        CHECK(lit == 6u && out[x - 2u] == l->palette[8] && out[x - 1u] == l->palette[8] &&
              out[x] == c->v && out[x + 3u] == c->v, "1987: a mark of %u ticks", lit);
    }
    part = COCO3_GIME_1986;
    return 0;
}

/* A frame whose 60 Hz field filled its spare lines with writes, given
 * again part way down a 50 Hz field: the lines missed are not drawn, and
 * none is left holding writes. */
static int test_attach(void) {
    static const uint8_t dense[] = {
        0x86, 0x01, 0xC6, 0x02, 0xB7, 0xFF, 0xB8, 0xF7, 0xFF, 0xB8, 0x20, 0xF8,
    };
    boot(0x88, dense, sizeof dense);
    bus_write(&m, 0xFF99, 0x7E);
    for (unsigned i = 0; i < 2; i++) (void)coco3_run_field(&m);
    CHECK(!frame.tall && frame.nchg > COCO3_VIDEO_CHANGES, "%u writes", frame.nchg);
    coco3_set_frame(&m, NULL);
    bus_write(&m, 0xFF98, 0x88);
    for (unsigned i = 0; i < 2; i++) (void)coco3_run_field(&m);
    (void)coco3_run(&m, 280u * COCO3_LINE_TICKS);
    coco3_set_frame(&m, &frame);
    CHECK(m.vid_log0 == 0, "an index of %u into the frame before's writes", (unsigned)m.vid_log0);
    (void)coco3_run_field(&m);
    CHECK(frame.lines == COCO3_FRAME_LINES, "%u lines", frame.lines);
    unsigned missed = 0;
    for (unsigned r = 0; r < frame.lines; r++) {
        const video_line_t *l = &frame.line[r];
        CHECK(l->kind <= VIDEO_ACTIVE, "line %u is of kind %u", r, l->kind);
        if (r < 270u) CHECK(l->kind == VIDEO_NONE && !video_changes(&frame, l), "line %u was not reached", r);
        missed += l->kind == VIDEO_NONE;
    }
    CHECK(missed < frame.lines, "no line after the frame was given");
    /* The field after is whole. */
    (void)coco3_run_field(&m);
    for (unsigned r = 0; r < frame.lines; r++)
        CHECK(frame.line[r].kind != VIDEO_NONE, "line %u missing from a whole field", r);
    return 0;
}

/* Two border lines alike but for where they start, a border write in
 * each: they are drawn differently, so the panel must see a change. */
static int test_border_hash(void) {
    static panel_t panel;
    static bool dirty[COCO3_PANEL_H];
    memset(&frame, 0, sizeof frame);
    memset(&panel, 0, sizeof panel);
    frame.lines = COCO3_FRAME_LINES_60;
    for (unsigned r = 0; r < frame.lines; r++) frame.line[r].kind = VIDEO_BORDER;
    video_line_t *l = &frame.line[100];
    l->vres = 0x04;
    l->start = 175;
    l->nchg = 1;
    frame.nchg = 1;
    video_pool(&frame)[0] = (video_change_t){ .at = 406, .reg = VIDEO_R_BORDER, .v = 15 };
    uint8_t was[COCO3_VIDEO_WIDTH];
    video_render(l, video_changes(&frame, l), was);
    (void)panel_plan(&panel, &frame, dirty);
    CHECK(panel_plan(&panel, &frame, dirty) == 0u, "the same frame again is dirty");
    l->start = 177;
    video_render(l, video_changes(&frame, l), out);
    CHECK(memcmp(was, out, sizeof out) != 0, "the two starts draw alike");
    CHECK(panel_plan(&panel, &frame, dirty) == 1u, "the border moved unseen");
    /* The control: without a write the start changes nothing. */
    l->nchg = 0;
    (void)panel_plan(&panel, &frame, dirty);
    l->start = 175;
    CHECK(panel_plan(&panel, &frame, dirty) == 0u, "a plain border line is dirty for its start");
    return 0;
}

/* ---- the field's next step, kept (coco3.h's fs_due) -------------------- */

/* Two machines given the same: one keeps the tick the field next steps
 * at, the other works it out again before everything it does. */
static coco3_t kept, fresh;
static uint8_t kept_ram[COCO3_RAM_MAX], fresh_ram[COCO3_RAM_MAX];
static video_frame_t kept_f, fresh_f;
static mem_t saved;

static uint32_t due_s = 7u;
static unsigned due_rnd(void) {
    due_s = due_s * 1664525u + 1013904223u;
    return due_s >> 16;
}

static int due_agrees(int step, unsigned op) {
    const coco3_t *a = &kept, *b = &fresh;
    CHECK(coco3_ticks(a) == coco3_ticks(b) && a->cpu.pc == b->cpu.pc && a->fields == b->fields &&
              a->v_next == b->v_next && a->v_active == b->v_active && a->line0 == b->line0,
          "step %d, op %u: the field parted", step, op);
    CHECK(a->gime.irq == b->gime.irq && a->cpu.irq == b->cpu.irq && a->pia0.b.cr == b->pia0.b.cr &&
              a->vbord_due == b->vbord_due,
          "step %d, op %u: the interrupts parted", step, op);
    CHECK(a->vid_b == b->vid_b && a->vid_row == b->vid_row && a->vid_xoff == b->vid_xoff &&
              a->vid_stride == b->vid_stride && a->vid_hb_due == b->vid_hb_due,
          "step %d, op %u: the picture's counts parted", step, op);
    CHECK(kept_f.lines == fresh_f.lines && kept_f.nchg == fresh_f.nchg, "step %d, op %u: %u lines, not %u",
          step, op, kept_f.lines, fresh_f.lines);
    for (unsigned y = 0; y < kept_f.lines; y++) {
        const video_line_t *l = &kept_f.line[y], *n = &fresh_f.line[y];
        CHECK(l->kind == n->kind && l->row == n->row && l->nbytes == n->nbytes && l->vres == n->vres &&
                  !memcmp(l->data, n->data, l->nbytes),
              "step %d, op %u: line %u parted", step, op, y);
    }
    return 0;
}

static int test_due(void) {
    memset(rom, 0x12, sizeof rom);
    rom[0] = 0x20; rom[1] = 0xFE;                 /* $8000: BRA * */
    rom[0x7FFE] = 0x80; rom[0x7FFF] = 0x00;
    coco3_config_t cfg;
    coco3_config_default(&cfg);
    coco3_t *mc[2] = { &kept, &fresh };
    video_frame_t *fr[2] = { &kept_f, &fresh_f };
    for (unsigned k = 0; k < 2u; k++) {
        coco3_init(mc[k], &cfg, k ? fresh_ram : kept_ram);
        coco3_load_rom(mc[k], rom, sizeof rom);
        coco3_power_on(mc[k]);
        for (uint32_t i = 0; i < 512u * 1024u; i++) mc[k]->ram[i] = (uint8_t)(i * 31u >> 3);
        coco3_set_frame(mc[k], fr[k]);
    }
    CHECK(mem_save(&saved, &kept, NULL) == SNAP_OK, "the state was not saved");
    static const uint8_t regs[8] = { 0x90, 0x98, 0x98, 0x99, 0x99, 0x99, 0x9F, 0x92 };
    for (int s = 0; s < 60000; s++) {
        unsigned op = due_rnd() % 400u;
        uint8_t v = (uint8_t)due_rnd(), reg = regs[due_rnd() % 8u];
        uint32_t t = op % 7u ? due_rnd() % 700u + 1u : due_rnd() % 20000u + 1u;
        if (reg == 0x90u) v |= 0x20u;             /* IEN */
        if (reg == 0x92u) v = 0x08u;              /* VBORD */
        for (unsigned k = 0; k < 2u; k++) {
            coco3_t *m = mc[k];
            if (k) m->fs_due = 0;
            if (op == 0u) {
                coco3_reset(m);
            } else if (op == 1u) {
                coco3_set_frame(m, NULL);
            } else if (op < 5u) {
                fr[k]->lines = 0;
                coco3_set_frame(m, fr[k]);
            } else if (op == 5u) {                /* back to an earlier time */
                CHECK(mem_load(&saved, m) == SNAP_OK, "the state was refused");
            } else if (op == 6u) {
                coco3_run_field(m);               /* where the board saves */
                if (k) CHECK(mem_save(&saved, m, NULL) == SNAP_OK, "the state was not saved");
            } else if (op < 150u) {
                bus_write(m, (uint16_t)(0xFF00u | reg), v);
            }
            if (k) m->fs_due = 0;
            coco3_run(m, t);
        }
        if (due_agrees(s, op)) return 1;
    }
    /* A copy of a machine with a frame, into one without. */
    static coco3_t copy;
    static uint8_t copy_ram[COCO3_RAM_MAX];
    coco3_init(&copy, &cfg, copy_ram);
    for (unsigned k = 0; k < 2u; k++) coco3_set_frame(mc[k], fr[k]);
    coco3_run(&kept, 5000u);
    coco3_copy(&copy, &kept);
    CHECK(copy.fs_due == 0 && !copy.frame, "a copy without the frame kept the frame's next step");
    return 0;
}

/* A line's bytes against RAM, at every HOFF: they wrap in the 256 from
 * the line's address, across the 8 KB blocks too. */
static int test_hoff_bytes(void) {
    static const uint8_t rest[] = { 0x20, 0xFE };
    boot(0x00, rest, sizeof rest);
    for (uint32_t i = 0; i < 0x10000u; i++) ram[0x60000u + i] = (uint8_t)(i ^ (i >> 7) ^ (i >> 11));
    for (unsigned h = 0; h < 128u; h++) {
        bus_write(&m, 0xFF9F, (uint8_t)h);
        for (unsigned f = 0; f < 2u; f++) (void)coco3_run_field(&m);
        unsigned y = 0;
        for (unsigned r = 0; r < frame.lines; r++) {
            const video_line_t *l = &frame.line[r];
            if (l->kind != VIDEO_ACTIVE) continue;
            for (unsigned k = 0; k < l->nbytes; k++) {
                uint32_t a = 0x60000u + y * 160u + ((2u * h + k) & 0xFFu);
                CHECK(l->data[k] == ram[a], "HOFF %u, line %u, byte %u: %02X, not %02X", h, y, k,
                      l->data[k], ram[a]);
                if (l->data[k] != ram[a]) return 1;
            }
            y++;
        }
        CHECK(y == 192u, "%u lines of picture", y);
    }
    return 0;
}

int main(void) {
    const video_change_t *c = NULL;
    if (test_many()) return 1;
    if (test_1987()) return 1;
    if (test_attach()) return 1;
    if (test_border_hash()) return 1;

    /* Palette register 8 written 1 and 2 by turns, the loop not a line's
     * length: the picture of register 8 changes 204 ticks after the
     * line's start and the write's, and from 2 before until 6 after a
     * picture of register 0 shows register 8 instead. */
    static const uint8_t pal8[] = {
        0x86, 0x01, 0xB7, 0xFF, 0xB8,       /* LDA #1   STA $FFB8 */
        0x8E, 0x00, 0x15, 0x30, 0x1F, 0x26, 0xFC,
        0x86, 0x02, 0xB7, 0xFF, 0xB8,
        0x8E, 0x00, 0x15, 0x30, 0x1F, 0x26, 0xFC,
        0x20, 0xE6,
    };
    boot(0x88, pal8, sizeof pal8);
    const video_line_t *l = find(8, 400, 600, &c);
    CHECK(l != NULL, "no line with a palette write in it");
    if (l) {
        unsigned x = c->at - 204u;
        video_render(l, c, out);
        CHECK(out[x - 1u] == l->palette[8] && out[x] == c->v && out[639] == c->v &&
              out[0] == l->palette[8] && l->palette[8] != c->v,
              "tick %u: %u then %u, line began %u, wrote %u", c->at, out[x - 1u], out[x],
              l->palette[8], c->v);
    }
    boot(0x00, pal8, sizeof pal8);
    l = find(8, 400, 600, &c);
    CHECK(l != NULL, "no line with a palette write in it");
    if (l) {
        unsigned x = c->at - 204u, lit = 0;
        video_render(l, c, out);
        for (unsigned i = 0; i < COCO3_VIDEO_WIDTH; i++) lit += out[i] != 0;
        CHECK(lit == 8u && out[x - 2u] == l->palette[8] && out[x - 1u] == l->palette[8] &&
              out[x] == c->v && out[x + 5u] == c->v,
              "a flash of %u ticks, %u then %u", lit, out[x - 1u], out[x]);
        /* The control: without the write there is none. */
        video_render(l, NULL, out);
        lit = 0;
        for (unsigned i = 0; i < COCO3_VIDEO_WIDTH; i++) lit += out[i] != 0;
        CHECK(lit == 0u, "lit %u ticks with no write", lit);
    }
    CHECK(frame.nchg < COCO3_VIDEO_CHANGES, "%u writes kept", frame.nchg);

    /* The value it has already, written again, and one only read: both
     * parts show the access all the same (GIMETORT's last write;
     * gime-measurements 1.7, section 12). At 0.89 MHz a mark is twice as
     * long, and the new colour 4 ticks later in its cycle. */
    static const uint8_t same[] = {
        0x86, 0x08, 0xB7, 0xFF, 0xB8,       /* LDA #8   STA $FFB8 */
        0x8E, 0x00, 0x15, 0x30, 0x1F, 0x26, 0xFC,
        0x20, 0xF2,
    };
    static const uint8_t read[] = {
        0x12, 0x12, 0xB6, 0xFF, 0xB8,       /* NOP NOP  LDA $FFB8 */
        0x8E, 0x00, 0x15, 0x30, 0x1F, 0x26, 0xFC,
        0x20, 0xF2,
    };
    for (unsigned k = 0; k < 12u; k++) {
        bool y1987 = k & 1u, slow = k & 2u;
        unsigned how = k >> 2;              /* new values, the same, a read */
        part = y1987 ? COCO3_GIME_1987 : COCO3_GIME_1986;
        if (how == 0u)      boot(0x00, pal8, sizeof pal8);
        else if (how == 1u) boot(0x00, same, sizeof same);
        else                boot(0x00, read, sizeof read);
        if (slow) bus_write(&m, 0xFFD8, 0);
        for (unsigned i = 0; i < 2; i++) (void)coco3_run_field(&m);
        l = find(8, 400, 600, &c);
        CHECK(l != NULL, "part %u, slow %u, access %u: none kept", y1987, slow, how);
        if (!l) continue;
        CHECK(c->slow == slow && ((c->at - (slow ? 4u : 0u) + COCO3_RESET_PHASE) & (slow ? 15u : 7u)) == 0u,
              "slow %u: an access at %u", slow, (unsigned)c->at);
        unsigned lit = 0, x = c->at - (y1987 ? 177u : 185u) - 19u;
        unsigned before = !slow ? 2u : y1987 ? 4u : 6u, len = (y1987 ? 6u : 8u) << slow;
        video_render(l, c, out);
        for (unsigned i = 0; i < COCO3_VIDEO_WIDTH; i++) lit += out[i] != 0u;
        CHECK(lit == len, "part %u, slow %u, access %u: a mark of %u, not %u", y1987, slow, how, lit, len);
        for (unsigned i = 0; i < len; i++)
            CHECK(out[x - before + i] == (i < before ? l->palette[8] : c->v),
                  "part %u, slow %u, access %u: tick %u of the mark is %u", y1987, slow, how, i,
                  out[x - before + i]);
        CHECK(how ? c->v == l->palette[8] : c->v != l->palette[8], "access %u wrote %u over %u", how, c->v,
              l->palette[8]);
    }
    part = COCO3_GIME_1986;

    /* A border shows a write as its cycle ends; a 512-wide line's, whose
     * border is in the window. */
    video_line_t b;
    memset(&b, 0, sizeof b);
    b.kind = VIDEO_ACTIVE;
    b.vmode = 0x80;
    b.vres = 0x1A;   /* HRES 6 */
    b.border = 7;
    b.start = 247;
    b.nchg = 1;
    video_change_t bc = { .at = (uint16_t)(video_window_tick(&b) + 30u) & 0x7FFFu, .reg = VIDEO_R_BORDER, .v = 9 };
    video_render(&b, &bc, out);
    CHECK(out[21] == 7 && out[22] == 9 && out[63] == 9 && out[64] == 0 && out[576] == 9,
          "border %u %u %u %u %u", out[21], out[22], out[63], out[64], out[576]);

    /* Bytes of 4 ticks to bytes of 8 at byte n: n, the first half of
     * n + 2, then n + 3 on. Each byte here is its own number, twice. */
    video_line_t w;
    memset(&w, 0, sizeof w);
    w.kind = VIDEO_ACTIVE;
    w.vmode = 0x80;
    w.vres = 0x1E;
    w.nbytes = COCO3_VIDEO_LINE_BYTES;
    for (unsigned i = 0; i < 16; i++) w.palette[i] = (uint8_t)i;
    for (unsigned i = 0; i < w.nbytes; i++) w.data[i] = (uint8_t)((i & 15u) * 0x11u);
    w.start = 185;
    w.nchg = 1;
    video_change_t wc = { .at = 185u + 21u + 320u, .reg = VIDEO_R_VRES, .v = 0x16 };   /* byte 80 */
    video_render(&w, &wc, out);
    CHECK(out[319] == 15 && out[320] == 0 && out[327] == 0 && out[328] == 2 && out[331] == 2 &&
          out[332] == 3 && out[339] == 3 && out[340] == 4,
          "width: %u %u %u %u %u %u %u %u", out[319], out[320], out[327], out[328], out[331],
          out[332], out[339], out[340]);

    /* HOFF written on each line at a tick that drifts: taken by the line
     * where the write is before the active area's start, 185 here. */
    static const uint8_t hoff[] = {
        0x86, 0x04, 0xB7, 0xFF, 0x9F,       /* LDA #4   STA $FF9F */
        0x20, 0xFE,
    };
    for (unsigned at = 170; at < 200; at += 5) {
        boot(0x00, hoff, sizeof hoff);
        bus_write(&m, 0xFF9F, 0x00);
        (void)coco3_run_field(&m);
        /* To a line of the picture, then to the write's cycle. */
        uint32_t line = 0;
        while (!m.v_active || line < 60u) { (void)coco3_run(&m, COCO3_LINE_TICKS); line++; }
        uint64_t now;
        do {
            (void)coco3_run(&m, 1);
            now = (coco3_ticks(&m) - m.line0) % COCO3_LINE_TICKS;
        } while (now + 6u * 8u < at || now + 6u * 8u >= at + 24u);
        m.cpu.pc = 0x2000;                  /* its STA's write 6 cycles on */
        (void)coco3_run(&m, 7u * 8u);
        unsigned wt = (unsigned)now + 6u * 8u;
        CHECK((m.vid_xoff == 8u) == (wt < 185u), "HOFF at %u: offset %u", wt, m.vid_xoff);
    }

    /* VOFF written in the top border is this field's. */
    boot(0x00, hoff, sizeof hoff);
    bus_write(&m, 0xFF9F, 0x00);
    memset(ram + 0x68000, 0x33, 0x8000);
    (void)coco3_run_field(&m);
    while (m.v_sync || m.v_active) (void)coco3_run(&m, COCO3_LINE_TICKS);
    bus_write(&m, 0xFF9D, 0xD0);
    while (!m.v_active) (void)coco3_run(&m, COCO3_LINE_TICKS);
    CHECK((m.vid_b & 0x78000u) == 0x68000u, "the picture from $%05X", m.vid_b);
    /* On the 1987 part it is the next field's: that takes it as FS rises,
     * and a write before then is this field's (design.md §7). */
    part = COCO3_GIME_1987;
    for (unsigned k = 0; k < 2u; k++) {
        boot(0x00, hoff, sizeof hoff);
        bus_write(&m, 0xFF9F, 0x00);
        (void)coco3_run_field(&m);
        (void)coco3_run_field(&m);              /* FS has just fallen */
        coco3_run(&m, (k ? 6u : 1u) * COCO3_LINE_TICKS);
        CHECK(m.v_sync == !k, "FS, %u lines after its fall", k ? 6u : 1u);
        uint32_t was = m.vid_b;
        bus_write(&m, 0xFF9D, 0xD0);
        coco3_run(&m, 60u * COCO3_LINE_TICKS);
        CHECK(m.v_active && ((m.vid_b & 0x78000u) == 0x68000u) == !k, "1987, %u: the picture from $%05X, before $%05X",
              k, m.vid_b, was);
        (void)coco3_run_field(&m);
        coco3_run(&m, 60u * COCO3_LINE_TICKS);
        CHECK((m.vid_b & 0x78000u) == 0x68000u, "1987, %u: the next from $%05X", k, m.vid_b);
    }
    part = COCO3_GIME_1986;

    /* The slow clock keeps RESET's phase: from any fast cycle, a slow one
     * ends 16n ticks from it; and some of these had to wait. */
    static const uint8_t nops[] = { 0x12, 0x12, 0x21, 0xFE, 0x12, 0x21, 0xFE, 0xB7, 0xFF, 0xD8,
                                    0x12, 0xB7, 0xFF, 0xD9, 0x21, 0xFE, 0x20, 0xEE };
    boot(0x00, nops, sizeof nops);
    unsigned slow = 0, odd = 0;
    for (unsigned i = 0; i < 2000; i++) {
        uint32_t was = m.tpc;
        (void)coco3_run(&m, 1);
        uint64_t t = coco3_ticks(&m) - m.line0 + COCO3_RESET_PHASE + 16u * COCO3_FIELD_TICKS;
        if (m.tpc == 16u) {
            slow++;
            CHECK((t & 15u) == 0u, "a slow cycle ends %u ticks out", (unsigned)(t & 15u));
        } else if (was == 8u) {
            odd += (t & 15u) != 0u;
        }
    }
    CHECK(slow > 50u && odd > 50u, "%u slow, %u fast out of its phase", slow, odd);
    if (test_hoff_bytes()) return 1;
    if (test_due()) return 1;
    TEST_DONE();
}
