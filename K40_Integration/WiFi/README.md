# K40 Wi-Fi integration plan

This directory is reserved for the future K40-native MKS ESP8266 integration. The current checkpoint contains only the original MCU-side sources under `LegacySource/`; none of them are compiled or started by the K40 firmware.

CP38 naming correction: the existing FluidNC HAL API now uses `USART3_*` names because it physically configures USART3 on PB10/PB11. The ESP link remains physical USART1 on PA9/PA10 and is not yet initialized or added to the active build manifest.

Planned K40-native modules:

- ESP packet protocol and USART1 transport (PA9/PA10), separated from the FluidNC controller UART.
- STA/AP setup, connection state, SSID/password and IP reporting.
- SD file listing/transfer using the already-mounted K40 FatFs volume; no Wi-Fi-side remount.
- Optional raw TCP-to-FluidNC bridge for LightBurn, initially disabled and explicitly enabled in settings.
- K40-native Wi-Fi settings UI.

Safety and architecture rules:

1. USART3 has one RX owner/arbiter. The TFT controller monitor and a future TCP client must not independently consume controller responses.
2. The Wi-Fi ESP packet protocol and the TCP serial bridge are separate data paths.
3. Legacy `ESP_TYPE_GCODE` must be rejected; it must never call the old Marlin `wifi_gcode_exec()` path.
4. The bridge forwards raw GRBL/FluidNC serial data only when enabled by the user. It does not reinterpret it as Marlin commands.
5. Wi-Fi file operations reuse the K40 FatFs mount and do not remount or replace the active volume.
6. No ESP firmware update is attempted automatically. First identify the installed ESP firmware and review the candidate image.
