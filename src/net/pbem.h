/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SMAC_NET_PBEM_H
#define SMAC_NET_PBEM_H

#include "core/sha256.h"
#include "rules/rules.h"
#include "sim/world.h"

#include <stddef.h>
#include <stdint.h>

enum {
    SMAC_PBEM_HEADER_BYTES = 192,
    SMAC_PBEM_VERSION = 1,
    SMAC_PBEM_FLAG_PASSPHRASE = 1u << 0
};

typedef struct smac_pbem_header {
    uint32_t version;
    uint32_t flags;
    uint32_t turn;
    uint32_t year;
    uint8_t from_faction;
    uint8_t to_faction;
    char next_player_name[32];
    uint8_t salt[16];
    uint8_t pass_hash[SMAC_SHA256_DIGEST_SIZE];
    uint8_t payload_sha256[SMAC_SHA256_DIGEST_SIZE];
    uint64_t payload_len;
    uint64_t world_hash;
} smac_pbem_header;

int smac_pbem_export(const smac_world *w, uint8_t next_faction,
                     const char *next_player_name_opt,
                     const char *passphrase_opt,
                     uint8_t **out_buf, size_t *out_len);

int smac_pbem_peek(const uint8_t *buf, size_t len, smac_pbem_header *out_hdr);

int smac_pbem_import(const uint8_t *buf, size_t len,
                     const char *passphrase_opt,
                     const smac_rules *rules,
                     smac_world *out_world,
                     smac_pbem_header *out_hdr_opt);

int smac_pbem_save_file(const char *path, const uint8_t *buf, size_t len);
int smac_pbem_load_file(const char *path, uint8_t **out_buf, size_t *out_len);

#endif
