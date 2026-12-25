/* menu.c — the emulator's menu and pause (menu.h, design.md §6 M8, M15).
 *
 * The pages are the owner's docs/menus.md (2026-12-07), navigated as
 * pico-coco's are (CoCo §14): the main page's Disks, Snapshots, Setup,
 * Machine and About, then its commands a row apart; Esc goes back a
 * page, or to the guest from the main page or from a page a key opened.
 * Tab and Shift+Tab step between the main page's groups.
 * A list with a row of buttons under it takes Tab and Shift+Tab between
 * them, Shift+Up and Shift+Down a screen at a time; Backspace goes up a
 * folder. Setup holds what changes at once: the arrows, the picture, the
 * backlight and the volume, its groups a blank row apart, Tab between
 * them. Machine stages the CPU, the RAM and the port, a cartridge or a
 * Multi-Pak's four slots, with the settings of the cartridge chosen
 * under it, and applies them by a hard reset; its cartridges' own
 * settings (the drives' sounds, the Orchestra-90's stereo and filter)
 * take effect at once. Its text is the CoCo 3's: the GIME's font, 40
 * columns.
 */

#include "menu.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "pico/stdlib.h"

#include "board.h"
#include "carts.h"
#include "dirlist.h"
#include "dskio.h"
#include "handoff.h"
#include "kbd.h"
#include "keymatrix.h"
#include "lcd.h"
#include "log.h"
#include "panel.h"
#include "picocalc_shell.h"
#include "pico_coco3_version.h"
#include "rtc.h"
#include "sd.h"
#include "sdcio.h"
#include "settingsio.h"
#include "snapio.h"
#include "southbridge.h"
#include "storage.h"

extern const uint8_t gime_font[1536];

/* The keyboard at the live loop's 30 Hz, which also feeds the MCU's 2.5 s
 * bus watchdog (hardware-notes.md §6.1). */
#define POLL_US     33333u
#define BAT_POLL_US 5000000u

/* Backlight register values step by 16 and clamp to 16-240
 * (hardware-notes.md §6). */
#define BKL_STEP   16u
#define BKL_LOWEST 16u

/* FS from the UART, which no key sends: the page as text in the log, so
 * a run driven over the UART can read the menu back (core0.c). */
#define UART_PAGE_DUMP 0x1Cu

/* ---- the page of text --------------------------------------------------- */

#define COLS 40
#define ROWS 26
#define CELL_W 8u
#define CELL_H 12u
#define TOP_Y  ((COCO3_PANEL_H - ROWS * CELL_H) / 2u)

/* A title, the rows from row 2, a page's buttons two rows above the
 * status row, and at the foot the keys that work here (docs/menus.md). */
#define ROW_TOP    2
#define ROW_STATUS (ROWS - 2)
#define ROW_KEYS   (ROWS - 1)
#define ROW_BUTTONS (ROW_STATUS - 2)

/* White on the CoCo 3's blue, as the missing-ROM page (core1.c). */
#define FG 0xFFFFu
#define BG 0x001Fu

static char s_text[ROWS][COLS + 1];
static char s_inv[ROWS][COLS];          /* 1 where a cell is inverse     */
static char s_shown[ROWS][COLS + 1];    /* what the panel has            */
static char s_shown_inv[ROWS][COLS];
static bool s_all;                       /* the next draw sends every row */
static uint16_t s_px[2][COCO3_PANEL_W];

static void page_clear(void) {
    for (int r = 0; r < ROWS; r++) {
        memset(s_text[r], ' ', COLS);
        s_text[r][COLS] = 0;
        memset(s_inv[r], 0, COLS);
    }
}

/* Text from (row, col), cut at the edge. */
static void put(int row, int col, const char *t, bool inverse) {
    if (row < 0 || row >= ROWS) return;
    for (; *t && col < COLS; t++, col++) {
        if (col < 0) continue;
        s_text[row][col] = *t;
        s_inv[row][col] = inverse;
    }
}

/* A whole row: its text, the rest blank, inverse or not. */
static void line(int row, const char *t, bool inverse) {
    if (row < 0 || row >= ROWS) return;
    memset(s_text[row], ' ', COLS);
    memset(s_inv[row], inverse, COLS);
    put(row, 0, t, inverse);
}

static void row_send(unsigned row, unsigned b) {
    lcd_blit_begin(0, TOP_Y + row * CELL_H, COCO3_PANEL_W, CELL_H);
    for (unsigned y = 0; y < CELL_H; y++) {
        uint16_t *px = s_px[(b + y) & 1u];
        for (unsigned c = 0; c < (unsigned)COLS; c++) {
            uint8_t g = gime_font[((uint8_t)s_text[row][c] & 0x7Fu) * CELL_H + y];
            bool inv = s_inv[row][c];
            for (unsigned x = 0; x < CELL_W; x++) {
                bool on = (g & (0x80u >> x)) != 0;
                px[c * CELL_W + x] = on != inv ? FG : BG;
            }
        }
        lcd_blit_row(px, COCO3_PANEL_W);
    }
    lcd_blit_end();
}

/* The rows that changed, or every row after s_all. */
static void page_send(void) {
    if (s_all) {
        lcd_fill(0, 0, COCO3_PANEL_W, COCO3_PANEL_H, BG);
    }
    for (unsigned r = 0; r < (unsigned)ROWS; r++) {
        if (!s_all && !memcmp(s_text[r], s_shown[r], COLS) && !memcmp(s_inv[r], s_shown_inv[r], COLS))
            continue;
        row_send(r, r);
        memcpy(s_shown[r], s_text[r], COLS + 1);
        memcpy(s_shown_inv[r], s_inv[r], COLS);
    }
    s_all = false;
}

/* ---- the menu's state ------------------------------------------------------ */

enum { P_MAIN, P_DISKS, P_SNAPS, P_SETUP, P_MACHINE, P_ABOUT, P_HELP, P_FOLDER };

/* The main page: the pages, a blank row, the resets, a blank row, the
 * save and the way back to the shell (docs/menus.md). */
enum { I_DISKS, I_SNAPS, I_SETUP, I_MACHINE, I_ABOUT, I_SOFT, I_HARD, I_SAVE, I_SHELL, I_COUNT };
static const int k_main_row[I_COUNT] = { 0, 1, 2, 3, 4, 6, 7, 9, 10 };

/* The Disks page: the drive, the folder's heading, its rows, then a row
 * of two buttons; Tab moves the focus from the list along the buttons
 * and back, Shift+Tab the other way. */
enum { K_LIST, K_EJECT, K_NEW, K_FOCI };
#define DISK_HEAD_ROW (ROW_TOP + 2)
#define DISK_LIST_ROW (ROW_TOP + 3)
#define DISK_ROWS     (ROW_BUTTONS - 1 - DISK_LIST_ROW)

/* The SD Card page, from the CoCo SDC's row on Machine: the folder's
 * path, the folders in it, and a button that takes the one shown. */
enum { F_LIST, F_USE, F_FOCI };
#define FOLDER_LIST_ROW (ROW_TOP + 1)
#define FOLDER_ROWS     (ROW_BUTTONS - 1 - FOLDER_LIST_ROW)

/* The Snapshots page: a heading, the slots, then a row of three
 * buttons, chosen by Left and Right. Enter on Save over a state, or on
 * Delete, asks again. */
enum { N_SAVE, N_LOAD, N_DELETE, N_COUNT };
#define SNAP_HEAD_ROW ROW_TOP
#define SNAP_LIST_ROW (ROW_TOP + 1)
#define SNAP_BUTTONS  (SNAP_LIST_ROW + (int)SNAPIO_SLOTS + 1)
_Static_assert(SNAP_BUTTONS < ROW_STATUS, "the Snapshots page's rows fit");

/* Setup's rows, in groups a blank row apart: the arrows; the picture
 * and the backlight; the volume. */
enum { D_ARROWS, D_VIDEO, D_ARTEFACTS, D_PHASE, D_VIEW, D_BACKLIGHT, D_VOLUME, D_COUNT };
static const int k_setup_row[D_COUNT] = { 0, 2, 3, 4, 5, 6, 8 };

/* The Machine page's rows. The CPU and RAM; then CONNECT, one cartridge
 * or a Multi-Pak; one cartridge has CART, a Multi-Pak SWITCH and its
 * slots. Under them, the settings of the cartridge chosen, or of the
 * slot last chosen. Then a button: Apply and Hard Reset. */
enum { R_CPU, R_RAM, R_GIME, R_CONNECT, R_CART, R_SWITCH, R_SLOT1, R_SLOT2, R_SLOT3, R_SLOT4,
       R_SUB1, R_SUB2, R_APPLY, R_COUNT };
_Static_assert(R_SLOT4 - R_SLOT1 + 1 == COCO3_MPI_SLOTS, "a row for each slot");
enum { S_ROM, S_RSDOS_ROM, S_SNDS, S_STEREO, S_FILTER, S_SDC_ROM, S_SDC_DIR };
#define MACHINE_SUB_ROW_MPI (ROW_TOP + 12)   /* the slot's settings, under a blank row */
_Static_assert(MACHINE_SUB_ROW_MPI + 1 < ROW_BUTTONS, "the Machine page's rows fit");

/* A cartridge as the Machine page steps through them; the SmartWatch in
 * a Multi-Pak's slots only, as pico-coco (the owner, 2026-12-07). */
enum {
    MK_NONE, MK_RSDOS, MK_SSC, MK_ORCH90, MK_SYM12, MK_RS232, MK_SDC, MK_GMC, MK_CLOCK, MK_ROM, MK_COUNT
};

/* The staged positions: the four slots, then the single cartridge. */
#define POS_SINGLE COCO3_MPI_SLOTS
#define POSITIONS  (COCO3_MPI_SLOTS + 1)

typedef struct {
    coco3_cpu_t cpu;
    unsigned    ram_k;
    coco3_gime_t gime;
    bool        mpi;
    unsigned    sw;                       /* the switch, 1 to 4        */
    int         kind[POSITIONS];
    char        rom[POSITIONS][COCO3_PATH_MAX];   /* a ROM's image, kept
                                             while another kind is shown */
    char        sdc_dir[COCO3_SDC_DIR_MAX];  /* the CoCo SDC's card    */
} machine_t;

/* The arrows' choices, in the Setup row's order: the left stick's two,
 * the keys, the right's two (CoCo §11.4). */
#define ARROWS_CHOICES (KEYLAYOUT_BUILTINS + 1)

static struct {
    coco3_t  *m;
    int       page;
    int       item;
    bool      direct;   /* opened by a key: Esc returns to the guest      */
    bool      done;
    bool      applied;  /* the Machine page read the port in itself       */
    bool      alt;
    bool      card;
    char      status[COLS + 1];
    int       battery;  /* the southbridge's byte, or -1 unread           */
    unsigned  backlight;   /* the register's value, 16-240, 0 unread      */

    int       setup;

    /* Snapshots: the button chosen; what each slot holds and the day it
     * was saved; and an Enter waiting to be pressed again. */
    int       button;
    bool      used[SNAPIO_SLOTS];
    snap_info_t held[SNAPIO_SLOTS];
    uint16_t  date[SNAPIO_SLOTS];
    bool      confirm;

    /* Disks. */
    int       focus;
    int       sel, top;

    /* Machine. */
    int       msel;        /* R_*                                       */
    bool      min;         /* in the settings rows, by Enter            */
    unsigned  mslot;       /* the slot the settings rows are for        */

    /* A new disk's name, typed on the status row. */
    struct {
        bool     on;
        char     text[COCO3_MEDIA_NAME_MAX + 1];
        unsigned len;
    } name;

    int       sb_ver;
    int       temp_c;
} s;

static dirlist_t s_list;
static unsigned  s_slot;                           /* kept between openings */
static unsigned  s_drive;                          /* likewise              */
static char      s_dir[COCO3_PATH_MAX] = DSKIO_DIR;   /* likewise           */
static char      s_folder[COCO3_SDC_DIR_MAX];      /* the SD Card page's: "" the root */
static machine_t s_st, s_run;                      /* staged, and running   */

static void say(const char *fmt, const char *arg) {
    snprintf(s.status, sizeof s.status, fmt, arg);
}

static const char *base(const char *path) {
    const char *b = strrchr(path, '/');
    return b ? b + 1 : path;
}

static const char *on_off(bool v) {
    return v ? "On" : "Off";
}

static const char *cpu_name(coco3_cpu_t cpu) {
    return cpu == COCO3_CPU_6309 ? "HD6309E" : "MC6809E";
}

/* A page's row of buttons from column `col`, two spaces apart; the one
 * with the focus inverse. */
static void draw_buttons(int row, int col, const char *const label[], int n, int focus) {
    for (int b = 0; b < n; col += (int)strlen(label[b]) + 2, b++) put(row, col, label[b], b == focus);
}

/* The focus after `f` (Tab) or before it (Shift+Tab), among the list,
 * focus 0, and the buttons to `end`; the list only when it has a row. */
static int focus_step(int f, int end, bool list, int dir) {
    do f = (f + end + dir) % end;
    while (f == 0 && !list);
    return f;
}

/* ---- the arrows: settings.h's layout name, and the joystick layouts ------ */

/* The Setup row's index of a layout's name: "" the keys. */
static int arrows_index(const char *name) {
    if (!name[0]) return KEYLAYOUT_STANDARD_AT;
    const char *n = keylayout_current_name(name);
    for (int i = 0; i < KEYLAYOUT_BUILTINS; i++) {
        if (strcmp(n, keylayout_builtin[i].name)) continue;
        return i < KEYLAYOUT_STANDARD_AT ? i : i + 1;
    }
    return KEYLAYOUT_STANDARD_AT;
}

static const char *arrows_name(int i) {
    if (i == KEYLAYOUT_STANDARD_AT) return "";
    return keylayout_builtin[i < KEYLAYOUT_STANDARD_AT ? i : i - 1].name;
}

/* As the row shows it: "Keys", "L Analog". */
static const char *arrows_label(int i, char out[24]) {
    const char *n = arrows_name(i);
    if (!n[0]) return "Keys";
    size_t k = 0;
    for (bool first = true; *n && k + 1 < 24; n++, k++) {
        out[k] = first ? *n : (char)tolower((unsigned char)*n);
        first = *n == ' ';
    }
    out[k] = 0;
    return out;
}

static void arrows_set(int i) {
    snprintf(g_ui.set.layout, sizeof g_ui.set.layout, "%s", arrows_name(i));
}

/* ---- drawing --------------------------------------------------------------- */

static void draw_frame(const char *title) {
    page_clear();
    char t[COLS + 1];
    snprintf(t, sizeof t, " %s", title);
    line(0, t, true);
    if (s.battery >= 0) {
        unsigned pct = (unsigned)s.battery & 0x7Fu;
        char b[16];
        snprintf(b, sizeof b, "%s %u%% ", (s.battery & 0x80) ? "CHG" : "BAT", pct > 100u ? 100u : pct);
        put(0, COLS - (int)strlen(b), b, true);
    }
}

static void draw_main(void) {
    static const char *const label[I_COUNT] = {
        "Disks...", "Snapshots...", "Setup...", "Machine...", "About...",
        "Soft Reset", "Hard Reset", "Save Settings", "Exit to Shell",
    };
    for (int i = 0; i < I_COUNT; i++) {
        char l[COLS + 1];
        snprintf(l, sizeof l, " %s", label[i]);
        line(ROW_TOP + k_main_row[i], l, i == s.item);
    }
}

/* A row of Setup's or Machine's: a mark, its name, then its value
 * between < >, cut to the row. `sub` indents a cartridge's settings. */
static void setting(int row, char mark, bool sub, const char *name, const char *value, bool sel) {
    char l[64];   /* cut at the edge by line() */
    if (sub) snprintf(l, sizeof l, "%c  %-15s< %.18s >", mark, name, value);
    else snprintf(l, sizeof l, "%c%-15s< %.20s >", mark, name, value);
    line(row, l, sel);
}

/* A cartridge's setting that opens a page of its own. */
static void page_row(int row, char mark, const char *name, const char *value, bool sel) {
    char l[64];
    snprintf(l, sizeof l, "%c  %-15s%s", mark, name, value);
    line(row, l, sel);
}

static void draw_setup(void) {
    const settings_t *st = &g_ui.set;
    char v[24];
    setting(ROW_TOP + k_setup_row[D_ARROWS], ' ', false, "Arrows",
            arrows_label(arrows_index(st->layout), v), s.setup == D_ARROWS);
    /* The monitor, and a composite one's artefacts (design.md §6 M18). */
    static const char *const how[COMPOSITE_HOWS] = { "None", "Simple", "Full" };
    setting(ROW_TOP + k_setup_row[D_VIDEO], ' ', false, "Video",
            st->composite ? "Composite" : "RGB", s.setup == D_VIDEO);
    setting(ROW_TOP + k_setup_row[D_ARTEFACTS], ' ', false, "Artifacts",
            how[st->artefacts % COMPOSITE_HOWS], s.setup == D_ARTEFACTS);
    setting(ROW_TOP + k_setup_row[D_PHASE], ' ', false, "Phase",
            st->artefact_red ? "Red" : "Blue", s.setup == D_PHASE);
    setting(ROW_TOP + k_setup_row[D_VIEW], ' ', false, "640px",
            st->view == PANEL_SUB_RGB ? "Sub-pixel" : "Average", s.setup == D_VIEW);
    snprintf(v, sizeof v, "%u", s.backlight / BKL_STEP);
    setting(ROW_TOP + k_setup_row[D_BACKLIGHT], ' ', false, "Backlight", s.backlight ? v : "?",
            s.setup == D_BACKLIGHT);
    snprintf(v, sizeof v, "%u", st->volume);
    setting(ROW_TOP + k_setup_row[D_VOLUME], ' ', false, "Volume", v, s.setup == D_VOLUME);
}

/* ---- the Disks page ---------------------------------------------------------- */

static bool disk_up(void) {
    return dirlist_below(s_dir, DSKIO_DIR)[0] != 0;
}

/* The list's rows: ".." inside a folder, then the folder's entries. */
static int disk_first(void) {
    return disk_up() ? 1 : 0;
}

static int disk_rows(void) {
    return disk_first() + (int)s_list.n;
}

static const dirlist_entry_t *disk_entry(int row) {
    int i = row - disk_first();
    return i >= 0 && i < (int)s_list.n ? &s_list.e[i] : NULL;
}

/* Which drive an image is in: '0' to '3', or a space. */
static char drive_of(const char *path) {
    for (unsigned d = 0; d < COCO3_DISK_DRIVES; d++)
        if (strcasecmp(path, dskio_inserted(d)) == 0) return (char)('0' + d);
    return ' ';
}

/* The end of a path, if it is longer than n. */
static const char *tail(const char *p, size_t n) {
    size_t len = strlen(p);
    return len > n ? p + (len - n) : p;
}

/* A CoCo SDC's drives are its software's to change (sdcio.h). */
static bool sdc_drives(void) {
    return s.m->port.sdc_slot >= 0;
}

static void draw_disks(void) {
    char l[COLS + 1];
    const char *in = dskio_inserted(s_drive);
    snprintf(l, sizeof l, " Drive < %u >  %.24s", s_drive, in[0] ? base(in) : "(empty)");
    line(ROW_TOP, l, false);

    const char *below = dirlist_below(s_dir, DSKIO_DIR);
    snprintf(l, sizeof l, " %-29.29s IN  RO", !s.card ? "No card" : below[0] ? tail(below, 29) : DSKIO_DIR);
    line(DISK_HEAD_ROW, l, true);

    for (int r = 0; r < DISK_ROWS; r++) {
        int i = s.top + r;
        if (i >= disk_rows()) break;
        const dirlist_entry_t *e = disk_entry(i);
        if (!e) {
            /* Up, beside the folder it goes to. */
            char parent[COCO3_PATH_MAX];
            dirlist_folder_of(parent, sizeof parent, s_dir);
            snprintf(l, sizeof l, " .. /%s", tail(dirlist_below(parent, DSKIO_DIR), 34));
        } else if (e->flags & DIRLIST_FOLDER) {
            snprintf(l, sizeof l, " %.37s/", e->name);
        } else {
            char full[COCO3_PATH_MAX];
            char d = dirlist_join(full, sizeof full, s_dir, e->name) ? drive_of(full) : ' ';
            snprintf(l, sizeof l, " %-30.30s %c  %s", e->name, d, (e->flags & DIRLIST_RDONLY) ? "RO" : "");
        }
        line(DISK_LIST_ROW + r, l, s.focus == K_LIST && i == s.sel);
    }
    if (!disk_rows() && s.card) line(DISK_LIST_ROW, " No disks here.", false);
    if (!coco3_disk_fdc(s.m)) line(ROW_BUTTONS - 1, " No disk controller: see Machine.", false);
    if (sdc_drives()) line(ROW_BUTTONS - 1, " The CoCo SDC mounts its own disks.", false);
    static const char *const button[] = { "[Eject]", "[New Disk]" };
    draw_buttons(ROW_BUTTONS, 1, button, 2, s.focus - K_EJECT);
}

/* The folder s_dir listed, and `select` chosen if it is there (a name in
 * the folder), else the first entry. A folder gone from the card is
 * left for DSKIO_DIR. */
static void disks_load(const char *select) {
    dirlist_clear(&s_list);
    if (s.card && !dskio_list(s_dir, &s_list) && disk_up()) {
        snprintf(s_dir, sizeof s_dir, "%s", DSKIO_DIR);
        select = NULL;
        (void)dskio_list(s_dir, &s_list);
    }
    s.sel = s_list.n ? disk_first() : 0;
    s.focus = disk_rows() ? K_LIST : K_EJECT;
    for (unsigned i = 0; select && i < s_list.n; i++)
        if (!strcasecmp(s_list.e[i].name, select)) s.sel = disk_first() + (int)i;
    s.top = s.sel >= DISK_ROWS ? s.sel - DISK_ROWS + 1 : 0;
    if (s_list.total > s_list.n) {
        char t[COLS + 1];
        snprintf(t, sizeof t, " First %u of %u shown", s_list.n, s_list.total);
        say("%s", t);
    }
    log_core1("  disks        : %s, %u entries%s\n", s_dir, s_list.total, s.card ? "" : " (no card)");
}

/* Opened in the folder of the disk in the drive, if there is one; else
 * where the page was last. */
static void open_disks(void) {
    s.page = P_DISKS;
    const char *in = dskio_inserted(s_drive);
    if (in[0] && dirlist_within(in, DSKIO_DIR)) {
        dirlist_folder_of(s_dir, sizeof s_dir, in);
        disks_load(base(in));
    } else {
        disks_load(NULL);
    }
}

/* What a drive holds, as the settings name it for a save. */
static void note_drive(unsigned d) {
    settings_card_name(DSKIO_DIR, dskio_inserted(d), g_ui.set.boot_disk[d]);
}

static void disks_up(void) {
    char left[COCO3_PATH_MAX];
    if (!dirlist_up(s_dir, DSKIO_DIR, left, sizeof left)) return;
    s.status[0] = 0;
    disks_load(left);
}

static void name_start(void) {
    s.name.on = true;
    dskio_next_name(s_dir, s.name.text);
    s.name.len = (unsigned)strlen(s.name.text);
    s.status[0] = 0;
}

/* Letters, digits and -: a name any card takes and the GIME shows. */
static bool name_char(uint8_t c) {
    return c < 0x80u && (isalnum(c) || c == '-');
}

static void name_make(void) {
    if (!s.name.len) return;
    s.name.on = false;
    const char *err = dskio_new(s.m, s_drive, s_dir, s.name.text);
    note_drive(s_drive);
    if (err) {
        say(" No new disk: %.25s", err);
        return;
    }
    disks_load(base(dskio_inserted(s_drive)));
    char t[COLS + 1];
    snprintf(t, sizeof t, " In drive %u: DSKINI%u it", s_drive, s_drive);
    say("%s", t);
}

static void key_name(uint8_t c) {
    switch (c) {
    case PICOCALC_KEY_ENTER: name_make(); return;
    case PICOCALC_KEY_ESC:   s.name.on = false; return;
    case PICOCALC_KEY_BACKSPACE:
    case PICOCALC_KEY_DEL:
        if (s.name.len) s.name.text[--s.name.len] = 0;
        return;
    }
    if (name_char(c) && s.name.len < COCO3_MEDIA_NAME_MAX) {
        s.name.text[s.name.len++] = (char)toupper(c);
        s.name.text[s.name.len] = 0;
    }
}

static void insert(const char *path, const char *name) {
    const char *why = dskio_insert(s.m, s_drive, path);
    /* The drive is empty, or still holds the disk it had (dskio.h). */
    note_drive(s_drive);
    char t[COLS + 1];
    if (why) snprintf(t, sizeof t, " Not in: %.31s", why);
    else if (path) snprintf(t, sizeof t, " Drive %u: %.28s", s_drive, name);
    else snprintf(t, sizeof t, " Drive %u ejected", s_drive);
    say("%s", t);
}

/* A list's own keys: its row chosen, of 0 to `last`, `rows` shown. A
 * screen at a time the selection keeps its row (Shift+Up and Shift+Down,
 * hardware-notes.md §6.3), as pico-coco's. */
static void list_move(uint8_t c, int last, int rows) {
    if (last < 0) return;
    int top_max = last >= rows ? last - rows + 1 : 0;
    switch (c) {
    case PICOCALC_KEY_UP:   if (s.sel > 0) s.sel--; break;
    case PICOCALC_KEY_DOWN: if (s.sel < last) s.sel++; break;
    case PICOCALC_KEY_PAGE_UP:
        s.sel = s.sel > rows ? s.sel - rows : 0;
        s.top = s.top > rows ? s.top - rows : 0;
        break;
    case PICOCALC_KEY_PAGE_DOWN:
        s.sel = s.sel + rows < last ? s.sel + rows : last;
        s.top = s.top + rows < top_max ? s.top + rows : top_max;
        break;
    }
    if (s.sel < s.top) s.top = s.sel;
    if (s.sel >= s.top + rows) s.top = s.sel - rows + 1;
}

static void key_disks(uint8_t c) {
    int last = disk_rows() - 1;
    bool list = s.focus == K_LIST;
    switch (c) {
    case PICOCALC_KEY_ESC:       s.page = P_MAIN; return;
    case PICOCALC_KEY_BACKSPACE: disks_up(); return;
    case PICOCALC_KEY_TAB:  s.focus = focus_step(s.focus, K_FOCI, last >= 0, +1); break;
    case PICOCALC_KEY_HOME: s.focus = focus_step(s.focus, K_FOCI, last >= 0, -1); break;
    case PICOCALC_KEY_LEFT:
    case PICOCALC_KEY_RIGHT:
        s_drive = (s_drive + (c == PICOCALC_KEY_RIGHT ? 1u : COCO3_DISK_DRIVES - 1u)) % COCO3_DISK_DRIVES;
        s.status[0] = 0;
        break;
    case PICOCALC_KEY_ENTER: {
        s.status[0] = 0;
        if (!s.card) { say(" No card.", ""); return; }
        const dirlist_entry_t *e = s.focus == K_LIST ? disk_entry(s.sel) : NULL;
        if (sdc_drives() && (s.focus != K_LIST || (e && !(e->flags & DIRLIST_FOLDER)))) {
            say(" Mount it from the CoCo: DRIVE 0,\"X\"", "");
            return;
        }
        if (s.focus == K_EJECT) { insert(NULL, NULL); return; }
        if (s.focus == K_NEW) { name_start(); return; }
        if (s.sel == 0 && disk_up()) { disks_up(); return; }
        if (!e) return;
        char full[COCO3_PATH_MAX];
        if (!dirlist_join(full, sizeof full, s_dir, e->name)) { say(" The path is too long.", ""); return; }
        if (e->flags & DIRLIST_FOLDER) {
            snprintf(s_dir, sizeof s_dir, "%s", full);
            disks_load(NULL);
            return;
        }
        insert(full, e->name);
        return;
    }
    default:
        if (list) list_move(c, last, DISK_ROWS);
        return;
    }
}

/* ---- Snapshots ---------------------------------------------------------------- */

/* A machine as the page names it: "2 MB HD6309E". */
static void machine_name(char *out, size_t n, unsigned ram_k, coco3_cpu_t cpu) {
    if (ram_k >= 1024u) snprintf(out, n, "%u MB %s", ram_k / 1024u, cpu_name(cpu));
    else snprintf(out, n, "%u KB %s", ram_k, cpu_name(cpu));
}

/* The day FAT packs, YY/MM/DD; none known for 0 or the stamp a file
 * gets without a clock (rtc.h). */
static void fat_date(uint16_t d, char out[12]) {
    if (!d || d == (uint16_t)(RTC_FAT_UNSET >> 16)) snprintf(out, 12, "--/--/--");
    else snprintf(out, 12, "%02u/%02u/%02u", (1980u + (d >> 9)) % 100u, (d >> 5) & 15u, d & 31u);
}

static void draw_snaps(void) {
    static const char *const button[N_COUNT] = { "[Save]", "[Load]", "[Delete]" };
    line(SNAP_HEAD_ROW, " SLOT  DESCRIPTION                 DATE", false);
    for (unsigned i = 0; i < SNAPIO_SLOTS; i++) {
        char l[COLS + 1], what[COLS + 1], date[12] = "--/--/--";
        const snap_info_t *in = &s.held[i];
        if (!s.card) {
            what[0] = 0;
        } else if (!s.used[i]) {
            snprintf(what, sizeof what, "(empty)");
        } else if (!in->ram_k) {
            snprintf(what, sizeof what, "(not readable)");
            fat_date(s.date[i], date);
        } else {
            static const char *const kind[CART_KINDS] = {
                [CART_ROM] = " +CART", [CART_RSDOS] = " +DISK", [CART_SMARTWATCH] = " +CLOCK",
                [CART_ORCH90] = " +ORCH90", [CART_SSC] = " +SSC", [CART_RS232] = " +RS232",
                [CART_SYM12] = " +SYM12",
                [CART_GMC] = " +GMC",
            };
            char mc[24];
            machine_name(mc, sizeof mc, in->ram_k, in->cpu);
            const char *port = in->mpi ? " +MPI" : in->slot[0] < CART_KINDS && kind[in->slot[0]] ? kind[in->slot[0]] : "";
            snprintf(what, sizeof what, "%s%s", mc, port);
            fat_date(s.date[i], date);
        }
        snprintf(l, sizeof l, " %3u   %-22.22s  %s", i + 1u, what, date);
        line(SNAP_LIST_ROW + (int)i, l, i == s_slot);
    }
    draw_buttons(SNAP_BUTTONS, 3, button, N_COUNT, s.button);
}

/* The chosen slot's number as text, for say(). */
static const char *slot_name(void) {
    static char n[2];
    n[0] = (char)('1' + s_slot);
    return n;
}

static void snaps_scan(void) {
    for (unsigned i = 0; i < SNAPIO_SLOTS; i++)
        s.used[i] = s.card && snapio_exists(i, &s.held[i], &s.date[i]);
}

static void open_snaps(void) {
    s.page = P_SNAPS;
    s.button = N_LOAD;
    s.confirm = false;
    snaps_scan();
    unsigned used = 0;
    for (unsigned i = 0; i < SNAPIO_SLOTS; i++) used += s.used[i];
    log_core1("  snapshot     : page open, slot %u, %u of %u slots in use\n", s_slot + 1u, used,
              SNAPIO_SLOTS);
}

static void draw(void);

static void snap_save(void) {
    say(" Saving slot %s...", slot_name());
    draw();
    uint32_t us, bytes;
    snap_status_t st = snapio_save(s.m, s_slot, &us, &bytes);
    log_core1("  snapshot     : save slot %u: %s, %lu bytes, %lu us\n", s_slot + 1u,
              snapshot_status_str(st), (unsigned long)bytes, (unsigned long)us);
    snaps_scan();
    if (st != SNAP_OK) {
        say(" Not saved: %.28s", snapshot_status_str(st));
        return;
    }
    char t[COLS + 1];
    snprintf(t, sizeof t, " Saved slot %u, %lu KB in %lu.%lu s", s_slot + 1u,
             (unsigned long)(bytes / 1024u), (unsigned long)(us / 1000000u),
             (unsigned long)(us / 100000u % 10u));
    say("%s", t);
}

/* The slot's state into the machine, powering on as its machine first if
 * it is another RAM or CPU (snapio.h). A load that fails once the
 * machine has changed, its power-on or a second pass cut short, leaves
 * the machine to be powered on again as it is configured. Loaded, the
 * menu closes on the guest. */
static void snap_load(void) {
    uint32_t t0 = time_us_32();
    say(" Loading slot %s...", slot_name());
    draw();
    snap_info_t in;
    bool recovered = false, changed = false;
    snap_status_t st = snapio_check(s.m, s_slot, &in, &recovered);
    if (snapshot_other_machine(st)) {
        char mc[24];
        machine_name(mc, sizeof mc, in.ram_k, in.cpu);
        const char *why = snapio_power_on(s.m, &in, &st);
        if (why) {
            log_core1("  snapshot     : slot %u: %s; not loaded\n", s_slot + 1u, why);
            say(" Not loaded: %.27s", why);
            return;
        }
        log_core1("  snapshot     : slot %u is the %s's; powered on as it\n", s_slot + 1u, mc);
        changed = true;
    }
    if (st == SNAP_OK) {
        bool torn = false;
        st = snapio_load(s.m, &torn);
        changed = st != SNAP_OK && (changed || torn);
    }
    log_core1("  snapshot     : load slot %u: %s%s, %lu us\n", s_slot + 1u, snapshot_status_str(st),
              recovered ? " (from its .NEW)" : "", (unsigned long)(time_us_32() - t0));
    if (st == SNAP_OK) {
        if (snapio_said()[0]) log_core1("  snapshot     :%s\n", snapio_said());
        /* A state brings its GIME without a power-on, which is where core 0
         * says what runs. */
        g_ui.gime = s.m->cfg.gime;
        s.done = true;
        return;
    }
    if (changed) {
        log_core1("  snapshot     : failed after the machine had changed; powering on again\n");
        g_ui.power = true;
        s.done = true;
        return;
    }
    say(" Not loaded: %.27s", st == SNAP_IO && !s.used[s_slot] ? "the slot is empty"
                                                                : snapshot_status_str(st));
}

static void key_snaps(uint8_t c) {
    switch (c) {
    case PICOCALC_KEY_ESC:       s.page = P_MAIN; return;
    case PICOCALC_KEY_UP:        if (s_slot > 0) s_slot--; break;
    case PICOCALC_KEY_DOWN:      if (s_slot + 1u < SNAPIO_SLOTS) s_slot++; break;
    case PICOCALC_KEY_PAGE_UP:   s_slot = 0; break;
    case PICOCALC_KEY_PAGE_DOWN: s_slot = SNAPIO_SLOTS - 1u; break;
    case PICOCALC_KEY_LEFT:
    case PICOCALC_KEY_HOME:      s.button = (s.button + N_COUNT - 1) % N_COUNT; break;
    case PICOCALC_KEY_RIGHT:
    case PICOCALC_KEY_TAB:       s.button = (s.button + 1) % N_COUNT; break;
    case PICOCALC_KEY_ENTER: {
        if (!s.card) {
            say(" No card.", "");
            return;
        }
        bool again = s.confirm;
        s.confirm = false;
        if (s.button == N_LOAD) {
            snap_load();
        } else if (s.button == N_SAVE) {
            if (s.used[s_slot] && !again) {
                s.confirm = true;
                say(" Enter again to save over slot %s", slot_name());
                return;
            }
            snap_save();
        } else if (s.used[s_slot]) {
            if (!again) {
                s.confirm = true;
                say(" Enter again to delete slot %s", slot_name());
                return;
            }
            /* Destructive, so logged (EL §8.5). */
            bool ok = snapio_delete(s_slot);
            log_core1("  snapshot     : delete slot %u: %s\n", s_slot + 1u, ok ? "deleted" : "not deleted");
            snaps_scan();
            say(ok ? " Slot %s deleted" : " Slot %s not deleted", slot_name());
        } else {
            say(" Slot %s is empty", slot_name());
        }
        return;
    }
    default:
        return;
    }
    s.confirm = false;
    s.status[0] = 0;
}

/* ---- Setup ------------------------------------------------------------------- */

static void set_backlight(int dir) {
    if (!s.backlight) return;
    unsigned v = s.backlight;
    if (dir < 0 && v > BKL_LOWEST) v -= BKL_STEP;
    if (dir > 0 && v + BKL_STEP <= 240u) v += BKL_STEP;
    if (v == s.backlight) return;
    if (sb_write(SB_REG_BKL, (uint8_t)v, NULL) == SB_OK) {
        s.backlight = v;
        g_ui.set.backlight = v / BKL_STEP;
    }
}

/* A row that starts one of a page's groups: the first, or one after a
 * blank row. */
static bool group_start(const int row[], int i) {
    return i == 0 || row[i] != row[i - 1] + 1;
}

/* The first row of the next group (Tab) or the one before (Shift+Tab),
 * round and round, as pico-coco's Setup. */
static int group_step(const int row[], int n, int i, int dir) {
    while (!group_start(row, i)) i--;
    do i = (i + n + dir) % n;
    while (!group_start(row, i));
    return i;
}

static void key_setup(uint8_t c) {
    settings_t *st = &g_ui.set;
    int dir = 0;
    switch (c) {
    case PICOCALC_KEY_ESC:   s.page = P_MAIN; return;
    case PICOCALC_KEY_UP:    s.setup = (s.setup + D_COUNT - 1) % D_COUNT; s.status[0] = 0; return;
    case PICOCALC_KEY_DOWN:  s.setup = (s.setup + 1) % D_COUNT; s.status[0] = 0; return;
    case PICOCALC_KEY_TAB:   s.setup = group_step(k_setup_row, D_COUNT, s.setup, 1); return;
    case PICOCALC_KEY_HOME:  s.setup = group_step(k_setup_row, D_COUNT, s.setup, -1); return;
    case PICOCALC_KEY_LEFT:  dir = -1; break;
    case PICOCALC_KEY_RIGHT:
    case PICOCALC_KEY_ENTER: dir = 1; break;
    default: return;
    }
    s.status[0] = 0;
    switch (s.setup) {
    case D_ARROWS: {
        /* Left and Right stop at the ends; Enter comes round. */
        int i = arrows_index(st->layout);
        if (c == PICOCALC_KEY_ENTER) i = (i + 1) % ARROWS_CHOICES;
        else if ((dir < 0 && i > 0) || (dir > 0 && i < ARROWS_CHOICES - 1)) i += dir;
        arrows_set(i);
        break;
    }
    case D_VIDEO:
        st->composite = !st->composite;
        break;
    case D_ARTEFACTS:
        st->artefacts = (st->artefacts + COMPOSITE_HOWS + (unsigned)dir) % COMPOSITE_HOWS;
        if (!st->composite) say(" Shown when Video is Composite.", "");
        break;
    case D_PHASE:
        st->artefact_red = !st->artefact_red;
        if (!st->composite) say(" Shown when Video is Composite.", "");
        break;
    case D_VIEW:
        st->view = st->view == PANEL_SUB_RGB ? PANEL_AVERAGE : PANEL_SUB_RGB;
        break;
    case D_BACKLIGHT:
        set_backlight(dir);
        break;
    case D_VOLUME:
        if (dir < 0 && st->volume > 0u) st->volume--;
        if (dir > 0 && st->volume < 8u) st->volume++;
        break;
    }
}

/* ---- the Machine page ------------------------------------------------------ */

static const char *const k_kind_label[MK_COUNT] = {
    "None", "Disk Controller", "Speech/Sound", "Orchestra-90", "Symphony 12", "RS-232 Pak", "CoCo SDC",
    "Games Master",
    "SmartWatch", "ROM Cartridge",
};

/* A kind and its image from a name as the settings write it. */
static void stage_name(machine_t *mc, unsigned pos, const char *name) {
    switch (carts_kind(name)) {
    case CART_RSDOS:      mc->kind[pos] = MK_RSDOS; break;
    case CART_SSC:        mc->kind[pos] = MK_SSC; break;
    case CART_ORCH90:     mc->kind[pos] = MK_ORCH90; break;
    case CART_SYM12:      mc->kind[pos] = MK_SYM12; break;
    case CART_RS232:      mc->kind[pos] = MK_RS232; break;
    case CART_SDC:        mc->kind[pos] = MK_SDC; break;
    case CART_SMARTWATCH: mc->kind[pos] = MK_CLOCK; break;
    case CART_GMC:
    case CART_ROM:
        mc->kind[pos] = carts_kind(name) == CART_GMC ? MK_GMC : MK_ROM;
        snprintf(mc->rom[pos], sizeof mc->rom[pos], "%s", carts_image(name));
        break;
    default:              mc->kind[pos] = MK_NONE; break;
    }
}

/* The kinds whose image is a file in /coco/carts/. */
static bool has_image(int kind) {
    return kind == MK_ROM || kind == MK_GMC;
}

/* The name a position's choice is, as the settings write it, into the n
 * bytes at out. */
static void staged_name(const machine_t *mc, unsigned pos, char *out, size_t n) {
    const char *pre = "", *name = "";
    switch (mc->kind[pos]) {
    case MK_RSDOS:  name = CARTS_RSDOS; break;
    case MK_SSC:    name = CARTS_SSC; break;
    case MK_ORCH90: name = CARTS_ORCH90; break;
    case MK_SYM12:  name = CARTS_SYM12; break;
    case MK_RS232:  name = CARTS_RS232; break;
    case MK_SDC:    name = CARTS_SDC; break;
    case MK_CLOCK:  name = CARTS_SMARTWATCH; break;
    case MK_GMC:    pre = CARTS_GMC; name = mc->rom[pos]; break;
    case MK_ROM:    name = mc->rom[pos]; break;
    }
    snprintf(out, n, "%s%.*s", pre, (int)(n - 1u - strlen(pre)), name);
}

/* The machine as it runs: the RAM, the CPU and the port in the pool. */
static void stage_running(machine_t *mc) {
    memset(mc, 0, sizeof *mc);
    mc->cpu = g_ui.cpu;
    mc->ram_k = g_ui.ram_k;
    mc->gime = g_ui.gime;
    snprintf(mc->sdc_dir, sizeof mc->sdc_dir, "%s", g_ui.set.sdc_dir);
    const port_media_t *pm = &g_boot.port;
    mc->mpi = pm->mpi;
    mc->sw = pm->mpi ? pm->mpi_switch + 1u : g_ui.set.mpi_switch;
    if (pm->mpi) {
        for (unsigned k = 0; k < COCO3_MPI_SLOTS; k++) stage_name(mc, k, pm->slot[k].name);
    } else {
        stage_name(mc, POS_SINGLE, pm->slot[0].name);
    }
}

static unsigned machine_pos(void) {
    return s_st.mpi ? s.mslot : POS_SINGLE;
}

static bool pos_differs(unsigned pos) {
    if (s_st.kind[pos] != s_run.kind[pos]) return true;
    if (s_st.kind[pos] == MK_SDC) return strcasecmp(s_st.sdc_dir, s_run.sdc_dir) != 0;
    return has_image(s_st.kind[pos]) && strcasecmp(base(s_st.rom[pos]), base(s_run.rom[pos]));
}

static bool port_staged(void) {
    if (s_st.mpi != s_run.mpi) return true;
    if (!s_st.mpi) return pos_differs(POS_SINGLE);
    if (s_st.sw != s_run.sw) return true;
    for (unsigned k = 0; k < COCO3_MPI_SLOTS; k++)
        if (pos_differs(k)) return true;
    return false;
}

static bool machine_staged(void) {
    return s_st.cpu != s_run.cpu || s_st.ram_k != s_run.ram_k || s_st.gime != s_run.gime ||
           port_staged();
}

static bool row_changed(int id) {
    switch (id) {
    case R_CPU:     return s_st.cpu != s_run.cpu;
    case R_RAM:     return s_st.ram_k != s_run.ram_k;
    case R_GIME:    return s_st.gime != s_run.gime;
    case R_CONNECT: return s_st.mpi != s_run.mpi;
    case R_CART:    return pos_differs(POS_SINGLE);
    case R_SWITCH:  return !s_run.mpi || s_st.sw != s_run.sw;
    case R_SLOT1: case R_SLOT2: case R_SLOT3: case R_SLOT4:
        return !s_run.mpi || pos_differs((unsigned)(id - R_SLOT1));
    }
    return false;
}

/* The settings rows a kind has, into out; how many. */
static int machine_subs(int kind, int out[2]) {
    if (has_image(kind)) { out[0] = S_ROM; return 1; }
    if (kind == MK_RSDOS) { out[0] = S_RSDOS_ROM; out[1] = S_SNDS; return 2; }
    if (kind == MK_SDC) { out[0] = S_SDC_ROM; out[1] = S_SDC_DIR; return 2; }
    if (kind == MK_ORCH90) { out[0] = S_STEREO; out[1] = S_FILTER; return 2; }
    if (kind == MK_SYM12) { out[0] = S_STEREO; return 1; }
    return 0;
}

/* The page's rows as shown, in order, and each one's row on the screen;
 * how many. */
static int machine_rows(int id[R_COUNT], int row[R_COUNT]) {
    int n = 0, at, sub[2], subs = machine_subs(s_st.kind[machine_pos()], sub);
    id[n] = R_CPU, row[n++] = ROW_TOP;
    id[n] = R_RAM, row[n++] = ROW_TOP + 1;
    id[n] = R_GIME, row[n++] = ROW_TOP + 2;
    id[n] = R_CONNECT, row[n++] = ROW_TOP + 4;
    if (s_st.mpi) {
        id[n] = R_SWITCH, row[n++] = ROW_TOP + 5;
        for (int k = 0; k < (int)COCO3_MPI_SLOTS; k++) id[n] = R_SLOT1 + k, row[n++] = ROW_TOP + 7 + k;
        at = MACHINE_SUB_ROW_MPI;
    } else {
        id[n] = R_CART, row[n++] = ROW_TOP + 5;
        at = ROW_TOP + 6;
    }
    for (int i = 0; i < subs; i++) id[n] = R_SUB1 + i, row[n++] = at + i;
    id[n] = R_APPLY, row[n++] = ROW_BUTTONS;
    return n;
}

static bool is_sub(int id) {
    return id == R_SUB1 || id == R_SUB2;
}

/* The CoCo SDC's folder is chosen on a page of its own. */
static bool sdc_dir_row(void) {
    int sub[2];
    return is_sub(s.msel) && machine_subs(s_st.kind[machine_pos()], sub) > s.msel - R_SUB1 &&
           sub[s.msel - R_SUB1] == S_SDC_DIR;
}

/* The row the settings rows belong to: CART, or the slot last chosen. */
static int machine_parent(void) {
    return s_st.mpi ? R_SLOT1 + (int)s.mslot : R_CART;
}

static bool machine_has_subs(void) {
    int sub[2];
    return s.msel == machine_parent() && machine_subs(s_st.kind[machine_pos()], sub) > 0;
}

/* A ROM cartridge's image, as its row shows it. */
static const char *rom_label(unsigned pos) {
    if (s_st.rom[pos][0]) return base(s_st.rom[pos]);
    return s.card ? "None" : "No card";
}

static void draw_machine(void) {
    int id[R_COUNT], row[R_COUNT], n = machine_rows(id, row), sub[2];
    unsigned pos = machine_pos();
    (void)machine_subs(s_st.kind[pos], sub);
    char v[24];
    if (s_st.mpi) line(ROW_TOP + 6, " Slots", false);
    for (int i = 0; i < n; i++) {
        char mark = row_changed(id[i]) ? '*' : ' ';
        bool sel = id[i] == s.msel;
        switch (id[i]) {
        case R_CPU:
            setting(row[i], mark, false, "CPU", cpu_name(s_st.cpu), sel);
            break;
        case R_RAM:
            snprintf(v, sizeof v, "%u KB", s_st.ram_k);
            setting(row[i], mark, false, "RAM", v, sel);
            break;
        case R_GIME:
            setting(row[i], mark, false, "GIME", settings_gime_str(s_st.gime), sel);
            break;
        case R_CONNECT:
            setting(row[i], mark, false, "Cartridge Slot", s_st.mpi ? "Multi-Pak" : "Single", sel);
            break;
        case R_CART:
            setting(row[i], mark, false, "Cartridge", k_kind_label[s_st.kind[POS_SINGLE]], sel);
            break;
        case R_SWITCH:
            snprintf(v, sizeof v, "%u", s_st.sw);
            setting(row[i], mark, false, "Switch", v, sel);
            break;
        case R_SLOT1: case R_SLOT2: case R_SLOT3: case R_SLOT4: {
            int k = id[i] - R_SLOT1;
            snprintf(v, sizeof v, "  %d", k + 1);
            setting(row[i], mark, false, v, k_kind_label[s_st.kind[k]], sel);
            break;
        }
        case R_SUB1: case R_SUB2: {
            char m2 = ' ';
            switch (sub[id[i] - R_SUB1]) {
            case S_ROM:
                m2 = pos_differs(pos) ? '*' : ' ';
                setting(row[i], m2, true, "ROM", rom_label(pos), sel);
                break;
            case S_RSDOS_ROM:
                setting(row[i], m2, true, "ROM", "RS-DOS", sel);
                break;
            case S_SDC_ROM:
                setting(row[i], m2, true, "ROM", "SDC-DOS", sel);
                break;
            case S_SDC_DIR:
                /* The end of it, where two folders differ. */
                m2 = strcasecmp(s_st.sdc_dir, s_run.sdc_dir) ? '*' : ' ';
                snprintf(v, sizeof v, "%s...", s_st.sdc_dir[0] ? tail(s_st.sdc_dir, 18) : "/");
                page_row(row[i], m2, "SD Card", v, sel);
                break;
            case S_SNDS:
                /* The drives' steps and motor (drivesnd.h). */
                setting(row[i], m2, true, "Sounds", on_off(g_ui.set.disk_sounds), sel);
                break;
            case S_STEREO:
                /* Its two DACs or jacks, each to its own ear or both to both (pcm.h). */
                setting(row[i], m2, true, "Stereo", on_off(g_ui.set.stereo), sel);
                break;
            case S_FILTER:
                /* Through its jacks' network or raw (pcm.h). */
                setting(row[i], m2, true, "Filter", on_off(g_ui.set.orch90_filter), sel);
                break;
            }
            break;
        }
        case R_APPLY: {
            static const char *const button[] = { "[Apply and Hard Reset]" };
            draw_buttons(row[i], 1, button, 1, sel ? 0 : -1);
            break;
        }
        }
        /* While Enter has the settings rows, the name of the row they
         * belong to is inverse, as pico-coco's. */
        if (s.min && id[i] == machine_parent()) {
            if (id[i] == R_CART) put(row[i], 1, "Cartridge", true);
            else put(row[i], 2, (char[]){ ' ', (char)('1' + (id[i] - R_SLOT1)), ' ', 0 }, true);
        }
    }
}

static void open_machine(void) {
    s.page = P_MACHINE;
    s.msel = R_CPU;
    s.min = false;
    if (!s.card || !carts_list(&s_list)) dirlist_clear(&s_list);
    stage_running(&s_run);
    s_st = s_run;
    s.mslot = s_st.sw - 1u;
}

/* The next kind at a position: none, the disk controller, the
 * Speech/Sound Cartridge, the Orchestra-90, the Symphony 12, the RS-232
 * pak, the CoCo SDC, the Games Master Cartridge, in a slot the SmartWatch,
 * then a ROM cartridge, those two with ROMs with the image last here, or
 * the card's first. */
static void next_kind(unsigned pos, int dir) {
    int kinds[MK_COUNT], n = 0, at = 0;
    for (int k = 0; k < MK_COUNT; k++)
        if (k != MK_CLOCK || pos != POS_SINGLE) kinds[n++] = k;
    for (int i = 0; i < n; i++)
        if (kinds[i] == s_st.kind[pos]) at = i;
    s_st.kind[pos] = kinds[(at + n + (dir < 0 ? -1 : 1)) % n];
    if (has_image(s_st.kind[pos]) && !s_st.rom[pos][0] && s_list.n)
        snprintf(s_st.rom[pos], sizeof s_st.rom[pos], "%s", s_list.e[0].name);
}

/* The next image for a ROM cartridge: the card's in /coco/carts/, from
 * the first when the one it has is not among them. */
static void next_rom(unsigned pos, int dir) {
    int n = (int)s_list.n, at = -1;
    if (!n) {
        say(s.card ? " No cartridges in " CARTS_DIR : " No card.", "");
        return;
    }
    for (int i = 0; i < n; i++)
        if (!strcasecmp(s_list.e[i].name, base(s_st.rom[pos]))) at = i;
    at = at < 0 ? 0 : (at + n + (dir < 0 ? -1 : 1)) % n;
    snprintf(s_st.rom[pos], sizeof s_st.rom[pos], "%s", s_list.e[at].name);
}

/* ---- the SD Card page: the folder that is the CoCo SDC's card ------------ */

/* ".." inside a folder, then the folders in it. */
static int folder_first(void) {
    return s_folder[0] ? 1 : 0;
}

/* s_folder listed, `select` chosen if it is there. One that is not on the
 * card is left for the nearest above it that is. With no folder to go
 * into, the button has the focus: this is the one. */
static void folder_load(const char *select) {
    while (!dskio_folders(s_folder, &s_list) && s_folder[0])
        (void)dirlist_up(s_folder, "", NULL, 0);
    s.sel = s_list.n ? folder_first() : 0;
    for (unsigned i = 0; select && i < s_list.n; i++)
        if (!strcasecmp(s_list.e[i].name, select)) s.sel = folder_first() + (int)i;
    s.top = s.sel >= FOLDER_ROWS ? s.sel - FOLDER_ROWS + 1 : 0;
    s.focus = s_list.n ? F_LIST : F_USE;
    if (s_list.total > s_list.n) {
        char t[COLS + 1];
        snprintf(t, sizeof t, " First %u of %u shown", s_list.n, s_list.total);
        say("%s", t);
    }
}

static void open_folder(void) {
    if (!s.card) {
        say(" No card.", "");
        return;
    }
    s.page = P_FOLDER;
    snprintf(s_folder, sizeof s_folder, "%s", s_st.sdc_dir);
    folder_load(NULL);
    if (strcasecmp(s_folder, s_st.sdc_dir)) say(" Not there: %.27s", tail(s_st.sdc_dir, 27));
}

static void draw_folder(void) {
    char l[COLS + 1];
    snprintf(l, sizeof l, " %.38s", s_folder[0] ? tail(s_folder, 38) : "/");
    line(ROW_TOP, l, true);
    int n = folder_first() + (int)s_list.n;
    for (int r = 0; r < FOLDER_ROWS && s.top + r < n; r++) {
        int i = s.top + r;
        if (i < folder_first()) snprintf(l, sizeof l, " ..");
        else snprintf(l, sizeof l, " %.37s/", s_list.e[i - folder_first()].name);
        line(FOLDER_LIST_ROW + r, l, s.focus == F_LIST && i == s.sel);
    }
    if (!s_list.n) line(FOLDER_LIST_ROW + n, " No folders in it.", false);
    static const char *const button[] = { "[Use This Folder]" };
    draw_buttons(ROW_BUTTONS, 1, button, 1, s.focus - F_USE);
}

static void folder_up(void) {
    char left[COCO3_PATH_MAX];
    if (dirlist_up(s_folder, "", left, sizeof left)) folder_load(left);
}

/* Back to the Machine page, whose cartridges the list has again. */
static void folder_close(void) {
    s.page = P_MACHINE;
    if (!carts_list(&s_list)) dirlist_clear(&s_list);
}

static void key_folder(uint8_t c) {
    int last = folder_first() + (int)s_list.n - 1;
    s.status[0] = 0;
    switch (c) {
    case PICOCALC_KEY_ESC:       folder_close(); return;
    case PICOCALC_KEY_BACKSPACE: folder_up(); return;
    case PICOCALC_KEY_TAB:
    case PICOCALC_KEY_HOME:
        s.focus = focus_step(s.focus, F_FOCI, last >= 0, c == PICOCALC_KEY_TAB ? 1 : -1);
        return;
    case PICOCALC_KEY_ENTER:
        if (s.focus == F_USE) {
            snprintf(s_st.sdc_dir, sizeof s_st.sdc_dir, "%s", s_folder);
            folder_close();
            if (machine_staged()) say(" Apply hard resets: program lost.", "");
            return;
        }
        if (s.sel < folder_first()) { folder_up(); return; }
        char in[COCO3_SDC_DIR_MAX];
        if (!dirlist_join(in, sizeof in, s_folder, s_list.e[s.sel - folder_first()].name)) {
            say(" The path is too long.", "");
            return;
        }
        snprintf(s_folder, sizeof s_folder, "%s", in);
        folder_load(NULL);
        return;
    }
    if (s.focus == F_LIST) list_move(c, last, FOLDER_ROWS);
}

/* ---- the Machine page's keys ------------------------------------------------ */

/* Up or down the rows shown: the settings rows alone while Enter has
 * gone into them, else every other row. A slot chosen is the one the
 * settings rows are for. */
static void machine_move(int dir) {
    int id[R_COUNT], row[R_COUNT], all = machine_rows(id, row), n = 0, at = 0;
    for (int i = 0; i < all; i++)
        if (is_sub(id[i]) == s.min) id[n++] = id[i];
    for (int i = 0; i < n; i++)
        if (id[i] == s.msel) at = i;
    s.msel = id[(at + n + dir) % n];
    if (s.msel >= R_SLOT1 && s.msel <= R_SLOT4) s.mslot = (unsigned)(s.msel - R_SLOT1);
}

/* Tab and Shift+Tab: the CPU, RAM and GIME, the port, the button. */
static void machine_group(int dir) {
    static const int first[] = { R_CPU, R_CONNECT, R_APPLY };
    int g = s.msel >= R_APPLY ? 2 : s.msel >= R_CONNECT ? 1 : 0;
    s.msel = first[(g + 3 + dir) % 3];
}

/* Apply and Hard Reset: the settings take the staged machine, the port's
 * cartridges are read into the pool now, so that one that will not load
 * stops it with the machine as it was, and the machine is switched off
 * and on (design.md §6 M15). */
static void machine_apply(void) {
    if (!machine_staged()) {
        say(" Nothing to apply.", "");
        return;
    }
    static settings_t want_set;
    want_set = g_ui.set;
    want_set.cpu = s_st.cpu;
    want_set.gime = s_st.gime;
    want_set.ram_k = s_st.ram_k;
    want_set.mpi_switch = s_st.sw;
    snprintf(want_set.sdc_dir, sizeof want_set.sdc_dir, "%s", s_st.sdc_dir);
    if (s_st.mpi) {
        snprintf(want_set.cart, sizeof want_set.cart, "%s", CARTS_MPI);
        for (unsigned k = 0; k < COCO3_MPI_SLOTS; k++) {
            if (has_image(s_st.kind[k]) && !s_st.rom[k][0]) {
                char t[COLS + 1];
                snprintf(t, sizeof t, " Slot %u: no ROM chosen", k + 1u);
                say("%s", t);
                return;
            }
            staged_name(&s_st, k, want_set.slot[k], sizeof want_set.slot[k]);
        }
    } else {
        if (has_image(s_st.kind[POS_SINGLE]) && !s_st.rom[POS_SINGLE][0]) {
            say(" No ROM chosen.", "");
            return;
        }
        staged_name(&s_st, POS_SINGLE, want_set.cart, sizeof want_set.cart);
    }
    if (port_staged()) {
        static port_media_t want;
        carts_from_settings(&want, &want_set);
        if (carts_has(&want, CART_RSDOS) && !g_boot.report.img_found[CART_IMG_DISK]) {
            say(" No Disk BASIC in " ROMS_DIR, "");
            return;
        }
        if (carts_has(&want, CART_SDC) && !g_boot.report.img_found[CART_IMG_SDC]) {
            say(" No SDC-DOS in " ROMS_DIR, "");
            return;
        }
        if (!s.card) {
            say(" No card: the cartridges stay.", "");
            return;
        }
        say(" Reading the cartridges...", "");
        draw();
        /* Straight into the machine's pool (carts.h): the running port's
         * ROMs are read in again if one will not load. */
        const char *err = carts_load(&want, &g_boot.report);
        if (err) {
            (void)carts_load(&g_boot.port, &g_boot.report);
            say(" %.38s", err);
            return;
        }
        g_boot.port = want;
    }
    /* The pool holds the port as staged: no second read at the close. */
    s.applied = true;
    g_ui.set = want_set;
    char mc[24];
    machine_name(mc, sizeof mc, s_st.ram_k, s_st.cpu);
    log_core1("  machine      : applied, %s, %s\n", mc, want_set.cart[0] ? want_set.cart : "no cartridge");
    g_ui.power = true;
    s.done = true;
}

static void key_machine(uint8_t c) {
    int dir = c == PICOCALC_KEY_LEFT ? -1 : 1;
    switch (c) {
    case PICOCALC_KEY_UP:   machine_move(-1); s.status[0] = 0; return;
    case PICOCALC_KEY_DOWN: machine_move(1); s.status[0] = 0; return;
    case PICOCALC_KEY_TAB:
    case PICOCALC_KEY_HOME:
        if (!s.min) machine_group(c == PICOCALC_KEY_TAB ? 1 : -1);
        return;
    case PICOCALC_KEY_ESC:
        if (s.min) {   /* out of the settings rows, to their row */
            s.min = false;
            s.msel = machine_parent();
            return;
        }
        say(machine_staged() ? " Not applied." : "", "");
        s.page = P_MAIN;
        return;
    case PICOCALC_KEY_ENTER:
        if (s.msel == R_APPLY) {
            machine_apply();
            return;
        }
        if (s.msel == R_CART || (s.msel >= R_SLOT1 && s.msel <= R_SLOT4)) {
            /* Into the cartridge's settings rows, if it has any. */
            if (machine_has_subs()) {
                s.min = true;
                s.msel = R_SUB1;
            }
            return;
        }
        break;   /* elsewhere, as Right */
    case PICOCALC_KEY_LEFT:
    case PICOCALC_KEY_RIGHT:
        break;
    default:
        return;
    }
    unsigned pos = machine_pos();
    int sub[2];
    (void)machine_subs(s_st.kind[pos], sub);
    s.status[0] = 0;
    switch (s.msel) {
    case R_CPU:
        s_st.cpu = s_st.cpu == COCO3_CPU_6309 ? COCO3_CPU_6809 : COCO3_CPU_6309;
        break;
    case R_GIME:
        s_st.gime = s_st.gime == COCO3_GIME_1986 ? COCO3_GIME_1987 : COCO3_GIME_1986;
        break;
    case R_RAM: {
        /* 128 KB to 2 MB, a step each way (design.md §6 M11). */
        static const unsigned sizes[] = { 128u, 512u, 1024u, 2048u };
        unsigned i = 0, n = sizeof sizes / sizeof sizes[0];
        while (i + 1u < n && sizes[i] < s_st.ram_k) i++;
        s_st.ram_k = sizes[(i + (dir < 0 ? n - 1u : 1u)) % n];
        break;
    }
    case R_CONNECT:
        s_st.mpi = !s_st.mpi;
        s.mslot = s_st.sw - 1u;
        break;
    case R_CART:
        next_kind(POS_SINGLE, dir);
        break;
    case R_SWITCH:
        s_st.sw = (s_st.sw - 1u + COCO3_MPI_SLOTS + (unsigned)dir) % COCO3_MPI_SLOTS + 1u;
        break;
    case R_SLOT1: case R_SLOT2: case R_SLOT3: case R_SLOT4:
        next_kind((unsigned)(s.msel - R_SLOT1), dir);
        break;
    case R_SUB1: case R_SUB2:
        /* The settings beside the image take effect at once, as Setup's. */
        switch (sub[s.msel - R_SUB1]) {
        case S_ROM:       next_rom(pos, dir); break;
        case S_RSDOS_ROM:
        case S_SDC_ROM:   return;
        case S_SDC_DIR:   open_folder(); return;
        case S_SNDS:      g_ui.set.disk_sounds = !g_ui.set.disk_sounds; return;
        case S_STEREO:    g_ui.set.stereo = !g_ui.set.stereo; return;
        case S_FILTER:    g_ui.set.orch90_filter = !g_ui.set.orch90_filter; return;
        }
        break;
    default:
        return;
    }
    if (!s.status[0] && machine_staged()) say(" Apply hard resets: program lost.", "");
}

/* ---- About, and the keys -------------------------------------------------------- */

#if PICO_COCO3_LOAD
static const char *s_report = "";
#endif

static void open_about(void) {
    uint8_t r[2];
    s.page = P_ABOUT;
    s.sb_ver = sb_read(SB_REG_VER, r) == SB_OK ? r[1] : (int)g_c1.sb_version;
    s.temp_c = board_temp_c();
#if PICO_COCO3_LOAD
    s_report = s.card ? settingsio_load_report(s.m) : "no card";
#endif
}

static void draw_about(void) {
    char l[COLS + 1];
    const board_info_t *b = &g_boot.board;
    snprintf(l, sizeof l, " Pico-Coco3 %.28s", PICO_COCO3_VERSION);
    line(ROW_TOP, l, false);
    char sb[4] = "??";
    if (s.sb_ver >= 0) snprintf(sb, sizeof sb, "%02X", (unsigned)(s.sb_ver & 0xFF));
    int t = s.temp_c < -99 ? -99 : s.temp_c > 999 ? 999 : s.temp_c;
    snprintf(l, sizeof l, " %s %u MHz SB %s %dC", b->chip ? b->chip : "RP2350",
             (unsigned)((b->clk_sys_hz / 1000000u) % 1000u), sb, t);
    line(ROW_TOP + 2, l, false);

    /* The images the boot looked for in /coco/roms/ by SHA-1 (roms.h). */
    line(ROW_TOP + 4, " " ROMS_DIR ":", false);
    static const struct { const char *name; int img; } rom[] = {
        { "CoCo 3 ROM", -1 },
        { "Disk BASIC ROM", CART_IMG_DISK },
        { "Speech/Sound PIC ROM", CART_IMG_SSC_PIC },
        { "Speech/Sound Language ROM", CART_IMG_SSC_AL2 },
        { "Orchestra-90 ROM", CART_IMG_ORCH90 },
        { "RS-232 Pak ROM", CART_IMG_RS232 },
        { "SDC-DOS ROM", CART_IMG_SDC },
    };
    const roms_report_t *rr = &g_boot.report;
    for (unsigned i = 0; i < sizeof rom / sizeof rom[0]; i++) {
        bool found = rom[i].img < 0 ? rr->state == ROMS_FOUND : rr->img_found[rom[i].img];
        snprintf(l, sizeof l, "   %-28s %7s", rom[i].name, found ? "FOUND" : "MISSING");
        line(ROW_TOP + 5 + (int)i, l, false);
    }
    line(ROW_TOP + 13, " ROMs identified by SHA-1", false);

    line(ROW_TOP + 15, " " SETTINGSIO_PATH ":", false);
    const char *st;
    switch (settingsio_state()) {
    case SETTINGSIO_NO_CARD:    st = "No card"; break;
    case SETTINGSIO_NO_FILE:    st = "Missing"; break;
    case SETTINGSIO_UNREADABLE: st = "Unreadable"; break;
    default:                    st = "Read"; break;
    }
    snprintf(l, sizeof l, "   %.37s", settingsio_error()[0] ? settingsio_error() : st);
    line(ROW_TOP + 16, l, false);
#if PICO_COCO3_LOAD
    const load_t *d = &g_load;
    char w[128];   /* longer than any of these; the row clips it */
    snprintf(w, sizeof w, " %lus speed %lu.%lu%% c0 %lu.%lu%% c1 %lu.%lu%%", (unsigned long)d->secs,
             (unsigned long)(d->speed / 10u), (unsigned long)(d->speed % 10u),
             (unsigned long)(d->busy / 10u), (unsigned long)(d->busy % 10u),
             (unsigned long)(d->core1 / 10u), (unsigned long)(d->core1 % 10u));
    line(ROW_TOP + 17, w, false);
    snprintf(w, sizeof w, " field %lu us, worst %lu, over %lu", (unsigned long)d->mean_us,
             (unsigned long)d->worst_us, (unsigned long)d->over);
    line(ROW_TOP + 18, w, false);
    snprintf(w, sizeof w, " gaps %lu, late %lu, frames lost %lu", (unsigned long)d->underruns,
             (unsigned long)d->late, (unsigned long)d->dropped);
    line(ROW_TOP + 19, w, false);
    snprintf(w, sizeof w, " " SETTINGSIO_LOAD " %s", s_report);
    line(ROW_TOP + 20, w, false);
#endif
}

static void draw_help(void) {
    static const char *const keys[][4] = {
        { "F1 F2",  "The CoCo 3's F1 and F2" },
        { "F3",     "Disks" },
        { "F4",     "Setup" },
        { "F5",     "Machine" },
        { "F8",     "Snapshots" },
        { "F9",     "Screenshot (not yet)" },
        { "F10",    "About" },
        { "", "" },
        { "Alt+M",  "Menu", "Ctrl+F3" },
        { "Alt+H",  "These keys", "Ctrl+Shift+F3" },
        { "Alt+P",  "Pause", "Ctrl+F4" },
        { "Alt+K",  "Soft Reset", "Menu" },
        { "Alt+O",  "Hard Reset", "Menu" },
        { "Alt+V",  "640px: Average, Sub-pixel", "Ctrl+F5" },
        { "", "" },
        { "Esc",    "BREAK" },
        { "Tab",    "CLEAR" },
        { "Bksp",   "Left arrow" },
        { "Ctrl",   "CTRL" },
        { "Alt+",   "arrows, 0, @: guest SHIFT", "Alt", "ALT" },
    };
    _Static_assert(sizeof keys / sizeof keys[0] <= ROW_STATUS - ROW_TOP, "the keys fit");
    char l[COLS + 1];
    bool native = kbd_has_pkb2();
    for (unsigned i = 0; i < sizeof keys / sizeof keys[0]; i++) {
        const char *key = native && keys[i][2] ? keys[i][2] : keys[i][0];
        const char *action = native && keys[i][3] ? keys[i][3] : keys[i][1];
        snprintf(l, sizeof l, " %-*s %s", native ? 13 : 9, key, action);
        line(ROW_TOP + (int)i, keys[i][0][0] ? l : "", false);
    }
}

/* ---- the page ------------------------------------------------------------------ */

static void draw(void) {
    static const char *const title[] = {
        [P_MAIN] = "PICO-COCO3",            [P_DISKS] = "PICO-COCO3: DISKS",
        [P_SNAPS] = "PICO-COCO3: SNAPSHOTS", [P_SETUP] = "PICO-COCO3: SETUP",
        [P_MACHINE] = "PICO-COCO3: MACHINE", [P_ABOUT] = "PICO-COCO3: ABOUT",
        [P_HELP] = "PICO-COCO3: KEYS",      [P_FOLDER] = "PICO-COCO3: SD CARD",
    };
    static const char *const keys[] = {
        [P_MAIN] = " Up Down  Enter  Esc back",
        [P_DISKS] = " Enter  < > drive  Tab  Esc back",
        [P_SNAPS] = " Up Down slot  < > button  Enter  Esc",
        [P_SETUP] = " < > changes  Tab  Esc back",
        [P_MACHINE] = " < > changes  Tab  Esc back",
        [P_ABOUT] = " Esc back",
        [P_HELP] = " Esc back",
        [P_FOLDER] = " Enter opens  Tab  Bksp up  Esc back",
    };
    draw_frame(title[s.page]);
    switch (s.page) {
    case P_DISKS:   draw_disks(); break;
    case P_SNAPS:   draw_snaps(); break;
    case P_SETUP:   draw_setup(); break;
    case P_MACHINE: draw_machine(); break;
    case P_ABOUT:   draw_about(); break;
    case P_HELP:    draw_help(); break;
    case P_FOLDER:  draw_folder(); break;
    default:        draw_main(); break;
    }
    if (s.name.on) {
        char l[COLS + 1];
        int at = snprintf(l, sizeof l, " Disk name: %s", s.name.text);
        line(ROW_STATUS, l, false);
        if (at < COLS) put(ROW_STATUS, at, " ", true);
        line(ROW_KEYS, " Enter makes it  Esc cancels", true);
    } else {
        line(ROW_STATUS, s.status, false);
        const char *k = keys[s.page];
        if (s.page == P_MACHINE) {
            if (s.min) k = sdc_dir_row() ? " Enter chooses  Esc back" : " < > changes  Esc back";
            else if (s.msel == R_APPLY) k = " Enter applies  Tab  Esc back";
            else if (machine_has_subs()) k = " < >  Enter settings  Tab  Esc back";
        }
        line(ROW_KEYS, k, true);
    }
    page_send();
}

/* The page into the log, a row a line, for a run over the UART. */
static void dump_page(void) {
    log_core1("  menu page    :\n");
    for (int r = 0; r < ROWS; r++) {
        char row[COLS + 1];
        for (int c = 0; c < COLS; c++) row[c] = s_inv[r][c] && s_text[r][c] == ' ' ? '#' : s_text[r][c];
        row[COLS] = 0;
        log_core1("  |%s|\n", row);
    }
}

static bool read_battery(void) {
    uint8_t r[2];
    int was = s.battery;
    if (sb_read(SB_REG_BAT, r) == SB_OK) s.battery = r[1];
    return s.battery != was;
}

/* ---- the main page ------------------------------------------------------------- */

static void save_settings(void) {
    if (!s.card) {
        say(" No card: not saved.", "");
        return;
    }
    const char *why = settingsio_save(&g_ui.set);
    if (why) say(" Not saved: %.26s", why);
    else say(" Saved to %s", SETTINGSIO_PATH);
}

/* Back to the PicoCalc shell: UF2 Loader's stage3 loads it from the card
 * (THIRD-PARTY.md). The disks went back to the card when the menu opened
 * (menu_run), and the reboot comes between key polls, never in the
 * middle of an I2C transaction (hardware-notes.md §6.1). */
static void exit_to_shell(void) {
    if (!picocalc_shell_loader_present()) { say(" Not started by UF2 Loader.", ""); return; }
    if (!picocalc_shell_card_present()) { say(" No card to load the shell.", ""); return; }
    log_core1("  menu         : exit to the shell\n");
    say(" Exiting to the shell...", "");
    draw();
    if (s.card) storage_unmount();
    busy_wait_ms(100);   /* the UART's last line */
    picocalc_shell_exit();
    s.card = sd_present() && storage_mount() == 0;
    say(" Cannot return to the shell.", "");
}

static void open_setup(void) {
    s.page = P_SETUP;
    s.setup = D_ARROWS;
}

static void open_item(void) {
    s.status[0] = 0;
    switch (s.item) {
    case I_DISKS:   open_disks(); break;
    case I_SNAPS:   open_snaps(); break;
    case I_SETUP:   open_setup(); break;
    case I_MACHINE: open_machine(); break;
    case I_ABOUT:   open_about(); break;
    case I_SOFT:    g_ui.reset = true; s.done = true; break;
    case I_HARD:    g_ui.power = true; s.done = true; break;
    case I_SAVE:    save_settings(); break;
    case I_SHELL:   exit_to_shell(); break;
    }
}

static void key_main(uint8_t c) {
    switch (c) {
    case PICOCALC_KEY_ESC:       s.done = true; break;
    case PICOCALC_KEY_UP:        s.item = (s.item + I_COUNT - 1) % I_COUNT; s.status[0] = 0; break;
    case PICOCALC_KEY_DOWN:      s.item = (s.item + 1) % I_COUNT; s.status[0] = 0; break;
    case PICOCALC_KEY_TAB:       s.item = group_step(k_main_row, I_COUNT, s.item, 1); s.status[0] = 0; break;
    case PICOCALC_KEY_HOME:      s.item = group_step(k_main_row, I_COUNT, s.item, -1); s.status[0] = 0; break;
    case PICOCALC_KEY_PAGE_UP:   s.item = 0; break;
    case PICOCALC_KEY_PAGE_DOWN: s.item = I_COUNT - 1; break;
    case PICOCALC_KEY_ENTER:     open_item(); break;
    }
}

/* Presses only: releases and the MCU's held reports move nothing. Alt is
 * tracked so that Alt+M closes the menu as it opened it. */
static void keys(void) {
    uint8_t st, c;
    while (!s.done && (kbd_pop(&st, &c) || kbd_pop_uart(&st, &c))) {
        if (c == PICOCALC_KEY_ALT) { s.alt = st != KEY_EV_RELEASED; continue; }
        if (st != KEY_EV_PRESSED) continue;
        if (c == UART_PAGE_DUMP) { dump_page(); continue; }
        if (s.alt && (c == 'm' || c == 'M')) { s.done = true; break; }
        if (s.name.on) {
            key_name(c);
            draw();
            continue;
        }
        switch (s.page) {
        case P_SETUP:   key_setup(c); break;
        case P_MACHINE: key_machine(c); break;
        case P_DISKS:   key_disks(c); break;
        case P_SNAPS:   key_snaps(c); break;
        case P_FOLDER:  key_folder(c); break;
        case P_ABOUT:
        case P_HELP:
            if (c == PICOCALC_KEY_ESC || c == PICOCALC_KEY_ENTER) s.page = P_MAIN;
            break;
        default:        key_main(c); break;
        }
        /* A page a key opened goes back to the guest, not the main page. */
        if (s.direct && s.page == P_MAIN) s.done = true;
        if (!s.done) draw();
    }
}

void menu_run(coco3_t *m, unsigned page, bool alt) {
    memset(&s, 0, sizeof s);
    s.m = m;
    s.alt = alt;
    s.battery = -1;

    s.card = sd_present() && storage_mount() == 0;
    if (!s.card) say(" No card.", "");
    /* A written track the disk controller has in hand goes back now:
     * whatever the menu does next, a power-on or a disk changed, it is
     * on the card first (dskio.h). */
    if (s.card) dskio_flush(m);
    if (!s.status[0] && settingsio_error()[0]) say(" %.38s", settingsio_error());

    uint8_t r[2];
    if (sb_read(SB_REG_BKL, r) == SB_OK && r[1] >= BKL_LOWEST) s.backlight = r[1];
    (void)read_battery();

    s.direct = page != KM_PAGE_MAIN;
    switch (page) {
    case KM_PAGE_DISC:     s.item = I_DISKS; open_disks(); break;
    case KM_PAGE_SNAPSHOT: s.item = I_SNAPS; open_snaps(); break;
    case KM_PAGE_SETUP:    s.item = I_SETUP; open_setup(); break;
    case KM_PAGE_MACHINE:  s.item = I_MACHINE; open_machine(); break;
    case KM_PAGE_ABOUT:    s.item = I_ABOUT; open_about(); break;
    case KM_PAGE_HELP:     s.page = P_HELP; break;
    default: break;
    }

    log_core1("  menu         : open at page %u%s\n", page, s.card ? "" : " (no card)");
    s_all = true;
    draw();

    uint32_t last_poll = time_us_32(), last_bat = last_poll;
    while (!s.done) {
        if (time_us_32() - last_poll >= POLL_US) {
            last_poll = time_us_32();
            g_c1.key_events += kbd_poll();
            g_c1.polls++;
            keys();
            if (!s.done && last_poll - last_bat >= BAT_POLL_US) {
                last_bat = last_poll;
                if (read_battery()) draw();
            }
        }
        log_pump();
        /* Never sleep_us on core 1 (hardware-notes.md §9.7). */
        busy_wait_us_32(500);
    }

    /* A hard reset reads the settings' cartridges in first, into the
     * pool the power-on registers (carts.h), unless Apply already did;
     * without a card the port stays as it is. */
    if (g_ui.power && s.card && !s.applied) {
        const char *err = carts_from_card(&g_boot.port, &g_ui.set, &g_boot.report);
        if (err) settingsio_fail("cart", err);
    }
    if (g_ui.power && s.card) sdcio_port(&g_boot.port, &g_ui.set);
    if (s.card) storage_unmount();
    log_core1("  menu         : closed%s%s\n", g_ui.reset ? ", the reset button" : "",
              g_ui.power ? ", off and on" : "");
}

/* ---- pause ------------------------------------------------------------------ */

/* The menu's page for a key, or -1: Alt+M, Alt+H and the function keys,
 * from the same table the guest's keys come from. */
static int menu_key(bool alt, uint8_t c) {
    if (keymap_picocalc_dead(c, alt)) return -1;
    for (size_t i = 0; i < keymap_picocalc_len; i++) {
        const keymap_t *e = &keymap_picocalc[i];
        if (!(e->flags & KM_MENU) || e->row == KM_PAGE_VIEW) continue;
        bool layer = (e->flags & KM_ALT) != 0;
        if (layer && alt && (c == e->code || c == e->code + ('a' - 'A'))) return e->row;
        if (!layer && c == e->code) return e->row;
    }
    return -1;
}

int pause_run(bool alt_held, bool *alt_out) {
    uint8_t r[2] = { 0, 0 };
    bool read = sb_read(SB_REG_BKL, r) == SB_OK;
    uint8_t level = read ? r[1] : BKL_LOWEST;
    bool dimmed = read && level != BKL_LOWEST && sb_write(SB_REG_BKL, BKL_LOWEST, NULL) == SB_OK;
    log_core1("  pause        : paused, backlight %s\n",
              !read ? "unread, left" : dimmed ? "dimmed" : "already lowest");

    bool alt = alt_held, done = false;
    int page = -1;
    uint32_t last_poll = time_us_32();
    while (!done) {
        if (time_us_32() - last_poll >= POLL_US) {
            last_poll = time_us_32();
            g_c1.key_events += kbd_poll();
            g_c1.polls++;
            uint8_t st, c;
            while (!done && (kbd_pop(&st, &c) || kbd_pop_uart(&st, &c))) {
                if (c == PICOCALC_KEY_ALT) { alt = st != KEY_EV_RELEASED; continue; }
                if (st != KEY_EV_PRESSED) continue;
                if (c == PICOCALC_KEY_CTRL || c == PICOCALC_KEY_SHIFT_L ||
                    c == PICOCALC_KEY_SHIFT_R) continue;
                if (alt && (c == 'P' || c == 'p')) continue;
                page = menu_key(alt, c);
                done = true;
            }
        }
        log_pump();
        busy_wait_us_32(500);
    }

    if (dimmed) (void)sb_write(SB_REG_BKL, level, NULL);
    log_core1("  pause        : resumed%s\n", page >= 0 ? " into the menu" : "");
    *alt_out = alt;
    return page;
}
