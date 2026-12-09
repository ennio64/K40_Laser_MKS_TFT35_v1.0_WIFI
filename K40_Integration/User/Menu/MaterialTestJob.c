#include "MaterialTestJob.h"
#include "includes.h"
#include "GrblComm.h"
#include "serialLog.h"
#include "parseACK.h"
#include "coordinate.h"
#include "Settings.h"
#include "Hal/w25qxx.h"
#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <math.h>

#define MTJ_STATUS_MAX_AGE       100U
#define MTJ_LIMIT_MARGIN_MM      1.0f
#define MTJ_LEFT_MARGIN_MM       13.0f
#define MTJ_RIGHT_MARGIN_MM       2.0f
#define MTJ_TOP_MARGIN_MM        14.0f
#define MTJ_BOTTOM_MARGIN_MM      2.0f
#define MTJ_CELL_MARGIN_MM        0.45f
#define MTJ_HATCH_STEP_MM         0.30f
#define MTJ_TEXT_MAX_CHARS       40U
#define MTJ_FONT_GLYPH_BYTES     (BYTE_HEIGHT * BYTE_WIDTH / 8U)
#define MTJ_TEXT_PITCH_MAX       0.16f
#define MTJ_TEXT_PITCH_MIN       0.06f

/* Abort sequence timing (OS_GetTime ticks: 10 ms each). */
#define MTJ_ABORT_RESET_TIMEOUT_TICKS     500U   /* 5 s reconnect */
#define MTJ_ABORT_UNLOCK_TIMEOUT_TICKS    200U   /* 2 s $X ack */
#define MTJ_ABORT_FINAL_M5_TIMEOUT_TICKS  100U   /* 1 s M5 ack */
#define MTJ_ABORT_UNLOCK_RETRIES            3U

typedef enum
{
    MTJ_IDLE = 0,
    MTJ_PREPARE_GCODE,
    MTJ_READY_CONFIRM,
    MTJ_RUNNING,
    MTJ_CLEANUP_M5,
    MTJ_CLEANUP_G90,
    MTJ_ABORT,              /* NEW: M5 -> reset -> wait -> $X -> M5 -> CANCELLED */
    MTJ_COMPLETE,
    MTJ_FAILED,
    MTJ_CANCELLED
} MTJ_STATE;

typedef enum
{
    MTJ_KIND_NONE = 0,
    MTJ_KIND_FRAME,
    MTJ_KIND_CUT,
    MTJ_KIND_ENGRAVE
} MTJ_KIND;

typedef enum
{
    MTJ_GEN_INIT_M5 = 0,
    MTJ_GEN_INIT_G21,
    MTJ_GEN_INIT_G94,
    MTJ_GEN_INIT_G91,
    MTJ_GEN_TITLE,
    MTJ_GEN_POWER_LABELS,
    MTJ_GEN_SPEED_LABELS,
    MTJ_GEN_CELLS,
    MTJ_GEN_OUTER_BORDER,
    MTJ_GEN_RETURN_ORIGIN,
    MTJ_GEN_FINAL_M5,
    MTJ_GEN_FINAL_G90,
    MTJ_GEN_FINAL_M30,
    MTJ_GEN_DONE
} MTJ_GEN_PHASE;

typedef struct
{
    char text[MTJ_TEXT_MAX_CHARS + 1U];
    uint8_t glyphs[MTJ_TEXT_MAX_CHARS][MTJ_FONT_GLYPH_BYTES];
    uint16_t pixelWidth;
    uint16_t charCount;
    uint16_t cursor;
    uint8_t row;
    uint8_t stage;
    uint16_t runStart;
    uint16_t runEnd;
    bool lineLaserActive;
    float x;
    float y;
    float pitch;
    uint32_t powerS;
    uint16_t feed;
} MTJ_TEXT_RENDERER;

static MTJ_STATE mtjState = MTJ_IDLE;
/* Execution is explicitly held until the JOB STARTED popup has been removed. */
static bool mtjStartGateReleased = true;
static bool mtjPaused = false;
static MTJ_KIND mtjKind = MTJ_KIND_NONE;
static MTJ_GEN_PHASE mtjPhase = MTJ_GEN_DONE;
static GCM_REQUEST_ID mtjRequestId = 0U;
static uint32_t mtjGcodeLineNumber = 0U;
static uint32_t mtjGcodeTotalLines = 0U;
/* Phase boundaries are captured from the exact numbered preflight stream.
 * They remain valid through confirmation and execution of this job. */
static uint32_t mtjPhaseFirstLine[4];
static uint32_t mtjPhaseLastLine[4];
static MTJ_EXEC_PHASE mtjGeneratedPhase = MTJ_EXEC_PHASE_NONE;
/* Last phase for which a header comment has already been written to the
 * SD mirror. Reset on every new preflight and every confirmed execution. */
static MTJ_EXEC_PHASE mtjSavedPhase = MTJ_EXEC_PHASE_NONE;
static bool mtjPhaseRangesReady = false;
static bool mtjRequestPending = false;
static bool mtjCommandBuilt = false;
static char mtjCommandBuffer[GRBL_COMM_COMMAND_MAX];

/* Abort sequence state. */
static uint8_t mtjAbortStep = 0U;
static uint32_t mtjAbortStamp = 0U;
static uint8_t mtjAbortUnlockRetries = 0U;
static GCM_REQUEST_ID mtjAbortRequestId = 0U;
static bool mtjAbortRequestPending = false;

static const MATERIAL_TEST_SETTINGS *mtjSettings;
static uint8_t mtjGrid;
static int8_t mtjSignX = 1;
static int8_t mtjSignY = 1;
static float mtjWidth;
static float mtjHeight;
static float mtjLocalX;
static float mtjLocalY;
static float mtjGridX;
static float mtjGridY;
static float mtjGridW;
static float mtjGridH;
static float mtjCellW;
static float mtjCellH;
static float mtjCurrentCellX0;
static float mtjCurrentCellX1;
static float mtjCurrentCellY0;
static float mtjCurrentCellY1;
static float mtjScanY;
static bool mtjScanReverse;
static uint8_t mtjCellRow;
static uint8_t mtjCellCol;
static uint8_t mtjCellStage;
static bool mtjCellPrepared;
static uint8_t mtjOuterStage;
static uint16_t mtjCurrentSpeed;
static uint16_t mtjCurrentPower;
static uint32_t mtjLaserS;
static float mtjLaserMaxS;
static float mtjAxisMaxFeedX;
static float mtjAxisMaxFeedY;
static float mtjEstimateX;
static float mtjEstimateY;
static float mtjEstimatedSeconds;
static uint16_t mtjTextFeed;
static uint32_t mtjTextPowerS;
static MTJ_TEXT_RENDERER mtjText;
static bool mtjTextActive;
static uint8_t mtjLabelIndex;
static char mtjStatus[48] = "READY";
static char mtjError[48] = "READY";
static MTJ_STATUS_SEVERITY mtjStatusSeverity = MTJ_STATUS_INFO;
static uint16_t mtjStatusRevision = 0U;

/* Persistent warning dismissal, bound to mtjStatusRevision. A warning that
 * the user has already dismissed stays dismissed when the Material Test
 * scene is exited and re-entered, while a new warning published by this
 * module (new revision) remains eligible for display. 0xFFFF is a value
 * that mtjStatusRevision never takes at startup (it starts at 1 after the
 * first mtjSetStatus call). */
static uint16_t mtjDismissedWarningRevision = 0xFFFFU;
/* Error popups use the same revision-scoped dismissal as warnings. Keep the
 * failed job/status intact; only suppress redisplay of the acknowledged
 * error when the scene is entered again. */
static uint16_t mtjDismissedErrorRevision = 0xFFFFU;

static MTJ_STATUS_SEVERITY mtjClassifyStatus(const char *text)
{
    static const char * const warningMessages[] = {
        "HOME X / Y FIRST",
        "CONTROLLER NOT IDLE",
        "CONTROLLER BUSY",
        "W/H OUT OF TRAVEL",
        "AXIS TRAVEL NOT READY",
        "AXIS FEED NOT READY",
        "SPEED ABOVE AXIS LIMIT",
        "JOB ALREADY ACTIVE",
        "W/H TOO SMALL",
        "SD SAVE FAILED - SENDING",
        "JOB CANCELLED",
        "JOB CANCELLED / SD SAVE ERROR"
    };
    uint8_t i;

    if(text == NULL || text[0] == '\0')
        return MTJ_STATUS_INFO;

    /* All abort-phase messages start with "JOB CANCELLED" (e.g.
     * "JOB CANCELLED - STOPPING", "JOB CANCELLED - WAITING RESET",
     * "JOB CANCELLED / UNLOCK FAILED"). Treat them as warnings so the UI
     * keeps showing the warning popup throughout the unlock sequence. */
    if(strncmp(text, "JOB CANCELLED", 13U) == 0)
        return MTJ_STATUS_WARNING;

    if(strstr(text, "COMPLETE") != NULL)
        return (strstr(text, "SD SAVE ERROR") != NULL)
             ? MTJ_STATUS_WARNING : MTJ_STATUS_SUCCESS;

    for(i = 0U; i < (uint8_t)(sizeof(warningMessages) / sizeof(warningMessages[0])); i++)
    {
        if(strcmp(text, warningMessages[i]) == 0)
            return MTJ_STATUS_WARNING;
    }

    if(strncmp(text, "INVALID", 7U) == 0
       || strcmp(text, "MACHINE POS NOT READY") == 0
       || strstr(text, "TIMEOUT") != NULL
       || strstr(text, "GRBL ERR") != NULL
       || strstr(text, "GRBL ALARM") != NULL
       || strstr(text, "TX UNCERTAIN") != NULL
       || strstr(text, "SESSION LOST") != NULL)
        return MTJ_STATUS_ERROR;

    return MTJ_STATUS_INFO;
}
static uint32_t mtjCurrentCleanupStep;
static bool mtjJobModeEngrave;

/* Optional SD copy of the exact G-code lines that are also queued to GRBL.
 * Saving is supplemental: an SD write error never switches the job to
 * file-only mode and does not suppress serial transmission. */
static FIL mtjGcodeFile;
static bool mtjGcodeFileOpen = false;
static bool mtjGcodeSaveFailed = false;
static char mtjGcodePath[32];
static bool mtjGcodeTemporarySpool = false;

static void mtjGcodeSaveClose(const char *resultComment);

static void mtjSetStatus(const char *text)
{
    if(text == NULL)
        text = "";
    /* Status is polled on every job task iteration. Do not publish a new
     * revision when the visible status has not changed, otherwise the UI
     * interprets every poll as a fresh popup event. */
    if(strcmp(mtjStatus, text) == 0)
        return;
    (void)snprintf(mtjStatus, sizeof(mtjStatus), "%s", text);
    mtjStatusSeverity = mtjClassifyStatus(mtjStatus);
    mtjStatusRevision++;
    if(mtjStatusRevision == 0U)
        mtjStatusRevision = 1U;
}

static void mtjFail(const char *reason)
{
    if(reason == NULL)
        reason = "JOB ERROR";
    (void)snprintf(mtjError, sizeof(mtjError), "%s", reason);
    mtjSetStatus(reason);
    serialLogRecord("JOB", reason, strlen(reason));
    if(mtjState == MTJ_PREPARE_GCODE)
        mtjGcodeSaveClose("PRE-SAVE ABORTED");
    mtjStatusSeverity = MTJ_STATUS_ERROR;
    mtjPaused = false;
    mtjState = MTJ_CLEANUP_M5;
    mtjRequestPending = false;
    mtjRequestId = 0U;
    mtjGcodeLineNumber = 0U;
    mtjCommandBuilt = false;
    mtjCurrentCleanupStep = 0U;
}

static bool mtjAppendAxis(char *out, size_t capacity, char axis, int32_t milli)
{
    char part[24];
    uint32_t magnitude;
    int length;

    if(milli == 0)
        return true;

    if(milli < 0)
        magnitude = (uint32_t)(-(int64_t)milli);
    else
        magnitude = (uint32_t)milli;

    length = snprintf(part, sizeof(part), " %c%s%lu.%03lu",
                      axis, (milli < 0) ? "-" : "",
                      (unsigned long)(magnitude / 1000U),
                      (unsigned long)(magnitude % 1000U));
    if(length < 0 || (size_t)length >= sizeof(part)
       || strlen(out) + (size_t)length >= capacity)
        return false;
    strcat(out, part);
    return true;
}

static int32_t mtjToMilli(float value)
{
    float scaled = value * 1000.0f;
    if(scaled >= 0.0f)
        return (int32_t)(scaled + 0.5f);
    return (int32_t)(scaled - 0.5f);
}

static bool mtjGcodeWriteRaw(const char *text)
{
    UINT written = 0U;
    UINT length;

    if(!mtjGcodeFileOpen || text == NULL)
        return false;

    length = (UINT)strlen(text);
    if(length == 0U)
        return true;

    if(f_write(&mtjGcodeFile, text, length, &written) != FR_OK
       || written != length)
    {
        mtjGcodeSaveFailed = true;
        (void)f_close(&mtjGcodeFile);
        mtjGcodeFileOpen = false;
        return false;
    }
    return true;
}

static void mtjGcodeSaveComment(const char *comment)
{
    char record[128];
    int length;

    if(!mtjGcodeFileOpen || comment == NULL || comment[0] == '\0')
        return;

    length = snprintf(record, sizeof(record), "; %s\r\n", comment);
    if(length < 0 || (size_t)length >= sizeof(record))
    {
        mtjGcodeSaveFailed = true;
        (void)f_close(&mtjGcodeFile);
        mtjGcodeFileOpen = false;
        return;
    }
    (void)mtjGcodeWriteRaw(record);
}

static void mtjGcodeSaveCommand(const char *line)
{
    char record[GRBL_COMM_COMMAND_MAX + 4U];
    int length;

    if(!mtjGcodeFileOpen || line == NULL || line[0] == '\0')
        return;

    length = snprintf(record, sizeof(record), "%s\r\n", line);
    if(length < 0 || (size_t)length >= sizeof(record))
    {
        mtjGcodeSaveFailed = true;
        (void)f_close(&mtjGcodeFile);
        mtjGcodeFileOpen = false;
        return;
    }
    (void)mtjGcodeWriteRaw(record);
}

static void mtjGcodeSaveClose(const char *resultComment)
{
    if(!mtjGcodeFileOpen)
        return;

    if(resultComment != NULL && resultComment[0] != '\0')
    {
        char comment[64];
        int length = snprintf(comment, sizeof(comment), "; %s\r\n",
                              resultComment);
        if(length > 0 && (size_t)length < sizeof(comment))
            (void)mtjGcodeWriteRaw(comment);
    }

    if(mtjGcodeFileOpen)
    {
        if(f_sync(&mtjGcodeFile) != FR_OK)
            mtjGcodeSaveFailed = true;
        if(f_close(&mtjGcodeFile) != FR_OK)
            mtjGcodeSaveFailed = true;
        mtjGcodeFileOpen = false;
    }
    if(mtjGcodeTemporarySpool)
    {
        if(f_unlink(mtjGcodePath) != FR_OK)
            mtjGcodeSaveFailed = true;
        mtjGcodeTemporarySpool = false;
        mtjGcodePath[0] = '\0';
    }
}

static void mtjGcodeSaveStart(MTJ_KIND kind, bool executeFile)
{
    FRESULT result;
    char header[96];
    const char *mode;
    const char *filename;
    int length;

    if(mtjGcodeFileOpen)
        mtjGcodeSaveClose("PREVIOUS JOB CLOSED");

    mtjGcodeSaveFailed = false;
    mtjGcodePath[0] = '\0';

    mtjGcodeTemporarySpool = false;
    /* SD export is optional. The preflight pass always regenerates the job
     * in RAM, counts numbered lines and estimates duration; it must not need
     * a card when both optional SD logging/export features are disabled. */
    if(!infoSettings.sdTestMatJobEnabled)
        return;

    switch(kind)
    {
        case MTJ_KIND_FRAME:
            mode = "FRAME";
            filename = "SD:/TESTMAT/FRAME.nc";
            break;
        case MTJ_KIND_CUT:
            mode = "CUT";
            filename = executeFile ? "SD:/TESTMAT/EXECUTE_CUT.GCO" : "SD:/TESTMAT/CUT.nc";
            break;
        case MTJ_KIND_ENGRAVE:
            mode = "ENGRAVE";
            filename = executeFile ? "SD:/TESTMAT/EXECUTE_ENGRAVE.GCO" : "SD:/TESTMAT/ENGRAVE.nc";
            break;
        default:
            mtjGcodeSaveFailed = true;
            return;
    }

    if(!mountSDCard())
    {
        mtjGcodeSaveFailed = true;
        return;
    }

    result = f_mkdir("SD:/TESTMAT");
    if(result != FR_OK && result != FR_EXIST)
    {
        mtjGcodeSaveFailed = true;
        return;
    }

    result = f_open(&mtjGcodeFile, filename, FA_CREATE_ALWAYS | FA_WRITE);
    if(result != FR_OK)
    {
        mtjGcodeSaveFailed = true;
        return;
    }

    mtjGcodeFileOpen = true;
    (void)snprintf(mtjGcodePath, sizeof(mtjGcodePath), "%s", filename);

    /* Metadata comments are valid G-code and do not affect machine motion. */
    (void)snprintf(header, sizeof(header),
                   "; K40 LASER MATERIAL TEST\r\n; MODE: %s\r\n", mode);
    if(!mtjGcodeWriteRaw(header))
        return;

    if(kind != MTJ_KIND_FRAME)
    {
        (void)snprintf(header, sizeof(header),
                       "; MATRIX: %ux%u\r\n",
                       (unsigned)mtjSettings->gridSize,
                       (unsigned)mtjSettings->gridSize);
        if(!mtjGcodeWriteRaw(header))
            return;
    }

    {
        char widthText[20];
        char heightText[20];
        int32_t widthMilli = mtjToMilli(mtjSettings->widthMm);
        int32_t heightMilli = mtjToMilli(mtjSettings->heightMm);
        uint32_t widthAbs = (uint32_t)(widthMilli < 0 ? -widthMilli : widthMilli);
        uint32_t heightAbs = (uint32_t)(heightMilli < 0 ? -heightMilli : heightMilli);

        length = snprintf(widthText, sizeof(widthText), "%lu.%03lu",
                          (unsigned long)(widthAbs / 1000U),
                          (unsigned long)(widthAbs % 1000U));
        if(length < 0 || (size_t)length >= sizeof(widthText))
        {
            mtjGcodeSaveFailed = true;
            mtjGcodeSaveClose(NULL);
            return;
        }
        length = snprintf(heightText, sizeof(heightText), "%lu.%03lu",
                          (unsigned long)(heightAbs / 1000U),
                          (unsigned long)(heightAbs % 1000U));
        if(length < 0 || (size_t)length >= sizeof(heightText))
        {
            mtjGcodeSaveFailed = true;
            mtjGcodeSaveClose(NULL);
            return;
        }

        (void)snprintf(header, sizeof(header),
                       "; WIDTH_MM: %s\r\n; HEIGHT_MM: %s\r\n",
                       widthText, heightText);
        if(!mtjGcodeWriteRaw(header))
            return;
    }

    (void)mtjGcodeWriteRaw("; Generated commands are also sent to GRBL.\r\n");

    if(!executeFile && kind != MTJ_KIND_FRAME)
    {
        char summary[160];
        char widthText[20];
        char heightText[20];
        uint32_t widthAbs = (uint32_t)(mtjToMilli(mtjWidth) < 0
                                     ? -mtjToMilli(mtjWidth) : mtjToMilli(mtjWidth));
        uint32_t heightAbs = (uint32_t)(mtjToMilli(mtjHeight) < 0
                                      ? -mtjToMilli(mtjHeight) : mtjToMilli(mtjHeight));
        (void)snprintf(widthText, sizeof(widthText), "%lu.%03lu",
                       (unsigned long)(widthAbs / 1000U),
                       (unsigned long)(widthAbs % 1000U));
        (void)snprintf(heightText, sizeof(heightText), "%lu.%03lu",
                       (unsigned long)(heightAbs / 1000U),
                       (unsigned long)(heightAbs % 1000U));
        (void)snprintf(summary, sizeof(summary),
                       "MATERIAL TEST MODE=%s GRID=%ux%u SIZE=%sx%smm SPEED=%u-%u POWER=%u-%u",
                       mode, (unsigned)mtjSettings->gridSize,
                       (unsigned)mtjSettings->gridSize, widthText, heightText,
                       (unsigned)mtjSettings->speedMin,
                       (unsigned)mtjSettings->speedMax,
                       (unsigned)mtjSettings->powerMin,
                       (unsigned)mtjSettings->powerMax);
        mtjGcodeSaveComment(summary);
    }
}

static void mtjSetRunningStatus(void)
{
    if(mtjKind == MTJ_KIND_FRAME)
    {
        /* FRAME has no CUT/ENGRAVE phases; keep the historical wording. */
        mtjSetStatus(mtjGcodeSaveFailed ? "FRAMING / SD SAVE ERROR"
                                        : "FRAMING");
    }
    else
    {
        /* The UI detects the JOB STARTED transition from this exact
         * wording and uses it to release the execution gate. Keep it
         * stable regardless of SD logging state; SD status is reported
         * separately in the completion message. */
        mtjSetStatus(mtjJobModeEngrave
                     ? "ENGRAVE JOB RUNNING" : "CUT JOB RUNNING");
    }
}

static bool mtjBuildMove(char *out, size_t capacity, const char *motion,
                         float targetX, float targetY, uint16_t feed)
{
    int32_t dx = mtjToMilli((targetX - mtjLocalX) * (float)mtjSignX);
    int32_t dy = mtjToMilli((targetY - mtjLocalY) * (float)mtjSignY);
    int length;

    if(dx == 0 && dy == 0)
        return false;

    length = snprintf(out, capacity, "%s", motion);
    if(length < 0 || (size_t)length >= capacity)
        return false;

    if(!mtjAppendAxis(out, capacity, 'X', dx)
       || !mtjAppendAxis(out, capacity, 'Y', dy))
        return false;

    if(strcmp(motion, "G1") == 0)
    {
        char feedText[16];
        int feedLength = snprintf(feedText, sizeof(feedText), " F%u", feed);
        if(feedLength < 0 || strlen(out) + (size_t)feedLength >= capacity)
            return false;
        strcat(out, feedText);
    }

    mtjLocalX = targetX;
    mtjLocalY = targetY;
    return true;
}

/* Estimate nominal motion time from the exact generated G-code stream.
 * G1 uses the programmed path feed. G0 uses the configured per-axis maximum
 * feed rates, with simultaneous XY travel limited by the slower axis.
 * Acceleration, junction planning and serial/ACK latency are not predictable
 * from this stream alone and are intentionally not fabricated here. */
static void mtjEstimateReset(void)
{
    mtjEstimateX = 0.0f;
    mtjEstimateY = 0.0f;
    mtjEstimatedSeconds = 0.0f;
}

static void mtjEstimateCommand(const char *line)
{
    char *end;
    const char *p;
    unsigned int gcode;
    float targetX = mtjEstimateX;
    float targetY = mtjEstimateY;
    float feed = 0.0f;
    bool hasFeed = false;
    bool hasAxis = false;
    float dx, dy, seconds;

    if(line == NULL || line[0] != 'G')
        return;
    gcode = (unsigned int)strtoul(line + 1, &end, 10);
    if(end == line + 1 || (gcode != 0U && gcode != 1U))
        return;

    p = end;
    while(*p != '\0')
    {
        char axis = *p;
        if(axis == 'X' || axis == 'Y' || axis == 'F')
        {
            float value = strtof(p + 1, &end);
            if(end != p + 1)
            {
                if(axis == 'X') { targetX += value; hasAxis = true; }
                else if(axis == 'Y') { targetY += value; hasAxis = true; }
                else { feed = value; hasFeed = true; }
                p = end;
                continue;
            }
        }
        p++;
    }

    if(!hasAxis)
        return;

    dx = fabsf(targetX - mtjEstimateX);
    dy = fabsf(targetY - mtjEstimateY);
    if(gcode == 1U)
    {
        float distance = sqrtf((dx * dx) + (dy * dy));
        if(!hasFeed || feed <= 0.0f)
            return;
        seconds = (distance / feed) * 60.0f;
    }
    else
    {
        float tx = (mtjAxisMaxFeedX > 0.0f) ? dx / mtjAxisMaxFeedX : 0.0f;
        float ty = (mtjAxisMaxFeedY > 0.0f) ? dy / mtjAxisMaxFeedY : 0.0f;
        float minutes = (tx > ty) ? tx : ty;
        seconds = minutes * 60.0f;
    }

    if(seconds >= 0.0f && seconds < 864000.0f)
        mtjEstimatedSeconds += seconds;
    mtjEstimateX = targetX;
    mtjEstimateY = targetY;
}

static bool mtjValidateSettings(bool requireFeed)
{
    float maxTravelX, maxTravelY;
    float maxFeedX, maxFeedY;
    float minX, maxX, minY, maxY;
    float endX, endY;
    float mposX, mposY, mposZ;

    if(mtjSettings == NULL)
        return false;

    if(mtjSettings->gridSize != 3U
       && mtjSettings->gridSize != 5U
       && mtjSettings->gridSize != 7U)
    {
        mtjSetStatus("INVALID MATRIX SIZE");
        return false;
    }

    if(mtjSettings->speedMin == 0U
       || mtjSettings->speedMax <= mtjSettings->speedMin
       || mtjSettings->powerMax > 100U
       || mtjSettings->powerMin > mtjSettings->powerMax
       || mtjSettings->powerText > 100U
       || mtjSettings->textSpeed == 0U || mtjSettings->textSpeed > 10000U
       || mtjSettings->perimeterSpeed == 0U || mtjSettings->perimeterSpeed > 10000U
       || mtjSettings->perimeterPower > 100U)
    {
        mtjSetStatus("INVALID SPEED / POWER");
        return false;
    }

    if(mtjSettings->widthMm < 1.0f || mtjSettings->widthMm > 500.0f
       || mtjSettings->heightMm < 1.0f || mtjSettings->heightMm > 500.0f
       || mtjSettings->widthMm != mtjSettings->widthMm
       || mtjSettings->heightMm != mtjSettings->heightMm)
    {
        mtjSetStatus("INVALID W / H");
        return false;
    }

    if(!parseAckConnectionFresh(MTJ_STATUS_MAX_AGE)
       || !parseAckStatusFresh(MTJ_STATUS_MAX_AGE)
       || !parseAckMachineIdle(MTJ_STATUS_MAX_AGE))
    {
        mtjSetStatus("CONTROLLER NOT IDLE");
        return false;
    }

    if(GrblComm_IsBusy())
    {
        mtjSetStatus("CONTROLLER BUSY");
        return false;
    }

    /* SETUP > DEBUG DIAGNOSTICS > FORCE HOMING is the existing
     * TFT-side homing-check bypass used for bench testing.  It bypasses
     * only the TFT's X/Y homed flags; connection, IDLE, fresh MPos,
     * axis travel and the W/H soft-limit checks below remain mandatory. */
    if((!parseAckAxisHomed('X') || !parseAckAxisHomed('Y'))
       && !settingsForceHomingDebugEnabled())
    {
        mtjSetStatus("HOME X / Y FIRST");
        return false;
    }

    if(!parseAckGetFreshMPos(MTJ_STATUS_MAX_AGE, &mposX, &mposY, &mposZ))
    {
        mtjSetStatus("MACHINE POS NOT READY");
        return false;
    }

    if(!parseAckGetAxisMaxTravel('X', &maxTravelX)
       || !parseAckGetAxisMaxTravel('Y', &maxTravelY)
       || maxTravelX <= 2.0f || maxTravelY <= 2.0f)
    {
        mtjSetStatus("AXIS TRAVEL NOT READY");
        return false;
    }

    mtjSignX = infoSettings.jogXPositive ? 1 : -1;
    mtjSignY = infoSettings.jogYPositive ? 1 : -1;

    minX = (mtjSignX > 0) ? 0.0f : -maxTravelX;
    maxX = (mtjSignX > 0) ? maxTravelX : 0.0f;
    minY = (mtjSignY > 0) ? 0.0f : -maxTravelY;
    maxY = (mtjSignY > 0) ? maxTravelY : 0.0f;

    endX = mposX + ((float)mtjSignX * mtjSettings->widthMm);
    endY = mposY + ((float)mtjSignY * mtjSettings->heightMm);

    /* The current point may legitimately lie exactly on the machine
     * origin/boundary (MPos X0/Y0).  Apply the safety margin to the
     * destination of the rectangle, not to its starting point: the
     * rectangle moves away from the selected travel boundary. */
    if(mposX < minX
       || mposX > maxX
       || mposY < minY
       || mposY > maxY
       || endX < (minX + MTJ_LIMIT_MARGIN_MM)
       || endX > (maxX - MTJ_LIMIT_MARGIN_MM)
       || endY < (minY + MTJ_LIMIT_MARGIN_MM)
       || endY > (maxY - MTJ_LIMIT_MARGIN_MM))
    {
        mtjSetStatus("W/H OUT OF TRAVEL");
        return false;
    }

    if(requireFeed)
    {
        if(!parseAckGetAxisMaxFeedRate('X', &maxFeedX)
           || !parseAckGetAxisMaxFeedRate('Y', &maxFeedY))
        {
            mtjSetStatus("AXIS FEED NOT READY");
            return false;
        }

        mtjAxisMaxFeedX = maxFeedX;
        mtjAxisMaxFeedY = maxFeedY;
        {
            uint16_t textSpeed = mtjSettings->textSpeed;
            uint16_t perimeterSpeed = mtjSettings->perimeterSpeed;
            if((float)mtjSettings->speedMax > maxFeedX
               || (float)mtjSettings->speedMax > maxFeedY
               || (float)textSpeed > maxFeedX
               || (float)textSpeed > maxFeedY
               || (float)perimeterSpeed > maxFeedX
               || (float)perimeterSpeed > maxFeedY)
            {
                mtjSetStatus("SPEED ABOVE AXIS LIMIT");
                return false;
            }
        }
    }

    mtjWidth = mtjSettings->widthMm;
    mtjHeight = mtjSettings->heightMm;
    mtjGrid = mtjSettings->gridSize;
    mtjLocalX = 0.0f;
    mtjLocalY = 0.0f;
    return true;
}

static uint32_t mtjPowerToS(uint16_t percentage)
{
    float scaled = (mtjLaserMaxS * (float)percentage) / 100.0f;
    if(scaled <= 0.0f)
        return 0U;
    if(scaled >= 100000.0f)
        return 100000U;
    return (uint32_t)(scaled + 0.5f);
}

static bool mtjTextPixelOn(uint16_t pixelX, uint8_t row)
{
    const uint16_t advance = (uint16_t)(BYTE_WIDTH + 2U);
    uint16_t charIndex = (uint16_t)(pixelX / advance);
    uint16_t col = (uint16_t)(pixelX % advance);
    uint32_t bits;

    if(charIndex >= mtjText.charCount || col >= BYTE_WIDTH)
        return false;

    bits = ((uint32_t)mtjText.glyphs[charIndex][col * 3U] << 16)
         | ((uint32_t)mtjText.glyphs[charIndex][col * 3U + 1U] << 8)
         | (uint32_t)mtjText.glyphs[charIndex][col * 3U + 2U];

    return (bits & (1UL << (BYTE_HEIGHT - 1U - row))) != 0U;
}

static bool mtjBeginText(const char *text, float boxX, float boxY,
                         float boxW, float boxH, uint32_t powerS,
                         uint16_t feed)
{
    uint8_t i;
    uint16_t chars;
    uint16_t advance;
    float pitchX;
    float pitchY;

    if(text == NULL)
        return false;

    chars = (uint16_t)strlen(text);
    if(chars == 0U || chars > MTJ_TEXT_MAX_CHARS)
        return false;

    memset(&mtjText, 0, sizeof(mtjText));
    (void)snprintf(mtjText.text, sizeof(mtjText.text), "%s", text);

    for(i = 0U; i < chars; i++)
    {
        uint8_t ch = (uint8_t)text[i];
        if(ch >= 0x80U)
            ch = (uint8_t)'?';

        if(!K40_GUI_CopyByteGlyph(ch, mtjText.glyphs[i]))
            return false;
    }

    advance = (uint16_t)(BYTE_WIDTH + 2U);
    mtjText.charCount = chars;
    mtjText.pixelWidth = (uint16_t)(chars * advance - 2U);
    pitchX = boxW / (float)mtjText.pixelWidth;
    pitchY = boxH / (float)BYTE_HEIGHT;
    mtjText.pitch = MTJ_TEXT_PITCH_MAX;
    if(pitchX < mtjText.pitch)
        mtjText.pitch = pitchX;
    if(pitchY < mtjText.pitch)
        mtjText.pitch = pitchY;
    if(mtjText.pitch < MTJ_TEXT_PITCH_MIN)
        return false;

    mtjText.x = boxX + ((boxW - ((float)mtjText.pixelWidth * mtjText.pitch)) / 2.0f);
    mtjText.y = boxY + ((boxH - ((float)BYTE_HEIGHT * mtjText.pitch)) / 2.0f);
    mtjText.powerS = powerS;
    mtjText.feed = feed;
    mtjTextActive = true;
    return true;
}

/* Emit one acknowledged-safe raster text command at a time.
 * M4 keeps the requested POWER percentage proportional to the instantaneous
 * feed rate, which matches the ENGRAVE semantics used for the test matrix.
 * $32=1 is required so GRBL disables the laser during every G0 rapid. */
static bool mtjNextTextCommand(char *out, size_t capacity)
{
    while(mtjText.row < BYTE_HEIGHT)
    {
        if(mtjText.stage == 1U)
        {
            /* Raster text (title and P/S labels) is an engraving pass: M4
             * keeps the effective power proportional to the feed rate. */
            (void)snprintf(out, capacity, "M4 S%lu", (unsigned long)mtjText.powerS);
            mtjText.stage = 2U;
            mtjText.lineLaserActive = true;
            return true;
        }

        if(mtjText.stage == 2U)
        {
            float targetX = mtjText.x + ((float)mtjText.runStart * mtjText.pitch);
            float targetY = mtjText.y + ((float)mtjText.row * mtjText.pitch);
            mtjText.stage = 3U;
            if(mtjBuildMove(out, capacity, "G0", targetX, targetY, 0U))
                return true;
            return false;
        }

        if(mtjText.stage == 3U)
        {
            float targetX = mtjText.x + ((float)mtjText.runEnd * mtjText.pitch);
            float targetY = mtjText.y + ((float)mtjText.row * mtjText.pitch);
            mtjText.stage = 0U;
            if(mtjBuildMove(out, capacity, "G1", targetX, targetY, mtjText.feed))
                return true;
            return false;
        }

        if(mtjText.stage == 4U)
        {
            (void)snprintf(out, capacity, "M5");
            mtjText.stage = 0U;
            mtjText.lineLaserActive = false;
            mtjText.row++;
            mtjText.cursor = 0U;
            return true;
        }

        /* stage 0: find the next contiguous dark-pixel run in this row. */
        while(mtjText.cursor < mtjText.pixelWidth
              && !mtjTextPixelOn(mtjText.cursor, mtjText.row))
            mtjText.cursor++;

        if(mtjText.cursor >= mtjText.pixelWidth)
        {
            if(mtjText.lineLaserActive)
            {
                mtjText.stage = 4U;
                continue;
            }
            mtjText.row++;
            mtjText.cursor = 0U;
            continue;
        }

        mtjText.runStart = mtjText.cursor;
        while(mtjText.cursor < mtjText.pixelWidth
              && mtjTextPixelOn(mtjText.cursor, mtjText.row))
            mtjText.cursor++;
        mtjText.runEnd = mtjText.cursor;

        mtjText.stage = mtjText.lineLaserActive ? 2U : 1U;
    }

    if(mtjText.lineLaserActive)
    {
        (void)snprintf(out, capacity, "M5");
        mtjText.lineLaserActive = false;
        mtjTextActive = false;
        return true;
    }

    mtjTextActive = false;
    return false;
}

static uint16_t mtjInterpolate(uint16_t minimum, uint16_t maximum,
                               uint8_t index, uint8_t count)
{
    if(count <= 1U)
        return minimum;
    return (uint16_t)(minimum
        + (((uint32_t)(maximum - minimum) * index) / (count - 1U)));
}

static bool mtjStartLabel(const char *text, float x, float y,
                          float w, float h)
{
    return mtjBeginText(text, x, y, w, h, mtjTextPowerS, mtjTextFeed);
}

static void mtjPrepareGrid(void)
{
    mtjGridX = MTJ_LEFT_MARGIN_MM;
    mtjGridY = MTJ_TOP_MARGIN_MM;
    mtjGridW = mtjWidth - MTJ_LEFT_MARGIN_MM - MTJ_RIGHT_MARGIN_MM;
    mtjGridH = mtjHeight - MTJ_TOP_MARGIN_MM - MTJ_BOTTOM_MARGIN_MM;
    mtjCellW = mtjGridW / (float)mtjGrid;
    mtjCellH = mtjGridH / (float)mtjGrid;

    mtjTextFeed = mtjSettings->textSpeed;
    mtjTextPowerS = mtjPowerToS(mtjSettings->powerText);
}

static bool mtjPrepareCell(void)
{
    float x0, x1, y0, y1;

    if(mtjCellRow >= mtjGrid)
        return false;

    x0 = mtjGridX + ((float)mtjCellCol * mtjCellW);
    x1 = x0 + mtjCellW;
    y0 = mtjGridY + ((float)mtjCellRow * mtjCellH);
    y1 = y0 + mtjCellH;

    mtjCurrentCellX0 = x0 + MTJ_CELL_MARGIN_MM;
    mtjCurrentCellX1 = x1 - MTJ_CELL_MARGIN_MM;
    mtjCurrentCellY0 = y0 + MTJ_CELL_MARGIN_MM;
    mtjCurrentCellY1 = y1 - MTJ_CELL_MARGIN_MM;

    if(mtjCurrentCellX1 <= mtjCurrentCellX0
       || mtjCurrentCellY1 <= mtjCurrentCellY0)
        return false;

    mtjCurrentSpeed = mtjInterpolate(mtjSettings->speedMin,
                                     mtjSettings->speedMax,
                                     mtjCellRow, mtjGrid);
    mtjCurrentPower = mtjInterpolate(mtjSettings->powerMin,
                                     mtjSettings->powerMax,
                                     mtjCellCol, mtjGrid);
    mtjLaserS = mtjPowerToS(mtjCurrentPower);
    return true;
}

static void mtjAdvanceCell(void)
{
    mtjCellStage = 0U;
    mtjCellPrepared = false;
    mtjScanY = 0.0f;
    mtjScanReverse = false;
    mtjCellCol++;
    if(mtjCellCol >= mtjGrid)
    {
        mtjCellCol = 0U;
        mtjCellRow++;
    }
}

static bool mtjNextFrameCommand(char *out, size_t capacity)
{
    switch(mtjOuterStage)
    {
        case 0: strcpy(out, "M5"); mtjOuterStage++; return true;
        case 1: strcpy(out, "G21"); mtjOuterStage++; return true;
        case 2: strcpy(out, "G91"); mtjOuterStage++; return true;
        case 3:
            mtjOuterStage++;
            if(mtjBuildMove(out, capacity, "G0", mtjWidth, 0.0f, 0U)) return true;
            return mtjNextFrameCommand(out, capacity);
        case 4:
            mtjOuterStage++;
            if(mtjBuildMove(out, capacity, "G0", mtjWidth, mtjHeight, 0U)) return true;
            return mtjNextFrameCommand(out, capacity);
        case 5:
            mtjOuterStage++;
            if(mtjBuildMove(out, capacity, "G0", 0.0f, mtjHeight, 0U)) return true;
            return mtjNextFrameCommand(out, capacity);
        case 6:
            mtjOuterStage++;
            if(mtjBuildMove(out, capacity, "G0", 0.0f, 0.0f, 0U)) return true;
            return mtjNextFrameCommand(out, capacity);
        case 7: strcpy(out, "G90"); mtjOuterStage++; return true;
        case 8: strcpy(out, "M5"); mtjOuterStage++; return true;
        case 9: strcpy(out, "M30"); mtjOuterStage++; return true;
        default: return false;
    }
}

static bool mtjNextCellCommand(char *out, size_t capacity)
{
    if(!mtjCellPrepared)
    {
        if(!mtjPrepareCell())
            return false;
        mtjCellPrepared = true;
    }

    if(mtjJobModeEngrave)
    {
        switch(mtjCellStage)
        {
            case 0:
                /* ENGRAVE hatch: M4 keeps the commanded S proportional to
                 * the instantaneous feed rate, matching typical raster
                 * engraving semantics. */
                (void)snprintf(out, capacity, "M4 S%lu", (unsigned long)mtjLaserS);
                mtjScanY = mtjCurrentCellY0;
                mtjScanReverse = false;
                mtjCellStage = 1U;
                return true;
            case 1:
                if(mtjScanY > mtjCurrentCellY1)
                {
                    mtjCellStage = 3U;
                    return mtjNextCellCommand(out, capacity);
                }
                mtjCellStage = 2U;
                if(mtjBuildMove(out, capacity, "G0",
                                mtjScanReverse ? mtjCurrentCellX1 : mtjCurrentCellX0,
                                mtjScanY, 0U))
                    return true;
                return mtjNextCellCommand(out, capacity);
            case 2:
                mtjCellStage = 1U;
                if(mtjBuildMove(out, capacity, "G1",
                                mtjScanReverse ? mtjCurrentCellX0 : mtjCurrentCellX1,
                                mtjScanY, mtjCurrentSpeed))
                {
                    mtjScanY += MTJ_HATCH_STEP_MM;
                    mtjScanReverse = !mtjScanReverse;
                    return true;
                }
                mtjScanY += MTJ_HATCH_STEP_MM;
                mtjScanReverse = !mtjScanReverse;
                return mtjNextCellCommand(out, capacity);
            case 3:
                strcpy(out, "M5");
                mtjAdvanceCell();
                return true;
            default:
                return false;
        }
    }

    /* CUT: one rectangular outline per cell, with row speed and column power.
     * CUT remains M3 (constant power), since it is a through-cut contour. */
    switch(mtjCellStage)
    {
        case 0:
            (void)snprintf(out, capacity, "M3 S%lu", (unsigned long)mtjLaserS);
            mtjCellStage++;
            return true;
        case 1:
            mtjCellStage++;
            if(mtjBuildMove(out, capacity, "G0",
                            mtjCurrentCellX0, mtjCurrentCellY0, 0U))
                return true;
            return mtjNextCellCommand(out, capacity);
        case 2:
            mtjCellStage++;
            if(mtjBuildMove(out, capacity, "G1",
                            mtjCurrentCellX1, mtjCurrentCellY0, mtjCurrentSpeed))
                return true;
            return mtjNextCellCommand(out, capacity);
        case 3:
            mtjCellStage++;
            if(mtjBuildMove(out, capacity, "G1",
                            mtjCurrentCellX1, mtjCurrentCellY1, mtjCurrentSpeed))
                return true;
            return mtjNextCellCommand(out, capacity);
        case 4:
            mtjCellStage++;
            if(mtjBuildMove(out, capacity, "G1",
                            mtjCurrentCellX0, mtjCurrentCellY1, mtjCurrentSpeed))
                return true;
            return mtjNextCellCommand(out, capacity);
        case 5:
            mtjCellStage++;
            if(mtjBuildMove(out, capacity, "G1",
                            mtjCurrentCellX0, mtjCurrentCellY0, mtjCurrentSpeed))
                return true;
            return mtjNextCellCommand(out, capacity);
        case 6:
            strcpy(out, "M5");
            mtjAdvanceCell();
            return true;
        default:
            return false;
    }
}

static bool mtjNextOuterCommand(char *out, size_t capacity)
{
    uint16_t power;
    uint16_t speed;

    if(mtjOuterStage == 0U)
    {
        /* Panel perimeter is a cut: keep constant power (M3). */
        power = mtjSettings->perimeterPower;
        speed = mtjSettings->perimeterSpeed;
        mtjCurrentSpeed = speed;
        mtjLaserS = mtjPowerToS(power);
        (void)snprintf(out, capacity, "M3 S%lu", (unsigned long)mtjLaserS);
        mtjOuterStage++;
        return true;
    }

    switch(mtjOuterStage)
    {
        case 1:
            mtjOuterStage++;
            if(mtjBuildMove(out, capacity, "G0", 0.0f, 0.0f, 0U)) return true;
            return mtjNextOuterCommand(out, capacity);
        case 2:
            mtjOuterStage++;
            if(mtjBuildMove(out, capacity, "G1", mtjWidth, 0.0f, mtjCurrentSpeed)) return true;
            return mtjNextOuterCommand(out, capacity);
        case 3:
            mtjOuterStage++;
            if(mtjBuildMove(out, capacity, "G1", mtjWidth, mtjHeight, mtjCurrentSpeed)) return true;
            return mtjNextOuterCommand(out, capacity);
        case 4:
            mtjOuterStage++;
            if(mtjBuildMove(out, capacity, "G1", 0.0f, mtjHeight, mtjCurrentSpeed)) return true;
            return mtjNextOuterCommand(out, capacity);
        case 5:
            mtjOuterStage++;
            if(mtjBuildMove(out, capacity, "G1", 0.0f, 0.0f, mtjCurrentSpeed)) return true;
            return mtjNextOuterCommand(out, capacity);
        case 6:
            strcpy(out, "M5");
            mtjOuterStage++;
            return true;
        default:
            return false;
    }
}

static bool mtjNextJobCommand(char *out, size_t capacity)
{
    char label[MTJ_TEXT_MAX_CHARS + 1U];
    uint16_t value;

    for(;;)
    {
        if(mtjTextActive)
        {
            if(mtjNextTextCommand(out, capacity))
                return true;
            mtjTextActive = false;
        }

        switch(mtjPhase)
        {
            case MTJ_GEN_INIT_M5:
                mtjPhase++;
                strcpy(out, "M5");
                return true;
            case MTJ_GEN_INIT_G21:
                mtjPhase++;
                strcpy(out, "G21");
                return true;
            case MTJ_GEN_INIT_G94:
                mtjPhase++;
                strcpy(out, "G94");
                return true;
            case MTJ_GEN_INIT_G91:
                mtjPhase++;
                strcpy(out, "G91");
                return true;

            case MTJ_GEN_TITLE:
                mtjGeneratedPhase = MTJ_EXEC_PHASE_TEXT_SCALE;
                mtjPhase++;
                (void)snprintf(label, sizeof(label), "K40 LASER MATERIAL TEST - %s",
                               mtjJobModeEngrave ? "ENGRAVED" : "CUT");
                if(!mtjStartLabel(label, 1.0f, 0.3f,
                                  mtjWidth - 2.0f, 5.2f))
                {
                    mtjFail("TITLE FONT ERROR");
                    return false;
                }
                continue;

            case MTJ_GEN_POWER_LABELS:
                mtjGeneratedPhase = MTJ_EXEC_PHASE_TEXT_SCALE;
                if(mtjLabelIndex >= mtjGrid)
                {
                    mtjLabelIndex = 0U;
                    mtjPhase++;
                    continue;
                }
                value = mtjInterpolate(mtjSettings->powerMin,
                                       mtjSettings->powerMax,
                                       mtjLabelIndex, mtjGrid);
                (void)snprintf(label, sizeof(label), "P%u", value);
                if(!mtjStartLabel(label,
                                  mtjGridX + ((float)mtjLabelIndex * mtjCellW),
                                  7.5f, mtjCellW, 5.0f))
                {
                    mtjFail("POWER LABEL FONT ERROR");
                    return false;
                }
                mtjLabelIndex++;
                continue;

            case MTJ_GEN_SPEED_LABELS:
                mtjGeneratedPhase = MTJ_EXEC_PHASE_TEXT_SCALE;
                if(mtjLabelIndex >= mtjGrid)
                {
                    mtjLabelIndex = 0U;
                    mtjPhase++;
                    continue;
                }
                value = mtjInterpolate(mtjSettings->speedMin,
                                       mtjSettings->speedMax,
                                       mtjLabelIndex, mtjGrid);
                (void)snprintf(label, sizeof(label), "S%03u", value);
                if(!mtjStartLabel(label, 0.3f,
                                  mtjGridY + ((float)mtjLabelIndex * mtjCellH),
                                  MTJ_LEFT_MARGIN_MM - 0.6f, mtjCellH))
                {
                    mtjFail("SPEED LABEL FONT ERROR");
                    return false;
                }
                mtjLabelIndex++;
                continue;

            case MTJ_GEN_CELLS:
                mtjGeneratedPhase = MTJ_EXEC_PHASE_TEST_MATRIX;
                if(mtjCellRow >= mtjGrid)
                {
                    mtjPhase++;
                    mtjOuterStage = 0U;
                    continue;
                }
                if(mtjNextCellCommand(out, capacity))
                    return true;
                if(mtjCellRow >= mtjGrid)
                {
                    mtjPhase++;
                    mtjOuterStage = 0U;
                    continue;
                }
                mtjFail("INVALID CELL GEOMETRY");
                return false;

            case MTJ_GEN_OUTER_BORDER:
                mtjGeneratedPhase = MTJ_EXEC_PHASE_PANEL_PERIMETER;
                if(mtjNextOuterCommand(out, capacity))
                    return true;
                mtjPhase++;
                continue;

            case MTJ_GEN_RETURN_ORIGIN:
                mtjPhase++;
                if(mtjBuildMove(out, capacity, "G0", 0.0f, 0.0f, 0U))
                    return true;
                continue;

            case MTJ_GEN_FINAL_M5:
                mtjPhase++;
                strcpy(out, "M5");
                return true;

            case MTJ_GEN_FINAL_G90:
                mtjPhase++;
                strcpy(out, "G90");
                return true;

            case MTJ_GEN_FINAL_M30:
                mtjPhase++;
                strcpy(out, "M30");
                return true;

            case MTJ_GEN_DONE:
            default:
                return false;
        }
    }
}

static bool mtjNextFrameGcode(char *out, size_t capacity)
{
    return mtjNextFrameCommand(out, capacity);
}

static bool mtjSubmit(const char *line)
{
    if(line == NULL || line[0] == '\0')
        return false;

    if(!GrblComm_SubmitLine(line, &mtjRequestId))
        return false;

    mtjRequestPending = true;
    return true;
}

static bool mtjSubmitAndSave(const char *line)
{
    char numbered[GRBL_COMM_COMMAND_MAX];
    int length;
    uint32_t nextLine;

    if(line == NULL || line[0] == '\0' || mtjGcodeLineNumber >= 999999U)
        return false;

    nextLine = mtjGcodeLineNumber + 1U;
    length = snprintf(numbered, sizeof(numbered), "N%lu %s",
                      (unsigned long)nextLine, line);
    if(length < 0 || (size_t)length >= sizeof(numbered))
        return false;

    /* FluidNC reports Ln for numbered commands. The exact same numbered
     * command is sent to UART and mirrored to the SD execution log. */
    if(!mtjSubmit(numbered))
        return false;

    mtjGcodeLineNumber = nextLine;
    mtjGcodeSaveCommand(numbered);
    return true;
}

static void mtjHandleRequestResult(void)
{
    GCM_RESULT result;

    if(!mtjRequestPending)
        return;

    if(!GrblComm_GetRequestResult(mtjRequestId, &result))
    {
        mtjFail("G-CODE ACK LOST");
        return;
    }

    if(result == GCM_RESULT_PENDING)
        return;

    mtjRequestPending = false;
    mtjRequestId = 0U;

    if(result != GCM_RESULT_OK && result != GCM_RESULT_LATE_RESPONSE)
    {
        GRBL_COMM_DIAGNOSTICS diagnostics;
        char status[48];
        char commandShort[24];
        char logEvent[180];
        const char *reason = "GCODE REQUEST FAILED";
        const char *response = "";
        const char *command = "";
        size_t commandLength;

        GrblComm_GetDiagnostics(&diagnostics);
        response = diagnostics.last_response;
        command = diagnostics.last_command;
        (void)snprintf(commandShort, sizeof(commandShort), "%.23s", command);
        commandLength = strlen(commandShort);
        while(commandLength > 0U
              && (commandShort[commandLength - 1U] == '\r'
                  || commandShort[commandLength - 1U] == '\n'))
            commandShort[--commandLength] = '\0';

        switch(result)
        {
            case GCM_RESULT_CONTROLLER_ERROR:
                if(strncmp(response, "error:", 6U) == 0
                   || strncmp(response, "Error:", 6U) == 0)
                    (void)snprintf(status, sizeof(status), "GRBL ERR:%.5s %.23s",
                                   response + 6U, commandShort);
                else
                    (void)snprintf(status, sizeof(status), "GRBL GCODE ERR %.23s", commandShort);
                reason = "GRBL_CONTROLLER_ERROR";
                break;
            case GCM_RESULT_ALARM:
                if(strncmp(response, "ALARM:", 6U) == 0)
                    (void)snprintf(status, sizeof(status), "GRBL ALARM:%.3s %.23s",
                                   response + 6U, commandShort);
                else
                    (void)snprintf(status, sizeof(status), "GRBL ALARM %.23s", commandShort);
                reason = "GRBL_ALARM";
                break;
            case GCM_RESULT_ACK_TIMEOUT:
            {
                const char *displayCommand = commandShort;
                char *numberedCommand = NULL;
                if(commandShort[0] == 'N')
                {
                    numberedCommand = strchr(commandShort, ' ');
                    if(numberedCommand != NULL)
                        displayCommand = numberedCommand + 1;
                }
                if(strstr(displayCommand, "M5") != NULL)
                {
                    if(mtjGcodeLineNumber > 0U)
                        (void)snprintf(status, sizeof(status),
                                       "LASER OFF TIMEOUT\nLINE %lu COMMAND M5",
                                       (unsigned long)mtjGcodeLineNumber);
                    else
                        (void)snprintf(status, sizeof(status),
                                       "LASER OFF TIMEOUT\nCOMMAND: M5");
                    reason = "LASER_OFF_ACK_TIMEOUT";
                }
                else
                {
                    if(mtjGcodeLineNumber > 0U)
                        (void)snprintf(status, sizeof(status),
                                       "COMMAND TIMEOUT\nLINE %lu %.12s",
                                       (unsigned long)mtjGcodeLineNumber, displayCommand);
                    else
                        (void)snprintf(status, sizeof(status),
                                       "COMMUNICATION TIMEOUT\nCOMMAND: %.16s",
                                       displayCommand);
                    reason = "GCODE_ACK_TIMEOUT";
                }
                break;
            }
            case GCM_RESULT_TX_UNCERTAIN:
                (void)snprintf(status, sizeof(status), "TX UNCERTAIN %.23s", commandShort);
                reason = "GCODE_TX_UNCERTAIN";
                break;
            case GCM_RESULT_SESSION_LOST:
                (void)snprintf(status, sizeof(status), "SESSION LOST %.23s", commandShort);
                reason = "GRBL_SESSION_LOST";
                break;
            case GCM_RESULT_INVALID:
                (void)snprintf(status, sizeof(status), "GCODE LINE INVALID");
                reason = "GCODE_LINE_INVALID";
                break;
            case GCM_RESULT_CANCELLED:
                (void)snprintf(status, sizeof(status), "GCODE REQUEST CANCELLED");
                reason = "GCODE_REQUEST_CANCELLED";
                break;
            default:
                (void)snprintf(status, sizeof(status), "GCODE REQUEST FAILED");
                break;
        }

        (void)snprintf(logEvent, sizeof(logEvent), "MTJ_FAIL %s RESP=%.30s CMD=%.90s",
                       reason, response, command);
        serialLogRecord("SYS", logEvent, strlen(logEvent));

        if(mtjState == MTJ_CLEANUP_M5 || mtjState == MTJ_CLEANUP_G90)
        {
            mtjGcodeSaveClose("JOB FAILED - CLEANUP COMMAND ERROR");
            serialJobLogStop("FAILED - CLEANUP COMMAND ERROR");
            mtjState = MTJ_FAILED;
            mtjSetStatus(status);
        }
        else
        {
            mtjFail(status);
        }
        return;
    }
}

bool MaterialTestJob_StartFrame(const MATERIAL_TEST_SETTINGS *settings)
{
    if(mtjState == MTJ_PREPARE_GCODE
       || mtjState == MTJ_READY_CONFIRM
       || mtjState == MTJ_RUNNING
       || mtjState == MTJ_CLEANUP_M5
       || mtjState == MTJ_CLEANUP_G90
       || mtjState == MTJ_ABORT)
    {
        mtjSetStatus("JOB ALREADY ACTIVE");
        return false;
    }

    /* A new job attempt must not inherit the previous job's warning
     * dismissal. The status revision advances on the next mtjSetStatus(),
     * but resetting the dismiss here makes the intent explicit. */
    mtjDismissedWarningRevision = 0xFFFFU;
    mtjDismissedErrorRevision = 0xFFFFU;

    mtjSettings = settings;
    if(!mtjValidateSettings(false))
        return false;

    mtjKind = MTJ_KIND_FRAME;
    mtjCommandBuilt = false;
    mtjOuterStage = 0U;
    mtjLocalX = 0.0f;
    mtjLocalY = 0.0f;
    mtjRequestPending = false;
    mtjRequestId = 0U;
    mtjGcodeLineNumber = 0U;
    mtjCommandBuilt = false;
    mtjCurrentCleanupStep = 0U;
    (void)serialJobLogStart("FRAME");
    serialLogRecord("JOB", "START JOB FRAME", 15U);
    mtjGcodeSaveStart(MTJ_KIND_FRAME, true);
    mtjStartGateReleased = true;
    mtjPaused = false;
    mtjState = MTJ_RUNNING;
    mtjSetRunningStatus();
    return true;
}

bool MaterialTestJob_StartSelected(const MATERIAL_TEST_SETTINGS *settings)
{
    if(mtjState == MTJ_PREPARE_GCODE
       || mtjState == MTJ_READY_CONFIRM
       || mtjState == MTJ_RUNNING
       || mtjState == MTJ_CLEANUP_M5
       || mtjState == MTJ_CLEANUP_G90
       || mtjState == MTJ_ABORT)
    {
        mtjSetStatus("JOB ALREADY ACTIVE");
        return false;
    }

    /* A new job attempt must not inherit the previous job's warning
     * dismissal. The status revision advances on the next mtjSetStatus(),
     * but resetting the dismiss here makes the intent explicit. */
    mtjDismissedWarningRevision = 0xFFFFU;
    mtjDismissedErrorRevision = 0xFFFFU;

    memset(mtjPhaseFirstLine, 0, sizeof(mtjPhaseFirstLine));
    memset(mtjPhaseLastLine, 0, sizeof(mtjPhaseLastLine));
    mtjGeneratedPhase = MTJ_EXEC_PHASE_NONE;
    mtjSavedPhase = MTJ_EXEC_PHASE_NONE;
    mtjPhaseRangesReady = false;

    mtjSettings = settings;
    if(!mtjValidateSettings(true))
        return false;

    mtjJobModeEngrave = (settings->engraveMode != 0U);
    mtjPrepareGrid();
    if(mtjCellW <= (2.0f * MTJ_CELL_MARGIN_MM + 0.8f)
       || mtjCellH <= (2.0f * MTJ_CELL_MARGIN_MM + 0.8f))
    {
        mtjSetStatus("W/H TOO SMALL");
        return false;
    }
    mtjTextActive = false;
    mtjLabelIndex = 0U;
    mtjCellRow = 0U;
    mtjCellCol = 0U;
    mtjCellStage = 0U;
    mtjCellPrepared = false;
    mtjOuterStage = 0U;
    mtjPhase = MTJ_GEN_INIT_M5;
    mtjRequestPending = false;
    mtjRequestId = 0U;
    mtjGcodeLineNumber = 0U;
    mtjGcodeTotalLines = 0U;
    mtjCommandBuilt = false;
    mtjCurrentCleanupStep = 0U;
    mtjPaused = false;
    mtjKind = mtjJobModeEngrave ? MTJ_KIND_ENGRAVE : MTJ_KIND_CUT;
    if(mtjGcodeFileOpen)
        mtjGcodeSaveClose("PREVIOUS JOB CLOSED");
    mtjGcodeSaveFailed = false;
    mtjGcodePath[0] = '\0';
    /* $30/$32 are acquired once by ControllerMonitor at boot and retained
     * for the complete TFT power session. Never query them per job. */
    {
        bool laserMode = false;
        if(!parseAckGetLaserMaxPower(&mtjLaserMaxS))
        {
            mtjSetStatus("GRBL $30 NOT READY");
            return false;
        }
        if(!parseAckGetLaserMode(&laserMode))
        {
            mtjSetStatus("GRBL $32 NOT READY");
            return false;
        }
        if(!laserMode)
        {
            mtjSetStatus("LASER MODE OFF ($32=1)");
            return false;
        }
    }
    mtjTextActive = false;
    mtjLocalX = 0.0f;
    mtjLocalY = 0.0f;
    mtjPrepareGrid();
    mtjPhase = MTJ_GEN_INIT_M5;
    memset(mtjPhaseFirstLine, 0, sizeof(mtjPhaseFirstLine));
    memset(mtjPhaseLastLine, 0, sizeof(mtjPhaseLastLine));
    mtjGeneratedPhase = MTJ_EXEC_PHASE_NONE;
    mtjSavedPhase = MTJ_EXEC_PHASE_NONE;
    mtjPhaseRangesReady = false;
    mtjEstimateReset();
    mtjState = MTJ_PREPARE_GCODE;
    (void)serialJobLogStart(mtjKind == MTJ_KIND_ENGRAVE ? "ENGRAVE" : "CUT");
    serialLogRecord("JOB", "START JOB - INITIAL SETTINGS", 28U);
    mtjGcodeSaveStart(mtjKind, false);
    if(infoSettings.sdTestMatJobEnabled
       && (mtjGcodeSaveFailed || !mtjGcodeFileOpen))
    {
        mtjFail("SD PRE-SAVE FAILED");
        return true;
    }
    mtjSetStatus("PREPARING MATERIAL TEST");
    return true;
}

bool MaterialTestJob_IsAwaitingConfirmation(void)
{
    return (mtjState == MTJ_READY_CONFIRM);
}

uint32_t MaterialTestJob_TotalGcodeLines(void)
{
    return mtjGcodeTotalLines;
}

bool MaterialTestJob_GetPhaseRange(MTJ_EXEC_PHASE phase,
                                   uint32_t *firstLine, uint32_t *lastLine)
{
    uint8_t index = (uint8_t)phase;

    if(!mtjPhaseRangesReady || firstLine == NULL || lastLine == NULL
       || phase < MTJ_EXEC_PHASE_TEXT_SCALE
       || phase > MTJ_EXEC_PHASE_PANEL_PERIMETER
       || mtjPhaseFirstLine[index] == 0U
       || mtjPhaseLastLine[index] < mtjPhaseFirstLine[index])
        return false;

    *firstLine = mtjPhaseFirstLine[index];
    *lastLine = mtjPhaseLastLine[index];
    return true;
}

MTJ_EXEC_PHASE MaterialTestJob_GetPhaseForLine(uint32_t lineNumber)
{
    uint8_t phase;

    if(!mtjPhaseRangesReady || lineNumber == 0U)
        return MTJ_EXEC_PHASE_NONE;

    for(phase = (uint8_t)MTJ_EXEC_PHASE_TEXT_SCALE;
        phase <= (uint8_t)MTJ_EXEC_PHASE_PANEL_PERIMETER; phase++)
    {
        if(mtjPhaseFirstLine[phase] != 0U
           && lineNumber >= mtjPhaseFirstLine[phase]
           && lineNumber <= mtjPhaseLastLine[phase])
            return (MTJ_EXEC_PHASE)phase;
    }

    return MTJ_EXEC_PHASE_NONE;
}

uint32_t MaterialTestJob_EstimatedSeconds(void)
{
    /* The nominal G0/G1 path-time estimate excludes acceleration, planner
     * settling and command/ACK overhead.  The 25/11/2026 hardware run took
     * about 4:02 against a nominal 3:02; apply the measured 1.33 correction
     * to avoid systematically underestimating this workload. */
    float correctedSeconds = mtjEstimatedSeconds * 1.33f;
    if(correctedSeconds >= 4294967295.0f)
        return 0xFFFFFFFFUL;
    return (uint32_t)(correctedSeconds + 0.5f);
}

bool MaterialTestJob_ConfirmStart(void)
{
    if(mtjState != MTJ_READY_CONFIRM)
        return false;

    /* Rewind the generator to reproduce the exact stream measured above. */
    mtjTextActive = false;
    memset(&mtjText, 0, sizeof(mtjText));
    mtjLocalX = 0.0f;
    mtjLocalY = 0.0f;
    mtjLabelIndex = 0U;
    mtjCellRow = 0U;
    mtjCellCol = 0U;
    mtjCellStage = 0U;
    mtjCellPrepared = false;
    mtjOuterStage = 0U;
    mtjScanY = 0.0f;
    mtjScanReverse = false;
    mtjPhase = MTJ_GEN_INIT_M5;
    mtjGeneratedPhase = MTJ_EXEC_PHASE_NONE;
    /* The live mirror is a separate file; the phase header comments must be
     * re-emitted at the start of each phase for this execution. */
    mtjSavedPhase = MTJ_EXEC_PHASE_NONE;

    /* Open a separate live mirror; exported CUT.nc / ENGRAVE.nc stays immutable. */
    mtjGcodeSaveStart(mtjKind, true);
    if(infoSettings.sdTestMatJobEnabled
       && (mtjGcodeSaveFailed || !mtjGcodeFileOpen))
    {
        mtjFail("SD EXECUTE LOG OPEN ERROR");
        return false;
    }
    mtjStartGateReleased = false;
    mtjPaused = false;
    mtjState = MTJ_RUNNING;
    mtjSetRunningStatus();
    serialLogRecord("JOB", "GCODE CONFIRMED - EXECUTION START", 34U);
    return true;
}

void MaterialTestJob_ReleaseStartGate(void)
{
    /* Called only after the JOB STARTED overlay has been removed and the
     * underlying JOB IN PROGRESS screen has been restored. */
    if(mtjState == MTJ_RUNNING)
        mtjStartGateReleased = true;
}

bool MaterialTestJob_Pause(void)
{
    if(mtjState != MTJ_RUNNING || mtjKind == MTJ_KIND_FRAME
       || !mtjStartGateReleased || mtjPaused)
        return false;

    if(!GrblComm_SendRealtime((uint8_t)'!'))
        return false;

    mtjPaused = true;
    mtjSetStatus("FEED HOLD");
    serialLogRecord("JOB", "FEED HOLD", 9U);
    return true;
}

bool MaterialTestJob_Resume(void)
{
    if(mtjState != MTJ_RUNNING || mtjKind == MTJ_KIND_FRAME || !mtjPaused)
        return false;

    if(!GrblComm_SendRealtime((uint8_t)'~'))
        return false;

    mtjPaused = false;
    mtjSetRunningStatus();
    serialLogRecord("JOB", "JOB RESUMED", 11U);
    return true;
}

void MaterialTestJob_Cancel(void)
{
    mtjPaused = false;

    if(mtjState == MTJ_READY_CONFIRM)
    {
        mtjGcodeSaveClose("JOB CANCELLED BEFORE EXECUTION");
        serialJobLogStop("CANCELLED BEFORE EXECUTION");
        mtjState = MTJ_CANCELLED;
        mtjSetStatus("JOB CANCELLED");
        return;
    }

    if(mtjState == MTJ_RUNNING
       || mtjState == MTJ_PREPARE_GCODE
       || mtjState == MTJ_CLEANUP_M5
       || mtjState == MTJ_CLEANUP_G90
       || mtjState == MTJ_ABORT)
    {
        /* Start the abort sequence. The first M5 is sent while the controller
         * is still responsive, then a soft reset stops motion immediately.
         * $X is sent only after the controller has answered a fresh status
         * following the reset, and a final M5 guarantees a deterministic
         * laser-off state after the reset cleared all modal state
         * (G91/M3/M4/feed). */
        mtjGcodeSaveClose("JOB CANCELLED - SOFT RESET");
        serialJobLogStop("CANCELLED");
        mtjRequestPending = false;
        mtjRequestId = 0U;
        mtjAbortRequestPending = false;
        mtjAbortRequestId = 0U;
        mtjAbortUnlockRetries = 0U;
        mtjAbortStep = 0U;          /* 0 = send M5 */
        mtjAbortStamp = OS_GetTime();
        mtjState = MTJ_ABORT;
    }
}   

/* Abort sequence state machine:
 *   step 0: send M5 (best effort)
 *   step 1: wait M5 ack (short timeout)
 *   step 2: soft reset
 *   step 3: wait for fresh status after reset (reconnect)
 *   step 4: dispatch: Idle -> step 6; Alarm -> step 5; other -> wait
 *   step 5: send $X with retries
 *   step 6: send final M5
 *   step 7: transition to MTJ_CANCELLED
 */
static void mtjAbortTask(void)
{
    const uint32_t now = OS_GetTime();

    switch(mtjAbortStep)
    {
        case 0:
        {
            GCM_REQUEST_ID id;
            if(GrblComm_SubmitLine("M5", &id))
            {
                mtjAbortRequestId = id;
                mtjAbortRequestPending = true;
                mtjAbortStamp = now;
                mtjAbortStep = 1;
            }
            else
            {
                /* Could not even queue M5; proceed to reset anyway (the
                 * reset itself turns the laser off). */
                mtjAbortStep = 2;
            }
            break;
        }

        case 1:
            if(mtjAbortRequestPending)
            {
                GCM_RESULT result;
                if(GrblComm_GetRequestResult(mtjAbortRequestId, &result))
                {
                    if(result == GCM_RESULT_PENDING)
                    {
                        if((uint32_t)(now - mtjAbortStamp)
                           < MTJ_ABORT_UNLOCK_TIMEOUT_TICKS)
                            break;
                        /* timeout: fall through to reset */
                    }
                }
                mtjAbortRequestPending = false;
            }
            mtjAbortStep = 2;
            /* fall through */

        case 2:
            GrblComm_SoftReset();
            mtjAbortStamp = now;
            mtjAbortStep = 3;
            break;

        case 3:
            if(parseAckConnectionFresh(MTJ_STATUS_MAX_AGE)
               && parseAckStatusFresh(MTJ_STATUS_MAX_AGE))
            {
                mtjAbortStamp = now;
                mtjAbortStep = 4;
            }
            else if((uint32_t)(now - mtjAbortStamp)
                    >= MTJ_ABORT_RESET_TIMEOUT_TICKS)
            {
                mtjAbortStep = 7;
            }
            break;

        case 4:
            if(parseAckMachineIdle(MTJ_STATUS_MAX_AGE))
            {
                mtjAbortStep = 6;
                break;
            }
            if(strcmp(parseAckMachineState(), "Alarm") == 0)
            {
                mtjAbortStep = 5;
                mtjAbortUnlockRetries = 0U;
                mtjAbortRequestPending = false;
            }
            else if((uint32_t)(now - mtjAbortStamp)
                    >= MTJ_ABORT_RESET_TIMEOUT_TICKS)
            {
                mtjAbortStep = 7;
            }
            break;

        case 5:
            if(!mtjAbortRequestPending)
            {
                if(mtjAbortUnlockRetries >= MTJ_ABORT_UNLOCK_RETRIES)
                {
                    mtjAbortStep = 7;
                    break;
                }
                {
                    GCM_REQUEST_ID id;
                    if(GrblComm_SubmitLine("$X", &id))
                    {
                        mtjAbortRequestId = id;
                        mtjAbortRequestPending = true;
                        mtjAbortUnlockRetries++;
                        mtjAbortStamp = now;
                    }
                    else
                    {
                        mtjAbortStep = 7;
                    }
                }
                break;
            }
            {
                GCM_RESULT result;
                if(GrblComm_GetRequestResult(mtjAbortRequestId, &result))
                {
                    if(result == GCM_RESULT_PENDING)
                    {
                        if((uint32_t)(now - mtjAbortStamp)
                           < MTJ_ABORT_UNLOCK_TIMEOUT_TICKS)
                            break;
                        /* timeout: retry */
                        mtjAbortRequestPending = false;
                        break;
                    }
                    mtjAbortRequestPending = false;
                    if(result == GCM_RESULT_OK
                       || result == GCM_RESULT_LATE_RESPONSE)
                    {
                        mtjAbortStep = 6;
                    }
                    /* else: retry */
                }
            }
            break;

        case 6:
            if(!mtjAbortRequestPending)
            {
                GCM_REQUEST_ID id;
                if(GrblComm_SubmitLine("M5", &id))
                {
                    mtjAbortRequestId = id;
                    mtjAbortRequestPending = true;
                    mtjAbortStamp = now;
                }
                else
                {
                    mtjAbortStep = 7;
                }
                break;  
            }
            {
                GCM_RESULT result;
                if(GrblComm_GetRequestResult(mtjAbortRequestId, &result))
                {
                    if(result == GCM_RESULT_PENDING)
                    {
                        if((uint32_t)(now - mtjAbortStamp)
                           < MTJ_ABORT_FINAL_M5_TIMEOUT_TICKS)
                            break;
                    }
                    mtjAbortRequestPending = false;
                }
                mtjAbortStep = 7;
            }
            break;

        case 7:
            if(mtjAbortRequestPending)
                break;
            mtjPaused = false;
            mtjState = MTJ_CANCELLED;
            if(mtjAbortUnlockRetries >= MTJ_ABORT_UNLOCK_RETRIES
               && parseAckConnectionFresh(MTJ_STATUS_MAX_AGE)
               && parseAckStatusFresh(MTJ_STATUS_MAX_AGE)
               && !parseAckMachineIdle(MTJ_STATUS_MAX_AGE)
               && strcmp(parseAckMachineState(), "Alarm") == 0)
            {
                mtjSetStatus("JOB CANCELLED / UNLOCK FAILED");
            }
            else
            {
                mtjSetStatus(mtjGcodeSaveFailed
                             ? "JOB CANCELLED / SD SAVE ERROR"
                             : "JOB CANCELLED");
            }
            break;

        default:
            mtjPaused = false;
            mtjState = MTJ_CANCELLED;
            mtjSetStatus("JOB CANCELLED");
            break;
    }
}

void MaterialTestJob_Task(void)
{
    GRBL_COMM_DIAGNOSTICS diagnostics;

    /* A failed START can leave CONTROLLER NOT IDLE visible after the user
     * unlocks GRBL elsewhere. Retire that stale warning only after a fresh,
     * connected Idle report is received; never clear a real Alarm. */
    if((mtjState == MTJ_CANCELLED || mtjState == MTJ_FAILED)
       && strcmp(mtjStatus, "CONTROLLER NOT IDLE") == 0
       && parseAckConnectionFresh(MTJ_STATUS_MAX_AGE)
       && parseAckStatusFresh(MTJ_STATUS_MAX_AGE)
       && parseAckMachineIdle(MTJ_STATUS_MAX_AGE))
    {
        mtjSetStatus("READY");
    }

    /* Abort sequence runs independently from the execution gate. */
    if(mtjState == MTJ_ABORT)
    {
        mtjAbortTask();
        return;
    }

    /* Hard safety gate: no generator advancement or G-code submission before
     * the UI explicitly releases execution after closing JOB STARTED. */
    if(mtjState == MTJ_RUNNING && !mtjStartGateReleased)
        return;

    mtjHandleRequestResult();
    if(mtjState == MTJ_FAILED || mtjState == MTJ_COMPLETE
       || mtjState == MTJ_CANCELLED || mtjState == MTJ_IDLE)
        return;

    if(mtjState == MTJ_CLEANUP_M5)
    {
        if(mtjRequestPending)
            return;
        if(mtjSubmitAndSave("M5"))
            mtjState = MTJ_CLEANUP_G90;
        return;
    }

    if(mtjState == MTJ_CLEANUP_G90)
    {
        if(mtjRequestPending)
            return;
        GrblComm_GetDiagnostics(&diagnostics);
        if(diagnostics.controller_alarm)
        {
            mtjGcodeSaveClose("JOB FAILED - CONTROLLER ALARM");
            serialLogRecord("JOB", "CONTROLLER ALARM DURING CLEANUP", 31U);
            serialJobLogStop("FAILED - CONTROLLER ALARM");
            mtjState = MTJ_FAILED;
            return;
        }
        if(mtjCurrentCleanupStep == 0U)
        {
            if(mtjSubmitAndSave("G90"))
                mtjCurrentCleanupStep = 1U;
            return;
        }
        mtjGcodeSaveClose("JOB FAILED");
        serialJobLogStop("FAILED");
        mtjState = MTJ_FAILED;
        return;
    }

    if(mtjRequestPending)
        return;

    if(mtjState == MTJ_PREPARE_GCODE)
    {
        bool haveCommand = mtjNextJobCommand(mtjCommandBuffer, sizeof(mtjCommandBuffer));

        if(mtjState != MTJ_PREPARE_GCODE)
            return;

        if(haveCommand)
        {
            /* Phase header comments: emit exactly once per phase transition
             * to the SD mirror only (not to GRBL). The header is written
             * before the numbered command of the new phase, so the file is
             * self-documenting. */
            if(mtjGeneratedPhase >= MTJ_EXEC_PHASE_TEXT_SCALE
               && mtjGeneratedPhase <= MTJ_EXEC_PHASE_PANEL_PERIMETER
               && mtjGeneratedPhase != mtjSavedPhase)
            {
                const char *phaseComment = NULL;
                switch(mtjGeneratedPhase)
                {
                    case MTJ_EXEC_PHASE_TEXT_SCALE:
                        phaseComment = "PHASE 1/3 TEXT/SCALE";
                        break;
                    case MTJ_EXEC_PHASE_TEST_MATRIX:
                        phaseComment = "PHASE 2/3 TEST MATRIX";
                        break;
                    case MTJ_EXEC_PHASE_PANEL_PERIMETER:
                        phaseComment = "PHASE 3/3 PANEL CUT";
                        break;
                    default:
                        break;
                }
                if(phaseComment != NULL)
                {
                    char phaseHeader[64];
                    (void)snprintf(phaseHeader, sizeof(phaseHeader),
                                   "===== %s =====", phaseComment);
                    mtjGcodeSaveComment(phaseHeader);
                }
                mtjSavedPhase = mtjGeneratedPhase;
            }

            if(mtjPhase == MTJ_GEN_CELLS && mtjCellStage == 1U
               && strncmp(mtjCommandBuffer, "M3 ", 3U) == 0)
            {
                char comment[96];
                (void)snprintf(comment, sizeof(comment),
                               "%s S%u P%u ROW %u COL %u",
                               mtjJobModeEngrave ? "ENGRAVE" : "CUT",
                               (unsigned)mtjCurrentSpeed,
                               (unsigned)mtjCurrentPower,
                               (unsigned)(mtjCellRow + 1U),
                               (unsigned)(mtjCellCol + 1U));
                mtjGcodeSaveComment(comment);
            }
            else if(mtjPhase == MTJ_GEN_CELLS && mtjCellStage == 1U
                    && strncmp(mtjCommandBuffer, "M4 ", 3U) == 0)
            {
                char comment[96];
                (void)snprintf(comment, sizeof(comment),
                               "%s S%u P%u ROW %u COL %u",
                               mtjJobModeEngrave ? "ENGRAVE" : "CUT",
                               (unsigned)mtjCurrentSpeed,
                               (unsigned)mtjCurrentPower,
                               (unsigned)(mtjCellRow + 1U),
                               (unsigned)(mtjCellCol + 1U));
                mtjGcodeSaveComment(comment);
            }
            else if(mtjPhase == MTJ_GEN_OUTER_BORDER && mtjOuterStage == 1U
                    && strncmp(mtjCommandBuffer, "M3 ", 3U) == 0)
            {
                char comment[96];
                uint16_t borderPower = mtjSettings->perimeterPower;
                uint16_t borderSpeed = mtjSettings->perimeterSpeed;
                (void)snprintf(comment, sizeof(comment),
                               "OUTER BORDER %s SPEED=%u POWER=%u",
                               mtjJobModeEngrave ? "ENGRAVE" : "CUT",
                               (unsigned)borderSpeed, (unsigned)borderPower);
                mtjGcodeSaveComment(comment);
            }

            {
                char numbered[GRBL_COMM_COMMAND_MAX];
                int n = snprintf(numbered, sizeof(numbered), "N%lu %s",
                                 (unsigned long)(mtjGcodeTotalLines + 1U), mtjCommandBuffer);
                if(n < 0 || (size_t)n >= sizeof(numbered) || mtjGcodeTotalLines >= 999998U)
                { mtjFail("GCODE LINE COUNT ERROR"); return; }
                mtjGcodeTotalLines++;
                if(mtjGeneratedPhase >= MTJ_EXEC_PHASE_TEXT_SCALE
                   && mtjGeneratedPhase <= MTJ_EXEC_PHASE_PANEL_PERIMETER)
                {
                    uint8_t phaseIndex = (uint8_t)mtjGeneratedPhase;
                    if(mtjPhaseFirstLine[phaseIndex] == 0U)
                        mtjPhaseFirstLine[phaseIndex] = mtjGcodeTotalLines;
                    mtjPhaseLastLine[phaseIndex] = mtjGcodeTotalLines;
                }
                mtjGcodeSaveCommand(numbered);
            }
            mtjEstimateCommand(mtjCommandBuffer);
            if(infoSettings.sdTestMatJobEnabled
               && (mtjGcodeSaveFailed || !mtjGcodeFileOpen))
            {
                mtjFail("SD PRE-SAVE WRITE ERROR");
                return;
            }
            return;
        }

        mtjGcodeSaveClose("PRE-SAVE COMPLETE");
        if(infoSettings.sdTestMatJobEnabled && mtjGcodeSaveFailed)
        {
            mtjFail("SD PRE-SAVE VERIFY ERROR");
            return;
        }

        /* The phase table is now complete and matches the numbered stream
         * that will be reproduced for GRBL after user confirmation. */
        mtjPhaseRangesReady =
            (mtjPhaseFirstLine[MTJ_EXEC_PHASE_TEXT_SCALE] != 0U
             && mtjPhaseFirstLine[MTJ_EXEC_PHASE_TEST_MATRIX] != 0U
             && mtjPhaseFirstLine[MTJ_EXEC_PHASE_PANEL_PERIMETER] != 0U);
        if(!mtjPhaseRangesReady)
        {
            mtjFail("GCODE PHASE MAP ERROR");
            return;
        }

        /* Rewind the generator to reproduce the exact same stream for GRBL. */
        mtjTextActive = false;
        memset(&mtjText, 0, sizeof(mtjText));
        mtjLocalX = 0.0f;
        mtjLocalY = 0.0f;
        mtjLabelIndex = 0U;
        mtjCellRow = 0U;
        mtjCellCol = 0U;
        mtjCellStage = 0U;
        mtjCellPrepared = false;
        mtjOuterStage = 0U;
        mtjScanY = 0.0f;
        mtjScanReverse = false;
        mtjPhase = MTJ_GEN_INIT_M5;
        mtjGeneratedPhase = MTJ_EXEC_PHASE_NONE;
        /* The preflight SD file is closed; the live mirror opened by
         * MaterialTestJob_ConfirmStart() must re-emit the phase headers. */
        mtjSavedPhase = MTJ_EXEC_PHASE_NONE;
        mtjGcodeLineNumber = 0U;

        /* Wait for explicit user confirmation before opening the live mirror
         * or transmitting any motion command to GRBL. */
        mtjState = MTJ_READY_CONFIRM;
        mtjSetStatus("GCODE READY");
        serialLogRecord("JOB", "GCODE PRE-SAVED - WAITING CONFIRMATION", 39U);
        return;
    }

    if(mtjState == MTJ_RUNNING)
    {
        bool haveCommand;

        if(mtjPaused)
            return;

        if(!mtjCommandBuilt)
        {
            if(mtjKind == MTJ_KIND_FRAME)
                haveCommand = mtjNextFrameGcode(mtjCommandBuffer, sizeof(mtjCommandBuffer));
            else
                haveCommand = mtjNextJobCommand(mtjCommandBuffer, sizeof(mtjCommandBuffer));

            if(mtjState != MTJ_RUNNING)
                return;
            if(haveCommand)
            {
                /* Live-mirror phase headers: emit once per phase transition
                 * during execution as well, so EXECUTE_*.GCO is self-documenting. */
                if(mtjKind != MTJ_KIND_FRAME
                   && mtjGeneratedPhase >= MTJ_EXEC_PHASE_TEXT_SCALE
                   && mtjGeneratedPhase <= MTJ_EXEC_PHASE_PANEL_PERIMETER
                   && mtjGeneratedPhase != mtjSavedPhase)
                {
                    const char *phaseComment = NULL;
                    switch(mtjGeneratedPhase)
                    {
                        case MTJ_EXEC_PHASE_TEXT_SCALE:
                            phaseComment = "PHASE 1/3 TEXT/SCALE";
                            break;
                        case MTJ_EXEC_PHASE_TEST_MATRIX:
                            phaseComment = "PHASE 2/3 TEST MATRIX";
                            break;
                        case MTJ_EXEC_PHASE_PANEL_PERIMETER:
                            phaseComment = "PHASE 3/3 PANEL CUT";
                            break;
                        default:
                            break;
                    }
                    if(phaseComment != NULL)
                    {
                        char phaseHeader[64];
                        (void)snprintf(phaseHeader, sizeof(phaseHeader),
                                       "===== %s =====", phaseComment);
                        mtjGcodeSaveComment(phaseHeader);
                    }
                    mtjSavedPhase = mtjGeneratedPhase;
                }
                mtjCommandBuilt = true;
            }
            else
            {
                mtjGcodeSaveClose("JOB COMPLETE");
                serialJobLogStop("COMPLETED");
                mtjPaused = false;
                mtjState = MTJ_COMPLETE;
                if(mtjGcodeSaveFailed)
                    mtjSetStatus(mtjKind == MTJ_KIND_FRAME
                                 ? "FRAME COMPLETE / SD SAVE ERROR"
                                 : "JOB COMPLETE / SD SAVE ERROR");
                else if(mtjGcodePath[0] != '\0')
                    mtjSetStatus(mtjKind == MTJ_KIND_FRAME
                                 ? "FRAME COMPLETE / GCODE SAVED"
                                 : "JOB COMPLETE / GCODE SAVED");
                else
                    mtjSetStatus(mtjKind == MTJ_KIND_FRAME
                                 ? "FRAME COMPLETE" : "JOB COMPLETE");
                return;
            }
        }

        if(mtjCommandBuilt && mtjSubmitAndSave(mtjCommandBuffer))
            mtjCommandBuilt = false;

        mtjSetRunningStatus();
    }
}

bool MaterialTestJob_IsRunning(void)
{
    return (mtjState == MTJ_RUNNING
         || mtjState == MTJ_CLEANUP_M5
         || mtjState == MTJ_CLEANUP_G90);
}

bool MaterialTestJob_IsPaused(void)
{
    return (mtjState == MTJ_RUNNING) && mtjPaused;
}

bool MaterialTestJob_IsActive(void)
{
    return (mtjState == MTJ_PREPARE_GCODE
         || mtjState == MTJ_READY_CONFIRM
         || mtjState == MTJ_RUNNING
         || mtjState == MTJ_CLEANUP_M5
         || mtjState == MTJ_CLEANUP_G90
         || mtjState == MTJ_ABORT);
}

bool MaterialTestJob_IsFrame(void)
{
    return (mtjKind == MTJ_KIND_FRAME);
}

bool MaterialTestJob_IsComplete(void)
{
    return (mtjState == MTJ_COMPLETE);
}

bool MaterialTestJob_HasError(void)
{
    return (mtjState == MTJ_FAILED);
}

bool MaterialTestJob_IsCancelled(void)
{
    return (mtjState == MTJ_CANCELLED);
}

const char *MaterialTestJob_StatusText(void)
{
    return mtjStatus;
}

MTJ_STATUS_SEVERITY MaterialTestJob_StatusSeverity(void)
{
    if(mtjState == MTJ_FAILED)
        return MTJ_STATUS_ERROR;
    return mtjStatusSeverity;
}

uint16_t MaterialTestJob_StatusRevision(void)
{
    return mtjStatusRevision;
}

void MaterialTestJob_DismissWarning(void)
{
    /* Only a warning status can be dismissed. Successive informational
     * status revisions must not overwrite a stored warning revision. */
    if(mtjStatusSeverity == MTJ_STATUS_WARNING)
        mtjDismissedWarningRevision = mtjStatusRevision;
}

void MaterialTestJob_DismissWarningRevision(uint16_t revision)
{
    /* Dismiss the exact warning revision shown when the popup was opened.
     * MaterialTestJob_Task() may publish a newer status while the modal is
     * visible; that must not change which warning the user's OK acknowledges. */
    mtjDismissedWarningRevision = revision;
}

bool MaterialTestJob_IsWarningDismissed(void)
{
    return (mtjStatusSeverity == MTJ_STATUS_WARNING)
        && (mtjStatusRevision == mtjDismissedWarningRevision);
}
void MaterialTestJob_DismissErrorRevision(uint16_t revision)
{
    /* Acknowledge only the error revision actually shown by the popup. */
    mtjDismissedErrorRevision = revision;
}

bool MaterialTestJob_IsErrorDismissed(void)
{
    return (MaterialTestJob_StatusSeverity() == MTJ_STATUS_ERROR)
        && (mtjStatusRevision == mtjDismissedErrorRevision);
}