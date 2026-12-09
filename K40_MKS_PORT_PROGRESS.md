# K40 on MKS TFT35 V1.0 — integration checkpoint

This is a SOURCE checkpoint, not a flashable firmware image.

## Additional work in this checkpoint
- `K40_Integration/User/os_timer.c`: under `K40_GRBL_MODE`, K40's 10 ms timebase now derives from the existing STM32F4 HAL tick (`HAL_GetTick()/10`). It does not configure TIM4 or install a TIM4 ISR, avoiding a collision with the MKS board firmware.
- `K40_Integration/User/Menu/menu.c`: the legacy K40 touch-state sampling is moved into the cooperative loop at 10 ms cadence for the K40 build. This is only the scheduler-side change; `XPT2046_Read_Pen()` still needs replacement by an ADS7843/MKS touch adapter before enabling the K40 UI.
- `K40_Integration/User/Hal/usart_mks_f4.c` and the conditional USART3 vector routing are retained from the preceding checkpoint. The F4 transport source uses USART3 PB10/PB11 and the K40 USART API names for source compatibility.

## Remaining blockers before a flashable `mkstft35.bin`
1. Complete validation of the K40 touch bridge against the MKS ADS7843 event API and the TFT35 calibration/orientation.
2. Adapt K40 LCD drawing and DMA/asset streaming to the MKS FSMC LCD and shared SPI1/W25Q64 driver; the current K40 low-level routines are not yet safe to run on the MKS board.
3. Refactor K40 `Hardware_Config()` / `main()` into application init/task functions and call them from the MKS startup and main loop while preserving MKS bootloader, vector offset `0xC000`, SD update path and Wi-Fi.
4. Add only the compatible K40 application sources to `source-files.txt`, resolve remaining STM32F1 dependencies, and complete a full PlatformIO ARM build.
5. Verify the generated ELF/BIN and MKS SD encryption output.

## Validation
- The F4 branch of `os_timer.c` passes a host GCC syntax compile with `-Wall -Wextra -Werror` and a minimal HAL tick declaration.
- This is not a substitute for the STM32F407 target build. No target compiler is available in this execution environment, so no claim of firmware build success is made.


## Touch bridge checkpoint
- Added `K40_Integration/User/Hal/mks_touch_adapter.c/.h`: the K40 cooperative loop can poll the existing MKS `getTouchEvent()` API and expose press state plus 480x320 coordinates.
- Updated the MKS touch event producer to convert stable raw ADS7843 samples through the board's TFT35 `_AD2X/_AD2Y` calibration functions before returning events.
- Updated K40 `touch_process.c` so `K40_GRBL_MODE` uses the MKS adapter instead of XPT2046 for coordinate reads and pen state. The BIQU XPT2046 path remains unchanged when the K40 mode macro is absent. The BIQU calibration screen is bypassed in MKS mode because the MKS driver owns calibration.
- Added the adapter C file to `source-files.txt`; it is inert until K40 app sources are connected and `K40_GRBL_MODE` is selected.
- This is source-level integration only. The board touch calibration/orientation still needs on-device validation, and the complete K40 firmware is not yet buildable/flashable.


## Checkpoint 4 — MKS SPI Flash to FSMC LCD renderer backend (2026-12-08)

Changed `K40_Integration/User/API/UI/ui_draw.c`:
- Added a `K40_GRBL_MODE` backend that reads RGB565 pixels through the existing MKS `SPI_FLASH_BufferRead()` API.
- Uses bounded 256-pixel (512-byte) chunks, then writes RGB565 words to the MKS FSMC LCD RAM address.
- The K40 branch no longer touches STM32F1 `DMA1_Channel2`, direct SPI1 CR1/CR2, or the BIQU SPI flash bit-bang path.
- `LCD_DMA_Config()` is intentionally a no-op in this branch; MKS owns SPI1 and its DMA2 stream configuration.
- Keeps the original BIQU path under `#else`, unchanged.

Important integration constraints:
- This is a renderer backend source change, not a complete LCD port or target build.
- The MKS main still initializes the LCD via its own `GUI_Init()`; K40 must reuse that initialized panel and must not call BIQU `LCD_Init()` / reconfigure FSMC.
- The renderer source is not yet part of `source-files.txt`; K40 application integration remains disabled.
- The complete K40 translation unit still includes STM32F1-era headers and additional F1-specific code. A full STM32F407 compile and runtime display test remain required.
- `SPI_FLASH_BufferRead()` on MKS uses SPI1 and DMA2 Stream0; this implementation is synchronous and must only be called from the cooperative UI task, not an ISR.


## Checkpoint 4 — MKS FSMC LCD adapter

- Added `K40_Integration/User/Hal/mks_lcd_adapter.c`; it delegates address-window setup and GRAM-start to the existing MKS LCD driver (`LCD_Set_Window`, `LCD_WriteRAM_Prepare`).
- K40 `GUI.c` now uses the adapter for window programming and GRAM start in `K40_GRBL_MODE`; the original BIQU command sequence remains under the non-MKS branch.
- K40 `ui_draw.c` uses the same controller-aware GRAM-start helper for direct flash-to-LCD rendering. Pixel streaming remains synchronous and writes RGB565 to the MKS FSMC RAM port.
- The adapter deliberately does not call `LCD_Init()` or configure GPIO/FSMC/reset/backlight. The K40 legacy `Hal/lcd.c` must remain excluded from the MKS build.
- Important integration gate: the MKS startup must have initialized `lcddev` (controller ID, window commands and GRAM command) before the K40 renderer is entered. This still needs confirmation in the final K40-mode startup branch.


## Checkpoint 6 — K40 application connected to MKS startup (2026-12-08)

- Activated `K40_GRBL_MODE` in the MKS PlatformIO target and added the K40 application modules to the source manifest.
- Refactored the K40 startup into `K40_AppInit()` and `K40_AppTask()`. The MKS `Src/main.cpp` remains the only `main()` and transfers the foreground loop to K40 after MKS startup; the original BIQU standalone entry point is retained only in the non-MKS branch.
- K40 mode skips the Marlin USART3 initialization and 3D-printer UI loop. The K40 F4 transport owns USART3 PB10/PB11; USART1/Wi-Fi is not reconfigured.
- Added an STM32F4 compatibility header and a HAL-tick delay shim. F1-only LCD/SPI/software-SPI/XPT2046/SD/USART implementations are excluded from the MKS source manifest.
- Connected K40 touch to the MKS ADS7843 `getTouchEvent()` API and K40 LCD drawing to the MKS FSMC LCD adapter.
- Ported K40 settings/material defaults to a versioned CRC/readback record in W25Q64 sector `0x4A0000`; K40 mode no longer calls STM32F1 internal-flash programming routines.
- Changed K40-mode FatFs drive registration so SD is `0:` (the K40 asset/job path convention); stock MKS drive order is preserved in non-K40 mode.
- Host syntax verification: all K40 C files in the manifest passed GCC `-fsyntax-only`; MKS `Src/main.cpp` and `MKS_USART2_IT.cpp` passed G++ `-fsyntax-only` with the project's permissive C++ setting. Vendor header redefinition warnings remain.

**Still not a firmware build:** PlatformIO and `arm-none-eabi-gcc` are unavailable in this environment. Target linking, post-build encryption, memory usage and all on-device tests remain pending. No `mkstft35.bin` has been generated or verified.
