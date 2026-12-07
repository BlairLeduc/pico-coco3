/* guest3.h — a real CoCo 3 on the host, for the tests and tools that need
 * its ROM (design.md §6 M2), after pico-coco's guest.h.
 *
 * Needs the owner's image of Super Extended Color BASIC, which the tree
 * does not ship (D10). It looks in PICO_COCO3_ROMS if that is set, else
 * the repository's roms/ staging directory, and recognises the image by
 * its CRC-32 whatever it is called: b4c88d6c, as XRoar 1.13's list of
 * known ROMs has it (design.md §7), alone or after a two-byte header.
 * Its SHA-1 is e0d82953fb6fd03768604933df1ce8bc51fc427d.
 */
#ifndef PICO_COCO3_TEST_GUEST3_H
#define PICO_COCO3_TEST_GUEST3_H

#include <stdbool.h>
#include <stdint.h>

#include "coco3.h"
#include "keymatrix.h"

#define GUEST3_ROM_CRC 0xB4C88D6Cu

typedef struct guest3_s {
    coco3_t m;
    uint8_t ram[COCO3_RAM_MAX];
    keymatrix_t k;   /* the keys typed (guest3_type), as the board has it */
    /* Called after each field of guest3_fields and guest3_boot, when set:
     * test_disk serves the controller's tracks there, as the board does
     * at a field boundary. */
    void (*after_field)(struct guest3_s *g);
} guest3_t;

/* The ROM, or NULL; *dir is where it looked, for the skip message. */
const uint8_t *guest3_find_rom(const char **dir);

/* Disk BASIC 1.1's 8 KB (coco3_disk_rom_sha1), found by its SHA-1 in the
 * same place, or NULL. */
const uint8_t *guest3_find_disk_rom(void);

/* A cartridge's ROM the port knows (cart.h's cart_images), found by its
 * SHA-1 in the same place, or NULL: the Orchestra-90's, the RS-232
 * pak's, the Speech/Sound Cartridge's two (design.md §6 M14). */
const uint8_t *guest3_find_image(cart_img_t id);

/* A CoCo 3 with `ram_k` of RAM and `cpu`, the ROM loaded, powered on. */
void guest3_build(guest3_t *g, unsigned ram_k, coco3_cpu_t cpu, const uint8_t *rom);

/* The same with the RS-DOS controller in the port, `disk` its ROM. */
void guest3_build_disk(guest3_t *g, unsigned ram_k, coco3_cpu_t cpu, const uint8_t *rom,
                       const uint8_t *disk);

/* A CoCo 3 with a Multi-Pak (cart.h, design.md §6 M13): slot s holds
 * kinds[s], Disk BASIC (`disk`) where that is the controller, imgs[s]
 * of lens[s] bytes where given; sw is the front switch, 0 to 3. */
void guest3_build_mpi(guest3_t *g, unsigned ram_k, const uint8_t *rom, const uint8_t *disk,
                      const cart_kind_t kinds[COCO3_MPI_SLOTS], unsigned sw,
                      const uint8_t *const imgs[COCO3_MPI_SLOTS], const size_t lens[COCO3_MPI_SLOTS]);

/* Row r of the 32-column text screen at $0400 as the CPU maps it now,
 * as ASCII (the VDG's codes, inverse or not). */
const char *guest3_row(const coco3_t *m, int r);

/* Fields until "OK" starts a row of that screen, or `max` fields. True
 * if it showed. */
bool guest3_boot(guest3_t *g, unsigned max);

/* n fields, the held keys given to the machine before each. */
void guest3_fields(guest3_t *g, int n);

/* Text typed through the PicoCalc's keys and the keyboard's layer, as
 * pico-coco's guest_type: each character held until the matrix is idle,
 * then ten fields. */
void guest3_type(guest3_t *g, const char *s);

/* A PicoCalc key pressed and let go, with SHIFT if asked, then held
 * until the matrix is idle: ESC is BREAK (keymap_picocalc.c). */
void guest3_press(guest3_t *g, uint8_t code, bool shift);

/* The first row from `from` whose text starts with s, or -1. */
int guest3_find_row(const coco3_t *m, const char *s, int from);

uint32_t guest3_crc32(const uint8_t *p, size_t n);

#endif /* PICO_COCO3_TEST_GUEST3_H */
