/* settingsio.c — the settings file on the card (settingsio.h, design.md
 * §6 M8), pico-coco's. */

#include "settingsio.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "ff.h"

#include "handoff.h"
#include "log.h"
#include "pico_coco3_version.h"

static settingsio_state_t s_state = SETTINGSIO_NO_CARD;
static uint32_t s_bytes;
static char s_error[48];
static char s_text[COCO3_SETTINGS_FILE_MAX];
static FIL  s_file;

/* The first problem only: the one a user fixes first. */
void settingsio_fail(const char *what, const char *why) {
    log_core1("  settings     : %s: %s\n", what, why);
    if (!s_error[0]) snprintf(s_error, sizeof s_error, "%s: %s", what, why);
}

/* The file's text into s_text: the file, or the temporary one a save
 * left without its rename. FR_NO_FILE if neither is there; FR_DENIED if
 * it is too big to hold. */
static FRESULT read_text(UINT *got, const char **from) {
    *got = 0;
    *from = SETTINGSIO_PATH;
    FRESULT fr = f_open(&s_file, SETTINGSIO_PATH, FA_READ);
    if (fr == FR_NO_FILE) {
        *from = SETTINGSIO_TEMP;
        fr = f_open(&s_file, SETTINGSIO_TEMP, FA_READ);
    }
    if (fr != FR_OK) return fr;
    bool big = f_size(&s_file) > sizeof s_text;
    fr = big ? FR_DENIED : f_read(&s_file, s_text, sizeof s_text, got);
    f_close(&s_file);
    return fr;
}

void settingsio_none(settings_t *out) {
    settings_default(out);
    s_state = SETTINGSIO_NO_CARD;
    s_bytes = 0;
    s_error[0] = 0;
}

/* The text's first problem, kept for the save, and named in the menu. */
static void diagnose(const char *text, size_t len, settings_t *out) {
    unsigned line = 0;
    settings_status_t st = settings_parse(out, text, len, &line);
    if (st != SET_OK) {
        char at[16];
        snprintf(at, sizeof at, "line %u", line);
        settingsio_fail(at, settings_status_str(st));
    }
}

void settingsio_load(settings_t *out) {
    settingsio_none(out);

    UINT got = 0;
    const char *from;
    FRESULT fr = read_text(&got, &from);
    if (fr == FR_NO_FILE || fr == FR_NO_PATH) {
        s_state = SETTINGSIO_NO_FILE;
        log_core1("  settings     : no %s; defaults\n", SETTINGSIO_PATH);
        return;
    }
    if (fr != FR_OK) {
        s_state = SETTINGSIO_UNREADABLE;
        settingsio_fail("file", fr == FR_DENIED ? "too big" : "cannot read");
        return;
    }

    s_state = SETTINGSIO_READ;
    s_bytes = got;
    diagnose(s_text, got, out);
    log_core1("  settings     : %s read, %lu bytes\n", from, (unsigned long)got);
}

settingsio_state_t settingsio_state(void) {
    return s_state;
}

const char *settingsio_state_str(settingsio_state_t st) {
    switch (st) {
    case SETTINGSIO_NO_CARD:    return "no card";
    case SETTINGSIO_NO_FILE:    return "no file";
    case SETTINGSIO_READ:       return "read";
    case SETTINGSIO_UNREADABLE: return "unreadable";
    }
    return "?";
}

uint32_t settingsio_bytes(void) {
    return s_bytes;
}

const char *settingsio_error(void) {
    return s_error;
}

static FRESULT write_all(const char *p, size_t n) {
    UINT put = 0;
    FRESULT fr = f_write(&s_file, p, (UINT)n, &put);
    return fr == FR_OK && put != n ? FR_DENIED : fr;
}

const char *settingsio_save(const settings_t *s) {
    UINT got = 0;
    const char *from;
    FRESULT fr = read_text(&got, &from);
    if (fr == FR_NO_FILE || fr == FR_NO_PATH) {
        /* A card without the file gets one: a comment saying what it is,
         * then the lines that differ from the defaults (EL §8.7). */
        static const char head[] = "# pico-coco3: what the CoCo 3 powers on with\n";
        memcpy(s_text, head, sizeof head - 1u);
        got = sizeof head - 1u;
    } else if (fr != FR_OK) {
        return fr == FR_DENIED ? "file too big" : "cannot read";
    }

    const char *text;
    size_t len;
    settings_status_t st = settings_rewrite(s_text, got, s, &text, &len);
    if (st != SET_OK) {
        log_core1("  settings     : not saved: %s\n", settings_status_str(st));
        return settings_status_str(st);
    }

    (void)f_mkdir(SETTINGSIO_DIR);
    fr = f_open(&s_file, SETTINGSIO_TEMP, FA_WRITE | FA_CREATE_ALWAYS);
    if (fr == FR_OK) {
        fr = write_all(text, len);
        FRESULT fc = f_close(&s_file);
        if (fr == FR_OK) fr = fc;
    }
    if (fr == FR_OK) {
        (void)f_unlink(SETTINGSIO_PATH);
        fr = f_rename(SETTINGSIO_TEMP, SETTINGSIO_PATH);
    }
    if (fr != FR_OK) {
        log_core1("  settings     : not saved: FatFs error %d\n", (int)fr);
        return "write failed";
    }
    log_core1("  settings     : %s saved, %u bytes\n", SETTINGSIO_PATH, (unsigned)len);
    /* The file is now what was written: what the menu and About say of
     * it is said afresh, so a line the save fixed is no longer named. */
    s_state = SETTINGSIO_READ;
    s_bytes = (uint32_t)len;
    s_error[0] = 0;
    settings_t back;
    settings_default(&back);
    diagnose(text, len, &back);
    return NULL;
}

#if PICO_COCO3_LOAD
/* The last run's load as text, for a board with no probe on it
 * (handoff.h); core 0 parked. */
static FRESULT put_line(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static FRESULT put_line(const char *fmt, ...) {
    char l[160];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(l, sizeof l, fmt, ap);
    va_end(ap);
    return write_all(l, n < 0 ? 0u : (size_t)n < sizeof l ? (size_t)n : sizeof l - 1u);
}
#define UL(x) ((unsigned long)(x))

const char *settingsio_load_report(const coco3_t *m) {
    const load_t *d = &g_load;
    uint32_t n = d->fields ? d->fields : 1u;
    (void)f_mkdir(SETTINGSIO_DIR);
    if (f_open(&s_file, SETTINGSIO_LOAD, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK) return "not written";
    FRESULT fr = put_line("%s\nsecs %lu speed %lu c0 %lu c1 %lu fields %lu\n", PICO_COCO3_VERSION, UL(d->secs),
                          UL(d->speed), UL(d->busy), UL(d->core1), UL(d->fields));
    fr |= put_line("field %lu run %lu worst %lu over %lu gaps %lu late %lu lost %lu\n", UL(d->mean_us),
                   UL(d->run_us / n), UL(d->worst_us), UL(d->over), UL(d->underruns), UL(d->late), UL(d->dropped));
    fr |= put_line("a field: insns %lu edges %lu xip %lu miss %lu\n", UL(d->insns / n), UL(d->edges / n),
                   UL(d->acc / n), UL(d->miss / n));
    fr |= put_line("cpu %u ram %u md %02x tpc %u sdc %d ssc %d sound %d%d%d net %d beside %d side %d drive %d comp %d\n",
                   (unsigned)m->cfg.cpu, (unsigned)m->cfg.ram_k, m->cpu.md, (unsigned)m->tpc,
                   m->port.sdc_slot, m->port.ssc_slot, (m->pia0.a.cr >> 3) & 1, (m->pia0.b.cr >> 3) & 1,
                   (m->pia1.b.cr >> 3) & 1, m->pcm.net_on, m->pcm.beside_on, m->pcm.side_on,
                   (int)drivesnd_sounding(&m->pcm.drive), m->composite);
    const board_info_t *b = &g_boot.board;
    fr |= put_line("flash rfmt %08lx rcmd %04lx timing %08lx\n", UL(b->flash_rfmt), UL(b->flash_rcmd),
                   UL(b->qmi_timing));
    fr |= put_line("ssc steps %lu passes skipped %lu\n", UL(m->port.ssc.cpu.instructions), UL(m->port.ssc.skipped));
    for (unsigned i = 0; i < 16u; i += 8u)
        fr |= put_line("gime %02x %02x %02x %02x %02x %02x %02x %02x\n", m->gime.reg[i], m->gime.reg[i + 1u],
                       m->gime.reg[i + 2u], m->gime.reg[i + 3u], m->gime.reg[i + 4u], m->gime.reg[i + 5u],
                       m->gime.reg[i + 6u], m->gime.reg[i + 7u]);
    for (unsigned i = 0; i < d->slow_n && i < LOAD_EVENTS; i++)
        fr |= put_line("slow %lu ms: %u us, run %u, miss %lu\n", UL(d->slow[i].ms), d->slow[i].us,
                       d->slow[i].run_us, UL(d->slow[i].miss));
    fr |= put_line("slow in all %lu\n", UL(d->slow_n));
    for (unsigned i = 0; i < d->gap_n && i < LOAD_EVENTS; i++)
        fr |= put_line("gap %lu ms: %u samples, at %u, push %lu us\n", UL(d->gap[i].ms), d->gap[i].samples,
                       d->gap[i].at, UL(d->gap[i].push_us));
    fr |= put_line("gaps in all %lu\nsamples %lu other %lu at", UL(d->gap_n), UL(d->samples), UL(d->other));
    for (unsigned i = 0; i < 10u; i++) fr |= put_line(" %lu", UL(d->at[i]));
    fr |= put_line("\n");
    for (unsigned i = 0; i < LOAD_SRAM; i++)
        if (d->sram[i]) fr |= put_line("%08lx %u\n", 0x20000000ul + (i << 8), d->sram[i]);
    for (unsigned i = 0; i < LOAD_FLASH; i++)
        if (d->flash[i]) fr |= put_line("%08lx %u\n", 0x10000000ul + (i << 12), d->flash[i]);
    FRESULT fc = f_close(&s_file);
    return fr == FR_OK && fc == FR_OK ? "written" : "not written";
}
#endif
