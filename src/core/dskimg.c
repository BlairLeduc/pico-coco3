/* dskimg.c — a disk image held whole in memory (dskimg.h). */

#include "dskimg.h"

#include <string.h>

#include "mfmdisk.h"

void dskimg_mark(dskimg_t *d, unsigned part) {
    if (part > DSKIMG_HEAD) return;
    uint8_t bit = (uint8_t)(1u << (part & 7u));
    if (!(d->dirty[part >> 3] & bit)) {
        d->dirty[part >> 3] |= bit;
        d->ndirty++;
    }
}

static bool marked(const dskimg_t *d, unsigned part) {
    return (d->dirty[part >> 3] >> (part & 7u)) & 1u;
}

void dskimg_open(dskimg_t *d, uint8_t *data, uint32_t size, const jvc_geom_t *g) {
    memset(d, 0, sizeof *d);
    d->data = data;
    d->size = size;
    d->geom = *g;
}

void dskimg_get(const dskimg_t *d, unsigned h, unsigned c, uint8_t *trk, uint8_t *scratch) {
    const jvc_geom_t *g = &d->geom;
    if (c >= g->tracks || h >= g->sides) {
        memset(trk, MFM_UNFORMATTED, COCO3_DISK_TRACK_LEN);
        return;
    }
    uint32_t at = jvc_offset(g, c, h), n = jvc_side_bytes(g);
    uint32_t have = d->size > at ? d->size - at : 0u;
    if (have > n) have = n;
    memcpy(scratch, d->data + at, have);
    mfm_build_track(trk, g->lay, (uint8_t)c, (uint8_t)h, scratch, have);
}

/* A one-sided image made two-sided (jvc.h): from the last track to the
 * first, each track's side moved to its new place, which is never before
 * its old one, and zeros after it for the second side; then the header.
 * Everything is to be put back. */
static void widen(dskimg_t *d) {
    jvc_geom_t *g = &d->geom, w = jvc_two_sided(g);
    uint32_t n = jvc_side_bytes(g);
    for (unsigned c = g->tracks; c-- > 0;) {
        uint32_t at = jvc_offset(g, c, 0), to = jvc_offset(&w, c, 0);
        uint32_t have = d->size > at ? d->size - at : 0u;
        if (have > n) have = n;
        memmove(d->data + to, d->data + at, have);
        memset(d->data + to + have, 0, 2u * n - have);
    }
    jvc_header(d->data, &w);
    d->size = jvc_offset(&w, g->tracks, 0);
    *g = w;
    (void)jvc_resize(g, d->size);
    for (unsigned p = 0; p < (unsigned)g->tracks * g->sides; p++) dskimg_mark(d, p);
    if (g->header) dskimg_mark(d, DSKIMG_HEAD);
}

unsigned dskimg_put(dskimg_t *d, unsigned h, unsigned c, const uint8_t *trk, uint8_t *scratch) {
    jvc_geom_t *g = &d->geom;
    bool got[COCO3_DISK_SECTORS_MAX];
    unsigned found = h < 2u && c < COCO3_DISK_TRACKS_MAX ? mfm_extract_track(trk, g->lay, scratch, got)
                                                         : 0u;
    if (found == 0) return 0;
    if (h >= g->sides) widen(d);
    uint32_t at = jvc_offset(g, c, h), size = mfm_size(g->lay.n);
    for (unsigned i = 0; i < g->lay.count; i++) {
        if (!got[i]) continue;
        /* A sector past the end grows the image to it: the bytes between
         * are zeros, as an image cut short reads (jvc.h). */
        uint32_t s_at = at + i * size;
        if (d->size < s_at) memset(d->data + d->size, 0, s_at - d->size);
        memcpy(d->data + s_at, scratch + i * size, size);
        if (d->size < s_at + size) d->size = s_at + size;
    }
    (void)jvc_resize(g, d->size);
    dskimg_mark(d, c * g->sides + h);
    return found;
}

bool dskimg_next(const dskimg_t *d, unsigned from, unsigned *part, uint32_t *at, uint32_t *len) {
    if (d->ndirty == 0) return false;
    const jvc_geom_t *g = &d->geom;
    uint32_t n = jvc_side_bytes(g);
    for (unsigned p = from; p <= DSKIMG_HEAD; p++) {
        if (!marked(d, p)) continue;
        uint32_t a = p == DSKIMG_HEAD ? 0u : jvc_offset(g, p / g->sides, p % g->sides);
        uint32_t l = p == DSKIMG_HEAD ? g->header : n;
        if (a > d->size) a = d->size;
        if (l > d->size - a) l = d->size - a;
        *part = p;
        *at = a;
        *len = l;
        return true;
    }
    return false;
}

void dskimg_clean(dskimg_t *d, unsigned part) {
    if (part > DSKIMG_HEAD || !marked(d, part)) return;
    d->dirty[part >> 3] &= (uint8_t)~(1u << (part & 7u));
    d->ndirty--;
}

/* Where a logical sector starts, or the image's size for none. */
static uint32_t lsn_at(const dskimg_t *d, uint32_t lsn, bool one_side) {
    const jvc_geom_t *g = &d->geom;
    uint32_t side = jvc_side_bytes(g) / 256u;
    if (lsn >= DSKIMG_MAX / 256u) return d->size;
    if (one_side && g->sides == 2u && side) lsn += lsn / side * side;
    uint32_t at = g->header + lsn * 256u;
    return at < d->size && at + 256u <= DSKIMG_MAX ? at : d->size;
}

bool dskimg_lsn_read(const dskimg_t *d, uint32_t lsn, bool one_side, uint8_t buf[256]) {
    uint32_t at = lsn_at(d, lsn, one_side), have = d->size - at;
    if (!have) return false;
    if (have > 256u) have = 256u;
    memcpy(buf, d->data + at, have);
    memset(buf + have, 0, 256u - have);
    return true;
}

bool dskimg_lsn_write(dskimg_t *d, uint32_t lsn, bool one_side, const uint8_t buf[256]) {
    uint32_t at = lsn_at(d, lsn, one_side), n = jvc_side_bytes(&d->geom);
    if (at >= d->size || !n) return false;
    memcpy(d->data + at, buf, 256u);
    if (d->size < at + 256u) {
        d->size = at + 256u;
        (void)jvc_resize(&d->geom, d->size);
    }
    /* A shape whose side is no whole number of these has one across two. */
    dskimg_mark(d, (at - d->geom.header) / n);
    dskimg_mark(d, (at + 255u - d->geom.header) / n);
    return true;
}
