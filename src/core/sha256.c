/* SPDX-License-Identifier: GPL-3.0-or-later */
/* sha256: clean-room FIPS 180-4 SHA-256 digest and hex formatter. */
#include "core/sha256.h"

#include <string.h>

static uint32_t rotr32(uint32_t v, unsigned n)
{
  return (v >> n) | (v << (32u - n));
}

static uint32_t load_be32(const uint8_t *p)
{
  return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
         ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static void store_be32(uint8_t *p, uint32_t v)
{
  p[0] = (uint8_t)(v >> 24);
  p[1] = (uint8_t)(v >> 16);
  p[2] = (uint8_t)(v >> 8);
  p[3] = (uint8_t)v;
}

static void sha256_compress(uint32_t state[8], const uint8_t blk[64])
{
  static const uint32_t k[64] = {
      0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu,
      0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u, 0xd807aa98u, 0x12835b01u,
      0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u,
      0xc19bf174u, 0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu,
      0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau, 0x983e5152u,
      0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u,
      0x06ca6351u, 0x14292967u, 0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu,
      0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
      0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u,
      0xd6990624u, 0xf40e3585u, 0x106aa070u, 0x19a4c116u, 0x1e376c08u,
      0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu,
      0x682e6ff3u, 0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
      0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u};
  uint32_t w[64];
  for (size_t i = 0; i < 16u; i++)
    w[i] = load_be32(blk + i * 4u);
  for (size_t i = 16u; i < 64u; i++) {
    uint32_t s0 = rotr32(w[i - 15u], 7u) ^ rotr32(w[i - 15u], 18u) ^ (w[i - 15u] >> 3u);
    uint32_t s1 = rotr32(w[i - 2u], 17u) ^ rotr32(w[i - 2u], 19u) ^ (w[i - 2u] >> 10u);
    w[i] = w[i - 16u] + s0 + w[i - 7u] + s1;
  }
  uint32_t a = state[0], b = state[1], c = state[2], d = state[3];
  uint32_t e = state[4], f = state[5], g = state[6], h = state[7];
  for (size_t i = 0; i < 64u; i++) {
    uint32_t S1 = rotr32(e, 6u) ^ rotr32(e, 11u) ^ rotr32(e, 25u);
    uint32_t ch = (e & f) ^ ((~e) & g);
    uint32_t tmp1 = h + S1 + ch + k[i] + w[i];
    uint32_t S0 = rotr32(a, 2u) ^ rotr32(a, 13u) ^ rotr32(a, 22u);
    uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
    uint32_t tmp2 = S0 + maj;
    h = g; g = f; f = e; e = d + tmp1;
    d = c; c = b; b = a; a = tmp1 + tmp2;
  }
  state[0] += a; state[1] += b; state[2] += c; state[3] += d;
  state[4] += e; state[5] += f; state[6] += g; state[7] += h;
}

void smac_sha256_init(smac_sha256_ctx *ctx)
{
  static const uint32_t iv[8] = {
      0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
      0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u};
  if (ctx == NULL)
    return;
  memcpy(ctx->state, iv, sizeof ctx->state);
  ctx->total_len = 0u;
  ctx->buf_len = 0u;
}

void smac_sha256_update(smac_sha256_ctx *ctx, const void *data, size_t len)
{
  if (ctx == NULL || (data == NULL && len > 0u))
    return;
  const uint8_t *p = (const uint8_t *)data;
  ctx->total_len += (uint64_t)len;
  while (len > 0u) {
    size_t avail = 64u - ctx->buf_len;
    size_t take = len < avail ? len : avail;
    memcpy(ctx->buf + ctx->buf_len, p, take);
    ctx->buf_len += take;
    p += take;
    len -= take;
    if (ctx->buf_len == 64u) {
      sha256_compress(ctx->state, ctx->buf);
      ctx->buf_len = 0u;
    }
  }
}

void smac_sha256_final(smac_sha256_ctx *ctx,
                       uint8_t out[SMAC_SHA256_DIGEST_SIZE])
{
  if (ctx == NULL || out == NULL)
    return;
  uint64_t bit_len = ctx->total_len * 8u;
  uint8_t pad = 0x80u;
  smac_sha256_update(ctx, &pad, 1u);
  uint8_t zero = 0u;
  while (ctx->buf_len != 56u)
    smac_sha256_update(ctx, &zero, 1u);
  uint8_t len_be[8];
  store_be32(len_be, (uint32_t)(bit_len >> 32));
  store_be32(len_be + 4u, (uint32_t)bit_len);
  memcpy(ctx->buf + 56u, len_be, 8u);
  sha256_compress(ctx->state, ctx->buf);
  for (size_t i = 0; i < 8u; i++)
    store_be32(out + i * 4u, ctx->state[i]);
  memset(ctx, 0, sizeof *ctx);
}

int smac_sha256_buf(const void *data, size_t len,
                    uint8_t out[SMAC_SHA256_DIGEST_SIZE])
{
  if (out == NULL || (data == NULL && len > 0u))
    return -1;
  smac_sha256_ctx ctx;
  smac_sha256_init(&ctx);
  if (len > 0u)
    smac_sha256_update(&ctx, data, len);
  smac_sha256_final(&ctx, out);
  return 0;
}

void smac_sha256_hex(const uint8_t digest[SMAC_SHA256_DIGEST_SIZE],
                     char out[SMAC_SHA256_HEX_SIZE])
{
  static const char hex[] = "0123456789abcdef";
  if (digest == NULL || out == NULL)
    return;
  for (size_t i = 0; i < SMAC_SHA256_DIGEST_SIZE; i++) {
    out[i * 2u] = hex[(digest[i] >> 4u) & 0x0fu];
    out[i * 2u + 1u] = hex[digest[i] & 0x0fu];
  }
  out[SMAC_SHA256_DIGEST_SIZE * 2u] = '\0';
}
