# Checkpoint 23 — K40 clean firmware base

## Purpose

Checkpoint 23 is the K40-only source baseline for MKS TFT35 V1.0. The active firmware build no longer depends on the original Marlin/3D-printer source directories, printer UART parser, printer UI, old SD browser, multilingual/font subsystem, or old Wi-Fi runtime.

Wi-Fi has **not** been integrated. Original MCU-side Wi-Fi/ESP sources and selected legacy Wi-Fi UI files are preserved under `K40_Integration/WiFi/LegacySource/`, outside the active source manifest.

## Structural changes

- Rewrote `Src/main.cpp` as a K40-only entry point. Preserved HAL/system clock startup, peripheral initialization order, bootloader vector offset `0xC000`, MKS backlight control, touch-bound setup, `K40_AppInit()` and `K40_AppTask()` loop. Removed the old Marlin startup, print loop, printer state handlers, temperature/filament/power-loss logic and Wi-Fi scheduler.
- Moved the shared MKS LCD driver, touch driver and minimal display/touch configuration into `K40_Integration/User/Hal/MKS/`.
- Moved the window-ID manager into `K40_Integration/User/API/UI/`.
- Reduced `mks_cfg.h/.cpp` to the six shared display/touch fields actually used by the K40 startup and MKS LCD driver. Printer, Marlin, Wi-Fi, EEPROM and multilingual settings are no longer part of the active configuration object.
- Removed the old `User/others`, `User/ui` and `User/uart_model` source trees. Removed unused legacy `Inc/ui.h`, `Inc/Eeprom.h` and `Inc/SdFat.h` headers.
- Removed the obsolete IAR `EWARM` project workspace and the old MKS source manifest.
- Removed the unconditional Wi-Fi header dependency from `Src/usart.c`; USART1/USART3 peripheral setup and pin mappings were not changed.
- Removed legacy include paths from `configure-build.py` and its obsolete IAR project-export code.
- Replaced the old SPI-flash-backed `mycc936.c` converter with FatFs' standard `cc936.c`, retaining the configured CP936 code page without the old picture/font-manager dependency.
- Added an explicit declaration for `SysTick_Handler_User()` used by the generated interrupt handler.
- Fixed K40 W25Qxx header resolution by including `Hal/w25qxx.h` explicitly, avoiding collision with the unrelated MKS legacy driver header of the same name.

## Wi-Fi preservation

Preserved outside the build:

- `K40_Integration/WiFi/LegacySource/ESP_Module/wifi_module.cpp/.h`
- `K40_Integration/WiFi/LegacySource/ESP_Module/wifi_upload.cpp/.h`
- Selected old Wi-Fi/file-transfer UI source and headers under `Legacy_UI/`

The preserved sources are reference material only. They remain tightly coupled to Marlin state, legacy UI and old SD handling. They must not be added to `source-files.txt` or called from the K40 runtime without a dedicated port.

## Hardware and behavior preserved

- MKS TFT35 V1.0 / STM32F407VET6 target.
- LCD FSMC path, MKS LCD controller driver and touch driver.
- ADS7843 touch hardware and existing calibration/persistence implementation. No calibration coefficients, W25Q64 records, touch inversion or touch coordinate transforms were changed.
- SPI1/W25Q64 driver, SDIO/FatFs, existing K40 application and scene/menu sources.
- USART3 FluidNC/GRBL transport and USART1 physical pins reserved for the future Wi-Fi module.
- Application offset and vector-table offset `0xC000`; bootloader/encryption flow unchanged.

## Verification performed

- All 112 translation units listed in `source-files.txt` preprocess successfully with `K40_GRBL_MODE` and the project target defines.
- Host GCC/G++ syntax-only checks passed for all 112 active translation units (103 C/C++ files plus the remaining entries as listed in the manifest; no syntax failures).
- All source-manifest paths resolve.
- No active manifest entries point to the removed Marlin directories or the Wi-Fi legacy quarantine.
- `Src/main.cpp` is now a short K40-only entry point; the K40 shared MKS configuration no longer contains printer settings.

## Build limitation

PlatformIO and the ARM embedded toolchain (`arm-none-eabi-gcc`) are not installed in this environment. Therefore this checkpoint has **not** been built, linked or packaged into a flashable `mkstft35.bin` here. The host syntax checks do not replace a full ARM/PlatformIO build. Run `pio run -e MKS_TFT35` on the Windows development machine before flashing.

## Next phase

Use this checkpoint as the clean base for the MKS ESP Wi-Fi port. Implement the ESP packet transport, SD file service and optional raw TCP-to-FluidNC bridge as separate K40 modules. Keep the bridge disabled by default and reject legacy `ESP_TYPE_GCODE` handling.
