/* card_sim.c — the card on the host (card_sim.h, ff.h). */

#define _XOPEN_SOURCE   700   /* nftw, mkdtemp; and macOS hides the second */
#define _DARWIN_C_SOURCE 1

#include "card_sim.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <ftw.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* <dirent.h>'s DIR and FatFs's are two types of one name. */
#define DIR FF_DIR
#include "ff.h"
#undef DIR

#include "log.h"
#include "sd.h"
#include "settingsio.h"
#include "storage.h"

uint8_t    sim_psram[SIM_PSRAM];
card_sim_t g_card;
unsigned   sim_core = 1;

static char     s_root[512];
static unsigned s_gen;
static bool     s_mounted;

/* ---- the folder --------------------------------------------------------- */

static int remove_one(const char *p, const struct stat *st, int flag, struct FTW *f) {
    (void)st, (void)flag, (void)f;
    return remove(p);
}

static void remove_root(void) {
    if (s_root[0]) (void)nftw(s_root, remove_one, 16, FTW_DEPTH | FTW_PHYS);
    s_root[0] = 0;
}

bool card_sim_new(void) {
    static bool hooked;
    if (!hooked) atexit(remove_root);
    hooked = true;
    remove_root();
    const char *tmp = getenv("TMPDIR");
    snprintf(s_root, sizeof s_root, "%s/coco3-card-XXXXXX", tmp && tmp[0] ? tmp : "/tmp");
    memset(&g_card, 0, sizeof g_card);
    g_card.say = getenv("CARD_SIM_SAY") != NULL;
    s_mounted = false;
    if (!mkdtemp(s_root)) {
        s_root[0] = 0;
        return false;
    }
    return true;
}

static bool same(const char *a, const char *b) {
    for (; *a && *b; a++, b++)
        if (toupper((unsigned char)*a) != toupper((unsigned char)*b)) return false;
    return *a == *b;
}

/* The 8.3 name FAT would give a long one, near enough: "" if it is one.
 * Two long names alike in six letters are not told apart. */
static void short_of(const char *name, char out[13]) {
    const char *dot = strrchr(name, '.');
    size_t stem = dot ? (size_t)(dot - name) : strlen(name), ext = dot ? strlen(dot + 1) : 0;
    bool fits = stem && stem <= 8 && ext <= 3 && !memchr(name, '.', stem) && !strchr(name, ' ');
    bool upper = true;
    for (const char *p = name; *p; p++) upper &= !islower((unsigned char)*p);
    out[0] = 0;
    if (fits && upper) return;
    size_t n = 0;
    for (size_t i = 0; i < stem && n < (fits ? 8u : 6u); i++)
        if (name[i] != ' ' && name[i] != '.') out[n++] = (char)toupper((unsigned char)name[i]);
    if (!fits) out[n++] = '~', out[n++] = '1';
    if (ext) out[n++] = '.';
    for (size_t i = 0; i < ext && i < 3u; i++) out[n++] = (char)toupper((unsigned char)dot[1 + i]);
    out[n] = 0;
}

/* The host's path of one on the card, each name matched as FAT does. The
 * last may not be there: *found says. False if a folder before it is not,
 * or it is no path. */
static bool resolve(const char *path, char out[1024], bool *found) {
    snprintf(out, 1024, "%s", s_root);
    *found = true;
    while (*path) {
        while (*path == '/') path++;
        size_t n = strcspn(path, "/");
        if (!n) break;
        if (!*found) return false;
        char want[256];
        if (n >= sizeof want) return false;
        memcpy(want, path, n);
        want[n] = 0;
        path += n;
        *found = false;
        DIR *d = opendir(out);
        if (!d) return false;
        char is[256] = "";
        for (struct dirent *e; !*found && (e = readdir(d)) != NULL;) {
            char alt[13];
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
            short_of(e->d_name, alt);
            if (!same(e->d_name, want) && !(alt[0] && same(alt, want))) continue;
            snprintf(is, sizeof is, "%s", e->d_name);
            *found = true;
        }
        closedir(d);
        size_t at = strlen(out);
        snprintf(out + at, 1024 - at, "/%s", *found ? is : want);
    }
    return true;
}

const char *card_sim_path(const char *path) {
    static char p[1024];
    bool found;
    return resolve(path, p, &found) ? p : "";
}

bool card_sim_mkdir(const char *path) {
    char p[256];
    snprintf(p, sizeof p, "%s", path);
    for (char *q = p + 1;; q++) {
        if (*q && *q != '/') continue;
        char was = *q;
        *q = 0;
        if (mkdir(card_sim_path(p), 0755) != 0 && errno != EEXIST) return false;
        if (!was) return true;
        *q = was;
    }
}

bool card_sim_write(const char *path, const void *data, size_t n) {
    FILE *f = fopen(card_sim_path(path), "wb");
    if (!f) return false;
    bool ok = fwrite(data, 1, n, f) == n;
    return fclose(f) == 0 && ok;
}

static uint8_t *slurp(const char *p, size_t *n) {
    FILE *f = fopen(p, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    rewind(f);
    uint8_t *b = (uint8_t *)malloc(len > 0 ? (size_t)len : 1u);
    *n = b && len > 0 ? fread(b, 1, (size_t)len, f) : 0u;
    fclose(f);
    return b;
}

uint8_t *card_sim_read(const char *path, size_t *n) {
    return slurp(card_sim_path(path), n);
}

bool card_sim_copy(const char *from, const char *path) {
    size_t n;
    uint8_t *b = slurp(from, &n);
    if (!b) return false;
    bool ok = card_sim_write(path, b, n);
    free(b);
    return ok;
}

bool card_sim_lock(const char *path) {
    return chmod(card_sim_path(path), 0444) == 0;
}

/* ---- the drive ------------------------------------------------------------ */

bool sd_present(void) {
    return !g_card.out;
}

int storage_mount(void) {
    s_gen++;
    s_mounted = !g_card.out;
    g_card.mounts++;
    return s_mounted ? FR_OK : FR_NOT_READY;
}

void storage_unmount(void) {
    s_gen++;
    s_mounted = false;
}

unsigned storage_generation(void) {
    return s_gen;
}

/* What any call finds first. */
static FRESULT volume(void) {
    if (g_card.out) s_mounted = false;
    if (!s_mounted) return FR_NOT_READY;
    if (g_card.fail) {
        g_card.fail--;
        s_mounted = false;
        return FR_DISK_ERR;
    }
    return FR_OK;
}

static FRESULT open_ok(const FIL *f) {
    return !f->f || f->mount != s_gen ? FR_INVALID_OBJECT : volume();
}

/* ---- FatFs's calls ---------------------------------------------------------- */

static FRESULT find(const char *path, char p[1024], bool *found) {
    FRESULT r = volume();
    if (r != FR_OK) return r;
    if (strpbrk(path, "*?\"<>|:")) return FR_INVALID_NAME;
    return resolve(path, p, found) ? FR_OK : FR_NO_PATH;
}

FRESULT f_open(FIL *f, const char *path, BYTE mode) {
    char p[1024];
    bool found;
    f->f = NULL;
    FRESULT r = find(path, p, &found);
    if (r != FR_OK) return r;
    struct stat st;
    if (found && stat(p, &st) == 0 && S_ISDIR(st.st_mode)) return FR_NO_FILE;
    if (found && (mode & FA_CREATE_NEW)) return FR_EXIST;
    if (!found && !(mode & (FA_CREATE_NEW | FA_CREATE_ALWAYS))) return FR_NO_FILE;
    if (found && (mode & FA_WRITE) && !(st.st_mode & S_IWUSR)) return FR_DENIED;
    bool make = !found || (mode & FA_CREATE_ALWAYS);
    f->f = fopen(p, make ? "w+b" : (mode & FA_WRITE) ? "r+b" : "rb");
    if (!f->f) return FR_DENIED;
    f->mount = s_gen;
    f->cltbl = NULL;
    f->size = make ? 0u : (FSIZE_t)st.st_size;
    return FR_OK;
}

FRESULT f_close(FIL *f) {
    FRESULT r = open_ok(f);
    if (f->f) fclose(f->f);
    f->f = NULL;
    return r;
}

FRESULT f_read(FIL *f, void *to, UINT n, UINT *got) {
    *got = 0;
    FRESULT r = open_ok(f);
    if (r == FR_OK) *got = (UINT)fread(to, 1, n, f->f);
    g_card.got += *got;
    return r;
}

FRESULT f_write(FIL *f, const void *from, UINT n, UINT *put) {
    *put = 0;
    FRESULT r = open_ok(f);
    if (r != FR_OK) return r;
    if (g_card.full) return FR_OK;
    long at = ftell(f->f);
    if (f->cltbl && (FSIZE_t)at + n > f->size) return FR_OK;
    fseek(f->f, at, SEEK_SET);   /* between a read and a write */
    *put = (UINT)fwrite(from, 1, n, f->f);
    if ((FSIZE_t)at + *put > f->size) f->size = (FSIZE_t)at + *put;
    return FR_OK;
}

FRESULT f_lseek(FIL *f, FSIZE_t at) {
    FRESULT r = open_ok(f);
    if (at == CREATE_LINKMAP) return f->cltbl ? r : FR_INT_ERR;
    if (r == FR_OK) fseek(f->f, (long)(at > f->size ? f->size : at), SEEK_SET);
    return r;
}

FRESULT f_sync(FIL *f) {
    FRESULT r = open_ok(f);
    if (r == FR_OK) fflush(f->f);
    return r;
}

static void info(const char *p, const char *name, FILINFO *fi) {
    struct stat st;
    memset(fi, 0, sizeof *fi);
    snprintf(fi->fname, sizeof fi->fname, "%s", name);
    short_of(name, fi->altname);
    if (stat(p, &st) != 0) return;
    if (S_ISDIR(st.st_mode)) fi->fattrib |= AM_DIR;
    else fi->fsize = (FSIZE_t)st.st_size;
    if (!(st.st_mode & S_IWUSR)) fi->fattrib |= AM_RDO;
    fi->fdate = (WORD)((uint32_t)st.st_mtime >> 16);
    fi->ftime = (WORD)st.st_mtime;
}

FRESULT f_stat(const char *path, FILINFO *fi) {
    char p[1024];
    bool found;
    FRESULT r = find(path, p, &found);
    if (r != FR_OK) return r;
    if (!found) return FR_NO_FILE;
    if (!strcmp(p, s_root)) return FR_INVALID_NAME;   /* the root has no entry */
    info(p, strrchr(p, '/') + 1, fi);
    return FR_OK;
}

FRESULT f_opendir(FF_DIR *d, const char *path) {
    char p[1024];
    bool found;
    d->d = NULL;
    FRESULT r = find(path, p, &found);
    if (r != FR_OK) return r;
    if (!found || !(d->d = opendir(p))) return FR_NO_PATH;
    d->mount = s_gen;
    snprintf(d->path, sizeof d->path, "%s", p);
    return FR_OK;
}

FRESULT f_closedir(FF_DIR *d) {
    if (d->d) closedir((DIR *)d->d);
    d->d = NULL;
    return FR_OK;
}

FRESULT f_readdir(FF_DIR *d, FILINFO *fi) {
    if (!d->d || d->mount != s_gen) return FR_INVALID_OBJECT;
    FRESULT r = volume();
    if (r != FR_OK) return r;
    memset(fi, 0, sizeof *fi);
    struct dirent *e;
    do e = readdir((DIR *)d->d);
    while (e && (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")));
    if (!e) return FR_OK;
    char p[2048];
    snprintf(p, sizeof p, "%s/%s", d->path, e->d_name);
    info(p, e->d_name, fi);
    return FR_OK;
}

FRESULT f_mkdir(const char *path) {
    char p[1024];
    bool found;
    FRESULT r = find(path, p, &found);
    if (r != FR_OK) return r;
    if (found) return FR_EXIST;
    return mkdir(p, 0755) == 0 ? FR_OK : FR_DENIED;
}

FRESULT f_unlink(const char *path) {
    char p[1024];
    bool found;
    FRESULT r = find(path, p, &found);
    if (r != FR_OK) return r;
    if (!found) return FR_NO_FILE;
    struct stat st;
    if (stat(p, &st) == 0 && !(st.st_mode & S_IWUSR)) return FR_DENIED;
    return remove(p) == 0 ? FR_OK : FR_DENIED;
}

FRESULT f_rename(const char *from, const char *to) {
    char a[1024], b[1024];
    bool found;
    FRESULT r = find(from, a, &found);
    if (r != FR_OK) return r;
    if (!found) return FR_NO_FILE;
    if ((r = find(to, b, &found)) != FR_OK) return r;
    if (found) return FR_EXIST;
    return rename(a, b) == 0 ? FR_OK : FR_DENIED;
}

/* ---- the log, and the settings' problems -------------------------------------- */

void log_core1(const char *fmt, ...) {
    if (!g_card.say) return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
}

void log_printf(const char *fmt, ...) {
    if (!g_card.say) return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
}

void settingsio_fail(const char *what, const char *why) {
    log_core1("  settings     : %s: %s\n", what, why);
}
