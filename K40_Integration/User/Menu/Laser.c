
#include "Laser.h"
#include "includes.h"
#include "parseACK.h"
#include "touch_process.h"

#include <string.h>
#include <stdbool.h>
#include <stdint.h>

#define LASER_HOLD_TICKS          200U
#define LASER_COOLDOWN_TICKS      500U
#define LASER_STATUS_MAX_AGE      100U
#define LASER_DISPLAY_REFRESH     25U

/* ---------------------------------------------------------
 * Controller status values
 * --------------------------------------------------------- */

enum {
    LASER_STATUS_IDLE = 0,
    LASER_STATUS_RUN,
    LASER_STATUS_JOG,
    LASER_STATUS_HOLD,
    LASER_STATUS_ALARM,
    LASER_STATUS_DOOR,
    LASER_STATUS_HOMING,
    LASER_STATUS_CHECK,
    LASER_STATUS_SLEEP,
    LASER_STATUS_UNKNOWN = 0xFF
};

/* ---------------------------------------------------------
 * Touch rectangles
 * --------------------------------------------------------- */

static const K40_GUI_RECT laserTouchRect[] = {
    {12, 88, 86, 134},     /* 5% */
    {85, 88, 159, 134},    /* 10% */
    {158, 88, 232, 134},   /* 15% */
    {248, 88, 322, 134},   /* 0.1 s */
    {321, 88, 395, 134},   /* 0.5 s */
    {394, 88, 468, 134},   /* 1.0 s */
    {128, 147, 352, 239},  /* FIRE */
    {360, 227, 477, 292},  /* EXIT */
    {390, 0, 478, 42}      /* SETUP */
};

/* ---------------------------------------------------------
 * Touch redraw callback
 * --------------------------------------------------------- */

/* ---------------------------------------------------------
 * Bitmap addresses
 * --------------------------------------------------------- */

static const u32 laserPowerOffAddr[3] = {
    TESTLASER_POWER_5_OFF_ADDR,
    TESTLASER_POWER_10_OFF_ADDR,
    TESTLASER_POWER_15_OFF_ADDR
};

static const u32 laserPowerOnAddr[3] = {
    TESTLASER_POWER_5_ON_ADDR,
    TESTLASER_POWER_10_ON_ADDR,
    TESTLASER_POWER_15_ON_ADDR
};

static const u32 laserTimeOffAddr[3] = {
    TESTLASER_TIME_01_OFF_ADDR,
    TESTLASER_TIME_05_OFF_ADDR,
    TESTLASER_TIME_10_OFF_ADDR
};

static const u32 laserTimeOnAddr[3] = {
    TESTLASER_TIME_01_ON_ADDR,
    TESTLASER_TIME_05_ON_ADDR,
    TESTLASER_TIME_10_ON_ADDR
};

/* ---------------------------------------------------------
 * Laser state
 * --------------------------------------------------------- */

static int8_t laserPowerSelected = -1;
static int8_t laserTimeSelected = -1;

static bool laserFirePressActive = false;
static bool laserFireTriggered = false;
static bool laserMustRelease = false;
static bool laserCooldownActive = false;

static u32 laserFirePressStart = 0;
static u32 laserCooldownStart = 0;

static u16 laserCooldownTicks = LASER_COOLDOWN_TICKS;

/* ---------------------------------------------------------
 * Selection status
 * --------------------------------------------------------- */

static bool laserReady(void)
{
    return laserPowerSelected >= 0
        && laserTimeSelected >= 0;
}

/* ---------------------------------------------------------
 * Draw power and time selectors
 * --------------------------------------------------------- */

static void laserDrawSelectors(void)
{
    const u16 x[3] = {12, 85, 158};
    const u16 tx[3] = {248, 321, 394};

    for(u8 i = 0; i < 3; i++)
    {
        CUSTOM_DrawBitmap(
            x[i],
            88,
            74,
            46,
            laserPowerSelected == (int8_t)i
                ? laserPowerOnAddr[i]
                : laserPowerOffAddr[i]
        );

        CUSTOM_DrawBitmap(
            tx[i],
            88,
            74,
            46,
            laserTimeSelected == (int8_t)i
                ? laserTimeOnAddr[i]
                : laserTimeOffAddr[i]
        );
    }
}

/* ---------------------------------------------------------
 * Draw FIRE button
 *
 * 0 = OFF
 * 1 = READY
 * 2 = RED / HOLD
 * --------------------------------------------------------- */

static void laserDrawFire(u8 state)
{
    u32 address = TESTLASER_FIRE_OFF_ADDR;

    if(state == 1U)
        address = TESTLASER_FIRE_ON_ADDR;
    else if(state == 2U)
        address = TESTLASER_FIRE_RED_ADDR;

    CUSTOM_DrawBitmap(
        128,
        147,
        224,
        92,
        address
    );
}

static void laserRefreshFire(void)
{
    if(laserCooldownActive || laserMustRelease)
    {
        laserDrawFire(0);
    }
    else if(laserFirePressActive)
    {
        laserDrawFire(2);
    }
    else
    {
        laserDrawFire(laserReady() ? 1U : 0U);
    }
}

/* ---------------------------------------------------------
 * Controller status mapping
 * --------------------------------------------------------- */

static u8 laserControllerStatus(const char *state)
{
    if(strcmp(state, "Idle") == 0)
        return LASER_STATUS_IDLE;

    if(strcmp(state, "Run") == 0)
        return LASER_STATUS_RUN;

    if(strcmp(state, "Jog") == 0)
        return LASER_STATUS_JOG;

    if(strcmp(state, "Hold") == 0)
        return LASER_STATUS_HOLD;

    if(strcmp(state, "Alarm") == 0)
        return LASER_STATUS_ALARM;

    if(strcmp(state, "Door") == 0)
        return LASER_STATUS_DOOR;

    if(strcmp(state, "Home") == 0)
        return LASER_STATUS_HOMING;

    if(strcmp(state, "Homing") == 0)
        return LASER_STATUS_HOMING;

    if(strcmp(state, "Check") == 0)
        return LASER_STATUS_CHECK;

    if(strcmp(state, "Sleep") == 0)
        return LASER_STATUS_SLEEP;

    return LASER_STATUS_UNKNOWN;
}

/* ---------------------------------------------------------
 * Draw common connection and controller status
 * Same behavior and coordinates as JOG.
 * --------------------------------------------------------- */

static void laserDrawStatus(bool forceRedraw)
{
    bool connected =
        parseAckConnectionFresh(LASER_STATUS_MAX_AGE);

    u8 connectionState = connected ? 0 : 1;

    u8 controllerState = connected
        ? laserControllerStatus(parseAckMachineState())
        : LASER_STATUS_UNKNOWN;

    static u8 oldConnection = 0xFF;
    static u8 oldController = 0xFE;

    /* Upper fascia: Statusconnections */
    if(forceRedraw || oldConnection != connectionState)
    {
        MAINPAGE_DrawConnectionStatus(connectionState);
        oldConnection = connectionState;
    }

    /* Lower fascia: Status Controller */
    if(forceRedraw || oldController != controllerState)
    {
        if(controllerState == LASER_STATUS_UNKNOWN)
        {
            TESTLASERPAGE_RestoreRect(32, 297, 358, 18);
        }
        else
        {
            MAINPAGE_DrawBottomStatus(controllerState);
        }

        oldController = controllerState;
    }
}

/* ---------------------------------------------------------
 * Send laser pulse
 *
 * S scale = 1000:
 * 5%  = S50
 * 10% = S100
 * 15% = S150
 *
 * G4 dwell is executed by the controller.
 * M5 follows the dwell in the same UART burst.
 * --------------------------------------------------------- */

static bool laserSendPulse(void)
{
    static const char *powerCommand[3] = {
        "M3 S50\n",
        "M3 S100\n",
        "M3 S150\n"
    };

    static const char *timeCommand[3] = {
        "G4 P0.1\n",
        "G4 P0.5\n",
        "G4 P1.0\n"
    };

    const char *const sequence[3] = {
        powerCommand[(u8)laserPowerSelected],
        timeCommand[(u8)laserTimeSelected],
        "M5\n"
    };

    if(!laserReady()
       || !infoHost.connected
       || GrblComm_IsBusy()
       || infoHost.rx_ok
       || !parseAckConnectionFresh(LASER_STATUS_MAX_AGE)
       || !parseAckMachineIdle(LASER_STATUS_MAX_AGE))
    {
        return false;
    }

    /* Each line receives its own terminal response. The group is reserved
     * atomically so unrelated G-code cannot interleave the laser pulse. */
    return GrblComm_QueueSequence(sequence, 3U);
}

/* ---------------------------------------------------------
 * TEST LASER menu
 * --------------------------------------------------------- */

void menuLaser(void)
{
    u16 key;
    bool pressed;

    u32 lastStatusRefresh;

    /* Reset scene selections and FIRE state on entry. */
    laserPowerSelected = -1;
    laserTimeSelected = -1;

    laserFirePressActive = false;
    laserFireTriggered = false;
    laserMustRelease = false;
    laserCooldownActive = false;

    laserCooldownTicks = LASER_COOLDOWN_TICKS;

    TSC_ReDrawTouchItem = K40_ExitButton_TouchCallback;

    /* Draw background and initial controls. */
    TESTLASERPAGE_ReadDisplay();
    K40_ExitButton_Init(7U, 360U, 227U);

    laserDrawSelectors();
    laserDrawFire(0);

    /* Initial forced redraw of both common status areas. */
    laserDrawStatus(true);

    lastStatusRefresh = OS_GetTime();

    while(infoMenu.menu[infoMenu.cur] == menuLaser)
    {
        key = KEY_GetTouchState(
            (u8)(sizeof(laserTouchRect)
                / sizeof(laserTouchRect[0])),
            laserTouchRect,
            &pressed
        );

        /* -------------------------------------------------
         * FIRE button
         * ------------------------------------------------- */

        if(key == 6U)
        {
            if(pressed)
            {
                /* Touch during cooldown requires a fresh release. */
                if(laserCooldownActive)
                    laserMustRelease = true;

                if(!laserMustRelease
                   && !laserCooldownActive
                   && !laserFireTriggered
                   && laserReady())
                {
                    if(!laserFirePressActive)
                    {
                        laserFirePressActive = true;
                        laserFirePressStart = OS_GetTime();

                        laserRefreshFire();
                    }

                    /* Two-second continuous press. */
                    if((u32)(OS_GetTime() - laserFirePressStart)
                       >= LASER_HOLD_TICKS)
                    {
                        laserFireTriggered = true;
                        laserMustRelease = true;
                        laserFirePressActive = false;

                        if(laserSendPulse())
                        {
                            static const u16 durationTicks[3] = {
                                10U, 50U, 100U
                            };

                            laserCooldownActive = true;
                            laserCooldownStart = OS_GetTime();

                            laserCooldownTicks =
                                LASER_COOLDOWN_TICKS
                                + durationTicks[
                                    (u8)laserTimeSelected
                                ];
                        }
                        else
                        {
                            /*
                             * No pulse is sent unless the controller
                             * is idle and the connection report is fresh.
                             */
                            laserCooldownActive = false;
                            laserMustRelease = true;
                        }

                        laserRefreshFire();
                    }
                }
            }
            else
            {
                laserFirePressActive = false;
                laserFireTriggered = false;
                laserMustRelease = false;

                laserRefreshFire();
            }
        }

        /* -------------------------------------------------
         * Other buttons: process on release
         * ------------------------------------------------- */

        else if(key != IDLE_TOUCH && !pressed)
        {
            /* Power selection: mutually exclusive. */
            if(key <= 2U
               && !laserCooldownActive
               && !laserMustRelease)
            {
                laserPowerSelected = (int8_t)key;

                laserDrawSelectors();
                laserRefreshFire();
            }

            /* Time selection: mutually exclusive. */
            else if(key >= 3U && key <= 5U
                    && !laserCooldownActive
                    && !laserMustRelease)
            {
                laserTimeSelected = (int8_t)(key - 3U);

                laserDrawSelectors();
                laserRefreshFire();
            }

            /* EXIT */
            else if(key == 7U)
            {
                /* Exit is deferred until 500 ms after release. */
            }

            /* SETUP */
            else if(key == 8U)
            {
                infoMenu.menu[++infoMenu.cur] = menuSettings;
            }
        }

        /* -------------------------------------------------
         * Cooldown management
         * ------------------------------------------------- */

        if(laserCooldownActive
           && (u32)(OS_GetTime() - laserCooldownStart)
              >= laserCooldownTicks)
        {
            laserCooldownActive = false;
            laserRefreshFire();
        }

        /* -------------------------------------------------
         * Common status refresh: every 250 ms
         * ------------------------------------------------- */

        if((u32)(OS_GetTime() - lastStatusRefresh)
           >= LASER_DISPLAY_REFRESH)
        {
            laserDrawStatus(false);
            lastStatusRefresh = OS_GetTime();
        }

        if(K40_ExitButton_ShouldExit())
            infoMenu.cur--;

        loopProcess();
    }
}
