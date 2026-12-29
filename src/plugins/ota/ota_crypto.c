/*
  ota_crypto.c - CRC32, SHA-256, RFC 4648 Base64, and hex utilities for OTA
*/

#include "ota_crypto.h"
#include <string.h>

/* ---------------- CRC-32 (IEEE 802.3 / ISO-HDLC) ---------------- */

uint32_t ota_crc32_update (uint32_t crc, const uint8_t *data, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        crc ^= (uint32_t)data[i];
        for (int b = 0; b < 8; b++) {
            uint32_t mask = -(crc & 1U);
            crc = (crc >> 1) ^ (0xEDB88320UL & mask);
        }
    }
    return crc;
}

uint32_t ota_crc32 (const uint8_t *data, size_t len)
{
    uint32_t crc = 0xFFFFFFFFUL;
    if (data && len)
        crc = ota_crc32_update(crc, data, len);
    return ~crc;
}

/* ---------------- SHA-256 (FIPS 180-4) ---------------- */

#define ROTR32(x, n) (((x) >> (n)) | ((x) << (32U - (n))))
#define CH(x, y, z)  (((x) & (y)) ^ (~(x) & (z)))
#define MAJ(x, y, z) (((x) & (y)) ^ ((x) & (z)) ^ ((y) & (z)))
#define EP0(x)       (ROTR32(x, 2) ^ ROTR32(x, 13) ^ ROTR32(x, 22))
#define EP1(x)       (ROTR32(x, 6) ^ ROTR32(x, 11) ^ ROTR32(x, 25))
#define SIG0(x)      (ROTR32(x, 7) ^ ROTR32(x, 18) ^ ((x) >> 3))
#define SIG1(x)      (ROTR32(x, 17) ^ ROTR32(x, 19) ^ ((x) >> 10))

static const uint32_t sha256_k[64] = {
    0x428a2f98UL,0x71374491UL,0xb5c0fbcfUL,0xe9b5dba5UL,0x3956c25bUL,0x59f111f1UL,0x923f82a4UL,0xab1c5ed5UL,
    0xd807aa98UL,0x12835b01UL,0x243185beUL,0x550c7dc3UL,0x72be5d74UL,0x80deb1feUL,0x9bdc06a7UL,0xc19bf174UL,
    0xe49b69c1UL,0xefbe4786UL,0x0fc19dc6UL,0x240ca1ccUL,0x2de92c6fUL,0x4a7484aaUL,0x5cb0a9dcUL,0x76f988daUL,
    0x983e5152UL,0xa831c66dUL,0xb00327c8UL,0xbf597fc7UL,0xc6e00bf3UL,0xd5a79147UL,0x06ca6351UL,0x14292967UL,
    0x27b70a85UL,0x2e1b2138UL,0x4d2c6dfcUL,0x53380d13UL,0x650a7354UL,0x766a0abbUL,0x81c2c92eUL,0x92722c85UL,
    0xa2bfe8a1UL,0xa81a664bUL,0xc24b8b70UL,0xc76c51a3UL,0xd192e819UL,0xd6990624UL,0xf40e3585UL,0x106aa070UL,
    0x19a4c116UL,0x1e376c08UL,0x2748774cUL,0x34b0bcb5UL,0x391c0cb3UL,0x4ed8aa4aUL,0x5b9cca4fUL,0x682e6ff3UL,
    0x748f82eeUL,0x78a5636fUL,0x84c87814UL,0x8cc70208UL,0x90befffaUL,0xa4506cebUL,0xbef9a3f7UL,0xc67178f2UL
};

static void sha256_transform (ota_sha256_ctx_t *ctx, const uint8_t data[64])
{
    uint32_t m[64];
    for (uint32_t i = 0, j = 0; i < 16; i++, j += 4) {
        m[i] = ((uint32_t)data[j] << 24) |
               ((uint32_t)data[j + 1] << 16) |
               ((uint32_t)data[j + 2] << 8) |
               ((uint32_t)data[j + 3]);
    }
    for (uint32_t i = 16; i < 64; i++)
        m[i] = SIG1(m[i - 2]) + m[i - 7] + SIG0(m[i - 15]) + m[i - 16];

    uint32_t a = ctx->state[0], b = ctx->state[1], c = ctx->state[2], d = ctx->state[3];
    uint32_t e = ctx->state[4], f = ctx->state[5], g = ctx->state[6], h = ctx->state[7];

    for (uint32_t i = 0; i < 64; i++) {
        uint32_t t1 = h + EP1(e) + CH(e, f, g) + sha256_k[i] + m[i];
        uint32_t t2 = EP0(a) + MAJ(a, b, c);
        h = g;
        g = f;
        f = e;
        e = d + t1;
        d = c;
        c = b;
        b = a;
        a = t1 + t2;
    }

    ctx->state[0] += a; ctx->state[1] += b; ctx->state[2] += c; ctx->state[3] += d;
    ctx->state[4] += e; ctx->state[5] += f; ctx->state[6] += g; ctx->state[7] += h;
}

void ota_sha256_init (ota_sha256_ctx_t *ctx)
{
    ctx->datalen = 0;
    ctx->bitlen = 0;
    ctx->state[0] = 0x6a09e667UL;
    ctx->state[1] = 0xbb67ae85UL;
    ctx->state[2] = 0x3c6ef372UL;
    ctx->state[3] = 0xa54ff53aUL;
    ctx->state[4] = 0x510e527fUL;
    ctx->state[5] = 0x9b05688cUL;
    ctx->state[6] = 0x1f83d9abUL;
    ctx->state[7] = 0x5be0cd19UL;
}

void ota_sha256_update (ota_sha256_ctx_t *ctx, const uint8_t *data, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        ctx->data[ctx->datalen++] = data[i];
        if (ctx->datalen == 64U) {
            sha256_transform(ctx, ctx->data);
            ctx->bitlen += 512ULL;
            ctx->datalen = 0;
        }
    }
}

void ota_sha256_final (ota_sha256_ctx_t *ctx, uint8_t out[32])
{
    uint32_t i = ctx->datalen;

    if (ctx->datalen < 56U) {
        ctx->data[i++] = 0x80U;
        while (i < 56U)
            ctx->data[i++] = 0x00U;
    } else {
        ctx->data[i++] = 0x80U;
        while (i < 64U)
            ctx->data[i++] = 0x00U;
        sha256_transform(ctx, ctx->data);
        memset(ctx->data, 0, 56U);
    }

    ctx->bitlen += (uint64_t)ctx->datalen * 8ULL;
    for (int b = 0; b < 8; b++)
        ctx->data[63 - b] = (uint8_t)(ctx->bitlen >> (b * 8));

    sha256_transform(ctx, ctx->data);

    for (uint32_t j = 0; j < 4U; j++) {
        for (uint32_t s = 0; s < 8U; s++)
            out[s * 4U + j] = (uint8_t)((ctx->state[s] >> (24U - j * 8U)) & 0xFFU);
    }
}

void ota_sha256_compute (const uint8_t *data, size_t len, uint8_t out[32])
{
    ota_sha256_ctx_t ctx;
    ota_sha256_init(&ctx);
    if (data && len)
        ota_sha256_update(&ctx, data, len);
    ota_sha256_final(&ctx, out);
}

/* ---------------- Strict RFC 4648 Base64 ---------------- */

static const char b64_enc[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static int b64_val (char c)
{
    if (c >= 'A' && c <= 'Z') return (int)(c - 'A');
    if (c >= 'a' && c <= 'z') return (int)(c - 'a') + 26;
    if (c >= '0' && c <= '9') return (int)(c - '0') + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

size_t ota_base64_encode (const uint8_t *in, size_t in_len, char *out, size_t out_cap)
{
    size_t required = ((in_len + 2U) / 3U) * 4U;
    if (!out || out_cap <= required)
        return 0;

    size_t o = 0;
    for (size_t i = 0; i < in_len; i += 3U) {
        uint32_t v = ((uint32_t)in[i]) << 16;
        if (i + 1U < in_len) v |= ((uint32_t)in[i + 1U]) << 8;
        if (i + 2U < in_len) v |= ((uint32_t)in[i + 2U]);

        out[o++] = b64_enc[(v >> 18) & 0x3FU];
        out[o++] = b64_enc[(v >> 12) & 0x3FU];
        out[o++] = (i + 1U < in_len) ? b64_enc[(v >> 6) & 0x3FU] : '=';
        out[o++] = (i + 2U < in_len) ? b64_enc[v & 0x3FU] : '=';
    }
    out[o] = '\0';
    return o;
}

bool ota_base64_decode (const char *in, size_t in_len, uint8_t *out, size_t out_cap, size_t *out_len)
{
    if (!in || !out || !out_len || in_len == 0 || (in_len % 4U) != 0)
        return false;

    size_t o = 0;
    for (size_t i = 0; i < in_len; i += 4U) {
        char c0 = in[i], c1 = in[i + 1U], c2 = in[i + 2U], c3 = in[i + 3U];
        int v0 = b64_val(c0), v1 = b64_val(c1);
        if (v0 < 0 || v1 < 0)
            return false;

        bool p2 = (c2 == '='), p3 = (c3 == '=');
        if (p2 && !p3)
            return false;
        if ((p2 || p3) && (i + 4U != in_len))
            return false;

        int v2 = p2 ? 0 : b64_val(c2);
        int v3 = p3 ? 0 : b64_val(c3);
        if (v2 < 0 || v3 < 0)
            return false;

        uint32_t v = ((uint32_t)v0 << 18) | ((uint32_t)v1 << 12) | ((uint32_t)v2 << 6) | (uint32_t)v3;
        if (o >= out_cap) return false;
        out[o++] = (uint8_t)((v >> 16) & 0xFFU);

        if (!p2) {
            if (o >= out_cap) return false;
            out[o++] = (uint8_t)((v >> 8) & 0xFFU);
        }
        if (!p3) {
            if (o >= out_cap) return false;
            out[o++] = (uint8_t)(v & 0xFFU);
        }
    }

    *out_len = o;
    return true;
}

/* ---------------- Hex & integer helpers ---------------- */

static const char hex_lower[] = "0123456789abcdef";

static int hex_nibble (char c)
{
    if (c >= '0' && c <= '9') return (int)(c - '0');
    if (c >= 'a' && c <= 'f') return (int)(c - 'a') + 10;
    if (c >= 'A' && c <= 'F') return (int)(c - 'A') + 10;
    return -1;
}

void ota_bytes_to_hex (const uint8_t *in, size_t len, char *out)
{
    for (size_t i = 0; i < len; i++) {
        out[i * 2U]     = hex_lower[(in[i] >> 4) & 0x0FU];
        out[i * 2U + 1U] = hex_lower[in[i] & 0x0FU];
    }
    out[len * 2U] = '\0';
}

bool ota_hex_to_bytes (const char *hex, uint8_t *out, size_t out_len)
{
    if (!hex || !out)
        return false;
    for (size_t i = 0; i < out_len; i++) {
        int hi = hex_nibble(hex[i * 2U]);
        int lo = hex_nibble(hex[i * 2U + 1U]);
        if (hi < 0 || lo < 0)
            return false;
        out[i] = (uint8_t)((hi << 4) | lo);
    }
    return true;
}

void ota_u32_to_hex8 (uint32_t val, char out[9])
{
    for (int i = 7; i >= 0; i--) {
        out[i] = hex_lower[val & 0x0FU];
        val >>= 4;
    }
    out[8] = '\0';
}

bool ota_parse_hex_u32 (const char *hex, size_t len, uint32_t *out)
{
    if (!hex || !out || len != 8U)
        return false;
    uint32_t v = 0;
    for (size_t i = 0; i < 8U; i++) {
        int n = hex_nibble(hex[i]);
        if (n < 0)
            return false;
        v = (v << 4) | (uint32_t)n;
    }
    *out = v;
    return true;
}

bool ota_parse_u32 (const char *s, uint32_t *out)
{
    if (!s || !out || *s == '\0')
        return false;
    uint32_t v = 0;
    for (const char *p = s; *p; p++) {
        if (*p < '0' || *p > '9')
            return false;
        uint32_t d = (uint32_t)(*p - '0');
        if (v > (0xFFFFFFFFUL - d) / 10UL)
            return false;
        v = v * 10UL + d;
    }
    *out = v;
    return true;
}
