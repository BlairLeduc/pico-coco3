/* config.h — every fixed capacity in the emulator, in one place
 * (CoCo §6, EL §2.1).
 *
 * Nothing in src/core/ allocates; every buffer is sized from a constant
 * here, so the SRAM budget is a link-time fact.
 *
 * A guest fact becomes a #define only once it is settled (design.md §7).
 * The CPU's address space, the RAM and ROM sizes and the GIME's line and
 * field are here; the picture arrives with the video's milestone
 * (design.md §6).
 *
 * Guest addresses are written $XXXX in comments and 0x in code.
 */
#ifndef PICO_COCO3_CONFIG_H
#define PICO_COCO3_CONFIG_H

/* ---- The CPU's address space and the page table (CoCo §8.1) ---------- */

#define COCO3_ADDR_SPACE     65536u
#define COCO3_PAGE_SIZE        256u  /* page_t {read, write} per page      */
#define COCO3_PAGE_COUNT     (COCO3_ADDR_SPACE / COCO3_PAGE_SIZE)

/* Page $FF holds the I/O and the vectors on the CoCo 1/2, and always
 * takes the slow path there (CoCo §8.1). The GIME's own registers and
 * its constant page are to be placed when they are settled (design.md
 * §7). */
#define COCO3_IO_PAGE         0xFFu

/* ---- Memory (design.md §4, §6 M2) ------------------------------------ */

/* RAM is 128 KB or 512 KB, as XRoar's `-ram` takes it; the GIME's six
 * bank bits reach 512 KB, and 128 KB answers to the low four, so every
 * bank mirrors there (XRoar's RAM_ORG(17, 9, 0)). The ROM is one 32 KB
 * image, Super Extended Color BASIC, which XRoar knows by its CRC-32
 * (design.md §7). */
#define COCO3_RAM_MAX     0x80000u      /* 512 KB                           */
#define COCO3_RAM_SMALL   0x20000u      /* 128 KB                           */
#define COCO3_BANK_SIZE   0x2000u       /* the MMU's 8 KB                   */
#define COCO3_ROM_SIZE    0x8000u

/* ---- Time (design.md §6 M2) ------------------------------------------- */

/* The machine's clock is the 14.31818 MHz oscillator, a tick; a CPU
 * cycle is 16 ticks, or 8 at the double-speed rate (the SAM-compatible
 * R1 bit). The GIME's line is 912 ticks whatever the mode. Its lines and
 * field are XRoar's TCC1014 at 1.13, the 1986 part that XRoar's coco3
 * machine is (design.md §7): HS falls as a line begins and rises 80
 * ticks on; FS falls at the vertical-border point of a field's first
 * line and rises there four lines later; a field is 263 lines, 314 with
 * H50 set. */
#define COCO3_TICK_HZ        14318180u
#define COCO3_LINE_TICKS          912u
#define COCO3_HS_LOW_TICKS         80u
#define COCO3_FIELD_LINES         263u
#define COCO3_FIELD_LINES_50      314u
#define COCO3_FS_LOW_LINES          4u
#define COCO3_FIELD_TICKS         (COCO3_LINE_TICKS * COCO3_FIELD_LINES)
/* FS's fall begins seven lines of sync and blanking before the top
 * border (XRoar's do_vb_irq). */
#define COCO3_SYNC_LINES            7u
/* The GIME's timer counts the 3.58 MHz clock, a quarter of the tick, with
 * INIT1's TINS, and reaches zero two counts after its value on the 1986
 * part (XRoar's timer_offset, which cites a measurement of its own, design.md
 * §7). */
#define COCO3_TIMER_TICKS           4u
#define COCO3_TIMER_OFFSET          2u
/* The GIME's lines begin this long after RESET, out of phase with the
 * CPU (XRoar's tcc1014_reset). */
#define COCO3_RESET_PHASE          10u

/* The PIAs' four ports: PIA0 A, B, PIA1 A, B. */
#define COCO3_PIA_PORTS             4u

/* The sound bus's level in hundredths of a volt over 126 (CoCo §10): 4.70 V
 * the full scale; at 0.3 of it or more PIA1 PB1, set as an input, reads
 * low. */
#define COCO3_SOUND_LEVEL_MAX  (470u * 126u)
#define COCO3_SOUND_PB1_LOW    (141u * 126u)

/* ---- The picture (design.md §3, §6 M4) -------------------------------- */

/* A line fetches at most 160 bytes (80 characters and their attributes,
 * or 640 pixels at four a byte); a frame keeps the lines from the end
 * of the vertical sync, all a 50 Hz field's, which fit the panel's 320
 * rows; and a line is drawn over 640 ticks of the pixel clock (video.h). */
#define COCO3_VIDEO_LINE_BYTES    160u
#define COCO3_FRAME_LINES         (COCO3_FIELD_LINES_50 - COCO3_SYNC_LINES)
#define COCO3_VIDEO_WIDTH         640u

/* ---- The keyboard (design.md §6 M2) ----------------------------------- */

#define COCO3_KEY_COLS              8
#define COCO3_KEY_ROWS              7

/* The joystick ports, right and left (CoCo §11.4). */
#define COCO3_JOYSTICKS             2u
#define COCO3_JOY_CENTRE        32767u

/* The analog keyboard joystick (CoCo §11.4), pico-coco's: a run moves a
 * stick one place of JOYSTK's 64 as it starts, then at a speed rising
 * from V0 to V1 places a second over RAMP_MS, and stays at V1. */
#define COCO3_JOY_PLACES           64u
#define COCO3_JOY_V0                8u
#define COCO3_JOY_V1               48u
#define COCO3_JOY_RAMP_MS         600u

/* ---- The keyboard's replay and layouts (CoCo §11), as pico-coco's ----- */

#define COCO3_KEY_EVENT_QUEUE   64u  /* southbridge FIFO holds 31 (HW §6.2) */
#define COCO3_KEY_HELD_MAX       8u  /* keys down at once                   */
#define COCO3_KEY_TEXT_EVENTS    4u  /* one ASCII byte: a modifier around a key */
#define COCO3_KEY_RING          COCO3_KEY_EVENT_QUEUE  /* core 1 to core 0 (kbd.c) */
/* A key held at least this many fields, and this many between a release
 * and the next press: pico-coco's, settled on Color BASIC (CoCo §11.1),
 * not yet on Super Extended BASIC (design.md §7). */
#define COCO3_KEY_MIN_FIELDS     4u
#define COCO3_KEY_GAP_FIELDS     2u
#define COCO3_KEYMAP_NAME_LEN    16u
#define COCO3_KEYMAP_LAYOUTS     10u
#define COCO3_KEYMAP_BINDINGS    16u
#define COCO3_KEYMAP_FILES        4u
#define COCO3_KEYMAP_FILE_LEN    48u
#define COCO3_KEYMAP_FILE_MAX  1024u

/* ---- The cartridge port (design.md §6 M7) ----------------------------- */

/* The cartridge's ROM window: banks $3E-$3F, 16 KB, with INIT0's MC1
 * clear, or $3C-$3F, 32 KB, with MC1 and MC0 set (gime.h). The pool
 * holds one image of up to 16 KB, in a power of two of room, repeated
 * through the window as the chip ignores the address lines above it; an
 * image of any other size has 16 KB, followed by $FF (CoCo §12.2). 16 KB
 * holds Disk BASIC and a 16 KB game; 32 KB would not leave the 128 KB
 * control build room in SRAM (design.md §6 M7). */
#define COCO3_CART_SIZE      0x8000u
#define COCO3_CART_POOL      0x4000u

/* ---- Disks: the RS-DOS controller (CoCo §12.4), as pico-coco's -------- */

/* Four drives, as the latch selects (rsdos.h). */
#define COCO3_DISK_DRIVES         4u
/* A raw track as the WD1793 sees it after decoding (mfmdisk.h): a
 * 5.25-inch drive at 300 rpm, double density, 250,000 bits a second, so
 * 6,250 bytes a revolution, a byte every 32 us (CoCo §18). */
#define COCO3_DISK_TRACK_LEN   6250u
/* The heads' reach, the most tracks a drive may be given, and the IDs one
 * track's index holds. */
#define COCO3_DISK_TRACKS_MAX    80u
#define COCO3_DISK_SECTORS_MAX   32u
/* A drive's type until set (wd1793.h): two sides of 80 tracks, which the
 * head never stops short of on any image (CoCo §12.4). */
#define COCO3_DISK_DRIVE_SIDES    2u
#define COCO3_DISK_DRIVE_TRACKS  80u
/* One side of a track of a JVC image, every sector of it: 18 of 256
 * bytes, RS-DOS's and OS-9's, is the most taken (jvc.h). */
#define COCO3_DISK_TRACK_DATA_MAX 4608u
/* The card's folder of images, shared with pico-coco (design.md §6 M7). */
#define COCO3_DISK_DIR    "/coco/disks"
#define COCO3_PATH_MAX     128u  /* a path on the card, with its NUL    */

/* ---- The port (design.md §6 M5) --------------------------------------- */

#define COCO3_PANEL_W          320u
#define COCO3_PANEL_H          320u
#define COCO3_LOG_RING        2048u
#define COCO3_LOG_LINE         512u

#endif /* PICO_COCO3_CONFIG_H */
