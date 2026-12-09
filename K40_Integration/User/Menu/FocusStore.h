#ifndef _FOCUS_STORE_H_
#define _FOCUS_STORE_H_

#include <stdbool.h>
#include <stdint.h>

typedef struct
{
    float zeroFocusMm;
    uint8_t calibrated;
} FOCUS_PROFILE;

typedef struct
{
    FOCUS_PROFILE profile[3];
    float materialThicknessMm;
    uint8_t thicknessValid;
} FOCUS_DATA;

bool FocusStore_Load(FOCUS_DATA *data);
bool FocusStore_Save(const FOCUS_DATA *data);
bool FocusStore_Reset(void);

#endif
