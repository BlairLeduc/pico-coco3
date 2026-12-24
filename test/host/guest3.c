/* guest3.c — a real CoCo 3 on the host (guest3.h). */

#include "guest3.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sha1.h"

uint32_t guest3_crc32(const uint8_t *p, size_t n) {
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) {
        c ^= p[i];
        for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (uint32_t)-(int32_t)(c & 1u));
    }
    return ~c;
}

const uint8_t *guest3_find_rom(const char **dir) {
    static uint8_t img[COCO3_ROM_SIZE];
    static bool found;
    static char where[1024];
    const char *d = getenv("PICO_COCO3_ROMS");
    if (!d || !*d) d = PICO_COCO3_SOURCE_DIR "/roms";
    snprintf(where, sizeof where, "%s", d);
    if (dir) *dir = where;
    if (found) return img;
    DIR *dp = opendir(where);
    if (!dp) return NULL;
    struct dirent *e;
    while (!found && (e = readdir(dp)) != NULL) {
        char path[2048];
        snprintf(path, sizeof path, "%s/%s", where, e->d_name);
        FILE *f = fopen(path, "rb");
        if (!f) continue;
        uint8_t buf[COCO3_ROM_SIZE + 3];
        size_t n = fread(buf, 1, sizeof buf, f);
        fclose(f);
        /* The image alone, or after a two-byte header, as some tools
         * write it (the owner's copy has $00 $80 first). */
        size_t skip = n == COCO3_ROM_SIZE + 2u ? 2u : 0u;
        if (n - skip == COCO3_ROM_SIZE && guest3_crc32(buf + skip, COCO3_ROM_SIZE) == GUEST3_ROM_CRC) {
            memcpy(img, buf + skip, COCO3_ROM_SIZE);
            found = true;
        }
    }
    closedir(dp);
    return found ? img : NULL;
}

const uint8_t *guest3_find_image(cart_img_t id) {
    static uint8_t img[CART_IMGS][COCO3_CART_SIZE];
    static bool found[CART_IMGS];
    if (id >= CART_IMGS) return NULL;
    if (found[id]) return img[id];
    const char *where;
    (void)guest3_find_rom(&where);
    DIR *dp = opendir(where);
    if (!dp) return NULL;
    struct dirent *e;
    uint32_t size = cart_images[id].size;
    while (!found[id] && (e = readdir(dp)) != NULL) {
        char path[2048];
        snprintf(path, sizeof path, "%s/%s", where, e->d_name);
        FILE *f = fopen(path, "rb");
        if (!f) continue;
        static uint8_t buf[COCO3_CART_SIZE + 1];
        uint32_t skip;
        size_t n = fread(buf, 1, sizeof buf, f);
        fclose(f);
        uint8_t h[SHA1_DIGEST_LEN];
        skip = n > CART_LOADM_HEAD ? cart_image_skip(buf, n) : 0u;
        if (skip) n -= CART_LOADM_HEAD + CART_LOADM_TAIL;
        if (n != size) continue;
        sha1(buf + skip, n, h);
        if (cart_image_of(h, n) == id) {
            memcpy(img[id], buf + skip, n);
            found[id] = true;
        }
    }
    closedir(dp);
    return found[id] ? img[id] : NULL;
}

const uint8_t *guest3_find_disk_rom(void) {
    return guest3_find_image(CART_IMG_DISK);
}

static void build(guest3_t *g, unsigned ram_k, coco3_cpu_t cpu, const uint8_t *rom,
                  const uint8_t *disk) {
    coco3_config_t cfg;
    coco3_config_default(&cfg);
    cfg.ram_k = ram_k;
    cfg.cpu = cpu;
    if (disk) cfg.cart = CART_RSDOS;
    coco3_init(&g->m, &cfg, g->ram);
    coco3_load_rom(&g->m, rom, COCO3_ROM_SIZE);   /* load, then power on */
    if (disk) coco3_load_cart(&g->m, disk, COCO3_DISK_ROM_SIZE);
    coco3_power_on(&g->m);
    keymatrix_init(&g->k);
    g->after_field = NULL;
}

void guest3_build(guest3_t *g, unsigned ram_k, coco3_cpu_t cpu, const uint8_t *rom) {
    build(g, ram_k, cpu, rom, NULL);
}

void guest3_build_disk(guest3_t *g, unsigned ram_k, coco3_cpu_t cpu, const uint8_t *rom,
                       const uint8_t *disk) {
    build(g, ram_k, cpu, rom, disk);
}

void guest3_build_mpi(guest3_t *g, unsigned ram_k, const uint8_t *rom, const uint8_t *disk,
                      const cart_kind_t kinds[COCO3_MPI_SLOTS], unsigned sw,
                      const uint8_t *const imgs[COCO3_MPI_SLOTS], const size_t lens[COCO3_MPI_SLOTS]) {
    coco3_config_t cfg;
    coco3_config_default(&cfg);
    cfg.ram_k = ram_k;
    cfg.cart = CART_MPI;
    cfg.mpi_switch = (uint8_t)sw;
    for (unsigned s = 0; s < COCO3_MPI_SLOTS; s++) cfg.slot[s] = kinds[s];
    coco3_init(&g->m, &cfg, g->ram);
    coco3_load_rom(&g->m, rom, COCO3_ROM_SIZE);
    for (unsigned s = 0; s < COCO3_MPI_SLOTS; s++) {
        if (kinds[s] == CART_RSDOS && disk) coco3_load_slot_rom(&g->m, s, disk, COCO3_DISK_ROM_SIZE);
        else if (imgs && imgs[s]) coco3_load_slot_rom(&g->m, s, imgs[s], lens[s]);
    }
    coco3_power_on(&g->m);
    keymatrix_init(&g->k);
    g->after_field = NULL;
}

const char *guest3_row(const coco3_t *m, int r) {
    static char row[33];
    for (int c = 0; c < 32; c++) {
        int32_t i = coco3_ram_index(m, (uint16_t)(0x0400 + r * 32 + c));
        uint8_t v = i < 0 ? 0x60u : m->ram[i];
        uint8_t ch = v & 0x3Fu;
        ch = ch < 0x20u ? (uint8_t)(ch + 0x40u) : ch;   /* VDG to ASCII */
        row[c] = (v & 0x80u) ? '#' : (char)ch;
    }
    row[32] = 0;
    return row;
}

void guest3_fields(guest3_t *g, int n) {
    for (int i = 0; i < n; i++) {
        keymatrix_field(&g->k, &g->m);
        coco3_run_field(&g->m);
        if (g->after_field) g->after_field(g);
    }
}

static bool settle(guest3_t *g, int max) {
    for (int f = 0; f < max && !keymatrix_idle(&g->k); f++) guest3_fields(g, 1);
    return keymatrix_idle(&g->k);
}

void guest3_type(guest3_t *g, const char *s) {
    for (; *s; s++) {
        uint8_t ch = (uint8_t)*s;
        if (ch >= 'A' && ch <= 'Z') ch = (uint8_t)(ch - 'A' + 'a');
        picocalc_event_t ev[COCO3_KEY_TEXT_EVENTS];
        unsigned n = keymap_picocalc_text(ch, ev);
        if (n == 0) fprintf(stderr, "guest3_type: no PicoCalc key for 0x%02X\n", ch);
        for (unsigned i = 0; i < n; i++) keymatrix_event(&g->k, ev[i].state, ev[i].code);
        if (!settle(g, 100)) fprintf(stderr, "guest3_type: 0x%02X still held after 100 fields\n", ch);
    }
    guest3_fields(g, 10);
}

void guest3_press(guest3_t *g, uint8_t code, bool shift) {
    if (shift) keymatrix_event(&g->k, KEY_EV_PRESSED, PICOCALC_KEY_SHIFT_L);
    keymatrix_event(&g->k, KEY_EV_PRESSED, code);
    keymatrix_event(&g->k, KEY_EV_RELEASED, code);
    if (shift) keymatrix_event(&g->k, KEY_EV_RELEASED, PICOCALC_KEY_SHIFT_L);
    if (!settle(g, 100)) fprintf(stderr, "guest3_press: 0x%02X still held after 100 fields\n", code);
}

int guest3_find_row(const coco3_t *m, const char *s, int from) {
    for (int r = from; r < 16; r++)
        if (!strncmp(guest3_row(m, r), s, strlen(s))) return r;
    return -1;
}

bool guest3_boot(guest3_t *g, unsigned max) {
    for (unsigned f = 0; f < max; f++) {
        coco3_run_field(&g->m);
        if (g->after_field) g->after_field(g);
        for (int r = 0; r < 16; r++)
            if (!strncmp(guest3_row(&g->m, r), "OK", 2)) return true;
    }
    return false;
}
