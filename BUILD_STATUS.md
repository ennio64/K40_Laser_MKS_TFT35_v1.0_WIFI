# MKS TFT35 V1.0 / K40 integration — CP33 source cleanup

Current source package: CP33, derived from CP32. The user has confirmed CP31 installed and working; CP32 was supplied for user validation. CP33 removes only 22 unreferenced STM32F4 Standard Peripheral Library headers.

See `CP33_FINAL_CLEANUP_AUDIT.md` for exact changes and verification limits.

The active target remains MKS TFT35 V1.0 / STM32F407VET6, application offset `0xC000`, USART3 for FluidNC/GRBL, and USART1 reserved for Wi-Fi. No hardware, linker, bootloader, touch calibration, LCD, UART, FatFs, or active source-manifest settings were changed in CP33.

The Wi-Fi MCU-side legacy sources remain quarantined under `K40_Integration/WiFi/LegacySource/` and excluded from `source-files.txt`.

CP33 has not yet been built with the target ARM PlatformIO toolchain or tested on hardware.


## CP34 — BYTE.FON embedded

CP34 embeds the original 7,488-byte BYTE.FON payload in internal firmware Flash and removes the external SD/W25Q64 font dependency from both the GUI renderer and Material Test glyph generation. The W25Q64 asset updater continues to handle BMP and G-code assets; SPI asset accounting now counts BMP only.

See `CP34_BYTE_FONT_IN_FIRMWARE_AUDIT.md` for changes and verification limits. Static payload/source checks passed. The target ARM PlatformIO build was not run because the PlatformIO CLI and ARM toolchain are unavailable in the environment; no final firmware size or linker memory report is claimed. Hardware testing has not been performed.
