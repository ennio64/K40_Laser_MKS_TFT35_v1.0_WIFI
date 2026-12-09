# CP33 — Final conservative legacy-header cleanup

Baseline: CP32 (installed/tested by the user).

## Changes

Physically removed 22 unused STM32F4 Standard Peripheral Library headers from `Drivers/libstmf4/include`. Each removed header was checked against all project files and had no `#include` reference. The 8 referenced headers in that directory were retained.

No C/C++ translation unit, manifest entry, build flag, linker setting, hardware driver, pin assignment, UART, LCD, touch/calibration code, FatFs configuration, bitmap, SPI Flash address, Wi-Fi legacy source, or bootloader setting was changed.

## Retained deliberately

- All files in `source-files.txt` and all active dependencies.
- CMSIS, STM32 HAL, GUI, FatFs and USB Host vendor headers, including headers that are conditionally included by vendor code.
- `K40_Integration/WiFi/LegacySource` for future K40-native Wi-Fi work.
- Historical checkpoint and porting notes.
- `platformio.ini`, `configure-build.py`, `encrypt-firmware.py`, and the source manifest.

## Verification performed

- Confirmed all 22 deleted headers had zero direct include directives in the complete project tree.
- Confirmed all 114 manifest entries exist.
- Confirmed the deleted header names are absent from all remaining include directives.
- Confirmed Wi-Fi legacy sources remain outside the source manifest.

## Limitation

This archive has not been compiled with the target ARM PlatformIO toolchain in this environment. CP33 is therefore a source cleanup candidate, not a newly hardware-validated checkpoint. The user's successful CP31 and CP32 tests remain the last confirmed hardware validation; CP26 remains the independently known-good rollback baseline.
