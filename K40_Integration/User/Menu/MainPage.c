#include "MainPage.h"
#include "Focus.h"
#include "includes.h"
#include "SceneAssets.h"

/* Touch rectangles in native 480x320 LCD coordinates.
 * MAIN 1: HOME, JOG, ORIGIN, CABIN LIGHT / FOCUS, TEST LASER, wide STOP.
 * MAIN 2 reuses the six small touch cells; STOP remains shared. */
static const K40_GUI_RECT mainTouchRect[10] = {
  {  6, 160, 119, 219}, /* slot 1: HOME / CABIN LIGHT */
  {124, 160, 237, 219}, /* slot 2: JOG / AIR-EXHAUST */
  {242, 160, 355, 219}, /* slot 3: ORIGIN / JOB */
  {360, 160, 473, 219}, /* slot 4: CABIN LIGHT / MATERIAL TEST */
  {  6, 225, 119, 284}, /* slot 5: FOCUS / HOLD-CYCLE */
  {124, 225, 237, 284}, /* slot 6: TEST LASER / LOCK-UNLOCK */
  {242, 225, 473, 284}, /* STOP: wide, always visible */
  {379,   3, 476,  44}, /* SETTINGS */
  {  4,  48, 198, 154}, /* MPos / WPos display toggle */
  {202,  49, 476, 154}  /* logo: swap MAIN 1 / MAIN 2 */
};

enum {
  MAIN_HOME = 0,
  MAIN_JOG,
  MAIN_ORIGIN,
  MAIN_CABIN_LIGHT,
  MAIN_FOCUS,
  MAIN_LASER,
  MAIN_STOP,
  MAIN_SETTINGS,
  MAIN_POSITION_TOGGLE,
  MAIN_LOGO_SWAP
};

enum {
  MAIN2_CABIN_LIGHT_LEFT = 0,
  MAIN2_AIR_FUME,
  MAIN2_JOB,
  MAIN2_MATERIAL_TEST,
  MAIN2_HOLD_CYCLE,
  MAIN2_LOCK_UNLOCK
};

static bool mainShowWPos = false;
static bool main2Active = false;

/* MAIN 2 state is independent from the logo page selector. */
static bool main2CabinLightOn = false;
static bool main2CabinCommandPending = false;
static bool main2CabinPendingTarget = false;
static GCM_REQUEST_ID main2CabinRequestId = 0U;
static bool main2UnlockCommandPending = false;
static GCM_REQUEST_ID main2UnlockRequestId = 0U;

#define MAIN2_DRAWN_UNKNOWN 0xFFU
static u8 main2DrawnCabinState = MAIN2_DRAWN_UNKNOWN;
static u8 main1DrawnCabinState = MAIN2_DRAWN_UNKNOWN;
static u8 main2DrawnHoldCycleState = MAIN2_DRAWN_UNKNOWN;
static u8 main2DrawnLockState = MAIN2_DRAWN_UNKNOWN;

static void mainTouchNoRedraw(u8 position, u8 pressed)
{
  (void)position;
  (void)pressed;
}

static void mainPageDrawMain1Buttons(void);
static void mainPageDrawMain2Buttons(void);

/* ------------------------------------------------------------------------- *
 * Local equivalent of Material Test's WARNING popup renderer.
 *
 * The HOME and JOB block popups must share the same 5x7 glyph alphabet,
 * scale (x2 -> 10x14 px per glyph) and advance (12 px) already used by the
 * Material Test "JOB CANCELLED" text. Keeping a local copy here avoids a
 * dependency on MaterialTest.h while preserving identical typography.
 * ------------------------------------------------------------------------- */

#define MAIN_POPUP_GLYPH_W         5U
#define MAIN_POPUP_GLYPH_H         7U
#define MAIN_POPUP_TEXT_SCALE      2U
#define MAIN_POPUP_TEXT_ADVANCE   12U   /* 10 px glyph + 2 px gap */
#define MAIN_POPUP_WARNING_BG   0xFC60U

/* Message area inside the stock 300x180 WARNING artwork. */
#define MAIN_POPUP_TEXT_X0       108U
#define MAIN_POPUP_TEXT_X1       372U
#define MAIN_POPUP_TEXT_Y0       151U
#define MAIN_POPUP_TEXT_Y1       190U

/* 5x7 pixel alphabet (same glyph table used by the Material Test popup). */
static bool mainPopupAlphaGlyph(char ch, u8 rows[MAIN_POPUP_GLYPH_H])
{
#define G(a,b,c,d,e,f,g) do { rows[0]=(a); rows[1]=(b); rows[2]=(c); \
    rows[3]=(d); rows[4]=(e); rows[5]=(f); rows[6]=(g); return true; } while(0)
  if(ch >= 'a' && ch <= 'z') ch = (char)(ch - 'a' + 'A');
  switch(ch)
  {
  case 'A': G(14,17,17,31,17,17,17);
  case 'B': G(30,17,17,30,17,17,30);
  case 'C': G(14,17,16,16,16,17,14);
  case 'D': G(30,17,17,17,17,17,30);
  case 'E': G(31,16,16,30,16,16,31);
  case 'F': G(31,16,16,30,16,16,16);
  case 'G': G(14,17,16,23,17,17,15);
  case 'H': G(17,17,17,31,17,17,17);
  case 'I': G(14,4,4,4,4,4,14);
  case 'J': G(7,2,2,2,18,18,12);
  case 'K': G(17,18,20,24,20,18,17);
  case 'L': G(16,16,16,16,16,16,31);
  case 'M': G(17,27,21,21,17,17,17);
  case 'N': G(17,25,21,19,17,17,17);
  case 'O': G(14,17,17,17,17,17,14);
  case 'P': G(30,17,17,30,16,16,16);
  case 'Q': G(14,17,17,17,21,18,13);
  case 'R': G(30,17,17,30,20,18,17);
  case 'S': G(15,16,16,14,1,1,30);
  case 'T': G(31,4,4,4,4,4,4);
  case 'U': G(17,17,17,17,17,17,14);
  case 'V': G(17,17,17,17,17,10,4);
  case 'W': G(17,17,17,21,21,21,10);
  case 'X': G(17,17,10,4,10,17,17);
  case 'Y': G(17,17,10,4,4,4,4);
  case 'Z': G(31,1,2,4,8,16,31);
  case '0': G(14,17,19,21,25,17,14);
  case '1': G(4,12,4,4,4,4,14);
  case '2': G(14,17,1,2,4,8,31);
  case '3': G(30,1,1,14,1,1,30);
  case '4': G(2,6,10,18,31,2,2);
  case '5': G(31,16,16,30,1,1,30);
  case '6': G(14,16,16,30,17,17,14);
  case '7': G(31,1,2,4,8,8,8);
  case '8': G(14,17,17,14,17,17,14);
  case '9': G(14,17,17,15,1,1,14);
  case '-': G(0,0,0,31,0,0,0);
  case '_': G(0,0,0,0,0,0,31);
  case '.': G(0,0,0,0,0,12,12);
  case ':': G(0,12,12,0,12,12,0);
  case '/': G(1,2,2,4,8,8,16);
  case '!': G(4,4,4,4,4,0,4);
  case '?': G(14,17,1,2,4,0,4);
  case ' ': G(0,0,0,0,0,0,0);
  default:  G(31,17,5,4,4,0,4);
  }
#undef G
}

/* Draw one line of 5x7 text scaled x2, centered inside the message area
 * MAIN_POPUP_TEXT_X0..MAIN_POPUP_TEXT_X1, at vertical anchor y. */
static void mainDrawPopupLineCentered(u16 y, const char *line)
{
  u16 len = 0U;
  u16 x;
  const char *p;

  if(line == NULL) return;
  while(line[len] != '\0') len++;
  if(len == 0U) return;

  {
    const u16 textW = (u16)(len * MAIN_POPUP_TEXT_ADVANCE - 2U);
    const u16 areaW = (u16)(MAIN_POPUP_TEXT_X1 - MAIN_POPUP_TEXT_X0 + 1U);
    x = (u16)(MAIN_POPUP_TEXT_X0 +
              ((areaW > textW) ? ((areaW - textW) / 2U) : 0U));
  }

  for(p = line; *p != '\0'; ++p)
  {
    u8 rows[MAIN_POPUP_GLYPH_H];
    u8 i;
    (void)mainPopupAlphaGlyph(*p, rows);
    for(i = 0U; i < MAIN_POPUP_GLYPH_H; ++i)
    {
      u8 col;
      for(col = 0U; col < MAIN_POPUP_GLYPH_W; ++col)
      {
        if((rows[i] & (u8)(1U << (MAIN_POPUP_GLYPH_W - 1U - col))) != 0U)
        {
          u8 sx, sy;
          for(sy = 0U; sy < MAIN_POPUP_TEXT_SCALE; ++sy)
            for(sx = 0U; sx < MAIN_POPUP_TEXT_SCALE; ++sx)
              K40_GUI_DrawPixel((s16)(x + col * MAIN_POPUP_TEXT_SCALE + sx),
                            (s16)(y + i * MAIN_POPUP_TEXT_SCALE + sy),
                            BLACK);
        }
      }
    }
    x = (u16)(x + MAIN_POPUP_TEXT_ADVANCE);
  }
}

/* Equivalent of MaterialTest.h's materialDrawWarningPopup(): draw the stock
 * WARNING artwork, blank only the message strip, print a single centered
 * 10x14 px line. Title, separator, frame and OK button are preserved. */
static void mainShowBlockingPopup(const char *message)
{
  CUSTOM_DrawBitmap(90U, 70U, MT_POPUP_PANEL_WIDTH, MT_POPUP_PANEL_HEIGHT,
                    MT_WARNING_PANEL_ADDR);

  K40_GUI_FillRectColor(MAIN_POPUP_TEXT_X0, MAIN_POPUP_TEXT_Y0,
                    MAIN_POPUP_TEXT_X1, MAIN_POPUP_TEXT_Y1,
                    MAIN_POPUP_WARNING_BG);

  K40_GUI_SetColor(BLACK);
  K40_GUI_SetBkColor(MAIN_POPUP_WARNING_BG);

  /* One 14 px tall line vertically centered in the 40 px strip:
   * y = 151 + (40 - 14) / 2 = 164. */
  mainDrawPopupLineCentered((u16)(MAIN_POPUP_TEXT_Y0 +
      ((MAIN_POPUP_TEXT_Y1 - MAIN_POPUP_TEXT_Y0 + 1U) - 14U) / 2U),
      message);
}

/* A grblHAL controller on this laser is accepted for homing only when $22=3.
 * Keep the warning on MAIN: the HOMING scene is not opened for other values. */
static void mainShowHomingConfigWarning(void)
{
  bool okButtonPressed = false;

  mainShowBlockingPopup("NO SINGLE AXIS HOMING");

  /* The warning artwork already contains an OK button at screen coordinates
   * x=190..290, y=195..235. Treat it as the only dismissal target: touching
   * elsewhere must not close the warning. Keep the GRBL/status loop alive
   * while the modal is displayed. */
  while(!okButtonPressed)
  {
    if(isPress())
    {
      u16 touchX = 0U;
      u16 touchY = 0U;
      TS_Get_Coordinates(&touchX, &touchY);
      okButtonPressed = (touchX >= 190U && touchX <= 290U
                         && touchY >= 195U && touchY <= 235U);

      /* Wait for release before returning to MAIN, preventing the same touch
       * from being interpreted as a press on an underlying MAIN control. */
      while(isPress())
        loopProcess();
    }
    else
      loopProcess();
  }

  /* Restore the current MAIN page without changing its page selector/state. */
  MAINPAGE_ReadDisplay();
  K40_DrawPositionLabel(false);
  if(main2Active)
    mainPageDrawMain2Buttons();
  else
    mainPageDrawMain1Buttons();
  MAINPAGE_DrawMPos(true, false);
  MAINPAGE_DrawStatus(true, false);
  K40_GUI_SetColor(WHITE);
  K40_GUI_SetBkColor(BLACK);
}

/* Material Test and standalone JOB generation require GRBL laser mode.
 * Check the boot-cached $32 value before opening either scene. An invalid
 * cache is treated as not enabled; this function never issues a controller
 * query and therefore preserves the session-constant setting policy. */
static bool mainLaserModeIsEnabled(void)
{
  bool enabled = false;
  return parseAckGetLaserMode(&enabled) && enabled;
}

static void mainShowLaserModeWarning(void)
{
  bool okButtonPressed = false;

  mainShowBlockingPopup("LASER MODE REQUIRED");

  while(!okButtonPressed)
  {
    if(isPress())
    {
      u16 touchX = 0U;
      u16 touchY = 0U;
      TS_Get_Coordinates(&touchX, &touchY);
      okButtonPressed = (touchX >= 190U && touchX <= 290U
                         && touchY >= 195U && touchY <= 235U);
      while(isPress())
        loopProcess();
    }
    else
      loopProcess();
  }

  MAINPAGE_ReadDisplay();
  K40_DrawPositionLabel(false);
  if(main2Active)
    mainPageDrawMain2Buttons();
  else
    mainPageDrawMain1Buttons();
  MAINPAGE_DrawMPos(true, false);
  MAINPAGE_DrawStatus(true, false);
  K40_GUI_SetColor(WHITE);
  K40_GUI_SetBkColor(BLACK);
}

#define MAIN_STATUS_MAX_AGE 100U
#define MAIN_DISPLAY_REFRESH 25U

enum {
  MAIN_MPOS_X = 55,
  MAIN_MPOS_WIDTH = 102,
  MAIN_MPOS_HEIGHT = 15,
  MAIN_MPOS_GLYPH_HEIGHT = 14,
  MAIN_MPOS_TEXT_LENGTH = 10
};

enum {
  MAIN_STATUS_IDLE = 0,
  MAIN_STATUS_RUN,
  MAIN_STATUS_JOG,
  MAIN_STATUS_HOLD,
  MAIN_STATUS_ALARM,
  MAIN_STATUS_DOOR,
  MAIN_STATUS_HOMING,
  MAIN_STATUS_CHECK,
  MAIN_STATUS_SLEEP,
  MAIN_STATUS_UNKNOWN = 0xFF
};

static u8 mainControllerStatus(const char *state)
{
  if(strcmp(state, "Idle") == 0) return MAIN_STATUS_IDLE;
  if(strcmp(state, "Run") == 0) return MAIN_STATUS_RUN;
  if(strcmp(state, "Jog") == 0) return MAIN_STATUS_JOG;
  if(strcmp(state, "Hold") == 0) return MAIN_STATUS_HOLD;
  if(strcmp(state, "Alarm") == 0) return MAIN_STATUS_ALARM;
  if(strcmp(state, "Door") == 0) return MAIN_STATUS_DOOR;
  if(strcmp(state, "Home") == 0) return MAIN_STATUS_HOMING;
  if(strcmp(state, "Check") == 0) return MAIN_STATUS_CHECK;
  if(strcmp(state, "Sleep") == 0) return MAIN_STATUS_SLEEP;
  return MAIN_STATUS_UNKNOWN;
}

static u8 mainSegmentCharWidth(char ch)
{
  if(ch == ' ') return 4U;
  if(ch == '.') return 2U;
  if(ch == '-') return 4U;
  return (u8)((MAIN_MPOS_GLYPH_HEIGHT * 9U) / 17U);
}

static void drawMainMposText(u16 x, u16 y, const char *text)
{
  u16 totalWidth = 0U;
  const char *p = text;
  while(*p)
  {
    totalWidth += mainSegmentCharWidth(*p++);
    if(*p) totalWidth += 2U;
  }
  if(totalWidth < MAIN_MPOS_WIDTH)
    x += (MAIN_MPOS_WIDTH - totalWidth) / 2U;
  y += 1U;  /* Keep the original 1 px top inset; use the extra pixel below. */

  while(*text)
  {
    if(*text != ' ')
      FOCUS_DrawSegmentChar(x, y, MAIN_MPOS_GLYPH_HEIGHT, *text);
    x += mainSegmentCharWidth(*text++);
    if(*text) x += 2U;
  }
}

static void formatMainMpos(float value, char text[MAIN_MPOS_TEXT_LENGTH + 1])
{
  char digits[6];
  char formatted[11];
  uint8_t digitCount = 0;
  uint8_t length = 0;

  uint32_t hundredths =
    (uint32_t)((value < 0.0f ? -value : value) * 100.0f + 0.5f);

  uint32_t whole = hundredths / 100U;
  const uint8_t fraction = hundredths % 100U;

  do
  {
    digits[digitCount++] = (char)('0' + whole % 10U);
    whole /= 10U;
  } while(whole != 0U);

  if(value < 0.0f && hundredths != 0U)
    formatted[length++] = '-';

  while(digitCount > 0U)
    formatted[length++] = digits[--digitCount];

  formatted[length++] = '.';
  formatted[length++] = (char)('0' + fraction / 10U);
  formatted[length++] = (char)('0' + fraction % 10U);

  const uint8_t padding = MAIN_MPOS_TEXT_LENGTH - length;

  for(uint8_t i = 0; i < padding; i++)
    text[i] = ' ';

  for(uint8_t i = 0; i < length; i++)
    text[padding + i] = formatted[i];

  text[MAIN_MPOS_TEXT_LENGTH] = '\0';
}

void K40_DrawPositionLabel(bool wpos)
{
  CUSTOM_DrawBitmap(50U, 50U, 50U, 21U,
                    wpos ? K40_LABEL_WPOS_ADDR : K40_LABEL_MPOS_ADDR);
}

void MAINPAGE_DrawMPos(bool forceRedraw, u8 background)
{
  static float lastPos[3] = {0.0f, 0.0f, 0.0f};
  static bool lastValid = false;
  static bool hasDrawn = false;

  float x = lastPos[0];
  float y = lastPos[1];
  float z = lastPos[2];

  bool valid;

  if(background == 0U && mainShowWPos)
    valid = parseAckGetFreshWPos(MAIN_STATUS_MAX_AGE, &x, &y, &z);
  else
    valid = parseAckGetFreshMPos(MAIN_STATUS_MAX_AGE, &x, &y, &z);

  if(!forceRedraw && hasDrawn && valid == lastValid
     && (!valid || (lastPos[0] == x
                 && lastPos[1] == y
                 && lastPos[2] == z)))
    return;

  hasDrawn = true;
  lastValid = valid;

  lastPos[0] = x;
  lastPos[1] = y;
  lastPos[2] = z;

  for(u8 row = 0; row < 3; row++)
  {
    const u16 y = (row == 0U) ? 79U : (u16)(80U + row * 25U);

    if(background == 1U)
      HOMEPAGE_RestoreRect(MAIN_MPOS_X, y, MAIN_MPOS_WIDTH, MAIN_MPOS_HEIGHT);
    else if(background == 2U)
      ORIGINPAGE_RestoreRect(MAIN_MPOS_X, y, MAIN_MPOS_WIDTH, MAIN_MPOS_HEIGHT);
    else
      MAINPAGE_RestoreRect(MAIN_MPOS_X, y, MAIN_MPOS_WIDTH, MAIN_MPOS_HEIGHT);
  }

  if(valid)
  {
    char value[MAIN_MPOS_TEXT_LENGTH + 1];

    formatMainMpos(x, value);
    drawMainMposText(MAIN_MPOS_X, 79, value);

    formatMainMpos(y, value);
    drawMainMposText(MAIN_MPOS_X, 105, value);

    formatMainMpos(z, value);
    drawMainMposText(MAIN_MPOS_X, 130, value);
  }
}

/*
 * Draw live WPos in the lower coordinate panel of 03_ORIGIN.bmp.
 * Values are available only when MPos and WCO were received together.
 */
void MAINPAGE_DrawWPos(bool forceRedraw)
{
  static float lastPos[3] = {0.0f, 0.0f, 0.0f};
  static bool lastValid = false;
  static bool hasDrawn = false;
  const u16 rowY[3] = {190U, 216U, 241U};
  float x = lastPos[0], y = lastPos[1], z = lastPos[2];
  bool valid = parseAckGetFreshWPos(MAIN_STATUS_MAX_AGE, &x, &y, &z);

  if(!forceRedraw && hasDrawn && valid == lastValid
     && (!valid || (lastPos[0] == x && lastPos[1] == y && lastPos[2] == z)))
    return;

  hasDrawn = true;
  lastValid = valid;
  lastPos[0] = x; lastPos[1] = y; lastPos[2] = z;

  for(u8 row = 0; row < 3; row++)
    ORIGINPAGE_RestoreRect(MAIN_MPOS_X, rowY[row], MAIN_MPOS_WIDTH, MAIN_MPOS_HEIGHT);

  if(valid)
  {
    char value[MAIN_MPOS_TEXT_LENGTH + 1];
    formatMainMpos(x, value); drawMainMposText(MAIN_MPOS_X, rowY[0], value);
    formatMainMpos(y, value); drawMainMposText(MAIN_MPOS_X, rowY[1], value);
    formatMainMpos(z, value); drawMainMposText(MAIN_MPOS_X, rowY[2], value);
  }
}

/*
 * Draw connection and controller status.
 *
 * forceRedraw = true:
 *   Always redraw both status areas.
 *
 * forceRedraw = false:
 *   Redraw only when the status changes.
 */
void MAINPAGE_DrawStatus(bool forceRedraw, u8 background)
{
  bool connected = parseAckConnectionFresh(MAIN_STATUS_MAX_AGE);

  u8 connectionState = connected ? 0 : 1;

  u8 controllerState = connected
    ? mainControllerStatus(parseAckMachineState())
    : MAIN_STATUS_UNKNOWN;

  static u8 oldConnection = 0xFF;
  static u8 oldController = 0xFE;

  if(forceRedraw || oldConnection != connectionState)
  {
    MAINPAGE_DrawConnectionStatus(connectionState);
    oldConnection = connectionState;
  }

  if(forceRedraw || oldController != controllerState)
  {
    if(controllerState == MAIN_STATUS_UNKNOWN)
    {
      if(background == 1U)
        HOMEPAGE_RestoreRect(32, 297, 358, 18);
      else if(background == 2U)
        ORIGINPAGE_RestoreRect(32, 297, 358, 18);
      else if(background == 3U)
        AIRPAGE_RestoreRect(32, 297, 358, 18);
      else
        MAINPAGE_RestoreRect(32, 297, 358, 18);
    }
    else
      MAINPAGE_DrawBottomStatus(controllerState);

    oldController = controllerState;
  }
}

/* MAIN 1 layout: HOME / JOG / ORIGIN / CABIN LIGHT, then
 * FOCUS / TEST LASER / wide STOP. STOP is part of the scene background. */
static void mainPageDrawMain1Buttons(void)
{
  CUSTOM_DrawBitmap(6U, 160U, M_BTN_HOME_WIDTH, M_BTN_HOME_HEIGHT,
                    M_BTN_HOME_ADDR);
  CUSTOM_DrawBitmap(124U, 160U, M_BTN_JOG_WIDTH, M_BTN_JOG_HEIGHT,
                    M_BTN_JOG_ADDR);
  CUSTOM_DrawBitmap(242U, 160U, M_BTN_ORIGIN_WIDTH, M_BTN_ORIGIN_HEIGHT,
                    M_BTN_ORIGIN_ADDR);
  CUSTOM_DrawBitmap(360U, 160U, MAIN2_BUTTON_WIDTH, MAIN2_BUTTON_HEIGHT,
                    main2CabinLightOn ? MAIN2_BTN_CABIN_LIGHT_ON_ADDR
                                      : MAIN2_BTN_CABIN_LIGHT_OFF_ADDR);
  CUSTOM_DrawBitmap(6U, 225U, M_BTN_FOCUS_WIDTH, M_BTN_FOCUS_HEIGHT,
                    M_BTN_FOCUS_ADDR);
  CUSTOM_DrawBitmap(124U, 225U, M_BTN_TEST_LASER_WIDTH,
                    M_BTN_TEST_LASER_HEIGHT, M_BTN_TEST_LASER_ADDR);
  main1DrawnCabinState = main2CabinLightOn ? 1U : 0U;
}

static void main2DrawCabinIcon(void)
{
  const u32 address = main2CabinLightOn ? MAIN2_BTN_CABIN_LIGHT_ON_ADDR
                                        : MAIN2_BTN_CABIN_LIGHT_OFF_ADDR;
  CUSTOM_DrawBitmap(6U, 160U, MAIN2_BUTTON_WIDTH, MAIN2_BUTTON_HEIGHT, address);
  main2DrawnCabinState = main2CabinLightOn ? 1U : 0U;
}

static void main2DrawHoldCycleIcon(void)
{
  bool held = parseAckConnectionFresh(MAIN_STATUS_MAX_AGE)
           && strcmp(parseAckMachineState(), "Hold") == 0;
  CUSTOM_DrawBitmap(6U, 225U, MAIN2_BUTTON_WIDTH, MAIN2_BUTTON_HEIGHT,
                    held ? MAIN2_BTN_CYCLE_START_ADDR : MAIN2_BTN_HOLD_ADDR);
  main2DrawnHoldCycleState = held ? 1U : 0U;
}

static void main2DrawLockIcon(void)
{
  bool connected = parseAckConnectionFresh(MAIN_STATUS_MAX_AGE);
  bool locked = !connected || strcmp(parseAckMachineState(), "Alarm") == 0;
  u8 state;
  u32 phase;
  u32 address;

  if(!locked)
  {
    state = 0U; /* unlocked / green */
    address = MAIN2_BTN_UNLOCK_GREEN_ADDR;
  }
  else
  {
    /* OS_GetTime() ticks every 10 ms: 75 ticks red, then 25 yellow. */
    phase = OS_GetTime() % 100U;
    if(phase < 75U)
    {
      state = 1U;
      address = MAIN2_BTN_LOCK_RED_ADDR;
    }
    else
    {
      state = 2U;
      address = MAIN2_BTN_LOCK_YELLOW_ADDR;
    }
  }

  CUSTOM_DrawBitmap(124U, 225U, MAIN2_BUTTON_WIDTH, MAIN2_BUTTON_HEIGHT,
                    address);
  main2DrawnLockState = state;
}

static void mainPageDrawMain2Buttons(void)
{
  /* Main 2 overlays the same six cells as Main 1; STOP stays untouched. */
  /* Top row: CABIN LIGHT (duplicated), AIR/EXHAUST, JOB, MATERIAL TEST. */
  CUSTOM_DrawBitmap(124U, 160U, MAIN2_BUTTON_WIDTH, MAIN2_BUTTON_HEIGHT,
                    M_BTN_AIR_EXHAUST_ADDR);
  CUSTOM_DrawBitmap(242U, 160U, MAIN2_BUTTON_WIDTH, MAIN2_BUTTON_HEIGHT,
                    MAIN2_BTN_JOB_ADDR);
  CUSTOM_DrawBitmap(360U, 160U, MAIN2_BUTTON_WIDTH, MAIN2_BUTTON_HEIGHT,
                    MAIN2_BTN_MATERIAL_TEST_ADDR);

  main2DrawnCabinState = MAIN2_DRAWN_UNKNOWN;
  main2DrawnHoldCycleState = MAIN2_DRAWN_UNKNOWN;
  main2DrawnLockState = MAIN2_DRAWN_UNKNOWN;
  main2DrawCabinIcon();
  main2DrawHoldCycleIcon();
  main2DrawLockIcon();
}

static void main2PollCommandResults(void)
{
  GCM_RESULT result;

  if(main2CabinCommandPending)
  {
    if(!GrblComm_GetRequestResult(main2CabinRequestId, &result))
    {
      main2CabinCommandPending = false;
    }
    else if(result != GCM_RESULT_PENDING)
    {
      if(result == GCM_RESULT_OK)
        main2CabinLightOn = main2CabinPendingTarget;
      main2CabinCommandPending = false;
      main2DrawnCabinState = MAIN2_DRAWN_UNKNOWN;
    }
  }

  if(main2UnlockCommandPending)
  {
    if(!GrblComm_GetRequestResult(main2UnlockRequestId, &result)
       || result != GCM_RESULT_PENDING)
    {
      main2UnlockCommandPending = false;
      main2DrawnLockState = MAIN2_DRAWN_UNKNOWN;
    }
  }
}

static void main2RefreshDynamicIcons(void)
{
  bool connected;
  bool held;
  bool locked;
  u8 holdState;
  u8 lockState;
  u32 phase;

  main2PollCommandResults();
  connected = parseAckConnectionFresh(MAIN_STATUS_MAX_AGE);
  held = connected && strcmp(parseAckMachineState(), "Hold") == 0;
  holdState = held ? 1U : 0U;

  if(main2Active)
  {
    if(main2DrawnCabinState != (main2CabinLightOn ? 1U : 0U))
      main2DrawCabinIcon();
  }
  else if(main1DrawnCabinState != (main2CabinLightOn ? 1U : 0U))
  {
    CUSTOM_DrawBitmap(360U, 160U, MAIN2_BUTTON_WIDTH, MAIN2_BUTTON_HEIGHT,
                      main2CabinLightOn ? MAIN2_BTN_CABIN_LIGHT_ON_ADDR
                                        : MAIN2_BTN_CABIN_LIGHT_OFF_ADDR);
    main1DrawnCabinState = main2CabinLightOn ? 1U : 0U;
  }

  if(!main2Active)
    return;

  if(main2DrawnHoldCycleState != holdState)
    main2DrawHoldCycleIcon();

  locked = !connected || strcmp(parseAckMachineState(), "Alarm") == 0;
  if(!locked)
    lockState = 0U;
  else
  {
    phase = OS_GetTime() % 100U;
    lockState = (phase < 75U) ? 1U : 2U;
  }

  if(main2DrawnLockState != lockState)
    main2DrawLockIcon();
}

static void mainCabinLightToggle(void)
{
  GCM_REQUEST_ID requestId;

  if(main2CabinCommandPending)
    return;

  main2CabinPendingTarget = !main2CabinLightOn;
  if(GrblComm_SubmitLine(main2CabinPendingTarget ? "M64 P0" : "M65 P0",
                         &requestId))
  {
    main2CabinRequestId = requestId;
    main2CabinCommandPending = true;
  }
}

static void main2HandleButton(u8 key)
{
  GCM_REQUEST_ID requestId;
  const char *state;

  switch(key)
  {
    case MAIN2_CABIN_LIGHT_LEFT:
      mainCabinLightToggle();
      break;

    case MAIN2_MATERIAL_TEST:
      if(!mainLaserModeIsEnabled())
      {
        mainShowLaserModeWarning();
        break;
      }
      infoMenu.menu[++infoMenu.cur] = menuMaterialTest;
      break;

    case MAIN2_AIR_FUME:
      infoMenu.menu[++infoMenu.cur] = menuAirFume;
      break;

    case MAIN2_HOLD_CYCLE:
      if(!parseAckConnectionFresh(MAIN_STATUS_MAX_AGE))
        break;
      state = parseAckMachineState();
      if(strcmp(state, "Hold") == 0)
        (void)GrblComm_SendRealtime((uint8_t)'~'); /* Cycle Start / resume */
      else
        (void)GrblComm_SendRealtime((uint8_t)'!'); /* Feed Hold */
      break;

    case MAIN2_LOCK_UNLOCK:
      if(main2UnlockCommandPending
         || !parseAckConnectionFresh(MAIN_STATUS_MAX_AGE))
        break;
      if(strcmp(parseAckMachineState(), "Alarm") == 0
         && GrblComm_SubmitLine("$X", &requestId))
      {
        main2UnlockRequestId = requestId;
        main2UnlockCommandPending = true;
      }
      break;

    case MAIN2_JOB:
      if(!mainLaserModeIsEnabled())
      {
        mainShowLaserModeWarning();
        break;
      }
      infoMenu.menu[++infoMenu.cur] = menuJob;
      break;

    default:
      break;
  }
}

enum {
  MAIN_STOP_IDLE = 0,
  MAIN_STOP_WAIT_RESET,
  MAIN_STOP_UNLOCK_SENT
};

#define MAIN_STOP_TIMEOUT_TICKS 1000U
static u8 mainStopState = MAIN_STOP_IDLE;
static u32 mainStopStamp = 0U;

static void mainStopHandle(void)
{
  switch(mainStopState)
  {
    case MAIN_STOP_IDLE:
      break;

    case MAIN_STOP_WAIT_RESET:
      if(infoHost.connected && parseAckStatusFresh(100U))
      {
        if(GrblComm_QueueFormatted("$X\n"))
        {
          mainStopStamp = OS_GetTime();
          mainStopState = MAIN_STOP_UNLOCK_SENT;
        }
      }
      else if((u32)(OS_GetTime() - mainStopStamp) >= MAIN_STOP_TIMEOUT_TICKS)
      {
        mainStopState = MAIN_STOP_IDLE;
      }
      break;

    case MAIN_STOP_UNLOCK_SENT:
      if(!GrblComm_IsBusy()
         || (u32)(OS_GetTime() - mainStopStamp) >= MAIN_STOP_TIMEOUT_TICKS)
      {
        mainStopState = MAIN_STOP_IDLE;
      }
      break;

    default:
      mainStopState = MAIN_STOP_IDLE;
      break;
  }
}

void menuMain(void)
{
  u16 key;

  u32 lastPosRefresh;
  u32 lastStatusDraw;

  mainStopState = MAIN_STOP_IDLE;
  mainStopStamp = 0;

  TSC_ReDrawTouchItem = mainTouchNoRedraw;

  MAINPAGE_ReadDisplay();
  mainShowWPos = false;
  K40_DrawPositionLabel(false);
  main1DrawnCabinState = MAIN2_DRAWN_UNKNOWN;
  main2DrawnCabinState = MAIN2_DRAWN_UNKNOWN;
  if(main2Active)
    mainPageDrawMain2Buttons();
  else
    mainPageDrawMain1Buttons();

  /* Force redraw after restoring the static MainPage background. */
  MAINPAGE_DrawMPos(true, false);
  MAINPAGE_DrawStatus(true, false);

  lastPosRefresh = OS_GetTime();
  lastStatusDraw = OS_GetTime();

  while(infoMenu.menu[infoMenu.cur] == menuMain)
  {
    key = KEY_GetValue(10, mainTouchRect);

    switch(key)
    {
      case MAIN_LOGO_SWAP:
        main2Active = !main2Active;
        if(main2Active)
          mainPageDrawMain2Buttons();
        else
        {
          main1DrawnCabinState = MAIN2_DRAWN_UNKNOWN;
          mainPageDrawMain1Buttons();
        }
        break;

      case MAIN_STOP:
        /* STOP is shared and remains active in both icon configurations. */
        if(mainStopState == MAIN_STOP_IDLE)
        {
          mainStopState = MAIN_STOP_WAIT_RESET;
          mainStopStamp = OS_GetTime();
          GrblComm_SoftReset();
        }
        break;

      case MAIN_SETTINGS:
        infoMenu.menu[++infoMenu.cur] = menuSettings;
        break;

      case MAIN_POSITION_TOGGLE:
        mainShowWPos = !mainShowWPos;
        K40_DrawPositionLabel(mainShowWPos);
        MAINPAGE_DrawMPos(true, false);
        break;

      default:
        if(key <= MAIN_LASER)
        {
          if(main2Active)
          {
            main2HandleButton(key);
          }
          else
          {
            /* MAIN 1 follows the revised physical button layout. */
            switch(key)
            {
              case MAIN_HOME:
                if(strcmp(parseAckControllerName(), "grblHAL") == 0)
                {
                  int homingEnable = 0;
                  if(!parseAckGetGrblHalHomingSetting(22U, &homingEnable)
                     || homingEnable != 3)
                  {
                    mainShowHomingConfigWarning();
                    break;
                  }
                }
                infoMenu.menu[++infoMenu.cur] = menuHome;
                break;
              case MAIN_JOG:         infoMenu.menu[++infoMenu.cur] = menuMove; break;
              case MAIN_ORIGIN:      infoMenu.menu[++infoMenu.cur] = menuOrigin; break;
              case MAIN_CABIN_LIGHT: mainCabinLightToggle(); break;
              case MAIN_FOCUS:       infoMenu.menu[++infoMenu.cur] = menuFocus; break;
              case MAIN_LASER:       infoMenu.menu[++infoMenu.cur] = menuLaser; break;
              default: break;
            }
          }
        }
        break;
    }

    mainStopHandle();
    main2RefreshDynamicIcons();

    /*
     * Controller status polling is now centralized
     * in ControllerMonitor_Task(), called by loopProcess().
     */

    if((OS_GetTime() - lastPosRefresh) >= MAIN_DISPLAY_REFRESH)
    {
      MAINPAGE_DrawMPos(false, false);
      lastPosRefresh = OS_GetTime();
    }

    if((OS_GetTime() - lastStatusDraw) >= MAIN_DISPLAY_REFRESH)
    {
      MAINPAGE_DrawStatus(false, false);

      if(!parseAckConnectionFresh(MAIN_STATUS_MAX_AGE))
        infoHost.connected = false;

      lastStatusDraw = OS_GetTime();
    }

    loopProcess();
  }
}