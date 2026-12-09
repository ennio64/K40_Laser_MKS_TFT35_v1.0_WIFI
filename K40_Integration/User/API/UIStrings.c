#include "UIStrings.h"
#include <string.h>

/* The K40 interface has one fixed English text set. */
static const char *const uiStrings[UI_TEXT_COUNT] =
{
    "Settings",
    "Back",
    "TS Adjust",
    "Info",
    "Touch Screen Calibration",
    "Please click on the red dot",
    "Adjustment Success",
    "Adjustment failed, Please Try Again",
    "Diagnostics",
    "Communication",
    "Memory",
    "Dev Options",
    "JOG Directions",
    "SD Serial Log"
};

const u8 *uiText(UI_TEXT_ID id)
{
    if(id < 0 || id >= UI_TEXT_COUNT)
        return (const u8 *)"";

    return (const u8 *)uiStrings[id];
}

u16 uiStringLength(const u8 *text)
{
    return text ? (u16)strlen((const char *)text) : 0U;
}
