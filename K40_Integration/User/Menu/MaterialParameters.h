#ifndef K40_MATERIAL_PARAMETERS_H
#define K40_MATERIAL_PARAMETERS_H

#include "k40_mks_compat.h"  /* Defines u8/u16 used by the settings structure. */

typedef struct
{
    u16 speedMin;
    u16 speedMax;
    u16 powerMin;
    u16 powerMax;
    u16 powerText;
    u8 gridSize;
    u8 engraveMode;
    float widthMm;
    float heightMm;
    /* Defaults used by the text and outer-perimeter stages of a job. */
    u16 textSpeed;
    u16 perimeterSpeed;
    u16 perimeterPower;
} MATERIAL_TEST_SETTINGS;

typedef struct
{
    u16 cutSpeedMin;
    u16 cutSpeedMax;
    u16 cutPowerMin;
    u16 cutPowerMax;
    u16 engraveSpeedMin;
    u16 engraveSpeedMax;
    u16 engravePowerMin;
    u16 engravePowerMax;
    u16 areaHeightMm;
    u16 areaWidthMm;
    u16 textSpeed;
    u16 textPower;
    u16 perimeterSpeed;
    u16 perimeterPower;
} MATERIAL_TEST_DEFAULTS;

extern MATERIAL_TEST_SETTINGS materialTestSettings;
extern MATERIAL_TEST_DEFAULTS materialTestDefaults;
void materialTestSettingsInit(void);
void materialTestApplyDefaults(void);
void materialTestApplyModeDefaults(void);
void menuMaterialParameters(void);

#endif
