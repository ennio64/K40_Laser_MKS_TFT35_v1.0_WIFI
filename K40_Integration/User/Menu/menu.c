#include "menu.h"
#include "includes.h"
#include "ControllerMonitor.h"

bool inRange(int cur, int tag ,u8 range)
{
  if((cur<=tag+range)&&(cur>=tag-range))
    return true;
  return false;
}

int limitValue(int min, int value, int max)
{
  if(value<min)
    return min;
  if(value>max)
    return max;
  return value;
}

const K40_GUI_RECT rect_of_key[ITEM_PER_PAGE*2]={
  //8 tile touch areas
  {12,    60,     12+95,  155},
  {132,   60,     132+95, 155},
  {252,   60,     252+95,	155},
  {372,   60,     372+95,	155},
  {12,    190,    12+95 ,	285},
  {132,   190,    132+95,	285},
  {252,   190,    252+95,	285},
  {372,   190,    372+95,	285},

  //8 tile labels area
  {0,     155,  120,    190},
  {120,   155,	240,	  190},
  {240,   155,	360,    190},
  {360,   155,	480,    190},
  {0,     285,	120,    320},
  {120,   285,	240,    320},
  {240,   285,	360,    320},
  {360,   285,	480,    320},
};

//Clean up the gaps outside the menu tiles
void menuClearGaps(void)
{
  const K40_GUI_RECT gaps[]={{0,0,480,60},{0,60,12,320},{107,60,132,320},{227,60,252,320},{347,60,372,320},{467,60,480,320}};

  for(int i=0; i < sizeof(gaps)/sizeof(gaps[0]); i++)
  K40_GUI_ClearRect(gaps[i].x0, gaps[i].y0, gaps[i].x1, gaps[i].y1);
}

static const MENUITEMS * curMenuItems = NULL;   //current menu

static void menuDrawTileFrame(const K40_GUI_RECT *rect, u16 color)
{
  K40_GUI_SetColor(color);
  K40_GUI_DrawRect(rect->x0, rect->y0, rect->x1, rect->y1);
  K40_GUI_SetColor(WHITE);
}

void menuDrawItem(const ITEM * item, u8 positon)
{
  const K40_GUI_RECT *rect = rect_of_key + positon;

  K40_GUI_ClearRect(rect->x0, rect->y0, rect->x1, rect->y1);
  if(item->tileStyle != TILE_BACKGROUND)
    menuDrawTileFrame(rect, 0x39E7);

  rect = rect_of_key + ITEM_PER_PAGE + positon;
  K40_GUI_ClearRect(rect->x0, rect->y0, rect->x1, rect->y1);
  if(item->label != UI_TEXT_BACKGROUND)
    K40_GUI_DispStringInPrect(rect,uiText(item->label),0);
}


void menuDrawTitle(const MENUITEMS * menuItems)
{
  K40_GUI_ClearRect(10, 10, 470, 10 + BYTE_HEIGHT);
  
  if(menuItems->title != UI_TEXT_BACKGROUND)
    K40_GUI_DispString(10, 10, uiText(menuItems->title),0);

}

//绘制整个界面
void menuDrawPage(const MENUITEMS * menuItems)
{
  u8 i=0;
  curMenuItems = menuItems;
  TSC_ReDrawTouchItem = itemDrawTilePress;
  //    K40_GUI_Clear(BLACK);
  menuClearGaps();     //使用此函数而不是 K40_GUI_Clear 是为了消除清屏时的闪屏现象
  menuDrawTitle(menuItems);
  for(i=0; i<ITEM_PER_PAGE; i++)
  {
    menuDrawItem(&menuItems->items[i], i);            
  }
}

//Highlight the active menu tile while it is pressed
void itemDrawTilePress(u8 positon, u8 is_press)
{
  if(curMenuItems == NULL)
    return;
  if(positon > KEY_TILE_7)
    return;
  if(curMenuItems->items[positon].tileStyle == TILE_BACKGROUND)
    return;

  const K40_GUI_RECT *rect = rect_of_key + positon;
  menuDrawTileFrame(rect, is_press ? GREEN : 0x39E7);
}


//获取按键值
KEY_VALUES menuKeyGetValue(void)
{    
  return(KEY_VALUES)KEY_GetValue(sizeof(rect_of_key)/sizeof(rect_of_key[0]), rect_of_key);    
}

void loopProcess(void)
{
    static uint32_t lastTouchPoll = 0U;
    const uint32_t now = OS_GetTime();
    if((uint32_t)(now - lastTouchPoll) >= 1U)
    {
        lastTouchPoll = now;
        loopTouchScreen();
    }
    GrblComm_Task();

    parseACK();

    GrblComm_TimeoutTask();

    ControllerMonitor_Task();

    serialLogTask();
}
