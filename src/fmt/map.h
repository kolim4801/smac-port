/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SMAC_FMT_MAP_H
#define SMAC_FMT_MAP_H

#include <stddef.h>
#include <stdint.h>

enum {
    SMAC_MAP_MAGIC_LEN = 10,
    SMAC_MAP_VERSION = 5,
    SMAC_MAP_HEADER_BYTES = 2739,
    SMAC_MAP_EMBEDDED_HEADER_BYTES = 2724, /* Starts at axis_x after the 15-byte standalone prefix. */
    SMAC_MAP_MAX_LANDMARKS = 64,
    SMAC_MAP_LANDMARK_NAME_BYTES = 32,
    SMAC_MAP_TAIL_BYTES = 128,
    SMAC_MAP_TILE_BYTES = 44,
    SMAC_MAP_SEA_LEVEL_MAX = 2,
    SMAC_MAP_ROCK_FLAT = 0,
    SMAC_MAP_ROCK_ROLLING = 1,
    SMAC_MAP_ROCK_ROCKY = 2,
    SMAC_MAP_VISIBLE_FACTIONS = 7,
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
 * Decode a standalone map file. *out must be zero-initialized ({0}) or
 * hold a previously decoded smac_map. On success, this frees any prior
 * allocations owned by *out and swaps in the new map. On error, it leaves
 * *out unchanged.
 */
int smac_map_decode(const uint8_t *data, size_t len, smac_map *out);

/*
 * Decode an embedded map payload starting at axis_x. *out must be
 * zero-initialized ({0}) or hold a previously decoded smac_map. On success,
 * atomically replace *out with the decoded map, set its version to 0, and
 * write the exact bytes consumed to *out_consumed if non-NULL. On error,
 * leave both outputs unchanged.
 */
int smac_map_decode_body(const uint8_t *data, size_t len, size_t *out_consumed,
                         smac_map *out);

/*
 * Encode an embedded payload or, when standalone is nonzero, a complete
 * map file. smac_map_encode also requires map->version == SMAC_MAP_VERSION.
 * On success, the caller owns *out_buf and must free it. On error, both
 * outputs are left unchanged.
 */
int smac_map_encode_body(const smac_map *map, int standalone, uint8_t **out_buf,
                         size_t *out_len);
int smac_map_encode(const smac_map *map, uint8_t **out_buf, size_t *out_len);
void smac_map_free(smac_map *map);

/*
 * Require 0 <= x < axis_x, 0 <= y < axis_y, and even x + y. The index is
 * y * (axis_x / 2) + (x / 2) and must be less than tile_count. On error,
 * leave *out_index unchanged.
 */
int smac_map_tile_index(const smac_map *map, int32_t x, int32_t y, size_t *out_index);
/* Return the tile at valid coordinates, or NULL if unavailable. */
const smac_map_tile *smac_map_tile_at(const smac_map *map, int32_t x, int32_t y);

/* Accessors return 0 for a NULL tile, except owner, which returns -1. */
uint8_t smac_tile_altitude_level(const smac_map_tile *tile);  /* raw[0] >> 5 (0..7) */
int smac_tile_is_land(const smac_map_tile *tile);             /* Altitude levels 3..7 */
uint8_t smac_tile_contour(const smac_map_tile *tile);         /* raw[1] */
uint8_t smac_tile_region(const smac_map_tile *tile);          /* raw[3] */
uint8_t smac_tile_visibility_mask(const smac_map_tile *tile); /* raw[4] */
uint8_t smac_tile_rockiness(const smac_map_tile *tile);        /* raw[5] >> 6, limited to 0..2 */
uint8_t smac_tile_rainfall_raw(const smac_map_tile *tile);     /* raw[6] */
int8_t smac_tile_owner(const smac_map_tile *tile);             /* (int8_t)raw[7], -1 if unowned */
uint32_t smac_tile_items(const smac_map_tile *tile);           /* le32(raw + 8) */
uint16_t smac_tile_landmarks(const smac_map_tile *tile);       /* le16(raw + 12) */
/* Slots 1..7 read le32(raw + 16 + (faction_slot - 1) * 4). Other slots return 0. */
uint32_t smac_tile_visible_items(const smac_map_tile *tile, unsigned faction_slot);

#endif
