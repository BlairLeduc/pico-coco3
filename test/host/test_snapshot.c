/* test_snapshot.c — our own save states, on our own ROM (design.md §6
 * M12; CoCo §12.5; EL §8.5).
 *
 * A stand-in ROM of some sixty instructions, so that CI runs it on every
 * push without the owner's: the MMU on, both tasks, task one's second
 * bank $C1 (block $01 under 2 MB, through the memory extension); the
 * GIME's timer and VBORD on IRQ, counted, and HBORD on FIRQ, every line;
 * the DAC stepped through the sound bus every pass of a loop; the double
 * speed bit and the task changed every 64th pass, and the RS-DOS
 * controller's latch and data register written; and a CWAI every 256th,
 * so that states are taken inside a wait. On the HD6309 a TFM of 256
 * bytes comes before the CWAI, which the line's FIRQ breaks into, so
 * that states are taken inside it too. test_snapshot_rom does the same
 * over the real ROMs.
 *
 * The property that matters is executed, not compared: a machine saved
 * part-way through, restored into a machine that has been doing
 * something else and run on for 150 fields, must arrive exactly where
 * the original arrives (snap_util.h's comparison), straight after the
 * load as well, sample for sample and line for line of its picture. A
 * state one instruction out must not. Then the refusals — damaged,
 * short, foreign or newer files, fields no running machine keeps,
 * another ROM, RAM, CPU or cartridge, a disk command in hand — each
 * leave the machine that refused it untouched. Version 2 (M13) adds the
 * port: a Multi-Pak machine with $FF7F moved and a SmartWatch set meets
 * after a load, another port is another machine, its fields no machine
 * keeps are refused, and M12's version 1 files still load.
 *
 * The port's checks bite, each planted alone (2026-12-06): CTS not
 * restored; a SmartWatch's set not saved; the switch not compared; two
 * controllers allowed; version 1's check of its one slot gone (bit only
 * once a ROM pak and a SmartWatch were tried, every version 2 field of
 * theirs zero); version 1's slot path dropped from its media; EI0 not
 * put back on restore; the slots' hashes not compared.
 */

#include <stdlib.h>
#include <string.h>

#include "bus.h"
#include "coco3.h"
#include "snap_util.h"
#include "test_util.h"
#include "rsdos.h"
#include "smartwatch.h"
#include "wd1793.h"

static uint8_t rom[COCO3_ROM_SIZE];
static uint8_t disk_rom[0x2000];
static uint8_t ram_g[COCO3_RAM_MAX], ram_h[COCO3_RAM_MAX], ram_keep[COCO3_RAM_MAX];
static coco3_t g, h, keep;
static mem_t snap;
static video_frame_t frame_g, frame_h;

#define IRQS   0x10u   /* the IRQs, 16 bits, at $0010 */
#define FIRQS  0x12u   /* the FIRQs, 8 bits           */
#define PASS   0x22u   /* the loop's passes, 16 bits  */

static void put(uint16_t a, const uint8_t *code, size_t n) {
    memcpy(&rom[a & 0x7FFFu], code, n);
}

/* With `tfm`, for the HD6309, a TFM comes before the CWAI. */
static void build_rom(bool tfm) {
    static const uint8_t start[] = {
        0x10, 0xCE, 0x20, 0x00,     /* $8000 LDS  #$2000                    */
        0x1A, 0x50,                 /* $8004 ORCC #$50                      */
        0x8E, 0xFF, 0xA0,           /* $8006 LDX  #$FFA0                    */
        0x86, 0x38,                 /* $8009 LDA  #$38                      */
        0xA7, 0x80,                 /* $800B STA  ,X+   task 0: $38-$3F      */
        0x4C,                       /* $800D INCA                           */
        0x81, 0x40,                 /* $800E CMPA #$40                      */
        0x26, 0xF9,                 /* $8010 BNE  $800B                     */
        0x86, 0x38,                 /* $8012 LDA  #$38                      */
        0xA7, 0x80,                 /* $8014 STA  ,X+   task 1: $38, then   */
        0x86, 0xC1,                 /* $8016 LDA  #$C1                      */
        0xA7, 0x80,                 /* $8018 STA  ,X+   $C1 at $2000        */
        0x86, 0x3A,                 /* $801A LDA  #$3A                      */
        0xA7, 0x80,                 /* $801C STA  ,X+   and $3A-$3F         */
        0x4C,                       /* $801E INCA                           */
        0x81, 0x40,                 /* $801F CMPA #$40                      */
        0x26, 0xF9,                 /* $8021 BNE  $801C                     */
        0x86, 0x7E,                 /* $8023 LDA  #$7E  MMU IEN FEN MC3 MC2, 32K ROM */
        0xB7, 0xFF, 0x90,           /* $8025 STA  $FF90                     */
        0x86, 0x01,                 /* $8028 LDA  #$01                      */
        0xB7, 0xFF, 0x9B,           /* $802A STA  $FF9B  the picture's 512 KB */
        0x86, 0x01,                 /* $802D LDA  #$01                      */
        0xB7, 0xFF, 0x94,           /* $802F STA  $FF94  the timer: 256     */
        0x7F, 0xFF, 0x95,           /* $8032 CLR  $FF95                     */
        0x86, 0x28,                 /* $8035 LDA  #$28                      */
        0xB7, 0xFF, 0x92,           /* $8037 STA  $FF92  IRQ: TMR, VBORD     */
        0x86, 0x10,                 /* $803A LDA  #$10                      */
        0xB7, 0xFF, 0x93,           /* $803C STA  $FF93  FIRQ: HBORD         */
        0x86, 0x30,                 /* $803F LDA  #$30                      */
        0xB7, 0xFF, 0x21,           /* $8041 STA  $FF21  PIA1 CRA: the DDR   */
        0x86, 0xFC,                 /* $8044 LDA  #$FC                      */
        0xB7, 0xFF, 0x20,           /* $8046 STA  $FF20  PA2-PA7 out         */
        0x86, 0x34,                 /* $8049 LDA  #$34                      */
        0xB7, 0xFF, 0x21,           /* $804B STA  $FF21  the data            */
        0x86, 0x3C,                 /* $804E LDA  #$3C                      */
        0xB7, 0xFF, 0x23,           /* $8050 STA  $FF23  CB2 high: sound on  */
        0x86, 0x34,                 /* $8053 LDA  #$34                      */
        0xB7, 0xFF, 0x01,           /* $8055 STA  $FF01  CA2 low             */
        0x86, 0x34,                 /* $8058 LDA  #$34                      */
        0xB7, 0xFF, 0x03,           /* $805A STA  $FF03  CB2 low: the DAC    */
        0x1C, 0xAF,                 /* $805D ANDCC #$AF                     */
        /* the loop */
        0x96, 0x20,                 /* $805F LDA  <$20                      */
        0x8B, 0x04,                 /* $8061 ADDA #4                        */
        0x97, 0x20,                 /* $8063 STA  <$20                      */
        0xB7, 0xFF, 0x20,           /* $8065 STA  $FF20  the DAC             */
        0x9E, 0x22,                 /* $8068 LDX  <$22                      */
        0x30, 0x01,                 /* $806A LEAX 1,X                       */
        0x9F, 0x22,                 /* $806C STX  <$22                      */
        0x1F, 0x10,                 /* $806E TFR  X,D                       */
        0xC5, 0x3F,                 /* $8070 BITB #$3F                      */
        0x26, 0xEB,                 /* $8072 BNE  $805F                     */
        0x96, 0x24,                 /* $8074 LDA  <$24                      */
        0x88, 0x01,                 /* $8076 EORA #1                        */
        0x97, 0x24,                 /* $8078 STA  <$24                      */
        0xB7, 0xFF, 0x91,           /* $807A STA  $FF91  the task            */
        0xBF, 0x20, 0x00,           /* $807D STX  $2000  $39 or $C1          */
        0xC5, 0x40,                 /* $8080 BITB #$40                      */
        0x27, 0x05,                 /* $8082 BEQ  $8089                     */
        0xB7, 0xFF, 0xD9,           /* $8084 STA  $FFD9  fast                */
        0x20, 0x03,                 /* $8087 BRA  $808C                     */
        0xB7, 0xFF, 0xD8,           /* $8089 STA  $FFD8  slow                */
        0xB7, 0xFF, 0x40,           /* $808C STA  $FF40  the disk's latch:
                                     *       drive 0 or 1, motor off, no HALT */
        0xF7, 0xFF, 0x4B,           /* $808F STB  $FF4B  its data register   */
        0x5D,                       /* $8092 TSTB                           */
        0x26, 0xCA,                 /* $8093 BNE  $805F                     */
        0x3C, 0xAF,                 /* $8095 CWAI #$AF                      */
        0x20, 0xC6,                 /* $8097 BRA  $805F                     */
    };
    static const uint8_t tfm_part[] = {
        0x34, 0x10,                 /* $80A0 PSHS X                         */
        0x8E, 0x80, 0x00,           /* $80A2 LDX  #$8000                    */
        0x10, 0x8E, 0x21, 0x00,     /* $80A5 LDY  #$2100                    */
        0x10, 0x86, 0x01, 0x00,     /* $80A9 LDW  #$0100                    */
        0x11, 0x38, 0x12,           /* $80AD TFM  X+,Y+                     */
        0x35, 0x10,                 /* $80B0 PULS X                         */
        0x3C, 0xAF,                 /* $80B2 CWAI #$AF                      */
        0x7E, 0x80, 0x5F,           /* $80B4 JMP  $805F                     */
    };
    static const uint8_t irq[] = {
        0xB6, 0xFF, 0x92,           /* $80C0 LDA  $FF92  the requests        */
        0xDC, 0x10,                 /*       LDD  <$10                      */
        0xC3, 0x00, 0x01,           /*       ADDD #1                        */
        0xDD, 0x10,                 /*       STD  <$10                      */
        0x3B,                       /*       RTI                            */
    };
    static const uint8_t firq[] = {
        0x34, 0x02,                 /* $80D0 PSHS A                         */
        0xB6, 0xFF, 0x93,           /*       LDA  $FF93                     */
        0x0C, 0x12,                 /*       INC  <$12                      */
        0x35, 0x02,                 /*       PULS A                         */
        0x3B,                       /*       RTI                            */
    };
    memset(rom, 0x12, sizeof rom);  /* NOPs */
    put(0x8000, start, sizeof start);
    put(0x80A0, tfm_part, sizeof tfm_part);
    put(0x80C0, irq, sizeof irq);
    put(0x80D0, firq, sizeof firq);
    rom[0x00E0] = 0x3B;             /* $80E0 RTI, for the other vectors      */
    if (tfm) {
        static const uint8_t jmp[] = { 0x7E, 0x80, 0xA0 };   /* $8095 JMP $80A0 */
        put(0x8095, jmp, sizeof jmp);
    }
    for (unsigned v = 0x7FF0; v < 0x8000; v += 2) { rom[v] = 0x80; rom[v + 1] = 0xE0; }
    rom[0x7FF6] = 0x80; rom[0x7FF7] = 0xD0;   /* FIRQ  */
    rom[0x7FF8] = 0x80; rom[0x7FF9] = 0xC0;   /* IRQ   */
    rom[0x7FFE] = 0x80; rom[0x7FFF] = 0x00;   /* RESET */

    /* A cartridge's 8 KB, which nothing runs: only its hash matters. */
    for (unsigned i = 0; i < sizeof disk_rom; i++) disk_rom[i] = (uint8_t)(i * 7u + 3u);
}

static void machine(coco3_t *m, uint8_t *ram, unsigned ram_k, coco3_cpu_t cpu, cart_kind_t cart,
                    video_frame_t *f) {
    coco3_config_t cfg;
    coco3_config_default(&cfg);
    cfg.ram_k = ram_k;
    cfg.cpu = cpu;
    cfg.cart = cart;
    coco3_init(m, &cfg, ram);
    coco3_load_rom(m, rom, sizeof rom);
    if (cart == CART_RSDOS) coco3_load_cart(m, disk_rom, sizeof disk_rom);
    coco3_power_on(m);
    m->pcm.dc_block = false;
    coco3_set_frame(m, f);
}

static unsigned word(const coco3_t *m, uint16_t a) {
    int32_t i = coco3_ram_index(m, a), j = coco3_ram_index(m, (uint16_t)(a + 1u));
    return (unsigned)(m->ram[i] << 8 | m->ram[j]);
}

static int16_t sound_a[SNAP_SOUND_MAX], sound_b[SNAP_SOUND_MAX];

/* n fields, the sound drained after each onto out at *got, if out. */
static void fields_sound(coco3_t *m, int n, int16_t *out, size_t *got) {
    size_t none = 0;
    for (int i = 0; i < n; i++) {
        coco3_run_field(m);
        snap_sound_take(m, out, out ? got : &none);
    }
}

static bool same_frame(const video_frame_t *a, const video_frame_t *b) {
    if (a->lines != b->lines || a->field != b->field) return false;
    for (unsigned i = 0; i < a->lines; i++) {
        const video_line_t *p = &a->line[i], *q = &b->line[i];
        if (p->kind != q->kind || p->nbytes != q->nbytes || p->border != q->border ||
            memcmp(p->data, q->data, p->nbytes) != 0 || memcmp(p->palette, q->palette, sizeof p->palette))
            return false;
    }
    return true;
}

typedef struct {
    const char *name;
    unsigned    ram_k;
    coco3_cpu_t cpu;
    cart_kind_t cart;
} config_t;

static const config_t configs[] = {
    { "512 KB, MC6809E",              512u,  COCO3_CPU_6809, CART_NONE },
    { "2 MB, MC6809E, RS-DOS",        2048u, COCO3_CPU_6809, CART_RSDOS },
    { "128 KB, HD6309",               128u,  COCO3_CPU_6309, CART_NONE },
    { "2 MB, HD6309, RS-DOS",         2048u, COCO3_CPU_6309, CART_RSDOS },
    { "1 MB, HD6309",                 1024u, COCO3_CPU_6309, CART_NONE },
};

/* g saved where it stands, loaded into h after h has run on its own for
 * a while, the two the same at once and 150 fields on, sound and picture
 * too. Returns whether they met. */
static bool round_trip(const config_t *c, const char *where, int h_fields, bool quiet) {
    snap_media_t md;
    memset(&md, 0, sizeof md);
    snprintf(md.disk[1], sizeof md.disk[1], "OS9BOOT.DSK");
    if (mem_save(&snap, &g, &md) != SNAP_OK) {
        fprintf(stderr, "    %s %s: not saved\n", c->name, where);
        return false;
    }
    machine(&h, ram_h, c->ram_k, c->cpu, c->cart, &frame_h);
    memset(ram_h, 0x5A, (size_t)c->ram_k * 1024u);   /* every block other than g's */
    fields_sound(&h, h_fields, NULL, NULL);
    snap_info_t info;
    snap_media_t back;
    snap_status_t st = mem_check(&snap, &h, &info, &back);
    if (st != SNAP_OK) {
        fprintf(stderr, "    %s %s: check %s\n", c->name, where, snapshot_status_str(st));
        return false;
    }
    if (strcmp(back.disk[1], "OS9BOOT.DSK") != 0 || back.disk[0][0] || back.cart[0][0]) {
        fprintf(stderr, "    %s %s: the media\n", c->name, where);
        return false;
    }
    st = mem_load(&snap, &h);
    if (st != SNAP_OK) {
        fprintf(stderr, "    %s %s: load %s\n", c->name, where, snapshot_status_str(st));
        return false;
    }
    char what[96];
    snprintf(what, sizeof what, "%s %s, straight after", c->name, where);
    if (!snap_same(&g, &h, what)) return false;
    snap_sound_start(&g);
    size_t na = 0, nb = 0;
    fields_sound(&g, 150, sound_a, &na);
    fields_sound(&h, 150, sound_b, &nb);
    snprintf(what, sizeof what, "%s %s, 150 fields on", c->name, where);
    if (quiet) {
        coco3_t *a = &g, *b = &h;
        return coco3_ticks(a) == coco3_ticks(b) && a->cpu.cycles == b->cpu.cycles &&
               a->cpu.pc == b->cpu.pc && memcmp(a->ram, b->ram, (size_t)c->ram_k * 1024u) == 0;
    }
    if (!snap_same(&g, &h, what)) return false;
    if (!snap_same_sound(sound_a, na, sound_b, nb, what)) return false;
    if (!same_frame(&frame_g, &frame_h)) {
        fprintf(stderr, "    %s: the picture\n", what);
        return false;
    }
    return true;
}

static int test_round_trips(void) {
    for (size_t i = 0; i < sizeof configs / sizeof configs[0]; i++) {
        const config_t *c = &configs[i];
        build_rom(c->cpu == COCO3_CPU_6309);
        machine(&g, ram_g, c->ram_k, c->cpu, c->cart, &frame_g);
        fields_sound(&g, 30, NULL, NULL);
        CHECK(word(&g, IRQS) > 10u, "-");   /* the timer and VBORD came */
        CHECK(g.ram[coco3_ram_index(&g, FIRQS)] != 0, "-");
        CHECK(round_trip(c, "at a field's end", 7, false), "-");

        /* Part-way through fields, at boundaries a run stops at: inside
         * the CWAI, inside a TFM, between an interrupt's entry and its
         * handler, at both speeds. Each a different number of ticks in. */
        static const uint32_t into[] = { 1u, 3001u, 77777u, 123457u, 200003u };
        unsigned waits = 0, tfms = 0, fast = 0;
        for (size_t k = 0; k < sizeof into / sizeof into[0]; k++) {
            fields_sound(&g, 3 + (int)k, NULL, NULL);
            coco3_run(&g, into[k]);
            waits += g.cpu.wait == MC6809_CWAI;
            tfms += g.cpu.wait == HD6309_TFM;
            fast += g.tpc == 8u;
            char where[48];
            snprintf(where, sizeof where, "%u ticks into a field", (unsigned)into[k]);
            CHECK(round_trip(c, where, 11 + (int)k, false), "-");
        }
        /* And step by step until a CWAI, and on the HD6309 a TFM, is in
         * hand at the save. */
        for (int n = 0; n < 2000000 && g.cpu.wait != MC6809_CWAI; n++) coco3_run(&g, 1u);
        CHECK(g.cpu.wait == MC6809_CWAI, "-");
        CHECK(round_trip(c, "inside the CWAI", 5, false), "-");
        if (c->cpu == COCO3_CPU_6309) {
            for (int n = 0; n < 4000000 && g.cpu.wait != HD6309_TFM; n++) coco3_run(&g, 1u);
            CHECK(g.cpu.wait == HD6309_TFM, "-");
            CHECK(round_trip(c, "inside the TFM", 5, false), "-");
        }
        for (int n = 0; n < 2000000 && g.tpc != 8u; n++) coco3_run(&g, 50u);
        CHECK(g.tpc == 8u, "-");
        CHECK(round_trip(c, "at the fast rate", 3, false), "-");
        (void)waits; (void)tfms; (void)fast;
    }
    return 0;
}

/* The control: a state one cycle out, its clock a cycle on with nothing
 * run, does not meet the original 11 fields on, the longest the round
 * trips run, on their ROM: so a restore that was a cycle wrong would fail them. (A
 * state an instruction ahead is no control: the original runs that
 * instruction at the same tick when it next runs. This
 * ROM does pull a machine a cycle out back into step, as pico-coco's did,
 * but only some 40 fields on: HBORD's FIRQ, every line, is taken where
 * the line has it.) */
static int test_control(void) {
    const config_t *c = &configs[0];
    build_rom(false);
    machine(&g, ram_g, c->ram_k, c->cpu, c->cart, &frame_g);
    fields_sound(&g, 20, NULL, NULL);
    coco3_run(&g, 5000u);
    CHECK(mem_save(&snap, &g, NULL) == SNAP_OK, "-");
    machine(&h, ram_h, c->ram_k, c->cpu, c->cart, &frame_h);
    CHECK(mem_load(&snap, &h) == SNAP_OK, "-");
    CHECK(snap_same(&h, &g, "control, straight after"), "-");
    h.cpu.cycles++;
    fields_sound(&g, 11, NULL, NULL);
    fields_sound(&h, 11, NULL, NULL);
    fprintf(stderr, "    (the control's difference, as it should be:)\n");
    CHECK(!snap_same(&g, &h, "control, a cycle out, 11 fields on"), "-");
    return 0;
}

/* Where version 5's media begin, as version 4's: after the state and the SSC's, the
 * pak's and the Symphony 12's sections (snapshot.h). */
#define MEDIA_AT (SNAP_HEADER_LEN + SNAP_STATE_LEN + SNAP_SSC_LEN + SNAP_RS232_LEN + SNAP_SYM12_LEN)

/* A refusal the first pass makes alone, leaving h as it was: damage in
 * the RAM, which the second pass reads straight into the machine and
 * relies on the first to have found (snapshot.h). */
static int check_only(snap_status_t want, const char *what) {
    keep.ram = ram_keep;
    coco3_copy(&keep, &h);
    snap_status_t a = mem_check(&snap, &h, NULL, NULL);
    if (a != want) fprintf(stderr, "    %s: check %s\n", what, snapshot_status_str(a));
    CHECK(a == want, "-");
    CHECK(snap_same(&keep, &h, what), "-");
    return 0;
}

/* Each refusal leaves h exactly as it was, from either pass. */
static int check_refused(snap_status_t want, const char *what) {
    keep.ram = ram_keep;   /* coco3_copy keeps dst's RAM */
    coco3_copy(&keep, &h);
    snap_status_t a = mem_check(&snap, &h, NULL, NULL);
    snap_status_t b = mem_load(&snap, &h);
    if (a != want || b != want)
        fprintf(stderr, "    %s: check %s, load %s, wanted %s\n", what, snapshot_status_str(a),
                snapshot_status_str(b), snapshot_status_str(want));
    CHECK(a == want, "-");
    CHECK(b == want, "-");
    CHECK(snap_same(&keep, &h, what), "-");
    return 0;
}

/* g, poisoned by `poison` for the save and put back after: a file with a
 * good CRC that no running machine writes. */
#define REFUSE_POISON(stmt, undo, what)                      \
    do {                                                     \
        stmt;                                                \
        CHECK(mem_save(&snap, &g, NULL) == SNAP_OK, "-");         \
        undo;                                                \
        if (check_refused(SNAP_NOT_SNAPSHOT, what)) return 1;              \
    } while (0)

static int test_refusals(void) {
    build_rom(false);
    machine(&g, ram_g, 512u, COCO3_CPU_6809, CART_RSDOS, &frame_g);
    machine(&h, ram_h, 512u, COCO3_CPU_6809, CART_RSDOS, &frame_h);
    fields_sound(&g, 20, NULL, NULL);
    fields_sound(&h, 9, NULL, NULL);

    /* The good file, as a control. */
    CHECK(mem_save(&snap, &g, NULL) == SNAP_OK, "-");
    size_t good_len = snap.len;
    static uint8_t good[SNAP_FILE_MAX];
    memcpy(good, snap.buf, good_len);
#define RESET_FILE() do { memcpy(snap.buf, good, good_len); snap.len = good_len; snap.fail_at = 0; } while (0)
    CHECK(mem_check(&snap, &h, NULL, NULL) == SNAP_OK, "-");

    /* Damage, of each kind. */
    snap.buf[snap.len - 100u] ^= 0x10u;                           /* a RAM bit */
    if (check_only(SNAP_CORRUPT, "a RAM bit")) return 1;
    RESET_FILE();
    snap.len -= 1u;
    if (check_only(SNAP_IO, "a short file")) return 1;
    RESET_FILE();
    snap.buf[0] = 'X';
    if (check_refused(SNAP_NOT_SNAPSHOT, "a foreign magic")) return 1;
    RESET_FILE();
    snap.buf[8] = SNAP_VERSION + 1u;
    if (check_refused(SNAP_NEWER, "a newer version")) return 1;
    RESET_FILE();
    snap.buf[8] = 0u;
    if (check_refused(SNAP_NOT_SNAPSHOT, "version 0")) return 1;
    RESET_FILE();
    snap.buf[12] = (uint8_t)(snap.buf[12] + 1u);                  /* a length off by one */
    if (check_refused(SNAP_NOT_SNAPSHOT, "a wrong length")) return 1;
    RESET_FILE();

    /* The map: a block past the RAM, and one more block than the length
     * says, each with a good CRC. */
    size_t map_at = MEDIA_AT + SNAP_MEDIA_LEN;
    snap.buf[map_at + 0x48u / 8u] |= 1u << (0x48u & 7u);           /* block $48 of 64 */
    mem_recrc(&snap);
    if (check_refused(SNAP_NOT_SNAPSHOT, "a block past the RAM")) return 1;
    RESET_FILE();
    for (unsigned b = 0; b < 64u; b++) {
        if (!(snap.buf[map_at + b / 8u] & (1u << (b & 7u)))) {
            snap.buf[map_at + b / 8u] |= (uint8_t)(1u << (b & 7u));
            break;
        }
    }
    mem_recrc(&snap);
    if (check_refused(SNAP_NOT_SNAPSHOT, "the map and the length apart")) return 1;
    RESET_FILE();

    /* The section's reserved bytes, a bool that is 2, and a path with no
     * end, each with a good CRC. */
    snap.buf[SNAP_HEADER_LEN + SNAP_STATE_LEN - 1u] = 1u;
    mem_recrc(&snap);
    if (check_refused(SNAP_NOT_SNAPSHOT, "a reserved byte")) return 1;
    RESET_FILE();
    CHECK(snapshot_state_used() <= SNAP_STATE_LEN, "-");
    {
        /* rom_present, the fifth byte, is a bool. */
        snap.buf[SNAP_HEADER_LEN + 4u] = 2u;
        mem_recrc(&snap);
        if (check_refused(SNAP_NOT_SNAPSHOT, "a bool of 2")) return 1;
        RESET_FILE();
    }
    memset(snap.buf + MEDIA_AT, 'A', COCO3_PATH_MAX);
    mem_recrc(&snap);
    if (check_refused(SNAP_NOT_SNAPSHOT, "a path with no end")) return 1;
    RESET_FILE();

    /* Fields no running machine keeps, each alone, with a good CRC. */
    uint32_t tpc = g.tpc;
    REFUSE_POISON(g.tpc = 12u, g.tpc = tpc, "a tick rate of 12");
    /* The other speed's rate, with the clock's base at now, as a speed
     * change leaves it, so that only the rate is wrong. */
    uint64_t t0 = g.tick0, c0 = g.cyc0;
    REFUSE_POISON((g.tick0 = coco3_ticks(&g), g.cyc0 = g.cpu.cycles, g.tpc = tpc == 8u ? 16u : 8u),
                  (g.tick0 = t0, g.cyc0 = c0, g.tpc = tpc), "the other speed's tick rate");
    uint64_t cyc0 = g.cyc0;
    REFUSE_POISON(g.cyc0 = g.cpu.cycles + 1u, g.cyc0 = cyc0, "cyc0 past the cycles");
    uint64_t fs = g.field_start;
    REFUSE_POISON(g.field_start = coco3_ticks(&g) + 1u, g.field_start = fs, "a field starting later");
    REFUSE_POISON(g.field_start = coco3_ticks(&g) - 2u * COCO3_FIELD_TICKS, g.field_start = fs,
                  "a field two fields ago");
    uint64_t l0 = g.line0;
    REFUSE_POISON(g.line0 = coco3_ticks(&g) - 2u * COCO3_FIELD_TICKS, g.line0 = l0, "lines from long ago");
    uint32_t vn = g.v_next;
    REFUSE_POISON(g.v_next = 100000u, g.v_next = vn, "a line count far ahead");
    uint32_t fl = g.field_lines;
    REFUSE_POISON(g.field_lines = 600u, g.field_lines = fl, "a field of 600 lines");
    uint64_t hs = g.hs_seen;
    REFUSE_POISON(g.hs_seen = coco3_ticks(&g) + 100000u, g.hs_seen = hs, "HS seen far ahead");
    uint64_t gs = g.gime_seen;
    REFUSE_POISON(g.gime_seen = coco3_ticks(&g) - 3u * COCO3_FIELD_TICKS, g.gime_seen = gs,
                  "the GIME seen long ago");
    uint64_t td = g.tmr_due;
    REFUSE_POISON(g.tmr_due = coco3_ticks(&g) + 10000000u, g.tmr_due = td, "the timer far ahead");
    uint64_t ta = g.tmr_at;
    REFUSE_POISON((g.tmr_at = 1u, g.tmr_due = coco3_ticks(&g) + 4000u * COCO3_LINE_TICKS),
                  (g.tmr_at = ta, g.tmr_due = td), "the timer's count from long ago");
    uint16_t tc = g.tmr_count;
    REFUSE_POISON(g.tmr_count = 0x1001u, g.tmr_count = tc, "a count of 13 bits");
    uint32_t vs = g.vid_start;
    REFUSE_POISON(g.vid_start = COCO3_RAM_GIME, g.vid_start = vs, "a screen past 512 KB");
    REFUSE_POISON(g.irq_due[2] = coco3_ticks(&g) + 100000u, g.irq_due[2] = 0, "a rise due far ahead");
    REFUSE_POISON(g.il1_due = coco3_ticks(&g) + 100000u, g.il1_due = 0, "EI1 due far ahead");
    uint8_t vr = g.vid_row;
    REFUSE_POISON(g.vid_row = 16u, g.vid_row = vr, "a row counter of 16");
    uint16_t lv = g.lat_vb;
    REFUSE_POISON(g.lat_vb = COCO3_LINE_TICKS, g.lat_vb = lv, "a point past the line");
    uint32_t sl = g.sound_level;
    REFUSE_POISON(g.sound_level = COCO3_SOUND_LEVEL_MAX + 1u, g.sound_level = sl, "a level past full scale");
    uint8_t w = g.cpu.wait;
    REFUSE_POISON(g.cpu.wait = HD6309_TFM, g.cpu.wait = w, "a TFM on the MC6809E");
    REFUSE_POISON(g.cpu.wait = 9u, g.cpu.wait = w, "a wait of 9");
    REFUSE_POISON(g.cpu.md = HD6309_MD_NM, g.cpu.md = 0, "native mode on the MC6809E");
    REFUSE_POISON(g.cpu.tfm_src = 5u, g.cpu.tfm_src = 0, "a TFM register of 5");
    REFUSE_POISON(g.cpu.latch = 0x08u, g.cpu.latch = 0, "an unknown line latched");
    uint8_t mm = g.gime.mmu[3];
    REFUSE_POISON(g.gime.mmu[3] = 0x41u, g.gime.mmu[3] = mm, "a bank register of $41");
    REFUSE_POISON(g.ext.bank[2] = 0x40u, g.ext.bank[2] = 0, "the extension's bits in 512 KB");
    REFUSE_POISON(g.ext.task = 3u, g.ext.task = 0, "a task of 3");
    uint8_t ds = g.port.dk.fdc.status;
    uint8_t dd = g.port.dk.fdc.drive;
    REFUSE_POISON(g.port.dk.fdc.drive = 4u, g.port.dk.fdc.drive = dd, "drive 4");
    REFUSE_POISON(g.port.dk.fdc.drv[1].cyl = COCO3_DISK_TRACKS_MAX, g.port.dk.fdc.drv[1].cyl = 0,
                  "a head past the last track");
    uint64_t hu = g.port.dk.fdc.head_until;
    REFUSE_POISON(g.port.dk.fdc.head_until = coco3_ticks(&g) + 100u * WD_REV_TICKS,
                  g.port.dk.fdc.head_until = hu, "the head unloading far ahead");

    /* A command in hand is not state: not saved. */
    g.port.dk.fdc.status = ds | WD_ST_BUSY;
    snap.len = 0;
    CHECK(snapshot_save(&g, NULL, mem_write, &snap) == SNAP_BUSY, "-");
    CHECK(snap.len == 0, "-");
    g.port.dk.fdc.status = ds;

    /* Another field's shape is another build's: its line's ticks, after
     * what a power-on chooses and the two hashes, 46 bytes in. */
    RESET_FILE();
    snap.buf[SNAP_HEADER_LEN + 46u] = 0x84u;   /* 900, not 912 */
    mem_recrc(&snap);
    if (check_refused(SNAP_OTHER_FIELD, "another field's shape")) return 1;
    RESET_FILE();

    /* A second pass cut in the RAM leaves a machine that must be powered
     * on again; one cut before it leaves h as it was. */
    snap.fail_at = SNAP_HEADER_LEN + 100u;
    if (check_refused(SNAP_IO, "cut in the state")) return 1;
    snap.fail_at = good_len - 10u;
    CHECK(mem_check(&snap, &h, NULL, NULL) == SNAP_IO, "-");
    CHECK(mem_load(&snap, &h) == SNAP_TORN, "-");
    RESET_FILE();
    /* A byte of the RAM read otherwise by the second pass than by the
     * first: the load runs the CRC again and does not put the state in. */
    CHECK(mem_check(&snap, &h, NULL, NULL) == SNAP_OK, "-");
    snap.buf[good_len - 10u] ^= 0x5Au;
    CHECK(mem_load(&snap, &h) == SNAP_TORN, "a byte changed between the passes");
    RESET_FILE();
    return 0;
}

/* The lines the controller drives, held at the save: NMI, from INTRQ with
 * the latch's double density, and HALT, from the latch's HALT enable with
 * no byte ready. The load works both out from the latch and the chip
 * (rsdos.c), and the CPU's lines with them. A state set by hand, compared
 * straight after only: nothing runs between. */
static int test_lines(void) {
    build_rom(false);
    for (int which = 0; which < 2; which++) {
        machine(&g, ram_g, 512u, COCO3_CPU_6809, CART_RSDOS, &frame_g);
        fields_sound(&g, 6, NULL, NULL);
        rsdos_t *d = &g.port.dk;
        if (which == 0) {
            d->latch |= DK_DDEN;
            d->fdc.intrq = true;   /* INTRQ rises: NMI, by rsdos.c's rule */
        } else {
            d->latch |= DK_HALT;
            d->halt_enable = true;
            d->fdc.drq = false;
        }
        rsdos_lines(&g, &g.port.slot[0]);
        CHECK(which == 0 ? g.port.slot[0].nmi && g.cpu.nmi_line : g.port.slot[0].halt && g.cpu.halt,
              "the line is held (%d)", which);
        CHECK(mem_save(&snap, &g, NULL) == SNAP_OK, "-");
        machine(&h, ram_h, 512u, COCO3_CPU_6809, CART_RSDOS, &frame_h);
        fields_sound(&h, 3, NULL, NULL);
        CHECK(mem_load(&snap, &h) == SNAP_OK, "-");
        CHECK(snap_same(&g, &h, which == 0 ? "a held NMI" : "a held HALT"), "-");
    }
    return 0;
}

/* A state for another RAM, CPU, cartridge or ROM names its machine, and
 * loads once the machine is powered on as it. */
static int test_other_machines(void) {
    build_rom(false);
    machine(&g, ram_g, 2048u, COCO3_CPU_6809, CART_RSDOS, &frame_g);
    fields_sound(&g, 25, NULL, NULL);
    coco3_run(&g, 12345u);
    CHECK(mem_save(&snap, &g, NULL) == SNAP_OK, "-");

    static const struct { unsigned ram_k; coco3_cpu_t cpu; cart_kind_t cart; snap_status_t want; } o[] = {
        { 512u,  COCO3_CPU_6809, CART_RSDOS, SNAP_OTHER_RAM },
        { 1024u, COCO3_CPU_6809, CART_RSDOS, SNAP_OTHER_RAM },
        { 2048u, COCO3_CPU_6309, CART_RSDOS, SNAP_OTHER_MACHINE },
        { 2048u, COCO3_CPU_6809, CART_NONE,  SNAP_OTHER_MACHINE },
    };
    for (size_t i = 0; i < sizeof o / sizeof o[0]; i++) {
        machine(&h, ram_h, o[i].ram_k, o[i].cpu, o[i].cart, &frame_h);
        fields_sound(&h, 4, NULL, NULL);
        snap_info_t info;
        CHECK(mem_check(&snap, &h, &info, NULL) == o[i].want, "-");
        CHECK(snapshot_other_machine(o[i].want), "-");
        if (check_refused(o[i].want, "another machine")) return 1;
        CHECK(info.ram_k == 2048u && info.cpu == COCO3_CPU_6809 && info.slot[0] == CART_RSDOS &&
              !info.mpi, "-");
        CHECK(info.rom_present && !info.rom_known && info.slot_rom[0] && !info.rsdos_known, "-");
        CHECK(info.blocks > 0u && info.blocks < 256u, "-");
    }
    /* Another ROM: one byte of it. */
    machine(&h, ram_h, 2048u, COCO3_CPU_6809, CART_RSDOS, &frame_h);
    h.rom[0x1234] ^= 1u;
    if (check_refused(SNAP_OTHER_ROM, "another ROM")) return 1;
    h.rom[0x1234] ^= 1u;
    /* Another cartridge image. */
    disk_rom[5] ^= 1u;
    machine(&h, ram_h, 2048u, COCO3_CPU_6809, CART_RSDOS, &frame_h);
    if (check_refused(SNAP_OTHER_MACHINE, "another cartridge")) return 1;
    disk_rom[5] ^= 1u;

    /* Powered on as the info says, reconfigured from the 512 KB machine
     * as the port does it: the state loads and meets. */
    machine(&h, ram_h, 512u, COCO3_CPU_6309, CART_RSDOS, &frame_h);
    fields_sound(&h, 3, NULL, NULL);
    coco3_reconfigure(&h, 2048u, COCO3_CPU_6809);
    coco3_power_on(&h);
    h.pcm.dc_block = false;
    CHECK(mem_check(&snap, &h, NULL, NULL) == SNAP_OK, "-");
    CHECK(mem_load(&snap, &h) == SNAP_OK, "-");
    CHECK(snap_same(&g, &h, "powered on as the state's machine"), "-");
    snap_sound_start(&g);
    size_t na = 0, nb = 0;
    fields_sound(&g, 150, sound_a, &na);
    fields_sound(&h, 150, sound_b, &nb);
    CHECK(snap_same(&g, &h, "powered on as it, 150 fields on"), "-");
    CHECK(snap_same_sound(sound_a, na, sound_b, nb, "powered on as it"), "-");
    return 0;
}

/* Zero blocks are left out: a 2 MB machine that has touched three of its
 * blocks writes a file of three and the stack's, and a block the file
 * leaves out is zero in the machine loaded into, whatever it held. */
static int test_blocks(void) {
    build_rom(false);
    machine(&g, ram_g, 2048u, COCO3_CPU_6809, CART_NONE, NULL);
    fields_sound(&g, 10, NULL, NULL);
    CHECK(mem_save(&snap, &g, NULL) == SNAP_OK, "-");
    snap_info_t info;
    machine(&h, ram_h, 2048u, COCO3_CPU_6809, CART_NONE, NULL);
    CHECK(mem_check(&snap, &h, &info, NULL) == SNAP_OK, "-");
    /* $38 (the direct page and the stack's top), $39 or $C1 at $2000. */
    unsigned want = 0;
    for (unsigned b = 0; b < 256u; b++) {
        bool any = false;
        for (unsigned i = 0; i < COCO3_BANK_SIZE && !any; i++) any = ram_g[b * COCO3_BANK_SIZE + i] != 0;
        want += any;
    }
    CHECK(info.blocks == want, "-");
    CHECK(want >= 2u && want <= 4u, "-");
    CHECK(snap.len == SNAP_HEADER_LEN + SNAP_FIXED_LEN + want * COCO3_BANK_SIZE, "-");
    memset(ram_h, 0xA5, COCO3_RAM_MAX);
    CHECK(mem_load(&snap, &h) == SNAP_OK, "-");
    CHECK(snap_same(&g, &h, "zero blocks left out"), "-");
    /* $C1, which only the extension reaches, is among them once the task
     * has run: the loop writes there every other 64 passes. */
    CHECK(ram_g[0xC1u * COCO3_BANK_SIZE] | ram_g[0xC1u * COCO3_BANK_SIZE + 1u], "-");
    return 0;
}

/* A Multi-Pak machine (design.md §6 M13): a ROM in slot 1, the
 * controller in slot 3 and a SmartWatch in slot 4, the switch at 3.
 * With `moved`, $FF7F is written after the power-on, CTS to slot 1 (a
 * ROM pak's CART line on Q, onto PIA1 CB1 and EI0) and SCS to slot 4,
 * and the SmartWatch is set. */
static uint8_t s_pak[0x2000];

static void machine_mpi(coco3_t *m, uint8_t *ram, video_frame_t *f, bool moved) {
    coco3_config_t cfg;
    coco3_config_default(&cfg);
    cfg.cart = CART_MPI;
    cfg.slot[0] = CART_ROM;
    cfg.slot[2] = CART_RSDOS;
    cfg.slot[3] = CART_SMARTWATCH;
    cfg.mpi_switch = 2;
    coco3_init(m, &cfg, ram);
    coco3_load_rom(m, rom, sizeof rom);
    for (unsigned i = 0; i < sizeof s_pak; i++) s_pak[i] = (uint8_t)(i * 13u + 1u);
    coco3_load_slot_rom(m, 0, s_pak, sizeof s_pak);
    coco3_load_slot_rom(m, 2, disk_rom, sizeof disk_rom);
    coco3_power_on(m);
    m->pcm.dc_block = false;
    coco3_set_frame(m, f);
    cart_clock_host(m, 850000000u);
    if (moved) {
        coco3_slow_write(m, 0xFF7F, 0x03);
        smartwatch_t *w = &cart_smartwatch(m)->u.clock;
        w->offset = -86400 * 365;
        w->sets = 2;
    }
}

static int test_port(void) {
    build_rom(false);
    machine_mpi(&g, ram_g, &frame_g, true);
    fields_sound(&g, 20, NULL, NULL);
    coco3_run(&g, 4567u);
    CHECK(g.port.cts == 0 && g.port.scs == 3 && cart_on_q(&g.port) && (g.gime.il & GIME_INT_EI0),
          "the port as moved: CTS %u SCS %u", g.port.cts, g.port.scs);
    snap_media_t md;
    memset(&md, 0, sizeof md);
    snprintf(md.cart[0], sizeof md.cart[0], "PAK.ROM");
    CHECK(mem_save(&snap, &g, &md) == SNAP_OK, "-");

    /* Into a machine with the same port, $FF7F as RESET left it and no
     * set: the two meet, straight after and 150 fields on. */
    machine_mpi(&h, ram_h, &frame_h, false);
    fields_sound(&h, 7, NULL, NULL);
    snap_info_t info;
    snap_media_t back;
    CHECK(mem_check(&snap, &h, &info, &back) == SNAP_OK, "-");
    CHECK(info.mpi && info.mpi_switch == 2 && info.slot[0] == CART_ROM && info.slot[1] == CART_NONE &&
          info.slot[2] == CART_RSDOS && info.slot[3] == CART_SMARTWATCH && info.slot_rom[0] &&
          info.slot_rom[2] && !info.slot_rom[3] && !info.rsdos_known, "the info names the port");
    CHECK(!strcmp(back.cart[0], "PAK.ROM") && !back.cart[1][0], "the slots' media");
    CHECK(mem_load(&snap, &h) == SNAP_OK, "-");
    CHECK(snap_same(&g, &h, "a Multi-Pak, straight after"), "-");
    snap_sound_start(&g);
    size_t na = 0, nb = 0;
    fields_sound(&g, 150, sound_a, &na);
    fields_sound(&h, 150, sound_b, &nb);
    CHECK(snap_same(&g, &h, "a Multi-Pak, 150 fields on"), "-");
    CHECK(snap_same_sound(sound_a, na, sound_b, nb, "a Multi-Pak"), "-");
    CHECK(h.port.cts == 0 && (h.gime.il & GIME_INT_EI0) && cart_smartwatch(&h)->u.clock.sets == 2,
          "the load's port: CTS %u", h.port.cts);

    /* Another port: no Multi-Pak, another switch, another kind in a slot,
     * another ROM in one. Each names the state's port in its info. */
    for (int k = 0; k < 4; k++) {
        coco3_config_t cfg;
        coco3_config_default(&cfg);
        cfg.cart = CART_MPI;
        cfg.slot[0] = CART_ROM;
        cfg.slot[2] = CART_RSDOS;
        cfg.slot[3] = CART_SMARTWATCH;
        cfg.mpi_switch = 2;
        if (k == 0) cfg.cart = CART_RSDOS;
        if (k == 1) cfg.mpi_switch = 3;
        if (k == 2) cfg.slot[3] = CART_NONE;
        coco3_init(&h, &cfg, ram_h);
        coco3_load_rom(&h, rom, sizeof rom);
        if (k == 3) s_pak[100] ^= 1u;
        coco3_load_slot_rom(&h, 0, s_pak, sizeof s_pak);
        if (k == 3) s_pak[100] ^= 1u;
        coco3_load_slot_rom(&h, k == 0 ? 0 : 2, disk_rom, sizeof disk_rom);
        coco3_power_on(&h);
        coco3_set_frame(&h, &frame_h);
        fields_sound(&h, 3, NULL, NULL);
        CHECK(mem_check(&snap, &h, &info, NULL) == SNAP_OTHER_MACHINE, "another port (%d)", k);
        CHECK(info.mpi && info.slot[3] == CART_SMARTWATCH, "-");
        if (check_refused(SNAP_OTHER_MACHINE, "another port")) return 1;
    }

    /* The port's fields no running machine keeps, each alone, from the
     * Multi-Pak machine. */
    machine_mpi(&g, ram_g, &frame_g, true);
    machine_mpi(&h, ram_h, &frame_h, false);
    fields_sound(&g, 5, NULL, NULL);
    REFUSE_POISON(g.port.slot[3].kind = CART_RSDOS, g.port.slot[3].kind = CART_SMARTWATCH,
                  "two controllers");
    REFUSE_POISON(g.port.slot[1].kind = CART_MPI, g.port.slot[1].kind = CART_NONE, "a Multi-Pak in a slot");
    REFUSE_POISON(g.port.slot[1].kind = CART_KINDS, g.port.slot[1].kind = CART_NONE, "a kind past the last");
    REFUSE_POISON(g.port.slot[1].kind = CART_ROM, g.port.slot[1].kind = CART_NONE, "a ROM pak without its ROM");
    REFUSE_POISON(g.port.cts = 4u, g.port.cts = 0, "CTS slot 5");
    REFUSE_POISON(g.port.switch_slot = 4u, g.port.switch_slot = 2, "a switch at 5");
    int64_t off = cart_smartwatch(&g)->u.clock.offset;
    REFUSE_POISON(cart_smartwatch(&g)->u.clock.offset = SMARTWATCH_LAST - SMARTWATCH_FIRST + 1,
                  cart_smartwatch(&g)->u.clock.offset = off, "a set past the calendar's reach");
    /* Without a Multi-Pak: $FF7F's fields, and a second slot. */
    machine(&g, ram_g, 512u, COCO3_CPU_6809, CART_RSDOS, &frame_g);
    machine(&h, ram_h, 512u, COCO3_CPU_6809, CART_RSDOS, &frame_h);
    fields_sound(&g, 5, NULL, NULL);
    REFUSE_POISON(g.port.scs = 1u, g.port.scs = 0, "SCS moved without a Multi-Pak");
    REFUSE_POISON(g.port.slot[2].kind = CART_SMARTWATCH, g.port.slot[2].kind = CART_NONE,
                  "a third slot without a Multi-Pak");
    return 0;
}

/* A file's version and payload length set, its CRC again. */
static void set_version(mem_t *m, unsigned v) {
    m->buf[8] = (uint8_t)v;
    m->buf[9] = 0u;
    uint32_t len = (uint32_t)(m->len - SNAP_HEADER_LEN);
    for (unsigned i = 0; i < 4; i++) m->buf[12 + i] = (uint8_t)(len >> (8 * i));
    mem_recrc(m);
}

/* A version 2 file, as M13 wrote it: without the Speech/Sound Cartridge's,
 * the RS-232 pak's and the Symphony 12's sections, made from a version 7 file
 * (snapshot.h). Its Orchestra-90 bytes in the state were reserved. */
static size_t to_version2(mem_t *m) {
    snap_before_v6(m, &g);
    const size_t at = SNAP_HEADER_LEN + SNAP_STATE_LEN, cut = SNAP_SSC_LEN + SNAP_RS232_LEN + SNAP_SYM12_LEN;
    memmove(m->buf + at, m->buf + at + cut, m->len - at - cut);
    m->len -= cut;
    set_version(m, 2u);
    return m->len;
}

/* A version 1 file, as M12 wrote it: version 2's with its port's fields
 * zero (they were reserved) and its media one slot's path; made from a
 * version 2 file. It loads, with no cartridge and with the controller;
 * one that would need version 2's fields is not version 1's. */
static size_t to_version1(mem_t *m) {
    to_version2(m);
    const size_t media = SNAP_HEADER_LEN + SNAP_STATE_LEN;
    size_t cut = SNAP_MEDIA_LEN - SNAP_MEDIA_LEN_1;
    /* The drives' and slot 1's paths stay; slots 2 to 4's go, the 16
     * reserved after them kept zero. */
    memmove(m->buf + media + (SNAP_DRIVES + 1u) * COCO3_PATH_MAX,
            m->buf + media + (SNAP_DRIVES + SNAP_SLOTS) * COCO3_PATH_MAX,
            m->len - media - (SNAP_DRIVES + SNAP_SLOTS) * COCO3_PATH_MAX);
    m->len -= cut;
    set_version(m, 1u);
    return m->len;
}

static int test_version1(void) {
    build_rom(false);
    static const cart_kind_t carts[] = { CART_NONE, CART_RSDOS };
    for (unsigned i = 0; i < 2; i++) {
        machine(&g, ram_g, 512u, COCO3_CPU_6809, carts[i], &frame_g);
        fields_sound(&g, 12, NULL, NULL);
        coco3_run(&g, 3333u);
        snap_media_t md;
        memset(&md, 0, sizeof md);
        snprintf(md.disk[2], sizeof md.disk[2], "DATA.DSK");
        snprintf(md.cart[0], sizeof md.cart[0], "OLD.ROM");
        CHECK(mem_save(&snap, &g, &md) == SNAP_OK, "-");
        to_version1(&snap);
        machine(&h, ram_h, 512u, COCO3_CPU_6809, carts[i], &frame_h);
        fields_sound(&h, 4, NULL, NULL);
        snap_media_t back;
        snap_info_t info;
        CHECK(mem_check(&snap, &h, &info, &back) == SNAP_OK, "version 1, cartridge %d", (int)carts[i]);
        CHECK(!strcmp(back.disk[2], "DATA.DSK") && !strcmp(back.cart[0], "OLD.ROM") && !back.cart[1][0],
              "version 1's media");
        CHECK(!info.mpi && info.slot[0] == carts[i], "-");
        CHECK(mem_load(&snap, &h) == SNAP_OK, "-");
        snap_sound_start(&g);
        fields_sound(&g, 150, NULL, NULL);
        fields_sound(&h, 150, NULL, NULL);
        CHECK(snap_same(&g, &h, "version 1, 150 fields on"), "-");
    }
    /* Version 5's, with the timer running, stopped and on each clock: it
     * expires when it would have, and one with version 6's bytes is not
     * version 5's. */
    for (unsigned i = 0; i < 4; i++) {
        machine(&g, ram_g, 512u, COCO3_CPU_6809, CART_NONE, &frame_g);
        g.cfg.gime = i & 1u ? COCO3_GIME_1987 : COCO3_GIME_1986;
        coco3_power_on(&g);
        fields_sound(&g, 12, NULL, NULL);
        bus_write(&g, 0xFF91, i & 2u ? GIME_INIT1_TINS : 0u);
        bus_write(&g, 0xFF95, 200u);
        bus_write(&g, 0xFF94, 0x03);
        coco3_run(&g, 3333u);
        CHECK(mem_save(&snap, &g, NULL) == SNAP_OK, "-");
        set_version(&snap, 5u);
        if (check_refused(SNAP_NOT_SNAPSHOT, "version 6's bytes in version 5")) return 1;
        snap_before_v6(&snap, &g);
        set_version(&snap, 5u);
        machine(&h, ram_h, 512u, COCO3_CPU_6809, CART_NONE, &frame_h);
        CHECK(mem_load(&snap, &h) == SNAP_OK, "version 5, %u", i);
        CHECK(h.tmr_count > 0u && snap_same(&g, &h, "version 5, loaded"), "-");
        fields_sound(&g, 60, NULL, NULL);
        fields_sound(&h, 60, NULL, NULL);
        CHECK(snap_same(&g, &h, "version 5, 60 fields on"), "-");
    }
    /* Version 6's, in the CoCo 1/2's text and part way down a block: the
     * half it is in, which version 6 did not keep, comes right as the next
     * row does. */
    machine(&g, ram_g, 512u, COCO3_CPU_6809, CART_NONE, &frame_g);
    bus_write(&g, 0xFF90, 0x80);
    bus_write(&g, 0xFF9C, 0x0F);
    (void)coco3_run_field(&g);
    for (unsigned i = 0; i < 400u && !g.vid_lower; i++) {   /* whatever the guest writes */
        bus_write(&g, 0xFF90, 0x80);
        bus_write(&g, 0xFF9C, 0x0F);
        g.gime.pb = 0;
        coco3_run(&g, COCO3_LINE_TICKS);
    }
    CHECK(g.vid_lower && g.v_active, "not in a lower half");
    CHECK(mem_save(&snap, &g, NULL) == SNAP_OK, "-");
    machine(&h, ram_h, 512u, COCO3_CPU_6809, CART_NONE, &frame_h);
    CHECK(mem_load(&snap, &h) == SNAP_OK && h.vid_lower && snap_same(&g, &h, "version 7, loaded"), "-");
    set_version(&snap, 6u);
    if (check_refused(SNAP_NOT_SNAPSHOT, "version 7's byte in version 6")) return 1;
    snap.buf[SNAP_HEADER_LEN + snapshot_state_used() - SNAP_V7_LEN] = 0;
    set_version(&snap, 6u);
    CHECK(mem_load(&snap, &h) == SNAP_OK && !h.vid_lower, "version 6");
    coco3_run(&g, 14u * COCO3_LINE_TICKS);
    coco3_run(&h, 14u * COCO3_LINE_TICKS);
    CHECK(snap_same(&g, &h, "version 6, a row on"), "-");
    /* A Multi-Pak's state made version 1: not one. */
    machine_mpi(&g, ram_g, &frame_g, true);
    machine_mpi(&h, ram_h, &frame_h, true);
    fields_sound(&g, 5, NULL, NULL);
    CHECK(mem_save(&snap, &g, NULL) == SNAP_OK, "-");
    to_version1(&snap);
    if (check_refused(SNAP_NOT_SNAPSHOT, "a Multi-Pak in version 1")) return 1;
    /* Nor a ROM pak, nor a SmartWatch, in the one slot: their version 2
     * fields are zero, but M12 had neither kind (cart.h). */
    for (unsigned i = 0; i < sizeof s_pak; i++) s_pak[i] = (uint8_t)(i * 13u + 1u);
    for (unsigned i = 0; i < 2; i++) {
        machine(&g, ram_g, 512u, COCO3_CPU_6809, i ? CART_SMARTWATCH : CART_NONE, &frame_g);
        if (!i) {
            coco3_load_slot_rom(&g, 0, s_pak, sizeof s_pak);
            coco3_power_on(&g);
        }
        machine(&h, ram_h, 512u, COCO3_CPU_6809, i ? CART_SMARTWATCH : CART_NONE, &frame_h);
        fields_sound(&g, 5, NULL, NULL);
        CHECK(mem_save(&snap, &g, NULL) == SNAP_OK, "-");
        to_version1(&snap);
        if (check_refused(SNAP_NOT_SNAPSHOT, i ? "a SmartWatch in version 1" : "a ROM pak in version 1"))
            return 1;
    }
    return 0;
}

static int test_crc(void) {
    static const uint8_t nine[] = "123456789";
    CHECK(snapshot_crc32(0, nine, 9) == 0xCBF43926u, "-");
    CHECK(snapshot_crc32(snapshot_crc32(0, nine, 4), nine + 4, 5) == 0xCBF43926u, "-");
    return 0;
}

/* A state brings its GIME: one of the 1986 part's, as every state before
 * the 1987 was here is, loads into a machine with the 1987, which is then
 * a 1986, and the two meet 100 fields on. */
static int test_gime_part(void) {
    build_rom(false);
    machine(&g, ram_g, 512, COCO3_CPU_6809, CART_NONE, &frame_g);
    g.cfg.gime = COCO3_GIME_1986;
    coco3_power_on(&g);
    fields_sound(&g, 20, NULL, NULL);
    coco3_run(&g, 4567u);
    CHECK(mem_save(&snap, &g, NULL) == SNAP_OK, "-");
    machine(&h, ram_h, 512, COCO3_CPU_6809, CART_NONE, &frame_h);
    CHECK(h.gime.y1987, "the default is the 1987 part");
    snap_info_t info;
    CHECK(mem_check(&snap, &h, &info, NULL) == SNAP_OK && info.gime == COCO3_GIME_1986,
          "the info names the 1986");
    CHECK(mem_load(&snap, &h) == SNAP_OK, "-");
    CHECK(!h.gime.y1987 && h.cfg.gime == COCO3_GIME_1986, "the load left the 1987 part");
    fields_sound(&g, 100, NULL, NULL);
    fields_sound(&h, 100, NULL, NULL);
    CHECK(snap_same(&g, &h, "the 1986 GIME, 100 fields on"), "-");
    /* And the 1987's into it. */
    machine(&g, ram_g, 512, COCO3_CPU_6809, CART_NONE, &frame_g);
    fields_sound(&g, 20, NULL, NULL);
    CHECK(mem_save(&snap, &g, NULL) == SNAP_OK, "-");
    CHECK(mem_check(&snap, &h, &info, NULL) == SNAP_OK && info.gime == COCO3_GIME_1987,
          "the info names the 1987");
    CHECK(mem_load(&snap, &h) == SNAP_OK && h.gime.y1987 && h.cfg.gime == COCO3_GIME_1987,
          "the load left the 1986 part");
    return 0;
}

int main(void) {
    if (test_crc() || test_blocks() || test_round_trips() || test_control() || test_refusals() ||
        test_other_machines() || test_lines() || test_port() || test_version1() ||
        test_gime_part())
        return 1;
    TEST_DONE();
}
