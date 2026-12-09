#ifndef K40_EXIT_BUTTON_H
#define K40_EXIT_BUTTON_H

#include <stdint.h>
#include <stdbool.h>

#define K40_EXIT_HOLD_TICKS 50U /* OS tick = 10 ms: 500 ms */

void K40_ExitButton_Init(uint8_t key, uint16_t x, uint16_t y);
/* Variant for scenes whose normal EXIT artwork is part of the background BMP
 * and which supply a custom pressed-state bitmap. */
void K40_ExitButton_InitCustom(uint8_t key, uint16_t x, uint16_t y,
                               uint16_t width, uint16_t height,
                               uint32_t pressedAssetAddr);
void K40_ExitButton_InitCustomStates(uint8_t key,
                                     uint16_t pressedX, uint16_t pressedY,
                                     uint16_t pressedWidth, uint16_t pressedHeight,
                                     uint32_t normalAssetAddr,
                                     uint16_t normalX, uint16_t normalY,
                                     uint16_t normalWidth, uint16_t normalHeight,
                                     uint32_t pressedAssetAddr);
void K40_ExitButton_SetDisabled(bool disabled);
void K40_ExitButton_TouchCallback(uint8_t position, uint8_t pressed);
bool K40_ExitButton_ShouldExit(void);

#endif
