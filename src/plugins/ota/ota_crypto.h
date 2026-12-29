/*
  ota_crypto.h - CRC32, SHA-256, RFC 4648 Base64, and hex utilities for OTA
*/

#ifndef _OTA_CRYPTO_H_
#define _OTA_CRYPTO_H_

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

typedef struct {
    uint32_t state[8];
    uint64_t bitlen;
    uint32_t datalen;
    uint8_t  data[64];
} ota_sha256_ctx_t;

/* CRC-32 / ISO-HDLC (IEEE 802.3, poly 0xEDB88320, init 0xFFFFFFFF, xorout 0xFFFFFFFF) */
uint32_t ota_crc32 (const uint8_t *data, size_t len);
uint32_t ota_crc32_update (uint32_t crc, const uint8_t *data, size_t len);

/* SHA-256 (FIPS 180-4) */
void ota_sha256_init (ota_sha256_ctx_t *ctx);
void ota_sha256_update (ota_sha256_ctx_t *ctx, const uint8_t *data, size_t len);
void ota_sha256_final (ota_sha256_ctx_t *ctx, uint8_t out[32]);
void ota_sha256_compute (const uint8_t *data, size_t len, uint8_t out[32]);

/* Strict RFC 4648 Base64 (no newlines, strict char & padding validation) */
size_t ota_base64_encode (const uint8_t *in, size_t in_len, char *out, size_t out_cap);
bool   ota_base64_decode (const char *in, size_t in_len, uint8_t *out, size_t out_cap, size_t *out_len);

/* Formatting & parsing helpers */
void ota_bytes_to_hex (const uint8_t *in, size_t len, char *out);
bool ota_hex_to_bytes (const char *hex, uint8_t *out, size_t out_len);
void ota_u32_to_hex8 (uint32_t val, char out[9]);
bool ota_parse_hex_u32 (const char *hex, size_t len, uint32_t *out);
bool ota_parse_u32 (const char *s, uint32_t *out);

#endif /* _OTA_CRYPTO_H_ */
