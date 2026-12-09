# CP37 — ESP automatic-update boot discovery

## Implemented in this checkpoint

- Added `BootUpdate/esp_update_boot.[ch]`, a K40-native FatFs preflight for the three Makerbase update filenames.
- Preserves Makerbase priority and one-candidate-per-boot behavior:
  1. `MksWifi.bin` → `MKS_WIFI_CUR`
  2. `MksWifi_Web.bin` → `MKS_WIFI_CUR`
  3. `MksWifi_WebView.bin` → `MKS_WEB_CONTROL_CUR`
- Reuses `mountSDCard()` (which is idempotent in K40); does not remount or replace the active FatFs object.
- Reads the complete candidate in bounded 512-byte chunks and calculates CRC-32/ISO-HDLC, rejecting empty, unreadable, or close-failing files.
- Provides `ESP_UpdateBootCommitSuccess()`. It may only be called by a future flash orchestrator after the ESP operation and image verification succeed. It checks the source file size again and renames it to the Makerbase marker only then.
- The source is deliberately excluded from `source-files.txt`; no boot-time flash is enabled by this checkpoint.

## Important limits / HOLD

The CRC is a stable file fingerprint, not an authenticity signature and not proof that the image matches the ESP flash layout. The module does not erase, program, reset, strap, or communicate with the ESP. It is not yet called from `K40_AppInit()`.

The actual Makerbase `wifi_init()` checks the three files in the same order, waits 2 seconds, checks that at least 20 bytes are available in the ESP RX FIFO, calls `wifi_upload(type)`, and renames the source only when `wifi_upload()` returns success. The legacy uploader owns UART configuration, reset/boot GPIO timing, SLIP transfer, and the ESP flash addresses. Those hardware actions remain held pending board-level pin confirmation and an exclusive USART1 transport owner.

K40 controller traffic remains on USART3 PB10/PB11. The K40 FluidNC controller HAL API is now named `USART3_*`, matching its physical implementation on PB10/PB11. It must not be confused with physical USART1. The ESP link identified by the schematic/Makerbase source is physical USART1 PA9/PA10.

## Host test

```sh
gcc -std=c11 -Wall -Wextra -Werror \
  -I K40_Integration/WiFi/Tests/stubs \
  -I K40_Integration/WiFi/BootUpdate \
  K40_Integration/WiFi/BootUpdate/esp_update_boot.c \
  K40_Integration/WiFi/Tests/test_esp_update_boot.c \
  -o test_esp_update_boot
./test_esp_update_boot
```

This tests candidate discovery, CRC, and success-marker rename with a fake FatFs backend. It is not a target build or hardware test.
