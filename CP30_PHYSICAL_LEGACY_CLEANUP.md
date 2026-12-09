# CP30 — Physical legacy source cleanup

Base: CP29_MKS_BOOT_BRANDING_FIX.
Target: MKS TFT35 V1.0 / STM32F407VET6, K40-only application.

## Scope of this cleanup

- Removed the unused duplicate FatFs implementation under `K40_Integration/User/Fatfs`; retained `myfatfs.c/.h`, which mounts the active Middleware FatFs volume.
- Removed obsolete K40-side STM32F1 peripheral drivers for LCD, SD, SPI, software SPI, USART and XPT2046. Retained the MKS F407 LCD/touch drivers, adapters, USART3 controller driver, delay shim and W25Q64 adapter.
- Removed unused duplicate MKS drivers/demos for the legacy LCD, EEPROM, test menu and W25QXX implementation. Retained `spi_flash.c`, `spi_flash.h` and `sys.h`, which are used by the current MKS flash path and compatibility layer.
- Pruned unused STM32F4 Standard Peripheral Library C implementations; only the six implementations listed in the build manifest remain in `Drivers/libstmf4/source`.
- Removed the obsolete CP936 converter; the active FatFs build uses SBCS code page 437.
- Removed the alternate IAR startup, obsolete IAR/GCC library build projects, stale BIQU PlatformIO reference configuration and two `.BAK` source snapshots.
- Removed the unused BIQU startup title bitmap, its loader entry and its address definitions. Both startup screens use the MKS title asset.
- Removed the original BIQU/F1 startup branch from `K40_Integration/User/main.c` and the dormant F1/TIM4/XPT2046 branches from the active K40 support files. The MKS affine touch-calibration implementation remains in place.
- Converted the `Src/pio` manifest directory entry into explicit startup and syscall source entries, so source discovery is controlled file-by-file.

## Preserved intentionally

- `K40_Integration/WiFi/LegacySource`: retained unchanged and excluded from the build manifest for the future Wi-Fi port/bridge work.
- MKS board startup, LCD/FSMC, ADS7843 touch, W25Q64/SPI1, SDIO/FatFs, USART3 controller transport, USB host and the linked MKS GUI library.
- K40 menu/job/material-test code, assets, settings persistence and the existing MKS affine touch calibration.

## Static checks

- Build manifest: 114 entries, zero missing paths.
- No unmanifested `.c` files remain.
- The only unmanifested `.cpp` files are the seven preserved Wi-Fi legacy source files.
- Host GCC syntax checks: 110 C translation units passed; `Src/pio/syscalls.c` passed with a host-only `caddr_t` compatibility typedef; both C++ translation units passed.
- The host environment does not contain PlatformIO or `arm-none-eabi-gcc`; therefore this archive has **not** been given a full ARM/PlatformIO build or hardware test. The first validation must be a clean PlatformIO build on the user's Windows toolchain.

## Hardware/build invariants

No changes were made to `Src/main.cpp`, the MKS hardware initialization sequence, GPIO pin mappings, UART assignments/baud rates, linker script, bootloader offset (`0xC000`), application vector offset, touch coordinate transform, W25Q64 address map, or controller protocol.
