#include "AirFume.h"
#include "includes.h"
#include "touch_process.h"

/* Native 480x320 touch map, aligned to 04_AIR.bmp. */
static const K40_GUI_RECT airFumeTouchRect[] = {
    {10, 109, 154, 212}, /* AIR ASSIST */
    {161, 107, 320, 214},/* STOP ALL - wider center button */
    {325, 109, 470, 212},/* EXHAUST */
    {359, 226, 475, 285},/* EXIT */
    {390, 0, 478, 42}    /* SETUP */
};

static bool airFumeAirOn = false;
static bool airFumeExhaustOn = false;

#define AIRFUME_STATUS_MAX_AGE       100U
#define AIRFUME_STATUS_BACKGROUND    3U
#define AIRFUME_REFRESH_INTERVAL     100U /* 1 second at 10 ms OS tick */
#define AIRFUME_QUERY_TIMEOUT        200U /* Recover if $G/[GC] is not received */

static bool airFumeQueryPending = false;
static u32 airFumeQueryGeneration = 0;
static u32 airFumeLastQueryTime = 0;

static void airFumeDraw(bool airOn, bool exhaustOn)
{
    CUSTOM_DrawBitmap(10, 109, 144, 103,
        airOn ? AIRFUME_AIR_ON_ADDR : AIRFUME_AIR_OFF_ADDR);

    CUSTOM_DrawBitmap(161, 107, 159, 107,
        (airOn || exhaustOn) ? AIRFUME_STOP_ON_ADDR : AIRFUME_STOP_OFF_ADDR);

    CUSTOM_DrawBitmap(325, 109, 145, 103,
        exhaustOn ? AIRFUME_EXHAUST_ON_ADDR : AIRFUME_EXHAUST_OFF_ADDR);
}

/* Queue an optional reset, the requested coolant state, then $G. */
static bool airFumeQueueAndRefresh(const char *command,
                                   const char *restoreCommand)
{
    u32 generation;
    const char *sequence[3];
    uint8_t sequenceLength = 0U;

    if(!parseAckConnectionFresh(AIRFUME_STATUS_MAX_AGE)
       || airFumeQueryPending)
        return false;

    generation = parseAckCoolantStateGeneration();

    sequence[sequenceLength++] = command;
    if(restoreCommand != NULL)
        sequence[sequenceLength++] = restoreCommand;
    sequence[sequenceLength++] = "$G\n";

    if(!GrblComm_QueueSequence(sequence, sequenceLength))
        return false;

    airFumeQueryGeneration = generation;
    airFumeQueryPending = true;
    airFumeLastQueryTime = OS_GetTime();
    return true;
}

/*
 * The realtime status report does not contain the modal M7/M8/M9 state.
 * Poll $G periodically while this scene is open so changes made outside
 * the TFT (or by another sender) are reflected without leaving the scene.
 */
static void airFumeSchedulePeriodicRefresh(void)
{
    u32 now = OS_GetTime();

    if(airFumeQueryPending
       || !parseAckConnectionFresh(AIRFUME_STATUS_MAX_AGE))
        return;

    if((u32)(now - airFumeLastQueryTime) < AIRFUME_REFRESH_INTERVAL)
        return;

    airFumeQueryGeneration = parseAckCoolantStateGeneration();

    if(GrblComm_QueueFormatted("$G\n"))
    {
        airFumeQueryPending = true;
        airFumeLastQueryTime = now;
    }
}

static void airFumeUpdateFromController(void)
{
    bool reportedAirOn;
    bool reportedExhaustOn;
    u32 now = OS_GetTime();

    if(!airFumeQueryPending)
        return;

    if(parseAckConnectionFresh(AIRFUME_STATUS_MAX_AGE) &&
       parseAckGetCoolantStateSince(airFumeQueryGeneration,
                                    &reportedAirOn,
                                    &reportedExhaustOn))
    {
        airFumeAirOn = reportedAirOn;
        airFumeExhaustOn = reportedExhaustOn;
        airFumeQueryPending = false;
        airFumeDraw(airFumeAirOn, airFumeExhaustOn);
        return;
    }

    /* Never leave the accessory screen locked forever on a missing $G/[GC] reply. */
    if((u32)(now - airFumeLastQueryTime) >= AIRFUME_QUERY_TIMEOUT)
    {
        airFumeQueryPending = false;
        /* Permit an immediate retry from the periodic refresh scheduler. */
        airFumeLastQueryTime = now - AIRFUME_REFRESH_INTERVAL;
    }
}

void menuAirFume(void)
{
    u16 key;

    TSC_ReDrawTouchItem = K40_ExitButton_TouchCallback;
    AIRPAGE_ReadDisplay();
    K40_ExitButton_Init(3U, 359U, 226U);

    /* Restore the shared connection and controller status fascia. */
    MAINPAGE_DrawStatus(true, AIRFUME_STATUS_BACKGROUND);

    /* Always synchronize the accessory icons from the live controller. */
    airFumeQueryPending = false;
    if(parseAckConnectionFresh(AIRFUME_STATUS_MAX_AGE))
    {
        airFumeQueryGeneration = parseAckCoolantStateGeneration();
        if(GrblComm_QueueFormatted("$G\n"))
        {
            airFumeQueryPending = true;
            airFumeLastQueryTime = OS_GetTime();
        }
    }

    airFumeDraw(airFumeAirOn, airFumeExhaustOn);

    while(infoMenu.menu[infoMenu.cur] == menuAirFume)
    {
        key = KEY_GetValue(
            (u8)(sizeof(airFumeTouchRect) / sizeof(airFumeTouchRect[0])),
            airFumeTouchRect);

        switch(key)
        {
            case 0: /* AIR ASSIST */
                if(!airFumeQueryPending)
                {
                    if(!airFumeAirOn)
                    {
                        (void)airFumeQueueAndRefresh("M7\n", NULL);
                    }
                    else if(airFumeExhaustOn)
                    {
                        /* M7/M8 can be latched independently: clear both,
                         * then restore only Exhaust to switch Air off. */
                        (void)airFumeQueueAndRefresh("M9\n", "M8\n");
                    }
                    else
                    {
                        (void)airFumeQueueAndRefresh("M9\n", NULL);
                    }
                }
                break;

            case 1: /* STOP ALL */
                if(!airFumeQueryPending)
                    (void)airFumeQueueAndRefresh("M9\n", NULL);
                break;

            case 2: /* EXHAUST */
                if(!airFumeQueryPending)
                {
                    if(!airFumeExhaustOn)
                    {
                        (void)airFumeQueueAndRefresh("M8\n", NULL);
                    }
                    else if(airFumeAirOn)
                    {
                        /* Clear both, then restore only Air Assist. */
                        (void)airFumeQueueAndRefresh("M9\n", "M7\n");
                    }
                    else
                    {
                        (void)airFumeQueueAndRefresh("M9\n", NULL);
                    }
                }
                break;

            case 3: /* Exit after the 500 ms release feedback. */
                break;

            case 4:
                infoMenu.menu[++infoMenu.cur] = menuSettings;
                break;

            default:
                break;
        }

        loopProcess();

        /* Keep both common status fascia regions live on this scene. */
        MAINPAGE_DrawStatus(false, AIRFUME_STATUS_BACKGROUND);
        airFumeUpdateFromController();
        airFumeSchedulePeriodicRefresh();

        if(K40_ExitButton_ShouldExit())
        {
            airFumeQueryPending = false;
            infoMenu.cur--;
        }
    }

    /* A queued $G may finish after leaving; the next entry starts a fresh sync. */
    airFumeQueryPending = false;
}
