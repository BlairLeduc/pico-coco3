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
/* A setting's path, or a ROM's by the name the boot found it under, which
 * is as long as FatFs allows (roms.h). */
static char s_path[sizeof ROMS_DIR + sizeof ((roms_report_t *)0)->img_name[0]];
_Static_assert(sizeof s_path >= COCO3_PATH_MAX + sizeof CARTS_DIR, "a setting's path");

cart_kind_t carts_kind(const char *name) {
    if (!name[0]) return CART_NONE;
    if (strcasecmp(name, CARTS_RSDOS) == 0) return CART_RSDOS;
    if (strcasecmp(name, CARTS_SMARTWATCH) == 0) return CART_SMARTWATCH;
    if (strcasecmp(name, CARTS_SSC) == 0) return CART_SSC;
    if (strcasecmp(name, CARTS_ORCH90) == 0) return CART_ORCH90;
    if (strcasecmp(name, CARTS_RS232) == 0) return CART_RS232;
    if (strcasecmp(name, CARTS_SDC) == 0) return CART_SDC;
    if (strcasecmp(name, CARTS_SYM12) == 0) return CART_SYM12;
    if (strcasecmp(name, CARTS_MPI) == 0) return CART_MPI;
    if (strncasecmp(name, CARTS_GMC, sizeof CARTS_GMC - 1u) == 0) return CART_GMC;
    return CART_ROM;
}

const char *carts_image(const char *name) {
    return carts_kind(name) == CART_GMC ? name + sizeof CARTS_GMC - 1u : name;
}

/* Whether a slot's ROM is in g_cart_banks: by its name, or by its length
 * once it is read. */
static bool banked(const slot_media_t *sm) {
    cart_kind_t k = carts_kind(sm->name);
    return sm->len && (k == CART_GMC || (k == CART_ROM && cart_banked_len(sm->len)));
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
 * max bytes and the window's; or, for a Games Master Cartridge (gmc), or
 * where it is larger than the window, into g_cart_banks, unless one is
 * there already (taken): NULL, or why not. */
static const char *read_image(const char *name, uint8_t *dst, uint32_t max, bool gmc, bool taken,
                              uint32_t *len) {
    if (name[0] == '/') snprintf(s_path, sizeof s_path, "%s", name);
    else snprintf(s_path, sizeof s_path, "%s/%s", CARTS_DIR, name);
    if (f_open(&s_f, s_path, FA_READ) != FR_OK) return "NOT ON THE CARD";
    FSIZE_t size = f_size(&s_f);
    const char *why = NULL;
    if (size == 0) why = "EMPTY";
    else if (size > COCO3_BANKED_MAX) why = "OVER 256K";
    else if (gmc || cart_banked_len((size_t)size)) {
        if (taken) why = "ONE GAMES MASTER";   /* cart.h */
        else if (!g_cart_banks) why = "NO PSRAM";
        dst = g_cart_banks;
    } else if (cart_room((size_t)size) > max) why = CARTS_NO_ROOM;
    UINT got = 0;
    if (!why && (f_read(&s_f, dst, (UINT)size, &got) != FR_OK || got != size)) why = "NOT READABLE";
    f_close(&s_f);
    *len = why ? 0 : (uint32_t)size;
    return why;
}

/* A cartridge image from its file in /coco/roms/, as the boot found it
 * (r), into dst, checked again by its SHA-1: the card may have changed
 * since the boot looked. NULL, or why not. */
static const char *read_known(const roms_report_t *r, cart_img_t id, uint8_t *dst, uint32_t max) {
    static char why[41];
    const cart_img_info_t *im = &cart_images[id];
    snprintf(why, sizeof why, "NO %.36s", im->file);
    if (!r->img_found[id]) return why;
    if (max < im->size) return CARTS_NO_ROOM;
    snprintf(s_path, sizeof s_path, "%s/%s", ROMS_DIR, r->img_name[id]);
    if (f_open(&s_f, s_path, FA_READ) != FR_OK) return why;
    UINT got = 0;
    /* Alone, or as LOADM has it (cart_image_skip): its SHA-1 says. */
    bool ok = f_lseek(&s_f, f_size(&s_f) > im->size ? CART_LOADM_HEAD : 0u) == FR_OK &&
              f_read(&s_f, dst, im->size, &got) == FR_OK && got == im->size;
    f_close(&s_f);
    uint8_t d[SHA1_DIGEST_LEN];
    if (ok) sha1(dst, im->size, d);
    if (!ok || cart_image_of(d, im->size) != id) return why;
    return NULL;
}

const char *carts_load(port_media_t *pm, const roms_report_t *r) {
    static char why[41];
    const char *first = NULL;
    uint32_t at = 0;
    pm->sdc_bank1 = false;
    bool sdc = false;
    bool rsdos = false, ssc = false, rs232 = false, sym12 = false, gmc = false;
    for (unsigned s = 0; s < COCO3_MPI_SLOTS; s++) {
        slot_media_t *sm = &pm->slot[s];
        sm->at = sm->len = 0;
        cart_kind_t k = carts_kind(sm->name);
        if (k != CART_ROM && k != CART_RSDOS && k != CART_SSC && k != CART_ORCH90 && k != CART_RS232 &&
            k != CART_SDC && k != CART_SYM12 && k != CART_GMC)
            continue;
        const char *err;
        uint32_t len = 0, max = COCO3_CART_POOL - at;
        if ((k == CART_RSDOS || k == CART_SDC) && rsdos) {
            err = "ONE DISK CONTROLLER";   /* cart.h */
        } else if (k == CART_SDC) {
            err = read_known(r, CART_IMG_SDC, g_cart_pool + at, max);
            len = cart_images[CART_IMG_SDC].size;
            rsdos = sdc = err == NULL;
        } else if (k == CART_RSDOS) {
            err = read_known(r, CART_IMG_DISK, g_cart_pool + at, max);
            len = COCO3_DISK_ROM_SIZE;
            rsdos = err == NULL;
        } else if (k == CART_SSC && ssc) {
            err = "ONE SPEECH/SOUND";      /* cart.h */
        } else if (k == CART_SSC) {
            err = read_known(r, CART_IMG_SSC_PIC, g_cart_pool + at, max);
            if (!err) err = read_known(r, CART_IMG_SSC_AL2, g_cart_pool + at + TMS7000_ROM_SIZE,
                                       max - TMS7000_ROM_SIZE);
            len = CARTS_SSC_BYTES;
            ssc = err == NULL;
        } else if (k == CART_SYM12 && sym12) {
            err = "ONE SYMPHONY 12";       /* cart.h */
        } else if (k == CART_SYM12) {
            sym12 = true;   /* no ROM: nothing in the pool */
            continue;
        } else if (k == CART_ORCH90) {
            err = read_known(r, CART_IMG_ORCH90, g_cart_pool + at, max);
            len = cart_images[CART_IMG_ORCH90].size;
        } else if (k == CART_RS232 && rs232) {
            err = "ONE RS-232 PAK";        /* cart.h */
        } else if (k == CART_RS232) {
            /* Without its ROM, its 6551 alone: nothing in the pool. */
            rs232 = true;
            if (!r->img_found[CART_IMG_RS232]) {
                log_core1("  cart         : the RS-232 pak without %s: its 6551 alone\n",
                          cart_images[CART_IMG_RS232].file);
                continue;
            }
            err = read_known(r, CART_IMG_RS232, g_cart_pool + at, max);
            len = cart_images[CART_IMG_RS232].size;
            rs232 = err == NULL;
        } else {
            err = read_image(carts_image(sm->name), g_cart_pool + at, max, k == CART_GMC, gmc, &len);
        }
        if (err) len = 0;
        uint32_t room = err ? 0 : k == CART_SSC ? CARTS_SSC_BYTES : cart_room(len);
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
        sm->at = at;
        sm->len = len;
        if (banked(sm)) {
            /* None of the pool's. */
            gmc = true;
            sm->at = 0;
            cart_banked_finish(g_cart_banks, len);
            continue;
        }
        if (k != CART_SSC) cart_pool_finish(g_cart_pool + at, len);
        at += room;
    }
    /* The CoCo SDC's bank 1, last, so that it takes no cartridge's room;
     * without it, erased. */
    if (sdc && !read_known(r, CART_IMG_DISK, g_cart_pool + at, COCO3_CART_POOL - at)) {
        pm->sdc_bank1 = true;
        pm->sdc_bank1_at = at;
    }
    return first;
}

const char *carts_from_card(port_media_t *pm, const settings_t *st, const roms_report_t *r) {
    carts_from_settings(pm, st);
    /* The default fits the controller only where Disk BASIC is on the
     * card (settings.h): without it, quietly none. */
    if (!r->img_found[CART_IMG_DISK] && carts_drop_rsdos(pm))
        log_core1("  cart         : the RS-DOS controller taken out: no Disk BASIC 1.1 in %s\n",
                  ROMS_DIR);
    return carts_load(pm, r);
}

bool carts_list(dirlist_t *l) {
    static DIR dir;
    static FILINFO fi;
    dirlist_clear(l);
    if (f_opendir(&dir, CARTS_DIR) != FR_OK) return false;
    FRESULT fr;
    while ((fr = f_readdir(&dir, &fi)) == FR_OK && fi.fname[0]) {
        if (fi.fname[0] == '.' || (fi.fattrib & (AM_HID | AM_SYS | AM_DIR))) continue;
        if (fi.fsize == 0 || fi.fsize > COCO3_BANKED_MAX) continue;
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

/* A slot's kind, or none where a ROM it needs did not load; the
 * SmartWatch and the Symphony 12 have none to have loaded, nor the RS-232
 * pak's 6551. */
static cart_kind_t loaded(const slot_media_t *sm) {
    cart_kind_t k = carts_kind(sm->name);
    bool needs = k == CART_ROM || k == CART_RSDOS || k == CART_SSC || k == CART_ORCH90 ||
                 k == CART_SDC || k == CART_GMC;
    if (needs && !sm->len) return CART_NONE;
    return banked(sm) ? CART_GMC : k;
}

void carts_config(const port_media_t *pm, coco3_config_t *cfg) {
    for (unsigned s = 0; s < COCO3_MPI_SLOTS; s++) cfg->slot[s] = CART_NONE;
    if (pm->mpi) {
        cfg->cart = CART_MPI;
        cfg->mpi_switch = pm->mpi_switch;
        for (unsigned s = 0; s < COCO3_MPI_SLOTS; s++) cfg->slot[s] = loaded(&pm->slot[s]);
    } else {
        cfg->cart = loaded(&pm->slot[0]);
    }
}

bool carts_place(const port_media_t *pm, coco3_t *m) {
    bool ok = true;
    for (unsigned s = 0; s < COCO3_MPI_SLOTS; s++) {
        const slot_media_t *sm = &pm->slot[s];
        if (!sm->len) continue;
        if (carts_kind(sm->name) == CART_SSC)
            ok &= coco3_ssc_roms_placed(m, sm->at, sm->at + TMS7000_ROM_SIZE);
        else if (banked(sm))
            ok &= coco3_banked_placed(m, s, sm->len);
        else
            ok &= coco3_slot_rom_placed(m, s, sm->at, sm->len);
    }
    if (pm->sdc_bank1) ok &= coco3_sdc_bank1_placed(m, pm->sdc_bank1_at);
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
    case CART_SSC:        return "Speech/Sound";
    case CART_ORCH90:     return "Orchestra-90";
    case CART_RS232:      return "RS-232 pak";
    case CART_SDC:        return "CoCo SDC";
    case CART_SYM12:      return "Symphony 12";
    case CART_MPI:        return "Multi-Pak";
    default:              return base_of(carts_image(name));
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
