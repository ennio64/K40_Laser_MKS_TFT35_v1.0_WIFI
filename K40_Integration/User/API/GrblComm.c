#include "GrblComm.h"

/* GRBL Communication Manager implementation; the legacy interfaceCmd module
 * has been consolidated here so the queue and transaction state are private. */
#include "includes.h"
#include "serialLog.h"
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <stdlib.h>

#define CMD_MAX_LIST GRBL_COMM_QUEUE_CAPACITY
#define CMD_MAX_CHAR GRBL_COMM_COMMAND_MAX

#define CMD_ACK_TIMEOUT_TICKS       50U
/* FluidNC may defer an ordinary G-code ACK while the planner is executing.
 * The ENGRAVE hardware log showed G0 Y0.300 acknowledged 3.58 s after TX,
 * while fresh Run status reports and motion continued. Give commands a
 * bounded 30 s window only while the controller reports fresh Run/Hold state;
 * retain the short 500 ms timeout when status is Idle, unknown, or stale. */
#define CMD_ACK_TIMEOUT_MOTION_TICKS 3000U
/* M5 is a planner-drain barrier; allow up to 120 s for queued motion to drain. */
#define CMD_ACK_TIMEOUT_M5_TICKS   12000U
#define CMD_TX_TIMEOUT_TICKS       100U
#define CMD_STATUS_RECOVERY_MAX_AGE 100U

/* Material Test streams numbered G-code (for example "N5084 M5"). Match M5
 * as a complete command token so its planner-drain timeout also applies there. */
static bool commandIsLaserOff(const char *command)
{
    const char *token;
    if(command == NULL)
        return false;
    token = strstr(command, "M5");
    if(token == NULL || (token != command && token[-1] != ' '))
        return false;
    return token[2] == '\0' || token[2] == ' '
        || token[2] == '\r' || token[2] == '\n';
}

typedef struct
{
    char queue[CMD_MAX_LIST][CMD_MAX_CHAR];
    uint8_t index_r;
    uint8_t index_w;
    uint8_t count;
} QUEUE;

static QUEUE infoCmd;

static GCM_REQUEST_ID queueRequestIds[CMD_MAX_LIST];
static GCM_REQUEST_ID nextRequestId = 1U;
static GCM_REQUEST_ID activeRequestId;
static struct
{
    GCM_REQUEST_ID id;
    GCM_RESULT result;
} resultHistory[GCM_RESULT_HISTORY_SIZE];
static uint8_t resultHistoryIndex;

static bool intentionalSoftResetDisconnectPending;
static bool commandTxInFlight;
static bool commandAckWaiting;
static bool commandTimeoutRecovery;
static u32 commandWaitStartedAt;
static u32 commandTxStartedAt;
static u32 timeoutStatusGeneration;
static char commandAwaitingAck[CMD_MAX_CHAR];
static uint32_t responseGeneration;
static bool lastResponseOk;
static bool controllerAlarm;
static bool ignoreNextTerminalResponse;
static bool alarmPending;
static bool earlyResponsePending;
static bool earlyResponseSuccess;
static bool earlyResponseAlarm;
static GCM_RESULT lastTerminalResult = GCM_RESULT_PENDING;
static char lastTerminalResponse[32];
static char lastTerminalCommand[CMD_MAX_CHAR];

static bool normalizeLine(const char *source, char *destination, size_t capacity)
{
    size_t length;
    size_t i;

    if(source == NULL || destination == NULL || capacity < 2U)
        return false;

    length = strlen(source);
    while(length > 0U && (source[length - 1U] == '\n' || source[length - 1U] == '\r'))
        length--;

    if(length == 0U || length + 2U > capacity)
        return false;

    for(i = 0U; i < length; i++)
    {
        if(source[i] == '\n' || source[i] == '\r' || source[i] == '\0')
            return false;
    }

    memcpy(destination, source, length);
    destination[length] = '\n';
    destination[length + 1U] = '\0';
    return true;
}

static bool requestIdInUse(GCM_REQUEST_ID id)
{
    uint8_t i;
    if(id == 0U)
        return true;
    if(activeRequestId == id)
        return true;
    for(i = 0U; i < infoCmd.count; i++)
    {
        uint8_t index = (uint8_t)((infoCmd.index_r + i) % CMD_MAX_LIST);
        if(queueRequestIds[index] == id)
            return true;
    }
    for(i = 0U; i < GCM_RESULT_HISTORY_SIZE; i++)
    {
        if(resultHistory[i].id == id)
            return true;
    }
    return false;
}

static GCM_REQUEST_ID allocateRequestId(void)
{
    uint32_t attempts;
    for(attempts = 0U; attempts < 65535U; attempts++)
    {
        GCM_REQUEST_ID candidate = nextRequestId;
        nextRequestId = (GCM_REQUEST_ID)(nextRequestId + 1U);
        if(nextRequestId == 0U)
            nextRequestId = 1U;
        if(candidate != 0U && !requestIdInUse(candidate))
            return candidate;
    }
    return 0U;
}

static void recordRequestResult(GCM_REQUEST_ID id, GCM_RESULT result)
{
    uint8_t i;
    if(id == 0U)
        return;
    if(id == activeRequestId && result != GCM_RESULT_PENDING)
    {
        lastTerminalResult = result;
        if(commandAwaitingAck[0] != '\0')
            (void)snprintf(lastTerminalCommand, sizeof(lastTerminalCommand), "%s", commandAwaitingAck);
        if(result == GCM_RESULT_TX_UNCERTAIN)
            (void)snprintf(lastTerminalResponse, sizeof(lastTerminalResponse), "TX UNCERTAIN");
        else if(result == GCM_RESULT_ACK_TIMEOUT)
            (void)snprintf(lastTerminalResponse, sizeof(lastTerminalResponse), "ACK TIMEOUT");
        else if(result == GCM_RESULT_SESSION_LOST)
            (void)snprintf(lastTerminalResponse, sizeof(lastTerminalResponse), "SESSION LOST");
    }
    for(i = 0U; i < GCM_RESULT_HISTORY_SIZE; i++)
    {
        if(resultHistory[i].id == id)
        {
            resultHistory[i].result = result;
            return;
        }
    }
    resultHistory[resultHistoryIndex].id = id;
    resultHistory[resultHistoryIndex].result = result;
    resultHistoryIndex = (uint8_t)((resultHistoryIndex + 1U) % GCM_RESULT_HISTORY_SIZE);
}

static bool enqueueNormalizedTracked(const char *line, GCM_REQUEST_ID *requestId)
{
    char normalized[CMD_MAX_CHAR];
    GCM_REQUEST_ID id;
    if(infoCmd.count >= CMD_MAX_LIST || !normalizeLine(line, normalized, sizeof(normalized)))
        return false;
    if(controllerAlarm
       && strncmp(normalized, "$X", 2U) != 0
       && strncmp(normalized, "M5", 2U) != 0)
        return false;

    id = allocateRequestId();
    if(id == 0U)
        return false;

    memcpy(infoCmd.queue[infoCmd.index_w], normalized, strlen(normalized) + 1U);
    queueRequestIds[infoCmd.index_w] = id;
    infoCmd.index_w = (uint8_t)((infoCmd.index_w + 1U) % CMD_MAX_LIST);
    infoCmd.count++;
    {
        char event[CMD_MAX_CHAR + 32U];
        int eventLength = snprintf(event, sizeof(event), "QUEUE id=%u cmd=%s",
                                   (unsigned int)id, normalized);
        if(eventLength > 0)
            serialLogRecord("SYS", event, (size_t)eventLength);
    }
    if(requestId != NULL)
        *requestId = id;
    return true;
}


static bool enqueueFormatted(const char *format, va_list args)
{
    char formatted[CMD_MAX_CHAR];
    int length;

    if(format == NULL || infoCmd.count >= CMD_MAX_LIST)
        return false;

    length = my_vsnprintf(formatted, sizeof(formatted), format, args);
    if(length < 0 || (size_t)length >= sizeof(formatted))
        return false;

    return enqueueNormalizedTracked(formatted, NULL);
}

bool GrblComm_QueueFormatted(const char *format, ...)
{
    bool accepted;
    va_list args;
    va_start(args, format);
    accepted = enqueueFormatted(format, args);
    va_end(args);
    return accepted;
}


bool GrblComm_SubmitLine(const char *line, GCM_REQUEST_ID *requestId)
{
    return enqueueNormalizedTracked(line, requestId);
}

bool GrblComm_GetRequestResult(GCM_REQUEST_ID requestId, GCM_RESULT *result)
{
    uint8_t i;
    if(requestId == 0U || result == NULL)
        return false;

    for(i = 0U; i < GCM_RESULT_HISTORY_SIZE; i++)
    {
        if(resultHistory[i].id == requestId)
        {
            *result = resultHistory[i].result;
            return true;
        }
    }

    if(activeRequestId == requestId || requestIdInUse(requestId))
    {
        *result = GCM_RESULT_PENDING;
        return true;
    }
    return false;
}


bool GrblComm_QueueSequence(const char *const lines[], uint8_t lineCount)
{
    char normalized[CMD_MAX_CHAR];
    GCM_REQUEST_ID ids[CMD_MAX_LIST];
    uint8_t i;

    if(lines == NULL || lineCount == 0U || lineCount > CMD_MAX_LIST)
        return false;
    if((uint16_t)infoCmd.count + lineCount > CMD_MAX_LIST)
        return false;

    /* Validate the complete group before modifying the queue. */
    for(i = 0U; i < lineCount; i++)
    {
        if(!normalizeLine(lines[i], normalized, sizeof(normalized)))
            return false;
        if(controllerAlarm
           && strncmp(normalized, "$X", 2U) != 0
           && strncmp(normalized, "M5", 2U) != 0)
            return false;
    }

    for(i = 0U; i < lineCount; i++)
    {
        ids[i] = allocateRequestId();
        if(ids[i] == 0U)
            return false;
    }

    for(i = 0U; i < lineCount; i++)
    {
        (void)normalizeLine(lines[i], normalized, sizeof(normalized));
        memcpy(infoCmd.queue[infoCmd.index_w], normalized, strlen(normalized) + 1U);
        queueRequestIds[infoCmd.index_w] = ids[i];
        infoCmd.index_w = (uint8_t)((infoCmd.index_w + 1U) % CMD_MAX_LIST);
        infoCmd.count++;
        {
            char event[CMD_MAX_CHAR + 32U];
            int eventLength = snprintf(event, sizeof(event), "QUEUE id=%u cmd=%s",
                                       (unsigned int)ids[i], normalized);
            if(eventLength > 0)
                serialLogRecord("SYS", event, (size_t)eventLength);
        }
    }
    return true;
}


static void clearQueuedCommands(void)
{
    uint8_t i;
    for(i = 0U; i < infoCmd.count; i++)
    {
        uint8_t index = (uint8_t)((infoCmd.index_r + i) % CMD_MAX_LIST);
        recordRequestResult(queueRequestIds[index], GCM_RESULT_CANCELLED);
    }
    infoCmd.count = 0U;
    infoCmd.index_w = 0U;
    infoCmd.index_r = 0U;
}

void GrblComm_Init(void)
{
    clearQueuedCommands();
    commandTxInFlight = false;
    commandAckWaiting = false;
    commandTimeoutRecovery = false;
    commandWaitStartedAt = 0U;
    commandTxStartedAt = 0U;
    timeoutStatusGeneration = 0U;
    commandAwaitingAck[0] = '\0';
    activeRequestId = 0U;
    nextRequestId = 1U;
    memset(queueRequestIds, 0, sizeof(queueRequestIds));
    memset(resultHistory, 0, sizeof(resultHistory));
    resultHistoryIndex = 0U;
    responseGeneration = 0U;
    lastResponseOk = false;
    controllerAlarm = false;
    ignoreNextTerminalResponse = false;
    alarmPending = false;
    earlyResponsePending = false;
    earlyResponseSuccess = false;
    earlyResponseAlarm = false;
    infoHost.connected = false;
    parseAckResetSession();
}

void GrblComm_GetDiagnostics(GRBL_COMM_DIAGNOSTICS *out)
{
    if(out == NULL)
        return;
    out->queued_commands = infoCmd.count;
    out->tx_in_flight = commandTxInFlight;
    out->ack_waiting = commandAckWaiting;
    out->recovery_required = commandTimeoutRecovery;
    out->response_generation = responseGeneration;
    out->last_response_ok = lastResponseOk;
    out->connected = infoHost.connected;
    out->controller_alarm = controllerAlarm;
    out->alarm_pending = alarmPending;
    out->early_response_pending = earlyResponsePending;
    out->last_result = lastTerminalResult;
    (void)snprintf(out->last_response, sizeof(out->last_response), "%s", lastTerminalResponse);
    (void)snprintf(out->last_command, sizeof(out->last_command), "%s", lastTerminalCommand);
    out->rx_line_overflow = parseAckRxLineOverflowCount();
    out->serial_log_dropped = serialLogGetDroppedCount();
    USART3_GetDiagnostics(&out->serial);
}


bool GrblComm_IsBusy(void)
{
    return (infoCmd.count != 0U)
        || commandTxInFlight
        || commandAckWaiting
        || commandTimeoutRecovery;
}

bool GrblComm_SendRealtime(uint8_t value)
{
    if(value != (uint8_t)'?'
       && value != (uint8_t)'!'
       && value != (uint8_t)'~'
       && value != 0x18U
       && value != 0x85U)
        return false;
    return USART3_SendRealtime(value);
}

static void applyAcceptedCoordinateCommand(const char *line)
{
    const char *cursor;
    bool positionCommand = false;

    if(line == NULL || line[0] != 'G')
        return;

    /* A line may contain setup codes before the actual motion code, e.g.
     * "G21 G53 G1 Z...". Apply modal changes and locate G0/G1/G92. */
    cursor = line;
    while(*cursor != '\0' && *cursor != '\n')
    {
        if(*cursor == 'G')
        {
            char *codeEnd;
            long code = strtol(cursor + 1, &codeEnd, 10);
            if(codeEnd != cursor + 1)
            {
                if(code == 90L)
                    coorSetRelative(false);
                else if(code == 91L)
                    coorSetRelative(true);
                else if(code == 0L || code == 1L || code == 92L)
                    positionCommand = true;
                cursor = codeEnd;
                continue;
            }
        }
        cursor++;
    }

    if(!positionCommand)
        return;

    cursor = line;
    while(*cursor != '\0' && *cursor != '\n')
    {
        char axis = *cursor;
        if(axis == 'X' || axis == 'Y' || axis == 'Z')
        {
            char *valueEnd;
            float value = strtof(cursor + 1, &valueEnd);
            if(valueEnd != cursor + 1)
            {
                AXIS axisId = (axis == 'X') ? X_AXIS : ((axis == 'Y') ? Y_AXIS : Z_AXIS);
                coordinateSetAxis(axisId, value);
                cursor = valueEnd;
                continue;
            }
        }
        cursor++;
    }
}

static void discardQueuedExceptSafety(void)
{
    uint8_t originalCount = infoCmd.count;
    uint8_t readIndex = infoCmd.index_r;
    uint8_t writeIndex = infoCmd.index_r;
    uint8_t retainedCount = 0U;
    uint8_t i;
    char retainedLine[CMD_MAX_CHAR];

    for(i = 0U; i < originalCount; i++)
    {
        if(strncmp(infoCmd.queue[readIndex], "$X", 2U) == 0
           || strncmp(infoCmd.queue[readIndex], "M5", 2U) == 0)
        {
            memcpy(retainedLine, infoCmd.queue[readIndex], CMD_MAX_CHAR);
            if(writeIndex != readIndex)
            {
                memcpy(infoCmd.queue[writeIndex], retainedLine, CMD_MAX_CHAR);
                queueRequestIds[writeIndex] = queueRequestIds[readIndex];
            }
            writeIndex = (uint8_t)((writeIndex + 1U) % CMD_MAX_LIST);
            retainedCount++;
        }
        else
            recordRequestResult(queueRequestIds[readIndex], GCM_RESULT_ALARM);
        readIndex = (uint8_t)((readIndex + 1U) % CMD_MAX_LIST);
    }

    infoCmd.count = retainedCount;
    infoCmd.index_w = writeIndex;
}

static void abandonActiveForAlarm(void)
{
    bool activeWasUnlock = (strncmp(commandAwaitingAck, "$X", 2U) == 0);
    if(activeRequestId != 0U)
    {
        recordRequestResult(activeRequestId, GCM_RESULT_ALARM);
        responseGeneration++;
        lastResponseOk = false;
    }
    activeRequestId = 0U;
    commandTxInFlight = false;
    commandAckWaiting = false;
    commandTimeoutRecovery = false;
    alarmPending = false;
    earlyResponsePending = false;
    commandAwaitingAck[0] = '\0';
    /* Only quarantine a possible late response from an abandoned
     * non-unlock command. An in-flight $X is itself the recovery action. */
    ignoreNextTerminalResponse = !activeWasUnlock;
}

static void completeResponse(bool success, bool alarm)
{
    /* A controller may answer immediately after the final UART byte, before
     * the main loop consumes the physical-TX-complete notification. Keep the
     * terminal response until TX completion confirms the frame was sent. */
    if(commandTxInFlight && activeRequestId != 0U
       && !commandAckWaiting && !commandTimeoutRecovery)
    {
        if(!earlyResponsePending)
        {
            earlyResponsePending = true;
            earlyResponseSuccess = success;
            earlyResponseAlarm = alarm;
        }
        if(alarm)
            parseAckInvalidateHoming();
        return;
    }

    if(ignoreNextTerminalResponse)
    {
        ignoreNextTerminalResponse = false;
        return;
    }

    if(!commandTimeoutRecovery && !commandAckWaiting)
    {
        if(alarm)
            parseAckInvalidateHoming();
        return;
    }

    responseGeneration++;
    lastResponseOk = success;
    lastTerminalResult = success ? GCM_RESULT_OK : (alarm ? GCM_RESULT_ALARM : GCM_RESULT_CONTROLLER_ERROR);
    (void)snprintf(lastTerminalCommand, sizeof(lastTerminalCommand), "%s", commandAwaitingAck);
    {
        char event[GRBL_COMM_COMMAND_MAX + 96U];
        int eventLength = snprintf(event, sizeof(event),
                                   "TERMINAL id=%u result=%s response=%s cmd=%s",
                                   (unsigned int)activeRequestId,
                                   success ? "OK" : (alarm ? "ALARM" : "ERROR"),
                                   lastTerminalResponse, commandAwaitingAck);
        if(eventLength > 0)
            serialLogRecord("JOB", event, (size_t)eventLength);
    }

    if(commandTimeoutRecovery)
    {
        /* A late OK confirms acceptance; retain recovery until a newer Idle
         * report, but keep the local coordinate model consistent. */
        if(success)
        {
            applyAcceptedCoordinateCommand(commandAwaitingAck);
            recordRequestResult(activeRequestId, GCM_RESULT_LATE_RESPONSE);
        }
        else
            recordRequestResult(activeRequestId, alarm ? GCM_RESULT_ALARM : GCM_RESULT_CONTROLLER_ERROR);
        timeoutStatusGeneration = parseAckStatusGeneration();
        return;
    }

    if(!commandAckWaiting)
        return;

    if(success)
    {
        applyAcceptedCoordinateCommand(commandAwaitingAck);
        recordRequestResult(activeRequestId, GCM_RESULT_OK);
    }
    else
        recordRequestResult(activeRequestId, alarm ? GCM_RESULT_ALARM : GCM_RESULT_CONTROLLER_ERROR);

    commandAckWaiting = false;
    commandAwaitingAck[0] = '\0';
    activeRequestId = 0U;

    if(alarm)
        parseAckInvalidateHoming();
}

void GrblComm_OnAck(void)
{
    (void)snprintf(lastTerminalResponse, sizeof(lastTerminalResponse), "ok");
    completeResponse(true, false);
}

void GrblComm_OnError(bool alarm, const char *response)
{
    if(response != NULL)
        (void)snprintf(lastTerminalResponse, sizeof(lastTerminalResponse), "%s", response);
    lastTerminalResult = alarm ? GCM_RESULT_ALARM : GCM_RESULT_CONTROLLER_ERROR;
    if(alarm && commandTxInFlight)
    {
        controllerAlarm = true;
        alarmPending = true; /* finish the current line before recovery */
        discardQueuedExceptSafety();
        return;
    }

    completeResponse(false, alarm);
    if(alarm)
    {
        controllerAlarm = true;
        discardQueuedExceptSafety();
    }
}

void GrblComm_OnMachineState(const char *state)
{
    if(state == NULL)
        return;
    if(strcmp(state, "Alarm") == 0)
    {
        controllerAlarm = true;
        if(commandTxInFlight)
            alarmPending = true; /* finish the current line; never cut it mid-frame */
        else if(commandAckWaiting || commandTimeoutRecovery)
            abandonActiveForAlarm();
        discardQueuedExceptSafety();
    }
    else if(strcmp(state, "Idle") == 0)
    {
        controllerAlarm = false;
        /* If the first terminal line after Alarm was quarantined as a possible
         * late response, a fresh Idle report confirms the queued $X unlock. */
        if(ignoreNextTerminalResponse)
        {
            if(commandAckWaiting
               && (strncmp(commandAwaitingAck, "$X", 2U) == 0
                   || strncmp(commandAwaitingAck, "M5", 2U) == 0))
            {
                recordRequestResult(activeRequestId, GCM_RESULT_OK);
                responseGeneration++;
                lastResponseOk = true;
                activeRequestId = 0U;
                commandAckWaiting = false;
                commandAwaitingAck[0] = '\0';
            }
            /* Idle is a synchronization boundary. If no unlock is waiting,
             * discard the quarantine rather than sacrificing the next command. */
            ignoreNextTerminalResponse = false;
        }
    }
}

uint32_t GrblComm_ResponseGeneration(void)
{
    return responseGeneration;
}

bool GrblComm_LastResponseOk(void)
{
    return lastResponseOk;
}

void GrblComm_ResetSession(void)
{
    uint16_t discardedToken;
    bool discardedSuccess;
    char safetyLine[CMD_MAX_CHAR];
    GCM_REQUEST_ID safetyRequestId = 0U;
    bool preserveLaserOff = false;
    uint8_t i;

    /* M5 is an idempotent laser-off cleanup command. Preserve exactly one
     * pending M5 across a session reset; all other old-session work is lost. */
    if(activeRequestId != 0U && strncmp(commandAwaitingAck, "M5", 2U) == 0)
    {
        memcpy(safetyLine, commandAwaitingAck, CMD_MAX_CHAR);
        safetyRequestId = activeRequestId;
        preserveLaserOff = true;
    }

    for(i = 0U; i < infoCmd.count; i++)
    {
        uint8_t index = (uint8_t)((infoCmd.index_r + i) % CMD_MAX_LIST);
        if(!preserveLaserOff && strncmp(infoCmd.queue[index], "M5", 2U) == 0)
        {
            memcpy(safetyLine, infoCmd.queue[index], CMD_MAX_CHAR);
            safetyRequestId = queueRequestIds[index];
            preserveLaserOff = true;
        }
        else
            recordRequestResult(queueRequestIds[index], GCM_RESULT_SESSION_LOST);
    }

    USART3_TxAbort();
    (void)USART3_TxTakeComplete(&discardedToken, &discardedSuccess);

    if(activeRequestId != 0U)
    {
        if(preserveLaserOff && activeRequestId == safetyRequestId)
            recordRequestResult(safetyRequestId, GCM_RESULT_PENDING);
        else
            recordRequestResult(activeRequestId, GCM_RESULT_SESSION_LOST);
    }

    infoCmd.count = 0U;
    infoCmd.index_r = 0U;
    infoCmd.index_w = 0U;
    if(preserveLaserOff)
    {
        memcpy(infoCmd.queue[0], safetyLine, strlen(safetyLine) + 1U);
        queueRequestIds[0] = safetyRequestId;
        infoCmd.count = 1U;
        infoCmd.index_w = 1U;
    }

    commandTxInFlight = false;
    commandAckWaiting = false;
    commandTimeoutRecovery = false;
    commandTxStartedAt = 0U;
    commandAwaitingAck[0] = '\0';
    activeRequestId = 0U;
    responseGeneration++;
    lastResponseOk = false;
    controllerAlarm = false;
    ignoreNextTerminalResponse = false;
    alarmPending = false;
    earlyResponsePending = false;
    earlyResponseSuccess = false;
    earlyResponseAlarm = false;
    infoHost.connected = false;
    parseAckResetSession();
}

bool GrblComm_ConsumeIntentionalSoftResetDisconnect(void)
{
    bool pending = intentionalSoftResetDisconnectPending;
    intentionalSoftResetDisconnectPending = false;
    return pending;
}

void GrblComm_SoftReset(void)
{
    /* The expected UART/session interruption caused by Ctrl-X is intentional.
     * ControllerMonitor must not perform a second ResetSession() on that
     * transition, because doing so would discard the queued $X unlock. */
    intentionalSoftResetDisconnectPending = true;
    GrblComm_ResetSession();
    (void)GrblComm_SendRealtime(0x18U);
}

void GrblComm_CancelQueuedJog(void)
{
    uint8_t originalCount = infoCmd.count;
    uint8_t readIndex = infoCmd.index_r;
    uint8_t writeIndex = infoCmd.index_r;
    uint8_t retainedCount = 0U;
    uint8_t i;
    char retainedLine[CMD_MAX_CHAR];

    for(i = 0U; i < originalCount; i++)
    {
        if(strncmp(infoCmd.queue[readIndex], "$J=", 3U) != 0)
        {
            memcpy(retainedLine, infoCmd.queue[readIndex], CMD_MAX_CHAR);
            if(writeIndex != readIndex)
            {
                memcpy(infoCmd.queue[writeIndex], retainedLine, CMD_MAX_CHAR);
                queueRequestIds[writeIndex] = queueRequestIds[readIndex];
            }
            writeIndex = (uint8_t)((writeIndex + 1U) % CMD_MAX_LIST);
            retainedCount++;
        }
        else
            recordRequestResult(queueRequestIds[readIndex], GCM_RESULT_CANCELLED);
        readIndex = (uint8_t)((readIndex + 1U) % CMD_MAX_LIST);
    }

    infoCmd.count = retainedCount;
    infoCmd.index_w = writeIndex;
    (void)USART3_SendRealtimeAfterFrame(0x85U);
}

void GrblComm_Task(void)
{
    uint16_t token;
    bool success;

    /* Consume the physical TX completion before parsing any response line. */
    if(USART3_TxTakeComplete(&token, &success))
    {
        if(token == activeRequestId && activeRequestId != 0U)
        {
            commandTxInFlight = false;
            {
                char event[48];
                int eventLength = snprintf(event, sizeof(event), "TXDONE id=%u result=%s",
                                           (unsigned int)token, success ? "OK" : "FAILED");
                if(eventLength > 0)
                    serialLogRecord("SYS", event, (size_t)eventLength);
            }
            if(!success)
            {
                GCM_REQUEST_ID failedRequestId = activeRequestId;
                bool failedLaserOff = (strncmp(commandAwaitingAck, "M5", 2U) == 0);
                /* A physically incomplete line leaves the controller's parser
                 * at an unknown boundary. Reset the session; only M5 is retried. */
                GrblComm_SoftReset();
                if(failedRequestId != 0U && !failedLaserOff)
                    recordRequestResult(failedRequestId, GCM_RESULT_TX_UNCERTAIN);
                return;
            }

            if(alarmPending)
            {
                char event[GRBL_COMM_COMMAND_MAX + 96U];
                int eventLength = snprintf(event, sizeof(event),
                                           "TERMINAL id=%u result=ALARM response=%s cmd=%s",
                                           (unsigned int)activeRequestId,
                                           lastTerminalResponse, commandAwaitingAck);
                if(eventLength > 0)
                    serialLogRecord("JOB", event, (size_t)eventLength);
                recordRequestResult(activeRequestId, GCM_RESULT_ALARM);
                responseGeneration++;
                lastResponseOk = false;
                activeRequestId = 0U;
                commandAwaitingAck[0] = '\0';
                commandAckWaiting = false;
                alarmPending = false;
                earlyResponsePending = false;
                ignoreNextTerminalResponse = true;
                /* The complete line reached the controller; Alarm policy now
                 * permits only the retained M5 cleanup and/or $X unlock. */
                return;
            }

            commandAckWaiting = true;
            commandWaitStartedAt = OS_GetTime();
            if(earlyResponsePending)
            {
                bool responseSuccess = earlyResponseSuccess;
                bool responseAlarm = earlyResponseAlarm;
                earlyResponsePending = false;
                completeResponse(responseSuccess, responseAlarm);
            }
        }
        else if(commandTxInFlight)
        {
            GCM_REQUEST_ID failedRequestId = activeRequestId;
            GrblComm_SoftReset();
            if(failedRequestId != 0U)
                recordRequestResult(failedRequestId, GCM_RESULT_TX_UNCERTAIN);
            return;
        }
    }

    if(commandTimeoutRecovery)
    {
        if(!infoHost.rx_ok
           && parseAckStatusGeneration() != timeoutStatusGeneration
           && parseAckMachineIdle(CMD_STATUS_RECOVERY_MAX_AGE))
        {
            commandTimeoutRecovery = false;
            commandAwaitingAck[0] = '\0';
            activeRequestId = 0U;
        }
        else
            return;
    }

    if(commandTxInFlight || commandAckWaiting || infoCmd.count == 0U)
        return;

    if(!infoHost.connected || infoHost.rx_ok)
        return;

    {
        const char *line = infoCmd.queue[infoCmd.index_r];
        size_t length = strlen(line);
        if(controllerAlarm
           && strncmp(line, "$X", 2U) != 0
           && strncmp(line, "M5", 2U) != 0)
            return;
        if(length == 0U || length > CMD_MAX_CHAR - 1U)
        {
            recordRequestResult(queueRequestIds[infoCmd.index_r], GCM_RESULT_INVALID);
            infoCmd.index_r = (uint8_t)((infoCmd.index_r + 1U) % CMD_MAX_LIST);
            infoCmd.count--;
            serialLogRecord("SYS", "INVALID_QUEUED_LINE", 19U);
            return;
        }

        memcpy(commandAwaitingAck, line, length + 1U);
        activeRequestId = queueRequestIds[infoCmd.index_r];
        if(USART3_TxSubmit((const uint8_t *)line, length, activeRequestId))
        {
            commandTxInFlight = true;
            commandTxStartedAt = OS_GetTime();
            infoCmd.index_r = (uint8_t)((infoCmd.index_r + 1U) % CMD_MAX_LIST);
            infoCmd.count--;
        }
        else
            activeRequestId = 0U;
    }
}

void GrblComm_TimeoutTask(void)
{
    char event[192];
    int length;
    u32 ackWaitTicks;

    if(commandTxInFlight
       && (u32)(OS_GetTime() - commandTxStartedAt) >= CMD_TX_TIMEOUT_TICKS)
    {
        /* The UART driver has not reported physical completion. Abort the
         * uncertain frame; the next manager pass consumes the failed token. */
        USART3_TxAbort();
        serialLogRecord("SYS", "TX_TIMEOUT", 10U);
        return;
    }

    if(!commandAckWaiting || infoHost.rx_ok)
        return;

    ackWaitTicks = (u32)(OS_GetTime() - commandWaitStartedAt);
    {
        u32 ackTimeoutTicks = CMD_ACK_TIMEOUT_TICKS;
        const char *machineState = parseAckMachineState();

        if(commandIsLaserOff(commandAwaitingAck))
            ackTimeoutTicks = CMD_ACK_TIMEOUT_M5_TICKS;
        else if(parseAckStatusFresh(CMD_STATUS_RECOVERY_MAX_AGE)
                && (strcmp(machineState, "Run") == 0
                    || strcmp(machineState, "Hold") == 0))
            ackTimeoutTicks = CMD_ACK_TIMEOUT_MOTION_TICKS;

        if(ackWaitTicks < ackTimeoutTicks)
            return;
    }

    commandAckWaiting = false;
    commandTimeoutRecovery = true;
    timeoutStatusGeneration = parseAckStatusGeneration();
    lastTerminalResult = GCM_RESULT_ACK_TIMEOUT;
    (void)snprintf(lastTerminalResponse, sizeof(lastTerminalResponse), "ACK TIMEOUT");
    (void)snprintf(lastTerminalCommand, sizeof(lastTerminalCommand), "%s", commandAwaitingAck);
    recordRequestResult(activeRequestId, GCM_RESULT_ACK_TIMEOUT);

    /* Correlate the timeout with the queued request.  RXRAW captures UART
     * bytes before parsing; RX captures complete non-status response lines. */
    length = snprintf(event, sizeof(event),
                      "ACK_TIMEOUT id=%u wait_ticks=%lu state=%s rx_gen=%lu queued=%u cmd=%s",
                      (unsigned int)activeRequestId,
                      (unsigned long)ackWaitTicks,
                      parseAckMachineState(),
                      (unsigned long)timeoutStatusGeneration,
                      (unsigned int)infoCmd.count,
                      commandAwaitingAck);
    if(length > 0)
        serialLogRecord("SYS", event, (size_t)length);
}

