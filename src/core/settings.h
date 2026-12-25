/* settings.h — the emulator's settings at power-on, and the card file
 * that changes them, /coco/coco3.ini (design.md §6 M8; CoCo §12.6;
 * EL §8.7).
 *
 * settings_default() is where every default lives: the machine's own
 * (coco3_config_default's RAM and CPU) and the host's. The file names
 * only what it changes, one `key = value` a line:
 *
 *   ram         = 128 | 512        KB
 *   cpu         = 6809 | 6309      the MC6809E or the HD6309
 *   gime        = 1986 | 1987      which GIME (gime.h)
 *   volume      = 0-8
 *   backlight   = 1-15
 *   layout      = standard | <name>    a game layout: L ANALOG, L DIGITAL,
 *                                  R DIGITAL, R ANALOG (CoCo §11.4)
 *   view        = averaged | subpixel  how a 640-wide line is drawn on
 *                                  the panel's 320 (panel.h)
 *   video       = rgb | composite  the monitor (composite.h)
 *   artifacts   = off | simple | full    a composite monitor's artefact
 *                                  colours, spelt as the CoCo's manuals
 *   artifact_phase = blue | red    which of their two colours is which
 *   disk_sounds = on | off         the drives' steps and motor heard
 *   boot_disk   = <file>           a disk in /coco/disks/ put in drive 0;
 *   boot_disk1 .. boot_disk3       and in drives 1 to 3
 *   cart        = <file> | rsdos | smartwatch | ssc | orch90 | rs232 |
 *                 sdc | sym12 | gmc:<file> | mpi
 *                                  a ROM cartridge in /coco/carts/, the
 *                                  RS-DOS controller with Disk BASIC
 *                                  (rsdos.h), the SmartWatch alone, the
 *                                  Speech/Sound Cartridge, the
 *                                  Orchestra-90, the Deluxe RS-232
 *                                  Program Pak (design.md §6 M14), the
 *                                  CoCo SDC (sdc.h), the Symphony 12
 *                                  (sym12.h), a ROM in the Games Master
 *                                  Cartridge (cart.h), which one over 32
 *                                  KB is in without the word,
 *                                  a Multi-Pak, or
 *                                  none (left empty);
 *                                  rsdos by default, taken out when
 *                                  the card has no Disk BASIC
 *   slot1 .. slot4 = <file> | rsdos | smartwatch | ssc | orch90 | rs232 |
 *                 sdc | sym12 | gmc:<file>
 *                                  the Multi-Pak's slots (cart.h): any
 *                                  of the above but a Multi-Pak, or empty
 *   mpi_switch  = 1-4              its front switch: the slot it starts
 *   stereo      = on | off         an Orchestra-90's DACs, or a Symphony
 *                                  12's jacks, each to its own ear, or
 *                                  the mono to both
 *   orch90_filter = on | off       an Orchestra-90 through its jacks'
 *                                  network (pcm.h), or raw
 *   sdc_dir     = <folder>         the folder that is the CoCo SDC's SD
 *                                  card, from the card's root
 *                                  (design.md §6 M16); /coco/sdc by
 *                                  default
 *
 * The keys, the values and the file's name are pico-coco's where the
 * machines share them, so the two emulators read a card alike; a file
 * of the other's keys is refused a line at a time and the rest applies.
 *
 * The parser is here, in the core, so it is tested on the host. What a
 * value names on the card is the port's to find, and it says so when it
 * cannot.
 *
 * pico-coco's settings.c with the CoCo 3's keys, the rewrite unchanged.
 */
#ifndef PICO_COCO3_SETTINGS_H
#define PICO_COCO3_SETTINGS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "coco3.h"
#include "config.h"

/* Where a bare disk or cartridge name in the file is looked for. */
#define SETTINGS_DISK_DIR COCO3_DISK_DIR
#define SETTINGS_CART_DIR "/coco/carts"
#define SETTINGS_RSDOS    "rsdos"

typedef struct {
    unsigned    ram_k;       /* 128, 512, 1024 or 2048                    */
    coco3_cpu_t cpu;
    coco3_gime_t gime;
    unsigned    volume;      /* 0-8, as the menu shows it                 */
    unsigned    backlight;   /* 1-15, as the menu shows it; 0 leaves the
                                panel's own, and a save keeps the file's  */
    unsigned    view;        /* PANEL_AVERAGE or PANEL_SUB_RGB            */
    unsigned    composite;   /* 1 for a composite monitor, 0 for RGB      */
    unsigned    artefacts;   /* COMPOSITE_OFF, _SIMPLE or _FULL           */
    unsigned    artefact_red;   /* 1 for the red phase, 0 for the blue    */
    bool        disk_sounds; /* the drives' steps and motor (drivesnd.h)  */
    /* A layout's name, upper case; "" is the standard map. */
    char        layout[COCO3_KEYMAP_NAME_LEN + 1];
    /* As written in the file, "" for none. The port resolves a bare name
     * against SETTINGS_DISK_DIR. */
    char        boot_disk[COCO3_DISK_DRIVES][COCO3_PATH_MAX];   /* by drive */
    /* As written, "" for none, resolved by the port as the disks are
     * against SETTINGS_CART_DIR; the slots and switch count only when
     * cart is "mpi" (design.md §6 M13). */
    char        cart[COCO3_PATH_MAX];
    char        slot[COCO3_MPI_SLOTS][COCO3_PATH_MAX];
    unsigned    mpi_switch;  /* 1-4                                       */
    bool        stereo;      /* an Orchestra-90 or Symphony 12 in stereo (pcm.h) */
    bool        orch90_filter;   /* through its jacks' network (pcm.h)    */
    char        sdc_dir[COCO3_SDC_DIR_MAX];   /* the CoCo SDC's card: from
                                the root, "" the root itself              */
} settings_t;

void settings_default(settings_t *s);

typedef enum {
    SET_OK = 0,
    SET_SYNTAX,         /* not key = value                  */
    SET_UNKNOWN,        /* no such setting                  */
    SET_BAD_VALUE,      /* not one of the setting's values  */
    SET_DUPLICATE,      /* the setting was given twice      */
    SET_TOO_LONG,       /* a line, a path, or a rewritten file */
    SET_MISMATCH,       /* a rewrite that does not read back */
} settings_status_t;

/* Apply the file's text over *s, which holds the defaults or an earlier
 * file's values. A line that is wrong changes nothing and the lines after
 * it still apply, so one typing mistake does not cost the rest of the
 * file. Returns the first line's status, and its number in *line (0 when
 * every line was good). */
settings_status_t settings_parse(settings_t *s, const char *text, size_t len,
                                 unsigned *line);
const char *settings_status_str(settings_status_t st);

/* *s written into the file's text, for the menu's save. The text is
 * edited, not regenerated (EL §8.7):
 *
 *   - a key the file already gives keeps its line, its place, its
 *     indentation and its comment; only the value changes, and not even
 *     that if the value there already says the same;
 *   - a key the file does not give is appended only if the value differs
 *     from the default, so a default the user never touched keeps
 *     following the firmware's;
 *   - a line naming a key with a value the parser refuses is that key's
 *     line if no other line gives the key a good value, and the value in
 *     force is written over the refused one; if another line does, the
 *     refused line becomes a comment, "# " before its text, as it does
 *     when the value in force is one no line can say (a backlight of 0);
 *   - everything else — comments, blank lines, other keys, lines that do
 *     not parse — is copied as it stands;
 *   - the file's own line ending is kept, and appended lines use it.
 *
 * A key given twice is SET_DUPLICATE, and a result longer than
 * COCO3_SETTINGS_FILE_MAX is SET_TOO_LONG. The result is parsed back
 * before it is returned, and must give *s's values again, or it is
 * SET_MISMATCH. On SET_OK, *out is the new text in a static buffer, valid
 * until the next call. No I/O. */
settings_status_t settings_rewrite(const char *text, size_t len, const settings_t *s,
                                   const char **out, size_t *out_len);

/* How the file names what is at `path`: a bare name for a file directly
 * in `dir`, otherwise the path as it is. "" stays "". */
void settings_card_name(const char *dir, const char *path, char out[COCO3_PATH_MAX]);

/* The values as the file writes them: "128" to "2048"; "6809", "6309";
 * "averaged", "subpixel". */
const char *settings_ram_str(unsigned ram_k);
const char *settings_cpu_str(coco3_cpu_t cpu);
const char *settings_gime_str(coco3_gime_t gime);
const char *settings_view_str(unsigned view);
const char *settings_video_str(unsigned composite);
const char *settings_artefacts_str(unsigned how);
const char *settings_phase_str(unsigned red);

#endif /* PICO_COCO3_SETTINGS_H */
