/*
  ota_plugin.h - GrblHAL integration plugin for Fail-Safe OTA
*/

#ifndef _OTA_PLUGIN_H_
#define _OTA_PLUGIN_H_

#include <stdbool.h>
#include "ota_meta.h"

void ota_init (void);
bool ota_plugin_is_motion_locked (void);
bool ota_plugin_handle_raw_line (const char *line);
void ota_plugin_poll (void);

/* Implemented by platform BSP (e.g., src/bsp/Src/ota_flash_stm32.c) */
const ota_flash_hal_t *ota_platform_get_flash_hal (void);

#endif /* _OTA_PLUGIN_H_ */
