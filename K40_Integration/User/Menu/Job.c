#include "Job.h"
#include "includes.h"
#include "MaterialTestJob.h"
#include "touch_process.h"
#include "parseACK.h"
#include "GrblComm.h"
#include "Focus.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#define JOB_COLOR_CYAN       0x07FFU
#define JOB_COLOR_BLUE       0x04FFU
#define JOB_COLOR_GREEN      0x07E0U
#define JOB_COLOR_YELLOW     0xFFE0U
#define JOB_COLOR_ORANGE     0xFD20U
#define JOB_COLOR_RED        0xF800U
#define JOB_COLOR_LIGHT_RED  0xFB2CU
#define JOB_COLOR_WHITE      0xFFFFU
#define JOB_COLOR_DARK       0x0210U
#define JOB_COLOR_PANEL      0x10A3U
#define JOB_COLOR_MUTED      0x8410U
#define JOB_COLOR_RAPID      0x528AU /* dark grey for G0 rapid moves */
#define JOB_COLOR_PCT_SYM    0x7E1EU
#define JOB_COLOR_SUB_BLUE   0x7E1EU

#define JOB_REFRESH_TICKS    20U
#define JOB_VISIBLE_ITEMS    6U
#define JOB_NAME_MAX         256U
#define JOB_PATH_MAX         320U
#define JOB_LINE_MAX         256U
#define JOB_PREVIEW_SEGMENTS 140U
#define JOB_PREVIEW_X0       18U
#define JOB_PREVIEW_Y0       86U
#define JOB_PREVIEW_X1       301U
#define JOB_PREVIEW_Y1       277U
#define JOB_PERIM_PAD        3U
#define JOB_PERIM_THICK      2U
#define JOB_PERIM_CORNER_ARM 12U
#define JOB_PERIM_DASH_LEN   8U
#define JOB_PERIM_DASH_GAP   6U
#define JOB_PREVIEW_FRAME_X  321U
#define JOB_PREVIEW_FRAME_Y  221U
#define JOB_PREVIEW_BACK_X   321U
#define JOB_PREVIEW_BACK_Y   256U
#define JOB_PREVIEW_START_X  397U
#define JOB_PREVIEW_START_Y  256U
/* Abort sequence timing (OS_GetTime ticks: 10 ms each). */
#define JOB_ABORT_RESET_TIMEOUT_TICKS     500U
#define JOB_ABORT_UNLOCK_TIMEOUT_TICKS    200U
#define JOB_ABORT_FINAL_M5_TIMEOUT_TICKS  100U
#define JOB_ABORT_UNLOCK_RETRIES            3U

#define JOB_STATUS_MAX_AGE   100U
#define JOB_PANEL_Y          46U
#define JOB_FRAME_POPUP_X     90U
#define JOB_FRAME_POPUP_Y     70U
#define JOB_FRAME_POPUP_W    MT_POPUP_PANEL_WIDTH
#define JOB_FRAME_POPUP_H    MT_POPUP_PANEL_HEIGHT
#define JOB_FRAME_POPUP_TICKS 250U /* 2.5 s, same duration as Material Test */

#define JOB_SCENE_BROWSER    0U
#define JOB_SCENE_PREVIEW    1U
#define JOB_SCENE_CONFIRM    2U
#define JOB_SCENE_RUNNING    3U
#define JOB_SCENE_ABORT      4U
#define JOB_SCENE_RESULT     5U

typedef struct
{
    char name[JOB_NAME_MAX];
    uint32_t size;
    uint8_t isDirectory;
} JOB_ENTRY;

typedef struct
{
    FIL file;
    uint8_t buffer[128];
    UINT pos;
    UINT length;
    bool eof;
    bool firstLine;
    bool fromFlash;
    uint32_t flashAddress;
    uint32_t flashSize;
    uint32_t flashPosition;
} JOB_READER;

typedef struct
{
    float x0;
    float y0;
    float x1;
    float y1;
    uint8_t isCut;
} JOB_SEGMENT;

typedef enum
{
    JOB_RUN_IDLE = 0,
    JOB_RUN_STREAM,
    JOB_RUN_CLEAN_M5,
    JOB_RUN_CLEAN_G90,
    JOB_RUN_ABORT,          /* abort sequence in progress */
    JOB_RUN_COMPLETE,
    JOB_RUN_FAILED,
    JOB_RUN_ABORTED
} JOB_RUN_STATE;

static uint8_t jobScene = JOB_SCENE_BROWSER;
static char jobDirectory[JOB_PATH_MAX] = "ROOT:/";
static char jobSelectedPath[JOB_PATH_MAX];
static char jobSelectedName[JOB_NAME_MAX];
static JOB_ENTRY jobEntries[JOB_VISIBLE_ITEMS];
static uint8_t jobEntryCount;
static uint32_t jobPageOffset;
static bool jobHasNextPage;
static bool jobHasPreviousPage;
static bool jobSdReady;
static char jobUiMessage[64] = "SELECT A G-CODE FILE";
static bool jobUiError;

static float jobMinX;
static float jobMaxX;
static float jobMinY;
static float jobMaxY;
static float jobCutMinX;
static float jobCutMaxX;
static float jobCutMinY;
static float jobCutMaxY;
static uint32_t jobTotalLines;
static uint32_t jobMotionCount;
static JOB_SEGMENT jobPreviewSegments[JOB_PREVIEW_SEGMENTS];
static uint16_t jobPreviewSegmentCount;
static bool jobPreviewValid;
static bool jobHasLaserCommands;

static JOB_RUN_STATE jobRunState = JOB_RUN_IDLE;
static JOB_READER jobRunReader;
static bool jobRunFileOpen;
static bool jobRunRequestPending;
static GCM_REQUEST_ID jobRunRequestId;
static uint32_t jobRunLine;              /* controller-reported FluidNC Ln */
static uint32_t jobRunGcodeLine;         /* numbered command sequence sent by TFT */
static uint32_t jobRunStartedAt;
static uint32_t jobRunElapsedSeconds;
static bool jobRunPaused;
static bool jobRunCommandReady;
static bool jobInitialized;
static bool jobSceneDirty = true;
static uint8_t jobDrawnScene = 0xFFU;
static bool jobDrawnPaused;
static uint32_t jobLastDynamicDraw;
static bool jobFramingActive = false;
static bool jobFramingRequestPending = false;
static GCM_REQUEST_ID jobFramingRequestId = 0U;
static uint8_t jobFramingStep = 0U;
static uint8_t jobFramingDashPhase = 0U;
static uint32_t jobFramingLastAnimTick = 0U;
static bool jobFramePopupVisible = false;
static uint32_t jobFramePopupStartedAt = 0U;
static char jobRunStatus[64] = "READY";
static char jobRunCurrentCommand[GRBL_COMM_COMMAND_MAX];
static uint8_t jobCleanupStep;

/* Abort sequence state. */
static uint8_t jobAbortStep;
static uint32_t jobAbortStamp;
static uint8_t jobAbortUnlockRetries;
static GCM_REQUEST_ID jobAbortRequestId;
static bool jobAbortRequestPending;
static char jobAbortFinalStatus[64];

/* Dynamic field caches for flicker-free JOB MONITOR updates. */
static char jobCacheStatus[20];
static char jobCacheLineCounter[24];
static uint32_t jobCachePercent = 0xFFFFFFFFUL;
static char jobCacheX[16];
static char jobCacheY[16];
static char jobCacheFeed[16];
static char jobCachePwr[16];
static uint16_t jobCachePwrColor;
static char jobCacheElapsed[16];

static const K40_GUI_RECT jobBrowserTouch[] = {
    {  8,  76, 471, 104},
    {  8, 107, 471, 135},
    {  8, 138, 471, 166},
    {  8, 169, 471, 197},
    {  8, 200, 471, 228},
    {  8, 231, 471, 259},
    {  8, 263, 118, 289}, /* UP */
    {126, 263, 236, 289}, /* PREV */
    {244, 263, 354, 289}, /* NEXT */
    {362, 263, 472, 289}, /* BACK (rightmost) */
    {390,   0, 478,  44}  /* SETUP */
};

static const K40_GUI_RECT jobPreviewTouch[] = {
    {321, 221, 474, 250}, /* FRAME / FRAMING... */
    {321, 256, 390, 286}, /* BACK */
    {397, 256, 474, 286}, /* START */
    {390,   0, 478,  44}  /* SETUP */
};

static const K40_GUI_RECT jobConfirmTouch[] = {
    {110, 190, 235, 244}, /* CANCEL */
    {245, 190, 370, 244}, /* EXECUTE */
    {390,   0, 478,  44}  /* SETUP */
};

static const K40_GUI_RECT jobRunningTouch[] = {
    {168, 224, 312, 282}, /* PAUSE / RESUME */
    {324, 224, 468, 282}  /* ABORT */
};

static const K40_GUI_RECT jobAbortTouch[] = {
    {110, 190, 235, 244}, /* NO */
    {245, 190, 370, 244}  /* ABORT */
};

static const K40_GUI_RECT jobResultTouch[] = {
    { 20, 230, 220, 284}, /* FILE LIST */
    {260, 230, 460, 284}, /* MAIN */
    {390,   0, 478,  44}  /* SETUP */
};

static void jobTouchRedraw(uint8_t position, uint8_t pressed)
{
    const K40_GUI_RECT *rect = NULL;
    uint16_t edge = pressed ? JOB_COLOR_GREEN : JOB_COLOR_BLUE;

    if(jobScene == JOB_SCENE_BROWSER
       && position < (uint8_t)(sizeof(jobBrowserTouch) / sizeof(jobBrowserTouch[0])))
        rect = &jobBrowserTouch[position];
    else if(jobScene == JOB_SCENE_PREVIEW
            && position < (uint8_t)(sizeof(jobPreviewTouch) / sizeof(jobPreviewTouch[0])))
        rect = &jobPreviewTouch[position];
    else if(jobScene == JOB_SCENE_CONFIRM
            && position < (uint8_t)(sizeof(jobConfirmTouch) / sizeof(jobConfirmTouch[0])))
        rect = &jobConfirmTouch[position];
    else if(jobScene == JOB_SCENE_RUNNING
            && position < (uint8_t)(sizeof(jobRunningTouch) / sizeof(jobRunningTouch[0])))
        rect = &jobRunningTouch[position];
    else if(jobScene == JOB_SCENE_ABORT
            && position < (uint8_t)(sizeof(jobAbortTouch) / sizeof(jobAbortTouch[0])))
        rect = &jobAbortTouch[position];
    else if(jobScene == JOB_SCENE_RESULT
            && position < (uint8_t)(sizeof(jobResultTouch) / sizeof(jobResultTouch[0])))
        rect = &jobResultTouch[position];

    if(jobScene == JOB_SCENE_PREVIEW && !pressed && position <= 2U)
    {
        if(position == 0U)
        {
            CUSTOM_DrawBitmap(JOB_PREVIEW_FRAME_X, JOB_PREVIEW_FRAME_Y,
                              JOB_B_PREVIEW_FRAME_WIDTH, JOB_B_PREVIEW_FRAME_HEIGHT,
                              jobFramingActive ? JOB_B_PREVIEW_FRAMING_ADDR
                                               : JOB_B_PREVIEW_FRAME_ADDR);
        }
        else if(position == 1U)
        {
            CUSTOM_DrawBitmap(JOB_PREVIEW_BACK_X, JOB_PREVIEW_BACK_Y,
                              JOB_B_PREVIEW_BACK_WIDTH, JOB_B_PREVIEW_BACK_HEIGHT,
                              jobFramingActive ? JOB_B_PREVIEW_BACK_DIS_ADDR
                                               : JOB_B_PREVIEW_BACK_ADDR);
        }
        else
        {
            bool canStart = (jobPreviewValid && !jobFramingActive);
            CUSTOM_DrawBitmap(JOB_PREVIEW_START_X, JOB_PREVIEW_START_Y,
                              JOB_B_PREVIEW_START_WIDTH, JOB_B_PREVIEW_START_HEIGHT,
                              canStart ? JOB_B_PREVIEW_START_ADDR
                                       : JOB_B_PREVIEW_START_DIS_ADDR);
        }
        return;
    }

    if(rect != NULL)
    {
        K40_GUI_SetColor(edge);
        K40_GUI_DrawRect((uint16_t)rect->x0, (uint16_t)rect->y0,
                     (uint16_t)rect->x1, (uint16_t)rect->y1);
        K40_GUI_SetColor(JOB_COLOR_WHITE);
    }
}

/* Transparent 5x7 pixel glyph renderer (same approach as MaterialTest.c)
 * so text renders cleanly over BMP panels/wells without black boxes. */
static bool jobAlphaGlyph(char ch, uint8_t rows[7])
{
#define JG(a,b,c,d,e,f,g) do { rows[0]=(a); rows[1]=(b); rows[2]=(c); \
    rows[3]=(d); rows[4]=(e); rows[5]=(f); rows[6]=(g); return true; } while(0)
    if(ch >= 'a' && ch <= 'z') ch = (char)(ch - 'a' + 'A');
    switch(ch)
    {
    case 'A': JG(14,17,17,31,17,17,17);
    case 'B': JG(30,17,17,30,17,17,30);
    case 'C': JG(14,17,16,16,16,17,14);
    case 'D': JG(30,17,17,17,17,17,30);
    case 'E': JG(31,16,16,30,16,16,31);
    case 'F': JG(31,16,16,30,16,16,16);
    case 'G': JG(14,17,16,23,17,17,15);
    case 'H': JG(17,17,17,31,17,17,17);
    case 'I': JG(14,4,4,4,4,4,14);
    case 'J': JG(7,2,2,2,18,18,12);
    case 'K': JG(17,18,20,24,20,18,17);
    case 'L': JG(16,16,16,16,16,16,31);
    case 'M': JG(17,27,21,21,17,17,17);
    case 'N': JG(17,25,21,19,17,17,17);
    case 'O': JG(14,17,17,17,17,17,14);
    case 'P': JG(30,17,17,30,16,16,16);
    case 'Q': JG(14,17,17,17,21,18,13);
    case 'R': JG(30,17,17,30,20,18,17);
    case 'S': JG(15,16,16,14,1,1,30);
    case 'T': JG(31,4,4,4,4,4,4);
    case 'U': JG(17,17,17,17,17,17,14);
    case 'V': JG(17,17,17,17,17,10,4);
    case 'W': JG(17,17,17,21,21,21,10);
    case 'X': JG(17,17,10,4,10,17,17);
    case 'Y': JG(17,17,10,4,4,4,4);
    case 'Z': JG(31,1,2,4,8,16,31);
    case '0': JG(14,17,19,21,25,17,14);
    case '1': JG(4,12,4,4,4,4,14);
    case '2': JG(14,17,1,2,4,8,31);
    case '3': JG(30,1,1,14,1,1,30);
    case '4': JG(2,6,10,18,31,2,2);
    case '5': JG(31,16,16,30,1,1,30);
    case '6': JG(14,16,16,30,17,17,14);
    case '7': JG(31,1,2,4,8,8,8);
    case '8': JG(14,17,17,14,17,17,14);
    case '9': JG(14,17,17,15,1,1,14);
    case '-': JG(0,0,0,31,0,0,0);
    case '_': JG(0,0,0,0,0,0,31);
    case '.': JG(0,0,0,0,0,12,12);
    case ':': JG(0,12,12,0,12,12,0);
    case '/': JG(1,2,2,4,8,8,16);
    case '!': JG(4,4,4,4,4,0,4);
    case '?': JG(14,17,1,2,4,0,4);
    case '%': JG(25,25,2,4,8,19,19);
    case ',': JG(0,0,0,0,0,4,8);
    case ';': JG(0,4,4,0,4,4,8);
    case '=': JG(0,31,0,31,0,0,0);
    case '+': JG(0,4,4,31,4,4,0);
    case '(': JG(2,4,8,8,8,4,2);
    case ')': JG(8,4,2,2,2,4,8);
    case '\'': JG(4,4,8,0,0,0,0);
    case ' ': JG(0,0,0,0,0,0,0);
    default:  JG(31,17,5,4,4,0,4);
    }
#undef JG
}

static uint16_t jobAlphaTextWidth(const char *text, uint8_t scale)
{
    uint16_t count = 0U;
    uint16_t adv;
    if(text == NULL || scale == 0U) return 0U;
    while(text[count] != '\0') count++;
    if(count == 0U) return 0U;
    adv = (uint16_t)(5U * scale + scale);
    return (uint16_t)(count * adv - scale);
}

static void jobDrawAlphaText(uint16_t x, uint16_t y, const char *text,
                             uint16_t color, uint8_t scale)
{
    uint16_t cursorX = x;
    uint16_t adv = (uint16_t)(5U * scale + scale);
    const char *p;
    if(text == NULL || scale == 0U) return;
    for(p = text; *p != '\0'; ++p)
    {
        uint8_t rows[7];
        uint8_t row, col;
        (void)jobAlphaGlyph(*p, rows);
        for(row = 0U; row < 7U; ++row)
        {
            for(col = 0U; col < 5U; ++col)
            {
                if((rows[row] & (uint8_t)(1U << (4U - col))) != 0U)
                {
                    uint8_t sx, sy;
                    for(sy = 0U; sy < scale; ++sy)
                        for(sx = 0U; sx < scale; ++sx)
                            K40_GUI_DrawPixel((s16)(cursorX + col * scale + sx),
                                          (s16)(y + row * scale + sy), color);
                }
            }
        }
        cursorX = (uint16_t)(cursorX + adv);
    }
}

static void jobDrawAlphaCentered(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                                 const char *text, uint16_t color, uint8_t scale)
{
    uint16_t textWidth = jobAlphaTextWidth(text, scale);
    uint16_t glyphHeight = (uint16_t)(7U * scale);
    uint16_t drawX, drawY;
    if(text == NULL || textWidth == 0U || w == 0U || h < glyphHeight) return;
    drawX = (uint16_t)(x + ((w > textWidth) ? ((w - textWidth) / 2U) : 0U));
    drawY = (uint16_t)(y + ((h > glyphHeight) ? ((h - glyphHeight) / 2U) : 0U));
    jobDrawAlphaText(drawX, drawY, text, color, scale);
}

static void jobDrawAlphaRight(uint16_t xRight, uint16_t y, const char *text,
                              uint16_t color, uint8_t scale)
{
    uint16_t w = jobAlphaTextWidth(text, scale);
    uint16_t x = (xRight > w) ? (uint16_t)(xRight - w) : 0U;
    jobDrawAlphaText(x, y, text, color, scale);
}

static u8 jobSegmentWidth(u8 height, char ch)
{
    if(ch == ' ') return 4U;
    if(ch == '.') return 2U;
    if(ch == '-') return 4U;
    return (u8)(((u16)height * 9U) / 17U);
}

static uint16_t jobSegmentTotalWidth(const char *text, u8 height)
{
    uint16_t total = 0U;
    const char *p;
    if(text == NULL) return 0U;
    for(p = text; *p != '\0'; ++p)
    {
        total = (uint16_t)(total + jobSegmentWidth(height, *p));
        if(p[1] != '\0') total = (uint16_t)(total + 2U);
    }
    return total;
}

static void jobDrawSegmentField(u16 x, u16 y, u16 w, u16 h,
                                const char *text, u8 preferredHeight,
                                u16 color)
{
    u16 total = 0U, drawX, drawY;
    u8 height = preferredHeight;
    const char *p;
    if(text == NULL || text[0] == '\0' || w == 0U || h == 0U) return;
    for(;;)
    {
        total = jobSegmentTotalWidth(text, height);
        if(total <= w || height <= 7U) break;
        height--;
    }
    drawX = (u16)(x + ((w > total) ? ((w - total) / 2U) : 0U));
    drawY = (u16)(y + ((h > height) ? ((h - height + 1U) / 2U) : 0U));
    for(p = text; *p != '\0'; ++p)
    {
        if(*p != ' ')
            FOCUS_DrawSegmentCharColor(drawX, drawY, height, *p, color);
        drawX = (u16)(drawX + jobSegmentWidth(height, *p));
        if(p[1] != '\0') drawX = (u16)(drawX + 2U);
    }
}

static void jobFormatFloat1(char *out, size_t capacity, float value)
{
    int32_t scaled = (int32_t)(value * 10.0f + ((value >= 0.0f) ? 0.5f : -0.5f));
    uint32_t magnitude = (uint32_t)((scaled < 0) ? -scaled : scaled);
    (void)snprintf(out, capacity, "%s%lu.%lu",
                   (scaled < 0) ? "-" : "",
                   (unsigned long)(magnitude / 10U),
                   (unsigned long)(magnitude % 10U));
}

static void jobText(uint16_t x, uint16_t y, const char *text, uint16_t color)
{
    K40_GUI_SetColor(color);
    K40_GUI_DispString((int16_t)x, (int16_t)y, (const uint8_t *)text, 0U);
    K40_GUI_SetColor(JOB_COLOR_WHITE);
}

static void jobDrawFrame(const char *title)
{
    CUSTOM_DrawBitmap(3U, 0U, C_TOP_BAR_WIDTH, C_TOP_BAR_HEIGHT, C_TOP_BAR_ADDR);
    CUSTOM_DrawBitmap(3U, 293U, C_BOTTOM_BAR_WIDTH, C_BOTTOM_BAR_HEIGHT, C_BOTTOM_BAR_ADDR);
    K40_GUI_FillRectColor(0U, 45U, 479U, 45U, BLACK);
    K40_GUI_FillRectColor(0U, 290U, 479U, 292U, BLACK);
    if(title != NULL && title[0] != '\0')
        jobText(12U, 10U, title, JOB_COLOR_WHITE);
    MAINPAGE_DrawStatus(true, 0U);
}

static bool jobHasGcodeExtension(const char *name)
{
    const char *dot;
    char ext[8];
    uint8_t i;
    if(name == NULL) return false;
    dot = strrchr(name, '.');
    if(dot == NULL || dot[1] == '\0') return false;
    dot++;
    for(i = 0U; i < (uint8_t)(sizeof(ext) - 1U) && dot[i] != '\0'; i++)
        ext[i] = (char)toupper((unsigned char)dot[i]);
    ext[i] = '\0';
    return strcmp(ext, "NC") == 0 || strcmp(ext, "GCO") == 0
        || strcmp(ext, "GCODE") == 0 || strcmp(ext, "TAP") == 0
        || strcmp(ext, "NGC") == 0;
}

static bool jobEligibleEntry(const FILINFO *info)
{
    if(info == NULL || info->fname[0] == '\0') return false;
    if((info->fattrib & AM_DIR) != 0U) return true;
    return jobHasGcodeExtension(info->fname);
}

static void jobLoadDirectoryPage(void)
{
    DIR dir;
    FILINFO info;
    uint32_t eligibleIndex = 0U;
    uint8_t found = 0U;

    jobEntryCount = 0U;
    jobUiError = false;
    jobHasNextPage = false;
    jobHasPreviousPage = (jobPageOffset > 0U);

    if(strcmp(jobDirectory, "ROOT:/") == 0)
    {
        if(jobPageOffset == 0U)
        {
            (void)snprintf(jobEntries[0].name, sizeof(jobEntries[0].name), "MEMORY FLASH");
            jobEntries[0].size = 0U;
            jobEntries[0].isDirectory = 1U;
            (void)snprintf(jobEntries[1].name, sizeof(jobEntries[1].name), "SD CARD");
            jobEntries[1].size = 0U;
            jobEntries[1].isDirectory = 1U;
            jobEntryCount = 2U;
        }
        (void)snprintf(jobUiMessage, sizeof(jobUiMessage), "SELECT MEMORY FLASH OR SD CARD");
        jobSceneDirty = true;
        return;
    }

    if(strcmp(jobDirectory, "MF:/") == 0)
    {
        uint8_t count = JobFlashStore_GetCount();
        for(eligibleIndex = jobPageOffset; eligibleIndex < count; eligibleIndex++)
        {
            JOB_FLASH_FILE_INFO entry;
            if(found >= JOB_VISIBLE_ITEMS)
            {
                jobHasNextPage = true;
                break;
            }
            if(!JobFlashStore_GetEntry((uint8_t)eligibleIndex, &entry))
                continue;
            (void)snprintf(jobEntries[found].name, sizeof(jobEntries[found].name),
                           "%s", entry.name);
            jobEntries[found].size = entry.size;
            jobEntries[found].isDirectory = 0U;
            found++;
        }
        jobEntryCount = found;
        if(jobEntryCount == 0U)
            (void)snprintf(jobUiMessage, sizeof(jobUiMessage), "MEMORY FLASH NOT INSTALLED");
        else
            (void)snprintf(jobUiMessage, sizeof(jobUiMessage), "%u SAMPLE G-CODE FILES",
                           (unsigned)jobEntryCount);
        jobSceneDirty = true;
        return;
    }

    if(!jobSdReady || f_opendir(&dir, jobDirectory) != FR_OK)
    {
        (void)snprintf(jobUiMessage, sizeof(jobUiMessage), "SD CARD / DIRECTORY ERROR");
        jobUiError = true;
        jobSceneDirty = true;
        return;
    }

    for(;;)
    {
        if(f_readdir(&dir, &info) != FR_OK || info.fname[0] == '\0')
            break;
        if(!jobEligibleEntry(&info))
            continue;
        if(eligibleIndex++ < jobPageOffset)
            continue;
        if(found >= JOB_VISIBLE_ITEMS)
        {
            jobHasNextPage = true;
            break;
        }
        (void)snprintf(jobEntries[found].name, sizeof(jobEntries[found].name), "%s", info.fname);
        jobEntries[found].size = (uint32_t)info.fsize;
        jobEntries[found].isDirectory = ((info.fattrib & AM_DIR) != 0U) ? 1U : 0U;
        found++;
    }
    jobEntryCount = found;
    f_closedir(&dir);

    if(jobEntryCount == 0U)
        (void)snprintf(jobUiMessage, sizeof(jobUiMessage), "NO G-CODE FILES IN THIS FOLDER");
    else
        (void)snprintf(jobUiMessage, sizeof(jobUiMessage), "%lu FILES / FOLDERS SHOWN",
                       (unsigned long)jobPageOffset + (unsigned long)jobEntryCount);
    jobSceneDirty = true;
}

static bool jobBuildPath(char *out, size_t capacity, const char *directory,
                         const char *name)
{
    int length;
    if(out == NULL || directory == NULL || name == NULL) return false;
    length = snprintf(out, capacity, "%s%s%s", directory,
                      (directory[strlen(directory) - 1U] == '/') ? "" : "/", name);
    return length > 0 && (size_t)length < capacity;
}

static void jobOpenDirectory(const char *name)
{
    char next[JOB_PATH_MAX];
    if(strcmp(jobDirectory, "ROOT:/") == 0)
    {
        if(strcmp(name, "MEMORY FLASH") == 0)
            (void)snprintf(jobDirectory, sizeof(jobDirectory), "MF:/");
        else if(strcmp(name, "SD CARD") == 0)
            (void)snprintf(jobDirectory, sizeof(jobDirectory), "SD:/");
        else
            return;
        jobPageOffset = 0U;
        jobLoadDirectoryPage();
        return;
    }
    if(strcmp(jobDirectory, "MF:/") == 0)
        return; /* MEMORY FLASH is a flat, read-only sample library. */
    if(!jobBuildPath(next, sizeof(next), jobDirectory, name))
    {
        (void)snprintf(jobUiMessage, sizeof(jobUiMessage), "FOLDER PATH TOO LONG");
        jobUiError = true;
        jobSceneDirty = true;
        return;
    }
    (void)snprintf(jobDirectory, sizeof(jobDirectory), "%s", next);
    jobPageOffset = 0U;
    jobLoadDirectoryPage();
}

static void jobParentDirectory(void)
{
    size_t length = strlen(jobDirectory);
    char *slash;

    if(strcmp(jobDirectory, "ROOT:/") == 0)
        return;
    if(strcmp(jobDirectory, "MF:/") == 0 || strcmp(jobDirectory, "SD:/") == 0)
    {
        (void)snprintf(jobDirectory, sizeof(jobDirectory), "ROOT:/");
        jobPageOffset = 0U;
        jobLoadDirectoryPage();
        return;
    }
    while(length > 4U && jobDirectory[length - 1U] == '/')
        jobDirectory[--length] = '\0';
    slash = strrchr(jobDirectory, '/');
    if(slash != NULL && slash >= jobDirectory + 3)
        slash[1] = '\0';
    if(strlen(jobDirectory) < 4U)
        (void)snprintf(jobDirectory, sizeof(jobDirectory), "SD:/");
    jobPageOffset = 0U;
    jobLoadDirectoryPage();
}

static bool jobReaderOpen(JOB_READER *reader, const char *path)
{
    if(reader == NULL || path == NULL) return false;
    memset(reader, 0, sizeof(*reader));
    if(strncmp(path, "MF:/", 4U) == 0)
    {
        JOB_FLASH_FILE_INFO entry;
        if(!JobFlashStore_FindFile(path + 4U, &entry))
            return false;
        reader->fromFlash = true;
        reader->flashAddress = entry.address;
        reader->flashSize = entry.size;
        reader->firstLine = true;
        return true;
    }
    if(f_open(&reader->file, path, FA_READ) != FR_OK)
        return false;
    reader->firstLine = true;
    return true;
}

static void jobReaderClose(JOB_READER *reader)
{
    if(reader != NULL && !reader->fromFlash)
        (void)f_close(&reader->file);
}

static int jobReaderByte(JOB_READER *reader)
{
    UINT readCount = 0U;
    if(reader->pos >= reader->length)
    {
        if(reader->eof) return -1;
        if(reader->fromFlash)
        {
            uint32_t remaining = reader->flashSize - reader->flashPosition;
            uint16_t request;
            if(remaining == 0U)
            {
                reader->eof = true;
                return -1;
            }
            request = (uint16_t)((remaining > sizeof(reader->buffer))
                               ? sizeof(reader->buffer) : remaining);
            if(!JobFlashStore_Read(reader->flashAddress + reader->flashPosition,
                                   reader->buffer, request))
                return -2;
            readCount = request;
            reader->flashPosition += request;
        }
        else if(f_read(&reader->file, reader->buffer, sizeof(reader->buffer), &readCount) != FR_OK)
            return -2;
        reader->pos = 0U;
        reader->length = readCount;
        if(readCount == 0U)
        {
            reader->eof = true;
            return -1;
        }
    }
    return (int)reader->buffer[reader->pos++];
}

/* Returns 1 for a line, 0 for EOF and -1 for I/O/line-length errors. */
static int jobReaderLine(JOB_READER *reader, char *line, size_t capacity)
{
    size_t used = 0U;
    bool gotAny = false;
    bool overflow = false;
    int ch;
    if(reader == NULL || line == NULL || capacity < 2U) return -1;

    while((ch = jobReaderByte(reader)) >= 0)
    {
        gotAny = true;
        if(ch == '\n') break;
        if(ch == '\r') continue;
        if(used + 1U < capacity)
            line[used++] = (char)ch;
        else
            overflow = true;
    }
    line[used] = '\0';
    if(ch == -2 || overflow) return -1;
    if(!gotAny && ch == -1) return 0;
    if(reader->firstLine)
    {
        reader->firstLine = false;
        if(used >= 3U
           && (uint8_t)line[0] == 0xEFU
           && (uint8_t)line[1] == 0xBBU
           && (uint8_t)line[2] == 0xBFU)
            memmove(line, line + 3, used - 2U);
    }
    return 1;
}

static void jobStripComments(char *line)
{
    char *base = line;
    char *src = line;
    char *dst = line;
    char *first;
    bool inParen = false;
    while(*src != '\0')
    {
        if(*src == ';' && !inParen) break;
        if(*src == '(' && !inParen) { inParen = true; src++; continue; }
        if(*src == ')' && inParen) { inParen = false; src++; continue; }
        if(!inParen) *dst++ = *src;
        src++;
    }
    *dst = '\0';
    first = base;
    while(*first == ' ' || *first == '\t') first++;
    while(dst > first && (dst[-1] == ' ' || dst[-1] == '\t')) dst--;
    *dst = '\0';
    if(first != base)
        memmove(base, first, (size_t)(dst - first) + 1U);
}

static bool jobParseMotion(const char *line, bool *absolute, float *unitScale,
                           int *motionMode, bool *spindleEnabled,
                           bool *hasSpindleS, float *spindleS,
                           float *x, float *y,
                           bool *hasXY, bool *isMotion)
{
    const char *p = line;
    bool hasX = false, hasY = false, g92 = false;
    float newX = *x, newY = *y;
    double gValue;
    *isMotion = false;
    *hasXY = false;

    while(*p != '\0')
    {
        char letter;
        char *end;
        double value;
        while(*p == ' ' || *p == '\t') p++;
        if(*p == '\0') break;
        letter = (char)toupper((unsigned char)*p++);
        if(!isalpha((unsigned char)letter)) continue;
        value = strtod(p, &end);
        if(end == p) continue;
        p = end;
        if(letter == 'G')
        {
            if(!isfinite(value)) return false;
            gValue = value;
            if(fabs(gValue - 90.0) < 0.0001) *absolute = true;
            else if(fabs(gValue - 91.0) < 0.0001) *absolute = false;
            else if(fabs(gValue - 20.0) < 0.0001) *unitScale = 25.4f;
            else if(fabs(gValue - 21.0) < 0.0001) *unitScale = 1.0f;
            else if(fabs(gValue - 0.0) < 0.0001) *motionMode = 0;
            else if(fabs(gValue - 1.0) < 0.0001) *motionMode = 1;
            else if(fabs(gValue - 2.0) < 0.0001) *motionMode = 2;
            else if(fabs(gValue - 3.0) < 0.0001) *motionMode = 3;
            else if(fabs(gValue - 92.0) < 0.0001) g92 = true;
        }
        else if(letter == 'M')
        {
            if(isfinite(value))
            {
                if(fabs(value - 3.0) < 0.0001 || fabs(value - 4.0) < 0.0001)
                {
                    *spindleEnabled = true;
                    jobHasLaserCommands = true;
                }
                else if(fabs(value - 5.0) < 0.0001)
                {
                    *spindleEnabled = false;
                    *hasSpindleS = true;
                    *spindleS = 0.0f;
                }
            }
        }
        else if(letter == 'S')
        {
            if(isfinite(value))
            {
                *hasSpindleS = true;
                *spindleS = (float)value;
                if(value > 0.0) jobHasLaserCommands = true;
            }
        }
        else if(letter == 'X')
        {
            if(!isfinite(value) || value > 100000.0 || value < -100000.0) return false;
            newX = (float)value * *unitScale;
            if(!isfinite(newX)) return false;
            hasX = true;
        }
        else if(letter == 'Y')
        {
            if(!isfinite(value) || value > 100000.0 || value < -100000.0) return false;
            newY = (float)value * *unitScale;
            if(!isfinite(newY)) return false;
            hasY = true;
        }
    }

    if(hasX || hasY)
    {
        float targetX = hasX ? newX : *x;
        float targetY = hasY ? newY : *y;
        if(g92)
        {
            targetX = hasX ? newX : *x;
            targetY = hasY ? newY : *y;
        }
        else if(!*absolute)
        {
            targetX = *x + (hasX ? newX : 0.0f);
            targetY = *y + (hasY ? newY : 0.0f);
        }
        if(!g92 && *motionMode >= 0)
        {
            *isMotion = (fabsf(targetX - *x) > 0.0001f
                      || fabsf(targetY - *y) > 0.0001f);
            *hasXY = *isMotion;
        }
        *x = targetX;
        *y = targetY;
    }
    return true;
}

static bool jobLineHasLaserCommand(const char *line)
{
    const char *p = line;
    while(*p != '\0')
    {
        char letter;
        char *end;
        long code;
        while(*p == ' ' || *p == '\t') p++;
        if(*p == '\0') break;
        letter = (char)toupper((unsigned char)*p++);
        if(letter != 'M') continue;
        code = strtol(p, &end, 10);
        if(end == p) continue;
        p = end;
        if(code == 3L || code == 4L)
            return true;
    }
    return false;
}

static bool jobAnalyzeFile(void)
{
    JOB_READER reader;
    char line[JOB_LINE_MAX];
    bool absolute = true;
    float unitScale = 1.0f;
    int motionMode = -1;
    bool spindleEnabled = false;
    bool hasSpindleS = false;
    float spindleS = 0.0f;
    float x = 0.0f, y = 0.0f;
    bool boundsSet = false;
    bool laserCutBoundsSet = false;
    float laserCutMinX = 0.0f, laserCutMaxX = 0.0f, laserCutMinY = 0.0f, laserCutMaxY = 0.0f;
    bool motionCutBoundsSet = false;
    float motionCutMinX = 0.0f, motionCutMaxX = 0.0f, motionCutMinY = 0.0f, motionCutMaxY = 0.0f;
    uint32_t motionIndex = 0U;
    uint32_t sampleStride;
    int readResult;

    jobTotalLines = 0U;
    jobMotionCount = 0U;
    jobHasLaserCommands = false;
    jobPreviewSegmentCount = 0U;
    jobPreviewValid = false;

    if(!jobReaderOpen(&reader, jobSelectedPath))
        return false;

    while((readResult = jobReaderLine(&reader, line, sizeof(line))) > 0)
    {
        bool hasXY, isMotion;
        float previousX = x, previousY = y;
        jobStripComments(line);
        if(line[0] == '\0' || line[0] == '%') continue;
        if(strlen(line) >= GRBL_COMM_COMMAND_MAX)
        {
            jobReaderClose(&reader);
            return false;
        }
        jobTotalLines++;
        if(jobLineHasLaserCommand(line))
            jobHasLaserCommands = true;
        if(!jobParseMotion(line, &absolute, &unitScale, &motionMode,
                           &spindleEnabled, &hasSpindleS, &spindleS,
                           &x, &y, &hasXY, &isMotion))
        {
            jobReaderClose(&reader);
            return false;
        }
        if(hasXY && isMotion)
        {
            bool laserOn = (spindleEnabled && (!hasSpindleS || spindleS > 0.0f));
            if(!boundsSet)
            {
                jobMinX = jobMaxX = previousX;
                jobMinY = jobMaxY = previousY;
                boundsSet = true;
            }
            if(previousX < jobMinX) jobMinX = previousX;
            if(previousX > jobMaxX) jobMaxX = previousX;
            if(previousY < jobMinY) jobMinY = previousY;
            if(previousY > jobMaxY) jobMaxY = previousY;
            if(x < jobMinX) jobMinX = x;
            if(x > jobMaxX) jobMaxX = x;
            if(y < jobMinY) jobMinY = y;
            if(y > jobMaxY) jobMaxY = y;

            if(motionMode > 0)
            {
                if(!motionCutBoundsSet)
                {
                    motionCutMinX = motionCutMaxX = previousX;
                    motionCutMinY = motionCutMaxY = previousY;
                    motionCutBoundsSet = true;
                }
                if(previousX < motionCutMinX) motionCutMinX = previousX;
                if(previousX > motionCutMaxX) motionCutMaxX = previousX;
                if(previousY < motionCutMinY) motionCutMinY = previousY;
                if(previousY > motionCutMaxY) motionCutMaxY = previousY;
                if(x < motionCutMinX) motionCutMinX = x;
                if(x > motionCutMaxX) motionCutMaxX = x;
                if(y < motionCutMinY) motionCutMinY = y;
                if(y > motionCutMaxY) motionCutMaxY = y;

                if(laserOn)
                {
                    if(!laserCutBoundsSet)
                    {
                        laserCutMinX = laserCutMaxX = previousX;
                        laserCutMinY = laserCutMaxY = previousY;
                        laserCutBoundsSet = true;
                    }
                    if(previousX < laserCutMinX) laserCutMinX = previousX;
                    if(previousX > laserCutMaxX) laserCutMaxX = previousX;
                    if(previousY < laserCutMinY) laserCutMinY = previousY;
                    if(previousY > laserCutMaxY) laserCutMaxY = previousY;
                    if(x < laserCutMinX) laserCutMinX = x;
                    if(x > laserCutMaxX) laserCutMaxX = x;
                    if(y < laserCutMinY) laserCutMinY = y;
                    if(y > laserCutMaxY) laserCutMaxY = y;
                }
            }
            jobMotionCount++;
        }
    }
    jobReaderClose(&reader);
    if(readResult < 0 || jobTotalLines == 0U || jobTotalLines > 999997U)
        return false;

    /* Match Material Test: the numbered stream also contains final M5 and G90. */
    jobTotalLines += 2U;

    if(!boundsSet)
    {
        jobMinX = jobMaxX = 0.0f;
        jobMinY = jobMaxY = 0.0f;
        jobCutMinX = jobCutMaxX = 0.0f;
        jobCutMinY = jobCutMaxY = 0.0f;
        jobPreviewValid = true;
        return true;
    }

    jobCutMinX = laserCutBoundsSet ? laserCutMinX : (motionCutBoundsSet ? motionCutMinX : jobMinX);
    jobCutMaxX = laserCutBoundsSet ? laserCutMaxX : (motionCutBoundsSet ? motionCutMaxX : jobMaxX);
    jobCutMinY = laserCutBoundsSet ? laserCutMinY : (motionCutBoundsSet ? motionCutMinY : jobMinY);
    jobCutMaxY = laserCutBoundsSet ? laserCutMaxY : (motionCutBoundsSet ? motionCutMaxY : jobMaxY);

    sampleStride = (jobMotionCount + (JOB_PREVIEW_SEGMENTS - 1U)) / JOB_PREVIEW_SEGMENTS;
    if(sampleStride == 0U) sampleStride = 1U;
    absolute = true;
    unitScale = 1.0f;
    motionMode = -1;
    spindleEnabled = false;
    hasSpindleS = false;
    spindleS = 0.0f;
    x = 0.0f;
    y = 0.0f;
    motionIndex = 0U;

    if(!jobReaderOpen(&reader, jobSelectedPath))
        return false;
    while((readResult = jobReaderLine(&reader, line, sizeof(line))) > 0)
    {
        bool hasXY, isMotion;
        float previousX = x, previousY = y;
        jobStripComments(line);
        if(line[0] == '\0' || line[0] == '%') continue;
        if(!jobParseMotion(line, &absolute, &unitScale, &motionMode,
                           &spindleEnabled, &hasSpindleS, &spindleS,
                           &x, &y, &hasXY, &isMotion))
        {
            jobReaderClose(&reader);
            return false;
        }
        if(hasXY && isMotion)
        {
            bool laserOn = (spindleEnabled && (!hasSpindleS || spindleS > 0.0f));
            if(((motionIndex % sampleStride) == 0U || motionIndex + 1U == jobMotionCount)
               && jobPreviewSegmentCount < JOB_PREVIEW_SEGMENTS)
            {
                jobPreviewSegments[jobPreviewSegmentCount].x0 = previousX;
                jobPreviewSegments[jobPreviewSegmentCount].y0 = previousY;
                jobPreviewSegments[jobPreviewSegmentCount].x1 = x;
                jobPreviewSegments[jobPreviewSegmentCount].y1 = y;
                jobPreviewSegments[jobPreviewSegmentCount].isCut =
                    (motionMode > 0 && (!jobHasLaserCommands || laserOn)) ? 1U : 0U;
                jobPreviewSegmentCount++;
            }
            motionIndex++;
        }
    }
    jobReaderClose(&reader);
    if(readResult < 0) return false;
    jobPreviewValid = true;
    return true;
}

static void jobDrawBrowser(void)
{
    uint8_t i;
    char line[48];
    char shortName[32];
    bool canGoUp = (strcmp(jobDirectory, "ROOT:/") != 0);

    jobDrawFrame(NULL);
    CUSTOM_DrawBitmap(0U, JOB_PANEL_Y, JOB_P_BROWSER_WIDTH, JOB_P_BROWSER_HEIGHT,
                      JOB_P_BROWSER_ADDR);

    if(jobUiError)
    {
        (void)snprintf(line, sizeof(line), "%.26s", jobUiMessage);
        jobDrawAlphaRight(466U, 54U, line, JOB_COLOR_LIGHT_RED, 1U);
    }
    else
    {
        if(strcmp(jobDirectory, "ROOT:/") == 0)
            (void)snprintf(line, sizeof(line), "JOB SOURCES");
        else if(strcmp(jobDirectory, "MF:/") == 0)
            (void)snprintf(line, sizeof(line), "MEMORY FLASH");
        else if(strcmp(jobDirectory, "SD:/") == 0)
            (void)snprintf(line, sizeof(line), "SD CARD");
        else
            (void)snprintf(line, sizeof(line), "SD:/%.28s", jobDirectory + 3U);
        jobDrawAlphaRight(466U, 54U, line, JOB_COLOR_CYAN, 1U);
    }

    for(i = 0U; i < jobEntryCount && i < JOB_VISIBLE_ITEMS; i++)
    {
        uint16_t y = (uint16_t)(76U + ((uint16_t)i * 31U));
        CUSTOM_DrawBitmap(8U, y, JOB_B_ROW_ITEM_WIDTH, JOB_B_ROW_ITEM_HEIGHT,
                          JOB_B_ROW_ITEM_ADDR);
        CUSTOM_DrawBitmap(16U, (uint16_t)(y + 6U), JOB_I_FOLDER_WIDTH, JOB_I_FOLDER_HEIGHT,
                          jobEntries[i].isDirectory ? JOB_I_FOLDER_ADDR : JOB_I_GCODE_FILE_ADDR);

        (void)snprintf(shortName, sizeof(shortName), "%.28s", jobEntries[i].name);
        jobDrawAlphaText(39U, (uint16_t)(y + 7U), shortName,
                         jobEntries[i].isDirectory ? JOB_COLOR_YELLOW : JOB_COLOR_WHITE, 2U);

        if(jobEntries[i].isDirectory)
        {
            jobDrawAlphaCentered(406U, (uint16_t)(y + 4U), 57U, 20U,
                                 "DIR", JOB_COLOR_YELLOW, 1U);
        }
        else
        {
            if(jobEntries[i].size < 1024U)
                (void)snprintf(line, sizeof(line), "%luB", (unsigned long)jobEntries[i].size);
            else
                (void)snprintf(line, sizeof(line), "%luK", (unsigned long)(jobEntries[i].size / 1024U));
            jobDrawAlphaCentered(406U, (uint16_t)(y + 4U), 57U, 20U,
                                 line, JOB_COLOR_CYAN, 1U);
        }
    }

    /* Bottom bar buttons in required order: UP, PREV, NEXT, BACK (rightmost). */
    CUSTOM_DrawBitmap(8U, 263U, JOB_B_UP_WIDTH, JOB_B_UP_HEIGHT,
                      canGoUp ? JOB_B_UP_ADDR : JOB_B_UP_DIS_ADDR);
    CUSTOM_DrawBitmap(126U, 263U, JOB_B_PREV_WIDTH, JOB_B_PREV_HEIGHT,
                      jobHasPreviousPage ? JOB_B_PREV_ADDR : JOB_B_PREV_DIS_ADDR);
    CUSTOM_DrawBitmap(244U, 263U, JOB_B_NEXT_WIDTH, JOB_B_NEXT_HEIGHT,
                      jobHasNextPage ? JOB_B_NEXT_ADDR : JOB_B_NEXT_DIS_ADDR);
    CUSTOM_DrawBitmap(362U, 263U, JOB_B_BACK_BAR_WIDTH, JOB_B_BACK_BAR_HEIGHT,
                      JOB_B_BACK_BAR_ADDR);

    if(strcmp(jobDirectory, "SD:/") == 0 && !jobSdReady)
        jobDrawAlphaCentered(10U, 145U, 460U, 24U, "SD CARD NOT AVAILABLE", JOB_COLOR_LIGHT_RED, 2U);
    else if(jobEntryCount == 0U && !jobUiError)
        jobDrawAlphaCentered(10U, 160U, 460U, 24U, jobUiMessage, JOB_COLOR_MUTED, 2U);
}

static void jobDrawPreviewSegments(uint8_t cutPass, uint16_t originX, uint16_t originY,
                                   uint16_t drawH, float scale)
{
    uint16_t i;
    K40_GUI_SetColor(cutPass ? JOB_COLOR_CYAN : JOB_COLOR_RAPID);
    for(i = 0U; i < jobPreviewSegmentCount; i++)
    {
        int x0, y0, x1, y1;
        if(jobPreviewSegments[i].isCut != cutPass)
            continue;
        x0 = (int)originX + (int)((jobPreviewSegments[i].x0 - jobMinX) * scale);
        y0 = (int)originY + (int)(drawH - ((jobPreviewSegments[i].y0 - jobMinY) * scale));
        x1 = (int)originX + (int)((jobPreviewSegments[i].x1 - jobMinX) * scale);
        y1 = (int)originY + (int)(drawH - ((jobPreviewSegments[i].y1 - jobMinY) * scale));
        if(x0 >= (int)JOB_PREVIEW_X0 && x0 <= (int)JOB_PREVIEW_X1
           && x1 >= (int)JOB_PREVIEW_X0 && x1 <= (int)JOB_PREVIEW_X1
           && y0 >= (int)JOB_PREVIEW_Y0 && y0 <= (int)JOB_PREVIEW_Y1
           && y1 >= (int)JOB_PREVIEW_Y0 && y1 <= (int)JOB_PREVIEW_Y1)
        {
            K40_GUI_DrawLine((uint16_t)x0, (uint16_t)y0, (uint16_t)x1, (uint16_t)y1);
        }
    }
}

static bool jobComputePreviewLayout(uint16_t *originX, uint16_t *originY,
                                    uint16_t *drawW, uint16_t *drawH, float *scaleOut)
{
    uint16_t plotW = (uint16_t)(JOB_PREVIEW_X1 - JOB_PREVIEW_X0);
    uint16_t plotH = (uint16_t)(JOB_PREVIEW_Y1 - JOB_PREVIEW_Y0);
    float spanX = jobMaxX - jobMinX;
    float spanY = jobMaxY - jobMinY;
    float fitSpanX = (spanX < 0.01f) ? 1.0f : spanX;
    float fitSpanY = (spanY < 0.01f) ? 1.0f : spanY;
    float scaleX = (float)(plotW - 24U) / fitSpanX;
    float scaleY = (float)(plotH - 24U) / fitSpanY;
    float scale = (scaleX < scaleY) ? scaleX : scaleY;
    uint16_t w = (uint16_t)(spanX * scale);
    uint16_t h = (uint16_t)(spanY * scale);

    if(!jobPreviewValid || jobPreviewSegmentCount == 0U)
        return false;

    *originX = (uint16_t)(JOB_PREVIEW_X0 + ((plotW - w) / 2U));
    *originY = (uint16_t)(JOB_PREVIEW_Y0 + ((plotH - h) / 2U));
    *drawW = w;
    *drawH = h;
    *scaleOut = scale;
    return true;
}

static bool jobGetPreviewBoundsRect(uint16_t *x0, uint16_t *y0,
                                    uint16_t *x1, uint16_t *y1)
{
    uint16_t originX, originY, drawW, drawH;
    float scale;
    int fx0, fx1, fy0, fy1;
    int bx0, by0, bx1, by1;

    if(!jobComputePreviewLayout(&originX, &originY, &drawW, &drawH, &scale))
        return false;

    fx0 = (int)originX + (int)((jobCutMinX - jobMinX) * scale + 0.5f);
    fx1 = (int)originX + (int)((jobCutMaxX - jobMinX) * scale + 0.5f);
    fy0 = (int)originY + (int)((float)drawH - ((jobCutMaxY - jobMinY) * scale) + 0.5f);
    fy1 = (int)originY + (int)((float)drawH - ((jobCutMinY - jobMinY) * scale) + 0.5f);

    bx0 = fx0 - (int)JOB_PERIM_PAD;
    by0 = fy0 - (int)JOB_PERIM_PAD;
    bx1 = fx1 + (int)JOB_PERIM_PAD;
    by1 = fy1 + (int)JOB_PERIM_PAD;

    if(bx0 < (int)(JOB_PREVIEW_X0 + 2U)) bx0 = (int)(JOB_PREVIEW_X0 + 2U);
    if(by0 < (int)(JOB_PREVIEW_Y0 + 2U)) by0 = (int)(JOB_PREVIEW_Y0 + 2U);
    if(bx1 > (int)(JOB_PREVIEW_X1 - 2U)) bx1 = (int)(JOB_PREVIEW_X1 - 2U);
    if(by1 > (int)(JOB_PREVIEW_Y1 - 2U)) by1 = (int)(JOB_PREVIEW_Y1 - 2U);

    *x0 = (uint16_t)bx0;
    *y0 = (uint16_t)by0;
    *x1 = (uint16_t)bx1;
    *y1 = (uint16_t)by1;
    return true;
}

static void jobDrawPreviewPerimeter(bool framingActive, uint8_t dashPhase)
{
    uint16_t x0, y0, x1, y1;
    const uint16_t thick = JOB_PERIM_THICK;
    uint16_t bw, bh, arm;

    if(!jobGetPreviewBoundsRect(&x0, &y0, &x1, &y1))
        return;

    bw = (uint16_t)(x1 - x0 + 1U);
    bh = (uint16_t)(y1 - y0 + 1U);
    if(bw < 8U || bh < 8U)
        return;

    /* Restore only the 2px perimeter strips from the background BMP so the
     * interior cyan toolpath and start/end markers remain flicker-free. */
    CUSTOM_RestoreBitmapRect(x0, y0, bw, thick,
                             JOB_P_PREVIEW_ADDR, JOB_P_PREVIEW_WIDTH,
                             x0, (uint16_t)(y0 - JOB_PANEL_Y));
    CUSTOM_RestoreBitmapRect(x0, (uint16_t)(y1 - thick + 1U), bw, thick,
                             JOB_P_PREVIEW_ADDR, JOB_P_PREVIEW_WIDTH,
                             x0, (uint16_t)(y1 - thick + 1U - JOB_PANEL_Y));
    CUSTOM_RestoreBitmapRect(x0, y0, thick, bh,
                             JOB_P_PREVIEW_ADDR, JOB_P_PREVIEW_WIDTH,
                             x0, (uint16_t)(y0 - JOB_PANEL_Y));
    CUSTOM_RestoreBitmapRect((uint16_t)(x1 - thick + 1U), y0, thick, bh,
                             JOB_P_PREVIEW_ADDR, JOB_P_PREVIEW_WIDTH,
                             (uint16_t)(x1 - thick + 1U), (uint16_t)(y0 - JOB_PANEL_Y));

    arm = JOB_PERIM_CORNER_ARM;
    if((uint16_t)(bw / 3U) < arm) arm = (uint16_t)(bw / 3U);
    if((uint16_t)(bh / 3U) < arm) arm = (uint16_t)(bh / 3U);
    if(arm < 4U) arm = 4U;

    if(framingActive)
    {
        const uint16_t period = (uint16_t)(JOB_PERIM_DASH_LEN + JOB_PERIM_DASH_GAP);
        uint16_t smallArm = (arm > 8U) ? 8U : arm;
        uint16_t pos;

        for(pos = (uint16_t)(dashPhase % period); pos <= (uint16_t)(x1 - x0); pos = (uint16_t)(pos + period))
        {
            uint16_t dx0 = (uint16_t)(x0 + pos);
            uint16_t dx1 = (uint16_t)(dx0 + JOB_PERIM_DASH_LEN - 1U);
            if(dx1 > x1) dx1 = x1;
            K40_GUI_FillRectColor(dx0, y0, dx1, (uint16_t)(y0 + thick - 1U), JOB_COLOR_ORANGE);
            K40_GUI_FillRectColor(dx0, (uint16_t)(y1 - thick + 1U), dx1, y1, JOB_COLOR_ORANGE);
        }
        for(pos = (uint16_t)(dashPhase % period); pos <= (uint16_t)(y1 - y0); pos = (uint16_t)(pos + period))
        {
            uint16_t dy0 = (uint16_t)(y0 + pos);
            uint16_t dy1 = (uint16_t)(dy0 + JOB_PERIM_DASH_LEN - 1U);
            if(dy1 > y1) dy1 = y1;
            K40_GUI_FillRectColor(x0, dy0, (uint16_t)(x0 + thick - 1U), dy1, JOB_COLOR_ORANGE);
            K40_GUI_FillRectColor((uint16_t)(x1 - thick + 1U), dy0, x1, dy1, JOB_COLOR_ORANGE);
        }

        K40_GUI_FillRectColor(x0, y0, (uint16_t)(x0 + smallArm - 1U), (uint16_t)(y0 + thick - 1U), JOB_COLOR_ORANGE);
        K40_GUI_FillRectColor(x0, y0, (uint16_t)(x0 + thick - 1U), (uint16_t)(y0 + smallArm - 1U), JOB_COLOR_ORANGE);
        K40_GUI_FillRectColor((uint16_t)(x1 - smallArm + 1U), y0, x1, (uint16_t)(y0 + thick - 1U), JOB_COLOR_ORANGE);
        K40_GUI_FillRectColor((uint16_t)(x1 - thick + 1U), y0, x1, (uint16_t)(y0 + smallArm - 1U), JOB_COLOR_ORANGE);
        K40_GUI_FillRectColor(x0, (uint16_t)(y1 - thick + 1U), (uint16_t)(x0 + smallArm - 1U), y1, JOB_COLOR_ORANGE);
        K40_GUI_FillRectColor(x0, (uint16_t)(y1 - smallArm + 1U), (uint16_t)(x0 + thick - 1U), y1, JOB_COLOR_ORANGE);
        K40_GUI_FillRectColor((uint16_t)(x1 - smallArm + 1U), (uint16_t)(y1 - thick + 1U), x1, y1, JOB_COLOR_ORANGE);
        K40_GUI_FillRectColor((uint16_t)(x1 - thick + 1U), (uint16_t)(y1 - smallArm + 1U), x1, y1, JOB_COLOR_ORANGE);
    }
    else
    {
        K40_GUI_FillRectColor(x0, y0, (uint16_t)(x0 + arm - 1U), (uint16_t)(y0 + thick - 1U), JOB_COLOR_ORANGE);
        K40_GUI_FillRectColor(x0, y0, (uint16_t)(x0 + thick - 1U), (uint16_t)(y0 + arm - 1U), JOB_COLOR_ORANGE);
        K40_GUI_FillRectColor((uint16_t)(x1 - arm + 1U), y0, x1, (uint16_t)(y0 + thick - 1U), JOB_COLOR_ORANGE);
        K40_GUI_FillRectColor((uint16_t)(x1 - thick + 1U), y0, x1, (uint16_t)(y0 + arm - 1U), JOB_COLOR_ORANGE);
        K40_GUI_FillRectColor(x0, (uint16_t)(y1 - thick + 1U), (uint16_t)(x0 + arm - 1U), y1, JOB_COLOR_ORANGE);
        K40_GUI_FillRectColor(x0, (uint16_t)(y1 - arm + 1U), (uint16_t)(x0 + thick - 1U), y1, JOB_COLOR_ORANGE);
        K40_GUI_FillRectColor((uint16_t)(x1 - arm + 1U), (uint16_t)(y1 - thick + 1U), x1, y1, JOB_COLOR_ORANGE);
        K40_GUI_FillRectColor((uint16_t)(x1 - thick + 1U), (uint16_t)(y1 - arm + 1U), x1, y1, JOB_COLOR_ORANGE);
    }
}

static void jobDrawPreviewButtons(void)
{
    bool canStart = (jobPreviewValid && !jobFramingActive);
    CUSTOM_DrawBitmap(JOB_PREVIEW_FRAME_X, JOB_PREVIEW_FRAME_Y,
                      JOB_B_PREVIEW_FRAME_WIDTH, JOB_B_PREVIEW_FRAME_HEIGHT,
                      jobFramingActive ? JOB_B_PREVIEW_FRAMING_ADDR
                                       : JOB_B_PREVIEW_FRAME_ADDR);
    CUSTOM_DrawBitmap(JOB_PREVIEW_BACK_X, JOB_PREVIEW_BACK_Y,
                      JOB_B_PREVIEW_BACK_WIDTH, JOB_B_PREVIEW_BACK_HEIGHT,
                      jobFramingActive ? JOB_B_PREVIEW_BACK_DIS_ADDR
                                       : JOB_B_PREVIEW_BACK_ADDR);
    CUSTOM_DrawBitmap(JOB_PREVIEW_START_X, JOB_PREVIEW_START_Y,
                      JOB_B_PREVIEW_START_WIDTH, JOB_B_PREVIEW_START_HEIGHT,
                      canStart ? JOB_B_PREVIEW_START_ADDR
                               : JOB_B_PREVIEW_START_DIS_ADDR);
}

static void jobDrawPreview(void)
{
    char text[40];
    uint16_t plotW = (uint16_t)(JOB_PREVIEW_X1 - JOB_PREVIEW_X0);
    float scale;
    uint16_t drawW, drawH, originX, originY;

    jobDrawFrame(NULL);
    CUSTOM_DrawBitmap(0U, JOB_PANEL_Y, JOB_P_PREVIEW_WIDTH, JOB_P_PREVIEW_HEIGHT,
                      JOB_P_PREVIEW_ADDR);

    (void)snprintf(text, sizeof(text), "%.26s", jobSelectedName);
    jobDrawAlphaRight(466U, 54U, text, JOB_COLOR_CYAN, 1U);

    if(jobComputePreviewLayout(&originX, &originY, &drawW, &drawH, &scale))
    {
        /* Pass 1: rapid travel moves (G0) in dark gray. */
        jobDrawPreviewSegments(0U, originX, originY, drawH, scale);
        /* Pass 2: cutting/engraving moves (G1/G2/G3) in cyan on top. */
        jobDrawPreviewSegments(1U, originX, originY, drawH, scale);

        {
            uint16_t startX = (uint16_t)(originX
                + (uint16_t)((jobPreviewSegments[0].x0 - jobMinX) * scale));
            uint16_t startY = (uint16_t)(originY + drawH
                - (uint16_t)((jobPreviewSegments[0].y0 - jobMinY) * scale));
            uint16_t endX = (uint16_t)(originX
                + (uint16_t)((jobPreviewSegments[jobPreviewSegmentCount - 1U].x1 - jobMinX) * scale));
            uint16_t endY = (uint16_t)(originY + drawH
                - (uint16_t)((jobPreviewSegments[jobPreviewSegmentCount - 1U].y1 - jobMinY) * scale));
            K40_GUI_SetColor(JOB_COLOR_WHITE);
            K40_GUI_FillCircle(startX, startY, 3U);
            K40_GUI_SetColor(JOB_COLOR_GREEN);
            K40_GUI_FillCircle(endX, endY, 3U);
        }

        jobDrawPreviewPerimeter(jobFramingActive, jobFramingDashPhase);
    }
    else
    {
        jobDrawAlphaCentered(JOB_PREVIEW_X0, 166U, plotW, 20U,
                             "NO XY MOVEMENT FOUND", JOB_COLOR_MUTED, 2U);
    }

    /* Telemetry wells on the right card (X=383..464). */
    (void)snprintf(text, sizeof(text), "%lu", (unsigned long)jobTotalLines);
    jobDrawSegmentField(384U, 102U, 80U, 18U, text, 12U, JOB_COLOR_CYAN);
    (void)snprintf(text, sizeof(text), "%lu", (unsigned long)jobMotionCount);
    jobDrawSegmentField(384U, 128U, 80U, 18U, text, 12U, JOB_COLOR_CYAN);
    (void)snprintf(text, sizeof(text), "%ld-%ld",
                   (long)lroundf(jobMinX), (long)lroundf(jobMaxX));
    jobDrawSegmentField(384U, 154U, 80U, 18U, text, 12U, JOB_COLOR_CYAN);
    (void)snprintf(text, sizeof(text), "%ld-%ld",
                   (long)lroundf(jobMinY), (long)lroundf(jobMaxY));
    jobDrawSegmentField(384U, 180U, 80U, 18U, text, 12U, JOB_COLOR_CYAN);

    jobDrawPreviewButtons();
}

static void jobDrawConfirm(void)
{
    char fname[30];
    jobDrawPreview();
    CUSTOM_DrawBitmap(75U, 74U, JOB_P_CONFIRM_JOB_WIDTH, JOB_P_CONFIRM_JOB_HEIGHT,
                      JOB_P_CONFIRM_JOB_ADDR);
    (void)snprintf(fname, sizeof(fname), "%.26s", jobSelectedName);
    jobDrawAlphaCentered(85U, 156U, 309U, 20U, fname, JOB_COLOR_CYAN, 2U);
    CUSTOM_DrawBitmap(110U, 190U, JOB_B_CANCEL_RED_WIDTH, JOB_B_CANCEL_RED_HEIGHT,
                      JOB_B_CANCEL_RED_ADDR);
    CUSTOM_DrawBitmap(245U, 190U, JOB_B_EXECUTE_GREEN_WIDTH, JOB_B_EXECUTE_GREEN_HEIGHT,
                      JOB_B_EXECUTE_GREEN_ADDR);
}

static void jobResetMonitorCache(void)
{
    jobCacheStatus[0] = '\0';
    jobCacheLineCounter[0] = '\0';
    jobCachePercent = 0xFFFFFFFFUL;
    jobCacheX[0] = '\0';
    jobCacheY[0] = '\0';
    jobCacheFeed[0] = '\0';
    jobCachePwr[0] = '\0';
    jobCachePwrColor = 0U;
    jobCacheElapsed[0] = '\0';
}

static void jobRestoreMonitorRect(uint16_t x, uint16_t y, uint16_t w, uint16_t h)
{
    CUSTOM_RestoreBitmapRect(x, y, w, h, JOB_P_JOB_MONITOR_ADDR,
                             JOB_P_JOB_MONITOR_WIDTH, x, (uint16_t)(y - JOB_PANEL_Y));
}

static void jobDrawRunningDynamic(void)
{
    char lineBuf[24];
    char xText[16], yText[16], feedText[16], pwrText[16], elapsedText[16];
    const char *bannerStat;
    uint16_t statColor;
    if(jobRunState == JOB_RUN_ABORT)
    {
        bannerStat = "ABORTING";
        statColor = JOB_COLOR_LIGHT_RED;
    }
    else
    {
        bannerStat = jobRunPaused ? "HOLD / PAUSED" : "STREAMING";
        statColor = jobRunPaused ? JOB_COLOR_YELLOW : JOB_COLOR_GREEN;
    }
    uint32_t percent = (jobTotalLines > 0U) ? ((jobRunLine * 100U) / jobTotalLines) : 0U;
    float mx = 0.0f, my = 0.0f, mz = 0.0f;
    uint16_t feed = 0U, spindle = 0U;
    float laserMax = 1000.0f;
    uint16_t pwrPct = 0U, pwrColor;
    bool liveFs;

    if(percent > 100U) percent = 100U;

    /* 1. Top banner status */
    if(strcmp(jobCacheStatus, bannerStat) != 0)
    {
        jobRestoreMonitorRect(310U, 51U, 160U, 16U);
        jobDrawAlphaRight(466U, 54U, bannerStat, statColor, 1U);
        (void)snprintf(jobCacheStatus, sizeof(jobCacheStatus), "%s", bannerStat);
    }

    /* 2. Line counter well (top right) */
    (void)snprintf(lineBuf, sizeof(lineBuf), "%lu-%lu",
                   (unsigned long)jobRunLine, (unsigned long)jobTotalLines);
    if(strcmp(jobCacheLineCounter, lineBuf) != 0)
    {
        jobRestoreMonitorRect(332U, 83U, 128U, 18U);
        jobDrawSegmentField(332U, 83U, 128U, 18U, lineBuf, 13U, JOB_COLOR_CYAN);
        (void)snprintf(jobCacheLineCounter, sizeof(jobCacheLineCounter), "%s", lineBuf);
    }

    /* 3. Progress bar + percentage with % symbol */
    if(jobCachePercent != percent)
    {
        uint16_t fillW;
        jobRestoreMonitorRect(21U, 114U, 366U, 16U);
        if(percent > 0U)
        {
            fillW = (uint16_t)((366UL * percent) / 100UL);
            if(fillW < 4U) fillW = 4U;
            K40_GUI_FillRectColor(21U, 114U, (uint16_t)(21U + fillW - 1U), 129U, JOB_COLOR_CYAN);
        }

        jobRestoreMonitorRect(398U, 113U, 62U, 18U);
        (void)snprintf(lineBuf, sizeof(lineBuf), "%lu", (unsigned long)percent);
        {
            uint16_t digitsW = jobSegmentTotalWidth(lineBuf, 14U);
            uint16_t symW = jobAlphaTextWidth("%", 2U);
            uint16_t totalW = (uint16_t)(digitsW + 3U + symW);
            uint16_t startX = (totalW < 62U) ? (uint16_t)(398U + ((62U - totalW) / 2U)) : 398U;
            jobDrawSegmentField(startX, 113U, digitsW, 18U, lineBuf, 14U, JOB_COLOR_WHITE);
            jobDrawAlphaText((uint16_t)(startX + digitsW + 3U), 115U, "%", JOB_COLOR_PCT_SYM, 2U);
        }
        jobCachePercent = percent;
    }

    /* 4. Four telemetry columns: X POS (MM), Y POS (MM), FEED MM/M, LASER PWR % */
    if(parseAckGetFreshMPos(JOB_STATUS_MAX_AGE, &mx, &my, &mz))
    {
        jobFormatFloat1(xText, sizeof(xText), mx);
        jobFormatFloat1(yText, sizeof(yText), my);
    }
    else
    {
        (void)snprintf(xText, sizeof(xText), "--.-");
        (void)snprintf(yText, sizeof(yText), "--.-");
    }
    (void)mz;

    if(strcmp(jobCacheX, xText) != 0)
    {
        jobRestoreMonitorRect(20U, 166U, 99U, 30U);
        jobDrawSegmentField(20U, 168U, 99U, 26U, xText, 18U, JOB_COLOR_CYAN);
        (void)snprintf(jobCacheX, sizeof(jobCacheX), "%s", xText);
    }
    if(strcmp(jobCacheY, yText) != 0)
    {
        jobRestoreMonitorRect(133U, 166U, 99U, 30U);
        jobDrawSegmentField(133U, 168U, 99U, 26U, yText, 18U, JOB_COLOR_CYAN);
        (void)snprintf(jobCacheY, sizeof(jobCacheY), "%s", yText);
    }

    liveFs = parseAckGetFeedSpindle(JOB_STATUS_MAX_AGE, &feed, &spindle);
    (void)parseAckGetLaserMaxPower(&laserMax);
    (void)snprintf(feedText, sizeof(feedText), "%u", liveFs ? (unsigned)feed : 0U);
    if(strcmp(jobCacheFeed, feedText) != 0)
    {
        jobRestoreMonitorRect(246U, 166U, 99U, 30U);
        jobDrawSegmentField(246U, 168U, 99U, 26U, feedText, 18U, JOB_COLOR_CYAN);
        (void)snprintf(jobCacheFeed, sizeof(jobCacheFeed), "%s", feedText);
    }

    if(liveFs && laserMax > 0.0f)
    {
        uint32_t pctCalc = (uint32_t)(((float)spindle * 100.0f / laserMax) + 0.5f);
        if(pctCalc > 100U) pctCalc = 100U;
        pwrPct = (uint16_t)pctCalc;
    }
    pwrColor = (pwrPct > 0U) ? JOB_COLOR_LIGHT_RED : JOB_COLOR_CYAN;
    (void)snprintf(pwrText, sizeof(pwrText), "%u", (unsigned)pwrPct);
    if(strcmp(jobCachePwr, pwrText) != 0 || jobCachePwrColor != pwrColor)
    {
        jobRestoreMonitorRect(359U, 166U, 99U, 30U);
        jobDrawSegmentField(359U, 168U, 99U, 26U, pwrText, 18U, pwrColor);
        (void)snprintf(jobCachePwr, sizeof(jobCachePwr), "%s", pwrText);
        jobCachePwrColor = pwrColor;
    }

    /* 5. Bottom-left ELAPSED M.S well */
    (void)snprintf(elapsedText, sizeof(elapsedText), "%02lu.%02lu",
                   (unsigned long)(jobRunElapsedSeconds / 60U),
                   (unsigned long)(jobRunElapsedSeconds % 60U));
    if(strcmp(jobCacheElapsed, elapsedText) != 0)
    {
        jobRestoreMonitorRect(22U, 248U, 124U, 22U);
        jobDrawSegmentField(22U, 248U, 124U, 22U, elapsedText, 16U, JOB_COLOR_CYAN);
        (void)snprintf(jobCacheElapsed, sizeof(jobCacheElapsed), "%s", elapsedText);
    }

    /* 6. Update PAUSE / RESUME button only when paused state toggles */
    if(jobDrawnPaused != jobRunPaused)
    {
        CUSTOM_DrawBitmap(168U, 224U, JOB_B_PAUSE_WIDTH, JOB_B_PAUSE_HEIGHT,
                          jobRunPaused ? JOB_B_RESUME_ADDR : JOB_B_PAUSE_ADDR);
        jobDrawnPaused = jobRunPaused;
    }
}

static void jobDrawRunning(void)
{
    char fname[32];
    jobDrawFrame(NULL);
    jobResetMonitorCache();
    CUSTOM_DrawBitmap(0U, JOB_PANEL_Y, JOB_P_JOB_MONITOR_WIDTH, JOB_P_JOB_MONITOR_HEIGHT,
                      JOB_P_JOB_MONITOR_ADDR);

    (void)snprintf(fname, sizeof(fname), "%.26s", jobSelectedName);
    jobDrawAlphaText(58U, 85U, fname, JOB_COLOR_WHITE, 2U);

    CUSTOM_DrawBitmap(168U, 224U, JOB_B_PAUSE_WIDTH, JOB_B_PAUSE_HEIGHT,
                      jobRunPaused ? JOB_B_RESUME_ADDR : JOB_B_PAUSE_ADDR);
    CUSTOM_DrawBitmap(324U, 224U, JOB_B_ABORT_WIDTH, JOB_B_ABORT_HEIGHT,
                      JOB_B_ABORT_ADDR);
    jobDrawnPaused = jobRunPaused;
    jobDrawRunningDynamic();
}

static void jobDrawAbortModal(void)
{
    char pctText[24];
    uint32_t percent = (jobTotalLines > 0U) ? ((jobRunLine * 100U) / jobTotalLines) : 0U;
    if(percent > 100U) percent = 100U;

    jobDrawRunning();
    CUSTOM_DrawBitmap(75U, 74U, JOB_P_ABORT_JOB_WIDTH, JOB_P_ABORT_JOB_HEIGHT,
                      JOB_P_ABORT_JOB_ADDR);
    (void)snprintf(pctText, sizeof(pctText), "%lu%% COMPLETE", (unsigned long)percent);
    jobDrawAlphaCentered(85U, 156U, 309U, 20U, pctText, JOB_COLOR_CYAN, 2U);
    CUSTOM_DrawBitmap(110U, 190U, JOB_B_NO_BLUE_WIDTH, JOB_B_NO_BLUE_HEIGHT,
                      JOB_B_NO_BLUE_ADDR);
    CUSTOM_DrawBitmap(245U, 190U, JOB_B_ABORT_MODAL_RED_WIDTH, JOB_B_ABORT_MODAL_RED_HEIGHT,
                      JOB_B_ABORT_MODAL_RED_ADDR);
}

static void jobDrawResult(void)
{
    char lineBuf[48];
    bool ok = (jobRunState == JOB_RUN_COMPLETE);

    jobDrawFrame("JOB RESULT");
    K40_GUI_FillRectColor(0U, JOB_PANEL_Y, 479U, 289U, UI_BACKGROUND_COLOR);

    K40_GUI_FillRectColor(6U, 48U, 473U, 72U, 0x0109U);
    K40_GUI_SetColor(0x1C95U);
    K40_GUI_DrawRect(6U, 48U, 473U, 72U);
    jobDrawAlphaText(16U, 53U, "JOB SUMMARY", JOB_COLOR_CYAN, 2U);
    jobDrawAlphaRight(466U, 55U, ok ? "DONE" : "STOPPED",
                      ok ? JOB_COLOR_GREEN : JOB_COLOR_LIGHT_RED, 1U);

    CUSTOM_DrawBitmap(24U, 80U, JOB_P_RESULT_OK_WIDTH, JOB_P_RESULT_OK_HEIGHT,
                      ok ? JOB_P_RESULT_OK_ADDR : JOB_P_RESULT_ERR_ADDR);

    (void)snprintf(lineBuf, sizeof(lineBuf), "LINES: %lu / %lu",
                   (unsigned long)jobRunLine, (unsigned long)jobTotalLines);
    jobDrawAlphaCentered(38U, 140U, 404U, 18U, lineBuf, JOB_COLOR_CYAN, 2U);

    (void)snprintf(lineBuf, sizeof(lineBuf), "TIME: %02lu:%02lu",
                   (unsigned long)(jobRunElapsedSeconds / 60U),
                   (unsigned long)(jobRunElapsedSeconds % 60U));
    jobDrawAlphaCentered(38U, 164U, 404U, 18U, lineBuf, JOB_COLOR_WHITE, 2U);

    (void)snprintf(lineBuf, sizeof(lineBuf), "%.30s", jobRunStatus);
    jobDrawAlphaCentered(38U, 190U, 404U, 16U, lineBuf, JOB_COLOR_SUB_BLUE, 1U);

    CUSTOM_DrawBitmap(20U, 230U, JOB_B_FILE_LIST_WIDTH, JOB_B_FILE_LIST_HEIGHT,
                      JOB_B_FILE_LIST_ADDR);
    CUSTOM_DrawBitmap(260U, 230U, JOB_B_MAIN_WIDTH, JOB_B_MAIN_HEIGHT,
                      JOB_B_MAIN_ADDR);
}

static bool jobStartPreflight(void)
{
    if(jobSelectedPath[0] == '\0'
       || (strncmp(jobSelectedPath, "SD:/", 4U) == 0 && !jobSdReady))
    {
        (void)snprintf(jobRunStatus, sizeof(jobRunStatus), "G-CODE FILE NOT READY");
        return false;
    }
    if(MaterialTestJob_IsActive())
    {
        (void)snprintf(jobRunStatus, sizeof(jobRunStatus), "MATERIAL TEST ACTIVE");
        return false;
    }
    if(!parseAckConnectionFresh(JOB_STATUS_MAX_AGE))
    {
        (void)snprintf(jobRunStatus, sizeof(jobRunStatus), "CONTROLLER OFFLINE");
        return false;
    }
    if(!parseAckStatusFresh(JOB_STATUS_MAX_AGE)
       || !parseAckMachineIdle(JOB_STATUS_MAX_AGE))
    {
        (void)snprintf(jobRunStatus, sizeof(jobRunStatus), "CONTROLLER NOT IDLE");
        return false;
    }
    if(GrblComm_IsBusy())
    {
        (void)snprintf(jobRunStatus, sizeof(jobRunStatus), "CONTROLLER BUSY");
        return false;
    }
    return true;
}

static void jobCloseRunFile(void)
{
    if(jobRunFileOpen)
    {
        jobReaderClose(&jobRunReader);
        jobRunFileOpen = false;
    }
}

static void jobStartRun(void)
{
    bool laserMode = false;
    if(!jobStartPreflight())
    {
        jobScene = JOB_SCENE_RESULT;
        jobRunState = JOB_RUN_FAILED;
        return;
    }
    if(!jobReaderOpen(&jobRunReader, jobSelectedPath))
    {
        (void)snprintf(jobRunStatus, sizeof(jobRunStatus), "CANNOT OPEN G-CODE FILE");
        jobRunState = JOB_RUN_FAILED;
        jobScene = JOB_SCENE_RESULT;
        return;
    }
    jobRunFileOpen = true;
    jobRunRequestPending = false;
    jobRunRequestId = 0U;
    jobRunLine = 0U;
    jobRunGcodeLine = 0U;
    parseAckInvalidateLineNumber();
    jobRunStartedAt = OS_GetTime();
    jobRunElapsedSeconds = 0U;
    jobRunPaused = false;
    jobRunCommandReady = false;
    jobCleanupStep = 0U;
    jobScene = JOB_SCENE_RUNNING;
    if(jobHasLaserCommands)
    {
        if(!parseAckGetLaserMode(&laserMode))
        {
            jobCloseRunFile();
            jobRunState = JOB_RUN_FAILED;
            (void)snprintf(jobRunStatus, sizeof(jobRunStatus), "GRBL $32 NOT READY");
            jobScene = JOB_SCENE_RESULT;
            return;
        }
        if(!laserMode)
        {
            jobCloseRunFile();
            jobRunState = JOB_RUN_FAILED;
            (void)snprintf(jobRunStatus, sizeof(jobRunStatus), "LASER MODE OFF ($32=1)");
            jobScene = JOB_SCENE_RESULT;
            return;
        }
        jobRunState = JOB_RUN_STREAM;
        (void)snprintf(jobRunStatus, sizeof(jobRunStatus), "JOB STARTED");
    }
    else
    {
        jobRunState = JOB_RUN_STREAM;
        (void)snprintf(jobRunStatus, sizeof(jobRunStatus), "JOB STARTED");
    }
}

static bool jobBuildPreviewFrameMove(char *out, size_t capacity, float dxMm, float dyMm)
{
    int32_t dxMilli = (int32_t)lroundf(dxMm * 1000.0f);
    int32_t dyMilli = (int32_t)lroundf(dyMm * 1000.0f);
    char part[24];
    uint32_t mag;

    if(dxMilli == 0 && dyMilli == 0)
        return false;

    (void)snprintf(out, capacity, "G0");
    if(dxMilli != 0)
    {
        mag = (dxMilli < 0) ? (uint32_t)(-(int64_t)dxMilli) : (uint32_t)dxMilli;
        (void)snprintf(part, sizeof(part), " X%s%lu.%03lu",
                       (dxMilli < 0) ? "-" : "",
                       (unsigned long)(mag / 1000U),
                       (unsigned long)(mag % 1000U));
        if(strlen(out) + strlen(part) >= capacity)
            return false;
        strcat(out, part);
    }
    if(dyMilli != 0)
    {
        mag = (dyMilli < 0) ? (uint32_t)(-(int64_t)dyMilli) : (uint32_t)dyMilli;
        (void)snprintf(part, sizeof(part), " Y%s%lu.%03lu",
                       (dyMilli < 0) ? "-" : "",
                       (unsigned long)(mag / 1000U),
                       (unsigned long)(mag % 1000U));
        if(strlen(out) + strlen(part) >= capacity)
            return false;
        strcat(out, part);
    }
    return true;
}

static bool jobNextPreviewFrameCommand(char *out, size_t capacity)
{
    float spanX = jobCutMaxX - jobCutMinX;
    float spanY = jobCutMaxY - jobCutMinY;

    while(jobFramingStep <= 11U)
    {
        uint8_t step = jobFramingStep++;
        switch(step)
        {
            case 0U: (void)snprintf(out, capacity, "M5"); return true;
            case 1U: (void)snprintf(out, capacity, "G21"); return true;
            case 2U: (void)snprintf(out, capacity, "G91"); return true;
            case 3U:
                if(jobBuildPreviewFrameMove(out, capacity, jobCutMinX, jobCutMinY)) return true;
                break;
            case 4U:
                if(jobBuildPreviewFrameMove(out, capacity, spanX, 0.0f)) return true;
                break;
            case 5U:
                if(jobBuildPreviewFrameMove(out, capacity, 0.0f, spanY)) return true;
                break;
            case 6U:
                if(jobBuildPreviewFrameMove(out, capacity, -spanX, 0.0f)) return true;
                break;
            case 7U:
                if(jobBuildPreviewFrameMove(out, capacity, 0.0f, -spanY)) return true;
                break;
            case 8U:
                if(jobBuildPreviewFrameMove(out, capacity, -jobCutMinX, -jobCutMinY)) return true;
                break;
            case 9U: (void)snprintf(out, capacity, "G90"); return true;
            case 10U: (void)snprintf(out, capacity, "M5"); return true;
            /* Match Material Test framing: M30 is the program-end barrier.
             * Its acknowledgement is issued after the queued frame moves
             * have completed, not merely accepted by the planner. */
            case 11U: (void)snprintf(out, capacity, "M30"); return true;
            default: break;
        }
    }
    return false;
}

static void jobDrawFrameCompletedPopup(void)
{
    /* Reuse the same native INFO artwork and visual treatment as Material Test. */
    CUSTOM_DrawBitmap(JOB_FRAME_POPUP_X, JOB_FRAME_POPUP_Y,
                      JOB_FRAME_POPUP_W, JOB_FRAME_POPUP_H, MT_INFO_PANEL_ADDR);
    K40_GUI_FillRectColor(108U, 174U, 371U, 202U, 0x02D9U);
    jobDrawAlphaCentered(108U, 178U, 264U, 16U,
                         "FRAME COMPLETED", JOB_COLOR_WHITE, 2U);
}

static void jobStopPreviewFrame(bool abortController)
{
    if(!jobFramingActive)
        return;

    if(abortController)
    {
        static const char *const safetySequence[] = {"M5", "$X"};
        GrblComm_SoftReset();
        (void)GrblComm_QueueSequence(safetySequence, 2U);
    }
    jobFramingActive = false;
    jobFramingRequestPending = false;
    jobFramingRequestId = 0U;
    jobFramingStep = 0U;
    jobFramingDashPhase = 0U;
    if(jobScene == JOB_SCENE_PREVIEW)
    {
        jobDrawPreviewButtons();
        jobDrawPreviewPerimeter(false, 0U);
        if(!abortController)
        {
            jobFramePopupVisible = true;
            jobFramePopupStartedAt = OS_GetTime();
            jobDrawFrameCompletedPopup();
        }
    }
}

static void jobStartPreviewFrame(void)
{
    if(jobFramingActive || !jobPreviewValid || jobPreviewSegmentCount == 0U
       || MaterialTestJob_IsActive() || GrblComm_IsBusy()
       || !parseAckConnectionFresh(JOB_STATUS_MAX_AGE)
       || !parseAckStatusFresh(JOB_STATUS_MAX_AGE)
       || !parseAckMachineIdle(JOB_STATUS_MAX_AGE))
        return;

    jobFramePopupVisible = false;
    jobFramingActive = true;
    jobFramingRequestPending = false;
    jobFramingRequestId = 0U;
    jobFramingStep = 0U;
    jobFramingDashPhase = 0U;
    jobFramingLastAnimTick = OS_GetTime();
    jobDrawPreviewButtons();
    jobDrawPreviewPerimeter(true, jobFramingDashPhase);
}

static void jobPreviewFrameTask(void)
{
    char cmd[GRBL_COMM_COMMAND_MAX];

    if(!jobFramingActive)
        return;

    if(jobFramingRequestPending)
    {
        GCM_RESULT result;
        if(!GrblComm_GetRequestResult(jobFramingRequestId, &result))
        {
            jobStopPreviewFrame(true);
            return;
        }
        if(result == GCM_RESULT_PENDING)
            return;

        jobFramingRequestPending = false;
        jobFramingRequestId = 0U;
        if(result != GCM_RESULT_OK && result != GCM_RESULT_LATE_RESPONSE)
        {
            jobStopPreviewFrame(true);
            return;
        }
    }

    if(!jobNextPreviewFrameCommand(cmd, sizeof(cmd)))
    {
        jobStopPreviewFrame(false);
        return;
    }

    if(GrblComm_SubmitLine(cmd, &jobFramingRequestId))
        jobFramingRequestPending = true;
    else
        jobStopPreviewFrame(true);
}

static void jobAbortController(void)
{
    /* Begin the abort sequence: M5 (best effort) -> soft reset -> wait
     * reconnect -> $X (retry) -> final M5. The scene stays on RUNNING
     * (with an ABORTING banner) until jobAbortTask() step 7 transitions
     * to JOB_SCENE_RESULT with the real controller state. */
    jobCloseRunFile();
    jobRunRequestPending = false;
    jobRunRequestId = 0U;
    jobRunCommandReady = false;
    jobAbortRequestPending = false;
    jobAbortRequestId = 0U;
    jobAbortUnlockRetries = 0U;
    jobAbortStep = 0U;
    jobAbortStamp = OS_GetTime();
    jobRunState = JOB_RUN_ABORT;
    (void)snprintf(jobAbortFinalStatus, sizeof(jobAbortFinalStatus),
                   "LASER OFF / CONTROLLER RESET");
    (void)snprintf(jobRunStatus, sizeof(jobRunStatus), "ABORTING - STOPPING");
    jobSceneDirty = true;
}

static bool jobNextCommand(char *out, size_t capacity)
{
    char line[JOB_LINE_MAX];
    int result;
    if(!jobRunFileOpen || out == NULL || capacity == 0U) return false;
    for(;;)
    {
        result = jobReaderLine(&jobRunReader, line, sizeof(line));
        if(result <= 0)
        {
            if(result < 0)
                (void)snprintf(jobRunStatus, sizeof(jobRunStatus), "FILE READ / LINE TOO LONG");
            return false;
        }
        jobStripComments(line);
        if(line[0] == '\0' || line[0] == '%') continue;
        /* Replace an optional source-file N word with our fresh JOB sequence. */
        {
            char *p = line;
            char *digits;
            while(*p == ' ' || *p == '\t') p++;
            if(*p == 'N' || *p == 'n')
            {
                digits = p + 1;
                while(*digits >= '0' && *digits <= '9') digits++;
                if(digits > p + 1 && (*digits == ' ' || *digits == '\t'))
                {
                    while(*digits == ' ' || *digits == '\t') digits++;
                    memmove(line, digits, strlen(digits) + 1U);
                }
            }
        }
        if(line[0] == '\0' || line[0] == '%') continue;
        if(strlen(line) >= capacity || strlen(line) >= GRBL_COMM_COMMAND_MAX)
        {
            (void)snprintf(jobRunStatus, sizeof(jobRunStatus), "G-CODE LINE TOO LONG");
            return false;
        }
        (void)snprintf(out, capacity, "%s", line);
        return true;
    }
}

static void jobPreflightFailure(const char *reason)
{
    jobCloseRunFile();
    jobRunRequestPending = false;
    jobRunRequestId = 0U;
    jobRunCommandReady = false;
    jobRunState = JOB_RUN_FAILED;
    (void)snprintf(jobRunStatus, sizeof(jobRunStatus), "%s", reason);
    jobScene = JOB_SCENE_RESULT;
}

static void jobRunFailure(const char *reason)
{
    /* Same abort sequence as the user-triggered abort, but the final
     * status text records the original failure reason. */
    jobCloseRunFile();
    jobRunRequestPending = false;
    jobRunRequestId = 0U;
    jobRunCommandReady = false;
    jobAbortRequestPending = false;
    jobAbortRequestId = 0U;
    jobAbortUnlockRetries = 0U;
    jobAbortStep = 0U;
    jobAbortStamp = OS_GetTime();
    jobRunState = JOB_RUN_ABORT;
    (void)snprintf(jobAbortFinalStatus, sizeof(jobAbortFinalStatus),
                   "%.40s", (reason != NULL) ? reason : "JOB FAILED");
    (void)snprintf(jobRunStatus, sizeof(jobRunStatus), "%s",
                   (reason != NULL) ? reason : "JOB FAILED");
    jobSceneDirty = true;
}

static void jobAbortTask(void)
{
    const uint32_t now = OS_GetTime();

    switch(jobAbortStep)
    {
        case 0:
        {
            GCM_REQUEST_ID id;
            if(GrblComm_SubmitLine("M5", &id))
            {
                jobAbortRequestId = id;
                jobAbortRequestPending = true;
                jobAbortStamp = now;
                jobAbortStep = 1;
            }
            else
            {
                jobAbortStep = 2;
            }
            break;
        }

        case 1:
            if(jobAbortRequestPending)
            {
                GCM_RESULT result;
                if(GrblComm_GetRequestResult(jobAbortRequestId, &result))
                {
                    if(result == GCM_RESULT_PENDING)
                    {
                        if((uint32_t)(now - jobAbortStamp)
                           < JOB_ABORT_UNLOCK_TIMEOUT_TICKS)
                            break;
                    }
                }
                jobAbortRequestPending = false;
            }
            jobAbortStep = 2;
            /* fall through */

        case 2:
            GrblComm_SoftReset();
            jobAbortStamp = now;
            jobAbortStep = 3;
            break;

        case 3:
            if(parseAckConnectionFresh(JOB_STATUS_MAX_AGE)
               && parseAckStatusFresh(JOB_STATUS_MAX_AGE))
            {
                jobAbortStamp = now;
                jobAbortStep = 4;
            }
            else if((uint32_t)(now - jobAbortStamp)
                    >= JOB_ABORT_RESET_TIMEOUT_TICKS)
            {
                jobAbortStep = 7;
            }
            break;

        case 4:
            if(parseAckMachineIdle(JOB_STATUS_MAX_AGE))
            {
                jobAbortStep = 6;
                break;
            }
            if(strcmp(parseAckMachineState(), "Alarm") == 0)
            {
                jobAbortStep = 5;
                jobAbortUnlockRetries = 0U;
                jobAbortRequestPending = false;
            }
            else if((uint32_t)(now - jobAbortStamp)
                    >= JOB_ABORT_RESET_TIMEOUT_TICKS)
            {
                jobAbortStep = 7;
            }
            break;

        case 5:
            if(!jobAbortRequestPending)
            {
                if(jobAbortUnlockRetries >= JOB_ABORT_UNLOCK_RETRIES)
                {
                    jobAbortStep = 7;
                    break;
                }
                {
                    GCM_REQUEST_ID id;
                    if(GrblComm_SubmitLine("$X", &id))
                    {
                        jobAbortRequestId = id;
                        jobAbortRequestPending = true;
                        jobAbortUnlockRetries++;
                        jobAbortStamp = now;
                    }
                    else
                    {
                        jobAbortStep = 7;
                    }
                }
                break;
            }
            {
                GCM_RESULT result;
                if(GrblComm_GetRequestResult(jobAbortRequestId, &result))
                {
                    if(result == GCM_RESULT_PENDING)
                    {
                        if((uint32_t)(now - jobAbortStamp)
                           < JOB_ABORT_UNLOCK_TIMEOUT_TICKS)
                            break;
                        jobAbortRequestPending = false;
                        break;
                    }
                    jobAbortRequestPending = false;
                    if(result == GCM_RESULT_OK
                       || result == GCM_RESULT_LATE_RESPONSE)
                    {
                        jobAbortStep = 6;
                    }
                }
            }
            break;

        case 6:
            if(!jobAbortRequestPending)
            {
                GCM_REQUEST_ID id;
                if(GrblComm_SubmitLine("M5", &id))
                {
                    jobAbortRequestId = id;
                    jobAbortRequestPending = true;
                    jobAbortStamp = now;
                }
                else
                {
                    jobAbortStep = 7;
                }
                break;
            }
            {
                GCM_RESULT result;
                if(GrblComm_GetRequestResult(jobAbortRequestId, &result))
                {
                    if(result == GCM_RESULT_PENDING)
                    {
                        if((uint32_t)(now - jobAbortStamp)
                           < JOB_ABORT_FINAL_M5_TIMEOUT_TICKS)
                            break;
                    }
                    jobAbortRequestPending = false;
                }
                jobAbortStep = 7;
            }
            break;

        case 7:
            if(jobAbortRequestPending)
                break;
            jobRunState = JOB_RUN_ABORTED;
            if(jobAbortUnlockRetries >= JOB_ABORT_UNLOCK_RETRIES
               && parseAckConnectionFresh(JOB_STATUS_MAX_AGE)
               && parseAckStatusFresh(JOB_STATUS_MAX_AGE)
               && !parseAckMachineIdle(JOB_STATUS_MAX_AGE)
               && strcmp(parseAckMachineState(), "Alarm") == 0)
            {
                (void)snprintf(jobRunStatus, sizeof(jobRunStatus),
                               "ABORTED / UNLOCK FAILED");
            }
            else
            {
                (void)snprintf(jobRunStatus, sizeof(jobRunStatus),
                               "%s", jobAbortFinalStatus);
            }
            jobScene = JOB_SCENE_RESULT;
            jobSceneDirty = true;
            break;

        default:
            jobRunState = JOB_RUN_ABORTED;
            jobScene = JOB_SCENE_RESULT;
            jobSceneDirty = true;
            break;
    }
}

/* Number JOB commands exactly like Material Test. The sequence advances only
 * after GrblComm accepts the command, so retries reuse the same N number. */
static bool jobSubmitNumberedCommand(const char *line)
{
    char numbered[GRBL_COMM_COMMAND_MAX];
    uint32_t nextLine;
    int length;

    if(line == NULL || line[0] == '\0' || jobRunGcodeLine >= 999999U)
        return false;

    nextLine = jobRunGcodeLine + 1U;
    length = snprintf(numbered, sizeof(numbered), "N%lu %s",
                      (unsigned long)nextLine, line);
    if(length < 0 || (size_t)length >= sizeof(numbered))
        return false;

    if(!GrblComm_SubmitLine(numbered, &jobRunRequestId))
        return false;

    jobRunGcodeLine = nextLine;
    jobRunRequestPending = true;
    return true;
}

/* Check the exact next N-line representation before attempting a submit. */
static bool jobNumberedCommandFits(const char *line)
{
    char numbered[GRBL_COMM_COMMAND_MAX];
    int length;

    if(line == NULL || line[0] == '\0' || jobRunGcodeLine >= 999999U)
        return false;
    length = snprintf(numbered, sizeof(numbered), "N%lu %s",
                      (unsigned long)(jobRunGcodeLine + 1U), line);
    return (length >= 0 && (size_t)length < sizeof(numbered));
}

/* The FluidNC status field Ln, not the TFT ACK count, drives JOB progress. */
static void jobUpdateControllerLine(void)
{
    uint32_t reportedLine;

    if(parseAckGetLineNumber(JOB_STATUS_MAX_AGE, &reportedLine)
       && reportedLine >= jobRunLine
       && reportedLine <= jobRunGcodeLine)
        jobRunLine = reportedLine;
}

static void jobRunTask(void)
{
    GCM_RESULT result;
    char command[GRBL_COMM_COMMAND_MAX];
    int readResult;

    if(jobRunState == JOB_RUN_ABORT)
    {
        jobAbortTask();
        return;
    }

    if(jobRunState == JOB_RUN_STREAM
       || jobRunState == JOB_RUN_CLEAN_M5
       || jobRunState == JOB_RUN_CLEAN_G90)
        jobUpdateControllerLine();

    if(jobRunState == JOB_RUN_STREAM)
    {
        jobRunElapsedSeconds = (OS_GetTime() - jobRunStartedAt) / 100U;
        if(jobRunPaused) return;

        if(jobRunRequestPending)
        {
            if(!GrblComm_GetRequestResult(jobRunRequestId, &result))
            {
                jobRunFailure("G-CODE ACK LOST");
                return;
            }
            if(result == GCM_RESULT_PENDING) return;
            jobRunRequestPending = false;
            jobRunRequestId = 0U;
            if(result != GCM_RESULT_OK && result != GCM_RESULT_LATE_RESPONSE)
            {
                if(result == GCM_RESULT_CONTROLLER_ERROR)
                    jobRunFailure("CONTROLLER G-CODE ERROR");
                else if(result == GCM_RESULT_ALARM)
                    jobRunFailure("CONTROLLER ALARM");
                else if(result == GCM_RESULT_ACK_TIMEOUT)
                    jobRunFailure("G-CODE ACK TIMEOUT");
                else if(result == GCM_RESULT_SESSION_LOST)
                    jobRunFailure("CONTROLLER SESSION LOST");
                else
                    jobRunFailure("G-CODE SEND FAILED");
                return;
            }
        }

        if(!jobRunCommandReady)
        {
            readResult = jobNextCommand(command, sizeof(command)) ? 1 : 0;
            if(readResult != 0)
            {
                (void)snprintf(jobRunCurrentCommand, sizeof(jobRunCurrentCommand), "%s", command);
                jobRunCommandReady = true;
            }
        }
        else
        {
            (void)snprintf(command, sizeof(command), "%s", jobRunCurrentCommand);
            readResult = 1;
        }
        if(readResult == 0)
        {
            if(strncmp(jobRunStatus, "FILE READ", 9U) == 0
               || strcmp(jobRunStatus, "G-CODE LINE TOO LONG") == 0)
            {
                jobRunFailure(jobRunStatus);
                return;
            }
            jobRunState = JOB_RUN_CLEAN_M5;
            (void)snprintf(jobRunStatus, sizeof(jobRunStatus), "FINALIZING - LASER OFF");
            return;
        }
        if(!jobNumberedCommandFits(command))
        {
            jobRunFailure("NUMBERED G-CODE LINE TOO LONG");
            return;
        }
        if(!jobSubmitNumberedCommand(command))
        {
            if(jobRunGcodeLine >= 999999U)
                jobRunFailure("G-CODE LINE COUNT LIMIT");
            else if(!parseAckConnectionFresh(JOB_STATUS_MAX_AGE))
                jobRunFailure("CONTROLLER CONNECTION LOST");
            else if(!GrblComm_IsBusy())
                jobRunFailure("G-CODE LINE REJECTED");
            return;
        }
        jobRunCommandReady = false;
        return;
    }

    if(jobRunState == JOB_RUN_CLEAN_M5)
    {
        if(jobRunRequestPending)
        {
            if(!GrblComm_GetRequestResult(jobRunRequestId, &result))
            {
                jobRunFailure("FINAL M5 ACK LOST");
                return;
            }
            if(result == GCM_RESULT_PENDING) return;
            jobRunRequestPending = false;
            if(result != GCM_RESULT_OK && result != GCM_RESULT_LATE_RESPONSE)
            {
                jobRunFailure("FINAL M5 FAILED");
                return;
            }
            jobCleanupStep = 1U;
        }
        if(jobCleanupStep == 0U)
        {
            if(!jobSubmitNumberedCommand("M5"))
            {
                if(jobRunGcodeLine >= 999999U)
                    jobRunFailure("G-CODE LINE COUNT LIMIT");
                else if(!parseAckConnectionFresh(JOB_STATUS_MAX_AGE))
                    jobRunFailure("FINAL M5 CONNECTION LOST");
                else if(!GrblComm_IsBusy())
                    jobRunFailure("FINAL M5 REJECTED");
            }
            return;
        }
        jobRunState = JOB_RUN_CLEAN_G90;
        return;
    }

    if(jobRunState == JOB_RUN_CLEAN_G90)
    {
        if(jobRunRequestPending)
        {
            if(!GrblComm_GetRequestResult(jobRunRequestId, &result))
            {
                jobRunFailure("FINAL G90 ACK LOST");
                return;
            }
            if(result == GCM_RESULT_PENDING) return;
            jobRunRequestPending = false;
            if(result != GCM_RESULT_OK && result != GCM_RESULT_LATE_RESPONSE)
            {
                jobRunFailure("FINAL G90 FAILED");
                return;
            }
            jobCloseRunFile();
            /* Final G90 ACK confirms the complete numbered stream. */
            jobRunLine = jobTotalLines;
            jobRunState = JOB_RUN_COMPLETE;
            (void)snprintf(jobRunStatus, sizeof(jobRunStatus), "FILE SENT SUCCESSFULLY");
            jobScene = JOB_SCENE_RESULT;
            return;
        }
        if(!jobSubmitNumberedCommand("G90"))
        {
            if(jobRunGcodeLine >= 999999U)
                jobRunFailure("G-CODE LINE COUNT LIMIT");
            else if(!parseAckConnectionFresh(JOB_STATUS_MAX_AGE))
                jobRunFailure("FINAL G90 CONNECTION LOST");
            else if(!GrblComm_IsBusy())
                jobRunFailure("FINAL G90 REJECTED");
        }
    }
}

static void jobHandleBrowserKey(uint16_t key)
{
    char selected[JOB_PATH_MAX];
    switch(key)
    {
        case 0: case 1: case 2: case 3: case 4: case 5:
            if(key >= jobEntryCount) break;
            if(jobEntries[key].isDirectory)
                jobOpenDirectory(jobEntries[key].name);
            else if(jobBuildPath(selected, sizeof(selected), jobDirectory,
                                 jobEntries[key].name))
            {
                jobUiError = false;
                (void)snprintf(jobSelectedPath, sizeof(jobSelectedPath), "%s", selected);
                (void)snprintf(jobSelectedName, sizeof(jobSelectedName), "%s", jobEntries[key].name);
                if(jobAnalyzeFile())
                {
                    jobScene = JOB_SCENE_PREVIEW;
                    (void)snprintf(jobUiMessage, sizeof(jobUiMessage), "G-CODE PREVIEW READY");
                }
                else
                {
                    (void)snprintf(jobUiMessage, sizeof(jobUiMessage), "FILE READ / PREVIEW ERROR");
                    jobUiError = true;
                }
                jobSceneDirty = true;
            }
            else
            {
                (void)snprintf(jobUiMessage, sizeof(jobUiMessage), "FILE PATH TOO LONG");
                jobUiError = true;
                jobSceneDirty = true;
            }
            break;
        case 6: /* UP: parent folder */
            jobParentDirectory();
            break;
        case 7: /* PREV */
            if(jobHasPreviousPage)
            {
                jobPageOffset = (jobPageOffset >= JOB_VISIBLE_ITEMS)
                              ? jobPageOffset - JOB_VISIBLE_ITEMS : 0U;
                jobLoadDirectoryPage();
            }
            break;
        case 8: /* NEXT */
            if(jobHasNextPage)
            {
                jobPageOffset += JOB_VISIBLE_ITEMS;
                jobLoadDirectoryPage();
            }
            break;
        case 9: /* BACK (rightmost) */
            infoMenu.cur--;
            break;
        case 10: /* SETUP */
            infoMenu.menu[++infoMenu.cur] = menuSettings;
            break;
        default: break;
    }
}

void menuJob(void)
{
    uint16_t key;
    uint32_t lastRefresh = 0U;
    uint32_t lastStatusRefresh = 0U;
    TSC_ReDrawTouchItem = jobTouchRedraw;
    if(!jobInitialized)
    {
        jobScene = JOB_SCENE_BROWSER;
        (void)snprintf(jobDirectory, sizeof(jobDirectory), "ROOT:/");
        jobPageOffset = 0U;
        jobSelectedPath[0] = '\0';
        jobSelectedName[0] = '\0';
        jobSdReady = mountSDCard();
        jobRunState = JOB_RUN_IDLE;
        jobInitialized = true;
        jobLoadDirectoryPage();
    }
    jobSceneDirty = true;

    while(infoMenu.menu[infoMenu.cur] == menuJob)
    {
        if(jobScene == JOB_SCENE_BROWSER)
        {
            key = KEY_GetValue((uint8_t)(sizeof(jobBrowserTouch) / sizeof(jobBrowserTouch[0])),
                               jobBrowserTouch);
            if(key != IDLE_TOUCH) jobHandleBrowserKey(key);
        }
        else if(jobScene == JOB_SCENE_PREVIEW)
        {
            /* While the frame sequence owns the controller, ignore every
             * preview touch. The animation/task continue until M30 confirms
             * the end of the complete motion sequence. */
            key = (jobFramePopupVisible || jobFramingActive) ? IDLE_TOUCH
                : KEY_GetValue((uint8_t)(sizeof(jobPreviewTouch) / sizeof(jobPreviewTouch[0])),
                               jobPreviewTouch);
            if(key == 0U)
            {
                if(jobFramingActive) jobStopPreviewFrame(true);
                else jobStartPreviewFrame();
            }
            else if(key == 1U)
            {
                if(jobFramingActive) jobStopPreviewFrame(true);
                jobFramePopupVisible = false;
                jobScene = JOB_SCENE_BROWSER;
            }
            else if(key == 2U)
            {
                if(jobPreviewValid && !jobFramingActive)
                    jobScene = JOB_SCENE_CONFIRM;
            }
            else if(key == 3U)
            {
                if(jobFramingActive) jobStopPreviewFrame(true);
                infoMenu.menu[++infoMenu.cur] = menuSettings;
            }
        }
        else if(jobScene == JOB_SCENE_CONFIRM)
        {
            key = KEY_GetValue((uint8_t)(sizeof(jobConfirmTouch) / sizeof(jobConfirmTouch[0])),
                               jobConfirmTouch);
            if(key == 0U) jobScene = JOB_SCENE_PREVIEW;
            else if(key == 1U) jobStartRun();
            else if(key == 2U) infoMenu.menu[++infoMenu.cur] = menuSettings;
        }
        else if(jobScene == JOB_SCENE_RUNNING)
        {
            key = KEY_GetValue((uint8_t)(sizeof(jobRunningTouch) / sizeof(jobRunningTouch[0])),
                               jobRunningTouch);
            if(jobRunState == JOB_RUN_ABORT)
            {
                /* Abort recovery sequence owns the controller until complete. */
            }
            else if(key == 0U && jobRunState == JOB_RUN_STREAM)
            {
                if(!jobRunPaused)
                {
                    if(GrblComm_SendRealtime((uint8_t)'!'))
                    {
                        jobRunPaused = true;
                        (void)snprintf(jobRunStatus, sizeof(jobRunStatus), "FEED HOLD REQUESTED");
                    }
                }
                else if(GrblComm_SendRealtime((uint8_t)'~'))
                {
                    jobRunPaused = false;
                    (void)snprintf(jobRunStatus, sizeof(jobRunStatus), "JOB RESUMED");
                }
            }
            else if(key == 1U) { jobScene = JOB_SCENE_ABORT; jobSceneDirty = true; }
        }
        else if(jobScene == JOB_SCENE_ABORT)
        {
            key = KEY_GetValue((uint8_t)(sizeof(jobAbortTouch) / sizeof(jobAbortTouch[0])),
                               jobAbortTouch);
            if(key == 0U) jobScene = JOB_SCENE_RUNNING;
            else if(key == 1U) jobAbortController();
        }
        else if(jobScene == JOB_SCENE_RESULT)
        {
            key = KEY_GetValue((uint8_t)(sizeof(jobResultTouch) / sizeof(jobResultTouch[0])),
                               jobResultTouch);
            if(key == 0U)
            {
                jobScene = JOB_SCENE_BROWSER;
                jobRunState = JOB_RUN_IDLE;
                jobRunStatus[0] = '\0';
                jobPageOffset = 0U;
                jobLoadDirectoryPage();
            }
            else if(key == 1U) infoMenu.cur--;
            else if(key == 2U) infoMenu.menu[++infoMenu.cur] = menuSettings;
        }

        loopProcess();
        if(jobScene == JOB_SCENE_PREVIEW && jobFramePopupVisible
           && (uint32_t)(OS_GetTime() - jobFramePopupStartedAt) >= JOB_FRAME_POPUP_TICKS)
        {
            jobFramePopupVisible = false;
            jobSceneDirty = true; /* redraw preview and restore the touch targets */
        }
        if(jobScene == JOB_SCENE_PREVIEW && jobFramingActive)
            jobPreviewFrameTask();
        else if(jobScene == JOB_SCENE_RUNNING || jobRunState == JOB_RUN_ABORT)
            jobRunTask();
        if((uint32_t)(OS_GetTime() - lastStatusRefresh) >= 100U)
        {
            MAINPAGE_DrawStatus(false, 0U);
            lastStatusRefresh = OS_GetTime();
        }

        if((jobSceneDirty || jobDrawnScene != jobScene)
           && !(jobScene == JOB_SCENE_PREVIEW && jobFramePopupVisible))
        {
            if(jobScene == JOB_SCENE_BROWSER) jobDrawBrowser();
            else if(jobScene == JOB_SCENE_PREVIEW) jobDrawPreview();
            else if(jobScene == JOB_SCENE_CONFIRM) jobDrawConfirm();
            else if(jobScene == JOB_SCENE_RUNNING) jobDrawRunning();
            else if(jobScene == JOB_SCENE_ABORT) jobDrawAbortModal();
            else if(jobScene == JOB_SCENE_RESULT) jobDrawResult();
            jobDrawnScene = jobScene;
            jobSceneDirty = false;
            lastRefresh = OS_GetTime();
            jobLastDynamicDraw = lastRefresh;
        }
        else if(jobScene == JOB_SCENE_PREVIEW && jobFramingActive
                && (uint32_t)(OS_GetTime() - jobFramingLastAnimTick) >= JOB_REFRESH_TICKS)
        {
            jobFramingDashPhase = (uint8_t)((jobFramingDashPhase + 3U)
                % (JOB_PERIM_DASH_LEN + JOB_PERIM_DASH_GAP));
            jobDrawPreviewPerimeter(true, jobFramingDashPhase);
            jobFramingLastAnimTick = OS_GetTime();
        }
        else if(jobScene == JOB_SCENE_RUNNING
                && (uint32_t)(OS_GetTime() - jobLastDynamicDraw) >= JOB_REFRESH_TICKS)
        {
            jobDrawRunningDynamic();
            jobLastDynamicDraw = OS_GetTime();
        }
    }

    if(infoMenu.menu[infoMenu.cur] != menuSettings)
    {
        jobCloseRunFile();
        jobInitialized = false;
        jobDrawnScene = 0xFFU;
    }
}
