#ifndef K40_JOB_FLASH_STORE_H
#define K40_JOB_FLASH_STORE_H

#include <stdbool.h>
#include <stdint.h>

#define JOB_FLASH_STORE_MAX_FILES 5U
#define JOB_FLASH_STORE_NAME_MAX  48U

typedef struct
{
    char name[JOB_FLASH_STORE_NAME_MAX];
    uint32_t size;
    uint32_t address;
} JOB_FLASH_FILE_INFO;

/* Imports the five bundled sample G-code files from TFT35/gcode to W25Q64. */
bool JobFlashStore_UpdateFromSD(void);
uint8_t JobFlashStore_GetCount(void);
bool JobFlashStore_GetEntry(uint8_t index, JOB_FLASH_FILE_INFO *entry);
bool JobFlashStore_FindFile(const char *name, JOB_FLASH_FILE_INFO *entry);
bool JobFlashStore_Read(uint32_t address, uint8_t *buffer, uint16_t length);

#endif
