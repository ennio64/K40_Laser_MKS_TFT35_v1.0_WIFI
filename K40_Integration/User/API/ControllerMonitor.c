#include "ControllerMonitor.h"
#include "parseACK.h"
#include "GrblComm.h"

#define CONTROLLER_POLL_INTERVAL   25U
#define CONTROLLER_STATUS_TIMEOUT 100U
#define AXIS_TRAVEL_QUERY_TIMEOUT 300U

static u32 lastPollTime;
static bool monitorStarted;
static bool monitorWasConnected;
static u8 bootSettingsQueryIndex;
static bool bootSettingsQueryPending;
static u32 bootSettingsQueryStartedAt;
static u32 bootSettingsQueryRetryAt;
static uint32_t bootSettingsResponseGeneration;

static void ControllerMonitor_ResetBootQuery(void)
{
    bootSettingsQueryIndex = 0U;
    bootSettingsQueryPending = false;
    bootSettingsQueryStartedAt = 0U;
    bootSettingsQueryRetryAt = 0U;
    bootSettingsResponseGeneration = GrblComm_ResponseGeneration();
    /* $110-$112 are session-lifetime boot caches: reconnect resets only the
     * query cursor. ControllerMonitor_QueryBootSettings skips valid values. */
}

/* Reset every static field. Called once from Hardware_Config() after
 * GrblComm_Init(), so the first ControllerMonitor_Task() pass starts from a
 * fully defined state instead of relying on BSS zero-initialization. */
void ControllerMonitor_Init(void)
{
    lastPollTime = 0U;
    monitorStarted = false;
    monitorWasConnected = false;
    bootSettingsQueryIndex = 0U;
    bootSettingsQueryPending = false;
    bootSettingsQueryStartedAt = 0U;
    bootSettingsQueryRetryAt = 0U;
    /* GrblComm_Init() has just reset responseGeneration to 0; capture it now
     * so the first axis query is correlated against the right baseline. */
    bootSettingsResponseGeneration = GrblComm_ResponseGeneration();
}

/* Explicit retry used by the startup diagnostic screen. Do not disturb an
 * active command: the next task pass will restart at the first missing item. */
void ControllerMonitor_RetryBootSettings(void)
{
    if(GrblComm_IsBusy())
        return;

    bootSettingsQueryIndex = 0U;
    bootSettingsQueryPending = false;
    bootSettingsQueryStartedAt = 0U;
    bootSettingsQueryRetryAt = 0U;
    bootSettingsResponseGeneration = GrblComm_ResponseGeneration();
}

static bool ControllerMonitor_BootSettingValid(u8 index)
{
    static const char axes[6] = {'X', 'Y', 'Z', 'X', 'Y', 'Z'};
    if(index < 3U)
        return parseAckAxisFeedRateValid(axes[index]);
    if(index < 6U)
        return parseAckAxisTravelValid(axes[index - 3U]);
    if(index == 6U)
        return parseAckLaserMaxPowerValid();
    if(index == 7U)
        return parseAckLaserModeValid();
    if(index == 8U)
        return parseAckControllerFirmwareVersionValid();
    /* Only the XYZ homing settings are queried. $47 is intentionally absent
     * from both the query list and the settings cache. */
    if(index >= 9U && index <= 12U)
    {
        static const unsigned settings[4] = {22U, 44U, 45U, 46U};
        int value;
        return parseAckGetGrblHalHomingSetting(settings[index - 9U], &value);
    }
    return false;
}

/* Query all machine configuration needed by Settings, Material Test and JOB.
 * These are session-lifetime caches: reconnect restarts only the cursor and
 * skips every value already received during this TFT power session. */
static void ControllerMonitor_QueryBootSettings(bool connected, u32 now)
{
    static const char *const query[13] = {
        "$110\n", "$111\n", "$112\n",
        "$130\n", "$131\n", "$132\n",
        "$30\n", "$32\n", "$I\n",
        "$22\n", "$44\n", "$45\n", "$46\n"
    };
    u8 queryLimit = 9U;
    if(strcmp(parseAckControllerName(), "grblHAL") == 0)
        queryLimit = 13U;
    if(!connected || !parseAckMachineIdle(CONTROLLER_STATUS_TIMEOUT))
        return;

    if(!bootSettingsQueryPending)
    {
        while(bootSettingsQueryIndex < queryLimit
              && ControllerMonitor_BootSettingValid(bootSettingsQueryIndex))
            bootSettingsQueryIndex++;
    }

    if(bootSettingsQueryIndex >= queryLimit)
        return;

    if(bootSettingsQueryPending)
    {
        uint32_t generation = GrblComm_ResponseGeneration();
        if(generation != bootSettingsResponseGeneration)
        {
            if(GrblComm_LastResponseOk()
               && ControllerMonitor_BootSettingValid(bootSettingsQueryIndex))
                bootSettingsQueryIndex++;
            else
                bootSettingsQueryRetryAt = now + CONTROLLER_STATUS_TIMEOUT;
            bootSettingsQueryPending = false;
        }
        else if((u32)(now - bootSettingsQueryStartedAt) >= AXIS_TRAVEL_QUERY_TIMEOUT)
        {
            bootSettingsQueryPending = false;
            bootSettingsQueryRetryAt = now + CONTROLLER_STATUS_TIMEOUT;
        }
        else
            return;
    }

    if((s32)(now - bootSettingsQueryRetryAt) < 0)
        return;
    if(bootSettingsQueryIndex >= queryLimit || GrblComm_IsBusy())
        return;

    bootSettingsResponseGeneration = GrblComm_ResponseGeneration();
    if(GrblComm_QueueFormatted("%s", query[bootSettingsQueryIndex]))
    {
        bootSettingsQueryPending = true;
        bootSettingsQueryStartedAt = now;
    }
}

void ControllerMonitor_Task(void)
{
    const u32 now = OS_GetTime();
    bool connected = parseAckConnectionFresh(CONTROLLER_STATUS_TIMEOUT);

    /* Do not declare a disconnect while unread bytes remain in the UART ring;
     * the next complete status line may already be buffered. */
    if(!connected && monitorWasConnected && infoHost.rx_ok)
        connected = true;

    if(monitorWasConnected != connected)
    {
        /* Reset query progress; retain all boot-cached machine settings. */
        ControllerMonitor_ResetBootQuery();
        if(!connected && monitorWasConnected)
        {
            /* A lost session invalidates queued/in-flight work as well as
             * machine caches; stale motion must not execute after reconnect. */
            GrblComm_ResetSession();
        }
    }

    monitorWasConnected = connected;
    infoHost.connected = connected;
    ControllerMonitor_QueryBootSettings(connected, now);

    if(!monitorStarted)
    {
        monitorStarted = true;
        lastPollTime = now - CONTROLLER_POLL_INTERVAL;
    }

    if((u32)(now - lastPollTime) < CONTROLLER_POLL_INTERVAL)
        return;
    lastPollTime = now;

    if(infoHost.rx_ok)
        return;

    /* Status query is realtime: no ACK and no normal queue occupancy.
     * The poll is intentionally unconditional on infoHost.connected: it is
     * what brings the connection up in the first place at boot. */
    (void)GrblComm_SendRealtime((uint8_t)'?');
}