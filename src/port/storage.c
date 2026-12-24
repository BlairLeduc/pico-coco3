/* storage.c — the FAT volume on the SD card (storage.h). */

#include "storage.h"

#include "ff.h"

static FATFS    s_fs;
static unsigned s_gen;

int storage_mount(void) {
    s_gen++;
    return (int)f_mount(&s_fs, "", 1);
}

void storage_unmount(void) {
    s_gen++;
    f_unmount("");
}

unsigned storage_generation(void) {
    return s_gen;
}
