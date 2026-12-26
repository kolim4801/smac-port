/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "sim/internal.h"
#include "core/replay.h"
#include "native_save_fixture.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(e) do { if (!(e)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #e); exit(1); } } while (0)
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define NONE SMAC_PREQ_NONE

static smac_chassis chassis[] = {{.name = "Frame", .speed = 1, .preq_idx = NONE}};
static smac_unit_proto units[] = {
    {.name = "Founder", .chassis_name = "Frame", .plan = 8, .cost = 4, .preq_idx = NONE},
};
static smac_faction factions[] = {{.file_stem = "team_a"}, {.file_stem = "team_b"}};
static smac_tech techs[] = {
    {.preq1_idx = NONE, .preq2_idx = NONE, .flags = 0x001},
    {.preq1_idx = 0, .preq2_idx = NONE},
    {.preq1_idx = 0, .preq2_idx = NONE, .ai = {1}, .flags = 0x008},
    {.preq1_idx = 1, .preq2_idx = NONE, .flags = 0x040},
    {.preq1_idx = 1, .preq2_idx = NONE, .flags = 0x080},
    {.preq1_idx = 1, .preq2_idx = NONE, .flags = 0x100},
};
static const smac_rules rules = {
    .chassis = chassis, .chassis_count = COUNT(chassis),
    .units = units, .unit_count = COUNT(units),
    .factions = factions, .faction_count = COUNT(factions),
    .techs = techs, .tech_count = COUNT(techs),
};
static const smac_world_gen_opts standard = {
    .world_size_idx = 2, .ocean_level = 1, .erosion_level = 1,
    .cloud_cover = 1, .native_life = 1, .difficulty = 2, .no_landmarks = 1,
};
enum { SEED = 42, HUMAN_MASK = (1 << 1) | (1 << 2) };

typedef struct {
    size_t land, high, rocky, rainy, fungus;
    uint16_t landmarks;
} map_stats;

static map_stats summarize(const smac_map *map)
{
    map_stats stats = {0};
    for (size_t i = 0; i < map->tile_count; ++i) {
        const smac_map_tile *tile = &map->tiles[i];
        uint8_t altitude = smac_tile_altitude_level(tile);
        stats.land += altitude > SMAC_MAP_SEA_LEVEL_MAX;
        stats.high += altitude >= 5;
        stats.rocky += smac_tile_rockiness(tile) == 2;
        stats.rainy += smac_tile_rainfall_raw(tile) >= 0x80;
        stats.fungus += !!(smac_tile_items(tile) & SMAC_ITEM_FUNGUS);
        stats.landmarks |= smac_tile_landmarks(tile);
    }
    return stats;
}

static void test_worldgen_options_and_determinism(void)
{
    smac_map a = {0}, b = {0};
    smac_world first = {0}, other = {0};
    smac_world_gen_opts low = standard, high = standard;
    low.no_landmarks = high.no_landmarks = 0;
    CHECK(smac_map_generate(&rules, &low, SEED, &a) == 0);
    CHECK(smac_map_generate(&rules, &low, SEED, &b) == 0);
    CHECK(a.axis_x == b.axis_x && a.axis_y == b.axis_y && a.tile_count == b.tile_count);
    CHECK(memcmp(a.tiles, b.tiles, a.tile_count * sizeof(*a.tiles)) == 0);
    CHECK(a.landmark_count > 0 && a.landmark_count == b.landmark_count);
    for (size_t i = 0; i < a.landmark_count; ++i) {
        CHECK(a.landmarks[i].x == b.landmarks[i].x && a.landmarks[i].y == b.landmarks[i].y);
        CHECK(strcmp(a.landmarks[i].name, b.landmarks[i].name) == 0);
    }
    CHECK(smac_map_generate(&rules, &low, SEED + 1, &b) == 0);
    CHECK(b.tile_count == a.tile_count);
    CHECK(memcmp(a.tiles, b.tiles, a.tile_count * sizeof(*a.tiles)) != 0);

    CHECK(smac_world_init_generated(&first, &rules, &low, SEED, HUMAN_MASK) == 0);
    CHECK(smac_world_init_generated(&other, &rules, &low, SEED, HUMAN_MASK) == 0);
    CHECK(smac_world_hash(&first) == smac_world_hash(&other));
    CHECK(smac_world_init_generated(&other, &rules, &low, SEED + 1, HUMAN_MASK) == 0);
    CHECK(smac_world_hash(&first) != smac_world_hash(&other));
    CHECK(summarize(&a).landmarks != 0);
    CHECK(smac_map_generate(&rules, &standard, SEED, &b) == 0);
    CHECK(b.landmark_count == 0 && summarize(&b).landmarks == 0);

    low = high = standard;
    low.ocean_level = 0;
    high.ocean_level = 2;
    CHECK(smac_map_generate(&rules, &low, SEED, &a) == 0);
    CHECK(smac_map_generate(&rules, &high, SEED, &b) == 0);
    CHECK(a.tile_count == b.tile_count && summarize(&a).land > summarize(&b).land);

    low = high = standard;
    low.erosion_level = 0;
    high.erosion_level = 2;
    CHECK(smac_map_generate(&rules, &low, SEED, &a) == 0);
    CHECK(smac_map_generate(&rules, &high, SEED, &b) == 0);
    CHECK(summarize(&a).high > summarize(&b).high);
    CHECK(summarize(&a).rocky > summarize(&b).rocky);

    low = high = standard;
    low.cloud_cover = 0;
    high.cloud_cover = 2;
    CHECK(smac_map_generate(&rules, &low, SEED, &a) == 0);
    CHECK(smac_map_generate(&rules, &high, SEED, &b) == 0);
    CHECK(summarize(&a).rainy < summarize(&b).rainy);

    low = standard;
    low.world_size_idx = 0;
    CHECK(smac_map_generate(&rules, &low, SEED, &a) == 0);
    CHECK(smac_map_generate(&rules, &standard, SEED, &b) == 0);
    CHECK(a.axis_x < b.axis_x && a.axis_y < b.axis_y);

    size_t previous_fungus = 0;
    for (uint8_t level = 0; level <= 2; ++level) {
        smac_world_gen_opts opts = standard;
        opts.native_life = level;
        opts.difficulty = 2 * level;
        CHECK(smac_map_generate(&rules, &opts, SEED, &a) == 0);
        size_t fungus = summarize(&a).fungus;
        CHECK(fungus > previous_fungus);
        previous_fungus = fungus;
        CHECK(smac_world_init_generated(&other, &rules, &opts, SEED, HUMAN_MASK) == 0);
        CHECK(other.native_life_bias == (int)level - 1);
        CHECK(other.factions[1].difficulty == opts.difficulty);
        CHECK(other.factions[2].difficulty == opts.difficulty);
    }

    const smac_world_gen_opts invalid[] = {
        {.world_size_idx = 255}, {.ocean_level = 3}, {.erosion_level = 3},
        {.cloud_cover = 3}, {.native_life = 3}, {.difficulty = SMAC_RULES_DIFF_LEVELS},
        {.game_rules = UINT32_MAX}, {.axis_x = 17, .axis_y = 32},
        {.axis_x = 14, .axis_y = 32}, {.axis_x = 32}, {.axis_y = 32},
        {.axis_x = 32, .axis_y = SMAC_MAP_MAX_AXIS + 1},
    };
    smac_map_tile *saved_tiles = a.tiles;
    uint64_t saved_hash = smac_world_hash(&other);
    for (size_t i = 0; i < COUNT(invalid); ++i) {
        CHECK(smac_map_generate(&rules, &invalid[i], SEED, &a) < 0);
        CHECK(a.tiles == saved_tiles);
        CHECK(smac_world_init_generated(&other, &rules, &invalid[i], SEED, HUMAN_MASK) < 0);
        CHECK(smac_world_hash(&other) == saved_hash);
    }
    CHECK(smac_map_generate(&rules, &standard, SEED, NULL) < 0);
    CHECK(smac_world_init_generated(NULL, &rules, &standard, SEED, HUMAN_MASK) < 0);
    CHECK(smac_world_init_generated(&other, NULL, &standard, SEED, HUMAN_MASK) < 0);
    CHECK(smac_world_hash(&other) == saved_hash);
    /* Both generators accept NULL options and use defaults. */
    CHECK(smac_map_generate(NULL, NULL, SEED, &a) == 0);
    CHECK(smac_world_init_generated(&other, &rules, NULL, SEED, HUMAN_MASK) == 0);
    CHECK(other.native_life_bias == 0 && other.factions[1].difficulty == 2);

    smac_map_free(&a);
    smac_map_free(&b);
    smac_world_free(&first);
    smac_world_free(&other);
}

static void check_yield(const smac_world *w, uint8_t faction, smac_tile_yield expected, int line)
{
    smac_tile_yield actual = {0};
    if (smac_world_tile_yield(w, 0, 0, faction, &actual) == 0 &&
        actual.nutrients == expected.nutrients && actual.minerals == expected.minerals &&
        actual.energy == expected.energy) return;
    fprintf(stderr, "%s:%d: yield (%d, %d, %d), expected (%d, %d, %d)\n",
            __FILE__, line, actual.nutrients, actual.minerals, actual.energy,
            expected.nutrients, expected.minerals, expected.energy);
    exit(1);
}

#define expect_yield(w, f, e) check_yield((w), (f), (e), __LINE__)

static void test_base12_landmarks_and_tech_flags(void)
{
    static const struct {
        uint16_t bit;
        int sea;
        smac_tile_yield yield;
    } cases[] = {
        {SMAC_LM_CRATER,     0, {0, 1, 0}},
        {SMAC_LM_VOLCANO,    0, {0, 1, 1}},
        {SMAC_LM_JUNGLE,     0, {1, 0, 0}},
        {SMAC_LM_URANIUM,    0, {0, 0, 1}},
        {SMAC_LM_SARGASSO,   1, {1, 0, 0}},
        {SMAC_LM_RUINS,      0, {0, 0, 0}},
        {SMAC_LM_DUNES,      0, {0, 0, 0}},
        {SMAC_LM_FRESH,      1, {2, 0, 0}},
        {SMAC_LM_MESA,       0, {0, 0, 0}},
        {SMAC_LM_CANYON,     0, {0, 0, 0}},
        {SMAC_LM_GEOTHERMAL, 1, {1, 0, 1}},
        {SMAC_LM_RIDGE,      0, {0, 0, 1}},
    };
    smac_world_gen_opts opts = standard;
    opts.world_size_idx = 4;
    opts.no_landmarks = 0;
    smac_map map = {0};
    CHECK(smac_map_generate(&rules, &opts, SEED, &map) == 0);
    CHECK(map.landmark_count == COUNT(cases));
    CHECK(summarize(&map).landmarks == SMAC_LM_BASE_MASK);

    smac_sim_tile tile = {0};
    smac_world sample = {.axis_x = 2, .axis_y = 1, .tiles = &tile, .tile_count = 1};
    for (size_t i = 0; i < COUNT(cases); ++i) {
        const smac_map_landmark *center = &map.landmarks[i];
        size_t idx;
        CHECK(smac_map_tile_index(&map, center->x, center->y, &idx) == 0);
        const smac_map_tile *generated = &map.tiles[idx];
        uint8_t altitude = smac_tile_altitude_level(generated);
        uint8_t rock = smac_tile_rockiness(generated);
        uint8_t rain = smac_tile_rainfall_raw(generated);
        uint32_t items = smac_tile_items(generated);
        CHECK(smac_tile_landmarks(generated) == cases[i].bit);
        CHECK((altitude <= SMAC_MAP_SEA_LEVEL_MAX) == cases[i].sea);
        switch (cases[i].bit) {
        case SMAC_LM_VOLCANO: CHECK(altitude == 6 && rock == 2); break;
        case SMAC_LM_JUNGLE: CHECK(rain == 0x80); break;
        case SMAC_LM_SARGASSO: CHECK(items & SMAC_ITEM_FUNGUS); break;
        case SMAC_LM_RUINS:
            CHECK(items & SMAC_ITEM_MONOLITH);
            CHECK(!(items & (SMAC_ITEM_FOREST | SMAC_ITEM_RIVER)));
            break;
        case SMAC_LM_DUNES: CHECK(rain == 0 && rock == 0); break;
        case SMAC_LM_MESA: CHECK(altitude == 5 && rock == 0); break;
        case SMAC_LM_CANYON:
        case SMAC_LM_RIDGE: CHECK(rock == 2); break;
        default: break;
        }

        tile.landmarks = cases[i].bit;
        tile.altitude_level = SMAC_MAP_SEA_LEVEL_MAX + !cases[i].sea;
        expect_yield(&sample, 0, cases[i].yield);
        tile.altitude_level = SMAC_MAP_SEA_LEVEL_MAX + cases[i].sea;
        expect_yield(&sample, 0, ((smac_tile_yield){!cases[i].sea, 0, 0}));
    }
    smac_map_free(&map);

    tile.landmarks = SMAC_LM_BASE_MASK;
    tile.altitude_level = SMAC_MAP_SEA_LEVEL_MAX + 1;
    expect_yield(&sample, 0, ((smac_tile_yield){1, 2, 2}));
    tile.items = SMAC_ITEM_FOREST | SMAC_ITEM_NUTRIENT_RES;
    expect_yield(&sample, 0, ((smac_tile_yield){4, 4, 3}));
    tile.items |= SMAC_ITEM_FUNGUS;
    expect_yield(&sample, 0, ((smac_tile_yield){0, 0, 0}));
    tile.altitude_level = SMAC_MAP_SEA_LEVEL_MAX;
    tile.items = SMAC_ITEM_FUNGUS;
    expect_yield(&sample, 0, ((smac_tile_yield){2, 0, 1}));
    tile.items |= SMAC_ITEM_BOREHOLE;
    expect_yield(&sample, 0, ((smac_tile_yield){0, 6, 6}));
    tile.items |= SMAC_ITEM_MONOLITH;
    expect_yield(&sample, 0, ((smac_tile_yield){2, 2, 2}));
    tile.items |= SMAC_ITEM_BASE;
    expect_yield(&sample, 0, ((smac_tile_yield){2, 1, 1}));
    tile.items = SMAC_ITEM_BASE | SMAC_ITEM_NUTRIENT_RES;
    expect_yield(&sample, 0, ((smac_tile_yield){3, 1, 2}));

    smac_world w = {0};
    CHECK(smac_world_init_generated(&w, &rules, &standard, SEED, HUMAN_MASK) == 0);
    for (size_t i = 0; i < w.tile_count; ++i) w.tiles[i].visibility_mask = 0;
    for (uint8_t faction = 1; faction <= 2; ++faction) {
        CHECK(w.active_faction == faction);
        CHECK(smac_world_set_research(&w, faction, 0) == 0);
        w.factions[faction].research_accum = 10;
        CHECK(smac_world_end_turn(&w) == 0);
        CHECK(w.factions[faction].tech_count == (faction == 1 ? 2 : 1));
        CHECK(w.factions[faction].tech_mask[0] == (faction == 1 ? 5u : 1u));
        CHECK(w.factions[faction].research_target == 1);
        if (faction == 1) {
            for (size_t i = 0; i < w.tile_count; ++i)
                CHECK(w.tiles[i].visibility_mask == (1u << faction));
        }
    }

    tile = (smac_sim_tile){.altitude_level = SMAC_MAP_SEA_LEVEL_MAX + 1,
                           .items = SMAC_ITEM_FUNGUS};
    sample.rules = &rules;
    expect_yield(&sample, 1, ((smac_tile_yield){0, 0, 0}));
    for (int32_t tech = 3; tech <= 5; ++tech) {
        smac_sim_grant_tech(&w, 1, tech);
        sample.factions[1] = w.factions[1];
        expect_yield(&sample, 1, ((smac_tile_yield){tech >= 5, tech >= 4, 1}));
        expect_yield(&sample, 2, ((smac_tile_yield){0, 0, 0}));
    }
    smac_world_free(&w);
}

enum { NATIVE_CHECKSUM_BYTES = 8 };

static void rewrite_native_checksum(uint8_t *buf, size_t len)
{
    struct smac_replay hash;
    smac_replay_init(&hash);
    len -= NATIVE_CHECKSUM_BYTES;
    smac_replay_mix_mem(&hash, buf, len);
    uint64_t digest = smac_replay_digest(&hash);
    for (unsigned i = 0; i < NATIVE_CHECKSUM_BYTES; ++i)
        buf[len + i] = (uint8_t)(digest >> (8 * i));
}

static void test_planet_events_and_v7_persist(void)
{
    smac_resource_info resources[] = {{.nutrients = 1},
                                      {.nutrients = 2, .minerals = 40, .energy = 1}};
    smac_rules event_rules = rules;
    event_rules.resources = resources;
    event_rules.resource_count = COUNT(resources);
    smac_world w = {0}, loaded = {0};
    CHECK(smac_world_init_generated(&w, &event_rules, &standard, SEED, HUMAN_MASK) == 0);

    /* Use the same event-triggering draw on both sides of each gate. */
    smac_rng trigger;
    for (uint64_t seed = 0;; ++seed) {
        smac_rng_seed(&trigger, seed);
        smac_rng probe = trigger;
        if (smac_rng_below(&probe, 40) == 0) break;
    }
    for (unsigned i = 0; i < 3; ++i) {
        w.turn = i == 0 ? 18 : 19;
        w.year = 2100 + w.turn;
        w.game_rules = i == 1 ? 0 : SMAC_RULE_RANDOM_EVENTS;
        CHECK(smac_world_end_turn(&w) == 0 && w.active_faction == 2);
        w.rng = trigger;
        CHECK(smac_world_end_turn(&w) == 0 && w.active_faction == 1);
        CHECK(w.turn == (i == 0 ? 19u : 20u));
        if (i < 2) CHECK(w.sunspot_turns == 0);
        else CHECK(w.sunspot_turns >= 10 && w.sunspot_turns <= 20);
    }
    w.game_rules = 0;
    CHECK(!smac_world_is_perihelion(&w));

    for (w.turn = 0; w.turn < 160; ++w.turn) {
        w.year = 2100 + w.turn;
        CHECK(smac_world_is_perihelion(&w) == (w.turn % 80 >= 60));
    }
    CHECK(w.unit_count > 0 && w.units[0].faction_id == 1);
    CHECK(smac_sim_add_base(&w, 1, w.units[0].x, w.units[0].y, "Outpost", 1, NULL) == 0);
    w.turn = 59;
    w.year = 2159;
    int32_t damage[3];
    for (int bias = -1; bias <= 1; ++bias) {
        w.native_life_bias = (int8_t)bias;
        smac_sim_recalc_base(&w, 0);
        damage[bias + 1] = w.bases[0].eco_damage;
    }
    CHECK(damage[0] > 0 && damage[0] < damage[1] && damage[1] < damage[2]);
    w.native_life_bias = 0;
    ++w.turn;
    ++w.year;
    smac_sim_recalc_base(&w, 0);
    CHECK(w.bases[0].eco_damage == 2 * damage[1]);

    w.factions[1].diplo_flags[2] = w.factions[2].diplo_flags[1] = SMAC_DIPLO_COMMLINK;
    smac_diplo_offer offer = {.kind = SMAC_OFFER_TREATY, .from_faction = 1, .to_faction = 2,
                             .give_tech = -1, .want_tech = -1};
    w.sunspot_turns = 2;
    for (uint8_t remaining = 2; remaining > 0; --remaining) {
        uint32_t turn = w.turn;
        CHECK(smac_world_propose_diplomacy(&w, &offer, NULL, NULL) < 0);
        CHECK(smac_world_can_convene_council(&w, 1, SMAC_PROPOSAL_ELECT_GOVERNOR) == 0);
        CHECK(smac_world_end_turn(&w) == 0 && w.turn == turn && w.sunspot_turns == remaining);
        CHECK(smac_world_end_turn(&w) == 0 && w.turn == turn + 1);
        CHECK(w.sunspot_turns == remaining - 1);
    }
    CHECK(smac_world_can_convene_council(&w, 1, SMAC_PROPOSAL_ELECT_GOVERNOR));
    CHECK(smac_world_propose_diplomacy(&w, &offer, NULL, NULL) == 0);

    w.sunspot_turns = 12;
    w.native_life_bias = -1;
    smac_sim_recalc_base(&w, 0);
    uint8_t *buf = NULL;
    size_t len = 0;
    CHECK(smac_world_save_native(&w, &buf, &len) == 0);
    CHECK(len > SMAC_SIM_NATIVE_MAGIC_LEN + NATIVE_CHECKSUM_BYTES + 6);
    CHECK(buf[SMAC_SIM_NATIVE_MAGIC_LEN] == 12);
    CHECK(smac_world_load_native(buf, len, &event_rules, &loaded) == 0);
    CHECK(loaded.sunspot_turns == 12 && loaded.native_life_bias == -1);
    CHECK(smac_world_hash(&w) == smac_world_hash(&loaded));
    buf[len - NATIVE_CHECKSUM_BYTES - 5] = 2;
    rewrite_native_checksum(buf, len);
    CHECK(smac_world_load_native(buf, len, &event_rules, &loaded) < 0);

    /* Save base yields with the default bias that the v6 loader will use. */
    free(buf);
    w.native_life_bias = 0;
    smac_sim_recalc_base(&w, 0);
    CHECK(smac_world_save_native(&w, &buf, &len) == 0);

    len = strip_v12_native_fields(buf, len, &w);
    /* Drop v8 captured_by and the six tail bytes introduced in v7–v11. */
    size_t fac_off = 105u + 40u * w.landmark_count + 13u * w.tile_count;
    size_t fac_bytes = NATIVE_FACTION_BYTES_V11;
    size_t src = fac_off, dst = fac_off;
    for (size_t i = 0; i < SMAC_SIM_MAX_FACTIONS; ++i) {
        memmove(buf + dst, buf + src, fac_bytes - 1u);
        src += fac_bytes;
        dst += fac_bytes - 1u;
    }
    size_t post = len - NATIVE_CHECKSUM_BYTES - 6u - src;
    memmove(buf + dst, buf + src, post);
    buf[SMAC_SIM_NATIVE_MAGIC_LEN] = 6;
    len = dst + post + NATIVE_CHECKSUM_BYTES;
    rewrite_native_checksum(buf, len);
    CHECK(smac_world_load_native(buf, len, &event_rules, &loaded) == 0);
    CHECK(loaded.sunspot_turns == 0 && loaded.native_life_bias == 0);
    free(buf);
    smac_world_free(&loaded);
    smac_world_free(&w);
}

static const char *path_for_hash(const smac_vfs *vfs, uint64_t want)
{
    for (size_t i = 0; i < smac_vfs_count(vfs); ++i) {
        const char *path = smac_vfs_entry_path(vfs, i);
        uint64_t hash = UINT64_C(14695981039346656037);
        for (const unsigned char *p = (const unsigned char *)path; *p; ++p) {
            unsigned byte = *p;
            if (byte >= 'A' && byte <= 'Z') byte += 'a' - 'A';
            if (byte == '\\') byte = '/';
            hash ^= byte;
            hash *= UINT64_C(1099511628211);
        }
        if (hash == want) return path;
    }
    return NULL;
}

static void test_owner_planet_landmarks_and_worldgen(void)
{
    const char *dir = getenv("SMAC_OWNER_DIR");
    if (!dir || !*dir) return;
    smac_vfs *vfs = smac_vfs_open(dir, NULL);
    CHECK(vfs);
    const char *rpath = path_for_hash(vfs, UINT64_C(0xe1161c9015027a4d));
    const char *mpath = path_for_hash(vfs, UINT64_C(0xbe37d52f6712c58c));
    CHECK(rpath && mpath);
    smac_rules owner_rules = {0};
    smac_map map = {0};
    smac_world w = {0}, other = {0};
    uint8_t *buf = NULL;
    size_t len = 0;
    CHECK(smac_rules_load(vfs, rpath, &owner_rules) == 0);
    CHECK(smac_vfs_read_file(vfs, mpath, SMAC_MAP_MAX_FILE_BYTES, &buf, &len) == 0);
    CHECK(smac_map_decode(buf, len, &map) == 0);
    free(buf);
    CHECK(map.landmark_count > 0);
    CHECK(smac_world_init_from_map(&w, &owner_rules, &map, SEED, 0) == 0);

    size_t width = w.axis_x / 2, boosted = 0;
    for (size_t i = 0; i < w.tile_count; ++i) {
        smac_sim_tile *tile = &w.tiles[i];
        uint16_t lm = tile->landmarks;
        CHECK(lm == smac_tile_landmarks(&map.tiles[i]) && lm <= SMAC_LM_BASE_MASK);
        if (!lm) continue;

        int32_t y = (int32_t)(i / width), x = (int32_t)(2 * (i % width)) + (y & 1);
        smac_tile_yield marked, plain, bonus = {0};
        CHECK(smac_world_tile_yield(&w, x, y, 0, &marked) == 0);
        tile->landmarks = 0;
        CHECK(smac_world_tile_yield(&w, x, y, 0, &plain) == 0);
        tile->landmarks = lm;

        int sea = tile->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX;
        if (!(tile->items & (SMAC_ITEM_MONOLITH | SMAC_ITEM_BOREHOLE))) {
            if (sea) {
                bonus.nutrients = !!(lm & SMAC_LM_FRESH);
                bonus.energy = !!(lm & SMAC_LM_GEOTHERMAL);
            } else if (!(tile->items & SMAC_ITEM_FUNGUS)) {
                bonus.nutrients = !!(lm & SMAC_LM_JUNGLE);
                bonus.minerals = !!(lm & SMAC_LM_CRATER) + !!(lm & SMAC_LM_VOLCANO);
                bonus.energy = !!(lm & SMAC_LM_VOLCANO) + !!(lm & (SMAC_LM_URANIUM | SMAC_LM_RIDGE));
            }
        }
        int32_t gain = marked.nutrients - plain.nutrients;
        if (!sea && !plain.nutrients && (tile->items & SMAC_ITEM_MINE))
            CHECK(gain >= 0 && gain <= bonus.nutrients);
        else
            CHECK(gain == bonus.nutrients);
        CHECK(marked.minerals - plain.minerals == bonus.minerals);
        CHECK(marked.energy - plain.energy == bonus.energy);
        boosted += gain > 0 || bonus.minerals > 0 || bonus.energy > 0;
    }
    CHECK(boosted > 0);
    smac_map_free(&map);

    smac_world_gen_opts opts = standard;
    opts.no_landmarks = 0;
    CHECK(smac_world_init_generated(&w, &owner_rules, &opts, SEED, 0) == 0);
    CHECK(smac_world_init_generated(&other, &owner_rules, &opts, SEED, 0) == 0);
    CHECK(w.axis_x == 80 && w.axis_y == 80 && w.tile_count == 3200 && w.landmark_count > 0);
    CHECK(smac_world_hash(&w) == smac_world_hash(&other));
    uint32_t start = w.turn;
    for (unsigned round = 0; round < 4; ++round) {
        uint32_t turn = w.turn;
        for (size_t i = 0; i < owner_rules.faction_count && w.turn == turn; ++i) {
            CHECK(smac_world_ai_take_turn(&w, NULL) == 0);
            CHECK(smac_world_end_turn(&w) == 0);
            CHECK(smac_world_ai_take_turn(&other, NULL) == 0);
            CHECK(smac_world_end_turn(&other) == 0);
        }
        CHECK(w.turn == turn + 1 && other.turn == w.turn);
        CHECK(smac_world_ai_run_native_turn(&w, NULL) == 0);
        CHECK(smac_world_ai_run_native_turn(&other, NULL) == 0);
        CHECK(smac_world_hash(&w) == smac_world_hash(&other));
    }
    CHECK(w.turn == start + 4);
    buf = NULL;
    CHECK(smac_world_save_native(&w, &buf, &len) == 0);
    CHECK(buf[SMAC_SIM_NATIVE_MAGIC_LEN] == 12);
    CHECK(smac_world_load_native(buf, len, &owner_rules, &other) == 0);
    CHECK(smac_world_hash(&w) == smac_world_hash(&other));
    free(buf);
    smac_world_free(&other);
    smac_world_free(&w);
    smac_rules_free(&owner_rules);
    smac_vfs_close(vfs);
}

int main(void)
{
    test_worldgen_options_and_determinism();
    test_base12_landmarks_and_tech_flags();
    test_planet_events_and_v7_persist();
    test_owner_planet_landmarks_and_worldgen();
    puts("Worldgen checks passed");
    return 0;
}
