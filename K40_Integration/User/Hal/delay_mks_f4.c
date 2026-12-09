/* STM32F407 delay compatibility for the K40 application.
 * The MKS board owns SysTick through HAL; never reprogram its reload value.
 */
#include "stm32f4xx_hal.h"
#include "delay.h"

void Delay_init(uint8_t clk)
{
    (void)clk;
}

void Delay_ms(uint16_t ms)
{
    HAL_Delay((uint32_t)ms);
}

void Delay_us(uint32_t us)
{
    uint32_t cyclesPerUs;
    uint32_t start;
    uint32_t cycles;

    if(us == 0U)
        return;

    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0U;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    cyclesPerUs = SystemCoreClock / 1000000U;
    if(cyclesPerUs == 0U)
        cyclesPerUs = 1U;

    start = DWT->CYCCNT;
    cycles = us * cyclesPerUs;
    while((uint32_t)(DWT->CYCCNT - start) < cycles)
    {
        /* Busy wait: used only for short peripheral timing intervals. */
    }
}

