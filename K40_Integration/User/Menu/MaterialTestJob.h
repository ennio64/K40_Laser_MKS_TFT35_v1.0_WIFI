#ifndef K40_MATERIAL_TEST_JOB_H
#define K40_MATERIAL_TEST_JOB_H

#include <stdbool.h>
#include <stdint.h>
#include "MaterialParameters.h"

typedef enum
{
    MTJ_EXEC_PHASE_NONE = 0,
    MTJ_EXEC_PHASE_TEXT_SCALE = 1,
    MTJ_EXEC_PHASE_TEST_MATRIX = 2,
    MTJ_EXEC_PHASE_PANEL_PERIMETER = 3
} MTJ_EXEC_PHASE;

typedef enum
{
    MTJ_STATUS_INFO = 0,
    MTJ_STATUS_WARNING,
    MTJ_STATUS_ERROR,
    MTJ_STATUS_SUCCESS
} MTJ_STATUS_SEVERITY;

/* Starts a laser-off perimeter preview or the selected CUT/ENGRAVE material job.
 * Jobs are streamed one acknowledged G-code line at a time by MaterialTestJob_Task(). */
bool MaterialTestJob_StartFrame(const MATERIAL_TEST_SETTINGS *settings);
bool MaterialTestJob_StartSelected(const MATERIAL_TEST_SETTINGS *settings);
void MaterialTestJob_Task(void);
bool MaterialTestJob_IsAwaitingConfirmation(void);
uint32_t MaterialTestJob_EstimatedSeconds(void);
uint32_t MaterialTestJob_TotalGcodeLines(void);
/* Inclusive N-line ranges captured during the G-code preflight generation. */
bool MaterialTestJob_GetPhaseRange(MTJ_EXEC_PHASE phase,
                                   uint32_t *firstLine, uint32_t *lastLine);
MTJ_EXEC_PHASE MaterialTestJob_GetPhaseForLine(uint32_t lineNumber);
bool MaterialTestJob_ConfirmStart(void);
void MaterialTestJob_ReleaseStartGate(void);
bool MaterialTestJob_Pause(void);
bool MaterialTestJob_Resume(void);
void MaterialTestJob_Cancel(void);

bool MaterialTestJob_IsActive(void);
bool MaterialTestJob_IsRunning(void);
bool MaterialTestJob_IsPaused(void);
bool MaterialTestJob_IsFrame(void);
bool MaterialTestJob_IsComplete(void);
bool MaterialTestJob_HasError(void);
bool MaterialTestJob_IsCancelled(void);
const char *MaterialTestJob_StatusText(void);
MTJ_STATUS_SEVERITY MaterialTestJob_StatusSeverity(void);
uint16_t MaterialTestJob_StatusRevision(void);

/* Persistent warning dismissal.
 *
 * The dismiss is bound to the status revision that produced the warning, not
 * to the Material Test scene. A warning that the user has already dismissed
 * therefore stays dismissed when the scene is exited and re-entered, while a
 * new warning published by MaterialTestJob (different revision) remains
 * eligible for display. */
void MaterialTestJob_DismissWarning(void);
void MaterialTestJob_DismissWarningRevision(uint16_t revision);
bool MaterialTestJob_IsWarningDismissed(void);
void MaterialTestJob_DismissErrorRevision(uint16_t revision);
bool MaterialTestJob_IsErrorDismissed(void);

#endif