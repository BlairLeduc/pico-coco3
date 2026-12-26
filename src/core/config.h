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

/* RAM is 128 KB, 512 KB, 1 MB or 2 MB, as XRoar's `-ram` takes it. The
 * GIME's six bank bits reach 512 KB, and 128 KB answers to the low four,
 * so every bank mirrors there (XRoar's RAM_ORG(17, 9, 0)); past 512 KB
 * the memory extension adds two bits, so 256 blocks of 8 KB reach 2 MB,
 * and 1 MB answers to the lower of them (design.md §6 M11). The ROM is
 * one 32 KB image, Super Extended Color BASIC, which XRoar knows by its
 * CRC-32 (design.md §7). */
#define COCO3_RAM_MAX     0x200000u     /* 2 MB                             */
#define COCO3_RAM_GIME    0x80000u      /* 512 KB, the GIME's own reach     */
#define COCO3_RAM_SMALL   0x20000u      /* 128 KB                           */
#define COCO3_BANK_SIZE   0x2000u       /* the MMU's 8 KB                   */
#define COCO3_SLOT_PAGES  (COCO3_BANK_SIZE / COCO3_PAGE_SIZE)
#define COCO3_BLOCKS      (COCO3_RAM_MAX / COCO3_BANK_SIZE)
#define COCO3_ROM_SIZE    0x8000u

/* ---- Time (design.md §6 M2) ------------------------------------------- */

/* The machine's clock is the 14.31818 MHz oscillator, a tick; a CPU
 * cycle is 16 ticks, or 8 at the double-speed rate (the SAM-compatible
 * R1 bit). The GIME's line is 912 ticks whatever the mode. Its lines and
 * field are XRoar's TCC1014 at 1.13, either part (gime.h, design.md
 * §7): HS falls as a line begins and rises 80 ticks on, or 72; FS falls at the vertical-border point of a field's first
 * line and rises there four lines later; a field is 263 lines, 314 with
 * H50 set, unless H50 is cleared late in one (gime_last_line). */
#define COCO3_TICK_HZ        14318180u
#define COCO3_LINE_TICKS          912u
#define COCO3_FIELD_LINES         263u
#define COCO3_FIELD_LINES_50      314u
#define COCO3_FS_LOW_LINES          4u
/* No field is longer: H50 cleared on its line 313 (gime_last_line). */
#define COCO3_FIELD_LINES_MOST    319u
#define COCO3_FIELD_TICKS         (COCO3_LINE_TICKS * COCO3_FIELD_LINES)
/* FS's fall begins seven lines of sync and blanking before the top
 * border (XRoar's do_vb_irq). */
#define COCO3_SYNC_LINES            7u
/* The GIME's timer counts the 3.58 MHz clock, a quarter of the tick, with
 * INIT1's TINS. */
#define COCO3_TIMER_TICKS           4u
/* Where GIMESCOR's real CoCo 3s differ from XRoar's model (design.md §7).
 * HBORD's interrupt, and the HS that takes a zero written to the timer,
 * come this long before their points as a register access sees them. */
#define COCO3_GIME_EARLY_TICKS      8u
/* The 1986 part's FS, and VBORD with it, before XRoar's point. Any of 3 to
 * 10 ticks fits what was measured. */
#define COCO3_FS_EARLY_1986         4u
/* And both parts', sooner after HS where graphics have dots 4 times as wide
 * as 640 to the line's, and wider: half a CPU cycle and one and a half on
 * the chip, whose HS moves, and which a program counts as these (design.md
 * §7, M23). */
#define COCO3_FS_EARLY_WIDE         8u
#define COCO3_FS_EARLY_WIDER       16u
/* A PIA's flag is not cleared by a read this soon after it sets. */
#define COCO3_PIA_RACE_TICKS        8u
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

/* ---- Sound (design.md §6 M8; CoCo §10; HW §5), as pico-coco's -------- */

#define COCO3_PWM_TOP          2047u  /* 11 bits, 73.2 kHz carrier         */
#define COCO3_PWM_OVERSAMPLE      2u  /* each frame written twice          */

/* The nominal sample rate as a fraction, 150,000,000 / 4,096 Hz, which
 * makes a sample 91,636,352/234,375 ticks (CoCo §10). The PWM's divider
 * follows the host's clock, so at 300 MHz the rate is the same; the port
 * hands the exact one to coco3_audio_set_rate, and a host build runs at
 * this. */
#define COCO3_AUDIO_RATE_NUM  150000000u
#define COCO3_AUDIO_RATE_DEN  ((COCO3_PWM_TOP + 1u) * COCO3_PWM_OVERSAMPLE)

/* Samples the core holds between drains: a 60 Hz field is 611.0, a 50 Hz
 * one 729.6. The port drains after every field. */
#define COCO3_AUDIO_BUF_LEN    1024u

#define COCO3_PCM_QUEUE_LEN    1024u  /* SPSC, ~28 ms (EL §6.2)            */
#define COCO3_PCM_QUEUE_START   768u  /* start streaming at this depth     */

/* Power-of-two AND aligned, with the hardware read wrap (HW §5.3). At
 * oversample 2 a frame is two slots; a half is 3.5 ms of sound. */
#define COCO3_DMA_FRAMES_PER_HALF 128u
#define COCO3_DMA_SLOTS_PER_HALF  (COCO3_DMA_FRAMES_PER_HALF * COCO3_PWM_OVERSAMPLE)
#define COCO3_DMA_RING_SLOTS      (COCO3_DMA_SLOTS_PER_HALF * 2u)

/* The drives' sounds (drivesnd.h), synthesised, pico-coco's levels and
 * times (CoCo §10), at the nominal sample rate and in the PCM's units,
 * where the guest's bus at its fullest is 32,767. pico-coco plays
 * recorded sounds off the card in their place; that reading is not here,
 * though drivesnd.c can still play them. */
#define COCO3_DRIVESND_NOISE       330
#define COCO3_DRIVESND_SPIN_SHIFT   12u  /* 4,096 samples, 0.11 s          */
#define COCO3_DRIVESND_FLUTTER_SHIFT 10u /* a new level each 1,024 samples */
#define COCO3_DRIVESND_STEP       7500
#define COCO3_DRIVESND_BOUNCE_MS    11u
#define COCO3_DRIVESND_RING_MS      60u
#define COCO3_DRIVESND_BURST      2500
#define COCO3_DRIVESND_BURST_DECAY 31886 /* exp(-1 / 1 ms), Q15 a sample   */
#define COCO3_DRIVESND_TAIL      32768   /* 1.0 of NOISE                   */
#define COCO3_DRIVESND_TAIL_DECAY 32723  /* exp(-1 / 20 ms), Q15 a sample  */

/* ---- The picture (design.md §3, §6 M4) -------------------------------- */

/* A line fetches at most 160 bytes (80 characters and their attributes,
 * or 640 pixels at four a byte); a frame keeps the lines from the end
 * of the vertical sync, all a 50 Hz field's, which fit the panel's 320
 * rows; and a line is drawn over 640 ticks of the pixel clock (video.h). */
#define COCO3_VIDEO_LINE_BYTES    160u
#define COCO3_FRAME_LINES         (COCO3_FIELD_LINES_50 - COCO3_SYNC_LINES)
#define COCO3_FRAME_LINES_60      (COCO3_FIELD_LINES - COCO3_SYNC_LINES)
#define COCO3_VIDEO_WIDTH         640u
/* The writes a frame keeps that change the picture within a line
 * (video.h), those made before the line shows being none of them, in a
 * 50 Hz field; a 60 Hz one has the lines it does not reach for them too,
 * over 2,000 more. GIMETORT makes under 400 a field, GIMETST1 1,152. Past
 * the pool's end a write takes effect from its line's start. */
#define COCO3_VIDEO_CHANGES       512u
/* Where a write shows in the picture: this many ticks before the point
 * its cycle begins at, by XRoar's place for the active area, since the
 * picture leaves the chip that much later (design.md §7, measured on
 * GIMETORT's photograph): the border; the mode, which the next byte is
 * drawn by; and the palette's new colour. A slow cycle's shows 4 ticks
 * later than a fast one's, as E rises 4 later (M24). While a palette
 * register is read or written it shows in place of the picture, for the
 * ticks video.c's `marks` has. */
#define COCO3_VIDEO_LAG_BORDER      8
#define COCO3_VIDEO_LAG_MODE       21
#define COCO3_VIDEO_LAG_PALETTE    19
#define COCO3_VIDEO_SLOW_TICKS      4
/* The earliest a line's 640 ticks begin (gime_aa_ticks). */
#define COCO3_VIDEO_FIRST_TICK    175u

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
 * clear, or $3C-$3F, 32 KB, with MC1 and MC0 set (gime.h). Each image
 * is in a power of two of room, at least a page, repeated through the
 * window as the chip ignores the address lines above it; an image of any
 * other size has the whole 32 KB, followed by $FF (CoCo §12.2).
 *
 * The Multi-Pak's four slots share one pool, as pico-coco's (CoCo
 * §12.8): 32 KB holds Disk BASIC, a 16 KB game and 8 KB more, or one
 * image of the whole window. With the 128 KB SRAM build gone (design.md
 * §6 M11), the UART0 build had about 90 KB of SRAM left before M13
 * doubled the pool (design.md §6 M13). */
#define COCO3_CART_SIZE      0x8000u
#define COCO3_CART_POOL      0x8000u
/* The Games Master Cartridge's ROM (cart.h, design.md §6 M22): banks of
 * 16 KB, up to 16 of them, as XRoar's; RoboCop, the largest known, has 8.
 * Not in the pool, for which SRAM has no room, but in the caller's memory
 * (coco3_config_t), the PSRAM on the board. */
#define COCO3_BANK_ROM       0x4000u
#define COCO3_BANKED_MAX     0x40000u
/* The Deluxe RS-232 Program Pak's two rings, to the line and from it
 * (acia6551.h): a power of two, and more than a field's characters at
 * the 6551's 19,200 baud, 32, which the port moves a field at a time
 * (CoCo §12.11). */
#define COCO3_SERIAL_RING    256u
#define COCO3_MPI_SLOTS          4u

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
#define COCO3_MEDIA_NAME_MAX 16u /* a new disk's name, typed in (§6 M15) */
/* The Disks page's list of one folder (dirlist.h): its entries, folders
 * and images, their names in one pool, pico-coco's sizes. The CoCo SDC
 * image's largest folder holds 306 of 8.3 names, 4 KB of them (CoCo
 * §12.4). A folder that fills either shows the entries that fit. */
#define COCO3_DISK_LIST_MAX     320u
#define COCO3_DIR_POOL         8192u

/* ---- The CoCo SDC (sdc.h, design.md §6 M16) --------------------------- */

/* A stream's block, the card's own; and the answers the port may have
 * ready: 16 KB read ahead, 0.2 s of a stream at 80 KB/s, against core 1's
 * longest turn, a whole frame drawn, of about 20 ms. */
#define COCO3_SDC_BLOCK      512u
#define COCO3_SDC_SLOTS       32u
#define COCO3_SDC_FIFO       (COCO3_SDC_SLOTS * COCO3_SDC_BLOCK)
/* The folder that is its card, unless the settings name another, and the
 * longest name of one. */
#define COCO3_SDC_DIR     "/coco/sdc"
#define COCO3_SDC_DIR_MAX     64u

/* ---- Settings (design.md §6 M8), as pico-coco's ------------------------ */

/* /coco/coco3.ini: the largest file read or written, and its longest
 * line, a key and a path (settings.h). */
#define COCO3_SETTINGS_FILE_MAX 2048u
#define COCO3_SETTINGS_LINE_MAX (COCO3_PATH_MAX + 32u)

/* ---- The port (design.md §6 M5) --------------------------------------- */

#define COCO3_PANEL_W          320u
#define COCO3_PANEL_H          320u
#define COCO3_LOG_RING        2048u
#define COCO3_LOG_LINE         512u

#endif /* PICO_COCO3_CONFIG_H */
