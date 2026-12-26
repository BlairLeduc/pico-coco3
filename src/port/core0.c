/* core0.c — core 0's loop: the guest (design.md §6 M5, M8), pico-coco's
 * (CoCo §6) cut to this project's milestones.
 *
 * A field at a time, paced on the audio queue: the field's samples are
 * drained and pushed after it, and the push blocks while the queue is
 * full, on the PWM's wrap (CoCo §10, EL §6.3). With PICO_COCO3_AUDIO=OFF
 * it is paced instead on the microsecond timer against a deadline worked
 * out from the ticks run, so the rounding does not accumulate: the
 * control for audio's cost. Before each field the keys reach the matrix
 * (CoCo §11.1); during it the GIME's lines go into a frame from the
 * pool, which is published as the field ends. The log, every five
 * seconds, says how much of core 0 the guest takes at the speed it runs,
 * which is design.md §6 item 6's gate.
 */

#include "core0.h"

#include <stdio.h>
#include <string.h>

#include "hardware/clocks.h"
#if PICO_COCO3_LOAD
#include "hardware/structs/xip_ctrl.h"
#endif
#include "hardware/sync.h"
#include "pico/stdlib.h"

#if PICO_COCO3_AUDIO
#include "audio.h"
#endif
#include "board.h"
#include "dskio.h"
#include "handoff.h"
#include "kbd.h"
#include "log.h"
#include "panel.h"
#include "rtc.h"
#include "sdcio.h"
#include "serial.h"
#include "settings.h"
#include "southbridge.h"

#define HEARTBEAT_US 5000000u

/* Where core 0 is, for an underrun's report (audio.h). */
#if PICO_COCO3_AUDIO
#define AT(x) audio_at(x)
#else
#define AT(x) ((void)0)
#endif

/* A field this far behind its deadline is not caught up: the schedule
 * starts again from now, and the slip is counted (EL §6.3). */
#define SLIP_US 60000u

/* FS, which no key sends, asks for the screen as text in the log, so a
 * run driven over the UART can read back what BASIC printed. */
#define UART_SCREEN_DUMP 0x1Cu
/* GS steps the panel's view, as Alt+V does (panel.h). */
#define UART_VIEW 0x1Du
/* RS opens the menu at its main page, as Alt+M does, which no byte can
 * type (menu.h). */
#define UART_MENU 0x1Eu

/* US switches the machine off and on, as Alt+O does, which no byte can
 * type: the settings' cartridges read in first (design.md §6 M13). */
#define UART_POWER 0x1Fu

static bool s_uart_menu, s_uart_power;

/* The 32-column screen at $0400 as BASIC keeps it (test/host/guest3.c's
 * reading): the VDG's codes as ASCII, inverse as '#'. */
static void screen_row(const coco3_t *m, int r, char out[33]) {
    for (int c = 0; c < 32; c++) {
        int32_t i = coco3_ram_index(m, (uint16_t)(0x0400 + r * 32 + c));
        uint8_t v = i < 0 ? 0x60u : m->ram[i];
        uint8_t ch = v & 0x3Fu;
        ch = ch < 0x20u ? (uint8_t)(ch + 0x40u) : ch;
        out[c] = (v & 0x80u) ? '#' : (char)ch;
    }
    out[32] = 0;
}

static bool screen_has_ok(const coco3_t *m) {
    char row[33];
    for (int r = 0; r < 16; r++) {
        screen_row(m, r, row);
        if (!strncmp(row, "OK", 2)) return true;
    }
    return false;
}

#if PICO_COCO3_UART
/* The screen's text as the GIME shows it (coco3_text_row): BASIC's 32
 * columns, or a NitrOS-9 window's 80 (design.md §6 M9). Six rows a field,
 * as 24 rows of 80 would overrun the log's ring at once; a screen that
 * changes meanwhile is dumped as it changes. */
#define DUMP_ROWS_A_FIELD 6u
static unsigned s_dump_row, s_dump_rows;

static void dump_screen(const coco3_t *m) {
    s_dump_rows = coco3_text_rows(m);
    s_dump_row = 0;
    log_printf("  screen       : field %lu, %u rows of text%s\n", (unsigned long)m->fields,
               s_dump_rows, s_dump_rows ? "" : " (a graphics mode)");
}

static void dump_more(const coco3_t *m) {
    for (unsigned i = 0; i < DUMP_ROWS_A_FIELD && s_dump_row < s_dump_rows; i++, s_dump_row++) {
        char row[84];
        coco3_text_row(m, s_dump_row, row, sizeof row);
        log_printf("  |%s|\n", row);
    }
}
#endif

static void next_view(const char *who) {
    g_view = (uint8_t)((g_view + 1u) % PANEL_VIEWS);
    log_printf("  %-13s: 640-wide lines %s\n", who, panel_view_name(g_view));
}

/* The UART's bytes typed at the guest as the PicoCalc would send them
 * (CoCo §17 M6), taken only while keymatrix has room for their events. */
static void uart_keys(keymatrix_t *k, const coco3_t *m) {
#if PICO_COCO3_UART
    dump_more(m);
    if (k->q_len + k->n_open + 2u * COCO3_KEY_TEXT_EVENTS > COCO3_KEY_EVENT_QUEUE) return;
    int ch = getchar_timeout_us(0);
    if (ch == PICO_ERROR_TIMEOUT) return;
    if (ch == UART_SCREEN_DUMP) {
        dump_screen(m);
        return;
    }
    if (ch == UART_VIEW) {
        next_view("uart");
        g_ui.set.view = g_view;
        return;
    }
    if (ch == UART_MENU) {
        s_uart_menu = true;
        return;
    }
    if (ch == UART_POWER) {
        s_uart_power = true;
        return;
    }
    picocalc_event_t ev[COCO3_KEY_TEXT_EVENTS];
    unsigned n = keymap_picocalc_text((uint8_t)ch, ev);
    for (unsigned i = 0; i < n; i++) keymatrix_event(k, ev[i].state, ev[i].code);
#else
    (void)k;
    (void)m;
#endif
}

/* The machine switched off and on with a RAM, a CPU and a GIME (design.md §6
 * M8): the ROM as main.c loaded it, which is not kept anywhere else
 * once the guest runs (handoff_boot_done), and the port's cartridges as
 * core 1 last read them into the pool (g_boot.port, design.md §6 M13);
 * RAM cleared, and the drives' disks back in. */
void core0_power_on(coco3_t *m, unsigned ram_k, coco3_cpu_t cpu, coco3_gime_t gime) {
    sdcio_detach();       /* core 1 off the CoCo SDC that goes */
    m->cfg.gime = gime;   /* which coco3_power_on takes */
    coco3_reconfigure(m, ram_k, cpu);
    m->composite = g_ui.set.composite != 0u;   /* the monitor plugged in */
    coco3_config_t cfg = m->cfg;
    carts_config(&g_boot.port, &cfg);
    coco3_set_port(m, &cfg);
    (void)carts_place(&g_boot.port, m);
    coco3_power_on(m);
    /* The disks in their drives; a CoCo SDC's are its own to mount
     * (sdcio.h). */
    if (coco3_sdc(m)) sdcio_attach(m);
    else dskio_attach(m);
    g_ui.ram_k = m->cfg.ram_k;
    g_ui.cpu = m->cfg.cpu;
    g_ui.gime = m->cfg.gime;
}

/* The arrows' layout the settings name: a built-in, or the keys
 * (settings.h; keymatrix.h). */
static const keylayout_t *layout_named(const char *name) {
    if (!name[0]) return NULL;
    const char *n = keylayout_current_name(name);
    for (size_t i = 0; i < keylayout_builtin_len; i++)
        if (!strcmp(n, keylayout_builtin[i].name)) return &keylayout_builtin[i];
    return NULL;
}

/* What the menu changed, applied by the core that owns the machine (EL
 * §2.5). True if it was powered on again. */
static bool apply_ui(coco3_t *m, keymatrix_t *k) {
    const settings_t *st = &g_ui.set;
#if PICO_COCO3_AUDIO
    audio_set_volume(st->volume * 32u);
#endif
    g_view = (uint8_t)(st->view < PANEL_VIEWS ? st->view : PANEL_AVERAGE);
    keymatrix_set_layout(k, layout_named(st->layout));
    coco3_disk_sounds(m, st->disk_sounds);
    m->composite = st->composite != 0u;
    if (g_ui.power) {
        g_ui.power = g_ui.reset = false;
        core0_power_on(m, st->ram_k, st->cpu, st->gime);
        log_printf("  power        : off and on, %u KB, %s, the %s GIME\n", g_ui.ram_k,
                   g_ui.cpu == COCO3_CPU_6309 ? "HD6309" : "MC6809E", settings_gime_str(g_ui.gime));
        return true;
    }
    if (g_ui.reset) {
        g_ui.reset = false;
        coco3_reset(m);
        log_printf("  menu         : the reset button\n");
    }
    return false;
}

/* Core 0's, while the menu or pause has the keyboard: the UART's bytes
 * as key events for core 1, so a run over the UART can drive them.
 * ^P ^N ^B ^F are the arrows, which no ASCII byte is; FS goes as itself,
 * for the menu to log its page (menu.c). */
static void uart_ui(void) {
#if PICO_COCO3_UART
    int ch;
    while ((ch = getchar_timeout_us(0)) != PICO_ERROR_TIMEOUT) {
        uint8_t raw = ch == 0x10 ? PICOCALC_KEY_UP : ch == 0x0E ? PICOCALC_KEY_DOWN
                    : ch == 0x02 ? PICOCALC_KEY_LEFT : ch == 0x06 ? PICOCALC_KEY_RIGHT
                    : ch == UART_SCREEN_DUMP ? UART_SCREEN_DUMP : 0;
        if (raw) {
            kbd_push_uart(KEY_EV_PRESSED, raw);
            kbd_push_uart(KEY_EV_RELEASED, raw);
            continue;
        }
        picocalc_event_t ev[COCO3_KEY_TEXT_EVENTS];
        unsigned n = keymap_picocalc_text((uint8_t)ch, ev);
        for (unsigned i = 0; i < n; i++) kbd_push_uart(ev[i].state, ev[i].code);
    }
#endif
}

/* Between two fields: the machine and the keyboard to core 1 for the
 * menu or pause, and back (handoff.h's g_park). The queue is kept fed
 * with silence meanwhile, at the rate the PWM drains it (EL §6.3).
 * Returns the wall time parked. */
static uint32_t park(coco3_t *m, uint8_t why, unsigned page, bool alt) {
    uint32_t t0 = time_us_32();
    g_park.m = m;
    g_park.page = page;
    g_park.alt = alt;
    __dmb();
    g_park.why = why;
    AT(AUDIO_AT_PARKED);
    while (g_park.why != PARK_NONE) {
        uart_ui();
#if PICO_COCO3_AUDIO
        static const int16_t silence[128];
        audio_push(silence, sizeof silence / sizeof silence[0]);
#else
        /* Core 0's own alarm: sleeping here interrupts nothing. */
        sleep_us(100);
#endif
    }
    __dmb();
    return time_us_32() - t0;
}

/* The keys that ask the emulator rather than the guest for something
 * (CoCo §14): the menu and pause park the guest; Alt+K is the reset
 * button; Alt+O switches it off and on, with the settings' RAM, CPU and
 * cartridges, as the menu's Hard reset does, parked while core 1 reads
 * the cartridges in; Alt+V steps the 640-wide view; F9 parks it while
 * core 1 saves a screenshot. Returns the park, or PARK_NONE. */
static uint8_t requests(keymatrix_t *k, coco3_t *m) {
    uint8_t why = PARK_NONE;
    if (k->power_request) {
        why = PARK_POWER;   /* the cartridges read in first (core1.c) */
    } else if (k->reset_request) {
        coco3_reset(m);
        log_printf("  keys         : the reset button\n");
    }
    if (k->menu_request && k->menu_page == KM_PAGE_VIEW) {
        next_view("keys");
        g_ui.set.view = g_view;
    } else if (k->menu_request && why == PARK_NONE) {
        why = PARK_MENU;
    } else if (k->pause_request && why == PARK_NONE) {
        why = PARK_PAUSE;
    } else if (k->shot_request && why == PARK_NONE) {
        why = PARK_SHOT;
    }
    k->reset_request = k->menu_request = k->pause_request = false;
    k->power_request = k->shot_request = false;
    return why;
}

static uint64_t ticks_us(uint64_t ticks) {
    return ticks * 1000000u / COCO3_TICK_HZ;
}

/* v thousandths as "12.3" (tenths of a per cent) or "1.234". */
static void permille(char *out, size_t n, uint32_t v) {
    snprintf(out, n, "%lu.%lu", (unsigned long)(v / 10u), (unsigned long)(v % 10u));
}

#if PICO_COCO3_LOAD
/* The run since the last park, for the menu's About (handoff.h). */
static struct {
    uint64_t us, ticks, insns;
    uint32_t c1_us, underruns, late, dropped, worst_us, over, edges;
} s_run;

static void run_counts(uint32_t *underruns, uint32_t *late) {
    *underruns = *late = 0;
#if PICO_COCO3_AUDIO
    audio_stats_t au;
    audio_stats(&au, false);
    *underruns = au.underrun_samples;
    *late = au.late_refills;
#endif
}

static void run_start(const coco3_t *m) {
    memset(&s_run, 0, sizeof s_run);
    s_run.us = time_us_64();
    s_run.ticks = coco3_ticks(m);
    s_run.c1_us = g_c1.busy_us;
    s_run.dropped = g_pool.dropped;
    s_run.insns = m->cpu.instructions;
    s_run.edges = m->sound_edges;
    run_counts(&s_run.underruns, &s_run.late);
    memset(&g_load, 0, sizeof g_load);
    g_load.sampling = true;
}

static uint32_t run_ms(void) { return (uint32_t)((time_us_64() - s_run.us) / 1000u); }

/* The XIP cache's counters, both cores', from a field's start. */
static void run_begin(void) {
    xip_ctrl_hw->ctr_acc = 0;   /* any write clears it */
    xip_ctrl_hw->ctr_hit = 0;
}

static void run_field(uint32_t us, uint32_t run_us) {
    uint32_t hit = xip_ctrl_hw->ctr_hit, acc = xip_ctrl_hw->ctr_acc;
    uint32_t miss = acc > hit ? acc - hit : 0u;
    load_t *d = &g_load;
    d->fields++;
    d->busy_us += us;
    d->run_us += run_us;
    d->acc += acc;
    d->miss += miss;
    if (us > s_run.worst_us) s_run.worst_us = us;
    if (us > 16683u) s_run.over++;
    if (us > 15500u && d->slow_n++ < LOAD_EVENTS) {
        unsigned i = d->slow_n - 1u;
        d->slow[i].ms = run_ms();
        d->slow[i].us = (uint16_t)(us > UINT16_MAX ? UINT16_MAX : us);
        d->slow[i].run_us = (uint16_t)(run_us > UINT16_MAX ? UINT16_MAX : run_us);
        d->slow[i].miss = miss;
    }
}

static void run_end(const coco3_t *m) {
    uint64_t wall = time_us_64() - s_run.us + 1u;
    uint32_t under, late;
    run_counts(&under, &late);
    load_t *d = &g_load;
    d->sampling = false;
    d->secs = (uint32_t)(wall / 1000000u);
    d->speed = (uint32_t)((coco3_ticks(m) - s_run.ticks) * 1000000u / COCO3_TICK_HZ * 1000u / wall);
    d->busy = (uint32_t)(d->busy_us * 1000u / wall);
    d->core1 = (uint32_t)((uint64_t)(g_c1.busy_us - s_run.c1_us) * 1000u / wall);
    d->mean_us = (uint32_t)(d->busy_us / (d->fields + 1u));
    d->worst_us = s_run.worst_us;
    d->over = s_run.over;
    d->underruns = under - s_run.underruns;
    d->late = late - s_run.late;
    d->dropped = g_pool.dropped - s_run.dropped;
    d->insns = m->cpu.instructions - s_run.insns;
    d->edges = m->sound_edges - s_run.edges;
}
#endif

#if PICO_COCO3_AUDIO
/* The heartbeat's audio line: samples consumed a second against the
 * nominal rate, the queue, and the two failures counted apart (audio.h). */
static void log_audio(const coco3_t *m, const audio_stats_t *last, uint64_t wall,
                      uint32_t edges) {
    audio_stats_t au;
    audio_stats(&au, true);
    uint32_t hz100 = (uint32_t)((uint64_t)(au.consumed - last->consumed) * 100000000u / wall);
    log_printf("  audio        : %lu.%02lu Hz consumed, queue %lu (low %lu), underrun samples "
               "%lu (+%lu), late refills %lu (+%lu), bus changes %lu, pcm overflow %lu\n",
               (unsigned long)(hz100 / 100u), (unsigned long)(hz100 % 100u),
               (unsigned long)au.level, (unsigned long)au.low_water,
               (unsigned long)au.underrun_samples,
               (unsigned long)(au.underrun_samples - last->underrun_samples),
               (unsigned long)au.late_refills,
               (unsigned long)(au.late_refills - last->late_refills), (unsigned long)edges,
               (unsigned long)m->pcm.overflow);
}

/* The last stretch the queue ran dry, once, and where core 0 was: an
 * underrun is the producer's, and this names its step (audio.h). */
static void log_gap(void) {
    static const char *const where[AUDIO_AT_COUNT] = {
        "the loop", "the keys", "the field", "the drain", "the push", "a park",
        "a park's wait", "applying", "the log", "a track",
    };
    audio_gap_t g;
    if (!audio_gap(&g)) return;
#if PICO_COCO3_LOAD
    if (g_load.gap_n++ < LOAD_EVENTS) {
        unsigned i = g_load.gap_n - 1u;
        g_load.gap[i].ms = (g.start_us - (uint32_t)s_run.us) / 1000u;
        g_load.gap[i].push_us = g.push_us;
        g_load.gap[i].samples = (uint16_t)g.samples;
        g_load.gap[i].at = (uint16_t)g.at;
    }
#endif
    log_printf("  audio gap    : %lu samples at %lu.%06lu s; core 0 in %s for %lu us, "
               "%lu us since the last push\n",
               (unsigned long)g.samples, (unsigned long)(g.start_us / 1000000u),
               (unsigned long)(g.start_us % 1000000u),
               g.at < AUDIO_AT_COUNT ? where[g.at] : "?", (unsigned long)g.at_us,
               (unsigned long)g.push_us);
}
#endif

typedef struct {
    uint64_t us, ticks, cycles, insns;
    uint32_t fields, late, presents, rows, present_us, dropped, key_events, polls, poll_us;
    uint64_t run_us, busy_us, slow_ticks;
    uint32_t serves, disk_us;
} window_t;

static void window_start(window_t *w, const coco3_t *m, uint32_t late) {
    memset(w, 0, sizeof *w);
    w->us = time_us_64();
    w->ticks = coco3_ticks(m);
    w->cycles = m->cpu.cycles;
    w->insns = m->cpu.instructions;
    w->fields = m->fields;
    w->late = late;
    w->presents = g_c1.presents;
    w->rows = g_c1.rows;
    w->present_us = g_c1.busy_us;
    w->dropped = g_pool.dropped;
    w->key_events = g_c1.key_events;
    w->polls = g_c1.polls;
    w->poll_us = g_c1.poll_us;
}

void core0_run(coco3_t *m, keymatrix_t *k) {
    const uint32_t clk_mhz = clock_get_hz(clk_sys) / 1000000u;
    uint32_t power_on_us = time_us_32();
    uint32_t late = 0, slips = 0;   /* the timer's pacing; 0 on audio */
#if PICO_COCO3_AUDIO
    /* A field's samples, drained after it and pushed to the queue: mono,
     * or as stereo pairs (design.md §6 M14). */
    static int16_t pcm[2u * COCO3_AUDIO_BUF_LEN];
    bool lr = false;
    audio_stats_t au_last;
    audio_stats(&au_last, true);
    uint32_t hb_edges = m->sound_edges;
#else
    uint64_t sched_us = time_us_64() + 1000u;
    uint64_t sched_ticks = 0;
#endif
    bool ok_seen = false;
    (void)apply_ui(m, k);
    window_t hb;
    window_start(&hb, m, late);
#if PICO_COCO3_LOAD
    run_start(m);
#endif

    int fi = pool_claim();
    coco3_set_frame(m, fi >= 0 ? &g_pool.buf[fi] : NULL);

    for (;;) {
        uint64_t now;
#if !PICO_COCO3_AUDIO
        uint64_t due = sched_us + ticks_us(sched_ticks);
        now = time_us_64();
        if (now < due) {
            /* Core 0's own alarm: sleeping here interrupts nothing. */
            sleep_until(from_us_since_boot(due));
        } else if (now > due) {
            late++;
            if (now - due > SLIP_US) {
                slips++;
                sched_us = now;
                sched_ticks = 0;
            }
        }
#endif

        AT(AUDIO_AT_KEYS);
        uint32_t t_busy = time_us_32();
#if PICO_COCO3_LOAD
        run_begin();
#endif
        /* Keys first, so the matrix the guest scans this field is the
         * one the events describe (CoCo §11.1). */
        uart_keys(k, m);
        kbd_feed_guest(k);
        keymatrix_field(k, m);
        unsigned page = k->menu_page;
        bool alt = k->alt;
        uint8_t why = requests(k, m);
        if (s_uart_power) {
            s_uart_power = false;
            if (why == PARK_NONE) why = PARK_POWER;
        }
        if (s_uart_menu) {
            s_uart_menu = false;
            why = PARK_MENU;
            page = KM_PAGE_MAIN;
            alt = false;
        }

        /* The menu or pause, between two fields; then what it changed,
         * and an Alt+O's power. Guest time does not pass, so the
         * measuring window and any timer schedule start again from now,
         * and the keys from none held: theirs were not the guest's. A
         * screenshot's are, and it changes nothing. */
        if (why != PARK_NONE || g_ui.power) {
            AT(AUDIO_AT_PARK);
#if PICO_COCO3_LOAD
            run_end(m);
#endif
            uint32_t parked = why != PARK_NONE ? park(m, why, page, alt) : 0u;
            AT(AUDIO_AT_APPLY);
            if (why != PARK_SHOT) {
                keymatrix_init(k);
                if (apply_ui(m, k)) {
                    ok_seen = false;
                    power_on_us = time_us_32();
                    coco3_set_frame(m, fi >= 0 ? &g_pool.buf[fi] : NULL);
                }
                /* The keys held now, before the field that starts a reset
                 * (kbd_handoff); a power-on has just let go the machine's. */
                kbd_feed_guest(k);
                keymatrix_field(k, m);
            }
            if (why != PARK_NONE)
                log_printf("  park         : %s, %lu us\n", why == PARK_MENU    ? "the menu"
                                                         : why == PARK_POWER ? "the cartridges read"
                                                         : why == PARK_SHOT  ? "a screenshot"
                                                                             : "pause",
                           (unsigned long)parked);
            window_start(&hb, m, late);
#if PICO_COCO3_LOAD
            run_start(m);
#endif
            /* The park is not this window's work: busy from here. */
            t_busy = time_us_32();
#if PICO_COCO3_AUDIO
            audio_stats(&au_last, true);
            hb_edges = m->sound_edges;
#else
            sched_us = time_us_64() + 1000u;
            sched_ticks = 0;
#endif
        }

        /* The board's time to a SmartWatch, as of this field (rtc.h). */
        cart_clock_host(m, g_clock.secs);

        AT(AUDIO_AT_RUN);
        uint32_t t_run = time_us_32();
        bool slow = m->tpc == 16u;
        uint32_t ran = coco3_run_field(m);
        uint32_t run_us = time_us_32() - t_run;
        if (slow) hb.slow_ticks += ran;
        /* The RS-232 pak's line, both ways (serial.h). */
        serial_field(m);
#if !PICO_COCO3_AUDIO
        sched_ticks += ran;
        if (sched_ticks >= COCO3_TICK_HZ) {
            sched_ticks -= COCO3_TICK_HZ;
            sched_us += 1000000u;
        }
#endif

        /* The field is whole where FS falls (coco3.h): to core 1, and
         * the next field into another frame. */
        if (fi >= 0) pool_publish(fi);
        fi = pool_claim();
        coco3_set_frame(m, fi >= 0 ? &g_pool.buf[fi] : NULL);

        /* A track the disk controller waits on (dskio.h): served here,
         * from the image in the PSRAM past the cache, between fields, in
         * about a millisecond of guest time not passing, which the audio
         * queue's slack covers (design.md §6 M10). */
        if (coco3_disk_request(m)) {
            AT(AUDIO_AT_DISK);
            uint32_t us;
            (void)dskio_serve(m, &us);
            hb.disk_us += us;
            hb.serves++;
        }

        if (!ok_seen && screen_has_ok(m)) {
            ok_seen = true;
            uint32_t at = time_us_32();
            uint64_t t = coco3_ticks(m);
            log_printf("  boot         : OK at field %lu, %llu.%03llu s of guest, %lu.%03lu s "
                       "after the guest's power-on, %lu.%03lu s after the board's reset\n",
                       (unsigned long)m->fields, (unsigned long long)(ticks_us(t) / 1000000u),
                       (unsigned long long)(ticks_us(t) / 1000u % 1000u),
                       (unsigned long)((at - power_on_us) / 1000000u),
                       (unsigned long)((at - power_on_us) / 1000u % 1000u),
                       (unsigned long)(at / 1000000u), (unsigned long)(at / 1000u % 1000u));
        }

#if PICO_COCO3_AUDIO
        AT(AUDIO_AT_DRAIN);
        /* In stereo only once the ears have parted (pcm.h): an
         * Orchestra-90's DACs apart, or a Symphony 12's jacks, and the setting on. */
        lr = g_ui.set.stereo && m->pcm.side_on;
        /* Through its jacks' network or raw (pcm.h), each field, as a
         * power-on's pcm_init turns it back on. */
        m->pcm.net_on = g_ui.set.orch90_filter;
        size_t n = lr ? coco3_audio_drain_stereo(m, pcm, COCO3_AUDIO_BUF_LEN)
                      : coco3_audio_drain(m, pcm, COCO3_AUDIO_BUF_LEN);
#endif
        hb.run_us += run_us;
        uint32_t field_us = time_us_32() - t_busy;
        hb.busy_us += field_us;
#if PICO_COCO3_LOAD
        run_field(field_us, run_us);
#endif
#if PICO_COCO3_AUDIO
        /* Blocks while the queue is full: this is the throttle, on the
         * PWM wrap, which shares clk_sys with nothing that drifts (EL
         * §6.3). Not counted as busy. */
        AT(AUDIO_AT_PUSH);
        if (lr) audio_push_stereo(pcm, n);
        else audio_push(pcm, n);
        AT(AUDIO_AT_LOG);
        log_gap();
#endif

        now = time_us_64();
        if (now - hb.us >= HEARTBEAT_US) {
            uint64_t wall = now - hb.us;
            uint64_t ticks = coco3_ticks(m) - hb.ticks;
            uint64_t gus = ticks_us(ticks);
            uint64_t insns = m->cpu.instructions - hb.insns;
            uint64_t cyc = m->cpu.cycles - hb.cycles;
            uint32_t rt1000 = (uint32_t)(gus * 1000u / wall);
            uint32_t busy1000 = (uint32_t)(hb.busy_us * 1000u / wall);
            uint32_t guest1000 = (uint32_t)(hb.run_us * 1000u / wall);
            uint32_t slow1000 = (uint32_t)(hb.slow_ticks * 1000u / (ticks + 1u));
            uint32_t hpi10 = (uint32_t)(hb.run_us * clk_mhz * 10u / (insns + 1u));
            uint32_t presents = g_c1.presents - hb.presents;
            uint32_t rows = g_c1.rows - hb.rows;
            uint32_t c1_1000 = (uint32_t)((uint64_t)(g_c1.busy_us - hb.present_us) * 1000u / wall);
            char busy_s[12], guest_s[12], c1_s[12], hpi_s[12];
            permille(busy_s, sizeof busy_s, busy1000);
            permille(guest_s, sizeof guest_s, guest1000);
            permille(c1_s, sizeof c1_s, c1_1000);
            permille(hpi_s, sizeof hpi_s, hpi10);
            board_stack_t stk;
            board_stack_use(&stk);
            log_printf("  heartbeat    : %lu fields, rt %lu.%03lu, late %lu (+%lu), slips %lu | "
                       "keys %lu (%lu lost), polls %lu (longest %lu us), i2c errors %lu | "
                       "undoc %lu, log dropped %u, stacks %lu/%lu %lu/%lu\n",
                       (unsigned long)m->fields, (unsigned long)(rt1000 / 1000u),
                       (unsigned long)(rt1000 % 1000u), (unsigned long)late,
                       (unsigned long)(late - hb.late), (unsigned long)slips,
                       (unsigned long)g_c1.key_events,
                       (unsigned long)(kbd_overflows() + k->dropped), (unsigned long)g_c1.polls,
                       (unsigned long)g_c1.poll_max_us, (unsigned long)sb_error_count(),
                       (unsigned long)m->cpu.undoc_count, log_dropped(),
                       (unsigned long)stk.used[0], (unsigned long)stk.size[0],
                       (unsigned long)stk.used[1], (unsigned long)stk.size[1]);
            log_printf("  perf         : %s MHz (%lu.%lu%% of ticks at 0.89), %lu MHz, core 0 busy "
                       "%s%%, guest %s%% of wall, %s host cycles/insn, %llu insns, %llu cycles\n",
                       slow1000 >= 500u ? "0.89" : "1.79", (unsigned long)(slow1000 / 10u),
                       (unsigned long)(slow1000 % 10u), (unsigned long)clk_mhz, busy_s, guest_s,
                       hpi_s, (unsigned long long)insns, (unsigned long long)cyc);
            log_printf("  present      : %lu presents, %lu rows (%lu a present), core 1 presenting "
                       "%s%% of wall, last %lu us, max %lu us, frames dropped %lu\n",
                       (unsigned long)presents, (unsigned long)rows,
                       (unsigned long)(presents ? rows / presents : 0u), c1_s,
                       (unsigned long)g_c1.last_us, (unsigned long)g_c1.max_us,
                       (unsigned long)(g_pool.dropped - hb.dropped));
            char poll_s[12];
            uint32_t polls = g_c1.polls - hb.polls, poll_us = g_c1.poll_us - hb.poll_us;
            permille(poll_s, sizeof poll_s, (uint32_t)((uint64_t)poll_us * 1000u / wall));
            log_printf("  keyboard     : %lu polls in %lu ms, mean %lu us, %s%% of core 1\n",
                       (unsigned long)polls, (unsigned long)(wall / 1000u),
                       (unsigned long)(polls ? poll_us / polls : 0u), poll_s);
#if PICO_COCO3_AUDIO
            log_audio(m, &au_last, wall, m->sound_edges - hb_edges);
            audio_stats(&au_last, false);
            hb_edges = m->sound_edges;
#endif
            if (hb.serves || dskio_tracks(false))
                log_printf("  disk         : %lu tracks served, %lu us of wall; since boot "
                           "%lu tracks read, %lu written, %lu failed, %lu lost, longest "
                           "%lu us; %lu pieces put back on the card, %lu to go, %lu failed\n",
                           (unsigned long)hb.serves, (unsigned long)hb.disk_us,
                           (unsigned long)dskio_tracks(false), (unsigned long)dskio_tracks(true),
                           (unsigned long)dskio_failed(), (unsigned long)dskio_lost(),
                           (unsigned long)dskio_longest_us(), (unsigned long)dskio_put_back(),
                           (unsigned long)dskio_to_put_back(), (unsigned long)dskio_back_failed());
            if (sdcio_commands())
                log_printf("  sdc          : %lu commands, %lu failed, longest %lu us; %lu blocks streamed\n",
                           (unsigned long)sdcio_commands(), (unsigned long)sdcio_failures(),
                           (unsigned long)sdcio_longest_us(), (unsigned long)sdcio_blocks());
            window_start(&hb, m, late);
        }
    }
}
