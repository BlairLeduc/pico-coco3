/* test_settings.c — the defaults, /coco/coco3.ini's parser, and the save
 * that edits it (settings.h, design.md §6 M8; EL §8.7). Needs no ROM.
 * pico-coco's, with its cases moved to the CoCo 3's keys: the parser's
 * and the rewrite's rules are the same file's.
 */

#include <stdio.h>
#include <string.h>

#include "panel.h"
#include "settings.h"
#include "test_util.h"

static settings_status_t parse(settings_t *s, const char *text, unsigned *line) {
    settings_default(s);
    return settings_parse(s, text, strlen(text), line);
}

int main(void) {
    settings_t s, d;
    unsigned line;

    /* ---- the defaults are the machine's and the host's ---------------- */
    settings_default(&d);
    {
        coco3_config_t cfg;
        coco3_config_default(&cfg);
        CHECK(d.ram_k == cfg.ram_k && d.ram_k == 512u && d.cpu == COCO3_CPU_6809,
              "512 KB and the MC6809E, the machine's own");
        CHECK(d.volume == 8u && d.backlight == 0u, "full volume, the panel's backlight");
        CHECK(d.view == PANEL_AVERAGE, "averaged, the owner's choice (design.md §6 M5)");
        CHECK(!d.composite && d.artefacts == COMPOSITE_FULL && !d.artefact_red,
              "an RGB monitor; a composite one's artefacts full, in the blue phase");
        CHECK(d.disk_sounds && !d.layout[0], "the drives heard, the standard keys");
        CHECK(d.stereo, "an Orchestra-90 in stereo, as pico-coco");
        CHECK(!strcmp(d.sdc_dir, "/coco/sdc"), "the CoCo SDC's card: %s", d.sdc_dir);
        CHECK(d.orch90_filter, "an Orchestra-90 through its jacks' network, as pico-coco");
        for (unsigned i = 0; i < COCO3_DISK_DRIVES; i++)
            CHECK(!d.boot_disk[i][0], "drive %u empty", i);
        CHECK(!strcmp(d.cart, "rsdos") && d.mpi_switch == 4u && !d.slot[0][0] && !d.slot[3][0],
              "the RS-DOS controller; a Multi-Pak's switch at slot 4, its slots empty");
    }

    /* ---- an empty file, and one of comments, change nothing ----------- */
    CHECK(parse(&s, "", &line) == SET_OK && line == 0, "empty");
    CHECK(memcmp(&s, &d, sizeof s) == 0, "empty changes nothing");
    CHECK(parse(&s, "# nothing\n\n   # indented\r\n", &line) == SET_OK && line == 0, "comments");
    CHECK(memcmp(&s, &d, sizeof s) == 0, "comments change nothing");

    /* ---- every setting ------------------------------------------------ */
    {
        const char *all =
            "# every key\r\n"
            "RAM       = 128\r\n"
            "Cpu       = 6309\r\n"
            "Gime      = 1986\r\n"
            "volume    = 0\r\n"
            "backlight = 15\r\n"
            "layout    = l analog\r\n"
            "VIEW      = SubPixel\r\n"
            "Video     = Composite\r\n"
            "artifacts = Simple\r\n"
            "artifact_phase = RED\r\n"
            "disk_sounds = Off\r\n"
            "stereo    = OFF\r\n"
            "orch90_filter = off\r\n"
            "boot_disk = games.dsk\r\n"
            "boot_disk1 = OS9/NOS9_6309_L2.dsk\r\n"
            "boot_disk3 = /coco/disks/data.dsk\r\n";
        CHECK(parse(&s, all, &line) == SET_OK && line == 0, "every setting: line %u", line);
        CHECK(s.ram_k == 128u && s.cpu == COCO3_CPU_6309, "ram, cpu");
        CHECK(s.gime == COCO3_GIME_1986 && d.gime == COCO3_GIME_1987, "gime = 1986, and 1987 without");
        CHECK(s.volume == 0u && s.backlight == 15u, "volume, backlight");
        CHECK(strcmp(s.layout, "L ANALOG") == 0, "the layout in capitals with its space: %s",
              s.layout);
        CHECK(s.view == PANEL_SUB_RGB, "view = subpixel");
        CHECK(s.composite && s.artefacts == COMPOSITE_SIMPLE && s.artefact_red,
              "video, artifacts, artifact_phase");
        CHECK(!s.disk_sounds, "disk_sounds = off");
        CHECK(!s.stereo, "stereo = off");
        CHECK(!s.orch90_filter, "orch90_filter = off");
        CHECK(strcmp(s.boot_disk[0], "games.dsk") == 0, "boot_disk: %s", s.boot_disk[0]);
        CHECK(strcmp(s.boot_disk[1], "OS9/NOS9_6309_L2.dsk") == 0, "boot_disk1: %s",
              s.boot_disk[1]);
        CHECK(!s.boot_disk[2][0], "boot_disk2 not given: none");
        CHECK(strcmp(s.boot_disk[3], "/coco/disks/data.dsk") == 0, "boot_disk3: %s",
              s.boot_disk[3]);
    }
    CHECK(parse(&s, "ram = 512\ncpu = 6809\nview = averaged\n", &line) == SET_OK &&
          s.ram_k == 512u && s.cpu == COCO3_CPU_6809 && s.view == PANEL_AVERAGE,
          "the defaults by name");
    CHECK(parse(&s, "ram = 1024\n", &line) == SET_OK && s.ram_k == 1024u, "ram = 1024");
    CHECK(parse(&s, "ram = 2048\n", &line) == SET_OK && s.ram_k == 2048u, "ram = 2048");
    CHECK(strcmp(settings_ram_str(128u), "128") == 0 && strcmp(settings_ram_str(512u), "512") == 0 &&
          strcmp(settings_ram_str(1024u), "1024") == 0 &&
          strcmp(settings_ram_str(2048u), "2048") == 0, "each size written as it is read");
    CHECK(parse(&s, "layout = Standard\n", &line) == SET_OK && !s.layout[0], "layout = standard");
    CHECK(parse(&s, "ram = 128\nram2 = x\n", &line) == SET_UNKNOWN && s.ram_k == 128u,
          "128 KB, with a stranger after it");
    CHECK(parse(&s, "boot_disk =\n", &line) == SET_OK && !s.boot_disk[0][0], "no boot disk");
    CHECK(parse(&s, "boot_disk2 =   \n", &line) == SET_OK && !s.boot_disk[2][0],
          "empty means none");

    /* ---- comments after a value --------------------------------------- */
    CHECK(parse(&s, "ram = 128   # the control\r\n"
                    "volume = 3\t# 0-8\n"
                    "boot_disk =          # none\n", &line) == SET_OK && line == 0,
          "trailing comments: line %u", line);
    CHECK(s.ram_k == 128u && s.volume == 3u && !s.boot_disk[0][0], "trailing comments stripped");
    CHECK(parse(&s, "boot_disk = side#2.dsk # the second\n", &line) == SET_OK &&
          strcmp(s.boot_disk[0], "side#2.dsk") == 0, "a # inside a path is kept: %s",
          s.boot_disk[0]);
    CHECK(parse(&s, "ram # = 128\n", &line) == SET_SYNTAX && line == 1,
          "a comment before the = leaves no value");

    /* ---- a bad line changes nothing, and the rest still apply --------- */
    {
        static const struct { const char *text; settings_status_t st; } bad[] = {
            { "ram 128\n",             SET_SYNTAX },
            { "= 128\n",               SET_SYNTAX },
            { "ram =\n",               SET_SYNTAX },
            { "cpu =\n",               SET_SYNTAX },
            { "memory = 128\n",        SET_UNKNOWN },
            { "ram = 64\n",            SET_BAD_VALUE },   /* pico-coco's, not a CoCo 3's */
            { "ram = 128k\n",          SET_BAD_VALUE },
            { "ram = 4096\n",          SET_BAD_VALUE },   /* past an 8-bit block */
            { "ram = 2M\n",            SET_BAD_VALUE },
            { "cpu = 6809e\n",         SET_BAD_VALUE },
            { "gime = 1988\n",         SET_BAD_VALUE },
            { "cpu = hd6309\n",        SET_BAD_VALUE },
            { "volume = 9\n",          SET_BAD_VALUE },
            { "volume = -1\n",         SET_BAD_VALUE },
            { "volume = 99999999999\n", SET_BAD_VALUE },
            { "view = rgb\n",          SET_BAD_VALUE },
            { "view = sub-pixel\n",    SET_BAD_VALUE },
            { "layout =\n",            SET_SYNTAX },
            { "layout = A NAME LONGER THAN 16\n", SET_TOO_LONG },
            { "disk_sounds = loud\n",  SET_BAD_VALUE },
            { "stereo = left\n",       SET_BAD_VALUE },
            { "orch90_filter = raw\n", SET_BAD_VALUE },
            { "disc_sounds = on\n",    SET_UNKNOWN },     /* the CoCo's word is disk */
            { "basic = extended\n",    SET_UNKNOWN },     /* pico-coco's keys */
            { "vdg = 6847t1\n",        SET_UNKNOWN },
            { "artefacts = full\n",    SET_UNKNOWN },     /* the CoCo's spelling */
            { "artifacts = on\n",      SET_BAD_VALUE },
            { "artifact_phase = random\n", SET_BAD_VALUE },   /* pico-coco's (design.md §6 M18) */
            { "video = cmp\n",         SET_BAD_VALUE },
            { "boot_disk4 = x.dsk\n",  SET_UNKNOWN },     /* four drives, 0 to 3 */
        };
        for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
            settings_status_t st = parse(&s, bad[i].text, &line);
            CHECK(st == bad[i].st && line == 1, "%s-> %s, line %u", bad[i].text,
                  settings_status_str(st), line);
            CHECK(memcmp(&s, &d, sizeof s) == 0, "%schanged something", bad[i].text);
        }
    }
    {
        const char *mixed = "volume = 3\nvolume = 5\nram = 8\ncpu = 6309\n";
        CHECK(parse(&s, mixed, &line) == SET_DUPLICATE && line == 2, "first problem: line %u", line);
        CHECK(s.volume == 3u && s.ram_k == 512u && s.cpu == COCO3_CPU_6309,
              "good lines apply around the bad ones");
    }
    {
        /* A value refused does not count as given, so a later line may
         * still set it. */
        CHECK(parse(&s, "ram = 2\nram = 128\n", &line) == SET_BAD_VALUE && line == 1, "retry");
        CHECK(s.ram_k == 128u, "the good line applies");
    }
    {
        char text[COCO3_PATH_MAX + 16];
        memcpy(text, "boot_disk = ", 12);
        memset(text + 12, 'a', COCO3_PATH_MAX);
        text[12 + COCO3_PATH_MAX] = 0;
        CHECK(parse(&s, text, &line) == SET_TOO_LONG && !s.boot_disk[0][0],
              "path longer than COCO3_PATH_MAX");

        char huge[400];
        memset(huge, 'x', sizeof huge - 1);
        huge[sizeof huge - 1] = 0;
        CHECK(parse(&s, huge, &line) == SET_TOO_LONG && line == 1, "line too long");
    }
    {
        const char nul[] = "ram = 128\0\nvolume = 2\n";
        settings_default(&s);
        CHECK(settings_parse(&s, nul, sizeof nul - 1, &line) == SET_SYNTAX && line == 1, "NUL");
        CHECK(s.ram_k == 512u && s.volume == 2u, "the NUL line is refused, the next applies");
    }

    /* ---- the menu's save edits the file (EL §8.7) --------------------- */
    const char *out;
    size_t out_len;
#define REWRITE(text, set) settings_rewrite(text, strlen(text), set, &out, &out_len)
#define IS(want) (out_len == strlen(want) && memcmp(out, want, out_len) == 0)

    /* Nothing to say: an empty file, or none, stays empty. */
    CHECK(REWRITE("", &d) == SET_OK && out_len == 0, "defaults into an empty file: %zu", out_len);

    /* The user's file, CRLF, with comments, a bad line and a stranger. */
    {
        const char *file =
            "# my PicoCalc\r\n"
            "  ram = 128         # the control\r\n"
            "volume = 11\r\n"
            "boot_disk =      # none\r\n"
            "frobnicate = yes\r\n"
            "\r\n"
            "cpu = 6309\r\n";
        settings_default(&s);
        CHECK(settings_parse(&s, file, strlen(file), &line) == SET_BAD_VALUE && line == 3, "setup");
        /* What the menu changed: the RAM, the volume and the disk. */
        s.ram_k = 512u;
        s.volume = 5u;
        strcpy(s.boot_disk[0], "M7TEST.DSK");
        CHECK(REWRITE(file, &s) == SET_OK, "rewrites");
        const char *want =
            "# my PicoCalc\r\n"
            "  ram = 512         # the control\r\n"
            "volume = 5\r\n"
            "boot_disk = M7TEST.DSK # none\r\n"
            "frobnicate = yes\r\n"
            "\r\n"
            "cpu = 6309\r\n";
        CHECK(IS(want), "the user's file, edited:\n%.*s\nwanted:\n%s", (int)out_len, out, want);

        /* Saving again changes nothing more. */
        static char again[COCO3_SETTINGS_FILE_MAX];
        memcpy(again, out, out_len);
        size_t again_len = out_len;
        CHECK(settings_rewrite(again, again_len, &s, &out, &out_len) == SET_OK &&
              out_len == again_len && memcmp(out, again, out_len) == 0, "a second save is the same");
    }

    /* M7's file, which named only the boot disk: the menu's changes are
     * appended after it, the default left unsaid. */
    {
        const char *m7 = "boot_disk = M7TEST.DSK\n";
        settings_default(&s);
        CHECK(settings_parse(&s, m7, strlen(m7), &line) == SET_OK, "M7's file");
        CHECK(REWRITE(m7, &s) == SET_OK && IS(m7), "unchanged, it stays as it was");
        s.cpu = COCO3_CPU_6309;
        s.view = PANEL_SUB_RGB;
        CHECK(REWRITE(m7, &s) == SET_OK &&
                  IS("boot_disk = M7TEST.DSK\ncpu = 6309\nview = subpixel\n"),
              "the CPU and the view appended:\n%.*s", (int)out_len, out);
        settings_default(&s);
        CHECK(settings_parse(&s, m7, strlen(m7), &line) == SET_OK, "M7's file again");
        s.gime = COCO3_GIME_1986;
        CHECK(REWRITE(m7, &s) == SET_OK && IS("boot_disk = M7TEST.DSK\ngime = 1986\n"),
              "the GIME appended:\n%.*s", (int)out_len, out);
        s.gime = COCO3_GIME_1987;
        CHECK(REWRITE("gime = 1986\n", &s) == SET_OK && !strncmp((const char *)out, "gime = 1987\n", 12),
              "the GIME changed back:\n%.*s", (int)out_len, out);
    }

    /* The backlight: a backlight of 0 is "leave it", which a save keeps
     * as the file has it. */
    {
        const char *file = "backlight = 9 # mine\ndisk_sounds = off\n";
        CHECK(settings_parse(&s, file, strlen(file), &line) == SET_OK && s.backlight == 9u &&
                  !s.disk_sounds, "backlight and disk_sounds read");
        CHECK(parse(&s, "backlight = 16\n", &line) == SET_BAD_VALUE &&
                  parse(&s, "backlight = 0\n", &line) == SET_BAD_VALUE, "backlight is 1-15");
        settings_default(&s);
        s.disk_sounds = false;
        s.backlight = 0u;
        CHECK(REWRITE(file, &s) == SET_OK && IS(file), "backlight 0 keeps the file's:\n%.*s",
              (int)out_len, out);
        s.backlight = 12u;
        CHECK(REWRITE(file, &s) == SET_OK && IS("backlight = 12 # mine\ndisk_sounds = off\n"),
              "a new backlight in place:\n%.*s", (int)out_len, out);
        settings_default(&s);
        s.backlight = 4u;
        CHECK(REWRITE("", &s) == SET_OK && IS("backlight = 4\n"),
              "a backlight the file lacked is added:\n%.*s", (int)out_len, out);
        settings_default(&s);
        CHECK(REWRITE("backlight = 16 # too bright\n", &s) == SET_OK &&
                  IS("# backlight = 16 # too bright\n"),
              "a refused backlight, none set, is made a comment:\n%.*s", (int)out_len, out);
        settings_default(&s);
        CHECK(settings_parse(&s, out, out_len, &line) == SET_OK && line == 0,
              "and reads back without a problem: line %u", line);
        settings_default(&s);
        s.backlight = 5u;
        CHECK(REWRITE("backlight = 16\n", &s) == SET_OK && IS("backlight = 5\n"),
              "a refused backlight, one set, is replaced:\n%.*s", (int)out_len, out);
    }

    /* A refused value is replaced where it stands, even by the default;
     * when another line gives the key a good value, the refused line
     * becomes a comment instead. */
    {
        settings_default(&s);
        CHECK(REWRITE("ram = 8\nvolume = 9\n", &s) == SET_OK &&
              IS("ram = 512\nvolume = 8\n"), "refused, replaced: %.*s", (int)out_len, out);
        settings_default(&s);
        CHECK(settings_parse(&s, out, out_len, &line) == SET_OK && line == 0,
              "and read back without a problem");
        settings_default(&s);
        s.volume = 3u;
        CHECK(REWRITE("ram = 512\nvolume = 9\nvolume = 2\n", &s) == SET_OK &&
              IS("ram = 512\n# volume = 9\nvolume = 3\n"),
              "refused, but another line is the key's: %.*s", (int)out_len, out);
    }

    /* A value that already says the same stays as the user wrote it,
     * however it is spelt. */
    {
        const char *file = "CPU = 6309\nview = SUBPIXEL\nboot_disk = /coco/disks/Games.DSK\n";
        CHECK(parse(&s, file, &line) == SET_OK, "setup");
        strcpy(s.boot_disk[0], "games.dsk");
        CHECK(REWRITE(file, &s) == SET_OK && IS(file), "unchanged: %.*s", (int)out_len, out);
    }

    /* Appended lines: only what differs from the default, with the
     * file's line ending, after a last line that had none. */
    {
        settings_default(&s);
        s.ram_k = 128u;
        s.cpu = COCO3_CPU_6309;
        s.disk_sounds = false;
        CHECK(REWRITE("# mine\r\nvolume = 8", &s) == SET_OK &&
              IS("# mine\r\nvolume = 8\r\nram = 128\r\ncpu = 6309\r\ndisk_sounds = off\r\n"),
              "appended: %.*s", (int)out_len, out);
        s.ram_k = 512u;
        s.cpu = COCO3_CPU_6809;
        CHECK(REWRITE("ram = 128\ncpu = 6309\n", &s) == SET_OK &&
              strncmp(out, "ram = 512\ncpu = 6809\n", 21) == 0,
              "back to the default is written where the file has it");
    }

    /* Three columns: a value put in and one changed leave the comments
     * where they were. */
    {
        const char *file =
            "ram       = 128        # 128 or 512\n"
            "boot_disk =            # a file in /coco/disks/\n"
            "volume\t= 8\t# 0-8\n";
        CHECK(parse(&s, file, &line) == SET_OK, "setup");
        s.ram_k = 512u;
        strcpy(s.boot_disk[0], "M7TEST.DSK");
        s.volume = 3u;
        const char *want =
            "ram       = 512        # 128 or 512\n"
            "boot_disk = M7TEST.DSK # a file in /coco/disks/\n"
            "volume\t= 3\t# 0-8\n";
        CHECK(REWRITE(file, &s) == SET_OK && IS(want), "columns kept:\n%.*s\nwanted:\n%s",
              (int)out_len, out, want);
        strcpy(s.boot_disk[0], "A-MUCH-LONGER-NAME.dsk");
        CHECK(REWRITE(file, &s) == SET_OK &&
              strstr(out, "boot_disk = A-MUCH-LONGER-NAME.dsk # a file"),
              "a value too long for the column pushes its comment one space on:\n%.*s",
              (int)out_len, out);
    }

    /* Refusals leave nothing to write. */
    settings_default(&s);
    s.volume = 2u;
    CHECK(REWRITE("volume = 3\nram = 128\nvolume = 4\n", &s) == SET_DUPLICATE,
          "a key given twice refuses the save");
    CHECK(REWRITE("volume = 11\nvolume = 4\n", &s) == SET_OK &&
          IS("# volume = 11\nvolume = 2\n"),
          "a refused line beside the key's own becomes a comment: %.*s", (int)out_len, out);
    {
        static char big[COCO3_SETTINGS_FILE_MAX + 1];
        memset(big, '#', COCO3_SETTINGS_FILE_MAX - 4u);
        big[COCO3_SETTINGS_FILE_MAX - 4u] = '\n';
        big[COCO3_SETTINGS_FILE_MAX - 3u] = 0;
        CHECK(REWRITE(big, &s) == SET_TOO_LONG, "a result too long for the file refuses");
    }
    strcpy(s.boot_disk[0], "/coco/disks/a #1.dsk");
    CHECK(REWRITE("", &s) == SET_MISMATCH, "a name the file cannot hold does not read back");

    /* What the port saves a path as. */
    {
        char n[COCO3_PATH_MAX];
        settings_card_name(SETTINGS_DISK_DIR, "/coco/disks/x.dsk", n);
        CHECK(strcmp(n, "x.dsk") == 0, "bare: %s", n);
        settings_card_name(SETTINGS_DISK_DIR, "/coco/disks/sub/x.dsk", n);
        CHECK(strcmp(n, "/coco/disks/sub/x.dsk") == 0, "a subfolder keeps its path: %s", n);
        settings_card_name(SETTINGS_DISK_DIR, "/coco/snaps/x.dsk", n);
        CHECK(strcmp(n, "/coco/snaps/x.dsk") == 0, "another folder keeps its path: %s", n);
        settings_card_name(SETTINGS_DISK_DIR, "", n);
        CHECK(n[0] == 0, "none is none");
    }

    /* ---- the layout, saved --------------------------------------------- */
    {
        settings_t k;
        settings_default(&k);
        strcpy(k.layout, "L ANALOG");
        CHECK(REWRITE("ram = 512\n", &k) == SET_OK && strstr(out, "layout = L ANALOG\n") &&
                  strncmp(out, "ram = 512\n", 10) == 0,
              "a layout the file lacked is added after its lines:\n%.*s", (int)out_len, out);
        const char *file = "layout = l analog   # the arrows as the left stick\n";
        k.layout[0] = 0;
        CHECK(REWRITE(file, &k) == SET_OK &&
                  IS("layout = standard   # the arrows as the left stick\n"),
              "the standard keys, in place:\n%.*s", (int)out_len, out);
        strcpy(k.layout, "L ANALOG");
        CHECK(REWRITE(file, &k) == SET_OK && IS(file),
              "a layout that says the same is left as typed:\n%.*s", (int)out_len, out);
    }

    /* ---- each drive's disk, saved --------------------------------------- */
    {
        settings_t k;
        settings_default(&k);
        strcpy(k.boot_disk[0], "OS9/NOS9_6809_L2.dsk");
        strcpy(k.boot_disk[1], "OS9/DATA.DSK");
        CHECK(REWRITE("ram = 512\n", &k) == SET_OK &&
                  strstr(out, "boot_disk = OS9/NOS9_6809_L2.dsk\n") &&
                  strstr(out, "boot_disk1 = OS9/DATA.DSK\n") &&
                  !strstr(out, "boot_disk2") && !strstr(out, "boot_disk3"),
              "drives 0 and 1 added, 2 and 3 empty and not written:\n%.*s", (int)out_len, out);
        k.boot_disk[1][0] = 0;
        CHECK(REWRITE("boot_disk = a.dsk\nboot_disk1 = b.dsk # side 2\n", &k) == SET_OK &&
                  IS("boot_disk = OS9/NOS9_6809_L2.dsk\nboot_disk1 =       # side 2\n"),
              "drive 1 emptied in place:\n%.*s", (int)out_len, out);
    }

    /* ---- the cartridge and the Multi-Pak (design.md §6 M13), pico-coco's
     * keys: given, taken out, saved and read back --------------------- */
    {
        CHECK(parse(&s, "cart =\n", &line) == SET_OK && !s.cart[0], "no cartridge");
        CHECK(parse(&s, "cart = sdc\nsdc_dir = coco/sdc/Dead Air/\n", &line) == SET_OK &&
              !strcmp(s.sdc_dir, "/coco/sdc/Dead Air"), "sdc_dir: %s", s.sdc_dir);
        CHECK(parse(&s, "sdc_dir = /\n", &line) == SET_OK && !s.sdc_dir[0], "the card's root: %s", s.sdc_dir);
        CHECK(parse(&s, "sdc_dir = /234567890123456789012345678901234567890123456789012345678901234\n", &line) ==
              SET_TOO_LONG, "64 characters taken");
        CHECK(parse(&s, "sdc_dir = /23456789012345678901234567890123456789012345678901234567890123\n", &line) ==
              SET_OK && strlen(s.sdc_dir) == 63u, "63 not: %s", s.sdc_dir);
        CHECK(parse(&s, "sdc_dir =\n", &line) == SET_SYNTAX, "no folder at all");
        CHECK(parse(&s, "cart = Dungeons of Daggorath.ccc # a game\n", &line) == SET_OK &&
                  !strcmp(s.cart, "Dungeons of Daggorath.ccc"), "cart: %s", s.cart);
        CHECK(parse(&s, "cart = mpi\nslot1 = game.ccc\nslot3 = rsdos\nslot4 = smartwatch\n"
                        "mpi_switch = 3\n", &line) == SET_OK,
              "the Multi-Pak's keys: line %u", line);
        CHECK(!strcmp(s.cart, "mpi") && !strcmp(s.slot[0], "game.ccc") && !s.slot[1][0] &&
                  !strcmp(s.slot[2], "rsdos") && !strcmp(s.slot[3], "smartwatch") &&
                  s.mpi_switch == 3u, "the slots: %s %s %s %s, switch %u", s.slot[0], s.slot[1],
              s.slot[2], s.slot[3], s.mpi_switch);
        CHECK(parse(&s, "mpi_switch = 5\n", &line) == SET_BAD_VALUE && s.mpi_switch == 4u,
              "switch 5 refused");
        CHECK(parse(&s, "mpi_switch = 0\n", &line) == SET_BAD_VALUE, "switch 0 refused");
        CHECK(parse(&s, "slot5 = x.ccc\n", &line) == SET_UNKNOWN, "four slots");

        settings_t k = d;
        snprintf(k.cart, sizeof k.cart, "mpi");
        snprintf(k.slot[2], sizeof k.slot[2], "rsdos");
        snprintf(k.slot[3], sizeof k.slot[3], "smartwatch");
        k.mpi_switch = 3u;
        CHECK(REWRITE("ram = 512\n", &k) == SET_OK &&
                  IS("ram = 512\ncart = mpi\nslot3 = rsdos\nslot4 = smartwatch\nmpi_switch = 3\n"),
              "the Multi-Pak saved:\n%.*s", (int)out_len, out);
        settings_t back;
        settings_default(&back);
        CHECK(settings_parse(&back, out, out_len, &line) == SET_OK &&
                  !strcmp(back.slot[3], "smartwatch") && back.mpi_switch == 3u, "and read back");

        /* The CoCo SDC and its folder, and the root as its card. */
        k = d;
        snprintf(k.cart, sizeof k.cart, "sdc");
        snprintf(k.sdc_dir, sizeof k.sdc_dir, "/coco/sdc/DEADAIR");
        CHECK(REWRITE("ram = 512\n", &k) == SET_OK &&
                  IS("ram = 512\ncart = sdc\nsdc_dir = /coco/sdc/DEADAIR\n"),
              "the CoCo SDC saved:\n%.*s", (int)out_len, out);
        k.sdc_dir[0] = 0;
        CHECK(REWRITE("cart = sdc\nsdc_dir = /coco/sdc\n", &k) == SET_OK &&
                  IS("cart = sdc\nsdc_dir = /\n"), "the card's root saved:\n%.*s", (int)out_len, out);

        /* No cartridge differs from the default, and is written. */
        k = d;
        k.cart[0] = 0;
        CHECK(REWRITE("ram = 512\n", &k) == SET_OK && strstr(out, "cart =") &&
                  settings_parse(&back, out, out_len, &line) == SET_OK && !back.cart[0],
              "no cartridge saved:\n%.*s", (int)out_len, out);
        k = d;
        snprintf(k.cart, sizeof k.cart, "doodle.ccc");
        CHECK(REWRITE("cart = /COCO/carts/Doodle.CCC   # the drawing one\n", &k) == SET_OK &&
                  IS("cart = /COCO/carts/Doodle.CCC   # the drawing one\n"),
              "a cartridge that says the same is left as typed:\n%.*s", (int)out_len, out);
    }

    /* ---- the strings the menu shows -------------------------------------- */
    CHECK(!strcmp(settings_ram_str(128u), "128") && !strcmp(settings_ram_str(512u), "512") &&
              !strcmp(settings_cpu_str(COCO3_CPU_6309), "6309") &&
              !strcmp(settings_view_str(PANEL_SUB_RGB), "subpixel"),
          "the values as the file writes them");

    TEST_DONE();
}
