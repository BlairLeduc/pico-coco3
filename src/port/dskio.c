/* dskio.c — disk images on the card, held in the PSRAM (dskio.h),
 * pico-coco's cut to M7 (design.md §6 M7), which had it from pico-oric's
 * discio.c; the images in the PSRAM since M10. */

#include "dskio.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "hardware/sync.h"
#include "hardware/xip_cache.h"
#include "pico/platform.h"
#include "pico/time.h"

#include "ff.h"

#include "board.h"
#include "dskimg.h"
#include "carts.h"
#include "log.h"
#include "settingsio.h"
#include "mfmdisk.h"
#include "rsdos.h"
#include "sdc.h"
#include "storage.h"

/* The images' place in the PSRAM: after the guest's RAM, which M11 takes
 * to 2 MB, a slot a drive, each the longest image rounded up to 4 KB
 * (design.md §6 M10, M11). */
#define DSKIO_PSRAM_AT  0x200000u
#define DSKIO_SLOT      ((DSKIMG_ROOM + 4095u) & ~4095u)
#define DSKIO_SLOTS_END (DSKIO_PSRAM_AT + COCO3_DISK_DRIVES * DSKIO_SLOT)
/* Then the CoCo SDC's answers (sdc.h). */
#define DSKIO_END       (DSKIO_SLOTS_END + COCO3_SDC_FIFO)
_Static_assert(DSKIO_END <= CARTS_BANKS_AT, "the Games Master Cartridge's ROM is after them");

static FIL s_file;

static struct {
    char      path[COCO3_PATH_MAX];
    bool      protect;
    bool      hard;       /* a CoCo SDC's hard disk: its first tracks */
    dskimg_t  img;
} s_drive[COCO3_DISK_DRIVES];

/* The CoCo SDC's images still coming off the card (dskio.h), a piece a
 * bit. Core 1's, but that core 0 reads `on`, `have` and `failed`, and
 * writes the bytes it waits for, which only choose the next piece. */
#define PIECES ((DSKIMG_ROOM + DSKIO_PIECE - 1u) / DSKIO_PIECE)
static struct {
    volatile bool     on, failed;
    volatile uint8_t  have[(PIECES + 7u) / 8u];
    volatile uint32_t want_at, want_end;
    uint32_t          size, left, from;   /* bytes to hold, pieces to go  */
    uint32_t          whole, t0;
    WORD              date, time;         /* with whole, that it is still
                                             the same file               */
} s_load[SDC_DRIVES];
/* Whose file s_file has open for that, and under which mount; it is
 * closed for any other use of s_file. */
static int      s_load_open = -1;
static unsigned s_load_gen;
/* When the card may be tried again (dskio_sdc_load_later). */
static uint32_t s_load_at;
static bool     s_load_wait;

/* The first slot, past the cache; NULL without the PSRAM. */
static uint8_t *s_slots;

/* Counted where the work is done, read by core 0's heartbeat. */
static volatile uint32_t s_got, s_put, s_lost, s_failed, s_max_us;
static volatile uint32_t s_back, s_back_failed, s_backlog;

/* When the drives last served a track (core 0's), and when the card may
 * next be tried after it failed (core 1's; dskio_idle). */
static volatile uint32_t s_last_serve;
static uint32_t s_retry_at;
static bool     s_retry;

/* Between core 0 taking a written track into an image and core 1 copying
 * a piece of one out for the card. Taken without masking interrupts:
 * no handler takes it, and a one-sided image made two-sided holds it for
 * as long as the whole image takes to move. */
static spin_lock_t *s_lock;

static inline void lock(void) {
    spin_lock_unsafe_blocking(s_lock);
}

static inline void unlock(void) {
    spin_unlock_unsafe(s_lock);
}

/* A side of a track in transit between the image and the controller's
 * raw track (dskimg.h), on whichever core serves; and core 1's, between
 * the card and the PSRAM, which is slow to reach a byte at a time. */
static uint8_t s_serve[COCO3_DISK_TRACK_DATA_MAX];
static uint8_t s_data[COCO3_DISK_TRACK_DATA_MAX];

/* The card is read in pieces of whole sectors, which FatFs reads straight
 * into s_data. */
_Static_assert(DSKIO_PIECE <= sizeof s_data, "a piece fits");

static bool serve_request(coco3_t *m, uint32_t t0, uint32_t *us);

/* Each core's way to the log (log.h): serving is core 0's, but core 1's
 * while core 0 is parked (dskio_flush, dskio_insert). */
#define dlog(...) (get_core_num() ? log_core1(__VA_ARGS__) : log_printf(__VA_ARGS__))

/* With the lock held. */
static void count_backlog(void) {
    uint32_t n = 0;
    for (unsigned d = 0; d < COCO3_DISK_DRIVES; d++) n += s_drive[d].img.ndirty;
    s_backlog = n;
}

bool dskio_init(bool psram_ok, uint32_t psram_bytes) {
    s_slots = NULL;
    if (!s_lock) s_lock = spin_lock_init(spin_lock_claim_unused(true));
    if (!psram_ok || psram_bytes < DSKIO_END) return false;
    /* The check reached the whole PSRAM through the cache: no line of the
     * slots may stay there, clean or not, once they are reached past it
     * (hardware-notes.md §2.4, §9.3). */
    uintptr_t at = BOARD_PSRAM_BASE - XIP_BASE + DSKIO_PSRAM_AT;
    xip_cache_clean_range(at, DSKIO_END - DSKIO_PSRAM_AT);
    xip_cache_invalidate_range(at, DSKIO_END - DSKIO_PSRAM_AT);
    s_slots = (uint8_t *)(BOARD_PSRAM_NOCACHE + DSKIO_PSRAM_AT);
    return true;
}

/* ---- an image's pieces ---------------------------------------------------- */

static bool loading(unsigned drive) {
    return drive < SDC_DRIVES && s_load[drive].on;
}

static bool have(unsigned drive, uint32_t piece) {
    return (s_load[drive].have[piece >> 3] >> (piece & 7u)) & 1u;
}

static void load_close(void) {
    if (s_load_open >= 0 && s_load_gen == storage_generation()) (void)f_close(&s_file);
    s_load_open = -1;
}

/* The first piece of [at, end) not in yet, or PIECES. Either core's. */
static uint32_t missing(unsigned drive, uint32_t at, uint32_t end) {
    if (end > s_load[drive].size) end = s_load[drive].size;
    for (uint32_t p = at / DSKIO_PIECE; p * DSKIO_PIECE < end; p++)
        if (!have(drive, p)) return p;
    return PIECES;
}

/* The drive's file open in s_file: the one that was mounted, not another
 * of its name on another card. */
static bool load_open(unsigned drive) {
    static FILINFO fi;
    if (s_load_open == (int)drive && s_load_gen == storage_generation()) return true;
    load_close();
    const char *path = s_drive[drive].path;
    if (f_stat(path, &fi) != FR_OK || fi.fsize != s_load[drive].whole ||
        fi.fdate != s_load[drive].date || fi.ftime != s_load[drive].time ||
        f_open(&s_file, path, FA_READ) != FR_OK)
        return false;
    s_load_open = (int)drive;
    s_load_gen = storage_generation();
    return true;
}

/* A piece from s_file, open for the drive, into its slot. */
static bool load_piece(unsigned drive, uint32_t piece) {
    uint32_t at = piece * DSKIO_PIECE, left = s_load[drive].size - at;
    UINT n = left < DSKIO_PIECE ? (UINT)left : (UINT)DSKIO_PIECE, done = 0;
    if (f_lseek(&s_file, at) != FR_OK || f_read(&s_file, s_data, n, &done) != FR_OK || done != n)
        return false;
    memcpy(s_slots + drive * DSKIO_SLOT + at, s_data, n);
    __dmb();   /* there before core 0 is told */
    s_load[drive].have[piece >> 3] |= (uint8_t)(1u << (piece & 7u));
    s_load[drive].failed = false;
    if (--s_load[drive].left == 0) {
        load_close();
        __dmb();
        s_load[drive].on = false;
        log_core1("  disk         : drive %u: all %lu bytes in, %lu us after it was mounted\n", drive,
                  (unsigned long)s_load[drive].size, (unsigned long)(time_us_32() - s_load[drive].t0));
    }
    return true;
}

bool dskio_sdc_need(unsigned drive, uint32_t at, uint32_t len) {
    while (len && loading(drive)) {
        uint32_t p = missing(drive, at, at + len);
        if (p == PIECES) break;
        if (!load_open(drive) || !load_piece(drive, p)) {
            load_close();
            return false;
        }
    }
    return true;
}

bool dskio_sdc_loading(unsigned drive) {
    return loading(drive);
}

bool dskio_sdc_load_due(void) {
    if (!loading(0) && !loading(1)) return false;
    return !s_load_wait || (int32_t)(time_us_32() - s_load_at) >= 0;
}

bool dskio_sdc_load(void) {
    /* What core 0 waits for first, of either drive; then in order. */
    unsigned drive = SDC_DRIVES;
    uint32_t p = PIECES;
    for (unsigned d = 0; d < SDC_DRIVES && p == PIECES; d++)
        if (loading(d)) p = missing(d, s_load[d].want_at, s_load[d].want_end), drive = d;
    for (unsigned d = 0; d < SDC_DRIVES && p == PIECES; d++)
        if (loading(d)) p = missing(d, s_load[d].from, s_load[d].size), drive = d, s_load[d].from = p * DSKIO_PIECE;
    s_load_wait = false;
    return p == PIECES || dskio_sdc_need(drive, p * DSKIO_PIECE, 1u);
}

void dskio_sdc_load_later(void) {
    s_load_wait = true;
    s_load_at = time_us_32() + DSKIO_RETRY_US;
    for (unsigned d = 0; d < SDC_DRIVES; d++) s_load[d].failed = s_load[d].on;
    log_core1("  disk         : an image's rest cannot be read; again in %u s\n",
              (unsigned)(DSKIO_RETRY_US / 1000000u));
}

/* What a request needs of an image still coming: true if it is not in.
 * A track is a side's bytes; a write, all of it, or it could not go back
 * whole. */
static bool waits(unsigned drive, bool put, unsigned h, unsigned c) {
    if (!loading(drive)) return false;
    uint32_t at = 0, len = s_load[drive].size;
    if (!put) dskimg_side_at(&s_drive[drive].img, h, c, &at, &len);
    if (get_core_num() == 1) return !dskio_sdc_need(drive, at, len);
    if (missing(drive, at, at + len) == PIECES) {
        __dmb();   /* the bytes after the bit that says they are there */
        return false;
    }
    s_load[drive].want_at = at;
    s_load[drive].want_end = at + len;
    return true;
}

/* ---- the card ------------------------------------------------------------ */

/* Bytes [at, at + len) of the drive's image onto the file open in s_file,
 * from the file's end if that is before them (dskimg.h), each piece
 * copied out under the lock. Core 0 may make the image two-sided between
 * two pieces, moving every track: the bytes then written are wrong for
 * their place, but the move marked every part again (dskimg.c's widen),
 * so the whole file goes back once more after it. */
static bool put_piece(const dskimg_t *d, uint32_t at, uint32_t len) {
    uint32_t end = at + len, size = (uint32_t)f_size(&s_file);
    if (size < at) at = size;
    if (f_lseek(&s_file, at) != FR_OK) return false;
    while (at < end) {
        UINT n = end - at < sizeof s_data ? (UINT)(end - at) : (UINT)sizeof s_data, done = 0;
        lock();
        memcpy(s_data, d->data + at, n);
        unlock();
        if (f_write(&s_file, s_data, n, &done) != FR_OK || done != n) return false;
        at += n;
    }
    return true;
}

/* Up to `most` of the drive's changes put back on the card, which must
 * be mounted. False if the card failed, the rest left to go. */
static bool put_back(unsigned drive, unsigned most) {
    dskimg_t *d = &s_drive[drive].img;
    if (!d->ndirty) return true;
    uint32_t t0 = time_us_32();
    load_close();
    if (f_open(&s_file, s_drive[drive].path, FA_READ | FA_WRITE) != FR_OK) {
        s_back_failed++;
        log_core1("  disk         : drive %u: cannot open %s to put back %lu pieces\n", drive,
                  s_drive[drive].path, (unsigned long)d->ndirty);
        return false;
    }
    unsigned part, from = 0, n = 0;
    uint32_t at, len;
    bool ok = true;
    /* The parts this open wrote: put back again if the close fails, as
     * their last bytes may not have reached the card. */
    uint8_t sent[sizeof d->dirty] = { 0 };
    for (;;) {
        /* Clean before it goes: a write meanwhile marks it again. */
        lock();
        bool more = n < most && dskimg_next(d, from, &part, &at, &len);
        if (more) dskimg_clean(d, part);
        count_backlog();
        unlock();
        if (!more) break;
        if (!(ok = put_piece(d, at, len))) {
            lock();
            dskimg_mark(d, part);
            count_backlog();
            unlock();
            break;
        }
        sent[part >> 3] |= (uint8_t)(1u << (part & 7u));
        from = part + 1u;
        n++;
    }
    if (f_close(&s_file) != FR_OK) {
        lock();
        for (unsigned p = 0; p <= DSKIMG_HEAD; p++)
            if ((sent[p >> 3] >> (p & 7u)) & 1u) dskimg_mark(d, p);
        count_backlog();
        unlock();
        n = 0;
        ok = false;
    }
    s_back += n;
    if (!ok) s_back_failed++;
    log_core1("  disk         : drive %u: %u piece%s put back%s, %lu left, %lu us\n", drive, n,
              n == 1 ? "" : "s", ok ? "" : ", the card FAILED", (unsigned long)d->ndirty,
              (unsigned long)(time_us_32() - t0));
    return ok;
}

void dskio_idle(void) {
    if (!s_backlog) return;
    uint32_t now = time_us_32();
    if ((int32_t)(now - s_last_serve) < (int32_t)DSKIO_QUIET_US) return;
    if (s_retry && (int32_t)(now - s_retry_at) < 0) return;
    unsigned drive = 0;
    while (drive < COCO3_DISK_DRIVES && !s_drive[drive].img.ndirty) drive++;
    if (drive == COCO3_DISK_DRIVES) return;
    bool ok = storage_mount() == 0 && put_back(drive, DSKIO_PARTS_TURN);
    storage_unmount();
    s_retry = !ok;
    s_retry_at = now + DSKIO_RETRY_US;
}

/* Put back what the drive has written, the controller's track first, and
 * drop its request. False if the card failed, the changes still held. */
static bool settle_drive(coco3_t *m, unsigned drive) {
    if (m) {
        coco3_disk_flush(m);
        const wd_req_t *r = coco3_disk_request(m);
        if (r && ((r->put && r->put_drive == drive) || (r->get && r->drive == drive))) {
            uint32_t us;
            (void)serve_request(m, time_us_32(), &us);
        }
    }
    if (s_drive[drive].path[0] && !put_back(drive, DSKIMG_HEAD + 1u)) {
        log_core1("  disk         : drive %u: %lu pieces NOT put back on the card\n", drive,
                  (unsigned long)s_drive[drive].img.ndirty);
        return false;
    }
    return true;
}

/* Neither a directory nor macOS's AppleDouble "._" shadow of a file. */
static bool is_disk(const char *fname) {
    if (fname[0] == '.') return false;
    size_t n = strlen(fname);
    return n > 4 && (strcasecmp(fname + n - 4, ".dsk") == 0 || strcasecmp(fname + n - 4, ".jvc") == 0);
}

static bool list(const char *path, dirlist_t *l, bool disks) {
    DIR dir;
    static FILINFO fi;
    dirlist_clear(l);
    if (f_opendir(&dir, path) != FR_OK) return false;
    FRESULT fr;
    while ((fr = f_readdir(&dir, &fi)) == FR_OK && fi.fname[0]) {
        if (fi.fname[0] == '.' || (fi.fattrib & (AM_HID | AM_SYS))) continue;
        bool folder = (fi.fattrib & AM_DIR) != 0;
        if (!folder && (!disks || !is_disk(fi.fname))) continue;
        (void)dirlist_add(l, fi.fname,
                          (uint8_t)((folder ? DIRLIST_FOLDER : 0u) |
                                    ((fi.fattrib & AM_RDO) ? DIRLIST_RDONLY : 0u)),
                          (uint32_t)fi.fsize);
    }
    f_closedir(&dir);
    /* A read that fails part-way is not shown as the whole folder. */
    if (fr != FR_OK) {
        dirlist_clear(l);
        return false;
    }
    dirlist_sort(l);
    return true;
}

bool dskio_list(const char *path, dirlist_t *l) {
    return list(path, l, true);
}

bool dskio_folders(const char *path, dirlist_t *l) {
    return list(path, l, false);
}

/* A bare name is in DSKIO_DIR, as the settings file writes it. */
static void full_path(const char *path, char out[COCO3_PATH_MAX]) {
    if (path[0] == '/') snprintf(out, COCO3_PATH_MAX, "%s", path);
    else snprintf(out, COCO3_PATH_MAX, "%s/%s", DSKIO_DIR, path);
}

/* The file read whole into the drive's slot, its header or OS-9's LSN0
 * read for its shape (jvc.h); or, for the CoCo SDC, the first piece of
 * what it would hold of it, by its rules (dskimg.h), the rest to come. */
static const char *load(unsigned drive, const char *path, bool sdc, bool *protect) {
    static FILINFO fi;
    uint32_t t0 = time_us_32();
    if (f_stat(path, &fi) != FR_OK) return "NOT ON THE CARD";
    if (fi.fattrib & AM_DIR) return "A FOLDER";
    if (!sdc && fi.fsize > DSKIMG_MAX) return "TOO LARGE";
    if (!s_slots) return "NO PSRAM";
    uint32_t whole = (uint32_t)fi.fsize, size = whole;
    uint8_t *slot = s_slots + drive * DSKIO_SLOT;
    load_close();
    if (f_open(&s_file, path, FA_READ) != FR_OK) return "CANNOT OPEN";
    bool ok = true;
    if (sdc) {
        uint8_t head[4] = { 0 };
        UINT done;
        ok = f_read(&s_file, head, sizeof head, &done) == FR_OK && f_lseek(&s_file, 0) == FR_OK;
        size = dskimg_sdc_holds(head, whole);
        if (ok && whole && !size) {
            f_close(&s_file);
            return "TOO LARGE";
        }
    }
    uint32_t hold = size;
    if (sdc && size > DSKIO_PIECE) size = DSKIO_PIECE;
    for (uint32_t at = 0; ok && at < size;) {
        UINT n = size - at < DSKIO_PIECE ? (UINT)(size - at) : (UINT)DSKIO_PIECE, done = 0;
        ok = f_read(&s_file, s_data, n, &done) == FR_OK && done == n;
        if (ok) memcpy(slot + at, s_data, n);
        at += n;
    }
    f_close(&s_file);
    if (!ok) return "CANNOT READ";
    *protect = (fi.fattrib & AM_RDO) != 0;
    if (sdc) {
        bool own;
        const char *no = dskimg_open_sdc(&s_drive[drive].img, slot, whole, &own);
        if (no) return no;
        s_drive[drive].hard = whole > DSKIMG_MAX && !s_drive[drive].img.sdf;
        *protect |= own;
        if (hold > size) {
            memset(&s_load[drive], 0, sizeof s_load[drive]);
            s_load[drive].have[0] = 1u;
            s_load[drive].size = hold;
            s_load[drive].left = (hold - 1u) / DSKIO_PIECE;
            s_load[drive].whole = whole;
            s_load[drive].date = fi.fdate;
            s_load[drive].time = fi.ftime;
            s_load[drive].t0 = t0;
            s_load[drive].on = true;   /* core 0 sees no disk until its path */
            s_load_wait = false;
        }
        return NULL;
    }
    /* The head again, out of the slot: the first piece is long gone from
     * s_data when the file was longer than one. */
    uint32_t head = size < JVC_HEAD_LEN ? size : JVC_HEAD_LEN;
    memcpy(s_data, slot, head);
    jvc_geom_t g;
    const char *why = jvc_parse(s_data, head, size, &g);
    if (why) return why;
    dskimg_open(&s_drive[drive].img, slot, size, &g);
    return NULL;
}

static const char *insert(coco3_t *m, unsigned drive, const char *path, bool sdc) {
    if (drive >= COCO3_DISK_DRIVES) return "NO SUCH DRIVE";
    /* The disk in the drive stays in while its changes cannot go back:
     * taking it out would lose them. */
    if (!settle_drive(m, drive)) return "CARD FAILED: THE DISK STAYS IN";
    /* Under the lock, as core 0 may be serving when the CoCo SDC changes
     * a disk (put_track). */
    lock();
    s_drive[drive].path[0] = 0;
    s_drive[drive].protect = false;
    s_drive[drive].hard = false;
    memset(&s_drive[drive].img, 0, sizeof s_drive[drive].img);
    if (drive < SDC_DRIVES) s_load[drive].on = false;
    count_backlog();
    unlock();
    if (m) coco3_disk_eject(m, drive);
    if (!path || !path[0]) return NULL;
    /* A bare name takes DSKIO_DIR and a slash in front (full_path). */
    size_t room = path[0] == '/' ? COCO3_PATH_MAX : COCO3_PATH_MAX - sizeof DSKIO_DIR;
    if (strlen(path) >= room) return "NAME TOO LONG";

    char full[COCO3_PATH_MAX];
    full_path(path, full);
    /* A disk is in one drive at a time: two would each hold a copy of the
     * same file. */
    for (unsigned d = 0; d < COCO3_DISK_DRIVES; d++)
        if (d != drive && strcasecmp(s_drive[d].path, full) == 0) return "IN ANOTHER DRIVE";
    uint32_t t0 = time_us_32();
    bool protect = false;
    const char *why = load(drive, full, sdc, &protect);
    if (why) {
        memset(&s_drive[drive].img, 0, sizeof s_drive[drive].img);
        return why;
    }
    s_drive[drive].protect = protect;
    __dmb();   /* whole before core 0 can see it */
    strcpy(s_drive[drive].path, full);
    if (m) coco3_disk_insert(m, drive, protect);
    const jvc_geom_t *g = &s_drive[drive].img.geom;
    log_core1("  disk         : drive %u: %s, %u track%s, %u side%s of %u x %u bytes%s%s, "
              "read in %lu us\n", drive, full,
              g->tracks, g->tracks == 1 ? "" : "s", g->sides, g->sides > 1 ? "s" : "", g->lay.count,
              mfm_size(g->lay.n),
              s_drive[drive].img.sdf ? " (SDF)" : s_drive[drive].hard ? " of a hard disk" :
              g->os9 ? ", OS-9's LSN0" : "", protect ? ", write-protected" : "",
              (unsigned long)(time_us_32() - t0));
    return NULL;
}

const char *dskio_insert(coco3_t *m, unsigned drive, const char *path) {
    return insert(m, drive, path, false);
}

const char *dskio_sdc_insert(unsigned drive, const char *path) {
    return insert(NULL, drive, path, true);
}

void dskio_next_name(const char *dir, char out[COCO3_MEDIA_NAME_MAX + 1]) {
    char p[COCO3_PATH_MAX];
    static FILINFO fi;
    out[0] = 0;
    for (unsigned n = 1; n <= 99u; n++) {
        char name[16];
        snprintf(name, sizeof name, "DISK%02u.dsk", n);
        if (!dirlist_join(p, sizeof p, dir, name)) return;
        FRESULT fr = f_stat(p, &fi);
        if (fr == FR_OK) continue;
        if (fr == FR_NO_FILE) snprintf(out, COCO3_MEDIA_NAME_MAX + 1, "DISK%02u", n);
        return;
    }
}

const char *dskio_new(coco3_t *m, unsigned drive, const char *dir, const char *name) {
    if (drive >= COCO3_DISK_DRIVES) return "NO SUCH DRIVE";
    if (!dirlist_within(dir, DSKIO_DIR)) return "NOT IN " DSKIO_DIR;
    char p[COCO3_PATH_MAX], file[COCO3_MEDIA_NAME_MAX + 8];
    static FILINFO fi;
    (void)f_mkdir("/coco");
    (void)f_mkdir(DSKIO_DIR);
    snprintf(file, sizeof file, "%.*s.dsk", (int)COCO3_MEDIA_NAME_MAX, name);
    if (!dirlist_join(p, sizeof p, dir, file)) return "NAME TOO LONG";
    FRESULT fr = f_stat(p, &fi);
    if (fr == FR_OK) return "ALREADY THERE";
    if (fr != FR_NO_FILE) return "CARD ERROR";
    /* Empty, so nothing to write through a .new: the file is whole the
     * moment it exists. */
    load_close();
    if (f_open(&s_file, p, FA_WRITE | FA_CREATE_NEW) != FR_OK) return "CANNOT CREATE";
    if (f_close(&s_file) != FR_OK) {
        (void)f_unlink(p);
        return "CARD ERROR";
    }
    log_core1("  disk         : %s made, empty, for DSKINI\n", p);
    return dskio_insert(m, drive, p);
}

void dskio_flush(coco3_t *m) {
    coco3_disk_flush(m);
    if (coco3_disk_request(m)) {
        uint32_t us;
        (void)serve_request(m, time_us_32(), &us);
    }
    for (unsigned d = 0; d < COCO3_DISK_DRIVES; d++)
        if (s_drive[d].path[0]) (void)put_back(d, DSKIMG_HEAD + 1u);
    s_retry = false;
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

uint32_t dskio_failed(void) {
    return s_failed;
}

uint32_t dskio_longest_us(void) {
    return s_max_us;
}

uint32_t dskio_put_back(void) {
    return s_back;
}

uint32_t dskio_to_put_back(void) {
    return s_backlog;
}

uint32_t dskio_back_failed(void) {
    return s_back_failed;
}

/* ---- serving ------------------------------------------------------------- */

/* Side h of track c of the drive's image into the controller's track. */
static bool get_track(unsigned drive, unsigned h, unsigned c, wd1793_t *f) {
    if (drive >= COCO3_DISK_DRIVES || !s_drive[drive].path[0]) return false;
    uint8_t *trk = f->buf;
    if (s_drive[drive].img.sdf) {
        mfm_sector_t sec[COCO3_DISK_SECTORS_MAX];
        wd_table(f, sec, dskimg_sdf_get(&s_drive[drive].img, h, c, trk, s_serve, sec));
        return true;
    }
    dskimg_get(&s_drive[drive].img, h, c, trk, s_serve);
    return true;
}

/* The sectors of a written track into the drive's image. */
static bool put_track(unsigned drive, unsigned h, unsigned c, const wd1793_t *f) {
    const uint8_t *trk = f->buf;
    if (drive >= COCO3_DISK_DRIVES || !s_drive[drive].path[0] || s_drive[drive].protect) return false;
    dskimg_t *d = &s_drive[drive].img;
    lock();
    if (!s_drive[drive].path[0]) {
        unlock();
        return false;
    }
    unsigned sides = d->geom.sides;
    unsigned found = !d->sdf ? dskimg_put(d, h, c, trk, s_serve)
                   : dskimg_sdf_put(d, h, c, trk, s_serve, f->sec, f->nsec) ? d->geom.lay.count : 0u;
    count_backlog();
    unlock();
    if (found == 0) {
        s_lost++;
        dlog("  disk         : drive %u side %u track %u: no sector the image can keep\n",
                  drive, h, c);
        return true;   /* not a failure: the image has no room for it */
    }
    if (d->geom.sides != sides)
        dlog("  disk         : drive %u: now two-sided, %u tracks\n", drive, d->geom.tracks);
    if (found < d->geom.lay.count)
        dlog("  disk         : drive %u side %u track %u: %u of %u sectors kept\n", drive, h, c,
             found, d->geom.lay.count);
    return true;
}

bool dskio_serve(coco3_t *m, uint32_t *us) {
    *us = 0;
    const wd_req_t *q = coco3_disk_request(m);
    if (!q) return true;
    if (get_core_num() == 0 &&
        ((q->put && waits(q->put_drive, true, 0, 0) && !s_load[q->put_drive].failed) ||
         (q->get && waits(q->drive, false, q->side, q->cyl) && !s_load[q->drive].failed)))
        return true;
    return serve_request(m, time_us_32(), us);
}

static bool serve_request(coco3_t *m, uint32_t t0, uint32_t *us) {
    wd_req_t q = *coco3_disk_request(m);
    wd1793_t *f = coco3_disk_fdc(m);
    bool ok = true;
    if (q.put) {
        ok = !waits(q.put_drive, true, 0, 0) && put_track(q.put_drive, q.put_side, q.put_cyl, f);
        if (ok) s_put++;
    }
    if (ok && q.get) {
        ok = !waits(q.drive, false, q.side, q.cyl) && get_track(q.drive, q.side, q.cyl, f);
        if (ok) s_got++;
    }
    *us = time_us_32() - t0;
    s_last_serve = time_us_32();
    if (!ok) s_failed++;
    if (*us > s_max_us) s_max_us = *us;
    char put[24] = "", get[24] = "";
    if (q.put) snprintf(put, sizeof put, "put %u.%u:%u ", q.put_drive, q.put_side, q.put_cyl);
    if (q.get) snprintf(get, sizeof get, "get %u.%u:%u ", q.drive, q.side, q.cyl);
    dlog("  disk         : %s%s%s, %lu us\n", put, get, ok ? "ok" : "FAILED", (unsigned long)*us);
    coco3_disk_served(m, ok);
    return ok;
}

/* ---- the CoCo SDC's ------------------------------------------------------- */

bool dskio_sdc_hard(unsigned drive) {
    return drive < COCO3_DISK_DRIVES && s_drive[drive].hard;
}

bool dskio_sdc_sdf(unsigned drive) {
    return drive < COCO3_DISK_DRIVES && s_drive[drive].img.sdf;
}

bool dskio_sdc_flush(unsigned drive) {
    return drive >= COCO3_DISK_DRIVES || put_back(drive, DSKIMG_HEAD + 1u);
}

lsn_t dskio_lsn_read(unsigned drive, uint32_t lsn, bool one_side, uint8_t buf[256]) {
    if (drive >= COCO3_DISK_DRIVES || !s_drive[drive].path[0]) return LSN_NONE;
    uint32_t at, len;
    dskimg_lsn_at(&s_drive[drive].img, lsn, one_side, &at, &len);
    if (!dskio_sdc_need(drive, at, len)) return LSN_CARD;
    return dskimg_lsn_read(&s_drive[drive].img, lsn, one_side, buf);
}

lsn_t dskio_lsn_write(unsigned drive, uint32_t lsn, bool one_side, const uint8_t buf[256]) {
    if (drive >= COCO3_DISK_DRIVES || !s_drive[drive].path[0] || s_drive[drive].protect) return LSN_NONE;
    if (!dskio_sdc_need(drive, 0, DSKIMG_ROOM)) return LSN_CARD;
    lock();
    lsn_t st = dskimg_lsn_write(&s_drive[drive].img, lsn, one_side, buf);
    count_backlog();
    unlock();
    s_last_serve = time_us_32();
    return st;
}

uint32_t dskio_image_size(unsigned drive) {
    return drive < COCO3_DISK_DRIVES && s_drive[drive].path[0] ? s_drive[drive].img.size : 0u;
}

uint32_t dskio_image_read(unsigned drive, uint32_t at, uint8_t *to, uint32_t len) {
    uint32_t size = dskio_image_size(drive);
    if (at >= size) return 0;
    if (len > size - at) len = size - at;
    memcpy(to, s_drive[drive].img.data + at, len);
    return len;
}

uint8_t *dskio_sdc_fifo(void) {
    return s_slots ? s_slots + COCO3_DISK_DRIVES * DSKIO_SLOT : NULL;
}

uint8_t *dskio_piece(void) {
    return s_data;
}

/* ---- the boot's disks ---------------------------------------------------- */

unsigned dskio_boot(const settings_t *set) {
    unsigned in = 0;
    for (unsigned d = 0; d < COCO3_DISK_DRIVES; d++) {
        const char *want = set->boot_disk[d];
        if (!want[0]) continue;
        const char *why = dskio_insert(NULL, d, want);
        if (why) settingsio_fail(want, why);
        else in++;
    }
    return in;
}
