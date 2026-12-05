/* dskio.c — disk images on the card (dskio.h), pico-coco's cut to M7
 * (design.md §6 M7), which had it from pico-oric's discio.c. */

#include "dskio.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "pico/time.h"

#include "ff.h"

#include "log.h"
#include "mfmdisk.h"
#include "rsdos.h"
#include "storage.h"

static FIL s_file;

static struct {
    char       path[COCO3_PATH_MAX];
    uint32_t   size;
    jvc_geom_t geom;
    bool       protect;
} s_drive[COCO3_DISK_DRIVES];

/* Counted on core 1, read by core 0's heartbeat. */
static volatile uint32_t s_got, s_put, s_lost;

/* One side of a track's sectors, in transit between the file and the
 * controller's raw track (mfmdisk.h). */
static uint8_t s_data[COCO3_DISK_TRACK_DATA_MAX];

static bool serve_mounted(coco3_t *m, bool mounted, uint32_t t0, uint32_t *us);

/* Put back what the drive has written, and drop its request. */
static void settle_drive(coco3_t *m, unsigned drive) {
    if (!m) return;
    coco3_disk_flush(m);
    const wd_req_t *r = coco3_disk_request(m);
    if (r && ((r->put && r->put_drive == drive) || (r->get && r->drive == drive))) {
        uint32_t us;
        (void)serve_mounted(m, true, time_us_32(), &us);
    }
}

/* A bare name is in DSKIO_DIR, as the settings file writes it. */
static void full_path(const char *path, char out[COCO3_PATH_MAX]) {
    if (path[0] == '/') snprintf(out, COCO3_PATH_MAX, "%s", path);
    else snprintf(out, COCO3_PATH_MAX, "%s/%s", DSKIO_DIR, path);
}

/* The header, or OS-9's LSN0 where there is none (jvc.h). */
static const char *probe(const char *path, uint32_t *size, jvc_geom_t *g, bool *protect) {
    static FILINFO fi;
    if (f_stat(path, &fi) != FR_OK) return "NOT ON THE CARD";
    if (fi.fattrib & AM_DIR) return "A FOLDER";
    UINT got = 0;
    if (f_open(&s_file, path, FA_READ) != FR_OK) return "CANNOT OPEN";
    FRESULT fr = f_read(&s_file, s_data, JVC_HEAD_LEN, &got);
    f_close(&s_file);
    if (fr != FR_OK) return "CANNOT READ";
    const char *why = jvc_parse(s_data, got, (uint32_t)fi.fsize, g);
    if (why) return why;
    *size = (uint32_t)fi.fsize;
    *protect = (fi.fattrib & AM_RDO) != 0;
    return NULL;
}

const char *dskio_insert(coco3_t *m, unsigned drive, const char *path) {
    if (drive >= COCO3_DISK_DRIVES) return "NO SUCH DRIVE";
    settle_drive(m, drive);
    s_drive[drive].path[0] = 0;
    s_drive[drive].protect = false;
    if (m) coco3_disk_eject(m, drive);
    if (!path || !path[0]) return NULL;
    /* A bare name takes DSKIO_DIR and a slash in front (full_path). */
    size_t room = path[0] == '/' ? COCO3_PATH_MAX : COCO3_PATH_MAX - sizeof DSKIO_DIR;
    if (strlen(path) >= room) return "NAME TOO LONG";

    char full[COCO3_PATH_MAX];
    full_path(path, full);
    /* A disk is in one drive at a time: two would each hold a track of
     * the same file. */
    for (unsigned d = 0; d < COCO3_DISK_DRIVES; d++)
        if (d != drive && strcasecmp(s_drive[d].path, full) == 0) return "IN ANOTHER DRIVE";
    const char *why = probe(full, &s_drive[drive].size, &s_drive[drive].geom, &s_drive[drive].protect);
    if (why) return why;
    strcpy(s_drive[drive].path, full);
    if (m) coco3_disk_insert(m, drive, s_drive[drive].protect);
    const jvc_geom_t *g = &s_drive[drive].geom;
    log_core1("  disk         : drive %u: %s, %u track%s, %u side%s of %u x %u bytes%s%s\n", drive, full,
              g->tracks, g->tracks == 1 ? "" : "s", g->sides, g->sides > 1 ? "s" : "", g->lay.count,
              mfm_size(g->lay.n), g->os9 ? ", OS-9's LSN0" : "",
              s_drive[drive].protect ? ", write-protected" : "");
    return NULL;
}

void dskio_flush(coco3_t *m) {
    coco3_disk_flush(m);
    if (coco3_disk_request(m)) {
        uint32_t us;
        (void)serve_mounted(m, true, time_us_32(), &us);
    }
}

const char *dskio_inserted(unsigned drive) {
    return drive < COCO3_DISK_DRIVES ? s_drive[drive].path : "";
}

bool dskio_protected(unsigned drive) {
    return drive < COCO3_DISK_DRIVES && s_drive[drive].path[0] && s_drive[drive].protect;
}

void dskio_attach(coco3_t *m) {
    if (!coco3_disk_fdc(m)) return;
    for (unsigned d = 0; d < COCO3_DISK_DRIVES; d++)
        if (s_drive[d].path[0]) coco3_disk_insert(m, d, s_drive[d].protect);
}

uint32_t dskio_tracks(bool written) {
    return written ? s_put : s_got;
}

uint32_t dskio_lost(void) {
    return s_lost;
}

/* Side h of track c of the drive's image into the controller's track. */
static bool get_track(unsigned drive, unsigned h, unsigned c, uint8_t *trk) {
    if (drive >= COCO3_DISK_DRIVES || !s_drive[drive].path[0]) return false;
    const jvc_geom_t *g = &s_drive[drive].geom;
    if (c >= g->tracks || h >= g->sides) {
        memset(trk, MFM_UNFORMATTED, COCO3_DISK_TRACK_LEN);
        return true;
    }
    uint32_t at = jvc_offset(g, c, h), n = jvc_side_bytes(g);
    uint32_t have = s_drive[drive].size > at ? s_drive[drive].size - at : 0u;
    if (have > n) have = n;
    if (f_open(&s_file, s_drive[drive].path, FA_READ) != FR_OK) return false;
    UINT done = 0;
    bool ok = f_lseek(&s_file, at) == FR_OK && f_read(&s_file, s_data, have, &done) == FR_OK &&
              done == have;
    ok = f_close(&s_file) == FR_OK && ok;
    if (ok) mfm_build_track(trk, g->lay, (uint8_t)c, (uint8_t)h, s_data, have);
    return ok;
}

/* Zeros from the file's end to `to`, a piece at a time. */
static bool grow(uint32_t from, uint32_t to) {
    static const uint8_t zero[512];
    if (f_lseek(&s_file, from) != FR_OK) return false;
    while (from < to) {
        UINT n = to - from < sizeof zero ? (UINT)(to - from) : (UINT)sizeof zero, put = 0;
        if (f_write(&s_file, zero, n, &put) != FR_OK || put != n) return false;
        from += n;
    }
    return true;
}

/* A one-sided image made two-sided, its second side written (jvc.h):
 * from the last track to the first, each track's side moved to its new
 * place, which is never before its old one, and zeros after it for the
 * second side; then the header. The file open read-write. */
static bool widen(unsigned drive) {
    jvc_geom_t *g = &s_drive[drive].geom, w = jvc_two_sided(g);
    uint32_t n = jvc_side_bytes(g), size = s_drive[drive].size;
    uint32_t t0 = time_us_32();
    bool ok = true;
    for (unsigned c = g->tracks; ok && c-- > 0;) {
        uint32_t at = jvc_offset(g, c, 0), have = size > at ? size - at : 0u;
        if (have > n) have = n;
        UINT done = 0;
        ok = f_lseek(&s_file, at) == FR_OK && f_read(&s_file, s_data, have, &done) == FR_OK &&
             done == have;
        memset(s_data + have, 0, n - have);
        ok = ok && f_lseek(&s_file, jvc_offset(&w, c, 0)) == FR_OK &&
             f_write(&s_file, s_data, n, &done) == FR_OK && done == n;
        memset(s_data, 0, n);
        ok = ok && f_write(&s_file, s_data, n, &done) == FR_OK && done == n;
    }
    if (ok && w.header) {
        uint8_t hdr[JVC_HEADER_MAX];
        UINT done = 0;
        jvc_header(hdr, &w);
        ok = f_lseek(&s_file, 0) == FR_OK && f_write(&s_file, hdr, w.header, &done) == FR_OK &&
             done == w.header;
    }
    if (!ok) return false;
    *g = w;
    s_drive[drive].size = (uint32_t)f_size(&s_file);
    (void)jvc_resize(g, s_drive[drive].size);
    log_core1("  disk         : drive %u: now two-sided, %u tracks, %lu us\n", drive, g->tracks,
              (unsigned long)(time_us_32() - t0));
    return true;
}

/* The sectors of a written track back into the image: the whole side in
 * one write when every sector is there, otherwise each one found. The
 * file grows to the track, the tracks before it filled with zeros. */
static bool put_track(unsigned drive, unsigned h, unsigned c, const uint8_t *trk) {
    if (drive >= COCO3_DISK_DRIVES || !s_drive[drive].path[0] || s_drive[drive].protect) return false;
    jvc_geom_t *g = &s_drive[drive].geom;
    bool got[COCO3_DISK_SECTORS_MAX];
    unsigned found = h < 2u ? mfm_extract_track(trk, g->lay, s_data, got) : 0u;
    if (found == 0) {
        s_lost++;
        log_core1("  disk         : drive %u side %u track %u: no sector the image can keep\n",
                  drive, h, c);
        return true;   /* the card did not fail: the image has no room for it */
    }
    uint32_t at = jvc_offset(g, c, h), size = mfm_size(g->lay.n), n = jvc_side_bytes(g);
    if (f_open(&s_file, s_drive[drive].path, FA_READ | FA_WRITE) != FR_OK) return false;
    bool ok = true;
    if (h >= g->sides) {
        /* widen uses s_data: the sectors found are taken again after. */
        ok = widen(drive);
        (void)mfm_extract_track(trk, g->lay, s_data, got);
        at = jvc_offset(g, c, h);
    }
    if (ok && s_drive[drive].size < at) ok = grow(s_drive[drive].size, at);
    UINT done = 0;
    if (ok && found == g->lay.count) {
        ok = f_lseek(&s_file, at) == FR_OK && f_write(&s_file, s_data, n, &done) == FR_OK && done == n;
    } else {
        for (unsigned i = 0; ok && i < g->lay.count; i++) {
            if (!got[i]) continue;
            /* A sector past the file's end grows it to the sector: the
             * ones before it within the side are zeros, as an image cut
             * short reads (jvc.h). */
            uint32_t s_at = at + i * size;
            if (s_drive[drive].size < s_at && s_at > at) ok = grow(f_size(&s_file), s_at);
            ok = ok && f_lseek(&s_file, s_at) == FR_OK &&
                 f_write(&s_file, s_data + i * size, size, &done) == FR_OK && done == size;
        }
    }
    uint32_t len = (uint32_t)f_size(&s_file);
    ok = f_close(&s_file) == FR_OK && ok;
    if (len != s_drive[drive].size) {
        s_drive[drive].size = len;
        (void)jvc_resize(g, len);
    }
    if (found < g->lay.count)
        log_core1("  disk         : drive %u side %u track %u: %u of %u sectors kept\n", drive, h, c,
                  found, g->lay.count);
    return ok;
}

bool dskio_serve(coco3_t *m, uint32_t *us) {
    *us = 0;
    if (!coco3_disk_request(m)) return true;
    uint32_t t0 = time_us_32();
    bool mounted = storage_mount() == 0;
    bool ok = serve_mounted(m, mounted, t0, us);
    if (mounted) storage_unmount();
    return ok;
}

/* The request, with the card mounted or not: without, it fails. */
static bool serve_mounted(coco3_t *m, bool mounted, uint32_t t0, uint32_t *us) {
    wd_req_t q = *coco3_disk_request(m);
    uint8_t *buf = coco3_disk_fdc(m)->buf;
    bool ok = mounted;
    if (ok && q.put) {
        ok = put_track(q.put_drive, q.put_side, q.put_cyl, buf);
        if (ok) s_put++;
    }
    if (ok && q.get) {
        ok = get_track(q.drive, q.side, q.cyl, buf);
        if (ok) s_got++;
    }
    *us = time_us_32() - t0;
    char put[24] = "", get[24] = "";
    if (q.put) snprintf(put, sizeof put, "put %u.%u:%u ", q.put_drive, q.put_side, q.put_cyl);
    if (q.get) snprintf(get, sizeof get, "get %u.%u:%u ", q.drive, q.side, q.cyl);
    log_core1("  disk         : %s%s%s, %lu us\n", put, get, ok ? "ok" : "FAILED", (unsigned long)*us);
    coco3_disk_served(m, ok);
    return ok;
}

/* ---- the boot's disks ---------------------------------------------------- */

/* The line's value for `key` ("key = value", a '#' at the start or after
 * a space beginning a comment), or NULL. pico-coco's rule (its
 * settings.c), for these keys alone until the settings come (M8). */
static char *value_of(char *line, const char *key) {
    for (char *p = line; *p; p++)
        if (*p == '#' && (p == line || p[-1] == ' ' || p[-1] == '\t')) {
            *p = 0;
            break;
        }
    char *s = line;
    while (*s == ' ' || *s == '\t') s++;
    size_t k = strlen(key);
    if (strncasecmp(s, key, k) != 0) return NULL;
    s += k;
    while (*s == ' ' || *s == '\t') s++;
    if (*s != '=') return NULL;
    s++;
    while (*s == ' ' || *s == '\t') s++;
    char *e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n')) *--e = 0;
    return s;
}

/* The file is read whole: a settings file is a few lines (pico-coco's
 * is under a kilobyte); a longer one is read to here. */
#define INI_MAX 2048u

unsigned dskio_boot(void) {
    static const char *const keys[COCO3_DISK_DRIVES] = {
        "boot_disk", "boot_disk1", "boot_disk2", "boot_disk3",
    };
    static char text[INI_MAX + 1u];
    static char want[COCO3_DISK_DRIVES][COCO3_PATH_MAX];
    unsigned in = 0;
    UINT got = 0;
    if (f_open(&s_file, DSKIO_INI, FA_READ) != FR_OK) {
        log_core1("  disk         : no %s, no disk in a drive\n", DSKIO_INI);
        return 0;
    }
    bool ok = f_read(&s_file, text, INI_MAX, &got) == FR_OK;
    f_close(&s_file);
    if (!ok) {
        log_core1("  disk         : %s could not be read\n", DSKIO_INI);
        return 0;
    }
    text[got] = 0;
    memset(want, 0, sizeof want);
    for (char *line = text; line && *line;) {
        char *next = strchr(line, '\n');
        if (next) *next++ = 0;
        for (unsigned d = 0; d < COCO3_DISK_DRIVES; d++) {
            /* boot_disk is a prefix of the others: value_of wants '='
             * after the key and its spaces, so only whole keys match. */
            static char copy[INI_MAX + 1u];
            snprintf(copy, sizeof copy, "%s", line);
            char *v = value_of(copy, keys[d]);
            if (v && *v) snprintf(want[d], sizeof want[d], "%s", v);
        }
        line = next;
    }
    for (unsigned d = 0; d < COCO3_DISK_DRIVES; d++) {
        if (!want[d][0]) continue;
        const char *why = dskio_insert(NULL, d, want[d]);
        if (why) log_core1("  disk         : drive %u: %s: %s\n", d, want[d], why);
        else in++;
    }
    return in;
}
