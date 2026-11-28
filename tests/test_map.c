/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fmt/fmt.h"
#include "fmt/map.h"
#include "vfs/vfs.h"

#define CHECK(cond)                                                            \
    do {                                                                       \
        if (!(cond)) {                                                         \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond);          \
            goto cleanup;                                                      \
        }                                                                      \
    } while (0)

enum {
    VERSION_OFFSET = 11,
    AXIS_X_OFFSET = 15,
    AXIS_Y_OFFSET = 19,
    SEED_OFFSET = 23,
    FLAGS_OFFSET = 27,
    SIZE_CODE_OFFSET = 31,
    AREA_TILES_OFFSET = 35,
    AREA_ROOT_OFFSET = 39,
    RESERVED_OFFSET = 43,
    LANDMARK_COUNT_OFFSET = 47,
    LANDMARKS_OFFSET = 51,
    LANDMARK_Y_OFFSET = 4,
    LANDMARK_NAME_OFFSET = 8,
    LANDMARK_BYTES = LANDMARK_NAME_OFFSET + SMAC_MAP_LANDMARK_NAME_BYTES,
    TAIL_OFFSET = LANDMARKS_OFFSET + SMAC_MAP_MAX_LANDMARKS * LANDMARK_BYTES,
    MAP_A_TILES = 24
};

static void write_u32le(uint8_t *dest, uint32_t value)
{
    for (size_t i = 0; i < 4u; ++i) {
        dest[i] = (uint8_t)value;
        value >>= 8;
    }
}

static uint8_t pattern_byte(uint8_t fill_byte, size_t offset)
{
    return (uint8_t)(fill_byte + offset);
}

static uint8_t *build_synthetic_map(uint32_t ax, uint32_t ay, uint32_t abs_x,
                                    uint32_t abs_y, uint32_t lm_count, uint8_t fill_byte,
                                    size_t *out_len)
{
    uint32_t area_tiles = ax * ay / 2u;
    uint32_t area_root = 0;
    size_t abs_len = ((size_t)abs_x * (size_t)abs_y) / 2u;
    size_t len = SMAC_MAP_HEADER_BYTES + (size_t)area_tiles * SMAC_MAP_TILE_BYTES
                 + abs_len;
    uint8_t *data = calloc(len, 1u);

    if (data == NULL) {
        return NULL;
    }

    while ((area_root + 1u) * (area_root + 1u) <= area_tiles) {
        ++area_root;
    }

    memcpy(data, "TERRANMAP\0\x1a", sizeof("TERRANMAP\0\x1a") - 1u);
    write_u32le(data + VERSION_OFFSET, 5u);
    write_u32le(data + AXIS_X_OFFSET, ax);
    write_u32le(data + AXIS_Y_OFFSET, ay);
    write_u32le(data + SEED_OFFSET, UINT32_C(0x12345600) + fill_byte);
    write_u32le(data + FLAGS_OFFSET, UINT32_C(0x01020304));
    write_u32le(data + SIZE_CODE_OFFSET, 2u);
    write_u32le(data + AREA_TILES_OFFSET, area_tiles);
    write_u32le(data + AREA_ROOT_OFFSET, area_root);
    write_u32le(data + RESERVED_OFFSET, UINT32_C(0x89abcdef));
    write_u32le(data + LANDMARK_COUNT_OFFSET, lm_count);

    for (size_t i = 0; i < SMAC_MAP_MAX_LANDMARKS; ++i) {
        uint8_t *landmark = data + LANDMARKS_OFFSET + i * LANDMARK_BYTES;

        write_u32le(landmark, i < lm_count ? (uint32_t)i % ax : UINT32_MAX);
        write_u32le(landmark + LANDMARK_Y_OFFSET,
                    i < lm_count ? ((uint32_t)i + 1u) % ay : UINT32_MAX);
    }
    if (lm_count > 0u) {
        memset(data + LANDMARKS_OFFSET + LANDMARK_NAME_OFFSET, 'A',
               SMAC_MAP_LANDMARK_NAME_BYTES);
    }
    if (lm_count > 1u) {
        memcpy(data + LANDMARKS_OFFSET + LANDMARK_BYTES + LANDMARK_NAME_OFFSET,
               "Crater", sizeof("Crater"));
    }

    for (size_t i = TAIL_OFFSET; i < len; ++i) {
        data[i] = pattern_byte(fill_byte, i - TAIL_OFFSET);
    }
    write_u32le(data + TAIL_OFFSET, abs_x);
    write_u32le(data + TAIL_OFFSET + 4u, abs_y);
    write_u32le(data + TAIL_OFFSET + 8u, (uint32_t)abs_len);

    *out_len = len;
    return data;
}

static int check_synthetic_map(const smac_map *map, uint32_t ax, uint32_t ay,
                               uint32_t area_tiles, uint32_t area_root,
                               uint32_t abs_x, uint32_t abs_y,
                               uint32_t lm_count, uint8_t fill_byte)
{
    size_t abs_len = ((size_t)abs_x * (size_t)abs_y) / 2u;

    CHECK(map->version == 5u);
    CHECK(map->axis_x == ax && map->axis_y == ay);
    CHECK(map->seed == UINT32_C(0x12345600) + fill_byte);
    CHECK(map->flags == UINT32_C(0x01020304));
    CHECK(map->size_code == 2u);
    CHECK(map->area_tiles == area_tiles && map->area_sq_root == area_root);
    CHECK(map->reserved == UINT32_C(0x89abcdef));
    CHECK(map->landmark_count == lm_count);

    for (size_t i = 0; i < SMAC_MAP_MAX_LANDMARKS; ++i) {
        const smac_map_landmark *landmark = &map->landmarks[i];
        const char *name = i == 1u && lm_count > 1u ? "Crater" : "";
        size_t name_len = strlen(name);

        CHECK(landmark->x == (i < lm_count ? (int32_t)(i % ax) : -1));
        CHECK(landmark->y == (i < lm_count ? (int32_t)((i + 1u) % ay) : -1));
        for (size_t j = 0; j < SMAC_MAP_LANDMARK_NAME_BYTES; ++j) {
            char expected = i == 0u && lm_count > 0u ? 'A' : (j < name_len ? name[j] : '\0');

            CHECK(landmark->name[j] == expected);
        }
        CHECK(landmark->name[SMAC_MAP_LANDMARK_NAME_BYTES] == '\0');
    }

    CHECK(map->abstract_x == abs_x && map->abstract_y == abs_y &&
          map->abstract_tiles == abs_len);
    for (size_t i = 12u; i < SMAC_MAP_TAIL_BYTES; ++i) {
        CHECK(map->header_tail[i] == pattern_byte(fill_byte, i));
    }
    CHECK(map->tiles != NULL && map->tile_count == area_tiles);
    for (size_t i = 0; i < map->tile_count; ++i) {
        for (size_t j = 0; j < SMAC_MAP_TILE_BYTES; ++j) {
            size_t offset = SMAC_MAP_TAIL_BYTES + i * SMAC_MAP_TILE_BYTES + j;

            CHECK(map->tiles[i].raw[j] == pattern_byte(fill_byte, offset));
        }
    }
    CHECK(map->abstract_area != NULL && map->abstract_len == abs_len);
    for (size_t i = 0; i < abs_len; ++i) {
        size_t offset = SMAC_MAP_TAIL_BYTES + map->tile_count * SMAC_MAP_TILE_BYTES + i;

        CHECK(map->abstract_area[i] == pattern_byte(fill_byte, offset));
    }
    return 0;

cleanup:
    return 1;
}

static int test_round_trip_and_reuse(void)
{
    smac_map map = {0};
    size_t len_a = 0;
    size_t len_b = 0;
    uint8_t *data_a = NULL;
    uint8_t *data_b = NULL;
    int result = 1;

    data_a = build_synthetic_map(8u, 6u, 4u, 4u, 2u, 0x29u, &len_a);
    CHECK(data_a != NULL);
    CHECK(smac_map_decode(data_a, len_a, &map) == 0);
    CHECK(check_synthetic_map(&map, 8u, 6u, MAP_A_TILES, 4u, 4u, 4u, 2u, 0x29u) == 0);

    data_b = build_synthetic_map(6u, 4u, 4u, 2u, 1u, 0xadu, &len_b);
    CHECK(data_b != NULL);
    CHECK(smac_map_decode(data_b, len_b, &map) == 0);
    CHECK(check_synthetic_map(&map, 6u, 4u, 12u, 3u, 4u, 2u, 1u, 0xadu) == 0);

    /* Reject map A late in decoding, after its header and landmarks parse. */
    CHECK(smac_map_decode(data_a, len_a - 1u, &map) != 0);
    CHECK(check_synthetic_map(&map, 6u, 4u, 12u, 3u, 4u, 2u, 1u, 0xadu) == 0);

    write_u32le(data_a + LANDMARKS_OFFSET + LANDMARK_BYTES, UINT32_MAX);
    CHECK(smac_map_decode(data_a, len_a, &map) == 0);
    CHECK(map.landmarks[1].x == -1 && map.landmarks[1].y == 2);
    result = 0;

cleanup:
    smac_map_free(&map);
    free(data_b);
    free(data_a);
    return result;
}

static int test_invalid_maps(void)
{
    static const struct {
        size_t offset;
        uint32_t value;
    } invalid_fields[] = {
        {VERSION_OFFSET, 4u},
        {VERSION_OFFSET, 6u},
        {AXIS_X_OFFSET, 7u},
        {AXIS_X_OFFSET, 0u},
        {AXIS_X_OFFSET, SMAC_MAP_MAX_AXIS + 2u},
        {AXIS_Y_OFFSET, 0u},
        {AXIS_Y_OFFSET, SMAC_MAP_MAX_AXIS + 1u},
        {AREA_TILES_OFFSET, MAP_A_TILES + 1u},
        {AREA_ROOT_OFFSET, 3u},
        {AREA_ROOT_OFFSET, 5u},
        {AREA_ROOT_OFFSET, UINT32_MAX},
        {LANDMARK_COUNT_OFFSET, 65u},
        {LANDMARKS_OFFSET, UINT32_MAX - 1u},
        {LANDMARKS_OFFSET, 8u},
        {LANDMARKS_OFFSET + LANDMARK_Y_OFFSET, UINT32_MAX - 1u},
        {LANDMARKS_OFFSET + LANDMARK_Y_OFFSET, 6u},
        {TAIL_OFFSET, 0u},
        {TAIL_OFFSET, 9u},
        {TAIL_OFFSET + 4u, 0u},
        {TAIL_OFFSET + 4u, 7u},
        {TAIL_OFFSET + 8u, 7u},
        {TAIL_OFFSET + 8u, 9u},
        {TAIL_OFFSET + 8u, MAP_A_TILES + 1u},
    };
    enum { TILES_END = SMAC_MAP_HEADER_BYTES + MAP_A_TILES * SMAC_MAP_TILE_BYTES };
    uint8_t oversized_abstract[TILES_END + MAP_A_TILES + 1u] = {0};
    uint8_t dummy = 0;
    size_t len = 0;
    uint8_t *data = build_synthetic_map(8u, 6u, 4u, 4u, 2u, 0x29u, &len);
    smac_map map = {0};
    int result = 1;

    CHECK(data != NULL);
    CHECK(smac_map_decode(NULL, len, &map) != 0);
    CHECK(smac_map_decode(data, len, NULL) != 0);
    CHECK(smac_map_decode(&dummy, SMAC_MAP_MAX_FILE_BYTES + 1u, &map) != 0);
    CHECK(smac_map_decode(data, SMAC_MAP_HEADER_BYTES - 1u, &map) != 0);

    data[0] = 'X';
    CHECK(smac_map_decode(data, len, &map) != 0);
    data[0] = 'T';
    data[SMAC_MAP_MAGIC_LEN] = 0;
    CHECK(smac_map_decode(data, len, &map) != 0);
    data[SMAC_MAP_MAGIC_LEN] = 0x1au;

    for (size_t i = 0; i < sizeof(invalid_fields) / sizeof(invalid_fields[0]); ++i) {
        uint8_t *field = data + invalid_fields[i].offset;
        uint8_t saved[4];

        memcpy(saved, field, sizeof(saved));
        write_u32le(field, invalid_fields[i].value);
        int decode_result = smac_map_decode(data, len, &map);
        if (decode_result == 0) {
            fprintf(stderr, "accepted field at offset %zu with value %lu\n",
                    invalid_fields[i].offset, (unsigned long)invalid_fields[i].value);
        }
        CHECK(decode_result != 0);
        memcpy(field, saved, sizeof(saved));
    }

    CHECK(smac_map_decode(data, TILES_END - 1u, &map) != 0);
    CHECK(smac_map_decode(data, TILES_END, &map) != 0);
    CHECK(smac_map_decode(data, len - 1u, &map) != 0);
    memcpy(oversized_abstract, data, len);
    CHECK(smac_map_decode(oversized_abstract, len + 1u, &map) != 0);
    CHECK(smac_map_decode(oversized_abstract, sizeof(oversized_abstract), &map) != 0);
    result = 0;

cleanup:
    smac_map_free(&map);
    free(data);
    return result;
}

static int test_owner_maps(void)
{
    static const struct {
        const char *path;
        uint32_t axis;
        uint32_t area_tiles;
        uint32_t area_root;
        uint32_t landmark_count;
        uint32_t abstract_x;
        uint32_t abstract_y;
        size_t abstract_len;
    } corpus[] = {
        {"maps/planet.MP",    80u, 3200u, 56u, 30u, 16u, 16u, 128u},
        {"maps/xplanet.MP",   80u, 3200u, 56u, 34u, 16u, 16u, 128u},
        {"maps/planetx.MP",  128u, 8192u, 90u, 31u, 26u, 26u, 338u},
        {"maps/xplanetx.MP", 128u, 8192u, 90u, 35u, 26u, 26u, 338u},
    };
    const char *owner = getenv("SMAC_OWNER_DIR");
    const char *component = smac_fmt_component();
    const char *path = NULL;
    smac_vfs *vfs = NULL;
    smac_map map = {0};
    uint8_t *data = NULL;
    size_t len = 0;
    int result = 1;

    CHECK(component != NULL && strcmp(component, "fmt") == 0);
    if (owner == NULL || owner[0] == '\0') {
        return 0;
    }

    vfs = smac_vfs_open(owner, NULL);
    CHECK(vfs != NULL);
    for (size_t i = 0; i < sizeof(corpus) / sizeof(corpus[0]); ++i) {
        path = corpus[i].path;
        CHECK(smac_vfs_read_file(vfs, path, SMAC_MAP_MAX_FILE_BYTES, &data, &len) == 0);
        CHECK(smac_map_decode(data, len, &map) == 0);
        CHECK(map.version == 5u);
        CHECK(map.axis_x == corpus[i].axis && map.axis_y == corpus[i].axis);
        CHECK(map.area_tiles == corpus[i].area_tiles);
        CHECK(map.area_sq_root == corpus[i].area_root);
        CHECK(map.landmark_count == corpus[i].landmark_count);
        CHECK(map.tile_count == corpus[i].area_tiles);
        CHECK(map.abstract_x == corpus[i].abstract_x &&
              map.abstract_y == corpus[i].abstract_y &&
              map.abstract_tiles == corpus[i].abstract_len &&
              map.abstract_len == corpus[i].abstract_len);
        CHECK(smac_map_decode(data, len - 1u, &map) != 0);
        CHECK(map.tile_count == corpus[i].area_tiles);
        free(data);
        data = NULL;
    }
    result = 0;

cleanup:
    if (result != 0 && path != NULL) {
        fprintf(stderr, "owner map: %s\n", path);
    }
    free(data);
    smac_map_free(&map);
    if (vfs != NULL) {
        smac_vfs_close(vfs);
    }
    return result;
}

int main(void)
{
    if (test_round_trip_and_reuse() != 0 || test_invalid_maps() != 0 ||
        test_owner_maps() != 0) {
        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}
