/* carts.c — the cartridge port on the card and in the pool (carts.h,
 * design.md §6 M13), pico-coco's. */

#include "carts.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "ff.h"

#include "log.h"
#include "roms.h"
#include "sha1.h"

_Static_assert(COCO3_CART_POOL == 0x8000u, "CARTS_NO_ROOM says 32K");

/* Static, not on core 1's 2 KB stack, as roms.c's (hardware-notes.md
 * §2.3). */
static FIL  s_f;
static char s_path[COCO3_PATH_MAX + 16];

cart_kind_t carts_kind(const char *name) {
    if (!name[0]) return CART_NONE;
    if (strcasecmp(name, CARTS_RSDOS) == 0) return CART_RSDOS;
    if (strcasecmp(name, CARTS_SMARTWATCH) == 0) return CART_SMARTWATCH;
    if (strcasecmp(name, CARTS_MPI) == 0) return CART_MPI;
    return CART_ROM;
}

static void name_slot(slot_media_t *sm, const char *name) {
    memset(sm, 0, sizeof *sm);
    snprintf(sm->name, sizeof sm->name, "%s", name);
}

void carts_from_settings(port_media_t *pm, const settings_t *st) {
    memset(pm, 0, sizeof *pm);
    if (carts_kind(st->cart) != CART_MPI) {
        name_slot(&pm->slot[0], st->cart);
        return;
    }
    pm->mpi = true;
    unsigned sw = st->mpi_switch ? st->mpi_switch : COCO3_MPI_SLOTS;
    pm->mpi_switch = (uint8_t)((sw > COCO3_MPI_SLOTS ? COCO3_MPI_SLOTS : sw) - 1u);
    for (unsigned s = 0; s < COCO3_MPI_SLOTS; s++) {
        /* A Multi-Pak in a slot is not a slot's (cart.h). */
        if (carts_kind(st->slot[s]) != CART_MPI) name_slot(&pm->slot[s], st->slot[s]);
    }
}

/* An image from /coco/carts/ (a bare name) or a path into dst, at most
 * max bytes and the window's: NULL, or why not. */
static const char *read_image(const char *name, uint8_t *dst, uint32_t max, uint32_t *len) {
    if (name[0] == '/') snprintf(s_path, sizeof s_path, "%s", name);
    else snprintf(s_path, sizeof s_path, "%s/%s", CARTS_DIR, name);
    if (f_open(&s_f, s_path, FA_READ) != FR_OK) return "NOT ON THE CARD";
    FSIZE_t size = f_size(&s_f);
    const char *why = NULL;
    if (size == 0) why = "EMPTY";
    else if (size > COCO3_CART_SIZE) why = "OVER 32K";
    else if (cart_room((size_t)size) > max) why = CARTS_NO_ROOM;
    UINT got = 0;
    if (!why && (f_read(&s_f, dst, (UINT)size, &got) != FR_OK || got != size)) why = "NOT READABLE";
    f_close(&s_f);
    *len = why ? 0 : (uint32_t)size;
    return why;
}

/* Disk BASIC 1.1 from its file in /coco/roms/, checked again by its
 * SHA-1: the card may have changed since the boot looked. */
static const char *read_disk_rom(const char *file, uint8_t *dst, uint32_t max, uint32_t *len) {
    *len = 0;
    if (!file || !file[0]) return "NO DISK BASIC";
    if (max < COCO3_DISK_ROM_SIZE) return CARTS_NO_ROOM;
    snprintf(s_path, sizeof s_path, "%s/%s", ROMS_DIR, file);
    if (f_open(&s_f, s_path, FA_READ) != FR_OK) return "NO DISK BASIC";
    UINT got = 0;
    bool ok = f_read(&s_f, dst, COCO3_DISK_ROM_SIZE, &got) == FR_OK && got == COCO3_DISK_ROM_SIZE;
    f_close(&s_f);
    uint8_t d[SHA1_DIGEST_LEN];
    if (ok) sha1(dst, COCO3_DISK_ROM_SIZE, d);
    if (!ok || memcmp(d, coco3_disk_rom_sha1, sizeof d) != 0) return "NO DISK BASIC";
    *len = COCO3_DISK_ROM_SIZE;
    return NULL;
}

const char *carts_load(port_media_t *pm, const char *disk_rom) {
    static char why[41];
    const char *first = NULL;
    uint32_t at = 0;
    bool rsdos = false;
    for (unsigned s = 0; s < COCO3_MPI_SLOTS; s++) {
        slot_media_t *sm = &pm->slot[s];
        sm->at = sm->len = 0;
        cart_kind_t k = carts_kind(sm->name);
        if (k != CART_ROM && k != CART_RSDOS) continue;
        const char *err;
        uint32_t len = 0;
        if (k == CART_RSDOS && rsdos) {
            err = "ONE DISK CONTROLLER";   /* cart.h */
        } else if (k == CART_RSDOS) {
            err = read_disk_rom(disk_rom, g_cart_pool + at, COCO3_CART_POOL - at, &len);
            rsdos = err == NULL;
        } else {
            err = read_image(sm->name, g_cart_pool + at, COCO3_CART_POOL - at, &len);
        }
        uint32_t room = err ? 0 : cart_room(len);
        if (err) {
            log_core1("  cart         : %s%u %s: %s; empty\n", pm->mpi ? "slot " : "",
                      pm->mpi ? s + 1u : 0u, sm->name, err);
            if (!first) {
                /* Fits the menu's status row: the slot, and the reason. */
                if (pm->mpi) snprintf(why, sizeof why, "SLOT %u: %.28s", s + 1u, err);
                else snprintf(why, sizeof why, "%.38s", err);
                first = why;
            }
            name_slot(sm, "");
            continue;
        }
        cart_pool_finish(g_cart_pool + at, len);
        sm->at = at;
        sm->len = len;
        at += room;
    }
    return first;
}

const char *carts_from_card(port_media_t *pm, const settings_t *st, const roms_report_t *r) {
    carts_from_settings(pm, st);
    /* The default fits the controller only where Disk BASIC is on the
     * card (settings.h): without it, quietly none. */
    if (!r->disk_found && carts_drop_rsdos(pm))
        log_core1("  cart         : the RS-DOS controller taken out: no Disk BASIC 1.1 in %s\n",
                  ROMS_DIR);
    return carts_load(pm, r->disk_found ? r->disk_name : "");
}

bool carts_list(dirlist_t *l) {
    static DIR dir;
    static FILINFO fi;
    dirlist_clear(l);
    if (f_opendir(&dir, CARTS_DIR) != FR_OK) return false;
    FRESULT fr;
    while ((fr = f_readdir(&dir, &fi)) == FR_OK && fi.fname[0]) {
        if (fi.fname[0] == '.' || (fi.fattrib & (AM_HID | AM_SYS | AM_DIR))) continue;
        if (fi.fsize == 0 || fi.fsize > COCO3_CART_SIZE) continue;
        (void)dirlist_add(l, fi.fname, 0u, (uint32_t)fi.fsize);
    }
    f_closedir(&dir);
    if (fr != FR_OK) {
        dirlist_clear(l);
        return false;
    }
    dirlist_sort(l);
    return true;
}

bool carts_has(const port_media_t *pm, cart_kind_t k) {
    for (unsigned s = 0; s < COCO3_MPI_SLOTS; s++)
        if (carts_kind(pm->slot[s].name) == k) return true;
    return false;
}

bool carts_drop_rsdos(port_media_t *pm) {
    bool any = false;
    for (unsigned s = 0; s < COCO3_MPI_SLOTS; s++) {
        if (carts_kind(pm->slot[s].name) != CART_RSDOS) continue;
        name_slot(&pm->slot[s], "");
        any = true;
    }
    return any;
}

void carts_config(const port_media_t *pm, coco3_config_t *cfg) {
    for (unsigned s = 0; s < COCO3_MPI_SLOTS; s++) cfg->slot[s] = CART_NONE;
    if (pm->mpi) {
        cfg->cart = CART_MPI;
        cfg->mpi_switch = pm->mpi_switch;
        for (unsigned s = 0; s < COCO3_MPI_SLOTS; s++) {
            cart_kind_t k = carts_kind(pm->slot[s].name);
            /* A ROM that did not load leaves its slot empty. */
            cfg->slot[s] = (k == CART_ROM || k == CART_RSDOS) && !pm->slot[s].len ? CART_NONE : k;
        }
    } else {
        /* As a slot: the SmartWatch has no ROM to have loaded. */
        cart_kind_t k = carts_kind(pm->slot[0].name);
        cfg->cart = (k == CART_ROM || k == CART_RSDOS) && !pm->slot[0].len ? CART_NONE : k;
    }
}

bool carts_place(const port_media_t *pm, coco3_t *m) {
    bool ok = true;
    for (unsigned s = 0; s < COCO3_MPI_SLOTS; s++) {
        const slot_media_t *sm = &pm->slot[s];
        if (sm->len) ok &= coco3_slot_rom_placed(m, s, sm->at, sm->len);
    }
    return ok;
}

static const char *base_of(const char *p) {
    const char *b = strrchr(p, '/');
    return b ? b + 1 : p;
}

const char *carts_label(const char *name) {
    switch (carts_kind(name)) {
    case CART_NONE:       return "None";
    case CART_RSDOS:      return "Disk controller";
    case CART_SMARTWATCH: return "XT-RTC clock";
    case CART_MPI:        return "Multi-Pak";
    default:              return base_of(name);
    }
}

void carts_describe(const port_media_t *pm, char *out, size_t cap) {
    if (!pm->mpi) {
        snprintf(out, cap, "%s", carts_label(pm->slot[0].name));
        return;
    }
    size_t n = (size_t)snprintf(out, cap, "Multi-Pak, the switch at %u:", pm->mpi_switch + 1u);
    for (unsigned s = 0; s < COCO3_MPI_SLOTS && n < cap; s++)
        n += (size_t)snprintf(out + n, cap - n, " %u %s%s", s + 1u, carts_label(pm->slot[s].name),
                              s + 1u < COCO3_MPI_SLOTS ? "," : "");
}
