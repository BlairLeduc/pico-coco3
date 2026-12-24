/* test_sdf.c — SDF images (sdf.h, design.md §6 M17) and the WD1793 on
 * their tracks (wd1793.h): the table there and back, the converter's two
 * oddities, both densities read, written and formatted, bad CRCs, a
 * deleted mark, a sector inside another's data; and by logical sector.
 *
 * Planted one at a time, each failed this test (2026-12-23):
 *   - sdf.c: a converter's FM ID taken at its offset; the table's bad CRCs
 *     believed without the bytes, or the bytes' not looked at after a
 *     format; an offset at the mark, not after it; the deleted mark lost;
 *     a file cut short, or read-only by its header, taken; a new table not
 *     zeros
 *   - wd1793.c: the other density's sectors found; a bad ID taken; bad data
 *     not said; an FM track as long as an MFM one; a track cut short with
 *     its old table; a write that leaves the data marked bad, or not marked
 *     deleted
 *   - dskimg.c: the sides in another order; a track put back unmarked; a
 *     write by number that leaves the flags; one side's count not looked
 *     at; the shapes by length
 */
#include <stdio.h>
#include <string.h>

#include "dskimg.h"
#include "sdf.h"
#include "test_util.h"
#include "wd1793.h"

#define L COCO3_DISK_TRACK_LEN

static uint8_t s_img[DSKIMG_ROOM];
static dskimg_t s_d;
static wd1793_t s_f;
static uint64_t s_t;
static uint8_t s_scratch[COCO3_DISK_TRACK_DATA_MAX];

/* ---- the port ------------------------------------------------------------- */

static void serve(void) {
    const wd_req_t *q = wd_request(&s_f);
    if (!q) return;
    wd_req_t r = *q;
    if (r.put) (void)dskimg_sdf_put(&s_d, r.put_side, r.put_cyl, s_f.buf, s_scratch, s_f.sec, s_f.nsec);
    if (r.get) {
        mfm_sector_t sec[COCO3_DISK_SECTORS_MAX];
        unsigned n = dskimg_sdf_get(&s_d, r.side, r.cyl, s_f.buf, s_scratch, sec);
        wd_table(&s_f, sec, n);
    }
    wd_served(&s_f, true, s_t);
}

static void put_back(void) {
    wd_flush(&s_f);
    serve();
}

/* A command, its bytes moved as DRQ asks: the status, and how many bytes
 * and byte times it took. */
static unsigned s_moved;
static uint64_t s_took;
static uint8_t command(uint8_t c, const uint8_t *send, uint8_t *take, unsigned most) {
    uint64_t t0 = s_t;
    s_moved = 0;
    wd_write(&s_f, 0, c, s_t);
    for (;;) {
        serve();
        s_t += WD_BYTE_TICKS / 4u;
        wd_run(&s_f, s_t);
        if (s_f.drq && s_moved < most) {
            if (send) wd_write(&s_f, 3, send[s_moved++], s_t);
            else take[s_moved++] = wd_read(&s_f, 3, s_t);
        }
        if (s_f.intrq && !wd_request(&s_f)) break;
        if (s_t - t0 > 20u * WD_REV_TICKS) return 0xFF;
    }
    s_took = (s_t - t0) / WD_BYTE_TICKS;
    return wd_read(&s_f, 0, s_t);
}

static void fresh(unsigned tracks, unsigned sides) {
    memset(s_img, 0xEE, sizeof s_img);
    bool own;
    uint32_t n = sdf_size(tracks, sides);
    /* As sdcio.c makes one, a piece at a time. */
    for (uint32_t at = 0; at < n; at += 4096u)
        sdf_blank(s_img + at, at, n - at < 4096u ? n - at : 4096u, tracks, sides);
    for (unsigned i = 0; i < SDF_TABLE; i++)
        if (s_img[SDF_HEAD + i]) test_failures++;
    const char *why = dskimg_open_sdc(&s_d, s_img, n, &own);
    if (why || own || !s_d.sdf) {
        fprintf(stderr, "a blank one: %s\n", why ? why : "not as made");
        test_failures++;
    }
    wd_init(&s_f);
    s_t = 1000;
    wd_insert(&s_f, 0, false, s_t);
}

/* ---- tracks as a formatter writes them ------------------------------------ */

static uint8_t s_fmt[L + 64];

static unsigned put(unsigned p, uint8_t v, unsigned n) {
    while (n--) s_fmt[p++] = v;
    return p;
}

/* A Write Track stream: `count` sectors of 256 from `first`, in either
 * density, FLEX's order of things and DSKINI's near enough. */
static void format(bool fm, uint8_t c, uint8_t first, unsigned count, uint8_t fill) {
    unsigned p = 0;
    uint8_t gap = fm ? 0xFF : 0x4E;
    p = put(p, gap, 16);
    for (unsigned i = 0; i < count; i++) {
        p = put(p, 0, fm ? 6 : 8);
        if (!fm) p = put(p, 0xF5, 3);
        p = put(p, 0xFE, 1);
        p = put(p, c, 1);
        p = put(p, 0, 1);
        p = put(p, (uint8_t)(first + i), 1);
        p = put(p, 1, 1);
        p = put(p, 0xF7, 1);
        p = put(p, gap, fm ? 11 : 22);
        p = put(p, 0, fm ? 6 : 12);
        if (!fm) p = put(p, 0xF5, 3);
        p = put(p, 0xFB, 1);
        p = put(p, fill, 256);
        p = put(p, 0xF7, 1);
        p = put(p, gap, fm ? 10 : 24);
    }
    (void)put(p, gap, sizeof s_fmt - p);
}

static int check_density(bool fm) {
    uint8_t b[256], w[256];
    unsigned n = fm ? 10 : 18;
    fresh(3, 1);
    wd_density(&s_f, fm, s_t);
    CHECK(command(0x80, NULL, b, 256) & WD_ST_RNF, "a sector on an unformatted track");
    format(fm, 0, 1, n, 0x5A);
    CHECK(command(0xF4, s_fmt, NULL, sizeof s_fmt) == 0, "formatted");
    CHECK(s_moved + 2u * n >= (fm ? L / 2u : L), "%u bytes to a track", s_moved);
    CHECK(s_f.nsec == n, "%u sectors", s_f.nsec);
    for (unsigned i = 0; i < 256; i++) w[i] = (uint8_t)(i * 3u + fm);
    wd_write(&s_f, 2, 7, s_t);
    CHECK(command(0xA0, w, NULL, 256) == 0, "written");
    CHECK(command(0x80, NULL, b, 256) == 0 && !memcmp(b, w, 256), "read back");
    wd_write(&s_f, 2, 8, s_t);
    CHECK(command(0x80, NULL, b, 256) == 0 && b[0] == 0x5A && b[255] == 0x5A, "its neighbour");
    wd_write(&s_f, 2, 9, s_t);
    CHECK(command(0xA1, w, NULL, 256) == 0 && command(0x80, NULL, b, 256) == WD_ST_RECTYPE, "a deleted one");
    /* Through the image: the same, its flags good, its CRCs true. */
    put_back();
    CHECK(s_d.ndirty == 1, "%u parts", (unsigned)s_d.ndirty);
    const uint8_t *rec = s_img + SDF_HEAD;
    CHECK(rec[0] == n, "%u in the table", rec[0]);
    for (unsigned i = 0; i < n; i++) {
        const uint8_t *e = rec + 8 + i * 8;
        unsigned id = e[0] | e[1] << 8, dm = e[2] | e[3] << 8, step = fm ? 2 : 1;
        CHECK((id >> 14) == (fm ? 1u : 0u), "entry %u's ID %04X", i, id);
        CHECK((dm >> 14) == (e[6] == 9 ? 1u : 0u), "entry %u's data %04X", i, dm);
        CHECK(e[4] == 0 && e[6] == i + 1 && e[7] == 1, "entry %u is %u.%u", i, e[4], e[6]);
        CHECK(rec[(id & 0x3FFF) - step] == 0xFE && rec[id & 0x3FFF] == e[4] &&
              rec[(id & 0x3FFF) + 2 * step] == e[6], "entry %u's place", i);
        CHECK(rec[(dm & 0x3FFF) - step] == (e[6] == 9 ? 0xF8 : 0xFB), "entry %u's mark", i);
    }
    wd_eject(&s_f, 0, s_t);
    wd_insert(&s_f, 0, false, s_t);
    wd_write(&s_f, 2, 7, s_t);
    CHECK(command(0x80, NULL, b, 256) == 0 && !memcmp(b, w, 256), "read from the image");
    CHECK(s_f.nsec == n, "and its table");
    CHECK(command(0xC0, NULL, b, 6) == 0 && b[0] == 0 && b[3] == 1, "an address: %u.%u", b[0], b[2]);
    static uint8_t raw[L];
    CHECK(command(0xE0, NULL, raw, L) == 0 && s_moved == (fm ? L / 2u : L), "a track read: %u bytes", s_moved);
    CHECK(raw[3] == (fm ? 0xFF : 0x4E) && !memcmp(raw + (fm ? 23 : 28), (uint8_t[]){ 0, 0, 1, 1 }, 4), "its first ID");

    /* By the other density none is found. */
    wd_density(&s_f, !fm, s_t);
    wd_write(&s_f, 2, 7, s_t);   /* the address read left the track there */
    CHECK(command(0x80, NULL, b, 256) == WD_ST_RNF, "in the other density");
    wd_density(&s_f, fm, s_t);
    /* As a logical sector: 6 is number 7; 18 to a track in either. */
    CHECK(dskimg_lsn_read(&s_d, 6, false, b) == LSN_OK && !memcmp(b, w, 256), "sector 6");
    CHECK(dskimg_lsn_read(&s_d, 8, false, b) == LSN_DELETED, "sector 8 is deleted");
    CHECK(dskimg_lsn_read(&s_d, n, false, b) == LSN_NONE, "sector %u", n);
    memset(w, 0xC3, sizeof w);
    CHECK(dskimg_lsn_write(&s_d, 8, false, w) == LSN_OK && dskimg_lsn_read(&s_d, 8, false, b) == LSN_OK &&
          !memcmp(b, w, 256), "sector 8 written");
    wd_eject(&s_f, 0, s_t);
    wd_insert(&s_f, 0, false, s_t);
    wd_write(&s_f, 2, 9, s_t);
    CHECK(command(0x80, NULL, b, 256) == 0 && !memcmp(b, w, 256), "and seen by the chip");
    mfm_sector_t sec[COCO3_DISK_SECTORS_MAX];
    CHECK(sdf_index(s_f.buf, fm, sec) == n && !(sec[8].flags & (MFM_BAD_DATA | MFM_BAD_ID)), "its CRC: %X",
          sec[8].flags);
    return 0;
}

static uint8_t *entry(unsigned i) {
    return s_img + SDF_HEAD + 8 + i * 8;
}

static uint8_t *at_offset(const uint8_t *e) {
    return s_img + SDF_HEAD + ((e[0] | e[1] << 8) & 0x3FFF);
}

static void again(void) {
    wd_eject(&s_f, 0, s_t);
    wd_insert(&s_f, 0, false, s_t);
}

/* What only the table tells. */
static int test_table(void) {
    uint8_t b[256];
    fresh(2, 1);
    format(false, 0, 1, 18, 0x11);
    CHECK(command(0xF4, s_fmt, NULL, sizeof s_fmt) == 0, "formatted");
    put_back();

    /* Data marked bad and bad: read, said, and mended by a write. A
     * multiple read stops there. */
    uint8_t *e = entry(4);
    at_offset(e + 2)[100] ^= 0x40;
    e[3] |= 0x80;
    again();
    wd_write(&s_f, 2, 5, s_t);
    CHECK(command(0x80, NULL, b, 256) == WD_ST_CRC && s_moved == 256 && b[100] == 0x51, "bad data");
    wd_write(&s_f, 2, 4, s_t);
    CHECK(command(0x90, NULL, s_scratch, 4608) == WD_ST_CRC && s_moved == 512 && s_f.sector == 5,
          "a multiple read: %u bytes", s_moved);
    CHECK(dskimg_lsn_read(&s_d, 4, false, b) == LSN_BAD_DATA && b[100] == 0x51, "by its number");
    wd_write(&s_f, 2, 5, s_t);
    CHECK(command(0xA0, b, NULL, 256) == 0 && command(0x80, NULL, b, 256) == 0, "mended");
    put_back();
    CHECK(!(entry(4)[3] & 0x80), "still marked");

    /* Marked bad, though its CRC is good: a sync byte misread. */
    e = entry(6);
    e[1] |= 0x80, e[3] |= 0x80;
    at_offset(e)[-4] = 0x14;
    /* And one whose ID is bad. */
    e = entry(7);
    e[1] |= 0x80;
    at_offset(e)[4] ^= 1;
    again();
    wd_write(&s_f, 2, 7, s_t);
    CHECK(command(0x80, NULL, b, 256) == 0 && b[0] == 0x11, "a good one marked bad");
    wd_write(&s_f, 2, 8, s_t);
    CHECK(command(0x80, NULL, b, 256) == (WD_ST_RNF | WD_ST_CRC), "a bad ID");
    CHECK(dskimg_lsn_read(&s_d, 7, false, b) == LSN_BAD_ID && dskimg_lsn_write(&s_d, 7, false, b) == LSN_BAD_ID,
          "a bad ID by its number");

    /* An ID inside another sector's data: found by the table alone. */
    fresh(2, 1);
    format(false, 0, 1, 5, 0x22);
    CHECK(command(0xF4, s_fmt, NULL, sizeof s_fmt) == 0, "formatted");
    put_back();
    uint8_t *in = at_offset(entry(1) + 2) + 20;
    memcpy(in, at_offset(entry(4)) - 4, 60 + 200);   /* sector 5's ID and data, in sector 2's */
    in[4 + 2] = 77;
    uint8_t *trk = s_img + SDF_HEAD + SDF_TABLE;
    s_img[SDF_HEAD] = 6;
    e = entry(5);
    unsigned id = (unsigned)(in + 4 - s_img - SDF_HEAD);
    unsigned dm = id + ((entry(4)[2] | entry(4)[3] << 8) & 0x3FFF) - ((entry(4)[0] | entry(4)[1] << 8) & 0x3FFF);
    e[0] = (uint8_t)id, e[1] = (uint8_t)(id >> 8), e[2] = (uint8_t)dm, e[3] = (uint8_t)(dm >> 8);
    e[4] = 0, e[5] = 0, e[6] = 77, e[7] = 1;
    mfm_sector_t sec[COCO3_DISK_SECTORS_MAX];
    CHECK(mfm_index(trk, sec, 32) == 5, "the control: a scan finds it too");
    again();
    wd_write(&s_f, 2, 77, s_t);
    CHECK(command(0x80, NULL, b, 256) == 0 && b[0] == 0x22, "a nested sector");

    /* The converter's single-density IDs, a byte early. */
    fresh(1, 1);
    wd_density(&s_f, true, s_t);
    format(true, 0, 1, 10, 0x33);
    CHECK(command(0xF4, s_fmt, NULL, sizeof s_fmt) == 0, "formatted in FM");
    put_back();
    for (unsigned i = 0; i < 10; i++) entry(i)[0]--;
    CHECK(at_offset(entry(3))[0] == 0xFE, "the place is wrong here");
    again();
    wd_write(&s_f, 2, 3, s_t);
    CHECK(command(0xC0, NULL, b, 6) == 0 && b[2] >= 1 && b[2] <= 10 && b[3] == 1, "an address: %u, %u", b[2], b[3]);
    wd_write(&s_f, 2, 3, s_t);
    CHECK(command(0x80, NULL, b, 256) == 0 && b[0] == 0x33, "a sector of its");

    /* Two sides, the order of the tracks, and one side's count. */
    fresh(3, 2);
    CHECK(sdf_size(3, 2) == 512u + 6u * 6656u, "its size");
    wd_drive_type(&s_f, 0, (wd_type_t){ 2, 80 }, s_t);
    CHECK(command(0x54, NULL, NULL, 0) != 0xFF, "in");   /* to track 1 */
    wd_select(&s_f, 0, 1, s_t);
    format(false, 1, 1, 18, 0x44);
    CHECK(command(0xF4, s_fmt, NULL, sizeof s_fmt) == 0, "track 1, side 1");
    put_back();
    CHECK(s_img[SDF_HEAD + 3u * SDF_TRACK] == 18, "not the fourth record");
    CHECK(dskimg_lsn_read(&s_d, 54, false, b) == LSN_OK && b[9] == 0x44, "sector 54");
    CHECK(dskimg_lsn_read(&s_d, 54, true, b) == LSN_NONE && dskimg_lsn_read(&s_d, 108, false, b) == LSN_NONE,
          "one side's, and past the end");
    unsigned part;
    uint32_t at, len;
    CHECK(dskimg_next(&s_d, 0, &part, &at, &len) && at == 512u + 3u * 6656u && len == 6656u, "to put back");
    return 0;
}

/* A track cut short has what was written of it, and a sector is bad. */
static int test_cut(void) {
    uint8_t b[256] = { 0 };
    fresh(1, 1);
    format(false, 0, 1, 18, 0x66);
    CHECK(command(0xF4, s_fmt, NULL, sizeof s_fmt) == 0, "formatted");
    wd_write(&s_f, 2, 6, s_t);
    wd_write(&s_f, 0, 0xA0, s_t);
    for (unsigned n = 0; n < 100;) {
        s_t += WD_BYTE_TICKS / 4u;
        wd_run(&s_f, s_t);
        if (s_f.drq) wd_write(&s_f, 3, 1, s_t), n++;
    }
    wd_write(&s_f, 0, 0xD0, s_t);
    put_back();
    again();
    CHECK(command(0x80, NULL, b, 256) == WD_ST_CRC, "a sector cut short");
    /* Formatted again as far as sector 5's data: that one has a bad CRC,
     * and those after it are the old ones. */
    format(false, 0, 1, 18, 0x67);
    wd_write(&s_f, 0, 0xF4, s_t);
    for (unsigned n = 0; n < 1500;) {
        s_t += WD_BYTE_TICKS / 4u;
        wd_run(&s_f, s_t);
        if (s_f.drq) wd_write(&s_f, 3, s_fmt[n++], s_t);
    }
    wd_write(&s_f, 0, 0xD0, s_t);
    put_back();
    CHECK(s_img[SDF_HEAD] == 18, "%u sectors", s_img[SDF_HEAD]);
    static const struct { uint8_t r, st, v; } is[] = { { 1, 0, 0x67 }, { 5, WD_ST_CRC, 0x67 }, { 18, 0, 0x66 } };
    for (unsigned i = 0; i < 3; i++) {
        wd_write(&s_f, 2, is[i].r, s_t);
        uint8_t st = command(0x80, NULL, b, 256);
        CHECK(st == is[i].st && b[0] == is[i].v, "sector %u: %02X, %02X", is[i].r, st, b[0]);
    }
    return 0;
}

static int test_parse(void) {
    dskimg_t d;
    bool own;
    memset(s_img, 0, sizeof s_img);
    sdf_blank(s_img, 0, 512, 35, 1);
    CHECK(!dskimg_open_sdc(&d, s_img, sdf_size(35, 1), &own) && !own, "35 tracks");
    CHECK(dskimg_open_sdc(&d, s_img, sdf_size(35, 1) - 1u, &own), "cut short");
    s_img[6] = 0xFF;
    CHECK(!dskimg_open_sdc(&d, s_img, sdf_size(35, 1), &own) && own, "read-only");
    s_img[5] = 3;
    CHECK(dskimg_open_sdc(&d, s_img, SDF_MAX, &own), "three sides");
    s_img[5] = 2, s_img[4] = 81;
    CHECK(dskimg_open_sdc(&d, s_img, SDF_MAX, &own), "81 tracks");
    CHECK(dskimg_sdc_holds(s_img, SDF_MAX) == SDF_MAX && dskimg_sdc_holds(s_img, SDF_MAX + 1u) == 0, "its room");

    /* The guide's shapes for a DSK, by its length. */
    memset(s_img, 0, 512);
    static const struct { uint32_t sectors; unsigned sides, tracks; } t[] = {
        { 630, 1, 35 }, { 720, 1, 40 }, { 721, 2, 21 }, { 1440, 2, 40 }, { 1441, 2, 41 }, { 2880, 2, 80 },
        { 2881, 1, 80 }, { 524268, 1, 80 },
    };
    for (unsigned i = 0; i < sizeof t / sizeof t[0]; i++) {
        uint32_t n = t[i].sectors * 256u;
        CHECK(dskimg_sdc_holds(s_img, n) == (i < 6 ? n : 1440u * 256u), "%u sectors held", (unsigned)t[i].sectors);
        CHECK(!dskimg_open_sdc(&d, s_img, n, &own) && d.geom.sides == t[i].sides && d.geom.tracks == t[i].tracks,
              "%u sectors: %u sides of %u", (unsigned)t[i].sectors, d.geom.sides, d.geom.tracks);
    }
    return 0;
}

int main(void) {
    if (check_density(false) || check_density(true) || test_table() || test_cut() || test_parse()) return 1;
    TEST_DONE();
}
