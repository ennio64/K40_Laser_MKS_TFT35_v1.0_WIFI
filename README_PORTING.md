# K40 on MKS TFT35 V1.0 — VS Code / PlatformIO workspace

## Hardware and boot constraints

- Target: MKS TFT35 V1.0, STM32F407VET6, 480×320.
- Keep the MKS bootloader, startup, HAL, linker and SD update mechanism.
- Application offset and vector table: `0xC000`.
- Controller serial: USART3 PB10/PB11. USART1 PA9/PA10 remains reserved for Wi-Fi.
- LCD/FSMC, SPI1/W25Q64 and ADS7843 stay under the MKS board initialization; K40 code uses adapters and does not reconfigure those peripherals.

## Build on Windows

1. Extract the archive.
2. Open the `K40_MKS_TFT35_VSCODE_TEST` folder in Visual Studio Code.
3. Ensure the PlatformIO extension and the STM32 platform/toolchain are installed.
4. Run the PlatformIO environment `MKS_TFT35`, or execute `build_k40_mks.bat` from this folder.
5. If the build succeeds, inspect `.pio/build/MKS_TFT35/mkstft35.bin`. The post-build script writes the MKS SD-update encrypted image at that path.

## Current source integration state

- `K40_GRBL_MODE` is enabled for the MKS target.
- K40 sources are listed in `source-files.txt` and linked to the MKS startup through `K40_AppInit()` / `K40_AppTask()`.
- K40 settings/material defaults use a versioned CRC/readback record in W25Q64 sector `0x4A0000`, not STM32 internal flash.
- In K40 mode the SD card is registered as logical drive `0:` to match the K40 asset/job paths.
- Host syntax checks passed for the K40 C sources, MKS `Src/main.cpp`, the USART3 ISR bridge and the modified FatFs/settings sources.

**Important:** this is still a source checkpoint. A full ARM PlatformIO build, target linking, MKS encryption output verification and hardware testing have not been completed. Do not flash any image until those checks pass. This archive does not contain a verified `mkstft35.bin`.
