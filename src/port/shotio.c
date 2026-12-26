/* shotio.c — screenshots to the card (shotio.h). Adapted from
 * pico-jupiter-ace's. */

#include "shotio.h"

#include <stdio.h>
#include <string.h>

#include "ff.h"
#include "pico/time.h"

#include "dskio.h"
#include "log.h"
#include "sd.h"
#include "shot.h"
#include "storage.h"

/* The header and the rows of a write share dskio's piece, which nothing
 * else uses while the guest is parked: whole sectors both. */
#define LINES 2u   /* a write's, each two rows */
_Static_assert(SHOT_HEAD + LINES * 2u * SHOT_W <= DSKIO_PIECE, "both fit the piece");
_Static_assert(SHOT_HEAD % 512u == 0 && LINES * 2u * SHOT_W % 512u == 0, "whole sectors");
_Static_assert(SHOT_LINES % LINES == 0, "the lines divide");

static FIL     s_f;
static FILINFO s_fi;   /* 270 bytes with long names: not on the stack */
static char    s_said[41];

/* Not all of it taken is a full card. */
static FRESULT put(const void *p, UINT n) {
    UINT done = 0;
    FRESULT r = f_write(&s_f, p, n, &done);
    return r == FR_OK && done != n ? FR_DENIED : r;
}

/* The highest SHOTnnnn.BMP there, 0 if none. A .NEW left by a power cut
 * is not counted, and is written over. */
static FRESULT highest(unsigned *top) {
    DIR d;
    *top = 0;
    FRESULT r = f_opendir(&d, SHOTIO_DIR);
    if (r != FR_OK) return r;
    while ((r = f_readdir(&d, &s_fi)) == FR_OK && s_fi.fname[0]) {
        unsigned n = shot_index(s_fi.fname);
        if (n > *top) *top = n;
    }
    (void)f_closedir(&d);
    return r;
}

static FRESULT write_image(panel_t *p, const video_frame_t *f,
                           uint16_t scratch[2][COCO3_PANEL_W], void (*poll)(void)) {
    uint8_t *head = dskio_piece(), *px = head + SHOT_HEAD;
    shot_t s;
    shot_begin(&s, head, p);
    const unsigned begun = s.colours;
    FRESULT r = put(head, SHOT_HEAD);
    for (unsigned y = SHOT_LINES; r == FR_OK && y > 0;) {
        uint8_t *to = px;
        for (unsigned i = 0; i < LINES; i++, to += 2u * SHOT_W) {
            shot_line(&s, p, f, --y, scratch, to);
            memcpy(to + SHOT_W, to, SHOT_W);
        }
        r = put(px, LINES * 2u * SHOT_W);
        poll();
    }
    /* The artefacts' colours, met on the way (shot.h). */
    if (r == FR_OK && s.colours != begun) {
        r = f_lseek(&s_f, 0);
        if (r == FR_OK) r = put(head, SHOT_HEAD);
    }
    return r;
}

static const char *failed(const char *what, FRESULT r) {
    log_core1("  shot         : %s: FatFs %d\n", what, (int)r);
    return r == FR_DENIED ? " No screenshot: the card is full"
         : r == FR_WRITE_PROTECTED ? " No screenshot: the card is locked"
                                   : " No screenshot: card error";
}

static const char *take(panel_t *p, const video_frame_t *f,
                        uint16_t scratch[2][COCO3_PANEL_W], void (*poll)(void)) {
    uint32_t t0 = time_us_32();
    (void)f_mkdir("/coco");
    (void)f_mkdir(SHOTIO_DIR);
    unsigned n;
    FRESULT r = highest(&n);
    if (r != FR_OK) return failed(SHOTIO_DIR, r);
    if (++n > SHOT_LAST) return " No screenshot: SHOT9999 is the last";

    char to[32], tmp[32];
    snprintf(to, sizeof to, SHOTIO_DIR "/SHOT%04u.BMP", n);
    snprintf(tmp, sizeof tmp, SHOTIO_DIR "/SHOT%04u.NEW", n);
    r = f_open(&s_f, tmp, FA_WRITE | FA_CREATE_ALWAYS);
    if (r != FR_OK) return failed(tmp, r);
    r = write_image(p, f, scratch, poll);
    FRESULT c = f_close(&s_f);
    if (r == FR_OK) r = c;
    if (r == FR_OK) r = f_rename(tmp, to);
    if (r != FR_OK) {
        (void)f_unlink(tmp);
        return failed(to, r);
    }
    log_core1("  shot         : %s, %u bytes in %lu us\n", to, SHOT_BYTES,
              (unsigned long)(time_us_32() - t0));
    snprintf(s_said, sizeof s_said, " Saved %s", to);
    return s_said;
}

const char *shotio_take(panel_t *p, const video_frame_t *f,
                        uint16_t scratch[2][COCO3_PANEL_W], void (*poll)(void)) {
    if (!sd_present()) return " No screenshot: no card";
    int r = storage_mount();
    const char *said = r == 0 ? take(p, f, scratch, poll) : failed("the card", (FRESULT)r);
    storage_unmount();
    return said;
}
