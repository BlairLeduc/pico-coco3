/* test_snapshot_rom.c — our own save states over the real ROMs
 * (design.md §6 M12; CoCo §12.5; EL §8.5).
 *
 * test_snapshot holds the format on a ROM of its own; this runs Super
 * Extended BASIC, and Disk BASIC with a disk, and skips without the
 * owner's images (guest3.h). Each state is restored into a machine that
 * has been doing something else, and the two must be the same straight
 * after and 150 fields on, sample for sample and row for row of the
 * screen:
 *
 *   - BASIC in 512 KB on the MC6809E, a program counting and playing
 *     SOUND on the CoCo 1/2's 32 columns;
 *   - BASIC in 2 MB on the HD6309 in WIDTH 80, the GIME's own text, a
 *     program counting and poking a byte into a block above 512 KB
 *     through the MMU; and the same state refused by a 512 KB machine as
 *     another RAM, then loaded once it is powered on as the state says,
 *     as the port does;
 *   - Disk BASIC 1.1 in 512 KB, a program reading the disk's directory
 *     over and over, saved between its commands with the head loaded and
 *     a track in hand, restored into a machine with its own copy of the
 *     disk, the track asked for again and served (wd_restored).
 */

#include <stdlib.h>
#include <string.h>

#include "coco3.h"
#include "disk_util.h"
#include "guest3.h"
#include "snap_util.h"
#include "test_util.h"

static guest3_t g, h;
static mem_t snap;
static const uint8_t *s_rom, *s_disk_rom;
static int16_t sound_a[SNAP_SOUND_MAX], sound_b[SNAP_SOUND_MAX];
static host_disk_t *s_drives_g[COCO3_DISK_DRIVES], *s_drives_h[COCO3_DISK_DRIVES];
static host_disk_t s_disk_g, s_disk_h;

static void serve_g(guest3_t *x) { host_disk_serve(&x->m, s_drives_g); }
static void serve_h(guest3_t *x) { host_disk_serve(&x->m, s_drives_h); }

static void type_line(guest3_t *x, const char *s) {
    guest3_type(x, s);
    guest3_fields(x, 5);
}

/* n fields, the sound drained after each onto out at *got. */
static void fields_sound(guest3_t *x, int n, int16_t *out, size_t *got) {
    for (int i = 0; i < n; i++) {
        guest3_fields(x, 1);
        snap_sound_take(&x->m, out, got);
    }
}

static bool same_screen(const coco3_t *a, const coco3_t *b, const char *what) {
    unsigned n = coco3_text_rows(a);
    if (n != coco3_text_rows(b)) {
        fprintf(stderr, "    %s: %u rows vs %u\n", what, n, coco3_text_rows(b));
        return false;
    }
    for (unsigned r = 0; r < n; r++) {
        char ra[96], rb[96];
        coco3_text_row(a, r, ra, sizeof ra);
        coco3_text_row(b, r, rb, sizeof rb);
        if (strcmp(ra, rb) != 0) {
            fprintf(stderr, "    %s: row %u |%s| vs |%s|\n", what, r, ra, rb);
            return false;
        }
    }
    return true;
}

static void show(const coco3_t *m) {
    for (unsigned r = 0; r < coco3_text_rows(m); r++) {
        char row[96];
        coco3_text_row(m, r, row, sizeof row);
        fprintf(stderr, "      |%s|\n", row);
    }
}

/* g's state into h, then the two the same at once and 150 fields on. */
static int meet(const char *what) {
    CHECK(mem_check(&snap, &h.m, NULL, NULL) == SNAP_OK, "%s: check", what);
    CHECK(mem_load(&snap, &h.m) == SNAP_OK, "%s: load", what);
    /* The track the chip had in hand, asked for again (wd_restored),
     * served as the port serves it before the guest runs. */
    if (h.after_field) h.after_field(&h);
    /* What h made before the load, which the harness never drained: the
     * port drains after every field, so it would be a field's at most
     * (pcm_restart keeps it). */
    int16_t scratch[COCO3_AUDIO_BUF_LEN];
    while (coco3_audio_drain(&h.m, scratch, COCO3_AUDIO_BUF_LEN)) {}
    char w[96];
    snprintf(w, sizeof w, "%s, straight after", what);
    CHECK(snap_same(&g.m, &h.m, w), "%s", w);
    CHECK(same_screen(&g.m, &h.m, w), "%s", w);
    snap_sound_start(&g.m);
    size_t na = 0, nb = 0;
    fields_sound(&g, 150, sound_a, &na);
    fields_sound(&h, 150, sound_b, &nb);
    snprintf(w, sizeof w, "%s, 150 fields on", what);
    CHECK(snap_same(&g.m, &h.m, w), "%s", w);
    CHECK(snap_same_sound(sound_a, na, sound_b, nb, w), "%s", w);
    CHECK(same_screen(&g.m, &h.m, w), "%s", w);
    CHECK(na > 90000u, "%s: %zu samples", w, na);   /* 150 fields at 36,621 Hz */
    /* The program still running: the two the same at an error's OK
     * would prove less (a SOUND of 0 once stopped one). */
    for (unsigned r = 0; r < coco3_text_rows(&h.m); r++) {
        char row[96];
        coco3_text_row(&h.m, r, row, sizeof row);
        CHECK(!strstr(row, " ERROR"), "%s: |%s|", w, row);
    }
    return 0;
}

static void build(guest3_t *x, unsigned ram_k, coco3_cpu_t cpu, bool disk) {
    if (disk) guest3_build_disk(x, ram_k, cpu, s_rom, s_disk_rom);
    else guest3_build(x, ram_k, cpu, s_rom);
    x->m.pcm.dc_block = false;
    x->after_field = NULL;
}

/* BASIC in 512 KB on the MC6809E: a program that counts and plays. */
static int test_basic_512(void) {
    build(&g, 512u, COCO3_CPU_6809, false);
    CHECK(guest3_boot(&g, 600), "BASIC boots");
    type_line(&g, "10 I=I+1:PRINT I:SOUND (I AND 63)+100,1:GOTO 10\r");
    type_line(&g, "RUN\r");
    guest3_fields(&g, 40);
    coco3_run(&g.m, 54321u);   /* part-way through a field */
    CHECK(mem_save(&snap, &g.m, NULL) == SNAP_OK, "saved");

    build(&h, 512u, COCO3_CPU_6809, false);
    CHECK(guest3_boot(&h, 600), "BASIC boots");
    type_line(&h, "10 PRINT \"ANOTHER\":GOTO 10\r");
    type_line(&h, "LIST\r");
    if (meet("BASIC, 512 KB")) return 1;
    return 0;
}

/* BASIC in 2 MB on the HD6309, WIDTH 80, a byte poked above 512 KB. */
static int test_basic_2mb(void) {
    build(&g, 2048u, COCO3_CPU_6309, false);
    CHECK(guest3_boot(&g, 600), "BASIC boots");
    type_line(&g, "WIDTH 80\r");
    /* Bank register $FFA2, $4000-$5FFF, written $C5 (block $C5, past
     * 512 KB), a byte poked and read there each pass, and the bank put
     * back where BASIC had it. */
    type_line(&g, "10 B=PEEK(&HFFA2):POKE&HFFA2,&HC5:POKE&H4000,I AND 255:J=PEEK(&H4000)"
                  ":POKE&HFFA2,B\r");
    type_line(&g, "20 I=I+1:PRINT I;J;:GOTO 10\r");
    type_line(&g, "RUN\r");
    guest3_fields(&g, 50);
    coco3_run(&g.m, 98765u);
    CHECK(mem_save(&snap, &g.m, NULL) == SNAP_OK, "saved");
    snap_info_t info;

    /* A 512 KB machine names it, and powered on as it, loads it. */
    build(&h, 512u, COCO3_CPU_6809, false);
    CHECK(guest3_boot(&h, 600), "BASIC boots");
    CHECK(mem_check(&snap, &h.m, &info, NULL) == SNAP_OTHER_RAM, "another RAM");
    CHECK(info.ram_k == 2048u && info.cpu == COCO3_CPU_6309 && info.rom_known && !info.slot_rom[0] && !info.mpi,
          "the info: %u KB, CPU %d, ROM known %d", info.ram_k, (int)info.cpu, info.rom_known);
    coco3_reconfigure(&h.m, info.ram_k, info.cpu);
    coco3_power_on(&h.m);
    h.m.pcm.dc_block = false;
    if (meet("BASIC, 2 MB, HD6309, WIDTH 80")) return 1;
    /* The byte above 512 KB went on being written in both. */
    CHECK(g.m.ram[0xC5u * COCO3_BANK_SIZE] == h.m.ram[0xC5u * COCO3_BANK_SIZE], "block $C5");
    char row[96];
    bool any = false;
    for (unsigned r = 0; r < coco3_text_rows(&h.m); r++) {
        coco3_text_row(&h.m, r, row, sizeof row);
        any |= strlen(row) > 40u;
    }
    CHECK(any, "80 columns on the screen");
    if (!any) show(&h.m);
    return 0;
}

/* Disk BASIC with a disk, its directory read over and over. */
static int test_disk(void) {
    host_disk_blank(&s_disk_g, 35, 0xFFu);
    memset(s_drives_g, 0, sizeof s_drives_g);
    memset(s_drives_h, 0, sizeof s_drives_h);
    s_drives_g[0] = &s_disk_g;

    build(&g, 512u, COCO3_CPU_6809, true);
    g.after_field = serve_g;
    host_disk_insert(&g.m, 0, &s_disk_g);
    CHECK(guest3_boot(&g, 600), "Disk BASIC boots");
    guest3_fields(&g, 5);
    type_line(&g, "10 DIR:I=I+1:PRINT I:GOTO 10\r");
    type_line(&g, "RUN\r");
    guest3_fields(&g, 30);
    /* Between commands, with the head loaded and a track in hand. */
    int tries = 0;
    for (; tries < 3000; tries++) {
        const wd1793_t *f = coco3_disk_fdc_c(&g.m);
        if (!coco3_disk_busy(&g.m) && f->buf_ok && wd_head_loaded(f, coco3_ticks(&g.m)) &&
            mem_save(&snap, &g.m, NULL) == SNAP_OK)
            break;
        /* A third of a field at a time, the controller served after each
         * as the port serves it at a field boundary. */
        coco3_run(&g.m, COCO3_FIELD_TICKS / 3u);
        host_disk_serve(&g.m, s_drives_g);
    }
    if (tries >= 3000) {
        const wd1793_t *f = coco3_disk_fdc_c(&g.m);
        fprintf(stderr, "    busy %d buf_ok %d head %d status %02X req %d/%d dirty %d void %d\n",
                coco3_disk_busy(&g.m), f->buf_ok, wd_head_loaded(f, coco3_ticks(&g.m)), f->status,
                f->req.get, f->req.put, f->buf_dirty, f->buf_void);
        show(&g.m);
    }
    CHECK(tries < 3000, "saved between commands");
    CHECK(snap.len > 0, "-");

    host_disk_copy(&s_disk_h, &s_disk_g);
    s_drives_h[0] = &s_disk_h;
    build(&h, 512u, COCO3_CPU_6809, true);
    h.after_field = serve_h;
    host_disk_insert(&h.m, 0, &s_disk_h);
    CHECK(guest3_boot(&h, 600), "Disk BASIC boots");
    if (meet("Disk BASIC, DIR")) return 1;
    CHECK(s_disk_g.gets > 0 && s_disk_h.gets > 0, "the disk read: %u, %u", s_disk_g.gets, s_disk_h.gets);
    host_disk_free(&s_disk_g);
    host_disk_free(&s_disk_h);
    return 0;
}

int main(void) {
    const char *dir = NULL;
    s_rom = guest3_find_rom(&dir);
    if (!s_rom) {
        printf("skip: no Super Extended BASIC in %s\n", dir);
        return TEST_SKIP_CODE;
    }
    s_disk_rom = guest3_find_disk_rom();
    if (test_basic_512() || test_basic_2mb()) return 1;
    if (s_disk_rom) {
        if (test_disk()) return 1;
    } else {
        printf("skip: no Disk BASIC 1.1, the disk's part\n");
        return TEST_SKIP_CODE;
    }
    TEST_DONE();
}
