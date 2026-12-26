/* xroar_psg.c — the driver for XRoar's SN76489 (xroar_psg.h).
 *
 * Compiled with XRoar's include paths and linked with its sn76489.c and
 * filter.c from the pinned checkout. It also supplies what those need
 * from the rest of XRoar: part_new, xmalloc, the parity function, and the
 * snapshot functions the oracle never uses.
 */

#include "top-config.h"

#include <stdlib.h>

#include "part.h"
#include "serialise.h"
#include "sn76489.h"

#include "xroar_psg.h"

void *part_new(size_t n) {
    void *p = calloc(1, n);
    if (!p) abort();
    return p;
}

void *xmalloc(size_t n) {
    void *p = malloc(n);
    if (!p) abort();
    return p;
}

int u32_parity(uint32_t v) {
    int p = 0;
    for (; v; v &= v - 1u) p ^= 1;
    return p;
}

uint8_t ser_read_uint8(struct ser_handle *sh) { (void)sh; abort(); }
uint16_t ser_read_uint16(struct ser_handle *sh) { (void)sh; abort(); }
void ser_write_tag(struct ser_handle *sh, int tag, size_t n) { (void)sh; (void)tag; (void)n; abort(); }
void ser_write_close_tag(struct ser_handle *sh) { (void)sh; abort(); }
void ser_write_uint8_untagged(struct ser_handle *sh, uint8_t v) { (void)sh; (void)v; abort(); }
void ser_write_uint16_untagged(struct ser_handle *sh, uint16_t v) { (void)sh; (void)v; abort(); }

extern const struct partdb_entry sn76489_part;
static struct part *s_part;

void xp_open(void) {
    if (s_part) {
        sn76489_part.funcs->free(s_part);
        free(s_part);
    }
    s_part = sn76489_part.funcs->allocate();
    sn76489_part.funcs->initialise(s_part, NULL);
    if (!sn76489_part.funcs->finish(s_part)) abort();
    sn76489_configure((struct SN76489 *)s_part, 4000000, 48000, 14318180, 0);
}

void xp_write(uint32_t tick, uint8_t v) {
    sn76489_write((struct SN76489 *)s_part, tick, v);
}

float xp_level(uint32_t tick) {
    return sn76489_get_audio(s_part, tick, 0, NULL);
}
