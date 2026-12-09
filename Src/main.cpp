/**
1. FSMC ���⡢Ƭѡ����λ�ܽŶ�Ӧ��
2.SPI FLASH/ AD7843 Ƭѡ��Ӧ��
3.FALA ���ƹܽŶ�Ӧ��
  ******************************************************************************
  * File Name          : main.c
  * Description        : Main program body
  ******************************************************************************
  *
  * Copyright (c) 2016 STMicroelectronics International N.V. 
  * All rights reserved.
  *
  * Redistribution and use in source and binary forms, with or without 
  * modification, are permitted, provided that the following conditions are met:
  *
  * 1. Redistribution of source code must retain the above copyright notice, 
  *    this list of conditions and the following disclaimer.
  * 2. Redistributions in binary form must reproduce the above copyright notice,
  *    this list of conditions and the following disclaimer in the documentation
  *    and/or other materials provided with the distribution.
  * 3. Neither the name of STMicroelectronics nor the names of other 
  *    contributors to this software may be used to endorse or promote products 
  *    derived from this software without specific written permission.
  * 4. This software, including modifications and/or derivative works of this 
  *    software, must execute solely and exclusively on microcontroller or
  *    microprocessor devices manufactured by or for STMicroelectronics.
  * 5. Redistribution and use of this software other than as permitted under 
  *    this license is void and will automatically terminate your rights under 
  *    this license. 
  *
  * THIS SOFTWARE IS PROVIDED BY STMICROELECTRONICS AND CONTRIBUTORS "AS IS" 
  * AND ANY EXPRESS, IMPLIED OR STATUTORY WARRANTIES, INCLUDING, BUT NOT 
  * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY, FITNESS FOR A 
  * PARTICULAR PURPOSE AND NON-INFRINGEMENT OF THIRD PARTY INTELLECTUAL PROPERTY
  * RIGHTS ARE DISCLAIMED TO THE FULLEST EXTENT PERMITTED BY LAW. IN NO EVENT 
  * SHALL STMICROELECTRONICS OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT,
  * INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
  * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, 
  * OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF 
  * LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING 
  * NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE,
  * EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
  *
  ******************************************************************************
  */

/* K40-only application entry point for MKS TFT35 V1.0.
 * Marlin/3D-printer startup, UI, printer UART parser and Wi-Fi scheduler
 * have been removed from this translation unit.
 * Hardware initialization order and touch-bound setup are retained.
 */
#include "main.h"
#include "stm32f4xx_hal.h"
#include "stm32f4xx_spi.h"
#include "dma.h"
#include "fatfs.h"
#include "i2c.h"
#include "sdio.h"
#include "spi.h"
#include "usart.h"
#include "usb_host.h"
#include "gpio.h"
#include "fsmc.h"
#include "mks_cfg.h"
#include "touch_calibrate.h"
#include "ili9320.h"
#include "GUI.h"
#include "id_manage.h"
#include "misc.h"

#if defined(TFT35) && !defined(BACKLIGHT)
#define BACKLIGHT PAout(1)
#endif

extern "C" void K40_AppInit(void);
extern "C" void K40_AppTask(void);
extern u16 DeviceCode;

void SystemClock_Config(void);
void Error_Handler(void);
static void MX_NVIC_Init(void);

int main(void)
{
  HAL_Init();
  SystemClock_Config();

  /* Application vector table follows the existing MKS bootloader offset. */
  NVIC_SetVectorTable(NVIC_VectTab_FLASH, 0xC000);

  MX_GPIO_Init();
  BACKLIGHT = 0;
  MX_DMA_Init();
  MX_FATFS_Init();
  MX_I2C1_Init(100000);
  MX_SDIO_SD_Init();
  MX_USB_HOST_Init();
  MX_SPI1_Init();
  MX_NVIC_Init();
  SPI_Cmd(SPI1, ENABLE);

  init_win_id();
  GUI_Init();
  BACKLIGHT = 1;

  /* Preserve the stock MKS touch-bound initialization. */
  if (gCfgItems.overturn_180 != 0xEE)
  {
    gCfgItems.touch_adj_flag = 0;
    gCfgItems.touch_adj_xMin = 95;
    gCfgItems.touch_adj_xMax = 3947;
    gCfgItems.touch_adj_yMin = 3780;
    gCfgItems.touch_adj_yMax = 150;
  }
  else
  {
    gCfgItems.touch_adj_flag = 0;
    gCfgItems.touch_adj_xMin = 3947;
    gCfgItems.touch_adj_xMax = 95;
    gCfgItems.touch_adj_yMin = 150;
    gCfgItems.touch_adj_yMax = 3780;
  }

  if (DeviceCode == 0x9488)
  {
    if (gCfgItems.overturn_180 != 0xEE)
    {
      gCfgItems.touch_adj_flag = 0;
      gCfgItems.touch_adj_xMin = 201;
      gCfgItems.touch_adj_xMax = 3919;
      gCfgItems.touch_adj_yMin = 3776;
      gCfgItems.touch_adj_yMax = 164;
    }
    else
    {
      gCfgItems.touch_adj_flag = 0;
      gCfgItems.touch_adj_xMin = 3919;
      gCfgItems.touch_adj_xMax = 201;
      gCfgItems.touch_adj_yMin = 164;
      gCfgItems.touch_adj_yMax = 3776;
    }
  }

  setTouchBound(gCfgItems.touch_adj_xMin,
                gCfgItems.touch_adj_xMax,
                gCfgItems.touch_adj_yMax,
                gCfgItems.touch_adj_yMin);

  K40_AppInit();
  for (;;)
  {
    K40_AppTask();
  }
}

void SystemClock_Config(void)
{

  RCC_OscInitTypeDef RCC_OscInitStruct;
  RCC_ClkInitTypeDef RCC_ClkInitStruct;
  RCC_PeriphCLKInitTypeDef PeriphClkInitStruct;

    /**Configure the main internal regulator output voltage 
    */
  __HAL_RCC_PWR_CLK_ENABLE();

  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

    /**Initializes the CPU, AHB and APB busses clocks 
    */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLM = 4;
  RCC_OscInitStruct.PLL.PLLN = 168;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV2;
  RCC_OscInitStruct.PLL.PLLQ = 7;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

    /**Initializes the CPU, AHB and APB busses clocks 
    */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV4;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV2;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_5) != HAL_OK)
  {
    Error_Handler();
  }
  

  PeriphClkInitStruct.PeriphClockSelection = RCC_PERIPHCLK_RTC;
  PeriphClkInitStruct.RTCClockSelection = RCC_RTCCLKSOURCE_LSI;
  if (HAL_RCCEx_PeriphCLKConfig(&PeriphClkInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

    /**Configure the Systick interrupt time 
    */
  HAL_SYSTICK_Config(HAL_RCC_GetHCLKFreq()/1000);

    /**Configure the Systick 
    */
  HAL_SYSTICK_CLKSourceConfig(SYSTICK_CLKSOURCE_HCLK);

  /* SysTick_IRQn interrupt configuration */
  HAL_NVIC_SetPriority(SysTick_IRQn, 0, 0);                                
}

static void MX_NVIC_Init(void)
{
  /* TIM2_IRQn interrupt configuration */
  HAL_NVIC_SetPriority(TIM2_IRQn, 2, 0);
  HAL_NVIC_EnableIRQ(TIM2_IRQn);
  /* TIM3_IRQn interrupt configuration */
  HAL_NVIC_SetPriority(TIM3_IRQn, 2, 0);
  HAL_NVIC_EnableIRQ(TIM3_IRQn);
  /* TIM4_IRQn interrupt configuration */
  HAL_NVIC_SetPriority(TIM4_IRQn, 2, 0);
  HAL_NVIC_EnableIRQ(TIM4_IRQn);
  /* TIM5_IRQn interrupt configuration */
  HAL_NVIC_SetPriority(TIM5_IRQn, 2, 0);
  HAL_NVIC_EnableIRQ(TIM5_IRQn);
}

/* The stock interrupt file calls this hook. K40 uses the HAL tick only. */
extern "C" void SysTick_Handler_User(void)
{
}

void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler */
  /* User can add his own implementation to report the HAL error return state */
  while(1) 
  {
  }
  /* USER CODE END Error_Handler */ 
}

#ifdef USE_FULL_ASSERT
void assert_failed(uint8_t* file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
    ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */

}
#endif
