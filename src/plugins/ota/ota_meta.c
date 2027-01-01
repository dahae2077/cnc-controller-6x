/*
  ota_meta.c - Append-only Flashword metadata log and bootloader state machine
*/

#include "ota_meta.h"
#include "ota_crypto.h"
#include <stddef.h>
#include <string.h>

#define OTA_META_CRC_OFFSET offsetof(ota_meta_t, meta_crc32)
#define OTA_COPY_CHUNK_SIZE 256U

_Static_assert(sizeof(ota_meta_t) == OTA_META_RECORD_SIZE, "ota_meta_t must be 256 bytes");
_Static_assert((OTA_META_RECORD_SIZE % OTA_FLASH_WORD_SIZE) == 0, "record must align to Flashword");

const char *ota_state_name (ota_state_t state)
{
    switch (state) {
        case OTA_STATE_IDLE:               return "IDLE";
        case OTA_STATE_STAGED:             return "STAGED";
        case OTA_STATE_BACKING_UP:         return "BACKING_UP";
        case OTA_STATE_APPLYING:           return "APPLYING";
        case OTA_STATE_TRIAL_BOOT:         return "TRIAL_BOOT";
        case OTA_STATE_ROLLBACK_REQUESTED: return "ROLLBACK_REQUESTED";
        case OTA_STATE_ROLLED_BACK:        return "ROLLED_BACK";
        default:                           return "UNKNOWN";
    }
}

void ota_meta_init_default (ota_meta_t *meta)
{
    memset(meta, 0, sizeof(*meta));
    meta->magic = OTA_META_MAGIC;
    meta->struct_version = OTA_META_STRUCT_VERSION;
    meta->state = OTA_STATE_IDLE;
    meta->seq = 0;
    meta->rollback_reason = OTA_RB_NONE;
    strncpy(meta->active_version, OTA_FW_VERSION, OTA_VERSION_MAX_LEN - 1U);
    strncpy(meta->backup_version, "NONE", OTA_VERSION_MAX_LEN - 1U);
    meta->meta_crc32 = ota_meta_calc_crc32(meta);
}

uint32_t ota_meta_calc_crc32 (const ota_meta_t *meta)
{
    return ota_crc32((const uint8_t *)meta, OTA_META_CRC_OFFSET);
}

bool ota_meta_verify (const ota_meta_t *meta)
{
    if (!meta)
        return false;
    if (meta->magic != OTA_META_MAGIC)
        return false;
    if (meta->struct_version != OTA_META_STRUCT_VERSION)
        return false;
    return meta->meta_crc32 == ota_meta_calc_crc32(meta);
}

static bool is_erased_slot (const uint8_t *buf, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        if (buf[i] != 0xFFU)
            return false;
    }
    return true;
}

bool ota_meta_load (const ota_flash_hal_t *hal, ota_meta_t *out_meta, uint32_t *out_slot_index)
{
    ota_meta_t rec;
    bool found = false;
    uint32_t best_seq = 0;
    uint32_t best_idx = 0;

    if (!hal || !hal->read || !out_meta)
        return false;

    for (uint32_t i = 0; i < OTA_META_MAX_RECORDS; i++) {
        uint32_t addr = OTA_META_ADDR + (i * OTA_META_RECORD_SIZE);
        if (!hal->read(addr, (uint8_t *)&rec, sizeof(rec)))
            break;
        if (is_erased_slot((const uint8_t *)&rec, sizeof(rec)))
            continue;
        if (ota_meta_verify(&rec)) {
            if (!found || (int32_t)(rec.seq - best_seq) >= 0) {
                found = true;
                best_seq = rec.seq;
                best_idx = i;
                *out_meta = rec;
            }
        }
    }

    if (out_slot_index)
        *out_slot_index = found ? best_idx : 0;

    return found;
}

static bool write_record_at (const ota_flash_hal_t *hal, uint32_t addr, const ota_meta_t *rec)
{
    const uint8_t *p = (const uint8_t *)rec;
    for (uint32_t off = 0; off < OTA_META_RECORD_SIZE; off += OTA_FLASH_WORD_SIZE) {
        if (!hal->write_flashword(addr + off, p + off))
            return false;
    }
    return true;
}

bool ota_meta_append (const ota_flash_hal_t *hal, ota_meta_t *meta)
{
    ota_meta_t current;
    uint32_t last_idx = 0;
    uint32_t next_idx = 0;

    if (!hal || !hal->read || !hal->write_flashword || !hal->erase_sector || !meta)
        return false;

    if (ota_meta_load(hal, &current, &last_idx)) {
        bool is_safe_erase_state = (current.state == OTA_STATE_IDLE || current.state == OTA_STATE_ROLLED_BACK);
        meta->seq = current.seq + 1U;
        next_idx = last_idx + 1U;

        /* Find next fully erased slot */
        ota_meta_t probe;
        while (next_idx < OTA_META_MAX_RECORDS) {
            uint32_t addr = OTA_META_ADDR + (next_idx * OTA_META_RECORD_SIZE);
            if (!hal->read(addr, (uint8_t *)&probe, sizeof(probe)))
                return false;
            if (is_erased_slot((const uint8_t *)&probe, sizeof(probe)))
                break;
            next_idx++;
        }

        /* Proactive compaction: only erase metadata sector when in a safe stable state */
        if (is_safe_erase_state && next_idx >= (OTA_META_MAX_RECORDS - OTA_META_RESERVE_RECORDS)) {
            if (!hal->erase_sector(OTA_META_ADDR))
                return false;
            next_idx = 0;
        } else if (next_idx >= OTA_META_MAX_RECORDS) {
            /* Fail-safe: never erase metadata mid-transition when state is non-IDLE */
            return false;
        }
    } else {
        meta->seq = (meta->seq == 0) ? 1U : meta->seq + 1U;
        next_idx = 0;

        /* Find next fully erased slot */
        ota_meta_t probe;
        while (next_idx < OTA_META_MAX_RECORDS) {
            uint32_t addr = OTA_META_ADDR + (next_idx * OTA_META_RECORD_SIZE);
            if (!hal->read(addr, (uint8_t *)&probe, sizeof(probe)))
                return false;
            if (is_erased_slot((const uint8_t *)&probe, sizeof(probe)))
                break;
            next_idx++;
        }

        if (next_idx >= OTA_META_MAX_RECORDS) {
            if (!hal->erase_sector(OTA_META_ADDR))
                return false;
            next_idx = 0;
        }
    }

    meta->magic = OTA_META_MAGIC;
    meta->struct_version = OTA_META_STRUCT_VERSION;
    memset(meta->pad, 0xFF, sizeof(meta->pad));
    meta->meta_crc32 = ota_meta_calc_crc32(meta);

    return write_record_at(hal, OTA_META_ADDR + (next_idx * OTA_META_RECORD_SIZE), meta);
}

bool ota_hash_region (const ota_flash_hal_t *hal, uint32_t addr, uint32_t size, uint8_t out_sha256[32])
{
    uint8_t buf[OTA_COPY_CHUNK_SIZE];
    ota_sha256_ctx_t ctx;
    uint32_t remaining = size;
    uint32_t cur = addr;

    if (!hal || !hal->read || !out_sha256)
        return false;

    ota_sha256_init(&ctx);
    while (remaining > 0U) {
        uint32_t n = (remaining > OTA_COPY_CHUNK_SIZE) ? OTA_COPY_CHUNK_SIZE : remaining;
        if (!hal->read(cur, buf, n))
            return false;
        ota_sha256_update(&ctx, buf, n);
        cur += n;
        remaining -= n;
        if (hal->feed_iwdg)
            hal->feed_iwdg();
    }
    ota_sha256_final(&ctx, out_sha256);
    return true;
}

static bool erase_region (const ota_flash_hal_t *hal, uint32_t start_addr, uint32_t size)
{
    for (uint32_t off = 0; off < size; off += OTA_SECTOR_SIZE) {
        if (!hal->erase_sector(start_addr + off))
            return false;
        if (hal->feed_iwdg)
            hal->feed_iwdg();
    }
    return true;
}

static bool copy_region (const ota_flash_hal_t *hal, uint32_t src_addr, uint32_t dst_addr, uint32_t size)
{
    uint8_t buf[OTA_COPY_CHUNK_SIZE];

    if (!erase_region(hal, dst_addr, size))
        return false;

    for (uint32_t off = 0; off < size; off += OTA_COPY_CHUNK_SIZE) {
        uint32_t n = ((size - off) > OTA_COPY_CHUNK_SIZE) ? OTA_COPY_CHUNK_SIZE : (size - off);
        memset(buf, 0xFF, sizeof(buf));
        if (!hal->read(src_addr + off, buf, n))
            return false;
        uint32_t padded = (n + OTA_FLASH_WORD_SIZE - 1U) & ~(OTA_FLASH_WORD_SIZE - 1U);
        for (uint32_t w = 0; w < padded; w += OTA_FLASH_WORD_SIZE) {
            if (!hal->write_flashword(dst_addr + off + w, buf + w))
                return false;
        }
        if (hal->feed_iwdg)
            hal->feed_iwdg();
    }
    return true;
}

static bool do_rollback (const ota_flash_hal_t *hal, ota_meta_t *meta)
{
    uint8_t hash[32];

    if (meta->backup_size == 0U || meta->backup_size > OTA_SLOT_SIZE)
        return false;

    if (!ota_hash_region(hal, OTA_BACKUP_ADDR, meta->backup_size, hash) ||
        memcmp(hash, meta->backup_sha256, 32U) != 0)
        return false;

    if (!copy_region(hal, OTA_BACKUP_ADDR, OTA_ACTIVE_ADDR, OTA_SLOT_SIZE))
        return false;

    if (!ota_hash_region(hal, OTA_ACTIVE_ADDR, meta->backup_size, hash) ||
        memcmp(hash, meta->backup_sha256, 32U) != 0)
        return false;

    if (meta->nvs_backup_valid) {
        if (ota_hash_region(hal, OTA_NVS_BACKUP_ADDR, OTA_NVS_SIZE, hash) &&
            memcmp(hash, meta->nvs_backup_sha256, 32U) == 0) {
            if (!copy_region(hal, OTA_NVS_BACKUP_ADDR, OTA_NVS_PRIMARY_ADDR, OTA_NVS_SIZE))
                return false;
            if (!ota_hash_region(hal, OTA_NVS_PRIMARY_ADDR, OTA_NVS_SIZE, hash) ||
                memcmp(hash, meta->nvs_backup_sha256, 32U) != 0)
                return false;
        }
    }

    meta->active_size = meta->backup_size;
    memcpy(meta->active_sha256, meta->backup_sha256, 32U);
    memcpy(meta->active_version, meta->backup_version, OTA_VERSION_MAX_LEN);
    meta->boot_attempts = 0U;
    meta->state = OTA_STATE_ROLLED_BACK;
    return ota_meta_append(hal, meta);
}

ota_boot_result_t ota_bootloader_process (const ota_flash_hal_t *hal, ota_meta_t *out_meta)
{
    ota_meta_t meta;
    uint8_t hash[32];

    if (!ota_meta_load(hal, &meta, NULL)) {
        ota_meta_init_default(&meta);
        if (out_meta) *out_meta = meta;
        if (hal->validate_app_vector && hal->validate_app_vector(OTA_ACTIVE_ADDR))
            return OTA_BOOT_JUMP_APP;
        return OTA_BOOT_NO_VALID_APP;
    }

    for (int step = 0; step < 8; step++) {
        switch ((ota_state_t)meta.state) {
            case OTA_STATE_IDLE:
            case OTA_STATE_ROLLED_BACK:
                if (out_meta) *out_meta = meta;
                if (hal->validate_app_vector && !hal->validate_app_vector(OTA_ACTIVE_ADDR))
                    return OTA_BOOT_NO_VALID_APP;
                return OTA_BOOT_JUMP_APP;

            case OTA_STATE_STAGED:
                if (meta.staging_size == 0U || meta.staging_size > OTA_SLOT_SIZE ||
                    (hal->validate_app_vector && !hal->validate_app_vector(OTA_STAGING_ADDR)) ||
                    !ota_hash_region(hal, OTA_STAGING_ADDR, meta.staging_size, hash) ||
                    memcmp(hash, meta.staging_sha256, 32U) != 0) {
                    meta.state = OTA_STATE_IDLE;
                    meta.rollback_reason = OTA_RB_STAGING_CORRUPT;
                    ota_meta_append(hal, &meta);
                    break;
                }
                meta.state = OTA_STATE_BACKING_UP;
                if (!ota_meta_append(hal, &meta))
                    return OTA_BOOT_NO_VALID_APP;
                break;

            case OTA_STATE_BACKING_UP: {
                uint32_t act_size = (meta.active_size > 0U && meta.active_size <= OTA_SLOT_SIZE)
                                        ? meta.active_size
                                        : OTA_SLOT_SIZE;
                if (!ota_hash_region(hal, OTA_ACTIVE_ADDR, act_size, hash) ||
                    !copy_region(hal, OTA_ACTIVE_ADDR, OTA_BACKUP_ADDR, OTA_SLOT_SIZE)) {
                    meta.state = OTA_STATE_IDLE;
                    meta.rollback_reason = OTA_RB_ACTIVE_CORRUPT;
                    ota_meta_append(hal, &meta);
                    break;
                }
                uint8_t bkp_hash[32];
                if (!ota_hash_region(hal, OTA_BACKUP_ADDR, act_size, bkp_hash) ||
                    memcmp(hash, bkp_hash, 32U) != 0) {
                    meta.state = OTA_STATE_IDLE;
                    meta.rollback_reason = OTA_RB_ACTIVE_CORRUPT;
                    ota_meta_append(hal, &meta);
                    break;
                }

                uint8_t nvs_hash[32], nvs_bkp_hash[32];
                if (!ota_hash_region(hal, OTA_NVS_PRIMARY_ADDR, OTA_NVS_SIZE, nvs_hash) ||
                    !copy_region(hal, OTA_NVS_PRIMARY_ADDR, OTA_NVS_BACKUP_ADDR, OTA_NVS_SIZE) ||
                    !ota_hash_region(hal, OTA_NVS_BACKUP_ADDR, OTA_NVS_SIZE, nvs_bkp_hash) ||
                    memcmp(nvs_hash, nvs_bkp_hash, 32U) != 0) {
                    meta.state = OTA_STATE_IDLE;
                    meta.rollback_reason = OTA_RB_ACTIVE_CORRUPT;
                    ota_meta_append(hal, &meta);
                    break;
                }

                meta.backup_size = act_size;
                memcpy(meta.backup_sha256, hash, 32U);
                memcpy(meta.backup_version, meta.active_version, OTA_VERSION_MAX_LEN);
                meta.nvs_backup_valid = 1U;
                memcpy(meta.nvs_backup_sha256, nvs_hash, 32U);
                meta.state = OTA_STATE_APPLYING;
                if (!ota_meta_append(hal, &meta))
                    return OTA_BOOT_NO_VALID_APP;
                break;
            }

            case OTA_STATE_APPLYING:
                if (meta.staging_size > 0U && meta.staging_size <= OTA_SLOT_SIZE &&
                    ota_hash_region(hal, OTA_ACTIVE_ADDR, meta.staging_size, hash) &&
                    memcmp(hash, meta.staging_sha256, 32U) == 0) {
                    meta.active_size = meta.staging_size;
                    memcpy(meta.active_sha256, meta.staging_sha256, 32U);
                    memcpy(meta.active_version, meta.staging_version, OTA_VERSION_MAX_LEN);
                    meta.boot_attempts = 0U;
                    meta.state = OTA_STATE_TRIAL_BOOT;
                    if (!ota_meta_append(hal, &meta))
                        return OTA_BOOT_NO_VALID_APP;
                    break;
                }

                if (meta.staging_size == 0U || meta.staging_size > OTA_SLOT_SIZE ||
                    !ota_hash_region(hal, OTA_STAGING_ADDR, meta.staging_size, hash) ||
                    memcmp(hash, meta.staging_sha256, 32U) != 0 ||
                    !copy_region(hal, OTA_STAGING_ADDR, OTA_ACTIVE_ADDR, OTA_SLOT_SIZE) ||
                    !ota_hash_region(hal, OTA_ACTIVE_ADDR, meta.staging_size, hash) ||
                    memcmp(hash, meta.staging_sha256, 32U) != 0) {
                    meta.state = OTA_STATE_ROLLBACK_REQUESTED;
                    meta.rollback_reason = OTA_RB_ACTIVE_CORRUPT;
                    ota_meta_append(hal, &meta);
                    break;
                }

                meta.active_size = meta.staging_size;
                memcpy(meta.active_sha256, meta.staging_sha256, 32U);
                memcpy(meta.active_version, meta.staging_version, OTA_VERSION_MAX_LEN);
                meta.boot_attempts = 0U;
                meta.state = OTA_STATE_TRIAL_BOOT;
                if (!ota_meta_append(hal, &meta))
                    return OTA_BOOT_NO_VALID_APP;
                break;

            case OTA_STATE_TRIAL_BOOT:
                meta.boot_attempts++;
                if (meta.boot_attempts > OTA_MAX_ATTEMPTS) {
                    meta.state = OTA_STATE_ROLLBACK_REQUESTED;
                    meta.rollback_reason = OTA_RB_BOOT_LIMIT;
                    ota_meta_append(hal, &meta);
                    break;
                }
                if (!ota_meta_append(hal, &meta))
                    return OTA_BOOT_NO_VALID_APP;
                if (hal->enable_iwdg)
                    hal->enable_iwdg(OTA_WATCHDOG_SEC);
                if (out_meta) *out_meta = meta;
                return OTA_BOOT_JUMP_APP;

            case OTA_STATE_ROLLBACK_REQUESTED:
                if (!do_rollback(hal, &meta))
                    return OTA_BOOT_NO_VALID_APP;
                break;

            default:
                return OTA_BOOT_NO_VALID_APP;
        }
    }

    if (out_meta) *out_meta = meta;
    return OTA_BOOT_NO_VALID_APP;
}
