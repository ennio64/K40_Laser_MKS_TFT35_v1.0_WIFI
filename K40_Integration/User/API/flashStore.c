#include "flashStore.h"
#include "MaterialParameters.h"
#include <string.h>

#include "Hal/w25qxx.h"
#include <stddef.h>

#define K40_SETTINGS_FLASH_ADDR  0x4A0000UL
#define K40_SETTINGS_MAGIC       0x4B345354UL /* K4ST */
#define K40_SETTINGS_VERSION     2U
#define K40_SETTINGS_FLAG_X_POS  (1UL << 0)
#define K40_SETTINGS_FLAG_Y_POS  (1UL << 1)
#define K40_SETTINGS_FLAG_Z_POS  (1UL << 2)
#define K40_SETTINGS_FLAG_LOG    (1UL << 3)
#define K40_SETTINGS_FLAG_MTJ    (1UL << 4)
#define K40_SETTINGS_FLAG_TOUCH  (1UL << 5)

extern int32_t TSC_Para[7];

typedef struct
{
    uint32_t magic;
    uint16_t version;
    uint16_t payloadSize;
    uint32_t baudrate;
    uint32_t flags;
    MATERIAL_TEST_DEFAULTS materialDefaults;
    uint32_t crc32;
} K40_SETTINGS_RECORD_V1;

typedef struct
{
    uint32_t magic;
    uint16_t version;
    uint16_t payloadSize;
    uint32_t baudrate;
    uint32_t flags;
    MATERIAL_TEST_DEFAULTS materialDefaults;
    int32_t touchCalibration[7];
    uint32_t crc32;
} K40_SETTINGS_RECORD;

static bool materialDefaultsAreValid(const MATERIAL_TEST_DEFAULTS *d)
{
    return d->cutSpeedMin >= 1U && d->cutSpeedMin < d->cutSpeedMax
        && d->cutSpeedMax <= 10000U
        && d->cutPowerMin <= d->cutPowerMax && d->cutPowerMax <= 100U
        && d->engraveSpeedMin >= 1U && d->engraveSpeedMin < d->engraveSpeedMax
        && d->engraveSpeedMax <= 10000U
        && d->engravePowerMin <= d->engravePowerMax && d->engravePowerMax <= 100U
        && d->areaHeightMm >= 1U && d->areaHeightMm <= 500U
        && d->areaWidthMm >= 1U && d->areaWidthMm <= 500U
        && d->textSpeed >= 1U && d->textSpeed <= 10000U
        && d->textPower <= 100U
        && d->perimeterSpeed >= 1U && d->perimeterSpeed <= 10000U
        && d->perimeterPower <= 100U;
}

static uint32_t settingsCrc32(const void *data, size_t length)
{
    const uint8_t *bytes = (const uint8_t *)data;
    uint32_t crc = 0xFFFFFFFFUL;
    size_t i;
    uint8_t bit;
    for(i = 0U; i < length; ++i)
    {
        crc ^= bytes[i];
        for(bit = 0U; bit < 8U; ++bit)
            crc = (crc >> 1) ^ (0xEDB88320UL & (uint32_t)-(int32_t)(crc & 1U));
    }
    return ~crc;
}

static uint32_t settingsFlagsEncode(void)
{
    uint32_t flags = 0U;
    if(infoSettings.jogXPositive) flags |= K40_SETTINGS_FLAG_X_POS;
    if(infoSettings.jogYPositive) flags |= K40_SETTINGS_FLAG_Y_POS;
    if(infoSettings.jogZPositive) flags |= K40_SETTINGS_FLAG_Z_POS;
    if(infoSettings.sdSerialLogEnabled) flags |= K40_SETTINGS_FLAG_LOG;
    if(infoSettings.sdTestMatJobEnabled) flags |= K40_SETTINGS_FLAG_MTJ;
    if(TSC_Para[6] != 0
       && (TSC_Para[0] != 1 || TSC_Para[1] != 0 || TSC_Para[2] != 0
           || TSC_Para[3] != 0 || TSC_Para[4] != 1 || TSC_Para[5] != 0
           || TSC_Para[6] != 1))
        flags |= K40_SETTINGS_FLAG_TOUCH;
    return flags;
}

static void settingsApply(uint32_t baudrate, uint32_t flags,
                          const MATERIAL_TEST_DEFAULTS *defaults)
{
    infoSettings.baudrate = baudrate;
    infoSettings.jogXPositive = (flags & K40_SETTINGS_FLAG_X_POS) ? 1U : 0U;
    infoSettings.jogYPositive = (flags & K40_SETTINGS_FLAG_Y_POS) ? 1U : 0U;
    infoSettings.jogZPositive = (flags & K40_SETTINGS_FLAG_Z_POS) ? 1U : 0U;
    infoSettings.sdSerialLogEnabled = (flags & K40_SETTINGS_FLAG_LOG) ? 1U : 0U;
    infoSettings.sdTestMatJobEnabled = (flags & K40_SETTINGS_FLAG_MTJ) ? 1U : 0U;
    memcpy(&materialTestDefaults, defaults, sizeof(materialTestDefaults));
}

bool readStoredPara(void)
{
    uint32_t header[2];
    if(!W25Qxx_ReadBuffer((uint8_t *)header, K40_SETTINGS_FLASH_ADDR, sizeof(header)))
        return false;
    if(header[0] != K40_SETTINGS_MAGIC)
        return false;

    if((uint16_t)(header[1] & 0xFFFFU) == 1U)
    {
        K40_SETTINGS_RECORD_V1 oldRecord;
        const uint32_t crcOffset = (uint32_t)offsetof(K40_SETTINGS_RECORD_V1, crc32);
        if(!W25Qxx_ReadBuffer((uint8_t *)&oldRecord, K40_SETTINGS_FLASH_ADDR, sizeof(oldRecord)))
            return false;
        if(oldRecord.payloadSize != sizeof(oldRecord.materialDefaults)
           || oldRecord.crc32 != settingsCrc32(&oldRecord, crcOffset)
           || !materialDefaultsAreValid(&oldRecord.materialDefaults)
           || oldRecord.baudrate < 9600U || oldRecord.baudrate > 250000U)
            return false;
        settingsApply(oldRecord.baudrate, oldRecord.flags, &oldRecord.materialDefaults);
        /* V1 records predate K40 touch calibration. Keep the MKS-oriented
         * coordinates as the identity transform until the user calibrates. */
        TSC_Para[0]=1; TSC_Para[1]=0; TSC_Para[2]=0;
        TSC_Para[3]=0; TSC_Para[4]=1; TSC_Para[5]=0; TSC_Para[6]=1;
        return true;
    }
    else
    {
        K40_SETTINGS_RECORD record;
        const uint32_t crcOffset = (uint32_t)offsetof(K40_SETTINGS_RECORD, crc32);
        uint8_t i;
        if((uint16_t)(header[1] & 0xFFFFU) != K40_SETTINGS_VERSION
           || !W25Qxx_ReadBuffer((uint8_t *)&record, K40_SETTINGS_FLASH_ADDR, sizeof(record)))
            return false;
        if(record.payloadSize != (uint16_t)(sizeof(record.materialDefaults) + sizeof(record.touchCalibration))
           || record.crc32 != settingsCrc32(&record, crcOffset)
           || !materialDefaultsAreValid(&record.materialDefaults)
           || record.baudrate < 9600U || record.baudrate > 250000U)
            return false;
        settingsApply(record.baudrate, record.flags, &record.materialDefaults);
        if((record.flags & K40_SETTINGS_FLAG_TOUCH) != 0U && record.touchCalibration[6] != 0)
        {
            for(i=0U; i<7U; ++i) TSC_Para[i] = record.touchCalibration[i];
        }
        else
        {
            TSC_Para[0]=1; TSC_Para[1]=0; TSC_Para[2]=0;
            TSC_Para[3]=0; TSC_Para[4]=1; TSC_Para[5]=0; TSC_Para[6]=1;
        }
        return true;
    }
}

bool storePara(void)
{
    K40_SETTINGS_RECORD record;
    K40_SETTINGS_RECORD verify;
    const uint32_t crcOffset = (uint32_t)offsetof(K40_SETTINGS_RECORD, crc32);
    uint8_t i;

    if(!materialDefaultsAreValid(&materialTestDefaults)
       || infoSettings.baudrate < 9600U || infoSettings.baudrate > 250000U)
        return false;

    memset(&record, 0, sizeof(record));
    record.magic = K40_SETTINGS_MAGIC;
    record.version = K40_SETTINGS_VERSION;
    record.payloadSize = (uint16_t)(sizeof(record.materialDefaults) + sizeof(record.touchCalibration));
    record.baudrate = infoSettings.baudrate;
    record.flags = settingsFlagsEncode();
    memcpy(&record.materialDefaults, &materialTestDefaults, sizeof(record.materialDefaults));
    for(i=0U; i<7U; ++i) record.touchCalibration[i] = TSC_Para[i];
    record.crc32 = settingsCrc32(&record, crcOffset);

    if(!W25Qxx_EraseSector(K40_SETTINGS_FLASH_ADDR)
       || !W25Qxx_WriteBuffer((uint8_t *)&record, K40_SETTINGS_FLASH_ADDR, (uint16_t)sizeof(record))
       || !W25Qxx_ReadBuffer((uint8_t *)&verify, K40_SETTINGS_FLASH_ADDR, (uint16_t)sizeof(verify)))
        return false;
    return memcmp(&record, &verify, sizeof(record)) == 0;
}


