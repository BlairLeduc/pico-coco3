/* snapshot.h — our own save states, .sav (design.md §6 M12; CoCo §12.5;
 * EL §8.5).
 *
 * pico-coco's container and rules, made for the CoCo 3: fields written
 * explicitly, little-endian, never a struct dumped from memory, since
 * coco3_t holds pointers and padding and a state has to outlive the build
 * that wrote it; every field checked against what a running machine
 * keeps; a two-pass load; and a state for another machine loaded into a
 * machine powered on as it.
 *
 *   header  20 bytes: "COCO3SNP" (8), version (2), header length (2),
 *           payload length (4), CRC-32 of the payload (4)
 *   payload the state (SNAP_STATE_LEN), the Speech/Sound Cartridge
 *           (SNAP_SSC_LEN), the RS-232 pak (SNAP_RS232_LEN), the
 *           Symphony 12 (SNAP_SYM12_LEN), the media
 *           (SNAP_MEDIA_LEN), the block map (SNAP_MAP_LEN), then the
 *           blocks it names, each 8 KB, in order
 *
 * The RAM is up to 2 MB, and the card writes at about a quarter of a
 * megabyte a second (hardware-notes.md §9), so an 8 KB block that is all
 * zero is left out: the map has a bit for each of the RAM's blocks, set
 * where the block is in the file. A power-on clears the RAM, so much of
 * a large one is zero for a long time. The payload's length is the fixed
 * part's and 8 KB a block the map names.
 *
 * The state section is written by one walk over coco3_t that also reads
 * it back (snapshot.c), so the two cannot part; what the walk does not
 * fill of the section is reserved, written zero and refused otherwise,
 * so that a later version can add fields whose zero is their reset
 * value. It holds the CPU (an MC6809E's or an HD6309's, with a TFM in
 * progress), the GIME's registers and interrupts, the PIAs, the lines,
 * the field, the timer and the picture's counters in ticks, the memory
 * extension past 512 KB (design.md §6 M11), the sound bus's level, and
 * the RS-DOS controller between commands (CoCo §12.5's rules: its track
 * in hand is asked for again on a load, wd_restored).
 *
 * No ROM is in a state: the SHA-1 of the 32 KB ROM and of each
 * cartridge's image in its room (Disk BASIC's 8 KB) are, and a state
 * loads only into a machine whose ROMs hash the same, whose RAM and CPU
 * are the same, whose port is (a Multi-Pak or not, its switch, each
 * slot's kind and ROM), and whose field is the build's, since every
 * count in it is in that machine's ticks. snap_info_t says what a state
 * needs, so that the port can power on as that machine and load it
 * (snapio.h).
 *
 * Version 2 (design.md §6 M13) adds the port to the section's reserved
 * bytes: the Multi-Pak, its switch, $FF7F's two fields, slots 2 to 4's
 * kinds, ROMs and hashes (slot 1's are where version 1 had the
 * cartridge's), and each SmartWatch's set (smartwatch.h). A version 1
 * file reads them as zero, a port with no Multi-Pak, and loads. Its
 * media have one cartridge's path; version 2's have each slot's.
 *
 * Version 3 (design.md §6 M14) adds the kinds after the Multi-Pak's:
 * each Orchestra-90's two DACs go in the state section's reserved bytes,
 * and two sections follow the state, pico-coco's (CoCo §12.5): the
 * Speech/Sound Cartridge's, its TMS7040, RAM, AY and SP0256, and the
 * Deluxe RS-232 Program Pak's, its 6551 and the characters in its two
 * rings, each zero without. A version 2 file has neither section, and
 * one whose slots name a kind it did not know is refused.
 *
 * Version 4 (design.md §6 M21) adds the Symphony 12's section after
 * those, its PIA and four PSGs and their clock, zero without. A version 3
 * file has no such section, and names none.
 *
 * Version 5 (design.md §6 M22) adds the Games Master Cartridge: its bank
 * and its SN76489 go in the state section's reserved bytes. A version 4
 * file reads them as zero, and one whose slots name the kind is refused.
 *
 * Version 6 (design.md §6 M23) adds the timer's count, half the blink and
 * the 1987 GIME's start of the screen, in the reserved bytes too. An older
 * file reads them as zero, and they are worked out as it loads
 * (coco3_state_before_m23).
 *
 * Version 7 (design.md §6 M24) adds the half a semigraphics block is in,
 * likewise. An older file has the upper, which the block's next row puts
 * right; its row counter, in the CoCo 1/2's modes, was a line out besides,
 * which the next picture does.
 *
 * The media are the disks in the four drives, by name, not contents,
 * which stay on the card; and each slot's ROM image by name, "" for a
 * slot whose kind says what it is. The core carries them and never
 * opens them.
 *
 * States are saved between fields, where the port parks the guest; the
 * time is absolute ticks, so a state taken anywhere resumes where it
 * stood. Keys are not state: a load releases them, and the sound's grid
 * starts again at the restored tick (coco3_restored). Neither is the
 * frame the port has given the machine, which the machine loaded into
 * keeps.
 *
 * I/O is through a callback, so the core never sees a file. Loading is
 * two passes: snapshot_check reads the whole stream and verifies the
 * header, the CRC and the machine without touching it; only then does
 * snapshot_load, over the same bytes again, change anything. A torn or
 * foreign file therefore leaves the running machine exactly as it was.
 * The calls share buffers, so one runs at a time.
 */
#ifndef PICO_COCO3_SNAPSHOT_H
#define PICO_COCO3_SNAPSHOT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "coco3.h"

#define SNAP_VERSION     7u
#define SNAP_HEADER_LEN  20u
#define SNAP_STATE_LEN   1024u
#define SNAP_V6_LEN      16u    /* version 6's, the last of its state used */
#define SNAP_V7_LEN      1u     /* and version 7's after them             */
#define SNAP_SSC_LEN     3072u  /* version 3's: the Speech/Sound Cartridge */
#define SNAP_RS232_LEN   640u   /* version 3's: the RS-232 pak's 6551     */
#define SNAP_SYM12_LEN   768u   /* version 4's: the Symphony 12            */
/* The four drives' paths and the four slots', each COCO3_PATH_MAX bytes
 * NUL-padded, then 16 reserved; version 1 had one slot's. */
#define SNAP_DRIVES      COCO3_DISK_DRIVES
#define SNAP_SLOTS       COCO3_MPI_SLOTS
#define SNAP_MEDIA_LEN   ((SNAP_DRIVES + SNAP_SLOTS) * COCO3_PATH_MAX + 16u)
#define SNAP_MEDIA_LEN_1 ((SNAP_DRIVES + 1u) * COCO3_PATH_MAX + 16u)
#define SNAP_MAP_LEN     (COCO3_BLOCKS / 8u)
#define SNAP_FIXED_LEN   (SNAP_STATE_LEN + SNAP_SSC_LEN + SNAP_RS232_LEN + SNAP_SYM12_LEN + \
                          SNAP_MEDIA_LEN + SNAP_MAP_LEN)
/* The longest a file can be: 2 MB, every block in it. */
#define SNAP_FILE_MAX    (SNAP_HEADER_LEN + SNAP_FIXED_LEN + COCO3_RAM_MAX)

typedef enum {
    SNAP_OK = 0,
    SNAP_IO,              /* the callback failed, or the file is short   */
    SNAP_NOT_SNAPSHOT,    /* wrong magic or lengths, or a field no
                             running machine keeps                       */
    SNAP_NEWER,           /* a version this build does not know          */
    SNAP_CORRUPT,         /* the CRC does not match                      */
    SNAP_OTHER_FIELD,     /* another field's shape: the build's          */
    SNAP_OTHER_ROM,       /* the ROM is not the one it ran on            */
    SNAP_OTHER_RAM,       /* another RAM size                            */
    SNAP_OTHER_MACHINE,   /* another CPU, or another port                */
    SNAP_BUSY,            /* a disk command or written track in hand
                             (rsdos.h)                                   */
    SNAP_SDC,             /* a CoCo SDC is fitted, whose card's files are
                             not state (sdc.h)                           */
    SNAP_NO_ROM,          /* the port's: a ROM it needs is not on the card */
    SNAP_TORN,            /* snapshot_load's read failed once m had begun
                             to change: it must be powered on again      */
} snap_status_t;

/* The port's media at the save, "" for an empty drive, and each slot's
 * ROM image, "" where its kind says what it is (slot 0 the port's
 * without a Multi-Pak). */
typedef struct {
    char disk[SNAP_DRIVES][COCO3_PATH_MAX];
    char cart[SNAP_SLOTS][COCO3_PATH_MAX];
} snap_media_t;

/* The machine a state was taken on, for naming it in a refusal and for
 * powering on as it. */
typedef struct {
    unsigned    ram_k;
    coco3_cpu_t cpu;
    coco3_gime_t gime;
    bool        rom_present;
    bool        rom_known;       /* Super Extended BASIC (coco3_rom_sha1) */
    bool        mpi;             /* a Multi-Pak, and its switch, 0 to 3   */
    uint8_t     mpi_switch;
    cart_kind_t slot[SNAP_SLOTS];      /* slot 0 the port's without one   */
    bool        slot_rom[SNAP_SLOTS];  /* an image on CTS                 */
    bool        rsdos_known;     /* the controller's is Disk BASIC 1.1
                                    (coco3_disk_rom_sha1)                 */
    uint32_t    blocks;          /* the 8 KB blocks the file holds        */
} snap_info_t;

/* Move exactly n bytes; false on any failure. */
typedef bool (*snap_write_fn)(void *ctx, const uint8_t *src, size_t n);
typedef bool (*snap_read_fn)(void *ctx, uint8_t *dst, size_t n);

/* `media` NULL writes empty drives. SNAP_BUSY, and nothing written,
 * while the disk controller has a command or a written track in hand;
 * SNAP_SDC, likewise, with a CoCo SDC in the port.
 * Always the latest version. */
snap_status_t snapshot_save(const coco3_t *m, const snap_media_t *media, snap_write_fn write,
                            void *ctx);

/* The whole stream, checked against m; m is not changed. `info`, if not
 * NULL, says what machine the file is for once its state has been read,
 * whether or not that is m. `media`, if not NULL, is the file's media
 * once it has passed its CRC. */
snap_status_t snapshot_check(const coco3_t *m, snap_read_fn read, void *ctx, snap_info_t *info,
                             snap_media_t *media);

/* The header and the state only, for naming a slot without reading it
 * whole: the machine into *info, its blocks from the length. No CRC is
 * checked, so a damaged file can name a machine; snapshot_check is the
 * file's test. SNAP_OK, or why it is no state. */
snap_status_t snapshot_peek(snap_read_fn read, void *ctx, snap_info_t *info);

/* Every refusal leaves m as it was, but SNAP_TORN: the stream failing
 * in its RAM, after snapshot_check had read it whole, which is the card
 * going or the file changing between the passes. The disks are the
 * port's to put back. */
snap_status_t snapshot_load(coco3_t *m, snap_read_fn read, void *ctx);

/* A state refused SNAP_OTHER_ROM, SNAP_OTHER_RAM or SNAP_OTHER_MACHINE
 * has passed every other check, the field's first, and loads into a
 * machine powered on as `info` says. */
static inline bool snapshot_other_machine(snap_status_t st) {
    return st == SNAP_OTHER_ROM || st == SNAP_OTHER_RAM || st == SNAP_OTHER_MACHINE;
}

const char *snapshot_status_str(snap_status_t st);

/* The bytes of the state section the walk fills, for the test that holds
 * it within SNAP_STATE_LEN: past it, the walk has outgrown the section. */
unsigned snapshot_state_used(void);
/* The same for the Speech/Sound Cartridge's, the RS-232 pak's and the
 * Symphony 12's sections, byte 0 included. */
unsigned snapshot_ssc_used(void);
unsigned snapshot_rs232_used(void);
unsigned snapshot_sym12_used(void);

/* CRC-32 (IEEE 802.3, reflected, as zlib computes it), exposed for the
 * test that pins it against a known value. */
uint32_t snapshot_crc32(uint32_t crc, const uint8_t *p, size_t n);

#endif /* PICO_COCO3_SNAPSHOT_H */
