#include "mks_touch_adapter.h"
#include "mks_touch_screen.h"

static volatile uint16_t k40TouchX;
static volatile uint16_t k40TouchY;
static volatile uint8_t k40TouchPressed;
static volatile uint8_t k40TouchValid;

void K40_MKS_TouchPoll(void)
{
    TOUCH_EVENT event = {0U, 0U, PEN_NONE, 0};

    getTouchEvent(&event);

    if(event.state == PEN_DOWN || event.state == PEN_KEEP)
    {
        if(event.x < 480U && event.y < 320U)
        {
            k40TouchX = event.x;
            /* The MKS TFT35 ADS7843 event Y axis is inverted relative
             * to the K40 scene coordinates. Correct it only at this
             * adapter boundary; leave the native MKS driver untouched. */
            k40TouchY = (uint16_t)(319U - event.y);
            k40TouchValid = 1U;
            k40TouchPressed = 1U;
        }
    }
    else if(event.state == PEN_UP)
    {
        k40TouchPressed = 0U;
    }
}

uint8_t K40_MKS_TouchIsPressed(void)
{
    return k40TouchPressed;
}

uint8_t K40_MKS_TouchGetCoordinates(uint16_t *x, uint16_t *y)
{
    if(x == 0 || y == 0 || k40TouchValid == 0U)
        return 0U;

    *x = k40TouchX;
    *y = k40TouchY;
    return 1U;
}
