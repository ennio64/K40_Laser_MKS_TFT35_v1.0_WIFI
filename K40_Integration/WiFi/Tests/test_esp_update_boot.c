#include "esp_update_boot.h"
#include "fatfs.h"
#include <assert.h>
#include <string.h>

char SD_Path[4] = "1:";
static const unsigned char firmware[] = {1U, 2U, 3U, 4U};
static char renamed_path[48];

bool mountSDCard(void) { return true; }
FRESULT f_open(FIL *file, const char *path, int mode)
{
    (void)mode;
    if(strstr(path, "MksWifi.bin") == NULL) return 1;
    file->data = firmware; file->fsize = sizeof(firmware); file->pos = 0U;
    return FR_OK;
}
FRESULT f_close(FIL *file) { (void)file; return FR_OK; }
FRESULT f_read(FIL *file, void *buffer, UINT capacity, UINT *received)
{
    UINT remaining = (UINT)(file->fsize - file->pos);
    if(remaining > capacity) remaining = capacity;
    memcpy(buffer, file->data + file->pos, remaining);
    file->pos += remaining; *received = remaining;
    return FR_OK;
}
FRESULT f_unlink(const char *path) { (void)path; return FR_OK; }
FRESULT f_rename(const char *old_path, const char *new_path)
{
    (void)old_path;
    strncpy(renamed_path, new_path, sizeof(renamed_path) - 1U);
    return FR_OK;
}

int main(void)
{
    esp_update_candidate_t candidate;
    assert(ESP_UpdateBootProbe(&candidate));
    assert(candidate.kind == ESP_UPDATE_WIFI_FIRMWARE);
    assert(candidate.size == sizeof(firmware));
    assert(candidate.crc32 == 0xB63CFBCDUL);
    assert(ESP_UpdateBootCommitSuccess(&candidate));
    assert(strcmp(renamed_path, "1:/MKS_WIFI_CUR") == 0);
    return 0;
}
