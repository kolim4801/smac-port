/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "fmt/map.h"

#include <stdlib.h>
#include <string.h>

static uint32_t read_u32le(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int32_t read_i32le(const uint8_t *p)
{
    uint32_t u = read_u32le(p);
    int32_t v;

    memcpy(&v, &u, sizeof v);
    return v;
}

void smac_map_free(smac_map *map)
{
    if (map == NULL) {
        return;
    }

    free(map->tiles);
    free(map->abstract_area);
    *map = (smac_map){0};
}

static int decode_body_into(const uint8_t *data, size_t len, uint32_t version,
                            int exact_len, size_t *out_consumed, smac_map *out)
{
    smac_map tmp = {0};

    if (data == NULL || out == NULL || len < SMAC_MAP_EMBEDDED_HEADER_BYTES ||
        (exact_len && len > SMAC_MAP_MAX_FILE_BYTES)) {
        goto fail;
    }

    tmp.axis_x = read_u32le(data);
    tmp.axis_y = read_u32le(data + 4u);
    tmp.seed = read_u32le(data + 8u);
    tmp.flags = read_u32le(data + 12u);
    tmp.size_code = read_u32le(data + 16u);
    tmp.area_tiles = read_u32le(data + 20u);
    tmp.area_sq_root = read_u32le(data + 24u);
    tmp.reserved = read_u32le(data + 28u);
    tmp.landmark_count = read_u32le(data + 32u);

    if (tmp.axis_x < 2u || tmp.axis_x > SMAC_MAP_MAX_AXIS ||
        tmp.axis_x % 2u != 0u || tmp.axis_y < 2u ||
        tmp.axis_y > SMAC_MAP_MAX_AXIS) {
        goto fail;
    }

    uint64_t expected_tiles = ((uint64_t)tmp.axis_x * (uint64_t)tmp.axis_y) / 2u;
    uint64_t area_sq_root = tmp.area_sq_root;
    if ((uint64_t)tmp.area_tiles != expected_tiles || tmp.area_tiles < 2u ||
        area_sq_root > expected_tiles ||
        area_sq_root * area_sq_root > expected_tiles ||
        (area_sq_root + 1u) * (area_sq_root + 1u) <= expected_tiles ||
        tmp.landmark_count > SMAC_MAP_MAX_LANDMARKS) {
        goto fail;
    }

    for (size_t i = 0; i < SMAC_MAP_MAX_LANDMARKS; ++i) {
        size_t off = 36u + i * 40u;
        smac_map_landmark *landmark = &tmp.landmarks[i];

        landmark->x = read_i32le(data + off);
        landmark->y = read_i32le(data + off + 4u);
        memcpy(landmark->name, data + off + 8u, SMAC_MAP_LANDMARK_NAME_BYTES);
        landmark->name[SMAC_MAP_LANDMARK_NAME_BYTES] = '\0';

        if (i < tmp.landmark_count &&
            (landmark->x < -1 || landmark->y < -1 ||
             landmark->x >= (int32_t)tmp.axis_x ||
             landmark->y >= (int32_t)tmp.axis_y)) {
            goto fail;
        }
    }
    memcpy(tmp.header_tail, data + 2596u, SMAC_MAP_TAIL_BYTES);
    tmp.abstract_x = read_u32le(data + 2596u);
    tmp.abstract_y = read_u32le(data + 2600u);
    tmp.abstract_tiles = read_u32le(data + 2604u);
    /* Standalone .MP uses (abstract_x * abstract_y) / 2.
     * Embedded maps round up each row's stride, giving 91 tiles for 13x13. */
    uint64_t expected_abstract =
        exact_len != 0
            ? ((uint64_t)tmp.abstract_x * (uint64_t)tmp.abstract_y) / 2u
            : (((uint64_t)tmp.abstract_x + 1u) / 2u) * (uint64_t)tmp.abstract_y;
    if (tmp.abstract_x < 1u || tmp.abstract_x > tmp.axis_x ||
        tmp.abstract_y < 1u || tmp.abstract_y > tmp.axis_y ||
        tmp.abstract_tiles < 1u || tmp.abstract_tiles > tmp.area_tiles ||
        (uint64_t)tmp.abstract_tiles != expected_abstract) {
        goto fail;
    }

    if (tmp.area_tiles >
        (len - SMAC_MAP_EMBEDDED_HEADER_BYTES) / SMAC_MAP_TILE_BYTES) {
        goto fail;
    }

    size_t tile_count = (size_t)tmp.area_tiles;
    size_t tile_bytes = tile_count * SMAC_MAP_TILE_BYTES;
    size_t tiles_end = SMAC_MAP_EMBEDDED_HEADER_BYTES + tile_bytes;
    size_t abstract_len = (size_t)tmp.abstract_tiles;
    if (abstract_len > SIZE_MAX - tiles_end) {
        goto fail;
    }

    size_t total_needed = tiles_end + abstract_len;
    if (len < total_needed || (exact_len && len != total_needed) ||
        (!exact_len && total_needed > SMAC_MAP_MAX_FILE_BYTES)) {
        goto fail;
    }

    tmp.tiles = malloc(tile_bytes);
    tmp.abstract_area = malloc(abstract_len);
    if (tmp.tiles == NULL || tmp.abstract_area == NULL) {
        goto fail;
    }

    memcpy(tmp.tiles, data + SMAC_MAP_EMBEDDED_HEADER_BYTES, tile_bytes);
    memcpy(tmp.abstract_area, data + tiles_end, abstract_len);
    tmp.version = version;
    tmp.tile_count = tile_count;
    tmp.abstract_len = abstract_len;

    smac_map_free(out);
    *out = tmp;
    if (out_consumed != NULL) {
        *out_consumed = total_needed;
    }
    return 0;

fail:
    smac_map_free(&tmp);
    return -1;
}

int smac_map_decode(const uint8_t *data, size_t len, smac_map *out)
{
    if (data == NULL || out == NULL || len < SMAC_MAP_HEADER_BYTES ||
        len > SMAC_MAP_MAX_FILE_BYTES) {
        return -1;
    }
    if (memcmp(data, "TERRANMAP\0", SMAC_MAP_MAGIC_LEN) != 0 ||
        data[10] != 0x1Au || read_u32le(data + 11u) != SMAC_MAP_VERSION) {
        return -1;
    }

    return decode_body_into(data + 15u, len - 15u, SMAC_MAP_VERSION, 1, NULL, out);
}

int smac_map_decode_body(const uint8_t *data, size_t len, size_t *out_consumed,
                         smac_map *out)
{
    return decode_body_into(data, len, 0u, 0, out_consumed, out);
}

int smac_map_tile_index(const smac_map *map, int32_t x, int32_t y, size_t *out_index)
{
    if (map == NULL || out_index == NULL || map->axis_x == 0u ||
        map->axis_x % 2u != 0u || x < 0 || y < 0 ||
        (uint32_t)x >= map->axis_x || (uint32_t)y >= map->axis_y ||
        (((uint32_t)x + (uint32_t)y) & 1u) != 0u) {
        return -1;
    }

    uint64_t idx = (uint64_t)(uint32_t)y * (map->axis_x / 2u) + (uint32_t)x / 2u;
    if (idx >= map->tile_count) {
        return -1;
    }

    *out_index = (size_t)idx;
    return 0;
}

const smac_map_tile *smac_map_tile_at(const smac_map *map, int32_t x, int32_t y)
{
    size_t idx;

    if (smac_map_tile_index(map, x, y, &idx) != 0 || map->tiles == NULL) {
        return NULL;
    }
    return &map->tiles[idx];
}

uint8_t smac_tile_altitude_level(const smac_map_tile *tile)
{
    return tile != NULL ? tile->raw[0] >> 5 : 0u;
}

int smac_tile_is_land(const smac_map_tile *tile)
{
    return smac_tile_altitude_level(tile) > SMAC_MAP_SEA_LEVEL_MAX;
}

uint8_t smac_tile_contour(const smac_map_tile *tile)
{
    return tile != NULL ? tile->raw[1] : 0u;
}

uint8_t smac_tile_region(const smac_map_tile *tile)
{
    return tile != NULL ? tile->raw[3] : 0u;
}

uint8_t smac_tile_visibility_mask(const smac_map_tile *tile)
{
    return tile != NULL ? tile->raw[4] : 0u;
}

uint8_t smac_tile_rockiness(const smac_map_tile *tile)
{
    uint8_t rockiness = tile != NULL ? tile->raw[5] >> 6 : 0u;

    return rockiness > SMAC_MAP_ROCK_ROCKY ? SMAC_MAP_ROCK_ROCKY : rockiness;
}

uint8_t smac_tile_rainfall_raw(const smac_map_tile *tile)
{
    return tile != NULL ? tile->raw[6] : 0u;
}

int8_t smac_tile_owner(const smac_map_tile *tile)
{
    if (tile == NULL) {
        return -1;
    }
    uint8_t raw = tile->raw[7];
    return raw >= 128u ? (int8_t)((int)raw - 256) : (int8_t)raw;
}

uint32_t smac_tile_items(const smac_map_tile *tile)
{
    return tile != NULL ? read_u32le(tile->raw + 8u) : 0u;
}

uint16_t smac_tile_landmarks(const smac_map_tile *tile)
{
    return tile != NULL ? (uint16_t)(tile->raw[12] | ((uint16_t)tile->raw[13] << 8)) : 0u;
}

uint32_t smac_tile_visible_items(const smac_map_tile *tile, unsigned faction_slot)
{
    if (tile == NULL || faction_slot < 1u || faction_slot > SMAC_MAP_VISIBLE_FACTIONS) {
        return 0u;
    }
    return read_u32le(tile->raw + 16u + (faction_slot - 1u) * 4u);
}
