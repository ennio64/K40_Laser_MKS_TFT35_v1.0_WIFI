#ifndef _LCD_H_
#define _LCD_H_

#include "stdint.h"

typedef struct
{
  volatile uint16_t LCD_REG;
  volatile uint16_t LCD_RAM;
} LCD_TypeDef;
															
/* MKS TFT35 V1.0 FSMC window: NE1 + A17 (0x6003FFFE), shared with
 * the MKS ili9320 driver initialized by GUI_Init(). */
#define LCD_BASE        ((uint32_t)(0x60000000U | 0x0003FFFEU))
#define K40_LCD         ((LCD_TypeDef *) LCD_BASE)

#define LCD_WR_REG(regval) do{ K40_LCD->LCD_REG = (uint16_t)(regval); }while(0)
#define LCD_WR_DATA(data)  do{ K40_LCD->LCD_RAM = (uint16_t)(data); }while(0)

/* MKS TFT35 panel uses native 16-bit RGB565 writes. */
#define LCD_WR_16BITS_DATA(c) do{ LCD_WR_DATA(c); }while(0)


//������ɫ
#define WHITE                 0xFFFF
#define BLACK                 0x0000	  
#define BLUE                  0x001F  
#define BRED                  0XF81F
#define GRED                  0XFFE0
#define GBLUE                 0X07FF
#define RED                   0xF800
#define MAGENTA               0xF81F
#define GREEN                 0x07E0
#define CYAN                  0x7FFF
#define YELLOW                0xFFE0
#define BROWN                 0XBC40 //��ɫ
#define BRRED                 0XFC07 //�غ�ɫ
#define GRAY                  0X8430 //��ɫ


/* K40 renderer bridge to the already initialized MKS FSMC LCD driver. */
void K40_MKS_LCD_SetWindow(uint16_t sx, uint16_t sy,
                           uint16_t ex, uint16_t ey);
void K40_MKS_LCD_BeginWrite(void);

#endif
