
#include "Move.h"
#include "Focus.h"
#include "includes.h"
#include "parseACK.h"
#include "GrblComm.h"
#include "touch_process.h"
#include "usart_mks_f4.h"

#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>

#define JOG_STEP_COUNT          3
#define JOG_STATUS_MAX_AGE      100U
#define JOG_DISPLAY_REFRESH     25U
#define JOG_LIMIT_MARGIN_MM     1.0f
#define JOG_STEP_RELEASE_DEBOUNCE 12U
#define JOG_ARROW_RELEASE_HOLD_TICKS 20U /* 200 ms at 10 ms per OS tick */

#define JOG_MPOS_X              55
#define JOG_MPOS_WIDTH          102
#define JOG_MPOS_HEIGHT         15
#define JOG_MPOS_GLYPH_HEIGHT   14
#define JOG_MPOS_TEXT_LENGTH    10

static bool jogShowWPos = false;

#define JOG_CONTINUOUS_FEED_Z   300
#define JOG_CONTINUOUS_FEED_XY  DEFAULT_SPEED_MOVE

/*
 * false: homing check disabled (bench testing).
 * true:  continuous jog requires the selected axis to be homed.
 */
bool EnablCheckHoming = false;

static const float jogStepMm[JOG_STEP_COUNT] = {
    0.01f, 0.1f, 1.0f
};

static u8 jogStepIndex = 1;
static bool jogContinuousIndicator = false;

/* Continuous movement state. */
static bool jogContinuousActive = false;
static char jogContinuousAxis = '\0';
static bool jogContinuousPositive = false;
/* Step JOG: one action per touch, with a stable-release debounce. */
static bool jogStepTouchLocked = false;
static u32 jogStepReleaseSince = 0U;

/* ---------------------------------------------------------
 * Hitboxes
 * --------------------------------------------------------- */

/*
 * Touch rectangles use inclusive endpoints (Key_value uses >= and <=).
 * The five supplemental rectangles at indices 12..16 partition the small
 * geometric intersections between arrow crops. They map back to the same
 * direction, so every arrow remains touchable without overlapping hitboxes.
 */
static const K40_GUI_RECT jogTouchRect[] = {
    {149,166,204,218}, /* 0 X- main area */
    {205,110,264,165}, /* 1 Y+ main area */
    {288,96,345,157},  /* 2 Z+ */
    {382,53,470,91},   /* 3 0.01 mm */
    {382,95,470,132},  /* 4 0.1 mm */
    {382,137,470,175}, /* 5 1.0 mm */
    {265,166,320,217}, /* 6 X+ main area */
    {213,216,254,283}, /* 7 Y- main area */
    {288,220,347,284}, /* 8 Z- main area */
    {354,184,471,221}, /* 9 Continuous */
    {361,225,476,284}, /* 10 Exit */
    {390,0,478,42},    /* 11 Setup */
    {205,177,212,215}, /* 12 X- supplemental */
    {213,166,264,176}, /* 13 Y+ supplemental */
    {255,177,264,215}, /* 14 X+ supplemental */
    {265,218,287,219}, /* 15 X+ supplemental */
    {255,220,264,283}, /* 16 Y- supplemental */
    {  4, 48,198,154}  /* 17 MPos / WPos display toggle */
};

static const struct
{
    u16 x, y, width, height;
    u32 offAddress, onAddress;
} jogArrowGraphics[6] = {
    {149,166,64,53, JOG_ADDR_XMINUS_OFF, JOG_ADDR_XMINUS_ON},
    {255,166,66,54, JOG_ADDR_XPLUS_OFF,  JOG_ADDR_XPLUS_ON},
    {205,216,60,68, JOG_ADDR_YMINUS_OFF, JOG_ADDR_YMINUS_ON},
    {205,110,60,67, JOG_ADDR_YPLUS_OFF,  JOG_ADDR_YPLUS_ON},
    {288,218,60,67, JOG_ADDR_ZMINUS_OFF, JOG_ADDR_ZMINUS_ON},
    {288,96,58,62,  JOG_ADDR_ZPLUS_OFF,  JOG_ADDR_ZPLUS_ON}
};


static bool jogArrowPressed[6] = {false,false,false,false,false,false};
static bool jogArrowReleasePending[6] = {false,false,false,false,false,false};
static u32 jogArrowReleaseAt[6] = {0U,0U,0U,0U,0U,0U};

enum {
    JOG_STATUS_IDLE = 0,
    JOG_STATUS_RUN,
    JOG_STATUS_JOG,
    JOG_STATUS_HOLD,
    JOG_STATUS_ALARM,
    JOG_STATUS_DOOR,
    JOG_STATUS_HOMING,
    JOG_STATUS_CHECK,
    JOG_STATUS_SLEEP,
    JOG_STATUS_UNKNOWN = 0xFF
};

/* ---------------------------------------------------------
 * Touch redraw callback
 * --------------------------------------------------------- */

/* ---------------------------------------------------------
 * Direction-arrow touch feedback
 * --------------------------------------------------------- */

static u16 jogNormalizeTouchKey(u16 key);

static int8_t jogArrowIndexFromTouchKey(u8 key)
{
    switch(key)
    {
        case 0: case 12: return 0; /* X- */
        case 6: case 14: case 15: return 1; /* X+ */
        case 7: case 16: return 2; /* Y- */
        case 1: case 13: return 3; /* Y+ */
        case 8: return 4; /* Z- */
        case 2: return 5; /* Z+ */
        default: return -1;
    }
}

static u16 jogNormalizeTouchKey(u16 key)
{
    switch(key)
    {
        case 12: return 0;
        case 13: return 1;
        case 14: case 15: return 6;
        case 16: return 7;
        default: return key;
    }
}

static void jogDrawArrow(u8 arrow, bool pressed)
{
    if(arrow >= 6U)
        return;

    CUSTOM_DrawBitmap(
        jogArrowGraphics[arrow].x,
        jogArrowGraphics[arrow].y,
        jogArrowGraphics[arrow].width,
        jogArrowGraphics[arrow].height,
        pressed
            ? jogArrowGraphics[arrow].onAddress
            : jogArrowGraphics[arrow].offAddress
    );
    JOGPAGE_DrawArrowLabel(arrow);
}

static void jogTouchRedrawCallback(u8 position, u8 pressed)
{
    int8_t arrow;

    /* Preserve the existing Exit-button press/release behavior unchanged. */
    if(position == 10U)
    {
        K40_ExitButton_TouchCallback(position, pressed);
        return;
    }

    arrow = jogArrowIndexFromTouchKey(position);
    if(arrow < 0)
        return;

    if(pressed)
    {
        jogArrowPressed[(u8)arrow] = true;
        jogArrowReleasePending[(u8)arrow] = false;
        jogDrawArrow((u8)arrow, true);
    }
    else if(jogArrowPressed[(u8)arrow])
    {
        /* Visual persistence only: movement cancellation is handled by the
         * touch-state consumer in the same scan iteration, with no delay.
         */
        jogArrowPressed[(u8)arrow] = false;
        jogArrowReleasePending[(u8)arrow] = true;
        jogArrowReleaseAt[(u8)arrow] = OS_GetTime();
    }
}

static void jogUpdateArrowFeedback(void)
{
    for(u8 arrow = 0; arrow < 6U; arrow++)
    {
        if(jogArrowReleasePending[arrow]
           && (u32)(OS_GetTime() - jogArrowReleaseAt[arrow])
                >= JOG_ARROW_RELEASE_HOLD_TICKS)
        {
            jogArrowReleasePending[arrow] = false;
            jogDrawArrow(arrow, false);
        }
    }
}

static void jogResetArrowFeedback(void)
{
    for(u8 arrow = 0; arrow < 6U; arrow++)
    {
        jogArrowPressed[arrow] = false;
        jogArrowReleasePending[arrow] = false;
        jogArrowReleaseAt[arrow] = 0U;
    }
}

/* ---------------------------------------------------------
 * JOG step buttons
 * --------------------------------------------------------- */

static void jogDrawStepButtons(void)
{
    const u32 normal[3] = {
        JOG_ADDR_BUTTON_STEP_001,
        JOG_ADDR_BUTTON_STEP_01,
        JOG_ADDR_BUTTON_STEP_1
    };

    const u32 selected[3] = {
        JOG_ADDR_BUTTON_STEP_001_SELECTED,
        JOG_ADDR_BUTTON_STEP_01_SELECTED,
        JOG_ADDR_BUTTON_STEP_1_SELECTED
    };

    const u16 y[3] = {53, 95, 137};
    const u16 h[3] = {38, 37, 38};

    for(u8 i = 0; i < 3; i++)
    {
        u32 bitmap = normal[i];

        /*
         * Continuous mode displays all step buttons
         * as unselected, without changing jogStepIndex.
         */
        if(!jogContinuousIndicator && i == jogStepIndex)
        {
            bitmap = selected[i];
        }

        CUSTOM_DrawBitmap(
            382,
            y[i],
            88,
            h[i],
            bitmap
        );
    }
}

/* ---------------------------------------------------------
 * Continuous button graphic
 * --------------------------------------------------------- */

static void jogDrawContinuousButton(void)
{
    CUSTOM_DrawBitmap(
        354,
        184,
        117,
        37,
        jogContinuousIndicator
            ? JOG_ADDR_BUTTON_CONTINUOUS_ON
            : JOG_ADDR_BUTTON_CONTINUOUS_OFF
    );
}

/* ---------------------------------------------------------
 * JOG MPos display
 * --------------------------------------------------------- */

static u8 jogSegmentCharWidth(char ch)
{
    if(ch == ' ') return 4U;
    if(ch == '.') return 2U;
    if(ch == '-') return 4U;
    return (u8)((JOG_MPOS_GLYPH_HEIGHT * 9U) / 17U);
}

static void drawJogMposText(u16 x, u16 y, const char *text)
{
    u16 totalWidth = 0U;
    const char *p = text;
    while(*p)
    {
        totalWidth += jogSegmentCharWidth(*p++);
        if(*p) totalWidth += 2U;
    }
    if(totalWidth < JOG_MPOS_WIDTH)
        x += (JOG_MPOS_WIDTH - totalWidth) / 2U;
    y += 1U;  /* Keep the original 1 px top inset; use the extra pixel below. */

    while(*text)
    {
        if(*text != ' ')
            FOCUS_DrawSegmentChar(x, y, JOG_MPOS_GLYPH_HEIGHT, *text);
        x += jogSegmentCharWidth(*text++);
        if(*text) x += 2U;
    }
}

static void formatJogMpos(
    float value,
    char text[JOG_MPOS_TEXT_LENGTH + 1]
)
{
    char digits[6];
    char formatted[11];

    uint8_t digitCount = 0;
    uint8_t length = 0;

    uint32_t hundredths =
        (uint32_t)((value < 0.0f ? -value : value) * 100.0f + 0.5f);

    uint32_t whole = hundredths / 100U;
    const uint8_t fraction = hundredths % 100U;

    do
    {
        digits[digitCount++] = (char)('0' + whole % 10U);
        whole /= 10U;
    }
    while(whole != 0U && digitCount < sizeof(digits));

    if(value < 0.0f && hundredths != 0U)
        formatted[length++] = '-';

    while(digitCount > 0U)
        formatted[length++] = digits[--digitCount];

    formatted[length++] = '.';
    formatted[length++] = (char)('0' + fraction / 10U);
    formatted[length++] = (char)('0' + fraction % 10U);

    if(length > JOG_MPOS_TEXT_LENGTH)
    {
        memset(text, ' ', JOG_MPOS_TEXT_LENGTH);
        text[JOG_MPOS_TEXT_LENGTH] = '\0';
        return;
    }

    const uint8_t padding = JOG_MPOS_TEXT_LENGTH - length;

    for(uint8_t i = 0; i < padding; i++)
        text[i] = ' ';

    for(uint8_t i = 0; i < length; i++)
        text[padding + i] = formatted[i];

    text[JOG_MPOS_TEXT_LENGTH] = '\0';
}

static void drawJogMpos(bool forceRedraw)
{
    static float lastPos[3] = {0.0f, 0.0f, 0.0f};
    static bool lastValid = false;
    static bool hasDrawn = false;

    float x = lastPos[0];
    float y = lastPos[1];
    float z = lastPos[2];

    bool valid;

    if(jogShowWPos)
        valid = parseAckGetFreshWPos(JOG_STATUS_MAX_AGE, &x, &y, &z);
    else
        valid = parseAckGetFreshMPos(JOG_STATUS_MAX_AGE, &x, &y, &z);

    if(!forceRedraw && hasDrawn && valid == lastValid
       && (!valid ||
           (lastPos[0] == x &&
            lastPos[1] == y &&
            lastPos[2] == z)))
    {
        return;
    }

    hasDrawn = true;
    lastValid = valid;

    lastPos[0] = x;
    lastPos[1] = y;
    lastPos[2] = z;

    JOGPAGE_RestoreRect(55, 79, JOG_MPOS_WIDTH, JOG_MPOS_HEIGHT);
    JOGPAGE_RestoreRect(55, 105, JOG_MPOS_WIDTH, JOG_MPOS_HEIGHT);
    JOGPAGE_RestoreRect(55, 130, JOG_MPOS_WIDTH, JOG_MPOS_HEIGHT);

    if(valid)
    {
        char value[JOG_MPOS_TEXT_LENGTH + 1];

        K40_GUI_SetColor(WHITE);

        formatJogMpos(x, value);
        drawJogMposText(55, 79, value);

        formatJogMpos(y, value);
        drawJogMposText(55, 105, value);

        formatJogMpos(z, value);
        drawJogMposText(55, 130, value);
    }
}

/* ---------------------------------------------------------
 * Controller status
 * --------------------------------------------------------- */

static u8 jogControllerStatus(const char *state)
{
    if(strcmp(state, "Idle") == 0)   return JOG_STATUS_IDLE;
    if(strcmp(state, "Run") == 0)    return JOG_STATUS_RUN;
    if(strcmp(state, "Jog") == 0)    return JOG_STATUS_JOG;
    if(strcmp(state, "Hold") == 0)   return JOG_STATUS_HOLD;
    if(strcmp(state, "Alarm") == 0)  return JOG_STATUS_ALARM;
    if(strcmp(state, "Door") == 0)   return JOG_STATUS_DOOR;
    if(strcmp(state, "Home") == 0)   return JOG_STATUS_HOMING;
    if(strcmp(state, "Homing") == 0) return JOG_STATUS_HOMING;
    if(strcmp(state, "Check") == 0)  return JOG_STATUS_CHECK;
    if(strcmp(state, "Sleep") == 0)  return JOG_STATUS_SLEEP;

    return JOG_STATUS_UNKNOWN;
}

static void drawJogStatus(bool forceRedraw)
{
    bool connected = parseAckConnectionFresh(JOG_STATUS_MAX_AGE);

    u8 connectionState = connected ? 0 : 1;

    u8 controllerState = connected
        ? jogControllerStatus(parseAckMachineState())
        : JOG_STATUS_UNKNOWN;

    static u8 oldConnection = 0xFF;
    static u8 oldController = 0xFE;

    if(forceRedraw || oldConnection != connectionState)
    {
        MAINPAGE_DrawConnectionStatus(connectionState);
        oldConnection = connectionState;
    }

    if(forceRedraw || oldController != controllerState)
    {
        if(controllerState == JOG_STATUS_UNKNOWN)
        {
            JOGPAGE_RestoreRect(32, 297, 358, 18);
        }
        else
        {
            MAINPAGE_DrawBottomStatus(controllerState);
        }

        oldController = controllerState;
    }
}

/* ---------------------------------------------------------
 * Configured MPos travel direction.
 *
 * Settings define which side of MPos zero contains the travel
 * limit. JOG "+" always increases numeric MPos and JOG "-"
 * always decreases it, regardless of the configured side.
 * --------------------------------------------------------- */

static int8_t jogAxisTravelSign(char axis)
{
    switch(axis)
    {
        case 'X': return infoSettings.jogXPositive ? 1 : -1;
        case 'Y': return infoSettings.jogYPositive ? 1 : -1;
        case 'Z': return infoSettings.jogZPositive ? 1 : -1;
        default: return 0;
    }
}

/* ---------------------------------------------------------
 * Calculate remaining travel in the selected logical direction.
 * MPos is used exclusively; WPos is intentionally ignored.
 * --------------------------------------------------------- */

static bool jogCalculateRemaining(
    char axis,
    bool positive,
    float position,
    float *distance)
{
    float maxTravel;
    float travelLimit;
    float minLimit;
    float maxLimit;
    float target;
    float remaining;
    int8_t sign = jogAxisTravelSign(axis);

    if(distance == NULL || sign == 0)
        return false;

    if(!parseAckGetAxisMaxTravel(axis, &maxTravel))
        return false;

    if(maxTravel <= JOG_LIMIT_MARGIN_MM)
        return false;

    travelLimit = (float)sign * maxTravel;
    minLimit = (travelLimit < 0.0f) ? travelLimit : 0.0f;
    maxLimit = (travelLimit > 0.0f) ? travelLimit : 0.0f;

    if(position < (minLimit - 0.5f)
       || position > (maxLimit + 0.5f))
        return false;

    /*
     * "+" always increases numeric MPos; "-" always decreases it.
     * Apply the 1 mm margin only at the configured outer travel limit.
     */
    if(positive)
    {
        target = maxLimit;
        if(target != 0.0f)
            target -= (float)sign * JOG_LIMIT_MARGIN_MM;
    }
    else
    {
        target = minLimit;
        if(target != 0.0f)
            target -= (float)sign * JOG_LIMIT_MARGIN_MM;
    }

    remaining = target - position;

    if((positive && remaining <= 0.0f)
       || (!positive && remaining >= 0.0f))
        return false;

    *distance = remaining;
    return true;
}

/* ---------------------------------------------------------
 * Send realtime Jog Cancel
 * --------------------------------------------------------- */

static void jogContinuousCancel(void)
{
    if(!jogContinuousActive)
        return;

    /*
     * FluidNC/Grbl realtime Jog Cancel.
     * This byte bypasses the normal G-code command queue.
     */

    GrblComm_CancelQueuedJog();

    jogContinuousActive = false;
    jogContinuousAxis = '\0';
    jogStepTouchLocked = false;
    jogStepReleaseSince = OS_GetTime();
}

/* ---------------------------------------------------------
 * Map touch key to axis and direction
 * --------------------------------------------------------- */

static bool jogGetDirection(
    u16 key,
    char *axis,
    bool *positive)
{
    if(axis == NULL || positive == NULL)
        return false;

    switch(jogNormalizeTouchKey(key))
    {
        case 0:
            *axis = 'X';
            *positive = false;
            return true;

        case 1:
            *axis = 'Y';
            *positive = true;
            return true;

        case 2:
            *axis = 'Z';
            *positive = true;
            return true;

        case 6:
            *axis = 'X';
            *positive = true;
            return true;

        case 7:
            *axis = 'Y';
            *positive = false;
            return true;

        case 8:
            *axis = 'Z';
            *positive = false;
            return true;

        default:
            return false;
    }
}

/* ---------------------------------------------------------
 * Start continuous jog
 * --------------------------------------------------------- */

/* Quantize down to the controller's 0.001 mm precision. This prevents
 * sending a misleading 0.000 move and never rounds outward past a soft limit.
 */
static bool jogQuantizeDistance(float distance, float *quantized)
{
    uint32_t milli;
    float magnitude;

    if(quantized == NULL) return false;
    magnitude = (distance < 0.0f) ? -distance : distance;
    milli = (uint32_t)(magnitude * 1000.0f);
    if(milli == 0U) return false;

    *quantized = (distance < 0.0f)
        ? -((float)milli / 1000.0f)
        :  ((float)milli / 1000.0f);
    return true;
}

static bool jogContinuousStart(char axis, bool positive)
{
    float x;
    float y;
    float z;

    float position;
    float distance;
    float commandDistance;

    int feed;

    /*
     * Connection must be alive.
     */
    if(!parseAckConnectionFresh(JOG_STATUS_MAX_AGE)
       || !parseAckMachineIdle(JOG_STATUS_MAX_AGE)
       || !parseAckAllAxisTravelValid())
        return false;

    /*
     * Optional homing protection.
     */
    if(EnablCheckHoming && !parseAckAxisHomed(axis))
        return false;

    /*
     * Do not start a new movement while another G-code
     * command is pending or queued.
     */
    if(GrblComm_IsBusy())
        return false;

    /*
     * MPos must be current.
     */
    if(!parseAckGetFreshMPos(
        JOG_STATUS_MAX_AGE,
        &x,
        &y,
        &z))
    {
        return false;
    }

    switch(axis)
    {
        case 'X': position = x; break;
        case 'Y': position = y; break;
        case 'Z': position = z; break;
        default: return false;
    }

    /*
     * Calculate the available distance in the requested
     * direction, stopping 1 mm before the configured limit.
     */
    if(!jogCalculateRemaining(
        axis,
        positive,
        position,
        &distance))
    {

        return false;
    }

    if(!jogQuantizeDistance(distance, &commandDistance))
        return false;

    feed = (axis == 'Z')
        ? JOG_CONTINUOUS_FEED_Z
        : JOG_CONTINUOUS_FEED_XY;

    /*
     * One single jog command.
     * The movement is interrupted by realtime 0x85
     * when the user releases the touchscreen.
     */
    if(!GrblComm_QueueFormatted(
        "$J=G21 G91 %c%.3f F%d\n",
        axis,
        commandDistance,
        feed))
    {
        return false;
    }

    jogContinuousActive = true;
    jogContinuousAxis = axis;
    jogContinuousPositive = positive;

    return true;
}

/* ---------------------------------------------------------
 * Original step movement - unchanged
 * --------------------------------------------------------- */

static bool jogAxis(char axis, bool positive);

static void jogLogKey(u16 key)
{
    static const char * const keyNames[] = {
        "X-", "Y+", "Z+", "STEP_0.01", "STEP_0.1", "STEP_1.0",
        "X+", "Y-", "Z-", "CONTINUOUS", "EXIT", "SETUP"
    };
    char event[32];
    int length;

    if(key >= (u16)(sizeof(keyNames) / sizeof(keyNames[0])))
        return;

    length = snprintf(event, sizeof(event), "KEY %s\r\n", keyNames[key]);
    if(length > 0)
        serialLogRecord("SYS", event, (size_t)length);
}

static bool jogStepAction(char axis, bool positive)
{
    /* The key event is logged by menuMove() for every JOG button. */
    return jogAxis(axis, positive);
}

static bool jogAxis(char axis, bool positive)
{
    float x, y, z;
    float position;
    float maxTravel;
    float travelLimit;
    float minLimit;
    float maxLimit;
    float target;
    float distance;
    float commandDistance;
    const float step = jogStepMm[jogStepIndex];
    const int feed = (axis == 'Z') ? 300 : DEFAULT_SPEED_MOVE;
    const int8_t sign = jogAxisTravelSign(axis);

    if(sign == 0
       || !parseAckConnectionFresh(JOG_STATUS_MAX_AGE)
       || !parseAckMachineIdle(JOG_STATUS_MAX_AGE)
       || !parseAckAllAxisTravelValid()
       || GrblComm_IsBusy())
        return false;

    if(EnablCheckHoming && !parseAckAxisHomed(axis))
        return false;

    if(!parseAckGetFreshMPos(JOG_STATUS_MAX_AGE, &x, &y, &z)
       || !parseAckGetAxisMaxTravel(axis, &maxTravel)
       || maxTravel <= 0.0f)
        return false;

    switch(axis)
    {
        case 'X': position = x; break;
        case 'Y': position = y; break;
        case 'Z': position = z; break;
        default: return false;
    }

    travelLimit = (float)sign * maxTravel;
    minLimit = (travelLimit < 0.0f) ? travelLimit : 0.0f;
    maxLimit = (travelLimit > 0.0f) ? travelLimit : 0.0f;

    if(position < (minLimit - 0.5f)
       || position > (maxLimit + 0.5f))
        return false;

    /*
     * "+" always increments numeric MPos; "-" always decrements it.
     * The Settings direction only selects the allowed travel interval.
     * Step JOG has no additional 1 mm margin.
     */
    target = position + (positive ? step : -step);

    if(target > maxLimit)
        target = maxLimit;
    if(target < minLimit)
        target = minLimit;

    distance = target - position;

    if((positive && distance <= 0.0f)
       || (!positive && distance >= 0.0f))
        return false;

    if(!jogQuantizeDistance(distance, &commandDistance))
        return false;

    return GrblComm_QueueFormatted("$J=G21 G91 %c%.3f F%d\n",
                    axis, commandDistance, feed);
}

void moveJogZ(bool positive)
{
    (void)jogAxis('Z', positive);
}

u8 moveGetJogStepIndex(void)
{
    return jogStepIndex;
}

void moveCycleJogStep(void)
{
    jogStepIndex = (jogStepIndex + 1U) % JOG_STEP_COUNT;
}

/* ---------------------------------------------------------
 * JOG scene
 * --------------------------------------------------------- */

static void jogDrawScene(void)
{
    JOGPAGE_ReadDisplay();

    jogResetArrowFeedback();
    for(u8 arrow = 0; arrow < 6U; arrow++)
        jogDrawArrow(arrow, false);

    jogDrawStepButtons();
    jogDrawContinuousButton();

    K40_ExitButton_Init(10U, 361U, 225U);

    K40_DrawPositionLabel(false);
    drawJogMpos(true);
    drawJogStatus(true);
}

/* ---------------------------------------------------------
 * Toggle Continuous mode
 * --------------------------------------------------------- */

static void jogSetContinuous(bool enabled)
{
    if(jogContinuousIndicator == enabled)
        return;

    if(!enabled)
    {
        jogContinuousCancel();
    }

    jogContinuousIndicator = enabled;

    jogDrawContinuousButton();

    /*
     * Redraw step buttons in both directions:
     * - ON: all three are unselected.
     * - OFF: restore the previously selected step.
     *
     * jogStepIndex is deliberately not modified.
     */
    jogDrawStepButtons();
}

/* ---------------------------------------------------------
 * Continuous mode touch processing
 * --------------------------------------------------------- */

static bool jogProcessContinuousTouch(void)
{
    bool pressed = false;
    u16 key;

    char axis;
    bool positive;

    static u16 lastLoggedTouchKey = IDLE_TOUCH;

    key = KEY_GetTouchState(
        (u8)(sizeof(jogTouchRect) / sizeof(jogTouchRect[0])),
        jogTouchRect,
        &pressed
    );

    /* Log each continuous-mode touch once, not on every scan iteration. */
    if(key == IDLE_TOUCH)
    {
        lastLoggedTouchKey = IDLE_TOUCH;
        return false;
    }

    if(pressed && key != lastLoggedTouchKey)
    {
        jogLogKey(jogNormalizeTouchKey(key));
        lastLoggedTouchKey = key;
    }
    else if(!pressed)
    {
        lastLoggedTouchKey = IDLE_TOUCH;
    }

    /* Coordinate display touch changes only the displayed position. */
    if(key == 17)
    {
        if(!pressed)
        {
            jogShowWPos = !jogShowWPos;
            K40_DrawPositionLabel(jogShowWPos);
            drawJogMpos(true);
        }
        return false;
    }

    /*
     * Exit button.
     */
    if(key == 10 && !pressed)
    {
        jogContinuousCancel();
        return true;
    }

    /* SETUP is available in both JOG modes. */
    if(key == 11 && !pressed)
    {
        jogContinuousCancel();
        jogContinuousIndicator = false;
        infoMenu.menu[++infoMenu.cur] = menuSettings;
        return true;
    }

    /*
     * Continuous toggle.
     * The toggle is processed on release.
     */
    if(key == 9 && !pressed)
    {
        jogSetContinuous(false);
        return false;
    }

    /*
     * Step selectors are intentionally ignored while
     * Continuous mode is active.
     */
    if(key >= 3 && key <= 5)
        return false;

    /*
     * Direction buttons.
     */
    if(!jogGetDirection(key, &axis, &positive))
    {
        if(!pressed)
            jogContinuousCancel();

        return false;
    }

    if(pressed)
    {
        /*
         * A direction has been pressed.
         * Start only once, then keep the jog active until
         * the same touch is released.
         */
        if(!jogContinuousActive)
        {
            jogContinuousStart(axis, positive);
        }
        else if(jogContinuousAxis != axis
                || jogContinuousPositive != positive)
        {
            /*
             * Direction changed while the finger was down.
             * Cancel the old jog before starting another.
             */
            jogContinuousCancel();

            jogContinuousStart(axis, positive);
        }
    }
    else
    {
        /*
         * Release event.
         */
        jogContinuousCancel();
    }

    return false;
}

/* ---------------------------------------------------------
 * JOG menu
 * --------------------------------------------------------- */

void menuMove(void)
{
    u16 key;
    u32 lastDisplayRefresh;

    TSC_ReDrawIcon = jogTouchRedrawCallback;

    jogContinuousIndicator = false;
    jogContinuousActive = false;
    jogContinuousAxis = '\0';
    jogShowWPos = false;

    jogDrawScene();

    lastDisplayRefresh = OS_GetTime();

    while(infoMenu.menu[infoMenu.cur] == menuMove)
    {
        if(jogContinuousIndicator)
        {
            /*
             * Continuous mode uses the press/release touch API.
             * Do not call KEY_GetValue() at the same time.
             */
            jogProcessContinuousTouch();
        }
        else
        {
            /*
             * Original release-event handling for single-step JOG.
             */
            key = KEY_GetValue(
                (u8)(sizeof(jogTouchRect) / sizeof(jogTouchRect[0])),
                jogTouchRect
            );

            /*
             * A directional step is accepted only once per touch.
             * Re-arm only after the touchscreen has remained released
             * continuously for the debounce interval. Events observed
             * during the lockout are discarded.
             */
            if(jogStepTouchLocked)
            {
                if(isPress() || key != IDLE_TOUCH)
                {
                    jogStepReleaseSince = OS_GetTime();
                }
                else if((u32)(OS_GetTime() - jogStepReleaseSince)
                        >= JOG_STEP_RELEASE_DEBOUNCE)
                {
                    jogStepTouchLocked = false;
                }

                /* The coordinate display is non-motion input: keep it usable
                 * during the post-step release lockout. */
                if(key != 17)
                    key = IDLE_TOUCH;
            }

            if(key != IDLE_TOUCH)
                jogLogKey(jogNormalizeTouchKey(key));

            switch(jogNormalizeTouchKey(key))
            {
                case 0:
                    (void)jogStepAction('X', false);
                    jogStepTouchLocked = true;
                    jogStepReleaseSince = OS_GetTime();
                    break;

                case 1:
                    (void)jogStepAction('Y', true);
                    jogStepTouchLocked = true;
                    jogStepReleaseSince = OS_GetTime();
                    break;

                case 2:
                    (void)jogStepAction('Z', true);
                    jogStepTouchLocked = true;
                    jogStepReleaseSince = OS_GetTime();
                    break;

                case 3:
                    jogStepIndex = 0;
                    jogDrawStepButtons();
                    break;

                case 4:
                    jogStepIndex = 1;
                    jogDrawStepButtons();
                    break;

                case 5:
                    jogStepIndex = 2;
                    jogDrawStepButtons();
                    break;

                case 6:
                    (void)jogStepAction('X', true);
                    jogStepTouchLocked = true;
                    jogStepReleaseSince = OS_GetTime();
                    break;

                case 7:
                    (void)jogStepAction('Y', false);
                    jogStepTouchLocked = true;
                    jogStepReleaseSince = OS_GetTime();
                    break;

                case 8:
                    (void)jogStepAction('Z', false);
                    jogStepTouchLocked = true;
                    jogStepReleaseSince = OS_GetTime();
                    break;

                case 9:
                    jogSetContinuous(true);
                    break;

                case 10:
                    /* Exit is deferred until 500 ms after release. */
                    break;

                case 11:
                    infoMenu.menu[++infoMenu.cur] = menuSettings;
                    break;

                case 17:
                    jogShowWPos = !jogShowWPos;
                    K40_DrawPositionLabel(jogShowWPos);
                    drawJogMpos(true);
                    break;

                default:
                    break;
            }
        }

        /*
         * If communication is lost during a continuous jog,
         * send the cancel byte and stop tracking the movement.
         */
        if(jogContinuousActive
           && !parseAckConnectionFresh(JOG_STATUS_MAX_AGE))
        {
            jogContinuousCancel();
        }

        if(K40_ExitButton_ShouldExit())
        {
            jogContinuousCancel();
            infoMenu.cur--;
        }

        loopProcess();
        jogUpdateArrowFeedback();

        if((u32)(OS_GetTime() - lastDisplayRefresh)
           >= JOG_DISPLAY_REFRESH)
        {
            drawJogMpos(false);
            drawJogStatus(false);

            lastDisplayRefresh = OS_GetTime();
        }
    }

    /*
     * Always cancel a continuous movement when leaving JOG.
     */
    jogContinuousCancel();
    jogContinuousIndicator = false;
}
