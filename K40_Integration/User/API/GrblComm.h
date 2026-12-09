#ifndef _GRBL_COMM_H_
#define _GRBL_COMM_H_

#include <stdint.h>
#include <stdbool.h>
#include "usart_mks_f4.h"

#define GRBL_COMM_QUEUE_CAPACITY 20U
#define GRBL_COMM_COMMAND_MAX 100U /* includes NUL */
#define GCM_RESULT_HISTORY_SIZE 16U

typedef uint16_t GCM_REQUEST_ID;

typedef enum
{
    GCM_RESULT_PENDING = 0,
    GCM_RESULT_OK,
    GCM_RESULT_CONTROLLER_ERROR,
    GCM_RESULT_ALARM,
    GCM_RESULT_TX_UNCERTAIN,
    GCM_RESULT_ACK_TIMEOUT,
    GCM_RESULT_CANCELLED,
    GCM_RESULT_INVALID,
    GCM_RESULT_SESSION_LOST,
    GCM_RESULT_LATE_RESPONSE
} GCM_RESULT;

typedef struct
{
    uint8_t queued_commands;
    bool tx_in_flight;
    bool ack_waiting;
    bool recovery_required;
    uint32_t response_generation;
    bool last_response_ok;
    bool connected;
    bool controller_alarm;
    bool alarm_pending;
    bool early_response_pending;
    GCM_RESULT last_result;
    char last_response[32];
    char last_command[GRBL_COMM_COMMAND_MAX];
    uint32_t rx_line_overflow;
    uint32_t serial_log_dropped;
    USART3_DIAGNOSTICS serial;
} GRBL_COMM_DIAGNOSTICS;

/* Lifecycle and service. Call GrblComm_Task() once from loopProcess(). */
void GrblComm_Init(void);
void GrblComm_Task(void);
void GrblComm_TimeoutTask(void);
void GrblComm_ResetSession(void);
void GrblComm_SoftReset(void);
bool GrblComm_ConsumeIntentionalSoftResetDisconnect(void);

/* Asynchronous command submission. true means accepted, not executed. */
bool GrblComm_SubmitLine(const char *line, GCM_REQUEST_ID *requestId);
bool GrblComm_QueueFormatted(const char *format, ...);
bool GrblComm_QueueSequence(const char *const lines[], uint8_t lineCount);
bool GrblComm_GetRequestResult(GCM_REQUEST_ID requestId, GCM_RESULT *result);

/* Realtime controls never enter the normal G-code queue or await an ACK. */
bool GrblComm_SendRealtime(uint8_t value);
void GrblComm_CancelQueuedJog(void);

/* State and diagnostics; queue internals remain private. */
bool GrblComm_IsBusy(void);
uint32_t GrblComm_ResponseGeneration(void);
bool GrblComm_LastResponseOk(void);
void GrblComm_GetDiagnostics(GRBL_COMM_DIAGNOSTICS *out);

/* RX parser event interface. */
void GrblComm_OnAck(void);
void GrblComm_OnError(bool alarm, const char *response);
void GrblComm_OnMachineState(const char *state);

#endif
