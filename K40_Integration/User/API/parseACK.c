
#include "includes.h"
#include "parseACK.h"
#include "usart_mks_f4.h"
#include "GrblComm.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

/* ============================================================
 * RX BUFFER
 * ============================================================ */

char ack_rev_buf[ACK_MAX_SIZE];


/* Reassemble complete controller lines across byte-interrupt RX reads. */
static char pendingRxLine[ACK_MAX_SIZE];
static size_t pendingRxLength = 0U;
static bool discardingRxLine = false;
static uint32_t rxLineOverflowCount = 0U;

/* ============================================================
 * MPOS DATA
 * ============================================================ */

static u32 mposUpdateTime = 0;
static bool mposValid = false;
static bool mposEverValid = false;

static float reportedMPos[3] = {0.0f, 0.0f, 0.0f};
static float reportedWPos[3] = {0.0f, 0.0f, 0.0f};
static float reportedWCO[3] = {0.0f, 0.0f, 0.0f};
static u32 wposUpdateTime = 0;
static bool wcoValid = false;
static bool wposValid = false;

/* ============================================================
 * MACHINE STATUS
 * ============================================================ */

static u32 machineStatusUpdateTime = 0;
static bool machineStatusValid = false;
static bool machineStatusEverSeen = false;
static bool machineIdle = false;
static u32 machineStatusGeneration = 0U;
static bool lineNumberValid = false;
static uint32_t reportedLineNumber = 0U;
static bool bufferStatusValid = false;
static uint16_t reportedPlannerBuffer = 0U;
static uint16_t reportedRxBuffer = 0U;
static bool feedSpindleValid = false;
static uint16_t reportedFeedRate = 0U;
static uint16_t reportedSpindle = 0U;

/* Coolant modal state from the controller $G report. */
static bool coolantStateValid = false;
static bool coolantAirAssistOn = false;
static bool coolantExhaustOn = false;
static u32 coolantStateGeneration = 0;

static char machineState[16] = "---";

static char controllerName[12] = "Controller";
static bool controllerKnown = false;

/* ============================================================
 * AXIS TRAVEL SETTINGS
 * ============================================================ */

static float axisMaxTravel[3] = {0.0f, 0.0f, 0.0f};
static float axisMaxFeedRate[3] = {0.0f, 0.0f, 0.0f};

#define AXIS_TRAVEL_X_VALID   0x01U
#define AXIS_TRAVEL_Y_VALID   0x02U
#define AXIS_TRAVEL_Z_VALID   0x04U
#define AXIS_TRAVEL_ALL_VALID 0x07U

static u8 axisTravelValidMask = 0;
static u8 axisFeedRateValidMask = 0;

/* Laser controller settings read on demand before a material-test job. */
static float laserMaxPower = 0.0f;
static bool laserMaxPowerValid = false;
static bool laserModeEnabled = false;
static bool laserModeValid = false;
static char controllerFirmwareVersion[40];
static bool controllerFirmwareVersionValid = false;

/* grblHAL homing configuration cached for this TFT power session. */
static int grblHalHomingSettings[4] = {0, 0, 0, 0};
static u8 grblHalHomingSettingsValidMask = 0U;

/* ============================================================
 * INDIVIDUAL AXIS HOMING
 * ============================================================ */

#define HOMED_AXIS_X  0x01U
#define HOMED_AXIS_Y  0x02U
#define HOMED_AXIS_Z  0x04U

static u8 homedAxisMask = 0;

static u8 homingAxisMaskInProgress = 0U;

static bool homingSawHomeState = false;
static bool homingSawIdleAfterHome = false;
static bool homingReceivedOk = false;

/* ============================================================
 * DIAGNOSTICS
 * ============================================================ */

static PARSEACK_DIAGNOSTICS parseAckDiagnostics;

/* ============================================================
 * AXIS HELPERS
 * ============================================================ */

static int ackAxisIndex(char axis)
{
    switch(axis)
    {
        case 'X':
        case 'x':
            return 0;

        case 'Y':
        case 'y':
            return 1;

        case 'Z':
        case 'z':
            return 2;

        default:
            return -1;
    }
}

static u8 ackAxisTravelBit(int index)
{
    switch(index)
    {
        case 0: return AXIS_TRAVEL_X_VALID;
        case 1: return AXIS_TRAVEL_Y_VALID;
        case 2: return AXIS_TRAVEL_Z_VALID;
        default: return 0;
    }
}

static u8 ackAxisHomedBit(int index)
{
    switch(index)
    {
        case 0: return HOMED_AXIS_X;
        case 1: return HOMED_AXIS_Y;
        case 2: return HOMED_AXIS_Z;
        default: return 0;
    }
}

/* ============================================================
 * AXIS TRAVEL PUBLIC API
 * ============================================================ */

bool parseAckGetAxisMaxTravel(char axis, float *travel)
{
    int index = ackAxisIndex(axis);

    if(index < 0 || travel == NULL)
        return false;

    if((axisTravelValidMask & ackAxisTravelBit(index)) == 0)
        return false;

    *travel = axisMaxTravel[index];

    return true;
}

bool parseAckAxisTravelValid(char axis)
{
    int index = ackAxisIndex(axis);

    if(index < 0)
        return false;

    return (axisTravelValidMask & ackAxisTravelBit(index)) != 0;
}

bool parseAckAllAxisTravelValid(void)
{
    return (axisTravelValidMask & AXIS_TRAVEL_ALL_VALID)
           == AXIS_TRAVEL_ALL_VALID;
}

void parseAckResetAxisTravel(void)
{
    axisMaxTravel[0] = 0.0f;
    axisMaxTravel[1] = 0.0f;
    axisMaxTravel[2] = 0.0f;

    axisTravelValidMask = 0;
}

bool parseAckGetAxisMaxFeedRate(char axis, float *feedRate)
{
    int index = ackAxisIndex(axis);

    if(index < 0 || feedRate == NULL)
        return false;
    if((axisFeedRateValidMask & ackAxisTravelBit(index)) == 0U)
        return false;

    *feedRate = axisMaxFeedRate[index];
    return true;
}

bool parseAckAxisFeedRateValid(char axis)
{
    int index = ackAxisIndex(axis);
    if(index < 0)
        return false;
    return (axisFeedRateValidMask & ackAxisTravelBit(index)) != 0U;
}

bool parseAckAllAxisFeedRatesValid(void)
{
    return (axisFeedRateValidMask & AXIS_TRAVEL_ALL_VALID)
           == AXIS_TRAVEL_ALL_VALID;
}

void parseAckResetAxisFeedRates(void)
{
    axisMaxFeedRate[0] = 0.0f;
    axisMaxFeedRate[1] = 0.0f;
    axisMaxFeedRate[2] = 0.0f;
    axisFeedRateValidMask = 0U;
}

/* ============================================================
 * INDIVIDUAL AXIS HOMING PUBLIC API
 *
 * IMPORTANT:
 * The caller must start homing only when the serial command
 * queue is empty and no other command is awaiting its reply.
 * ============================================================ */

void parseAckHomingBegin(char axis)
{
    int index = ackAxisIndex(axis);
    u8 bit;

    if(index < 0 || homingAxisMaskInProgress != 0U)
        return;

    bit = ackAxisHomedBit(index);
    homedAxisMask &= (u8)~bit;
    homingAxisMaskInProgress = bit;
    homingSawHomeState = false;
    homingSawIdleAfterHome = false;
    homingReceivedOk = false;
}

/* Track the controller's configured XY homing cycle as one operation. */
void parseAckHomingBeginXY(void)
{
    const u8 xyMask = (u8)(HOMED_AXIS_X | HOMED_AXIS_Y);

    if(homingAxisMaskInProgress != 0U)
        return;

    homedAxisMask &= (u8)~xyMask;
    homingAxisMaskInProgress = xyMask;
    homingSawHomeState = false;
    homingSawIdleAfterHome = false;
    homingReceivedOk = false;
}

bool parseAckAxisHomed(char axis)
{
    int index = ackAxisIndex(axis);

    if(index < 0)
        return false;

    return (homedAxisMask & ackAxisHomedBit(index)) != 0;
}

void parseAckInvalidateHoming(void)
{
    homedAxisMask = 0;

    homingAxisMaskInProgress = 0U;

    homingSawHomeState = false;
    homingSawIdleAfterHome = false;
    homingReceivedOk = false;
}

/* ============================================================
 * HOMING COMPLETION
 *
 * A successful result requires:
 * 1. TFT initiated the homing operation.
 * 2. Controller reported Home/Homing.
 * 3. Controller subsequently reported Idle.
 * 4. Controller returned the corresponding ok.
 *
 * The ok is accepted only after Home has been observed.
 * ============================================================ */

static void ackHomingTryComplete(void)
{
    if(homingAxisMaskInProgress == 0U)
        return;

    if(!homingSawHomeState
       || !homingSawIdleAfterHome
       || !homingReceivedOk)
        return;

    homedAxisMask |= homingAxisMaskInProgress;
    homingAxisMaskInProgress = 0U;
    homingSawHomeState = false;
    homingSawIdleAfterHome = false;
    homingReceivedOk = false;
}


/* ============================================================
 * EXACT OK RESPONSE
 * ============================================================ */

static bool ackIsOkLine(const char *buffer)
{
    size_t start = 0;
    size_t end = 0;

    if(buffer == NULL)
        return false;

    while(buffer[start] == ' '
          || buffer[start] == '\t'
          || buffer[start] == '\r'
          || buffer[start] == '\n')
    {
        start++;
    }

    end = start;

    while(buffer[end] != '\0')
        end++;

    while(end > start
          && (buffer[end - 1] == ' '
              || buffer[end - 1] == '\t'
              || buffer[end - 1] == '\r'
              || buffer[end - 1] == '\n'))
    {
        end--;
    }

    return (end - start == 2)
           && buffer[start] == 'o'
           && buffer[start + 1] == 'k';
}

/* ============================================================
 * MACHINE STATE RECOGNITION
 * ============================================================ */

static bool diagnosticStateRecognized(
    const char *state,
    size_t length)
{
    static const char *knownStates[] =
    {
        "Idle",
        "Run",
        "Hold",
        "Jog",
        "Alarm",
        "Door",
        "Check",
        "Home",
        "Homing",
        "Sleep",
        "Tool"
    };

    size_t i;

    if(state == NULL || length == 0)
        return false;

    for(i = 0;
        i < sizeof(knownStates) / sizeof(knownStates[0]);
        i++)
    {
        if(strlen(knownStates[i]) == length
           && strncmp(state, knownStates[i], length) == 0)
        {
            return true;
        }
    }

    return false;
}

/* ============================================================
 * AXIS TRAVEL SETTINGS PARSER
 *
 * Accepts:
 *   $130=300.000
 *   $131=200.000
 *   $132=150.000
 * ============================================================ */


static void ackProcessAxisTravelSetting(const char *line)
{
    char *endPtr;
    char *valuePtr;

    long setting;
    float value;

    int index;
    u8 validBit;

    if(line == NULL || line[0] != '$')
        return;

    setting = strtol(line + 1, &endPtr, 10);

    if(endPtr == line + 1 || *endPtr != '=')
        return;

    switch(setting)
    {
        case 130:
            index = 0;
            break;

        case 131:
            index = 1;
            break;

        case 132:
            index = 2;
            break;

        default:
            return;
    }

    valuePtr = endPtr + 1;

    value = strtof(valuePtr, &endPtr);

    if(endPtr == valuePtr)
        return;

    while(*endPtr == ' '
          || *endPtr == '\t'
          || *endPtr == '\r'
          || *endPtr == '\n')
    {
        endPtr++;
    }

    if(*endPtr != '\0')
        return;

    /* Zero is a validly READ setting, but it is not usable travel.
     * JOG callers already reject maxTravel <= 0, so keep the actual
     * controller value visible instead of confusing it with "not read". */
    if(value != value || value < 0.0f || value > 100000.0f)
        return;

    /* Do not overwrite a value already acquired at startup. */
    validBit = ackAxisTravelBit(index);

    if(axisTravelValidMask & validBit)
        return;

    axisMaxTravel[index] = value;
    axisTravelValidMask |= validBit;
}


/* ============================================================
 * AXIS MAX FEED RATE SETTINGS PARSER
 *
 * Accepts:
 *   $110=6000.000
 *   $111=6000.000
 *   $112=1200.000
 * Values are stored in mm/min, as reported by the controller.
 * ============================================================ */
static void ackProcessAxisFeedRateSetting(const char *line)
{
    char *endPtr;
    char *valuePtr;
    long setting;
    float value;
    int index;
    u8 validBit;

    if(line == NULL || line[0] != '$')
        return;

    setting = strtol(line + 1, &endPtr, 10);
    if(endPtr == line + 1 || *endPtr != '=')
        return;

    switch(setting)
    {
        case 110: index = 0; break;
        case 111: index = 1; break;
        case 112: index = 2; break;
        default: return;
    }

    valuePtr = endPtr + 1;
    value = strtof(valuePtr, &endPtr);
    if(endPtr == valuePtr)
        return;

    while(*endPtr == ' ' || *endPtr == '\t'
          || *endPtr == '\r' || *endPtr == '\n')
        endPtr++;

    if(*endPtr != '\0' || value != value
       || value < 0.0f || value > 1000000.0f)
        return;

    /* Keep the first valid boot-time value immutable for this TFT session. */
    validBit = ackAxisTravelBit(index);
    if(axisFeedRateValidMask & validBit)
        return;

    axisMaxFeedRate[index] = value;
    axisFeedRateValidMask |= validBit;
}

/* ============================================================
 * GRBLHAL HOMING SETTINGS ($22 and $44-$46)
 * ============================================================ */
static void ackProcessHomingSetting(const char *line)
{
    char *endPtr;
    long setting;
    long value;
    int index;
    u8 bit;

    if(line == NULL || line[0] != '$') return;
    setting = strtol(line + 1, &endPtr, 10);
    if(endPtr == line + 1 || *endPtr != '=') return;
    switch(setting)
    {
        case 22: index = 0; break;
        case 44: index = 1; break;
        case 45: index = 2; break;
        case 46: index = 3; break;
        default: return;
    }
    {
        char *valuePtr = endPtr + 1;
        value = strtol(valuePtr, &endPtr, 10);
        if(endPtr == valuePtr || value < 0 || value > 65535L) return;
    }
    while(*endPtr == ' ' || *endPtr == '\t' || *endPtr == '\r' || *endPtr == '\n') endPtr++;
    if(*endPtr != '\0') return;
    bit = (u8)(1U << index);
    if(grblHalHomingSettingsValidMask & bit) return; /* session cache is immutable */
    grblHalHomingSettings[index] = (int)value;
    grblHalHomingSettingsValidMask |= bit;
}

bool parseAckGetGrblHalHomingSetting(unsigned setting, int *value)
{
    int index;
    if(value == NULL) return false;
    switch(setting)
    {
        case 22U: index = 0; break;
        case 44U: index = 1; break;
        case 45U: index = 2; break;
        case 46U: index = 3; break;
        default: return false;
    }
    if((grblHalHomingSettingsValidMask & (u8)(1U << index)) == 0U) return false;
    *value = grblHalHomingSettings[index];
    return true;
}

bool parseAckAllGrblHalHomingSettingsValid(void)
{
    /* This TFT target uses only the XYZ homing settings. $47 is deliberately
     * not part of the supported settings API and is never queried. */
    return (grblHalHomingSettingsValidMask & 0x0FU) == 0x0FU;
}

/* ============================================================
 * MPOS PARSING HELPERS
 * ============================================================ */

static const char *skipMPosSpaces(const char *ptr)
{
    while(ptr != NULL
          && (*ptr == ' '
              || *ptr == '\t'))
    {
        ptr++;
    }

    return ptr;
}

static bool parseMPosNumber(
    const char **ptr,
    float *value)
{
    char *endPtr;
    float parsed;

    if(ptr == NULL || *ptr == NULL || value == NULL)
        return false;

    *ptr = skipMPosSpaces(*ptr);

    parsed = strtof(*ptr, &endPtr);

    if(endPtr == *ptr)
        return false;

    *ptr = endPtr;
    *value = parsed;

    return true;
}

static bool parseMPosField(
    const char *start,
    const char *end,
    float values[3])
{
    const char *ptr;

    if(start == NULL || end == NULL || values == NULL)
        return false;

    if(end <= start)
        return false;

    ptr = start;

    if(!parseMPosNumber(&ptr, &values[0]))
        return false;

    ptr = skipMPosSpaces(ptr);

    if(ptr >= end || *ptr != ',')
        return false;

    ptr++;

    if(!parseMPosNumber(&ptr, &values[1]))
        return false;

    ptr = skipMPosSpaces(ptr);

    if(ptr >= end || *ptr != ',')
        return false;

    ptr++;

    if(!parseMPosNumber(&ptr, &values[2]))
        return false;

    ptr = skipMPosSpaces(ptr);

    if(ptr != end)
        return false;

    return true;
}

/* ============================================================
 * STATUS FRESHNESS
 * ============================================================ */

bool parseAckStatusFresh(u32 maxAgeTicks)
{
    if(!machineStatusValid)
        return false;

    return ((u32)(OS_GetTime() - machineStatusUpdateTime)
            <= maxAgeTicks);
}

u32 parseAckStatusGeneration(void)
{
    return machineStatusGeneration;
}

bool parseAckConnectionFresh(u32 maxAgeTicks)
{
    if(!parseAckStatusFresh(maxAgeTicks))
    {
        /*
         * A stale status report means that the controller
         * connection can no longer be trusted.
         */
        parseAckInvalidateHoming();

        return false;
    }

    return true;
}

/* ============================================================
 * CONTROLLER INFORMATION
 * ============================================================ */

bool parseAckGetFeedSpindle(u32 maxAgeTicks, uint16_t *feed, uint16_t *spindle)
{
    if(feed == NULL || spindle == NULL || !feedSpindleValid || !parseAckStatusFresh(maxAgeTicks))
        return false;
    *feed = reportedFeedRate;
    *spindle = reportedSpindle;
    return true;
}

const char *parseAckMachineState(void)
{
    return machineState;
}

const char *parseAckControllerName(void)
{
    return controllerName;
}

/* ============================================================
 * MPOS FRESHNESS
 * ============================================================ */

bool parseAckMPosFresh(u32 maxAgeTicks)
{
    if(!mposValid)
        return false;

    return ((u32)(OS_GetTime() - mposUpdateTime)
            <= maxAgeTicks);
}

bool parseAckGetFreshMPos(
    u32 maxAgeTicks,
    float *x,
    float *y,
    float *z)
{
    if(x == NULL || y == NULL || z == NULL)
        return false;

    if(!parseAckMPosFresh(maxAgeTicks))
        return false;

    *x = reportedMPos[0];
    *y = reportedMPos[1];
    *z = reportedMPos[2];

    return true;
}

bool parseAckGetFreshWPos(
    u32 maxAgeTicks,
    float *x,
    float *y,
    float *z)
{
    if(x == NULL || y == NULL || z == NULL || !wposValid)
        return false;

    if((u32)(OS_GetTime() - wposUpdateTime) > maxAgeTicks)
        return false;

    *x = reportedWPos[0];
    *y = reportedWPos[1];
    *z = reportedWPos[2];
    return true;
}

bool parseAckGetLineNumber(u32 maxAgeTicks, uint32_t *lineNumber)
{
    if(lineNumber == NULL || !lineNumberValid || !parseAckStatusFresh(maxAgeTicks)) return false;
    *lineNumber = reportedLineNumber;
    return true;
}

void parseAckInvalidateLineNumber(void)
{
    lineNumberValid = false;
    parseAckDiagnostics.lineNumberValid = false;
}

bool parseAckGetBufferStatus(u32 maxAgeTicks, uint16_t *planner, uint16_t *rx)
{
    if(planner == NULL || rx == NULL || !bufferStatusValid || !parseAckStatusFresh(maxAgeTicks)) return false;
    *planner = reportedPlannerBuffer; *rx = reportedRxBuffer;
    return true;
}

/* ============================================================
 * DIAGNOSTICS ACCESS
 * ============================================================ */

void parseAckGetDiagnostics(
    PARSEACK_DIAGNOSTICS *diagnostics,
    u32 maxAgeTicks)
{
    u32 ageTicks;

    if(diagnostics == NULL)
        return;

    memcpy(
        diagnostics,
        &parseAckDiagnostics,
        sizeof(PARSEACK_DIAGNOSTICS)
    );

    diagnostics->snapshotEverValid = mposEverValid;

    diagnostics->snapshotValid =
        parseAckMPosFresh(maxAgeTicks);

    diagnostics->snapshotFresh =
        diagnostics->snapshotValid;

    if(mposEverValid)
    {
        ageTicks = (u32)(OS_GetTime() - mposUpdateTime);

        /* OS timer tick is 10 ms. */
        diagnostics->snapshotAgeMs = (uint64_t)ageTicks * 10U;
    }
    else
    {
        diagnostics->snapshotAgeMs = 0;
    }

    if(mposEverValid)
    {
        diagnostics->mpos[0] = reportedMPos[0];
        diagnostics->mpos[1] = reportedMPos[1];
        diagnostics->mpos[2] = reportedMPos[2];
    }
}

/* ============================================================
 * MACHINE IDLE
 * ============================================================ */

bool parseAckMachineIdle(u32 maxAgeTicks)
{
    if(!parseAckStatusFresh(maxAgeTicks))
        return false;

    return machineIdle;
}

/* ============================================================
 * INVALIDATE MPOS
 * ============================================================ */

void parseAckInvalidateMPos(void)
{
    mposValid = false;
    wposValid = false;
    wcoValid = false;

    parseAckDiagnostics.mposValuesAvailable = false;
}

void parseAckResetSession(void)
{
    USART3_RxFlush();
    pendingRxLength = 0U;
    pendingRxLine[0] = '\0';
    discardingRxLine = false;
    machineStatusValid = false;
    lineNumberValid = false;
    bufferStatusValid = false;
    parseAckDiagnostics.lineNumberValid = false;
    parseAckDiagnostics.bufferStatusValid = false;
    machineIdle = false;
    machineState[0] = '\0';
    parseAckDiagnostics.statusReportValid = false;
    parseAckDiagnostics.serialReportComplete = false;
    parseAckDiagnostics.state[0] = '\0';
    parseAckDiagnostics.stateRecognized = false;
    parseAckDiagnostics.mposFieldFound = false;
    parseAckDiagnostics.numericParseOk = false;
    parseAckDiagnostics.mposValuesAvailable = false;
    infoHost.connected = false;
    parseAckInvalidateMPos();
    parseAckInvalidateHoming();
    /* Machine configuration caches ($110-$112, $130-$132, $30, $32 and $I)
     * are session-lifetime values. A serial reconnect must not erase them. */
}

/* ============================================================
 * PROCESS SINGLE MACHINE STATUS LINE
 * ============================================================ */

static void ackProcessStatusLine(const char *line)
{
    const char *statusEnd;
    const char *state;
    const char *stateEnd;
    const char *mpos;
    const char *wco;
    const char *fieldEnd;

    size_t stateLen;
    float values[3];

    if(line == NULL || line[0] != '<')
        return;

    /* Keep one complete, parsed status report in the job trace; do not copy
     * the byte-at-a-time RXRAW stream into the per-job file. */
    serialLogRecord("RXSTATUS", line, strlen(line));

    statusEnd = strchr(line, '>');

    if(statusEnd == NULL)
        return;

    state = line + 1;
    /* The controller may report substates, e.g. Hold:0. */
    stateEnd = strpbrk(state, ":|>");

    if(stateEnd == NULL || stateEnd > statusEnd)
        return;

    parseAckDiagnostics.statusReportValid = true;

    /* Optional FluidNC fields are independent of MPos availability. */
    {
        const char *ln = strstr(line, "Ln:");
        if(ln != NULL && ln < statusEnd)
        {
            char *end = NULL;
            unsigned long value = strtoul(ln + 3, &end, 10);
            if(end != ln + 3 && (*end == '|' || *end == '>') && value <= 999999UL)
            {
                reportedLineNumber = (uint32_t)value;
                lineNumberValid = true;
                parseAckDiagnostics.lineNumberValid = true;
                parseAckDiagnostics.lineNumber = reportedLineNumber;
            }
        }
        const char *bf = strstr(line, "Bf:");
        if(bf != NULL && bf < statusEnd)
        {
            char *end = NULL;
            unsigned long planner = strtoul(bf + 3, &end, 10);
            if(end != bf + 3 && *end == ',')
            {
                char *rxEnd = NULL;
                unsigned long rx = strtoul(end + 1, &rxEnd, 10);
                if(rxEnd != end + 1 && (*rxEnd == '|' || *rxEnd == '>')
                   && planner <= 65535UL && rx <= 65535UL)
                {
                    reportedPlannerBuffer = (uint16_t)planner;
                    reportedRxBuffer = (uint16_t)rx;
                    bufferStatusValid = true;
                    parseAckDiagnostics.bufferStatusValid = true;
                    parseAckDiagnostics.plannerBuffer = reportedPlannerBuffer;
                    parseAckDiagnostics.rxBuffer = reportedRxBuffer;
                }
            }
        }
        /* FluidNC FS: reports the instantaneous feed and spindle/laser S value. */
        {
            const char *fs = strstr(line, "FS:");
            if(fs != NULL && fs < statusEnd)
            {
                char *feedEnd = NULL;
                unsigned long feed = strtoul(fs + 3, &feedEnd, 10);
                if(feedEnd != fs + 3 && *feedEnd == ',')
                {
                    char *powerEnd = NULL;
                    unsigned long power = strtoul(feedEnd + 1, &powerEnd, 10);
                    if(powerEnd != feedEnd + 1 && (*powerEnd == '|' || *powerEnd == '>')
                       && feed <= 65535UL && power <= 65535UL)
                    {
                        reportedFeedRate = (uint16_t)feed;
                        reportedSpindle = (uint16_t)power;
                        feedSpindleValid = true;
                    }
                }
            }
        }
    }

    machineStatusValid = true;
    machineStatusEverSeen = true;
    machineStatusGeneration++;

    machineIdle =
        ((stateEnd - state) == 4)
        && (strncmp(state, "Idle", 4) == 0);

    stateLen = (size_t)(stateEnd - state);

    if(stateLen >= sizeof(machineState))
        stateLen = sizeof(machineState) - 1;

    memcpy(machineState, state, stateLen);
    machineState[stateLen] = '\0';

    memcpy(
        parseAckDiagnostics.state,
        machineState,
        stateLen + 1
    );

    parseAckDiagnostics.stateRecognized =
        diagnosticStateRecognized(state, stateLen);

    machineStatusUpdateTime = OS_GetTime();

    infoHost.connected = true;
    GrblComm_OnMachineState(machineState);

    /* Track the TFT-initiated homing state transitions. */
    if(homingAxisMaskInProgress != 0U)
    {
        if(strcmp(machineState, "Home") == 0
           || strcmp(machineState, "Homing") == 0)
        {
            homingSawHomeState = true;
        }
        else if(machineIdle && homingSawHomeState)
        {
            homingSawIdleAfterHome = true;
        }
        else if(strcmp(machineState, "Alarm") == 0)
        {
            parseAckInvalidateHoming();
        }

        ackHomingTryComplete();
    }
    else if(strcmp(machineState, "Alarm") == 0)
    {
        parseAckInvalidateHoming();
    }

    /* MPos is refreshed every report; WCO may be reported periodically. */
    mposValid = false;
    wposValid = false;

    mpos = strstr(line, "MPos:");

    parseAckDiagnostics.mposFieldFound =
        (mpos != NULL && mpos < statusEnd);

    if(!parseAckDiagnostics.mposFieldFound)
        return;

    fieldEnd = strpbrk(mpos + 5, "|>");

    if(fieldEnd == NULL || fieldEnd > statusEnd)
        return;

    parseAckDiagnostics.numericParseOk =
        parseMPosField(mpos + 5, fieldEnd, values);

    if(!parseAckDiagnostics.numericParseOk)
        return;

    parseAckDiagnostics.mposValuesAvailable = true;

    parseAckDiagnostics.mpos[0] = values[0];
    parseAckDiagnostics.mpos[1] = values[1];
    parseAckDiagnostics.mpos[2] = values[2];

    /* Reject NaN and unreasonable coordinates. */
    if(values[0] != values[0]
       || values[1] != values[1]
       || values[2] != values[2]
       || values[0] > 100000.0f
       || values[0] < -100000.0f
       || values[1] > 100000.0f
       || values[1] < -100000.0f
       || values[2] > 100000.0f
       || values[2] < -100000.0f)
    {
        return;
    }

    coordinateSetMPos(values[0], values[1], values[2]);

    reportedMPos[0] = values[0];
    reportedMPos[1] = values[1];
    reportedMPos[2] = values[2];

    mposUpdateTime = OS_GetTime();

    mposValid = true;
    mposEverValid = true;

    /*
     * WCO can be omitted from intermediate status frames by FluidNC/grblHAL.
     * Keep the last valid offset and combine it with each fresh MPos.
     * Work position is WPos = MPos - WCO.
     */
    wco = strstr(line, "WCO:");
    if(wco != NULL && wco < statusEnd)
    {
        float offset[3];
        const char *wcoEnd = strpbrk(wco + 4, "|>");

        if(wcoEnd != NULL && wcoEnd <= statusEnd
           && parseMPosField(wco + 4, wcoEnd, offset))
        {
            reportedWCO[0] = offset[0];
            reportedWCO[1] = offset[1];
            reportedWCO[2] = offset[2];
            wcoValid = true;
        }
    }

    if(wcoValid)
    {
        reportedWPos[0] = values[0] - reportedWCO[0];
        reportedWPos[1] = values[1] - reportedWCO[1];
        reportedWPos[2] = values[2] - reportedWCO[2];
        wposUpdateTime = mposUpdateTime;
        wposValid = true;
    }
}

/* ============================================================
 * CONTROLLER MODAL STATE ($G)
 *
 * FluidNC and grblHAL report the active coolant modal code in a
 * [GC:...] line. M7 maps to Air Assist, M8 to Exhaust, and M9
 * means both outputs are off. Do not infer state from a missing
 * token or from an unrelated response.
 * ============================================================ */

static bool ackParseCoolantModalLine(const char *line, size_t lineLength)
{
    size_t pos;
    size_t end = 0;
    bool closingBracketFound = false;
    bool sawM7 = false;
    bool sawM8 = false;
    bool sawM9 = false;
    bool sawCoolantCode = false;

    if(line == NULL || lineLength < 5
       || strncmp(line, "[GC:", 4) != 0)
    {
        return false;
    }

    for(pos = 4; pos < lineLength; pos++)
    {
        if(line[pos] == ']')
        {
            end = pos;
            closingBracketFound = true;
            break;
        }
    }

    if(!closingBracketFound)
        return false;

    pos = 4;
    while(pos < end)
    {
        size_t tokenStart;
        size_t tokenLength;

        while(pos < end && (line[pos] == ' ' || line[pos] == '\t'))
            pos++;

        tokenStart = pos;
        while(pos < end && line[pos] != ' ' && line[pos] != '\t')
            pos++;

        tokenLength = pos - tokenStart;

        if(tokenLength == 2 && line[tokenStart] == 'M')
        {
            if(line[tokenStart + 1] == '7')
            {
                sawM7 = true;
                sawCoolantCode = true;
            }
            else if(line[tokenStart + 1] == '8')
            {
                sawM8 = true;
                sawCoolantCode = true;
            }
            else if(line[tokenStart + 1] == '9')
            {
                sawM9 = true;
                sawCoolantCode = true;
            }
        }
    }

    /* A contradictory coolant report is not safe to apply. */
    if(!sawCoolantCode || (sawM9 && (sawM7 || sawM8)))
        return false;

    coolantAirAssistOn = sawM7 && !sawM9;
    coolantExhaustOn = sawM8 && !sawM9;
    coolantStateValid = true;
    coolantStateGeneration++;

    return true;
}

u32 parseAckCoolantStateGeneration(void)
{
    return coolantStateGeneration;
}

bool parseAckGetCoolantStateSince(u32 previousGeneration,
                                  bool *airAssistOn,
                                  bool *exhaustOn)
{
    if(!coolantStateValid
       || coolantStateGeneration == previousGeneration
       || airAssistOn == NULL
       || exhaustOn == NULL)
    {
        return false;
    }

    *airAssistOn = coolantAirAssistOn;
    *exhaustOn = coolantExhaustOn;

    return true;
}

static bool ackIsErrorLine(const char *buffer)
{
    if(buffer == NULL)
        return false;

    while(*buffer == ' ' || *buffer == '\t')
        buffer++;

    return strncmp(buffer, "error:", 6U) == 0
        || strncmp(buffer, "Error:", 6U) == 0;
}

/* ============================================================
 * PROCESS ONE COMPLETE CONTROLLER LINE
 * ============================================================ */
static void ackProcessLaserSetting(const char *line)
{
    char *endPtr;
    const char *valuePtr;
    long setting;
    float value;

    if(line == NULL || line[0] != '$')
        return;

    setting = strtol(line + 1, &endPtr, 10);
    if(endPtr == line + 1 || *endPtr != '=')
        return;

    valuePtr = endPtr + 1;
    value = strtof(valuePtr, &endPtr);
    if(endPtr == valuePtr)
        return;

    while(*endPtr == ' ' || *endPtr == '\t'
          || *endPtr == '\r' || *endPtr == '\n')
        endPtr++;
    if(*endPtr != '\0' || value != value || value < 0.0f)
        return;

    if(setting == 30L)
    {
        if(value <= 0.0f || value > 100000.0f)
            return;
        laserMaxPower = value;
        laserMaxPowerValid = true;
    }
    else if(setting == 32L)
    {
        if(value != 0.0f && value != 1.0f)
            return;
        laserModeEnabled = (value == 1.0f);
        laserModeValid = true;
    }
}

bool parseAckLaserMaxPowerValid(void)
{
    return laserMaxPowerValid;
}

bool parseAckGetLaserMaxPower(float *maxPower)
{
    if(maxPower == NULL || !laserMaxPowerValid)
        return false;
    *maxPower = laserMaxPower;
    return true;
}

bool parseAckLaserModeValid(void)
{
    return laserModeValid;
}

bool parseAckGetLaserMode(bool *enabled)
{
    if(enabled == NULL || !laserModeValid)
        return false;
    *enabled = laserModeEnabled;
    return true;
}

void parseAckResetLaserSettings(void)
{
    laserMaxPower = 0.0f;
    laserMaxPowerValid = false;
    laserModeEnabled = false;
    laserModeValid = false;
}

bool parseAckGetControllerFirmwareVersion(char *version, size_t capacity)
{
    size_t length;
    if(version == NULL || capacity == 0U || !controllerFirmwareVersionValid)
        return false;
    length = strlen(controllerFirmwareVersion);
    if(length + 1U > capacity)
        return false;
    memcpy(version, controllerFirmwareVersion, length + 1U);
    return true;
}

bool parseAckControllerFirmwareVersionValid(void)
{
    return controllerFirmwareVersionValid;
}

static void ackParseControllerBuildInfo(const char *line)
{
    const char *start;
    const char *end;
    size_t length;
    if(line == NULL || strncmp(line, "[VER:", 5U) != 0)
        return;
    start = line + 5U;
    end = strchr(start, ']');
    if(end == NULL)
        return;
    length = (size_t)(end - start);
    if(length == 0U || length >= sizeof(controllerFirmwareVersion))
        return;
    memcpy(controllerFirmwareVersion, start, length);
    controllerFirmwareVersion[length] = '\0';
    controllerFirmwareVersionValid = true;
}

/* Identify the controller from the protocol's explicit [FIRMWARE:...]
 * metadata line.  Do this after UART line reassembly: a single USART read is
 * not guaranteed to contain the whole line or even one whole response. */
static void ackParseControllerFirmwareFamily(const char *line)
{
    static const char prefix[] = "[FIRMWARE:";
    const char *start;
    const char *end;
    size_t length;

    if(line == NULL || strncmp(line, prefix, sizeof(prefix) - 1U) != 0)
        return;

    start = line + sizeof(prefix) - 1U;
    end = strchr(start, ']');
    if(end == NULL)
        return;

    length = (size_t)(end - start);
    if(length == 7U && strncmp(start, "grblHAL", length) == 0)
    {
        strcpy(controllerName, "grblHAL");
        controllerKnown = true;
    }
    else if(length == 7U && strncmp(start, "FluidNC", length) == 0)
    {
        strcpy(controllerName, "FluidNC");
        controllerKnown = true;
    }
}

static void ackProcessCompleteLine(const char *line, size_t lineLength)
{
    if(line == NULL || lineLength == 0U)
        return;

    if(line[0] != '<')
        serialLogRecord("RX", line, lineLength);

    ackParseControllerFirmwareFamily(line);

    if(line[0] == '<')
    {
        ackProcessStatusLine(line);
    }
    else if(ackIsOkLine(line))
    {
        GrblComm_OnAck();

        if(homingAxisMaskInProgress != 0U && homingSawHomeState)
        {
            homingReceivedOk = true;
            ackHomingTryComplete();
        }
    }
    else if(strncmp(line, "[VER:", 5U) == 0)
    {
        ackParseControllerBuildInfo(line);
    }
    else if(strncmp(line, "[GC:", 4) == 0)
    {
        (void)ackParseCoolantModalLine(line, lineLength);
    }
    else if(line[0] == '$')
    {
        ackProcessAxisTravelSetting(line);
        ackProcessAxisFeedRateSetting(line);
        ackProcessLaserSetting(line);
        ackProcessHomingSetting(line);
    }
    else if(strncmp(line, "ALARM:", 6U) == 0)
    {
        GrblComm_OnError(true, line);
        parseAckInvalidateHoming();
    }
    else if(ackIsErrorLine(line))
    {
        GrblComm_OnError(false, line);
        parseAckInvalidateHoming();
    }
}

/* ============================================================
 * MAIN ACK PARSER
 * ============================================================ */

uint32_t parseAckRxLineOverflowCount(void)
{
    return rxLineOverflowCount;
}

void parseACK(void)
{
    size_t reportLength = 0U;
    size_t i;
    char report[ACK_MAX_SIZE + 1U];

    reportLength = USART3_RxRead(report, ACK_MAX_SIZE - 1U);
    if(reportLength == 0U)
        return;

    report[reportLength] = '\0';

    /* Preserve the exact UART byte chunk before line reassembly.  This also
       captures status reports and responses split across multiple reads. */
    serialLogRecord("RXRAW", report, reportLength);

    memcpy(ack_rev_buf, report, reportLength);
    ack_rev_buf[reportLength] = '\0';

    memcpy(parseAckDiagnostics.serialReport, report, reportLength);
    parseAckDiagnostics.serialReport[reportLength] = '\0';
    parseAckDiagnostics.serialReportLength = (uint16_t)reportLength;
    parseAckDiagnostics.reportGeneration++;
    parseAckDiagnostics.serialReportComplete =
        (reportLength > 0U && (report[reportLength - 1U] == '\n' || report[reportLength - 1U] == '\r'));

    parseAckDiagnostics.statusReportValid = false;
    parseAckDiagnostics.state[0] = '\0';
    parseAckDiagnostics.stateRecognized = false;
    parseAckDiagnostics.mposFieldFound = false;
    parseAckDiagnostics.numericParseOk = false;
    parseAckDiagnostics.mposValuesAvailable = false;

    /* The byte stream may be split at any point by the main-loop read.
       Only complete CR/LF-terminated lines reach the command/status parser. */
    for(i = 0U; i < reportLength; i++)
    {
        char ch = report[i];

        if(ch == '\r' || ch == '\n')
        {
            if(discardingRxLine)
            {
                discardingRxLine = false;
                pendingRxLength = 0U;
            }
            else if(pendingRxLength > 0U)
            {
                pendingRxLine[pendingRxLength] = '\0';
                ackProcessCompleteLine(pendingRxLine, pendingRxLength);
                pendingRxLength = 0U;
            }
            continue;
        }

        if(discardingRxLine)
            continue;

        if(pendingRxLength < (ACK_MAX_SIZE - 1U))
        {
            pendingRxLine[pendingRxLength++] = ch;
        }
        else
        {
            /* Drop the complete malformed line, including its suffix. */
            pendingRxLength = 0U;
            discardingRxLine = true;
            rxLineOverflowCount++;
            serialLogRecord("SYS", "RX_LINE_OVERFLOW", 16U);
        }
    }
}
