/* sdc.h — the CoCo SDC cartridge (design.md §6 M16): Darren Atkinson's
 * controller, which is an RS-DOS controller to a program that treats it
 * as one, and an SD card's files to one that knows it.
 *
 * From the CoCo SDC User Guide v4, chapter 7; what it leaves out is in
 * design.md §7. On SCS, $FF40-$FF4F:
 *
 *   $FF40 write  the RS-DOS latch (rsdos.h), but $43 is command mode, and
 *                any other value leaves it
 *   $FF42        the Flash data register, read back
 *   $FF43        the Flash control register: bits 2-0 the 16 KB bank on
 *                CTS; read, them and the data register's bits 7-3, by
 *                which software finds the cartridge
 *   $FF48-$FF4B  the WD1793, or in command mode the command and status,
 *                and three registers for parameters and responses, the
 *                last two also the data's
 *
 * A command's status and responses stay readable once command mode is
 * left, until the WD1793 is next written. The Flash cannot be programmed:
 * bank 0 is SDC-DOS, bank 1 Disk BASIC 1.1 where the pool has room for it
 * (cart.h), and the rest read $FF, erased.
 *
 * The commands are the port's to carry out (sdcio.h), on another core
 * while the guest runs and reads BUSY, as it does while the cartridge's
 * own processor works. The two sides share this struct without a lock:
 *
 *   - the guest's side fills req and block, then posts a number;
 *   - the port's side answers in slots, in order, each a reply and up to
 *     512 bytes in the port's memory (fifo), marked whole by its tag, and
 *     says when it has finished with the number;
 *   - nothing is posted until the last is finished with, so neither side
 *     ever writes what the other may be reading.
 *
 * Only a stream has more than one reply. It is read ahead by as many
 * slots as there are, and is stopped by a word it looks at between them.
 * The machine's part never waits: it looks when the guest reads the
 * status, and once a field (sdc_poll).
 *
 * One controller in the port, this or the RS-DOS one: they are the same
 * WD1793, the port's `dk` (cart.h). A state is not saved with one fitted
 * (snapshot.h): the files a command has open are not state.
 */
#ifndef PICO_COCO3_SDC_H
#define PICO_COCO3_SDC_H

#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>

#include "config.h"

struct coco3_s;
struct cart_s;

/* The status register. */
#define SDC_BUSY       0x01u
#define SDC_READY      0x02u
#define SDC_INVALID    0x04u   /* the path name is not one               */
#define SDC_MISC       0x08u   /* the card, or a listing not begun       */
#define SDC_NOT_FOUND  0x10u   /* the file; or the LSN, or no image      */
#define SDC_IN_USE     0x20u   /* in the other drive; a folder not empty */
#define SDC_PROTECTED  0x40u
#define SDC_FAILED     0x80u
/* A sector's: a deleted data mark, and a bad CRC, the data given. */
#define SDC_DELETED    0x20u
#define SDC_BAD_DATA   (SDC_FAILED | SDC_MISC)

#define SDC_LATCH      0x43u   /* $FF40's command mode                   */
#define SDC_DRIVES     2u
#define SDC_NO_BANK    UINT32_MAX

/* A command as posted: its code, $FF48, and the parameters, $FF49-$FF4B;
 * the 256 bytes sent with it are in sdc_t.block. SDC_INIT is this
 * emulator's own, the cartridge's power-on: the drives emptied and the
 * card's STARTUP.CFG followed. */
#define SDC_INIT       0x00u
typedef struct {
    uint8_t code;
    uint8_t p[3];
} sdc_req_t;

/* An answer: len bytes for the guest, if any, and, if it is the last, how
 * the command ended. The drives' bits, by drive: those whose disk may
 * have changed, those of them the WD1793 now has a disk in, and those
 * protected. */
typedef struct {
    uint16_t len;
    bool     last;
    uint8_t  status;
    uint8_t  resp[3];
    uint8_t  changed, loaded, protect;
} sdc_reply_t;

typedef struct {
    /* The machine's. */
    uint8_t  *fifo;        /* the port's COCO3_SDC_FIFO bytes; NULL: no port */
    bool      cmd;         /* command mode                              */
    bool      held;        /* the last command's registers still show   */
    uint8_t   status;      /* how it ended                              */
    uint8_t   resp[3];
    uint8_t   p[3];        /* the parameters as written                 */
    uint8_t   code;
    uint8_t   phase;       /* sdc.c's                                   */
    uint8_t   after;       /* what a drain is for                       */
    bool      stream, bytes, last;
    uint16_t  pos, len;    /* in block                                  */
    uint32_t  seq, k;      /* the number posted, the next slot          */
    uint8_t   flash_data, bank;
    uint32_t  bank1_at;    /* Disk BASIC in the pool, or SDC_NO_BANK    */

    /* Between the two sides. */
    sdc_req_t   req;
    uint8_t     block[COCO3_SDC_BLOCK];
    sdc_reply_t reply[COCO3_SDC_SLOTS];
    _Atomic uint32_t tag[COCO3_SDC_SLOTS];
    _Atomic uint32_t posted, taken, stop, done;
} sdc_t;

/* ---- the cartridge's side of cart.h ------------------------------------- */

void    sdc_init(sdc_t *s);
uint8_t sdc_read(struct coco3_s *m, struct cart_s *c, uint16_t a, uint8_t bus, uint64_t now);
void    sdc_write(struct coco3_s *m, struct cart_s *c, uint16_t a, uint8_t v, uint64_t now);

/* The RESET line: command mode left and a stream stopped. The disks stay
 * mounted. The bank goes back to 0 in cart_reset_select. */
void    sdc_reset(struct coco3_s *m);

/* The port's answers taken in: called as the status is read and at each
 * field, so that a disk mounted reaches the WD1793 unasked. */
void    sdc_poll(struct coco3_s *m);

/* ---- the port's --------------------------------------------------------- */

/* The cartridge's processor powered on, with the port's memory for its
 * answers, after coco3_power_on: SDC_INIT is posted. Until this is called
 * every command fails. False without a CoCo SDC. */
bool coco3_sdc_attach(struct coco3_s *m, uint8_t fifo[COCO3_SDC_FIFO]);

/* The CoCo SDC in the port, or NULL. */
sdc_t *coco3_sdc(struct coco3_s *m);

/* The request to carry out, or NULL. The same one until sdc_io_done. */
const sdc_req_t *sdc_io_request(sdc_t *s);
/* Whether the guest has stopped the stream in hand. */
bool     sdc_io_stopped(sdc_t *s);
/* Whether slot k, from 0 for each request, is free; its 512 bytes; and
 * its answer given. */
bool     sdc_io_room(sdc_t *s, uint32_t k);
uint8_t *sdc_io_data(sdc_t *s, uint32_t k);
void     sdc_io_reply(sdc_t *s, uint32_t k, const sdc_reply_t *r);
/* Finished with: req and block are the guest's again. */
void     sdc_io_done(sdc_t *s);

#endif /* PICO_COCO3_SDC_H */
