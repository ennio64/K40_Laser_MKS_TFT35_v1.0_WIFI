#ifndef _FOCUS_H_
#define _FOCUS_H_

void menuFocus(void);
void focusResetDataCache(void);
void FOCUS_DrawSegmentChar(unsigned short x, unsigned short y,
                            unsigned char height, char ch);
void FOCUS_DrawSegmentCharColor(unsigned short x, unsigned short y,
                                 unsigned char height, char ch,
                                 unsigned short color);

#endif
