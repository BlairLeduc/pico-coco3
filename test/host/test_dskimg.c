/* test_dskimg.c — a disk image held whole in memory (dskimg.h,
 * design.md §6 M10).
 *
 *  - Reading: a side of a track built from the image's bytes, an
 *    unformatted track past its end or on a side it lacks.
 *  - Writing: a track's sectors back into the image at their places, a
 *    write past the end growing it with zeros between, a track with only
 *    some of the sectors, and one with none, which is lost.
 *  - A one-sided image whose second side is written made two-sided, as
 *    jvc.h says, with a header for a DSK and none for OS-9's.
 *  - Putting back: each part dskimg_next names written to a model of the
 *    card's file from where the file ends, as dskio.c writes it, leaves
 *    the file the image, byte for byte.
 */

#include <stdio.h>
#include <string.h>

#include "dskimg.h"
#include "mfmdisk.h"
#include "test_util.h"

static uint8_t img[DSKIMG_MAX];
static uint8_t file[DSKIMG_MAX];
static uint32_t fsize;
static uint8_t trk[COCO3_DISK_TRACK_LEN];
static uint8_t scratch[COCO3_DISK_TRACK_DATA_MAX];
static uint8_t side[COCO3_DISK_TRACK_DATA_MAX];
static dskimg_t d;

/* The image's every part put back as dskio.c puts it: from the file's
 * end, if that is before the part. Returns the parts written. */
static unsigned put_back(void) {
    unsigned part, n = 0, from = 0;
    uint32_t at, len;
    while (dskimg_next(&d, from, &part, &at, &len)) {
        uint32_t start = fsize < at ? fsize : at;
        memcpy(file + start, img + start, at + len - start);
        if (fsize < at + len) fsize = at + len;
        dskimg_clean(&d, part);
        from = part + 1u;
        n++;
    }
    return n;
}

static bool file_is_image(void) {
    return fsize == d.size && memcmp(file, img, fsize) == 0;
}

/* A side's sectors, each byte a function of where it is. */
static void pattern(uint8_t *p, uint32_t n, unsigned seed) {
    for (uint32_t i = 0; i < n; i++) p[i] = (uint8_t)(i * 7u + seed * 13u + (i >> 8));
}

/* A plain DSK of `tracks` tracks, one side of 18 x 256, in the image and
 * the file alike. */
static void open_dsk(unsigned tracks) {
    uint32_t size = tracks * 4608u;
    /* A slot holds what the last image left: never zeros by chance. */
    memset(img, 0xA5, sizeof img);
    for (unsigned c = 0; c < tracks; c++) pattern(img + c * 4608u, 4608u, c);
    jvc_geom_t g;
    const char *why = jvc_parse(img, size, size, &g);
    if (why) fprintf(stderr, "jvc_parse: %s\n", why);
    dskimg_open(&d, img, size, &g);
    memcpy(file, img, size);
    fsize = size;
}

int main(void) {
    mfm_layout_t lay = { 18, 1, 1 };

    /* ---- reading ------------------------------------------------------ */
    open_dsk(35);
    CHECK(d.geom.tracks == 35 && d.geom.sides == 1 && d.geom.header == 0, "35 tracks, one side");
    bool got[COCO3_DISK_SECTORS_MAX];
    dskimg_get(&d, 0, 3, trk, scratch);
    CHECK(mfm_extract_track(trk, lay, side, got) == 18 && memcmp(side, img + 3u * 4608u, 4608u) == 0,
          "track 3 is the image's");
    dskimg_get(&d, 0, 35, trk, scratch);
    CHECK(trk[0] == MFM_UNFORMATTED && trk[COCO3_DISK_TRACK_LEN - 1u] == MFM_UNFORMATTED &&
          mfm_extract_track(trk, lay, side, got) == 0, "track 35 unformatted");
    dskimg_get(&d, 1, 3, trk, scratch);
    CHECK(mfm_extract_track(trk, lay, side, got) == 0, "no second side");
    CHECK(!dskimg_next(&d, 0, &(unsigned){ 0 }, &(uint32_t){ 0 }, &(uint32_t){ 0 }),
          "nothing to put back");

    /* ---- writing ------------------------------------------------------ */
    pattern(side, 4608u, 99);
    mfm_build_track(trk, lay, 3, 0, side, 4608u);
    CHECK(dskimg_put(&d, 0, 3, trk, scratch) == 18, "18 kept");
    CHECK(memcmp(img + 3u * 4608u, side, 4608u) == 0 && d.size == 35u * 4608u, "in place");
    CHECK(d.ndirty == 1, "one part, %u", (unsigned)d.ndirty);
    CHECK(put_back() == 1 && file_is_image() && d.ndirty == 0, "put back");

    /* Past the end: track 40 of 35, the tracks between zeros. */
    pattern(side, 4608u, 40);
    mfm_build_track(trk, lay, 40, 0, side, 4608u);
    CHECK(dskimg_put(&d, 0, 40, trk, scratch) == 18, "track 40 kept");
    CHECK(d.size == 41u * 4608u && d.geom.tracks == 41, "grown to %lu, %u tracks",
          (unsigned long)d.size, d.geom.tracks);
    bool zeros = true;
    for (uint32_t i = 35u * 4608u; i < 40u * 4608u; i++) zeros = zeros && img[i] == 0;
    CHECK(zeros, "zeros between");
    dskimg_get(&d, 0, 38, trk, scratch);
    CHECK(mfm_extract_track(trk, lay, side, got) == 18 && side[0] == 0 && side[4607] == 0,
          "track 38 formatted, zeros");
    CHECK(put_back() == 1 && file_is_image(), "the file grown with it");

    /* Some of the sectors: a track of 10 found of 18, past the end. */
    pattern(side, 4608u, 50);
    mfm_build_track(trk, (mfm_layout_t){ 10, 1, 1 }, 45, 0, side, 2560u);
    CHECK(dskimg_put(&d, 0, 45, trk, scratch) == 10, "10 kept");
    CHECK(d.size == 45u * 4608u + 2560u && d.geom.tracks == 46, "to the tenth, %lu",
          (unsigned long)d.size);
    CHECK(memcmp(img + 45u * 4608u, side, 2560u) == 0, "the ten in place");
    CHECK(put_back() == 1 && file_is_image(), "the file to the tenth");

    /* Cleaned as it goes, and written again meanwhile: marked again, so
     * the second write goes back too (dskio.c's put_back). */
    pattern(side, 4608u, 60);
    mfm_build_track(trk, lay, 3, 0, side, 4608u);
    (void)dskimg_put(&d, 0, 3, trk, scratch);
    unsigned part;
    uint32_t p_at, p_len;
    CHECK(dskimg_next(&d, 0, &part, &p_at, &p_len) && part == 3 && p_at == 3u * 4608u &&
          p_len == 4608u, "track 3 next, part %u", part);
    dskimg_clean(&d, part);
    CHECK(d.ndirty == 0, "cleaned");
    (void)dskimg_put(&d, 0, 3, trk, scratch);
    CHECK(d.ndirty == 1 && dskimg_next(&d, 0, &part, &p_at, &p_len) && part == 3, "marked again");
    dskimg_clean(&d, part);
    dskimg_mark(&d, part);
    dskimg_mark(&d, part);
    CHECK(d.ndirty == 1, "a failed piece marked once, %u", (unsigned)d.ndirty);
    CHECK(put_back() == 1 && file_is_image(), "put back");

    /* None of them: lost, nothing changed. */
    memset(trk, MFM_UNFORMATTED, sizeof trk);
    uint32_t before = d.size;
    CHECK(dskimg_put(&d, 0, 2, trk, scratch) == 0 && d.size == before && d.ndirty == 0, "lost");

    /* ---- two-sided ---------------------------------------------------- */
    uint8_t t3[4608];
    memcpy(t3, img + 3u * 4608u, 4608u);
    pattern(side, 4608u, 77);
    mfm_build_track(trk, lay, 5, 1, side, 4608u);
    CHECK(dskimg_put(&d, 1, 5, trk, scratch) == 18, "side 1 kept");
    CHECK(d.geom.sides == 2 && d.geom.header == 2 && img[0] == 18 && img[1] == 2,
          "two-sided, header %u: %u %u", d.geom.header, img[0], img[1]);
    CHECK(d.geom.tracks == 46 && d.size == 2u + 46u * 2u * 4608u, "46 tracks, %lu",
          (unsigned long)d.size);
    CHECK(memcmp(img + jvc_offset(&d.geom, 3, 0), t3, 4608u) == 0, "track 3 moved");
    CHECK(memcmp(img + jvc_offset(&d.geom, 5, 1), side, 4608u) == 0, "side 1 in place");
    zeros = true;
    for (uint32_t i = 0; i < 4608u; i++) zeros = zeros && img[jvc_offset(&d.geom, 4, 1) + i] == 0;
    CHECK(zeros, "track 4's side 1 zeros");
    dskimg_get(&d, 0, 3, trk, scratch);
    CHECK(mfm_extract_track(trk, lay, side, got) == 18 && memcmp(side, t3, 4608u) == 0,
          "track 3 read where it went");
    CHECK(put_back() == 46u * 2u + 1u && file_is_image(), "every part put back");

    /* OS-9's: no header, before or after. */
    {
        uint32_t size = 40u * 4608u;
        memset(img, 0xA5, sizeof img);
        memset(img, 0, size);
        /* LSN0: DD.TOT 720, DD.TKS 18, DD.FMT one-sided, DD.SPT 18. */
        img[0] = 0x00; img[1] = 0x02; img[2] = 0xD0; img[3] = 18;
        img[16] = 0; img[17] = 0; img[18] = 18;
        jvc_geom_t g;
        const char *why = jvc_parse(img, size, size, &g);
        CHECK(!why && g.os9 && g.sides == 1, "OS-9's LSN0: %s", why ? why : "taken");
        dskimg_open(&d, img, size, &g);
        memcpy(file, img, size);
        fsize = size;
        pattern(side, 4608u, 7);
        mfm_build_track(trk, lay, 0, 1, side, 4608u);
        CHECK(dskimg_put(&d, 1, 0, trk, scratch) == 18, "side 1 kept");
        CHECK(d.geom.sides == 2 && d.geom.header == 0 && d.size == 40u * 2u * 4608u,
              "two-sided with no header, %lu", (unsigned long)d.size);
        CHECK(put_back() == 80u && file_is_image(), "every side put back, no header");
    }

    TEST_DONE();
}
