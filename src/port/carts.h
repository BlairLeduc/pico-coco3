/* carts.h — what is in the cartridge port, as the card and the settings
 * name it and as the machine's pool holds it (design.md §6 M13).
 *
 * pico-coco's carts.h (CoCo §12.8) with this machine's kinds. One
 * description, port_media_t, for the boot, the hard reset and snapshots:
 * a cartridge, or a Multi-Pak and its four slots. Each slot is named as
 * the settings file writes it: "" empty, "rsdos" the RS-DOS controller,
 * its ROM Disk BASIC 1.1 from /coco/roms/ (roms.h), "smartwatch" the
 * SmartWatch (smartwatch.h), else a ROM image in /coco/carts/. Core 1
 * reads the ROMs off the card straight into the machine's pool,
 * coco3_t.cart, before the guest starts or with it parked, and records
 * where each went; core 0's power-on, after coco3_set_port, which leaves
 * the pool, registers them there (coco3_slot_rom_placed). There is no
 * second copy.
 */
#ifndef PICO_COCO3_CARTS_H
#define PICO_COCO3_CARTS_H

#include <stdbool.h>
#include <stdint.h>

#include "coco3.h"
#include "dirlist.h"
#include "roms.h"
#include "settings.h"

#define CARTS_DIR        SETTINGS_CART_DIR
#define CARTS_RSDOS      SETTINGS_RSDOS
#define CARTS_MPI        "mpi"
#define CARTS_SMARTWATCH "smartwatch"
/* Why a ROM that fits the window does not fit what the pool has left. */
#define CARTS_NO_ROOM    "NO ROOM: 32K FOR ALL"

typedef struct {
    char     name[COCO3_PATH_MAX];  /* as above; "" for an empty slot    */
    uint32_t at, len;               /* its ROM in the pool; len 0: none  */
} slot_media_t;

typedef struct {
    bool         mpi;               /* a Multi-Pak; else slot 0 is the port */
    uint8_t      mpi_switch;        /* its front switch, 0 to 3          */
    slot_media_t slot[COCO3_MPI_SLOTS];
} port_media_t;

/* The machine's pool, for core 1 to read ROMs into before the guest
 * starts or while it is parked (main.c). */
extern uint8_t *const g_cart_pool;

/* What a name is. */
cart_kind_t carts_kind(const char *name);

/* The port as the settings name it: cart, and with "mpi" its slots and
 * switch. Nothing is read. */
void carts_from_settings(port_media_t *pm, const settings_t *st);

/* Every slot's ROM read off the card into the pool, in slot order, on
 * core 1 with the card mounted and the guest not running. The RS-DOS
 * controller's is Disk BASIC from `disk_rom`, its file in /coco/roms/,
 * "" for none. NULL, or why the first that failed did, naming its slot,
 * short enough for the menu's status row; a slot that failed is
 * emptied, and the others load. */
const char *carts_load(port_media_t *pm, const char *disk_rom);

/* The settings' port read in, as carts_from_settings and carts_load,
 * the RS-DOS controller taken out first where the boot found no Disk
 * BASIC (r): the boot's, the hard reset's and Alt+O's. */
const char *carts_from_card(port_media_t *pm, const settings_t *st, const roms_report_t *r);

/* The images in /coco/carts/ that fit the window, for the menu's Setup:
 * false, and l empty, if the folder cannot be read. */
bool carts_list(dirlist_t *l);

/* Whether a slot holds this kind. */
bool carts_has(const port_media_t *pm, cart_kind_t k);

/* Every RS-DOS controller taken out, where the card has no Disk BASIC:
 * true if one was. */
bool carts_drop_rsdos(port_media_t *pm);

/* Into the machine's configuration, before coco3_set_port; and the ROMs
 * registered where they lie, after it: false if one would not go, which
 * carts_load's rooms rule out. Either core: no logging. */
void carts_config(const port_media_t *pm, coco3_config_t *cfg);
bool carts_place(const port_media_t *pm, coco3_t *m);

/* A slot's name as the menu and the log show it: "None", "Disk
 * controller", "XT-RTC clock", "Multi-Pak", or the image's file name. */
const char *carts_label(const char *name);

/* The port in a line for the log, into out. */
void carts_describe(const port_media_t *pm, char *out, size_t cap);

#endif /* PICO_COCO3_CARTS_H */
