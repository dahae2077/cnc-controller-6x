/*
  blackbox_stm32.h - STM32H743 .dtcmdata (NOLOAD) blackbox & $DIAG command glue
*/

#pragma once

#include <stdint.h>
#include "blackbox.h"

void blackbox_stm32_init(void);
void blackbox_stm32_register_commands(void);
void blackbox_stm32_capture_fault(bb_fault_type_t type, const uint32_t *frame);
void blackbox_stm32_report(void);
