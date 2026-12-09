#ifndef _SERIAL_LOG_H_
#define _SERIAL_LOG_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void serialLogInit(void);
bool serialLogSetEnabled(bool enabled);
bool serialLogIsReady(void);
uint32_t serialLogGetDroppedCount(void);
void serialLogRecord(const char *direction, const char *data, size_t length);
void serialLogTask(void);

/* Per-Material-Test diagnostic session, independent of CONTROLLER.LOG. */
bool serialJobLogStart(const char *mode);
void serialJobLogStop(const char *result);
bool serialJobLogIsActive(void);

#endif
