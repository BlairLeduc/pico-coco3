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

uint32_t dskimg_sdc_holds(const uint8_t head[4], uint32_t size) {
    if (sdf_is(head)) return size <= SDF_MAX ? size : 0u;
    if (size <= DSKIMG_MAX) return size;
    return size % 256u ? 0u : DSKIMG_HARD_BYTES;
}

const char *dskimg_open_sdc(dskimg_t *d, uint8_t *data, uint32_t size, bool *protect) {
    uint8_t head[SDF_PARSE_LEN] = { 0 };
    memcpy(head, data, size < sizeof head ? size : sizeof head);
    jvc_geom_t g = { 0, 1u, { 18u, 1u, 1u }, 0, false };
    *protect = false;
    if (sdf_is(head)) {
        const char *why = sdf_parse(head, size, &g.tracks, &g.sides, protect);
        if (why) return why;
        dskimg_open(d, data, size, &g);
        d->sdf = true;
        return NULL;
    }
    uint8_t cyls = COCO3_DISK_TRACKS_MAX;
    uint32_t sectors = size / 256u;
    if (size % 256u) {
        const char *why = jvc_parse(head, sizeof head, size, &g);
        if (why) return why;
        if (g.lay.count != 18u || g.lay.n != 1u) return "NOT 18 X 256 BYTES";
    } else if (size > DSKIMG_MAX) {
        size = DSKIMG_HARD_BYTES;
        (void)jvc_resize(&g, size);
    } else {
        if (sectors > 720u) g.sides = 2u;
        if (sectors <= 1440u) cyls = 40u;
        (void)jvc_resize(&g, size);
    }
    dskimg_open(d, data, size, &g);
    d->cyls = cyls;
    return NULL;
}

/* ---- an SDF's tracks ------------------------------------------------------- */

/* Where side h of track c's record starts, or 0 for none. */
static uint32_t record_at(const dskimg_t *d, unsigned h, unsigned c) {
    if (c >= d->geom.tracks || h >= d->geom.sides) return 0;
    return SDF_HEAD + (c * d->geom.sides + h) * SDF_TRACK;
}

unsigned dskimg_sdf_get(const dskimg_t *d, unsigned h, unsigned c, uint8_t *trk, uint8_t *scratch,
                        mfm_sector_t out[COCO3_DISK_SECTORS_MAX]) {
    uint32_t at = record_at(d, h, c);
    if (!at) {
        memset(trk, MFM_UNFORMATTED, COCO3_DISK_TRACK_LEN);
        return 0;
    }
    memcpy(scratch, d->data + at, SDF_TABLE);
    memcpy(trk, d->data + at + SDF_TABLE, COCO3_DISK_TRACK_LEN);
    return sdf_table_get(scratch, trk, out);
}

bool dskimg_sdf_put(dskimg_t *d, unsigned h, unsigned c, const uint8_t *trk, uint8_t *scratch,
                    const mfm_sector_t *sec, unsigned n) {
    uint32_t at = record_at(d, h, c);
    if (!at) return false;
    sdf_table_put(scratch, sec, n);
    memcpy(d->data + at, scratch, SDF_TABLE);
    memcpy(d->data + at + SDF_TABLE, trk, COCO3_DISK_TRACK_LEN);
    dskimg_mark(d, c * d->geom.sides + h);
    return true;
}

/* The sector an LSN is in an SDF, its record and its entry in the table;
 * LSN_OK if it is there. */
static lsn_t sdf_find(const dskimg_t *d, uint32_t lsn, bool one_side, uint32_t *rec, uint32_t *entry,
                      mfm_sector_t *s) {
    uint32_t t = lsn / 18u, r = lsn % 18u + 1u;
    if (one_side) t *= d->geom.sides;
    if (t >= (uint32_t)d->geom.tracks * d->geom.sides) return LSN_NONE;
    *rec = SDF_HEAD + t * SDF_TRACK;
    /* One at a time through sdf_table_get, as a table of one. */
    uint8_t one[SDF_TABLE] = { 1u };
    uint8_t n = d->data[*rec];
    lsn_t st = LSN_NONE;
    for (unsigned i = 0; i < n && i < SDF_SECTORS; i++) {
        *entry = *rec + 8u + i * 8u;
        memcpy(one + 8, d->data + *entry, 8);
        if (one[14] != r || one[15] != 1u) continue;
        if (!sdf_table_get(one, d->data + *rec + SDF_TABLE, s) || s->data == MFM_NO_DATA) continue;
        if (!(s->flags & MFM_BAD_ID)) return LSN_OK;
        st = LSN_BAD_ID;
    }
    return st;
}

static lsn_t sdf_read(const dskimg_t *d, uint32_t lsn, bool one_side, uint8_t buf[256]) {
    uint32_t rec, entry;
    mfm_sector_t s;
    lsn_t st = sdf_find(d, lsn, one_side, &rec, &entry, &s);
    if (st != LSN_OK) return st;
    const uint8_t *trk = d->data + rec + SDF_TABLE;
    unsigned step = (s.flags & MFM_FM) ? 2u : 1u;
    for (unsigned i = 0; i < 256u; i++) buf[i] = trk[(s.data + (i + 1u) * step) % COCO3_DISK_TRACK_LEN];
    return (s.flags & MFM_BAD_DATA) ? LSN_BAD_DATA : (s.flags & MFM_DELETED) ? LSN_DELETED : LSN_OK;
}

static lsn_t sdf_write(dskimg_t *d, uint32_t lsn, bool one_side, const uint8_t buf[256]) {
    uint32_t rec, entry;
    mfm_sector_t s;
    lsn_t st = sdf_find(d, lsn, one_side, &rec, &entry, &s);
    if (st != LSN_OK) return st;
    uint8_t *trk = d->data + rec + SDF_TABLE;
    unsigned step = (s.flags & MFM_FM) ? 2u : 1u;
    uint16_t crc = 0;
    for (unsigned i = 0; i < 259u; i++) {
        if (i == 257u) crc = sdf_data_crc(trk, &s);
        uint8_t v = i == 0 ? 0xFBu : i <= 256u ? buf[i - 1u] : (uint8_t)(i == 257u ? crc >> 8 : crc);
        for (unsigned k = 0; k < step; k++) trk[(s.data + i * step + k) % COCO3_DISK_TRACK_LEN] = v;
    }
    d->data[entry + 3u] &= 0x3Fu;   /* neither bad nor deleted now */
    dskimg_mark(d, (rec - SDF_HEAD) / SDF_TRACK);
    return LSN_OK;
}

/* ---- sectors and tracks ---------------------------------------------------- */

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
    if (d->cyls && (h >= g->sides || c >= d->cyls)) return 0;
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
        if (d->sdf) {
            *part = p;
            *at = SDF_HEAD + p * SDF_TRACK;
            *len = SDF_TRACK;
            return true;
        }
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

lsn_t dskimg_lsn_read(const dskimg_t *d, uint32_t lsn, bool one_side, uint8_t buf[256]) {
    if (d->sdf) return sdf_read(d, lsn, one_side, buf);
    uint32_t at = lsn_at(d, lsn, one_side), have = d->size - at;
    if (!have) return LSN_NONE;
    if (have > 256u) have = 256u;
    memcpy(buf, d->data + at, have);
    memset(buf + have, 0, 256u - have);
    return LSN_OK;
}

lsn_t dskimg_lsn_write(dskimg_t *d, uint32_t lsn, bool one_side, const uint8_t buf[256]) {
    if (d->sdf) return sdf_write(d, lsn, one_side, buf);
    uint32_t at = lsn_at(d, lsn, one_side), n = jvc_side_bytes(&d->geom);
    if (at >= d->size || !n) return LSN_NONE;
    memcpy(d->data + at, buf, 256u);
    if (d->size < at + 256u) {
        d->size = at + 256u;
        (void)jvc_resize(&d->geom, d->size);
    }
    /* A shape whose side is no whole number of these has one across two. */
    dskimg_mark(d, (at - d->geom.header) / n);
    dskimg_mark(d, (at + 255u - d->geom.header) / n);
    return LSN_OK;
}

/* ---- what a read is of ------------------------------------------------------ */

static void clip(const dskimg_t *d, uint32_t *at, uint32_t *len, uint32_t n) {
    uint32_t have = *at < d->size ? d->size - *at : 0u;
    *len = have < n ? have : n;
}

void dskimg_side_at(const dskimg_t *d, unsigned h, unsigned c, uint32_t *at, uint32_t *len) {
    const jvc_geom_t *g = &d->geom;
    *at = *len = 0;
    if (c >= g->tracks || h >= g->sides) return;
    *at = d->sdf ? record_at(d, h, c) : jvc_offset(g, c, h);
    clip(d, at, len, d->sdf ? SDF_TRACK : jvc_side_bytes(g));
}

void dskimg_lsn_at(const dskimg_t *d, uint32_t lsn, bool one_side, uint32_t *at, uint32_t *len) {
    if (!d->sdf) {
        *at = lsn_at(d, lsn, one_side);
        clip(d, at, len, 256u);
        return;
    }
    uint32_t t = lsn / 18u * (one_side ? d->geom.sides : 1u);
    *at = *len = 0;
    if (t >= (uint32_t)d->geom.tracks * d->geom.sides) return;
    *at = SDF_HEAD + t * SDF_TRACK;
    clip(d, at, len, SDF_TRACK);
}
