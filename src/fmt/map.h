/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SMAC_FMT_MAP_H
#define SMAC_FMT_MAP_H

#include <stddef.h>
#include <stdint.h>

enum {
    SMAC_MAP_MAGIC_LEN = 10,
    SMAC_MAP_VERSION = 5,
    SMAC_MAP_HEADER_BYTES = 2739,
    SMAC_MAP_MAX_LANDMARKS = 64,
    SMAC_MAP_LANDMARK_NAME_BYTES = 32,
    SMAC_MAP_TAIL_BYTES = 128,
    SMAC_MAP_TILE_BYTES = 44,
    SMAC_MAP_MAX_AXIS = 512,
    SMAC_MAP_MAX_FILE_BYTES = 16u * 1024u * 1024u
};

typedef struct smac_map_landmark {
    int32_t x;
    int32_t y;
    char name[SMAC_MAP_LANDMARK_NAME_BYTES + 1];
} smac_map_landmark;

typedef struct smac_map_tile {
    uint8_t raw[SMAC_MAP_TILE_BYTES];
} smac_map_tile;

typedef struct smac_map {
    uint32_t version;
    uint32_t axis_x;
    uint32_t axis_y;
    uint32_t seed;
    uint32_t flags;
    uint32_t size_code;
    uint32_t area_tiles;
    uint32_t area_sq_root;
    uint32_t reserved;
    uint32_t landmark_count;
    smac_map_landmark landmarks[SMAC_MAP_MAX_LANDMARKS];
    uint8_t header_tail[SMAC_MAP_TAIL_BYTES];
    uint32_t abstract_x;
    uint32_t abstract_y;
    uint32_t abstract_tiles;
    smac_map_tile *tiles;
    size_t tile_count;
    uint8_t *abstract_area;
    size_t abstract_len;
} smac_map;

/*
 * Decode a TERRANMAP (.MP) file. *out must be zero-initialized ({0}) or
 * hold a previously decoded smac_map. On success, this frees any prior
 * allocations owned by *out and swaps in the new map. On error, it leaves
 * *out unchanged.
 */
int smac_map_decode(const uint8_t *data, size_t len, smac_map *out);
void smac_map_free(smac_map *map);

#endif
