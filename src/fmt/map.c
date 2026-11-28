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

int smac_map_decode(const uint8_t *data, size_t len, smac_map *out)
{
    smac_map tmp = {0};

    if (data == NULL || out == NULL || len < SMAC_MAP_HEADER_BYTES ||
        len > SMAC_MAP_MAX_FILE_BYTES) {
        goto fail;
    }
    if (memcmp(data, "TERRANMAP\0", SMAC_MAP_MAGIC_LEN) != 0 ||
        data[10] != 0x1Au) {
        goto fail;
    }

    tmp.version = read_u32le(data + 11u);
    if (tmp.version != SMAC_MAP_VERSION) {
        goto fail;
    }

    tmp.axis_x = read_u32le(data + 15u);
    tmp.axis_y = read_u32le(data + 19u);
    tmp.seed = read_u32le(data + 23u);
    tmp.flags = read_u32le(data + 27u);
    tmp.size_code = read_u32le(data + 31u);
    tmp.area_tiles = read_u32le(data + 35u);
    tmp.area_sq_root = read_u32le(data + 39u);
    tmp.reserved = read_u32le(data + 43u);
    tmp.landmark_count = read_u32le(data + 47u);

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
        size_t off = 51u + i * 40u;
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
    memcpy(tmp.header_tail, data + 2611u, SMAC_MAP_TAIL_BYTES);
    tmp.abstract_x = read_u32le(data + 2611u);
    tmp.abstract_y = read_u32le(data + 2615u);
    tmp.abstract_tiles = read_u32le(data + 2619u);
    uint64_t expected_abstract =
        ((uint64_t)tmp.abstract_x * (uint64_t)tmp.abstract_y) / 2u;
    if (tmp.abstract_x < 1u || tmp.abstract_x > tmp.axis_x ||
        tmp.abstract_y < 1u || tmp.abstract_y > tmp.axis_y ||
        tmp.abstract_tiles < 1u || tmp.abstract_tiles > tmp.area_tiles ||
        (uint64_t)tmp.abstract_tiles != expected_abstract) {
        goto fail;
    }

    size_t tile_count = (size_t)tmp.area_tiles;
    if (tile_count > (SIZE_MAX - SMAC_MAP_HEADER_BYTES) / SMAC_MAP_TILE_BYTES) {
        goto fail;
    }

    size_t tile_bytes = tile_count * SMAC_MAP_TILE_BYTES;
    size_t tiles_end = SMAC_MAP_HEADER_BYTES + tile_bytes;
    size_t abstract_len = (size_t)tmp.abstract_tiles;
    if (abstract_len > SIZE_MAX - tiles_end || len != tiles_end + abstract_len) {
        goto fail;
    }

    tmp.tiles = malloc(tile_bytes);
    tmp.abstract_area = malloc(abstract_len);
    if (tmp.tiles == NULL || tmp.abstract_area == NULL) {
        goto fail;
    }

    memcpy(tmp.tiles, data + SMAC_MAP_HEADER_BYTES, tile_bytes);
    memcpy(tmp.abstract_area, data + tiles_end, abstract_len);
    tmp.tile_count = tile_count;
    tmp.abstract_len = abstract_len;

    smac_map_free(out);
    *out = tmp;
    return 0;

fail:
    smac_map_free(&tmp);
    return -1;
}
