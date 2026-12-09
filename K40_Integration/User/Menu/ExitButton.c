#include "ExitButton.h"
#include "includes.h"
#include <stdbool.h>
#include <stdint.h>

static uint8_t exitKey = 0xFFU;
static uint32_t exitNormalAsset = JOG_ADDR_BUTTON_EXIT_BLUE;
static uint32_t exitPressedAsset = JOG_ADDR_BUTTON_EXIT_YELLOW;
static uint16_t exitNormalX = 0U;
static uint16_t exitNormalY = 0U;
static uint16_t exitNormalWidth = 115U;
static uint16_t exitNormalHeight = 59U;
static uint16_t exitPressedDrawX = 0U;
static uint16_t exitPressedDrawY = 0U;
static uint16_t exitPressedDrawWidth = 115U;
static uint16_t exitPressedDrawHeight = 59U;
static bool exitPressed = false;
static bool exitDisabled = false;
static bool exitPending = false;
static uint32_t exitReleaseAt = 0U;

static void exitButtonConfigure(uint8_t key, uint32_t normalAsset,
                                uint16_t normalX, uint16_t normalY,
                                uint16_t normalWidth, uint16_t normalHeight,
                                uint32_t pressedAsset,
                                uint16_t pressedDrawX, uint16_t pressedDrawY,
                                uint16_t pressedDrawWidth, uint16_t pressedDrawHeight)
{
    exitKey = key;
    exitNormalAsset = normalAsset;
    exitNormalX = normalX;
    exitNormalY = normalY;
    exitNormalWidth = normalWidth;
    exitNormalHeight = normalHeight;
    exitPressedAsset = pressedAsset;
    exitPressedDrawX = pressedDrawX;
    exitPressedDrawY = pressedDrawY;
    exitPressedDrawWidth = pressedDrawWidth;
    exitPressedDrawHeight = pressedDrawHeight;
    exitPressed = false;
    exitDisabled = false;
    exitPending = false;
    exitReleaseAt = 0U;

    /* A zero normal asset means the default state is already present in the
     * scene's background bitmap, so do not repaint it. */
    if(exitNormalAsset != 0U)
        CUSTOM_DrawBitmap(exitNormalX, exitNormalY,
                          exitNormalWidth, exitNormalHeight,
                          exitNormalAsset);
}

void K40_ExitButton_Init(uint8_t key, uint16_t x, uint16_t y)
{
    /* Keep the native 115x38 EXIT artwork on the same baseline as the
     * 130x38 BACK button in Lens Setup (Y=249). The original touch rectangle
     * remains 115x59 and is managed separately by each scene. */
    (void)y;
    exitButtonConfigure(key,
                        JOG_ADDR_BUTTON_EXIT_BLUE, x, 249U, 115U, 38U,
                        JOG_ADDR_BUTTON_EXIT_YELLOW,
                        x, 249U, 115U, 38U);
}

void K40_ExitButton_InitCustom(uint8_t key, uint16_t x, uint16_t y,
                               uint16_t width, uint16_t height,
                               uint32_t pressedAssetAddr)
{
    exitButtonConfigure(key, 0U, x, y,
                        width, height, pressedAssetAddr,
                        x, y, width, height);
}

void K40_ExitButton_InitCustomStates(uint8_t key,
                                     uint16_t pressedX, uint16_t pressedY,
                                     uint16_t pressedWidth, uint16_t pressedHeight,
                                     uint32_t normalAssetAddr,
                                     uint16_t normalX, uint16_t normalY,
                                     uint16_t normalWidth, uint16_t normalHeight,
                                     uint32_t pressedAssetAddr)
{
    exitButtonConfigure(key, normalAssetAddr, normalX, normalY,
                        normalWidth, normalHeight, pressedAssetAddr,
                        pressedX, pressedY, pressedWidth, pressedHeight);
}

void K40_ExitButton_SetDisabled(bool disabled)
{
    exitDisabled = disabled;
    exitPressed = false;
    exitPending = false;
    exitReleaseAt = 0U;

    /* The disabled artwork belongs to the shared K40 EXIT button only.
     * Custom BACK controls retain their scene-specific rendering. */
    if(exitNormalAsset == JOG_ADDR_BUTTON_EXIT_BLUE)
    {
        uint32_t asset = disabled ? JOG_ADDR_BUTTON_EXIT_DISABLED
                                  : exitNormalAsset;
        CUSTOM_DrawBitmap(exitNormalX, exitNormalY,
                          exitNormalWidth, exitNormalHeight, asset);
    }
}

void K40_ExitButton_TouchCallback(uint8_t position, uint8_t pressed)
{
    if(exitDisabled || position != exitKey || exitPending)
        return;

    if(pressed)
    {
        exitPressed = true;
        if(exitPressedAsset != 0U)
            CUSTOM_DrawBitmap(exitPressedDrawX, exitPressedDrawY,
                              exitPressedDrawWidth, exitPressedDrawHeight,
                              exitPressedAsset);
    }
    else if(exitPressed)
    {
        exitPressed = false;
        exitPending = true;
        exitReleaseAt = OS_GetTime();
        /* Keep the pressed artwork visible during the release delay. */
        if(exitPressedAsset != 0U)
            CUSTOM_DrawBitmap(exitPressedDrawX, exitPressedDrawY,
                              exitPressedDrawWidth, exitPressedDrawHeight,
                              exitPressedAsset);
    }
}

bool K40_ExitButton_ShouldExit(void)
{
    if(exitDisabled || !exitPending)
        return false;

    if((uint32_t)(OS_GetTime() - exitReleaseAt) < K40_EXIT_HOLD_TICKS)
        return false;

    exitPending = false;
    return true;
}
