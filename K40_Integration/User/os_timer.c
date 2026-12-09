#include "os_timer.h"

/* MKS TFT35 V1.0 port: use the board's existing 1 ms HAL tick.
 * Do not seize TIM4: it belongs to the MKS firmware/peripheral setup.
 * K40 time remains expressed in 10 ms units for compatibility. */
#include "stm32f4xx_hal.h"
#include <stddef.h>

uint32_t OS_GetTime(void)
{
  return HAL_GetTick() / 10U;
}

void OS_TimerInit(uint16_t psc, uint16_t arr)
{
  (void)psc;
  (void)arr;
}

void OS_TaskInit(OS_TASK *task, uint32_t time, FP_TASK function, void *para)
{
  if(task == NULL) return;
  task->time = time;
  task->task = function;
  task->para = para;
  task->is_exist = 0U;
  task->is_repeat = 0U;
  task->start_time = OS_GetTime();
}

void OS_TaskCheck(OS_TASK *task)
{
  if(task == NULL || task->is_exist == 0U || task->task == NULL) return;
  if((uint32_t)(OS_GetTime() - task->start_time) < task->time) return;
  if(task->is_repeat == 0U) task->is_exist = 0U;
  else task->start_time = OS_GetTime();
  task->task(task->para);
}

void OS_TaskEnable(OS_TASK *task, uint8_t is_exec, uint8_t is_repeat)
{
  if(task == NULL) return;
  task->is_exist = 1U;
  task->is_repeat = is_repeat;
  task->start_time = OS_GetTime();
  if(is_exec && task->task != NULL) task->task(task->para);
}

void OS_TaskDisable(OS_TASK *task)
{
  if(task != NULL) task->is_exist = 0U;
}

