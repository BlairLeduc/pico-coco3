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

/* A file of Disk BASIC's size into disk, and whether it is the image. */
static bool try_disk(const char *path, uint8_t disk[COCO3_DISK_ROM_SIZE]) {
    if (f_open(&s_f, path, FA_READ) != FR_OK) return false;
    UINT got = 0;
    bool ok = f_read(&s_f, disk, COCO3_DISK_ROM_SIZE, &got) == FR_OK && got == COCO3_DISK_ROM_SIZE;
    f_close(&s_f);
    if (!ok) return false;
    uint8_t d[SHA1_DIGEST_LEN];
    sha1(disk, COCO3_DISK_ROM_SIZE, d);
    return memcmp(d, coco3_disk_rom_sha1, sizeof d) == 0;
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
        while ((r->state != ROMS_FOUND || !r->disk_found) && f_readdir(&s_dir, &s_fi) == FR_OK &&
               s_fi.fname[0]) {
            if (s_fi.fattrib & AM_DIR) continue;
            snprintf(s_path, sizeof s_path, "%s/%s", ROMS_DIR, s_fi.fname);
            if (!r->disk_found && s_fi.fsize == COCO3_DISK_ROM_SIZE && try_disk(s_path, disk)) {
                r->disk_found = true;
                snprintf(r->disk_name, sizeof r->disk_name, "%s", s_fi.fname);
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
    if (!r->disk_found) memset(disk, 0, COCO3_DISK_ROM_SIZE);
    r->us = time_us_32() - t0;
}
