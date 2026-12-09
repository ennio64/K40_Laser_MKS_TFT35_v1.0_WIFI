#include "esp_update_boot.h"
#include "myfatfs.h"
#include "fatfs.h"
#include <stdio.h>
#include <string.h>

#define ESP_UPDATE_READ_CHUNK 512U

static uint32_t crc32_update(uint32_t crc, const uint8_t *data, UINT length)
{
    UINT i;
    for(i = 0U; i < length; ++i)
    {
        uint32_t bit;
        crc ^= data[i];
        for(bit = 0U; bit < 8U; ++bit)
            crc = (crc >> 1U) ^ ((crc & 1U) ? 0xEDB88320UL : 0UL);
    }
    return crc;
}

static bool make_path(char *out, size_t capacity, const char *name)
{
    int written;
    if(out == NULL || capacity == 0U || name == NULL || SD_Path[0] == '\0')
        return false;
    written = snprintf(out, capacity, "%s/%s", SD_Path, name);
    return written > 0 && (size_t)written < capacity;
}

static bool inspect_file(const char *path, uint64_t *size_out, uint32_t *crc_out)
{
    FIL file;
    FRESULT result;
    UINT received = 0U;
    uint8_t buffer[ESP_UPDATE_READ_CHUNK];
    uint32_t crc = 0xFFFFFFFFUL;
    FSIZE_t file_size;

    if(path == NULL || size_out == NULL || crc_out == NULL)
        return false;
    result = f_open(&file, path, FA_OPEN_EXISTING | FA_READ);
    if(result != FR_OK)
        return false;

    file_size = f_size(&file);
    if(file_size == 0U)
    {
        (void)f_close(&file);
        return false;
    }

    do
    {
        result = f_read(&file, buffer, sizeof(buffer), &received);
        if(result != FR_OK)
        {
            (void)f_close(&file);
            return false;
        }
        crc = crc32_update(crc, buffer, received);
    } while(received != 0U);

    if(f_close(&file) != FR_OK)
        return false;

    *size_out = (uint64_t)file_size;
    *crc_out = crc ^ 0xFFFFFFFFUL;
    return true;
}

bool ESP_UpdateBootProbe(esp_update_candidate_t *candidate)
{
    static const struct
    {
        const char *source;
        const char *marker;
        esp_update_kind_t kind;
    } priority[] =
    {
        {"MksWifi.bin", "MKS_WIFI_CUR", ESP_UPDATE_WIFI_FIRMWARE},
        {"MksWifi_Web.bin", "MKS_WIFI_CUR", ESP_UPDATE_WEB_FIRMWARE},
        {"MksWifi_WebView.bin", "MKS_WEB_CONTROL_CUR", ESP_UPDATE_WEB_CONTENT}
    };
    size_t i;

    if(candidate == NULL)
        return false;
    memset(candidate, 0, sizeof(*candidate));
    if(!mountSDCard())
        return false;

    for(i = 0U; i < (sizeof(priority) / sizeof(priority[0])); ++i)
    {
        char source_path[48];
        uint64_t file_size;
        uint32_t file_crc;
        if(!make_path(source_path, sizeof(source_path), priority[i].source))
            return false;
        if(inspect_file(source_path, &file_size, &file_crc))
        {
            candidate->kind = priority[i].kind;
            candidate->size = file_size;
            candidate->crc32 = file_crc;
            if(!make_path(candidate->source_path, sizeof(candidate->source_path), priority[i].source)
               || !make_path(candidate->marker_path, sizeof(candidate->marker_path), priority[i].marker))
            {
                memset(candidate, 0, sizeof(*candidate));
                return false;
            }
            return true; /* Preserve Makerbase's one-update-per-boot priority. */
        }
    }
    return false;
}

bool ESP_UpdateBootCommitSuccess(const esp_update_candidate_t *candidate)
{
    uint64_t current_size;
    uint32_t current_crc;
    if(candidate == NULL || candidate->kind == ESP_UPDATE_NONE
       || candidate->source_path[0] == '\0' || candidate->marker_path[0] == '\0')
        return false;

    /* Re-read the complete file: same-size replacement must not be accepted. */
    if(!inspect_file(candidate->source_path, &current_size, &current_crc)
       || current_size != candidate->size || current_crc != candidate->crc32)
        return false;

    /* Called only after a successful ESP flash and device-side verification. */
    (void)f_unlink(candidate->marker_path);
    return f_rename(candidate->source_path, candidate->marker_path) == FR_OK;
}
