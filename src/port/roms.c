/* roms.c — Super Extended Color BASIC off the card (roms.h). */

#include "roms.h"

#include <stdio.h>
#include <string.h>

#include "ff.h"
#include "pico/stdlib.h"

#include "coco3.h"
#include "sd.h"
#include "sha1.h"
#include "storage.h"

#define HEADER_MAX 256u

/* FatFs's objects static, not on core 1's 2 KB stack: a FIL carries a
 * 512-byte buffer, and the helpers inlined into roms_load reserve theirs
 * all at once (hardware-notes.md §2.3). M7's second helper would have
 * put two there; made static, core 1 peaked at 804 of 2,048 bytes on the
 * board, against 1,928 under the firmware before it (design.md §6 M7). */
static FIL     s_f;
static DIR     s_dir;
static FILINFO s_fi;
static char    s_path[sizeof ROMS_DIR + 1 + sizeof s_fi.fname];

const char *roms_state_str(roms_state_t s) {
    switch (s) {
    case ROMS_NO_CARD:   return "no card";
    case ROMS_NO_VOLUME: return "no FAT volume on the card";
    case ROMS_NOT_FOUND: return "no file in " ROMS_DIR " has its SHA-1";
    case ROMS_FOUND:     return "found";
    }
    return "?";
}

/* The file's last 32 KB into rom, hashed as they come. */
static bool try_file(const char *path, FSIZE_t size, uint8_t rom[COCO3_ROM_SIZE]) {
    if (f_open(&s_f, path, FA_READ) != FR_OK) return false;
    bool ok = f_lseek(&s_f, size - COCO3_ROM_SIZE) == FR_OK;
    UINT got = 0;
    if (ok) ok = f_read(&s_f, rom, COCO3_ROM_SIZE, &got) == FR_OK && got == COCO3_ROM_SIZE;
    f_close(&s_f);
    if (!ok) return false;
    uint8_t d[SHA1_DIGEST_LEN];
    sha1(rom, COCO3_ROM_SIZE, d);
    return memcmp(d, coco3_rom_sha1, sizeof d) == 0;
}

/* Whether len is a cartridge image's size (cart_images), alone or as
 * LOADM has it (cart_image_skip). */
static bool img_size(FSIZE_t len) {
    for (unsigned i = 0; i < CART_IMGS; i++)
        if (len == cart_images[i].size || len == cart_images[i].size + CART_LOADM_HEAD + CART_LOADM_TAIL)
            return true;
    return false;
}

/* A file of a cartridge image's size, hashed a piece at a time: which
 * image it is, or CART_IMGS. */
static cart_img_t try_image(const char *path, FSIZE_t len) {
    static uint8_t piece[512];
    static sha1_t h;
    if (f_open(&s_f, path, FA_READ) != FR_OK) return CART_IMGS;
    sha1_init(&h);
    UINT five = 0;
    bool ok = f_read(&s_f, piece, CART_LOADM_HEAD, &five) == FR_OK && five == CART_LOADM_HEAD;
    uint32_t skip = ok ? cart_image_skip(piece, (size_t)len) : 0u;
    ok = ok && f_lseek(&s_f, skip) == FR_OK;
    if (skip) len -= CART_LOADM_HEAD + CART_LOADM_TAIL;
    FSIZE_t left = len;
    while (ok && left) {
        UINT want = left < sizeof piece ? (UINT)left : (UINT)sizeof piece, got = 0;
        ok = f_read(&s_f, piece, want, &got) == FR_OK && got == want;
        if (ok) sha1_update(&h, piece, got);
        left -= want;
    }
    f_close(&s_f);
    if (!ok) return CART_IMGS;
    uint8_t d[SHA1_DIGEST_LEN];
    sha1_final(&h, d);
    return cart_image_of(d, (size_t)len);
}

/* Disk BASIC's file, known by its SHA-1, into disk. */
static bool read_disk(const char *path, FSIZE_t len, uint8_t disk[COCO3_DISK_ROM_SIZE]) {
    if (f_open(&s_f, path, FA_READ) != FR_OK) return false;
    UINT got = 0;
    bool ok = f_lseek(&s_f, len > COCO3_DISK_ROM_SIZE ? CART_LOADM_HEAD : 0u) == FR_OK &&
              f_read(&s_f, disk, COCO3_DISK_ROM_SIZE, &got) == FR_OK && got == COCO3_DISK_ROM_SIZE;
    f_close(&s_f);
    return ok;
}

void roms_load(uint8_t rom[COCO3_ROM_SIZE], uint8_t disk[COCO3_DISK_ROM_SIZE], roms_report_t *r) {
    uint32_t t0 = time_us_32();
    memset(r, 0, sizeof *r);
    if (!sd_present()) {
        r->state = ROMS_NO_CARD;
        r->us = time_us_32() - t0;
        return;
    }
    r->fresult = storage_mount();
    if (r->fresult != 0) {
        r->state = ROMS_NO_VOLUME;
        r->us = time_us_32() - t0;
        return;
    }
    r->state = ROMS_NOT_FOUND;
    if (f_opendir(&s_dir, ROMS_DIR) == FR_OK) {
        while (f_readdir(&s_dir, &s_fi) == FR_OK && s_fi.fname[0]) {
            if (s_fi.fattrib & AM_DIR) continue;
            snprintf(s_path, sizeof s_path, "%s/%s", ROMS_DIR, s_fi.fname);
            if (img_size(s_fi.fsize)) {
                /* Only Disk BASIC is read in now; the others when a slot
                 * is given one (carts_load), checked again then. */
                cart_img_t id = try_image(s_path, s_fi.fsize);
                if (id != CART_IMGS && !r->img_found[id] &&
                    (id != CART_IMG_DISK || read_disk(s_path, s_fi.fsize, disk))) {
                    r->img_found[id] = true;
                    snprintf(r->img_name[id], sizeof r->img_name[id], "%s", s_fi.fname);
                }
                continue;
            }
            if (r->state == ROMS_FOUND) continue;
            if (s_fi.fsize < COCO3_ROM_SIZE || s_fi.fsize > COCO3_ROM_SIZE + HEADER_MAX) continue;
            r->looked++;
            if (try_file(s_path, s_fi.fsize, rom)) {
                r->state = ROMS_FOUND;
                snprintf(r->name, sizeof r->name, "%s", s_fi.fname);
            }
        }
        f_closedir(&s_dir);
    }
    storage_unmount();
    if (r->state != ROMS_FOUND) memset(rom, 0, COCO3_ROM_SIZE);
    if (!r->img_found[CART_IMG_DISK]) memset(disk, 0, COCO3_DISK_ROM_SIZE);
    r->us = time_us_32() - t0;
}
