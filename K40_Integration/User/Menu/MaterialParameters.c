#include "MaterialParameters.h"
#include "includes.h"
#include "touch_process.h"
#include "ExitButton.h"
#include "Focus.h"
#include "flashStore.h"

/*
 * Material Parameters uses the two supplied 09_P_ assets for its central
 * area only.  The shared K40 top/bottom bars are always drawn by the common
 * firmware assets and are never baked into or overwritten by these BMPs.
 */
#define MP_WHITE                 0xFFFFU
#define MP_RED                   0xF800U
#define MP_SEGMENT_COLOR         0xDFFFU /* Same seven-segment cyan as Focus/coordinates. */
#define MP_PARAMETER_X           0U
#define MP_PARAMETER_Y           50U
#define MP_PARAMETER_WIDTH       480U
#define MP_PARAMETER_HEIGHT      240U
#define MP_DEFAULTS_X            0U
#define MP_DEFAULTS_Y            50U
#define MP_DEFAULTS_WIDTH        480U
#define MP_DEFAULTS_HEIGHT       240U
#define MP_KEYPAD_X              0U
#define MP_KEYPAD_Y              58U
#define MP_KEYPAD_WIDTH          480U
#define MP_KEYPAD_HEIGHT         219U
#define MP_STATUS_REFRESH_TICKS  25U
#define MP_MAX_INPUT_CHARS       6U
#define MP_MAX_INTEGER_DIGITS    5U
#define MP_MAX_FRACTION_DIGITS   2U
/* Coordinates follow the supplied scene maps, translated by the 54px header. */
#define MP_MATRIX_ICON_Y         226U
#define MP_BACK_BUTTON_Y         246U

typedef enum
{
    MP_FIELD_SPEED_MIN = 0,
    MP_FIELD_SPEED_MAX,
    MP_FIELD_POWER_MIN,
    MP_FIELD_POWER_MAX,
    MP_FIELD_WIDTH,
    MP_FIELD_HEIGHT,
    MP_FIELD_DEFAULT_CUT_MIN_SPEED,
    MP_FIELD_DEFAULT_CUT_MAX_SPEED,
    MP_FIELD_DEFAULT_CUT_MIN_POWER,
    MP_FIELD_DEFAULT_CUT_MAX_POWER,
    MP_FIELD_DEFAULT_ENGRAVE_MIN_SPEED,
    MP_FIELD_DEFAULT_ENGRAVE_MAX_SPEED,
    MP_FIELD_DEFAULT_ENGRAVE_MIN_POWER,
    MP_FIELD_DEFAULT_ENGRAVE_MAX_POWER,
    MP_FIELD_DEFAULT_AREA_HEIGHT,
    MP_FIELD_DEFAULT_AREA_WIDTH,
    MP_FIELD_DEFAULT_TEXT_SPEED,
    MP_FIELD_DEFAULT_TEXT_POWER,
    MP_FIELD_DEFAULT_PERIMETER_SPEED,
    MP_FIELD_DEFAULT_PERIMETER_POWER
} MP_FIELD;

typedef enum
{
    MP_KEYPAD_ACCEPTED = 0,
    MP_KEYPAD_OPEN_SETUP
} MP_KEYPAD_RESULT;

MATERIAL_TEST_SETTINGS materialTestSettings;
MATERIAL_TEST_DEFAULTS materialTestDefaults = {
    200U, 1200U, 10U, 100U,
    200U, 1200U, 10U, 100U,
    60U, 80U, 1200U, 50U, 200U, 100U
};
static u8 materialTestSettingsReady = 0U;
/* The approved default is 5x5, so show its yellow selected-state artwork
 * immediately when the Material Parameters scene opens. */
static bool mpGridSelectionActive = true;

void materialTestSettingsInit(void)
{
    if(materialTestSettingsReady)
        return;

    /* Initial values match the approved Material Test layout (5x5 default). */
    materialTestSettings.speedMin = 200U;
    materialTestSettings.speedMax = 1200U;
    materialTestSettings.powerMin = 10U;
    materialTestSettings.powerMax = 100U;
    materialTestSettings.powerText = 50U;
    materialTestSettings.gridSize = 5U;
    materialTestSettings.engraveMode = 0U;
    materialTestSettings.widthMm = 80.0f;
    materialTestSettings.heightMm = 60.0f;
    materialTestSettings.textSpeed = materialTestDefaults.textSpeed;
    materialTestSettings.perimeterSpeed = materialTestDefaults.perimeterSpeed;
    materialTestSettings.perimeterPower = materialTestDefaults.perimeterPower;
    materialTestSettingsReady = 1U;
}

void materialTestApplyDefaults(void)
{
    materialTestSettings.speedMin = materialTestSettings.engraveMode
        ? materialTestDefaults.engraveSpeedMin : materialTestDefaults.cutSpeedMin;
    materialTestSettings.speedMax = materialTestSettings.engraveMode
        ? materialTestDefaults.engraveSpeedMax : materialTestDefaults.cutSpeedMax;
    materialTestSettings.powerMin = materialTestSettings.engraveMode
        ? materialTestDefaults.engravePowerMin : materialTestDefaults.cutPowerMin;
    materialTestSettings.powerMax = materialTestSettings.engraveMode
        ? materialTestDefaults.engravePowerMax : materialTestDefaults.cutPowerMax;
    materialTestSettings.widthMm = (float)materialTestDefaults.areaWidthMm;
    materialTestSettings.heightMm = (float)materialTestDefaults.areaHeightMm;
    materialTestSettings.powerText = materialTestDefaults.textPower;
    materialTestSettings.textSpeed = materialTestDefaults.textSpeed;
    materialTestSettings.perimeterSpeed = materialTestDefaults.perimeterSpeed;
    materialTestSettings.perimeterPower = materialTestDefaults.perimeterPower;
}

void materialTestApplyModeDefaults(void)
{
    materialTestSettings.speedMin = materialTestSettings.engraveMode
        ? materialTestDefaults.engraveSpeedMin : materialTestDefaults.cutSpeedMin;
    materialTestSettings.speedMax = materialTestSettings.engraveMode
        ? materialTestDefaults.engraveSpeedMax : materialTestDefaults.cutSpeedMax;
    materialTestSettings.powerMin = materialTestSettings.engraveMode
        ? materialTestDefaults.engravePowerMin : materialTestDefaults.cutPowerMin;
    materialTestSettings.powerMax = materialTestSettings.engraveMode
        ? materialTestDefaults.engravePowerMax : materialTestDefaults.cutPowerMax;
}

enum
{
    MP_TOUCH_SPEED_MIN = 0,
    MP_TOUCH_SPEED_MAX,
    MP_TOUCH_POWER_MIN,
    MP_TOUCH_POWER_MAX,
    MP_TOUCH_HEIGHT, /* left H field */
    MP_TOUCH_WIDTH,  /* right W field */
    MP_TOUCH_GRID_3,
    MP_TOUCH_GRID_5,
    MP_TOUCH_GRID_7,
    MP_TOUCH_DEFAULTS,
    MP_TOUCH_BACK,
    MP_TOUCH_SETUP
};

enum
{
    MP_DEFAULT_CUT_MIN_SPEED = 0,
    MP_DEFAULT_CUT_MAX_SPEED,
    MP_DEFAULT_CUT_MIN_POWER,
    MP_DEFAULT_CUT_MAX_POWER,
    MP_DEFAULT_ENGRAVE_MIN_SPEED,
    MP_DEFAULT_ENGRAVE_MAX_SPEED,
    MP_DEFAULT_ENGRAVE_MIN_POWER,
    MP_DEFAULT_ENGRAVE_MAX_POWER,
    MP_DEFAULT_AREA_HEIGHT,
    MP_DEFAULT_AREA_WIDTH,
    MP_DEFAULT_TEXT_SPEED,
    MP_DEFAULT_TEXT_POWER,
    MP_DEFAULT_PERIMETER_SPEED,
    MP_DEFAULT_PERIMETER_POWER,
    MP_DEFAULT_BACK,
    MP_DEFAULT_SETUP
};

/* Coordinates follow 09_P_TestMatParam_map.txt, translated by the 54px header. */
static const K40_GUI_RECT mpParameterTouchRects[] = {
    {170U,  65U, 252U,  90U}, /* SPEED MIN */
    {170U,  98U, 252U, 123U}, /* SPEED MAX */
    {170U, 147U, 252U, 172U}, /* POWER MIN */
    {170U, 180U, 252U, 205U}, /* POWER MAX */
    {282U,  81U, 362U, 106U}, /* HEIGHT / H */
    {378U,  81U, 458U, 106U}, /* WIDTH / W */
    {  6U, 220U,  92U, 284U}, /* MATRIX 3x3 */
    { 92U, 220U, 176U, 284U}, /* MATRIX 5x5 */
    {176U, 220U, 261U, 284U}, /* MATRIX 7x7 */
    {267U, 248U, 337U, 285U}, /* DEFAULTS */
    {344U, MP_BACK_BUTTON_Y, 479U, 284U}, /* BACK */
    {390U,   0U, 478U,  44U}  /* Common header SETUP */
};

static const K40_GUI_RECT mpDefaultsTouchRects[] = {
    { 13U,  93U,  71U, 118U}, /* CUT MIN SPEED */
    { 77U,  93U, 135U, 118U}, /* CUT MAX SPEED */
    {145U,  93U, 203U, 118U}, /* CUT MIN POWER */
    {209U,  93U, 267U, 118U}, /* CUT MAX POWER */
    { 13U, 171U,  71U, 196U}, /* ENGRAVE MIN SPEED */
    { 77U, 171U, 135U, 196U}, /* ENGRAVE MAX SPEED */
    {145U, 171U, 203U, 196U}, /* ENGRAVE MIN POWER */
    {209U, 171U, 267U, 196U}, /* ENGRAVE MAX POWER */
    { 13U, 249U, 135U, 274U}, /* TEST AREA H */
    {145U, 249U, 267U, 274U}, /* TEST AREA W */
    {378U,  88U, 466U, 113U}, /* TEXT SPEED */
    {378U, 117U, 466U, 142U}, /* TEXT POWER */
    {378U, 183U, 466U, 208U}, /* PERIMETER SPEED */
    {378U, 212U, 466U, 237U}, /* PERIMETER POWER */
    {344U, 246U, 474U, 284U}, /* BACK */
    {390U,   0U, 478U,  44U}  /* Common header SETUP */
};

/* Coordinates of the buttons in 09_P_Tastierino.bmp translated by
 * MP_KEYPAD_Y.  The final rectangle keeps the common header SETUP active. */
static const K40_GUI_RECT mpKeypadTouchRects[] = {
    { 30U,  MP_KEYPAD_Y + 46U, 169U, MP_KEYPAD_Y +  86U}, /* 1 */
    {171U,  MP_KEYPAD_Y + 46U, 309U, MP_KEYPAD_Y +  86U}, /* 2 */
    {310U,  MP_KEYPAD_Y + 46U, 450U, MP_KEYPAD_Y +  86U}, /* 3 */
    { 30U,  MP_KEYPAD_Y + 87U, 169U, MP_KEYPAD_Y + 126U}, /* 4 */
    {171U,  MP_KEYPAD_Y + 87U, 309U, MP_KEYPAD_Y + 126U}, /* 5 */
    {310U,  MP_KEYPAD_Y + 87U, 450U, MP_KEYPAD_Y + 126U}, /* 6 */
    { 30U,  MP_KEYPAD_Y + 126U, 169U, MP_KEYPAD_Y + 165U}, /* 7 */
    {171U,  MP_KEYPAD_Y + 126U, 309U, MP_KEYPAD_Y + 165U}, /* 8 */
    {310U,  MP_KEYPAD_Y + 126U, 450U, MP_KEYPAD_Y + 165U}, /* 9 */
    { 30U,  MP_KEYPAD_Y + 166U, 110U, MP_KEYPAD_Y + 212U}, /* CLR */
    {115U,  MP_KEYPAD_Y + 166U, 195U, MP_KEYPAD_Y + 212U}, /* 0 */
    {200U,  MP_KEYPAD_Y + 166U, 280U, MP_KEYPAD_Y + 212U}, /* Decimal point */
    {285U,  MP_KEYPAD_Y + 166U, 365U, MP_KEYPAD_Y + 212U}, /* Backspace */
    {370U,  MP_KEYPAD_Y + 166U, 451U, MP_KEYPAD_Y + 212U}, /* ENTER */
    {390U,  0U, 478U, 44U}                                /* Common header SETUP */
};

static void mpNoRedraw(u8 position, u8 pressed)
{
    (void)position;
    (void)pressed;
}

static void mpDrawCenteredText(u16 x0, u16 y0, u16 x1, u16 y1,
                               const char *text, u16 color)
{
    u16 textWidth;
    u16 boxWidth;
    u16 boxHeight;
    s16 x;
    s16 y;

    if(text == NULL || text[0] == '\0')
        return;

    textWidth = (u16)(strlen(text) * BYTE_WIDTH);
    boxWidth = (u16)(x1 - x0 + 1U);
    boxHeight = (u16)(y1 - y0 + 1U);
    x = (s16)(x0 + ((boxWidth > textWidth) ? ((boxWidth - textWidth) / 2U) : 0U));
    /* The supplied field windows are about one glyph high.  Center the
     * existing 12x24 firmware font, allowing a one-pixel optical overlap. */
    y = (s16)y0 + (s16)(((s32)boxHeight - (s32)BYTE_HEIGHT) / 2);

    K40_GUI_SetColor(color);
    K40_GUI_DispString(x, y, (u8 *)text, 0U);
}

/* Numeric fields reuse the exact seven-segment glyph renderer shared by
 * Focus, MAIN, JOG and ORIGIN. Slightly reduced heights keep the numerals
 * comfortably inside the supplied fields and keypad readout. */
static u8 mpSegmentCharWidth(u8 height, char ch)
{
    const u8 digitWidth = (u8)((height * 9U) / 17U);

    if(ch == '.') return (u8)(height / 6U);
    if(ch == '-') return (u8)(digitWidth - 2U);
    return digitWidth;
}

static void mpDrawSegmentCenteredText(u16 x0, u16 y0, u16 x1, u16 y1,
                                      const char *text, u8 preferredHeight,
                                      u16 color)
{
    u16 boxWidth;
    u16 boxHeight;
    u16 totalWidth = 0U;
    u16 x;
    u16 y;
    u8 height = preferredHeight;
    u8 i;

    if(text == NULL || text[0] == '\0')
        return;

    boxWidth = (u16)(x1 - x0 + 1U);
    boxHeight = (u16)(y1 - y0 + 1U);

    /* Match Focus's auto-sizing rule so long values remain inside the field. */
    for(;;)
    {
        totalWidth = 0U;
        for(i = 0U; text[i] != '\0'; i++)
        {
            totalWidth = (u16)(totalWidth + mpSegmentCharWidth(height, text[i]));
            if(text[i + 1U] != '\0')
                totalWidth = (u16)(totalWidth + 2U);
        }

        if(totalWidth <= boxWidth || height <= 18U)
            break;
        height = (u8)(height - 2U);
    }

    x = (u16)(x0 + ((boxWidth > totalWidth) ? ((boxWidth - totalWidth) / 2U) : 0U));
    y = (u16)(y0 + ((boxHeight > height) ? ((boxHeight - height) / 2U) : 0U));

    for(i = 0U; text[i] != '\0'; i++)
    {
        FOCUS_DrawSegmentCharColor(x, y, height, text[i], color);
        x = (u16)(x + mpSegmentCharWidth(height, text[i]));
        if(text[i + 1U] != '\0')
            x = (u16)(x + 2U);
    }
}

static void mpDrawNumericValue(u16 x0, u16 y0, u16 x1, u16 y1, u16 value)
{
    char text[8];
    (void)snprintf(text, sizeof(text), "%u", (unsigned)value);
    mpDrawSegmentCenteredText(x0, y0, x1, y1, text, 18U, MP_SEGMENT_COLOR);
}

static bool mpFieldIsDimension(MP_FIELD field)
{
    return (field == MP_FIELD_WIDTH || field == MP_FIELD_HEIGHT);
}

/* Do not use printf("%f") here: this STM32 build uses newlib-nano without
 * _printf_float, so floating-point conversions may disappear on-device.
 * Format the supported 0.01 mm precision using integer hundredths instead. */
static void mpFormatDimension(float value, char *text, size_t textSize)
{
    u32 hundredths;
    u32 whole;
    u32 fraction;

    if(value < 0.0f)
        value = 0.0f;

    hundredths = (u32)((value * 100.0f) + 0.5f);
    whole = hundredths / 100U;
    fraction = hundredths % 100U;

    if(fraction == 0U)
        (void)snprintf(text, textSize, "%lu", (unsigned long)whole);
    else if((fraction % 10U) == 0U)
        (void)snprintf(text, textSize, "%lu.%lu",
                       (unsigned long)whole,
                       (unsigned long)(fraction / 10U));
    else
        (void)snprintf(text, textSize, "%lu.%02lu",
                       (unsigned long)whole,
                       (unsigned long)fraction);
}

/* Parse millimetres without strtof so the keypad is independent from the
 * optional floating-point printf/parser support of the embedded libc. */
static bool mpParseDimension(const char *text, float *value)
{
    u32 whole = 0U;
    u32 fraction = 0U;
    u8 fractionDigits = 0U;
    bool decimalSeen = false;
    bool digitSeen = false;
    const char *cursor = text;
    u32 hundredths;

    if(text == NULL || value == NULL || *text == '\0')
        return false;

    while(*cursor != '\0')
    {
        if(*cursor == '.')
        {
            if(decimalSeen)
                return false;
            decimalSeen = true;
        }
        else if(*cursor >= '0' && *cursor <= '9')
        {
            digitSeen = true;
            if(decimalSeen)
            {
                if(fractionDigits >= MP_MAX_FRACTION_DIGITS)
                    return false;
                fraction = (fraction * 10U) + (u32)(*cursor - '0');
                fractionDigits++;
            }
            else
            {
                if(whole > 500U)
                    return false;
                whole = (whole * 10U) + (u32)(*cursor - '0');
                if(whole > 500U)
                    return false;
            }
        }
        else
        {
            return false;
        }
        cursor++;
    }

    if(!digitSeen || (decimalSeen && fractionDigits == 0U))
        return false;

    if(fractionDigits == 1U)
        fraction *= 10U;

    hundredths = (whole * 100U) + fraction;
    if(hundredths < 100U || hundredths > 50000U)
        return false;

    *value = (float)hundredths / 100.0f;
    return true;
}

static void mpDrawDimensionValue(u16 x0, u16 y0, u16 x1, u16 y1, float value)
{
    char text[12];
    mpFormatDimension(value, text, sizeof(text));
    mpDrawSegmentCenteredText(x0, y0, x1, y1, text, 18U, MP_SEGMENT_COLOR);
}

static void mpDrawMatrixSelection(void)
{
    /* Refresh only the three matrix controls.  Changing 3x3/5x5/7x7 must not
     * clear and repaint the complete scene (which also erases the BACK
     * button and causes visible flicker). */
    CUSTOM_DrawBitmap(28U, MP_MATRIX_ICON_Y, MP_MATRIX_ICON_WIDTH, MP_MATRIX_ICON_HEIGHT,
                      MP_MATRIX_3X3_ADDR);
    CUSTOM_DrawBitmap(114U, MP_MATRIX_ICON_Y, MP_MATRIX_ICON_WIDTH, MP_MATRIX_ICON_HEIGHT,
                      MP_MATRIX_5X5_ADDR);
    CUSTOM_DrawBitmap(198U, MP_MATRIX_ICON_Y, MP_MATRIX_ICON_WIDTH, MP_MATRIX_ICON_HEIGHT,
                      MP_MATRIX_7X7_ADDR);

    if(mpGridSelectionActive)
    {
        u32 selectedMatrixAddr = 0U;
        u16 selectedX = 0U;

        if(materialTestSettings.gridSize == 3U)
        {
            selectedMatrixAddr = MP_MATRIX_3X3_SELECTED_ADDR;
            selectedX = 28U;
        }
        else if(materialTestSettings.gridSize == 5U)
        {
            selectedMatrixAddr = MP_MATRIX_5X5_SELECTED_ADDR;
            selectedX = 114U;
        }
        else if(materialTestSettings.gridSize == 7U)
        {
            selectedMatrixAddr = MP_MATRIX_7X7_SELECTED_ADDR;
            selectedX = 198U;
        }

        if(selectedMatrixAddr != 0U)
            CUSTOM_DrawBitmap(selectedX, MP_MATRIX_ICON_Y,
                              MP_MATRIX_ICON_WIDTH, MP_MATRIX_ICON_HEIGHT,
                              selectedMatrixAddr);
    }
}

static void mpDrawParameterPage(void)
{
    /* Clear only the central work area, then draw the supplied artwork. */
    K40_GUI_FillRectColor(0U, 45U, 479U, 289U, BLACK);
    CUSTOM_DrawBitmap(MP_PARAMETER_X, MP_PARAMETER_Y,
                      MP_PARAMETER_WIDTH, MP_PARAMETER_HEIGHT,
                      MP_TESTMAT_PARAM_ADDR);

    /* Values are rendered in the blank numerical fields with the shared
     * Focus/coordinate seven-segment glyph style. */
    mpDrawNumericValue(170U,  66U, 252U,  91U, materialTestSettings.speedMin);
    mpDrawNumericValue(170U,  99U, 252U, 124U, materialTestSettings.speedMax);
    mpDrawNumericValue(170U, 148U, 252U, 173U, materialTestSettings.powerMin);
    mpDrawNumericValue(170U, 181U, 252U, 206U, materialTestSettings.powerMax);
    mpDrawDimensionValue(282U,  82U, 362U, 107U, materialTestSettings.heightMm);
    mpDrawDimensionValue(378U,  82U, 458U, 107U, materialTestSettings.widthMm);

    /* Draw the matrix controls after the scene background and values. */
    mpDrawMatrixSelection();

    /* The replacement scene is 240px high and reaches two pixels into the
     * shared footer; redraw the footer after the scene artwork. */
    CUSTOM_DrawBitmap(3U, 293U, C_BOTTOM_BAR_WIDTH, C_BOTTOM_BAR_HEIGHT,
                      C_BOTTOM_BAR_ADDR);
}

static u16 *mpIntegerFieldTarget(MP_FIELD field);
static MP_KEYPAD_RESULT mpNumericKeypad(MP_FIELD field);

static void mpDrawDefaultsPage(void)
{
    K40_GUI_FillRectColor(0U, 45U, 479U, 292U, BLACK);
    CUSTOM_DrawBitmap(MP_DEFAULTS_X, MP_DEFAULTS_Y,
                      MP_DEFAULTS_WIDTH, MP_DEFAULTS_HEIGHT,
                      MP_DEFAULTS_ADDR);

    mpDrawNumericValue(13U, 94U, 71U, 119U, materialTestDefaults.cutSpeedMin);
    mpDrawNumericValue(77U, 94U, 135U, 119U, materialTestDefaults.cutSpeedMax);
    mpDrawNumericValue(145U, 94U, 203U, 119U, materialTestDefaults.cutPowerMin);
    mpDrawNumericValue(209U, 94U, 267U, 119U, materialTestDefaults.cutPowerMax);
    mpDrawNumericValue(13U, 172U, 71U, 197U, materialTestDefaults.engraveSpeedMin);
    mpDrawNumericValue(77U, 172U, 135U, 197U, materialTestDefaults.engraveSpeedMax);
    mpDrawNumericValue(145U, 172U, 203U, 197U, materialTestDefaults.engravePowerMin);
    mpDrawNumericValue(209U, 172U, 267U, 197U, materialTestDefaults.engravePowerMax);
    mpDrawNumericValue(13U, 250U, 135U, 275U, materialTestDefaults.areaHeightMm);
    mpDrawNumericValue(145U, 250U, 267U, 275U, materialTestDefaults.areaWidthMm);
    mpDrawNumericValue(378U, 89U, 466U, 114U, materialTestDefaults.textSpeed);
    mpDrawNumericValue(378U, 118U, 466U, 143U, materialTestDefaults.textPower);
    mpDrawNumericValue(378U, 184U, 466U, 209U, materialTestDefaults.perimeterSpeed);
    mpDrawNumericValue(378U, 213U, 466U, 238U, materialTestDefaults.perimeterPower);

    CUSTOM_DrawBitmap(3U, 293U, C_BOTTOM_BAR_WIDTH, C_BOTTOM_BAR_HEIGHT,
                      C_BOTTOM_BAR_ADDR);
}

static void mpOpenDefaultField(MP_FIELD field)
{
    u16 *target = mpIntegerFieldTarget(field);
    u16 previous;
    MP_KEYPAD_RESULT result;

    if(target == NULL)
        return;

    previous = *target;
    result = mpNumericKeypad(field);
    TSC_ReDrawTouchItem = K40_ExitButton_TouchCallback;
    if(result == MP_KEYPAD_OPEN_SETUP)
    {
        infoMenu.menu[++infoMenu.cur] = menuSettings;
        return;
    }

    if(*target != previous && !storePara())
    {
        *target = previous;
        mpDrawDefaultsPage();
        K40_GUI_SetColor(MP_RED);
        K40_GUI_DispString(160U, 280U, (u8 *)"SAVE FAILED", 0U);
        return;
    }
    mpDrawDefaultsPage();
}

static void menuMaterialDefaults(void)
{
    u16 key;
    u32 lastStatusRefresh;

    TSC_ReDrawTouchItem = K40_ExitButton_TouchCallback;
    CUSTOM_DrawBitmap(3U, 0U, C_TOP_BAR_WIDTH, C_TOP_BAR_HEIGHT, C_TOP_BAR_ADDR);
    mpDrawDefaultsPage();
    K40_ExitButton_InitCustomStates(
        MP_DEFAULT_BACK, 344U, 248U,
        MP_BACK_PRESSED_WIDTH, MP_BACK_PRESSED_HEIGHT,
        MP_BACK_NORMAL_ADDR, 344U, 248U,
        MP_BACK_NORMAL_WIDTH, MP_BACK_NORMAL_HEIGHT,
        MP_BACK_PRESSED_ADDR);
    MAINPAGE_DrawStatus(true, 0U);
    lastStatusRefresh = OS_GetTime();

    while(infoMenu.menu[infoMenu.cur] == menuMaterialDefaults)
    {
        key = KEY_GetValue((u8)(sizeof(mpDefaultsTouchRects) / sizeof(mpDefaultsTouchRects[0])),
                           mpDefaultsTouchRects);
        switch(key)
        {
            case MP_DEFAULT_CUT_MIN_SPEED:   mpOpenDefaultField(MP_FIELD_DEFAULT_CUT_MIN_SPEED); break;
            case MP_DEFAULT_CUT_MAX_SPEED:   mpOpenDefaultField(MP_FIELD_DEFAULT_CUT_MAX_SPEED); break;
            case MP_DEFAULT_CUT_MIN_POWER:   mpOpenDefaultField(MP_FIELD_DEFAULT_CUT_MIN_POWER); break;
            case MP_DEFAULT_CUT_MAX_POWER:   mpOpenDefaultField(MP_FIELD_DEFAULT_CUT_MAX_POWER); break;
            case MP_DEFAULT_ENGRAVE_MIN_SPEED: mpOpenDefaultField(MP_FIELD_DEFAULT_ENGRAVE_MIN_SPEED); break;
            case MP_DEFAULT_ENGRAVE_MAX_SPEED: mpOpenDefaultField(MP_FIELD_DEFAULT_ENGRAVE_MAX_SPEED); break;
            case MP_DEFAULT_ENGRAVE_MIN_POWER: mpOpenDefaultField(MP_FIELD_DEFAULT_ENGRAVE_MIN_POWER); break;
            case MP_DEFAULT_ENGRAVE_MAX_POWER: mpOpenDefaultField(MP_FIELD_DEFAULT_ENGRAVE_MAX_POWER); break;
            case MP_DEFAULT_AREA_HEIGHT:     mpOpenDefaultField(MP_FIELD_DEFAULT_AREA_HEIGHT); break;
            case MP_DEFAULT_AREA_WIDTH:      mpOpenDefaultField(MP_FIELD_DEFAULT_AREA_WIDTH); break;
            case MP_DEFAULT_TEXT_SPEED:      mpOpenDefaultField(MP_FIELD_DEFAULT_TEXT_SPEED); break;
            case MP_DEFAULT_TEXT_POWER:      mpOpenDefaultField(MP_FIELD_DEFAULT_TEXT_POWER); break;
            case MP_DEFAULT_PERIMETER_SPEED: mpOpenDefaultField(MP_FIELD_DEFAULT_PERIMETER_SPEED); break;
            case MP_DEFAULT_PERIMETER_POWER: mpOpenDefaultField(MP_FIELD_DEFAULT_PERIMETER_POWER); break;
            case MP_DEFAULT_BACK: break;
            case MP_DEFAULT_SETUP: infoMenu.menu[++infoMenu.cur] = menuSettings; break;
            default: break;
        }
        if(K40_ExitButton_ShouldExit())
            infoMenu.cur--;
        if((u32)(OS_GetTime() - lastStatusRefresh) >= MP_STATUS_REFRESH_TICKS)
        {
            MAINPAGE_DrawStatus(false, 0U);
            lastStatusRefresh = OS_GetTime();
        }
        loopProcess();
    }

    /* Only the Defaults -> BACK transition returns to Material Parameters. */
    if(infoMenu.menu[infoMenu.cur] == menuMaterialParameters)
        materialTestApplyDefaults();
}

static const char *mpFieldTitle(MP_FIELD field)
{
    switch(field)
    {
        case MP_FIELD_SPEED_MIN:  return "SPEED MIN";
        case MP_FIELD_SPEED_MAX:  return "SPEED MAX";
        case MP_FIELD_POWER_MIN:  return "POWER MIN (%)";
        case MP_FIELD_POWER_MAX:  return "POWER MAX (%)";
        case MP_FIELD_DEFAULT_CUT_MIN_SPEED:   return "CUT MIN SPEED";
        case MP_FIELD_DEFAULT_CUT_MAX_SPEED:   return "CUT MAX SPEED";
        case MP_FIELD_DEFAULT_CUT_MIN_POWER:   return "CUT MIN POWER (%)";
        case MP_FIELD_DEFAULT_CUT_MAX_POWER:   return "CUT MAX POWER (%)";
        case MP_FIELD_DEFAULT_ENGRAVE_MIN_SPEED: return "ENGRAVE MIN SPEED";
        case MP_FIELD_DEFAULT_ENGRAVE_MAX_SPEED: return "ENGRAVE MAX SPEED";
        case MP_FIELD_DEFAULT_ENGRAVE_MIN_POWER: return "ENGRAVE MIN POWER (%)";
        case MP_FIELD_DEFAULT_ENGRAVE_MAX_POWER: return "ENGRAVE MAX POWER (%)";
        case MP_FIELD_DEFAULT_AREA_HEIGHT:     return "TEST AREA H (mm)";
        case MP_FIELD_DEFAULT_AREA_WIDTH:      return "TEST AREA W (mm)";
        case MP_FIELD_DEFAULT_TEXT_SPEED:      return "TEXT SPEED";
        case MP_FIELD_DEFAULT_TEXT_POWER:      return "TEXT POWER (%)";
        case MP_FIELD_DEFAULT_PERIMETER_SPEED: return "PERIMETER SPEED";
        case MP_FIELD_DEFAULT_PERIMETER_POWER: return "PERIMETER PWR (%)";
        case MP_FIELD_WIDTH:      return "WIDTH (mm)";
        case MP_FIELD_HEIGHT:     return "HEIGHT (mm)";
        default:                  return "VALUE";
    }
}

static u16 *mpIntegerFieldTarget(MP_FIELD field)
{
    switch(field)
    {
        case MP_FIELD_SPEED_MIN:  return &materialTestSettings.speedMin;
        case MP_FIELD_SPEED_MAX:  return &materialTestSettings.speedMax;
        case MP_FIELD_POWER_MIN:  return &materialTestSettings.powerMin;
        case MP_FIELD_POWER_MAX:  return &materialTestSettings.powerMax;
        case MP_FIELD_DEFAULT_CUT_MIN_SPEED:   return &materialTestDefaults.cutSpeedMin;
        case MP_FIELD_DEFAULT_CUT_MAX_SPEED:   return &materialTestDefaults.cutSpeedMax;
        case MP_FIELD_DEFAULT_CUT_MIN_POWER:   return &materialTestDefaults.cutPowerMin;
        case MP_FIELD_DEFAULT_CUT_MAX_POWER:   return &materialTestDefaults.cutPowerMax;
        case MP_FIELD_DEFAULT_ENGRAVE_MIN_SPEED: return &materialTestDefaults.engraveSpeedMin;
        case MP_FIELD_DEFAULT_ENGRAVE_MAX_SPEED: return &materialTestDefaults.engraveSpeedMax;
        case MP_FIELD_DEFAULT_ENGRAVE_MIN_POWER: return &materialTestDefaults.engravePowerMin;
        case MP_FIELD_DEFAULT_ENGRAVE_MAX_POWER: return &materialTestDefaults.engravePowerMax;
        case MP_FIELD_DEFAULT_AREA_HEIGHT:     return &materialTestDefaults.areaHeightMm;
        case MP_FIELD_DEFAULT_AREA_WIDTH:      return &materialTestDefaults.areaWidthMm;
        case MP_FIELD_DEFAULT_TEXT_SPEED:      return &materialTestDefaults.textSpeed;
        case MP_FIELD_DEFAULT_TEXT_POWER:      return &materialTestDefaults.textPower;
        case MP_FIELD_DEFAULT_PERIMETER_SPEED: return &materialTestDefaults.perimeterSpeed;
        case MP_FIELD_DEFAULT_PERIMETER_POWER: return &materialTestDefaults.perimeterPower;
        default:                  return NULL;
    }
}

static float *mpDimensionFieldTarget(MP_FIELD field)
{
    switch(field)
    {
        case MP_FIELD_WIDTH:  return &materialTestSettings.widthMm;
        case MP_FIELD_HEIGHT: return &materialTestSettings.heightMm;
        default:              return NULL;
    }
}

static void mpFieldLimits(MP_FIELD field, u16 *minimum, u16 *maximum)
{
    switch(field)
    {
        case MP_FIELD_SPEED_MIN:
            *minimum = 1U;
            *maximum = (u16)(materialTestSettings.speedMax - 1U);
            break;
        case MP_FIELD_SPEED_MAX:
            *minimum = (u16)(materialTestSettings.speedMin + 1U);
            *maximum = 10000U;
            break;
        case MP_FIELD_POWER_MIN:
            *minimum = 0U;
            *maximum = materialTestSettings.powerMax;
            break;
        case MP_FIELD_POWER_MAX:
            *minimum = materialTestSettings.powerMin;
            *maximum = 100U;
            break;
        case MP_FIELD_DEFAULT_CUT_MIN_SPEED:
        case MP_FIELD_DEFAULT_ENGRAVE_MIN_SPEED:
            *minimum = 1U;
            *maximum = 9999U;
            break;
        case MP_FIELD_DEFAULT_CUT_MAX_SPEED:
        case MP_FIELD_DEFAULT_ENGRAVE_MAX_SPEED:
            *minimum = 2U;
            *maximum = 10000U;
            break;
        case MP_FIELD_DEFAULT_TEXT_SPEED:
        case MP_FIELD_DEFAULT_PERIMETER_SPEED:
            *minimum = 1U;
            *maximum = 10000U;
            break;
        case MP_FIELD_DEFAULT_CUT_MIN_POWER:
        case MP_FIELD_DEFAULT_CUT_MAX_POWER:
        case MP_FIELD_DEFAULT_ENGRAVE_MIN_POWER:
        case MP_FIELD_DEFAULT_ENGRAVE_MAX_POWER:
        case MP_FIELD_DEFAULT_TEXT_POWER:
        case MP_FIELD_DEFAULT_PERIMETER_POWER:
            *minimum = 0U;
            *maximum = 100U;
            break;
        case MP_FIELD_DEFAULT_AREA_HEIGHT:
        case MP_FIELD_DEFAULT_AREA_WIDTH:
            *minimum = 1U;
            *maximum = 500U;
            break;
        default:
            *minimum = 0U;
            *maximum = 0U;
            break;
    }
}

static void mpFormatFieldValue(MP_FIELD field, char *text, size_t textSize)
{
    if(mpFieldIsDimension(field))
    {
        float *target = mpDimensionFieldTarget(field);
        mpFormatDimension((target != NULL) ? *target : 0.0f, text, textSize);
    }
    else
    {
        u16 *target = mpIntegerFieldTarget(field);
        (void)snprintf(text, textSize, "%u", (unsigned)((target != NULL) ? *target : 0U));
    }
}

static u8 mpFractionDigits(const char *text)
{
    const char *decimal = (text != NULL) ? strchr(text, '.') : NULL;
    return (decimal != NULL) ? (u8)strlen(decimal + 1) : 0U;
}

static void mpDrawKeypad(const char *title, const char *valueText, bool invalid)
{
    K40_GUI_FillRectColor(0U, 45U, 479U, 289U, BLACK);
    CUSTOM_DrawBitmap(MP_KEYPAD_X, MP_KEYPAD_Y,
                      MP_KEYPAD_WIDTH, MP_KEYPAD_HEIGHT,
                      MP_KEYPAD_ADDR);

    /* Keep the parameter caption in the native BYTE font; numeric values
     * use the same seven-segment style as Focus and the coordinate panels. */
    mpDrawCenteredText(12U, MP_KEYPAD_Y + 5U,
                       229U, MP_KEYPAD_Y + 42U, title, MP_WHITE);
    mpDrawSegmentCenteredText(236U, MP_KEYPAD_Y + 7U,
                              424U, MP_KEYPAD_Y + 41U,
                              valueText, 24U,
                              invalid ? MP_RED : MP_SEGMENT_COLOR);
}

static MP_KEYPAD_RESULT mpNumericKeypad(MP_FIELD field)
{
    static const char digitKeys[10] = "1234567890";
    char valueText[MP_MAX_INPUT_CHARS + 1U];
    u8 length;
    u8 maxChars;
    bool firstDigit = true;
    bool allowDecimal = mpFieldIsDimension(field);
    u16 *integerTarget = mpIntegerFieldTarget(field);
    float *dimensionTarget = mpDimensionFieldTarget(field);
    u16 minimum = 0U;
    u16 maximum = 0U;
    u16 key;
    u32 lastStatusRefresh;

    if(integerTarget == NULL && dimensionTarget == NULL)
        return MP_KEYPAD_ACCEPTED;

    if(!allowDecimal)
        mpFieldLimits(field, &minimum, &maximum);
    maxChars = allowDecimal ? MP_MAX_INPUT_CHARS : MP_MAX_INTEGER_DIGITS;

    TSC_ReDrawTouchItem = mpNoRedraw;
    mpFormatFieldValue(field, valueText, sizeof(valueText));
    length = (u8)strlen(valueText);
    mpDrawKeypad(mpFieldTitle(field), valueText, false);
    lastStatusRefresh = OS_GetTime();

    for(;;)
    {
        key = KEY_GetValue((u8)(sizeof(mpKeypadTouchRects) /
                                sizeof(mpKeypadTouchRects[0])),
                           mpKeypadTouchRects);

        if(key <= 8U)
        {
            if(firstDigit)
            {
                length = 0U;
                valueText[0] = '\0';
                firstDigit = false;
            }
            if(length < maxChars &&
               (!allowDecimal || mpFractionDigits(valueText) < MP_MAX_FRACTION_DIGITS))
            {
                valueText[length++] = digitKeys[key];
                valueText[length] = '\0';
            }
            mpDrawKeypad(mpFieldTitle(field), valueText, false);
        }
        else if(key == 9U) /* CLR */
        {
            length = 0U;
            valueText[0] = '\0';
            firstDigit = false;
            mpDrawKeypad(mpFieldTitle(field), valueText, false);
        }
        else if(key == 10U) /* 0 */
        {
            if(firstDigit)
            {
                length = 0U;
                valueText[0] = '\0';
                firstDigit = false;
            }
            if(length < maxChars &&
               (!allowDecimal || mpFractionDigits(valueText) < MP_MAX_FRACTION_DIGITS))
            {
                valueText[length++] = '0';
                valueText[length] = '\0';
            }
            mpDrawKeypad(mpFieldTitle(field), valueText, false);
        }
        else if(key == 11U) /* Decimal point: enabled only for WIDTH / HEIGHT. */
        {
            if(allowDecimal && strchr(valueText, '.') == NULL)
            {
                /* The first touched key replaces the old value. If that key
                 * is '.', start a fresh decimal value as "0.". */
                if(firstDigit)
                {
                    valueText[0] = '0';
                    valueText[1] = '.';
                    valueText[2] = '\0';
                    length = 2U;
                    firstDigit = false;
                }
                else if(length == 0U)
                {
                    valueText[0] = '0';
                    valueText[1] = '.';
                    valueText[2] = '\0';
                    length = 2U;
                }
                else if(length < maxChars)
                {
                    valueText[length++] = '.';
                    valueText[length] = '\0';
                }
                mpDrawKeypad(mpFieldTitle(field), valueText, false);
            }
        }
        else if(key == 12U) /* Backspace */
        {
            firstDigit = false;
            if(length > 0U)
                valueText[--length] = '\0';
            mpDrawKeypad(mpFieldTitle(field), valueText, false);
        }
        else if(key == 13U) /* ENTER */
        {
            if(length == 0U || valueText[length - 1U] == '.')
            {
                mpDrawKeypad(mpFieldTitle(field), valueText, true);
            }
            else if(allowDecimal)
            {
                float value = 0.0f;
                if(!mpParseDimension(valueText, &value))
                    mpDrawKeypad(mpFieldTitle(field), valueText, true);
                else
                {
                    *dimensionTarget = value;
                    return MP_KEYPAD_ACCEPTED;
                }
            }
            else
            {
                u32 value = (u32)strtoul(valueText, NULL, 10);
                if(value < minimum || value > maximum)
                    mpDrawKeypad(mpFieldTitle(field), valueText, true);
                else
                {
                    *integerTarget = (u16)value;
                    return MP_KEYPAD_ACCEPTED;
                }
            }
        }
        else if(key == 14U) /* Keep the common SETUP header action available. */
        {
            return MP_KEYPAD_OPEN_SETUP;
        }

        if((u32)(OS_GetTime() - lastStatusRefresh) >= MP_STATUS_REFRESH_TICKS)
        {
            MAINPAGE_DrawStatus(false, 0U);
            lastStatusRefresh = OS_GetTime();
        }
        loopProcess();
    }
}

static void mpOpenField(MP_FIELD field)
{
    MP_KEYPAD_RESULT result = mpNumericKeypad(field);
    /* Restore the scene exit callback after the keypad's neutral callback. */
    TSC_ReDrawTouchItem = K40_ExitButton_TouchCallback;
    if(result == MP_KEYPAD_OPEN_SETUP)
        infoMenu.menu[++infoMenu.cur] = menuSettings;
}

void menuMaterialParameters(void)
{
    u16 key;
    u32 lastStatusRefresh;

    materialTestSettingsInit();
    TSC_ReDrawTouchItem = K40_ExitButton_TouchCallback;

    /* Match the common header/footer composition used by MaterialTest.c and
     * the other native scenes.  The scene BMPs occupy only the centre. */
    CUSTOM_DrawBitmap(3U, 0U, C_TOP_BAR_WIDTH, C_TOP_BAR_HEIGHT,
                      C_TOP_BAR_ADDR);
    CUSTOM_DrawBitmap(3U, 293U, C_BOTTOM_BAR_WIDTH, C_BOTTOM_BAR_HEIGHT,
                      C_BOTTOM_BAR_ADDR);
    mpDrawParameterPage();
    K40_ExitButton_InitCustomStates(
        MP_TOUCH_BACK, 344U, 248U,
        MP_BACK_PRESSED_WIDTH, MP_BACK_PRESSED_HEIGHT,
        MP_BACK_NORMAL_ADDR, 344U, 248U,
        MP_BACK_NORMAL_WIDTH, MP_BACK_NORMAL_HEIGHT,
        MP_BACK_PRESSED_ADDR);
    MAINPAGE_DrawStatus(true, 0U);
    lastStatusRefresh = OS_GetTime();

    while(infoMenu.menu[infoMenu.cur] == menuMaterialParameters)
    {
        key = KEY_GetValue((u8)(sizeof(mpParameterTouchRects) /
                                sizeof(mpParameterTouchRects[0])),
                           mpParameterTouchRects);

        switch(key)
        {
            case MP_TOUCH_SPEED_MIN:
                mpOpenField(MP_FIELD_SPEED_MIN);
                if(infoMenu.menu[infoMenu.cur] == menuMaterialParameters)
                    mpDrawParameterPage();
                break;
            case MP_TOUCH_SPEED_MAX:
                mpOpenField(MP_FIELD_SPEED_MAX);
                if(infoMenu.menu[infoMenu.cur] == menuMaterialParameters)
                    mpDrawParameterPage();
                break;
            case MP_TOUCH_POWER_MIN:
                mpOpenField(MP_FIELD_POWER_MIN);
                if(infoMenu.menu[infoMenu.cur] == menuMaterialParameters)
                    mpDrawParameterPage();
                break;
            case MP_TOUCH_POWER_MAX:
                mpOpenField(MP_FIELD_POWER_MAX);
                if(infoMenu.menu[infoMenu.cur] == menuMaterialParameters)
                    mpDrawParameterPage();
                break;
            case MP_TOUCH_WIDTH:
                mpOpenField(MP_FIELD_WIDTH);
                if(infoMenu.menu[infoMenu.cur] == menuMaterialParameters)
                    mpDrawParameterPage();
                break;
            case MP_TOUCH_HEIGHT:
                mpOpenField(MP_FIELD_HEIGHT);
                if(infoMenu.menu[infoMenu.cur] == menuMaterialParameters)
                    mpDrawParameterPage();
                break;
            case MP_TOUCH_GRID_3:
                materialTestSettings.gridSize = 3U;
                mpGridSelectionActive = true;
                mpDrawMatrixSelection();
                break;
            case MP_TOUCH_GRID_5:
                materialTestSettings.gridSize = 5U;
                mpGridSelectionActive = true;
                mpDrawMatrixSelection();
                break;
            case MP_TOUCH_GRID_7:
                materialTestSettings.gridSize = 7U;
                mpGridSelectionActive = true;
                mpDrawMatrixSelection();
                break;
            case MP_TOUCH_DEFAULTS:
                infoMenu.menu[++infoMenu.cur] = menuMaterialDefaults;
                break;
            case MP_TOUCH_BACK:
                /* Delayed exit and yellow press feedback are handled by
                 * K40_ExitButton_TouchCallback, as in the other scenes. */
                break;
            case MP_TOUCH_SETUP:
                infoMenu.menu[++infoMenu.cur] = menuSettings;
                break;
            default:
                break;
        }

        if((u32)(OS_GetTime() - lastStatusRefresh) >= MP_STATUS_REFRESH_TICKS)
        {
            MAINPAGE_DrawStatus(false, 0U);
            lastStatusRefresh = OS_GetTime();
        }
        if(K40_ExitButton_ShouldExit())
            infoMenu.cur--;

        loopProcess();
    }
}
