#include "Origin.h"
#include "includes.h"
#include "GrblComm.h"
#include "touch_process.h"

#define ORIGIN_DISPLAY_REFRESH 25U
#define ORIGIN_BACKGROUND 2U

/* Native 480x320 touch areas, aligned with 03_ORIGIN.bmp. */
static const K40_GUI_RECT originTouchRect[] = {
    {215, 49, 342, 124},  /* ZERO X */
    {348, 49, 475, 124},  /* ZERO Y */
    {215, 137, 342, 212}, /* ZERO XY */
    {348, 137, 475, 212}, /* ZERO Z */
    {359, 226, 475, 285}, /* EXIT */
    {390, 0, 478, 42}     /* SETUP */
};

void menuOrigin(void)
{
    u16 key;
    u32 lastDisplayRefresh;

    TSC_ReDrawTouchItem = K40_ExitButton_TouchCallback;
    ORIGINPAGE_ReadDisplay();
    K40_ExitButton_Init(4U, 359U, 226U);

    /* Reuse the common live MPos and controller-status renderer. */
    MAINPAGE_DrawMPos(true, ORIGIN_BACKGROUND);
    MAINPAGE_DrawWPos(true);
    MAINPAGE_DrawStatus(true, ORIGIN_BACKGROUND);
    lastDisplayRefresh = OS_GetTime();

    while(infoMenu.menu[infoMenu.cur] == menuOrigin)
    {
        key = KEY_GetValue((u8)(sizeof(originTouchRect) / sizeof(originTouchRect[0])),
                            originTouchRect);

        switch(key)
        {
            case 0: GrblComm_QueueFormatted("G92 X0\n"); break;
            case 1: GrblComm_QueueFormatted("G92 Y0\n"); break;
            case 2: GrblComm_QueueFormatted("G92 X0 Y0\n"); break;
            case 3: GrblComm_QueueFormatted("G92 Z0\n"); break;
            case 4: /* Exit after the 500 ms release feedback. */ break;
            case 5: infoMenu.menu[++infoMenu.cur] = menuSettings; break;
            default: break;
        }

        if((u32)(OS_GetTime() - lastDisplayRefresh) >= ORIGIN_DISPLAY_REFRESH)
        {
            MAINPAGE_DrawMPos(false, ORIGIN_BACKGROUND);
            MAINPAGE_DrawWPos(false);
            MAINPAGE_DrawStatus(false, ORIGIN_BACKGROUND);
            lastDisplayRefresh = OS_GetTime();
        }

        if(K40_ExitButton_ShouldExit())
            infoMenu.cur--;

        loopProcess();
    }
}
