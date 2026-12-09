# K40 Wi-Fi integration — CP35 engineering checkpoint

## Scope
This checkpoint adds isolated, host-testable protocol primitives only. It does **not** enable Wi-Fi at boot, take ownership of USART1, alter USART3/FluidNC, mount/unmount FatFs, or invoke the Makerbase C++/Marlin application layer.

## Source comparison
The following four files in `LegacySource/ESP_Module` are byte-for-byte identical to the Makerbase repository files (`User/others`):
- `wifi_module.cpp` (98,974 bytes)
- `wifi_module.h` (3,956 bytes)
- `wifi_upload.cpp` (22,729 bytes)
- `wifi_upload.h` (912 bytes)

SHA-256 equality was checked for each pair. The legacy copies remain excluded from `source-files.txt`.

## Hardware facts confirmed in Makerbase source
- Application UART is `USART1`, TX `PA9`, RX `PA10`.
- Normal application baud is selected as `115200` (`MX_USART1_UART_Init(3)`).
- Upload baud selection is `1958400` (`MX_USART1_UART_Init(5)`).
- Reset is `PA8`, via `WIFI_RESET()` / `WIFI_SET()` in `wifi_module.h`.
- The upload routine explicitly drives `PC7` low for update boot selection and high for normal boot selection, then returns PC7 to input mode.
- The Makerbase HAL branch defines `WIFI_IO1_SET/RESET` on `PC6`. This is a separate handshake signal from PC7.

Important caution: `Inc/main.h` contains duplicate/contradictory legacy definitions (`WIFI_RST` on PG2 and PA8; `WIFI_IO0` on PA1), and the upload code's actual boot strap is direct PC7 manipulation. `Src/gpio.c` has the old WIFI IO0/RESET initialization commented out. Do not use the stale `WIFI_IO0_Pin`/`WIFI_RST_Pin` aliases as proof of the physical boot wiring. The Makerbase implementation is the strongest source evidence, but board-level electrical validation remains required before enabling flashing.

## New isolated primitives
- `Core/wifi_protocol.[ch]`: streaming parser and encoder for the Makerbase `A5 TYPE LEN_LO LEN_HI DATA FC` frame.
- `Firmware/wifi_slip.[ch]`: bounded SLIP encoder/decoder primitives for ROM bootloader transport.

Both modules are deliberately absent from `source-files.txt` in this checkpoint: no active firmware behavior changes until the UART ownership, PC6 handshake polarity, PC7 strap, FatFs path, and timeout policy are reviewed and integrated. This avoids silently enabling a partially verified Wi-Fi path.

## Explicitly not implemented/enabled yet
- No Wi-Fi manager or boot-time initialization.
- No ESP flash write orchestration or firmware image selection.
- No SD file transfer service.
- No TCP bridge to FluidNC.
- No UI settings.
- No automatic ESP reset or GPIO changes.

## Host tests
`Tests/test_wifi_codec.c` covers frame encode/parse, split input, malformed frame recovery, and SLIP escaping. It can be built on a host with:

```sh
gcc -std=c11 -Wall -Wextra -Werror \
  K40_Integration/WiFi/Core/wifi_protocol.c \
  K40_Integration/WiFi/Firmware/wifi_slip.c \
  K40_Integration/WiFi/Tests/test_wifi_codec.c -o test_wifi_codec
./test_wifi_codec
```

## Next safe integration gate
Before activating hardware code, resolve from the exact board schematic/revision and source:
1. Confirm PC7 is physically connected to ESP8266 GPIO0 on the target TFT35 V1.0 assembly.
2. Confirm PC6 is connected to ESP8266 GPIO4 and verify the active-low READY semantics against the official ESP-MCU protocol document.
3. Confirm PA8 reset polarity and timing.
4. Audit existing USART1 users and IRQ/DMA ownership in the K40 runtime.
5. Define an exclusive Wi-Fi/flash state machine that cannot disturb the USART3 arbiter or FluidNC.
6. Confirm the exact ESP image filename, flash layout, and image integrity before any erase/write operation.
