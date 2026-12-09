#ifndef K40_MKS_COMPAT_H
#define K40_MKS_COMPAT_H

/* Shared type/register compatibility for the K40 application on MKS F407. */
#include "stm32f4xx_hal.h"
#include "sys.h"
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

/* The legacy K40 sources use the STM32F1 SPL short type names.  The F4 CMSIS
 * device header already defines u8/u16/u32 and vu* aliases; keep only the
 * aliases that are not provided by the selected CMSIS version. */
#ifndef K40_MKS_LEGACY_TYPES_DEFINED
#define K40_MKS_LEGACY_TYPES_DEFINED 1
#endif

#endif
