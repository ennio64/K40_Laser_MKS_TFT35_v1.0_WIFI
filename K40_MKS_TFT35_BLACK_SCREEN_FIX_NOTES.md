# Checkpoint 18 - MKS TFT35 black-screen LCD bus address fix

## Source finding

The K40 renderer's `K40_MKS_LCD_SetWindow()` and `K40_MKS_LCD_BeginWrite()` delegate to `User/others/ili9320.c` (`ili9320_SetWindows()` and `LCD_WriteRAM_Prepare()`). That MKS driver uses `LCD_BASE = 0x60000000 | 0x0003FFFE` (FSMC NE1/A17).

However, `K40_Integration/User/Hal/lcd.h` previously defined `K40_LCD` as `0x6C00007E` (FSMC NE4/A6). Consequently, K40 sent window/GRAM commands to the MKS driver's NE1 register window but wrote pixel data through a different NE4 window. This is a concrete bus-address mismatch capable of leaving the panel black.

## Change

Changed the K40-mode `LCD_BASE` to `0x6003FFFE`, matching `ili9320.c`. Non-K40 definitions are unchanged. No GPIO, UART, controller-board pin, or SPI-flash address was changed.

## Validation status

- Archive/source consistency: checked.
- STM32F407 target compile: not run in this environment.
- Hardware LCD/touch test: required.
- This fix addresses the identified LCD window mismatch; it does not claim that firmware is fully validated on hardware.
