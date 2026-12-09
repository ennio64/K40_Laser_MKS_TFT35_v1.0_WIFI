
#ifndef _TOUCH_PROCESS_H_
#define _TOUCH_PROCESS_H_

#include "includes.h"

/* Shared no-touch sentinel used by the K40 menu and touch handlers. */
#ifndef IDLE_TOUCH
#define IDLE_TOUCH 0xFFFFU
#endif

#define CMD_RDX 0xD0
#define CMD_RDY 0x90

enum
{
    KNOB_INC = 1,
    KNOB_DEC,
};

#define KEY_CLICK          0x0000
#define KEY_DOUBLE_CLICK   0x2000
#define KEY_LONG_RELEASE   0x4000
#define KEY_LONG_CLICK     0x8000

void TSC_Calibration(void);
u8   isPress(void);
void TS_Get_Coordinates(u16 *x, u16 *y);

u16  KEY_GetValue(u8 total_rect, const K40_GUI_RECT *menuRect);

/* Continuous touch state: used by JOG movement. */
u16  KEY_GetTouchState(
    u8 total_rect,
    const K40_GUI_RECT *menuRect,
    bool *pressed
);

u16  KNOB_GetRV(K40_GUI_RECT *knob);

void loopTouchScreen(void);

extern void (*TSC_ReDrawTouchItem)(u8 positon, u8 is_press);
/* Backward-compatible callback alias for the untouched Move.c module. */
#define TSC_ReDrawIcon TSC_ReDrawTouchItem

#endif
