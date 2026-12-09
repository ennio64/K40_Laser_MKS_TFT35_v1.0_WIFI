#include "includes.h"
#include "parseACK.h"
#include "GrblComm.h"
#include "ControllerMonitor.h"
#include "SceneAssets.h"
#include "ui_draw.h"
#include "touch_process.h"
#include "BootVersionFont.h"

HOST  infoHost;  // Controller connection/RX state
MENU  infoMenu;  // Menu structure

/* Startup handshake: keep the logo visible until the controller is usable. */
#define STARTUP_LOGO_DURATION_TICKS       300U  /* 3 seconds */
#define STARTUP_CONTROLLER_TIMEOUT_TICKS 1000U /* 10 seconds */
#define STARTUP_STATUS_MAX_AGE            100U  /* 1 second */
#define STARTUP_WAKE_TIMEOUT_TICKS         50U  /* 500 ms before first wake */
#define STARTUP_RETRY_INTERVAL_TICKS      500U  /* 5 s between retries */
#define STARTUP_ERROR_REFRESH_TICKS        20U  /* 200 ms between error redraws */

/* No-op touch callback used while the logo is displayed, so a stray touch
 * during the boot handshake cannot change infoMenu through a scene callback.
 * This suppresses scene redraw callbacks only; KEY_GetValue() is never
 * reached because menuMain() is not running during the handshake. */
static void startupTouchNoOp(u8 position, u8 pressed)
{
  (void)position;
  (void)pressed;
}


/* Boot label drawing helpers. All fixed text comes from complete BMP assets;
 * only the controller firmware version remains dynamic text. */
#define BOOT_BG_COLOR 0x0884U /* scene background RGB(13,19,32) in RGB565 */
#define BOOT_LABEL(name, x, y) \
  lcd_frame_display((u16)(x), (u16)(y), name##_WIDTH, name##_HEIGHT, name##_ADDR)


static void startupFormatFirmwareVersion(const char *raw, const char *controller,
                                         char *out, size_t capacity)
{
  const char *version = raw;
  const char *space;
  const char *tokenEnd;
  size_t length;

  if(out == NULL || capacity == 0U)
    return;
  out[0] = '\0';
  if(raw == NULL || raw[0] == '\0')
    return;

  /* [VER] may contain the controller family before the actual version. */
  space = strchr(raw, ' ');
  if(space != NULL && space[1] != '\0')
    version = space + 1;
  tokenEnd = strpbrk(version, " \t\r\n");
  length = (tokenEnd != NULL) ? (size_t)(tokenEnd - version) : strlen(version);

  /* grblHAL appends a build date after the public 1.1f version.
   * Keep the first available version field (e.g. 1.1f), not the date. */
  if(controller != NULL && strcmp(controller, "grblHAL") == 0)
  {
    const char *firstDot = strchr(version, '.');
    const char *buildDot = (firstDot != NULL) ? strchr(firstDot + 1, '.') : NULL;
    if(buildDot != NULL && (size_t)(buildDot - version) < length)
      length = (size_t)(buildDot - version);
  }

  if(length >= capacity)
    length = capacity - 1U;
  memcpy(out, version, length);
  out[length] = '\0';
}

static char startupShownFirmware[56] = "";
static u8 startupScreenMode = 0U; /* 0 probing, 1 connected */
static bool startupProbingPainted = false;
static char startupFailureDetails[64] = "";

static void startupDrawDynamicValue(u16 x, u16 y, u16 width, u16 height,
                                    const char *value, u16 color, u16 background)
{
  u16 textWidth = 0U;
  u16 drawX;
  const char *p;

  /* Clear the complete value field (including the old READING... label). */
  K40_GUI_FillRectColor(x, y, (u16)(x + width), (u16)(y + height), background);

  /* Measure with the same proportional advances used by the dedicated
   * Clear Sans Bold face, then right-align like the preview status values. */
  for(p = value; *p != '\0'; ++p)
  {
    const u8 ch = (u8)*p;
    if(ch >= BOOT_VERSION_FONT_FIRST
       && ch < (BOOT_VERSION_FONT_FIRST + BOOT_VERSION_FONT_COUNT))
      textWidth = (u16)(textWidth + bootVersionGlyphAdvance[ch - BOOT_VERSION_FONT_FIRST]);
    else
      textWidth = (u16)(textWidth + bootVersionGlyphAdvance['?' - BOOT_VERSION_FONT_FIRST]);
  }
  drawX = textWidth < width ? (u16)(x + width - textWidth) : x;

  for(p = value; *p != '\0'; ++p)
  {
    u8 ch = (u8)*p;
    u8 glyph;
    u8 row;
    u8 col;
    if(ch < BOOT_VERSION_FONT_FIRST
       || ch >= (BOOT_VERSION_FONT_FIRST + BOOT_VERSION_FONT_COUNT))
      ch = (u8)'?';
    glyph = (u8)(ch - BOOT_VERSION_FONT_FIRST);
    if((u32)drawX + bootVersionGlyphAdvance[glyph] > (u32)x + width)
      break; /* Keep the version inside its first available value slot. */
    for(row = 0U; row < BOOT_VERSION_FONT_HEIGHT; ++row)
    {
      const u16 bits = bootVersionGlyphRows[glyph][row];
      for(col = 0U; col < BOOT_VERSION_FONT_WIDTH; ++col)
      {
        if((bits & (u16)(0x8000U >> col)) != 0U
           && (u32)drawX + col < (u32)x + width)
          K40_GUI_DrawPixel((int16_t)(drawX + col), (int16_t)(y + 2U + row), color);
      }
    }
    drawX = (u16)(drawX + bootVersionGlyphAdvance[glyph]);
  }
}

static void startupDrawProbing(void)
{
  char rawVersion[40];
  char version[24];
  const char *controller = parseAckControllerName();
  const bool haveRawVersion =
      parseAckGetControllerFirmwareVersion(rawVersion, sizeof(rawVersion));
  const bool haveVersion = haveRawVersion;
  if(haveRawVersion)
    startupFormatFirmwareVersion(rawVersion, controller, version, sizeof(version));
  else
    version[0] = '\0';

  if(startupScreenMode != 0U)
  {
    K40_GUI_Clear(BOOT_BG_COLOR);
    startupScreenMode = 0U;
    startupShownFirmware[0] = '\0';
    startupProbingPainted = false;
  }
  if(!startupProbingPainted)
  {
    K40_GUI_Clear(BOOT_BG_COLOR);
    BOOT_LABEL(BOOT_TITLE_MKS_TFT35_V1_0, 17, 11);
    BOOT_LABEL(BOOT_STATUS_PROBING, 390, 10);
    BOOT_LABEL(BOOT_CHIPPROBE, 214, 49);
    BOOT_LABEL(BOOT_DETECTINGCONTROLLER, 157, 111);
    BOOT_LABEL(BOOT_QUERYINGSIANDAXIS, 183, 131);
    BOOT_LABEL(BOOT_AUTODETECT, 194, 155);
    BOOT_LABEL(BOOT_FIRMWAREVERSION, 17, 196);
    BOOT_LABEL(BOOT_READING, 395, 196);
    BOOT_LABEL(BOOT_COMMUNICATION, 17, 223);
    BOOT_LABEL(BOOT_WAITING, 396, 223);
    BOOT_LABEL(BOOT_CONTROLLERTYPE, 17, 250);
    BOOT_LABEL(BOOT_PENDING, 405, 250);
    BOOT_LABEL(BOOT_QUERYINGPARAMETERS, 119, 283);
    startupProbingPainted = true;
  }
  if(haveVersion && strcmp(startupShownFirmware, version) != 0)
  {
    (void)snprintf(startupShownFirmware, sizeof(startupShownFirmware), "%s", version);
    startupDrawDynamicValue(350U, 196U, 110U, 20U, startupShownFirmware,
                            WHITE, BOOT_BG_COLOR);
  }
}

static void startupDrawConnected(void)
{
  char rawVersion[40];
  char version[24];
  const char *controller = parseAckControllerName();
  const bool isFluid = controller != NULL && strcmp(controller, "FluidNC") == 0;
  const bool haveRawVersion =
      parseAckGetControllerFirmwareVersion(rawVersion, sizeof(rawVersion));
  const bool haveVersion = haveRawVersion;
  const bool hasZ = parseAckAxisTravelValid('Z');
  const char *versionText;
  if(haveRawVersion)
    startupFormatFirmwareVersion(rawVersion, controller, version, sizeof(version));
  else
    version[0] = '\0';
  versionText = haveVersion ? version : "";

  if(startupScreenMode != 1U)
  {
    K40_GUI_Clear(BOOT_BG_COLOR);
    BOOT_LABEL(BOOT_TITLE_MKS_TFT35_V1_0, 17, 11);
    if(isFluid) BOOT_LABEL(BOOT_STATUS_CONNECTED_BLUE, 382, 10);
    else        BOOT_LABEL(BOOT_STATUS_CONNECTED_GREEN, 382, 10);
    if(isFluid)
      lcd_frame_display(170U, 49U, BOOT_CONTROLLER_LOGO_WIDTH,
                        BOOT_CONTROLLER_LOGO_HEIGHT, BOOT_FLUIDNC_LOGO_ADDR);
    else
      lcd_frame_display(170U, 49U, BOOT_CONTROLLER_LOGO_WIDTH,
                        BOOT_CONTROLLER_LOGO_HEIGHT, BOOT_GRBLHAL_LOGO_ADDR);
    BOOT_LABEL(BOOT_CONTROLLERIDENTIFIED, 168, 129);
    if(hasZ)
    {
      if(isFluid) BOOT_LABEL(BOOT_3AXIS_XYZ_BLUE, 194, 153);
      else        BOOT_LABEL(BOOT_3AXIS_XYZ_GREEN, 194, 153);
    }
    else
    {
      if(isFluid) BOOT_LABEL(BOOT_2AXIS_XY_BLUE, 194, 153);
      else        BOOT_LABEL(BOOT_2AXIS_XY_GREEN, 194, 153);
    }
    K40_GUI_FillRectColor(20U, 185U, 460U, 186U, 0x2129U);
    BOOT_LABEL(BOOT_FIRMWAREVERSION, 17, 196);
    BOOT_LABEL(BOOT_READING, 395, 196);
    BOOT_LABEL(BOOT_COMMUNICATION, 17, 223);
    if(isFluid) BOOT_LABEL(BOOT_COMMUNICATIONCONNECTED_BLUE, 382, 223);
    else        BOOT_LABEL(BOOT_COMMUNICATIONCONNECTED_GREEN, 382, 223);
    BOOT_LABEL(BOOT_CONTROLLERTYPE, 17, 250);
    if(isFluid) BOOT_LABEL(BOOT_CONTROLLERFLUIDNC, 300, 250);
    else        BOOT_LABEL(BOOT_CONTROLLERGRBLHAL, 300, 250);
    if(isFluid) BOOT_LABEL(BOOT_INITIALIZATIONCOMPLETE_BLUE, 154, 283);
    else        BOOT_LABEL(BOOT_INITIALIZATIONCOMPLETE_GREEN, 154, 283);
    startupScreenMode = 1U;
    startupProbingPainted = false;
    startupShownFirmware[0] = '\0';
  }
  if(haveVersion && strcmp(startupShownFirmware, versionText) != 0)
  {
    (void)snprintf(startupShownFirmware, sizeof(startupShownFirmware), "%s", versionText);
    startupDrawDynamicValue(350U, 196U, 110U, 20U, startupShownFirmware,
                            WHITE, BOOT_BG_COLOR);
  }
}

static void startupDrawValidationInfo(void)
{
  const char *controller = parseAckControllerName();
  const bool identified = controller != NULL
      && (strcmp(controller, "grblHAL") == 0
          || strcmp(controller, "FluidNC") == 0);
  if(identified && parseAckStatusFresh(STARTUP_STATUS_MAX_AGE))
    startupDrawConnected();
  else
    startupDrawProbing();
}


/* Diagnostic panels use two fixed fascia BMPs and a shared lower fascia.
 * The central body and side rails are primitives; diagnostic rows keep their
 * own complete BMP backgrounds and are never covered by a body repaint. */
static void startupDrawDiagnosticPanel(u16 x, u16 y, u16 w, u16 h,
                                       u32 topAddress, u16 topWidth, u16 topHeight,
                                       u32 bottomAddress, u16 bottomWidth, u16 bottomHeight)
{
  const u16 right = (u16)(x + w);
  const u16 bottom = (u16)(y + h);
  const u16 bodyTop = (u16)(y + topHeight);
  const u16 bodyBottom = (u16)(bottom - bottomHeight);

  /* Draw only the central body; leave both fascia regions to their BMPs. */
  K40_GUI_FillRectColor((u16)(x + 1U), bodyTop, (u16)(right - 1U), bodyBottom, BOOT_BG_COLOR);
  K40_GUI_SetColor(0x320AU);
  /* Fascia border is one pixel inset on both sides (local X=1 and 443). */
  K40_GUI_VLine((u16)(x + 1U), (u16)(y + 12U), (u16)(bodyBottom - 1U));
  K40_GUI_VLine((u16)(right - 2U), (u16)(y + 12U), (u16)(bodyBottom - 1U));

  lcd_frame_display(x, y, topWidth, topHeight, topAddress);
  lcd_frame_display(x, (u16)(bottom - bottomHeight - 1U), bottomWidth, bottomHeight, bottomAddress);
}

static void startupDrawDiagnosticSlot(u16 slot, u16 y, u32 address, u16 width, u16 height)
{
  /* All diagnostics are complete BMP rows; compacted into the first free slot. */
  lcd_frame_display(35U, y, width, height, address);
  (void)slot;
}

static void startupShowFailure(const char *failure)
{
  const char *state = parseAckMachineState();
  bool laserModeEnabled = false;
  const bool missingFeed = !parseAckAxisFeedRateValid('X')
                        || !parseAckAxisFeedRateValid('Y');
  const bool missingTravel = !parseAckAxisTravelValid('X')
                          || !parseAckAxisTravelValid('Y');
  const bool missingLaserMode = !parseAckGetLaserMode(&laserModeEnabled)
                             || !laserModeEnabled;
  const bool controllerNotIdle = !parseAckStatusFresh(STARTUP_STATUS_MAX_AGE)
                              || strcmp(state, "Idle") != 0;
  (void)failure;

  K40_GUI_Clear(BOOT_BG_COLOR);
  K40_GUI_SetColor(WHITE);
  K40_GUI_SetBkColor(BOOT_BG_COLOR);
  BOOT_LABEL(BOOT_CONTROLLERSTARTUP, 17, 9);
  BOOT_LABEL(BOOT_STATUS_FAILED, 401, 10);
  if(strcmp(state, "Idle") == 0)
    BOOT_LABEL(BOOT_CONTROLLERSTATUSIDLE, 17, 51);
  else
    BOOT_LABEL(BOOT_CONTROLLERSTATUSNOTIDLE, 17, 51);

  /* Preview geometry: one bordered card, navy header and red error rows. */
  startupDrawDiagnosticPanel(18U, 86U, 445U, 160U,
                              BOOT_PANELTOPFAILED_ADDR, BOOT_PANELTOP_WIDTH, BOOT_PANELTOP_HEIGHT,
                              BOOT_PANELBOTTOM_ADDR, BOOT_PANELBOTTOM_WIDTH, BOOT_PANELBOTTOM_HEIGHT);
  {
    u16 slot = 0U;
    const u16 firstY = 125U;
    const u16 rowStep = 25U;
    if(missingFeed) { startupDrawDiagnosticSlot(slot, (u16)(firstY + slot * rowStep), BOOT_FAILED_FEEDRATE_ADDR, BOOT_FAILED_FEEDRATE_WIDTH, BOOT_FAILED_FEEDRATE_HEIGHT); slot++; }
    if(missingTravel) { startupDrawDiagnosticSlot(slot, (u16)(firstY + slot * rowStep), BOOT_FAILED_AXISTRAVEL_ADDR, BOOT_FAILED_AXISTRAVEL_WIDTH, BOOT_FAILED_AXISTRAVEL_HEIGHT); slot++; }
    if(missingLaserMode) { startupDrawDiagnosticSlot(slot, (u16)(firstY + slot * rowStep), BOOT_FAILED_LASERMODE_ADDR, BOOT_FAILED_LASERMODE_WIDTH, BOOT_FAILED_LASERMODE_HEIGHT); slot++; }
    if(controllerNotIdle) { startupDrawDiagnosticSlot(slot, (u16)(firstY + slot * rowStep), BOOT_FAILED_CONTROLLERNOTIDLE_ADDR, BOOT_FAILED_CONTROLLERNOTIDLE_WIDTH, BOOT_FAILED_CONTROLLERNOTIDLE_HEIGHT); slot++; }
  }
  BOOT_LABEL(BOOT_AUTOMATICRETRY, 22, 250);
  BOOT_LABEL(BOOT_CHECKCONTROLLERCONFIGURATION, 132, 284);
}

static bool startupShowFailureIfChanged(const char *failure,
                                        char *lastFailure, size_t lastFailureSize,
                                        char *lastState, size_t lastStateSize)
{
  const char *state = parseAckMachineState();
  char details[64];
  bool laserMode = false;
  (void)snprintf(details, sizeof(details), "%u|%u|%u",
                 (unsigned)(!parseAckAxisFeedRateValid('X')
                            || !parseAckAxisFeedRateValid('Y')),
                 (unsigned)(!parseAckAxisTravelValid('X')
                            || !parseAckAxisTravelValid('Y')),
                 (unsigned)(!parseAckGetLaserMode(&laserMode) || !laserMode));
  if(strncmp(lastFailure, failure, lastFailureSize) == 0
     && strncmp(lastState, state, lastStateSize) == 0
     && strcmp(startupFailureDetails, details) == 0)
    return false;
  (void)snprintf(lastFailure, lastFailureSize, "%s", failure);
  (void)snprintf(lastState, lastStateSize, "%s", state);
  (void)snprintf(startupFailureDetails, sizeof(startupFailureDetails), "%s", details);
  startupShowFailure(failure);
  return true;
}

/* Returns true when the controller is usable: fresh Idle status, X/Y motion
 * settings and laser mode enabled. Homing profile mismatches are advisory. */
static bool startupControllerReady(void)
{
  bool laserModeEnabled = false;
  const char *controller = parseAckControllerName();
  const bool supportedController = controller != NULL
      && (strcmp(controller, "FluidNC") == 0
          || strcmp(controller, "grblHAL") == 0);
  return supportedController
      && parseAckStatusFresh(STARTUP_STATUS_MAX_AGE)
      && strcmp(parseAckMachineState(), "Idle") == 0
      && parseAckAxisTravelValid('X')
      && parseAckAxisTravelValid('Y')
      && parseAckAxisFeedRateValid('X')
      && parseAckAxisFeedRateValid('Y')
      && parseAckGetLaserMode(&laserModeEnabled) && laserModeEnabled;
}

static void startupConnectController(void)
{
  const u32 startedAt = OS_GetTime();
  u32 wakeRetryAt = 0U;
  u32 holdRetryAt = 0U;
  u32 unlockRetryAt = 0U;
  bool statusReportLevelQueued = false;
  const char *failure = "CONNECTION TIMEOUT";

  /* Save/restore infoMenu.cur around loopProcess(): a stray touch during the
   * boot handshake must not leave the menu cursor on an unexpected scene. */
  const u8 savedMenuCur = infoMenu.cur;

  /* Replace the logo with the dedicated controller-identification page. */
  startupDrawValidationInfo();

  for(;;)
  {
    const char *state;
    bool fresh;
    const u32 elapsed = (u32)(OS_GetTime() - startedAt);

    if(elapsed >= STARTUP_CONTROLLER_TIMEOUT_TICKS)
      break;

    loopProcess();
    startupDrawValidationInfo();
    fresh = parseAckStatusFresh(STARTUP_STATUS_MAX_AGE);

    if(!fresh)
    {
      failure = "NO VALID CONTROLLER STATUS";

      /* The controller may be in Sleep or may have missed the first '?'
       * because its UART was not ready yet. Send an explicit status poll
       * every STARTUP_WAKE_TIMEOUT_TICKS until a status report arrives. */
      if((u32)(OS_GetTime() - wakeRetryAt) >= STARTUP_WAKE_TIMEOUT_TICKS)
      {
        (void)GrblComm_SendRealtime((uint8_t)'?');
        wakeRetryAt = OS_GetTime();
      }
      continue;
    }

    state = parseAckMachineState();

    if(strcmp(state, "Hold") == 0)
    {
      failure = "CONTROLLER HOLD - RESUME FAILED";
      if(!GrblComm_IsBusy()
         && (holdRetryAt == 0U
             || (u32)(OS_GetTime() - holdRetryAt) >= STARTUP_RETRY_INTERVAL_TICKS))
      {
        if(GrblComm_SendRealtime((uint8_t)'~'))
          holdRetryAt = OS_GetTime();
      }
    }
    else if(strcmp(state, "Alarm") == 0)
    {
      failure = "CONTROLLER ALARM - UNLOCK FAILED";
      if(!GrblComm_IsBusy()
         && (unlockRetryAt == 0U
             || (u32)(OS_GetTime() - unlockRetryAt) >= STARTUP_RETRY_INTERVAL_TICKS))
      {
        if(GrblComm_QueueFormatted("$X\n"))
          unlockRetryAt = OS_GetTime();
      }
    }
    else if(strcmp(state, "Door") == 0)
    {
      failure = "CONTROLLER DOOR - UNLOCK FAILED";
      if(!GrblComm_IsBusy()
         && (unlockRetryAt == 0U
             || (u32)(OS_GetTime() - unlockRetryAt) >= STARTUP_RETRY_INTERVAL_TICKS))
      {
        if(GrblComm_QueueFormatted("$X\n"))
          unlockRetryAt = OS_GetTime();
      }
    }
    else if(strcmp(state, "Sleep") == 0)
    {
      failure = "CONTROLLER SLEEP - WAKE FAILED";
      if((u32)(OS_GetTime() - wakeRetryAt) >= STARTUP_RETRY_INTERVAL_TICKS)
      {
        (void)GrblComm_SendRealtime((uint8_t)'?');
        wakeRetryAt = OS_GetTime();
      }
    }
    else if(strcmp(state, "Idle") == 0)
    {
      if(startupControllerReady() && elapsed >= 200U)
      {
        /* Request the richer FluidNC status report only once, and only if
         * the controller actually identified itself as FluidNC. Sending
         * $Report/Status=3 to a GRBL 1.1 controller produces an error:1
         * that adds noise to the very first response generation. */
        if(!statusReportLevelQueued
           && strcmp(parseAckControllerName(), "FluidNC") == 0
           && !GrblComm_IsBusy())
        {
          if(GrblComm_QueueFormatted("$Report/Status=3\n"))
            statusReportLevelQueued = true;
        }
        if(statusReportLevelQueued && GrblComm_IsBusy())
        {
          /* Let the optional status-level command drain before returning;
           * otherwise the first menuMain() iteration sees the queue busy. */
          loopProcess();
          continue;
        }
        startupDrawValidationInfo();
        infoMenu.cur = savedMenuCur;
        return;
      }
      failure = "IDLE - CONFIGURATION INCOMPLETE";
    }
    else
    {
      failure = "CONTROLLER NOT IDLE";
    }
  }

  /* Timeout: keep the diagnostic screen up, but keep polling so a temporary
   * communication loss does not require a TFT power cycle. The controller
   * may become available at any later moment. */
  {
    char lastFailure[40] = {0};
    char lastState[40]   = {0};
    u32 lastErrorUpdateAt = OS_GetTime();
    u32 laserModeRefreshAt = OS_GetTime();

    /* Force the initial paint of the diagnostic screen. */
    (void)startupShowFailureIfChanged(failure, lastFailure, sizeof(lastFailure),
                                      lastState, sizeof(lastState));

    u32 nextRecoveryAt = OS_GetTime();

    for(;;)
    {
      const u32 now = OS_GetTime();
      const char *liveState;
      bool fresh;

      loopProcess();

      if(startupControllerReady())
      {
        infoMenu.cur = savedMenuCur;
        return;
      }

      liveState = parseAckMachineState();
      fresh = parseAckStatusFresh(STARTUP_STATUS_MAX_AGE);

      /* Keep the diagnostic reason synchronized with the controller instead
       * of freezing the failure that happened at the initial 10 s timeout. */
      if(!fresh)
        failure = "NO VALID CONTROLLER STATUS";
      else if(strcmp(liveState, "Alarm") == 0)
        failure = "CONTROLLER ALARM - UNLOCK FAILED";
      else if(strcmp(liveState, "Door") == 0)
        failure = "CONTROLLER DOOR - UNLOCK FAILED";
      else if(strcmp(liveState, "Hold") == 0)
        failure = "CONTROLLER HOLD - RESUME FAILED";
      else if(strcmp(liveState, "Sleep") == 0)
        failure = "CONTROLLER SLEEP - WAKE FAILED";
      else if(strcmp(liveState, "Idle") == 0)
        failure = "IDLE - CONFIGURATION INCOMPLETE";
      else
        failure = "CONTROLLER NOT IDLE";

      if(!fresh && (u32)(now - wakeRetryAt) >= STARTUP_WAKE_TIMEOUT_TICKS)
      {
        (void)GrblComm_SendRealtime((uint8_t)'?');
        wakeRetryAt = now;
      }

      /* Retry state recovery commands as well as status polling. The previous
       * implementation stopped issuing $X / cycle-resume once the first
       * startup timeout had elapsed. */
      if(fresh && !GrblComm_IsBusy()
         && (u32)(now - nextRecoveryAt) >= STARTUP_RETRY_INTERVAL_TICKS)
      {
        if(strcmp(liveState, "Alarm") == 0 || strcmp(liveState, "Door") == 0)
          (void)GrblComm_QueueFormatted("$X\n");
        else if(strcmp(liveState, "Hold") == 0)
          (void)GrblComm_SendRealtime((uint8_t)'~');
        else if(strcmp(liveState, "Sleep") == 0)
          (void)GrblComm_SendRealtime((uint8_t)'?');
        nextRecoveryAt = now;
      }

      /* Re-read $32 while FAILED. The boot cache is normally session-lived,
       * but this one setting must be refreshed because the operator can change
       * Laser Mode directly on the controller while this screen is visible.
       * A fresh $32=1 updates parseACK and startupControllerReady() releases
       * the screen automatically on the next loop. */
      if(fresh && strcmp(liveState, "Idle") == 0
         && !GrblComm_IsBusy()
         && (u32)(now - laserModeRefreshAt) >= STARTUP_RETRY_INTERVAL_TICKS)
      {
        if(GrblComm_QueueFormatted("$32\n"))
          laserModeRefreshAt = now;
      }

      /* ControllerMonitor_Task owns the remaining settings-query state
       * machine. Do not reset its cursor here. */

      if((u32)(now - lastErrorUpdateAt) >= STARTUP_ERROR_REFRESH_TICKS)
      {
        /* Redraw only when the reason, state or missing fields change. */
        (void)startupShowFailureIfChanged(failure, lastFailure, sizeof(lastFailure),
                                          lastState, sizeof(lastState));
        lastErrorUpdateAt = now;
      }
    }
  }
}

/* Show the homing-profile warning after successful startup. $32 is a
 * blocking startup requirement and is no longer included in this warning. */
static void startupShowGrblHalHomingWarning(void)
{
  const bool isGrblHal = strcmp(parseAckControllerName(), "grblHAL") == 0;
  int s22 = 0, s44 = 0, s45 = 0, s46 = 0;
  bool mismatch22 = false, mismatch44 = false;
  bool mismatch45 = false, mismatch46 = false;
  u16 touchX, touchY;
  u8 savedMenuCur;
  void (*savedRedraw)(u8, u8);

  if(!isGrblHal)
    return;

  /* Homing settings are advisory only. Let the background monitor finish
   * querying them, but never turn their absence into a boot-blocking FAILED. */
  {
    const u32 waitStarted = OS_GetTime();
    while(!parseAckAllGrblHalHomingSettingsValid()
          && (u32)(OS_GetTime() - waitStarted) < 500U)
      loopProcess();
  }
  if(!parseAckGetGrblHalHomingSetting(22U, &s22)
     || !parseAckGetGrblHalHomingSetting(44U, &s44)
     || !parseAckGetGrblHalHomingSetting(45U, &s45)
     || !parseAckGetGrblHalHomingSetting(46U, &s46))
    return;

  mismatch22 = (s22 != 3);
  mismatch44 = (s44 != 3);
  mismatch45 = (s45 != 0);
  mismatch46 = (s46 != 0);
  if(!mismatch22 && !mismatch44 && !mismatch45 && !mismatch46)
    return;

  savedMenuCur = infoMenu.cur;
  savedRedraw = TSC_ReDrawTouchItem;
  TSC_ReDrawTouchItem = startupTouchNoOp;
  K40_GUI_Clear(BOOT_BG_COLOR);
  K40_GUI_SetColor(WHITE);
  K40_GUI_SetBkColor(BOOT_BG_COLOR);
  BOOT_LABEL(BOOT_CONTROLLERSETTINGS, 17, 9);
  BOOT_LABEL(BOOT_STATUS_WARNING, 391, 10);
  BOOT_LABEL(BOOT_CONTROLLERCHECKRECOMMENDED, 19, 53);

  startupDrawDiagnosticPanel(18U, 86U, 445U, 160U,
                              BOOT_PANELTOPWARNING_ADDR, BOOT_PANELTOP_WIDTH, BOOT_PANELTOP_HEIGHT,
                              BOOT_PANELBOTTOM_ADDR, BOOT_PANELBOTTOM_WIDTH, BOOT_PANELBOTTOM_HEIGHT);
  {
    u16 slot = 0U;
    const u16 firstY = 130U;
    const u16 rowStep = 26U;
    if(mismatch22) { startupDrawDiagnosticSlot(slot, (u16)(firstY + slot * rowStep), BOOT_WARNING_22_ADDR, BOOT_WARNING_22_WIDTH, BOOT_WARNING_22_HEIGHT); slot++; }
    if(mismatch44) { startupDrawDiagnosticSlot(slot, (u16)(firstY + slot * rowStep), BOOT_WARNING_44_ADDR, BOOT_WARNING_44_WIDTH, BOOT_WARNING_44_HEIGHT); slot++; }
    if(mismatch45) { startupDrawDiagnosticSlot(slot, (u16)(firstY + slot * rowStep), BOOT_WARNING_45_ADDR, BOOT_WARNING_45_WIDTH, BOOT_WARNING_45_HEIGHT); slot++; }
    if(mismatch46) { startupDrawDiagnosticSlot(slot, (u16)(firstY + slot * rowStep), BOOT_WARNING_46_ADDR, BOOT_WARNING_46_WIDTH, BOOT_WARNING_46_HEIGHT); slot++; }
  }
  BOOT_LABEL(BOOT_TAPTOCONTINUE, 145, 257);

  while(!isPress()) loopProcess();
  TS_Get_Coordinates(&touchX, &touchY);
  (void)touchX; (void)touchY;
  while(isPress()) loopProcess();
  infoMenu.cur = savedMenuCur;
  TSC_ReDrawTouchItem = savedRedraw;
}

/* Called by the MKS startup after HAL, FSMC LCD, SPI1 flash/touch and the
 * touch coordinate transform have been initialized.  Never run the BIQU/F1
 * peripheral setup on this target. */
void K40_AppInit(void)
{
  bool statusBmpUpdateOk;

  OS_TimerInit(0U, 0U);
  W25Qxx_Init();
  statusBmpUpdateOk = scanUpdates();

  if(readStoredPara() == false)
  {    
    TSC_Calibration();
    infoSettings.baudrate = 115200;
    infoSettings.jogXPositive = 1U;
    infoSettings.jogYPositive = 1U;
    infoSettings.jogZPositive = 0U;
    infoSettings.sdSerialLogEnabled = 0U;
    infoSettings.sdTestMatJobEnabled = 0U;
    (void)storePara();
  }
  /* Open the serial port and arm the command queue while the logo is
   * displayed. The queue does not drain until ControllerMonitor_Task()
   * brings infoHost.connected up on the first fresh status report, so this
   * does not race with the controller's own boot sequence. */
  USART3_Config(infoSettings.baudrate);
  GrblComm_Init();
  ControllerMonitor_Init();
  serialLogInit();
  parseAckResetAxisTravel();
  parseAckResetAxisFeedRates();

  LOGO_ReadDisplay();
  if(!statusBmpUpdateOk)
  {
    BOOT_LABEL(BOOT_BITMAPLOADFAILED, 8, 8);
  }

  infoMenu.cur = 0;
  infoMenu.menu[infoMenu.cur] = menuMain;

  /* Block the touchscreen scene callbacks while the handshake is running.
   * A stray touch must not change infoMenu while startupConnectController()
   * is iterating loopProcess(). */
  {
    void (*savedRedraw)(u8, u8) = TSC_ReDrawTouchItem;
    const u32 logoStartedAt = OS_GetTime();
    TSC_ReDrawTouchItem = startupTouchNoOp;

    /* Keep the initial logo visible for a fixed five seconds while the
     * controller communication continues to be serviced in the background. */
    while((u32)(OS_GetTime() - logoStartedAt) < STARTUP_LOGO_DURATION_TICKS)
      loopProcess();

    startupConnectController();
    TSC_ReDrawTouchItem = savedRedraw;
  }
  startupShowGrblHalHomingWarning();
}

void K40_AppTask(void)
{
  if(infoMenu.menu[infoMenu.cur] != NULL)
    (*infoMenu.menu[infoMenu.cur])();
}

