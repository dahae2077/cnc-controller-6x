/*
  ota_meta.h - Append-only Flashword metadata log and bootloader state machine
*/

#ifndef _OTA_META_H_
#define _OTA_META_H_

#include "ota_config.h"

typedef enum {
    OTA_STATE_IDLE               = 0,
    OTA_STATE_STAGED             = 1,
    OTA_STATE_BACKING_UP         = 2,
    OTA_STATE_APPLYING           = 3,
    OTA_STATE_TRIAL_BOOT         = 4,
    OTA_STATE_ROLLBACK_REQUESTED = 5,
    OTA_STATE_ROLLED_BACK        = 6
} ota_state_t;

typedef enum {
    OTA_RB_NONE            = 0,
    OTA_RB_MANUAL          = 1,
    OTA_RB_BOOT_LIMIT      = 2,
    OTA_RB_ACTIVE_CORRUPT  = 3,
    OTA_RB_STAGING_CORRUPT = 4
} ota_rollback_reason_t;

typedef struct {
    uint32_t magic;
    uint16_t struct_version;
    uint16_t state;
    uint32_t seq;
    uint32_t rollback_reason;

    uint32_t active_size;
    uint8_t  active_sha256[32];
    char     active_version[OTA_VERSION_MAX_LEN];

    uint32_t staging_size;
    uint8_t  staging_sha256[32];
    char     staging_version[OTA_VERSION_MAX_LEN];

    uint32_t backup_size;
    uint8_t  backup_sha256[32];
    char     backup_version[OTA_VERSION_MAX_LEN];

    uint8_t  nvs_backup_valid;
    uint8_t  boot_attempts;
    uint16_t reserved;
    uint8_t  nvs_backup_sha256[32];

    uint32_t meta_crc32;
    uint8_t  pad[OTA_META_RECORD_SIZE - 212U];
} ota_meta_t;

/* Hardware abstraction layer for Flash / reboot / watchdog */
typedef struct {
    bool (*read)(uint32_t addr, uint8_t *buf, uint32_t len);
    bool (*write_flashword)(uint32_t addr, const uint8_t data[OTA_FLASH_WORD_SIZE]);
    bool (*erase_sector)(uint32_t addr);
    void (*reboot)(void);
    void (*enable_iwdg)(uint32_t timeout_sec);
    void (*feed_iwdg)(void);
    bool (*validate_app_vector)(uint32_t app_addr);
} ota_flash_hal_t;

typedef enum {
    OTA_BOOT_JUMP_APP = 0,
    OTA_BOOT_NO_VALID_APP = 1
} ota_boot_result_t;

const char *ota_state_name (ota_state_t state);
void ota_meta_init_default (ota_meta_t *meta);
bool ota_meta_verify (const ota_meta_t *meta);
uint32_t ota_meta_calc_crc32 (const ota_meta_t *meta);
bool ota_meta_load (const ota_flash_hal_t *hal, ota_meta_t *out_meta, uint32_t *out_slot_index);
bool ota_meta_append (const ota_flash_hal_t *hal, ota_meta_t *meta);

bool ota_hash_region (const ota_flash_hal_t *hal, uint32_t addr, uint32_t size, uint8_t out_sha256[32]);
ota_boot_result_t ota_bootloader_process (const ota_flash_hal_t *hal, ota_meta_t *out_meta);

#endif /* _OTA_META_H_ */
