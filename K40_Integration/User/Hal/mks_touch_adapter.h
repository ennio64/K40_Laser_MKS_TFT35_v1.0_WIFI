#ifndef K40_MKS_TOUCH_ADAPTER_H
#define K40_MKS_TOUCH_ADAPTER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Polls the MKS ADS7843 event source. Call from the K40 cooperative loop. */
void K40_MKS_TouchPoll(void);
uint8_t K40_MKS_TouchIsPressed(void);
uint8_t K40_MKS_TouchGetCoordinates(uint16_t *x, uint16_t *y);

#ifdef __cplusplus
}
#endif

#endif
