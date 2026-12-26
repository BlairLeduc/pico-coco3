/* card_sim.h — the PicoCalc's card and PSRAM on the host, for the port's
 * own files that use them (dskio.c, sdcio.c, carts.c; design.md §6 M16):
 * FatFs over a new folder of the host's (ff.h), and storage.h, sd.h,
 * log.h and settingsio.h's calls. One thread: core 1's work is done when
 * the test asks for it. */
#ifndef PICO_COCO3_CARD_SIM_H
#define PICO_COCO3_CARD_SIM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SIM_PSRAM (8u * 1024u * 1024u)
extern uint8_t sim_psram[SIM_PSRAM];

/* A new, empty card, in the system's temporary folder; removed at exit. */
bool card_sim_new(void);
/* The host's path of one on the card. */
const char *card_sim_path(const char *path);
/* A folder, with those above it; a file of n bytes; a copy of a host's
 * file; a file read back, malloc'd, or NULL; the read-only attribute. */
bool     card_sim_mkdir(const char *path);
bool     card_sim_write(const char *path, const void *data, size_t n);
bool     card_sim_copy(const char *from, const char *path);
uint8_t *card_sim_read(const char *path, size_t *n);
bool     card_sim_lock(const char *path);

typedef struct {
    bool     out;         /* the card is not in its slot                */
    unsigned fail;        /* this many transfers fail, the volume with
                             them until it is mounted again             */
    bool     full;        /* no room: writes take nothing, without error */
    unsigned mounts;
    unsigned got;         /* bytes read from its files                  */
    unsigned us;          /* time_us_32's                               */
    bool     say;         /* the log to stderr                          */
} card_sim_t;
extern card_sim_t g_card;
extern unsigned   sim_core;   /* pico/platform.h                       */

#endif /* PICO_COCO3_CARD_SIM_H */
