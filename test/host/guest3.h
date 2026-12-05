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

#define GUEST3_ROM_CRC 0xB4C88D6Cu

typedef struct {
    coco3_t m;
    uint8_t ram[COCO3_RAM_MAX];
} guest3_t;

/* The ROM, or NULL; *dir is where it looked, for the skip message. */
const uint8_t *guest3_find_rom(const char **dir);

/* A CoCo 3 with `ram_k` of RAM and `cpu`, the ROM loaded, powered on. */
void guest3_build(guest3_t *g, unsigned ram_k, coco3_cpu_t cpu, const uint8_t *rom);

/* Row r of the 32-column text screen at $0400 as the CPU maps it now,
 * as ASCII (the VDG's codes, inverse or not). */
const char *guest3_row(const coco3_t *m, int r);

/* Fields until "OK" starts a row of that screen, or `max` fields. True
 * if it showed. */
bool guest3_boot(guest3_t *g, unsigned max);

uint32_t guest3_crc32(const uint8_t *p, size_t n);

#endif /* PICO_COCO3_TEST_GUEST3_H */
