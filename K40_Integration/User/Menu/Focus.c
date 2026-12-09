#include "Focus.h"
#include "FocusAssets.h"
#include "FocusStore.h"
#include "Laser.h"
#include "Settings.h"
#include "includes.h"
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define FOCUS_STATUS_MAX_AGE       50U
#define FOCUS_DISPLAY_REFRESH      25U
#define FOCUS_Z_FEED               300
#define FOCUS_SEGMENT_COLOR        0xDFFFU
#define FOCUS_TOUCH_GREEN_HOLD_TICKS 50U /* 500 ms at 10 ms per OS tick */
#define FOCUS_DIGIT_CACHE_COUNT     5U

static FOCUS_DATA focusData;
static bool focusDataLoaded = false;
static uint8_t selectedProfile = 0;
static uint8_t lensStepIndex = 1;
static uint8_t thicknessStepIndex = 0;
static bool thicknessValueDirty = false;
static bool thicknessTouchFeedbackEnabled = false;
static bool lensTouchFeedbackEnabled = false;
static bool mainTouchFeedbackEnabled = false;
static bool lensActionAvailabilityKnown = false;
static bool lensActionAvailabilityCached = false;
static bool lensZeroSaveAvailabilityCached = false;

/* Actions that must wait until the 500 ms release feedback has completed. */
static bool focusDelayedActionPending = false;
static bool focusDelayedActionReleased = false;
static uint8_t focusDelayedActionScene = 0U;
static uint8_t focusDelayedActionKey = 0xFFU;
static uint32_t focusDelayedActionReleaseAt = 0U;

typedef struct {
    bool valid;
    uint32_t backgroundAddress;
    K40_GUI_RECT rect;
    char text[12];
} FOCUS_DIGIT_CACHE;

static FOCUS_DIGIT_CACHE focusDigitCache[FOCUS_DIGIT_CACHE_COUNT];

/* The last touched green button remains highlighted for 500 ms after release. */
static uint8_t focusFeedbackScene = 0U;
static uint8_t focusFeedbackKey = 0xFFU;
static bool focusFeedbackPressed = false;
static uint32_t focusFeedbackReleaseAt = 0U;

static const float lensSteps[3] = {0.01f, 0.1f, 1.0f};
static const float thicknessSteps[2] = {0.1f, 1.0f};

static const K40_GUI_RECT focusTouchRect[] = {
    {56, 67, 167, 111},
    {184, 67, 296, 111},
    {313, 67, 424, 111},
    {12, 186, 172, 224},
    {180, 186, 320, 224},
    {327, 186, 468, 224},
    {364, 229, 478, 287},
    {393, 9, 469, 37}
};

static const K40_GUI_RECT lensSetupTouchRect[] = {
    {55, 67, 167, 111},
    {184, 67, 296, 111},
    {313, 67, 425, 111},
    {18, 170, 76, 213},
    {80, 170, 138, 213},
    {142, 170, 200, 213},
    {233, 132, 320, 175},
    {233, 183, 320, 224},
    {327, 186, 469, 224},
    {344, 248, 476, 288},
    {393, 9, 469, 37},
    {219, 229, 333, 289}
};

static const K40_GUI_RECT thicknessTouchRect[] = {
    {54, 86, 124, 134},
    {356, 86, 426, 134},
    {123, 171, 174, 214},
    {179, 171, 234, 214},
    {259, 172, 363, 216},
    {344, 248, 476, 288},
    {394, 9, 471, 37}
};

static void focusDrawLensActionButton(uint8_t key, bool pressed);
static bool focusLensActionsAllowed(void);
static void focusUpdateLensActionAvailability(bool forceRedraw);
static void focusDrawThicknessButtons(void);
static void focusDrawLensTouchButton(uint8_t key, bool pressed);
static void focusDrawMainLensButton(uint8_t index);
static void focusDrawLensButtons(void);
static void focusDrawLensStepButtons(void);

static void focusDrawThicknessSaveButton(bool pressed)
{
    uint32_t address;

    if(!thicknessValueDirty)
        address = KF_THICKNESS_GREY_SAVE_ADDR;
    else if(pressed)
        address = KF_THICKNESS_GREEN_SAVE_ADDR;
    else
        address = KF_THICKNESS_ORANGE_SAVE_ADDR;

    CUSTOM_DrawBitmap(259, 172, 104, 44, address);
}

static bool focusThicknessHasChanges(float thickness)
{
    if(thickness != thickness || thickness < 0.0f || thickness > 9999.99f)
        return false;

    if(!focusData.thicknessValid)
        return fabsf(thickness) > 0.0005f;

    return fabsf(thickness - focusData.materialThicknessMm) > 0.0005f;
}

/* The same live authorization is used for both drawing and touch handling. */
static bool focusLensActionsAllowed(void)
{
    if(!infoHost.connected ||
       !parseAckConnectionFresh(FOCUS_STATUS_MAX_AGE) ||
       !parseAckMachineIdle(FOCUS_STATUS_MAX_AGE))
        return false;

    return parseAckAxisHomed('Z') || settingsForceHomingDebugEnabled();
}

/* Set 0 Focus is useful only when the current Z differs from the saved zero. */
static bool focusZeroSaveNeeded(void)
{
    float x = 0.0f;
    float y = 0.0f;
    float currentZ = 0.0f;

    if(selectedProfile >= 3U)
        return false;

    if(!parseAckGetFreshMPos(FOCUS_STATUS_MAX_AGE, &x, &y, &currentZ))
        return false;

    if(!focusData.profile[selectedProfile].calibrated)
        return true;

    return fabsf(currentZ - focusData.profile[selectedProfile].zeroFocusMm)
           > 0.0005f;
}

static void focusUpdateLensActionAvailability(bool forceRedraw)
{
    bool allowed = focusLensActionsAllowed();
    bool zeroSaveAvailable = allowed && focusZeroSaveNeeded();

    if(forceRedraw || !lensActionAvailabilityKnown ||
       allowed != lensActionAvailabilityCached ||
       zeroSaveAvailable != lensZeroSaveAvailabilityCached)
    {
        lensActionAvailabilityKnown = true;
        lensActionAvailabilityCached = allowed;
        lensZeroSaveAvailabilityCached = zeroSaveAvailable;
        focusDrawLensActionButton(6U, false);
        focusDrawLensActionButton(7U, false);
        focusDrawLensActionButton(8U, false);
    }
}

static bool focusCanGoToFocus(void)
{
    return selectedProfile < 3U
        && focusData.profile[selectedProfile].calibrated != 0U
        && focusData.thicknessValid != 0U
        && (parseAckAxisHomed('Z') || settingsForceHomingDebugEnabled());
}

static uint8_t focusGetActiveFeedbackScene(void)
{
    if(thicknessTouchFeedbackEnabled)
        return 3U;
    if(lensTouchFeedbackEnabled)
        return 2U;
    if(mainTouchFeedbackEnabled)
        return 1U;
    return 0U;
}

static void focusDrawTouchFeedback(uint8_t scene, uint8_t position,
                                   bool highlighted)
{
    if(scene == 1U) /* Main Focus */
    {
        if(position <= 2U)
        {
            static const uint16_t x[3] = {56U, 184U, 313U};
            static const uint32_t green[3] = {
                KF_FOCUS_GREEN_LENS_1_ADDR,
                KF_FOCUS_GREEN_LENS_2_ADDR,
                KF_FOCUS_GREEN_LENS_3_ADDR
            };

            if(highlighted && focusData.profile[position].calibrated)
                CUSTOM_DrawBitmap(x[position], 68U, 110U, 43U,
                                  green[position]);
            else
                focusDrawMainLensButton(position);
        }
        else if(position == 3U)
        {
            CUSTOM_DrawBitmap(
                13U, 186U, 158U, 38U,
                highlighted && focusCanGoToFocus()
                    ? KF_FOCUS_GREEN_GO_TO_FOCUS_ADDR
                    : (focusCanGoToFocus()
                        ? KF_FOCUS_ORANGE_GO_TO_FOCUS_ADDR
                        : KF_FOCUS_GREY_GO_TO_FOCUS_ADDR));
        }
        else if(position == 4U)
        {
            CUSTOM_DrawBitmap(180U, 186U, 140U, 38U,
                highlighted ? KF_FOCUS_GREEN_LENS_SETUP_ADDR
                            : KF_FOCUS_ORANGE_LENS_SETUP_ADDR);
        }
        else if(position == 5U)
        {
            CUSTOM_DrawBitmap(327U, 186U, 141U, 38U,
                highlighted ? KF_FOCUS_GREEN_THICKNESS_ADDR
                            : KF_FOCUS_ORANGE_THICKNESS_ADDR);
        }
        return;
    }

    if(scene == 2U) /* Lens Setup */
    {
        if(position <= 5U)
            focusDrawLensTouchButton(position, highlighted);
        else if(position <= 8U)
            focusDrawLensActionButton(position, highlighted);
        return;
    }

    if(scene == 3U) /* Thickness */
    {
        switch(position)
        {
            case 0U:
                CUSTOM_DrawBitmap(54U, 86U, 70U, 48U,
                    highlighted ? KF_THICKNESS_GREEN_MINUS_ADDR
                                : KF_THICKNESS_ORANGE_MINUS_ADDR);
                break;

            case 1U:
                CUSTOM_DrawBitmap(356U, 86U, 70U, 48U,
                    highlighted ? KF_THICKNESS_GREEN_PLUS_ADDR
                                : KF_THICKNESS_ORANGE_PLUS_ADDR);
                break;

            case 2U:
                if(highlighted)
                    CUSTOM_DrawBitmap(123U, 171U, 51U, 43U,
                                      KF_THICKNESS_GREEN_STEP_0_1_ADDR);
                else
                    focusDrawThicknessButtons();
                break;

            case 3U:
                if(highlighted)
                    CUSTOM_DrawBitmap(179U, 171U, 55U, 43U,
                                      KF_THICKNESS_GREEN_STEP_1MM_ADDR);
                else
                    focusDrawThicknessButtons();
                break;

            case 4U:
                focusDrawThicknessSaveButton(highlighted && thicknessValueDirty);
                break;

            default:
                break;
        }
    }
}

static void focusNoTouchRedraw(uint8_t position, uint8_t pressed)
{
    uint8_t scene = focusGetActiveFeedbackScene();

    /* Do not let another touch replace the feedback while a delayed action
     * is waiting for its release interval to finish. */
    if(focusDelayedActionPending &&
       (scene != focusDelayedActionScene ||
        position != focusDelayedActionKey))
        return;

    K40_ExitButton_TouchCallback(position, pressed);

    if(scene == 0U || position == 0xFFU)
        return;

    if(scene == 2U && position >= 6U && position <= 8U &&
       (!focusLensActionsAllowed() ||
        (position == 8U && !focusZeroSaveNeeded())))
    {
        if(focusFeedbackScene == scene && focusFeedbackKey == position)
        {
            focusFeedbackScene = 0U;
            focusFeedbackKey = 0xFFU;
            focusFeedbackPressed = false;
            focusFeedbackReleaseAt = 0U;
        }
        focusDrawLensActionButton(position, false);
        return;
    }

    /* A grey SAVE is not a touch target and produces no feedback state. */
    if(scene == 3U && position == 4U && !thicknessValueDirty)
        return;

    if(pressed)
    {
        /* KEY_GetValue() reports the key on release, so arm the delayed
         * action here, on the initial press, before the release callback. */
        if(!focusDelayedActionPending &&
           ((scene == 1U && (position == 4U || position == 5U)) ||
            (scene == 3U && position == 4U && thicknessValueDirty)))
        {
            focusDelayedActionPending = true;
            focusDelayedActionReleased = false;
            focusDelayedActionScene = scene;
            focusDelayedActionKey = position;
            focusDelayedActionReleaseAt = 0U;
        }

        focusFeedbackScene = scene;
        focusFeedbackKey = position;
        focusFeedbackPressed = true;
        focusDrawTouchFeedback(scene, position, true);
    }
    else if(focusFeedbackScene == scene &&
            focusFeedbackKey == position)
    {
        focusFeedbackPressed = false;
        focusFeedbackReleaseAt = OS_GetTime() +
                                 FOCUS_TOUCH_GREEN_HOLD_TICKS;

        if(focusDelayedActionPending &&
           scene == focusDelayedActionScene &&
           position == focusDelayedActionKey)
        {
            focusDelayedActionReleased = true;
            focusDelayedActionReleaseAt = OS_GetTime();
        }

        focusDrawTouchFeedback(scene, position, true);
    }
}

static void focusKeepReleasedFeedback(uint8_t scene, uint16_t releasedKey)
{
    if(releasedKey != IDLE_TOUCH &&
       focusFeedbackScene == scene &&
       focusFeedbackKey == (uint8_t)releasedKey &&
       !focusFeedbackPressed &&
       (int32_t)(focusFeedbackReleaseAt - OS_GetTime()) > 0)
    {
        /* A scene redraw caused by the button action must not cancel feedback. */
        focusDrawTouchFeedback(scene, focusFeedbackKey, true);
    }
}

static void focusUpdateTouchFeedback(uint8_t scene)
{
    if(focusFeedbackScene != scene || focusFeedbackPressed ||
       focusFeedbackKey == 0xFFU)
        return;

    if((int32_t)(OS_GetTime() - focusFeedbackReleaseAt) >= 0)
    {
        focusDrawTouchFeedback(scene, focusFeedbackKey, false);
        focusFeedbackScene = 0U;
        focusFeedbackKey = 0xFFU;
    }
}

static void focusResetTouchFeedback(void)
{
    focusFeedbackScene = 0U;
    focusFeedbackKey = 0xFFU;
    focusFeedbackPressed = false;
    focusFeedbackReleaseAt = 0U;
    focusDelayedActionPending = false;
    focusDelayedActionReleased = false;
    focusDelayedActionScene = 0U;
    focusDelayedActionKey = 0xFFU;
    focusDelayedActionReleaseAt = 0U;
}

static bool focusDelayedActionReady(uint8_t scene, uint8_t key)
{
    return focusDelayedActionPending &&
           focusDelayedActionReleased &&
           focusDelayedActionScene == scene &&
           focusDelayedActionKey == key &&
           (uint32_t)(OS_GetTime() - focusDelayedActionReleaseAt) >=
               FOCUS_TOUCH_GREEN_HOLD_TICKS;
}

static void focusClearDelayedAction(void)
{
    focusDelayedActionPending = false;
    focusDelayedActionReleased = false;
    focusDelayedActionScene = 0U;
    focusDelayedActionKey = 0xFFU;
    focusDelayedActionReleaseAt = 0U;
}

static void focusInvalidateDigitCache(void)
{
    memset(focusDigitCache, 0, sizeof(focusDigitCache));
}

static void focusLoadData(void)
{
    if(focusDataLoaded)
        return;

    memset(&focusData, 0, sizeof(focusData));
    (void)FocusStore_Load(&focusData);

    if(focusData.thicknessValid > 1U)
        focusData.thicknessValid = 0U;

    for(uint8_t i = 0; i < 3; i++)
    {
        if(focusData.profile[i].calibrated > 1U)
            focusData.profile[i].calibrated = 0U;
    }

    focusDataLoaded = true;
}

void focusResetDataCache(void)
{
    memset(&focusData, 0, sizeof(focusData));
    selectedProfile = 0U;
    focusDataLoaded = true;
}

static void focusSelectFirstCalibrated(void)
{
    if(selectedProfile < 3U &&
       focusData.profile[selectedProfile].calibrated)
        return;

    for(uint8_t i = 0; i < 3; i++)
    {
        if(focusData.profile[i].calibrated)
        {
            selectedProfile = i;
            return;
        }
    }

    selectedProfile = 0;
}

static bool focusGetZTravel(float *travel)
{
    if(travel == NULL ||
       !infoHost.connected ||
       !parseAckConnectionFresh(FOCUS_STATUS_MAX_AGE))
        return false;

    if(!parseAckGetAxisMaxTravel('Z', travel))
        return false;

    return (*travel > 0.0f && *travel < 100000.0f);
}

static bool focusMotionReady(float *currentZ, float *maxTravel,
                             bool allowForcedHoming)
{
    float x;
    float y;
    float z;

    if(!infoHost.connected ||
       !parseAckConnectionFresh(FOCUS_STATUS_MAX_AGE))
        return false;

    if(!parseAckAxisHomed('Z') &&
       !(allowForcedHoming && settingsForceHomingDebugEnabled()))
        return false;

    if(!parseAckGetFreshMPos(FOCUS_STATUS_MAX_AGE, &x, &y, &z))
        return false;

    if(!parseAckMachineIdle(FOCUS_STATUS_MAX_AGE))
        return false;

    if(GrblComm_IsBusy())
        return false;

    if(!focusGetZTravel(maxTravel))
        return false;

    if(z < -*maxTravel || z > 0.0f)
        return false;

    if(currentZ != NULL)
        *currentZ = z;

    return true;
}

static uint8_t focusDigitMask(char digit)
{
    static const uint8_t masks[10] = {
        0x3FU, 0x06U, 0x5BU, 0x4FU, 0x66U,
        0x6DU, 0x7DU, 0x07U, 0x7FU, 0x6FU
    };

    if(digit < '0' || digit > '9')
        return 0U;

    return masks[digit - '0'];
}

static void focusDrawSegmentCharColor(uint16_t x, uint16_t y,
                                      uint8_t height, char ch,
                                      uint16_t color)
{
    const uint8_t width = (uint8_t)((height * 9U) / 17U);
    const uint8_t thickness = (uint8_t)(height / 8U);
    const uint8_t half = (uint8_t)(height / 2U);
    const uint8_t verticalHeight = (uint8_t)(half - thickness);

    uint8_t mask = focusDigitMask(ch);
    /* Extended seven-segment alphabet. Some glyphs are conventional
     * seven-segment approximations; lowercase input is normalized. */
    if(ch >= 'a' && ch <= 'z') ch = (char)(ch - 'a' + 'A');
    switch(ch)
    {
        case 'A': mask = 0x77U; break;
        case 'B': case 'b': mask = 0x7CU; break;
        case 'C': mask = 0x39U; break;
        case 'D': case 'd': mask = 0x5EU; break;
        case 'E': mask = 0x79U; break;
        case 'F': mask = 0x71U; break;
        case 'G': mask = 0x3DU; break;
        case 'H': mask = 0x76U; break;
        case 'I': mask = 0x06U; break;
        case 'J': mask = 0x1EU; break;
        case 'L': mask = 0x38U; break;
        case 'N': mask = 0x54U; break;
        case 'O': mask = 0x3FU; break;
        case 'P': mask = 0x73U; break;
        case 'Q': mask = 0x67U; break;
        case 'R': mask = 0x50U; break;
        case 'S': mask = 0x6DU; break;
        case 'T': mask = 0x78U; break;
        case 'U': mask = 0x3EU; break;
        case 'Y': mask = 0x6EU; break;
        case 'V': mask = 0x1CU; break;
        case 'Z': mask = 0x5BU; break;
        case '_': mask = 0x08U; break;
        case '=': mask = 0x48U; break;
        case ' ': mask = 0U; break;
        default: break;
    }

    if(ch == '.')
    {
        K40_GUI_FillRectColor(x, y + height - thickness,
                          x + thickness, y + height,
                          color);
        return;
    }

    if(ch == '-')
    {
        K40_GUI_FillRectColor(x + thickness, y + half - thickness / 2U,
                          x + width - thickness,
                          y + half + (thickness + 1U) / 2U,
                          color);
        return;
    }

    if(mask & 0x01U)
        K40_GUI_FillRectColor(x + thickness, y,
                          x + width - thickness, y + thickness,
                          color);

    if(mask & 0x02U)
        K40_GUI_FillRectColor(x + width - thickness, y + thickness,
                          x + width, y + thickness + verticalHeight,
                          color);

    if(mask & 0x04U)
        K40_GUI_FillRectColor(x + width - thickness,
                          y + half + thickness / 2U,
                          x + width,
                          y + half + thickness / 2U + verticalHeight,
                          color);

    if(mask & 0x08U)
        K40_GUI_FillRectColor(x + thickness, y + height - thickness,
                          x + width - thickness, y + height,
                          color);

    if(mask & 0x10U)
        K40_GUI_FillRectColor(x, y + half + thickness / 2U,
                          x + thickness,
                          y + half + thickness / 2U + verticalHeight,
                          color);

    if(mask & 0x20U)
        K40_GUI_FillRectColor(x, y + thickness,
                          x + thickness, y + thickness + verticalHeight,
                          color);

    if(mask & 0x40U)
        K40_GUI_FillRectColor(x + thickness, y + half - thickness / 2U,
                          x + width - thickness,
                          y + half + (thickness + 1U) / 2U,
                          color);
}

/* Default-color wrapper retained for all existing Focus/MAIN/JOG/ORIGIN calls. */
static void focusDrawSegmentChar(uint16_t x, uint16_t y,
                                 uint8_t height, char ch)
{
    focusDrawSegmentCharColor(x, y, height, ch, FOCUS_SEGMENT_COLOR);
}

/* Shared seven-segment glyph renderer used by Focus, MAIN, JOG and ORIGIN. */
void FOCUS_DrawSegmentChar(unsigned short x, unsigned short y,
                            unsigned char height, char ch)
{
    focusDrawSegmentCharColor((uint16_t)x, (uint16_t)y,
                              (uint8_t)height, ch, FOCUS_SEGMENT_COLOR);
}

/* Color-aware variant used by other numeric parameter scenes. */
void FOCUS_DrawSegmentCharColor(unsigned short x, unsigned short y,
                                 unsigned char height, char ch,
                                 unsigned short color)
{
    focusDrawSegmentCharColor((uint16_t)x, (uint16_t)y,
                              (uint8_t)height, ch, (uint16_t)color);
}

static uint8_t focusFormatValue(float value, bool valid, char *buffer)
{
    char reverse[8];
    uint8_t reverseCount = 0;
    uint8_t length = 0;
    uint32_t hundredths;
    uint32_t whole;

    if(!valid || value != value ||
       value > 9999.99f || value < -9999.99f)
    {
        buffer[0] = '-';
        buffer[1] = '-';
        buffer[2] = '.';
        buffer[3] = '-';
        buffer[4] = '-';
        buffer[5] = '\0';
        return 5U;
    }

    hundredths = (uint32_t)((value < 0.0f ? -value : value)
                            * 100.0f + 0.5f);

    whole = hundredths / 100U;

    do
    {
        reverse[reverseCount++] = (char)('0' + (whole % 10U));
        whole /= 10U;
    }
    while(whole != 0U && reverseCount < sizeof(reverse));

    if(value < 0.0f && hundredths != 0U)
        buffer[length++] = '-';

    while(reverseCount > 0U)
        buffer[length++] = reverse[--reverseCount];

    buffer[length++] = '.';
    buffer[length++] = (char)('0' + ((hundredths / 10U) % 10U));
    buffer[length++] = (char)('0' + (hundredths % 10U));
    buffer[length] = '\0';

    return length;
}

static void focusRestoreRect(uint32_t sceneId, const K40_GUI_RECT *rect)
{
    (void)sceneId; /* Kept as the dynamic-value cache key, not a flash address. */

    if(rect == NULL ||
       rect->x0 > rect->x1 ||
       rect->y0 > rect->y1 ||
       rect->x1 > LCD_WIDTH ||
       rect->y1 > LCD_HEIGHT)
        return;

    if(rect->y0 >= 290U)
    {
        CUSTOM_DrawBitmap(3U, 293U,
                          C_BOTTOM_BAR_WIDTH, C_BOTTOM_BAR_HEIGHT,
                          C_BOTTOM_BAR_ADDR);
        return;
    }

    /* Every dynamic Focus numeric field is placed inside a black panel window. */
    K40_GUI_FillRectColor(rect->x0, rect->y0, rect->x1, rect->y1, BLACK);
}

/* Controller status. */
#define FOCUS_DISPLAY_STATUS_MAX_AGE 100U

enum {
    FOCUS_CONTROLLER_IDLE = 0,
    FOCUS_CONTROLLER_RUN,
    FOCUS_CONTROLLER_JOG,
    FOCUS_CONTROLLER_HOLD,
    FOCUS_CONTROLLER_ALARM,
    FOCUS_CONTROLLER_DOOR,
    FOCUS_CONTROLLER_HOMING,
    FOCUS_CONTROLLER_CHECK,
    FOCUS_CONTROLLER_SLEEP,
    FOCUS_CONTROLLER_UNKNOWN = 0xFF
};

static uint8_t focusControllerStatus(const char *state)
{
    if(strcmp(state, "Idle") == 0)
        return FOCUS_CONTROLLER_IDLE;
    if(strcmp(state, "Run") == 0)
        return FOCUS_CONTROLLER_RUN;
    if(strcmp(state, "Jog") == 0)
        return FOCUS_CONTROLLER_JOG;
    if(strcmp(state, "Hold") == 0)
        return FOCUS_CONTROLLER_HOLD;
    if(strcmp(state, "Alarm") == 0)
        return FOCUS_CONTROLLER_ALARM;
    if(strcmp(state, "Door") == 0)
        return FOCUS_CONTROLLER_DOOR;

    if(strcmp(state, "Home") == 0 ||
       strcmp(state, "Homing") == 0)
        return FOCUS_CONTROLLER_HOMING;

    if(strcmp(state, "Check") == 0)
        return FOCUS_CONTROLLER_CHECK;
    if(strcmp(state, "Sleep") == 0)
        return FOCUS_CONTROLLER_SLEEP;

    return FOCUS_CONTROLLER_UNKNOWN;
}

static void focusDrawStatus(bool forceRedraw,
                            uint32_t backgroundAddress)
{
    bool connected =
        parseAckConnectionFresh(FOCUS_DISPLAY_STATUS_MAX_AGE);

    uint8_t connectionState = connected ? 0U : 1U;

    uint8_t controllerState = connected
        ? focusControllerStatus(parseAckMachineState())
        : FOCUS_CONTROLLER_UNKNOWN;

    static uint8_t oldConnection = 0xFFU;
    static uint8_t oldController = 0xFEU;

    if(forceRedraw || oldConnection != connectionState)
    {
        MAINPAGE_DrawConnectionStatus(connectionState);
        oldConnection = connectionState;
    }

    if(forceRedraw || oldController != controllerState)
    {
        if(controllerState == FOCUS_CONTROLLER_UNKNOWN)
        {
            const K40_GUI_RECT statusRect = {32, 297, 390, 315};
            focusRestoreRect(backgroundAddress, &statusRect);
        }
        else
        {
            MAINPAGE_DrawBottomStatus(controllerState);
        }

        oldController = controllerState;
    }
}

static void focusDrawSegmentValue(const K40_GUI_RECT *rect,
                                  float value, bool valid,
                                  uint8_t preferredHeight,
                                  bool autoResize,
                                  uint32_t backgroundAddress)
{
    char text[12];
    uint8_t length = focusFormatValue(value, valid, text);
    uint8_t height = preferredHeight;
    uint8_t digitWidth;
    uint16_t totalWidth = 0;
    uint16_t x;
    uint16_t y;
    FOCUS_DIGIT_CACHE *cache = NULL;

    for(uint8_t i = 0U; i < FOCUS_DIGIT_CACHE_COUNT; i++)
    {
        FOCUS_DIGIT_CACHE *entry = &focusDigitCache[i];

        if(entry->valid &&
           entry->backgroundAddress == backgroundAddress &&
           entry->rect.x0 == rect->x0 && entry->rect.y0 == rect->y0 &&
           entry->rect.x1 == rect->x1 && entry->rect.y1 == rect->y1)
        {
            cache = entry;
            break;
        }

        if(cache == NULL && !entry->valid)
            cache = entry;
    }

    if(cache != NULL && cache->valid &&
       cache->backgroundAddress == backgroundAddress &&
       cache->rect.x0 == rect->x0 && cache->rect.y0 == rect->y0 &&
       cache->rect.x1 == rect->x1 && cache->rect.y1 == rect->y1 &&
       strcmp(cache->text, text) == 0)
        return;

    while(autoResize && height >= 18U)
    {
        digitWidth = (uint8_t)((height * 9U) / 17U);
        totalWidth = 0;

        for(uint8_t i = 0; i < length; i++)
        {
            if(text[i] == '.')
                totalWidth += height / 6U;
            else if(text[i] == '-')
                totalWidth += digitWidth - 2U;
            else
                totalWidth += digitWidth;

            if(i + 1U < length)
                totalWidth += 2U;
        }

        if(totalWidth <= (uint16_t)(rect->x1 - rect->x0))
            break;

        height = (uint8_t)(height - 2U);
    }

    if(height < 18U)
        height = 18U;

    digitWidth = (uint8_t)((height * 9U) / 17U);
    totalWidth = 0;

    for(uint8_t i = 0; i < length; i++)
    {
        totalWidth += (text[i] == '.') ? height / 6U
                    : (text[i] == '-') ? digitWidth - 2U
                    : digitWidth;

        if(i + 1U < length)
            totalWidth += 2U;
    }

    focusRestoreRect(backgroundAddress, rect);

    x = rect->x0 + ((rect->x1 - rect->x0) > totalWidth
        ? ((rect->x1 - rect->x0) - totalWidth) / 2U
        : 0U);

    y = rect->y0 + ((rect->y1 - rect->y0) > height
        ? ((rect->y1 - rect->y0) - height) / 2U
        : 0U);

    for(uint8_t i = 0; i < length; i++)
    {
        focusDrawSegmentChar(x, y, height, text[i]);

        if(text[i] == '.')
            x += height / 6U;
        else if(text[i] == '-')
            x += digitWidth - 2U;
        else
            x += digitWidth;

        if(i + 1U < length)
            x += 2U;
    }

    if(cache == NULL)
        cache = &focusDigitCache[0];

    cache->valid = true;
    cache->backgroundAddress = backgroundAddress;
    cache->rect = *rect;
    memcpy(cache->text, text, (size_t)length + 1U);
}

/* MAIN FOCUS SCREEN */

static void focusDrawMainValues(void)
{
    K40_GUI_RECT zeroRect = {64, 139, 141, 171};
    K40_GUI_RECT thicknessRect = {238, 139, 296, 171};
    K40_GUI_RECT currentRect = {370, 139, 435, 171};

    float x = 0.0f, y = 0.0f, z = 0.0f;

    bool mposValid = parseAckGetFreshMPos(
        FOCUS_STATUS_MAX_AGE, &x, &y, &z);

    focusDrawSegmentValue(
        &zeroRect,
        focusData.profile[selectedProfile].zeroFocusMm,
        focusData.profile[selectedProfile].calibrated != 0U,
        20U, true, FOCUS_SCENE_MAIN_ID);

    focusDrawSegmentValue(
        &thicknessRect,
        focusData.materialThicknessMm,
        focusData.thicknessValid != 0U,
        20U, true, FOCUS_SCENE_MAIN_ID);

    focusDrawSegmentValue(
        &currentRect, z, mposValid,
        20U, true, FOCUS_SCENE_MAIN_ID);
}

static void focusDrawMainLensButton(uint8_t index)
{
    const uint16_t x[3] = {56, 184, 313};

    uint32_t address;
    uint16_t y;
    uint16_t width;
    uint16_t height;

    if(!focusData.profile[index].calibrated)
    {
        static const uint32_t grey[3] = {
            KF_FOCUS_GREY_LENS_1_ADDR,
            KF_FOCUS_GREY_LENS_2_ADDR,
            KF_FOCUS_GREY_LENS_3_ADDR
        };

        address = grey[index];
        y = 68;
        width = 110;
        height = 43;
    }
    else if(index == selectedProfile)
    {
        static const uint32_t green[3] = {
            KF_FOCUS_GREEN_LENS_1_ADDR,
            KF_FOCUS_GREEN_LENS_2_ADDR,
            KF_FOCUS_GREEN_LENS_3_ADDR
        };

        address = green[index];
        y = 68;
        width = 110;
        height = 43;
    }
    else
    {
        static const uint32_t orange[3] = {
            KF_FOCUS_ORANGE_LENS_1_ADDR,
            KF_FOCUS_ORANGE_LENS_2_ADDR,
            KF_FOCUS_ORANGE_LENS_3_ADDR
        };

        address = orange[index];
        y = 68;
        width = 110;
        height = 43;
    }

    CUSTOM_DrawBitmap(x[index], y, width, height, address);
}

static void focusDrawMainButtons(void)
{
    for(uint8_t i = 0; i < 3; i++)
        focusDrawMainLensButton(i);

    CUSTOM_DrawBitmap(13, 186, 158, 38,
        focusCanGoToFocus()
            ? KF_FOCUS_ORANGE_GO_TO_FOCUS_ADDR
            : KF_FOCUS_GREY_GO_TO_FOCUS_ADDR);

    /* Calibration and thickness setup must remain accessible even before
     * the first lens profile has been calibrated. */
    CUSTOM_DrawBitmap(180, 186, 140, 38,
                      KF_FOCUS_ORANGE_LENS_SETUP_ADDR);
    CUSTOM_DrawBitmap(327, 186, 141, 38,
                      KF_FOCUS_ORANGE_THICKNESS_ADDR);
}

static void focusDrawMainScene(void)
{
    focusInvalidateDigitCache();
    FOCUSPAGE_ReadDisplay();

    focusDrawMainButtons();
    focusDrawMainValues();
}

/* LENS SETUP SCREEN */

/*
 * Selected lens: GREEN.
 * Other lenses: ORANGE.
 *
 * All assets belong to the LENSSETUP family.
 */
static void focusDrawLensButtons(void)
{
    const uint16_t x[3] = {55, 184, 313};

    static const uint32_t green[3] = {
        KF_LENSSETUP_GREEN_LENS_1_ADDR,
        KF_LENSSETUP_GREEN_LENS_2_ADDR,
        KF_LENSSETUP_GREEN_LENS_3_ADDR
    };

    static const uint32_t orange[3] = {
        KF_LENSSETUP_ORANGE_LENS_1_ADDR,
        KF_LENSSETUP_ORANGE_LENS_2_ADDR,
        KF_LENSSETUP_ORANGE_LENS_3_ADDR
    };

    for(uint8_t i = 0; i < 3; i++)
    {
        CUSTOM_DrawBitmap(
            x[i], 67, 112, 44,
            (i == selectedProfile) ? green[i] : orange[i]);
    }
}

/*
 * Selected movement step: GREEN.
 * Other movement steps: ORANGE.
 */
static void focusDrawLensStepButtons(void)
{
    const uint16_t x[3] = {18, 80, 142};

    static const uint32_t orange[3] = {
        KF_LENSSETUP_ORANGE_STEP_0_01_ADDR,
        KF_LENSSETUP_ORANGE_STEP_0_1_ADDR,
        KF_LENSSETUP_ORANGE_STEP_1MM_ADDR
    };

    static const uint32_t green[3] = {
        KF_LENSSETUP_GREEN_STEP_0_01_ADDR,
        KF_LENSSETUP_GREEN_STEP_0_1_ADDR,
        KF_LENSSETUP_GREEN_STEP_1MM_ADDR
    };

    for(uint8_t i = 0; i < 3; i++)
    {
        CUSTOM_DrawBitmap(
            x[i], 170, 58, 43,
            (i == lensStepIndex) ? green[i] : orange[i]);
    }
}

/* Green touch feedback for Lens Setup profile and step buttons. */
static void focusDrawLensTouchButton(uint8_t key, bool pressed)
{
    static const uint16_t profileX[3] = {55, 184, 313};
    static const uint32_t profileGreen[3] = {
        KF_LENSSETUP_GREEN_LENS_1_ADDR,
        KF_LENSSETUP_GREEN_LENS_2_ADDR,
        KF_LENSSETUP_GREEN_LENS_3_ADDR
    };
    static const uint16_t stepX[3] = {18, 80, 142};
    static const uint32_t stepGreen[3] = {
        KF_LENSSETUP_GREEN_STEP_0_01_ADDR,
        KF_LENSSETUP_GREEN_STEP_0_1_ADDR,
        KF_LENSSETUP_GREEN_STEP_1MM_ADDR
    };

    if(key <= 2U)
    {
        if(pressed)
            CUSTOM_DrawBitmap(profileX[key], 67, 112, 44,
                              profileGreen[key]);
        else
            focusDrawLensButtons();
    }
    else if(key <= 5U)
    {
        uint8_t index = (uint8_t)(key - 3U);

        if(pressed)
            CUSTOM_DrawBitmap(stepX[index], 170, 58, 43,
                              stepGreen[index]);
        else
            focusDrawLensStepButtons();
    }
}

/*
 * Lens Setup action buttons.
 *
 * pressed = true  -> GREEN asset
 * pressed = false -> ORANGE asset
 */
static void focusDrawLensActionButton(uint8_t key, bool pressed)
{
    uint32_t address;
    uint16_t x;
    uint16_t y;
    uint16_t width;
    uint16_t height;

    switch(key)
    {
        case 6:
            address = !focusLensActionsAllowed()
                ? KF_LENSSETUP_GREY_Z_UP_ADDR
                : (pressed ? KF_LENSSETUP_GREEN_Z_UP_ADDR
                           : KF_LENSSETUP_ORANGE_Z_UP_ADDR);

            x = 233;
            y = 132;
            width = 87;
            height = 43;
            break;

        case 7:
            address = !focusLensActionsAllowed()
                ? KF_LENSSETUP_GREY_Z_DOWN_ADDR
                : (pressed ? KF_LENSSETUP_GREEN_Z_DOWN_ADDR
                           : KF_LENSSETUP_ORANGE_Z_DOWN_ADDR);

            x = 233;
            y = 183;
            width = 87;
            height = 41;
            break;

        case 8:
            /* Keep the normal green release feedback even though saving the
             * new zero immediately makes the action unavailable/grey. */
            address = pressed
                ? KF_LENSSETUP_GREEN_SET_0_FOCUS_ADDR
                : ((!focusLensActionsAllowed() || !focusZeroSaveNeeded())
                    ? KF_LENSSETUP_GREY_SET_0_FOCUS_ADDR
                    : KF_LENSSETUP_ORANGE_SET_0_FOCUS_ADDR);

            x = 327;
            y = 186;
            width = 142;
            height = 38;
            break;

        default:
            return;
    }

    CUSTOM_DrawBitmap(x, y, width, height, address);
}

static void focusDrawLensValues(void)
{
    K40_GUI_RECT zRect = {370, 139, 435, 171};

    float x = 0.0f, y = 0.0f, z = 0.0f;

    bool valid = parseAckGetFreshMPos(
        FOCUS_STATUS_MAX_AGE, &x, &y, &z);

    focusDrawSegmentValue(
        &zRect, z, valid, 20U, true, FOCUS_SCENE_LENSETUP_ID);
}

static void focusDrawLensSetupScene(void)
{
    focusInvalidateDigitCache();
    LENSETUPPAGE_ReadDisplay();

    focusDrawLensButtons();
    focusDrawLensStepButtons();

    focusDrawLensActionButton(6, false);
    focusDrawLensActionButton(7, false);
    focusDrawLensActionButton(8, false);

    CUSTOM_DrawBitmap(219U, 229U, M_BTN_TEST_LASER_WIDTH,
                      M_BTN_TEST_LASER_HEIGHT, M_BTN_TEST_LASER_ADDR);

    focusDrawLensValues();
}

/* THICKNESS SCREEN */

static void focusDrawThicknessButtons(void)
{
    CUSTOM_DrawBitmap(54, 86, 70, 48,
                      KF_THICKNESS_ORANGE_MINUS_ADDR);

    CUSTOM_DrawBitmap(356, 86, 70, 48,
                      KF_THICKNESS_ORANGE_PLUS_ADDR);

    if(thicknessStepIndex == 0)
        CUSTOM_DrawBitmap(123, 171, 51, 43,
                          KF_THICKNESS_GREEN_STEP_0_1_ADDR);
    else
        CUSTOM_DrawBitmap(123, 171, 51, 43,
                          KF_THICKNESS_ORANGE_STEP_0_1_ADDR);

    if(thicknessStepIndex == 1)
        CUSTOM_DrawBitmap(179, 171, 55, 43,
                          KF_THICKNESS_GREEN_STEP_1MM_ADDR);
    else
        CUSTOM_DrawBitmap(179, 171, 55, 43,
                          KF_THICKNESS_ORANGE_STEP_1MM_ADDR);

    focusDrawThicknessSaveButton(false);
}

static void focusDrawThicknessValue(float value, bool valid)
{
    K40_GUI_RECT rect = {190, 101, 287, 143};

    focusDrawSegmentValue(
        &rect, value, valid, 20U, true, FOCUS_SCENE_THICKNESS_ID);
}

static void focusDrawThicknessScene(float workingThickness)
{
    focusInvalidateDigitCache();
    THICKNESSPAGE_ReadDisplay();

    focusDrawThicknessButtons();
    focusDrawThicknessValue(workingThickness, true);
}

/* PERIODIC DISPLAY REFRESH */

static void focusDrawMainRefresh(void)
{
    focusDrawMainValues();
}

static void focusDrawLensRefresh(void)
{
    focusDrawLensValues();
}

/* MOTION AND STORAGE */

static bool focusMoveTo(float target)
{
    return GrblComm_QueueFormatted("G21 G53 G1 Z%.3f F%d\n",
                    target, FOCUS_Z_FEED);
}

static void focusGoToSelected(void)
{
    float currentZ;
    float maxTravel;
    float targetZ;

    if(!focusData.profile[selectedProfile].calibrated)
    {
        return;
    }

    if(!focusData.thicknessValid)
    {
        return;
    }

    if(!focusMotionReady(&currentZ, &maxTravel, true))
    {
        return;
    }

    if(focusData.profile[selectedProfile].zeroFocusMm < -maxTravel ||
       focusData.profile[selectedProfile].zeroFocusMm > 0.0f)
    {
        return;
    }

    targetZ = focusData.profile[selectedProfile].zeroFocusMm
            - focusData.materialThicknessMm;

    if(targetZ < -maxTravel || targetZ > 0.0f ||
       targetZ != targetZ)
    {
        return;
    }

    focusMoveTo(targetZ);
}

static void focusJogSelected(bool positive)
{
    float currentZ;
    float maxTravel;
    float targetZ;

    if(!focusMotionReady(&currentZ, &maxTravel, true))
    {
        return;
    }

    targetZ = currentZ + (positive
        ? lensSteps[lensStepIndex]
        : -lensSteps[lensStepIndex]);

    if(targetZ > 0.0f)
        targetZ = 0.0f;

    if(targetZ < -maxTravel)
        targetZ = -maxTravel;

    if(targetZ == currentZ)
    {
        return;
    }

    focusMoveTo(targetZ);
}

static void focusSaveZero(void)
{
    FOCUS_DATA candidate;
    float currentZ;
    float maxTravel;

    if(!focusMotionReady(&currentZ, &maxTravel, true))
    {
        return;
    }

    if(currentZ < -maxTravel || currentZ > 0.0f)
    {
        return;
    }

    /* Avoid an unnecessary SPI Flash write when the saved zero is unchanged. */
    if(focusData.profile[selectedProfile].calibrated &&
       fabsf(currentZ - focusData.profile[selectedProfile].zeroFocusMm)
           <= 0.0005f)
    {
        return;
    }

    candidate = focusData;
    candidate.profile[selectedProfile].zeroFocusMm = currentZ;
    candidate.profile[selectedProfile].calibrated = 1U;

    if(FocusStore_Save(&candidate))
        focusData = candidate;
}

static bool focusSaveThickness(float thickness)
{
    FOCUS_DATA candidate;

    /* Never write SPI Flash when the working value matches the saved value. */
    if(!focusThicknessHasChanges(thickness))
        return false;

    /* Material thickness is independent of controller Z travel. */
    if(thickness < 0.0f || thickness > 9999.99f ||
       thickness != thickness)
    {
        return false;
    }

    candidate = focusData;
    candidate.materialThicknessMm = thickness;
    candidate.thicknessValid = 1U;

    if(FocusStore_Save(&candidate))
    {
        focusData = candidate;
        return true;
    }
    return false;
}

/* LENS SETUP MENU */

static void menuLensSetup(void)
{
    uint16_t key;
    uint32_t lastRefresh = OS_GetTime();

    TSC_ReDrawTouchItem = focusNoTouchRedraw;
    focusResetTouchFeedback();
    lensTouchFeedbackEnabled = true;

    lensActionAvailabilityKnown = false;
    focusDrawLensSetupScene();
    focusUpdateLensActionAvailability(true);
    K40_ExitButton_InitCustomStates(
        9U, 344U, 249U,
        MP_BACK_PRESSED_WIDTH, MP_BACK_PRESSED_HEIGHT,
        MP_BACK_NORMAL_ADDR, 344U, 249U,
        MP_BACK_NORMAL_WIDTH, MP_BACK_NORMAL_HEIGHT,
        MP_BACK_PRESSED_ADDR);
    focusDrawStatus(true, FOCUS_SCENE_LENSETUP_ID);

    while(infoMenu.menu[infoMenu.cur] == menuLensSetup)
    {
            focusUpdateLensActionAvailability(false);

        key = KEY_GetValue(
            (uint8_t)(sizeof(lensSetupTouchRect) /
                      sizeof(lensSetupTouchRect[0])),
            lensSetupTouchRect);

        switch(key)
        {
            case 0:
            case 1:
            case 2:
                selectedProfile = (uint8_t)key;

                focusDrawLensButtons();
                focusDrawLensValues();
                break;

            case 3:
            case 4:
            case 5:
                lensStepIndex = (uint8_t)(key - 3U);

                focusDrawLensStepButtons();
                break;

            case 6:
                if(focusLensActionsAllowed())
                    focusJogSelected(true);
                break;

            case 7:
                if(focusLensActionsAllowed())
                    focusJogSelected(false);
                break;

            case 8:
                if(focusLensActionsAllowed())
                    focusSaveZero();
                break;

            case 9:
                /* Back after the 500 ms release feedback. */
                break;

            case 10:
                if(infoMenu.cur + 1U < MAX_MENU_DEPTH)
                    infoMenu.menu[++infoMenu.cur] = menuSettings;
                break;

            case 11:
                if(infoMenu.cur + 1U < MAX_MENU_DEPTH)
                    infoMenu.menu[++infoMenu.cur] = menuLaser;
                break;

            default:
                break;
        }

        focusUpdateLensActionAvailability(false);
        focusKeepReleasedFeedback(2U, key);
        focusUpdateTouchFeedback(2U);

        if(K40_ExitButton_ShouldExit())
            infoMenu.cur--;

        if((uint32_t)(OS_GetTime() - lastRefresh) >=
           FOCUS_DISPLAY_REFRESH)
        {
            focusDrawLensRefresh();
            focusDrawStatus(false, FOCUS_SCENE_LENSETUP_ID);

            lastRefresh = OS_GetTime();
        }

        loopProcess();
    }

    lensTouchFeedbackEnabled = false;
    focusResetTouchFeedback();
}

/* THICKNESS MENU */

static void menuThickness(void)
{
    uint16_t key;
    uint32_t lastRefresh = OS_GetTime();

    float workingThickness = focusData.thicknessValid
        ? focusData.materialThicknessMm : 0.0f;

    thicknessValueDirty = focusThicknessHasChanges(workingThickness);
    TSC_ReDrawTouchItem = focusNoTouchRedraw;
    focusResetTouchFeedback();
    thicknessTouchFeedbackEnabled = true;

    focusDrawThicknessScene(workingThickness);
    K40_ExitButton_InitCustomStates(
        5U, 344U, 250U,
        MP_BACK_PRESSED_WIDTH, MP_BACK_PRESSED_HEIGHT,
        MP_BACK_NORMAL_ADDR, 344U, 250U,
        MP_BACK_NORMAL_WIDTH, MP_BACK_NORMAL_HEIGHT,
        MP_BACK_PRESSED_ADDR);
    focusDrawStatus(true, FOCUS_SCENE_THICKNESS_ID);

    while(infoMenu.menu[infoMenu.cur] == menuThickness)
    {
        key = KEY_GetValue(
            (uint8_t)(sizeof(thicknessTouchRect) /
                      sizeof(thicknessTouchRect[0])),
            thicknessTouchRect);

        /* A grey SAVE is inert even if a stale touch event is delivered. */
        if(key == 4U && !focusThicknessHasChanges(workingThickness))
            key = IDLE_TOUCH;

        if(focusDelayedActionPending)
            key = IDLE_TOUCH;

        switch(key)
        {
            case 0:
            {
                float previousThickness = workingThickness;

                workingThickness -=
                    thicknessSteps[thicknessStepIndex];

                if(workingThickness < 0.0f)
                    workingThickness = 0.0f;

                thicknessValueDirty =
                    focusData.thicknessValid
                    ? fabsf(workingThickness -
                            focusData.materialThicknessMm) > 0.0005f
                    : fabsf(workingThickness) > 0.0005f;

                if(fabsf(workingThickness - previousThickness) > 0.0005f)
                    focusDrawThicknessValue(workingThickness, true);

                focusDrawThicknessButtons();
                break;
            }

            case 1:
            {
                float previousThickness = workingThickness;

                workingThickness +=
                    thicknessSteps[thicknessStepIndex];

                /* Keep the value within the supported display precision. */
                if(workingThickness > 9999.99f)
                    workingThickness = 9999.99f;

                thicknessValueDirty =
                    focusData.thicknessValid
                    ? fabsf(workingThickness -
                            focusData.materialThicknessMm) > 0.0005f
                    : fabsf(workingThickness) > 0.0005f;

                if(fabsf(workingThickness - previousThickness) > 0.0005f)
                    focusDrawThicknessValue(workingThickness, true);

                focusDrawThicknessButtons();
                break;
            }

            case 2:
                thicknessStepIndex = 0U;
                focusDrawThicknessButtons();
                break;

            case 3:
                thicknessStepIndex = 1U;
                focusDrawThicknessButtons();
                break;

            case 4:
                /* Save is executed after the release feedback interval. */
                break;

            case 5:
                /* Exit after the 500 ms release feedback. */
                break;

            case 6:
                infoMenu.menu[++infoMenu.cur] = menuSettings;
                break;

            default:
                break;
        }

        focusKeepReleasedFeedback(3U, key);

        if(focusDelayedActionReady(3U, 4U))
        {
            if(focusSaveThickness(workingThickness))
                thicknessValueDirty = false;

            focusClearDelayedAction();
            focusDrawThicknessButtons();
        }

        focusUpdateTouchFeedback(3U);

        if(K40_ExitButton_ShouldExit())
            infoMenu.cur--;

        if((uint32_t)(OS_GetTime() - lastRefresh) >=
           FOCUS_DISPLAY_REFRESH)
        {
            focusDrawStatus(false, FOCUS_SCENE_THICKNESS_ID);

            lastRefresh = OS_GetTime();
        }

        loopProcess();
    }

    thicknessTouchFeedbackEnabled = false;
    focusResetTouchFeedback();
}

/* MAIN FOCUS MENU */

void menuFocus(void)
{
    uint16_t key;
    uint32_t lastRefresh = OS_GetTime();

    focusLoadData();
    focusSelectFirstCalibrated();

    TSC_ReDrawTouchItem = focusNoTouchRedraw;
    focusResetTouchFeedback();
    mainTouchFeedbackEnabled = true;

    focusDrawMainScene();
    K40_ExitButton_Init(6U, 364U, 229U);
    focusDrawStatus(true, FOCUS_SCENE_MAIN_ID);

    while(infoMenu.menu[infoMenu.cur] == menuFocus)
    {
        uint8_t previousSelection = selectedProfile;

            focusSelectFirstCalibrated();

        if(previousSelection != selectedProfile)
        {
            focusDrawMainButtons();
            focusDrawMainValues();
        }

        key = KEY_GetValue(
            (uint8_t)(sizeof(focusTouchRect) /
                      sizeof(focusTouchRect[0])),
            focusTouchRect);

        if(focusDelayedActionPending)
            key = IDLE_TOUCH;

        switch(key)
        {
            case 0:
            case 1:
            case 2:
                if(focusData.profile[key].calibrated)
                {
                    selectedProfile = (uint8_t)key;

                    focusDrawMainButtons();
                    focusDrawMainValues();
                }
                break;

            case 3:
                focusGoToSelected();
                break;

            case 4:
            case 5:
                /* Submenu entry is executed after the release feedback interval. */
                break;

            case 6:
                /* Exit after the 500 ms release feedback. */
                break;

            case 7:
                infoMenu.menu[++infoMenu.cur] = menuSettings;
                break;

            default:
                break;
        }

        focusKeepReleasedFeedback(1U, key);

        if(focusDelayedActionReady(1U, 4U))
        {
            focusClearDelayedAction();
            infoMenu.menu[++infoMenu.cur] = menuLensSetup;
        }
        else if(focusDelayedActionReady(1U, 5U))
        {
            focusClearDelayedAction();
            infoMenu.menu[++infoMenu.cur] = menuThickness;
        }

        focusUpdateTouchFeedback(1U);

        if(K40_ExitButton_ShouldExit())
            infoMenu.cur--;

        if((uint32_t)(OS_GetTime() - lastRefresh) >=
           FOCUS_DISPLAY_REFRESH)
        {
            focusDrawMainRefresh();
            focusDrawStatus(false, FOCUS_SCENE_MAIN_ID);

            lastRefresh = OS_GetTime();
        }

        loopProcess();
    }

    mainTouchFeedbackEnabled = false;
}