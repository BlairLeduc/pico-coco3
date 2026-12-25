/* snapio.c — our save states on the card (snapio.h, design.md §6 M12,
 * M13). pico-coco's, with this machine's media: the four drives and the
 * port's slots. */

#include "snapio.h"

#include <stdio.h>
#include <string.h>

#include "ff.h"
#include "pico/stdlib.h"

#include "carts.h"
#include "core0.h"
#include "dirlist.h"
#include "dskio.h"
#include "sdcio.h"
#include "handoff.h"
#include "kbd.h"
#include "log.h"

static FIL s_file;
/* The state's media, from the check to the load; what the menu should
 * say about them; and the file snapio_check passed, for snapio_load. */
static snap_media_t s_media;
static char s_said[41];
static char s_from[40];

static const char *base(const char *path) {
    const char *b = strrchr(path, '/');
    return b ? b + 1 : path;
}

static void path(char *out, size_t cap, unsigned slot, const char *ext) {
    snprintf(out, cap, SNAPIO_DIR "/SLOT%u.%s", slot + 1u, ext);
}

/* The keyboard polled between pieces of a long file, as the menu's loop
 * polls it: 2 MB goes to the card in seconds, and the keyboard's MCU
 * resets its bus after 2.5 s without a transaction (hardware-notes.md
 * §6.1). What is pressed meanwhile waits for the menu. */
#define POLL_US 100000u
static uint32_t s_polled;

static void keep_polling(void) {
    if (time_us_32() - s_polled < POLL_US) return;
    s_polled = time_us_32();
    g_c1.key_events += kbd_poll();
    g_c1.polls++;
}

static bool fwrite_cb(void *ctx, const uint8_t *src, size_t n) {
    UINT w = 0;
    keep_polling();
    return f_write((FIL *)ctx, src, (UINT)n, &w) == FR_OK && w == n;
}

static bool fread_cb(void *ctx, uint8_t *dst, size_t n) {
    UINT r = 0;
    keep_polling();
    return f_read((FIL *)ctx, dst, (UINT)n, &r) == FR_OK && r == n;
}

snap_status_t snapio_save(const coco3_t *m, unsigned slot, uint32_t *us, uint32_t *bytes) {
    *us = 0;
    *bytes = 0;
    if (m->port.sdc_slot >= 0) return SNAP_SDC;
    if (coco3_disk_busy(m)) return SNAP_BUSY;
    uint32_t t0 = time_us_32();
    char tmp[40], dst[40];
    path(tmp, sizeof tmp, slot, "NEW");
    path(dst, sizeof dst, slot, "SAV");
    (void)f_mkdir("/coco");
    (void)f_mkdir(SNAPIO_DIR);

    /* A save cut off between the unlink and the rename left only the
     * .NEW, which snapio_check takes as the slot: make it the slot before
     * it is overwritten; if it cannot be, the save stops there, as
     * FA_CREATE_ALWAYS would empty the only state the slot has. */
    static FILINFO fi;   /* 270 bytes with long names: not on the stack */
    if (f_stat(dst, &fi) == FR_NO_FILE && f_stat(tmp, &fi) == FR_OK && f_rename(tmp, dst) != FR_OK) {
        *us = time_us_32() - t0;
        return SNAP_IO;
    }

    /* The drives as they are, so that a load puts them back; and each
     * slot's name as the settings write it (carts.h), so that a load into
     * another port can fit this one. */
    memset(&s_media, 0, sizeof s_media);
    for (unsigned d = 0; d < SNAP_DRIVES; d++)
        snprintf(s_media.disk[d], sizeof s_media.disk[d], "%s", dskio_inserted(d));
    for (unsigned i = 0; i < SNAP_SLOTS && i < COCO3_MPI_SLOTS; i++)
        if (m->port.slot[i].kind != CART_NONE)
            snprintf(s_media.cart[i], sizeof s_media.cart[i], "%s", g_boot.port.slot[i].name);

    snap_status_t st = SNAP_IO;
    if (f_open(&s_file, tmp, FA_WRITE | FA_CREATE_ALWAYS) == FR_OK) {
        st = snapshot_save(m, &s_media, fwrite_cb, &s_file);
        *bytes = (uint32_t)f_size(&s_file);
        FRESULT fc = f_close(&s_file);
        if (st == SNAP_OK && fc != FR_OK) st = SNAP_IO;
        if (st != SNAP_OK) {
            (void)f_unlink(tmp);
        } else {
            /* The publish. Between the unlink and the rename only
             * SLOTn.NEW exists, and snapio_check takes it. */
            (void)f_unlink(dst);
            st = f_rename(tmp, dst) == FR_OK ? SNAP_OK : SNAP_IO;
        }
    }
    *us = time_us_32() - t0;
    return st;
}

/* Two passes over one file: check, then load (snapshot.h). */
static snap_status_t check_file(const coco3_t *m, const char *p, snap_info_t *info) {
    if (f_open(&s_file, p, FA_READ) != FR_OK) return SNAP_IO;
    snap_status_t st = snapshot_check(m, fread_cb, &s_file, info, &s_media);
    f_close(&s_file);
    return st;
}

snap_status_t snapio_check(const coco3_t *m, unsigned slot, snap_info_t *info, bool *recovered) {
    char main_path[40], tmp[40];
    path(main_path, sizeof main_path, slot, "SAV");
    path(tmp, sizeof tmp, slot, "NEW");
    *recovered = false;
    s_said[0] = 0;
    s_from[0] = 0;
    memset(info, 0, sizeof *info);
    snap_status_t st = check_file(m, main_path, info);
    const char *from = main_path;
    if (st == SNAP_IO || st == SNAP_CORRUPT || st == SNAP_NOT_SNAPSHOT) {
        /* Missing or damaged: an interrupted publish leaves a whole .NEW.
         * A state that is whole but for another machine is not damage,
         * and is reported as it is. */
        snap_info_t alt = *info;
        snap_status_t t = check_file(m, tmp, &alt);
        if (t == SNAP_OK || snapshot_other_machine(t)) {
            *recovered = true;
            *info = alt;
            st = t;
            from = tmp;
        }
    }
    if (st == SNAP_OK || snapshot_other_machine(st)) snprintf(s_from, sizeof s_from, "%s", from);
    return st;
}

/* Whether a state's cartridge may be read: a bare name, or a path in
 * the cartridges' folder, as the settings file names them (carts.h), and
 * nothing that names a way out of it; as disk_allowed below. */
static bool cart_allowed(const char *p) {
    if (strstr(p, "..") || strchr(p, '\\')) return false;
    return p[0] != '/' || dirlist_within(p, CARTS_DIR);
}

const char *snapio_power_on(coco3_t *m, const snap_info_t *info, snap_status_t *st) {
    static char why[41];
    *st = SNAP_OTHER_ROM;
    if (!info->rom_known) return "ITS ROM IS NOT THIS ONE";
    /* The port, each slot by the kind the state has and a ROM's by the
     * name its media carry, read into the pool here; snapshot_load checks
     * each ROM's bytes by their SHA-1 once the machine is powered on
     * (design.md §6 M13). */
    *st = SNAP_OTHER_MACHINE;
    static port_media_t want;
    memset(&want, 0, sizeof want);
    want.mpi = info->mpi;
    want.mpi_switch = info->mpi_switch;
    for (unsigned i = 0; i < SNAP_SLOTS && i < COCO3_MPI_SLOTS; i++) {
        const char *name = "";
        switch (info->slot[i]) {
        case CART_RSDOS:
            if (!info->rsdos_known) return "ITS DISK BASIC IS NOT 1.1";
            if (!g_boot.report.img_found[CART_IMG_DISK]) return "IT NEEDS DISK BASIC 1.1";
            name = CARTS_RSDOS;
            break;
        case CART_SMARTWATCH: name = CARTS_SMARTWATCH; break;
        case CART_SSC:        name = CARTS_SSC; break;
        case CART_SYM12:      name = CARTS_SYM12; break;
        /* Chosen by name, or an image in /coco/carts/ the media name. */
        case CART_ORCH90:     name = s_media.cart[i][0] ? s_media.cart[i] : CARTS_ORCH90; break;
        case CART_RS232:      name = s_media.cart[i][0] ? s_media.cart[i] : CARTS_RS232; break;
        case CART_ROM:
        case CART_GMC:        name = s_media.cart[i]; break;
        default:              break;
        }
        if ((info->slot[i] == CART_ORCH90 || info->slot[i] == CART_RS232) &&
            carts_kind(name) == CART_ROM && !cart_allowed(name))
            return "ITS CARTRIDGE IS UNNAMED";
        if (info->slot[i] == CART_ROM && (carts_kind(name) != CART_ROM || !cart_allowed(name)))
            return "ITS CARTRIDGE IS UNNAMED";
        /* A Games Master Cartridge's, by its word or an image over 32 KB. */
        if (info->slot[i] == CART_GMC && ((carts_kind(name) != CART_GMC && carts_kind(name) != CART_ROM) ||
                                          !carts_image(name)[0] || !cart_allowed(carts_image(name))))
            return "ITS CARTRIDGE IS UNNAMED";
        snprintf(want.slot[i].name, sizeof want.slot[i].name, "%s", name);
    }
    /* Straight into the machine's pool, which the power-on registers; on
     * a failure the running port's ROMs are read in again, as they were a
     * moment ago. One that has gone from the card since cannot be, and
     * the guest would run on in what the state's left in the pool: the
     * machine is powered on as its port now is instead. */
    const char *err = carts_load(&want, &g_boot.report);
    for (unsigned i = 0; i < SNAP_SLOTS && i < COCO3_MPI_SLOTS; i++) {
        cart_kind_t k = info->slot[i];
        /* The RS-232 pak's ROM, if its state had one: the 6551 alone
         * would not hash the same, and snapshot_check would refuse it. */
        bool needs = k == CART_ROM || k == CART_RSDOS || k == CART_SSC || k == CART_ORCH90 ||
                     k == CART_GMC || (k == CART_RS232 && info->slot_rom[i]);
        if (!needs || want.slot[i].len) continue;
        if (carts_load(&g_boot.port, &g_boot.report)) {
            log_core1("  snapshot     : the running port's ROMs not read again; powered on\n");
            core0_power_on(m, m->cfg.ram_k, m->cfg.cpu, m->cfg.gime);
        }
        if (k == CART_RSDOS) snprintf(why, sizeof why, "NO DISK BASIC ROM");
        else if (k == CART_SSC) snprintf(why, sizeof why, "NO SPEECH/SOUND ROMS");
        else if (k == CART_ORCH90 && carts_kind(s_media.cart[i]) != CART_ROM) snprintf(why, sizeof why, "NO ORCHESTRA-90 ROM");
        else if (k == CART_RS232 && carts_kind(s_media.cart[i]) != CART_ROM) snprintf(why, sizeof why, "NO RS-232 PAK ROM");
        else snprintf(why, sizeof why, "NO %.24s", base(carts_image(s_media.cart[i])));
        log_core1("  snapshot     : its slot %u, %s: %s\n", i + 1u, s_media.cart[i][0] ?
                  s_media.cart[i] : want.slot[i].name, err ? err : "?");
        return why;
    }
    g_boot.port = want;
    sdcio_port(&g_boot.port, &g_ui.set);
    core0_power_on(m, info->ram_k, info->cpu, info->gime);
    *st = SNAP_OK;
    return NULL;
}

/* Whether a state's disk may go into a drive: one in the disks' folder,
 * as the menu and the settings file put them (dskio.h), and nothing that
 * names a way out of it. Only this firmware writes a state, but a file
 * on the card is not proof of that. */
static bool disk_allowed(const char *p) {
    return dirlist_within(p, DSKIO_DIR) && !strstr(p, "/..") && !strchr(p, '\\');
}

/* The state's disks back in their drives, after the load. A disk that
 * has gone, or one outside the disks' folder, leaves its drive empty and
 * does not stop the load (EL §8.5). Every drive that changes is emptied
 * before any is filled: a disk is in one drive at a time (dskio_insert),
 * so two disks swapped since the state would otherwise refuse the
 * first. The track the state had in hand, asked for again by the load
 * (wd_restored), is dropped by a change of disk in its drive, and asked
 * for again once the state's disk is back in. */
static void restore_media(coco3_t *m) {
    wd1793_t *f = coco3_disk_fdc(m);
    if (!f) return;
    const bool had = f->req.get;
    const uint8_t drive = f->req.drive, side = f->req.side, cyl = f->req.cyl;
    bool change[COCO3_DISK_DRIVES] = { false };
    for (unsigned d = 0; d < COCO3_DISK_DRIVES && d < SNAP_DRIVES; d++) {
        change[d] = strcmp(s_media.disk[d], dskio_inserted(d)) != 0;
        if (change[d]) (void)dskio_insert(m, d, "");
    }
    for (unsigned d = 0; d < COCO3_DISK_DRIVES && d < SNAP_DRIVES; d++) {
        if (!change[d] || !s_media.disk[d][0]) continue;
        const char *why = disk_allowed(s_media.disk[d]) ? dskio_insert(m, d, s_media.disk[d])
                                                        : "OUTSIDE " DSKIO_DIR;
        if (why) {
            snprintf(s_said, sizeof s_said, " DISK %.18s MISSING", base(s_media.disk[d]));
            log_core1("  snapshot     : drive %u's %s: %s; the drive is empty\n", d, s_media.disk[d], why);
        }
    }
    if (had && !f->req.get && drive < COCO3_DISK_DRIVES && change[drive] &&
        s_media.disk[drive][0] && strcmp(dskio_inserted(drive), s_media.disk[drive]) == 0) {
        f->req.get = true;
        f->req.drive = drive;
        f->req.side = side;
        f->req.cyl = cyl;
    }
}

const char *snapio_said(void) {
    return s_said;
}

snap_status_t snapio_load(coco3_t *m, bool *changed) {
    *changed = false;
    if (!s_from[0]) return SNAP_IO;
    if (f_open(&s_file, s_from, FA_READ) != FR_OK) return SNAP_IO;
    snap_status_t st = snapshot_load(m, fread_cb, &s_file);
    f_close(&s_file);
    s_from[0] = 0;
    /* Every other refusal comes before anything changes (snapshot.h). */
    *changed = st == SNAP_TORN;
    if (st == SNAP_OK) restore_media(m);
    return st;
}

bool snapio_exists(unsigned slot, snap_info_t *info, uint16_t *date) {
    char p[40];
    static FILINFO fi;
    memset(info, 0, sizeof *info);
    *date = 0;
    path(p, sizeof p, slot, "SAV");
    if (f_stat(p, &fi) != FR_OK) {
        path(p, sizeof p, slot, "NEW");
        if (f_stat(p, &fi) != FR_OK) return false;
    }
    *date = fi.fdate;
    if (f_open(&s_file, p, FA_READ) == FR_OK) {
        if (snapshot_peek(fread_cb, &s_file, info) != SNAP_OK) memset(info, 0, sizeof *info);
        f_close(&s_file);
    }
    return true;
}

/* Deleted only if neither file is left: a .NEW left behind would be
 * found again as the slot (snapio_check). */
bool snapio_delete(unsigned slot) {
    char p[40];
    path(p, sizeof p, slot, "SAV");
    FRESULT a = f_unlink(p);
    path(p, sizeof p, slot, "NEW");
    FRESULT b = f_unlink(p);
    bool gone_a = a == FR_OK || a == FR_NO_FILE, gone_b = b == FR_OK || b == FR_NO_FILE;
    return gone_a && gone_b && (a == FR_OK || b == FR_OK);
}
