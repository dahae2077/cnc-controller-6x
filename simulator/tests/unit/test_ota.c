#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TEST_CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "TEST_CHECK failed at %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

#include "ota_config.h"
#include "ota_crypto.h"
#include "ota_meta.h"
#include "ota_protocol.h"
#include "ota_sim_flash.h"

static ota_sim_flash_t sim;
static char resp_buf[1024];
static void capture_write (const char *s)
{
    size_t cur = strlen(resp_buf);
    size_t rem = sizeof(resp_buf) - cur - 1U;
    strncat(resp_buf, s, rem);
}

static bool always_true (void) { return true; }

static void reset_resp (void)
{
    resp_buf[0] = '\0';
}

/* Spec Section 6 Golden Test Vectors */
static void test_golden_vectors (void)
{
    const uint8_t v1[] = "1234";
    char b64[32];
    size_t n = ota_base64_encode(v1, 4, b64, sizeof(b64));
    TEST_CHECK(n == 8);
    TEST_CHECK(strcmp(b64, "MTIzNA==") == 0);

    uint8_t dec[16];
    size_t dec_len = 0;
    TEST_CHECK(ota_base64_decode(b64, n, dec, sizeof(dec), &dec_len));
    TEST_CHECK(dec_len == 4 && memcmp(dec, v1, 4) == 0);

    char crc_hex[9];
    ota_u32_to_hex8(ota_crc32(v1, 4), crc_hex);
    TEST_CHECK(strcmp(crc_hex, "9be3e0a3") == 0);

    const uint8_t v2[] = "123456789";
    ota_u32_to_hex8(ota_crc32(v2, 9), crc_hex);
    TEST_CHECK(strcmp(crc_hex, "cbf43926") == 0);

    uint8_t sha[32];
    char sha_hex[65];
    ota_sha256_compute(v2, 9, sha);
    ota_bytes_to_hex(sha, 32, sha_hex);
    TEST_CHECK(strcmp(sha_hex, "15e2b0d3c33891ebb0f1ef609ec419420c20e320ce94c65fbc8c3312448eb225") == 0);

    /* Strict Base64 rejections */
    TEST_CHECK(!ota_base64_decode("MTI\n", 4, dec, sizeof(dec), &dec_len));
    TEST_CHECK(!ota_base64_decode("MTI!", 4, dec, sizeof(dec), &dec_len));
    TEST_CHECK(!ota_base64_decode("MTIz", 3, dec, sizeof(dec), &dec_len));
    TEST_CHECK(!ota_base64_decode("MT=A", 4, dec, sizeof(dec), &dec_len));
}

static void test_staging_range_guard (void)
{
    TEST_CHECK(ota_is_staging_addr_valid(OTA_STAGING_ADDR, 32));
    TEST_CHECK(ota_is_staging_addr_valid(OTA_STAGING_ADDR + OTA_SLOT_SIZE - 32, 32));
    TEST_CHECK(!ota_is_staging_addr_valid(OTA_BOOTLOADER_ADDR, 32));
    TEST_CHECK(!ota_is_staging_addr_valid(OTA_ACTIVE_ADDR, 32));
    TEST_CHECK(!ota_is_staging_addr_valid(OTA_META_ADDR, 32));
    TEST_CHECK(!ota_is_staging_addr_valid(OTA_NVS_BACKUP_ADDR, 32));
    TEST_CHECK(!ota_is_staging_addr_valid(OTA_BACKUP_ADDR, 32));
    TEST_CHECK(!ota_is_staging_addr_valid(OTA_NVS_PRIMARY_ADDR, 32));
    TEST_CHECK(!ota_is_staging_addr_valid(OTA_STAGING_ADDR + OTA_SLOT_SIZE, 32));
    TEST_CHECK(!ota_is_staging_addr_valid(OTA_STAGING_ADDR, 0));
    TEST_CHECK(!ota_is_staging_addr_valid(0xFFFFFFF0UL, 32));
}

static void upload_dummy_image (ota_proto_ctx_t *ctx, const uint8_t *img, uint32_t size, const char *ver)
{
    uint8_t sha[32];
    char sha_hex[65];
    ota_sha256_compute(img, size, sha);
    ota_bytes_to_hex(sha, 32, sha_hex);

    char cmd[OTA_EFFECTIVE_LINE_BUFFER_SIZE];
    reset_resp();
    int written = snprintf(cmd, sizeof(cmd), "$OTA:BEGIN %lu %s %s", (unsigned long)size, sha_hex, ver);
    TEST_CHECK(written > 0 && (size_t)written <= (OTA_EFFECTIVE_LINE_BUFFER_SIZE - 1U));
    TEST_CHECK(ota_proto_handle_line(ctx, cmd) == OTA_PROTO_OK);

    unsigned long negotiated_chunk = 0;
    unsigned long negotiated_slot = 0;
    int parsed = sscanf(resp_buf, "ok OTA %lu %lu", &negotiated_chunk, &negotiated_slot);
    TEST_CHECK(parsed == 2);
    char expected_resp[64];
    snprintf(expected_resp, sizeof(expected_resp), "ok OTA %lu %lu\r\n", negotiated_chunk, negotiated_slot);
    TEST_CHECK(strcmp(resp_buf, expected_resp) == 0);
    TEST_CHECK(negotiated_chunk == OTA_MAX_CHUNK_BYTES);
    TEST_CHECK(negotiated_slot == OTA_SLOT_SIZE);
    TEST_CHECK(negotiated_chunk >= OTA_FLASH_WORD_SIZE);
    TEST_CHECK((negotiated_chunk % OTA_FLASH_WORD_SIZE) == 0UL);

    uint32_t seq = 0;
    for (uint32_t off = 0; off < size; off += (uint32_t)negotiated_chunk) {
        uint32_t n = (size - off > (uint32_t)negotiated_chunk) ? (uint32_t)negotiated_chunk : (size - off);
        char crc_hex[9];
        ota_u32_to_hex8(ota_crc32(img + off, n), crc_hex);
        char b64[720];
        TEST_CHECK(ota_base64_encode(img + off, n, b64, sizeof(b64)) > 0);
        written = snprintf(cmd, sizeof(cmd), "$OTA:DATA %lu %s %s", (unsigned long)seq, crc_hex, b64);
        TEST_CHECK(written > 0 && (size_t)written <= (OTA_EFFECTIVE_LINE_BUFFER_SIZE - 1U));

        reset_resp();
        TEST_CHECK(ota_proto_handle_line(ctx, cmd) == OTA_PROTO_OK);

        /* Idempotent re-send of the same seq */
        reset_resp();
        TEST_CHECK(ota_proto_handle_line(ctx, cmd) == OTA_PROTO_OK);
        seq++;
    }

    reset_resp();
    TEST_CHECK(ota_proto_handle_line(ctx, "$OTA:END") == OTA_PROTO_OK);
    TEST_CHECK(strcmp(resp_buf, "ok VERIFIED\r\n") == 0);
}

static void test_identity_and_status (void)
{
    ota_sim_flash_init(&sim);
    const ota_flash_hal_t *flash = ota_sim_flash_bind(&sim);

    ota_proto_callbacks_t cb = { capture_write, always_true, always_true };
    ota_proto_ctx_t ctx;
    ota_proto_init(&ctx, flash, &cb);

    char id[160];
    ota_proto_format_identity(id, sizeof(id));
    TEST_CHECK(strstr(id, "BOARD:cnc-controller-6x") != NULL);
    TEST_CHECK(strstr(id, "MCU:stm32h743") != NULL);
    TEST_CHECK(strstr(id, "OTA:1") != NULL);
    TEST_CHECK(strstr(id, "SLOT:524288") != NULL);

    reset_resp();
    TEST_CHECK(ota_proto_handle_line(&ctx, "$OTA:STATUS") == OTA_PROTO_OK);
    TEST_CHECK(strstr(resp_buf, "[OTA:STATE=IDLE|") != NULL);
    TEST_CHECK(strstr(resp_buf, "SLOT=524288]") != NULL);
    TEST_CHECK(strstr(resp_buf, "\r\nok\r\n") != NULL);
}

static void test_happy_path_and_manual_rollback (void)
{
    ota_sim_flash_init(&sim);
    const ota_flash_hal_t *flash = ota_sim_flash_bind(&sim);

    /* Seed v1.0.0 Active App (0xAA) and NVS (0x11) */
    uint8_t nvs_v1[1024];
    memset(nvs_v1, 0x11, sizeof(nvs_v1));
    ota_sim_flash_make_dummy_app(&sim, OTA_ACTIVE_ADDR, 1024, 0xAA);
    ota_sim_flash_write_raw(&sim, OTA_NVS_PRIMARY_ADDR, nvs_v1, sizeof(nvs_v1));

    ota_meta_t meta;
    ota_meta_init_default(&meta);
    meta.active_size = 1024;
    ota_hash_region(flash, OTA_ACTIVE_ADDR, 1024, meta.active_sha256);
    TEST_CHECK(ota_meta_append(flash, &meta));

    /* Build v1.1.0 image (0xBB) */
    uint8_t new_img[1024];
    memset(new_img, 0xBB, sizeof(new_img));
    uint32_t sp = 0x24070000UL, entry = OTA_ACTIVE_ADDR + 0x201UL;
    memcpy(new_img, &sp, 4U);
    memcpy(new_img + 4U, &entry, 4U);

    ota_proto_callbacks_t cb = { capture_write, always_true, always_true };
    ota_proto_ctx_t ctx;
    sim.app_mode_guards = true;
    ota_proto_init(&ctx, flash, &cb);

    upload_dummy_image(&ctx, new_img, sizeof(new_img), "1.1.0");

    reset_resp();
    TEST_CHECK(ota_proto_handle_line(&ctx, "$OTA:APPLY") == OTA_PROTO_OK);
    TEST_CHECK(strcmp(resp_buf, "ok REBOOTING\r\n") == 0);
    TEST_CHECK(ctx.pending_reboot);

    /* Bootloader runs with full flash privileges */
    sim.app_mode_guards = false;
    TEST_CHECK(ota_bootloader_process(flash, &meta) == OTA_BOOT_JUMP_APP);
    TEST_CHECK(meta.state == OTA_STATE_TRIAL_BOOT);
    TEST_CHECK(meta.boot_attempts == 1);
    TEST_CHECK(sim.iwdg_enabled);

    /* App boots in TRIAL_BOOT: motion must be locked */
    sim.app_mode_guards = true;
    ota_proto_init(&ctx, flash, &cb);
    TEST_CHECK(ota_proto_is_motion_locked(&ctx));

    /* Confirm update */
    reset_resp();
    TEST_CHECK(ota_proto_handle_line(&ctx, "$OTA:CONFIRM") == OTA_PROTO_OK);
    TEST_CHECK(strcmp(resp_buf, "ok CONFIRMED\r\n") == 0);
    TEST_CHECK(!ota_proto_is_motion_locked(&ctx));

    /* Simulate v1.1.0 modifying NVS to 0x22 */
    uint8_t nvs_v2[1024];
    memset(nvs_v2, 0x22, sizeof(nvs_v2));
    ota_sim_flash_write_raw(&sim, OTA_NVS_PRIMARY_ADDR, nvs_v2, sizeof(nvs_v2));

    /* Manual rollback restores BOTH v1.0.0 firmware AND v1.0.0 NVS (0x11) */
    reset_resp();
    TEST_CHECK(ota_proto_handle_line(&ctx, "$OTA:ROLLBACK") == OTA_PROTO_OK);
    TEST_CHECK(strcmp(resp_buf, "ok REBOOTING\r\n") == 0);

    sim.app_mode_guards = false;
    TEST_CHECK(ota_bootloader_process(flash, &meta) == OTA_BOOT_JUMP_APP);
    TEST_CHECK(meta.state == OTA_STATE_ROLLED_BACK);
    TEST_CHECK(meta.rollback_reason == OTA_RB_MANUAL);
    TEST_CHECK(strcmp(meta.active_version, "1.0.0") == 0);

    uint8_t check_app[16], check_nvs[16];
    TEST_CHECK(flash->read(OTA_ACTIVE_ADDR + 32, check_app, sizeof(check_app)));
    TEST_CHECK(flash->read(OTA_NVS_PRIMARY_ADDR, check_nvs, sizeof(check_nvs)));
    TEST_CHECK(check_app[0] == 0xAA);
    TEST_CHECK(check_nvs[0] == 0x11);
}

static void test_auto_rollback_on_trial_boot_limit (void)
{
    ota_sim_flash_init(&sim);
    const ota_flash_hal_t *flash = ota_sim_flash_bind(&sim);

    ota_sim_flash_make_dummy_app(&sim, OTA_ACTIVE_ADDR, 512, 0xCC);
    uint8_t nvs_orig[512];
    memset(nvs_orig, 0x33, sizeof(nvs_orig));
    ota_sim_flash_write_raw(&sim, OTA_NVS_PRIMARY_ADDR, nvs_orig, sizeof(nvs_orig));

    ota_meta_t meta;
    ota_meta_init_default(&meta);
    meta.active_size = 512;
    ota_hash_region(flash, OTA_ACTIVE_ADDR, 512, meta.active_sha256);
    TEST_CHECK(ota_meta_append(flash, &meta));

    uint8_t bad_img[512];
    memset(bad_img, 0xDD, sizeof(bad_img));
    uint32_t sp = 0x24070000UL, entry = OTA_ACTIVE_ADDR + 0x201UL;
    memcpy(bad_img, &sp, 4U);
    memcpy(bad_img + 4U, &entry, 4U);

    ota_proto_callbacks_t cb = { capture_write, always_true, always_true };
    ota_proto_ctx_t ctx;
    sim.app_mode_guards = true;
    ota_proto_init(&ctx, flash, &cb);
    upload_dummy_image(&ctx, bad_img, sizeof(bad_img), "2.0.0-bad");
    TEST_CHECK(ota_proto_handle_line(&ctx, "$OTA:APPLY") == OTA_PROTO_OK);

    sim.app_mode_guards = false;
    /* Attempt 1, 2, 3 without $OTA:CONFIRM */
    TEST_CHECK(ota_bootloader_process(flash, &meta) == OTA_BOOT_JUMP_APP);
    TEST_CHECK(meta.state == OTA_STATE_TRIAL_BOOT && meta.boot_attempts == 1);
    TEST_CHECK(ota_bootloader_process(flash, &meta) == OTA_BOOT_JUMP_APP);
    TEST_CHECK(meta.state == OTA_STATE_TRIAL_BOOT && meta.boot_attempts == 2);
    TEST_CHECK(ota_bootloader_process(flash, &meta) == OTA_BOOT_JUMP_APP);
    TEST_CHECK(meta.state == OTA_STATE_TRIAL_BOOT && meta.boot_attempts == 3);

    /* Attempt 4 triggers automatic rollback */
    TEST_CHECK(ota_bootloader_process(flash, &meta) == OTA_BOOT_JUMP_APP);
    TEST_CHECK(meta.state == OTA_STATE_ROLLED_BACK);
    TEST_CHECK(meta.rollback_reason == OTA_RB_BOOT_LIMIT);

    uint8_t check[16];
    TEST_CHECK(flash->read(OTA_ACTIVE_ADDR + 32, check, sizeof(check)));
    TEST_CHECK(check[0] == 0xCC);
}

static void test_powerloss_recovery_backing_up (void)
{
    ota_sim_flash_init(&sim);
    const ota_flash_hal_t *flash = ota_sim_flash_bind(&sim);

    ota_sim_flash_make_dummy_app(&sim, OTA_ACTIVE_ADDR, 512, 0x55);
    ota_meta_t meta;
    ota_meta_init_default(&meta);
    meta.active_size = 512;
    ota_hash_region(flash, OTA_ACTIVE_ADDR, 512, meta.active_sha256);
    TEST_CHECK(ota_meta_append(flash, &meta));

    uint8_t new_img[512];
    memset(new_img, 0x66, sizeof(new_img));
    uint32_t sp = 0x24070000UL, entry = OTA_ACTIVE_ADDR + 0x201UL;
    memcpy(new_img, &sp, 4U);
    memcpy(new_img + 4U, &entry, 4U);

    ota_proto_callbacks_t cb = { capture_write, always_true, always_true };
    ota_proto_ctx_t ctx;
    sim.app_mode_guards = true;
    ota_proto_init(&ctx, flash, &cb);
    upload_dummy_image(&ctx, new_img, sizeof(new_img), "1.2.0");
    TEST_CHECK(ota_proto_handle_line(&ctx, "$OTA:APPLY") == OTA_PROTO_OK);

    /* Inject power-loss during backup erase; Active must remain untouched */
    sim.app_mode_guards = false;
    sim.fault = OTA_FAULT_POWERLOSS_ON_BACKUP_ERASE;
    TEST_CHECK(ota_bootloader_process(flash, &meta) == OTA_BOOT_JUMP_APP);
    TEST_CHECK(meta.state == OTA_STATE_IDLE);
    TEST_CHECK(meta.rollback_reason == OTA_RB_ACTIVE_CORRUPT);

    uint8_t check[16];
    TEST_CHECK(flash->read(OTA_ACTIVE_ADDR + 32, check, sizeof(check)));
    TEST_CHECK(check[0] == 0x55);
}

static void test_chunk_negotiation_fits_line_buffer (void)
{
    ota_sim_flash_init(&sim);
    const ota_flash_hal_t *flash = ota_sim_flash_bind(&sim);

    ota_proto_callbacks_t cb = { capture_write, always_true, always_true };
    ota_proto_ctx_t ctx;
    sim.app_mode_guards = true;
    ota_proto_init(&ctx, flash, &cb);

    /* Stream multiple full OTA_MAX_CHUNK_BYTES chunks (seq = 0, 1, 2) */
    uint8_t multi_img[3U * OTA_MAX_CHUNK_BYTES];
    for (size_t i = 0; i < sizeof(multi_img); i++)
        multi_img[i] = (uint8_t)((i * 37U + 13U) & 0xFFU);

    uint8_t sha[32];
    char sha_hex[65];
    ota_sha256_compute(multi_img, (uint32_t)sizeof(multi_img), sha);
    ota_bytes_to_hex(sha, 32, sha_hex);

    char cmd[OTA_EFFECTIVE_LINE_BUFFER_SIZE];
    int written = snprintf(cmd, sizeof(cmd), "$OTA:BEGIN %lu %s %s",
                           (unsigned long)sizeof(multi_img), sha_hex, "1.3.0");
    TEST_CHECK(written > 0 && (size_t)written <= (OTA_EFFECTIVE_LINE_BUFFER_SIZE - 1U));
    TEST_CHECK(strlen(cmd) <= (OTA_EFFECTIVE_LINE_BUFFER_SIZE - 1U));

    reset_resp();
    TEST_CHECK(ota_proto_handle_line(&ctx, cmd) == OTA_PROTO_OK);

    unsigned long negotiated_chunk = 0;
    unsigned long negotiated_slot = 0;
    int parsed = sscanf(resp_buf, "ok OTA %lu %lu", &negotiated_chunk, &negotiated_slot);
    TEST_CHECK(parsed == 2);
    char expected_resp[64];
    snprintf(expected_resp, sizeof(expected_resp), "ok OTA %lu %lu\r\n", negotiated_chunk, negotiated_slot);
    TEST_CHECK(strcmp(resp_buf, expected_resp) == 0);
    TEST_CHECK(negotiated_chunk == OTA_MAX_CHUNK_BYTES);
    TEST_CHECK(negotiated_slot == OTA_SLOT_SIZE);
    TEST_CHECK(negotiated_chunk >= OTA_FLASH_WORD_SIZE);
    TEST_CHECK((negotiated_chunk % OTA_FLASH_WORD_SIZE) == 0UL);

    for (uint32_t seq = 0; seq < 3U; seq++) {
        uint32_t off = seq * (uint32_t)OTA_MAX_CHUNK_BYTES;
        uint8_t *chunk = multi_img + off;
        char crc_hex[9];
        ota_u32_to_hex8(ota_crc32(chunk, (size_t)OTA_MAX_CHUNK_BYTES), crc_hex);
        char b64[720];
        TEST_CHECK(ota_base64_encode(chunk, (size_t)OTA_MAX_CHUNK_BYTES, b64, sizeof(b64)) > 0);
        written = snprintf(cmd, sizeof(cmd), "$OTA:DATA %lu %s %s",
                           (unsigned long)seq, crc_hex, b64);
        TEST_CHECK(written > 0 && (size_t)written <= (OTA_EFFECTIVE_LINE_BUFFER_SIZE - 1U));
        TEST_CHECK(strlen(cmd) <= (OTA_EFFECTIVE_LINE_BUFFER_SIZE - 1U));

        reset_resp();
        TEST_CHECK(ota_proto_handle_line(&ctx, cmd) == OTA_PROTO_OK);
        snprintf(expected_resp, sizeof(expected_resp), "ok %lu\r\n", (unsigned long)seq);
        TEST_CHECK(strcmp(resp_buf, expected_resp) == 0);
    }

    reset_resp();
    TEST_CHECK(ota_proto_handle_line(&ctx, "$OTA:END") == OTA_PROTO_OK);
    TEST_CHECK(strcmp(resp_buf, "ok VERIFIED\r\n") == 0);

    /* Worst-case high sequence number (OTA_SLOT_SIZE / OTA_MAX_CHUNK_BYTES) - 1 */
    ota_proto_init(&ctx, flash, &cb);
    uint32_t high_seq = (uint32_t)(OTA_SLOT_SIZE / OTA_MAX_CHUNK_BYTES) - 1U;
    uint32_t high_offset = high_seq * (uint32_t)OTA_MAX_CHUNK_BYTES;
    uint32_t total_size = high_offset + (uint32_t)OTA_MAX_CHUNK_BYTES;
    TEST_CHECK(total_size <= OTA_SLOT_SIZE);

    written = snprintf(cmd, sizeof(cmd), "$OTA:BEGIN %lu %s %s",
                       (unsigned long)total_size, sha_hex, "1.3.1");
    TEST_CHECK(written > 0 && (size_t)written <= (OTA_EFFECTIVE_LINE_BUFFER_SIZE - 1U));
    reset_resp();
    TEST_CHECK(ota_proto_handle_line(&ctx, cmd) == OTA_PROTO_OK);

    ctx.expected_size = total_size;
    ctx.next_seq = high_seq;
    ctx.last_written_seq = high_seq - 1U;
    ctx.has_written_seq = true;
    ctx.bytes_received = high_offset;
    ctx.fw_addr = OTA_STAGING_ADDR + high_offset;
    ctx.fw_pos = 0U;
    TEST_CHECK(ota_is_staging_addr_valid(ctx.fw_addr, (uint32_t)OTA_MAX_CHUNK_BYTES));

    uint8_t full_chunk[OTA_MAX_CHUNK_BYTES];
    for (size_t i = 0; i < sizeof(full_chunk); i++)
        full_chunk[i] = (uint8_t)((i ^ 0xA5U) & 0xFFU);

    char crc_hex[9];
    ota_u32_to_hex8(ota_crc32(full_chunk, sizeof(full_chunk)), crc_hex);
    char b64[720];
    TEST_CHECK(ota_base64_encode(full_chunk, sizeof(full_chunk), b64, sizeof(b64)) > 0);
    written = snprintf(cmd, sizeof(cmd), "$OTA:DATA %lu %s %s",
                       (unsigned long)high_seq, crc_hex, b64);
    TEST_CHECK(written > 0 && (size_t)written <= (OTA_EFFECTIVE_LINE_BUFFER_SIZE - 1U));
    TEST_CHECK(strlen(cmd) <= (OTA_EFFECTIVE_LINE_BUFFER_SIZE - 1U));

    reset_resp();
    TEST_CHECK(ota_proto_handle_line(&ctx, cmd) == OTA_PROTO_OK);
    snprintf(expected_resp, sizeof(expected_resp), "ok %lu\r\n", (unsigned long)high_seq);
    TEST_CHECK(strcmp(resp_buf, expected_resp) == 0);
}

int main (void)
{
    test_golden_vectors();
    test_staging_range_guard();
    test_identity_and_status();
    test_happy_path_and_manual_rollback();
    test_auto_rollback_on_trial_boot_limit();
    test_powerloss_recovery_backing_up();
    test_chunk_negotiation_fits_line_buffer();
    printf("All OTA unit tests passed.\n");
    return 0;
}
