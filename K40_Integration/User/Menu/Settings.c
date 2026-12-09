#include "Settings.h"
#include "includes.h"
#include "Hal/w25qxx.h"
#include "Focus.h"
#include "FocusStore.h"
#include "ExitButton.h"
#include "GrblComm.h"
#include "parseACK.h"
#include "serialLog.h"
#include <stdio.h>
#include <string.h>

static void menuXyzDiagnostics(void);
static void menuJogDirections(void);
static void menuCommunication(void);

/* Global counter of SPI flash bytes written during the last asset update. */
extern uint32_t g_spiFlashUsedBytes;

SETTINGS infoSettings;

/* Debug override: volatile and reset after every reboot. */
static uint8_t forceHomingDebugEnabled = 1U;

uint8_t settingsForceHomingDebugEnabled(void)
{
  return forceHomingDebugEnabled;
}

#define VER  "V1.0"

/* RGB565 palette matching the simulator Settings screens */
#define SETTINGS_BG_COLOR            BLACK
#define SETTINGS_CYAN                0x073FU /* #00E5FF */
#define SETTINGS_TILE_BG             0x08E5U /* #0B1D2C */
#define SETTINGS_TILE_BORDER         0x1A4DU /* #1F4B6E */
#define SETTINGS_TILE_ACTIVE_BG      0x124BU /* #114B5F */
#define SETTINGS_TILE_ACTIVE_BORDER  0x073FU /* #00E5FF */
#define SETTINGS_BTN_BLUE            0x09EBU /* #0F3D5E */
#define SETTINGS_GREEN               0x4EF0U /* #4ADE80 */
#define SETTINGS_RED                 0xF38EU /* #F87171 */
#define SETTINGS_SLATE               0xCE79U /* #CBD5E1 */
#define SETTINGS_MUTED               0x9517U /* #94A3B8 */
#define SETTINGS_HOMED_GREEN         0xA7B7U /* #A3F7BF */

#define SETTINGS_STATUS_REFRESH_TICKS 25U
#define SETTINGS_EXIT_X               359U
#define SETTINGS_EXIT_Y               226U

/* --- SHARED K40 CHROME & TILE HELPERS --- */

static void settingsDrawText(uint16_t x, uint16_t y, const char *text,
                             uint16_t color, uint16_t bgColor)
{
  K40_GUI_SetColor(color);
  K40_GUI_SetBkColor(bgColor);
  K40_GUI_DispString(x, y, (u8 *)text, 0);
  K40_GUI_SetColor(WHITE);
  K40_GUI_SetBkColor(SETTINGS_BG_COLOR);
}

static void settingsDrawBaseChrome(void)
{
  K40_GUI_Clear(SETTINGS_BG_COLOR);
  CUSTOM_DrawBitmap(3U, 0U, C_TOP_BAR_WIDTH, C_TOP_BAR_HEIGHT, C_TOP_BAR_ADDR);
  CUSTOM_DrawBitmap(3U, 293U, C_BOTTOM_BAR_WIDTH, C_BOTTOM_BAR_HEIGHT,
                    C_BOTTOM_BAR_ADDR);
  MAINPAGE_DrawStatus(true, 0U);
}

static void settingsGetTileRect(uint8_t idx, K40_GUI_RECT *rect)
{
  uint8_t col = (uint8_t)(idx % 2U);
  uint8_t row = (uint8_t)(idx / 2U);
  uint16_t x = (uint16_t)(14U + (uint16_t)col * 230U);
  uint16_t y = (uint16_t)(84U + (uint16_t)row * 46U);
  rect->x0 = (int16_t)x;
  rect->y0 = (int16_t)y;
  rect->x1 = (int16_t)(x + 220U);
  rect->y1 = (int16_t)(y + 38U);
}

static void settingsDrawMenuTile(uint8_t idx, const char *title,
                                 const char *value, bool active)
{
  K40_GUI_RECT rect;
  char label[32];
  uint16_t bg = active ? SETTINGS_TILE_ACTIVE_BG : SETTINGS_TILE_BG;
  uint16_t border = active ? SETTINGS_TILE_ACTIVE_BORDER : SETTINGS_TILE_BORDER;

  settingsGetTileRect(idx, &rect);
  K40_GUI_FillRectColor((uint16_t)(rect.x0 + 1), (uint16_t)(rect.y0 + 1),
                    (uint16_t)(rect.x1 - 1), (uint16_t)(rect.y1 - 1), bg);
  K40_GUI_SetColor(border);
  K40_GUI_DrawRect(rect.x0, rect.y0, rect.x1, rect.y1);

  if(value != NULL && value[0] != '\0')
    (void)snprintf(label, sizeof(label), "%s: %s", title, value);
  else
    (void)snprintf(label, sizeof(label), "%s", title);

  label[17] = '\0'; /* Fits 220 px tile cleanly with 12x24 ASCII font. */
  settingsDrawText((uint16_t)(rect.x0 + 8), (uint16_t)(rect.y0 + 7),
                   label, WHITE, bg);
}

#define SETTINGS_BACK_X   344U
#define SETTINGS_BACK_Y   248U
#define SETTINGS_BACK_W   MP_BACK_NORMAL_WIDTH
#define SETTINGS_BACK_H   MP_BACK_NORMAL_HEIGHT

static void settingsInitBackButton(uint8_t key)
{
  K40_ExitButton_InitCustomStates(
    key, SETTINGS_BACK_X, SETTINGS_BACK_Y,
    MP_BACK_PRESSED_WIDTH, MP_BACK_PRESSED_HEIGHT,
    MP_BACK_NORMAL_ADDR, SETTINGS_BACK_X, SETTINGS_BACK_Y,
    MP_BACK_NORMAL_WIDTH, MP_BACK_NORMAL_HEIGHT,
    MP_BACK_PRESSED_ADDR);
}

static const K40_GUI_RECT settingsGridTouchRects[] = {
  {14, 84, 234, 122},
  {244, 84, 464, 122},
  {14, 130, 234, 168},
  {244, 130, 464, 168},
  {14, 176, 234, 214},
  {244, 176, 464, 214},
  {SETTINGS_BACK_X, SETTINGS_BACK_Y, SETTINGS_BACK_X + SETTINGS_BACK_W - 1U,
   SETTINGS_BACK_Y + SETTINGS_BACK_H - 1U}
};

static const K40_GUI_RECT settingsBackOnlyRects[] = {
  {SETTINGS_BACK_X, SETTINGS_BACK_Y, SETTINGS_BACK_X + SETTINGS_BACK_W - 1U,
   SETTINGS_BACK_Y + SETTINGS_BACK_H - 1U}
};

/* --- FLASH MEMORY HELPERS --- */

extern uint32_t _etext;
#define FLASH_START_ADDR  0x0800C000UL /* MKS bootloader/application boundary */
#define FLASH_TOTAL_SIZE  (464UL * 1024UL) /* 512 KiB STM32F407 minus 48 KiB */

static uint32_t getFlashUsedSize(void)
{
  return (uint32_t)&_etext - FLASH_START_ADDR;
}

static uint32_t getExternalFlashSize(void)
{
  uint32_t id = W25Qxx_ReadID();
  uint8_t capacity = (id >> 16) & 0xFFU;
  if(capacity >= 0x10U && capacity <= 0x1FU)
    return (1UL << capacity);
  return 8UL * 1024UL * 1024UL;
}

static void uintToStr(uint32_t value, char *buffer)
{
  char temp[12];
  uint8_t i = 0U;
  uint8_t j = 0U;

  if(value == 0U)
  {
    buffer[0] = '0';
    buffer[1] = '\0';
    return;
  }
  while(value > 0U)
  {
    temp[i++] = (char)('0' + (value % 10U));
    value /= 10U;
  }
  while(i > 0U)
    buffer[j++] = temp[--i];
  buffer[j] = '\0';
}

/* --- MEMORY / FLASH INFO SCREEN --- */

static void memoryInfoDrawPage(void)
{
  char line[64];
  char pctBuf[8];
  uint16_t fillWidth;

  uint32_t total = FLASH_TOTAL_SIZE;
  uint32_t used = getFlashUsedSize();
  uint8_t percent = (uint8_t)((used * 100UL) / total);

  uint32_t extTotal = getExternalFlashSize();
  uint32_t extUsed = g_spiFlashUsedBytes;
  uint8_t extPercent;
  if(extUsed > extTotal)
    extUsed = extTotal;
  extPercent = (uint8_t)((extUsed * 100UL) / extTotal);
  uint32_t id = W25Qxx_ReadID();

  settingsDrawBaseChrome();
  settingsDrawText(16U, 52U, "W25Q FLASH & STORAGE INFO",
                   SETTINGS_CYAN, SETTINGS_BG_COLOR);

  (void)snprintf(line, sizeof(line), "STM32: %lu/%lu KB (Free %lu)",
                 (unsigned long)(used / 1024UL),
                 (unsigned long)(total / 1024UL),
                 (unsigned long)((total > used ? (total - used) : 0UL) / 1024UL));
  settingsDrawText(16U, 82U, line, WHITE, SETTINGS_BG_COLOR);

  K40_GUI_SetColor(SETTINGS_TILE_BORDER);
  K40_GUI_DrawRect(16, 108, 340, 122);
  fillWidth = (uint16_t)((322UL * percent) / 100UL);
  if(fillWidth > 0U)
    K40_GUI_FillRectColor(17U, 109U, (uint16_t)(17U + fillWidth), 121U, RED);
  (void)snprintf(pctBuf, sizeof(pctBuf), "%u%%", (unsigned)percent);
  settingsDrawText(350U, 103U, pctBuf, WHITE, SETTINGS_BG_COLOR);

  (void)snprintf(line, sizeof(line), "SPI %06lX: %lu/%lu KB Free %lu",
                 (unsigned long)(id & 0xFFFFFFUL),
                 (unsigned long)(extUsed / 1024UL),
                 (unsigned long)(extTotal / 1024UL),
                 (unsigned long)((extTotal > extUsed ? extTotal - extUsed : 0UL) / 1024UL));
  settingsDrawText(16U, 132U, line, SETTINGS_GREEN, SETTINGS_BG_COLOR);

  K40_GUI_SetColor(SETTINGS_TILE_BORDER);
  K40_GUI_DrawRect(16, 158, 340, 172);
  fillWidth = (uint16_t)((322UL * extPercent) / 100UL);
  if(fillWidth > 0U)
    K40_GUI_FillRectColor(17U, 159U, (uint16_t)(17U + fillWidth), 171U, BLUE);
  (void)snprintf(pctBuf, sizeof(pctBuf), "%u%%", (unsigned)extPercent);
  settingsDrawText(350U, 153U, pctBuf, WHITE, SETTINGS_BG_COLOR);
}

void menuMemoryInfo(void)
{
  uint32_t lastRefresh = OS_GetTime();

  TSC_ReDrawTouchItem = K40_ExitButton_TouchCallback;
  memoryInfoDrawPage();
  settingsInitBackButton(0U);

  while(infoMenu.menu[infoMenu.cur] == menuMemoryInfo)
  {
    (void)KEY_GetValue(
      (uint8_t)(sizeof(settingsBackOnlyRects) / sizeof(settingsBackOnlyRects[0])),
      settingsBackOnlyRects);

    if(K40_ExitButton_ShouldExit())
    {
      infoMenu.cur--;
      break;
    }

    if((uint32_t)(OS_GetTime() - lastRefresh) >= SETTINGS_STATUS_REFRESH_TICKS)
    {
      MAINPAGE_DrawStatus(false, 0U);
      lastRefresh = OS_GetTime();
    }
    loopProcess();
  }
}

/* --- SCREEN / FIRMWARE INFO --- */

static void infoDrawPage(void)
{
  char line[64];
  float tx = 0.0f, ty = 0.0f, tz = 0.0f;
  float fx = 0.0f, fy = 0.0f, fz = 0.0f;
  bool hasX = parseAckGetAxisMaxTravel('X', &tx);
  bool hasY = parseAckGetAxisMaxTravel('Y', &ty);
  bool hasZ = parseAckGetAxisMaxTravel('Z', &tz);
  bool hasFx = parseAckGetAxisMaxFeedRate('X', &fx);
  bool hasFy = parseAckGetAxisMaxFeedRate('Y', &fy);
  bool hasFz = parseAckGetAxisMaxFeedRate('Z', &fz);
  float laserMax = 0.0f;
  bool hasLaserMax = parseAckGetLaserMaxPower(&laserMax);
  bool laserMode = false;
  bool hasLaserMode = parseAckGetLaserMode(&laserMode);

  settingsDrawBaseChrome();
  settingsDrawText(16U, 52U, "FIRMWARE & MACHINE INFO",
                   SETTINGS_CYAN, SETTINGS_BG_COLOR);
  settingsDrawText(16U, 82U, "Board: MKS TFT35 " VER " (STM32F407)",
                   WHITE, SETTINGS_BG_COLOR);
  settingsDrawText(16U, 106U,
                   "FW: K40 " STRINGIFY(SOFTWARE_VERSION) " " __DATE__,
                   SETTINGS_SLATE, SETTINGS_BG_COLOR);

  if(hasX && hasY && hasZ)
    (void)snprintf(line, sizeof(line), "Bed: X=%u Y=%u Z=%u mm",
                   (unsigned)(tx + 0.5f), (unsigned)(ty + 0.5f),
                   (unsigned)(tz + 0.5f));
  else
    (void)snprintf(line, sizeof(line), "Bed: WAITING $$ TRAVEL");
  settingsDrawText(16U, 130U, line, SETTINGS_SLATE, SETTINGS_BG_COLOR);

  if(hasFx && hasFy && hasFz)
    (void)snprintf(line, sizeof(line), "Feed: X=%u Y=%u Z=%u mm/min",
                   (unsigned)(fx + 0.5f), (unsigned)(fy + 0.5f),
                   (unsigned)(fz + 0.5f));
  else
    (void)snprintf(line, sizeof(line), "Feed: WAITING $110-$112");
  settingsDrawText(16U, 154U, line, SETTINGS_SLATE, SETTINGS_BG_COLOR);

  if(hasLaserMax)
    (void)snprintf(line, sizeof(line), "Laser Max S:%u ($32=%s)",
                   (unsigned)(laserMax + 0.5f),
                   hasLaserMode ? (laserMode ? "1" : "0") : "?");
  else
    (void)snprintf(line, sizeof(line), "Laser Max S: -- ($32=%s)",
                   hasLaserMode ? (laserMode ? "1" : "0") : "?");
  settingsDrawText(16U, 178U, line, SETTINGS_SLATE, SETTINGS_BG_COLOR);

  if(parseAckControllerFirmwareVersionValid())
  {
    char version[40];
    const char *controller = parseAckControllerName();
    if(!parseAckGetControllerFirmwareVersion(version, sizeof(version)))
      (void)snprintf(version, sizeof(version), "UNKNOWN VERSION");
    if(controller != NULL
       && (strcmp(controller, "grblHAL") == 0
           || strcmp(controller, "FluidNC") == 0))
      (void)snprintf(line, sizeof(line), "Controller FW: %.10s %.24s",
                     controller, version);
    else
      (void)snprintf(line, sizeof(line), "Controller FW: IDENTIFYING");
  }
  else
  {
    const char *controller = parseAckControllerName();
    if(controller != NULL
       && (strcmp(controller, "grblHAL") == 0
           || strcmp(controller, "FluidNC") == 0))
      (void)snprintf(line, sizeof(line), "Controller: %.18s / WAITING $I",
                     controller);
    else
      (void)snprintf(line, sizeof(line), "Controller FW: WAITING $I");
  }
  settingsDrawText(16U, 202U, line, SETTINGS_SLATE, SETTINGS_BG_COLOR);

  settingsDrawText(16U, 230U, "Credits: ENNIO SESANA 2026",
                   SETTINGS_CYAN, SETTINGS_BG_COLOR);
}

void menuInfo(void)
{
  uint32_t lastRefresh = OS_GetTime();

  TSC_ReDrawTouchItem = K40_ExitButton_TouchCallback;
  infoDrawPage();
  settingsInitBackButton(0U);

  while(infoMenu.menu[infoMenu.cur] == menuInfo)
  {
    (void)KEY_GetValue(
      (uint8_t)(sizeof(settingsBackOnlyRects) / sizeof(settingsBackOnlyRects[0])),
      settingsBackOnlyRects);

    if(K40_ExitButton_ShouldExit())
    {
      infoMenu.cur--;
      break;
    }

    if((uint32_t)(OS_GetTime() - lastRefresh) >= SETTINGS_STATUS_REFRESH_TICKS)
    {
      MAINPAGE_DrawStatus(false, 0U);
      lastRefresh = OS_GetTime();
    }
    loopProcess();
  }
}

/* --- COMMUNICATION SCREEN --- */

#define XYZ_DIAG_REPORT_CHARS 31U
#define XYZ_DIAG_REPORT_ROWS  3U
#define COMM_REPORT_ROWS      4U
#define XYZ_DIAG_BACK         0U

static bool xyzDiagnosticsGetReportLine(const PARSEACK_DIAGNOSTICS *diagnostics,
                                        uint16_t targetRow, char *line);

static const K40_GUI_RECT commTouchRects[] = {
  {SETTINGS_BACK_X, SETTINGS_BACK_Y, SETTINGS_BACK_X + SETTINGS_BACK_W - 1U,
   SETTINGS_BACK_Y + SETTINGS_BACK_H - 1U}
};

static void communicationDrawLive(void)
{
  PARSEACK_DIAGNOSTICS diag;
  char line[XYZ_DIAG_REPORT_CHARS + 1U];
  bool connected = parseAckConnectionFresh(100U) || infoHost.connected;

  parseAckGetDiagnostics(&diag, 100U);
  K40_GUI_FillRectColor(16U, 114U, 405U, 232U, SETTINGS_BG_COLOR);
  settingsDrawText(16U, 114U,
                   connected ? "Link State: CONNECTED" : "Link State: DISCONNECTED",
                   connected ? SETTINGS_GREEN : SETTINGS_RED,
                   SETTINGS_BG_COLOR);

  for(uint16_t row = 0U; row < COMM_REPORT_ROWS; row++)
  {
    uint16_t y = (uint16_t)(142U + row * 22U);
    K40_GUI_FillRectColor(16U, y, 405U, (uint16_t)(y + BYTE_HEIGHT), SETTINGS_BG_COLOR);
    if(xyzDiagnosticsGetReportLine(&diag, row, line))
      settingsDrawText(16U, y, line, SETTINGS_MUTED, SETTINGS_BG_COLOR);
  }
}

static void communicationDrawPage(void)
{
  settingsDrawBaseChrome();
  settingsDrawText(16U, 52U, "COMMUNICATION (UART / FLUIDNC)",
                   SETTINGS_CYAN, SETTINGS_BG_COLOR);
  settingsDrawText(16U, 86U, "Baud Rate: 115200 bps (8N1)",
                   WHITE, SETTINGS_BG_COLOR);
  communicationDrawLive();
}

static void menuCommunication(void)
{
  uint16_t key;
  uint32_t lastRefresh = OS_GetTime();

  TSC_ReDrawTouchItem = K40_ExitButton_TouchCallback;
  communicationDrawPage();
  settingsInitBackButton(0U);

  while(infoMenu.menu[infoMenu.cur] == menuCommunication)
  {
    key = KEY_GetValue(
      (uint8_t)(sizeof(commTouchRects) / sizeof(commTouchRects[0])),
      commTouchRects);

    if(key == 0U && K40_ExitButton_ShouldExit())
    {
      infoMenu.cur--;
      break;
    }

    if((uint32_t)(OS_GetTime() - lastRefresh) >= SETTINGS_STATUS_REFRESH_TICKS)
    {
      communicationDrawLive();
      MAINPAGE_DrawStatus(false, 0U);
      lastRefresh = OS_GetTime();
    }
    loopProcess();
  }
}

/* --- FOCUS RESET CONFIRMATION --- */

static const K40_GUI_RECT focusResetConfirmRects[] = {
  {45, 190, 220, 250},
  {260, 190, 435, 250}
};

static bool settingsConfirmFocusReset(void)
{
  uint16_t key;
  bool resetOk;

  TSC_ReDrawTouchItem = NULL;
  K40_GUI_Clear(SETTINGS_BG_COLOR);
  K40_GUI_SetColor(WHITE);
  K40_GUI_SetBkColor(SETTINGS_BG_COLOR);

  settingsDrawText(52U, 75U, "RESET FOCUS DATA?", SETTINGS_CYAN, SETTINGS_BG_COLOR);
  settingsDrawText(52U, 112U, "Clears all lens calibration", WHITE, SETTINGS_BG_COLOR);
  settingsDrawText(52U, 136U, "and saved material thickness.", WHITE, SETTINGS_BG_COLOR);

  K40_GUI_FillRectColor(46U, 191U, 219U, 249U, SETTINGS_TILE_BG);
  K40_GUI_SetColor(SETTINGS_TILE_BORDER);
  K40_GUI_DrawRect(45, 190, 220, 250);
  settingsDrawText(90U, 208U, "CONFIRM", SETTINGS_RED, SETTINGS_TILE_BG);

  K40_GUI_FillRectColor(261U, 191U, 434U, 249U, SETTINGS_TILE_BG);
  K40_GUI_SetColor(SETTINGS_TILE_BORDER);
  K40_GUI_DrawRect(260, 190, 435, 250);
  settingsDrawText(312U, 208U, "CANCEL", WHITE, SETTINGS_TILE_BG);

  while(infoMenu.menu[infoMenu.cur] == menuDevelopmentOptions)
  {
    key = KEY_GetValue(
      (uint8_t)(sizeof(focusResetConfirmRects) / sizeof(focusResetConfirmRects[0])),
      focusResetConfirmRects);

    if(key == 0U)
    {
      resetOk = FocusStore_Reset();
      if(resetOk)
        focusResetDataCache();

      K40_GUI_Clear(SETTINGS_BG_COLOR);
      settingsDrawText(75U, 115U,
                       resetOk ? "FOCUS DATA RESET" : "RESET FAILED",
                       resetOk ? SETTINGS_GREEN : SETTINGS_RED,
                       SETTINGS_BG_COLOR);
      settingsDrawText(75U, 155U, "Tap to return", WHITE, SETTINGS_BG_COLOR);

      while(!isPress())
        loopProcess();
      while(isPress())
        loopProcess();

      return resetOk;
    }
    else if(key == 1U)
    {
      return false;
    }

    loopProcess();
  }

  return false;
}

/* --- XYZ TELEMETRY DIAGNOSTICS --- */

static const K40_GUI_RECT xyzDiagnosticsTouchRects[] = {
  {SETTINGS_BACK_X, SETTINGS_BACK_Y, SETTINGS_BACK_X + SETTINGS_BACK_W - 1U,
   SETTINGS_BACK_Y + SETTINGS_BACK_H - 1U}
};

static bool xyzDiagnosticsLineBreak(char value)
{
  return value == '\r' || value == '\n';
}

static bool xyzDiagnosticsGetReportLine(const PARSEACK_DIAGNOSTICS *diagnostics,
                                        uint16_t targetRow, char *line)
{
  if(diagnostics->serialReportLength == 0U)
  {
    if(targetRow != 0U) return false;
    strcpy(line, "NO SERIAL REPORT");
    return true;
  }

  uint16_t offset = 0U;
  uint16_t row = 0U;
  while(offset < diagnostics->serialReportLength)
  {
    while(offset < diagnostics->serialReportLength
      && xyzDiagnosticsLineBreak(diagnostics->serialReport[offset]))
      offset++;
    if(offset >= diagnostics->serialReportLength) break;

    uint16_t start = offset;
    uint16_t chars = 0U;
    while(offset < diagnostics->serialReportLength
      && !xyzDiagnosticsLineBreak(diagnostics->serialReport[offset])
      && chars < XYZ_DIAG_REPORT_CHARS)
    {
      offset++;
      chars++;
    }

    if(row == targetRow)
    {
      memcpy(line, diagnostics->serialReport + start, chars);
      line[chars] = '\0';
      return true;
    }
    row++;
  }
  return false;
}

static void xyzDiagnosticsDrawReport(const PARSEACK_DIAGNOSTICS *diagnostics,
                                     uint16_t firstRow)
{
  char line[XYZ_DIAG_REPORT_CHARS + 1U];
  (void)firstRow;

  for(uint16_t row = 0U; row < XYZ_DIAG_REPORT_ROWS; row++)
  {
    const uint16_t y = (uint16_t)(76U + row * BYTE_HEIGHT);
    K40_GUI_FillRectColor(16U, y, 404U, (uint16_t)(y + BYTE_HEIGHT), SETTINGS_BG_COLOR);
    if(xyzDiagnosticsGetReportLine(diagnostics, (uint16_t)(firstRow + row), line))
      settingsDrawText(16U, y, line, SETTINGS_MUTED, SETTINGS_BG_COLOR);
  }
}

static bool xyzDiagnosticsValuesInRange(const PARSEACK_DIAGNOSTICS *diagnostics)
{
  for(uint8_t axis = 0U; axis < 3U; axis++)
  {
    const float value = diagnostics->mpos[axis];
    if(value != value || value < -100000.0f || value > 100000.0f)
      return false;
  }
  return diagnostics->mposValuesAvailable;
}

static void xyzDiagnosticsDrawAxisValue(uint16_t x, uint16_t y,
                                        const PARSEACK_DIAGNOSTICS *diagnostics,
                                        uint8_t axis)
{
  K40_GUI_FillRectColor(x, y, (uint16_t)(x + 120U), (uint16_t)(y + BYTE_HEIGHT),
                    SETTINGS_BG_COLOR);
  if(diagnostics->mposValuesAvailable && xyzDiagnosticsValuesInRange(diagnostics))
  {
    K40_GUI_SetColor(WHITE);
    K40_GUI_SetBkColor(SETTINGS_BG_COLOR);
    K40_GUI_DispFloat(x, y, diagnostics->mpos[axis], 6, 3);
  }
  else
  {
    settingsDrawText(x, y,
      diagnostics->mposFieldFound
        ? (diagnostics->numericParseOk ? "INV" : "ERR") : "N/A",
      SETTINGS_RED, SETTINGS_BG_COLOR);
  }
}

static void xyzDiagnosticsFormatAge(uint64_t ageMs, char *text)
{
  char reversed[20];
  uint8_t digits = 0U;
  uint8_t length = 0U;
  do
  {
    reversed[digits++] = (char)('0' + (ageMs % 10ULL));
    ageMs /= 10ULL;
  } while(ageMs != 0ULL);

  while(digits > 0U)
    text[length++] = reversed[--digits];
  strcpy(text + length, " ms");
}

static void xyzDiagnosticsDrawAge(const PARSEACK_DIAGNOSTICS *diagnostics)
{
  char line[32];
  char ageText[24];
  if(diagnostics->snapshotEverValid)
    xyzDiagnosticsFormatAge(diagnostics->snapshotAgeMs, ageText);
  else
    strcpy(ageText, "N/A ms");

  (void)snprintf(line, sizeof(line), "Age: %s", ageText);
  /* Keep the Age field clear of the BACK bitmap at x=344. */
  K40_GUI_FillRectColor(16U, 254U, 330U, (uint16_t)(254U + BYTE_HEIGHT), SETTINGS_BG_COLOR);
  settingsDrawText(16U, 254U, line, SETTINGS_MUTED, SETTINGS_BG_COLOR);
}

static void xyzDiagnosticsDrawSnapshot(const PARSEACK_DIAGNOSTICS *diagnostics)
{
  char line[36];
  K40_GUI_FillRectColor(16U, 202U, 348U, (uint16_t)(226U + BYTE_HEIGHT), SETTINGS_BG_COLOR);
  (void)snprintf(line, sizeof(line), "Valid:%s Fresh:%s Cmp:%s",
                 diagnostics->snapshotValid ? "Y" : "N",
                 diagnostics->snapshotFresh ? "Y" : "N",
                 diagnostics->serialReportComplete ? "Y" : "N");
  settingsDrawText(16U, 202U, line, SETTINGS_SLATE, SETTINGS_BG_COLOR);

  (void)snprintf(line, sizeof(line), "Homed: X=%s Y=%s Z=%s",
                 parseAckAxisHomed('X') ? "YES" : "NO",
                 parseAckAxisHomed('Y') ? "YES" : "NO",
                 parseAckAxisHomed('Z') ? "YES" : "NO");
  settingsDrawText(16U, 228U, line, SETTINGS_HOMED_GREEN, SETTINGS_BG_COLOR);
}

static void xyzDiagnosticsDrawParsed(const PARSEACK_DIAGNOSTICS *diagnostics)
{
  K40_GUI_FillRectColor(90U, 150U, 464U, (uint16_t)(150U + BYTE_HEIGHT), SETTINGS_BG_COLOR);
  K40_GUI_SetColor(WHITE);
  K40_GUI_SetBkColor(SETTINGS_BG_COLOR);
  K40_GUI_DispLenString(90, 150,
    (u8 *)(diagnostics->statusReportValid && diagnostics->state[0] != '\0'
      ? diagnostics->state : "N/A"), 0, 11);
  settingsDrawText(250U, 150U,
                   diagnostics->stateRecognized ? "OK:YES" : "OK:NO",
                   diagnostics->stateRecognized ? SETTINGS_GREEN : SETTINGS_RED,
                   SETTINGS_BG_COLOR);

  xyzDiagnosticsDrawAxisValue(40U, 176U, diagnostics, 0U);
  xyzDiagnosticsDrawAxisValue(190U, 176U, diagnostics, 1U);
  xyzDiagnosticsDrawAxisValue(340U, 176U, diagnostics, 2U);
  xyzDiagnosticsDrawSnapshot(diagnostics);
}

static void xyzDiagnosticsDrawFrame(void)
{
  settingsDrawBaseChrome();
  settingsDrawText(16U, 50U, "XYZ TELEMETRY DIAGNOSTICS",
                   SETTINGS_CYAN, SETTINGS_BG_COLOR);

  settingsDrawText(16U, 150U, "State:", WHITE, SETTINGS_BG_COLOR);
  settingsDrawText(16U, 176U, "X:", WHITE, SETTINGS_BG_COLOR);
  settingsDrawText(166U, 176U, "Y:", WHITE, SETTINGS_BG_COLOR);
  settingsDrawText(316U, 176U, "Z:", WHITE, SETTINGS_BG_COLOR);
}

static void menuXyzDiagnostics(void)
{
  PARSEACK_DIAGNOSTICS diagnostics;
  uint32_t lastRefresh = OS_GetTime();
  uint64_t lastAgeBucket = 0ULL;
  TSC_ReDrawTouchItem = K40_ExitButton_TouchCallback;
  parseAckGetDiagnostics(&diagnostics, 100U);
  xyzDiagnosticsDrawFrame();
  xyzDiagnosticsDrawReport(&diagnostics, 0U);
  xyzDiagnosticsDrawParsed(&diagnostics);
  xyzDiagnosticsDrawAge(&diagnostics);
  settingsInitBackButton(XYZ_DIAG_BACK);
  lastAgeBucket = diagnostics.snapshotAgeMs / 100ULL;

  while(infoMenu.menu[infoMenu.cur] == menuXyzDiagnostics)
  {
    (void)KEY_GetValue(
      (uint8_t)(sizeof(xyzDiagnosticsTouchRects) / sizeof(xyzDiagnosticsTouchRects[0])),
      xyzDiagnosticsTouchRects);

    if(K40_ExitButton_ShouldExit())
    {
      infoMenu.cur--;
      break;
    }

    if((uint32_t)(OS_GetTime() - lastRefresh) >= SETTINGS_STATUS_REFRESH_TICKS)
    {
      PARSEACK_DIAGNOSTICS latest;
      parseAckGetDiagnostics(&latest, 100U);
      const bool reportChanged =
        latest.reportGeneration != diagnostics.reportGeneration;
      if(reportChanged)
      {
        diagnostics = latest;
        xyzDiagnosticsDrawReport(&diagnostics, 0U);
        xyzDiagnosticsDrawParsed(&diagnostics);
        xyzDiagnosticsDrawAge(&diagnostics);
        lastAgeBucket = diagnostics.snapshotAgeMs / 100ULL;
      }
      else
      {
        if(latest.snapshotValid != diagnostics.snapshotValid
          || latest.snapshotFresh != diagnostics.snapshotFresh
          || latest.snapshotEverValid != diagnostics.snapshotEverValid)
          xyzDiagnosticsDrawSnapshot(&latest);
        diagnostics = latest;
      }

      const uint64_t ageBucket = diagnostics.snapshotAgeMs / 100ULL;
      if(!reportChanged && ageBucket != lastAgeBucket)
      {
        xyzDiagnosticsDrawAge(&diagnostics);
        lastAgeBucket = ageBucket;
      }
      MAINPAGE_DrawStatus(false, 0U);
      lastRefresh = OS_GetTime();
    }
    loopProcess();
  }
}

/* --- JOG DIRECTIONS --- */

static void jogDirectionBuildLabel(char axis, bool positive,
                                   float travel, bool read,
                                   char *label)
{
  char wholeText[12];
  uint32_t hundredths;
  uint32_t whole;
  uint32_t fraction;
  uint8_t pos = 0U;

  label[pos++] = axis;
  label[pos++] = ':';
  label[pos++] = ' ';
  label[pos++] = '0';
  label[pos++] = ' ';
  label[pos++] = 'T';
  label[pos++] = 'O';
  label[pos++] = ' ';

  if(!read)
  {
    const char waiting[] = "READING...";
    uint8_t i = 0U;
    while(waiting[i] != '\0') label[pos++] = waiting[i++];
    label[pos] = '\0';
    return;
  }

  label[pos++] = positive ? '+' : '-';
  hundredths = (uint32_t)(travel * 100.0f + 0.5f);
  whole = hundredths / 100U;
  fraction = hundredths % 100U;
  uintToStr(whole, wholeText);
  for(uint8_t i = 0U; wholeText[i] != '\0'; i++)
    label[pos++] = wholeText[i];
  label[pos++] = '.';
  label[pos++] = (char)('0' + fraction / 10U);
  label[pos++] = (char)('0' + fraction % 10U);
  label[pos] = '\0';
}

static void jogDirectionDrawTilesAndRanges(void)
{
  char labels[3][32];
  float travel = 0.0f;
  bool read;

  settingsDrawMenuTile(0U, "X+ DIR",
                       infoSettings.jogXPositive ? "NORMAL" : "INVERT",
                       infoSettings.jogXPositive != 0U);
  settingsDrawMenuTile(1U, "Y+ DIR",
                       infoSettings.jogYPositive ? "NORMAL" : "INVERT",
                       infoSettings.jogYPositive != 0U);
  settingsDrawMenuTile(2U, "Z+ DIR",
                       infoSettings.jogZPositive ? "NORMAL" : "INVERT",
                       infoSettings.jogZPositive != 0U);

  read = parseAckGetAxisMaxTravel('X', &travel);
  jogDirectionBuildLabel('X', infoSettings.jogXPositive != 0U, travel, read, labels[0]);
  read = parseAckGetAxisMaxTravel('Y', &travel);
  jogDirectionBuildLabel('Y', infoSettings.jogYPositive != 0U, travel, read, labels[1]);
  read = parseAckGetAxisMaxTravel('Z', &travel);
  jogDirectionBuildLabel('Z', infoSettings.jogZPositive != 0U, travel, read, labels[2]);

  K40_GUI_FillRectColor(16U, 184U, 348U, 260U, SETTINGS_BG_COLOR);
  settingsDrawText(16U, 184U, labels[0], SETTINGS_SLATE, SETTINGS_BG_COLOR);
  settingsDrawText(16U, 210U, labels[1], SETTINGS_SLATE, SETTINGS_BG_COLOR);
  settingsDrawText(16U, 236U, labels[2], SETTINGS_SLATE, SETTINGS_BG_COLOR);
}

static void jogDirectionDrawPage(void)
{
  settingsDrawBaseChrome();
  settingsDrawText(16U, 52U, "JOG DIRECTIONS", SETTINGS_CYAN, SETTINGS_BG_COLOR);
  jogDirectionDrawTilesAndRanges();
}

static void menuJogDirections(void)
{
  uint16_t key;
  uint8_t lastTravelMask = 0xFFU;
  uint32_t lastRefresh = OS_GetTime();

  TSC_ReDrawTouchItem = K40_ExitButton_TouchCallback;
  jogDirectionDrawPage();
  settingsInitBackButton(6U);

  while(infoMenu.menu[infoMenu.cur] == menuJogDirections)
  {
    uint8_t travelMask = 0U;
    if(parseAckAxisTravelValid('X')) travelMask |= 0x01U;
    if(parseAckAxisTravelValid('Y')) travelMask |= 0x02U;
    if(parseAckAxisTravelValid('Z')) travelMask |= 0x04U;
    if(travelMask != lastTravelMask)
    {
      lastTravelMask = travelMask;
      jogDirectionDrawTilesAndRanges();
    }

    key = KEY_GetValue(
      (uint8_t)(sizeof(settingsGridTouchRects) / sizeof(settingsGridTouchRects[0])),
      settingsGridTouchRects);

    if(key == 0U)
    {
      infoSettings.jogXPositive = !infoSettings.jogXPositive;
      (void)storePara();
      jogDirectionDrawTilesAndRanges();
    }
    else if(key == 1U)
    {
      infoSettings.jogYPositive = !infoSettings.jogYPositive;
      (void)storePara();
      jogDirectionDrawTilesAndRanges();
    }
    else if(key == 2U)
    {
      infoSettings.jogZPositive = !infoSettings.jogZPositive;
      (void)storePara();
      jogDirectionDrawTilesAndRanges();
    }

    if(K40_ExitButton_ShouldExit())
    {
      infoMenu.cur--;
      break;
    }

    if((uint32_t)(OS_GetTime() - lastRefresh) >= SETTINGS_STATUS_REFRESH_TICKS)
    {
      MAINPAGE_DrawStatus(false, 0U);
      lastRefresh = OS_GetTime();
    }
    loopProcess();
  }
}

/* --- ADVANCED SETUP --- */

static void developmentDrawAdvancedPage(void)
{
  settingsDrawBaseChrome();
  settingsDrawText(16U, 52U, "ADVANCED SETUP", SETTINGS_CYAN, SETTINGS_BG_COLOR);
  settingsDrawMenuTile(0U, "JOG DIRECTIONS", NULL, false);
  settingsDrawMenuTile(1U, "XYZ DIAGNOSTICS", NULL, false);
  settingsDrawMenuTile(2U, "FORCE HOMING",
                       forceHomingDebugEnabled ? "ON" : "OFF",
                       forceHomingDebugEnabled != 0U);
  settingsDrawMenuTile(3U, "RESET FOCUS DATA", NULL, false);
  settingsDrawMenuTile(4U, "SAVE GCODE",
                       infoSettings.sdTestMatJobEnabled ? "ON" : "OFF",
                       infoSettings.sdTestMatJobEnabled != 0U);
  settingsDrawMenuTile(5U, "SAVE LOG",
                       infoSettings.sdSerialLogEnabled ? "ON" : "OFF",
                       infoSettings.sdSerialLogEnabled != 0U);
}

void menuDevelopmentOptions(void)
{
  uint16_t key;
  uint32_t lastRefresh = OS_GetTime();

  TSC_ReDrawTouchItem = K40_ExitButton_TouchCallback;
  developmentDrawAdvancedPage();
  settingsInitBackButton(6U);

  while(infoMenu.menu[infoMenu.cur] == menuDevelopmentOptions)
  {
    key = KEY_GetValue(
      (uint8_t)(sizeof(settingsGridTouchRects) / sizeof(settingsGridTouchRects[0])),
      settingsGridTouchRects);

    if(key == 0U && infoMenu.cur + 1U < MAX_MENU_DEPTH)
    {
      infoMenu.menu[++infoMenu.cur] = menuJogDirections;
    }
    else if(key == 1U && infoMenu.cur + 1U < MAX_MENU_DEPTH)
    {
      infoMenu.menu[++infoMenu.cur] = menuXyzDiagnostics;
    }
    else if(key == 2U)
    {
      forceHomingDebugEnabled = forceHomingDebugEnabled ? 0U : 1U;
      settingsDrawMenuTile(2U, "FORCE HOMING",
                           forceHomingDebugEnabled ? "ON" : "OFF",
                           forceHomingDebugEnabled != 0U);
    }
    else if(key == 3U)
    {
      (void)settingsConfirmFocusReset();
      TSC_ReDrawTouchItem = K40_ExitButton_TouchCallback;
      developmentDrawAdvancedPage();
      settingsInitBackButton(6U);
      lastRefresh = OS_GetTime();
    }
    else if(key == 4U)
    {
      uint8_t previous = infoSettings.sdTestMatJobEnabled;
      infoSettings.sdTestMatJobEnabled = previous ? 0U : 1U;
      if(!storePara()) infoSettings.sdTestMatJobEnabled = previous;
      settingsDrawMenuTile(4U, "SAVE GCODE",
                           infoSettings.sdTestMatJobEnabled ? "ON" : "OFF",
                           infoSettings.sdTestMatJobEnabled != 0U);
    }
    else if(key == 5U)
    {
      bool previous = infoSettings.sdSerialLogEnabled != 0U;
      bool enable = !previous;
      if(serialLogSetEnabled(enable))
      {
        if(!storePara())
          (void)serialLogSetEnabled(previous);
      }
      settingsDrawMenuTile(5U, "SAVE LOG",
                           infoSettings.sdSerialLogEnabled ? "ON" : "OFF",
                           infoSettings.sdSerialLogEnabled != 0U);
    }

    if(K40_ExitButton_ShouldExit())
    {
      infoMenu.cur--;
      break;
    }

    if((uint32_t)(OS_GetTime() - lastRefresh) >= SETTINGS_STATUS_REFRESH_TICKS)
    {
      MAINPAGE_DrawStatus(false, 0U);
      lastRefresh = OS_GetTime();
    }
    loopProcess();
  }
}

/* --- MAIN SETTINGS MENU --- */

static void settingsDrawPage(void)
{
  settingsDrawBaseChrome();
  settingsDrawText(16U, 52U, "SETTINGS", SETTINGS_CYAN, SETTINGS_BG_COLOR);
  settingsDrawMenuTile(0U, "COMMUNICATION", NULL, false);
  settingsDrawMenuTile(1U, "SCREEN INFO", NULL, false);
  settingsDrawMenuTile(2U, "TOUCH CALIBRATION", NULL, false);
  settingsDrawMenuTile(3U, "MEMORY/FLASH INFO", NULL, false);
  settingsDrawMenuTile(4U, "ADVANCED SETUP", NULL, false);
}

static const K40_GUI_RECT settingsMainTouchRects[] = {
  {14, 84, 234, 122},
  {244, 84, 464, 122},
  {14, 130, 234, 168},
  {244, 130, 464, 168},
  {14, 176, 234, 214},
  {SETTINGS_EXIT_X, SETTINGS_EXIT_Y, SETTINGS_EXIT_X + 115, SETTINGS_EXIT_Y + 59}
};

void menuSettings(void)
{
  uint16_t key;
  uint32_t lastRefresh = OS_GetTime();

  TSC_ReDrawTouchItem = K40_ExitButton_TouchCallback;
  settingsDrawPage();
  K40_ExitButton_Init(5U, SETTINGS_EXIT_X, SETTINGS_EXIT_Y);

  while(infoMenu.menu[infoMenu.cur] == menuSettings)
  {
    key = KEY_GetValue(
      (uint8_t)(sizeof(settingsMainTouchRects) / sizeof(settingsMainTouchRects[0])),
      settingsMainTouchRects);

    switch(key)
    {
      case 0:
        if(infoMenu.cur + 1U < MAX_MENU_DEPTH)
          infoMenu.menu[++infoMenu.cur] = menuCommunication;
        break;
      case 1:
        if(infoMenu.cur + 1U < MAX_MENU_DEPTH)
          infoMenu.menu[++infoMenu.cur] = menuInfo;
        break;
      case 2:
        TSC_Calibration();
        (void)storePara();
        TSC_ReDrawTouchItem = K40_ExitButton_TouchCallback;
        settingsDrawPage();
        K40_ExitButton_Init(5U, SETTINGS_EXIT_X, SETTINGS_EXIT_Y);
        lastRefresh = OS_GetTime();
        break;
      case 3:
        if(infoMenu.cur + 1U < MAX_MENU_DEPTH)
          infoMenu.menu[++infoMenu.cur] = menuMemoryInfo;
        break;
      case 4:
        if(infoMenu.cur + 1U < MAX_MENU_DEPTH)
          infoMenu.menu[++infoMenu.cur] = menuDevelopmentOptions;
        break;
      default:
        break;
    }

    if(K40_ExitButton_ShouldExit())
    {
      infoMenu.cur--;
      break;
    }

    if((uint32_t)(OS_GetTime() - lastRefresh) >= SETTINGS_STATUS_REFRESH_TICKS)
    {
      MAINPAGE_DrawStatus(false, 0U);
      lastRefresh = OS_GetTime();
    }
    loopProcess();
  }
}
