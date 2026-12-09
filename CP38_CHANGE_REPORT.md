# CP38 – USART naming correction and Wi-Fi transport preparation

Date: 2026-12-09

## Scope implemented

- Started from the K40 TFT35 V1.0 project archive supplied in `Integrazione wifi.zip`.
- Carried forward the CP37 Wi-Fi source tree without enabling its boot-update path.
- Corrected the K40 FluidNC serial HAL API naming: the functions and diagnostics previously prefixed `USART1_` now use `USART3_`, because the implementation configures and accesses the physical USART3 peripheral on PB10/PB11.
- Updated all in-project call sites in `main.c`, `GrblComm.c`, `GrblComm.h`, and `parseACK.c`.
- Kept the actual ESP UART peripheral name unchanged: ESP communication is the physical USART1 on PA9/PA10.
- Kept the USART3 IRQ handler name `K40_USART3_IRQHandler`.

## Architecture distinction

| Physical peripheral | Pins | Role |
|---|---|---|
| USART1 | PA9/PA10 | ESP8266 transport (not activated in this checkpoint) |
| USART3 | PB10/PB11 | FluidNC controller transport, existing owner/arbiter |

The public FluidNC API now uses `USART3_*`. This is a source-level rename only; the register-level USART3 behavior, ring buffers, realtime priority handling, and IRQ implementation were not intentionally changed.

## Not implemented / not claimed

- No Wi-Fi USART1 hardware driver has been activated.
- No PC6/PC7 or PA8 GPIO configuration has been changed.
- No MKS protocol dispatcher or STA/AP/AUTO manager has been activated.
- No ESP flashing or firmware update has been enabled.
- No SD/FatFs behavior has been changed.
- No USART3/FluidNC data path behavior has been intentionally changed.

## Verification

- Source reference scan: all in-project calls to the renamed FluidNC USART API were updated.
- Static source inspection: `USART3_Config()` still enables/configures USART3, PB10/PB11, AF7, and `USART3_IRQn`.
- Host tests: CP37 protocol/SLIP and boot-update tests pass with GCC C11 `-Wall -Wextra -Werror`.
- PlatformIO/ARM build: NOT RUN (ARM toolchain and PlatformIO executable are unavailable in this environment).
- Hardware tests: NOT RUN. The user authorized proceeding on the assumption that the electrical gate is passed; this does not constitute physical measurement or validation.

## Next CP38 work

Implement the dedicated physical USART1 ESP transport with bounded RX buffering and interrupt-driven one-byte reception, then add parser polling and direction-aware protocol dispatch only after the official Makerbase transfer document has been checked for exact command/payload meanings. Keep new modules out of the active build manifest until an ARM build is available and successful.
