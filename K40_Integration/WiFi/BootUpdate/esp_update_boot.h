#ifndef K40_ESP_UPDATE_BOOT_H
#define K40_ESP_UPDATE_BOOT_H

#include <stdbool.h>
#include <stdint.h>

typedef enum
{
    ESP_UPDATE_NONE = 0,
    ESP_UPDATE_WIFI_FIRMWARE,
    ESP_UPDATE_WEB_FIRMWARE,
    ESP_UPDATE_WEB_CONTENT
} esp_update_kind_t;

typedef struct
{
    esp_update_kind_t kind;
    uint64_t size;
    uint32_t crc32;
    char source_path[48];
    char marker_path[48];
} esp_update_candidate_t;

/* Uses the already-mounted K40 FatFs volume. Never formats or remounts it. */
bool ESP_UpdateBootProbe(esp_update_candidate_t *candidate);

/* Call only after the corresponding ESP update has completed and been verified. */
bool ESP_UpdateBootCommitSuccess(const esp_update_candidate_t *candidate);

#endif
