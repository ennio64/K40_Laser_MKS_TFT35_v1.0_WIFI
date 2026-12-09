#ifndef _CONTROLLER_MONITOR_H_
#define _CONTROLLER_MONITOR_H_

#include "includes.h"

/* Reset all controller-monitor state. Call once after GrblComm_Init(),
 * before the first loopProcess(). */
void ControllerMonitor_Init(void);

/* Restart the boot-settings query sequence. Already-valid cached settings are
 * skipped; only missing values are requested again. Safe to call while idle. */
void ControllerMonitor_RetryBootSettings(void);

/* Service function; must be called from loopProcess() on every main-loop
 * pass. The startup handshake in main.c relies on this function to emit
 * the '?' status polls even before infoHost.connected becomes true. */
void ControllerMonitor_Task(void);

#endif