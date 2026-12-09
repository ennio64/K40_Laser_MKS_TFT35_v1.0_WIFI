#ifndef _FLASHSTORE_H_
#define _FLASHSTORE_H_

#include "stdbool.h"
#include "k40_mks_compat.h"
#include "Settings.h"

bool readStoredPara(void);
bool storePara(void);

#endif
