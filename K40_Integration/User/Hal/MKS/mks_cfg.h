#ifndef K40_MKS_SHARED_CONFIG_H
#define K40_MKS_SHARED_CONFIG_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Minimal MKS display/touch state retained by the K40 firmware.
 * Printer, Marlin, language-pack and legacy Wi-Fi settings are not part
 * of this structure; K40 settings live in K40_Integration.
 */
typedef struct
{
    volatile uint8_t touch_adj_flag;
    volatile int32_t touch_adj_xMin;
    volatile int32_t touch_adj_xMax;
    volatile int32_t touch_adj_yMin;
    volatile int32_t touch_adj_yMax;
    volatile uint8_t overturn_180;
} MKS_K40_SHARED_CONFIG;

extern MKS_K40_SHARED_CONFIG gCfgItems;

#ifdef __cplusplus
}
#endif

#endif /* K40_MKS_SHARED_CONFIG_H */
