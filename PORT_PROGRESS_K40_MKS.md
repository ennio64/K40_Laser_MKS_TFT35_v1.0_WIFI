# K40 -> MKS TFT35 V1.0 port checkpoint

This is an intermediate SOURCE checkpoint, not a flashable firmware.

## Changes in this checkpoint
- Added `K40_Integration/User/Hal/usart_mks_f4.c/.h`: non-blocking K40 GRBL transport retargeted from BIQU/STM32F1 USART1 to MKS USART3 on PB10/PB11 AF7. It retains frame queue, realtime priority queue, completion tokens and diagnostics API expected by `GrblComm.c`.
- Added a `K40_GRBL_MODE` conditional vector bridge in `User/uart_model/MKS_USART2_IT.cpp`. In that mode the Marlin USART3 ISR is not defined; the vector dispatches to `K40_USART3_IRQHandler`. The original Marlin ISR remains selected in the default build.
- Guarded the MKS `mksUsart2Init()` call in `Src/main.cpp` so K40 mode does not initialise the Marlin parser.
- Added a `K40_GRBL_MODE` LCD base-address branch in `K40_Integration/User/Hal/lcd.h` for the MKS FSMC LCD window `0x6C00007E`; the BIQU address remains the default when the macro is absent.

## Checks performed
- The new F4 USART transport passed Clang C syntax checking against the project's STM32F4 HAL/CMSIS headers with `STM32F407xx` and `K40_GRBL_MODE` defined.
- Existing MKS Marlin ISR and default startup path remain selected when `K40_GRBL_MODE` is not defined.

## Not yet integrated / not safe to flash
- The new USART transport is not yet added to the active PlatformIO source list.
- K40 startup still needs to be refactored to run inside the MKS `main()` and MKS main loop.
- K40 graphics DMA/SPI-flash access and touch input still need adaptation to MKS SPI1/W25Q64 and ADS7843.
- The old BIQU STM32F1 headers/peripheral files must be excluded from the MKS build and remaining dependencies ported to STM32F4/HAL.
- No full ARM target build, MKS encryption step, SD update package, or hardware test has been completed.

Do not flash this checkpoint. Preserve the original MKS bootloader, 0xC000 application offset and update encryption format in the final build.
