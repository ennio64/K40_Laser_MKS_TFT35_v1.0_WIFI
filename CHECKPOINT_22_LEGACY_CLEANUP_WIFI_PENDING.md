# Checkpoint 22 — K40 legacy cleanup, Wi-Fi pending

Base: `K40_MKS_TFT35_CHECKPOINT_21_TOUCH_CALIBRATION_RESTORED.zip`

The original 203-entry manifest is preserved as `source-files-mks-legacy.txt`; the K40-only build uses `source-files.txt` (113 entries).

## K40 target cleanup

- The K40 branch of `Src/main.cpp` now includes only the shared MKS setup APIs it uses: board configuration, touch-bound setup, LCD/GUI, window IDs, and the existing MKS backlight alias.
- The MKS TFT35 V1.0 backlight mapping remains the stock `PA1` mapping (`PAout(1)`). No pin or peripheral mapping was changed.
- The legacy Marlin `SysTick_Handler_User()` body is disabled in K40 mode. The required hook remains as an empty function because `stm32f4xx_it.c` calls it; K40 continues to use the HAL tick timebase.
- Printer/reprint/temperature/filament/power-loss helper routines after `Error_Handler()` are excluded from the K40 build.
- The legacy MKS USART2 printer/G-code transport sources were removed from `source-files.txt`.
- `mks_cfg.cpp` has a K40-specific branch that exports only the shared `gCfgItems` object; legacy printer/EEPROM/Wi-Fi configuration initialization is not compiled for K40.
- The ADS7843 event adapter no longer checks the legacy Marlin console flag in K40 mode; the stock console behavior remains in the non-K40 branch. Added the standard-library declaration for `abs()` used by the touch filter.
- Legacy MKS printer UI, old SD browser helpers, preview/picture manager, QR encoder, multilingual/font assets, legacy touch-calibration UI, and old Wi-Fi module/UI sources were removed from the active K40 source manifest. Their source files remain in the project tree for reference and future porting.
- `User/ui/id_manage.c`, MKS touch, LCD, board configuration and shared display/touch dependencies remain in the target manifest.

## Wi-Fi status

Wi-Fi is intentionally pending and not initialized or serviced by the K40 target. The original `wifi_module.cpp`, `wifi_upload.cpp`, Wi-Fi UI, QR encoder and headers are retained in the source tree but excluded from the active K40 build manifest. No ESP firmware, Wi-Fi protocol, USART1 configuration, SD upload handling, or TCP bridge behavior was changed.

## Preserved

- Checkpoint 21 touch calibration and W25Q64 persistence implementation.
- ADS7843 touch driver, SPI1, LCD/FSMC, W25Q64 driver, SDIO/FatFs, USART3/FluidNC transport, bootloader and `0xC000` application offset.
- K40 application scenes, menus, jobs, assets and settings.

## Checks performed

- `source-files.txt` was reduced from 203 to 113 entries and contains no legacy `User/uart_model` or `User/ui/draw_*` translation units.
- All manifest file entries resolve; `./Src/pio/` is a directory entry used by the project.
- Preprocessor directive nesting in `Src/main.cpp` is balanced.
- Host GCC `-fsyntax-only` passed for `Src/main.cpp`, `User/others/mks_cfg.cpp`, `User/others/mks_touch_screen.c`, and `User/ui/id_manage.c` with the K40 defines and project include paths. Existing macro-redefinition warnings remain.
- No PlatformIO/ARM target build was available here. This is a source checkpoint, not a verified flash-ready firmware image.
