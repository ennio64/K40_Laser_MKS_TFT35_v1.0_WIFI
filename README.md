# MKS TFT35 V1.0 — K40 Laser Firmware

This repository snapshot is the K40-only firmware source baseline for the MKS TFT35 V1.0 (STM32F407VET6).

- Current baseline: **Checkpoint 23 — K40 clean firmware base** (`CHECKPOINT_23_K40_CLEAN_BASE.md`).
- Active application: FluidNC / GRBL K40 UI and controller transport.
- Legacy Marlin/3D-printer source directories have been removed from the active project.
- MKS ESP Wi-Fi sources are preserved outside the build under `K40_Integration/WiFi/LegacySource/`; Wi-Fi is not yet enabled or integrated.
- This is a source archive, not a flashable firmware binary. A full ARM/PlatformIO build and hardware validation are still required.

## Build

Use Visual Studio Code with PlatformIO on the Windows development machine:

```text
pio run -e MKS_TFT35
```

The build retains the existing MKS bootloader and application offset `0xC000`. Do not replace the bootloader or change the encryption/update flow as part of the K40 application port.

For the detailed change log, preserved hardware boundaries, verification results and Wi-Fi porting rules, see `CHECKPOINT_23_K40_CLEAN_BASE.md` and `K40_Integration/WiFi/README.md`.

## Original MKS project notices

This project contains STM32 HAL, CMSIS, FatFs, USB Host and MKS TFT35-derived components. Their original license notices remain with the relevant source files.
