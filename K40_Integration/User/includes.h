
#ifndef _INCLUDES_H_
#define _INCLUDES_H_

#include <stdio.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include "my_misc.h"

#include "k40_mks_compat.h"
#include "Configuration.h"
#include "os_timer.h"
#include "delay.h"

#include "boot.h"

/* K40/MKS FSMC compatibility header; the middleware also has LCD.h. */
#include "Hal/lcd.h"
#include "API/UI/GUI.h"
#include "UIStrings.h"

#include "usart_mks_f4.h"
#include "Hal/w25qxx.h"
#include "mks_touch_adapter.h"

#include "ui_draw.h"
#include "touch_process.h"
#include "GrblComm.h"
#include "coordinate.h"
#include "ff.h"
#include "myfatfs.h"
#include "flashStore.h"
#include "JobFlashStore.h"
#include "parseACK.h"
#include "serialLog.h"

// Menu
#include "menu.h"
#include "MainPage.h"
#include "Job.h"
#include "Origin.h"
#include "Focus.h"
#include "FocusAssets.h"
#include "SceneAssets.h"
#include "Laser.h"
#include "AirFume.h"
#include "MaterialTest.h"
#include "MaterialParameters.h"

#include "ExitButton.h"
#include "Move.h"
#include "Home.h"
#include "Settings.h"



// ---------------------------------------------------------
// External W25Qxx SPI Flash address map
// ---------------------------------------------------------

#define SPI_FLASH_CAPACITY_BYTES 0x800000UL  /* W25Q64: 8 MiB */
#define LOGO_ADDR               0x0

/*
 * K40 shared status resources. Scene backgrounds are now painted in code
 * and scene-specific BMP components use SceneAssets.h.
 */

#define MAINPAGE_CONN_BASE      0x4B0000
#define MAINPAGE_CONN_STRIDE    0x4000
#define MAINPAGE_CONN_ADDR(i)   (MAINPAGE_CONN_BASE + ((u32)(i) * MAINPAGE_CONN_STRIDE))

#define MAINPAGE_BAR_BASE       0x4C0000
#define MAINPAGE_BAR_STRIDE     0x5000
#define MAINPAGE_BAR_ADDR(i)    (MAINPAGE_BAR_BASE + ((u32)(i) * MAINPAGE_BAR_STRIDE))


// ---------------------------------------------------------
// K40 JOG resources
// ---------------------------------------------------------

/* K40 AIR / EXHAUST state-dependent controls. */
#define AIRFUME_ASSET_BASE                   0x538000U
#define AIRFUME_ASSET_STRIDE                 0x0000A000U
#define AIRFUME_AIR_OFF_ADDR                (AIRFUME_ASSET_BASE + 0U * AIRFUME_ASSET_STRIDE)
#define AIRFUME_AIR_ON_ADDR                 (AIRFUME_ASSET_BASE + 1U * AIRFUME_ASSET_STRIDE)
#define AIRFUME_EXHAUST_OFF_ADDR            (AIRFUME_ASSET_BASE + 2U * AIRFUME_ASSET_STRIDE)
#define AIRFUME_EXHAUST_ON_ADDR             (AIRFUME_ASSET_BASE + 3U * AIRFUME_ASSET_STRIDE)
#define AIRFUME_STOP_OFF_ADDR               (AIRFUME_ASSET_BASE + 4U * AIRFUME_ASSET_STRIDE)
#define AIRFUME_STOP_ON_ADDR                (AIRFUME_ASSET_BASE + 5U * AIRFUME_ASSET_STRIDE)

/* TEST LASER state graphics. All slots are sector-aligned. */
#define TESTLASER_BUTTON_BASE               0x0EB000U
#define TESTLASER_BUTTON_STRIDE             0x00002000U
#define TESTLASER_POWER_5_OFF_ADDR          (TESTLASER_BUTTON_BASE + 0U * TESTLASER_BUTTON_STRIDE)
#define TESTLASER_POWER_5_ON_ADDR           (TESTLASER_BUTTON_BASE + 1U * TESTLASER_BUTTON_STRIDE)
#define TESTLASER_POWER_10_OFF_ADDR         (TESTLASER_BUTTON_BASE + 2U * TESTLASER_BUTTON_STRIDE)
#define TESTLASER_POWER_10_ON_ADDR          (TESTLASER_BUTTON_BASE + 3U * TESTLASER_BUTTON_STRIDE)
#define TESTLASER_POWER_15_OFF_ADDR         (TESTLASER_BUTTON_BASE + 4U * TESTLASER_BUTTON_STRIDE)
#define TESTLASER_POWER_15_ON_ADDR          (TESTLASER_BUTTON_BASE + 5U * TESTLASER_BUTTON_STRIDE)
#define TESTLASER_TIME_01_OFF_ADDR          (TESTLASER_BUTTON_BASE + 6U * TESTLASER_BUTTON_STRIDE)
#define TESTLASER_TIME_01_ON_ADDR           (TESTLASER_BUTTON_BASE + 7U * TESTLASER_BUTTON_STRIDE)
#define TESTLASER_TIME_05_OFF_ADDR          (TESTLASER_BUTTON_BASE + 8U * TESTLASER_BUTTON_STRIDE)
#define TESTLASER_TIME_05_ON_ADDR           (TESTLASER_BUTTON_BASE + 9U * TESTLASER_BUTTON_STRIDE)
#define TESTLASER_TIME_10_OFF_ADDR          (TESTLASER_BUTTON_BASE + 10U * TESTLASER_BUTTON_STRIDE)
#define TESTLASER_TIME_10_ON_ADDR           (TESTLASER_BUTTON_BASE + 11U * TESTLASER_BUTTON_STRIDE)
#define TESTLASER_FIRE_BASE                 0x10B000U
#define TESTLASER_FIRE_STRIDE               0x0000B000U
#define TESTLASER_FIRE_OFF_ADDR             (TESTLASER_FIRE_BASE + 0U * TESTLASER_FIRE_STRIDE)
#define TESTLASER_FIRE_ON_ADDR              (TESTLASER_FIRE_BASE + 1U * TESTLASER_FIRE_STRIDE)
#define TESTLASER_FIRE_RED_ADDR             (TESTLASER_FIRE_BASE + 2U * TESTLASER_FIRE_STRIDE)

/* Dynamic JOG controls. */
#define JOG_ADDR_BUTTON_STEP_001            0x57C000U
#define JOG_ADDR_BUTTON_STEP_001_SELECTED    0x57E000U

#define JOG_ADDR_BUTTON_STEP_01             0x580000U
#define JOG_ADDR_BUTTON_STEP_01_SELECTED    0x582000U

#define JOG_ADDR_BUTTON_STEP_1              0x584000U
#define JOG_ADDR_BUTTON_STEP_1_SELECTED     0x586000U

#define JOG_ADDR_BUTTON_CONTINUOUS_OFF       0x588000U
#define JOG_ADDR_BUTTON_CONTINUOUS_ON       0x58B000U

#define JOG_ADDR_BUTTON_EXIT_BLUE          0x58E000U
#define JOG_ADDR_BUTTON_EXIT_YELLOW        0x592000U
#define JOG_ADDR_BUTTON_EXIT_DISABLED      0x60A000U

/* Six JOG arrows: OFF/ON pairs, 0x2000-byte slots in the retained
 * JOG-control region (0x5E1000..0x5F9000). */
#define JOG_ARROW_ASSET_BASE                0x5E1000U
#define JOG_ARROW_ASSET_STRIDE              0x00002000U
#define JOG_ADDR_XMINUS_OFF                 (JOG_ARROW_ASSET_BASE + 0U  * JOG_ARROW_ASSET_STRIDE)
#define JOG_ADDR_XMINUS_ON                  (JOG_ARROW_ASSET_BASE + 1U  * JOG_ARROW_ASSET_STRIDE)
#define JOG_ADDR_XPLUS_OFF                  (JOG_ARROW_ASSET_BASE + 2U  * JOG_ARROW_ASSET_STRIDE)
#define JOG_ADDR_XPLUS_ON                   (JOG_ARROW_ASSET_BASE + 3U  * JOG_ARROW_ASSET_STRIDE)
#define JOG_ADDR_YMINUS_OFF                 (JOG_ARROW_ASSET_BASE + 4U  * JOG_ARROW_ASSET_STRIDE)
#define JOG_ADDR_YMINUS_ON                  (JOG_ARROW_ASSET_BASE + 5U  * JOG_ARROW_ASSET_STRIDE)
#define JOG_ADDR_YPLUS_OFF                  (JOG_ARROW_ASSET_BASE + 6U  * JOG_ARROW_ASSET_STRIDE)
#define JOG_ADDR_YPLUS_ON                   (JOG_ARROW_ASSET_BASE + 7U  * JOG_ARROW_ASSET_STRIDE)
#define JOG_ADDR_ZMINUS_OFF                 (JOG_ARROW_ASSET_BASE + 8U  * JOG_ARROW_ASSET_STRIDE)
#define JOG_ADDR_ZMINUS_ON                  (JOG_ARROW_ASSET_BASE + 9U  * JOG_ARROW_ASSET_STRIDE)
#define JOG_ADDR_ZPLUS_OFF                  (JOG_ARROW_ASSET_BASE + 10U * JOG_ARROW_ASSET_STRIDE)
#define JOG_ADDR_ZPLUS_ON                   (JOG_ARROW_ASSET_BASE + 11U * JOG_ARROW_ASSET_STRIDE)

/* Shared MPos / WPos label bitmaps, after the JOG arrow asset region. */
#define K40_LABEL_MPOS_ADDR                 0x5F9000U
#define K40_LABEL_WPOS_ADDR                 0x5FB000U



#define MAX_MENU_DEPTH 10

typedef void (*FP_MENU)(void);

typedef struct
{
    FP_MENU menu[MAX_MENU_DEPTH];
    u8 cur;
} MENU;

extern MENU infoMenu;


enum
{
    TILE_BACKGROUND = -1,

    /* Text-only tile styles for the legacy grid menu. */
    TILE_SETTINGS = 0,
    TILE_INC,
    TILE_DEC,
    TILE_BACK,
    TILE_Z_INC,
    TILE_01_MM,
    TILE_1_MM,
    TILE_Z_DEC,
    TILE_001_MM,
    TILE_ORIGIN,
    TILE_FOCUS,
    TILE_LASER,
    TILE_ORIGIN_XY,
    TILE_TOUCHSCREEN_ADJUST,
    TILE_SCREEN_INFO,
    TILE_BAUDRATE
};


typedef struct
{
    volatile bool rx_ok;
    volatile bool connected;
} HOST;

extern HOST infoHost;

#endif
