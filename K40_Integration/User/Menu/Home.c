#include "Home.h"
#include "includes.h"
#include "GrblComm.h"
#include "parseACK.h"
#include "touch_process.h"

#define HOME_DISPLAY_REFRESH 25U

static bool homeGrblHalConfigEnabled(void)
{
    int homingEnable = 0;
    if(strcmp(parseAckControllerName(), "grblHAL") != 0)
        return true;
    return parseAckGetGrblHalHomingSetting(22U, &homingEnable)
        && homingEnable == 3;
}

static bool homeGrblHalXYCycleEnabled(void)
{
    int firstHomingPass = 0;
    if(strcmp(parseAckControllerName(), "grblHAL") != 0)
        return true;
    return homeGrblHalConfigEnabled()
        && parseAckGetGrblHalHomingSetting(44U, &firstHomingPass)
        && firstHomingPass == 3;
}

/* Native 480x320 touch areas, aligned with 01_HOME.bmp. */
static const K40_GUI_RECT homeTouchRect[] = {
    {215, 49, 342, 124},  /* HOME X  */
    {348, 49, 475, 124},  /* HOME Y  */
    {215, 137, 342, 212}, /* HOME XY */
    {348, 137, 475, 212}, /* HOME Z  */
    {359, 226, 475, 285}, /* EXIT    */
    {390, 0, 478, 42}     /* SETUP   */
};

void menuHome(void)
{
    u16 key;
    u32 lastDisplayRefresh;

    if(!homeGrblHalConfigEnabled())
    {
        if(infoMenu.cur > 0U)
            infoMenu.cur--;
        return;
    }

    TSC_ReDrawTouchItem = K40_ExitButton_TouchCallback;
    HOMEPAGE_ReadDisplay();
    K40_ExitButton_Init(4U, 359U, 226U);

    /* Reuse the same MPos and controller-status drawing as MAIN PAGE. */
    MAINPAGE_DrawMPos(true, true);
    MAINPAGE_DrawStatus(true, true);
    lastDisplayRefresh = OS_GetTime();

    while(infoMenu.menu[infoMenu.cur] == menuHome)
    {
        key = KEY_GetValue((u8)(sizeof(homeTouchRect) / sizeof(homeTouchRect[0])),
                            homeTouchRect);
        switch(key)
        {
            case 0:
                if(homeGrblHalConfigEnabled()
                   && parseAckConnectionFresh(50U)
                   && parseAckMachineIdle(50U)
                   && !GrblComm_IsBusy())
                {
                    parseAckHomingBegin('X');
                    if(!GrblComm_QueueFormatted("$HX\n"))
                        parseAckInvalidateHoming();
                }
                break;

            case 1:
                if(homeGrblHalConfigEnabled()
                   && parseAckConnectionFresh(50U)
                   && parseAckMachineIdle(50U)
                   && !GrblComm_IsBusy())
                {
                    parseAckHomingBegin('Y');
                    if(!GrblComm_QueueFormatted("$HY\n"))
                        parseAckInvalidateHoming();
                }
                break;

            case 2:
                if(homeGrblHalXYCycleEnabled()
                   && parseAckConnectionFresh(50U)
                   && parseAckMachineIdle(50U)
                   && !GrblComm_IsBusy())
                {
                    parseAckHomingBeginXY();
                    /* FluidNC uses an axis-selective $H=XY command. grblHAL
                     * executes its configured homing passes with plain $H;
                     * the boot check verifies that those passes contain XY
                     * only, so Z cannot be homed by this button. */
                    if(strcmp(parseAckControllerName(), "grblHAL") == 0)
                    {
                        if(!GrblComm_QueueFormatted("$H\n"))
                            parseAckInvalidateHoming();
                    }
                    else
                    {
                        if(!GrblComm_QueueFormatted("$H=XY\n"))
                            parseAckInvalidateHoming();
                    }
                }
                break;

            case 3:
                if(homeGrblHalConfigEnabled()
                   && parseAckConnectionFresh(50U)
                   && parseAckMachineIdle(50U)
                   && !GrblComm_IsBusy())
                {
                    parseAckHomingBegin('Z');
                    if(!GrblComm_QueueFormatted("$HZ\n"))
                        parseAckInvalidateHoming();
                }
                break;

            case 4: /* Exit after the 500 ms release feedback. */ break;
            case 5: infoMenu.menu[++infoMenu.cur] = menuSettings; break;
            default: break;
        }

        if((u32)(OS_GetTime() - lastDisplayRefresh) >= HOME_DISPLAY_REFRESH)
        {
            MAINPAGE_DrawMPos(false, true);
            MAINPAGE_DrawStatus(false, true);
            lastDisplayRefresh = OS_GetTime();
        }

        if(K40_ExitButton_ShouldExit())
            infoMenu.cur--;

        loopProcess();
    }
}
