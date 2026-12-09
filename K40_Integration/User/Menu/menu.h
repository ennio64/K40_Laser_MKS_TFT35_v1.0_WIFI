#ifndef _MENU_H_
#define _MENU_H_

#include "stdint.h"
#include "stdbool.h"
#include "API/UI/GUI.h"

#ifndef IDLE_TOUCH
#define IDLE_TOUCH 0xFFFFU
#endif
typedef enum
{
  KEY_TILE_0 = 0,
  KEY_TILE_1,
  KEY_TILE_2,
  KEY_TILE_3,
  KEY_TILE_4,
  KEY_TILE_5,
  KEY_TILE_6,
  KEY_TILE_7,
  KEY_LABEL_0,
  KEY_LABEL_1,
  KEY_LABEL_2,
  KEY_LABEL_3,
  KEY_LABEL_4,
  KEY_LABEL_5,
  KEY_LABEL_6,
  KEY_LABEL_7,
  KEY_IDLE = IDLE_TOUCH,
}KEY_VALUES;

#define ITEM_PER_PAGE  8

typedef struct
{
  int16_t tileStyle;
  int16_t label;
}ITEM;

typedef struct
{
  int16_t title;
  ITEM    items[ITEM_PER_PAGE];
}MENUITEMS;



void menuDrawItem (const ITEM * menuItem, uint8_t positon);
void menuDrawTitle(const MENUITEMS * menuItems);
void menuDrawPage (const MENUITEMS * menuItems);

void itemDrawTilePress(uint8_t positon, uint8_t is_press);
KEY_VALUES menuKeyGetValue(void);

bool inRange(int cur, int tag ,uint8_t range);
int  limitValue(int min, int value, int max);

void loopProcess (void);

#endif
