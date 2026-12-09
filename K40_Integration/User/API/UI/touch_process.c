
#include "touch_process.h"
#include "includes.h"

#include "mks_touch_adapter.h"





#define A TSC_Para[0]
#define B TSC_Para[1]
#define C TSC_Para[2]
#define D TSC_Para[3]
#define E TSC_Para[4]
#define F TSC_Para[5]
#define K TSC_Para[6]

/* Shared affine calibration coefficients. K=0 means no saved calibration;
 * K40 then uses the already-oriented MKS adapter coordinates unchanged. */
int32_t TSC_Para[7] = {1, 0, 0, 0, 1, 0, 1};

static uint64_t touchGcd64(uint64_t a, uint64_t b)
{
    while(b != 0U)
    {
        uint64_t remainder = a % b;
        a = b;
        b = remainder;
    }
    return a;
}

static bool touchTransform(u16 tp_x, u16 tp_y, int32_t *lcd_x, int32_t *lcd_y)
{
    int64_t xNumerator;
    int64_t yNumerator;
    int64_t xResult;
    int64_t yResult;

    if(K == 0 || lcd_x == NULL || lcd_y == NULL)
        return false;

    xNumerator = (int64_t)A * tp_x + (int64_t)B * tp_y + (int64_t)C;
    yNumerator = (int64_t)D * tp_x + (int64_t)E * tp_y + (int64_t)F;
    xResult = xNumerator / K;
    yResult = yNumerator / K;

    if(xResult < INT32_MIN || xResult > INT32_MAX
       || yResult < INT32_MIN || yResult > INT32_MAX)
        return false;

    *lcd_x = (int32_t)xResult;
    *lcd_y = (int32_t)yResult;
    return true;
}

static volatile bool touchScreenIsPress = false;

void TS_Get_Coordinates(u16 *x, u16 *y)
{
    u16 rawX;
    u16 rawY;
    int32_t lcdX;
    int32_t lcdY;

    if(x == NULL || y == NULL)
        return;

    if(!K40_MKS_TouchGetCoordinates(&rawX, &rawY))
    {
        *x = IDLE_TOUCH;
        *y = IDLE_TOUCH;
        return;
    }

    if(!touchTransform(rawX, rawY, &lcdX, &lcdY)
       || lcdX < 0 || lcdX >= LCD_WIDTH
       || lcdY < 0 || lcdY >= LCD_HEIGHT)
    {
        *x = IDLE_TOUCH;
        *y = IDLE_TOUCH;
        return;
    }

    *x = (u16)lcdX;
    *y = (u16)lcdY;
}


static bool calibrationReadRawPoint(uint16_t *x, uint16_t *y)
{
    uint16_t sampleX = 0U, sampleY = 0U;
    uint8_t samples;

    if(x == NULL || y == NULL)
        return false;

    while(!isPress())
        loopProcess();

    /* Let the ADS7843 event stream settle while the user holds the target. */
    for(samples = 0U; samples < 6U; ++samples)
    {
        loopProcess();
        (void)K40_MKS_TouchGetCoordinates(&sampleX, &sampleY);
    }
    *x = sampleX;
    *y = sampleY;

    while(isPress())
        loopProcess();
    return true;
}

static void calibrationDrawTarget(uint16_t x, uint16_t y)
{
    int16_t i;
    K40_GUI_SetColor(RED);
    K40_GUI_FillCircle(x, y, 3U);
    for(i = -12; i <= 12; ++i)
    {
        K40_GUI_DrawPoint((uint16_t)((int16_t)x + i), y);
        K40_GUI_DrawPoint(x, (uint16_t)((int16_t)y + i));
    }
}

static bool calibrationCalculate(const uint16_t *px, const uint16_t *py)
{
    const int64_t x1 = px[0], x2 = px[1], x3 = px[2];
    const int64_t y1 = py[0], y2 = py[1], y3 = py[2];
    const int64_t xl1 = 80, xl2 = 400, xl3 = 400;
    const int64_t yl1 = 80, yl2 = 80, yl3 = 240;
    int64_t v[7];
    uint64_t divisor = 0U;
    uint8_t i;

    v[6] = (x1-x3)*(y2-y3) - (x2-x3)*(y1-y3);
    v[0] = (xl1-xl3)*(y2-y3) - (xl2-xl3)*(y1-y3);
    v[1] = (x1-x3)*(xl2-xl3) - (xl1-xl3)*(x2-x3);
    v[2] = y1*(x3*xl2-x2*xl3) + y2*(x1*xl3-x3*xl1) + y3*(x2*xl1-x1*xl2);
    v[3] = (yl1-yl3)*(y2-y3) - (yl2-yl3)*(y1-y3);
    v[4] = (x1-x3)*(yl2-yl3) - (yl1-yl3)*(x2-x3);
    v[5] = y1*(x3*yl2-x2*yl3) + y2*(x1*yl3-x3*yl1) + y3*(x2*yl1-x1*yl2);

    for(i = 0U; i < 7U; ++i)
    {
        uint64_t magnitude = (v[i] < 0) ? (uint64_t)(-v[i]) : (uint64_t)v[i];
        if(magnitude != 0U)
            divisor = (divisor == 0U) ? magnitude : touchGcd64(divisor, magnitude);
    }
    if(divisor > 1U)
        for(i = 0U; i < 7U; ++i) v[i] /= (int64_t)divisor;

    for(i = 0U; i < 7U; ++i)
        if(v[i] < INT32_MIN || v[i] > INT32_MAX) return false;
    if(v[6] == 0) return false;

    for(i = 0U; i < 7U; ++i) TSC_Para[i] = (int32_t)v[i];
    return true;
}

void TSC_Calibration(void)
{
    static const uint16_t targetX[3] = {80U, 400U, 400U};
    static const uint16_t targetY[3] = {80U, 80U, 240U};
    uint16_t rawX[3], rawY[3];
    uint16_t checkX, checkY;
    int32_t screenX, screenY;
    uint8_t point;
    bool verified = false;

    do
    {
        K40_GUI_Clear(WHITE);
        K40_GUI_SetBkColor(WHITE);
        K40_GUI_SetColor(BLACK);
        K40_GUI_DispString(105, 8, (const uint8_t *)"TOUCH CALIBRATION", 0U);
        K40_GUI_DispString(42, 38, (const uint8_t *)"Touch each red target in sequence", 0U);

        for(point = 0U; point < 3U; ++point)
        {
            K40_GUI_SetColor(BLACK);
            K40_GUI_DispString(20, 285, (const uint8_t *)"POINT", 0U);
            K40_GUI_DispDec(95, 285, point + 1U, 1U, 0U, 0U);
            calibrationDrawTarget(targetX[point], targetY[point]);
            if(!calibrationReadRawPoint(&rawX[point], &rawY[point]))
                break;
        }

        if(point != 3U || !calibrationCalculate(rawX, rawY))
        {
            K40_GUI_SetColor(RED);
            K40_GUI_DispString(115, 285, (const uint8_t *)"INVALID POINTS - RETRY", 0U);
            Delay_ms(1200U);
            continue;
        }

        K40_GUI_Clear(WHITE);
        K40_GUI_SetColor(BLACK);
        K40_GUI_DispString(120, 8, (const uint8_t *)"VERIFY CALIBRATION", 0U);
        K40_GUI_DispString(45, 38, (const uint8_t *)"Touch the center target", 0U);
        calibrationDrawTarget(240U, 160U);
        (void)calibrationReadRawPoint(&checkX, &checkY);
        if(touchTransform(checkX, checkY, &screenX, &screenY)
           && screenX >= 225U && screenX <= 255U
           && screenY >= 145U && screenY <= 175U)
        {
            verified = true;
        }
        else
        {
            K40_GUI_SetColor(RED);
            K40_GUI_DispString(135, 285, (const uint8_t *)"VERIFY FAILED - RETRY", 0U);
            Delay_ms(1200U);
        }
    } while(!verified);

    K40_GUI_Clear(WHITE);
    K40_GUI_SetColor(GREEN);
    K40_GUI_DispString(125, 135, (const uint8_t *)"CALIBRATION OK", 0U);
    K40_GUI_DispString(90, 170, (const uint8_t *)"SAVING SETTINGS...", 0U);
    Delay_ms(700U);
    K40_GUI_SetColor(FK_COLOR);
    K40_GUI_SetBkColor(BK_COLOR);
}

u16 Key_value(u8 total_rect, const K40_GUI_RECT *menuRect)
{
    u8 i = 0;
    u16 x, y;

    TS_Get_Coordinates(&x, &y);

    for(i = 0; i < total_rect; i++)
    {
        if((x >= menuRect[i].x0) &&
           (x <= menuRect[i].x1) &&
           (y >= menuRect[i].y0) &&
           (y <= menuRect[i].y1))
        {
            return i;
        }
    }

    return IDLE_TOUCH;
}

void loopTouchScreen(void)
{
    K40_MKS_TouchPoll();
    touchScreenIsPress = (K40_MKS_TouchIsPressed() != 0U);
}

u8 isPress(void)
{
    return touchScreenIsPress;
}

void (*TSC_ReDrawTouchItem)(u8 positon, u8 is_press);

/* ---------------------------------------------------------
 * Original touch function
 * --------------------------------------------------------- */

u16 KEY_GetValue(u8 total_rect, const K40_GUI_RECT *menuRect)
{
    static u16 key_num = IDLE_TOUCH;
    static bool firstPress = true;

    u16 key_return = IDLE_TOUCH;

    if(touchScreenIsPress)
    {
        if(firstPress)
        {
            key_num = Key_value(total_rect, menuRect);
            firstPress = false;

            TSC_ReDrawTouchItem(key_num, 1);
        }
    }
    else
    {
        if(firstPress == false)
        {
            TSC_ReDrawTouchItem(key_num, 0);

            key_return = key_num;
            key_num = IDLE_TOUCH;
            firstPress = true;
        }
    }

    return key_return;
}

/* ---------------------------------------------------------
 * Continuous touch state
 *
 * Returns the key while pressed.
 * Returns the last key once on release.
 * --------------------------------------------------------- */

u16 KEY_GetTouchState(
    u8 total_rect,
    const K40_GUI_RECT *menuRect,
    bool *pressed
)
{
    static u16 key_num = IDLE_TOUCH;
    static bool firstPress = true;

    u16 key_return = IDLE_TOUCH;

    if(pressed == NULL)
        return IDLE_TOUCH;

    *pressed = false;

    if(touchScreenIsPress)
    {
        if(firstPress)
        {
            key_num = Key_value(total_rect, menuRect);
            firstPress = false;

            TSC_ReDrawTouchItem(key_num, 1);
        }

        if(key_num != IDLE_TOUCH)
        {
            *pressed = true;
            key_return = key_num;
        }
    }
    else
    {
        if(firstPress == false)
        {
            TSC_ReDrawTouchItem(key_num, 0);

            key_return = key_num;

            key_num = IDLE_TOUCH;
            firstPress = true;
        }
    }

    return key_return;
}

u16 KNOB_GetRV(K40_GUI_RECT *knob)
{
    u16 key_return = IDLE_TOUCH;
    u16 x = 0, y = 0;

    static u16 oldx = 0, oldy = 0;
    static u32 mytime;

    if(touchScreenIsPress &&
       (u32)(OS_GetTime() - mytime) >= 1U)
    {
        mytime = OS_GetTime();

        TS_Get_Coordinates(&x, &y);

        if(x > knob->x0 && x < knob->x1 &&
           y > knob->y0 && y < knob->y1)
        {
            if(x > oldx + 5)
            {
                if(oldy > (knob->y0 + knob->y1) / 2)
                    key_return = KNOB_DEC;
                else
                    key_return = KNOB_INC;
            }
            else if(x < oldx - 5)
            {
                if(oldy > (knob->y0 + knob->y1) / 2)
                    key_return = KNOB_INC;
                else
                    key_return = KNOB_DEC;
            }

            if(y > oldy + 5)
            {
                if(x > (knob->x0 + knob->x1) / 2)
                    key_return = KNOB_INC;
                else
                    key_return = KNOB_DEC;
            }
            else if(y < oldy - 5)
            {
                if(x > (knob->x0 + knob->x1) / 2)
                    key_return = KNOB_DEC;
                else
                    key_return = KNOB_INC;
            }
        }
    }

    if(key_return != IDLE_TOUCH)
    {
        oldx = x;
        oldy = y;
    }

    return key_return;
}
