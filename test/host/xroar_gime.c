/* xroar_gime.c — the driver for XRoar's GIME (xroar_gime.h).
 *
 * Compiled with XRoar's include paths and linked with its tcc1014.c,
 * events.c and portalib's delegate.c from the pinned checkout. It also
 * supplies what those need from the rest of XRoar: the machine's event
 * list, part_new, xmalloc, and the snapshot functions and debugger type
 * descriptors the oracle never uses. XRoar's font-gime.c is linked too,
 * and the test holds our gime_font to it.
 */

#include "top-config.h"

#include <stdlib.h>
#include <string.h>

#include "delegate.h"
#include "debug.h"
#include "events.h"
#include "part.h"
#include "serialise.h"
#include "xroar.h"
#include "tcc1014/font-gime.h"
#include "tcc1014/tcc1014.h"

#include "xroar_gime.h"

/* ---- what tcc1014.c needs from the rest of XRoar --------------------- */

struct xroar xroar;

void *part_new(size_t psize) {
    void *p = calloc(1, psize);
    if (!p) abort();
    return p;
}

/* events.c's event_new, which tcc1014.c never calls. */
void *xmalloc(size_t n) {
    void *p = malloc(n);
    if (!p) abort();
    return p;
}

const struct debug_feature_type debug_feature_type_uint8;
const struct debug_feature_type debug_feature_type_uint16;

void ser_read(struct ser_handle *sh, void *p, size_t n) { (void)sh; (void)p; (void)n; abort(); }
uint8_t ser_read_uint8(struct ser_handle *sh) { (void)sh; abort(); }
void ser_write(struct ser_handle *sh, int tag, const void *p, size_t n) { (void)sh; (void)tag; (void)p; (void)n; abort(); }
void ser_write_tag(struct ser_handle *sh, int tag, size_t n) { (void)sh; (void)tag; (void)n; abort(); }
void ser_write_close_tag(struct ser_handle *sh) { (void)sh; abort(); }
void ser_write_uint8_untagged(struct ser_handle *sh, uint8_t v) { (void)sh; (void)v; abort(); }

extern const struct partdb_entry tcc1014_1986_part, tcc1014_1987_part;
static const struct partdb_entry *part;   /* the one open */

/* ---- the driver ------------------------------------------------------ */

static struct event_list events;
static struct TCC1014 *gime;
static const uint8_t *vram;
static uint8_t cpud;
static xg_field_t fields[2];
static unsigned cur, falls;
static unsigned aa_x, aa_w;

static void cpu_cycle(void *sptr, int ncycles, bool rnw, uint16_t a) {
    (void)sptr; (void)rnw; (void)a;
    event_run_queue(&events, (event_ticks)ncycles);
}

/* XRoar's coco3.c fetch_vram, over 512 KB laid out flat. */
static uint16_t fetch_vram(void *sptr, uint32_t a) {
    (void)sptr;
    uint32_t z = a & 0x7FFFEu;
    return (uint16_t)((vram[z] << 8) | vram[z + 1u]);
}

static void render_line(void *sptr, unsigned burst, unsigned npixels, const uint8_t *data) {
    (void)sptr;
    xg_field_t *f = &fields[cur];
    if (f->lines < XG_LINES && data) {
        memcpy(f->px[f->lines], data, npixels < XG_LINE_TICKS ? npixels : XG_LINE_TICKS);
        f->burst[f->lines] = (uint8_t)burst;
        f->lines++;
    }
}

static void signal_fs(void *sptr, bool level) {
    (void)sptr;
    if (level) return;
    fields[cur].aa_x = aa_x;
    fields[cur].aa_w = aa_w;
    cur ^= 1u;
    fields[cur].lines = 0;
    falls++;
}

static void set_active_area(void *sptr, int x, int y, int w, int h) {
    (void)sptr; (void)y; (void)h;
    aa_x = (unsigned)x;
    aa_w = (unsigned)w;
}

void xg_open(const uint8_t *ram, bool y1987) {
    part = y1987 ? &tcc1014_1987_part : &tcc1014_1986_part;
    vram = ram;
    event_list_init(&events);
    xroar.machine_events = &events;
    event_current_tick = 0;
    struct part *p = part->funcs->allocate();
    p->partdb = part;
    gime = (struct TCC1014 *)p;
    gime->CPUD = &cpud;
    gime->cpu_cycle = DELEGATE_AS3(void, int, bool, uint16, cpu_cycle, NULL);
    gime->fetch_vram = DELEGATE_AS1(uint16, uint32, fetch_vram, NULL);
    gime->render_line = DELEGATE_AS3(void, unsigned, unsigned, uint8cp, render_line, NULL);
    gime->signal_fs = DELEGATE_AS1(void, bool, signal_fs, NULL);
    gime->set_active_area = DELEGATE_AS4(void, int, int, int, int, set_active_area, NULL);
    part->funcs->finish(p);
    tcc1014_reset(gime);
    memset(fields, 0, sizeof fields);
    cur = 0;
    falls = 0;
}

void xg_close(void) {
    if (!gime) return;
    part->funcs->free(&gime->part);
    free(gime);
    gime = NULL;
}

void xg_set_composite(bool on) { tcc1014_set_composite(gime, on); }

const uint8_t *xg_font(void) { return font_gime; }

void xg_write(uint16_t a, uint8_t v) {
    cpud = v;
    tcc1014_mem_cycle(gime, false, a);
}

void xg_run_ticks(unsigned ticks) {
    event_run_queue(&events, (event_ticks)ticks);
}

const xg_field_t *xg_run_fields(unsigned n) {
    unsigned until = falls + n;
    while (falls < until) event_run_queue(&events, 16);
    return &fields[cur ^ 1u];
}
