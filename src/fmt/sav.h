/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SMAC_FMT_SAV_H
#define SMAC_FMT_SAV_H

#include <stddef.h>
#include <stdint.h>

#include "fmt/map.h"

enum {
    SMAC_SAV_MAGIC_LEN = 8,
    SMAC_SAV_VERSION = 86,
    SMAC_SAV_HEADER_PREFIX_BYTES = 12,
    SMAC_SAV_SMAX_HEADER_SHIFT = 796,
    SMAC_SAV_MAP_OFFSET_SMAC = 79372,
    SMAC_SAV_MAP_OFFSET_SMAX = 80420,
    SMAC_SAV_MAP_OFFSET_SMAC_MP = 83660,
    SMAC_SAV_MAP_OFFSET_SMAX_MP = 84832,
    SMAC_SAV_HEADER_BYTES_SMAC = 796,
    SMAC_SAV_HEADER_BYTES_SMAX = 920,
    SMAC_SAV_MFACTION_BEFORE_MAP = 10080,
    SMAC_SAV_MFACTION_CHUNK_BYTES = 11488,
    SMAC_SAV_MFACTION_CHUNK_BEFORE_MAP = 11520,
    SMAC_SAV_MFACTION_FIRST_OFFSET = 1440,
    SMAC_SAV_MFACTION_STRIDE = 1436,
    SMAC_SAV_MAX_FACTIONS = 7,
    SMAC_SAV_FACTION_NAME_BYTES = 24,
    SMAC_SAV_FACTION_FORMAL_BYTES = 40,
    SMAC_SAV_POST_MAP_FIXED_BYTES = 16000,
    SMAC_SAV_CONTINENT_COUNT = 128,
    SMAC_SAV_CONTINENT_BYTES = 28,
    SMAC_SAV_PROTOTYPE_COUNT = 512,
    SMAC_SAV_PROTOTYPE_BYTES = 52,
    SMAC_SAV_PROTOTYPE_BLOCK_BYTES = 30720,
    SMAC_SAV_PROTOTYPE_TAIL_BYTES = SMAC_SAV_PROTOTYPE_BLOCK_BYTES -
        SMAC_SAV_PROTOTYPE_COUNT * SMAC_SAV_PROTOTYPE_BYTES,
    SMAC_SAV_VEH_BYTES = 52,
    SMAC_SAV_BASE_BYTES_SMAC = 304,
    SMAC_SAV_BASE_BYTES_SMAX = 308,
    SMAC_SAV_BASE_NAME_BYTES = 25,
    SMAC_SAV_SCENARIO_PATH_BYTES = 256,
    SMAC_SAV_TAIL_CORE_BYTES = 604,
    SMAC_SAV_TAIL_HISTORY_BYTES = 10144,
    SMAC_SAV_TAIL_FOOTER_BYTES = 52,
    SMAC_SAV_TAIL_SMAX_EXTRA_BYTES = 32,
    SMAC_SAV_MAX_VEHICLES = 4096,
    SMAC_SAV_MAX_BASES = 1024,
    SMAC_SAV_MAX_REPLAY_BYTES = 1024 * 1024,
    SMAC_SAV_MAX_FILE_BYTES = 16 * 1024 * 1024,
    SMAC_SAV_MP_OBFUSCATED_FLAG = 0x10000000,
    SMAC_SAV_MP_EXT_FLAG_OFFSET_SMAC = 796,
    SMAC_SAV_MP_EXT_FLAG_OFFSET_SMAX = 1716,
    SMAC_SAV_MP_TAIL_FLAG = 0x20,
    SMAC_SAV_MP_TAIL_PRE_QUEUE_EXTRA = 9536,
    SMAC_SAV_MP_TAIL_QUEUE_COUNT = 28,
    SMAC_SAV_MP_TAIL_POST_QUEUE_BYTES = 236,
    SMAC_SAV_MP_QUEUE_MAX_ITEMS = 1024,
    SMAC_SAV_MP_QUEUE_MAX_ITEM_BYTES = 4096,
    SMAC_SAV_RULES_HISTORY_FLAG = 0x00004000,
    SMAC_SAV_SCENARIO_PATH_FLAG = 0x00000040,
    SMAC_SAV_BASE_OBJECTIVE_FLAG = 0x00008000
};

typedef enum smac_sav_variant {
    SMAC_SAV_VARIANT_SMAC = 0,
    SMAC_SAV_VARIANT_SMAX = 1
} smac_sav_variant;

typedef struct smac_sav_faction_meta {
    uint8_t active;
    char filename[SMAC_SAV_FACTION_NAME_BYTES + 1];
    char search_key[SMAC_SAV_FACTION_NAME_BYTES + 1];
    char leader_name[SMAC_SAV_FACTION_NAME_BYTES + 1];
    char leader_title[SMAC_SAV_FACTION_NAME_BYTES + 1];
    char formal_name[SMAC_SAV_FACTION_FORMAL_BYTES + 1];
} smac_sav_faction_meta;

typedef struct smac_sav_continent {
    uint8_t raw[SMAC_SAV_CONTINENT_BYTES];
} smac_sav_continent;

typedef struct smac_sav_prototype {
    char name[33];
    uint32_t ability_flags;
    uint8_t chassis_id;
    uint8_t weapon_id;
    uint8_t armor_id;
    uint8_t reactor_id;
    uint8_t carry_capacity;
    uint8_t cost;
    uint8_t plan;
    int16_t preq_tech;
    uint8_t raw[SMAC_SAV_PROTOTYPE_BYTES];
} smac_sav_prototype;

typedef struct smac_sav_vehicle {
    int16_t x;
    int16_t y;
    uint32_t state;
    uint16_t flags;
    int16_t unit_id;
    uint8_t faction_id;
    uint8_t order;
    int16_t home_base_id;
    uint8_t raw[SMAC_SAV_VEH_BYTES];
} smac_sav_vehicle;

typedef struct smac_sav_base {
    int16_t x;
    int16_t y;
    uint8_t faction_id;
    uint8_t faction_id_former;
    uint8_t pop_size;
    uint32_t event_flags;
    uint8_t is_objective;
    char name[SMAC_SAV_BASE_NAME_BYTES + 1];
    uint8_t raw[SMAC_SAV_BASE_BYTES_SMAX];
    size_t raw_len;
} smac_sav_base;

typedef struct smac_sav_header {
    uint32_t version;
    uint8_t is_smax;
    uint8_t is_obfuscated_multiplayer;
    uint8_t has_mp_tail;
    uint8_t has_scenario_path;
    uint8_t has_history_block;
    uint8_t human_players_mask;
    uint32_t game_flags;
    uint32_t game_rules;
    uint32_t game_more_rules;
    uint32_t scenario_flags;
    uint32_t declared_vehicles;
    uint32_t declared_bases;
    uint32_t turn_current;
    uint32_t year_current;
    uint32_t map_axis_x;
    uint32_t map_axis_y;
    uint32_t map_landmark_count;
    size_t map_end_offset;
} smac_sav_header;

typedef struct smac_sav {
    uint32_t version;
    uint8_t is_smax;
    uint8_t has_mp_tail;
    uint8_t has_scenario_path;
    uint8_t has_history_block;
    uint8_t human_players_mask;
    uint32_t game_flags;
    uint32_t game_rules;
    uint32_t game_more_rules;
    uint32_t scenario_flags;
    uint32_t declared_vehicles;
    uint32_t declared_bases;
    uint32_t turn_current;
    uint32_t year_current;
    char scenario_path[SMAC_SAV_SCENARIO_PATH_BYTES + 1];
    char scenario_subpath[SMAC_SAV_SCENARIO_PATH_BYTES + 1];
    int32_t objective_victory_count;
    int32_t objective_instant_count;
    int32_t scenario_param_a;
    int32_t scenario_param_b;
    uint32_t scenario_start_year;
    uint32_t scenario_end_year;
    smac_sav_faction_meta factions[SMAC_SAV_MAX_FACTIONS];
    smac_map map;
    uint8_t *pre_map;
    size_t pre_map_len;
    uint8_t *post_map_fixed;
    uint8_t *replay_data;
    uint8_t *proto_tail;
    uint8_t *tail_raw;
    uint32_t replay_bytes;
    smac_sav_continent continents[SMAC_SAV_CONTINENT_COUNT];
    smac_sav_prototype *prototypes;
    size_t prototype_count;
    smac_sav_vehicle *vehicles;
    size_t vehicle_count;
    smac_sav_base *bases;
    size_t base_count;
    size_t tail_len;
    uint32_t footer_tail_u32;
} smac_sav;

/*
 * Both functions require variant to be SMAC_SAV_VARIANT_SMAC or
 * SMAC_SAV_VARIANT_SMAX because both formats share the same 12-byte v86
 * magic and version prefix. Invalid variants return -1 without touching *out.
 *
 * Decode plaintext and obfuscated multiplayer v86 .sav and .SC files.
 * Validate the full framing and exact file length for the selected variant.
 * *out must be zero-initialized ({0}) or hold a previously decoded smac_sav.
 * On success, free prior allocations owned by *out and replace its state.
 * On error, leave *out untouched.
 */
int smac_sav_decode(const uint8_t *data, size_t len, smac_sav_variant variant, smac_sav *out);

/* Deep copy; out must be zero-initialized or own valid state. Atomic on error. */
int smac_sav_clone(const smac_sav *src, smac_sav *out);

/*
 * Encode plaintext and obfuscated multiplayer v86 .sav and .SC files.
 * Reject malformed or inconsistent state without changing either output.
 * Caller frees *out_buf.
 */
int smac_sav_encode(const smac_sav *sav, uint8_t **out_buf, size_t *out_len);

/*
 * Perform a zero-allocation, read-only peek at the plaintext v86 header and
 * embedded map prefix for the selected variant. Accept plaintext files and
 * obfuscated SMAC and SMAX multiplayer .sav and .SC files. Validate the magic,
 * version, save header bounds, and embedded map header and bounds. Leave *out
 * unchanged on error.
 */
int smac_sav_peek_header(const uint8_t *data, size_t len, smac_sav_variant variant, smac_sav_header *out);

/* Free all allocations owned by the decoded state, including the embedded map. */
void smac_sav_free(smac_sav *sav);

#endif
