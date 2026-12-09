#ifndef WIFI_TEST_FATFS_H
#define WIFI_TEST_FATFS_H
#include <stdint.h>
typedef uint32_t UINT;
typedef uint32_t FSIZE_t;
typedef int FRESULT;
typedef struct { FSIZE_t fsize; FSIZE_t pos; const unsigned char *data; } FIL;
#define FR_OK 0
#define FA_OPEN_EXISTING 0x01
#define FA_READ 0x02
FRESULT f_open(FIL*, const char*, int);
FRESULT f_close(FIL*);
FRESULT f_read(FIL*, void*, UINT, UINT*);
FRESULT f_unlink(const char*);
FRESULT f_rename(const char*, const char*);
#define f_size(fp) ((fp)->fsize)
extern char SD_Path[4];
#endif
