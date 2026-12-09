#include "includes.h"
#include "serialLog.h"
#include "myfatfs.h"
#include <stdio.h>
#include <string.h>

#define SERIAL_LOG_PATH       "SD:/LOGS/CONTROLLER.LOG"
#define SERIAL_LOG_DIR        "SD:/LOGS"
#define SERIAL_LOG_QUEUE_SIZE 2048U
#define SERIAL_LOG_WRITE_MAX  256U
#define SERIAL_LOG_FLUSH_INTERVAL_TICKS 10U  /* 100 ms */
#define SERIAL_LOG_SYNC_INTERVAL_TICKS  100U /* 1 s */
#define JOB_LOG_DIR "SD:/LOGS/MATERIAL_TEST"
#define JOB_LOG_QUEUE_SIZE 8192U
#define JOB_LOG_WRITE_MAX 512U
#define JOB_LOG_FLUSH_INTERVAL_TICKS 1U /* 10 ms: drain faster than UART RX can produce */

static FIL serialLogFile;
static bool serialLogFileOpen = false;
static bool serialLogReady = false;
static char serialLogQueue[SERIAL_LOG_QUEUE_SIZE];
static volatile uint16_t serialLogHead = 0U;
static volatile uint16_t serialLogTail = 0U;
static volatile uint32_t serialLogDropped = 0U;
static u32 serialLogLastFlushTime = 0U;
static u32 serialLogLastSyncTime = 0U;
static bool serialLogDirty = false;

/* A separate queue/file keeps a Material Test trace independent from the
 * optional general CONTROLLER.LOG. Producers only copy bytes into RAM; all
 * FatFs operations are performed by serialJobLogTask() in the main loop. */
static FIL jobLogFile;
static bool jobLogActive = false;
static bool jobLogFileOpen = false;
static bool jobLogDirty = false;
static char jobLogQueue[JOB_LOG_QUEUE_SIZE];
static volatile uint16_t jobLogHead = 0U;
static volatile uint16_t jobLogTail = 0U;
static volatile uint32_t jobLogDropped = 0U;
static u32 jobLogLastFlushTime = 0U;
static char jobLogPath[64];

static void serialLogFlush(bool force);
static void serialJobLogFlush(bool force);
static void serialJobLogRecord(const char *direction, const char *data, size_t length);

static uint16_t serialLogNext(uint16_t index)
{
    return (uint16_t)((index + 1U) % SERIAL_LOG_QUEUE_SIZE);
}

static void serialLogQueueChar(char value)
{
    uint16_t next = serialLogNext(serialLogHead);
    if(next == serialLogTail)
    {
        serialLogDropped++;
        return;
    }

    serialLogQueue[serialLogHead] = value;
    serialLogHead = next;
}

static void serialLogQueueText(const char *text)
{
    if(text == NULL) return;
    while(*text != '\0')
        serialLogQueueChar(*text++);
}

static bool serialLogOpenFile(void)
{
    FRESULT result;

    if(!mountSDCard())
        return false;

    result = f_mkdir(SERIAL_LOG_DIR);
    if(result != FR_OK && result != FR_EXIST)
        return false;

    result = f_open(&serialLogFile, SERIAL_LOG_PATH,
                    FA_OPEN_ALWAYS | FA_WRITE);
    if(result != FR_OK)
        return false;

    if(f_lseek(&serialLogFile, f_size(&serialLogFile)) != FR_OK)
    {
        f_close(&serialLogFile);
        return false;
    }

    serialLogFileOpen = true;
    serialLogReady = true;
    return true;
}

void serialLogInit(void)
{
    serialLogReady = false;
    serialLogFileOpen = false;
    serialLogHead = 0U;
    serialLogTail = 0U;
    serialLogDropped = 0U;
    serialLogLastFlushTime = OS_GetTime();
    serialLogLastSyncTime = OS_GetTime();
    serialLogDirty = false;

    if(infoSettings.sdSerialLogEnabled)
    {
        if(!serialLogOpenFile())
            serialLogReady = false;
    }
}

bool serialLogSetEnabled(bool enabled)
{
    if(enabled == infoSettings.sdSerialLogEnabled)
        return enabled ? serialLogReady : true;

    if(enabled)
    {
        if(!serialLogOpenFile())
            return false;

        infoSettings.sdSerialLogEnabled = 1U;
        return true;
    }

    /* Drain the short pending queue before closing the file. */
    while(serialLogTail != serialLogHead && serialLogFileOpen)
        serialLogFlush(true);

    if(serialLogFileOpen)
        (void)f_close(&serialLogFile);

    serialLogFileOpen = false;
    serialLogReady = false;
    infoSettings.sdSerialLogEnabled = 0U;
    return true;
}

bool serialLogIsReady(void)
{
    return serialLogReady;
}

uint32_t serialLogGetDroppedCount(void)
{
    return serialLogDropped;
}

static uint16_t jobLogNext(uint16_t index)
{
    return (uint16_t)((index + 1U) % JOB_LOG_QUEUE_SIZE);
}

static void jobLogQueueChar(char value)
{
    uint16_t next = jobLogNext(jobLogHead);
    if(next == jobLogTail)
    {
        jobLogDropped++;
        return;
    }
    jobLogQueue[jobLogHead] = value;
    jobLogHead = next;
}

static void jobLogQueueText(const char *text)
{
    if(text == NULL) return;
    while(*text != '\0')
        jobLogQueueChar(*text++);
}

static void serialJobLogWriteErrorFile(const char *stage, FRESULT error)
{
    FIL errorFile;
    UINT written = 0U;
    char message[192];
    int length = snprintf(message, sizeof(message),
                          "MATERIAL TEST LOGGER ERROR\r\nSTAGE=%s\r\nFRESULT=%u\r\n",
                          stage ? stage : "UNKNOWN", (unsigned int)error);
    if(length <= 0)
        return;
    if(f_open(&errorFile, JOB_LOG_DIR "/MT_ERROR.TXT",
              FA_CREATE_ALWAYS | FA_WRITE) == FR_OK)
    {
        (void)f_write(&errorFile, message, (UINT)length, &written);
        (void)f_sync(&errorFile);
        (void)f_close(&errorFile);
    }
}

bool serialJobLogStart(const char *mode)
{
    FRESULT result;
    unsigned int index;
    char header[192];
    int headerLength;
    UINT written = 0U;
    const char *failedStage = NULL;

    if(jobLogActive || jobLogFileOpen)
        serialJobLogStop("PREVIOUS SESSION CLOSED");

    jobLogHead = 0U;
    jobLogTail = 0U;
    jobLogDropped = 0U;
    jobLogDirty = false;
    jobLogPath[0] = '\0';

    /* Both user-facing logging/export switches OFF means no diagnostic
     * per-job LOG file either. This is optional telemetry, never a job gate. */
    if(!infoSettings.sdSerialLogEnabled && !infoSettings.sdTestMatJobEnabled)
        return true;

    if(!mountSDCard())
    {
        serialLogRecord("JOBLOG", "START FAILED: SD MOUNT", 22U);
        return false;
    }

    result = f_mkdir("SD:/LOGS");
    if(result != FR_OK && result != FR_EXIST)
    {
        failedStage = "MKDIR_LOGS";
        goto start_failed;
    }
    result = f_mkdir(JOB_LOG_DIR);
    if(result != FR_OK && result != FR_EXIST)
    {
        failedStage = "MKDIR_MATERIAL_TEST";
        goto start_failed;
    }

    /* Create the file and write+sync its header synchronously. This makes
     * file creation observable immediately, instead of leaving it only in
     * the RAM queue until the next main-loop logger tick. */
    for(index = 1U; index <= 9999U; index++)
    {
        char candidate[64];
        (void)snprintf(candidate, sizeof(candidate), JOB_LOG_DIR "/MT_%04u.LOG", index);
        result = f_open(&jobLogFile, candidate, FA_CREATE_NEW | FA_WRITE);
        if(result == FR_OK)
        {
            (void)snprintf(jobLogPath, sizeof(jobLogPath), "%s", candidate);
            jobLogFileOpen = true;
            headerLength = snprintf(header, sizeof(header),
                                    "MATERIAL TEST DIAGNOSTIC START\r\nMODE=%s\r\n"
                                    "FIELDS: timestamp direction payload\r\n",
                                    mode ? mode : "UNKNOWN");
            if(headerLength <= 0 || (UINT)headerLength >= sizeof(header))
            {
                failedStage = "BUILD_HEADER";
                result = FR_INVALID_PARAMETER;
                goto start_failed;
            }
            result = f_write(&jobLogFile, header, (UINT)headerLength, &written);
            if(result != FR_OK || written != (UINT)headerLength)
            {
                failedStage = "WRITE_HEADER";
                if(result == FR_OK) result = FR_DISK_ERR;
                goto start_failed;
            }
            result = f_sync(&jobLogFile);
            if(result != FR_OK)
            {
                failedStage = "SYNC_HEADER";
                goto start_failed;
            }
            jobLogActive = true;
            jobLogLastFlushTime = OS_GetTime();
            serialLogRecord("JOBLOG", jobLogPath, strlen(jobLogPath));
            return true;
        }
        if(result != FR_EXIST)
        {
            failedStage = "OPEN_LOG_FILE";
            goto start_failed;
        }
    }

    failedStage = "NO_FREE_FILENAME";
    result = FR_EXIST;

start_failed:
    if(jobLogFileOpen)
    {
        (void)f_close(&jobLogFile);
        jobLogFileOpen = false;
    }
    jobLogActive = false;
    serialJobLogWriteErrorFile(failedStage, result);
    {
        char diagnostic[112];
        int n = snprintf(diagnostic, sizeof(diagnostic),
                         "START FAILED stage=%s fr=%u",
                         failedStage ? failedStage : "UNKNOWN",
                         (unsigned int)result);
        if(n > 0)
            serialLogRecord("JOBLOG", diagnostic, (size_t)n);
    }
    return false;
}

bool serialJobLogIsActive(void)
{
    return jobLogActive;
}

static void serialJobLogRecord(const char *direction, const char *data, size_t length)
{
    char prefix[40];
    int prefixLength;
    size_t i;

    if(!jobLogActive || data == NULL)
        return;

    /* RXRAW is intentionally omitted from the per-job file: it can be emitted
     * one byte at a time and would crowd out command/response records. Complete
     * RX lines and parsed RXSTATUS reports are logged instead. */
    if(direction != NULL && strcmp(direction, "RXRAW") == 0)
        return;

    prefixLength = snprintf(prefix, sizeof(prefix), "[%lu.%02lu] %s ",
        (unsigned long)(OS_GetTime() / 100U),
        (unsigned long)(OS_GetTime() % 100U),
        direction ? direction : "??");
    if(prefixLength > 0)
        jobLogQueueText(prefix);

    for(i = 0U; i < length; i++)
    {
        unsigned char ch = (unsigned char)data[i];
        if(ch == '\r')
            jobLogQueueText("\\r");
        else if(ch == '\n')
        {
            jobLogQueueText("\\n");
            jobLogQueueChar('\n');
        }
        else if(ch >= 32U && ch <= 126U)
            jobLogQueueChar((char)ch);
        else
        {
            static const char hex[] = "0123456789ABCDEF";
            jobLogQueueChar('<');
            jobLogQueueChar(hex[(ch >> 4) & 0x0FU]);
            jobLogQueueChar(hex[ch & 0x0FU]);
            jobLogQueueChar('>');
        }
    }
    if(length == 0U || data[length - 1U] != '\n')
        jobLogQueueChar('\n');
}

static void serialJobLogFlush(bool force)
{
    char chunk[JOB_LOG_WRITE_MAX];
    UINT written = 0U;
    uint16_t count = 0U;
    FRESULT result;

    if(!jobLogFileOpen)
        return;
    if(!force && (u32)(OS_GetTime() - jobLogLastFlushTime) < JOB_LOG_FLUSH_INTERVAL_TICKS)
        return;
    jobLogLastFlushTime = OS_GetTime();

    while(jobLogTail != jobLogHead && count < JOB_LOG_WRITE_MAX)
    {
        chunk[count++] = jobLogQueue[jobLogTail];
        jobLogTail = jobLogNext(jobLogTail);
    }
    if(count != 0U)
    {
        result = f_write(&jobLogFile, chunk, count, &written);
        if(result != FR_OK || written != count)
        {
            jobLogActive = false;
            (void)f_close(&jobLogFile);
            jobLogFileOpen = false;
            return;
        }
        jobLogDirty = true;
    }

    if(jobLogDropped != 0U)
    {
        char warning[80];
        uint32_t dropped = jobLogDropped;
        jobLogDropped = 0U;
        (void)snprintf(warning, sizeof(warning),
                       "[JOB LOGGER] BUFFER DROPPED %lu CHARS\r\n",
                       (unsigned long)dropped);
        jobLogQueueText(warning);
    }

    if(jobLogDirty && (force || jobLogTail == jobLogHead))
    {
        if(f_sync(&jobLogFile) != FR_OK)
        {
            jobLogActive = false;
            (void)f_close(&jobLogFile);
            jobLogFileOpen = false;
            return;
        }
        jobLogDirty = false;
    }
}

void serialJobLogStop(const char *result)
{
    char footer[160];
    int n;

    if(!jobLogActive && !jobLogFileOpen)
        return;
    if(result != NULL)
    {
        n = snprintf(footer, sizeof(footer), "JOB RESULT: %s\r\n", result);
        if(n > 0)
            serialJobLogRecord("JOB", footer, (size_t)n);
    }
    jobLogActive = false;
    while(jobLogFileOpen && jobLogTail != jobLogHead)
        serialJobLogFlush(true);
    if(jobLogFileOpen)
    {
        (void)f_sync(&jobLogFile);
        (void)f_close(&jobLogFile);
        jobLogFileOpen = false;
    }
}

void serialLogRecord(const char *direction, const char *data, size_t length)
{
    char prefix[32];
    int prefixLength;
    size_t i;

    if(data == NULL)
        return;

    serialJobLogRecord(direction, data, length);

    if(!infoSettings.sdSerialLogEnabled || !serialLogReady)
        return;

    prefixLength = snprintf(prefix, sizeof(prefix), "[%lu.%02lu] %s ",
        (unsigned long)(OS_GetTime() / 100U),
        (unsigned long)(OS_GetTime() % 100U),
        direction ? direction : "??");

    if(prefixLength > 0)
        serialLogQueueText(prefix);

    for(i = 0U; i < length; i++)
    {
        unsigned char ch = (unsigned char)data[i];

        if(ch == '\r')
            serialLogQueueText("\\r");
        else if(ch == '\n')
        {
            serialLogQueueText("\\n");
            serialLogQueueChar('\n');
        }
        else if(ch >= 32U && ch <= 126U)
            serialLogQueueChar((char)ch);
        else
        {
            static const char hex[] = "0123456789ABCDEF";
            serialLogQueueChar('<');
            serialLogQueueChar(hex[(ch >> 4) & 0x0FU]);
            serialLogQueueChar(hex[ch & 0x0FU]);
            serialLogQueueChar('>');
        }
    }

    if(length == 0U || data[length - 1U] != '\n')
        serialLogQueueChar('\n');
}

static void serialLogFlush(bool force)
{
    char chunk[SERIAL_LOG_WRITE_MAX];
    UINT written = 0U;
    uint16_t count = 0U;
    FRESULT result;

    if(!serialLogFileOpen || !serialLogReady)
        return;

    if(!force)
    {
        u32 now = OS_GetTime();
        if(parseAckConnectionFresh(100U) && !parseAckMachineIdle(100U))
            return;
        if((u32)(now - serialLogLastFlushTime) < SERIAL_LOG_FLUSH_INTERVAL_TICKS)
            return;
        serialLogLastFlushTime = now;
    }

    while(serialLogTail != serialLogHead
          && count < SERIAL_LOG_WRITE_MAX)
    {
        chunk[count++] = serialLogQueue[serialLogTail];
        serialLogTail = serialLogNext(serialLogTail);
    }

    if(count == 0U)
    {
        if(serialLogDirty
           && (force || (u32)(OS_GetTime() - serialLogLastSyncTime) >= SERIAL_LOG_SYNC_INTERVAL_TICKS))
        {
            if(f_sync(&serialLogFile) != FR_OK)
            {
                serialLogReady = false;
                (void)f_close(&serialLogFile);
                serialLogFileOpen = false;
                return;
            }
            serialLogLastSyncTime = OS_GetTime();
            serialLogDirty = false;
        }
        return;
    }

    result = f_write(&serialLogFile, chunk, count, &written);
    if(result != FR_OK || written != count)
    {
        serialLogReady = false;
        (void)f_close(&serialLogFile);
        serialLogFileOpen = false;
        return;
    }

    serialLogDirty = true;
    if(force || (u32)(OS_GetTime() - serialLogLastSyncTime) >= SERIAL_LOG_SYNC_INTERVAL_TICKS)
    {
        if(f_sync(&serialLogFile) != FR_OK)
        {
            serialLogReady = false;
            (void)f_close(&serialLogFile);
            serialLogFileOpen = false;
            return;
        }
        serialLogLastSyncTime = OS_GetTime();
        serialLogDirty = false;
    }

    if(serialLogDropped != 0U)
    {
        char warning[64];
        const uint32_t dropped = serialLogDropped;
        serialLogDropped = 0U;
        (void)snprintf(warning, sizeof(warning),
                       "[LOGGER] BUFFER DROPPED %lu CHARS\n",
                       (unsigned long)dropped);
        serialLogQueueText(warning);
    }
}

void serialLogTask(void)
{
    serialLogFlush(false);
    serialJobLogFlush(false);
}
