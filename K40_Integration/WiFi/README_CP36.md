# CP36 — hardware driver preflight status

CP36 remains a **hardware-audit HOLD**, not an operational Wi-Fi driver. The continued audit is documented in `CP36_CONTINUED_RUNTIME_OWNERSHIP_AUDIT.md` and the original preflight in `CP36_HARDWARE_DRIVER_PREFLIGHT_HOLD.md`.

Key finding: the schematic labels PC6/PC7 as `WIFI_RX`/`WIFI_TX` and assigns them to the USART6 alternate-function block, while the retained Makerbase legacy code drives PC6 as a handshake GPIO and PC7 as an update/boot strap. The schematic does not expose the ESP-side GPIO mapping needed to reconcile these uses. Therefore the driver must not configure PC6/PC7 or execute the legacy boot sequence until the fitted module/connector mapping and electrical polarity are confirmed.

K40 source audit: `MX_USART1_UART_Init()` and `MX_USART6_UART_Init()` exist but no active runtime calls were found. USART1's RX callback currently rearms a one-byte receive without forwarding bytes to a parser. USART6 MSP would claim PC6/PC7 and DMA if initialized. USART3 PB10/PB11 and the FluidNC path were not changed.

The CP35 protocol/SLIP host test was re-run with GCC C11, `-Wall -Wextra -Werror`; it passed. The Wi-Fi modules and legacy sources remain excluded from the active target manifest. No PlatformIO target build or hardware test is claimed.
