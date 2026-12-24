/* xroar_render.c — see xroar_render.h. Compiled with XRoar's include
 * paths, against its renderer from the pinned checkout (D2, D8).
 *
 * coco3.c's voltages and hues are static in a file that needs the whole
 * of XRoar, so the palette's set-up is repeated here from it: XRoar 1.13's
 * coco3.c, "NTSC palette", read 2026-12-23, with the changes at palette().
 * What is held to XRoar's code is all that vo_render.c makes of it, the
 * artefacts above all, and not the choice of the 64 colours. */

#include "top-config.h"

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "colourspace.h"
#include "messenger.h"
#include "module.h"
#include "ui.h"
#include "vo_render.h"

#include "xroar_render.h"

#define LINE_SAMPLES 912

/* ui.c lists XRoar's UI and file requester modules; none is used here. */
struct module filereq_null_module;
struct ui_module ui_null_module;

static struct vo_render *s_vr;
static uint32_t s_buf[240][640];
static int s_krbw = -1, s_burst = -1;
static struct cs_profile s_cs;

/* composite.c's set: vo_render.c's contrast that gives it. */
#define CONTRAST 1.8

/* The palette. XRoar's coefficients for green are not NTSC's, and it clips
 * a colour too bright for a gun where composite.c brings it down whole. So
 * the guns are worked out here, apart from tools/composite-palette.py but
 * by its rules, and given to vo_render.c as the y and differences that it
 * makes the same guns from; `inverted`, for the set's hue at 180 degrees. */
static void palette(bool burst, bool inverted) {
    static const double grey[4] = { 0.000, 0.170, 0.380, 0.750 };
    static const double low[4]  = { -0.210, 0.000, 0.170, 0.380 };
    static const double high[4] = { 0.380, 0.580, 0.750, 0.750 };
    const double pi = 3.14159265358979323846, sign = inverted ? -1. : 1.;
    for (int c = 0; c < 64; c++) {
        double y = grey[c >> 4] / 0.750, b_y = 0., r_y = 0.;
        int phase = c & 15;
        if (phase && c != 63) {
            double swing = (high[c >> 4] - low[c >> 4]) / 0.750 * 0.862;
            double hue = pi / 8. * (phase + (phase >= 12) + 9) + pi * 15. / 800.;
            y = (high[c >> 4] + low[c >> 4]) / 1.500;
            if (burst) {
                double u = sign * swing / 2. * sin(hue), v = sign * swing / 2. * cos(hue);
                double r = y + v / 0.877, b = y + u / 0.493;
                double g = y - 0.194 * (b - y) - 0.509 * (r - y);
                double most = CONTRAST * fmax(r, fmax(g, b)), s = most > 1. ? 1.0001 / most : 1.;
                y = s * (g + 0.114 * b + 0.299 * r) / 1.413;
                b_y = sign * (s * b - y);
                r_y = sign * (s * r - y);
            }
        }
        /* 0.20: where coco3.c has black. */
        vo_render_set_cmp_palette(s_vr, (uint8_t)c, (float)(y + 0.20), (float)b_y, (float)r_y);
    }
}

static void setup(void) {
    if (s_vr) return;
    ui_init();
    s_vr = vo_render_new(VO_RENDER_FMT_RGBA8);
    ui_update_state(-1, ui_tag_cmp_fs, VO_RENDER_FS_14_31818, NULL);
    ui_update_state(-1, ui_tag_cmp_fsc, VO_RENDER_FSC_3_579545, NULL);
    ui_update_state(-1, ui_tag_cmp_system, VO_RENDER_SYSTEM_NTSC, NULL);
    /* The set composite.c has, not xroar.c's: no gamma, and by the
     * brightness coco3.c's 0.20 for black taken off again. The colour
     * killer is on. */
    s_cs = *s_vr->cs;
    s_cs.mlaw = 1.f;
    s_cs.poff = 0.f;
    s_cs.clim = 0.f;
    s_cs.slope = 1.f;
    s_vr->cs = &s_cs;
    ui_update_state(-1, ui_tag_ntsc_scaling, 1, NULL);
    ui_update_state(-1, ui_tag_brightness, 32, NULL);
    ui_update_state(-1, ui_tag_contrast, (int)(50 * CONTRAST + .5), NULL);
    ui_update_state(-1, ui_tag_saturation, 50, NULL);
    ui_update_state(-1, ui_tag_cmp_colour_killer, 1, NULL);
    vo_render_set_cmp_phase_offset(s_vr, 0);
    vo_render_set_cmp_lead_lag(s_vr, 0., 90.);
    vo_render_set_cmp_burst(s_vr, 1, 0);
    vo_render_set_cmp_burst(s_vr, 2, 180);
    vo_render_set_buffer(s_vr, s_buf);
    s_vr->buffer_pitch = 640;
}

static void set_burst(unsigned burst) {
    if ((int)burst == s_burst) return;
    ui_update_state(-1, ui_tag_hue, burst == 2u ? 180 : 0, NULL);
    palette(burst != 0u, burst == 2u);
    s_burst = (int)burst;
}

static void draw(xr_ccr_t ccr, unsigned burst, const uint8_t line[912], unsigned aa_x,
                 unsigned aa_w, uint8_t out[640][3]) {
    /* The viewport is 640 by 240 about the active area: line 0 is its
     * first. */
    vo_render_set_active_area(s_vr, (int)aa_x, 24, (int)aa_w, 192);
    vo_render_vsync(s_vr);
    if (ccr == XR_CCR_5BIT)        s_vr->render_cmp_5bit(s_vr, burst, LINE_SAMPLES, line);
    else if (ccr == XR_CCR_SIMPLE) s_vr->render_cmp_2bit(s_vr, burst, LINE_SAMPLES, line);
    else                           s_vr->render_cmp_palette(s_vr, burst, LINE_SAMPLES, line);
    for (unsigned x = 0; x < 640u; x++) {
        uint32_t a = s_buf[0][x];   /* RGBA8: R in the top byte */
        out[x][0] = (uint8_t)(a >> 24);
        out[x][1] = (uint8_t)(a >> 16);
        out[x][2] = (uint8_t)(a >> 8);
    }
}

void xr_render_line(xr_ccr_t ccr, int krbw, unsigned burst, const uint8_t line[912],
                    unsigned aa_x, unsigned aa_w, uint8_t out[640][3]) {
    setup();
    if (burst == 2u) krbw = !krbw;
    set_burst(burst);
    if (krbw != s_krbw) {
        /* coco3.c: TV input KBRW is phase 180, KRBW phase 0. */
        vo_render_set_cmp_phase(s_vr, krbw ? 0 : 180);
        s_krbw = krbw;
    }
    draw(ccr, burst, line, aa_x, aa_w, out);
}
