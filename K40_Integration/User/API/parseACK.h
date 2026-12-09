
#ifndef _PARSEACK_H_
#define _PARSEACK_H_

#include "includes.h"

static const char errormagic[]        = "Error:";
static const char echomagic[]         = "echo:";
static const char busymagic[]         = "busy:";

#define ACK_MAX_SIZE 300

extern char ack_rev_buf[ACK_MAX_SIZE];

typedef struct
{
    char serialReport[ACK_MAX_SIZE + 1];
    uint16_t serialReportLength;
    uint32_t reportGeneration;
    bool serialReportComplete;
    bool statusReportValid;
    char state[16];
    bool stateRecognized;
    bool mposFieldFound;
    bool numericParseOk;
    bool mposValuesAvailable;
    bool lineNumberValid;
    uint32_t lineNumber;
    bool bufferStatusValid;
    uint16_t plannerBuffer;
    uint16_t rxBuffer;
    float mpos[3];
    bool snapshotEverValid;
    bool snapshotValid;
    uint64_t snapshotAgeMs;
    bool snapshotFresh;
} PARSEACK_DIAGNOSTICS;

void parseACK(void);
uint32_t parseAckRxLineOverflowCount(void);

bool parseAckMPosFresh(u32 maxAgeTicks);
bool parseAckGetFreshMPos(u32 maxAgeTicks,
                          float *x,
                          float *y,
                          float *z);

/* WPos is derived from a single fresh status report: MPos - WCO. */
bool parseAckGetFreshWPos(u32 maxAgeTicks,
                          float *x,
                          float *y,
                          float *z);

void parseAckGetDiagnostics(PARSEACK_DIAGNOSTICS *diagnostics,
                            u32 maxAgeTicks);

bool parseAckMachineIdle(u32 maxAgeTicks);
bool parseAckStatusFresh(u32 maxAgeTicks);
bool parseAckGetLineNumber(u32 maxAgeTicks, uint32_t *lineNumber);
void parseAckInvalidateLineNumber(void);
bool parseAckGetBufferStatus(u32 maxAgeTicks, uint16_t *planner, uint16_t *rx);
u32 parseAckStatusGeneration(void);

/* Connection validity based on the last valid controller status report. */
bool parseAckConnectionFresh(u32 maxAgeTicks);

/* Coolant modal state reported by the controller through the $G [GC:...] line. */
u32 parseAckCoolantStateGeneration(void);
bool parseAckGetCoolantStateSince(u32 previousGeneration,
                                  bool *airAssistOn,
                                  bool *exhaustOn);

bool parseAckGetFeedSpindle(u32 maxAgeTicks, uint16_t *feed, uint16_t *spindle);

const char *parseAckMachineState(void);
const char *parseAckControllerName(void);

void parseAckInvalidateMPos(void);
void parseAckResetSession(void);

/* Axis travel settings: FluidNC $130, $131 and $132. */
bool parseAckGetAxisMaxTravel(char axis, float *travel);
bool parseAckAxisTravelValid(char axis);
bool parseAckAllAxisTravelValid(void);
void parseAckResetAxisTravel(void);

/* Axis maximum feed rates reported by FluidNC/grblHAL ($110-$112), mm/min. */
bool parseAckGetAxisMaxFeedRate(char axis, float *feedRate);
bool parseAckAxisFeedRateValid(char axis);
bool parseAckAllAxisFeedRatesValid(void);
void parseAckResetAxisFeedRates(void);

/* Laser output calibration and GRBL laser-mode settings ($30/$32). */
bool parseAckGetLaserMaxPower(float *maxPower);
bool parseAckLaserMaxPowerValid(void);
bool parseAckGetLaserMode(bool *enabled);
bool parseAckLaserModeValid(void);
void parseAckResetLaserSettings(void);
bool parseAckGetControllerFirmwareVersion(char *version, size_t capacity);
bool parseAckControllerFirmwareVersionValid(void);

/* grblHAL XYZ homing configuration ($22 and $44-$46 only; $47 is never queried). */
bool parseAckGetGrblHalHomingSetting(unsigned setting, int *value);
bool parseAckAllGrblHalHomingSettingsValid(void);

/* Individual-axis homing state, initiated by the TFT. */
void parseAckHomingBegin(char axis);
void parseAckHomingBeginXY(void);
bool parseAckAxisHomed(char axis);
void parseAckInvalidateHoming(void);

#endif
