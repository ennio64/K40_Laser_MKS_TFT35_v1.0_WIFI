# K40 / MKS TFT35 V1.0 – checkpoint 5 (SPI Flash adapter)

## Implemented in this checkpoint

- Added a K40-mode W25Qxx adapter backed by the MKS board's existing `SPI_FLASH_*` driver.
- Reuses the MKS SPI1 peripheral and DMA initialized by the stock MKS startup; the adapter does not reinitialize SPI1.
- Explicitly deselects the ADS7843 touch controller (PC4) before flash access and leaves W25Q64 CS (PB9) inactive between transactions.
- Implements bounded reads, page-boundary-safe writes, write read-back verification, sector erase, and 64-KiB block erase as sixteen 4-KiB sector erases.
- Disables bulk erase intentionally to protect the bitmap/font/settings regions.
- Adds `K40_Integration/User/Hal/w25qxx.c` to `source-files.txt`. The MKS default build compiles an empty translation unit unless `K40_GRBL_MODE` is defined; the K40 adapter is only active in that mode.

## Validation performed

- Clang host syntax-only compile passed with `K40_GRBL_MODE` enabled.
- Clang host syntax-only compile passed with `K40_GRBL_MODE` disabled.
- Manifest entry checked against the source path.

## Not validated / remaining

- No STM32F407 target link or hardware SPI test was performed.
- The complete K40 application is not yet connected to MKS `main()`; this checkpoint is not a flashable firmware.
- SPI1 arbitration still requires bench verification with simultaneous touch and flash activity.
- MKS `SPI_FLASH_BufferRead()` uses the existing HAL DMA receive path for reads of 33 bytes or more; DMA completion/error behavior must be tested on the board.
