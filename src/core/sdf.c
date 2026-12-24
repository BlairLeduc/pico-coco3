/* sdf.c — the CoCo SDC's SDF disk images (sdf.h). */

#include "sdf.h"

#include <string.h>

#define L COCO3_DISK_TRACK_LEN

/* An offset's flags in a table's entry, little-endian. */
#define T_AT     0x3FFFu
#define T_BIT14  0x4000u   /* the ID's: single density; the data's: deleted */
#define T_BAD    0x8000u   /* its CRC */

bool sdf_is(const uint8_t head[4]) {
    return !memcmp(head, "SDF1", 4);
}

const char *sdf_parse(const uint8_t *head, uint32_t size, uint8_t *tracks, uint8_t *sides,
                      bool *protect) {
    if (!sdf_is(head)) return "NOT AN SDF";
    if (head[4] < 1u || head[4] > COCO3_DISK_TRACKS_MAX || head[5] < 1u || head[5] > 2u)
        return "BAD GEOMETRY";
    if (size < sdf_size(head[4], head[5])) return "CUT SHORT";
    *tracks = head[4];
    *sides = head[5];
    *protect = head[6] != 0;
    return NULL;
}

void sdf_blank(uint8_t *p, uint32_t at, uint32_t n, unsigned tracks, unsigned sides) {
    const uint8_t head[SDF_PARSE_LEN] = { 'S', 'D', 'F', '1', (uint8_t)tracks, (uint8_t)sides, 0, 0 };
    for (uint32_t i = 0; i < n; i++, at++) {
        if (at < SDF_HEAD) {
            p[i] = at < sizeof head ? head[at] : 0u;
            continue;
        }
        uint32_t r = (at - SDF_HEAD) % SDF_TRACK;
        p[i] = r >= SDF_TABLE && r < SDF_TABLE + L ? MFM_UNFORMATTED : 0u;
    }
}

static unsigned get16(const uint8_t *p) {
    return (unsigned)p[0] | (unsigned)p[1] << 8;
}

static void put16(uint8_t *p, unsigned v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static bool in_track(unsigned at) {
    return at >= SDF_TABLE && at < SDF_TABLE + L;
}

/* The CRC of a field: its mark, at `at`, and the n - 1 bytes after it. */
static uint16_t field_crc(const uint8_t *trk, bool fm, unsigned at, unsigned n) {
    uint16_t crc = 0xFFFFu;
    if (!fm) crc = mfm_crc_block(crc, (const uint8_t *)"\xA1\xA1\xA1", 3);
    for (unsigned i = 0, step = fm ? 2u : 1u; i < n; i++) crc = mfm_crc(crc, trk[(at + i * step) % L]);
    return crc;
}

unsigned sdf_table_get(const uint8_t table[SDF_TABLE], const uint8_t *trk,
                       mfm_sector_t out[COCO3_DISK_SECTORS_MAX]) {
    unsigned n = table[0] < SDF_SECTORS ? table[0] : SDF_SECTORS, k = 0;
    for (unsigned i = 0; i < n; i++) {
        const uint8_t *e = table + 8u + i * 8u;
        unsigned id = get16(e), dm = get16(e + 2);
        bool fm = (id & T_BIT14) != 0;
        unsigned step = fm ? 2u : 1u, at = id & T_AT, d = dm & T_AT;
        if (!in_track(at)) continue;
        mfm_sector_t *s = &out[k++];
        at = (at - SDF_TABLE + L - step) % L;
        if (fm && trk[at] != 0xFEu && trk[(at + 1u) % L] == 0xFEu) at = (at + 1u) % L;   /* sdf.h */
        s->id = (uint16_t)at;
        s->data = in_track(d) ? (uint16_t)((d - SDF_TABLE + L - step) % L) : MFM_NO_DATA;
        s->c = e[4];
        s->h = e[5];
        s->r = e[6];
        s->n = e[7] & 3u;
        s->flags = (uint8_t)((fm ? MFM_FM : 0u) | ((id & T_BAD) ? MFM_BAD_ID : 0u) |
                             ((dm & T_BAD) ? MFM_BAD_DATA : 0u) | ((dm & T_BIT14) ? MFM_DELETED : 0u));
        /* Bad only if its bytes say so too (sdf.h): over a field and its
         * CRC the remainder is zero. */
        if ((s->flags & MFM_BAD_ID) && !field_crc(trk, fm, s->id, 7u)) s->flags &= (uint8_t)~MFM_BAD_ID;
        if ((s->flags & MFM_BAD_DATA) && s->data != MFM_NO_DATA &&
            !field_crc(trk, fm, s->data, 3u + mfm_size(s->n)))
            s->flags &= (uint8_t)~MFM_BAD_DATA;
    }
    return k;
}

void sdf_table_put(uint8_t table[SDF_TABLE], const mfm_sector_t *sec, unsigned n) {
    if (n > SDF_SECTORS) n = SDF_SECTORS;
    memset(table, 0, SDF_TABLE);
    table[0] = (uint8_t)n;
    for (unsigned i = 0; i < n; i++) {
        const mfm_sector_t *s = &sec[i];
        uint8_t *e = table + 8u + i * 8u;
        unsigned step = (s->flags & MFM_FM) ? 2u : 1u;
        put16(e, (SDF_TABLE + (s->id + step) % L) | ((s->flags & MFM_FM) ? T_BIT14 : 0u) |
                     ((s->flags & MFM_BAD_ID) ? T_BAD : 0u));
        if (s->data != MFM_NO_DATA)
            put16(e + 2, (SDF_TABLE + (s->data + step) % L) | ((s->flags & MFM_DELETED) ? T_BIT14 : 0u) |
                             ((s->flags & MFM_BAD_DATA) ? T_BAD : 0u));
        e[4] = s->c;
        e[5] = s->h;
        e[6] = s->r;
        e[7] = s->n;
    }
}

uint16_t sdf_data_crc(const uint8_t *trk, const mfm_sector_t *s) {
    return field_crc(trk, (s->flags & MFM_FM) != 0, s->data, 1u + mfm_size(s->n));
}

/* A single-density mark at i: the byte twice, after two zeros twice. */
static bool fm_mark(const uint8_t *t, unsigned i, uint8_t v) {
    return i >= 4u && i + 1u < L && t[i] == v && t[i + 1u] == v &&
           !(t[i - 1u] | t[i - 2u] | t[i - 3u] | t[i - 4u]);
}

/* The WD1793 gives up on a data mark 30 bytes after the ID in FM. */
#define FM_DAM_WINDOW 30u

static unsigned fm_index(const uint8_t *t, mfm_sector_t *out, unsigned max) {
    unsigned n = 0, i = 0;
    while (n < max && i + 14u <= L) {
        if (!fm_mark(t, i, 0xFEu)) {
            i += 2u;
            continue;
        }
        mfm_sector_t *s = &out[n++];
        *s = (mfm_sector_t){ .id = (uint16_t)i, .data = MFM_NO_DATA, .c = t[i + 2u], .h = t[i + 4u],
                             .r = t[i + 6u], .n = t[i + 8u], .flags = MFM_FM };
        unsigned from = i + 14u;
        i = from;
        for (unsigned j = from; j <= from + 2u * FM_DAM_WINDOW; j += 2u) {
            if (!fm_mark(t, j, 0xFBu) && !fm_mark(t, j, 0xF8u)) continue;
            s->data = (uint16_t)j;
            i = j + 2u * (1u + mfm_size(s->n) + 2u);
            break;
        }
    }
    return n;
}

unsigned sdf_index(const uint8_t *trk, bool fm, mfm_sector_t out[COCO3_DISK_SECTORS_MAX]) {
    unsigned n = fm ? fm_index(trk, out, SDF_SECTORS) : mfm_index(trk, out, SDF_SECTORS);
    for (unsigned i = 0; i < n; i++) {
        mfm_sector_t *s = &out[i];
        if (field_crc(trk, fm, s->id, 7u)) s->flags |= MFM_BAD_ID;
        s->n &= 3u;
        if (s->data == MFM_NO_DATA) continue;
        if (field_crc(trk, fm, s->data, 3u + mfm_size(s->n))) s->flags |= MFM_BAD_DATA;
        if (trk[s->data] == 0xF8u) s->flags |= MFM_DELETED;
    }
    return n;
}
