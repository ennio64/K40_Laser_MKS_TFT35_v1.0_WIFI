#include "JobFlashStore.h"
#include "ff.h"
#include "Hal/w25qxx.h"
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#define JOB_FLASH_STORE_BASE       0x525000UL
#define JOB_FLASH_STORE_END        0x538000UL
#define JOB_FLASH_STORE_SECTOR     0x001000UL
#define JOB_FLASH_STORE_DATA_BASE  (JOB_FLASH_STORE_BASE + JOB_FLASH_STORE_SECTOR)
#define JOB_FLASH_STORE_DATA_SIZE  (JOB_FLASH_STORE_END - JOB_FLASH_STORE_DATA_BASE)
#define JOB_FLASH_STORE_MAGIC      0x4B34474CUL /* K4GL */
#define JOB_FLASH_STORE_VERSION    1U
#define JOB_FLASH_SOURCE_DIR       "1:/TFT35/gcode"
#define JOB_FLASH_IO_CHUNK         256U

extern uint32_t g_spiFlashUsedBytes;

typedef struct
{
    char name[JOB_FLASH_STORE_NAME_MAX];
    uint32_t size;
    uint32_t address;
    uint32_t crc32;
} JOB_FLASH_RECORD;

typedef struct
{
    uint32_t magic;
    uint16_t version;
    uint16_t count;
    uint32_t totalBytes;
    uint32_t crc32;
    JOB_FLASH_RECORD records[JOB_FLASH_STORE_MAX_FILES];
} JOB_FLASH_HEADER;

static const char *const sampleFiles[JOB_FLASH_STORE_MAX_FILES] = {
    "Ruler_Scale_100mm.nc",
    "Gear_20T_Plywood.nc",
    "Leather_Focus_Ramp.nc",
    "Target_Bullseye_80mm.nc",
    "Circle_Flange_60mm.nc"
};

static uint32_t jobFlashCrc32Update(uint32_t crc, const uint8_t *data, uint16_t length)
{
    uint16_t i;
    for(i = 0U; i < length; i++)
    {
        uint8_t bit;
        crc ^= data[i];
        for(bit = 0U; bit < 8U; bit++)
            crc = (crc >> 1) ^ ((crc & 1U) ? 0xEDB88320UL : 0UL);
    }
    return crc;
}

static uint32_t jobFlashCrc32(const uint8_t *data, uint32_t length)
{
    uint32_t crc = 0xFFFFFFFFUL;
    uint32_t offset = 0U;
    while(offset < length)
    {
        uint16_t chunk = (uint16_t)(((length - offset) > JOB_FLASH_IO_CHUNK)
                                  ? JOB_FLASH_IO_CHUNK : (length - offset));
        crc = jobFlashCrc32Update(crc, data + offset, chunk);
        offset += chunk;
    }
    return crc ^ 0xFFFFFFFFUL;
}

static bool jobFlashLoadHeader(JOB_FLASH_HEADER *header)
{
    uint32_t storedCrc;
    uint32_t expectedAddress = JOB_FLASH_STORE_DATA_BASE;
    uint32_t total = 0U;
    uint16_t i;

    if(header == NULL || !W25Qxx_ReadBuffer((uint8_t *)header,
                                            JOB_FLASH_STORE_BASE,
                                            (uint16_t)sizeof(*header)))
        return false;

    if(header->magic != JOB_FLASH_STORE_MAGIC
       || header->version != JOB_FLASH_STORE_VERSION
       || header->count != JOB_FLASH_STORE_MAX_FILES
       || header->totalBytes > JOB_FLASH_STORE_DATA_SIZE)
        return false;

    storedCrc = header->crc32;
    header->crc32 = 0U;
    if(jobFlashCrc32((const uint8_t *)header, (uint32_t)sizeof(*header)) != storedCrc)
        return false;
    header->crc32 = storedCrc;

    for(i = 0U; i < header->count; i++)
    {
        JOB_FLASH_RECORD *record = &header->records[i];
        if(record->name[0] == '\0'
           || memchr(record->name, '\0', sizeof(record->name)) == NULL
           || record->size == 0U
           || record->address != expectedAddress
           || record->address < JOB_FLASH_STORE_DATA_BASE
           || record->address >= JOB_FLASH_STORE_END
           || record->size > JOB_FLASH_STORE_END - record->address)
            return false;
        expectedAddress += record->size;
        total += record->size;
    }
    return total == header->totalBytes;
}

static bool jobFlashBuildHeader(JOB_FLASH_HEADER *header)
{
    uint8_t buffer[JOB_FLASH_IO_CHUNK];
    uint32_t nextAddress = JOB_FLASH_STORE_DATA_BASE;
    uint8_t i;

    if(header == NULL)
        return false;
    memset(header, 0, sizeof(*header));
    header->magic = JOB_FLASH_STORE_MAGIC;
    header->version = JOB_FLASH_STORE_VERSION;
    header->count = JOB_FLASH_STORE_MAX_FILES;

    for(i = 0U; i < JOB_FLASH_STORE_MAX_FILES; i++)
    {
        char path[96];
        FIL file;
        DWORD fileSize;
        uint32_t offset = 0U;
        uint32_t crc = 0xFFFFFFFFUL;
        JOB_FLASH_RECORD *record = &header->records[i];

        if(snprintf(path, sizeof(path), "%s/%s", JOB_FLASH_SOURCE_DIR,
                    sampleFiles[i]) <= 0
           || f_open(&file, path, FA_READ) != FR_OK)
            return false;

        fileSize = f_size(&file);
        if(fileSize == 0U || fileSize > JOB_FLASH_STORE_DATA_SIZE
           || (uint32_t)fileSize > JOB_FLASH_STORE_DATA_SIZE - header->totalBytes)
        {
            (void)f_close(&file);
            return false;
        }

        (void)snprintf(record->name, sizeof(record->name), "%s", sampleFiles[i]);
        record->size = (uint32_t)fileSize;
        record->address = nextAddress;

        while(offset < record->size)
        {
            UINT readCount = 0U;
            uint16_t request = (uint16_t)(((record->size - offset) > sizeof(buffer))
                                        ? sizeof(buffer) : (record->size - offset));
            if(f_read(&file, buffer, request, &readCount) != FR_OK
               || readCount == 0U)
            {
                (void)f_close(&file);
                return false;
            }
            crc = jobFlashCrc32Update(crc, buffer, (uint16_t)readCount);
            offset += (uint32_t)readCount;
        }
        if(f_close(&file) != FR_OK)
            return false;

        record->crc32 = crc ^ 0xFFFFFFFFUL;
        header->totalBytes += record->size;
        nextAddress += record->size;
    }

    header->crc32 = 0U;
    header->crc32 = jobFlashCrc32((const uint8_t *)header, (uint32_t)sizeof(*header));
    return true;
}

static bool jobFlashHeadersMatch(const JOB_FLASH_HEADER *a,
                                 const JOB_FLASH_HEADER *b)
{
    uint8_t i;
    if(a == NULL || b == NULL || a->count != b->count
       || a->totalBytes != b->totalBytes)
        return false;
    for(i = 0U; i < a->count; i++)
    {
        if(strcmp(a->records[i].name, b->records[i].name) != 0
           || a->records[i].size != b->records[i].size
           || a->records[i].address != b->records[i].address
           || a->records[i].crc32 != b->records[i].crc32)
            return false;
    }
    return true;
}

bool JobFlashStore_UpdateFromSD(void)
{
    JOB_FLASH_HEADER candidate;
    JOB_FLASH_HEADER existing;
    uint8_t buffer[JOB_FLASH_IO_CHUNK];
    uint32_t sector;
    uint8_t i;

    if(!jobFlashBuildHeader(&candidate))
        return false;

    if(jobFlashLoadHeader(&existing) && jobFlashHeadersMatch(&existing, &candidate))
        return true; /* Avoid erasing/programming the SPI Flash on every boot. */

    /* Invalidate the old directory and erase only the reserved 0x525000..0x537FFF area. */
    for(sector = JOB_FLASH_STORE_BASE; sector < JOB_FLASH_STORE_END;
        sector += JOB_FLASH_STORE_SECTOR)
    {
        if(!W25Qxx_EraseSector(sector))
            return false;
    }

    for(i = 0U; i < candidate.count; i++)
    {
        char path[96];
        FIL file;
        uint32_t offset = 0U;
        const JOB_FLASH_RECORD *record = &candidate.records[i];

        if(snprintf(path, sizeof(path), "%s/%s", JOB_FLASH_SOURCE_DIR,
                    record->name) <= 0
           || f_open(&file, path, FA_READ) != FR_OK)
            return false;

        while(offset < record->size)
        {
            UINT readCount = 0U;
            uint8_t verify[JOB_FLASH_IO_CHUNK];
            uint16_t request = (uint16_t)(((record->size - offset) > sizeof(buffer))
                                        ? sizeof(buffer) : (record->size - offset));

            if(f_read(&file, buffer, request, &readCount) != FR_OK
               || readCount == 0U
               || !W25Qxx_WriteBuffer(buffer, record->address + offset,
                                      (uint16_t)readCount)
               || !W25Qxx_ReadBuffer(verify, record->address + offset,
                                     (uint16_t)readCount)
               || memcmp(buffer, verify, readCount) != 0)
            {
                (void)f_close(&file);
                return false;
            }
            offset += (uint32_t)readCount;
        }
        if(f_close(&file) != FR_OK)
            return false;
    }

    /* Commit the directory only after every payload has been written and verified. */
    if(!W25Qxx_WriteBuffer((uint8_t *)&candidate, JOB_FLASH_STORE_BASE,
                           (uint16_t)sizeof(candidate)))
        return false;
    if(!jobFlashLoadHeader(&existing) || !jobFlashHeadersMatch(&existing, &candidate))
        return false;

    g_spiFlashUsedBytes += candidate.totalBytes;
    return true;
}

uint8_t JobFlashStore_GetCount(void)
{
    JOB_FLASH_HEADER header;
    return jobFlashLoadHeader(&header) ? (uint8_t)header.count : 0U;
}

bool JobFlashStore_GetEntry(uint8_t index, JOB_FLASH_FILE_INFO *entry)
{
    JOB_FLASH_HEADER header;
    if(entry == NULL || !jobFlashLoadHeader(&header) || index >= header.count)
        return false;
    (void)snprintf(entry->name, sizeof(entry->name), "%s", header.records[index].name);
    entry->size = header.records[index].size;
    entry->address = header.records[index].address;
    return true;
}

bool JobFlashStore_FindFile(const char *name, JOB_FLASH_FILE_INFO *entry)
{
    JOB_FLASH_HEADER header;
    uint8_t i;
    if(name == NULL || entry == NULL || !jobFlashLoadHeader(&header))
        return false;
    for(i = 0U; i < header.count; i++)
    {
        if(strcmp(name, header.records[i].name) == 0)
        {
            (void)snprintf(entry->name, sizeof(entry->name), "%s", header.records[i].name);
            entry->size = header.records[i].size;
            entry->address = header.records[i].address;
            return true;
        }
    }
    return false;
}

bool JobFlashStore_Read(uint32_t address, uint8_t *buffer, uint16_t length)
{
    if(buffer == NULL || address < JOB_FLASH_STORE_DATA_BASE
       || address > JOB_FLASH_STORE_END
       || (uint32_t)length > JOB_FLASH_STORE_END - address)
        return false;
    return W25Qxx_ReadBuffer(buffer, address, length);
}
