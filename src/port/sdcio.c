/* sdcio.c — the CoCo SDC's commands on the card (sdcio.h, design.md §6
 * M16). Core 1's, but sdcio_detach and sdcio_attach. */

#include "sdcio.h"

#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "hardware/sync.h"
#include "pico/platform.h"
#include "pico/time.h"

#include "ff.h"

#include "dirlist.h"
#include "dskimg.h"
#include "dskio.h"
#include "handoff.h"
#include "log.h"
#include "sd.h"
#include "sdc.h"
#include "sdcname.h"
#include "sdf.h"
#include "storage.h"

/* The firmware's version, in BCD: the one SDC-DOS 1.75 was last released
 * with, and the CoCo SDC's last in the SDC-2 User Guide's history, whose
 * commands to 1.29 are all here (design.md §7). From 2.00 it is an SDC-2. */
#define SDCIO_VERSION  0x0129u
/* A stream's blocks a turn of core 1's loop: 4 KB, a few milliseconds of
 * the card, so a present waits no longer. */
#define SDCIO_TURN     (DSKIO_PIECE / COCO3_SDC_BLOCK)
/* A new DSK image, the guide's: 35 tracks of 18 sectors on one side. */
#define NEW_TRACKS     35u
#define TRACK_BYTES    (18u * 256u)

/* ---- the machine's cartridge ---------------------------------------------- */

static sdc_t *_Atomic s_sdc;
static atomic_bool    s_busy;
static bool           s_fitted;    /* the drives are the cartridge's     */

/* The request in hand, a stream begun and its place. */
static bool     s_stream;
static uint32_t s_k, s_at;

static volatile uint32_t s_commands, s_failures, s_blocks, s_longest;

/* ---- its card ------------------------------------------------------------- */

/* An image is held whole by dskio.c; a file is on the card alone, and out
 * of the WD1793's reach; a hard disk is both, its first sectors held. */
enum { DRV_EMPTY, DRV_IMAGE, DRV_FILE, DRV_HARD };

/* Paths are from the card's root, the folder, as sdcname.h's. */
static struct {
    uint8_t  kind;
    bool     raw, protect;
    uint32_t head;                  /* a file's header, before sector 0  */
    char     rel[COCO3_PATH_MAX];
} s_drv[SDC_DRIVES];

static char    s_cwd[COCO3_PATH_MAX];

/* The one file held open, and whose; good for one mount of the volume. */
static FIL      s_f;
/* Its clusters' map, so that a hard disk's far sectors are not found by
 * walking the FAT to them: room for 31 fragments, and without it if there
 * are more. */
static DWORD    s_map[64];
static int      s_open = -1;
static unsigned s_gen;

/* A listing: the folder, the pattern, the folder open for reading, how
 * many of `.` and `..` have been passed since it was opened, and how many
 * of its names have been given, to find the place again. */
static struct {
    bool     on, open;
    char     rel[COCO3_PATH_MAX];
    uint8_t  pat[11];
    uint8_t  dots;
    uint32_t given;
    DIR      dir;
} s_list;

static FILINFO s_fi;
static char    s_full[COCO3_PATH_MAX];
static char    s_rel[COCO3_PATH_MAX];

/* The worst the card has said during this command. */
static FRESULT s_card;

static FRESULT card(FRESULT r) {
    if (r == FR_DISK_ERR || r == FR_INT_ERR || r == FR_NOT_READY || r == FR_INVALID_OBJECT ||
        r == FR_NOT_ENABLED || r == FR_NO_FILESYSTEM)
        s_card = r;
    return r;
}

/* The volume mounted, whatever was done to it since the last command. */
static bool ready(void) {
    if (s_gen && s_gen == storage_generation()) return true;
    s_open = -1;
    s_list.open = false;
    s_gen = 0;
    if (!sd_present() || storage_mount() != 0) return false;
    s_gen = storage_generation();
    return true;
}

/* To be mounted again, though nobody else has. */
static void unready(void) {
    s_gen = 0;
    s_open = -1;
    s_list.open = false;
}

static void file_close(void) {
    if (s_open >= 0 && s_gen == storage_generation()) (void)f_close(&s_f);
    s_open = -1;
}

static uint8_t failure(FRESULT r) {
    switch (r) {
    case FR_OK:           return 0;
    case FR_NO_FILE:
    case FR_NO_PATH:      return SDC_FAILED | SDC_NOT_FOUND;
    case FR_INVALID_NAME: return SDC_FAILED | SDC_INVALID;
    case FR_EXIST:
    case FR_DENIED:       return SDC_FAILED | SDC_IN_USE;
    case FR_WRITE_PROTECTED: return SDC_FAILED | SDC_PROTECTED;
    default:              return SDC_FAILED | SDC_MISC;
    }
}

/* ---- names ---------------------------------------------------------------- */

/* A path from the folder as one on the card, into s_full; false if it is
 * too long for one. */
static bool full(const char *rel) {
    int n = snprintf(s_full, sizeof s_full, "%s%s%s", g_ui.set.sdc_dir, rel[0] ? "/" : "", rel);
    return n > 0 && (size_t)n < sizeof s_full;
}

/* A path's last name, and the folder it is in cut off before it. */
static char *leaf_of(char *rel) {
    char *slash = strrchr(rel, '/');
    return slash ? slash + 1 : rel;
}

static void folder_of(const char *rel, char out[COCO3_PATH_MAX]) {
    const char *slash = strrchr(rel, '/');
    size_t n = slash ? (size_t)(slash - rel) : 0u;
    memcpy(out, rel, n);
    out[n] = 0;
}

/* The 8.3 name of the entry in s_fi, by which the cartridge knows it. */
static const char *short_name(void) {
    return s_fi.altname[0] ? s_fi.altname : s_fi.fname;
}

/* An entry the cartridge would show, its name in name[]: not the hidden
 * files a Mac leaves, nor one without an 8.3 name. */
static bool shown(uint8_t name[11]) {
    return s_fi.fname[0] != '.' && !(s_fi.fattrib & AM_SYS) && sdc_name83(short_name(), name);
}

/* What `rel` is, into s_fi, a folder and no more for "". Its last name
 * is made the 8.3 one, so that a file has one path
 * here however it was asked for. */
static uint8_t look(char *rel) {
    /* No entry of its own, on the PicoCalc's card, if it is that's root. */
    if (!rel[0]) {
        memset(&s_fi, 0, sizeof s_fi);
        s_fi.fattrib = AM_DIR;
        return 0;
    }
    if (!full(rel)) return SDC_FAILED | SDC_INVALID;
    FRESULT r = card(f_stat(s_full, &s_fi));
    if (r != FR_OK) return failure(r);
    char *leaf = leaf_of(rel);
    size_t room = COCO3_PATH_MAX - (size_t)(leaf - rel);
    if (strlen(short_name()) < room) strcpy(leaf, short_name());
    return 0;
}

/* The first file in rel's folder that its last name, a pattern, matches:
 * rel then names it. */
static uint8_t first_match(char *rel, const uint8_t pat[11]) {
    char folder[COCO3_PATH_MAX];
    DIR *d = &s_list.dir;   /* a listing's place is found again (page) */
    folder_of(rel, folder);
    if (!full(folder)) return SDC_FAILED | SDC_INVALID;
    if (s_list.open) (void)f_closedir(d);
    s_list.open = false;
    FRESULT r = card(f_opendir(d, s_full));
    if (r != FR_OK) return failure(r);
    bool found = false;
    uint8_t name[11];
    while (!found && (r = card(f_readdir(d, &s_fi))) == FR_OK && s_fi.fname[0])
        found = !(s_fi.fattrib & AM_DIR) && shown(name) && sdc_match(pat, name);
    (void)f_closedir(d);
    if (r != FR_OK) return failure(r);
    if (!found) return SDC_FAILED | SDC_NOT_FOUND;
    char *leaf = leaf_of(rel);
    if (strlen(short_name()) >= COCO3_PATH_MAX - (size_t)(leaf - rel)) return SDC_FAILED | SDC_INVALID;
    strcpy(leaf, short_name());
    return 0;
}

/* The file or folder a command's path means, into s_rel and s_fi: the
 * name as given; or, without an extension, the first with any; or the
 * first a pattern matches (the guide's chapter 3). Only a last name may
 * be a pattern. */
static uint8_t find(const char *path) {
    if (!sdc_path(s_cwd, path, s_rel, sizeof s_rel)) return SDC_FAILED | SDC_INVALID;
    char *leaf = leaf_of(s_rel);
    bool wild = sdc_wild(leaf);
    if (!wild && sdc_wild(s_rel)) return SDC_FAILED | SDC_INVALID;
    if (!wild) {
        uint8_t st = look(s_rel);
        if (st != (SDC_FAILED | SDC_NOT_FOUND) || !leaf[0] || strchr(leaf, '.')) return st;
    }
    uint8_t pat[11];
    if (!sdc_pattern(leaf, pat)) return SDC_FAILED | (wild ? SDC_INVALID : SDC_NOT_FOUND);
    return first_match(s_rel, pat);
}

/* A path for something to be made: no pattern, and a name. */
static uint8_t plain(const char *path) {
    if (!sdc_path(s_cwd, path, s_rel, sizeof s_rel) || !s_rel[0] || sdc_wild(s_rel) || !full(s_rel))
        return SDC_FAILED | SDC_INVALID;
    uint8_t name[11];
    return sdc_name83(leaf_of(s_rel), name) ? 0 : SDC_FAILED | SDC_INVALID;
}

static bool mounted(const char *rel, int but) {
    for (int d = 0; d < (int)SDC_DRIVES; d++)
        if (d != but && s_drv[d].kind != DRV_EMPTY && !strcasecmp(s_drv[d].rel, rel)) return true;
    return false;
}

/* ---- the drives ----------------------------------------------------------- */

/* A drive emptied. False if its changes would not go back to the card,
 * and it keeps its disk (dskio_insert). */
static bool eject(unsigned d) {
    if (s_open == (int)d) file_close();
    if (s_drv[d].kind == DRV_IMAGE || s_drv[d].kind == DRV_HARD) {
        (void)dskio_insert(NULL, d, "");
        if (dskio_inserted(d)[0]) return false;
        /* dskio.c may have used the volume, but leaves it mounted. */
    }
    memset(&s_drv[d], 0, sizeof s_drv[d]);
    return true;
}

/* What s_rel and s_fi say, into a drive. */
static uint8_t put_in(unsigned d, bool raw) {
    if (mounted(s_rel, (int)d)) return SDC_FAILED | SDC_IN_USE;
    if (!full(s_rel)) return SDC_FAILED | SDC_INVALID;
    if (!eject(d)) return SDC_FAILED | SDC_MISC;
    uint8_t kind = DRV_FILE;
    uint32_t size = (uint32_t)s_fi.fsize, head = 0;
    bool protect = (s_fi.fattrib & AM_RDO) != 0;
    if (!raw) {
        const char *why = dskio_sdc_insert(d, s_full);
        if (!why) {
            kind = dskio_sdc_hard(d) ? DRV_HARD : DRV_IMAGE;
            protect = dskio_protected(d);
        } else {
            log_core1("  sdc          : drive %u: %s: %s\n", d, s_full, why);
            /* Of another shape than a floppy's here, but still sectors,
             * unless it has a header this does not know. */
            uint8_t magic[4] = { 0 };
            UINT got = 0;
            FRESULT r = card(f_open(&s_f, s_full, FA_READ));
            if (r != FR_OK) return failure(r);
            (void)card(f_read(&s_f, magic, sizeof magic, &got));
            (void)f_close(&s_f);
            head = size % 256u;
            if (sdf_is(magic) || (head && (head > JVC_HEADER_MAX || size <= DSKIMG_MAX))) return SDC_FAILED;
        }
    }
    s_drv[d].kind = kind;
    s_drv[d].raw = raw;
    s_drv[d].protect = protect;
    s_drv[d].head = head;
    strcpy(s_drv[d].rel, s_rel);
    log_core1("  sdc          : drive %u: %s, %lu bytes%s%s\n", d, s_full, (unsigned long)size,
              kind == DRV_IMAGE ? "" : kind == DRV_HARD ? ", a hard disk" : raw ? ", raw" : ", on the card", protect ? ", protected" : "");
    return 0;
}

/* A name's number in a disk set: its stem's last character, 1 to 9, or
 * 0. */
static unsigned set_number(const uint8_t name[11]) {
    unsigned n = 8;
    while (n && name[n - 1u] == ' ') n--;
    return n && name[n - 1u] >= '1' && name[n - 1u] <= '9' ? (unsigned)(name[n - 1u] - '0') : 0u;
}

/* From a folder's set of images, the one numbered `want`, or, for 0, the
 * lowest numbered above `after`, and if there is none number 1: into the
 * drive. ext is theirs, or NULL for any image's. */
static uint8_t put_in_set(unsigned d, const char *folder, unsigned want, unsigned after,
                          const uint8_t *ext) {
    unsigned best = 0;
    FRESULT r;
    if (!full(folder)) return SDC_FAILED | SDC_INVALID;
    if (s_list.open) (void)f_closedir(&s_list.dir);
    s_list.open = false;
    if ((r = card(f_opendir(&s_list.dir, s_full))) != FR_OK) return failure(r);
    static char leaf[13];
    leaf[0] = 0;
    while ((r = card(f_readdir(&s_list.dir, &s_fi))) == FR_OK && s_fi.fname[0]) {
        uint8_t name[11];
        if ((s_fi.fattrib & AM_DIR) || !shown(name)) continue;
        if (ext ? memcmp(name + 8, ext, 3) != 0
                : memcmp(name + 8, "DSK", 3) != 0 && memcmp(name + 8, "JVC", 3) != 0 &&
                  memcmp(name + 8, "SDF", 3) != 0) continue;
        unsigned n = set_number(name);
        if (!n || (want && n != want)) continue;
        /* Above `after` before any other, and then the lowest. */
        bool up = n > after, best_up = best > after;
        if (best && (up != best_up ? !up : n >= best)) continue;
        if (!want && !up && n != 1u) continue;
        best = n;
        memcpy(leaf, short_name(), strlen(short_name()) + 1u);   /* 8.3: shown */
    }
    (void)f_closedir(&s_list.dir);
    if (r != FR_OK) return failure(r);
    if (!best) return SDC_FAILED | SDC_NOT_FOUND;
    if (!dirlist_join(s_rel, sizeof s_rel, folder, leaf)) return SDC_FAILED | SDC_INVALID;
    if (!folder[0]) strcpy(s_rel, leaf);
    uint8_t st = look(s_rel);
    return st ? st : put_in(d, false);
}

static uint8_t mount(unsigned d, const char *path, bool raw) {
    if (!path[0]) return eject(d) ? 0 : SDC_FAILED | SDC_MISC;
    uint8_t st = find(path);
    if (st) return st;
    if (!(s_fi.fattrib & AM_DIR) && s_rel[0]) return put_in(d, raw);
    if (raw) return SDC_FAILED | SDC_NOT_FOUND;
    char folder[COCO3_PATH_MAX];
    strcpy(folder, s_rel);
    return put_in_set(d, folder, 0, 0, NULL);
}

static uint8_t next_in_set(unsigned d, unsigned want) {
    if (s_drv[d].kind == DRV_EMPTY || s_drv[d].raw || want > 9u) return SDC_FAILED;
    char folder[COCO3_PATH_MAX];
    uint8_t name[11];
    folder_of(s_drv[d].rel, folder);
    if (!sdc_name83(leaf_of(s_drv[d].rel), name)) return SDC_FAILED;
    return put_in_set(d, folder, want, set_number(name), name + 8);
}

/* N: and n:. An image that is there is mounted as it is; a new one's
 * sectors are $FF, which Disk BASIC reads as an empty disk. An SDF, with
 * no sector until it is formatted, is one that names its sides, p[1]: SDC-DOS 1.75's NEW gives a DSK's
 * tracks, 40, and no sides, where the guide has 0 for 35 (design.md
 * §7). */
static uint8_t mount_new(unsigned d, const char *path, bool raw, const uint8_t p[3]) {
    uint8_t st = plain(path);
    if (st) return st;
    st = look(s_rel);
    if (st == (SDC_FAILED | SDC_NOT_FOUND)) {
        bool sdf = !raw && p[1];
        if (!raw && (p[0] > COCO3_DISK_TRACKS_MAX || p[1] > 2u || (sdf && !p[0]))) return SDC_FAILED;
        uint32_t size = raw ? 0u : sdf ? sdf_size(p[0], p[1]) : (p[0] ? p[0] : NEW_TRACKS) * TRACK_BYTES;
        file_close();
        FRESULT r = card(f_open(&s_f, s_full, FA_WRITE | FA_CREATE_NEW));
        if (r != FR_OK) return failure(r);
        uint8_t *piece = dskio_piece();
        memset(piece, 0xFF, DSKIO_PIECE);
        for (uint32_t left = size; r == FR_OK && left;) {
            UINT n = left < DSKIO_PIECE ? (UINT)left : (UINT)DSKIO_PIECE, put = 0;
            if (sdf) sdf_blank(piece, size - left, n, p[0], p[1]);
            r = card(f_write(&s_f, piece, n, &put));
            if (r == FR_OK && put != n) r = FR_DISK_ERR;   /* the card is full */
            left -= n;
        }
        FRESULT c = card(f_close(&s_f));
        if (r == FR_OK) r = c;
        if (r != FR_OK) {
            (void)f_unlink(s_full);
            return failure(r);
        }
        st = look(s_rel);
    }
    if (st) return st;
    if (s_fi.fattrib & AM_DIR) return SDC_FAILED | SDC_IN_USE;
    return put_in(d, raw);
}

/* The drive's file open on the card. */
static uint8_t file_open(unsigned d) {
    if (s_open == (int)d) return 0;
    file_close();
    if (!full(s_drv[d].rel)) return SDC_FAILED | SDC_INVALID;
    FRESULT r = card(f_open(&s_f, s_full, s_drv[d].protect ? FA_READ : FA_READ | FA_WRITE));
    if (r != FR_OK) return failure(r);
    s_open = (int)d;
    /* Not for a raw file, which may grow, as one with a map cannot. */
    if (!s_drv[d].raw) {
        s_f.cltbl = s_map;
        s_map[0] = sizeof s_map / sizeof s_map[0];
        if (f_lseek(&s_f, CREATE_LINKMAP) != FR_OK) s_f.cltbl = NULL;
    }
    return 0;
}

/* A sector of an image's as the status has it (the guide's chapter 7). */
static uint8_t sector_status(lsn_t st) {
    switch (st) {
    case LSN_CARD:     /* tried again (again) */
        s_card = FR_DISK_ERR;
        return SDC_FAILED | SDC_MISC;
    case LSN_OK:       return 0;
    case LSN_DELETED:  return SDC_DELETED;
    case LSN_BAD_DATA: return SDC_BAD_DATA;
    default:           return SDC_FAILED | SDC_NOT_FOUND;
    }
}

/* Whether dskio.c has the sector. */
static bool held(unsigned d, uint32_t lsn) {
    return s_drv[d].kind == DRV_IMAGE || (s_drv[d].kind == DRV_HARD && lsn < DSKIMG_HARD_SECTORS);
}

static uint8_t lsn_read(unsigned d, uint32_t lsn, bool one_side, uint8_t *buf) {
    if (s_drv[d].kind == DRV_EMPTY) return SDC_FAILED | SDC_NOT_FOUND;
    if (held(d, lsn)) return sector_status(dskio_lsn_read(d, lsn, one_side, buf));
    uint8_t st = file_open(d);
    if (st) return st;
    uint64_t at = (uint64_t)lsn * 256u + s_drv[d].head;
    if (at >= f_size(&s_f)) return SDC_FAILED | SDC_NOT_FOUND;
    UINT got = 0;
    memset(buf, 0, 256);
    FRESULT r = card(f_lseek(&s_f, (FSIZE_t)at));
    if (r == FR_OK) r = card(f_read(&s_f, buf, 256, &got));
    return failure(r);
}

/* A raw file grows a sector at a time, as one just made has none. */
static uint8_t lsn_write(unsigned d, uint32_t lsn, bool one_side, const uint8_t *buf) {
    if (s_drv[d].kind == DRV_EMPTY) return SDC_FAILED | SDC_NOT_FOUND;
    if (s_drv[d].protect) return SDC_FAILED | SDC_PROTECTED;
    if (held(d, lsn)) return sector_status(dskio_lsn_write(d, lsn, one_side, buf));
    uint8_t st = file_open(d);
    if (st) return st;
    uint64_t at = (uint64_t)lsn * 256u + s_drv[d].head, size = f_size(&s_f);
    if (at > size || (at == size && !s_drv[d].raw) || at + 256u > UINT32_MAX)
        return SDC_FAILED | SDC_NOT_FOUND;
    UINT put = 0;
    FRESULT r = card(f_lseek(&s_f, (FSIZE_t)at));
    if (r == FR_OK) r = card(f_write(&s_f, buf, 256, &put));
    if (r == FR_OK && put != 256u) r = FR_DISK_ERR;
    if (r == FR_OK) r = card(f_sync(&s_f));   /* the menu may take the volume next */
    return failure(r);
}

/* ---- the listing ---------------------------------------------------------- */

static uint8_t list_start(const char *path) {
    s_list.on = false;
    if (s_list.open) (void)f_closedir(&s_list.dir);
    s_list.open = false;
    if (!sdc_path(s_cwd, path, s_rel, sizeof s_rel)) return SDC_FAILED | SDC_INVALID;
    size_t n = strlen(path);
    const char *leaf = "";
    /* A path that ends in its folder has no pattern: every name. */
    const char *last = strrchr(path, '/');
    last = last ? last + 1 : path;
    if (n && last[0] && strcmp(last, ".") && strcmp(last, "..")) {
        leaf = leaf_of(s_rel);
        folder_of(s_rel, s_list.rel);
    } else {
        strcpy(s_list.rel, s_rel);
    }
    if (sdc_wild(s_list.rel) || !sdc_pattern(leaf, s_list.pat)) return SDC_FAILED | SDC_INVALID;
    if (!full(s_list.rel)) return SDC_FAILED | SDC_INVALID;
    FRESULT r = card(f_opendir(&s_list.dir, s_full));
    if (r != FR_OK) return failure(r);
    s_list.on = s_list.open = true;
    s_list.dots = 0;
    s_list.given = 0;
    return 0;
}

/* The next name the listing gives, into rec, or false at its end. A
 * folder but the root has `.` and `..` first, as FAT keeps them; FatFs
 * passes them over (design.md §7). */
static bool list_next(uint8_t rec[16], FRESULT *r) {
    while (s_list.rel[0] && s_list.dots < 2u) {
        memset(rec, ' ', 11);
        memset(rec, '.', ++s_list.dots);
        if (!sdc_match(s_list.pat, rec)) continue;
        memset(rec + 11, 0, 5);
        rec[11] = 0x10u;
        *r = FR_OK;
        return true;
    }
    while ((*r = card(f_readdir(&s_list.dir, &s_fi))) == FR_OK && s_fi.fname[0]) {
        if (!shown(rec) || !sdc_match(s_list.pat, rec)) continue;
        uint8_t a = 0;
        if (s_fi.fattrib & AM_RDO) a |= 0x01u;
        if (s_fi.fattrib & AM_HID) a |= 0x02u;
        if (!memcmp(rec + 8, "SDF", 3)) a |= 0x04u;
        if (s_fi.fattrib & AM_DIR) a |= 0x10u;
        uint32_t size = (s_fi.fattrib & AM_DIR) ? 0u : (uint32_t)s_fi.fsize;
        rec[11] = a;
        for (unsigned i = 0; i < 4u; i++) rec[12u + i] = (uint8_t)(size >> (24u - 8u * i));
        return true;
    }
    return false;
}

/* Sixteen names, zeros after the last. */
static uint8_t list_page(uint8_t *buf) {
    if (!s_list.on) return SDC_FAILED | SDC_MISC;
    FRESULT r = FR_OK;
    memset(buf, 0, 256);
    if (!s_list.open) {
        if (!full(s_list.rel)) return SDC_FAILED | SDC_INVALID;
        if ((r = card(f_opendir(&s_list.dir, s_full))) != FR_OK) return failure(r);
        s_list.open = true;
        s_list.dots = 0;
        uint8_t skip[16];
        for (uint32_t i = 0; i < s_list.given && list_next(skip, &r); i++) { }
        if (r != FR_OK) return failure(r);
    }
    for (unsigned i = 0; i < 16u; i++) {
        if (!list_next(buf + i * 16u, &r)) {
            memset(buf + i * 16u, 0, 16);
            break;
        }
        s_list.given++;
    }
    return failure(r);
}

/* ---- the card's files ------------------------------------------------------ */

/* The directory entry of s_fi, as FAT has it but for what the guide calls
 * private. */
static void entry(uint8_t *buf) {
    memset(buf, 0, 256);
    (void)sdc_name83(short_name(), buf);
    if (s_fi.fattrib & AM_RDO) buf[11] |= 0x01u;
    if (s_fi.fattrib & AM_HID) buf[11] |= 0x02u;
    if (s_fi.fattrib & AM_DIR) buf[11] |= 0x10u;
    uint32_t size = (s_fi.fattrib & AM_DIR) ? 0u : (uint32_t)s_fi.fsize;
    for (unsigned i = 0; i < 4u; i++) buf[28u + i] = (uint8_t)(size >> (8u * i));
}

static uint8_t set_folder(const char *path) {
    if (!sdc_path(s_cwd, path, s_rel, sizeof s_rel) || sdc_wild(s_rel)) return SDC_FAILED | SDC_INVALID;
    uint8_t st = look(s_rel);
    if (st) return st;
    if (!(s_fi.fattrib & AM_DIR)) return SDC_FAILED | SDC_NOT_FOUND;
    strcpy(s_cwd, s_rel);
    return 0;
}

/* A file that is mounted, or a folder one of them or the current folder
 * is in, stays where it is. */
static bool in_use(const char *rel) {
    if (dirlist_within(s_cwd, rel)) return true;
    for (unsigned d = 0; d < SDC_DRIVES; d++)
        if (s_drv[d].kind != DRV_EMPTY && dirlist_within(s_drv[d].rel, rel)) return true;
    return false;
}

static uint8_t delete(const char *path) {
    uint8_t st = plain(path);
    if (!st) st = look(s_rel);
    if (st) return st;
    if (in_use(s_rel)) return SDC_FAILED | SDC_IN_USE;
    return full(s_rel) ? failure(card(f_unlink(s_full))) : SDC_FAILED | SDC_INVALID;
}

/* R:, two paths, a zero between them. */
static uint8_t rename_to(const char *from, const char *to) {
    char old[COCO3_PATH_MAX];
    uint8_t st = plain(from);
    if (!st) st = look(s_rel);
    if (st) return st;
    if (in_use(s_rel)) return SDC_FAILED | SDC_IN_USE;
    if (!full(s_rel)) return SDC_FAILED | SDC_INVALID;
    strcpy(old, s_full);
    if ((st = plain(to)) != 0) return st;
    return failure(card(f_rename(old, s_full)));
}

/* ---- the commands ---------------------------------------------------------- */

/* The cartridge powered on: STARTUP.CFG's lines in the order it has them. */
static uint8_t power_on(uint8_t *block) {
    s_cwd[0] = 0;
    s_list.on = false;
    file_close();
    for (unsigned d = 0; d < COCO3_DISK_DRIVES; d++) (void)dskio_insert(NULL, d, "");
    memset(s_drv, 0, sizeof s_drv);
    if (!full("STARTUP.CFG")) return SDC_FAILED;
    UINT got = 0;
    FRESULT r = card(f_open(&s_f, s_full, FA_READ));
    if (s_card != FR_OK) return failure(r);   /* tried again: the card may be another */
    if (r != FR_OK) {
        log_core1("  sdc          : no %s\n", s_full);
        return 0;
    }
    r = card(f_read(&s_f, block, COCO3_SDC_BLOCK - 1u, &got));
    (void)f_close(&s_f);
    if (r != FR_OK) return failure(r);
    block[got] = 0;
    char *at = (char *)block, *value, key;
    while ((key = sdc_startup(&at, &value)) != 0) {
        uint8_t st = key == 'D' ? set_folder(value) : mount((unsigned)(key - '0'), value, false);
        log_core1("  sdc          : STARTUP.CFG: %c=%s: %02X\n", key, value, st);
    }
    return 0;
}

/* The block of a command that brings one: a letter, a colon, and a
 * path. */
static uint8_t block_command(unsigned d, const uint8_t p[3], uint8_t *block) {
    char *t = (char *)block;
    t[255] = 0;
    if (!t[0] || t[1] != ':') return SDC_FAILED | SDC_INVALID;
    const char *path = t + 2;
    switch (t[0]) {
    case 'M': return mount(d, path, false);
    case 'm': return mount(d, path, true);
    case 'N': return mount_new(d, path, false, p);
    case 'n': return mount_new(d, path, true, p);
    case 'D': return set_folder(path);
    case 'L': return list_start(path);
    case 'K': {
        uint8_t st = plain(path);
        return st ? st : failure(card(f_mkdir(s_full)));
    }
    case 'X': return delete(path);
    case 'R': {
        size_t n = strlen(path);
        return n < 252u ? rename_to(path, path + n + 1u) : SDC_FAILED | SDC_INVALID;
    }
    }
    return SDC_FAILED;
}

/* What $Cx asks, its block into buf; its length in r->len. */
static uint8_t query(unsigned d, const uint8_t p[3], uint8_t *buf, sdc_reply_t *r) {
    uint8_t st;
    switch (p[0]) {
    case 'I':
        if (s_drv[d].kind == DRV_EMPTY) return SDC_FAILED;
        strcpy(s_rel, s_drv[d].rel);
        if ((st = look(s_rel)) != 0) return st;
        if (s_drv[d].kind == DRV_IMAGE) s_fi.fsize = dskio_image_size(d);
        entry(buf);
        if (dskio_sdc_sdf(d)) buf[11] |= 0x04u;
        r->len = 256u;
        return 0;
    case 'Q': {
        if (s_drv[d].kind == DRV_EMPTY) return SDC_FAILED;
        uint32_t size = dskio_image_size(d);
        if (s_drv[d].kind != DRV_IMAGE) {
            if ((st = file_open(d)) != 0) return st;
            size = (uint32_t)f_size(&s_f);
        }
        size /= 256u;
        r->resp[0] = (uint8_t)(size >> 16);
        r->resp[1] = (uint8_t)(size >> 8);
        r->resp[2] = (uint8_t)size;
        return 0;
    }
    case 'C':
        if (!s_cwd[0]) return SDC_FAILED | SDC_NOT_FOUND;
        strcpy(s_rel, s_cwd);
        if ((st = look(s_rel)) != 0) return st;
        entry(buf);
        r->len = 256u;
        return 0;
    case '>':
        st = list_page(buf);
        if (!st) r->len = 256u;
        return st;
    case '+':
        return next_in_set(d, 0);
    case 'V':
        r->resp[1] = (uint8_t)(SDCIO_VERSION >> 8);
        r->resp[2] = (uint8_t)SDCIO_VERSION;
        return 0;
    case 'e':
        /* Not in the guide: SDC-DOS 1.75 asks it before it uses a drive,
         * and goes to the WD1793, not to the sectors' commands, for one
         * whose bit is set, an SDF's (design.md §7). */
        for (unsigned i = 0; i < SDC_DRIVES; i++)
            if (dskio_sdc_sdf(i)) r->resp[2] |= (uint8_t)(1u << i);
        return 0;
    case 'g':   /* the global flags: none that this has */
        return 0;
    }
    return SDC_FAILED;
}

/* A command that gives a card away once it has failed is tried once more,
 * the volume mounted again: it is another card, or the same one put back.
 * One that changes the card's folders is not, if it may have begun. */
static bool again(const sdc_req_t *q, const sdc_t *s) {
    if (s_card == FR_OK) return false;
    unready();
    bool begun = s_card != FR_NOT_READY && s_card != FR_INVALID_OBJECT;
    return !(begun && (q->code & 0xF0u) == 0xE0u && strchr("NnKXR", s->block[0]));
}

static uint8_t carry_out(const sdc_req_t *q, sdc_t *s, uint8_t *buf, sdc_reply_t *r) {
    unsigned d = q->code & 1u;
    uint32_t lsn = (uint32_t)q->p[0] << 16 | (uint32_t)q->p[1] << 8 | q->p[2];
    bool one_side = (q->code & 2u) != 0;
    uint8_t st;
    switch (q->code & 0xF0u) {
    case 0x00u: return power_on(s->block);
    case 0x80u:
        st = lsn_read(d, lsn, one_side, buf);
        /* One with a bad CRC is given all the same. */
        if (!(st & SDC_FAILED) || st == SDC_BAD_DATA) r->len = 256u;
        return st;
    case 0xA0u: return lsn_write(d, lsn, one_side, s->block);
    case 0xC0u: return query(d, q->p, buf, r);
    case 0xD0u: return next_in_set(d, q->p[1]);
    case 0xE0u: return block_command(d, q->p, s->block);
    }
    return SDC_FAILED;
}

static void drives_say(sdc_reply_t *r, uint8_t changed) {
    r->changed = changed;
    for (unsigned d = 0; d < SDC_DRIVES; d++) {
        if (s_drv[d].kind == DRV_IMAGE || s_drv[d].kind == DRV_HARD) r->loaded |= (uint8_t)(1u << d);
        if (s_drv[d].protect) r->protect |= (uint8_t)(1u << d);
    }
}

static void command(sdc_t *s, const sdc_req_t *q) {
    uint32_t t0 = time_us_32();
    /* No command that answers with a block puts a disk in, which is what
     * else has the piece (dskio.h). */
    uint8_t *buf = dskio_piece();
    sdc_reply_t r = { .last = true };
    for (unsigned tries = 0; tries < 2u; tries++) {
        s_card = FR_OK;
        r.len = 0;
        if (!ready()) {
            r.status = SDC_FAILED | SDC_MISC;
            /* The cartridge's own power-on empties the drives, card or no. */
            if (q->code != SDC_INIT) break;
        }
        r.status = carry_out(q, s, buf, &r);
        if (!r.status || !again(q, s)) break;
    }
    if (r.len) memcpy(sdc_io_data(s, 0), buf, r.len);
    /* A sector written under the WD1793 is a changed disk to it: the
     * track it holds is out of date. */
    unsigned hi = q->code & 0xF0u;
    drives_say(&r, q->code == SDC_INIT ? 0x0Fu
                   : hi == 0xA0u || hi == 0xE0u || hi == 0xD0u || (hi == 0xC0u && q->p[0] == '+')
                       ? (uint8_t)(1u << (q->code & 1u)) : 0u);
    uint32_t us = time_us_32() - t0;
    s_commands++;
    if (us > s_longest) s_longest = us;
    if (r.status & SDC_FAILED) {
        s_failures++;
        log_core1("  sdc          : %02X %02X %02X %02X %.2s: %02X, %lu us\n", q->code, q->p[0], q->p[1],
                  q->p[2], hi == 0xE0u ? (const char *)s->block : "", r.status, (unsigned long)us);
    }
    sdc_io_reply(s, 0, &r);
    sdc_io_done(s);
}

/* ---- the stream ------------------------------------------------------------ */

/* The next blocks into the slots free, SDCIO_TURN at most. The last is
 * filled out with zeros. */
static void stream(sdc_t *s, const sdc_req_t *q) {
    unsigned d = q->code & 1u;
    uint8_t st = 0;
    if (!s_stream) {
        s_stream = true;
        s_k = 0;
        s_at = (uint32_t)q->p[0] << 16 | (uint32_t)q->p[1] << 8 | q->p[2];
        s_commands++;
        /* A hard disk streams from the card, so what dskio.c holds goes
         * there first, and s_f has none of it from before. */
        if (s_drv[d].kind == DRV_HARD) {
            file_close();
            if (ready()) (void)dskio_sdc_flush(d);
        }
        log_core1("  sdc          : drive %u streams from block %lu\n", d, (unsigned long)s_at);
    }
    if (sdc_io_stopped(s)) {
        log_core1("  sdc          : stopped after %lu blocks\n", (unsigned long)s_k);
        s_stream = false;
        sdc_io_done(s);
        return;
    }
    uint32_t n = 0, got = 0, size = 0;
    while (n < SDCIO_TURN && sdc_io_room(s, s_k + n)) n++;
    if (!n) return;
    uint64_t at = (uint64_t)s_at * COCO3_SDC_BLOCK;
    uint8_t *piece = dskio_piece();
    for (unsigned tries = 0; tries < 2u; tries++) {
        s_card = FR_OK;
        st = 0;
        if (s_drv[d].kind == DRV_EMPTY) {
            st = SDC_FAILED | SDC_NOT_FOUND;
        } else if (s_drv[d].kind == DRV_IMAGE) {
            size = dskio_image_size(d);
            if (at < size && dskio_sdc_loading(d) &&
                (!ready() || !dskio_sdc_need(d, (uint32_t)at, n * COCO3_SDC_BLOCK))) {
                s_card = FR_DISK_ERR;
                st = SDC_FAILED | SDC_MISC;
            } else if (at < size) got = dskio_image_read(d, (uint32_t)at, piece, n * COCO3_SDC_BLOCK);
        } else if (!ready()) {
            st = SDC_FAILED | SDC_MISC;
        } else if ((st = file_open(d)) == 0) {
            size = (uint32_t)f_size(&s_f);
            UINT u = 0;
            FRESULT r = at < size ? card(f_lseek(&s_f, (FSIZE_t)at)) : FR_OK;
            if (r == FR_OK && at < size) r = card(f_read(&s_f, piece, n * COCO3_SDC_BLOCK, &u));
            got = u;
            st = failure(r);
        }
        if (!st || !again(q, s)) break;
    }
    if (!st && at >= size) st = SDC_FAILED | SDC_NOT_FOUND;   /* begun past the end */
    if (st) {
        const sdc_reply_t r = { .last = true, .status = st };
        s_failures++;
        log_core1("  sdc          : the stream failed at block %lu: %02X\n", (unsigned long)s_at, st);
        sdc_io_reply(s, s_k, &r);
        s_stream = false;
        sdc_io_done(s);
        return;
    }
    memset(piece + got, 0, n * COCO3_SDC_BLOCK - got);
    for (uint32_t i = 0; i < n && i * COCO3_SDC_BLOCK < got; i++) {
        const sdc_reply_t r = {
            .len = COCO3_SDC_BLOCK,
            .last = at + (i + 1u) * COCO3_SDC_BLOCK >= size,
        };
        memcpy(sdc_io_data(s, s_k), piece + i * COCO3_SDC_BLOCK, COCO3_SDC_BLOCK);
        sdc_io_reply(s, s_k, &r);
        s_k++;
        s_at++;
        s_blocks++;
        if (r.last) {
            s_stream = false;
            sdc_io_done(s);
            return;
        }
    }
}

/* ---- the images' rest ------------------------------------------------------- */

/* A piece of an image still coming off the card (dskio.h), with a second
 * try as a command has. */
static void load(void) {
    for (unsigned tries = 0; tries < 2u; tries++) {
        if (ready() && dskio_sdc_load()) return;
        unready();
    }
    dskio_sdc_load_later();
}

/* ---- core 1's loop, and the power-on ---------------------------------------- */

void sdcio_poll(void) {
    atomic_store(&s_busy, true);
    sdc_t *s = atomic_load(&s_sdc);
    const sdc_req_t *q = s ? sdc_io_request(s) : NULL;
    if (q) {
        if ((q->code & 0xF0u) == 0x90u) stream(s, q);
        else command(s, q);
    } else if (s && dskio_sdc_load_due()) {
        load();
    }
    atomic_store(&s_busy, false);
}

/* s_busy is set before s_sdc is read there, and read after it is cleared
 * here, each in the one order both cores see: either core 1 finds none,
 * or this waits for it. On core 1 itself, the guest parked, neither is
 * running. */
void sdcio_detach(void) {
    atomic_store(&s_sdc, NULL);
    if (get_core_num() == 0)
        while (atomic_load(&s_busy)) tight_loop_contents();
    s_stream = false;
}

void sdcio_attach(coco3_t *m) {
    if (!coco3_sdc_attach(m, dskio_sdc_fifo())) return;
    s_fitted = true;
    atomic_store(&s_sdc, coco3_sdc(m));
}

void sdcio_port(const port_media_t *pm, const settings_t *set) {
    if (carts_has(pm, CART_SDC) || !s_fitted) return;
    s_fitted = false;
    s_open = -1;
    s_list.on = s_list.open = false;
    memset(s_drv, 0, sizeof s_drv);
    for (unsigned d = 0; d < COCO3_DISK_DRIVES; d++) (void)dskio_insert(NULL, d, "");
    (void)dskio_boot(set);
}

uint32_t sdcio_commands(void) {
    return s_commands;
}

uint32_t sdcio_failures(void) {
    return s_failures;
}

uint32_t sdcio_blocks(void) {
    return s_blocks;
}

uint32_t sdcio_longest_us(void) {
    return s_longest;
}
