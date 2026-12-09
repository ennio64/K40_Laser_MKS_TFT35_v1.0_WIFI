#ifndef K40_USART_MKS_F4_H
#define K40_USART_MKS_F4_H

#include "stm32f4xx_hal.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#define USART3_TX_MAX_FRAME 256U
typedef struct
{
    uint32_t rx_overflow, rx_errors, tx_frames_completed, tx_frames_aborted;
    uint32_t realtime_overflow, rx_bytes, tx_bytes;
} USART3_DIAGNOSTICS;

/* FluidNC controller transport: physical USART3 on PB10/PB11 (AF7). */
void USART3_Config(uint32_t baud);
size_t USART3_RxRead(char *destination, size_t capacity);
void USART3_RxFlush(void);
bool USART3_TxSubmit(const uint8_t *data, size_t length, uint16_t token);
bool USART3_SendRealtime(uint8_t value);
bool USART3_SendRealtimeAfterFrame(uint8_t value);
bool USART3_TxTakeComplete(uint16_t *token, bool *success);
void USART3_TxAbort(void);
void USART3_GetDiagnostics(USART3_DIAGNOSTICS *out);
void K40_USART3_IRQHandler(void);

#endif
