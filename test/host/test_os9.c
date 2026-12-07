/* test_os9.c — NitrOS-9 Level 2 from disk (design.md §6 M9), after
 * pico-coco's test_os9.
 *
 * NitrOS-9 3.3.0's Level 2 boot disks for the CoCo 3, the 6809's and the
 * 6309's (40 tracks, two sides, disk 1 of each), booted by DOS from Disk
 * Extended BASIC 2.1, with an empty disk in drive 1:
 *
 *   boot      each disk on its CPU in 512 KB and in 128 KB: the banner,
 *             the shell's prompt, DIR, and MFREE's total, which is the
 *             RAM the kernel found at boot less its own (416k and 424k
 *             in 512 KB, 32k and 40k in 128 KB). The control: the 6309's
 *             disk on the MC6809E never reaches its shell.
 *   clock     the date typed at SETIME's prompt, and DATE -T a minute of
 *             fields later: the clock's interrupt, sixty a second.
 *   disk      FORMAT /D1 onto the empty disk (two sides of 40, the image
 *             grown two-sided), COPY, LIST, FREE and DIR of /D1.
 *   memory    eight processes in the background and fourteen utilities
 *             loaded, which takes blocks above 128 KB, then IDENT over
 *             each module in memory: a block mapped onto the wrong RAM
 *             would corrupt one, and IDENT marks a CRC that does not
 *             check with '?' where a good one has '.'.
 *
 *   rs-232    the Deluxe RS-232 Program Pak (design.md §6 M14) in slot
 *             1 of a Multi-Pak, the controller in slot 4, booted from
 *             the 6809's 80-track disk, which carries NitrOS-9's sc6551
 *             and t2_sc6551: ECHO's line to /T2 reaches the host, and
 *             the host's line, ESC at its end, LIST /T2 shows, through
 *             the 6551's interrupt on the CART line, which Level 2 takes
 *             through the GIME's EI0, not PIA1's CB1. The host's line
 *             comes at 9600 baud, faster than the clock's sixty polls a
 *             second can take it. The control, the pak in slot 2, whose
 *             CART the Multi-Pak does not pass, hears nothing. Planted
 *             (2026-12-06), one at a time: the CART line kept from the
 *             GIME's EI0 failed it; kept from CB1 it passed; both, it
 *             failed. At a character a field all three passed, the poll
 *             alone serving the 6551.
 *
 * In 128 KB the 6809's startup never asks the time. Run again from the
 * shell the same script does, so at boot the 6809's larger kernel leaves
 * too little beside sysgo and the startup's shell (the 6309's does not):
 * the guest's, as far as the host can say (design.md §6 M9).
 *
 * Needs the disks, which the tree does not ship (D10): found by SHA-1 in
 * PICO_COCO3_DISKS if that is set, else where guest3.c finds the ROMs,
 * and tools/fetch-os9.sh fetches them. The test skips without them or
 * the ROMs. A skip is not a pass.
 */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "disk_util.h"
#include "guest3.h"
#include "sha1.h"
#include "test_util.h"
#include "video.h"

typedef enum { NOS9_6809, NOS9_6309, NOS9_6809_80D, DISK_COUNT } disk_id_t;

static const struct {
    const char *name, *sha1;
} s_known[DISK_COUNT] = {
    { "NitrOS-9 3.3.0, Level 2, 6809, CoCo 3, 40 tracks double-sided, disk 1",
      "fb8e26c8d35be95d16c9ccdbe85424f460f2fdfa" },
    { "NitrOS-9 3.3.0, Level 2, 6309, CoCo 3, 40 tracks double-sided, disk 1",
      "be62f9049024c91f0a61f3ed187895c8541bb922" },
    { "NitrOS-9 3.3.0, Level 2, 6809, CoCo 3, 80 tracks double-sided",
      "cb6f355eddf8e1736d4b4af8250da381bab3c630" },
};

static char s_path[DISK_COUNT][2048];

static void find_disks(const char *dir) {
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.') continue;
        char path[2048];
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        FILE *f = fopen(path, "rb");
        if (!f) continue;
        static uint8_t buf[1u << 20];
        size_t n = fread(buf, 1, sizeof buf, f);
        fclose(f);
        uint8_t dg[SHA1_DIGEST_LEN];
        sha1(buf, n, dg);
        char hex[2 * SHA1_DIGEST_LEN + 1];
        for (unsigned i = 0; i < SHA1_DIGEST_LEN; i++) snprintf(hex + 2 * i, 3, "%02x", dg[i]);
        for (unsigned k = 0; k < DISK_COUNT; k++)
            if (!strcmp(hex, s_known[k].sha1)) snprintf(s_path[k], sizeof s_path[k], "%s", path);
    }
    closedir(d);
}

static guest3_t g;
static const uint8_t *s_rom, *s_disk_rom;
static video_frame_t s_frame;
static host_disk_t s_d0, s_d1;
static host_disk_t *s_drives[COCO3_DISK_DRIVES];

/* The RS-232 pak's slot, 0 to 3, in a Multi-Pak with the controller in
 * slot 4, or -1 for none; and its line: what the guest sent, and what
 * waits to be sent to it. */
static int      s_rs232_slot = -1;
static char     s_tx[4096];
static unsigned s_tx_n;
static const char *s_rx;

static void serve_fields(guest3_t *gg) {
    host_disk_serve(&gg->m, s_drives);
    int c;
    while ((c = coco3_serial_get(&gg->m)) >= 0)
        if (s_tx_n + 1u < sizeof s_tx) s_tx[s_tx_n++] = (char)c, s_tx[s_tx_n] = 0;
    /* As many as the 6551's ring takes, which it receives at the line's
     * rate, 9600 baud, sixteen a field: faster than Level 2's poll of its
     * IRQ table on each clock interrupt can take them, so only the pak's
     * own interrupt on the CART line keeps up. */
    while (s_rx && *s_rx && coco3_serial_put(&gg->m, (uint8_t)*s_rx)) s_rx++;
}

/* ---- The screen, read from the frame ------------------------------------ */

/* NitrOS-9's console is a window in the GIME's text, 80 columns with
 * attributes; Disk BASIC's is the CoCo 1/2's 32. A row of text is read
 * from the first line of its character row as the frame caught it: the
 * bytes the GIME fetched, a character and its attribute. */
#define TEXT_ROWS 32
#define TEXT_COLS 81
static char s_text[TEXT_ROWS][TEXT_COLS];
static int s_rows;

static void read_text(void) {
    s_rows = 0;
    memset(s_text, 0, sizeof s_text);
    for (unsigned i = 0; i < s_frame.lines && s_rows < TEXT_ROWS; i++) {
        const video_line_t *l = &s_frame.line[i];
        if (l->kind != VIDEO_ACTIVE || l->row != 0) continue;
        char *out = s_text[s_rows++];
        if (l->init0 & 0x80u) {           /* the CoCo 1/2's text */
            if (l->pb & 0x80u) continue;
            for (unsigned c = 0; c < 32u && c < l->nbytes; c++) {
                uint8_t v = l->data[c], ch = v & 0x3Fu;
                ch = ch < 0x20u ? (uint8_t)(ch + 0x40u) : ch;
                out[c] = (v & 0x80u) ? '#' : (char)ch;
            }
        } else if (!(l->vmode & 0x80u)) { /* the GIME's */
            unsigned step = (l->vres & 1u) ? 2u : 1u, n = 0;
            for (unsigned c = 0; c < l->nbytes && n < TEXT_COLS - 1u; c += step) {
                uint8_t ch = l->data[c] & 0x7Fu;
                out[n++] = ch >= 0x20u && ch < 0x7Fu ? (char)ch : '.';
            }
        }
        for (int c = (int)strlen(out) - 1; c >= 0 && out[c] == ' '; c--) out[c] = 0;
    }
}

static bool screen_has(const char *s) {
    read_text();
    for (int r = 0; r < s_rows; r++)
        if (strstr(s_text[r], s)) return true;
    return false;
}

/* The row holding s, or NULL. */
static const char *row_with(const char *s) {
    read_text();
    for (int r = 0; r < s_rows; r++)
        if (strstr(s_text[r], s)) return s_text[r];
    return NULL;
}

static const char *last_line(void) {
    read_text();
    for (int r = s_rows - 1; r >= 0; r--)
        if (s_text[r][0]) return s_text[r];
    return "";
}

/* The bottom-most row holding s, or "". */
static const char *last_with(const char *s) {
    read_text();
    for (int r = s_rows - 1; r >= 0; r--)
        if (strstr(s_text[r], s)) return s_text[r];
    return "";
}

/* Equal but for the case of ASCII letters (strcasecmp is POSIX's). */
static bool same_name(const char *a, const char *b) {
    for (;; a++, b++) {
        char x = (char)(*a >= 'A' && *a <= 'Z' ? *a + 32 : *a);
        char y = (char)(*b >= 'A' && *b <= 'Z' ? *b + 32 : *b);
        if (x != y) return false;
        if (!x) return true;
    }
}

static bool ends_with(const char *s, const char *tail) {
    size_t n = strlen(s), k = strlen(tail);
    return n >= k && !strcmp(s + n - k, tail);
}

static void dump(void) {
    read_text();
    for (int r = 0; r < s_rows; r++)
        if (s_text[r][0]) printf("  |%s\n", s_text[r]);
}

/* The field the date was typed at SETIME's prompt, 0 until it was. */
static uint32_t s_date_field;

/* Fields until the shell's prompt ends the screen with the controller
 * idle, up to max seconds; at SETIME's "Time ?" on the way, the date. */
static bool prompt(int max) {
    for (int f = 0; f < max * 60; f++) {
        const char *s = last_line();
        if (ends_with(s, "/DD:") && !coco3_disk_busy(&g.m)) {
            guest3_fields(&g, 10);
            return true;
        }
        if (ends_with(s, "Time ?")) {
            guest3_type(&g, "2026/12/05 12:00:00\r");
            s_date_field = g.m.fields;
        }
        guest3_fields(&g, 1);
    }
    printf("prompt: gave up after %d s, pc %04X, disk busy %d\n", max, g.m.cpu.pc,
           coco3_disk_busy(&g.m));
    return false;
}

/* A command at the shell, and its prompt again. */
static bool shell(const char *line, int max) {
    guest3_type(&g, line);
    bool ok = prompt(max);
    if (!ok || getenv("OS9_DUMP")) {
        printf("== %s\n", line);
        dump();
    }
    return ok;
}

static bool load(disk_id_t id) {
    host_disk_free(&s_d0);
    const char *why = host_disk_load(&s_d0, s_path[id]);
    if (why) printf("%s: %s\n", s_path[id], why);
    return why == NULL;
}

/* Whether coco3_text_row agreed with the frame on Disk BASIC's screen at
 * every boot. */
static bool s_basic_agrees = true;
/* And on WIDTH 40's screen at 199 lines, its last row cut short. */
static bool s_width40_agrees = true;

static bool text_rows_agree(void);

/* Disk BASIC, then DOS with s_d0 in drive 0 and an empty disk in drive 1,
 * as the Disks page makes one. True once the shell's prompt shows. */
static bool boot(unsigned ram_k, coco3_cpu_t cpu, int max) {
    if (s_rs232_slot >= 0) {
        cart_kind_t kinds[COCO3_MPI_SLOTS] = { CART_NONE, CART_NONE, CART_NONE, CART_RSDOS };
        kinds[s_rs232_slot] = CART_RS232;
        guest3_build_mpi(&g, ram_k, s_rom, s_disk_rom, kinds, 3u, NULL, NULL);   /* the MC6809E */
        (void)cpu;
    } else {
        guest3_build_disk(&g, ram_k, cpu, s_rom, s_disk_rom);
    }
    coco3_set_frame(&g.m, &s_frame);
    g.after_field = serve_fields;
    host_disk_free(&s_d1);
    host_disk_new(&s_d1);
    s_drives[0] = &s_d0;
    s_drives[1] = &s_d1;
    host_disk_insert(&g.m, 0, &s_d0);
    host_disk_insert(&g.m, 1, &s_d1);
    s_date_field = 0;
    bool ok = false;
    for (int f = 0; f < 600 && !ok; f++) {
        guest3_fields(&g, 1);
        ok = ends_with(last_line(), "OK");
    }
    if (!ok) return false;
    if (!text_rows_agree()) printf("  Disk BASIC's screen: coco3_text_row and the frame differ\n");
    s_basic_agrees = s_basic_agrees && text_rows_agree();
    /* WIDTH 40's 24 rows of 8 lines, then 199 lines (LPF 1): a 25th row
     * the field cuts short. */
    guest3_type(&g, "WIDTH 40\r");
    coco3_slow_write(&g.m, 0xFF99, (uint8_t)((g.m.gime.reg[9] & 0x9Fu) | 0x20u));
    guest3_fields(&g, 2);
    if (gime_active_lines(&g.m.gime) != 199u || !text_rows_agree() ||
        coco3_text_rows(&g.m) != 25u) {
        printf("  199 lines: %u rows, the frame's %d, %u lines\n", coco3_text_rows(&g.m), s_rows,
               gime_active_lines(&g.m.gime));
        s_width40_agrees = false;
    }
    guest3_type(&g, "DOS\r");
    return prompt(max);
}

/* MFREE's total, in KB, or -1. */
static int mfree_k(void) {
    if (!shell("mfree\r", 30)) return -1;
    const char *r = row_with("Total:");
    unsigned blks;   /* in hex */
    int k;
    if (!r || sscanf(strstr(r, "Total:") + 6, "%x %dk", &blks, &k) != 2) return -1;
    return k;
}

/* coco3_text_row, read from the GIME's registers and RAM, against the
 * frame's reading of the same field: every row the same. */
static bool text_rows_agree(void) {
    read_text();
    unsigned n = coco3_text_rows(&g.m);
    bool same = n == (unsigned)s_rows;
    for (unsigned r = 0; r < n && same; r++) {
        char row[TEXT_COLS];
        same = coco3_text_row(&g.m, r, row, sizeof row) && !strcmp(row, s_text[r]);
        if (!same) printf("  row %u: \"%s\", the frame's \"%s\"\n", r, row, s_text[r]);
    }
    if (n != (unsigned)s_rows) printf("  %u rows, the frame's %d\n", n, s_rows);
    return same;
}

static const char *cpu_name(coco3_cpu_t c) { return c == COCO3_CPU_6309 ? "HD6309" : "MC6809E"; }

static int test_boot(void) {
    static const struct {
        disk_id_t   disk;
        coco3_cpu_t cpu;
        unsigned    ram_k;
        const char *banner;
        int         free_k;
        bool        asks_time;
    } cases[] = {
        { NOS9_6809, COCO3_CPU_6809, 512, "NitrOS-9/6809 Level 2 V3.3.0", 416, true },
        { NOS9_6309, COCO3_CPU_6309, 512, "NitrOS-9/6309 Level 2 V3.3.0", 424, true },
        { NOS9_6809, COCO3_CPU_6809, 128, "NitrOS-9/6809 Level 2 V3.3.0", 32, false },
        { NOS9_6309, COCO3_CPU_6309, 128, "NitrOS-9/6309 Level 2 V3.3.0", 40, true },
        { NOS9_6809, COCO3_CPU_6809, 2048, "NitrOS-9/6809 Level 2 V3.3.0", 1952, true },
        { NOS9_6309, COCO3_CPU_6309, 2048, "NitrOS-9/6309 Level 2 V3.3.0", 1960, true },
        { NOS9_6809, COCO3_CPU_6809, 1024, "NitrOS-9/6809 Level 2 V3.3.0", 928, true },
    };
    for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        if (!s_path[cases[i].disk][0]) continue;
        const char *what = cpu_name(cases[i].cpu);
        unsigned k = cases[i].ram_k;
        CHECK(load(cases[i].disk), "%s: the disk", what);
        bool ok = boot(k, cases[i].cpu, 90);
        CHECK(ok, "%s, %u KB: DOS boots NitrOS-9 to its shell", what, k);
        if (!ok) {
            dump();
            continue;
        }
        CHECK(screen_has(cases[i].banner), "%s, %u KB: the banner", what, k);
        CHECK(text_rows_agree(), "%s, %u KB: coco3_text_row and the frame differ", what, k);
        CHECK((s_date_field != 0) == cases[i].asks_time, "%s, %u KB: the startup asked the time: %s",
              what, k, s_date_field ? "yes" : "no");
        int free_k = mfree_k();
        CHECK(free_k == cases[i].free_k, "%s, %u KB: MFREE %dk, want %dk", what, k, free_k,
              cases[i].free_k);
        CHECK(shell("dir\r", 30) && screen_has("OS9Boot") && screen_has("CMDS"), "%s, %u KB: DIR",
              what, k);
    }

    /* The control: the 6309's kernel on the MC6809E. */
    if (s_path[NOS9_6309][0]) {
        CHECK(load(NOS9_6309), "the 6309's disk");
        CHECK(!boot(512, COCO3_CPU_6809, 60) && !screen_has("Shell+"),
              "control: the 6309's NitrOS-9 reached its shell on the MC6809E");
    }
    return 0;
}

/* The date typed at boot, then DATE -T a minute of fields on: the time as
 * the clock has it against the fields run since, at sixty a second. */
static int test_clock(disk_id_t id, coco3_cpu_t cpu) {
    const char *what = cpu_name(cpu);
    CHECK(load(id) && boot(512, cpu, 90), "%s clock: boot", what);
    CHECK(s_date_field != 0 && screen_has("December 05, 2026  12:00:00"), "%s clock: the date taken",
          what);
    guest3_fields(&g, 3600);
    uint32_t since = g.m.fields - s_date_field;
    CHECK(shell("date -t\r", 30), "%s clock: DATE -T", what);
    const char *at = strstr(last_with("2026  "), "2026  ");
    int hh = -1, mm = -1, ss = -1;
    if (at) sscanf(at + 6, "%d:%d:%d", &hh, &mm, &ss);
    int secs = hh == 12 ? mm * 60 + ss : -1000;
    /* Typing DATE -T and its answer take a few fields past `since`. */
    int want = (int)(since / 60u);
    CHECK(secs >= want && secs <= want + 2, "%s clock: %d s after %u fields (%d s)", what, secs,
          since, want);
    return 0;
}

/* FORMAT /D1 onto the empty disk, COPY, LIST, FREE and DIR of /D1. */
static int test_disk(void) {
    CHECK(load(NOS9_6809) && boot(512, COCO3_CPU_6809, 90), "disk: boot");
    CHECK(shell("tmode pau=0\r", 30) && !screen_has("ERROR"), "disk: TMODE -PAUSE");
    CHECK(shell("format /d1 r \"m9\"\r", 300) && screen_has("Number of surfaces: 2") &&
          !screen_has("ERROR"), "disk: FORMAT /D1");
    CHECK(s_d1.len == 2u + 2u * 40u * 4608u && s_d1.g.header == 2 && s_d1.g.sides == 2 &&
          s_d1.g.tracks == 40, "disk: the new disk two-sided, %u bytes", s_d1.len);
    CHECK(shell("copy /d0/startup /d1/startup\r", 60) && !screen_has("ERROR"), "disk: COPY");
    CHECK(shell("list /d1/startup\r", 30) && screen_has("echo * Welcome to NitrOS-9 Level 2 *"),
          "disk: LIST of the copy");
    CHECK(shell("free /d1\r", 30) && screen_has("\"m9\"") && screen_has("Capacity: 1,440 sectors"),
          "disk: FREE /D1");
    CHECK(shell("dir /d1\r", 30) && screen_has("startup"), "disk: DIR /D1");
    jvc_geom_t again;
    CHECK(jvc_parse(s_d1.img, s_d1.len, s_d1.len, &again) == NULL && again.sides == 2 &&
          again.tracks == 40, "disk: the new disk reads back two-sided");
    return 0;
}

/* Eight processes in the background and fourteen utilities loaded, then
 * IDENT -S -M over each module in memory. */
static int test_memory(disk_id_t id, coco3_cpu_t cpu, unsigned ram_k) {
    const char *what = cpu_name(cpu);
    CHECK(load(id) && boot(ram_k, cpu, 90), "%s memory, %u KB: boot", what, ram_k);
    CHECK(shell("tmode pau=0\r", 30), "%s memory: TMODE -PAUSE", what);
    int before = mfree_k();
    /* Past 512 KB, each sleeper takes 56k, 448k in all, more than the
     * first 512 KB has free: the modules loaded after must go above it. */
    const char *sleep = ram_k > 512u ? "sleep 30000 #56k&\r" : "sleep 30000&\r";
    for (int i = 0; i < 8; i++)
        CHECK(shell(sleep, 30) && !screen_has("ERROR"), "%s memory: SLEEP in the background",
              what);
    static const char *mods[] = { "asm", "dcheck", "ded", "disasm", "debug", "backup", "cobbler",
                                  "binex", "devs", "dirsort", "dmem", "cmp", "format", "ident" };
    char line[128];
    for (unsigned i = 0; i < sizeof mods / sizeof mods[0]; i++) {
        snprintf(line, sizeof line, "load %s\r", mods[i]);
        CHECK(shell(line, 60) && !screen_has("ERROR"), "%s memory: LOAD %s", what, mods[i]);
    }
    int busy = mfree_k();
    CHECK(before > 0 && busy > 0 && before - busy >= 96,
          "%s memory: MFREE %dk before, %dk with the processes and modules", what, before, busy);
    /* The blocks above 128 KB, or past 512 KB with the extension, that
     * hold anything: not all one byte. */
    unsigned used_high = 0, lo = ram_k > 512u ? 64u : 16u;
    for (unsigned b = lo; b < ram_k / 8u; b++) {
        const uint8_t *p = g.ram + (size_t)b * COCO3_BANK_SIZE;
        bool flat = true;
        for (unsigned i = 1; i < COCO3_BANK_SIZE && flat; i++) flat = p[i] == p[0];
        used_high += !flat;
    }
    CHECK(used_high >= 16, "%s memory, %u KB: %u blocks above %u KB hold anything", what, ram_k,
          used_high, lo * 8u);
    unsigned bad = 0;
    for (unsigned i = 0; i < sizeof mods / sizeof mods[0]; i++) {
        snprintf(line, sizeof line, "ident -s -m %s\r", mods[i]);
        bool ok = shell(line, 30);
        /* "   10 $11 $6560F9 . Asm": the size in blocks, the type and
         * language, the CRC and whether it checks, the name. */
        const char *out = last_with(" $");
        const char *name = strrchr(out, ' ');
        if (!ok || !strstr(out, " . ") || !name || !same_name(name + 1, mods[i])) {
            printf("  %s: IDENT says \"%s\"\n", mods[i], out);
            bad++;
        }
    }
    CHECK(bad == 0, "%s memory: %u modules with a bad CRC, or not found", what, bad);
    return 0;
}

/* A line typed at OS-9's shell, each '_' as OS-9's keyboard takes it,
 * CLEAR and '-' (CC3IO's key table), so Ctrl and '-' on the PicoCalc,
 * whose Ctrl is CLEAR; SHIFT and the up arrow, which Color BASIC takes
 * for '_', is another code to OS-9. pico-coco's os9_type. */
static void os9_type(const char *line) {
    char seg[256];
    while (*line) {
        size_t n = strcspn(line, "_");
        if (n) {
            snprintf(seg, sizeof seg, "%.*s", (int)n, line);
            guest3_type(&g, seg);
            line += n;
        }
        if (*line == '_') {
            keymatrix_event(&g.k, KEY_EV_PRESSED, PICOCALC_KEY_CTRL);
            keymatrix_event(&g.k, KEY_EV_PRESSED, '-');
            keymatrix_event(&g.k, KEY_EV_RELEASED, '-');
            keymatrix_event(&g.k, KEY_EV_RELEASED, PICOCALC_KEY_CTRL);
            guest3_fields(&g, 20);
            line++;
        }
    }
}

/* A session on /T2: false if the modules do not load; *sent and *heard
 * whether ECHO's line reached the host and LIST read the host's line.
 *
 * The pipe device is attached first, its storage holding RAM in the
 * system map's top free slot. Without it NitrOS-9 3.3.0 refuses /T2's
 * attach with error 207, as a CoCo 3 would: IOMan links the loaded
 * modules' block into that slot, whose pages the system's page map
 * still shows free (3.3.0's F$SRqMem no longer marks them from the DAT
 * image: fsrqmem.asm's IFEQ 1), so the driver's storage, taken from the
 * top down, lands there, and F$AllImg finds a module's block, not RAM,
 * and fails (fallimg.asm). Seen in the system DAT image and block map at
 * each call, 2026-12-06: slot 3 block $0C marked $03 when it failed, and
 * with the pipe's storage in slot 3, the modules in slot 2 and the
 * driver's storage in slot 4. The driver and descriptor are merged and
 * loaded as one, one block; the shell types in lower case. */
static bool rs232_session(bool *sent, bool *heard) {
    s_tx_n = 0;
    s_tx[0] = 0;
    s_rx = NULL;
    *sent = *heard = false;
    if (!shell("iniz pipe\r", 30) || screen_has("ERROR")) return false;
    os9_type("merge /d0/nitros9/6809l2/modules/scf/sc6551.dr "
             "/d0/nitros9/6809l2/modules/scf/t2_sc6551.dd >/d0/rs232\r");
    if (!prompt(60) || screen_has("ERROR")) {
        printf("rs232: MERGE failed\n");
        dump();
        return false;
    }
    /* MERGE's file is not executable, which LOAD wants. */
    if (!shell("attr /d0/rs232 e pe\r", 30) || !shell("load /d0/rs232\r", 30) ||
        screen_has("ERROR")) {
        printf("rs232: LOAD failed\n");
        dump();
        return false;
    }
    /* A line out. */
    *sent = shell("echo hello from os9>/t2\r", 30) && strstr(s_tx, "hello from os9\r") != NULL;
    if (!*sent) {
        printf("rs232: the host got \"%s\"\n", s_tx);
        dump();
    }
    /* A line in, and ESC, OS-9's end of file, for LIST: sent once /T2 is
     * open, its DTR on; before, the 6551's receiver is off and the line
     * lost (acia6551.h). */
    guest3_type(&g, "list /t2\r");
    for (int f = 0; f < 600 && !(coco3_serial(&g.m)->command & ACIA_CMD_DTR); f++)
        guest3_fields(&g, 1);
    s_rx = "PICOCALC SAYS HI\r\x1b";
    *heard = prompt(20) && screen_has("PICOCALC SAYS HI");
    return true;
}

static int test_rs232(void) {
    bool sent, heard;
    s_rs232_slot = 0;
    CHECK(load(NOS9_6809_80D) && boot(512, COCO3_CPU_6809, 90),
          "RS-232: the 80-track disk boots from a Multi-Pak");
    CHECK(shell("tmode pau=0\r", 30), "RS-232: TMODE");
    CHECK(rs232_session(&sent, &heard), "RS-232: the modules load");
    CHECK(sent, "RS-232: ECHO >/T2 did not reach the host");
    if (!heard) dump();
    CHECK(heard, "RS-232: LIST /T2 did not read the host's line");
    s_rs232_slot = 1;
    CHECK(load(NOS9_6809_80D) && boot(512, COCO3_CPU_6809, 90), "RS-232 control: it boots");
    CHECK(shell("tmode pau=0\r", 30), "RS-232 control: TMODE");
    CHECK(rs232_session(&sent, &heard), "RS-232 control: the modules load");
    CHECK(!heard, "RS-232 control: the pak in slot 2, its CART not passed, was heard");
    s_rs232_slot = -1;
    return 0;
}

int main(void) {
    const char *dir;
    s_rom = guest3_find_rom(&dir);
    s_disk_rom = guest3_find_disk_rom();
    const char *disks = getenv("PICO_COCO3_DISKS");
    find_disks(disks && *disks ? disks : dir);
    bool all = true;
    for (unsigned k = 0; k < DISK_COUNT; k++)
        if (!s_path[k][0]) {
            printf("no %s (sha1 %s): tools/fetch-os9.sh\n", s_known[k].name, s_known[k].sha1);
            all = false;
        }
    if (!s_rom || !s_disk_rom || !all) {
        printf("SKIP: NitrOS-9 needs Super Extended Color BASIC, disk11 and both disks in %s\n",
               dir);
        return TEST_SKIP_CODE;
    }
    /* OS9_ONLY_RS232 runs the RS-232 session alone, while working on it. */
    if (getenv("OS9_ONLY_RS232")) {
        if (test_rs232()) return 1;
        TEST_DONE();
    }
    if (test_boot()) return 1;
    CHECK(s_basic_agrees, "Disk BASIC's screen: coco3_text_row and the frame differ");
    CHECK(s_width40_agrees, "WIDTH 40 at 199 lines: coco3_text_row and the frame differ");
    if (test_clock(NOS9_6809, COCO3_CPU_6809)) return 1;
    if (test_clock(NOS9_6309, COCO3_CPU_6309)) return 1;
    if (test_disk()) return 1;
    if (test_memory(NOS9_6809, COCO3_CPU_6809, 512)) return 1;
    if (test_memory(NOS9_6309, COCO3_CPU_6309, 512)) return 1;
    if (test_memory(NOS9_6809, COCO3_CPU_6809, 2048)) return 1;
    if (test_memory(NOS9_6309, COCO3_CPU_6309, 2048)) return 1;
    if (test_rs232()) return 1;
    host_disk_free(&s_d0);
    host_disk_free(&s_d1);
    TEST_DONE();
}
