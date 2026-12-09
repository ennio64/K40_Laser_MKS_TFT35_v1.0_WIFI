
#include "ui_draw.h"
#include "parseACK.h"
#include "includes.h"
#include "spi_flash.h"


/* MKS TFT35 V1.0 renderer backend.
 * The BIQU DMA1_Channel2 + SPI1 direct-register path is STM32F1-specific and
 * conflicts with the MKS STM32F4 SPI1/DMA setup. In K40 mode, read bounded
 * RGB565 chunks through the MKS W25Q64 driver and write them to FSMC LCD RAM.
 * This is deliberately synchronous: SPI1 is shared with ADS7843 and must not
 * be reconfigured behind the MKS peripheral driver's back.
 */
#define LCD_DMA_MAX_TRANS 65535U
#define MKS_LCD_FLASH_CHUNK_PIXELS 256U

void LCD_DMA_Config(void)
{
  /* No DMA channel is reserved by the K40 renderer on the MKS target. */
}

void lcd_frame_segment_display(u16 pixelCount, u32 addr)
{
  u8 raw[MKS_LCD_FLASH_CHUNK_PIXELS * 2U];
  u32 remaining = pixelCount;

  while(remaining != 0U)
  {
    u16 pixels = (u16)((remaining > MKS_LCD_FLASH_CHUNK_PIXELS)
                         ? MKS_LCD_FLASH_CHUNK_PIXELS : remaining);
    u16 byteCount = (u16)(pixels * 2U);
    u16 i;

    SPI_FLASH_BufferRead(raw, addr, byteCount);
    for(i = 0U; i < pixels; ++i)
    {
      u16 color = (u16)(((u16)raw[(u32)i * 2U] << 8U)
                      | raw[(u32)i * 2U + 1U]);
      LCD_WR_DATA(color);
    }

    addr += byteCount;
    remaining -= pixels;
  }
}

void lcd_frame_display(u16 sx, u16 sy, u16 w, u16 h, u32 addr)
{
  u32 totalPixels;

  if(w == 0U || h == 0U || sx >= LCD_WIDTH || sy >= LCD_HEIGHT)
    return;
  if((u32)sx + w > LCD_WIDTH || (u32)sy + h > LCD_HEIGHT)
    return;

  totalPixels = (u32)w * (u32)h;
  LCD_SetWindow(sx, sy, (u16)(sx + w - 1U), (u16)(sy + h - 1U));
  K40_MKS_LCD_BeginWrite();

  while(totalPixels != 0U)
  {
    u16 chunk = (u16)((totalPixels > LCD_DMA_MAX_TRANS)
                        ? LCD_DMA_MAX_TRANS : totalPixels);
    lcd_frame_segment_display(chunk, addr);
    addr += (u32)chunk * 2U;
    totalPixels -= chunk;
  }
}

/* Paint the common scene chrome directly on the LCD. The large, uniform
 * background is intentionally not stored as a BMP in external SPI Flash. */
static void drawSceneBase(void)
{
  K40_GUI_Clear(UI_BACKGROUND_COLOR);
  CUSTOM_DrawBitmap(3U, 0U, C_TOP_BAR_WIDTH, C_TOP_BAR_HEIGHT,
                    C_TOP_BAR_ADDR);
  CUSTOM_DrawBitmap(3U, 293U, C_BOTTOM_BAR_WIDTH, C_BOTTOM_BAR_HEIGHT,
                    C_BOTTOM_BAR_ADDR);
}

static void drawCoordinatePanel(void)
{
  CUSTOM_DrawBitmap(3U, 49U,
                    C_COORDINATES_BOX_WIDTH, C_COORDINATES_BOX_HEIGHT,
                    C_COORDINATES_BOX_ADDR);
}

static void drawFooter(void)
{
  CUSTOM_DrawBitmap(3U, 293U, C_BOTTOM_BAR_WIDTH, C_BOTTOM_BAR_HEIGHT,
                    C_BOTTOM_BAR_ADDR);
}

void LOGO_ReadDisplay(void)
{
  lcd_frame_display(0, 0, LCD_WIDTH, LCD_HEIGHT, LOGO_ADDR);
}

void MAINPAGE_ReadDisplay(void)
{
  drawSceneBase();
  drawCoordinatePanel();
  CUSTOM_DrawBitmap(202U, 49U,
                    C_MAIN_LOGO_BOX_WIDTH, C_MAIN_LOGO_BOX_HEIGHT,
                    C_MAIN_LOGO_BOX_ADDR);

  /* MAIN 1: HOME / JOG / ORIGIN / CABIN LIGHT, then FOCUS / TEST LASER / wide STOP. */
  CUSTOM_DrawBitmap(6U, 160U, M_BTN_HOME_WIDTH, M_BTN_HOME_HEIGHT,
                    M_BTN_HOME_ADDR);
  CUSTOM_DrawBitmap(124U, 160U, M_BTN_JOG_WIDTH, M_BTN_JOG_HEIGHT,
                    M_BTN_JOG_ADDR);
  CUSTOM_DrawBitmap(242U, 160U, M_BTN_ORIGIN_WIDTH, M_BTN_ORIGIN_HEIGHT,
                    M_BTN_ORIGIN_ADDR);
  CUSTOM_DrawBitmap(360U, 160U, MAIN2_BUTTON_WIDTH, MAIN2_BUTTON_HEIGHT,
                    MAIN2_BTN_CABIN_LIGHT_OFF_ADDR);
  CUSTOM_DrawBitmap(6U, 225U, M_BTN_FOCUS_WIDTH, M_BTN_FOCUS_HEIGHT,
                    M_BTN_FOCUS_ADDR);
  CUSTOM_DrawBitmap(124U, 225U, M_BTN_TEST_LASER_WIDTH,
                    M_BTN_TEST_LASER_HEIGHT, M_BTN_TEST_LASER_ADDR);
  CUSTOM_DrawBitmap(242U, 225U, M_BTN_STOP_WIDTH, M_BTN_STOP_HEIGHT,
                    M_BTN_STOP_ADDR);
}

void HOMEPAGE_ReadDisplay(void)
{
  drawSceneBase();
  drawCoordinatePanel();
  K40_DrawPositionLabel(false);

  CUSTOM_DrawBitmap(214U, 49U, S_HOME_X_WIDTH, S_HOME_X_HEIGHT,
                    S_HOME_X_ADDR);
  CUSTOM_DrawBitmap(347U, 49U, S_HOME_Y_WIDTH, S_HOME_Y_HEIGHT,
                    S_HOME_Y_ADDR);
  {
    bool showHomeXY = true;
    if(strcmp(parseAckControllerName(), "grblHAL") == 0)
    {
      int homingEnable = 0;
      int firstHomingPass = 0;
      showHomeXY = parseAckGetGrblHalHomingSetting(22U, &homingEnable)
                && homingEnable == 3
                && parseAckGetGrblHalHomingSetting(44U, &firstHomingPass)
                && firstHomingPass == 3;
    }
    if(showHomeXY)
      CUSTOM_DrawBitmap(214U, 136U, S_HOME_XY_WIDTH, S_HOME_XY_HEIGHT,
                        S_HOME_XY_ADDR);
  }
  CUSTOM_DrawBitmap(347U, 136U, S_HOME_Z_WIDTH, S_HOME_Z_HEIGHT,
                    S_HOME_Z_ADDR);
  CUSTOM_DrawBitmap(41U, 199U, S_HOME_TITLE_WIDTH, S_HOME_TITLE_HEIGHT,
                    S_HOME_TITLE_ADDR);
}

void ORIGINPAGE_ReadDisplay(void)
{
  drawSceneBase();
  drawCoordinatePanel();
  K40_DrawPositionLabel(false);
  /* Reuse the exact shared MPos panel artwork for WPos; only the label changes. */
  CUSTOM_DrawBitmap(3U, 158U,
                    C_COORDINATES_BOX_WIDTH, C_COORDINATES_BOX_HEIGHT,
                    C_COORDINATES_BOX_ADDR);
  CUSTOM_DrawBitmap(50U, 159U, 50U, 21U, K40_LABEL_WPOS_ADDR);

  CUSTOM_DrawBitmap(214U, 49U,
                    S_ORIGIN_ZERO_X_WIDTH, S_ORIGIN_ZERO_X_HEIGHT,
                    S_ORIGIN_ZERO_X_ADDR);
  CUSTOM_DrawBitmap(347U, 49U,
                    S_ORIGIN_ZERO_Y_WIDTH, S_ORIGIN_ZERO_Y_HEIGHT,
                    S_ORIGIN_ZERO_Y_ADDR);
  CUSTOM_DrawBitmap(214U, 136U,
                    S_ORIGIN_ZERO_XY_WIDTH, S_ORIGIN_ZERO_XY_HEIGHT,
                    S_ORIGIN_ZERO_XY_ADDR);
  CUSTOM_DrawBitmap(347U, 136U,
                    S_ORIGIN_ZERO_Z_WIDTH, S_ORIGIN_ZERO_Z_HEIGHT,
                    S_ORIGIN_ZERO_Z_ADDR);
  CUSTOM_DrawBitmap(213U, 234U,
                    S_ORIGIN_TITLE_WIDTH, S_ORIGIN_TITLE_HEIGHT,
                    S_ORIGIN_TITLE_ADDR);
}

void AIRPAGE_ReadDisplay(void)
{
  drawSceneBase();
  CUSTOM_DrawBitmap(54U, 234U, S_AIR_TITLE_WIDTH, S_AIR_TITLE_HEIGHT,
                    S_AIR_TITLE_ADDR);
}

void AIRPAGE_RestoreRect(u16 sx, u16 sy, u16 width, u16 height)
{
  (void)sx; (void)sy; (void)width; (void)height;
  drawFooter();
}

void TESTLASERPAGE_ReadDisplay(void)
{
  drawSceneBase();
  CUSTOM_DrawBitmap(82U, 65U,
                    S_TESTLASER_POTENZA_WIDTH, S_TESTLASER_POTENZA_HEIGHT,
                    S_TESTLASER_POTENZA_ADDR);
  CUSTOM_DrawBitmap(323U, 65U,
                    S_TESTLASER_DURATA_WIDTH, S_TESTLASER_DURATA_HEIGHT,
                    S_TESTLASER_DURATA_ADDR);
  CUSTOM_DrawBitmap(14U, 255U,
                    S_TESTLASER_TITLE_WIDTH, S_TESTLASER_TITLE_HEIGHT,
                    S_TESTLASER_TITLE_ADDR);
}

void TESTLASERPAGE_RestoreRect(u16 sx, u16 sy, u16 width, u16 height)
{
  (void)sx; (void)sy; (void)width; (void)height;
  drawFooter();
}

/* K40 JOG static labels/panels are separate compact scene assets. */
void JOGPAGE_ReadDisplay(void)
{
  drawSceneBase();
  drawCoordinatePanel();
  /* Restored original right-side STEP/Continuous panel; dynamic controls are
   * redrawn by Move.c immediately afterwards. */
  CUSTOM_DrawBitmap(354U, 46U, S_JOG_STEP_PANEL_WIDTH,
                    S_JOG_STEP_PANEL_HEIGHT, S_JOG_STEP_PANEL_ADDR);
  CUSTOM_DrawBitmap(19U, 211U, S_JOG_TITLE_WIDTH, S_JOG_TITLE_HEIGHT,
                    S_JOG_TITLE_ADDR);
}

void JOGPAGE_DrawArrowLabel(uint8_t arrow)
{
  /* Keep the label above the arrow canvas so cropped arrow assets never
   * contain or obscure adjacent axis text during touch feedback redraws. */
  switch(arrow)
  {
    case 0U:
      CUSTOM_DrawBitmap(122U, 181U, S_JOG_X_MINUS_WIDTH,
                        S_JOG_X_MINUS_HEIGHT, S_JOG_X_MINUS_ADDR);
      break;
    case 1U:
      CUSTOM_DrawBitmap(319U, 181U, S_JOG_X_PLUS_WIDTH,
                        S_JOG_X_PLUS_HEIGHT, S_JOG_X_PLUS_ADDR);
      break;
    case 2U:
      CUSTOM_DrawBitmap(252U, 261U, S_JOG_Y_MINUS_WIDTH,
                        S_JOG_Y_MINUS_HEIGHT, S_JOG_Y_MINUS_ADDR);
      break;
    case 3U:
      CUSTOM_DrawBitmap(218U, 84U, S_JOG_Y_PLUS_WIDTH,
                        S_JOG_Y_PLUS_HEIGHT, S_JOG_Y_PLUS_ADDR);
      break;
    case 4U:
      CUSTOM_DrawBitmap(330U, 220U, S_JOG_Z_MINUS_WIDTH,
                        S_JOG_Z_MINUS_HEIGHT, S_JOG_Z_MINUS_ADDR);
      break;
    case 5U:
      CUSTOM_DrawBitmap(306U, 68U, S_JOG_Z_PLUS_WIDTH,
                        S_JOG_Z_PLUS_HEIGHT, S_JOG_Z_PLUS_ADDR);
      break;
    default:
      break;
  }
}


void HOMEPAGE_RestoreRect(u16 sx, u16 sy, u16 width, u16 height)
{
  if(sy >= 290U)
    drawFooter();
  else
    K40_GUI_FillRectColor(sx, sy, (u16)(sx + width), (u16)(sy + height), BLACK);
}

void ORIGINPAGE_RestoreRect(u16 sx, u16 sy, u16 width, u16 height)
{
  if(sy >= 290U)
    drawFooter();
  else
    K40_GUI_FillRectColor(sx, sy, (u16)(sx + width), (u16)(sy + height), BLACK);
}

void MAINPAGE_RestoreRect(u16 sx, u16 sy, u16 width, u16 height)
{
  if(sy >= 290U)
    drawFooter();
  else
    K40_GUI_FillRectColor(sx, sy, (u16)(sx + width), (u16)(sy + height), BLACK);
}

void JOGPAGE_RestoreRect(u16 sx, u16 sy, u16 width, u16 height)
{
  if(sy >= 290U)
    drawFooter();
  else
    K40_GUI_FillRectColor(sx, sy, (u16)(sx + width), (u16)(sy + height), BLACK);
}

void FOCUSPAGE_ReadDisplay(void)
{
  drawSceneBase();
  CUSTOM_DrawBitmap(13U, 133U,
                    S_FOCUS_ZERO_PANEL_WIDTH, S_FOCUS_ZERO_PANEL_HEIGHT,
                    S_FOCUS_ZERO_PANEL_ADDR);
  CUSTOM_DrawBitmap(176U, 133U,
                    S_FOCUS_MATERIAL_PANEL_WIDTH,
                    S_FOCUS_MATERIAL_PANEL_HEIGHT,
                    S_FOCUS_MATERIAL_PANEL_ADDR);
  CUSTOM_DrawBitmap(327U, 133U,
                    S_FOCUS_ZPOS_PANEL_WIDTH, S_FOCUS_ZPOS_PANEL_HEIGHT,
                    S_FOCUS_ZPOS_PANEL_ADDR);
  CUSTOM_DrawBitmap(8U, 249U,
                    S_FOCUS_TITLE_WIDTH, S_FOCUS_TITLE_HEIGHT,
                    S_FOCUS_TITLE_ADDR);
}

void LENSETUPPAGE_ReadDisplay(void)
{
  drawSceneBase();
  CUSTOM_DrawBitmap(13U, 133U,
                    S_LENSETUP_STEP_PANEL_WIDTH,
                    S_LENSETUP_STEP_PANEL_HEIGHT,
                    S_LENSETUP_STEP_PANEL_ADDR);
  CUSTOM_DrawBitmap(327U, 133U,
                    S_LENSETUP_ZPOS_PANEL_WIDTH,
                    S_LENSETUP_ZPOS_PANEL_HEIGHT,
                    S_LENSETUP_ZPOS_PANEL_ADDR);
  CUSTOM_DrawBitmap(8U, 249U,
                    S_LENSETUP_TITLE_WIDTH, S_LENSETUP_TITLE_HEIGHT,
                    S_LENSETUP_TITLE_ADDR);
}

void THICKNESSPAGE_ReadDisplay(void)
{
  drawSceneBase();
  CUSTOM_DrawBitmap(140U, 68U,
                    S_THICKNESS_MATERIAL_PANEL_WIDTH,
                    S_THICKNESS_MATERIAL_PANEL_HEIGHT,
                    S_THICKNESS_MATERIAL_PANEL_ADDR);
  CUSTOM_DrawBitmap(7U, 250U,
                    S_THICKNESS_TITLE_WIDTH, S_THICKNESS_TITLE_HEIGHT,
                    S_THICKNESS_TITLE_ADDR);
}

/* Connection images: connected=0, disconnected=1. */
void MAINPAGE_DrawConnectionStatus(uint8_t state)
{
  if(state > 1)
    state = 1;

  lcd_frame_display(206, 8, 162, 34, MAINPAGE_CONN_ADDR(state));
}

/* Controller images:
 * idle=0, run=1, jog=2, hold=3, alarm=4, door=5,
 * homing=6, check=7, sleep=8.
 */
void MAINPAGE_DrawBottomStatus(uint8_t state)
{
  if(state > 8)
    return;

  lcd_frame_display(32, 297, 358, 18, MAINPAGE_BAR_ADDR(state));
}

void CUSTOM_DrawBitmap(u16 sx, u16 sy, u16 width, u16 height, u32 address)
{
  if(width == 0 || height == 0 ||
     sx >= LCD_WIDTH || sy >= LCD_HEIGHT ||
     width > LCD_WIDTH - sx ||
     height > LCD_HEIGHT - sy)
    return;

  lcd_frame_display(sx, sy, width, height, address);
}

/* Restore only a changed field from the original RGB565 artwork. This avoids
 * painting a flat approximation over textured/outlined BMP backgrounds. */
void CUSTOM_RestoreBitmapRect(u16 sx, u16 sy, u16 width, u16 height,
                              u32 address, u16 sourceWidth,
                              u16 sourceX, u16 sourceY)
{
  u16 row;
  if(width == 0U || height == 0U || sourceWidth == 0U ||
     sx >= LCD_WIDTH || sy >= LCD_HEIGHT ||
     width > LCD_WIDTH - sx || height > LCD_HEIGHT - sy ||
     sourceX > sourceWidth || width > sourceWidth - sourceX)
    return;

  for(row = 0U; row < height; ++row)
  {
    u32 sourceOffset;
    if((u32)(sourceY + row) > (0xFFFFFFFFUL / sourceWidth))
      return;
    sourceOffset = ((u32)(sourceY + row) * sourceWidth + sourceX) * 2UL;
    LCD_SetWindow(sx, (u16)(sy + row),
                  (u16)(sx + width - 1U), (u16)(sy + row));
    K40_MKS_LCD_BeginWrite();
    lcd_frame_segment_display(width, address + sourceOffset);
  }
}

