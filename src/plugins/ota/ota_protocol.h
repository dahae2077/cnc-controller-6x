/*
  ota_protocol.h - ASCII + Base64 line-based OTA protocol handler

  Canonical spec: docs/firmware/ota_protocol_spec.md (v1.1.0)
*/

#ifndef _OTA_PROTOCOL_H_
#define _OTA_PROTOCOL_H_

#include <stddef.h>
#include "ota_config.h"
#include "ota_meta.h"

typedef struct {
    void (*write_str)(const char *s);
    bool (*is_machine_idle)(void);
    bool (*is_spindle_off)(void);
} ota_proto_callbacks_t;

typedef enum {
    OTA_PROTO_OK = 0,
    OTA_PROTO_ERR_NOT_IDLE,
    OTA_PROTO_ERR_SIZE_INVALID,
    OTA_PROTO_ERR_SESSION_MISSING,
    OTA_PROTO_ERR_SEQ_MISMATCH,
    OTA_PROTO_ERR_CRC_MISMATCH,
    OTA_PROTO_ERR_BASE64_INVALID,
    OTA_PROTO_ERR_HASH_MISMATCH,
    OTA_PROTO_ERR_NO_BACKUP,
    OTA_PROTO_ERR_WRITE_FAILED,
    OTA_PROTO_ERR_NOT_TRIAL_BOOT,
    OTA_PROTO_ERR_SYNTAX
} ota_proto_error_t;

typedef struct {
    const ota_flash_hal_t *flash;
    ota_proto_callbacks_t  cb;
    ota_meta_t             meta;

    bool     session_active;
    bool     session_verified;
    uint32_t expected_size;
    uint8_t  expected_sha256[32];
    char     expected_version[OTA_VERSION_MAX_LEN];

    uint32_t next_seq;
    uint32_t last_written_seq;
    bool     has_written_seq;
    uint32_t bytes_received;

    /* 32-byte flashword staging carry buffer for partial tail writes */
    uint8_t  fw_buf[OTA_FLASH_WORD_SIZE];
    uint32_t fw_pos;
    uint32_t fw_addr;

    bool     pending_reboot;
} ota_proto_ctx_t;

void ota_proto_init (ota_proto_ctx_t *ctx, const ota_flash_hal_t *flash, const ota_proto_callbacks_t *cb);
bool ota_proto_is_motion_locked (const ota_proto_ctx_t *ctx);
void ota_proto_format_identity (char *buf, size_t buf_size);
void ota_proto_format_status (const ota_proto_ctx_t *ctx, char *buf, size_t buf_size);

/* Handles a raw case-preserved line starting with "$OTA:" (without CR/LF).
   Writes protocol responses via cb.write_str and returns OTA_PROTO_OK or error code. */
ota_proto_error_t ota_proto_handle_line (ota_proto_ctx_t *ctx, const char *line);

#endif /* _OTA_PROTOCOL_H_ */
