/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "net/pbem.h"
#include "sim/world.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

static void write_u32le(uint8_t *buf, uint32_t val) {
    buf[0] = (uint8_t)(val >> 0);
    buf[1] = (uint8_t)(val >> 8);
    buf[2] = (uint8_t)(val >> 16);
    buf[3] = (uint8_t)(val >> 24);
}

static uint32_t read_u32le(const uint8_t *buf) {
    return (uint32_t)buf[0] | ((uint32_t)buf[1] << 8) |
           ((uint32_t)buf[2] << 16) | ((uint32_t)buf[3] << 24);
}

static void write_u64le(uint8_t *buf, uint64_t val) {
    for (int i = 0; i < 8; ++i) buf[i] = (uint8_t)(val >> (i * 8));
}

static uint64_t read_u64le(const uint8_t *buf) {
    uint64_t val = 0;
    for (int i = 0; i < 8; ++i) val |= ((uint64_t)buf[i] << (i * 8));
    return val;
}

static int ct_memeq(const void *a, const void *b, size_t n) {
    const uint8_t *ua = a, *ub = b;
    uint8_t res = 0;
    for (size_t i = 0; i < n; ++i) res |= ua[i] ^ ub[i];
    return res == 0;
}

int smac_pbem_export(const smac_world *w, uint8_t next_faction,
                     const char *next_player_name_opt,
                     const char *passphrase_opt,
                     uint8_t **out_buf, size_t *out_len) {
    if (!w || !out_buf || !out_len) return -1;
    *out_buf = NULL;
    *out_len = 0;

    uint64_t whash = smac_world_hash(w);
    size_t payload_len = 0;
    uint8_t *payload = NULL;
    if (smac_world_save_native(w, &payload, &payload_len) != 0) return -1;
    if (payload_len == 0 || payload_len > (size_t)SMAC_SIM_MAX_NATIVE_BYTES) { free(payload); return -1; }

    *out_len = SMAC_PBEM_HEADER_BYTES + payload_len;
    *out_buf = malloc(*out_len);
    if (!*out_buf) { free(payload); return -1; }

    uint8_t *buf = *out_buf;
    memset(buf, 0, SMAC_PBEM_HEADER_BYTES);
    memcpy(buf, "SMACPBEM", 8);

    uint32_t flags = 0;
    if (passphrase_opt && *passphrase_opt) flags |= SMAC_PBEM_FLAG_PASSPHRASE;

    write_u32le(buf + 8, SMAC_PBEM_VERSION);
    write_u32le(buf + 12, flags);
    write_u32le(buf + 16, w->turn);
    write_u32le(buf + 20, w->year);
    buf[24] = w->active_faction;
    buf[25] = next_faction;

    const char *name = (next_player_name_opt && *next_player_name_opt) ? next_player_name_opt : NULL;
    if (!name && next_faction < 8 && w->factions[next_faction].leader_name[0]) name = w->factions[next_faction].leader_name;
    if (!name || !*name) name = "Commander";
    strncpy((char*)(buf + 28), name, 31);
    buf[28 + 31] = '\0';

    if (flags & SMAC_PBEM_FLAG_PASSPHRASE) {
        smac_sha256_ctx ctx;
        smac_sha256_init(&ctx);
        uint8_t salt_input[32];
        write_u32le(salt_input, w->turn);
        write_u32le(salt_input + 4, w->year);
        salt_input[8] = next_faction;
        write_u64le(salt_input + 9, whash);
        smac_sha256_update(&ctx, salt_input, 17);
        smac_sha256_update(&ctx, (const uint8_t*)passphrase_opt, strlen(passphrase_opt));
        uint8_t digest[SMAC_SHA256_DIGEST_SIZE];
        smac_sha256_final(&ctx, digest);
        memcpy(buf + 60, digest, 16);
        smac_sha256_init(&ctx);
        smac_sha256_update(&ctx, digest, 16);
        smac_sha256_update(&ctx, (const uint8_t*)passphrase_opt, strlen(passphrase_opt));
        smac_sha256_final(&ctx, buf + 76);
    }

    smac_sha256_buf(payload, payload_len, buf + 108);
    write_u64le(buf + 140, payload_len);
    write_u64le(buf + 148, whash);

    memcpy(buf + SMAC_PBEM_HEADER_BYTES, payload, payload_len);
    free(payload);
    return 0;
}

int smac_pbem_peek(const uint8_t *buf, size_t len, smac_pbem_header *out_hdr) {
    if (!buf || !out_hdr || len < SMAC_PBEM_HEADER_BYTES) return -1;
    if (memcmp(buf, "SMACPBEM", 8) != 0) return -1;
    if (read_u32le(buf + 8) != SMAC_PBEM_VERSION) return -1;
    uint32_t flags = read_u32le(buf + 12);
    if ((flags & ~SMAC_PBEM_FLAG_PASSPHRASE) != 0) return -1;
    if (buf[26] != 0 || buf[27] != 0) return -1;
    for (int i = 156; i < 192; ++i) if (buf[i] != 0) return -1;

    uint64_t plen = read_u64le(buf + 140);
    if (plen == 0 || plen > 1024 * 1024 * 16 /* arbitrary limit */ || len - SMAC_PBEM_HEADER_BYTES != plen) return -1;

    out_hdr->version = SMAC_PBEM_VERSION;
    out_hdr->flags = flags;
    out_hdr->turn = read_u32le(buf + 16);
    out_hdr->year = read_u32le(buf + 20);
    out_hdr->from_faction = buf[24];
    out_hdr->to_faction = buf[25];
    memcpy(out_hdr->next_player_name, buf + 28, 31);
    out_hdr->next_player_name[31] = '\0';
    memcpy(out_hdr->salt, buf + 60, 16);
    memcpy(out_hdr->pass_hash, buf + 76, 32);
    memcpy(out_hdr->payload_sha256, buf + 108, 32);
    out_hdr->payload_len = plen;
    out_hdr->world_hash = read_u64le(buf + 148);
    return 0;
}

int smac_pbem_import(const uint8_t *buf, size_t len,
                     const char *passphrase_opt,
                     const smac_rules *rules,
                     smac_world *out_world,
                     smac_pbem_header *out_hdr_opt) {
    if (!buf || !rules || !out_world) return -1;
    smac_pbem_header hdr;
    if (smac_pbem_peek(buf, len, &hdr) != 0) return -1;

    if (hdr.flags & SMAC_PBEM_FLAG_PASSPHRASE) {
        if (!passphrase_opt) return -1;
        smac_sha256_ctx ctx;
        smac_sha256_init(&ctx);
        smac_sha256_update(&ctx, hdr.salt, 16);
        smac_sha256_update(&ctx, (const uint8_t*)passphrase_opt, strlen(passphrase_opt));
        uint8_t check_hash[32];
        smac_sha256_final(&ctx, check_hash);
        if (!ct_memeq(check_hash, hdr.pass_hash, 32)) return -1;
    }

    uint8_t payload_digest[32];
    smac_sha256_buf(buf + SMAC_PBEM_HEADER_BYTES, hdr.payload_len, payload_digest);
    if (!ct_memeq(payload_digest, hdr.payload_sha256, 32)) return -1;

    smac_world tmp;
    memset(&tmp, 0, sizeof(tmp));
    if (smac_world_load_native(buf + SMAC_PBEM_HEADER_BYTES, hdr.payload_len, rules, &tmp) != 0) return -1;

    if (smac_world_hash(&tmp) != hdr.world_hash) {
        smac_world_free(&tmp);
        return -1;
    }

    smac_world_free(out_world);
    *out_world = tmp;
    if (out_hdr_opt) *out_hdr_opt = hdr;
    return 0;
}

int smac_pbem_save_file(const char *path, const uint8_t *buf, size_t len) {
    if (!path || (!buf && len > 0)) return -1;
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    size_t wrote = fwrite(buf, 1, len, f);
    int close_rc = fclose(f);
    return (wrote == len && close_rc == 0) ? 0 : -1;
}

int smac_pbem_load_file(const char *path, uint8_t **out_buf, size_t *out_len) {
    if (!path || !out_buf || !out_len) return -1;
    *out_buf = NULL;
    *out_len = 0;
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return -1; }
    long size = ftell(f);
    if (size < SMAC_PBEM_HEADER_BYTES || (uint64_t)size > (uint64_t)SMAC_PBEM_HEADER_BYTES + (uint64_t)SMAC_SIM_MAX_NATIVE_BYTES) {
        fclose(f);
        return -1;
    }
    if (fseek(f, 0, SEEK_SET) != 0) { fclose(f); return -1; }
    *out_buf = malloc((size_t)size);
    if (!*out_buf) { fclose(f); return -1; }
    size_t read = fread(*out_buf, 1, (size_t)size, f);
    fclose(f);
    if (read != (size_t)size) { free(*out_buf); *out_buf = NULL; return -1; }
    *out_len = (size_t)size;
    return 0;
}
