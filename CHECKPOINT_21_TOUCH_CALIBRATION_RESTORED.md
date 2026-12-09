# Checkpoint 21 — K40 touch calibration restoration

Base: `K40_MKS_TFT35_CHECKPOINT_20_TOUCH_Y_INVERSION_FIX.zip`

## Changes

- Restored the K40 three-target calibration flow in `K40_Integration/User/API/UI/touch_process.c`.
- Calibration captures the coordinates already normalized by the MKS ADS7843 adapter. The adapter's verified Y inversion remains unchanged and is applied only once.
- Re-enabled the seven-coefficient affine transform for K40 runtime touch coordinates. Before a calibration exists, identity coordinates are used.
- Added a center-target verification step; a failed verification repeats the three-point procedure.
- Extended W25Q64 settings record at `0x4A0000` to version 2, adding seven signed calibration coefficients and including them in the existing CRC/readback verification.
- Kept version-1 W25Q64 records readable. Version-1 settings load with identity touch mapping and are upgraded to version 2 on the next successful save.
- Guarded the legacy `printer_init()` call out of the K40 build. The original non-K40 build retains it.

## Not changed

- ADS7843 driver, SPI1, touch pins, LCD/FSMC, UART/FluidNC, SDIO/FatFs, W25Q64 driver, bootloader, linker offset, and application startup offset.
- The legacy MKS 3D source files are retained in this checkpoint. Their source-level dependency graph has not yet been proven safe for bulk removal; the first cleanup action is to skip the 3D printer runtime initializer in K40 mode.

## Verification performed

- Host GCC `-fsyntax-only` passed for the modified `touch_process.c` and `flashStore.c` using the K40 HAL include path.
- Structural checks passed for balanced braces and preprocessor conditionals.
- No full PlatformIO/ARM firmware build was performed in this environment. The package is a source checkpoint, not a verified flash-ready firmware image.
- Hardware verification still required: run calibration, verify all three targets and center, reboot, and confirm calibration/settings persist.
