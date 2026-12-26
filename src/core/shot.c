/* shot.c — a screenshot as a BMP file (shot.h). */

#include "shot.h"

#include <ctype.h>
#include <string.h>

#define TABLE_AT 54u   /* after BITMAPFILEHEADER and BITMAPINFOHEADER */
_Static_assert(TABLE_AT + 256u * 4u <= SHOT_HEAD, "the table fits the header");
_Static_assert(SHOT_W % 4u == 0, "a row needs no padding");
_Static_assert(SHOT_LINES <= COCO3_PANEL_H, "the lines are the panel's");

static void le16(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void le32(uint8_t *p, uint32_t v) {
    le16(p, v);
    le16(p + 2, v >> 16);
}

static void add(shot_t *s, uint8_t r, uint8_t g, uint8_t b) {
    uint8_t *e = s->head + TABLE_AT + 4u * s->colours++;
    e[0] = b;
    e[1] = g;
    e[2] = r;
}

void shot_begin(shot_t *s, uint8_t head[SHOT_HEAD], const panel_t *p) {
    memset(head, 0, SHOT_HEAD);
    head[0] = 'B';
    head[1] = 'M';
    le32(head + 2, SHOT_BYTES);           /* the file's size           */
    le32(head + 10, SHOT_HEAD);           /* where the pixels start    */
    le32(head + 14, 40);                  /* BITMAPINFOHEADER          */
    le32(head + 18, SHOT_W);
    le32(head + 22, SHOT_H);              /* positive: bottom-up       */
    le16(head + 26, 1);                   /* planes                    */
    le16(head + 28, 8);                   /* bits a pixel, uncompressed */
    le32(head + 34, SHOT_W * SHOT_H);
    le32(head + 38, 2835);                /* 72 dpi, as pixels/m       */
    le32(head + 42, 2835);
    s->head = head;
    s->colours = 0;
    if (!p->composite) {
        for (unsigned c = 0; c < 64u; c++) {
            uint8_t r, g, b;
            video_rgb((uint8_t)c, &r, &g, &b);
            add(s, r, g, b);
        }
        return;
    }
    static const uint8_t vmode[3] = { 0, COMPOSITE_BPI, COMPOSITE_MOCH };
    for (unsigned k = 0; k < 3u; k++) {
        const uint8_t (*guns)[3] = composite_guns(vmode[k]);
        for (unsigned c = 0; c < 64u; c++) add(s, guns[c][0], guns[c][1], guns[c][2]);
    }
}

/* An artefact's colour in the table, or -1 with no room for it: there are
 * far fewer than the 64 left (test_shot). */
static int artefact(shot_t *s, uint16_t c) {
    unsigned r = c >> 11, g = (c >> 5) & 63u, b = c & 31u;
    uint8_t r8 = (uint8_t)(r << 3 | r >> 2), g8 = (uint8_t)(g << 2 | g >> 4);
    uint8_t b8 = (uint8_t)(b << 3 | b >> 2);
    for (unsigned i = 192u; i < s->colours; i++) {
        const uint8_t *e = s->head + TABLE_AT + 4u * i;
        if (e[0] == b8 && e[1] == g8 && e[2] == r8) return (int)i;
    }
    if (s->colours >= 256u) return -1;
    add(s, r8, g8, b8);
    return (int)s->colours - 1;
}

void shot_line(shot_t *s, panel_t *p, const video_frame_t *f, unsigned y,
               uint16_t scratch[2][COCO3_PANEL_W], uint8_t out[SHOT_W]) {
    const video_line_t *l = panel_line(p, f, y + (COCO3_PANEL_H - SHOT_LINES) / 2u);
    if (!l) {
        memset(out, 0, SHOT_W);   /* black, in either table */
        return;
    }
    unsigned k = panel_ticks(p, f, l);
    unsigned set = k == PANEL_RGB ? 0u : (k - PANEL_CMP) * 64u;
    for (unsigned x = 0; x < SHOT_W; x++) out[x] = (uint8_t)(set + (p->px[x] & 63u));
    if (!p->composite) return;
    /* The artefacts leave the other pixels as they find them: the ones
     * they colour come out alike over black and over white. */
    memset(scratch[0], 0x00, sizeof scratch[0]);
    memset(scratch[1], 0xFF, sizeof scratch[1]);
    panel_artefacts(p, l, scratch[0]);
    panel_artefacts(p, l, scratch[1]);
    for (unsigned x = 0; x < COCO3_PANEL_W; x++) {
        if (scratch[0][x] != scratch[1][x]) continue;
        int i = artefact(s, scratch[0][x]);
        if (i >= 0) out[2u * x] = out[2u * x + 1u] = (uint8_t)i;
    }
}

unsigned shot_index(const char *name) {
    if (strlen(name) != 12) return 0;
    static const char pre[] = "SHOT", ext[] = ".BMP";
    for (unsigned i = 0; i < 4; i++) {
        if (toupper((unsigned char)name[i]) != pre[i]) return 0;
        if (toupper((unsigned char)name[8 + i]) != ext[i]) return 0;
    }
    unsigned n = 0;
    for (unsigned i = 4; i < 8; i++) {
        if (!isdigit((unsigned char)name[i])) return 0;
        n = n * 10u + (unsigned)(name[i] - '0');
    }
    return n;
}
