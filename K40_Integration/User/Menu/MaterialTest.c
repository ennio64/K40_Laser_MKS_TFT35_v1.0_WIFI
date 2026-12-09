#include "MaterialTest.h"
#include "includes.h"
#include "touch_process.h"
#include "ExitButton.h"
#include "MaterialParameters.h"
#include "MaterialTestJob.h"
#include "Focus.h"

#define MT_COLOR_BLUE       0x04FFU
#define MT_COLOR_CYAN       0x07FFU
#define MT_COLOR_WHITE      0xFFFFU
#define MT_COLOR_YELLOW     0xFFE0U
#define MT_COLOR_RED        0xF800U
#define MT_COLOR_ORANGE     0xFD20U
#define MT_COLOR_GREEN      0x07E0U
#define MT_COLOR_DARK       0x0210U
#define MT_COLOR_INFO_BG    0x02D9U
#define MT_COLOR_ERROR_BG   0xFE60U
#define MT_COLOR_WARNING_BG 0xFC60U
#define MT_COLOR_CYAN_BRIGHT 0x07FFU
#define MT_DISPLAY_REFRESH  25U

/* Minimum time a warning popup stays on screen before a transient READY
 * transition is allowed to auto-dismiss it. Prevents a
 * WARNING -> READY -> WARNING bounce from flashing the popup for one frame. */
#define MT_WARNING_MIN_VISIBLE_TICKS 50U /* 500 ms */

/* ABORT JOB bounds on the 480x240 monitor BMP, translated by MT_PANEL_Y. */
#define MT_MONITOR_ABORT_X0 318U
#define MT_MONITOR_ABORT_Y0 250U
#define MT_MONITOR_ABORT_X1 463U
#define MT_MONITOR_ABORT_Y1 277U

/* JOB monitor HOLD / CYCLE START bitmap and touch bounds.
 * Exact requested placement: X=318, Y=214, 146x28 px; directly above ABORT JOB. */
#define MT_MONITOR_ACTION_X0 318U
#define MT_MONITOR_ACTION_Y0 214U
#define MT_MONITOR_ACTION_X1 (MT_MONITOR_ACTION_X0 + MT_MONITOR_HOLD_WIDTH - 1U)
#define MT_MONITOR_ACTION_Y1 (MT_MONITOR_ACTION_Y0 + MT_MONITOR_HOLD_HEIGHT - 1U)

/* Matrix and scales use the complete left-hand work area. */
#define MT_GRID_X           76U    /* 70 + 6: contenuto spostato a destra */
#define MT_GRID_Y           75U
#define MT_GRID_W           250U
#define MT_GRID_H           146U

/* Fixed numeric scale geometry. SPEED values can grow to five digits
 * (10000); a fixed cell width keeps the seven-segment height constant
 * regardless of the digit count. */
#define MT_SPEED_LABEL_X    20U    /* 14 + 6 */
#define MT_SPEED_LABEL_W    50U
#define MT_SCALE_HEIGHT     14U

/* Orange bounding corner delimiters & active FRAMING... dashed perimeter.
 * Encloses dynamic header, matrix, numeric scales, SPEED and POWER %
 * while staying cleanly above the bottom-left 09_T_Title (Y=263). */
#define MT_PERIM_X          5U     /* 2 + 6 (shift) - 3 (lato sx) */
#define MT_PERIM_Y          47U
#define MT_PERIM_W          328U   /* destra 332 - sinistra 5 + 1 */
#define MT_PERIM_H          212U   /* 210 + 2 (lato basso) */
#define MT_PERIM_THICK      2U
#define MT_PERIM_CORNER_ARM 13U
#define MT_PERIM_DASH_LEN   7U
#define MT_PERIM_DASH_GAP   5U

/* 5x7 pixel alphabet used by monitor labels and popup text. */
#define MT_ALPHA_SCALE 2U
#define MT_ALPHA_GLYPH_W 5U
#define MT_ALPHA_GLYPH_H 7U
#define MT_ALPHA_ADVANCE 12U /* 10px glyph + 2px inter-character gap */

/* Slim 115x34 operational buttons aligned with grid top (Y=76), centered
 * equidistantly around START JOB (18px gaps), keeping EXIT (115x59) unchanged. */
#define MT_BUTTON_X         359U
#define MT_BUTTON_FRAME_Y    76U
#define MT_BUTTON_START_Y   128U
#define MT_BUTTON_MODE_Y    180U
#define MT_BUTTON_EXIT_Y    230U

/* All three popup artworks are native 300x180 BMPs, centered on screen. */
#define MT_POPUP_X           90U
#define MT_POPUP_Y           70U
#define MT_POPUP_WIDTH      MT_POPUP_PANEL_WIDTH
#define MT_POPUP_HEIGHT     MT_POPUP_PANEL_HEIGHT

static u8 materialGridSize = 5U;
static bool materialFramingActive = false;
static u8 materialFramingDashPhase = 0U;

/* Used by popup restoration before its definition below. */
static void materialDrawStatus(void);
static void materialDrawAlphaHeaderCentered(u16 x, u16 y, u16 w,
                                            const char *text, u16 color,
                                            u8 scale, u16 advance);

/* Shared Material Test glyph renderers, defined with the monitor helpers. */
static void materialDrawAlphaText(u16 x, u16 y, const char *text, u16 color);
static void materialDrawAlphaTextScaled(u16 x, u16 y, const char *text,
                                        u16 color, u8 scale, u16 advance);
static void materialDrawSegmentField(u16 x, u16 y, u16 w, u16 h,
                                     const char *text, u8 preferredHeight,
                                     u16 color);
static void materialDrawSegmentFieldFixed(u16 x, u16 y, u16 w, u16 h,
                                          const char *text, u8 fixedHeight,
                                          u16 color);

/* The matrix itself is the direct entry point to Parameter Test. */
/* Modal hitboxes are evaluated separately: the matrix hitbox covers much
 * of the central area and would otherwise capture popup touches first. */
static const K40_GUI_RECT materialPopupTouchRect[] = {
    {114, 200, 233, 237}, /* ABORT: exact visible bitmap bounds */
    {249, 200, 369, 237}  /* EXECUTE: exact visible bitmap bounds */
};
static bool materialPopupTouchMode = false;
static bool materialPopupTouchLatched = false;
static u8 materialPopupTouchKey = 0xFFU;

/* Dedicated modal sampler: KEY_GetValue() has static press state shared by
 * the active rectangle list. Switching rectangle lists at READY_CONFIRM can
 * leave a key selected from the underlying scene. This sampler has its own
 * press/release latch and cannot return matrix/jog key indices. */
static u16 materialGetPopupTouchKey(void)
{
    u16 x = 0U;
    u16 y = 0U;

    if(isPress())
    {
        if(!materialPopupTouchLatched)
        {
            TS_Get_Coordinates(&x, &y);
            materialPopupTouchKey = 0xFFU;
            if(x >= materialPopupTouchRect[0].x0 && x <= materialPopupTouchRect[0].x1
               && y >= materialPopupTouchRect[0].y0 && y <= materialPopupTouchRect[0].y1)
                materialPopupTouchKey = 0U;
            else if(x >= materialPopupTouchRect[1].x0 && x <= materialPopupTouchRect[1].x1
                    && y >= materialPopupTouchRect[1].y0 && y <= materialPopupTouchRect[1].y1)
                materialPopupTouchKey = 1U;
            materialPopupTouchLatched = true;
        }
        return 0xFFFFU;
    }

    if(materialPopupTouchLatched)
    {
        u8 releasedKey = materialPopupTouchKey;
        materialPopupTouchLatched = false;
        materialPopupTouchKey = 0xFFU;
        return (releasedKey <= 1U) ? releasedKey : 0xFFFFU;
    }
    return 0xFFFFU;
}

/* The live monitor is a modal touch layer. Its ABORT JOB target overlaps the
 * scene EXIT rectangle, so do not use KEY_GetValue()'s shared rectangle list
 * while the monitor is visible. This sampler owns its press/release latch and
 * resolves monitor actions without allowing EXIT to receive those touches. */
static bool materialMonitorTouchLatched = false;
static u8 materialMonitorTouchKey = 0xFFU;

static u16 materialGetMonitorTouchKey(void)
{
    u16 x = 0U;
    u16 y = 0U;

    if(isPress())
    {
        if(!materialMonitorTouchLatched)
        {
            TS_Get_Coordinates(&x, &y);
            materialMonitorTouchKey = 0xFFU;
            if(x >= MT_MONITOR_ABORT_X0 && x <= MT_MONITOR_ABORT_X1
               && y >= MT_MONITOR_ABORT_Y0 && y <= MT_MONITOR_ABORT_Y1)
                materialMonitorTouchKey = 8U;
            else if(MaterialTestJob_IsRunning() && !MaterialTestJob_IsFrame()
                    && x >= MT_MONITOR_ACTION_X0 && x <= MT_MONITOR_ACTION_X1
                    && y >= MT_MONITOR_ACTION_Y0 && y <= MT_MONITOR_ACTION_Y1)
                materialMonitorTouchKey = MaterialTestJob_IsPaused() ? 10U : 9U;
            materialMonitorTouchLatched = true;
            TSC_ReDrawTouchItem(materialMonitorTouchKey, 1U);
        }
        return 0xFFFFU;
    }

    if(materialMonitorTouchLatched)
    {
        u8 releasedKey = materialMonitorTouchKey;
        materialMonitorTouchLatched = false;
        materialMonitorTouchKey = 0xFFU;
        TSC_ReDrawTouchItem(releasedKey, 0U);
        return (releasedKey == 8U || releasedKey == 9U || releasedKey == 10U)
             ? releasedKey : 0xFFFFU;
    }
    return 0xFFFFU;
}

static const K40_GUI_RECT materialTouchRect[] = {
    { 10, 46, 353, 286}, /* matrix, header and scales -> Parameter Test (+6) */
    {MT_BUTTON_X, MT_BUTTON_MODE_Y, 474U, (u16)(MT_BUTTON_MODE_Y + MT_MODE_BUTTON_HEIGHT - 1U)}, /* CUT / ENGRAVE */
    {MT_BUTTON_X, MT_BUTTON_FRAME_Y, 474U, (u16)(MT_BUTTON_FRAME_Y + MT_FRAME_BUTTON_HEIGHT - 1U)}, /* FRAME */
    {MT_BUTTON_X, MT_BUTTON_START_Y, 474U, (u16)(MT_BUTTON_START_Y + MT_START_BUTTON_HEIGHT - 1U)}, /* START JOB */
    {MT_BUTTON_X, MT_BUTTON_EXIT_Y, 474, 289}, /* EXIT */
    {390, 0, 478, 44}, /* common header SETUP entry */
    {138, 200, 234, 230}, /* estimated-time popup ABORT (native BMP scale) */
    {248, 200, 346, 230}, /* estimated-time popup EXECUTE (native BMP scale) */
    {MT_MONITOR_ABORT_X0, MT_MONITOR_ABORT_Y0,
     MT_MONITOR_ABORT_X1, MT_MONITOR_ABORT_Y1}, /* live JOB monitor ABORT JOB */
    {MT_MONITOR_ACTION_X0, MT_MONITOR_ACTION_Y0,
     MT_MONITOR_ACTION_X1, MT_MONITOR_ACTION_Y1}, /* live JOB monitor HOLD */
    {MT_MONITOR_ACTION_X0, MT_MONITOR_ACTION_Y0,
     MT_MONITOR_ACTION_X1, MT_MONITOR_ACTION_Y1}  /* live JOB monitor CYCLE START */
};

static void materialDrawGrid(void)
{
    u8 row, col;
    char label[12];
    const u16 speedMin = materialTestSettings.speedMin;
    const u16 speedMax = materialTestSettings.speedMax;
    const u16 powerMin = materialTestSettings.powerMin;
    const u16 powerMax = materialTestSettings.powerMax;
    const bool engraveMode = materialTestSettings.engraveMode;

    /* Dynamic centered header above the matrix: "<N>x<N> CUT|ENGRAVE <W>x<H> mm". */
    {
        char header[32];
        size_t headerLen;
        (void)snprintf(header, sizeof(header), "%ux%u %s %ux%u mm",
                       (unsigned)materialGridSize,
                       (unsigned)materialGridSize,
                       engraveMode ? "ENGRAVE" : "CUT",
                       (unsigned)(materialTestSettings.widthMm + 0.5f),
                       (unsigned)(materialTestSettings.heightMm + 0.5f));
        headerLen = strlen(header);
        if(headerLen > 0U && (u16)(headerLen * 11U - 1U) <= MT_GRID_W)
            materialDrawAlphaHeaderCentered(MT_GRID_X, 55U, MT_GRID_W, header,
                                            MT_COLOR_CYAN, 2U, 11U);
        else
            materialDrawAlphaHeaderCentered(MT_GRID_X, 59U, MT_GRID_W, header,
                                            MT_COLOR_CYAN, 1U, 7U);
    }

    /* SPEED vertical bitmap heading to the left of the numeric speed scale,
     * centered vertically on the matrix height. */
    CUSTOM_DrawBitmap(9U,
                      (u16)(MT_GRID_Y + ((MT_GRID_H - MT_SPEED_LABEL_HEIGHT) / 2U)),
                      MT_SPEED_LABEL_WIDTH, MT_SPEED_LABEL_HEIGHT,
                      MT_SPEED_LABEL_ADDR);

    /* Draw individual cells with a 2-pixel black separation. */
    for(row = 0U; row < materialGridSize; row++)
    {
        for(col = 0U; col < materialGridSize; col++)
        {
            u16 x0 = (u16)(MT_GRID_X + ((u32)col * MT_GRID_W) / materialGridSize);
            u16 x1 = (u16)(MT_GRID_X + ((u32)(col + 1U) * MT_GRID_W) / materialGridSize);
            u16 y0 = (u16)(MT_GRID_Y + ((u32)row * MT_GRID_H) / materialGridSize);
            u16 y1 = (u16)(MT_GRID_Y + ((u32)(row + 1U) * MT_GRID_H) / materialGridSize);

            /* Inset by one pixel on the first side and two on the
             * opposite side, producing a 2-pixel gap between cells. */
            u16 cellX0 = (u16)(x0 + 1U);
            u16 cellX1 = (u16)(x1 - 2U);
            u16 cellY0 = (u16)(y0 + 1U);
            u16 cellY1 = (u16)(y1 - 2U);

            if(engraveMode)
            {
                /* ENGRAVE: fill each cell with its grayscale value. */
                u32 step = ((u32)row * materialGridSize + col) * 190U /
                           ((u32)materialGridSize * materialGridSize - 1U);

                u8 shade = (u8)(238U - step);

                u16 gray = (u16)((((u16)(shade >> 3)) << 11) |
                                 (((u16)(shade >> 2)) << 5) |
                                 ((u16)(shade >> 3)));

                K40_GUI_FillRectColor(cellX0, cellY0, cellX1, cellY1, gray);
            }

            /* Both CUT and ENGRAVE show the blue cell perimeter. */
            K40_GUI_SetColor(MT_COLOR_BLUE);
            K40_GUI_DrawRect(cellX0, cellY0, cellX1, cellY1);
        }
    }

    /* SPEED vertical scale. Fixed cell width and fixed seven-segment
     * height: a five-digit 10000 value does not shrink the glyphs. */
    for(row = 0U; row < materialGridSize; row++)
    {
        /* Match the generated board: SPEED increases from top to bottom. */
        u16 value = (u16)(speedMin +
            (((u32)(speedMax - speedMin) * row) / (materialGridSize - 1U)));

        u16 y0 = (u16)(MT_GRID_Y + ((u32)row * MT_GRID_H) / materialGridSize);
        u16 y1 = (u16)(MT_GRID_Y + ((u32)(row + 1U) * MT_GRID_H) / materialGridSize);

        (void)sprintf(label, "%u", (unsigned)value);

        materialDrawSegmentFieldFixed(MT_SPEED_LABEL_X, y0, MT_SPEED_LABEL_W,
                                      (u16)(y1 - y0), label, MT_SCALE_HEIGHT,
                                      MT_COLOR_WHITE);
    }

    /* POWER horizontal scale. Fixed seven-segment height. */
    for(col = 0U; col < materialGridSize; col++)
    {
        u16 value = (u16)(powerMin +
            (((u32)(powerMax - powerMin) * col) / (materialGridSize - 1U)));

        u16 x0 = (u16)(MT_GRID_X + ((u32)col * MT_GRID_W) / materialGridSize);
        u16 x1 = (u16)(MT_GRID_X + ((u32)(col + 1U) * MT_GRID_W) / materialGridSize);

        (void)sprintf(label, "%u", (unsigned)value);

        materialDrawSegmentFieldFixed(x0, 221U, (u16)(x1 - x0), 20U,
                                      label, MT_SCALE_HEIGHT, MT_COLOR_WHITE);
    }

    /* POWER (%) bitmap heading centered beneath the horizontal power scale. */
    CUSTOM_DrawBitmap((u16)(MT_GRID_X + ((MT_GRID_W - MT_POWER_LABEL_WIDTH) / 2U)),
                      242U,
                      MT_POWER_LABEL_WIDTH, MT_POWER_LABEL_HEIGHT,
                      MT_POWER_LABEL_ADDR);
}

static void materialDrawTestPerimeter(bool framingActive, u8 dashPhase)
{
    const u16 x0 = MT_PERIM_X;
    const u16 y0 = MT_PERIM_Y;
    const u16 x1 = (u16)(MT_PERIM_X + MT_PERIM_W - 1U);
    const u16 y1 = (u16)(MT_PERIM_Y + MT_PERIM_H - 1U);
    const u16 thick = MT_PERIM_THICK;

    /* Clear only the 2px perimeter strips so grid, labels and title stay flicker-free. */
    K40_GUI_FillRectColor(x0, y0, x1, (u16)(y0 + thick - 1U), BLACK);
    K40_GUI_FillRectColor(x0, (u16)(y1 - thick + 1U), x1, y1, BLACK);
    K40_GUI_FillRectColor(x0, y0, (u16)(x0 + thick - 1U), y1, BLACK);
    K40_GUI_FillRectColor((u16)(x1 - thick + 1U), y0, x1, y1, BLACK);

    if(framingActive)
    {
        const u16 period = (u16)(MT_PERIM_DASH_LEN + MT_PERIM_DASH_GAP);
        const u16 smallArm = 9U;
        u16 pos;

        for(pos = (u16)(dashPhase % period); pos <= (u16)(x1 - x0); pos = (u16)(pos + period))
        {
            u16 dx0 = (u16)(x0 + pos);
            u16 dx1 = (u16)(dx0 + MT_PERIM_DASH_LEN - 1U);
            if(dx1 > x1) dx1 = x1;
            K40_GUI_FillRectColor(dx0, y0, dx1, (u16)(y0 + thick - 1U), MT_COLOR_ORANGE);
            K40_GUI_FillRectColor(dx0, (u16)(y1 - thick + 1U), dx1, y1, MT_COLOR_ORANGE);
        }
        for(pos = (u16)(dashPhase % period); pos <= (u16)(y1 - y0); pos = (u16)(pos + period))
        {
            u16 dy0 = (u16)(y0 + pos);
            u16 dy1 = (u16)(dy0 + MT_PERIM_DASH_LEN - 1U);
            if(dy1 > y1) dy1 = y1;
            K40_GUI_FillRectColor(x0, dy0, (u16)(x0 + thick - 1U), dy1, MT_COLOR_ORANGE);
            K40_GUI_FillRectColor((u16)(x1 - thick + 1U), dy0, x1, dy1, MT_COLOR_ORANGE);
        }

        /* Keep all 4 orange corners anchored to the dashed framing perimeter. */
        K40_GUI_FillRectColor(x0, y0, (u16)(x0 + smallArm - 1U), (u16)(y0 + thick - 1U), MT_COLOR_ORANGE);
        K40_GUI_FillRectColor(x0, y0, (u16)(x0 + thick - 1U), (u16)(y0 + smallArm - 1U), MT_COLOR_ORANGE);
        K40_GUI_FillRectColor((u16)(x1 - smallArm + 1U), y0, x1, (u16)(y0 + thick - 1U), MT_COLOR_ORANGE);
        K40_GUI_FillRectColor((u16)(x1 - thick + 1U), y0, x1, (u16)(y0 + smallArm - 1U), MT_COLOR_ORANGE);
        K40_GUI_FillRectColor(x0, (u16)(y1 - thick + 1U), (u16)(x0 + smallArm - 1U), y1, MT_COLOR_ORANGE);
        K40_GUI_FillRectColor(x0, (u16)(y1 - smallArm + 1U), (u16)(x0 + thick - 1U), y1, MT_COLOR_ORANGE);
        K40_GUI_FillRectColor((u16)(x1 - smallArm + 1U), (u16)(y1 - thick + 1U), x1, y1, MT_COLOR_ORANGE);
        K40_GUI_FillRectColor((u16)(x1 - thick + 1U), (u16)(y1 - smallArm + 1U), x1, y1, MT_COLOR_ORANGE);
    }
    else
    {
        const u16 arm = MT_PERIM_CORNER_ARM;
        K40_GUI_FillRectColor(x0, y0, (u16)(x0 + arm - 1U), (u16)(y0 + thick - 1U), MT_COLOR_ORANGE);
        K40_GUI_FillRectColor(x0, y0, (u16)(x0 + thick - 1U), (u16)(y0 + arm - 1U), MT_COLOR_ORANGE);
        K40_GUI_FillRectColor((u16)(x1 - arm + 1U), y0, x1, (u16)(y0 + thick - 1U), MT_COLOR_ORANGE);
        K40_GUI_FillRectColor((u16)(x1 - thick + 1U), y0, x1, (u16)(y0 + arm - 1U), MT_COLOR_ORANGE);
        K40_GUI_FillRectColor(x0, (u16)(y1 - thick + 1U), (u16)(x0 + arm - 1U), y1, MT_COLOR_ORANGE);
        K40_GUI_FillRectColor(x0, (u16)(y1 - arm + 1U), (u16)(x0 + thick - 1U), y1, MT_COLOR_ORANGE);
        K40_GUI_FillRectColor((u16)(x1 - arm + 1U), (u16)(y1 - thick + 1U), x1, y1, MT_COLOR_ORANGE);
        K40_GUI_FillRectColor((u16)(x1 - thick + 1U), (u16)(y1 - arm + 1U), x1, y1, MT_COLOR_ORANGE);
    }
}

static void materialDrawFrameButton(bool framingActive)
{
    CUSTOM_DrawBitmap(MT_BUTTON_X, MT_BUTTON_FRAME_Y,
                      MT_FRAME_BUTTON_WIDTH, MT_FRAME_BUTTON_HEIGHT,
                      framingActive ? MT_FRAMING_BUTTON_ADDR : MT_FRAME_BUTTON_ADDR);
}

static void materialDrawScene(void)
{
    /* Keep the common header/footer intact; redraw only the central scene. */
    K40_GUI_FillRectColor(2U, 45U, 476U, 289U, BLACK);
    materialDrawGrid();
    materialDrawTestPerimeter(materialFramingActive, materialFramingDashPhase);
    CUSTOM_DrawBitmap(7U, 263U, MT_TITLE_WIDTH, MT_TITLE_HEIGHT, MT_TITLE_ADDR);

    materialDrawFrameButton(materialFramingActive);
    CUSTOM_DrawBitmap(MT_BUTTON_X, MT_BUTTON_START_Y,
                      MT_START_BUTTON_WIDTH, MT_START_BUTTON_HEIGHT,
                      materialFramingActive ? MT_START_BUTTON_DIS_ADDR
                                            : MT_START_BUTTON_ADDR);
    CUSTOM_DrawBitmap(MT_BUTTON_X, MT_BUTTON_MODE_Y,
                      MT_MODE_BUTTON_WIDTH, MT_MODE_BUTTON_HEIGHT,
                      materialTestSettings.engraveMode ?
                      (materialFramingActive ? MT_ENGRAVE_BUTTON_DIS_ADDR
                                             : MT_ENGRAVE_BUTTON_ADDR) :
                      (materialFramingActive ? MT_CUT_BUTTON_DIS_ADDR
                                             : MT_CUT_BUTTON_ADDR));

    /* The footer remains a graphical controller fascia; all job messages use
     * the dedicated modal popup layer, never the work area or footer. */

    /* The central redraw clears the EXIT area too; restore the native
     * 115x38 artwork at the same Y=249 baseline used by Lens Setup BACK.
     * Keep the 115x59 touch rectangle unchanged and do not stretch the BMP. */
    CUSTOM_DrawBitmap(MT_BUTTON_X, 249U, 115U, 38U,
                      materialFramingActive ? JOG_ADDR_BUTTON_EXIT_DISABLED
                                            : JOG_ADDR_BUTTON_EXIT_BLUE);
}

static void materialDrawAlphaCentered(u16 x, u16 y, u16 w, u16 h,
                                      const char *text, u16 color);

static void materialDrawEstimatePopup(void)
{
    char timeText[32];
    uint32_t totalSeconds = MaterialTestJob_EstimatedSeconds();
    uint32_t minutes = totalSeconds / 60U;
    uint32_t seconds = totalSeconds % 60U;

    /* The confirmation is a true modal overlay: draw its native 300x180
     * artwork centered over the existing scene. Do not rebuild the work area
     * here; closing ABORT restores the underlying scene without changing state. */
    CUSTOM_DrawBitmap(MT_POPUP_X, MT_POPUP_Y, MT_POPUP_WIDTH, MT_POPUP_HEIGHT,
                      MT_CONFIRM_PANEL_ADDR);
    (void)snprintf(timeText, sizeof(timeText), "%lu min %lu sec",
                   (unsigned long)minutes, (unsigned long)seconds);
    materialDrawAlphaCentered(90U, 134U, 300U, 24U, timeText, MT_COLOR_WHITE);
}

static void materialDrawPopupSmallText(u16 y, const char *message, u16 color);

static void materialDrawPopupMessage(u16 y, const char *message, u16 color)
{
    /* Popup copy is rendered with a compact 5x7 font, word-wrapped to at
     * most two centered lines. The renderer never writes outside the panel. */
    materialDrawPopupSmallText(y, message, color);
}

static void materialDrawInfoPopup(const char *message)
{
    char displayMessage[48];
    const char *separator;
    size_t length;

    CUSTOM_DrawBitmap(MT_POPUP_X, MT_POPUP_Y,
                      MT_POPUP_WIDTH, MT_POPUP_HEIGHT, MT_INFO_PANEL_ADDR);
    /* Replace the artwork's generic PREPARING GCODE caption with the live
     * status; the smaller PLEASE WAIT hint remains part of the BMP. */
    K40_GUI_FillRectColor(108U, 174U, 371U, 202U, MT_COLOR_INFO_BG);

    /* Status labels composed of two concepts are deliberately split at the
     * separator, rather than relying on width-based wrapping. */
    if(message == NULL) message = "JOB INFO";
    separator = strstr(message, " - ");
    if(separator != NULL)
    {
        size_t firstLength = (size_t)(separator - message);
        size_t secondLength = strlen(separator + 3U);
        if(firstLength + secondLength + 2U <= sizeof(displayMessage))
        {
            memcpy(displayMessage, message, firstLength);
            displayMessage[firstLength] = '\n';
            memcpy(displayMessage + firstLength + 1U, separator + 3U,
                   secondLength + 1U);
            materialDrawPopupMessage(178U, displayMessage, MT_COLOR_WHITE);
            return;
        }
    }
    length = strlen(message);
    if(length >= sizeof(displayMessage)) length = sizeof(displayMessage) - 1U;
    memcpy(displayMessage, message, length);
    displayMessage[length] = '\0';
    materialDrawPopupMessage(178U, displayMessage, MT_COLOR_WHITE);
}

static void materialDrawErrorPopup(const char *message)
{
    CUSTOM_DrawBitmap(MT_POPUP_X, MT_POPUP_Y,
                      MT_POPUP_WIDTH, MT_POPUP_HEIGHT, MT_ERROR_PANEL_ADDR);
    /* The message replaces the sample text printed in the supplied artwork. */
    K40_GUI_FillRectColor(104U, 146U, 375U, 194U, MT_COLOR_ERROR_BG);
    materialDrawPopupMessage(148U, message, 0x0000U);
}

static void materialDrawWarningPopup(const char *message)
{
    CUSTOM_DrawBitmap(MT_POPUP_X, MT_POPUP_Y,
                      MT_POPUP_WIDTH, MT_POPUP_HEIGHT, MT_WARNING_PANEL_ADDR);
    /* Replace the artwork's sample warning text, preserving the OK button. */
    K40_GUI_FillRectColor(108U, 151U, 372U, 181U, MT_COLOR_WARNING_BG);
    materialDrawPopupMessage(154U, message, 0x0000U);
}

static bool materialIsInfoStatus(const char *status)
{
    return status != NULL
        && (strcmp(status, "GCODE READY") == 0
            || strcmp(status, "JOB COMPLETE") == 0
            || strcmp(status, "JOB COMPLETE / GCODE SAVED") == 0);
}

static bool materialErrorTouchLatched = false;
static bool materialErrorTouchPressed = false;

static u16 materialGetErrorTouchKey(void)
{
    u16 x = 0U;
    u16 y = 0U;
    if(isPress())
    {
        if(!materialErrorTouchLatched)
        {
            TS_Get_Coordinates(&x, &y);
            materialErrorTouchPressed =
                (x >= 190U && x <= 290U && y >= 195U && y <= 235U);
            materialErrorTouchLatched = true;
        }
        return 0xFFFFU;
    }
    if(materialErrorTouchLatched)
    {
        bool pressed = materialErrorTouchPressed;
        materialErrorTouchLatched = false;
        materialErrorTouchPressed = false;
        return pressed ? 0U : 0xFFFFU;
    }
    return 0xFFFFU;
}

/* Keep the popup touch feedback independent from the EXIT button callback.
 * The legacy callback only knows the EXIT key, so popup keys otherwise had no
 * pressed-state feedback even though their release was dispatched correctly. */
static void materialTouchCallback(u8 position, u8 pressed)
{
    K40_ExitButton_TouchCallback(position, pressed);
    /* The button artwork is baked into the modal/monitor BMP. A tiny cyan
     * press marker gives feedback without redrawing the button in a different
     * visual style. */
    if(materialPopupTouchMode && (position == 0U || position == 1U))
    {
        if(pressed)
        {
            K40_GUI_SetColor(MT_COLOR_CYAN);
            K40_GUI_DrawRect(position == 0U ? 114U : 249U, 200U,
                         position == 0U ? 233U : 369U, 237U);
        }
        else
        {
            materialDrawEstimatePopup();
        }
    }
    else if(!materialPopupTouchMode && position == 8U && pressed)
    {
        K40_GUI_SetColor(MT_COLOR_RED);
        K40_GUI_DrawRect(MT_MONITOR_ABORT_X0, MT_MONITOR_ABORT_Y0,
                     MT_MONITOR_ABORT_X1, MT_MONITOR_ABORT_Y1);
    }
}

/* Live monitor: static frame and controls are a dedicated RGB565 BMP;
 * all machine/job values are rendered dynamically on top. */
static void materialFormatCoordinate(char *out, size_t capacity, float value)
{
    int32_t scaled = (int32_t)(value * 100.0f + ((value >= 0.0f) ? 0.5f : -0.5f));
    uint32_t magnitude = (uint32_t)((scaled < 0) ? -scaled : scaled);
    (void)snprintf(out, capacity, "%s%lu.%02lu",
                   (scaled < 0) ? "-" : "",
                   (unsigned long)(magnitude / 100U),
                   (unsigned long)(magnitude % 100U));
}

/* JOB monitor fields use the same seven-segment glyph renderer as MPos/WPos.
 * All field coordinates are bitmap-local; the panel is placed at TFT Y=45. */
static u8 materialSegmentWidth(u8 height, char ch)
{
    if(ch == ' ') return 4U;
    if(ch == '.') return 2U;
    if(ch == '-') return 4U;
    return (u8)(((u16)height * 9U) / 17U);
}

static void materialDrawSegmentField(u16 x, u16 y, u16 w, u16 h,
                                     const char *text, u8 preferredHeight,
                                     u16 color)
{
    u16 total = 0U, drawX, drawY;
    u8 height = preferredHeight;
    const char *p;
    if(text == NULL || text[0] == '\0' || w == 0U || h == 0U) return;
    for(;;)
    {
        total = 0U;
        for(p = text; *p; ++p)
        {
            total = (u16)(total + materialSegmentWidth(height, *p));
            if(p[1] != '\0') total = (u16)(total + 2U);
        }
        if(total <= w || height <= 7U) break;
        height--;
    }
    drawX = (u16)(x + ((w > total) ? ((w - total) / 2U) : 0U));
    drawY = (u16)(y + ((h > height) ? ((h - height + 1U) / 2U) : 0U));
    for(p = text; *p; ++p)
    {
        if(*p != ' ')
            FOCUS_DrawSegmentCharColor(drawX, drawY, height, *p, color);
        drawX = (u16)(drawX + materialSegmentWidth(height, *p));
        if(p[1] != '\0') drawX = (u16)(drawX + 2U);
    }
}

/* Fixed-height variant: never shrinks the glyphs to fit. The cell width
 * is chosen wide enough for the widest expected value, so five-digit
 * speeds keep the same seven-segment height as three-digit speeds. */
static void materialDrawSegmentFieldFixed(u16 x, u16 y, u16 w, u16 h,
                                          const char *text, u8 fixedHeight,
                                          u16 color)
{
    u16 total = 0U, drawX, drawY;
    const char *p;
    if(text == NULL || text[0] == '\0' || w == 0U || h == 0U) return;
    for(p = text; *p; ++p)
    {
        total = (u16)(total + materialSegmentWidth(fixedHeight, *p));
        if(p[1] != '\0') total = (u16)(total + 2U);
    }
    drawX = (u16)(x + ((w > total) ? ((w - total) / 2U) : 0U));
    drawY = (u16)(y + ((h > fixedHeight) ? ((h - fixedHeight + 1U) / 2U) : 0U));
    for(p = text; *p; ++p)
    {
        if(*p != ' ')
            FOCUS_DrawSegmentCharColor(drawX, drawY, fixedHeight, *p, color);
        drawX = (u16)(drawX + materialSegmentWidth(fixedHeight, *p));
        if(p[1] != '\0') drawX = (u16)(drawX + 2U);
    }
}

/*
 * Dedicated 5x7 vector-like pixel alphabet for monitor headings/events.
 * Glyphs are authored here as 5-bit rows; no system ASCII font ROM or
 * seven-segment letter approximation is used. Numeric fields continue to
 * use the original MPos/WPos seven-segment renderer above.
 */
static bool materialAlphaGlyph(char ch, u8 rows[MT_ALPHA_GLYPH_H])
{
#define G(a,b,c,d,e,f,g) do { rows[0]=(a); rows[1]=(b); rows[2]=(c); \
    rows[3]=(d); rows[4]=(e); rows[5]=(f); rows[6]=(g); return true; } while(0)
    if(ch >= 'a' && ch <= 'z') ch = (char)(ch - 'a' + 'A');
    switch(ch)
    {
    case 'A': G(14,17,17,31,17,17,17);
    case 'B': G(30,17,17,30,17,17,30);
    case 'C': G(14,17,16,16,16,17,14);
    case 'D': G(30,17,17,17,17,17,30);
    case 'E': G(31,16,16,30,16,16,31);
    case 'F': G(31,16,16,30,16,16,16);
    case 'G': G(14,17,16,23,17,17,15);
    case 'H': G(17,17,17,31,17,17,17);
    case 'I': G(14,4,4,4,4,4,14);
    case 'J': G(7,2,2,2,18,18,12);
    case 'K': G(17,18,20,24,20,18,17);
    case 'L': G(16,16,16,16,16,16,31);
    case 'M': G(17,27,21,21,17,17,17);
    case 'N': G(17,25,21,19,17,17,17);
    case 'O': G(14,17,17,17,17,17,14);
    case 'P': G(30,17,17,30,16,16,16);
    case 'Q': G(14,17,17,17,21,18,13);
    case 'R': G(30,17,17,30,20,18,17);
    case 'S': G(15,16,16,14,1,1,30);
    case 'T': G(31,4,4,4,4,4,4);
    case 'U': G(17,17,17,17,17,17,14);
    case 'V': G(17,17,17,17,17,10,4);
    case 'W': G(17,17,17,21,21,21,10);
    case 'X': G(17,17,10,4,10,17,17);
    case 'Y': G(17,17,10,4,4,4,4);
    case 'Z': G(31,1,2,4,8,16,31);
    case '0': G(14,17,19,21,25,17,14);
    case '1': G(4,12,4,4,4,4,14);
    case '2': G(14,17,1,2,4,8,31);
    case '3': G(30,1,1,14,1,1,30);
    case '4': G(2,6,10,18,31,2,2);
    case '5': G(31,16,16,30,1,1,30);
    case '6': G(14,16,16,30,17,17,14);
    case '7': G(31,1,2,4,8,8,8);
    case '8': G(14,17,17,14,17,17,14);
    case '9': G(14,17,17,15,1,1,14);
    case '-': G(0,0,0,31,0,0,0);
    case '_': G(0,0,0,0,0,0,31);
    case '.': G(0,0,0,0,0,12,12);
    case ':': G(0,12,12,0,12,12,0);
    case '/': G(1,2,2,4,8,8,16);
    case '!': G(4,4,4,4,4,0,4);
    case '?': G(14,17,1,2,4,0,4);
    case '%': G(17,2,4,8,17,0,0);
    case ',': G(0,0,0,0,0,4,8);
    case ';': G(0,4,4,0,4,4,8);
    case '=': G(0,31,0,31,0,0,0);
    case '+': G(0,4,4,31,4,4,0);
    case '(': G(2,4,8,8,8,4,2);
    case ')': G(8,4,2,2,2,4,8);
    case '\'': G(4,4,8,0,0,0,0);
    case ' ': G(0,0,0,0,0,0,0);
    default:  G(31,17,5,4,4,0,4);
    }
#undef G
}

#define MT_POPUP_TEXT_MAX_CHARS 22U
#define MT_POPUP_TEXT_SCALE     2U
#define MT_POPUP_TEXT_ADVANCE  12U
#define MT_POPUP_TEXT_LINE_H   16U

static void materialDrawPopupGlyphLine(u16 y, const char *line, u16 color)
{
    u16 len = 0U, x, i;
    const char *p;
    while(line[len] != '\0') len++;
    x = (u16)((480U - (len * MT_POPUP_TEXT_ADVANCE - ((len > 0U) ? 2U : 0U))) / 2U);
    for(p = line; *p != '\0'; ++p)
    {
        u8 rows[MT_ALPHA_GLYPH_H];
        (void)materialAlphaGlyph(*p, rows);
        for(i = 0U; i < MT_ALPHA_GLYPH_H; ++i)
        {
            u8 col;
            for(col = 0U; col < MT_ALPHA_GLYPH_W; ++col)
            {
                if((rows[i] & (u8)(1U << (MT_ALPHA_GLYPH_W - 1U - col))) != 0U)
                {
                    u8 sx, sy;
                    for(sy = 0U; sy < MT_POPUP_TEXT_SCALE; ++sy)
                        for(sx = 0U; sx < MT_POPUP_TEXT_SCALE; ++sx)
                            K40_GUI_DrawPixel((s16)(x + col * MT_POPUP_TEXT_SCALE + sx),
                                          (s16)(y + i * MT_POPUP_TEXT_SCALE + sy), color);
                }
            }
        }
        x = (u16)(x + MT_POPUP_TEXT_ADVANCE);
    }
}

static void materialDrawPopupSmallText(u16 y, const char *message, u16 color)
{
    char lines[2][MT_POPUP_TEXT_MAX_CHARS + 1U];
    u8 line = 0U;
    u16 used = 0U;
    const char *p = (message != NULL) ? message : "JOB ERROR";

    lines[0][0] = '\0';
    lines[1][0] = '\0';
    while(*p != '\0' && line < 2U)
    {
        u16 wordLen = 0U;
        const char *word;
        while(*p == ' ' || *p == '\t') p++;
        if(*p == '\n')
        {
            p++;
            if(line == 0U) { line = 1U; used = 0U; }
            else break;
            continue;
        }
        if(*p == '\0') break;
        word = p;
        while(word[wordLen] != '\0' && word[wordLen] != ' '
              && word[wordLen] != '\t' && word[wordLen] != '\n')
            wordLen++;
        if(wordLen == 0U) break;

        if(used > 0U && (u16)(used + 1U + wordLen) > MT_POPUP_TEXT_MAX_CHARS)
        {
            if(line == 1U) break;
            line = 1U;
            used = 0U;
        }
        while(wordLen > 0U && line < 2U)
        {
            u16 room = (u16)(MT_POPUP_TEXT_MAX_CHARS - used - (used ? 1U : 0U));
            u16 take = (wordLen < room) ? wordLen : room;
            u16 i;
            if(take == 0U)
            {
                if(line == 1U) break;
                line = 1U;
                used = 0U;
                continue;
            }
            if(used > 0U) lines[line][used++] = ' ';
            for(i = 0U; i < take; ++i) lines[line][used++] = word[i];
            lines[line][used] = '\0';
            word += take;
            wordLen = (u16)(wordLen - take);
            if(wordLen > 0U)
            {
                if(line == 1U) break;
                line = 1U;
                used = 0U;
            }
        }
        /* Advance the source pointer past the complete word. The old V5
         * renderer left p at the word start, repeatedly printing it. */
        while(*p != '\0' && *p != ' ' && *p != '\t' && *p != '\n') p++;
        if(*p == '\n')
        {
            p++;
            if(line == 0U) { line = 1U; used = 0U; }
            else break;
        }
    }

    K40_GUI_SetColor(color);
    materialDrawPopupGlyphLine(y, lines[0], color);
    if(lines[1][0] != '\0')
        materialDrawPopupGlyphLine((u16)(y + MT_POPUP_TEXT_LINE_H), lines[1], color);
}

static u16 materialAlphaTextWidth(const char *text)
{
    u16 count = 0U;
    if(text == NULL) return 0U;
    while(text[count] != '\0') count++;
    return (count == 0U) ? 0U :
        (u16)(count * (MT_ALPHA_GLYPH_W * MT_ALPHA_SCALE) +
              (count - 1U) * 2U);
}

/* Core renderer with explicit scale/advance so titles and monitor labels
 * can share the same glyph table without duplicating the pixel loop. */
static void materialDrawAlphaTextScaled(u16 x, u16 y, const char *text,
                                        u16 color, u8 scale, u16 advance)
{
    u16 cursorX = x;
    const char *p;
    if(text == NULL || scale == 0U || advance == 0U) return;
    for(p = text; *p != '\0'; ++p)
    {
        u8 rows[MT_ALPHA_GLYPH_H];
        u8 row, col;
        (void)materialAlphaGlyph(*p, rows);
        for(row = 0U; row < MT_ALPHA_GLYPH_H; ++row)
        {
            for(col = 0U; col < MT_ALPHA_GLYPH_W; ++col)
            {
                if((rows[row] & (u8)(1U << (MT_ALPHA_GLYPH_W - 1U - col))) != 0U)
                {
                    u8 sx, sy;
                    for(sy = 0U; sy < scale; ++sy)
                        for(sx = 0U; sx < scale; ++sx)
                            K40_GUI_DrawPixel((s16)(cursorX + col * scale + sx),
                                          (s16)(y + row * scale + sy), color);
                }
            }
        }
        cursorX = (u16)(cursorX + advance);
    }
}

static void materialDrawAlphaText(u16 x, u16 y, const char *text, u16 color)
{
    materialDrawAlphaTextScaled(x, y, text, color,
                                MT_ALPHA_SCALE, MT_ALPHA_ADVANCE);
}

static void materialDrawAlphaCentered(u16 x, u16 y, u16 w, u16 h,
                                      const char *text, u16 color)
{
    u16 textWidth = materialAlphaTextWidth(text);
    const u16 glyphHeight = MT_ALPHA_GLYPH_H * MT_ALPHA_SCALE;
    u16 drawX, drawY;
    if(text == NULL || textWidth == 0U || w == 0U || h < glyphHeight) return;
    drawX = (u16)(x + ((w > textWidth) ? ((w - textWidth) / 2U) : 0U));
    drawY = (u16)(y + ((h > glyphHeight) ? ((h - glyphHeight) / 2U) : 0U));
    materialDrawAlphaText(drawX, drawY, text, color);
}

static bool materialAlphaHeaderGlyph(char ch, u8 rows[MT_ALPHA_GLYPH_H])
{
    if(ch == 'x')
    {
        rows[0]=0U; rows[1]=0U; rows[2]=17U; rows[3]=10U; rows[4]=4U; rows[5]=10U; rows[6]=17U;
        return true;
    }
    if(ch == 'm')
    {
        rows[0]=0U; rows[1]=0U; rows[2]=26U; rows[3]=21U; rows[4]=21U; rows[5]=21U; rows[6]=21U;
        return true;
    }
    return materialAlphaGlyph(ch, rows);
}

static void materialDrawAlphaHeaderCentered(u16 x, u16 y, u16 w,
                                            const char *text, u16 color,
                                            u8 scale, u16 advance)
{
    u16 count = 0U, textWidth, cursorX;
    const char *p;
    if(text == NULL || w == 0U || scale == 0U || advance == 0U) return;
    while(text[count] != '\0') count++;
    if(count == 0U) return;
    textWidth = (u16)((count - 1U) * advance + MT_ALPHA_GLYPH_W * scale);
    cursorX = (u16)(x + ((w > textWidth) ? ((w - textWidth) / 2U) : 0U));
    for(p = text; *p != '\0'; ++p)
    {
        u8 rows[MT_ALPHA_GLYPH_H];
        u8 row, col;
        (void)materialAlphaHeaderGlyph(*p, rows);
        for(row = 0U; row < MT_ALPHA_GLYPH_H; ++row)
        {
            for(col = 0U; col < MT_ALPHA_GLYPH_W; ++col)
            {
                if((rows[row] & (u8)(1U << (MT_ALPHA_GLYPH_W - 1U - col))) != 0U)
                {
                    u8 sx, sy;
                    for(sy = 0U; sy < scale; ++sy)
                        for(sx = 0U; sx < scale; ++sx)
                            K40_GUI_DrawPixel((s16)(cursorX + col * scale + sx),
                                          (s16)(y + row * scale + sy), color);
                }
            }
        }
        cursorX = (u16)(cursorX + advance);
    }
}

#define MT_PANEL_Y 49U
#define MT_FIELD(x,y,w,h,txt,color) \
    materialDrawSegmentField((x), (u16)((y) + MT_PANEL_Y), (w), (h), (txt), 14U, (color))

/* Monitor artwork is 480x240 RGB565. It starts 4px below the 45px header.
 * The Material Test footer is shifted to Y=293, leaving 4px below the panel. */
#define MT_MONITOR_BITMAP_WIDTH 480U

static void materialRestoreMonitorCell(u16 x, u16 y, u16 w, u16 h)
{
    /* Restore the exact pixels from the source BMP, not a guessed solid fill.
     * This preserves borders, gradients and the JOB STARTED frame artwork. */
    CUSTOM_RestoreBitmapRect(x, (u16)(y + MT_PANEL_Y), w, h,
                             MT_MONITOR_PANEL_ADDR,
                             MT_MONITOR_BITMAP_WIDTH, x, y);
}

#define MT_MONITOR_FIELD_COUNT 13U
static char materialMonitorFieldCache[MT_MONITOR_FIELD_COUNT][32];
static bool materialMonitorCacheValid[MT_MONITOR_FIELD_COUNT];
static char materialMonitorEventCache[32];
static bool materialMonitorEventCacheValid;
static u32 materialMonitorLastPercent = 0xFFFFFFFFUL;
static MTJ_EXEC_PHASE materialMonitorCurrentPhase = MTJ_EXEC_PHASE_NONE;
static uint32_t materialMonitorCurrentLine = 0U;

/* Resolve the live Material Test phase from FluidNC's Ln status field.
 * If a status report omits Ln, retain the last phase already confirmed. */
static const char *materialMonitorGetPhaseLabel(void)
{
    uint32_t lineNumber;
    MTJ_EXEC_PHASE reportedPhase;

    if(parseAckGetLineNumber(100U, &lineNumber) && lineNumber > 0U)
    {
        materialMonitorCurrentLine = lineNumber;
        reportedPhase = MaterialTestJob_GetPhaseForLine(lineNumber);
        if(reportedPhase != MTJ_EXEC_PHASE_NONE)
            materialMonitorCurrentPhase = reportedPhase;
    }

    switch(materialMonitorCurrentPhase)
    {
        case MTJ_EXEC_PHASE_TEXT_SCALE:
            return "PHASE 1/3 TEXT/SCALE";
        case MTJ_EXEC_PHASE_TEST_MATRIX:
            return "PHASE 2/3 TEST MATRIX";
        case MTJ_EXEC_PHASE_PANEL_PERIMETER:
            return "PHASE 3/3 PANEL CUT";
        case MTJ_EXEC_PHASE_NONE:
        default:
            return "JOB STARTED";
    }
}

static void materialMonitorDrawCached(u8 id, u16 x, u16 y, u16 w, u16 h,
                                      const char *text, u16 color)
{
    if(id >= MT_MONITOR_FIELD_COUNT || text == NULL) return;
    if(!materialMonitorCacheValid[id] ||
       strcmp(materialMonitorFieldCache[id], text) != 0)
    {
        materialRestoreMonitorCell(x, y, w, h);
        MT_FIELD(x, y, w, h, text, color);
        (void)snprintf(materialMonitorFieldCache[id],
                       sizeof(materialMonitorFieldCache[id]), "%s", text);
        materialMonitorCacheValid[id] = true;
    }
}

static void materialMonitorDrawAlphaCached(u8 id, u16 x, u16 y,
                                           u16 w, u16 h,
                                           const char *text, u16 color)
{
    if(id >= MT_MONITOR_FIELD_COUNT || text == NULL) return;
    if(!materialMonitorCacheValid[id] ||
       strcmp(materialMonitorFieldCache[id], text) != 0)
    {
        materialRestoreMonitorCell(x, y, w, h);
        materialDrawAlphaCentered(x, (u16)(y + MT_PANEL_Y), w, h, text, color);
        (void)snprintf(materialMonitorFieldCache[id],
                       sizeof(materialMonitorFieldCache[id]), "%s", text);
        materialMonitorCacheValid[id] = true;
    }
}

static void materialMonitorResetCache(void)
{
    u8 i;
    for(i = 0U; i < MT_MONITOR_FIELD_COUNT; ++i)
    {
        materialMonitorFieldCache[i][0] = '\0';
        materialMonitorCacheValid[i] = false;
    }
    materialMonitorEventCache[0] = '\0';
    materialMonitorEventCacheValid = false;
    materialMonitorLastPercent = 0xFFFFFFFFUL;
}

/* The progress bar represents the actual numbered G-code stream. The total
 * number of generated N-lines is known after preflight; compare FluidNC's Ln
 * directly against that total. Phase ranges are used only for the phase label. */
static bool materialMonitorGetLineProgress(uint32_t lineNumber, u32 *percent)
{
    uint32_t totalLines = MaterialTestJob_TotalGcodeLines();

    if(percent == NULL || lineNumber == 0U || totalLines == 0U)
        return false;

    if(lineNumber >= totalLines)
        *percent = 100U;
    else
        *percent = (u32)(((uint64_t)lineNumber * 100ULL) / totalLines);

    return true;
}

static void materialDrawJobMonitor(u32 startedAt, bool drawBackground, const char *eventText)
{
    char line[32];
    char xText[20], yText[20];
    char areaW[12], areaH[12], matrixX[8], matrixY[8];
    float x, y, z;
    u32 elapsed = (u32)(OS_GetTime() - startedAt) / 100U;
    u32 estimate = MaterialTestJob_EstimatedSeconds();
    u32 remaining = (estimate > elapsed) ? estimate - elapsed : 0U;
    u32 percent = 0U;
    uint16_t feed = 0U, spindle = 0U;
    float laserScale = 1000.0f;
    bool liveFs = parseAckGetFeedSpindle(100U, &feed, &spindle);
    (void)parseAckGetLaserMaxPower(&laserScale);

    if(drawBackground)
    {
        materialMonitorResetCache();
        CUSTOM_DrawBitmap(0U, MT_PANEL_Y, MT_PANEL_WIDTH, MT_PANEL_HEIGHT,
                          MT_MONITOR_PANEL_ADDR);
    }

    /* Compare the controller's current N-line with the exact total number
     * of numbered G-code lines produced by preflight. Use the time estimate
     * only before the first valid Ln report arrives. */
    if(materialMonitorCurrentLine > 0U)
    {
        if(!materialMonitorGetLineProgress(materialMonitorCurrentLine, &percent))
        {
            if(estimate > 0U)
                percent = (u32)(((uint64_t)elapsed * 100U) / estimate);
        }
    }
    else if(estimate > 0U)
        percent = (u32)(((uint64_t)elapsed * 100U) / estimate);
    if(MaterialTestJob_IsComplete())
        percent = 100U;
    else if(percent >= 100U)
        percent = 99U; /* Keep completion for the actual terminal state. */
    if(percent > 100U) percent = 100U;

    if(parseAckGetFreshMPos(100U, &x, &y, &z))
    {
        materialFormatCoordinate(xText, sizeof(xText), x);
        materialFormatCoordinate(yText, sizeof(yText), y);
    }
    else { strcpy(xText, "--.--"); strcpy(yText, "--.--"); }
    /* All coordinates below are local to the user's 480x240 monitor BMP.
     * The renderer adds MT_PANEL_Y exactly once for LCD coordinates. */
    materialMonitorDrawCached(0U,29U,39U,65U,19U,xText,MT_COLOR_WHITE);       /* X */
    materialMonitorDrawCached(1U,165U,39U,65U,19U,yText,MT_COLOR_WHITE);      /* Y */

    (void)snprintf(line,sizeof(line),"%u",liveFs ? (unsigned)feed : 0U);
    materialMonitorDrawCached(2U,53U,89U,52U,19U,line,MT_COLOR_WHITE);        /* Feed */
    (void)snprintf(line,sizeof(line),"%u",liveFs ? (unsigned)spindle : 0U);
    materialMonitorDrawCached(3U,203U,89U,40U,19U,line,MT_COLOR_WHITE);       /* Power */
    (void)snprintf(line,sizeof(line),"%u",(unsigned)((laserScale > 0.0f) ? ((float)spindle * 100.0f / laserScale) : 0.0f));
    materialMonitorDrawCached(4U,248U,89U,28U,19U,line,MT_COLOR_WHITE);        /* Laser %: right edge fixed, widened left */

    (void)snprintf(line,sizeof(line),"%02lu:%02lu",(unsigned long)(elapsed/60U),(unsigned long)(elapsed%60U));
    materialMonitorDrawCached(5U,95U,133U,61U,19U,line,MT_COLOR_WHITE);       /* Elapsed */
    (void)snprintf(line,sizeof(line),"%02lu:%02lu",
                   (unsigned long)(remaining/60U),
                   (unsigned long)(remaining%60U));
    materialMonitorDrawCached(6U,219U,133U,61U,19U,line,MT_COLOR_WHITE);      /* Estimate */
    (void)snprintf(line,sizeof(line),"%lu",(unsigned long)percent);
    materialMonitorDrawCached(7U,252U,161U,28U,19U,line,MT_COLOR_WHITE);      /* Progress %: right edge fixed, widened left */

    /* Dedicated pixel alphabet, centered in the 147x26 Job Type cell. */
    materialMonitorDrawAlphaCached(8U,317U,24U,147U,26U,
        (materialTestSettings.engraveMode ? "ENGRAVE" : "CUT"),MT_COLOR_CYAN);

    (void)snprintf(areaW,sizeof(areaW),"%u",(unsigned)(materialTestSettings.widthMm+0.5f));
    (void)snprintf(areaH,sizeof(areaH),"%u",(unsigned)(materialTestSettings.heightMm+0.5f));
    materialMonitorDrawCached(9U,317U,87U,47U,19U,areaW,MT_COLOR_WHITE);     /* Area W */
    materialMonitorDrawCached(10U,384U,87U,47U,19U,areaH,MT_COLOR_WHITE);    /* Area H */
    (void)snprintf(matrixX,sizeof(matrixX),"%u",(unsigned)materialGridSize);
    (void)snprintf(matrixY,sizeof(matrixY),"%u",(unsigned)materialGridSize);
    materialMonitorDrawCached(11U,317U,133U,29U,19U,matrixX,MT_COLOR_WHITE); /* Matrix W */
    materialMonitorDrawCached(12U,366U,133U,29U,19U,matrixY,MT_COLOR_WHITE); /* Matrix H */

    /* Progress track: start at bitmap X=20 and stop 20px before the
     * percentage box (X=256). Restore only the inner track pixels from the
     * supplied artwork, then repaint the proportional cyan fill. */
    if(materialMonitorLastPercent != percent || drawBackground)
    {
        const u16 trackX = 20U;
        const u16 trackY = 167U;
        const u16 trackWidth = 216U;
        const u16 trackHeight = 9U;
        u16 fillWidth = (u16)(((u32)trackWidth * percent) / 100U);
        CUSTOM_RestoreBitmapRect(trackX, (u16)(trackY + MT_PANEL_Y),
                                 trackWidth, trackHeight,
                                 MT_MONITOR_PANEL_ADDR,
                                 MT_MONITOR_BITMAP_WIDTH, trackX, trackY);
        if(fillWidth > 0U)
            K40_GUI_FillRectColor(trackX, (u16)(trackY + MT_PANEL_Y),
                              (u16)(trackX + fillWidth - 1U),
                              (u16)(trackY + MT_PANEL_Y + trackHeight - 1U),
                              MT_COLOR_CYAN);
        materialMonitorLastPercent = percent;
    }

    /* Exactly one state-dependent action is shown while a streamed JOB is
     * running: HOLD sends realtime '!', CYCLE START sends realtime '~'.
     * FRAME operations deliberately have neither control. */
    if(MaterialTestJob_IsRunning() && !MaterialTestJob_IsFrame())
    {
        CUSTOM_DrawBitmap(MT_MONITOR_ACTION_X0, MT_MONITOR_ACTION_Y0,
                          MT_MONITOR_HOLD_WIDTH, MT_MONITOR_HOLD_HEIGHT,
                          MaterialTestJob_IsPaused() ? MT_MONITOR_CYCLE_START_ADDR
                                                     : MT_MONITOR_HOLD_ADDR);
    }

    /* Event label occupies the empty lower-left frame, centered in the
     * same seven-segment alphabet; repaint only when the event changes. */
    if(eventText != NULL &&
       (!materialMonitorEventCacheValid ||
        strcmp(materialMonitorEventCache, eventText) != 0))
    {
        materialRestoreMonitorCell(15U, 193U, 272U, 36U);
        materialDrawAlphaCentered(15U, (u16)(193U + MT_PANEL_Y),
                                  271U, 36U, eventText, MT_COLOR_CYAN);
        (void)snprintf(materialMonitorEventCache,
                       sizeof(materialMonitorEventCache), "%s", eventText);
        materialMonitorEventCacheValid = true;
    }
    (void)z;
}

/* Restore the actual underlying view after a modal popup. During an active
 * job the monitor is the underlying scene; redrawing Material Test here
 * would erase JOB PROGRESS and leave the user on the wrong screen. */
static void materialRestoreAfterPopup(u32 monitorStartedAt, bool monitorVisible,
                                      bool monitorWasRunning, const char *monitorEvent)
{
    if(monitorVisible && monitorWasRunning && MaterialTestJob_IsActive())
        materialDrawJobMonitor(monitorStartedAt, true, monitorEvent);
    else
    {
        materialDrawScene();
        materialDrawStatus();
    }
}

static void materialDrawStatus(void)
{
    MAINPAGE_DrawStatus(true, 0U);
}

void menuMaterialTest(void)
{
    u16 key;
    u32 lastStatusRefresh;
    char observedJobStatus[48] = "READY";
    uint16_t observedStatusRevision;
    uint16_t warningPopupRevision = 0U;
    bool estimatePopupVisible = false;
    bool infoPopupVisible = false;
    bool preparationInfoShown = false;
    bool jobStartedInfoShown = false;
    bool jobPreparationCycleActive = false;
    bool jobStartPopupPending = false;
    bool jobStartPopupDismissed = false;
    bool warningPopupVisible = false;
    char warningPopupMessage[48] = "";
    u32 warningPopupOpenedAt = 0U;
    bool errorPopupVisible = false;
    uint16_t errorPopupRevision = 0U;
    u32 infoPopupStartedAt = 0U;
    u32 infoPopupDurationTicks = 150U;
    bool monitorVisible = false;
    u32 monitorStartedAt = 0U;
    u32 monitorEndAt = 0U;
    bool monitorWasRunning = false;
    const char *monitorEvent = "JOB STARTED";
    bool framingRequested = false;

    materialFramingActive = false;
    materialFramingDashPhase = 0U;
    materialTestSettingsInit();
    materialPopupTouchLatched = false;
    materialPopupTouchKey = 0xFFU;
    materialErrorTouchLatched = false;
    materialErrorTouchPressed = false;
    materialMonitorTouchLatched = false;
    materialMonitorTouchKey = 0xFFU;
    materialGridSize = materialTestSettings.gridSize;

    TSC_ReDrawTouchItem = materialTouchCallback;
    CUSTOM_DrawBitmap(3U, 0U, C_TOP_BAR_WIDTH, C_TOP_BAR_HEIGHT, C_TOP_BAR_ADDR);
    CUSTOM_DrawBitmap(3U, 293U, C_BOTTOM_BAR_WIDTH, C_BOTTOM_BAR_HEIGHT, C_BOTTOM_BAR_ADDR);
    materialDrawScene();
    K40_ExitButton_Init(4U, MT_BUTTON_X, MT_BUTTON_EXIT_Y);
    K40_ExitButton_SetDisabled(materialFramingActive);
    materialDrawStatus();
    observedStatusRevision = MaterialTestJob_StatusRevision();
    (void)snprintf(observedJobStatus, sizeof(observedJobStatus), "%s",
                   MaterialTestJob_StatusText());
    lastStatusRefresh = OS_GetTime();

    while(infoMenu.menu[infoMenu.cur] == menuMaterialTest)
    {
        materialPopupTouchMode = MaterialTestJob_IsAwaitingConfirmation();
        if(errorPopupVisible || warningPopupVisible)
        {
            key = materialGetErrorTouchKey();
        }
        else if(materialPopupTouchMode)
        {
            key = materialGetPopupTouchKey();
        }
        else if(monitorVisible)
        {
            /* ABORT JOB wins over the overlapping EXIT hitbox while the
             * monitor is on screen. The dedicated sampler never emits EXIT. */
            key = materialGetMonitorTouchKey();
        }
        else
        {
            key = KEY_GetValue((u8)(sizeof(materialTouchRect) /
                                     sizeof(materialTouchRect[0])),
                               materialTouchRect);
        }

        if(!errorPopupVisible && !warningPopupVisible
           && !MaterialTestJob_IsErrorDismissed()
           && !MaterialTestJob_IsActive()
           && MaterialTestJob_StatusSeverity() == MTJ_STATUS_ERROR)
        {
            errorPopupVisible = true;
            errorPopupRevision = MaterialTestJob_StatusRevision();
            infoPopupVisible = false;
            materialErrorTouchLatched = false;
            materialDrawErrorPopup(MaterialTestJob_StatusText());
        }

        /* A warning is shown only if the current status revision has not
         * already been dismissed. MaterialTestJob owns the persistent
         * dismissal so leaving and re-entering this scene does not make the
         * same warning reappear. */
        if(!errorPopupVisible && !warningPopupVisible
           && MaterialTestJob_StatusSeverity() == MTJ_STATUS_WARNING
           && strcmp(MaterialTestJob_StatusText(), "READY") != 0
           && !MaterialTestJob_IsWarningDismissed())
        {
            warningPopupVisible = true;
            warningPopupRevision = MaterialTestJob_StatusRevision();
            infoPopupVisible = false;
            materialErrorTouchLatched = false;
            warningPopupOpenedAt = OS_GetTime();
            (void)snprintf(warningPopupMessage, sizeof(warningPopupMessage), "%s",
                           MaterialTestJob_StatusText());
            materialDrawWarningPopup(warningPopupMessage);
        }

        /* A completed FRAME is a preview operation, not a JOB monitor session.
         * Show the standard auto-closing blue INFO popup once, then return to
         * the unchanged Material Test scene. */
        if(!infoPopupVisible && !warningPopupVisible && !errorPopupVisible
           && MaterialTestJob_IsFrame()
           && MaterialTestJob_StatusSeverity() == MTJ_STATUS_SUCCESS
           && strncmp(MaterialTestJob_StatusText(), "FRAME COMPLETE", 14U) == 0
           && observedStatusRevision != MaterialTestJob_StatusRevision())
        {
            observedStatusRevision = MaterialTestJob_StatusRevision();
            (void)snprintf(observedJobStatus, sizeof(observedJobStatus),
                           "FRAME COMPLETED");
            infoPopupVisible = true;
            infoPopupStartedAt = OS_GetTime();
            infoPopupDurationTicks = 250U;
            materialDrawInfoPopup(observedJobStatus);
        }

        /* JOB COMPLETE needs a longer reading time than the other INFO popups.
         * OS_GetTime uses 10 ms ticks: 500 ticks = 5 seconds. */
        if(infoPopupVisible
           && (u32)(OS_GetTime() - infoPopupStartedAt)
              >= infoPopupDurationTicks)
        {
            infoPopupVisible = false;
            if(strncmp(observedJobStatus, "JOB CANCELLED", 13U) == 0)
            {
                /* The job monitor is no longer the active scene after an
                 * abort. Do not briefly restore its numeric fields behind
                 * the cancellation popup: return directly to Material Test. */
                materialDrawScene();
                materialDrawStatus();
                monitorVisible = false;
                monitorWasRunning = false;
                monitorEndAt = 0U;
                materialMonitorTouchLatched = false;
                materialMonitorTouchKey = 0xFFU;
            }
            else
            {
                materialRestoreAfterPopup(monitorStartedAt, monitorVisible,
                                          monitorWasRunning, monitorEvent);
            }
            lastStatusRefresh = OS_GetTime();
            if(jobStartPopupPending)
            {
                /* Defer release until the next loop pass. The overlay has
                 * disappeared and the monitor redraw has completed; this
                 * extra pass ensures the UI has left the modal state before
                 * the first G-code command can be submitted. */
                jobStartPopupDismissed = true;
            }
        }

        if(errorPopupVisible || warningPopupVisible)
        {
            loopProcess();
            MaterialTestJob_Task();
            if(key == 0U) /* OK dismisses the notice; it never restarts a failed job. */
            {
                if(errorPopupVisible)
                {
                    MaterialTestJob_DismissErrorRevision(errorPopupRevision);
                    /* A failed job has left the monitor permanently. Retire
                     * its scene state before redrawing Material Test, or the
                     * monitor teardown branch below can repaint cached JOB
                     * fields (including JOB STARTED) over the settings scene. */
                    monitorVisible = false;
                    monitorWasRunning = false;
                    monitorEndAt = 0U;
                    materialMonitorTouchLatched = false;
                    materialMonitorTouchKey = 0xFFU;
                }
                if(warningPopupVisible)
                    MaterialTestJob_DismissWarningRevision(warningPopupRevision);
                errorPopupVisible = false;
                warningPopupVisible = false;
                materialErrorTouchLatched = false;
                /* JOB CANCELLED is a terminal transition back to the
                 * Material Test scene. Retire the old monitor state BEFORE
                 * restoring the view, otherwise the non-active-monitor
                 * branch below can redraw its cached numeric fields over
                 * the scene for one refresh interval. */
                if(strncmp(MaterialTestJob_StatusText(), "JOB CANCELLED", 13U) == 0)
                {
                    monitorVisible = false;
                    monitorWasRunning = false;
                    monitorEndAt = 0U;
                    materialMonitorTouchLatched = false;
                    materialMonitorTouchKey = 0xFFU;
                }
                materialRestoreAfterPopup(monitorStartedAt, monitorVisible,
                                          monitorWasRunning, monitorEvent);
                lastStatusRefresh = OS_GetTime();
            }
            continue;
        }

        if(MaterialTestJob_IsAwaitingConfirmation() && !estimatePopupVisible && !infoPopupVisible)
        {
            if(!preparationInfoShown
               && strcmp(MaterialTestJob_StatusText(), "GCODE READY") == 0)
            {
                preparationInfoShown = true;
                observedStatusRevision = MaterialTestJob_StatusRevision();
                (void)snprintf(observedJobStatus, sizeof(observedJobStatus), "%s",
                               MaterialTestJob_StatusText());
                infoPopupVisible = true;
                infoPopupStartedAt = OS_GetTime();
                infoPopupDurationTicks = 150U;
                materialDrawInfoPopup(observedJobStatus);
            }
            else
            {
                materialDrawEstimatePopup();
                estimatePopupVisible = true;
            }
        }
        else if(!MaterialTestJob_IsAwaitingConfirmation() && estimatePopupVisible)
        {
            /* Modal dismissed (ABORT): reconstruct the same underlying scene.
             * No job/settings state is changed by this redraw. */
            materialDrawScene();
            materialDrawStatus();
            estimatePopupVisible = false;
        }

        /* READY_CONFIRM is a hard modal state. Do not fall through to the
         * ordinary scene renderer: only service controller tasks and the two
         * modal actions until the user decides. */
        if(MaterialTestJob_IsAwaitingConfirmation())
        {
            loopProcess();
            MaterialTestJob_Task(); /* no-op in READY_CONFIRM */

            if(key == 0U) /* ABORT: close overlay, preserve scene/settings */
            {
                MaterialTestJob_Cancel();
                materialPopupTouchLatched = false;
                materialPopupTouchKey = 0xFFU;
                estimatePopupVisible = false;
                materialDrawScene();
                materialDrawStatus();
                monitorVisible = false;
                lastStatusRefresh = OS_GetTime();
            }
            else if(key == 1U) /* EXECUTE: only this action starts motion */
            {
                if(MaterialTestJob_ConfirmStart())
                {
                    materialPopupTouchLatched = false;
                    materialPopupTouchKey = 0xFFU;
                    estimatePopupVisible = false;
                    monitorVisible = false;
                    lastStatusRefresh = 0U;
                }
            }
            continue;
        }

        /* Popup hit targets are meaningful only while the modal is open. */
        if(key == 6U || key == 7U)
            key = 255U;

        /* A modal popup owns the display surface. Do not redraw the live
         * monitor fields (especially the elapsed/remaining time boxes) over it.
         * materialRestoreAfterPopup() performs a complete monitor refresh when
         * the modal is dismissed. */
        if(MaterialTestJob_IsRunning()
           && !MaterialTestJob_IsFrame()
           && !infoPopupVisible && !estimatePopupVisible
           && !errorPopupVisible && !warningPopupVisible)
        {
            if(!monitorVisible)
            {
                monitorStartedAt = OS_GetTime();
                monitorEndAt = 0U;
                monitorWasRunning = true;
                materialMonitorCurrentPhase = MTJ_EXEC_PHASE_NONE;
                materialMonitorCurrentLine = 0U;
                monitorEvent = "JOB STARTED";
                monitorVisible = true;
            }
            if((u32)(OS_GetTime() - lastStatusRefresh) >= MT_DISPLAY_REFRESH)
            {
                monitorEvent = materialMonitorGetPhaseLabel();
                materialDrawJobMonitor(monitorStartedAt, !monitorVisible || lastStatusRefresh == 0U,
                                       monitorEvent);
                lastStatusRefresh = OS_GetTime();
            }
        }
        else if(monitorVisible && !MaterialTestJob_IsActive()
                && !infoPopupVisible && !estimatePopupVisible
                && !errorPopupVisible && !warningPopupVisible)
        {
            if(monitorWasRunning && monitorEndAt == 0U)
            {
                monitorEndAt = OS_GetTime();
                monitorEvent = MaterialTestJob_IsComplete() ? "JOB ENDED" : "JOB STOPPED";
                materialDrawJobMonitor(monitorStartedAt, false, monitorEvent);
            }
            else if(monitorEndAt != 0U && (u32)(OS_GetTime() - monitorEndAt) >= 200U)
            {
                materialDrawScene();
                monitorVisible = false;
                monitorWasRunning = false;
                materialMonitorTouchLatched = false;
                materialMonitorTouchKey = 0xFFU;
                lastStatusRefresh = OS_GetTime();
            }
        }

        switch(key)
        {
            case 0U:
                /* Do not leave the scene while a streamed operation is active. */
                if(!MaterialTestJob_IsActive())
                    infoMenu.menu[++infoMenu.cur] = menuMaterialParameters;
                break;

            case 1U:
                if(!MaterialTestJob_IsActive())
                {
                    materialTestSettings.engraveMode =
                        (u8)!materialTestSettings.engraveMode;
                    materialTestApplyModeDefaults();
                    materialDrawScene();
                }
                break;

            case 2U:
                /* FRAME doubles as a safe cancel control while a job is active. */
                if(MaterialTestJob_IsActive())
                {
                    MaterialTestJob_Cancel();
                    framingRequested = false;
                    materialFramingActive = false;
                    materialDrawScene();
                    K40_ExitButton_SetDisabled(false);
                    materialDrawTestPerimeter(false, 0);
                }
                else
                {
                    /* A new job attempt starts a new status revision; the
                     * previous warning dismissal must not suppress its own
                     * warnings. MaterialTestJob_DismissWarning() tracks the
                     * revision, so no scene-local reset is needed here. */
                    jobPreparationCycleActive = false;
                    (void)MaterialTestJob_StartFrame(&materialTestSettings);
                    framingRequested = true;
                    
                    /* Forza l'aggiornamento visivo IMMEDIATO */
                    materialFramingActive = true;
                    materialFramingDashPhase = 0;
                    materialDrawScene();
                    K40_ExitButton_SetDisabled(true);
                    materialDrawTestPerimeter(true, 0);
                }
                break;

            case 3U:
                /* START JOB is disabled during framing; FRAME remains the
                 * dedicated cancel control for that operation. */
                if(materialFramingActive)
                    break;
                if(MaterialTestJob_IsActive())
                    MaterialTestJob_Cancel();
                else
                {
                    jobPreparationCycleActive = false;
                    (void)MaterialTestJob_StartSelected(&materialTestSettings);
                }
                break;

            case 4U:
                /* EXIT touch is resolved by K40_ExitButton.c below. */
                break;

            case 5U:
                if(!MaterialTestJob_IsActive())
                    infoMenu.menu[++infoMenu.cur] = menuSettings;
                break;

            case 6U:
                if(MaterialTestJob_IsAwaitingConfirmation())
                    MaterialTestJob_Cancel();
                break;

            case 7U:
                if(MaterialTestJob_IsAwaitingConfirmation())
                    (void)MaterialTestJob_ConfirmStart();
                break;

            case 8U:
                if(MaterialTestJob_IsActive())
                    MaterialTestJob_Cancel();
                break;

            case 9U: /* HOLD: pause the active JOB stream. */
                if(MaterialTestJob_IsRunning() && !MaterialTestJob_IsFrame())
                {
                    if(MaterialTestJob_Pause())
                        materialDrawJobMonitor(monitorStartedAt, false,
                                               materialMonitorGetPhaseLabel());
                }
                break;

            case 10U: /* CYCLE START: resume a paused JOB stream. */
                if(MaterialTestJob_IsRunning() && !MaterialTestJob_IsFrame())
                {
                    if(MaterialTestJob_Resume())
                        materialDrawJobMonitor(monitorStartedAt, false,
                                               materialMonitorGetPhaseLabel());
                }
                break;

            default:
                break;
        }

        if((u32)(OS_GetTime() - lastStatusRefresh) >= MT_DISPLAY_REFRESH)
        {
            /* Keep only the graphical connection/controller fascia; no text is
             * written to the footer by the Material Test screen. */
            MAINPAGE_DrawStatus(false, 0U);
            if(materialFramingActive && !monitorVisible
               && !infoPopupVisible && !estimatePopupVisible
               && !errorPopupVisible && !warningPopupVisible)
            {
                materialFramingDashPhase = (u8)((materialFramingDashPhase + 3U) %
                                                (MT_PERIM_DASH_LEN + MT_PERIM_DASH_GAP));
                materialDrawTestPerimeter(true, materialFramingDashPhase);
            }
            lastStatusRefresh = OS_GetTime();
        }

        {
            uint16_t revision = MaterialTestJob_StatusRevision();
            const char *jobStatus = MaterialTestJob_StatusText();
            if(revision != observedStatusRevision)
            {
                observedStatusRevision = revision;
                (void)snprintf(observedJobStatus, sizeof(observedJobStatus), "%s",
                               (jobStatus != NULL) ? jobStatus : "");

                /* After a cancellation, retire the UI-local start/monitor state.
                 * Otherwise jobStartedInfoShown stays true, the next job attempt
                 * never shows JOB STARTED again, MaterialTestJob_ReleaseStartGate()
                 * is never called, and the execution gate stays closed. */
                if(strncmp(observedJobStatus, "JOB CANCELLED", 13U) == 0)
                {
                    jobPreparationCycleActive = false;
                    preparationInfoShown = false;
                    jobStartedInfoShown = false;
                    jobStartPopupPending = false;
                    jobStartPopupDismissed = false;
                    monitorVisible = false;
                    monitorWasRunning = false;
                    monitorEndAt = 0U;
                    materialMonitorTouchLatched = false;
                    materialMonitorTouchKey = 0xFFU;
                }

                /* If the underlying status returns to READY while a warning
                 * popup is still visible, hide the popup only after it had a
                 * reasonable on-screen time. The persistent dismissal is
                 * owned by MaterialTestJob and is set on OK press. */
                if(warningPopupVisible && strcmp(observedJobStatus, "READY") == 0
                   && (u32)(OS_GetTime() - warningPopupOpenedAt) >= MT_WARNING_MIN_VISIBLE_TICKS)
                {
                    warningPopupVisible = false;
                    materialDrawScene();
                    materialDrawStatus();
                    lastStatusRefresh = OS_GetTime();
                }
                if(strcmp(observedJobStatus, "READING LASER SETTINGS") == 0
                   || strcmp(observedJobStatus, "PREPARING GCODE ON SD") == 0)
                {
                    /* Arm exactly once for each preparation cycle. The two
                     * preparation statuses belong to the same job and must
                     * not repeatedly reset the JOB STARTED latch. */
                    if(!jobPreparationCycleActive)
                    {
                        jobPreparationCycleActive = true;
                        preparationInfoShown = false;
                        jobStartedInfoShown = false;
                        jobStartPopupPending = false;
                        jobStartPopupDismissed = false;
                    }
                }
                else if(strcmp(observedJobStatus, "GCODE READY") == 0
                        || MaterialTestJob_HasError()
                        || strncmp(observedJobStatus, "JOB CANCELLED", 13U) == 0)
                {
                    /* Preparation is complete, cancelled or failed. A later
                     * preparation status therefore identifies a new attempt. */
                    jobPreparationCycleActive = false;
                }
                if(!MaterialTestJob_HasError())
                {
                    bool isJobStarted =
                        (strcmp(observedJobStatus, "ENGRAVE JOB RUNNING") == 0
                         || strcmp(observedJobStatus, "CUT JOB RUNNING") == 0);
                    if(isJobStarted && !jobStartedInfoShown)
                    {
                        jobStartedInfoShown = true;
                        jobStartPopupPending = true;
                        infoPopupVisible = true;
                        infoPopupStartedAt = OS_GetTime();
                        infoPopupDurationTicks = 150U;
                        materialDrawInfoPopup("JOB STARTED");
                    }
                    else if(materialIsInfoStatus(observedJobStatus)
                            && !infoPopupVisible)
                    {
                        /* Never replace an active INFO overlay or restart
                         * its timer because another status revision arrived. */
                        infoPopupVisible = true;
                        infoPopupStartedAt = OS_GetTime();
                        infoPopupDurationTicks =
                            ((strcmp(observedJobStatus, "JOB COMPLETE") == 0
                              || strcmp(observedJobStatus, "JOB COMPLETE / GCODE SAVED") == 0)
                             ? 500U : 150U);
                        materialDrawInfoPopup(observedJobStatus);
                    }
                }
            }
        }

        if(K40_ExitButton_ShouldExit())
        {
            if(MaterialTestJob_IsActive())
                MaterialTestJob_Cancel();
            framingRequested = false;
            materialFramingActive = false;
            infoMenu.cur--;
        }

        loopProcess();
        /* Release the start gate only on a later loop pass than the one that
         * removed the popup and redrew JOB IN PROGRESS. This avoids starting
         * motion during the popup-dismissal/render transition. */
        if(jobStartPopupPending && jobStartPopupDismissed && !infoPopupVisible)
        {
            jobStartPopupPending = false;
            jobStartPopupDismissed = false;
            MaterialTestJob_ReleaseStartGate();
        }
        /* JOB STARTED is an execution gate: while its INFO popup is visible,
         * service RX/status processing but do not submit the first G-code line.
         * Motion streaming begins only after the popup has closed and the
         * restored monitor has survived a complete UI loop pass. */
        if(!infoPopupVisible)
            MaterialTestJob_Task();

        /* Update framing state only after the job task has processed
         * any state transitions (e.g. frame completed or cancelled). */
        {
            bool nextFramingActive;
            if(!MaterialTestJob_IsActive())
                framingRequested = false;
            /* Rimuoviamo !IsRunning() perché durante il frame gli assi si muovono */
            nextFramingActive = framingRequested && MaterialTestJob_IsActive()
                                && !MaterialTestJob_IsAwaitingConfirmation();
            
            if(nextFramingActive != materialFramingActive)
            {
                materialFramingActive = nextFramingActive;
                if(!materialFramingActive)
                    materialFramingDashPhase = 0U;
                K40_ExitButton_SetDisabled(materialFramingActive);
                
                /* Update every control whose availability changes with framing. */
                if(!monitorVisible && !infoPopupVisible && !estimatePopupVisible
                   && !errorPopupVisible && !warningPopupVisible)
                {
                    materialDrawScene();
                    materialDrawTestPerimeter(materialFramingActive, materialFramingDashPhase);
                }
            }
        }

        /* MaterialTestJob_Task may complete the G-code pre-save and enter
         * READY_CONFIRM in this same iteration. Draw the modal immediately,
         * rather than waiting for the next input/render pass. */
        if(MaterialTestJob_IsAwaitingConfirmation() && !estimatePopupVisible && !infoPopupVisible)
        {
            if(!preparationInfoShown
               && strcmp(MaterialTestJob_StatusText(), "GCODE READY") == 0)
            {
                preparationInfoShown = true;
                observedStatusRevision = MaterialTestJob_StatusRevision();
                (void)snprintf(observedJobStatus, sizeof(observedJobStatus), "%s",
                               MaterialTestJob_StatusText());
                infoPopupVisible = true;
                infoPopupStartedAt = OS_GetTime();
                infoPopupDurationTicks = 150U;
                materialDrawInfoPopup(observedJobStatus);
            }
            else
            {
                materialDrawEstimatePopup();
                estimatePopupVisible = true;
            }
        }
    }
}