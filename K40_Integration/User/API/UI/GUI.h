#ifndef _GUI_H_
#define _GUI_H_

#include "stdint.h"
#include <stdbool.h>

#define LCD_WIDTH	480
#define LCD_HEIGHT	320

#define BYTE_HEIGHT   24
#define BYTE_WIDTH   (BYTE_HEIGHT/2)

/* RGB565 defaults are explicit so this API does not depend on whichever
 * LCD.h (MKS HAL or GUI middleware) is included first. */
#define FK_COLOR	0xFFFFU
#define BK_COLOR	0x0000U

enum
{
  LEFT=0,
  RIGHT,
  CENTER,
};

/* K40_GUI_POINT is already defined by the MKS GUI middleware (Middlewares/GUI/LCD.h).
 * The K40 application does not use a separate K40_GUI_POINT type.
 */

typedef struct
{
  int16_t x0, y0, x1, y1;
}K40_GUI_RECT;


void LCD_SetCursor(uint16_t Xpos, uint16_t Ypos);
void LCD_SetWindow(uint16_t sx, uint16_t sy, uint16_t ex, uint16_t ey);

void K40_GUI_SetColor(uint16_t color);
void K40_GUI_SetBkColor(uint16_t bkcolor);
uint16_t  K40_GUI_GetColor(void);
uint16_t  K40_GUI_GetBkColor(void);
void K40_GUI_Clear(uint16_t color);
void K40_GUI_DrawPoint(uint16_t x, uint16_t y);
void K40_GUI_FillRect(uint16_t sx, uint16_t sy, uint16_t ex, uint16_t ey);
void K40_GUI_ClearRect(uint16_t sx, uint16_t sy, uint16_t ex, uint16_t ey);
void K40_GUI_FillRectColor(uint16_t sx, uint16_t sy, uint16_t ex, uint16_t ey, uint16_t color);
void K40_GUI_FillRectArry(uint16_t sx, uint16_t sy, uint16_t ex, uint16_t ey, uint8_t *arry);
void K40_GUI_DrawLine(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2);
void K40_GUI_HLine(uint16_t x1, uint16_t y, uint16_t x2);
void K40_GUI_VLine(uint16_t x1, uint16_t y1, uint16_t y2);
void K40_GUI_DrawRect(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2);
void K40_GUI_DrawCircle(uint16_t x0, uint16_t y0, uint16_t r);
void K40_GUI_FillCircle(uint16_t x0, uint16_t y0, uint16_t r);

void K40_GUI_SetRange(int16_t x0, int16_t y0, int16_t x1, int16_t y1);
void K40_GUI_CancelRange(void);
void K40_GUI_DrawPixel(int16_t x, int16_t y, uint16_t color);
bool K40_GUI_CopyByteGlyph(uint16_t ch, uint8_t *destination);
void K40_GUI_DispChar(int16_t x, int16_t y, uint16_t ch, uint8_t mode);
const uint8_t* K40_GUI_DispString(int16_t x, int16_t y, const uint8_t *p, uint8_t mode);
const uint8_t* K40_GUI_DispLenString(int16_t x, int16_t y, const uint8_t *p, uint8_t mode, uint8_t len);
void K40_GUI_DispStringRight(int16_t x, int16_t y, const uint8_t *p, uint8_t mode);
void K40_GUI_DispStringInRect(int16_t sx, int16_t sy, int16_t ex, int16_t ey, const uint8_t *p, uint8_t mode);
void K40_GUI_DispStringInPrect(const K40_GUI_RECT *rect, const uint8_t *p, uint8_t mode);
void K40_GUI_DispCharInPrect(const K40_GUI_RECT *rect, uint16_t p, uint8_t mode);

void K40_GUI_DispDec(int16_t x, int16_t y,int32_t num, uint8_t len, uint8_t mode, uint8_t leftOrRight);
/* K40_GUI_DispFloat requires llen >= 1 and llen + rlen <= 9. Integer digits
 * beyond llen retain the legacy behavior of being truncated on the left.
 * Values whose scaled magnitude exceeds uint32_t capacity are not drawn.
 */
void K40_GUI_DispFloat(int16_t x, int16_t y, float num, uint8_t llen, uint8_t rlen);


/****************************************************     Widget    *******************************************************************/

#define RADIO_SIZE 5
typedef struct
{
  uint8_t  *context[RADIO_SIZE];
  uint16_t sx;
  uint16_t sy;
  uint8_t  distance;
  uint8_t  num;
  uint8_t  select;
}RADIO;

void RADIO_Create(RADIO *raido);
void RADIO_Select(RADIO *raido, uint8_t select);

typedef struct
{
  K40_GUI_RECT *rect;
  uint8_t   *text;
  uint32_t  time;
  int16_t	  off_head;
  int16_t   off_tail; 
  uint16_t  len_size,len_total,len_max;
  uint16_t  index;
  uint8_t   has_disp; 
}SCROLL;
void Scroll_CreatePara(SCROLL * para, uint8_t *pstr, K40_GUI_RECT *rect);
void Scroll_DispString(SCROLL * para, uint8_t mode, uint8_t align);

typedef struct
{
  const K40_GUI_RECT rect;
  const uint8_t  *context;
  const uint16_t radius;
  const uint16_t lineWidth;
  const uint16_t lineColor;  //����״̬�µ���ɫ
  const uint16_t fontColor;
  const uint16_t backColor;
  const uint16_t pLineColor; //��ѹ״̬�µ���ɫ
  const uint16_t pFontColor;
  const uint16_t pBackColor;
}BUTTON;

void K40_GUI_DrawButton(const BUTTON *button, uint8_t pressed);

typedef struct
{
  const uint16_t fontColor;
  const uint16_t backColor;
  const int16_t  height;
}WINDOW_ITEM;

typedef struct
{
  const K40_GUI_RECT rect;
  const uint16_t radius;
  const uint16_t lineWidth;
  const uint16_t lineColor;
  const WINDOW_ITEM title;
  const WINDOW_ITEM info;
  const WINDOW_ITEM bottom;
}WINDOW;

void K40_GUI_DrawWindow(const WINDOW *window, const uint8_t *title, const uint8_t *inf);

#endif

