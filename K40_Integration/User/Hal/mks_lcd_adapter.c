/* MKS TFT35 V1.0 LCD adapter for the K40 renderer.
 * The MKS startup owns FSMC, GPIO, reset, backlight and controller init.
 * This file only delegates window/GRAM operations to the existing driver.
 */
#include "ili9320.h"
#include <stdint.h>

void K40_MKS_LCD_SetWindow(uint16_t sx, uint16_t sy,
                           uint16_t ex, uint16_t ey)
{
  /* MKS TFT35 V1.0 panel is 480x320. Coordinates are inclusive here;
   * ili9320_SetWindows expects origin plus width/height.
   */
  if (sx > ex || sy > ey || ex >= 480U || ey >= 320U)
    return;

  ili9320_SetWindows((u16)sx, (u16)sy,
                     (u16)(ex - sx + 1U), (u16)(ey - sy + 1U));
}

void K40_MKS_LCD_BeginWrite(void)
{
  LCD_WriteRAM_Prepare();
}
