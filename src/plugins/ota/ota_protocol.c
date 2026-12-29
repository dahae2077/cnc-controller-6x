/*
  ota_protocol.c - ASCII + Base64 line-based OTA protocol handler

  Canonical spec: docs/firmware/ota_protocol_spec.md (v1.1.0)
*/

#include "ota_protocol.h"
#include "ota_crypto.h"
#include <stdio.h>
#include <string.h>

_Static_assert(OTA_MAX_CHUNK_BYTES >= OTA_FLASH_WORD_SIZE,
               "OTA_MAX_CHUNK_BYTES must be at least one flashword");
_Static_assert((OTA_MAX_CHUNK_BYTES % OTA_FLASH_WORD_SIZE) == 0UL,
               "OTA_MAX_CHUNK_BYTES must be aligned to OTA_FLASH_WORD_SIZE");
_Static_assert(OTA_DATA_MAX_LINE_LEN(OTA_MAX_CHUNK_BYTES) <= (OTA_EFFECTIVE_LINE_BUFFER_SIZE - 1UL),
               "Worst-case $OTA:DATA line exceeds OTA_EFFECTIVE_LINE_BUFFER_SIZE - 1");

static void emit (const ota_proto_ctx_t *ctx, const char *s)
{
    if (ctx && ctx->cb.write_str && s)
        ctx->cb.write_str(s);
}

static ota_proto_error_t emit_err (const ota_proto_ctx_t *ctx, ota_proto_error_t err, const char *reason)
{
    char buf[64];
    snprintf(buf, sizeof(buf), "[MSG:OTA:%s]\r\n", reason);
    emit(ctx, buf);
    return err;
}

static void reset_session (ota_proto_ctx_t *ctx)
{
    ctx->session_active = false;
    ctx->session_verified = false;
    ctx->expected_size = 0;
    memset(ctx->expected_sha256, 0, sizeof(ctx->expected_sha256));
    memset(ctx->expected_version, 0, sizeof(ctx->expected_version));
    ctx->next_seq = 0;
    ctx->last_written_seq = 0;
    ctx->has_written_seq = false;
    ctx->bytes_received = 0;
    memset(ctx->fw_buf, 0xFF, sizeof(ctx->fw_buf));
    ctx->fw_pos = 0;
    ctx->fw_addr = OTA_STAGING_ADDR;
}

void ota_proto_init (ota_proto_ctx_t *ctx, const ota_flash_hal_t *flash, const ota_proto_callbacks_t *cb)
{
    memset(ctx, 0, sizeof(*ctx));
    ctx->flash = flash;
    if (cb)
        ctx->cb = *cb;

    if (!flash || !ota_meta_load(flash, &ctx->meta, NULL))
        ota_meta_init_default(&ctx->meta);

    reset_session(ctx);
}

bool ota_proto_is_motion_locked (const ota_proto_ctx_t *ctx)
{
    if (!ctx)
        return false;
    return ctx->meta.state == OTA_STATE_TRIAL_BOOT;
}

void ota_proto_format_identity (char *buf, size_t buf_size)
{
    snprintf(buf, buf_size,
             "[FW:%s|BOARD:%s|MCU:%s|HW:%u|PROTO:%u|OTA:%u|SLOT:%lu|CAPS:%s]",
             OTA_FW_VERSION,
             OTA_BOARD_ID,
             OTA_MCU_ID,
             (unsigned)OTA_HW_REVISION,
             (unsigned)OTA_CONTROL_PROTO_VERSION,
             (unsigned)OTA_PROTO_VERSION,
             (unsigned long)OTA_SLOT_SIZE,
             OTA_CAPS_STR);
}

void ota_proto_format_status (const ota_proto_ctx_t *ctx, char *buf, size_t buf_size)
{
    bool bkp_ok = (ctx->meta.backup_size > 0U && ctx->meta.backup_size <= OTA_SLOT_SIZE);
    const char *bkp_ver = (bkp_ok && ctx->meta.backup_version[0] != '\0')
                              ? ctx->meta.backup_version
                              : "NONE";
    const char *act_ver = (ctx->meta.active_version[0] != '\0')
                              ? ctx->meta.active_version
                              : OTA_FW_VERSION;

    snprintf(buf, buf_size,
             "[OTA:STATE=%s|ACT=%s|BKP=%s|BKP_OK=%u|NVS_BKP_OK=%u|RB_REASON=%u|ATTEMPTS=%u|SLOT=%lu]",
             ota_state_name((ota_state_t)ctx->meta.state),
             act_ver,
             bkp_ver,
             bkp_ok ? 1U : 0U,
             ctx->meta.nvs_backup_valid ? 1U : 0U,
             (unsigned)ctx->meta.rollback_reason,
             (unsigned)ctx->meta.boot_attempts,
             (unsigned long)OTA_SLOT_SIZE);
}

static bool is_ready_for_ota (const ota_proto_ctx_t *ctx)
{
    if (ctx->meta.state != OTA_STATE_IDLE && ctx->meta.state != OTA_STATE_ROLLED_BACK)
        return false;
    if (ctx->cb.is_machine_idle && !ctx->cb.is_machine_idle())
        return false;
    if (ctx->cb.is_spindle_off && !ctx->cb.is_spindle_off())
        return false;
    return true;
}

static bool split_token (const char **cursor, char *out, size_t out_cap)
{
    const char *p = *cursor;
    while (*p == ' ')
        p++;
    if (*p == '\0')
        return false;
    size_t i = 0;
    while (*p != '\0' && *p != ' ') {
        if (i + 1U >= out_cap)
            return false;
        out[i++] = *p++;
    }
    out[i] = '\0';
    *cursor = p;
    return true;
}

static bool flush_staging_bytes (ota_proto_ctx_t *ctx, const uint8_t *data, size_t len)
{
    size_t off = 0;
    while (off < len) {
        size_t space = OTA_FLASH_WORD_SIZE - ctx->fw_pos;
        size_t take = (len - off < space) ? (len - off) : space;
        memcpy(ctx->fw_buf + ctx->fw_pos, data + off, take);
        ctx->fw_pos += (uint32_t)take;
        off += take;

        if (ctx->fw_pos == OTA_FLASH_WORD_SIZE) {
            if (!ota_is_staging_addr_valid(ctx->fw_addr, OTA_FLASH_WORD_SIZE))
                return false;
            if (!ctx->flash->write_flashword(ctx->fw_addr, ctx->fw_buf))
                return false;
            ctx->fw_addr += OTA_FLASH_WORD_SIZE;
            ctx->fw_pos = 0;
            memset(ctx->fw_buf, 0xFF, OTA_FLASH_WORD_SIZE);
        }
    }
    return true;
}

static bool finalize_staging_tail (ota_proto_ctx_t *ctx)
{
    if (ctx->fw_pos == 0U)
        return true;
    if (!ota_is_staging_addr_valid(ctx->fw_addr, OTA_FLASH_WORD_SIZE))
        return false;
    if (!ctx->flash->write_flashword(ctx->fw_addr, ctx->fw_buf))
        return false;
    ctx->fw_addr += OTA_FLASH_WORD_SIZE;
    ctx->fw_pos = 0;
    memset(ctx->fw_buf, 0xFF, OTA_FLASH_WORD_SIZE);
    return true;
}

static ota_proto_error_t handle_status (ota_proto_ctx_t *ctx)
{
    char buf[160];
    ota_proto_format_status(ctx, buf, sizeof(buf));
    emit(ctx, buf);
    emit(ctx, "\r\nok\r\n");
    return OTA_PROTO_OK;
}

static ota_proto_error_t handle_begin (ota_proto_ctx_t *ctx, const char *args)
{
    char tok_size[16], tok_sha[80], tok_ver[OTA_VERSION_MAX_LEN + 4];
    const char *p = args;

    if (!is_ready_for_ota(ctx))
        return emit_err(ctx, OTA_PROTO_ERR_NOT_IDLE, "NOT_IDLE");

    if (!split_token(&p, tok_size, sizeof(tok_size)) ||
        !split_token(&p, tok_sha, sizeof(tok_sha)) ||
        !split_token(&p, tok_ver, sizeof(tok_ver)))
        return emit_err(ctx, OTA_PROTO_ERR_SYNTAX, "SYNTAX");

    uint32_t size = 0;
    if (!ota_parse_u32(tok_size, &size) || size == 0U || size > OTA_SLOT_SIZE)
        return emit_err(ctx, OTA_PROTO_ERR_SIZE_INVALID, "SIZE_INVALID");

    uint8_t sha[32];
    if (strlen(tok_sha) != 64U || !ota_hex_to_bytes(tok_sha, sha, 32U))
        return emit_err(ctx, OTA_PROTO_ERR_SYNTAX, "SYNTAX");

    if (strlen(tok_ver) == 0U || strlen(tok_ver) >= OTA_VERSION_MAX_LEN)
        return emit_err(ctx, OTA_PROTO_ERR_SYNTAX, "SYNTAX");

    /* Erase staging slot (all in Bank 2) */
    if (!ctx->flash || !ctx->flash->erase_sector || !ctx->flash->write_flashword)
        return emit_err(ctx, OTA_PROTO_ERR_WRITE_FAILED, "WRITE_FAILED");

    for (uint32_t off = 0; off < OTA_SLOT_SIZE; off += OTA_SECTOR_SIZE) {
        if (!ctx->flash->erase_sector(OTA_STAGING_ADDR + off))
            return emit_err(ctx, OTA_PROTO_ERR_WRITE_FAILED, "WRITE_FAILED");
        if (ctx->flash->feed_iwdg)
            ctx->flash->feed_iwdg();
    }

    reset_session(ctx);
    ctx->session_active = true;
    ctx->expected_size = size;
    memcpy(ctx->expected_sha256, sha, 32U);
    strncpy(ctx->expected_version, tok_ver, OTA_VERSION_MAX_LEN - 1U);

    char resp[64];
    snprintf(resp, sizeof(resp), "ok OTA %lu %lu\r\n",
             (unsigned long)OTA_MAX_CHUNK_BYTES,
             (unsigned long)OTA_SLOT_SIZE);
    emit(ctx, resp);
    return OTA_PROTO_OK;
}

static ota_proto_error_t handle_data (ota_proto_ctx_t *ctx, const char *args)
{
    char tok_seq[16], tok_crc[16];
    const char *p = args;

    if (!ctx->session_active || ctx->session_verified)
        return emit_err(ctx, OTA_PROTO_ERR_SESSION_MISSING, "SESSION_MISSING");

    if (!split_token(&p, tok_seq, sizeof(tok_seq)) ||
        !split_token(&p, tok_crc, sizeof(tok_crc)))
        return emit_err(ctx, OTA_PROTO_ERR_SYNTAX, "SYNTAX");

    while (*p == ' ')
        p++;
    size_t b64_len = strlen(p);
    while (b64_len > 0U && p[b64_len - 1U] == ' ')
        b64_len--;
    if (b64_len == 0U)
        return emit_err(ctx, OTA_PROTO_ERR_BASE64_INVALID, "BASE64_INVALID");

    uint32_t seq = 0, expected_crc = 0;
    if (!ota_parse_u32(tok_seq, &seq) || !ota_parse_hex_u32(tok_crc, strlen(tok_crc), &expected_crc))
        return emit_err(ctx, OTA_PROTO_ERR_SYNTAX, "SYNTAX");

    /* Idempotent re-send of last written sequence number */
    if (ctx->has_written_seq && seq == ctx->last_written_seq) {
        char resp[32];
        snprintf(resp, sizeof(resp), "ok %lu\r\n", (unsigned long)seq);
        emit(ctx, resp);
        return OTA_PROTO_OK;
    }

    if (seq != ctx->next_seq)
        return emit_err(ctx, OTA_PROTO_ERR_SEQ_MISMATCH, "SEQ_MISMATCH");

    uint8_t decoded[OTA_MAX_CHUNK_BYTES];
    size_t dec_len = 0;
    if (!ota_base64_decode(p, b64_len, decoded, sizeof(decoded), &dec_len) || dec_len == 0U)
        return emit_err(ctx, OTA_PROTO_ERR_BASE64_INVALID, "BASE64_INVALID");

    if (ota_crc32(decoded, dec_len) != expected_crc)
        return emit_err(ctx, OTA_PROTO_ERR_CRC_MISMATCH, "CRC_MISMATCH");

    if (ctx->bytes_received + (uint32_t)dec_len > ctx->expected_size)
        return emit_err(ctx, OTA_PROTO_ERR_SIZE_INVALID, "SIZE_INVALID");

    if (!flush_staging_bytes(ctx, decoded, dec_len))
        return emit_err(ctx, OTA_PROTO_ERR_WRITE_FAILED, "WRITE_FAILED");

    ctx->bytes_received += (uint32_t)dec_len;
    ctx->last_written_seq = seq;
    ctx->has_written_seq = true;
    ctx->next_seq = seq + 1U;

    char resp[32];
    snprintf(resp, sizeof(resp), "ok %lu\r\n", (unsigned long)seq);
    emit(ctx, resp);
    return OTA_PROTO_OK;
}

static ota_proto_error_t handle_end (ota_proto_ctx_t *ctx)
{
    if (!ctx->session_active)
        return emit_err(ctx, OTA_PROTO_ERR_SESSION_MISSING, "SESSION_MISSING");

    if (ctx->bytes_received != ctx->expected_size)
        return emit_err(ctx, OTA_PROTO_ERR_SIZE_INVALID, "SIZE_INVALID");

    if (!finalize_staging_tail(ctx))
        return emit_err(ctx, OTA_PROTO_ERR_WRITE_FAILED, "WRITE_FAILED");

    uint8_t actual_sha[32];
    if (!ota_hash_region(ctx->flash, OTA_STAGING_ADDR, ctx->expected_size, actual_sha) ||
        memcmp(actual_sha, ctx->expected_sha256, 32U) != 0) {
        return emit_err(ctx, OTA_PROTO_ERR_HASH_MISMATCH, "HASH_MISMATCH");
    }

    ctx->session_verified = true;
    emit(ctx, "ok VERIFIED\r\n");
    return OTA_PROTO_OK;
}

static ota_proto_error_t handle_apply (ota_proto_ctx_t *ctx)
{
    if (!ctx->session_active || !ctx->session_verified)
        return emit_err(ctx, OTA_PROTO_ERR_SESSION_MISSING, "SESSION_MISSING");

    if (!is_ready_for_ota(ctx))
        return emit_err(ctx, OTA_PROTO_ERR_NOT_IDLE, "NOT_IDLE");

    ctx->meta.staging_size = ctx->expected_size;
    memcpy(ctx->meta.staging_sha256, ctx->expected_sha256, 32U);
    memcpy(ctx->meta.staging_version, ctx->expected_version, OTA_VERSION_MAX_LEN);
    ctx->meta.state = OTA_STATE_STAGED;
    ctx->meta.boot_attempts = 0U;

    if (!ota_meta_append(ctx->flash, &ctx->meta))
        return emit_err(ctx, OTA_PROTO_ERR_WRITE_FAILED, "WRITE_FAILED");

    reset_session(ctx);
    emit(ctx, "ok REBOOTING\r\n");
    ctx->pending_reboot = true;
    return OTA_PROTO_OK;
}

static ota_proto_error_t handle_confirm (ota_proto_ctx_t *ctx)
{
    if (ctx->meta.state != OTA_STATE_TRIAL_BOOT)
        return emit_err(ctx, OTA_PROTO_ERR_NOT_TRIAL_BOOT, "NOT_TRIAL_BOOT");

    ctx->meta.state = OTA_STATE_IDLE;
    ctx->meta.boot_attempts = 0U;
    ctx->meta.rollback_reason = OTA_RB_NONE;

    if (!ota_meta_append(ctx->flash, &ctx->meta))
        return emit_err(ctx, OTA_PROTO_ERR_WRITE_FAILED, "WRITE_FAILED");

    emit(ctx, "ok CONFIRMED\r\n");
    return OTA_PROTO_OK;
}

static ota_proto_error_t handle_rollback (ota_proto_ctx_t *ctx)
{
    if (ctx->meta.state != OTA_STATE_IDLE &&
        ctx->meta.state != OTA_STATE_ROLLED_BACK &&
        ctx->meta.state != OTA_STATE_TRIAL_BOOT)
        return emit_err(ctx, OTA_PROTO_ERR_NOT_IDLE, "NOT_IDLE");

    if (ctx->cb.is_machine_idle && !ctx->cb.is_machine_idle())
        return emit_err(ctx, OTA_PROTO_ERR_NOT_IDLE, "NOT_IDLE");

    if (ctx->cb.is_spindle_off && !ctx->cb.is_spindle_off())
        return emit_err(ctx, OTA_PROTO_ERR_NOT_IDLE, "NOT_IDLE");

    if (ctx->meta.backup_size == 0U || ctx->meta.backup_size > OTA_SLOT_SIZE)
        return emit_err(ctx, OTA_PROTO_ERR_NO_BACKUP, "NO_BACKUP");

    uint8_t bkp_sha[32];
    if (!ota_hash_region(ctx->flash, OTA_BACKUP_ADDR, ctx->meta.backup_size, bkp_sha) ||
        memcmp(bkp_sha, ctx->meta.backup_sha256, 32U) != 0)
        return emit_err(ctx, OTA_PROTO_ERR_NO_BACKUP, "NO_BACKUP");

    ctx->meta.state = OTA_STATE_ROLLBACK_REQUESTED;
    ctx->meta.rollback_reason = OTA_RB_MANUAL;
    if (!ota_meta_append(ctx->flash, &ctx->meta))
        return emit_err(ctx, OTA_PROTO_ERR_WRITE_FAILED, "WRITE_FAILED");

    reset_session(ctx);
    emit(ctx, "ok REBOOTING\r\n");
    ctx->pending_reboot = true;
    return OTA_PROTO_OK;
}

static ota_proto_error_t handle_abort (ota_proto_ctx_t *ctx)
{
    reset_session(ctx);
    emit(ctx, "ok ABORT\r\n");
    return OTA_PROTO_OK;
}

ota_proto_error_t ota_proto_handle_line (ota_proto_ctx_t *ctx, const char *line)
{
    if (!ctx || !line || strncmp(line, "$OTA:", 5) != 0)
        return emit_err(ctx, OTA_PROTO_ERR_SYNTAX, "SYNTAX");

    const char *p = line + 5;
    char cmd[24];
    if (!split_token(&p, cmd, sizeof(cmd)))
        return emit_err(ctx, OTA_PROTO_ERR_SYNTAX, "SYNTAX");

    if (strcmp(cmd, "STATUS") == 0)
        return handle_status(ctx);
    if (strcmp(cmd, "BEGIN") == 0)
        return handle_begin(ctx, p);
    if (strcmp(cmd, "DATA") == 0)
        return handle_data(ctx, p);
    if (strcmp(cmd, "END") == 0)
        return handle_end(ctx);
    if (strcmp(cmd, "APPLY") == 0)
        return handle_apply(ctx);
    if (strcmp(cmd, "CONFIRM") == 0)
        return handle_confirm(ctx);
    if (strcmp(cmd, "ROLLBACK") == 0)
        return handle_rollback(ctx);
    if (strcmp(cmd, "ABORT") == 0)
        return handle_abort(ctx);

    return emit_err(ctx, OTA_PROTO_ERR_SYNTAX, "SYNTAX");
}
