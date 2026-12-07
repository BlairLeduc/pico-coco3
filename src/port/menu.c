/* menu.c — the emulator's menu and pause (menu.h, design.md §6 M8).
 *
 * pico-coco's menu (CoCo §14, its docs/menus.txt) cut to this machine:
 * the main page's Disks, Snapshots and Setup, then its commands a row
 * apart; Esc
 * goes back a page, or to the guest from the main page or from a page a
 * key opened. The Disks page is a folder of /coco/disks/ with a button
 * under it, Tab between them, and a drive chosen by Left and Right. Setup
 * has the machine (the CPU and the RAM, taken at the next hard reset),
 * the picture's view, the arrows (the keyboard joystick as either stick,
 * analog or digital, or the keys), the backlight, the volume and the
 * drives' sounds; then the port (design.md §6 M13): a cartridge or a
 * Multi-Pak, its four slots and its switch, each stepped through None,
 * the disk controller, the SmartWatch, the Multi-Pak for the port alone,
 * and the images in /coco/carts/, taken at the next hard reset. Its text is the CoCo 3's: the GIME's font, 40 columns,
 * in both cases.
 */

#include "menu.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "pico/stdlib.h"

#include "carts.h"
#include "dirlist.h"
#include "dskio.h"
#include "handoff.h"
#include "kbd.h"
#include "keymatrix.h"
#include "lcd.h"
#include "log.h"
#include "panel.h"
#include "pico_coco3_version.h"
#include "sd.h"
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

#define ROW_TOP    2
#define ROW_STATUS (ROWS - 2)
#define ROW_KEYS   (ROWS - 1)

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

/* A whole row inverse, its text as it is. */
static void row_inverse(int row) {
    memset(s_inv[row], 1, COLS);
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

enum { P_MAIN, P_DISKS, P_SNAPS, P_SETUP, P_ABOUT, P_HELP };

enum { I_DISKS, I_SNAPS, I_SETUP, I_SOFT, I_HARD, I_SAVE, I_ABOUT, I_COUNT };
#define MAIN_ROW(i) (ROW_TOP + (i) + ((i) >= I_SOFT))

/* The port's rows come after the others, so that a run driven over the
 * UART reaches them by the same steps as before them (tools/board-m*.sh);
 * stereo, M14's, after the port, whose Orchestra-90 it is for. */
enum { D_CPU, D_RAM, D_VIEW, D_ARROWS, D_BACKLIGHT, D_VOLUME, D_SOUNDS,
       D_CART, D_SLOT1, D_SLOT2, D_SLOT3, D_SLOT4, D_SWITCH, D_STEREO, D_COUNT };
static const int k_setup_row[D_COUNT] = { 0, 1, 3, 4, 6, 7, 8, 10, 11, 12, 13, 14, 15, 17 };
_Static_assert(D_SLOT4 - D_SLOT1 + 1 == COCO3_MPI_SLOTS, "a row for each slot");
#define SETUP_NOTE_ROW (ROW_TOP + 19)
_Static_assert(SETUP_NOTE_ROW < ROW_STATUS, "Setup's rows fit");

/* The Disks page: the list, then its button. */
enum { K_LIST, K_EJECT };
#define DISK_LIST_ROW (ROW_TOP + 3)
#define DISK_ROWS     (ROW_STATUS - 3 - DISK_LIST_ROW)
#define DISK_BUTTONS  (ROW_STATUS - 2)

/* The Snapshots page: the slots, then a row of its buttons, chosen by
 * Left and Right. Enter on Save over a state, or on Delete, asks again. */
enum { N_SAVE, N_LOAD, N_DELETE, N_COUNT };
#define SNAP_LIST_ROW (ROW_TOP + 2)
#define SNAP_BUTTONS  (SNAP_LIST_ROW + (int)SNAPIO_SLOTS + 1)

/* The arrows' choices, in the Setup row's order: the left stick's two,
 * the keys, the right's two (CoCo §11.4). */
#define ARROWS_CHOICES (KEYLAYOUT_BUILTINS + 1)

static struct {
    coco3_t  *m;
    int       page;
    int       item, setup;
    bool      direct;   /* opened by a key: Esc returns to the guest      */
    bool      done;
    bool      alt;
    bool      card;
    char      status[COLS + 1];
    int       battery;  /* the southbridge's byte, or -1 unread           */
    unsigned  backlight;   /* the register's value, 16-240, 0 unread      */

    /* Snapshots: the slot and button chosen, kept between openings in
     * s_slot; what each slot holds; and an Enter waiting to be pressed
     * again. */
    int       button;
    bool      used[SNAPIO_SLOTS];
    snap_info_t held[SNAPIO_SLOTS];
    bool      confirm;

    /* Disks. */
    unsigned  drive;
    int       focus;
    int       sel, top;
    char      dir[COCO3_PATH_MAX];
} s;

static dirlist_t s_list;
static unsigned  s_slot;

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

static const char *arrows_label(int i) {
    if (i == KEYLAYOUT_STANDARD_AT) return "Keys";
    return keylayout_builtin[i < KEYLAYOUT_STANDARD_AT ? i : i - 1].name;
}

static void arrows_set(int i) {
    if (i == KEYLAYOUT_STANDARD_AT) g_ui.set.layout[0] = 0;
    else snprintf(g_ui.set.layout, sizeof g_ui.set.layout, "%s", arrows_label(i));
}

/* ---- the port: settings.h's names, and /coco/carts/ ----------------------- */

/* The words a slot is stepped through before the images (carts.h): the
 * Multi-Pak only for the port's own row. */
static const char *const k_port_words[] = { "", CARTS_RSDOS, CARTS_SMARTWATCH, CARTS_SSC,
                                             CARTS_ORCH90, CARTS_RS232, CARTS_MPI };
#define PORT_WORDS(port) ((port) ? 7 : 6)

/* The choices for the port's row (port) or a slot's: the words, then the
 * images listed into s_list as Setup opened. */
static int cart_choices(bool port) {
    return PORT_WORDS(port) + (int)s_list.n;
}

static const char *cart_choice(bool port, int i) {
    if (i < PORT_WORDS(port)) return k_port_words[i];
    return s_list.e[i - PORT_WORDS(port)].name;
}

/* The choice a name is, or -1 for one the list does not hold (a path,
 * or an image since taken off the card): shown as it is, and stepped
 * from None. */
static int cart_index(bool port, const char *name) {
    for (int i = 0; i < cart_choices(port); i++) {
        const char *c = cart_choice(port, i);
        if (i < PORT_WORDS(port) ? !strcasecmp(name, c) : !strcasecmp(base(name), c)) return i;
    }
    return -1;
}

static void cart_step(bool port, char name[COCO3_PATH_MAX], int dir) {
    int n = cart_choices(port), i = cart_index(port, name);
    i = i < 0 ? 0 : (i + (dir < 0 ? n - 1 : 1)) % n;
    snprintf(name, COCO3_PATH_MAX, "%s", cart_choice(port, i));
}

/* Whether the settings' port is not the one running: it changes at a
 * hard reset, which reads it in. The controller the boot took out for
 * want of Disk BASIC is taken out here too (carts_from_card). */
static bool port_differs(void) {
    static port_media_t want;
    carts_from_settings(&want, &g_ui.set);
    if (!g_boot.report.img_found[CART_IMG_DISK]) (void)carts_drop_rsdos(&want);
    const port_media_t *now = &g_boot.port;
    if (want.mpi != now->mpi || (want.mpi && want.mpi_switch != now->mpi_switch)) return true;
    for (unsigned i = 0; i < COCO3_MPI_SLOTS; i++)
        if (strcasecmp(want.slot[i].name, now->slot[i].name)) return true;
    return false;
}

static void open_setup(void) {
    s.page = P_SETUP;
    if (!s.card || !carts_list(&s_list)) dirlist_clear(&s_list);
}

/* ---- drawing --------------------------------------------------------------- */

static void draw_frame(const char *title, const char *keys) {
    page_clear();
    char t[COLS + 1];
    snprintf(t, sizeof t, " %s", title);
    put(0, 0, t, true);
    row_inverse(0);
    if (s.battery >= 0) {
        char b[16];
        snprintf(b, sizeof b, "%s %u%% ", (s.battery & 0x80) ? "CHG" : "BAT",
                 (unsigned)s.battery & 0x7Fu);
        put(0, COLS - (int)strlen(b), b, true);
    }
    put(ROW_STATUS, 0, s.status, false);
    char k[COLS + 1];
    snprintf(k, sizeof k, " %s", keys);
    put(ROW_KEYS, 0, k, true);
    row_inverse(ROW_KEYS);
}

static void draw_main(void) {
    static const char *const label[I_COUNT] = {
        "Disks...", "Snapshots...", "Setup...", "Soft reset", "Hard reset", "Save settings", "About...",
    };
    draw_frame("PICO-COCO3", "Arrows  Enter  Esc back");
    for (int i = 0; i < I_COUNT; i++) {
        char l[COLS + 1];
        snprintf(l, sizeof l, " %-39s", label[i]);
        put(MAIN_ROW(i), 0, l, i == s.item);
    }
}

static void setting(int i, const char *name, const char *value) {
    char l[COLS + 1];
    snprintf(l, sizeof l, " %-15s< %s >", name, value);
    char row[COLS + 1];
    snprintf(row, sizeof row, "%-40s", l);
    put(ROW_TOP + k_setup_row[i], 0, row, i == s.setup);
}

static void draw_setup(void) {
    const settings_t *st = &g_ui.set;
    char v[16];
    draw_frame("PICO-COCO3: SETUP", "Arrows  Esc back");
    setting(D_CPU, "CPU", st->cpu == COCO3_CPU_6309 ? "HD6309" : "MC6809E");
    unsigned ram_k = coco3_ram_k(st->ram_k);
    if (ram_k >= 1024u) snprintf(v, sizeof v, "%u MB", ram_k / 1024u);
    else snprintf(v, sizeof v, "%u KB", ram_k);
    setting(D_RAM, "RAM", v);
    setting(D_VIEW, "640-wide view", st->view == PANEL_SUB_RGB ? "Sub-pixel" : "Averaged");
    setting(D_ARROWS, "Arrows", arrows_label(arrows_index(st->layout)));
    snprintf(v, sizeof v, "%u", s.backlight ? s.backlight / BKL_STEP : 0u);
    setting(D_BACKLIGHT, "Backlight", s.backlight ? v : "?");
    snprintf(v, sizeof v, "%u", st->volume);
    setting(D_VOLUME, "Volume", v);
    setting(D_SOUNDS, "Disk sounds", on_off(st->disk_sounds));
    setting(D_CART, "Cartridge", carts_label(st->cart));
    bool mpi = carts_kind(st->cart) == CART_MPI;
    for (unsigned i = 0; i < COCO3_MPI_SLOTS; i++) {
        char n[16];
        snprintf(n, sizeof n, "  Slot %u", i + 1u);
        setting(D_SLOT1 + (int)i, n, mpi ? carts_label(st->slot[i]) : "-");
    }
    snprintf(v, sizeof v, "%u", st->mpi_switch);
    setting(D_SWITCH, "  Switch", mpi ? v : "-");
    /* An Orchestra-90's DACs each to its own ear, or the mono to both
     * (design.md §6 M14). */
    setting(D_STEREO, "Stereo", on_off(st->stereo));
    bool machine = st->cpu != g_ui.cpu || ram_k != g_ui.ram_k, port = port_differs();
    if (machine || port)
        put(SETUP_NOTE_ROW, 1, machine && port ? "These change at a hard reset."
                               : machine       ? "The CPU and RAM change at a hard reset."
                                               : "The cartridges change at a hard reset.", false);
}

/* The entry on the list's row i: ".." first below the root. */
static bool below_root(void) {
    return strcasecmp(s.dir, DSKIO_DIR) != 0;
}

static int list_len(void) {
    return (int)s_list.n + (below_root() ? 1 : 0);
}

static const dirlist_entry_t *list_entry(int i) {
    if (below_root()) i--;
    return i >= 0 && i < (int)s_list.n ? &s_list.e[i] : NULL;
}

/* The drives an image is in, as digits. */
static void drives_of(const char *name, char out[COCO3_DISK_DRIVES + 1]) {
    char full[COCO3_PATH_MAX];
    unsigned n = 0;
    if (dirlist_join(full, sizeof full, s.dir, name)) {
        for (unsigned d = 0; d < COCO3_DISK_DRIVES; d++)
            if (!strcasecmp(dskio_inserted(d), full)) out[n++] = (char)('0' + d);
    }
    out[n] = 0;
}

static void draw_disks(void) {
    draw_frame("PICO-COCO3: DISKS", "Enter  < > drive  Tab  Esc back");
    char l[COLS + 1];
    const char *in = dskio_inserted(s.drive);
    snprintf(l, sizeof l, " Drive < %u >  %.24s", s.drive, in[0] ? base(in) : "(empty)");
    put(ROW_TOP, 0, l, false);
    const char *below = dirlist_below(s.dir, DSKIO_DIR);
    snprintf(l, sizeof l, " %-24.24s      IN  RO", below[0] ? below : "/coco/disks");
    put(ROW_TOP + 2, 0, l, true);
    row_inverse(ROW_TOP + 2);
    int n = list_len();
    for (int r = 0; r < DISK_ROWS; r++) {
        int i = s.top + r;
        if (i >= n) break;
        const dirlist_entry_t *e = list_entry(i);
        char ins[COCO3_DISK_DRIVES + 1] = "";
        char name[COLS + 1];
        if (!e) {
            snprintf(name, sizeof name, ".. (up)");
        } else if (e->flags & DIRLIST_FOLDER) {
            snprintf(name, sizeof name, "%.28s/", e->name);
        } else {
            snprintf(name, sizeof name, "%.29s", e->name);
            drives_of(e->name, ins);
        }
        snprintf(l, sizeof l, " %-30.30s %-4s%s", name, ins,
                 e && (e->flags & DIRLIST_RDONLY) ? "RO" : "");
        char row[COLS + 1];
        snprintf(row, sizeof row, "%-40s", l);
        put(DISK_LIST_ROW + r, 0, row, s.focus == K_LIST && i == s.sel);
    }
    if (!n) put(DISK_LIST_ROW, 1, s.card ? "No disks here." : "No card.", false);
    if (s_list.total > s_list.n) {
        snprintf(l, sizeof l, " %u of %u shown", s_list.n, s_list.total);
        put(DISK_LIST_ROW + DISK_ROWS, 0, l, false);
    }
    put(DISK_BUTTONS, 1, "[Eject]", s.focus == K_EJECT);
    if (!coco3_disk_fdc(s.m)) put(DISK_BUTTONS, 10, "No disk controller fitted.", false);
}

/* A machine as the page names it: "2 MB HD6309". */
static void machine_name(char *out, size_t n, unsigned ram_k, coco3_cpu_t cpu) {
    if (ram_k >= 1024u) snprintf(out, n, "%u MB %s", ram_k / 1024u, cpu == COCO3_CPU_6309 ? "HD6309" : "MC6809E");
    else snprintf(out, n, "%u KB %s", ram_k, cpu == COCO3_CPU_6309 ? "HD6309" : "MC6809E");
}

static void draw_snaps(void) {
    static const char *const button[N_COUNT] = { "[Save]", "[Load]", "[Delete]" };
    draw_frame("PICO-COCO3: SNAPSHOTS", "Up Down slot  < > button  Enter  Esc");
    for (unsigned i = 0; i < SNAPIO_SLOTS; i++) {
        char l[COLS + 1], what[COLS + 1];
        const snap_info_t *in = &s.held[i];
        if (!s.used[i]) {
            snprintf(what, sizeof what, "%s", s.card ? "(empty)" : "");
        } else if (!in->ram_k) {
            snprintf(what, sizeof what, "(not readable)");
        } else {
            char mc[24];
            machine_name(mc, sizeof mc, in->ram_k, in->cpu);
            static const char *const kind[CART_KINDS] = { "", " +CART", " +DISK", " +CLOCK", "" };
            const char *port = in->mpi ? " +MPI" : in->slot[0] < CART_KINDS ? kind[in->slot[0]] : "";
            snprintf(what, sizeof what, "%s%s, %lu KB", mc, port, (unsigned long)in->blocks * 8u);
        }
        snprintf(l, sizeof l, " Slot %u  %-31.31s", i + 1u, what);
        put(SNAP_LIST_ROW + (int)i, 0, l, i == s_slot);
    }
    int col = 1;
    for (int b = 0; b < N_COUNT; b++) {
        put(SNAP_BUTTONS, col, button[b], b == s.button);
        col += (int)strlen(button[b]) + 2;
    }
    if (!s.card) put(SNAP_BUTTONS + 2, 1, "No card.", false);
}

static void draw_about(void) {
    char l[COLS + 1];
    int r = ROW_TOP;
    draw_frame("PICO-COCO3: ABOUT", "Esc back");
    put(r++, 1, "Tandy Color Computer 3 for the", false);
    put(r++, 1, "ClockworkPi PicoCalc", false);
    snprintf(l, sizeof l, "Firmware %.30s", PICO_COCO3_VERSION);
    put(r++, 1, l, false);
    r++;
    snprintf(l, sizeof l, "Running  %u KB, %s", g_ui.ram_k,
             g_ui.cpu == COCO3_CPU_6309 ? "HD6309" : "MC6809E");
    put(r++, 1, l, false);
    put(r++, 1, "RAM in   PSRAM", false);
    snprintf(l, sizeof l, "ROM      %.30s", g_boot.report.name);
    put(r++, 1, l, false);
    snprintf(l, sizeof l, "Disk     %.30s",
             g_boot.report.img_found[CART_IMG_DISK] ? g_boot.report.img_name[CART_IMG_DISK] : "no Disk BASIC");
    put(r++, 1, l, false);
    r++;
    snprintf(l, sizeof l, "Settings %s, %s", SETTINGSIO_PATH,
             settingsio_state_str(settingsio_state()));
    put(r++, 1, l, false);
    if (settingsio_error()[0]) {
        snprintf(l, sizeof l, "         %.29s", settingsio_error());
        put(r++, 1, l, false);
    }
    r++;
    put(r++, 1, "GPL-3.0. ROMs are the user's own.", false);
}

static void draw_help(void) {
    static const char *const lines[] = {
        "Alt+M   the menu",
        "Alt+H   this page",
        "Alt+P   pause",
        "Alt+K   the reset button",
        "Alt+O   off and on",
        "Alt+V   the 640-wide view",
        "F1 F2   the CoCo 3's own keys",
        "F3      Disks",
        "F4      Snapshots",
        "F5      Setup",
        "F10     About",
        "Ctrl    CTRL",
        "Alt+arrows, Alt+0, Alt+@",
        "        the CoCo's own, shifted",
    };
    draw_frame("PICO-COCO3: KEYS", "Esc back");
    for (size_t i = 0; i < sizeof lines / sizeof lines[0]; i++)
        put(ROW_TOP + (int)i, 1, lines[i], false);
}

static void draw(void) {
    switch (s.page) {
    case P_DISKS: draw_disks(); break;
    case P_SNAPS: draw_snaps(); break;
    case P_SETUP: draw_setup(); break;
    case P_ABOUT: draw_about(); break;
    case P_HELP:  draw_help(); break;
    default:      draw_main(); break;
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

/* ---- the Disks page ---------------------------------------------------------- */

static void disks_load(const char *select) {
    if (!s.card || !dskio_list(s.dir, &s_list)) dirlist_clear(&s_list);
    s.sel = 0;
    if (select) {
        for (unsigned i = 0; i < s_list.n; i++)
            if (!strcasecmp(s_list.e[i].name, select)) s.sel = (int)i + (below_root() ? 1 : 0);
    }
    s.top = s.sel >= DISK_ROWS ? s.sel - DISK_ROWS / 2 : 0;
}

static void open_disks(void) {
    s.page = P_DISKS;
    s.focus = K_LIST;
    /* The folder of the drive's disk, if it is under the root. */
    const char *in = dskio_inserted(s.drive);
    char folder[COCO3_PATH_MAX];
    dirlist_folder_of(folder, sizeof folder, in);
    if (in[0] && dirlist_within(folder, DSKIO_DIR)) snprintf(s.dir, sizeof s.dir, "%s", folder);
    else snprintf(s.dir, sizeof s.dir, "%s", DSKIO_DIR);
    disks_load(in[0] ? base(in) : NULL);
}

static void insert(const char *path) {
    const char *why = dskio_insert(s.m, s.drive, path);
    if (why) {
        say(" %.38s", why);
        /* The drive is empty, or still holds the disk it had (dskio.h). */
        settings_card_name(DSKIO_DIR, dskio_inserted(s.drive), g_ui.set.boot_disk[s.drive]);
        return;
    }
    settings_card_name(DSKIO_DIR, path ? path : "", g_ui.set.boot_disk[s.drive]);
    if (path) {
        char t[COLS + 1];
        snprintf(t, sizeof t, " Drive %u: %.28s", s.drive, base(path));
        say("%s", t);
    } else {
        char t[COLS + 1];
        snprintf(t, sizeof t, " Drive %u ejected", s.drive);
        say("%s", t);
    }
}

static void key_disks(uint8_t c) {
    int n = list_len();
    switch (c) {
    case PICOCALC_KEY_ESC:
        s.page = P_MAIN;
        return;
    case PICOCALC_KEY_LEFT:
    case PICOCALC_KEY_RIGHT:
        s.drive = (s.drive + (c == PICOCALC_KEY_LEFT ? COCO3_DISK_DRIVES - 1u : 1u)) %
                  COCO3_DISK_DRIVES;
        return;
    case PICOCALC_KEY_TAB:
        s.focus = s.focus == K_LIST ? K_EJECT : K_LIST;
        return;
    case PICOCALC_KEY_UP:
    case PICOCALC_KEY_DOWN:
        if (s.focus != K_LIST || !n) return;
        s.sel = (s.sel + (c == PICOCALC_KEY_UP ? n - 1 : 1)) % n;
        if (s.sel < s.top) s.top = s.sel;
        if (s.sel >= s.top + DISK_ROWS) s.top = s.sel - DISK_ROWS + 1;
        return;
    case PICOCALC_KEY_ENTER:
        break;
    default:
        return;
    }
    s.status[0] = 0;
    if (!s.card) {
        say(" No card.", "");
        return;
    }
    if (s.focus == K_EJECT) {
        insert(NULL);
        return;
    }
    if (!n) return;
    const dirlist_entry_t *e = list_entry(s.sel);
    if (!e) {
        char left[COCO3_PATH_MAX];
        if (dirlist_up(s.dir, DSKIO_DIR, left, sizeof left)) disks_load(left);
        return;
    }
    char path[COCO3_PATH_MAX];
    if (!dirlist_join(path, sizeof path, s.dir, e->name)) {
        say(" Name too long.", "");
        return;
    }
    if (e->flags & DIRLIST_FOLDER) {
        snprintf(s.dir, sizeof s.dir, "%s", path);
        disks_load(NULL);
        return;
    }
    insert(path);
}

/* ---- Snapshots ---------------------------------------------------------------- */

/* The chosen slot's number as text, for say(). */
static const char *slot_name(void) {
    static char n[2];
    n[0] = (char)('1' + s_slot);
    return n;
}

static void snaps_scan(void) {
    for (unsigned i = 0; i < SNAPIO_SLOTS; i++)
        s.used[i] = s.card && snapio_exists(i, &s.held[i]);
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
    case PICOCALC_KEY_ESC:   s.page = P_MAIN; return;
    case PICOCALC_KEY_UP:    s_slot = (s_slot + SNAPIO_SLOTS - 1u) % SNAPIO_SLOTS; break;
    case PICOCALC_KEY_DOWN:  s_slot = (s_slot + 1u) % SNAPIO_SLOTS; break;
    case PICOCALC_KEY_LEFT:  s.button = (s.button + N_COUNT - 1) % N_COUNT; break;
    case PICOCALC_KEY_RIGHT:
    case PICOCALC_KEY_TAB:   s.button = (s.button + 1) % N_COUNT; break;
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
            bool ok = snapio_delete(s_slot);
            snaps_scan();
            say(ok ? " Slot %s deleted" : " Slot %s not deleted", slot_name());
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

static void key_setup(uint8_t c) {
    settings_t *st = &g_ui.set;
    int dir = 0;
    switch (c) {
    case PICOCALC_KEY_ESC:   s.page = P_MAIN; return;
    case PICOCALC_KEY_UP:    s.setup = (s.setup + D_COUNT - 1) % D_COUNT; return;
    case PICOCALC_KEY_DOWN:  s.setup = (s.setup + 1) % D_COUNT; return;
    case PICOCALC_KEY_LEFT:  dir = -1; break;
    case PICOCALC_KEY_RIGHT:
    case PICOCALC_KEY_ENTER: dir = 1; break;
    default: return;
    }
    switch (s.setup) {
    case D_CPU:
        st->cpu = st->cpu == COCO3_CPU_6309 ? COCO3_CPU_6809 : COCO3_CPU_6309;
        break;
    case D_RAM: {
        /* 128 KB to 2 MB, a step each way (design.md §6 M11). */
        static const unsigned sizes[] = { 128u, 512u, 1024u, 2048u };
        unsigned i = 0, n = sizeof sizes / sizeof sizes[0];
        while (i + 1u < n && sizes[i] < coco3_ram_k(st->ram_k)) i++;
        st->ram_k = sizes[(i + (dir < 0 ? n - 1u : 1u)) % n];
        break;
    }
    case D_VIEW:
        st->view = st->view == PANEL_SUB_RGB ? PANEL_AVERAGE : PANEL_SUB_RGB;
        break;
    case D_ARROWS: {
        int i = arrows_index(st->layout);
        if (dir < 0 && i > 0) i--;
        if (dir > 0 && i < ARROWS_CHOICES - 1) i++;
        arrows_set(i);
        break;
    }
    case D_BACKLIGHT:
        set_backlight(dir);
        break;
    case D_VOLUME:
        if (dir < 0 && st->volume > 0u) st->volume--;
        if (dir > 0 && st->volume < 8u) st->volume++;
        break;
    case D_SOUNDS:
        st->disk_sounds = !st->disk_sounds;
        break;
    case D_CART:
        cart_step(true, st->cart, dir);
        break;
    case D_SLOT1: case D_SLOT2: case D_SLOT3: case D_SLOT4:
        if (carts_kind(st->cart) == CART_MPI) cart_step(false, st->slot[s.setup - D_SLOT1], dir);
        break;
    case D_SWITCH:
        if (carts_kind(st->cart) != CART_MPI) break;
        st->mpi_switch = (st->mpi_switch + (dir < 0 ? COCO3_MPI_SLOTS - 2u : 0u)) % COCO3_MPI_SLOTS + 1u;
        break;
    case D_STEREO:
        st->stereo = !st->stereo;
        break;
    }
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

static void open_item(void) {
    s.status[0] = 0;
    switch (s.item) {
    case I_DISKS: open_disks(); break;
    case I_SNAPS: open_snaps(); break;
    case I_SETUP: open_setup(); break;
    case I_SOFT:  g_ui.reset = true; s.done = true; break;
    case I_HARD:  g_ui.power = true; s.done = true; break;
    case I_SAVE:  save_settings(); break;
    case I_ABOUT: s.page = P_ABOUT; break;
    }
}

static void key_main(uint8_t c) {
    switch (c) {
    case PICOCALC_KEY_ESC:   s.done = true; break;
    case PICOCALC_KEY_UP:    s.item = (s.item + I_COUNT - 1) % I_COUNT; break;
    case PICOCALC_KEY_DOWN:  s.item = (s.item + 1) % I_COUNT; break;
    case PICOCALC_KEY_ENTER: open_item(); break;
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
        switch (s.page) {
        case P_SETUP: key_setup(c); break;
        case P_DISKS: key_disks(c); break;
        case P_SNAPS: key_snaps(c); break;
        case P_ABOUT:
        case P_HELP:
            if (c == PICOCALC_KEY_ESC || c == PICOCALC_KEY_ENTER) s.page = P_MAIN;
            break;
        default:      key_main(c); break;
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
    case KM_PAGE_DISC:    s.item = I_DISKS; open_disks(); break;
    case KM_PAGE_SNAPSHOT: s.item = I_SNAPS; open_snaps(); break;
    case KM_PAGE_SETUP:
    case KM_PAGE_MACHINE: s.item = I_SETUP; open_setup(); break;
    case KM_PAGE_ABOUT:   s.item = I_ABOUT; s.page = P_ABOUT; break;
    case KM_PAGE_HELP:    s.page = P_HELP; break;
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
     * pool the power-on registers (carts.h); without a card the port
     * stays as it is. */
    if (g_ui.power && s.card) {
        const char *err = carts_from_card(&g_boot.port, &g_ui.set, &g_boot.report);
        if (err) settingsio_fail("cart", err);
    }
    if (s.card) storage_unmount();
    log_core1("  menu         : closed%s%s\n", g_ui.reset ? ", the reset button" : "",
              g_ui.power ? ", off and on" : "");
}

/* ---- pause ------------------------------------------------------------------ */

/* The menu's page for a key, or -1: Alt+M, Alt+H and the function keys,
 * from the same table the guest's keys come from. */
static int menu_key(bool alt, uint8_t c) {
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
