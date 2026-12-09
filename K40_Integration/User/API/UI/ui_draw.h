
#ifndef _UI_DRAW_H_
#define _UI_DRAW_H_

#include "stdint.h"

void LCD_DMA_Config(void);
void lcd_frame_display(uint16_t sx, uint16_t sy, uint16_t width, uint16_t height, uint32_t address);

void LOGO_ReadDisplay(void);
void MAINPAGE_ReadDisplay(void);
void HOMEPAGE_ReadDisplay(void);
void ORIGINPAGE_ReadDisplay(void);
void AIRPAGE_ReadDisplay(void);
void AIRPAGE_RestoreRect(uint16_t sx, uint16_t sy,
                         uint16_t width, uint16_t height);
void TESTLASERPAGE_ReadDisplay(void);
void FOCUSPAGE_ReadDisplay(void);
void LENSETUPPAGE_ReadDisplay(void);
void THICKNESSPAGE_ReadDisplay(void);

void HOMEPAGE_RestoreRect(uint16_t sx, uint16_t sy,
                          uint16_t width, uint16_t height);
void ORIGINPAGE_RestoreRect(uint16_t sx, uint16_t sy,
                            uint16_t width, uint16_t height);

void MAINPAGE_RestoreRect(uint16_t sx, uint16_t sy,
                          uint16_t width, uint16_t height);

void MAINPAGE_DrawConnectionStatus(uint8_t state);
void MAINPAGE_DrawBottomStatus(uint8_t state);

void JOGPAGE_ReadDisplay(void);
void JOGPAGE_DrawArrowLabel(uint8_t arrow);
void JOGPAGE_RestoreRect(uint16_t sx, uint16_t sy,
                         uint16_t width, uint16_t height);
void TESTLASERPAGE_RestoreRect(uint16_t sx, uint16_t sy,
                               uint16_t width, uint16_t height);

void CUSTOM_DrawBitmap(uint16_t sx, uint16_t sy,
                       uint16_t width, uint16_t height,
                       uint32_t address);
/* Restore a sub-rectangle from an RGB565 bitmap stored in SPI flash.
 * Destination coordinates are screen coordinates; source coordinates are
 * local to the original bitmap. */
void CUSTOM_RestoreBitmapRect(uint16_t sx, uint16_t sy,
                              uint16_t width, uint16_t height,
                              uint32_t address, uint16_t sourceWidth,
                              uint16_t sourceX, uint16_t sourceY);


#endif
