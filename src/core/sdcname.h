/* sdcname.h — the names on the CoCo SDC's card (sdc.h, design.md §6 M16).
 *
 * The cartridge knows FAT's 8.3 names and paths of them, `/` between; one
 * that begins with `/` is from the card's root, any other from the
 * current directory, and `.` and `..` are taken as they are in either.
 * The card is a folder here (settings.h's sdc_dir), so a path is worked
 * out as text, and nothing it says leads out of the folder: `..` at the
 * root is refused. No I/O, so the host holds it (test_sdc).
 */
#ifndef PICO_COCO3_SDCNAME_H
#define PICO_COCO3_SDCNAME_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The path p, from cwd, as one from the root without a leading or ending
 * `/`: "" is the root. A name in it may be as a listing's record has it,
 * eleven characters padded and without a dot. False if it is no path, or out has no room. cwd is
 * such a path. */
bool sdc_path(const char *cwd, const char *p, char *out, size_t cap);

/* A name as a directory entry has it, eight characters and three, upper
 * case, padded with spaces. False if it is not an 8.3 name. */
bool sdc_name83(const char *name, uint8_t out[11]);

/* The same for a pattern: `*` is the rest of its part, `?` a character;
 * one with no `.` has any extension, and an empty one is every name. */
bool sdc_pattern(const char *leaf, uint8_t out[11]);
bool sdc_match(const uint8_t pat[11], const uint8_t name[11]);
bool sdc_wild(const char *leaf);

/* A line of STARTUP.CFG taken from *at, which moves past it: its key,
 * '0', '1' or 'D', and its value, cut out in place. 0 at the end; a line
 * of anything else is passed over. */
char sdc_startup(char **at, char **value);

#endif /* PICO_COCO3_SDCNAME_H */
