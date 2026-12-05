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
    FIL f;
    if (f_open(&f, path, FA_READ) != FR_OK) return false;
    bool ok = f_lseek(&f, size - COCO3_ROM_SIZE) == FR_OK;
    UINT got = 0;
    if (ok) ok = f_read(&f, rom, COCO3_ROM_SIZE, &got) == FR_OK && got == COCO3_ROM_SIZE;
    f_close(&f);
    if (!ok) return false;
    uint8_t d[SHA1_DIGEST_LEN];
    sha1(rom, COCO3_ROM_SIZE, d);
    return memcmp(d, coco3_rom_sha1, sizeof d) == 0;
}

void roms_load(uint8_t rom[COCO3_ROM_SIZE], roms_report_t *r) {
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
    DIR dir;
    if (f_opendir(&dir, ROMS_DIR) == FR_OK) {
        FILINFO fi;
        while (f_readdir(&dir, &fi) == FR_OK && fi.fname[0]) {
            if (fi.fattrib & AM_DIR) continue;
            if (fi.fsize < COCO3_ROM_SIZE || fi.fsize > COCO3_ROM_SIZE + HEADER_MAX) continue;
            char path[sizeof ROMS_DIR + 1 + sizeof fi.fname];
            snprintf(path, sizeof path, "%s/%s", ROMS_DIR, fi.fname);
            r->looked++;
            if (try_file(path, fi.fsize, rom)) {
                r->state = ROMS_FOUND;
                snprintf(r->name, sizeof r->name, "%s", fi.fname);
                break;
            }
        }
        f_closedir(&dir);
    }
    storage_unmount();
    if (r->state != ROMS_FOUND) memset(rom, 0, COCO3_ROM_SIZE);
    r->us = time_us_32() - t0;
}
