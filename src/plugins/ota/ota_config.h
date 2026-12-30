/*
  ota_config.h - STM32H743 Fail-Safe OTA partition map and protocol constants

  Canonical spec: docs/firmware/ota_protocol_spec.md (v1.1.0)
*/

#ifndef _OTA_CONFIG_H_
#define _OTA_CONFIG_H_

#include <stdint.h>
#include <stdbool.h>

/* Identity & protocol constants */
#ifndef OTA_BOARD_ID
#define OTA_BOARD_ID              "cnc-controller-6x"
#endif

#ifndef OTA_MCU_ID
#define OTA_MCU_ID                "stm32h743"
#endif

#ifndef OTA_FW_VERSION
#define OTA_FW_VERSION            "1.0.0"
#endif

#ifndef OTA_HW_REVISION
#define OTA_HW_REVISION           1
#endif

#ifndef OTA_PROTO_VERSION
#define OTA_PROTO_VERSION         1
#endif

#ifndef OTA_CONTROL_PROTO_VERSION
#define OTA_CONTROL_PROTO_VERSION 1
#endif

#ifndef OTA_CAPS_STR
#define OTA_CAPS_STR              "OTA,NVS_BKP"
#endif

/* STM32H743 2 MB Dual-Bank Internal Flash Partition Map (16 x 128 KB sectors) */
#define OTA_FLASH_BASE            0x08000000UL
#define OTA_FLASH_TOTAL_SIZE      (2048UL * 1024UL)
#define OTA_SECTOR_SIZE           (128UL * 1024UL)
#define OTA_FLASH_WORD_SIZE       32UL

/* Bank 1 S0 (128 KB): Immutable Bootloader */
#define OTA_BOOTLOADER_ADDR       0x08000000UL
#define OTA_BOOTLOADER_SIZE       (128UL * 1024UL)

/* Bank 1 S1-S4 (512 KB): Active App Slot (A) */
#define OTA_ACTIVE_ADDR           0x08020000UL
#define OTA_SLOT_SIZE             (512UL * 1024UL)

/* Bank 1 S5 (128 KB): Append-only OTA Metadata Log */
#define OTA_META_ADDR             0x080A0000UL
#define OTA_META_SIZE             (128UL * 1024UL)

/* Bank 1 S6 (128 KB): NVS Backup (1:1 copy of Bank 2 S7) */
#define OTA_NVS_BACKUP_ADDR       0x080C0000UL
#define OTA_NVS_SIZE              (128UL * 1024UL)

/* Bank 1 S7 - Bank 2 S2 (512 KB): Rollback Backup Slot (C) */
#define OTA_BACKUP_ADDR           0x080E0000UL

/* Bank 2 S3-S6 (512 KB): OTA Staging Slot (B) - RWW safe during active Bank 1 execution */
#define OTA_STAGING_ADDR          0x08160000UL

/* Bank 2 S7 (128 KB): Primary NVS (EEPROM_EMUL - unchanged) */
#define OTA_NVS_PRIMARY_ADDR      0x081E0000UL

/* Effective grblHAL line buffer size (matches protocol.h default 257 when not passed via -D).
   Avoid C type casts here so macros remain valid in preprocessor #if expressions. */
#ifdef LINE_BUFFER_SIZE
#define OTA_EFFECTIVE_LINE_BUFFER_SIZE ((LINE_BUFFER_SIZE) + 0UL)
#else
#define OTA_EFFECTIVE_LINE_BUFFER_SIZE 257UL
#endif

/* Worst-case $OTA:DATA line length (excluding CR/LF & NUL):
   "$OTA:DATA " (10) + max 6-digit seq (6) + " " (1) + crc32 (8) + " " (1) + base64(N) */
#define OTA_DATA_B64_LEN(bytes)        (((((bytes) + 0UL) + 2UL) / 3UL) * 4UL)
#define OTA_DATA_LINE_OVERHEAD         26UL
#define OTA_DATA_MAX_LINE_LEN(bytes)   (OTA_DATA_LINE_OVERHEAD + OTA_DATA_B64_LEN(bytes))

/* Protocol transfer parameters */
#define OTA_LINE_BUFFER_SIZE           OTA_EFFECTIVE_LINE_BUFFER_SIZE
#define OTA_MAX_CHUNK_CAP              512UL

#if OTA_EFFECTIVE_LINE_BUFFER_SIZE > (OTA_DATA_LINE_OVERHEAD + 1UL)
#define OTA_DERIVED_RAW_MAX            (((OTA_EFFECTIVE_LINE_BUFFER_SIZE - 1UL - OTA_DATA_LINE_OVERHEAD) / 4UL) * 3UL)
#else
#define OTA_DERIVED_RAW_MAX            0UL
#endif
#define OTA_DERIVED_ALIGNED_CHUNK      ((OTA_DERIVED_RAW_MAX / OTA_FLASH_WORD_SIZE) * OTA_FLASH_WORD_SIZE)

#ifndef OTA_MAX_CHUNK_BYTES
#define OTA_MAX_CHUNK_BYTES            ((OTA_DERIVED_ALIGNED_CHUNK > OTA_MAX_CHUNK_CAP) ? OTA_MAX_CHUNK_CAP : OTA_DERIVED_ALIGNED_CHUNK)
#endif

#define OTA_MAX_ATTEMPTS               3U
#define OTA_WATCHDOG_SEC               8U
#define OTA_VERSION_MAX_LEN            16U

/* Metadata record constants */
#define OTA_META_MAGIC            0x47504F54UL /* "GPOT" */
#define OTA_META_STRUCT_VERSION   1U
#define OTA_META_RECORD_SIZE      256UL        /* 8 x 32 B Flashwords = 512 records / 128 KB */
#define OTA_META_MAX_RECORDS      (OTA_META_SIZE / OTA_META_RECORD_SIZE)
#define OTA_META_RESERVE_RECORDS  16UL         /* Reserved for non-IDLE OTA transitions */

/* Strict staging write range guard */
static inline bool ota_is_staging_addr_valid (uint32_t addr, uint32_t len)
{
    uint32_t end = addr + len;
    return (addr >= OTA_STAGING_ADDR) &&
           (len > 0U) &&
           (end > addr) &&
           (end <= (OTA_STAGING_ADDR + OTA_SLOT_SIZE));
}

#endif /* _OTA_CONFIG_H_ */
