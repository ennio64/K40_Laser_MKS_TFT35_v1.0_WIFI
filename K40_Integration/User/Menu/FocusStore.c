#include "FocusStore.h"
#include "FocusAssets.h"
#include "Hal/w25qxx.h"
#include <stddef.h>
#include <string.h>

#define FOCUS_STORE_MAGIC       0x4B344650UL
#define FOCUS_STORE_VERSION     2UL
#define FOCUS_STORE_COMMIT      0xC04D17EDUL

typedef struct
{
    uint32_t magic;
    uint32_t version;
    uint32_t sequence;
    float materialThicknessMm;
    uint32_t thicknessValid;
    float zeroFocusMm[3];
    uint32_t calibrated[3];
    uint32_t crc;
    uint32_t commit;
} FOCUS_STORE_RECORD;

static uint32_t focusStoreCrc32(const uint8_t *data, uint32_t length)
{
    uint32_t crc = 0xFFFFFFFFUL;

    while(length--)
    {
        crc ^= *data++;
        for(uint8_t bit = 0; bit < 8; bit++)
            crc = (crc >> 1) ^ ((crc & 1U) ? 0xEDB88320UL : 0UL);
    }

    return ~crc;
}

static bool focusStoreFloatValid(float value)
{
    return value == value && value > -100000.0f && value < 100000.0f;
}

static bool focusStoreRecordValid(const FOCUS_STORE_RECORD *record)
{
    if(record->magic != FOCUS_STORE_MAGIC
       || record->version != FOCUS_STORE_VERSION
       || record->commit != FOCUS_STORE_COMMIT
       || record->thicknessValid > 1U
       || !focusStoreFloatValid(record->materialThicknessMm)
       || record->materialThicknessMm < 0.0f)
        return false;

    for(uint8_t i = 0; i < 3; i++)
    {
        if(record->calibrated[i] > 1U
           || !focusStoreFloatValid(record->zeroFocusMm[i])
           || record->zeroFocusMm[i] > 0.0f)
            return false;
    }

    return record->crc == focusStoreCrc32(
        (const uint8_t *)&record->version,
        (uint32_t)(offsetof(FOCUS_STORE_RECORD, crc)
                   - offsetof(FOCUS_STORE_RECORD, version)));
}

static bool focusStoreRead(uint32_t address, FOCUS_STORE_RECORD *record)
{
    if (!W25Qxx_ReadBuffer((uint8_t *)record, address, sizeof(*record)))
        return false;
    return focusStoreRecordValid(record);
}

static bool focusStoreNewer(uint32_t a, uint32_t b)
{
    return (int32_t)(a - b) > 0;
}

bool FocusStore_Load(FOCUS_DATA *data)
{
    FOCUS_STORE_RECORD a;
    FOCUS_STORE_RECORD b;
    bool validA;
    bool validB;
    const FOCUS_STORE_RECORD *selected;

    if(data == NULL)
        return false;

    validA = focusStoreRead(FOCUS_STORE_SLOT_A, &a);
    validB = focusStoreRead(FOCUS_STORE_SLOT_B, &b);

    if(!validA && !validB)
        return false;

    if(validA && validB)
        selected = focusStoreNewer(a.sequence, b.sequence) ? &a : &b;
    else
        selected = validA ? &a : &b;

    data->materialThicknessMm = selected->materialThicknessMm;
    data->thicknessValid = (uint8_t)selected->thicknessValid;

    for(uint8_t i = 0; i < 3; i++)
    {
        data->profile[i].zeroFocusMm = selected->zeroFocusMm[i];
        data->profile[i].calibrated = (uint8_t)selected->calibrated[i];
    }

    return true;
}

bool FocusStore_Save(const FOCUS_DATA *data)
{
    FOCUS_STORE_RECORD a;
    FOCUS_STORE_RECORD b;
    FOCUS_STORE_RECORD record;
    FOCUS_STORE_RECORD verify;
    bool validA;
    bool validB;
    uint32_t targetAddress;
    uint32_t sequence = 1U;
    uint32_t commit = FOCUS_STORE_COMMIT;

    if(data == NULL
       || data->thicknessValid > 1U
       || !focusStoreFloatValid(data->materialThicknessMm)
       || data->materialThicknessMm < 0.0f)
        return false;

    for(uint8_t i = 0; i < 3; i++)
    {
        if(data->profile[i].calibrated > 1U
           || !focusStoreFloatValid(data->profile[i].zeroFocusMm)
           || data->profile[i].zeroFocusMm > 0.0f)
            return false;
    }

    validA = focusStoreRead(FOCUS_STORE_SLOT_A, &a);
    validB = focusStoreRead(FOCUS_STORE_SLOT_B, &b);

    if(validA && validB)
    {
        const bool aNewer = focusStoreNewer(a.sequence, b.sequence);
        sequence = (aNewer ? a.sequence : b.sequence) + 1U;
        targetAddress = aNewer ? FOCUS_STORE_SLOT_B : FOCUS_STORE_SLOT_A;
    }
    else if(validA)
    {
        sequence = a.sequence + 1U;
        targetAddress = FOCUS_STORE_SLOT_B;
    }
    else if(validB)
    {
        sequence = b.sequence + 1U;
        targetAddress = FOCUS_STORE_SLOT_A;
    }
    else
    {
        targetAddress = FOCUS_STORE_SLOT_A;
    }

    memset(&record, 0xFF, sizeof(record));
    record.magic = FOCUS_STORE_MAGIC;
    record.version = FOCUS_STORE_VERSION;
    record.sequence = sequence;
    record.materialThicknessMm = data->materialThicknessMm;
    record.thicknessValid = data->thicknessValid;

    for(uint8_t i = 0; i < 3; i++)
    {
        record.zeroFocusMm[i] = data->profile[i].zeroFocusMm;
        record.calibrated[i] = data->profile[i].calibrated;
    }

    record.crc = focusStoreCrc32(
        (const uint8_t *)&record.version,
        (uint32_t)(offsetof(FOCUS_STORE_RECORD, crc)
                   - offsetof(FOCUS_STORE_RECORD, version)));
    record.commit = 0xFFFFFFFFUL;

    /* Write the alternate sector; the last valid copy remains untouched. */
    if (!W25Qxx_EraseSector(targetAddress)
        || !W25Qxx_WriteBuffer((uint8_t *)&record, targetAddress,
                              sizeof(record)))
        return false;

    /* Commit marker is programmed last, after the payload and CRC. */
    if (!W25Qxx_WriteBuffer((uint8_t *)&commit,
                            targetAddress + offsetof(FOCUS_STORE_RECORD, commit),
                            sizeof(commit)))
        return false;

    return focusStoreRead(targetAddress, &verify)
        && verify.sequence == sequence;
}


static bool focusStoreSectorErased(uint32_t address)
{
    uint8_t buffer[256];

    for(uint32_t offset = 0; offset < 4096U; offset += sizeof(buffer))
    {
        if (!W25Qxx_ReadBuffer(buffer, address + offset, sizeof(buffer)))
            return false;

        for(size_t i = 0; i < sizeof(buffer); i++)
        {
            if(buffer[i] != 0xFFU)
                return false;
        }
    }

    return true;
}

bool FocusStore_Reset(void)
{
    FOCUS_DATA emptyData;
    FOCUS_STORE_RECORD a;
    FOCUS_STORE_RECORD b;
    bool validA;
    bool validB;
    uint32_t activeAddress;
    uint32_t staleAddress;

    memset(&emptyData, 0, sizeof(emptyData));

    /*
     * First commit an empty Focus record using the existing
     * two-slot transaction. If power is lost after this point,
     * the newest valid record already represents a reset.
     */
    if(!FocusStore_Save(&emptyData))
        return false;

    validA = focusStoreRead(FOCUS_STORE_SLOT_A, &a);
    validB = focusStoreRead(FOCUS_STORE_SLOT_B, &b);

    if(!validA && !validB)
        return false;

    if(validA && validB)
    {
        activeAddress = focusStoreNewer(a.sequence, b.sequence)
            ? FOCUS_STORE_SLOT_A : FOCUS_STORE_SLOT_B;
    }
    else
    {
        activeAddress = validA ? FOCUS_STORE_SLOT_A : FOCUS_STORE_SLOT_B;
    }

    staleAddress = (activeAddress == FOCUS_STORE_SLOT_A)
        ? FOCUS_STORE_SLOT_B : FOCUS_STORE_SLOT_A;

    /*
     * Erase the previous copy first, then the committed reset record.
     * Both addresses are dedicated Focus sectors.
     */
    if(W25Qxx_EraseSector(staleAddress)
       && focusStoreSectorErased(staleAddress))
    {
        /*
         * Once the old copy is gone, erasing the reset marker is safe:
         * either both slots are blank or the remaining record is the
         * committed empty record. Both states load as empty Focus data.
         */
        if (W25Qxx_EraseSector(activeAddress))
            (void)focusStoreSectorErased(activeAddress);
    }

    /*
     * The committed empty record is authoritative even if a sector
     * erase cannot be verified. Never report failure after committing
     * the reset record, because that record already supersedes old data.
     */
    return true;
}
