/*
  ota_sim_platform.c - Platform Flash HAL binding for PC simulator
*/

#if OTA_ENABLE

#include "ota_plugin.h"
#include "ota_sim_flash.h"

const ota_flash_hal_t *ota_platform_get_flash_hal (void)
{
    static ota_sim_flash_t sim_flash;
    static bool initialized = false;

    if (!initialized) {
        ota_sim_flash_init(&sim_flash);
        sim_flash.app_mode_guards = true;
        initialized = true;
    }

    return ota_sim_flash_bind(&sim_flash);
}

#endif /* OTA_ENABLE */
