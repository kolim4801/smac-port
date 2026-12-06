/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "sim/world.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(e) do { if (!(e)) { \
    fprintf(stderr, "%s:%d: %s\n", __func__, __LINE__, #e); exit(EXIT_FAILURE); \
} } while (0)
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define REJECT(w, e) do { \
    unsigned char snapshot[sizeof(w)]; \
    memcpy(snapshot, &(w), sizeof(w)); \
    uint64_t before = smac_world_hash(&(w)); \
    CHECK((e) != 0 && !memcmp(snapshot, &(w), sizeof(w))); \
    CHECK(smac_world_hash(&(w)) == before); \
} while (0)

static const uint64_t seed = UINT64_C(0x123456789abcdef0);
static smac_rule_row rows[29] = {
    [0] = {1, {1}, {3}}, [5] = {1, {1}, {3}}, [6] = {1, {1}, {2}},
    [17] = {2, {1, 1}, {3, 2}}
};
static smac_resource_info resources[9] = {
    [0] = {"Water", 1, 0, 0, 0}, [1] = {"Center", 3, 2, 3, 0}
};
static smac_chassis chassis[] = {
    {.name = "Foot", .speed = 1}, {.name = "Wheel", .speed = 2},
    {.name = "Hull", .speed = 2, .triad = 1}
};
static smac_reactor reactors[] = {{.power = 1}, {.power = 2}};
static smac_weapon weapons[] = {
    {.name = "Tool"}, {.name = "Kinetic", .offense = 1}, {.name = "Mental", .offense = -1}
};
static smac_defense defenses[] = {
    {.name = "Bare"}, {.name = "Shell", .defense = 1}, {.name = "Ward", .defense = -1}
};
static smac_unit_proto units[] = {
    {.name = "Settler", .chassis_name = "Foot", .weapon_name = "Tool",
     .defense_name = "Bare", .plan = 8, .cost = 2, .preq_idx = SMAC_PREQ_NONE},
    {.name = "Builder", .chassis_name = "Foot", .weapon_name = "Tool",
     .defense_name = "Bare", .plan = 9, .cost = 2, .preq_idx = SMAC_PREQ_NONE},
    {.name = "Sentry", .chassis_name = "Foot", .weapon_name = "Kinetic",
     .defense_name = "Shell", .cost = 2, .preq_idx = SMAC_PREQ_NONE},
    {.name = "Psion", .chassis_name = "Foot", .weapon_name = "Mental",
     .defense_name = "Ward", .cost = 2, .preq_idx = SMAC_PREQ_NONE}
};
static smac_facility facilities[] = {
    {.name = "Depot", .cost = 2, .preq_idx = 0},
    {.name = "Hall", .cost = 3, .preq_idx = SMAC_PREQ_NONE}
};
static smac_faction factions[] = {
    {.file_stem = "FAC1"}, {.file_stem = "FAC2"}, {.file_stem = "FAC3"}, {.file_stem = "FAC4"},
    {.file_stem = "FAC5"}, {.file_stem = "FAC6"}, {.file_stem = "FAC7"}
};
static const smac_rules rules = {
    .rules = rows, .rule_count = COUNT(rows), .resources = resources, .resource_count = COUNT(resources),
    .chassis = chassis, .chassis_count = COUNT(chassis), .reactors = reactors, .reactor_count = COUNT(reactors),
    .weapons = weapons, .weapon_count = COUNT(weapons), .defenses = defenses, .defense_count = COUNT(defenses),
    .units = units, .unit_count = COUNT(units), .facilities = facilities, .facility_count = COUNT(facilities),
    .factions = factions, .faction_count = COUNT(factions)
};

static smac_map synthetic_map(smac_map_tile tiles[60])
{
    for (size_t i = 0; i < 60; ++i)
        tiles[i] = (smac_map_tile){{4u << 5, 0, 0, 1, 0, 0, 0x80, 0xff}};
    tiles[25].raw[9] = SMAC_ITEM_ROAD >> 8;
    tiles[26].raw[9] = SMAC_ITEM_ROAD >> 8;
    tiles[15].raw[0] = 0;
    tiles[58].raw[5] = 2u << 6;
    tiles[59].raw[8] = SMAC_ITEM_FUNGUS;
    return (smac_map){.axis_x = 12, .axis_y = 10, .tiles = tiles, .tile_count = 60};
}

static void test_hotseat_and_topology(void)
{
    smac_map_tile tiles[60];
    smac_map map = synthetic_map(tiles);
    smac_world w = {0};
    CHECK(!smac_world_init_from_map(&w, &rules, &map, seed, 0x7e));
    REJECT(w, smac_world_init_from_map(&w, &rules, &map, seed, 0xfe));
    REJECT(w, smac_world_init_from_map(&w, &rules, &map, seed, 0x01));
    for (unsigned f = 1; f <= 7; ++f)
        CHECK(w.factions[f].active && w.factions[f].is_human == (f <= 6) &&
              w.factions[f].hotseat_seat == (f <= 6 ? f : 0));
    CHECK(w.active_seat_player == 1);
    int32_t x, y;
    CHECK(!smac_world_step(&w, 0, 0, SMAC_DIR_W, &x, &y) && x == 10 && y == 0);
    CHECK(!smac_world_step(&w, 11, 1, SMAC_DIR_E, &x, &y) && x == 1 && y == 1);
    CHECK(smac_world_step(&w, 0, 0, SMAC_DIR_N, &x, &y) != 0 && x == 1 && y == 1);
    CHECK(smac_world_step(&w, 1, 0, SMAC_DIR_E, &x, &y) != 0 && x == 1 && y == 1);
    smac_world_free(&w);
}

static void place(smac_world *w, size_t i, int16_t x, int16_t y)
{
    smac_sim_unit *u = &w->units[i];
    int16_t old_x = u->x, old_y = u->y;
    uint32_t occupant;
    u->x = x;
    u->y = y;
    if (smac_world_find_unit_at(w, old_x, old_y, 0, &occupant))
        smac_world_tile_at(w, old_x, old_y)->items &= ~SMAC_ITEM_UNIT;
    smac_world_tile_at(w, x, y)->items |= SMAC_ITEM_UNIT;
}

static void setup(smac_world *w)
{
    smac_map_tile tiles[60];
    smac_map map = synthetic_map(tiles);
    CHECK(!smac_world_init_from_map(w, &rules, &map, seed, 0x06));
    CHECK(w->unit_count == 14 && w->protos[0].plan == 8);
    CHECK(w->protos[2].offense == 1 && w->protos[2].defense == 1 && w->protos[2].speed == 1);
    CHECK(w->protos[3].is_psi_weapon && w->protos[3].is_psi_armor);
    for (size_t i = 2; i < w->unit_count; ++i) place(w, i, 8, 8);
    place(w, 0, 0, 4);
    place(w, 1, 2, 4);
}

static void advance(smac_world *w, unsigned seats)
{
    while (seats--) CHECK(!smac_world_end_turn(w));
}

static uint64_t combat_and_growth(smac_combat_result *normal, smac_combat_result *psi)
{
    smac_world w = {0};
    setup(&w);
    uint32_t base, sentinel = UINT32_MAX, scout = w.units[1].id;
    CHECK(!smac_world_found_base(&w, w.units[0].id, NULL, &base) && !w.units[0].alive);
    CHECK(w.base_count == 1 && w.bases[0].id == base && w.bases[0].pop_size == 1);
    CHECK(smac_world_tile_at(&w, 0, 4)->items & SMAC_ITEM_BASE);
    CHECK(w.bases[0].nutrients_net > 0 && w.bases[0].minerals_net > 0 && w.bases[0].energy_net > 0);
    CHECK(!smac_world_tile_in_sight(&w, 0, 0, 1));
    CHECK(smac_world_tile_in_sight(&w, 1, 1, 1));
    CHECK(w.bases[0].energy_net == 3 && w.bases[0].labs_out == 2 &&
          w.bases[0].economy_out == 1);
    REJECT(w, smac_world_found_base(&w, scout, NULL, &sentinel));
    w.units[1].proto_id = 0;
    REJECT(w, smac_world_found_base(&w, scout, NULL, &sentinel));
    CHECK(sentinel == UINT32_MAX);
    w.units[1].proto_id = 2;

    smac_world_tile_at(&w, 4, 4)->visibility_mask = 0;
    CHECK(!smac_world_tile_visible(&w, 4, 4, 1));
    CHECK(!smac_world_move_unit(&w, scout, SMAC_DIR_E, NULL) && w.units[1].moves_thirds == 2);
    CHECK(w.units[1].x == 4 && smac_world_tile_visible(&w, 4, 4, 1));
    place(&w, 3, 5, 3);
    REJECT(w, smac_world_move_unit(&w, scout, SMAC_DIR_E, NULL));
    place(&w, 3, 8, 4);
    place(&w, 2, 8, 4);
    advance(&w, 1);
    CHECK(!smac_world_found_base(&w, w.units[2].id, NULL, NULL));
    CHECK(!smac_world_set_base_prod(&w, w.bases[1].id, 1, 1));
    advance(&w, 6);
    CHECK(!smac_world_move_unit(&w, scout, SMAC_DIR_E, NULL));
    CHECK(w.units[1].x == 6 && w.units[1].moves_thirds == 0);
    advance(&w, 7);
    CHECK(w.units[1].moves_thirds == 3);
    REJECT(w, smac_world_move_unit(&w, scout, SMAC_DIR_N, NULL));
    w.units[3].hp = 1;
    CHECK(!smac_world_move_unit(&w, scout, SMAC_DIR_E, normal));
    CHECK(normal->happened && normal->attacker_won && normal->base_captured && normal->rounds);
    CHECK(!w.units[3].alive && w.bases[1].faction_id == 1 && smac_world_tile_at(&w, 8, 4)->owner == 1);

    place(&w, 4, 2, 8);
    place(&w, 5, 4, 8);
    w.units[4].faction_id = 1;
    w.units[4].proto_id = 3;
    w.units[4].morale = w.units[5].morale = 2;
    CHECK(!smac_world_move_unit(&w, w.units[4].id, SMAC_DIR_E, psi));
    CHECK(psi->happened && psi->rounds && !psi->base_captured);
    CHECK(psi->attacker_strength == 300 && psi->defender_strength == 200);
    CHECK(w.units[4].alive != w.units[5].alive);

    CHECK(w.bases[0].pop_size == 2);
    uint32_t built_id = 0;
    CHECK(!smac_world_find_unit_at(&w, 0, 4, 1, &built_id) && built_id > 14);
    CHECK(w.unit_count == 14);
    size_t built_slot = 0;
    while (built_slot < w.unit_count && w.units[built_slot].id != built_id)
        ++built_slot;
    CHECK(built_slot < w.unit_count);
    CHECK(w.units[built_slot].alive && w.units[built_slot].proto_id == 2 &&
          w.units[built_slot].faction_id == 1 && w.units[built_slot].x == 0 &&
          w.units[built_slot].y == 4);
    int32_t credits = w.factions[1].energy_credits, research = w.factions[1].research_accum;
    REJECT(w, smac_world_set_base_prod(&w, base, 1, 0));
    CHECK(!smac_world_set_base_prod(&w, base, 1, 1));
    advance(&w, 21);
    CHECK(w.bases[0].facilities_mask[0] & UINT64_C(2));
    CHECK(w.factions[1].energy_credits > credits && w.factions[1].research_accum > research);
    uint64_t hash = smac_world_hash(&w);
    smac_world_free(&w);
    return hash;
}

static void same_combat(smac_combat_result a, smac_combat_result b)
{
    CHECK(a.happened == b.happened && a.attacker_won == b.attacker_won &&
          a.base_captured == b.base_captured && a.attacker_id == b.attacker_id &&
          a.defender_id == b.defender_id && a.rounds == b.rounds &&
          a.attacker_strength == b.attacker_strength && a.defender_strength == b.defender_strength &&
          a.attacker_hp_left == b.attacker_hp_left && a.defender_hp_left == b.defender_hp_left);
}

static void test_found_move_zoc_combat_and_growth(void)
{
    smac_combat_result a, b, c, d;
    uint64_t first = combat_and_growth(&a, &b);
    CHECK(combat_and_growth(&c, &d) == first);
    same_combat(a, c);
    same_combat(b, d);
}

static void test_faction_calibration(void)
{
    smac_chassis test_chassis[] = {{.name = "Infantry", .cost = 1, .speed = 1, .triad = 0}};
    smac_reactor test_reactors[] = {{.power = 1}};
    smac_weapon test_weapons[] = {{.name = "Gun", .short_name = "Gun", .offense = 1, .cost = 1}};
    smac_defense test_defenses[] = {{.name = "Scout", .short_name = "Scout", .defense = 1, .cost = 1}};
    smac_unit_proto test_units[] = {
        {.name = "Colony Pod", .chassis_name = "Infantry", .weapon_name = "Gun",
         .defense_name = "Scout", .plan = 8, .cost = 0, .preq_idx = SMAC_PREQ_NONE},
        {.name = "Scout", .chassis_name = "Infantry", .weapon_name = "Gun",
         .defense_name = "Scout", .cost = 0, .preq_idx = SMAC_PREQ_NONE}
    };
    smac_facility test_facilities[] = {
        {.name = "HQ", .cost = 5, .maint = 0, .preq_idx = SMAC_PREQ_NONE},
        {.preq_idx = SMAC_PREQ_NONE}, {.preq_idx = SMAC_PREQ_NONE},
        {.name = "Perimeter", .preq_idx = SMAC_PREQ_NONE}
    };
    smac_tech test_techs[] = {
        {.name = "Test Tech", .preq1_idx = SMAC_PREQ_NONE, .preq2_idx = SMAC_PREQ_NONE}
    };
    char names[][SMAC_RULES_MAX_NAME] = {"First City", "Second City"};
    smac_faction test_factions[] = {
        {.file_stem = "TESTO", .mods = {{"FACILITY", "4"}, {"SOCIAL", "+GROWTH"},
                                       {"SOCIAL", "+INDUSTRY"}},
         .mod_count = 3, .base_names = names, .base_name_count = COUNT(names)}
    };
    const smac_rules test_rules = {
        .chassis = test_chassis, .chassis_count = COUNT(test_chassis),
        .reactors = test_reactors, .reactor_count = COUNT(test_reactors),
        .weapons = test_weapons, .weapon_count = COUNT(test_weapons),
        .defenses = test_defenses, .defense_count = COUNT(test_defenses),
        .units = test_units, .unit_count = COUNT(test_units),
        .facilities = test_facilities, .facility_count = COUNT(test_facilities),
        .techs = test_techs, .tech_count = COUNT(test_techs),
        .factions = test_factions, .faction_count = COUNT(test_factions)
    };
    smac_map_tile tiles[12];
    for (size_t i = 0; i < COUNT(tiles); ++i)
        tiles[i] = (smac_map_tile){{4u << 5, 0, 0, 1, 0, 0, 0x80, 0xff}};
    smac_map map = {.axis_x = 4, .axis_y = 6, .tiles = tiles, .tile_count = COUNT(tiles)};
    smac_world w = {0};
    CHECK(!smac_world_init_from_map(&w, &test_rules, &map, seed, 0x02));
    CHECK(w.protos[0].cost == 1 && w.protos[1].cost == 1);
    place(&w, 0, 0, 0);
    CHECK(!smac_world_found_base(&w, w.units[0].id, NULL, NULL));
    smac_sim_base *b = &w.bases[0];
    const uint64_t hq = UINT64_C(1), perimeter = UINT64_C(1) << 3;
    CHECK(!strcmp(b->name, "First City"));
    CHECK((b->facilities_mask[0] & (hq | perimeter)) == (hq | perimeter));
    CHECK(b->energy_net == 1 && b->labs_out == 1 && b->economy_out == 0);

    CHECK(!smac_world_set_base_prod(&w, b->id, 0, 1));
    uint32_t scout = w.next_unit_id;
    /* A size-one base needs two nutrient rows. A Scout needs one mineral row. */
    b->nutrients_stored = 17 - b->nutrients_net;
    b->minerals_stored = 8 - b->minerals_net;
    advance(&w, 1);
    CHECK(b->pop_size == 1 && b->nutrients_stored == 17);
    CHECK(w.next_unit_id == scout && b->minerals_stored == 8);
    b->nutrients_stored = 18 - b->nutrients_net;
    b->minerals_stored = 9 - b->minerals_net;
    advance(&w, 1);
    CHECK(b->pop_size == 2 && b->nutrients_stored == 0);
    CHECK(w.next_unit_id == scout + 1 && b->minerals_stored == 0);

    CHECK(!smac_world_set_base_prod(&w, b->id, 0, 0));
    b->minerals_stored = 9 - b->minerals_net;
    uint32_t colony = w.next_unit_id;
    advance(&w, 1);
    CHECK(w.next_unit_id == colony + 1);
    CHECK(w.units[w.unit_count - 1].id == colony);
    place(&w, w.unit_count - 1, 0, 4);
    CHECK(!smac_world_found_base(&w, colony, NULL, NULL));
    CHECK(w.base_count == 2 && !strcmp(w.bases[1].name, "Second City"));
    CHECK((w.bases[1].facilities_mask[0] & (hq | perimeter)) == perimeter);
    smac_world_free(&w);
}

static uint8_t *round_trip(const smac_world *w, smac_world *copy, size_t *len)
{
    uint8_t *data = NULL;
    CHECK(!smac_world_save_native(w, &data, len));
    CHECK(!smac_world_load_native(data, *len, w->rules, copy));
    CHECK(smac_world_hash(w) == smac_world_hash(copy));
    return data;
}

static void test_native_save_reload_and_corruption(void)
{
    smac_world w = {0}, copy = {0};
    setup(&w);
    CHECK(!smac_world_found_base(&w, w.units[0].id, NULL, NULL));
    CHECK(!smac_world_move_unit(&w, w.units[1].id, SMAC_DIR_E, NULL));
    size_t len;
    uint8_t *data = round_trip(&w, &copy, &len);
    uint8_t *bad = malloc(len + 1);
    CHECK(bad);
    memcpy(bad, data, len);
    bad[len] = 0;
    bad[0] ^= 1;
    REJECT(copy, smac_world_load_native(bad, len, &rules, &copy));
    REJECT(copy, smac_world_load_native(data, len - 1, &rules, &copy));
    bad[0] = data[0];
    REJECT(copy, smac_world_load_native(bad, len + 1, &rules, &copy));
    bad[len - 1] ^= 1;
    REJECT(copy, smac_world_load_native(bad, len, &rules, &copy));
    smac_rules changed = rules;
    smac_rule_row modified[COUNT(rows)];
    memcpy(modified, rows, sizeof(modified));
    changed.rules = modified;
    ++modified[0].values[0];
    REJECT(copy, smac_world_load_native(data, len, &changed, &copy));
    free(bad);
    free(data);
    for (unsigned i = 0; i < 3; ++i) {
        smac_dir dir = i % 2 ? SMAC_DIR_E : SMAC_DIR_W;
        CHECK(!smac_world_move_unit(&w, w.units[1].id, dir, NULL));
        CHECK(!smac_world_move_unit(&copy, copy.units[1].id, dir, NULL));
        advance(&w, 7);
        advance(&copy, 7);
        CHECK(smac_world_hash(&w) == smac_world_hash(&copy));
    }
    if (getenv("SMAC_PRINT_SIM_DIGEST"))
        printf("SIM_DIGEST=%016" PRIx64 "\n", smac_world_hash(&w));
    smac_world_free(&copy);
    smac_world_free(&w);
}

static const char *path_for_hash(const smac_vfs *vfs, uint64_t wanted)
{
    for (size_t i = 0; i < smac_vfs_count(vfs); ++i) {
        const char *path = smac_vfs_entry_path(vfs, i);
        uint64_t hash = UINT64_C(14695981039346656037);
        for (const unsigned char *p = (const unsigned char *)path; *p; ++p) {
            unsigned c = *p >= 0x41 && *p <= 0x5a ? *p + 0x20u : *p;
            hash = (hash ^ c) * UINT64_C(1099511628211);
        }
        if (hash == wanted) return path;
    }
    fprintf(stderr, "Missing VFS path hash %016" PRIx64 "\n", wanted);
    exit(EXIT_FAILURE);
}

static void check_round_trip(const smac_world *w)
{
    smac_world copy = {0};
    size_t len;
    free(round_trip(w, &copy, &len));
    smac_world_free(&copy);
}

static void test_owner_real_world(void)
{
    const char *owner = getenv("SMAC_OWNER_DIR"), *fixture = getenv("SMAC_FIXTURE_DIR");
    if (!owner || !*owner) return;
    smac_vfs *vfs = smac_vfs_open(owner, NULL);
    CHECK(vfs);
    smac_rules base = {0}, expansion = {0};
    smac_map map = {0};
    smac_world w = {0};
    smac_sav sav = {0};
    uint8_t *data;
    size_t len;
    CHECK(!smac_rules_load(vfs, path_for_hash(vfs, UINT64_C(0xe1161c9015027a4d)), &base));
    CHECK(!smac_vfs_read_file(vfs, path_for_hash(vfs, UINT64_C(0xbe37d52f6712c58c)),
                              SMAC_MAP_MAX_FILE_BYTES, &data, &len));
    CHECK(!smac_map_decode(data, len, &map));
    free(data);
    CHECK(!smac_world_init_from_map(&w, &base, &map, seed, 2) && w.unit_count == 14);
    for (unsigned f = 1; f <= 7; ++f) CHECK(w.factions[f].active);
    CHECK(!smac_world_found_base(&w, w.units[0].id, NULL, NULL));
    smac_dir dir = SMAC_DIR_N;
    while (dir < SMAC_DIR_COUNT && smac_world_move_unit(&w, w.units[1].id, dir, NULL)) ++dir;
    CHECK(dir < SMAC_DIR_COUNT && (w.units[1].x != w.bases[0].x || w.units[1].y != w.bases[0].y));
    advance(&w, 14);
    CHECK(w.turn == 3);
    check_round_trip(&w);

    CHECK(!smac_vfs_read_file(vfs, path_for_hash(vfs, UINT64_C(0x4daa696b64e98713)),
                              SMAC_SAV_MAX_FILE_BYTES, &data, &len));
    CHECK(!smac_sav_decode(data, len, SMAC_SAV_VARIANT_SMAC, &sav));
    free(data);
    CHECK(!smac_world_init_from_sav(&w, &base, &sav, seed, 2));
    CHECK(w.base_count == 4 && w.unit_count == 7);
    check_round_trip(&w);

    if (fixture && *fixture) {
        smac_vfs *fixtures = smac_vfs_open(fixture, NULL);
        CHECK(fixtures);
        CHECK(!smac_vfs_read_file(fixtures, path_for_hash(fixtures, UINT64_C(0x60062f525328191f)),
                                  SMAC_SAV_MAX_FILE_BYTES, &data, &len));
        CHECK(!smac_sav_decode(data, len, SMAC_SAV_VARIANT_SMAC, &sav));
        free(data);
        CHECK(sav.human_players_mask == 0x04);
        CHECK(!smac_world_init_from_sav(&w, &base, &sav, seed, 0));
        CHECK(w.factions[2].is_human == 1 && w.factions[1].is_human == 0);
        CHECK(w.base_count > 0 && w.bases[0].faction_id == 2);
        CHECK((w.bases[0].facilities_mask[0] & UINT64_C(0x09)) == UINT64_C(0x09));
        CHECK(w.factions[2].tech_count >= 1);
        CHECK(!smac_world_tile_in_sight(&w, 24, 10, 2));
        CHECK(w.bases[0].prod_is_facility == 0 && w.bases[0].prod_id == 0);
        CHECK(w.bases[0].nutrients_stored == 1 && w.bases[0].minerals_stored == 15);
        CHECK((smac_world_tile_at_const(&w, 21, 5)->items & SMAC_ITEM_MINERAL_RES) != 0);
        CHECK((smac_world_tile_at_const(&w, 27, 5)->items & SMAC_ITEM_NUTRIENT_RES) != 0);
        CHECK((smac_world_tile_at_const(&w, 25, 5)->items & SMAC_ITEM_ENERGY_RES) == 0);

        CHECK(!smac_rules_load(vfs, path_for_hash(vfs, UINT64_C(0x1685918632c7e40f)), &expansion));
        CHECK(!smac_vfs_read_file(fixtures, path_for_hash(fixtures, UINT64_C(0x9fbd887fe1cb8e20)),
                                  SMAC_SAV_MAX_FILE_BYTES, &data, &len));
        CHECK(!smac_sav_decode(data, len, SMAC_SAV_VARIANT_SMAX, &sav));
        free(data);
        REJECT(w, smac_world_init_from_sav(&w, &base, &sav, seed, 2));
        CHECK(!smac_world_init_from_sav(&w, &expansion, &sav, seed, 2));
        CHECK(w.base_count == 4 && w.unit_count == 12);
        advance(&w, 1);
        check_round_trip(&w);
        smac_vfs_close(fixtures);
    }
    smac_sav_free(&sav);
    smac_world_free(&w);
    smac_map_free(&map);
    smac_rules_free(&expansion);
    smac_rules_free(&base);
    smac_vfs_close(vfs);
}

int main(void)
{
    test_hotseat_and_topology();
    test_found_move_zoc_combat_and_growth();
    test_faction_calibration();
    test_native_save_reload_and_corruption();
    test_owner_real_world();
    return EXIT_SUCCESS;
}
