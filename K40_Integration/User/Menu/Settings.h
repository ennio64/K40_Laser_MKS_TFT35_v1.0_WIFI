#ifndef _SETTINGS_H_
#define _SETTINGS_H_

#include "stdint.h"

typedef struct
{
  uint32_t baudrate;
  uint8_t jogXPositive;
  uint8_t jogYPositive;
  uint8_t jogZPositive;
  uint8_t sdSerialLogEnabled;
  uint8_t sdTestMatJobEnabled;
} SETTINGS;

extern SETTINGS infoSettings;

void menuInfo(void);
void menuSettings(void);
void menuMemoryInfo(void);
void menuDevelopmentOptions(void);
uint8_t settingsForceHomingDebugEnabled(void);

#endif
