/* SPDX-License-Identifier: GPL-3.0-or-later */
/* sha256: clean-room FIPS 180-4 SHA-256 digest and lowercase hex formatting. */
#ifndef SMAC_CORE_SHA256_H
#define SMAC_CORE_SHA256_H

#include <stddef.h>
#include <stdint.h>

#define SMAC_SHA256_DIGEST_SIZE 32u
#define SMAC_SHA256_HEX_SIZE 65u

typedef struct {
  uint32_t state[8];
  uint64_t total_len;
  uint8_t buf[64];
  size_t buf_len;
} smac_sha256_ctx;

void smac_sha256_init(smac_sha256_ctx *ctx);
void smac_sha256_update(smac_sha256_ctx *ctx, const void *data, size_t len);
void smac_sha256_final(smac_sha256_ctx *ctx,
                       uint8_t out[SMAC_SHA256_DIGEST_SIZE]);

int smac_sha256_buf(const void *data, size_t len,
                    uint8_t out[SMAC_SHA256_DIGEST_SIZE]);
void smac_sha256_hex(const uint8_t digest[SMAC_SHA256_DIGEST_SIZE],
                     char out[SMAC_SHA256_HEX_SIZE]);

#endif
