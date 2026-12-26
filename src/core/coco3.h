/* coco3.h — the machine (design.md §2, §6 M2).
 *
 * The CPU (an MC6809E or an HD6309), the page table it reaches memory
 * through (CoCo §8.1, EL §4.1), the GIME's registers and MMU, 128 KB to
 * 2 MB of RAM with the memory extension past 512 KB (M11), the 32 KB ROM, the two PIAs and the keyboard matrix,
 * and the run loop that times them in oscillator ticks, with the GIME's
 * HS and FS on the PIA0 lines that BASIC counts, and the GIME's own
 * interrupts and timer (M3). Its picture is M4, and the cartridge port
 * with the RS-DOS controller M7 (cart.h), and the sound bus heard M8
 * (pcm.h); the tape is not yet placed (design.md §6).
 *
 * The bus's slow path is bus.c's, and it decodes this machine. A host
 * test or the bench that runs the CPU alone on its own memory supplies
 * bus_read_slow and bus_write_slow itself and uses none of the machine's
 * functions, so bus.c is never linked into it.
 *
 * Load the ROMs, then power on (CoCo §13.3): coco3_init, coco3_load_rom
 * and any cartridge's (coco3_load_cart, coco3_load_slot_rom,
 * coco3_slot_rom_placed), coco3_power_on, in that order.
 *
 * Copy a machine with coco3_copy, never `=`: the page table points into
 * the struct (CoCo §6, EL §2.2).
 */
#ifndef PICO_COCO3_COCO3_H
#define PICO_COCO3_COCO3_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "cart.h"
#include "pcm.h"
#include "config.h"
#include "gime.h"
#include "mc6809.h"
#include "mc6821.h"
#include "video.h"

/* Exactly two pointers, as the siblings' (EL §4.1). A NULL read pointer
 * sends the access to the slow path; a NULL write pointer sends a write
 * there, which is how ROM and I/O are told from RAM. */
typedef struct {
    const uint8_t *read;
    uint8_t       *write;
} page_t;

typedef enum { COCO3_CPU_6809 = 0, COCO3_CPU_6309 = 1 } coco3_cpu_t;

/* Which GIME (design.md §7). A power-on takes the configuration's; a
 * snapshot brings its own, until the next. */
typedef enum { COCO3_GIME_1987 = 0, COCO3_GIME_1986 = 1 } coco3_gime_t;

typedef struct {
    unsigned    ram_k;     /* 128, 512, 1024 or 2048 (coco3_ram_k)        */
    coco3_cpu_t cpu;
    coco3_gime_t gime;
    cart_kind_t cart;      /* what is in the cartridge port (cart.h)      */
    /* With cart CART_MPI, the Multi-Pak's slots and its front switch,
     * 0 to 3 (cart.h). */
    cart_kind_t slot[COCO3_MPI_SLOTS];
    uint8_t     mpi_switch;
    /* COCO3_BANKED_MAX bytes of the caller's, as the RAM is, for a Games
     * Master Cartridge's ROM (cart.h), or NULL for a machine that can have
     * none. A copy of the machine shares it: nothing in a machine writes
     * it but a load. */
    uint8_t    *banks;
} coco3_config_t;

/* The CPU's interrupt sources (mc6809.h). */
#define COCO3_IRQ_PIA0   0x01u
#define COCO3_IRQ_GIME   0x02u
#define COCO3_FIRQ_PIA1  0x01u
#define COCO3_FIRQ_GIME  0x02u

typedef struct coco3_s {
    mc6809_t cpu;
    page_t   page[COCO3_PAGE_COUNT];

    coco3_config_t cfg;
    gime_t    gime;
    mc6821_t  pia0, pia1;

    /* Pressed keys: per column, a bit per row. */
    uint8_t  keys[COCO3_KEY_COLS];

    /* The joysticks (CoCo §11.4), the right then the left: each axis, X
     * then Y, as the comparator weighs it against the DAC, 0 left or up
     * and 65,535 right or down, and the buttons, bit 0 the right stick's.
     * Like the keys, not state. */
    uint16_t joy_axis[COCO3_JOYSTICKS][2];
    uint8_t  joy_buttons;

    /* The monitor is a composite one, not RGB: PIA1's PB3 as an input,
     * which an RGB monitor pulls low, reads high (design.md §7). The
     * port's, like the keys, not state. */
    bool     composite;

    /* Time, in oscillator ticks: the tick count at the CPU cycle count
     * cyc0, and the ticks a cycle takes from there. */
    uint64_t tick0, cyc0;
    uint32_t tpc;
    /* For the trace against XRoar only (tools/trace): the slow clock
     * without the phase the chip gives it (retime), VBORD and HBORD edges,
     * not latched by a write that enables them late, a zero written to the
     * timer that interrupts nothing, HBORD and FS where XRoar has them, the
     * PIAs' interrupts tRS3 late, and XRoar's timer and vertical count
     * (design.md §7). */
    bool     xroar_clock;

    /* The GIME's lines: line n begins, and its HS falls, at line0 + n x
     * COCO3_LINE_TICKS. Lines are counted from the one FS last fell on,
     * or from RESET before that; HS first falls at lines_start, a line
     * after RESET. */
    uint64_t line0;
    uint64_t lines_start;
    uint64_t hs_seen;          /* HS edges are accounted up to here      */
    uint64_t hs_change;        /* HS's next change of level after it, or
                                * 0 to work it out; not state            */

    /* The field, counted at each line's vertical-border point: v_next the
     * next line to step, from FS's last fall; v_sync while FS is low, four
     * lines; v_active from the line the picture begins on to the one it
     * ends on, by the mode as each comes (gime_first_line), so that a line
     * passed over leaves it as it was, through FS too. field_lines is what
     * the field had to come as FS fell, 0 at power-on, whose line 1 ends
     * one (XRoar's).
     *
     * XRoar's count, for xroar_clock alone: field_lines is its lF, latched
     * at the fall; seven lines of sync, v_sync; the top border's (none
     * after VBORD until the mode is written, v_no_border); and
     * v_active_lines of picture, latched at the fall. v_base is the line
     * where the present stage began. */
    uint32_t v_next, v_base, v_active_lines;
    bool     v_sync, v_active, v_no_border;
    uint32_t field_lines;
    uint64_t field_start;      /* the tick FS last fell                  */
    uint32_t fields;
    uint64_t fs_due;           /* with a frame, the first tick the field or
                                * the picture steps at, or 0 to work it
                                * out; not state                         */

    /* A write that moves the line's timing points keeps them, for the line
     * it falls in, as that line began (the vertical-border point) and as
     * it reached that point (the horizontal), as XRoar takes them. */
    uint64_t lat_start;        /* that line's first tick                 */
    uint16_t lat_vb, lat_hb;
    bool     lat_vb_set, lat_hb_set;

    /* The GIME's interrupts are accounted up to gime_seen. VBORD's tick
     * waits in vbord_due until then (0 for none); the timer next expires
     * at tmr_due (UINT64_MAX for never), and again a reload later; the
     * keyboard's line, EI1, takes il1_level at il1_due (0 for none). */
    uint64_t gime_seen;
    uint64_t vbord_due;
    uint64_t tmr_due;
    uint64_t il1_due;
    bool     il1_level;
    bool     blink;            /* flips at every second expiry           */
    bool     blink_half;       /* one expiry of the two has been         */
    /* The timer (design.md §7, M23): its count as it stood at tmr_at, and
     * whether its next clock loads it instead of counting. Stopped is the
     * GIME's tmr_zero. */
    uint64_t tmr_at;
    uint16_t tmr_count;
    bool     tmr_pend;

    /* The picture (video.h), kept only while a frame is given: then the
     * field steps at every line, and each line is caught at its
     * horizontal-border point. The address the next row is fetched from,
     * the character row counter, whether the row moves on at the next VB
     * point and by how much, the horizontal offset and the border, as
     * XRoar's GIME latches them; the line now due to be caught, and
     * where; and a new field's first line, which starts the frame. */
    video_frame_t *frame;
    uint32_t vid_b;
    uint32_t vid_start;        /* the screen's start as the 1987 part took
                                * it, when FS rose                       */
    uint8_t  vid_row;
    bool     vid_lower;        /* the half of a semigraphics block (coco3.c) */
    bool     vid_advance;
    uint16_t vid_stride;
    uint16_t vid_xoff;
    uint8_t  vid_border;
    uint64_t vid_hb_due;
    uint32_t vid_hb_line;
    bool     vid_new_frame;
    /* The writes within a line (video.h): those of the line beginning at
     * vid_log_line not yet caught, vid_log_n of them from the frame's
     * chg[vid_log0], each holding the value it replaced until the line
     * is caught; and the line caught last, whose right border a write
     * can still reach. Not state: a frame given starts them again. */
    uint64_t vid_log_line;
    uint16_t vid_log0, vid_log_n;
    uint64_t vid_last_line;
    uint16_t vid_last_r;
    bool     vid_last_ok;

    uint64_t irq_due[COCO3_PIA_PORTS]; /* PIA0 A, B, PIA1 A, B: a rise due */
    uint64_t pia_edge[COCO3_PIA_PORTS]; /* when each one's C1 flag last set,
                                * for a read as it does (pia_read); not
                                * state                                  */
    uint64_t due_first;        /* the first of them, UINT64_MAX for none,
                                * or 0 to work it out; not state         */

    /* The sound bus's level, to COCO3_SOUND_LEVEL_MAX, for PB1's feedback
     * and the PCM, whether XRoar's sound has fed it back yet, and how often
     * it has moved since power-on (coco3.c). */
    uint32_t sound_level;
    uint32_t sound_out;        /* it with the cartridges' sound beside the
                                * multiplexer (cart_beside, cart_sym12_mono), as
                                * the PCM has it; not state             */
    int32_t  sound_side;       /* the cartridges' stereo (cart_side), as
                                * the PCM's side channel has it; not
                                * state                                 */
    bool     sound_fed;
    uint32_t sound_edges;

    /* The sound bus as PCM, for the port to drain after each field
     * (coco3_audio_drain). Not the machine's state: RESET leaves it. */
    pcm_t    pcm;

    uint32_t ram_mask;         /* RAM's size less one                     */
    bool     rom_present;

    /* The memory extension past 512 KB (design.md §6 M11), as XRoar 1.13's
     * coco3 has it: a part beside the GIME that latches what the CPU
     * writes to the GIME's registers and adds the two bits above the
     * GIME's six to a RAM access, so a block number has eight and reaches
     * 2 MB. It takes bits 6-7 of each bank register's write, INIT0's MMUEN
     * and MC3, INIT1's task, and bits 0-1 of $FF9B, which the GIME
     * ignores, as the 512 KB the picture is read from. Its two bits are
     * zero with the MMU off and in the constant page, as its own latches
     * have them. RESET does not reach it; power-on clears it. `mask` is
     * the bits the RAM has: none to 512 KB, $40 at 1 MB, $C0 at 2 MB.
     * Never read back: XRoar's `readable-dat` is off by default. */
    struct {
        uint8_t mask;
        bool    mmuen, mc3;
        uint8_t task;          /* 0 or 8, the first register of the task   */
        uint8_t bank[16];      /* bits 6-7                                  */
        uint32_t vbase;        /* the picture's 512 KB, at bit 19           */
    } ext;

    /* The trace driver's hook (tools/trace/coco3-trace.c): when set, each
     * run slice is one step, an instruction, an interrupt's entry or a
     * cycle of a wait, and the hook is called after it. NULL in the
     * emulator. */
    void   (*step_hook)(struct coco3_s *m);
    void    *hook_ctx;

    /* RAM is the caller's, ram_k KB of it (coco3_init): on the board it
     * is in PSRAM, outside the struct (design.md §4). Every 8 KB block an
     * eight-bit number names is reached through `block`, its place, so
     * that a block may live elsewhere if a measurement asks for it
     * (design.md §6 M11); a block past the RAM's size is its mirror. */
    uint8_t *ram;
    uint8_t *block[COCO3_BLOCKS];
    uint8_t  rom[COCO3_ROM_SIZE];

    /* The cartridge port (cart.h), and its ROM's pool. */
    cart_port_t port;
    uint8_t  cart[COCO3_CART_POOL];
} coco3_t;

/* 512 KB, an MC6809 and an empty port, as XRoar's coco3 with
 * -no-machine-cart. */
void     coco3_config_default(coco3_config_t *cfg);

/* Every field cleared but the cartridges' pool, which the port may have
 * read their ROMs into already; the configuration taken, the page table
 * built over `ram`, which holds cfg->ram_k KB and is the caller's. Load
 * the ROM next, then power on. */
void     coco3_init(coco3_t *m, const coco3_config_t *cfg, uint8_t *ram);

/* Super Extended Color BASIC, 32 KB. False for any other length. */
bool     coco3_load_rom(coco3_t *m, const uint8_t *data, size_t len);

/* A cartridge's ROM onto CTS (cart.h): into slot 0, the port's without
 * a Multi-Pak, or slot s. An empty slot becomes a ROM pak, which
 * autostarts; the RS-DOS controller's, Disk BASIC's 8 KB, does not.
 * One larger than the 32 KB window goes to cfg.banks, and the slot is a
 * Games Master Cartridge. False if it is empty, too large, or past what
 * the pool has left. */
bool     coco3_load_cart(coco3_t *m, const uint8_t *data, size_t len);
bool     coco3_load_slot_rom(coco3_t *m, unsigned s, const uint8_t *data, size_t len);

/* Slot s's ROM taken as the len bytes the port has already read into
 * the pool at `at` and made whole there (cart_pool_finish): coco3_init
 * leaves the pool, so there is no second copy (CoCo §12.8). */
bool     coco3_slot_rom_placed(coco3_t *m, unsigned s, uint32_t at, size_t len);

/* The same for a Games Master Cartridge's, already whole in cfg.banks
 * (cart_banked_finish). */
bool     coco3_banked_placed(coco3_t *m, unsigned s, size_t len);

/* The Speech/Sound Cartridge's ROMs, the TMS7040's 4 KB and the
 * SP0256-AL2's 2 KB (cart_load_ssc), for a port that has one; before
 * power-on, as every ROM. */
bool     coco3_load_ssc_roms(coco3_t *m, const uint8_t *rom, const uint8_t *al2);
/* The same, the two already in the pool at rom_at and al2_at (carts.c,
 * which reads them there off the card). */
bool     coco3_ssc_roms_placed(coco3_t *m, uint32_t rom_at, uint32_t al2_at);

/* Disk BASIC in the pool at `at` as the CoCo SDC's bank 1
 * (cart_sdc_bank1). */
bool     coco3_sdc_bank1_placed(coco3_t *m, uint32_t at);

/* The Deluxe RS-232 Program Pak's line (cart.h, CoCo §12.11): a
 * character from the line now, false if its ring is full or there is no
 * pak; the next character the guest sent, -1 for none; and its 6551, for
 * the line's rate and format, NULL without a pak. */
bool     coco3_serial_put(coco3_t *m, uint8_t c);
int      coco3_serial_get(coco3_t *m);
const acia_t *coco3_serial(const coco3_t *m);

/* Slot s's ROM taken out; a ROM pak leaves the slot empty. */
void     coco3_cart_remove(coco3_t *m, unsigned s);

/* Whether slot s's ROM ties CART to the Q clock: a ROM pak's does once
 * loaded. For a test's control. */
void     coco3_cart_autostart(coco3_t *m, unsigned s, bool on);

/* Another cartridge port for the next power-on: cfg's cart, slots,
 * switch and banks, every slot emptied and the pool left, for the port to
 * place the ROMs it has read there next (coco3_slot_rom_placed), then
 * power on. */
void     coco3_set_port(coco3_t *m, const coco3_config_t *cfg);

/* The RAM's size in KB that `k` names: 128, 512, 1024 or 2048, the
 * largest of them not over `k`, or 128 below. */
unsigned coco3_ram_k(unsigned k);

/* Another RAM and CPU for the next power-on (design.md §6 M8), the ROMs
 * and cartridge as they were loaded: call coco3_power_on next. The RAM
 * is the caller's still, and must hold ram_k KB. */
void     coco3_reconfigure(coco3_t *m, unsigned ram_k, coco3_cpu_t cpu);

/* RAM cleared (CoCo §13.3), then RESET. */
void     coco3_power_on(coco3_t *m);

/* The RESET line: the CPU, both PIAs, the GIME and the cartridge. */
void     coco3_reset(coco3_t *m);

/* Whole instructions until at least `ticks` have passed; returns the true
 * count, and the caller carries the overshoot (CoCo §6, EL §2.2). */
uint32_t coco3_run(coco3_t *m, uint32_t ticks);

/* To the next fall of FS, where a field begins, and past any boundary
 * already there. Returns the ticks run. */
uint32_t coco3_run_field(coco3_t *m);

/* The time now, in ticks. */
uint64_t coco3_ticks(const coco3_t *m);

/* For a state from before M23 (snapshot.c), which has only when the timer
 * next expires: its count, and the screen's start, worked out. */
void coco3_state_before_m23(coco3_t *m);

/* Where a CPU address below $FF00 is in RAM through the MMU and the
 * extension as they are now, as an offset into `ram`, or -1 where it is
 * ROM or the cartridge. */
int32_t  coco3_ram_index(const coco3_t *m, uint16_t a);

/* Keep the picture in `f` from now, or NULL to stop. The frame holds a
 * field's lines from the end of its vertical sync; it is whole when FS
 * falls (coco3_run_field returns there) and is begun again by the next
 * field's first line, so the caller may give another between fields. */
void     coco3_set_frame(coco3_t *m, video_frame_t *f);

/* The text on the screen as the GIME shows it now, read from its
 * registers and RAM, for a run driven over the UART and for the tests
 * (design.md §6 M9): the rows there are, and row r into `out` as ASCII,
 * NUL-ended, `size` bytes at most, its trailing spaces dropped. The CoCo
 * 1/2's text is its 32 columns of the VDG's codes, inverse as '#'; the
 * GIME's is 32 to 80 columns, a character every byte or every two with
 * attributes, an unprintable one as '.'. False, and `out` empty, in a
 * graphics mode or past the last row. The row is read from the start of
 * the picture, VOFF (with the SAM's F in the CoCo 1/2's modes), a stride
 * a row, the X offset with HVEN; VSC's first row and a register written
 * mid-field are not followed. */
unsigned coco3_text_rows(const coco3_t *m);
bool     coco3_text_row(const coco3_t *m, unsigned r, char *out, unsigned size);

/* Super Extended Color BASIC's 32 KB, the image the board looks for on
 * the card (design.md §6 M5, CoCo D10): its SHA-1. */
extern const uint8_t coco3_rom_sha1[20];

/* A key, by the matrix's own row and column. */
void     coco3_key_set(coco3_t *m, int row, int col, bool down);

/* The whole matrix at once, a column's rows a byte, as the held-key set
 * builds it a field at a time (keymatrix.h), and the keyboard's interrupt
 * line brought up to date. */
void     coco3_keys_set(coco3_t *m, const uint8_t keys[COCO3_KEY_COLS]);

/* A joystick, 0 the right and 1 the left (CoCo §11.4): each axis at an
 * end or its centre, x -1 left, 0 or 1 right, y -1 up, 0 or 1 down, and
 * its button. */
#define COCO3_JOY_RIGHT 0u
#define COCO3_JOY_LEFT  1u
void     coco3_joystick_set(coco3_t *m, unsigned stick, int x, int y, bool fire);

/* An axis by the place JOYSTK reads, 0 to COCO3_JOY_PLACES - 1, each in
 * the middle of its step of the DAC: 31 is COCO3_JOY_CENTRE. Axis 0 is
 * X, 1 Y. */
void     coco3_joystick_put(coco3_t *m, unsigned stick, unsigned axis, unsigned place);
unsigned coco3_joystick_place(const coco3_t *m, unsigned stick, unsigned axis);

/* The machine's copy: never `=`, since the page table points into the
 * struct and the RAM (CoCo §6, EL §2.2). dst keeps its own RAM, which
 * takes src's bytes and must be as large. */
void     coco3_copy(coco3_t *dst, const coco3_t *src);

/* After a save state's fields are written into the machine (snapshot.h):
 * the page table, the CPU's lines and attention, the keys released and
 * the sound's grid restarted at the restored tick. */
void     coco3_restored(coco3_t *m);

/* The sound (CoCo §10): the sample rate as the exact fraction
 * rate_num / rate_den Hz, from the port's PWM (audio_rate), what is
 * waiting kept; and up to `max` signed 16-bit samples drained, oldest
 * first, returning how many. coco3_init starts at the nominal rate
 * (COCO3_AUDIO_RATE_NUM / _DEN); the samples run to the last field's
 * end. */
void     coco3_audio_set_rate(coco3_t *m, uint32_t rate_num, uint32_t rate_den);
size_t   coco3_audio_drain(coco3_t *m, int16_t *dst, size_t max);
/* The same as stereo pairs, left then right (pcm_drain_stereo): an
 * Orchestra-90's DACs each to its own ear, the rest to both. */
size_t   coco3_audio_drain_stereo(coco3_t *m, int16_t *dst, size_t max);

/* The slow path's decode, for bus.c. */
uint8_t  coco3_slow_read(coco3_t *m, uint16_t a);
void     coco3_slow_write(coco3_t *m, uint16_t a, uint8_t v);

#endif /* PICO_COCO3_COCO3_H */
