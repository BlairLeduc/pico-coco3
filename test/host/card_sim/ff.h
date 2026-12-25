/* ff.h — card_sim's stand-in for FatFs on the host: the calls src/port's
 * disks and CoCo SDC make, over a folder of the host's (card_sim.h). The
 * names and types are FatFs's; the code is card_sim.c's own.
 *
 * Kept as FatFs has them, because the port depends on them: names match
 * without regard to case, a name that is not 8.3 has a short one beside
 * it, and a file or folder opened under one mount is invalid under the
 * next. */
#ifndef PICO_COCO3_SIM_FF_H
#define PICO_COCO3_SIM_FF_H

#include <stdint.h>
#include <stdio.h>

typedef unsigned int UINT;
typedef uint8_t      BYTE;
typedef uint16_t     WORD;
typedef uint32_t     FSIZE_t;
typedef uint32_t     DWORD;

typedef enum {
    FR_OK = 0, FR_DISK_ERR, FR_INT_ERR, FR_NOT_READY, FR_NO_FILE, FR_NO_PATH, FR_INVALID_NAME,
    FR_DENIED, FR_EXIST, FR_INVALID_OBJECT, FR_WRITE_PROTECTED, FR_INVALID_DRIVE, FR_NOT_ENABLED,
    FR_NO_FILESYSTEM,
} FRESULT;

#define CREATE_LINKMAP ((FSIZE_t)0 - 1)

#define FA_READ          0x01u
#define FA_WRITE         0x02u
#define FA_CREATE_NEW    0x04u
#define FA_CREATE_ALWAYS 0x08u

#define AM_RDO 0x01u
#define AM_HID 0x02u
#define AM_SYS 0x04u
#define AM_DIR 0x10u

typedef struct {
    FILE    *f;
    unsigned mount;
    FSIZE_t  size;
    DWORD   *cltbl;   /* with one, a file does not grow */
} FIL;

typedef struct {
    void    *d;
    unsigned mount;
    char     path[1024];
} DIR;

typedef struct {
    FSIZE_t  fsize;
    uint16_t fdate, ftime;
    BYTE     fattrib;
    char     altname[13];
    char     fname[256];
} FILINFO;

FRESULT f_open(FIL *f, const char *path, BYTE mode);
FRESULT f_close(FIL *f);
FRESULT f_read(FIL *f, void *to, UINT n, UINT *got);
FRESULT f_write(FIL *f, const void *from, UINT n, UINT *put);
FRESULT f_lseek(FIL *f, FSIZE_t at);
FRESULT f_sync(FIL *f);
FRESULT f_opendir(DIR *d, const char *path);
FRESULT f_closedir(DIR *d);
FRESULT f_readdir(DIR *d, FILINFO *fi);
FRESULT f_stat(const char *path, FILINFO *fi);
FRESULT f_mkdir(const char *path);
FRESULT f_unlink(const char *path);
FRESULT f_rename(const char *from, const char *to);
#define f_size(fp) ((fp)->size)

#endif /* PICO_COCO3_SIM_FF_H */
