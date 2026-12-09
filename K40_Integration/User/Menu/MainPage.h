#ifndef _MAINPAGE_H_
#define _MAINPAGE_H_

#include <stdbool.h>
#include <stdint.h>

void menuMain(void);
void K40_DrawPositionLabel(bool wpos);
void MAINPAGE_DrawMPos(bool forceRedraw, uint8_t background);
void MAINPAGE_DrawWPos(bool forceRedraw);
void MAINPAGE_DrawStatus(bool forceRedraw, uint8_t background);

#endif
