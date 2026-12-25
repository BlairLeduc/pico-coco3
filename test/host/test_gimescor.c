/* test_gimescor.c — Luc Dion's GIMESCOR V0.5 (2026), which times the CPU,
 * the GIME and the PIAs and scores a machine against results taken from
 * real CoCo 3s, one with a 1986 GIME and one with a 1987 (design.md §7).
 *
 *   test_gimescor 1987    its full test: every point there is, in each
 *   test_gimescor 1986    of its two parts, against the GIME fitted
 *   test_gimescor xroar   the control: where this core leaves XRoar's
 *                         model for the real machine's (xroar_clock) put
 *                         back, points are lost
 *
 * Needs the disk, which the tree does not ship (D10): found by SHA-1 in
 * PICO_COCO3_DISKS if that is set, else in roms/, whatever it is called.
 * The test skips without it or the ROMs. A skip is not a pass.
 */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "disk_util.h"
#include "guest3.h"
#include "sha1.h"
#include "test_util.h"

#define DISK_SHA1 "2d53dfac8226675d48af43dc6d9f0f1628e941dd"

/* The full test takes about six minutes of the guest's time. */
#define FULL_FIELDS (60 * 60 * 10)

static guest3_t g;
static host_disk_t d;
static host_disk_t *drives[COCO3_DISK_DRIVES];

static void serve(guest3_t *q) { host_disk_serve(&q->m, drives); }

static bool find_disk(const char *dir) {
    DIR *dp = opendir(dir);
    if (!dp) return false;
    bool found = false;
    struct dirent *e;
    while (!found && (e = readdir(dp)) != NULL) {
        if (e->d_name[0] == '.') continue;
        char path[2048], hex[2 * SHA1_DIGEST_LEN + 1];
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        FILE *f = fopen(path, "rb");
        if (!f) continue;
        static uint8_t buf[1u << 20];
        size_t n = fread(buf, 1, sizeof buf, f);
        fclose(f);
        uint8_t dg[SHA1_DIGEST_LEN];
        sha1(buf, n, dg);
        for (unsigned i = 0; i < SHA1_DIGEST_LEN; i++) snprintf(hex + 2 * i, 3, "%02x", dg[i]);
        found = !strcmp(hex, DISK_SHA1) && !host_disk_load(&d, path);
    }
    closedir(dp);
    return found;
}

static const char *row_with(const char *s) {
    for (int r = 0; r < 16; r++) {
        const char *t = guest3_row(&g.m, r);
        if (strstr(t, s)) return t;
    }
    return NULL;
}

static bool wait_for(const char *s, int fields) {
    while (fields-- > 0) {
        guest3_fields(&g, 1);
        if (row_with(s)) return true;
    }
    printf("never saw \"%s\"; the screen:\n", s);
    for (int r = 0; r < 16; r++) printf("|%s|\n", guest3_row(&g.m, r));
    return false;
}

/* The row "NAME got / of". */
static bool score(const char *name, unsigned *got, unsigned *of) {
    *got = *of = 0;
    for (int r = 0; r < 16; r++) {
        const char *t = guest3_row(&g.m, r);
        const char *p = strstr(t, name), *n = p ? strpbrk(p, "0123456789") : NULL;
        if (n && sscanf(n, "%u / %u", got, of) == 2) return true;
    }
    return false;
}

int main(int argc, char **argv) {
    const char *what = argc > 1 ? argv[1] : "1987", *dir;
    const uint8_t *rom = guest3_find_rom(&dir), *dos = guest3_find_disk_rom();
    if (!rom || !dos) { printf("skip: no ROMs in %s\n", dir); return 77; }
    const char *disks = getenv("PICO_COCO3_DISKS");
    if (!find_disk(disks ? disks : dir)) {
        printf("skip: no GIMESCOR V0.5 (SHA-1 " DISK_SHA1 ") in %s\n", disks ? disks : dir);
        return 77;
    }
    guest3_build_disk(&g, 512, COCO3_CPU_6809, rom, dos);
    if (!strcmp(what, "1986")) {
        g.m.cfg.gime = COCO3_GIME_1986;
        coco3_power_on(&g.m);
    }
    bool control = !strcmp(what, "xroar");
    g.m.xroar_clock = control;
    g.after_field = serve;
    drives[0] = &d;
    host_disk_insert(&g.m, 0, &d);
    CHECK(guest3_boot(&g, 600), "no OK");
    guest3_fields(&g, 5);
    guest3_type(&g, "RUN\"GO\"\r");
    CHECK(wait_for("0 QUIT", 6000), "no menu");
    guest3_fields(&g, 60);
    CHECK(row_with(control || !strcmp(what, "1987") ? "GIME 1987" : "GIME 1986") != NULL,
          "it did not take the GIME for a %s", what);
    guest3_type(&g, "2");
    CHECK(wait_for("PRESS A KEY FOR", FULL_FIELDS), "no result");
    guest3_fields(&g, 30);

    static const char *const name[] = { "CPU ", "GIME ", "TOTAL" };
    unsigned got[3], of[3];
    for (unsigned i = 0; i < 3u; i++) {
        CHECK(score(name[i], &got[i], &of[i]), "no score for %s", name[i]);
        printf("%s: %s %u / %u\n", what, name[i], got[i], of[i]);
    }
    CHECK(of[2] == 2576u && of[0] + of[1] == of[2], "scored out of %u", of[2]);
    if (control) {
        CHECK(got[2] < of[2], "XRoar's model loses nothing, so the test shows nothing");
    } else {
        for (unsigned i = 0; i < 3u; i++)
            CHECK(got[i] == of[i], "%s: %u of %u", name[i], got[i], of[i]);
    }
    TEST_DONE();
}
