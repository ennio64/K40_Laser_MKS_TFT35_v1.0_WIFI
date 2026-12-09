# CP26 — USART3 interrupt vector fix

CP24 had the K40 receive/transmit interrupt service routine named
`K40_USART3_IRQHandler`, while the STM32F407 startup vector table calls
`USART3_IRQHandler`. No strong active definition of `USART3_IRQHandler`
was present, so the weak startup alias routed the interrupt to
`Default_Handler` (an infinite loop).

CP26 adds a strong `USART3_IRQHandler()` wrapper in
`K40_Integration/User/Hal/usart_mks_f4.c` which calls
`K40_USART3_IRQHandler()`.

No UART peripheral, pins, baud rate, clock, LCD/touch drivers, calibration
data, or startup sequence was changed. PlatformIO build and hardware
verification remain to be performed.
