# MKS Wi-Fi legacy source quarantine

The files in this directory are preserved from the original MKS TFT35 Marlin firmware for future protocol/ESP porting reference only.

They are intentionally **not listed in `source-files.txt`**, are not included by the K40 application, and must not be called by the K40 runtime.

- `ESP_Module/`: original MCU-side ESP protocol, Wi-Fi state machine and firmware updater sources.
- `Legacy_UI/`: old Marlin Wi-Fi/file-transfer UI screens retained only as visual/reference material.

These sources are tightly coupled to the old Marlin printer state, UI, SD handlers and G-code execution path. They are not safe to compile or enable in the K40 firmware without a dedicated port.

K40 Wi-Fi implementation must use USART1 (PA9/PA10) for the MKS ESP module, the K40 FatFs mount without remounting the volume, and a separate raw TCP-to-FluidNC bridge with a single owner/arbiter for USART3. Legacy `ESP_TYPE_GCODE` handling must never reach the old Marlin G-code executor.
