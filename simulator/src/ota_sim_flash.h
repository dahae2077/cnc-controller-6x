/*
  ota_sim_flash.h - Virtual 2 MB STM32H743 Dual-Bank Flash for PC simulation & fault injection
*/

#ifndef _OTA_SIM_FLASH_H_
#define _OTA_SIM_FLASH_H_

#include "ota_meta.h"

typedef enum {
    OTA_FAULT_NONE = 0,
    OTA_FAULT_POWERLOSS_ON_BACKUP_ERASE,
    OTA_FAULT_POWERLOSS_ON_APPLY_ERASE,
    OTA_FAULT_POWERLOSS_ON_APPLY_WRITE_HALF,
    OTA_FAULT_POWERLOSS_ON_ROLLBACK_ERASE,
    OTA_FAULT_POWERLOSS_ON_BACKUP_WRITE_HALF,
    OTA_FAULT_POWERLOSS_ON_NVS_BACKUP_ERASE,
    OTA_FAULT_POWERLOSS_ON_NVS_RESTORE_ERASE,
    OTA_FAULT_POWERLOSS_ON_META_ERASE
} ota_sim_fault_t;

typedef struct {
    uint8_t memory[OTA_FLASH_TOTAL_SIZE];
    bool    app_mode_guards;   /* When true, restrict writes/erases to Staging + Meta */
    bool    iwdg_enabled;
    uint32_t iwdg_timeout_sec;
    uint32_t iwdg_feeds;
    uint32_t reboot_count;
    ota_sim_fault_t fault;
    bool    fault_triggered;
    uint32_t apply_write_count;
    uint32_t backup_write_count;
    uint32_t write_fail_after; /* If > 0, fail write_flashword after this many calls in target region */
} ota_sim_flash_t;

void ota_sim_flash_init (ota_sim_flash_t *sim);
const ota_flash_hal_t *ota_sim_flash_bind (ota_sim_flash_t *sim);
void ota_sim_flash_write_raw (ota_sim_flash_t *sim, uint32_t addr, const uint8_t *data, uint32_t len);
void ota_sim_flash_make_dummy_app (ota_sim_flash_t *sim, uint32_t addr, uint32_t size, uint8_t tag);

#endif /* _OTA_SIM_FLASH_H_ */
