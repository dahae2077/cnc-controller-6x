/*
  test_ota_reliability.c - Industrial-grade OTA fail-safe reliability test suite

  Covers:
  1. Power-loss recovery matrix (BACKING_UP, APPLYING, ROLLBACK_REQUESTED, NVS backup/restore)
  2. Torn flash writes & metadata append-only resilience + 512-record wrap-around
  3. Communication/data corruption (seq errors, CRC32 bitflip, Base64 corruption, size overflow, unaligned tails)
  4. Industrial safety interlocks (machine active, spindle running, TRIAL_BOOT lock, missing/corrupt backup)
  5. Invalid vector table & corrupted Staging rejection
  6. App-mode flash protection guard enforcement (Bootloader/Active/Backup/NVS immutable)
  7. IWDG feeding during long Flash hash/copy operations
  8. Known edge-case probe: metadata sector erase during non-IDLE state
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ota_config.h"
#include "ota_crypto.h"
#include "ota_meta.h"
#include "ota_protocol.h"
#include "ota_sim_flash.h"

#define TEST_CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

static ota_sim_flash_t sim;
static char resp_buf[1024];
static bool g_machine_idle = true;
static bool g_spindle_off = true;

static void capture_write (const char *s)
{
    size_t cur = strlen(resp_buf);
    size_t rem = sizeof(resp_buf) - cur - 1U;
    strncat(resp_buf, s, rem);
}

static bool cb_machine_idle (void) { return g_machine_idle; }
static bool cb_spindle_off (void)  { return g_spindle_off; }
static void reset_resp (void)      { resp_buf[0] = '\0'; }

static void build_valid_app_image (uint8_t *buf, uint32_t size, uint8_t tag)
{
    memset(buf, tag, size);
    if (size >= 8U) {
        uint32_t sp = 0x24070000UL;
        uint32_t entry = OTA_ACTIVE_ADDR + 0x201UL;
        memcpy(buf, &sp, 4U);
        memcpy(buf + 4U, &entry, 4U);
    }
}

static void setup_baseline (const ota_flash_hal_t **out_flash,
                            uint32_t app_size, uint8_t app_tag,
                            uint32_t nvs_size, uint8_t nvs_tag)
{
    ota_sim_flash_init(&sim);
    const ota_flash_hal_t *flash = ota_sim_flash_bind(&sim);

    ota_sim_flash_make_dummy_app(&sim, OTA_ACTIVE_ADDR, app_size, app_tag);

    uint8_t *nvs = (uint8_t *)malloc(nvs_size);
    TEST_CHECK(nvs != NULL);
    memset(nvs, nvs_tag, nvs_size);
    ota_sim_flash_write_raw(&sim, OTA_NVS_PRIMARY_ADDR, nvs, nvs_size);
    free(nvs);

    ota_meta_t meta;
    ota_meta_init_default(&meta);
    meta.active_size = app_size;
    TEST_CHECK(ota_hash_region(flash, OTA_ACTIVE_ADDR, app_size, meta.active_sha256));
    TEST_CHECK(ota_meta_append(flash, &meta));

    g_machine_idle = true;
    g_spindle_off = true;
    *out_flash = flash;
}

static void upload_and_stage (ota_proto_ctx_t *ctx, const uint8_t *img, uint32_t size, const char *ver)
{
    uint8_t sha[32];
    char sha_hex[65];
    ota_sha256_compute(img, size, sha);
    ota_bytes_to_hex(sha, 32, sha_hex);

    char cmd[OTA_EFFECTIVE_LINE_BUFFER_SIZE];
    reset_resp();
    int n = snprintf(cmd, sizeof(cmd), "$OTA:BEGIN %lu %s %s", (unsigned long)size, sha_hex, ver);
    TEST_CHECK(n > 0 && (size_t)n < sizeof(cmd));
    TEST_CHECK(ota_proto_handle_line(ctx, cmd) == OTA_PROTO_OK);

    unsigned long chunk = 0, slot = 0;
    TEST_CHECK(sscanf(resp_buf, "ok OTA %lu %lu", &chunk, &slot) == 2);
    TEST_CHECK(chunk >= OTA_FLASH_WORD_SIZE && (chunk % OTA_FLASH_WORD_SIZE) == 0UL);

    uint32_t seq = 0;
    for (uint32_t off = 0; off < size; off += (uint32_t)chunk) {
        uint32_t len = (size - off > (uint32_t)chunk) ? (uint32_t)chunk : (size - off);
        char crc_hex[9];
        ota_u32_to_hex8(ota_crc32(img + off, len), crc_hex);
        char b64[720];
        TEST_CHECK(ota_base64_encode(img + off, len, b64, sizeof(b64)) > 0);
        n = snprintf(cmd, sizeof(cmd), "$OTA:DATA %lu %s %s", (unsigned long)seq, crc_hex, b64);
        TEST_CHECK(n > 0 && (size_t)n < sizeof(cmd));
        reset_resp();
        TEST_CHECK(ota_proto_handle_line(ctx, cmd) == OTA_PROTO_OK);
        seq++;
    }

    reset_resp();
    TEST_CHECK(ota_proto_handle_line(ctx, "$OTA:END") == OTA_PROTO_OK);
    TEST_CHECK(strcmp(resp_buf, "ok VERIFIED\r\n") == 0);

    reset_resp();
    TEST_CHECK(ota_proto_handle_line(ctx, "$OTA:APPLY") == OTA_PROTO_OK);
    TEST_CHECK(strcmp(resp_buf, "ok REBOOTING\r\n") == 0);
}

static void assert_region_fill (const ota_flash_hal_t *flash, uint32_t addr, uint32_t offset, uint32_t len, uint8_t expected)
{
    uint8_t buf[64];
    TEST_CHECK(len <= sizeof(buf));
    TEST_CHECK(flash->read(addr + offset, buf, len));
    for (uint32_t i = 0; i < len; i++) {
        TEST_CHECK(buf[i] == expected);
    }
}

/* 1. Power-loss during BACKING_UP (Backup write halfway) */
static void test_powerloss_backup_write_half (void)
{
    const ota_flash_hal_t *flash = NULL;
    setup_baseline(&flash, 2048, 0xA1, 1024, 0x1A);

    uint8_t new_img[2048];
    build_valid_app_image(new_img, sizeof(new_img), 0xB2);

    ota_proto_callbacks_t cb = { capture_write, cb_machine_idle, cb_spindle_off };
    ota_proto_ctx_t ctx;
    sim.app_mode_guards = true;
    ota_proto_init(&ctx, flash, &cb);
    upload_and_stage(&ctx, new_img, sizeof(new_img), "1.1.0");

    sim.app_mode_guards = false;
    sim.fault = OTA_FAULT_POWERLOSS_ON_BACKUP_WRITE_HALF;
    sim.write_fail_after = 8;

    ota_meta_t meta;
    TEST_CHECK(ota_bootloader_process(flash, &meta) == OTA_BOOT_JUMP_APP);
    TEST_CHECK(meta.state == OTA_STATE_IDLE);
    TEST_CHECK(meta.rollback_reason == OTA_RB_ACTIVE_CORRUPT);
    TEST_CHECK(sim.fault_triggered);
    /* Active & NVS Primary must be completely untouched */
    assert_region_fill(flash, OTA_ACTIVE_ADDR, 32, 64, 0xA1);
    assert_region_fill(flash, OTA_NVS_PRIMARY_ADDR, 0, 64, 0x1A);
    printf("  [PASS] powerloss during BACKING_UP write half\n");
}

/* 2. Power-loss during NVS Backup erase */
static void test_powerloss_nvs_backup_erase (void)
{
    const ota_flash_hal_t *flash = NULL;
    setup_baseline(&flash, 2048, 0xA2, 1024, 0x2A);

    uint8_t new_img[2048];
    build_valid_app_image(new_img, sizeof(new_img), 0xB3);

    ota_proto_callbacks_t cb = { capture_write, cb_machine_idle, cb_spindle_off };
    ota_proto_ctx_t ctx;
    sim.app_mode_guards = true;
    ota_proto_init(&ctx, flash, &cb);
    upload_and_stage(&ctx, new_img, sizeof(new_img), "1.1.0");

    sim.app_mode_guards = false;
    sim.fault = OTA_FAULT_POWERLOSS_ON_NVS_BACKUP_ERASE;

    ota_meta_t meta;
    TEST_CHECK(ota_bootloader_process(flash, &meta) == OTA_BOOT_JUMP_APP);
    TEST_CHECK(meta.state == OTA_STATE_IDLE);
    TEST_CHECK(sim.fault_triggered);
    assert_region_fill(flash, OTA_ACTIVE_ADDR, 32, 64, 0xA2);
    assert_region_fill(flash, OTA_NVS_PRIMARY_ADDR, 0, 64, 0x2A);
    printf("  [PASS] powerloss during NVS backup erase\n");
}

/* 3. Power-loss during APPLYING erase -> safe auto-rollback to Backup + NVS Backup */
static void test_powerloss_apply_erase_recovers (void)
{
    const ota_flash_hal_t *flash = NULL;
    setup_baseline(&flash, 2048, 0xA3, 1024, 0x3A);

    uint8_t new_img[2048];
    build_valid_app_image(new_img, sizeof(new_img), 0xC3);

    ota_proto_callbacks_t cb = { capture_write, cb_machine_idle, cb_spindle_off };
    ota_proto_ctx_t ctx;
    sim.app_mode_guards = true;
    ota_proto_init(&ctx, flash, &cb);
    upload_and_stage(&ctx, new_img, sizeof(new_img), "1.2.0");

    /* Fault while erasing Active during APPLYING -> rolls back to Backup (v1.0.0) */
    sim.app_mode_guards = false;
    sim.fault = OTA_FAULT_POWERLOSS_ON_APPLY_ERASE;
    ota_meta_t meta;
    TEST_CHECK(ota_bootloader_process(flash, &meta) == OTA_BOOT_JUMP_APP);
    TEST_CHECK(sim.fault_triggered);
    TEST_CHECK(meta.state == OTA_STATE_ROLLED_BACK);
    TEST_CHECK(meta.rollback_reason == OTA_RB_ACTIVE_CORRUPT);
    assert_region_fill(flash, OTA_ACTIVE_ADDR, 32, 64, 0xA3);
    assert_region_fill(flash, OTA_NVS_PRIMARY_ADDR, 0, 64, 0x3A);
    printf("  [PASS] powerloss during APPLYING erase rolls back to Backup + NVS\n");
}

/* 4. Power-loss during APPLYING write half -> safe auto-rollback to Backup + NVS Backup */
static void test_powerloss_apply_write_half_recovers (void)
{
    const ota_flash_hal_t *flash = NULL;
    setup_baseline(&flash, 2048, 0xA4, 1024, 0x4A);

    uint8_t new_img[2048];
    build_valid_app_image(new_img, sizeof(new_img), 0xC4);

    ota_proto_callbacks_t cb = { capture_write, cb_machine_idle, cb_spindle_off };
    ota_proto_ctx_t ctx;
    sim.app_mode_guards = true;
    ota_proto_init(&ctx, flash, &cb);
    upload_and_stage(&ctx, new_img, sizeof(new_img), "1.2.1");

    sim.app_mode_guards = false;
    sim.fault = OTA_FAULT_POWERLOSS_ON_APPLY_WRITE_HALF;
    sim.write_fail_after = 12;

    ota_meta_t meta;
    TEST_CHECK(ota_bootloader_process(flash, &meta) == OTA_BOOT_JUMP_APP);
    TEST_CHECK(sim.fault_triggered);
    TEST_CHECK(meta.state == OTA_STATE_ROLLED_BACK);
    TEST_CHECK(meta.rollback_reason == OTA_RB_ACTIVE_CORRUPT);
    assert_region_fill(flash, OTA_ACTIVE_ADDR, 32, 64, 0xA4);
    assert_region_fill(flash, OTA_NVS_PRIMARY_ADDR, 0, 64, 0x4A);
    printf("  [PASS] powerloss during APPLYING write half rolls back to Backup + NVS\n");
}

/* 5. Power-loss during APPLYING write half + corrupted Staging -> auto rollback to Backup + NVS Backup */
static void test_powerloss_apply_with_corrupt_staging_rolls_back (void)
{
    const ota_flash_hal_t *flash = NULL;
    setup_baseline(&flash, 2048, 0xA5, 1024, 0x5A);

    uint8_t new_img[2048];
    build_valid_app_image(new_img, sizeof(new_img), 0xC5);

    ota_proto_callbacks_t cb = { capture_write, cb_machine_idle, cb_spindle_off };
    ota_proto_ctx_t ctx;
    sim.app_mode_guards = true;
    ota_proto_init(&ctx, flash, &cb);
    upload_and_stage(&ctx, new_img, sizeof(new_img), "1.2.2");

    /* Simulate Staging bitflip AND NVS Primary mutation while offline before APPLYING runs */
    sim.app_mode_guards = false;
    sim.fault = OTA_FAULT_POWERLOSS_ON_APPLY_WRITE_HALF;
    sim.write_fail_after = 10;

    /* First reach APPLYING directly by appending state (simulating hard reboot mid-apply) */
    ota_meta_t meta;
    TEST_CHECK(ota_meta_load(flash, &meta, NULL));
    meta.backup_size = 2048;
    TEST_CHECK(ota_hash_region(flash, OTA_ACTIVE_ADDR, 2048, meta.backup_sha256));
    memcpy(meta.backup_version, meta.active_version, OTA_VERSION_MAX_LEN);
    /* Write backup & NVS backup manually to represent completed BACKING_UP */
    uint8_t tmp_app[2048], tmp_nvs[1024];
    TEST_CHECK(flash->read(OTA_ACTIVE_ADDR, tmp_app, sizeof(tmp_app)));
    ota_sim_flash_write_raw(&sim, OTA_BACKUP_ADDR, tmp_app, sizeof(tmp_app));
    TEST_CHECK(flash->read(OTA_NVS_PRIMARY_ADDR, tmp_nvs, sizeof(tmp_nvs)));
    ota_sim_flash_write_raw(&sim, OTA_NVS_BACKUP_ADDR, tmp_nvs, sizeof(tmp_nvs));
    meta.nvs_backup_valid = 1U;
    TEST_CHECK(ota_hash_region(flash, OTA_NVS_BACKUP_ADDR, OTA_NVS_SIZE, meta.nvs_backup_sha256));
    meta.state = OTA_STATE_APPLYING;
    TEST_CHECK(ota_meta_append(flash, &meta));

    /* Corrupt Staging AND mutate NVS Primary */
    sim.memory[(OTA_STAGING_ADDR - OTA_FLASH_BASE) + 100] ^= 0x01U;
    sim.memory[(OTA_NVS_PRIMARY_ADDR - OTA_FLASH_BASE) + 0] = 0xEEU;

    sim.fault = OTA_FAULT_NONE;
    TEST_CHECK(ota_bootloader_process(flash, &meta) == OTA_BOOT_JUMP_APP);
    TEST_CHECK(meta.state == OTA_STATE_ROLLED_BACK);
    TEST_CHECK(meta.rollback_reason == OTA_RB_ACTIVE_CORRUPT);
    assert_region_fill(flash, OTA_ACTIVE_ADDR, 32, 64, 0xA5);
    assert_region_fill(flash, OTA_NVS_PRIMARY_ADDR, 0, 64, 0x5A);
    printf("  [PASS] APPLYING powerloss + corrupt Staging rolls back Active & NVS\n");
}

/* 6. Power-loss during ROLLBACK_REQUESTED erase -> reboot retries and completes rollback */
static void test_powerloss_rollback_erase_recovers (void)
{
    const ota_flash_hal_t *flash = NULL;
    setup_baseline(&flash, 1024, 0xA6, 1024, 0x6A);

    uint8_t new_img[1024];
    build_valid_app_image(new_img, sizeof(new_img), 0xC6);

    ota_proto_callbacks_t cb = { capture_write, cb_machine_idle, cb_spindle_off };
    ota_proto_ctx_t ctx;
    sim.app_mode_guards = true;
    ota_proto_init(&ctx, flash, &cb);
    upload_and_stage(&ctx, new_img, sizeof(new_img), "1.3.0");

    /* Reach TRIAL_BOOT */
    sim.app_mode_guards = false;
    ota_meta_t meta;
    TEST_CHECK(ota_bootloader_process(flash, &meta) == OTA_BOOT_JUMP_APP);
    TEST_CHECK(meta.state == OTA_STATE_TRIAL_BOOT);

    /* Request manual rollback */
    sim.app_mode_guards = true;
    ota_proto_init(&ctx, flash, &cb);
    reset_resp();
    TEST_CHECK(ota_proto_handle_line(&ctx, "$OTA:ROLLBACK") == OTA_PROTO_OK);

    /* Power dies while erasing Active during rollback */
    sim.app_mode_guards = false;
    sim.fault = OTA_FAULT_POWERLOSS_ON_ROLLBACK_ERASE;
    TEST_CHECK(ota_bootloader_process(flash, &meta) == OTA_BOOT_NO_VALID_APP);
    TEST_CHECK(sim.fault_triggered);

    /* Reboot again: completes rollback cleanly */
    sim.fault = OTA_FAULT_NONE;
    TEST_CHECK(ota_bootloader_process(flash, &meta) == OTA_BOOT_JUMP_APP);
    TEST_CHECK(meta.state == OTA_STATE_ROLLED_BACK);
    TEST_CHECK(meta.rollback_reason == OTA_RB_MANUAL);
    assert_region_fill(flash, OTA_ACTIVE_ADDR, 32, 64, 0xA6);
    assert_region_fill(flash, OTA_NVS_PRIMARY_ADDR, 0, 64, 0x6A);
    printf("  [PASS] powerloss during ROLLBACK_REQUESTED erase recovers\n");
}

/* 7. Power-loss during NVS restore inside rollback -> reboot retries and finishes */
static void test_powerloss_nvs_restore_erase_recovers (void)
{
    const ota_flash_hal_t *flash = NULL;
    setup_baseline(&flash, 1024, 0xA7, 1024, 0x7A);

    uint8_t new_img[1024];
    build_valid_app_image(new_img, sizeof(new_img), 0xC7);

    ota_proto_callbacks_t cb = { capture_write, cb_machine_idle, cb_spindle_off };
    ota_proto_ctx_t ctx;
    sim.app_mode_guards = true;
    ota_proto_init(&ctx, flash, &cb);
    upload_and_stage(&ctx, new_img, sizeof(new_img), "1.3.1");

    sim.app_mode_guards = false;
    ota_meta_t meta;
    TEST_CHECK(ota_bootloader_process(flash, &meta) == OTA_BOOT_JUMP_APP);

    /* Mutate NVS Primary to simulate v1.3.1 settings update */
    sim.memory[(OTA_NVS_PRIMARY_ADDR - OTA_FLASH_BASE)] = 0x99U;

    sim.app_mode_guards = true;
    ota_proto_init(&ctx, flash, &cb);
    TEST_CHECK(ota_proto_handle_line(&ctx, "$OTA:ROLLBACK") == OTA_PROTO_OK);

    sim.app_mode_guards = false;
    sim.fault = OTA_FAULT_POWERLOSS_ON_NVS_RESTORE_ERASE;
    TEST_CHECK(ota_bootloader_process(flash, &meta) == OTA_BOOT_NO_VALID_APP);
    TEST_CHECK(sim.fault_triggered);

    sim.fault = OTA_FAULT_NONE;
    TEST_CHECK(ota_bootloader_process(flash, &meta) == OTA_BOOT_JUMP_APP);
    TEST_CHECK(meta.state == OTA_STATE_ROLLED_BACK);
    assert_region_fill(flash, OTA_ACTIVE_ADDR, 32, 64, 0xA7);
    assert_region_fill(flash, OTA_NVS_PRIMARY_ADDR, 0, 64, 0x7A);
    printf("  [PASS] powerloss during NVS restore erase recovers\n");
}

/* 8. Torn metadata record & 512-record wrap-around */
static void test_metadata_torn_write_and_wraparound (void)
{
    const ota_flash_hal_t *flash = NULL;
    setup_baseline(&flash, 512, 0x12, 512, 0x34);

    ota_meta_t meta, loaded;
    uint32_t idx = 0;
    TEST_CHECK(ota_meta_load(flash, &meta, &idx));
    uint32_t base_seq = meta.seq;

    /* Append a second valid record */
    strncpy(meta.active_version, "1.0.9", OTA_VERSION_MAX_LEN - 1U);
    TEST_CHECK(ota_meta_append(flash, &meta));
    TEST_CHECK(meta.seq == base_seq + 1U);

    /* Simulate torn write (half-written record with bad CRC) in next slot */
    TEST_CHECK(ota_meta_load(flash, &loaded, &idx));
    uint32_t torn_addr = OTA_META_ADDR + ((idx + 1U) * OTA_META_RECORD_SIZE);
    uint8_t partial[OTA_FLASH_WORD_SIZE];
    memcpy(partial, &meta, sizeof(partial));
    partial[10] ^= 0xFFU; /* corrupt bytes */
    TEST_CHECK(flash->write_flashword(torn_addr, partial));

    /* Load must ignore torn record and fall back to seq = base_seq + 1 */
    TEST_CHECK(ota_meta_load(flash, &loaded, &idx));
    TEST_CHECK(loaded.seq == base_seq + 1U);
    TEST_CHECK(strcmp(loaded.active_version, "1.0.9") == 0);

    /* Wrap-around past OTA_META_MAX_RECORDS (512) */
    for (uint32_t i = 0; i < OTA_META_MAX_RECORDS + 10U; i++) {
        meta.boot_attempts = (uint8_t)(i & 0x03U);
        TEST_CHECK(ota_meta_append(flash, &meta));
    }
    TEST_CHECK(ota_meta_load(flash, &loaded, &idx));
    TEST_CHECK(loaded.seq == meta.seq);
    TEST_CHECK(strcmp(loaded.active_version, "1.0.9") == 0);
    printf("  [PASS] metadata torn-write fallback & %lu-record wrap-around\n",
           (unsigned long)OTA_META_MAX_RECORDS);
}

/* 9. Communication faults & malformed/corrupted payloads */
static void test_protocol_corrupt_and_out_of_order (void)
{
    const ota_flash_hal_t *flash = NULL;
    setup_baseline(&flash, 512, 0x42, 512, 0x24);

    ota_proto_callbacks_t cb = { capture_write, cb_machine_idle, cb_spindle_off };
    ota_proto_ctx_t ctx;
    sim.app_mode_guards = true;
    ota_proto_init(&ctx, flash, &cb);

    uint8_t img[127]; /* intentionally unaligned size */
    build_valid_app_image(img, sizeof(img), 0x77);
    uint8_t sha[32];
    char sha_hex[65];
    ota_sha256_compute(img, sizeof(img), sha);
    ota_bytes_to_hex(sha, 32, sha_hex);

    /* APPLY / END / DATA without session */
    TEST_CHECK(ota_proto_handle_line(&ctx, "$OTA:END") == OTA_PROTO_ERR_SESSION_MISSING);
    TEST_CHECK(ota_proto_handle_line(&ctx, "$OTA:APPLY") == OTA_PROTO_ERR_SESSION_MISSING);
    TEST_CHECK(ota_proto_handle_line(&ctx, "$OTA:DATA 0 00000000 AAAA") == OTA_PROTO_ERR_SESSION_MISSING);

    /* BEGIN with oversized image (> 512 KB) */
    char cmd[OTA_EFFECTIVE_LINE_BUFFER_SIZE];
    snprintf(cmd, sizeof(cmd), "$OTA:BEGIN %lu %s 1.4.0", (unsigned long)(OTA_SLOT_SIZE + 1UL), sha_hex);
    TEST_CHECK(ota_proto_handle_line(&ctx, cmd) == OTA_PROTO_ERR_SIZE_INVALID);

    /* Valid BEGIN */
    snprintf(cmd, sizeof(cmd), "$OTA:BEGIN %lu %s 1.4.0", (unsigned long)sizeof(img), sha_hex);
    TEST_CHECK(ota_proto_handle_line(&ctx, cmd) == OTA_PROTO_OK);

    /* Wrong seq (skip 0 -> 1) */
    uint32_t c0_len = 64;
    char crc0[9], b64_0[200];
    ota_u32_to_hex8(ota_crc32(img, c0_len), crc0);
    TEST_CHECK(ota_base64_encode(img, c0_len, b64_0, sizeof(b64_0)) > 0);
    snprintf(cmd, sizeof(cmd), "$OTA:DATA 1 %s %s", crc0, b64_0);
    TEST_CHECK(ota_proto_handle_line(&ctx, cmd) == OTA_PROTO_ERR_SEQ_MISMATCH);

    /* Corrupt CRC32 */
    snprintf(cmd, sizeof(cmd), "$OTA:DATA 0 deadbeef %s", b64_0);
    TEST_CHECK(ota_proto_handle_line(&ctx, cmd) == OTA_PROTO_ERR_CRC_MISMATCH);

    /* Corrupt Base64 */
    snprintf(cmd, sizeof(cmd), "$OTA:DATA 0 %s $$$$", crc0);
    TEST_CHECK(ota_proto_handle_line(&ctx, cmd) == OTA_PROTO_ERR_BASE64_INVALID);

    /* Valid retry of seq 0 succeeds */
    snprintf(cmd, sizeof(cmd), "$OTA:DATA 0 %s %s", crc0, b64_0);
    TEST_CHECK(ota_proto_handle_line(&ctx, cmd) == OTA_PROTO_OK);

    /* Premature END (missing remaining 63 bytes) */
    TEST_CHECK(ota_proto_handle_line(&ctx, "$OTA:END") == OTA_PROTO_ERR_SIZE_INVALID);

    /* Oversized chunk exceeding expected_size */
    char crc_big[9], b64_big[200];
    ota_u32_to_hex8(ota_crc32(img, 64), crc_big);
    TEST_CHECK(ota_base64_encode(img, 64, b64_big, sizeof(b64_big)) > 0);
    snprintf(cmd, sizeof(cmd), "$OTA:DATA 1 %s %s", crc_big, b64_big);
    TEST_CHECK(ota_proto_handle_line(&ctx, cmd) == OTA_PROTO_ERR_SIZE_INVALID);

    /* Valid tail (63 unaligned bytes) */
    char crc1[9], b64_1[200];
    ota_u32_to_hex8(ota_crc32(img + c0_len, sizeof(img) - c0_len), crc1);
    TEST_CHECK(ota_base64_encode(img + c0_len, sizeof(img) - c0_len, b64_1, sizeof(b64_1)) > 0);
    snprintf(cmd, sizeof(cmd), "$OTA:DATA 1 %s %s", crc1, b64_1);
    TEST_CHECK(ota_proto_handle_line(&ctx, cmd) == OTA_PROTO_OK);

    /* APPLY before END must fail */
    TEST_CHECK(ota_proto_handle_line(&ctx, "$OTA:APPLY") == OTA_PROTO_ERR_SESSION_MISSING);

    /* Simulate Staging bitflip before END -> HASH_MISMATCH */
    sim.memory[(OTA_STAGING_ADDR - OTA_FLASH_BASE) + 16] ^= 0x02U;
    TEST_CHECK(ota_proto_handle_line(&ctx, "$OTA:END") == OTA_PROTO_ERR_HASH_MISMATCH);
    TEST_CHECK(ota_proto_handle_line(&ctx, "$OTA:APPLY") == OTA_PROTO_ERR_SESSION_MISSING);

    /* ABORT resets session cleanly */
    TEST_CHECK(ota_proto_handle_line(&ctx, "$OTA:ABORT") == OTA_PROTO_OK);
    TEST_CHECK(!ctx.session_active);
    printf("  [PASS] protocol corruption, out-of-order, unaligned tail & abort\n");
}

/* 10. Industrial safety interlocks (motion/spindle active, TRIAL_BOOT lock, missing/corrupt backup) */
static void test_safety_interlocks (void)
{
    const ota_flash_hal_t *flash = NULL;
    setup_baseline(&flash, 1024, 0x88, 512, 0x99);

    ota_proto_callbacks_t cb = { capture_write, cb_machine_idle, cb_spindle_off };
    ota_proto_ctx_t ctx;
    sim.app_mode_guards = true;
    ota_proto_init(&ctx, flash, &cb);

    uint8_t img[512];
    build_valid_app_image(img, sizeof(img), 0xAB);
    uint8_t sha[32];
    char sha_hex[65];
    ota_sha256_compute(img, sizeof(img), sha);
    ota_bytes_to_hex(sha, 32, sha_hex);

    char begin_cmd[OTA_EFFECTIVE_LINE_BUFFER_SIZE];
    snprintf(begin_cmd, sizeof(begin_cmd), "$OTA:BEGIN %lu %s 1.5.0", (unsigned long)sizeof(img), sha_hex);

    /* Block BEGIN while machine is running */
    g_machine_idle = false;
    g_spindle_off = true;
    TEST_CHECK(ota_proto_handle_line(&ctx, begin_cmd) == OTA_PROTO_ERR_NOT_IDLE);

    /* Block BEGIN while spindle is running */
    g_machine_idle = true;
    g_spindle_off = false;
    TEST_CHECK(ota_proto_handle_line(&ctx, begin_cmd) == OTA_PROTO_ERR_NOT_IDLE);

    /* Block ROLLBACK when no backup exists */
    g_machine_idle = true;
    g_spindle_off = true;
    TEST_CHECK(ota_proto_handle_line(&ctx, "$OTA:ROLLBACK") == OTA_PROTO_ERR_NO_BACKUP);

    /* Block ROLLBACK while spindle is spinning even if idle */
    g_spindle_off = false;
    TEST_CHECK(ota_proto_handle_line(&ctx, "$OTA:ROLLBACK") == OTA_PROTO_ERR_NOT_IDLE);
    g_spindle_off = true;

    /* Invalid Staging vector table rejected by bootloader */
    uint8_t bad_vec[512];
    memset(bad_vec, 0x55, sizeof(bad_vec)); /* SP = 0x55555555 (invalid!) */
    ota_proto_init(&ctx, flash, &cb);
    upload_and_stage(&ctx, bad_vec, sizeof(bad_vec), "1.5.1-badvec");

    sim.app_mode_guards = false;
    ota_meta_t meta;
    TEST_CHECK(ota_bootloader_process(flash, &meta) == OTA_BOOT_JUMP_APP);
    TEST_CHECK(meta.state == OTA_STATE_IDLE);
    TEST_CHECK(meta.rollback_reason == OTA_RB_STAGING_CORRUPT);
    assert_region_fill(flash, OTA_ACTIVE_ADDR, 32, 64, 0x88);

    /* IWDG must have been fed during hash/copy operations */
    TEST_CHECK(sim.iwdg_feeds > 0U);
    printf("  [PASS] safety interlocks (idle/spindle/no-backup/bad-vector/IWDG)\n");
}

/* 11. App-mode protection guards block direct writes/erases outside Staging+Meta */
static void test_app_mode_flash_guards (void)
{
    const ota_flash_hal_t *flash = NULL;
    setup_baseline(&flash, 512, 0x11, 512, 0x22);

    sim.app_mode_guards = true;
    uint8_t dummy[OTA_FLASH_WORD_SIZE];
    memset(dummy, 0x00, sizeof(dummy));

    uint32_t protected_addrs[] = {
        OTA_BOOTLOADER_ADDR,
        OTA_ACTIVE_ADDR,
        OTA_NVS_BACKUP_ADDR,
        OTA_BACKUP_ADDR,
        OTA_NVS_PRIMARY_ADDR
    };
    for (size_t i = 0; i < sizeof(protected_addrs) / sizeof(protected_addrs[0]); i++) {
        TEST_CHECK(!flash->write_flashword(protected_addrs[i], dummy));
        TEST_CHECK(!flash->erase_sector(protected_addrs[i]));
    }
    /* Unaligned write rejected */
    TEST_CHECK(!flash->write_flashword(OTA_STAGING_ADDR + 4U, dummy));
    printf("  [PASS] app-mode flash protection guards\n");
}

/* 12. Metadata sector erase safety: never erase mid-transition (non-IDLE), compact proactively in IDLE */
static void test_meta_erase_powerloss_in_non_idle_probe (void)
{
    const ota_flash_hal_t *flash = NULL;
    setup_baseline(&flash, 1024, 0xAA, 512, 0xBB);

    ota_meta_t meta;
    TEST_CHECK(ota_meta_load(flash, &meta, NULL));

    /* Fill metadata sector to the very last slot while keeping non-IDLE state (APPLYING) */
    meta.state = OTA_STATE_APPLYING;
    for (uint32_t i = 1; i < OTA_META_MAX_RECORDS; i++) {
        TEST_CHECK(ota_meta_append(flash, &meta));
    }

    /* Next append while APPLYING MUST fail WITHOUT erasing metadata sector */
    sim.fault = OTA_FAULT_POWERLOSS_ON_META_ERASE;
    sim.fault_triggered = false;
    meta.state = OTA_STATE_TRIAL_BOOT;
    bool ok = ota_meta_append(flash, &meta);
    TEST_CHECK(!ok);
    TEST_CHECK(!sim.fault_triggered); /* erase_sector must NEVER have been called */

    ota_meta_t after;
    TEST_CHECK(ota_meta_load(flash, &after, NULL));
    TEST_CHECK(after.state == OTA_STATE_APPLYING);

    /* Now verify proactive compaction in IDLE before reserve headroom is consumed */
    setup_baseline(&flash, 1024, 0xAA, 512, 0xBB);
    TEST_CHECK(ota_meta_load(flash, &meta, NULL));
    meta.state = OTA_STATE_IDLE;
    for (uint32_t i = 1; i < (OTA_META_MAX_RECORDS - OTA_META_RESERVE_RECORDS) + 2U; i++) {
        TEST_CHECK(ota_meta_append(flash, &meta));
    }
    uint32_t slot_idx = 999U;
    TEST_CHECK(ota_meta_load(flash, &after, &slot_idx));
    TEST_CHECK(slot_idx < OTA_META_RESERVE_RECORDS); /* compacted back near slot 0 */
    printf("  [PASS] metadata non-IDLE erase blocked & IDLE proactive compaction verified\n");
}

int main (void)
{
    printf("Running OTA Industrial Reliability Test Suite...\n");
    test_powerloss_backup_write_half();
    test_powerloss_nvs_backup_erase();
    test_powerloss_apply_erase_recovers();
    test_powerloss_apply_write_half_recovers();
    test_powerloss_apply_with_corrupt_staging_rolls_back();
    test_powerloss_rollback_erase_recovers();
    test_powerloss_nvs_restore_erase_recovers();
    test_metadata_torn_write_and_wraparound();
    test_protocol_corrupt_and_out_of_order();
    test_safety_interlocks();
    test_app_mode_flash_guards();
    test_meta_erase_powerloss_in_non_idle_probe();
    printf("All 12 OTA reliability tests passed.\n");
    return 0;
}
