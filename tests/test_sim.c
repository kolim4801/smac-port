/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "sim/world.h"
#include "sim/internal.h"
#include "core/replay.h"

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

static void rewrite_native_checksum(uint8_t *data, size_t len)
{
    size_t end = len - 8;
    struct smac_replay hash;
    smac_replay_init(&hash);
    smac_replay_mix_mem(&hash, data, end);
    uint64_t digest = smac_replay_digest(&hash);
    for (unsigned i = 0; i < 8; ++i)
        data[end + i] = (uint8_t)(digest >> (8 * i));
}

static void test_l3_socio_economy_and_hurry(void)
{
    smac_socio_model models[SMAC_RULES_SOCIO_MODELS] = {
        [1] = {.name = "Police State", .preq_idx = 0,
               .deltas = {[SMAC_SOCIO_POLICE] = 2, [SMAC_SOCIO_SUPPORT] = 2,
                          [SMAC_SOCIO_EFFIC] = -2}},
        [5] = {.name = "Free Market", .preq_idx = SMAC_PREQ_NONE,
               .deltas = {[SMAC_SOCIO_ECONOMY] = 2, [SMAC_SOCIO_POLICE] = -3,
                          [SMAC_SOCIO_PLANET] = -5}},
        [6] = {.name = "Planned", .preq_idx = 0,
               .deltas = {[SMAC_SOCIO_GROWTH] = 2, [SMAC_SOCIO_INDUSTRY] = 1,
                          [SMAC_SOCIO_EFFIC] = -2}},
        [10] = {.name = "Knowledge", .preq_idx = 0,
                .deltas = {[SMAC_SOCIO_RESEARCH] = 2, [SMAC_SOCIO_EFFIC] = 1,
                           [SMAC_SOCIO_PROBE] = -2}}
    };
    for (size_t i = 0; i < COUNT(models); ++i) {
        models[i].category_idx = (int32_t)(i / 4);
        models[i].slot_idx = (int32_t)(i % 4);
        if (!models[i].name[0]) {
            snprintf(models[i].name, sizeof(models[i].name), "Model %u", (unsigned)i);
            models[i].preq_idx = SMAC_PREQ_NONE;
        }
    }
    smac_citizen citizens[] = {
        {.singular = "Doctor", .is_specialist = 1, .preq_idx = SMAC_PREQ_NONE,
         .obsolete_idx = -1, .psych = 2},
        {.singular = "Empath", .is_specialist = 1, .preq_idx = 0,
         .obsolete_idx = -1, .econ = 2, .psych = 2},
        {.singular = "Engineer", .is_specialist = 1, .preq_idx = SMAC_PREQ_NONE,
         .obsolete_idx = -1, .econ = 3, .labs = 2},
        {.singular = "Worker", .preq_idx = SMAC_PREQ_NONE, .obsolete_idx = -1},
        {.singular = "Analyst", .is_specialist = 1, .preq_idx = SMAC_PREQ_NONE,
         .obsolete_idx = -1, .labs = 1},
        {.singular = "Clerk", .is_specialist = 1, .preq_idx = SMAC_PREQ_NONE,
         .obsolete_idx = -1, .econ = 1},
        {.singular = "Counselor", .is_specialist = 1, .preq_idx = SMAC_PREQ_NONE,
         .obsolete_idx = -1, .psych = 1}
    };
    smac_faction test_factions[] = {
        {.file_stem = "SOCIO", .aversion = {.model = "Free Market"}}
    };
    smac_tech techs[] = {
        {.name = "Test Tech", .preq1_idx = SMAC_PREQ_NONE, .preq2_idx = SMAC_PREQ_NONE}
    };
    smac_facility test_facilities[] = {
        {.name = "Headquarters", .cost = 5, .preq_idx = SMAC_PREQ_NONE},
        {.name = "Growth Facility", .cost = 3, .preq_idx = SMAC_PREQ_NONE},
        {.name = "Test Project", .cost = 3, .preq_idx = SMAC_PREQ_NONE, .is_project = 1},
        {.name = "The Telepathic Matrix", .cost = 3, .preq_idx = SMAC_PREQ_NONE, .is_project = 1}
    };
    smac_rule_row test_rows[COUNT(rows)];
    memcpy(test_rows, rows, sizeof(test_rows));
    test_rows[5].values[0] = 10;
    test_rows[6].values[0] = 10;
    smac_resource_info test_resources[COUNT(resources)];
    memcpy(test_resources, resources, sizeof(test_resources));
    test_resources[1] = (smac_resource_info){"Center", 12, 18, 8, 0};

    smac_rules test_rules = rules;
    test_rules.rules = test_rows;
    test_rules.resources = test_resources;
    test_rules.factions = test_factions;
    test_rules.faction_count = COUNT(test_factions);
    test_rules.techs = techs;
    test_rules.tech_count = COUNT(techs);
    test_rules.socio_models = models;
    test_rules.socio_model_count = COUNT(models);
    test_rules.citizens = citizens;
    test_rules.citizen_count = COUNT(citizens);
    test_rules.facilities = test_facilities;
    test_rules.facility_count = COUNT(test_facilities);

    smac_map_tile tiles[60];
    smac_map map = synthetic_map(tiles);
    smac_world w = {0}, copy = {0};
    CHECK(!smac_world_init_from_map(&w, &test_rules, &map, seed, 0x02));
    CHECK(w.unit_count == 2);
    place(&w, 0, 0, 4);
    place(&w, 1, 10, 4);
    uint32_t base;
    CHECK(!smac_world_found_base(&w, w.units[0].id, NULL, &base));
    smac_sim_faction *f = &w.factions[1];
    smac_sim_base *b = &w.bases[0];
    const uint8_t defaults[] = {0, 0, 0, 0};
    const uint8_t averse[] = {0, 1, 0, 0};
    const uint8_t choices[] = {1, 2, 0, 0};
    CHECK(f->alloc_econ == 50 && f->alloc_psych == 0 && f->alloc_labs == 50);
    CHECK(f->difficulty == 2 && !memcmp(f->socio, defaults, sizeof(defaults)));
    CHECK(b->economy_out == 4 && b->psych_out == 0 && b->labs_out == 4);
    f->energy_credits = 100;
    REJECT(w, smac_world_set_socio(&w, 1, choices));
    REJECT(w, smac_world_set_socio(&w, 1, averse));

    uint8_t slot = 1;
    while (slot < SMAC_SIM_BASE_RADIUS_TILES && !(b->worked_mask & (1u << slot)))
        ++slot;
    CHECK(slot < SMAC_SIM_BASE_RADIUS_TILES);
    CHECK(!smac_world_toggle_worked(&w, base, slot));
    CHECK(b->specialist_count == 1 && b->specialist_types[0] == 2);
    REJECT(w, smac_world_set_specialist(&w, base, 0, 1));
    CHECK(!smac_world_set_specialist(&w, base, 0, 2));
    CHECK(b->specialist_types[0] == 2 && b->economy_out == 7 &&
          b->psych_out == 0 && b->labs_out == 6);

    f->tech_mask[0] = 1;
    f->tech_count = 1;
    CHECK(!smac_world_set_specialist(&w, base, 0, 1));
    CHECK(b->specialist_types[0] == 1 && b->economy_out == 6 &&
          b->psych_out == 2 && b->labs_out == 4);
    CHECK(!smac_world_toggle_worked(&w, base, slot));
    CHECK(!b->specialist_count && (b->worked_mask & (1u << slot)));

    int32_t worked = 0;
    for (uint8_t s = 0; s < SMAC_SIM_BASE_RADIUS_TILES; ++s)
        if (b->worked_mask & (UINT32_C(1) << s)) ++worked;
    CHECK(worked > 1 && (b->facilities_mask[0] & UINT64_C(1)) != 0);
    int32_t base_energy = b->energy_net;
    models[0].deltas[SMAC_SOCIO_ECONOMY] = 2;
    CHECK(!smac_world_set_alloc(&w, 1, 50, 0, 50));
    CHECK(b->energy_net == base_energy + worked);
    models[0].deltas[SMAC_SOCIO_ECONOMY] = 1;
    CHECK(!smac_world_set_alloc(&w, 1, 50, 0, 50));
    CHECK(b->energy_net == base_energy + 1);
    models[0].deltas[SMAC_SOCIO_ECONOMY] = -1;
    CHECK(!smac_world_set_alloc(&w, 1, 50, 0, 50));
    CHECK(b->energy_net == base_energy - 1 && b->energy_ineff == 0);
    b->facilities_mask[0] &= ~UINT64_C(1);
    CHECK(!smac_world_set_alloc(&w, 1, 50, 0, 50));
    CHECK(b->energy_net == base_energy);
    CHECK(b->energy_ineff == base_energy * 16 / 32 && b->energy_ineff > 0);
    b->facilities_mask[0] |= UINT64_C(1);
    models[0].deltas[SMAC_SOCIO_ECONOMY] = 0;
    CHECK(!smac_world_set_alloc(&w, 1, 50, 0, 50));

    f->energy_credits = 59;
    REJECT(w, smac_world_set_socio(&w, 1, choices));
    f->energy_credits = 100;
    CHECK(!smac_world_set_alloc(&w, 1, 80, 0, 20));
    CHECK(!smac_world_set_socio(&w, 1, choices));
    CHECK(f->alloc_econ == 50 && f->alloc_psych == 0 && f->alloc_labs == 50);
    CHECK(f->energy_credits == 40 && !memcmp(f->socio, choices, sizeof(choices)));
    CHECK(smac_world_faction_social(&w, 1, SMAC_SOCIO_POLICE) == 2);
    CHECK(smac_world_faction_social(&w, 1, SMAC_SOCIO_SUPPORT) == 2);
    CHECK(smac_world_faction_social(&w, 1, SMAC_SOCIO_EFFIC) == -4);
    CHECK(smac_world_faction_social(&w, 1, SMAC_SOCIO_GROWTH) == 2);
    CHECK(smac_world_faction_social(&w, 1, SMAC_SOCIO_INDUSTRY) == 1);
    REJECT(w, smac_world_set_alloc(&w, 1, 25, 45, 30));
    REJECT(w, smac_world_set_alloc(&w, 1, 20, 40, 30));
    REJECT(w, smac_world_set_alloc(&w, 1, 10, 60, 30));
    CHECK(!smac_world_set_alloc(&w, 1, 20, 50, 30));
    CHECK(f->alloc_econ == 20 && f->alloc_psych == 50 && f->alloc_labs == 30);
    CHECK(b->economy_out == 2 && b->psych_out == 4 && b->labs_out == 2);

    /* INDUSTRY +1 lowers a ten-mineral row to nine. Both items cost three rows. */
    const int32_t total = 27;
    int32_t quote;
    CHECK(!smac_world_set_base_prod(&w, base, 1, 1));
    b->minerals_stored = 20;
    CHECK(!smac_world_set_base_prod(&w, base, 1, 2));
    CHECK(b->minerals_stored == 15);
    b->minerals_stored = 10;
    CHECK(!smac_world_hurry_cost(&w, base, &quote) && quote == (total - 10) * 4);
    b->minerals_stored = 5;
    CHECK(!smac_world_hurry_cost(&w, base, &quote) && quote == (total - 5 + 5) * 4);
    CHECK(!smac_world_set_base_prod(&w, base, 1, 1));
    b->minerals_stored = 10;
    CHECK(!smac_world_hurry_cost(&w, base, &quote) && quote == (total - 10) * 2);
    b->minerals_stored = 5;
    CHECK(!smac_world_hurry_cost(&w, base, &quote) && quote == (total - 5 + 5) * 2);
    /* Overflow the mineral total while keeping the remaining cost affordable. */
    const int32_t saved_facility_cost = test_facilities[1].cost;
    const int32_t saved_minerals = b->minerals_stored;
    const int32_t saved_credits = f->energy_credits;
    const uint8_t saved_flags = b->state_flags;
    test_facilities[1].cost = INT32_MAX / 9 + 1;
    b->minerals_stored = INT32_MAX - 1;
    REJECT(w, smac_world_hurry_cost(&w, base, &quote));
    REJECT(w, smac_world_hurry_prod(&w, base));
    CHECK(f->energy_credits == saved_credits && b->minerals_stored == INT32_MAX - 1 &&
          b->state_flags == saved_flags);
    test_facilities[1].cost = saved_facility_cost;
    b->minerals_stored = saved_minerals;

    REJECT(w, smac_world_hurry_prod(&w, base));
    f->energy_credits = 100;
    CHECK(!smac_world_hurry_prod(&w, base));
    REJECT(w, smac_world_set_base_prod(&w, base, 1, 2));
    CHECK(!smac_world_set_base_prod(&w, base, 1, 1));
    CHECK(f->energy_credits == 100 - quote && b->minerals_stored == total);
    CHECK(b->state_flags & SMAC_BASE_FLAG_HURRIED);
    REJECT(w, smac_world_hurry_prod(&w, base));
    /* Leave a mineral shortfall to exercise the flag independently. */
    b->minerals_stored = 10;
    REJECT(w, smac_world_hurry_prod(&w, base));
    b->minerals_stored = total;
    advance(&w, 1);
    CHECK(b->facilities_mask[0] & (UINT64_C(1) << 1));
    CHECK(!(b->state_flags & SMAC_BASE_FLAG_HURRIED));

    b->pop_size = 3;
    f->difficulty = 5;
    CHECK(!smac_world_set_alloc(&w, 1, 50, 0, 50));
    CHECK(b->drones == 2 && (b->state_flags & SMAC_BASE_FLAG_RIOT));
    CHECK(!smac_world_set_base_prod(&w, base, 1, 2));
    b->nutrients_stored = 40;
    b->minerals_stored = 10;
    f->energy_credits = 100;
    CHECK(b->nutrients_net > 0 && b->minerals_net > 0);
    quote = -1;
    REJECT(w, smac_world_hurry_cost(&w, base, &quote));
    CHECK(quote == -1);
    REJECT(w, smac_world_hurry_prod(&w, base));
    advance(&w, 1);
    CHECK(b->pop_size == 3 && b->nutrients_stored == 40 && b->minerals_stored == 10);
    smac_sim_base before_starvation = *b;
    smac_rule_row intake = test_rows[1];
    test_rows[1] = (smac_rule_row){.col_count = 1, .is_num = {1}, .values = {20}};
    b->nutrients_stored = 0;
    CHECK(!smac_world_set_alloc(&w, 1, 50, 0, 50));
    CHECK(b->nutrients_net < 0 && (b->state_flags & SMAC_BASE_FLAG_RIOT));
    advance(&w, 1);
    CHECK(b->pop_size == before_starvation.pop_size - 1 && b->nutrients_stored == 0);
    test_rows[1] = intake;
    *b = before_starvation;
    CHECK(!smac_world_set_alloc(&w, 1, 50, 0, 50));
    size_t len;
    free(round_trip(&w, &copy, &len));
    CHECK(copy.bases[0].drones == 2 && (copy.bases[0].state_flags & SMAC_BASE_FLAG_RIOT));

    CHECK(!smac_world_move_unit(&w, w.units[1].id, SMAC_DIR_E, NULL));
    CHECK(w.units[1].x == b->x && w.units[1].y == b->y);
    CHECK(b->drones == 1 && (b->state_flags & SMAC_BASE_FLAG_RIOT));
    models[1].deltas[SMAC_SOCIO_POLICE] = -1;
    CHECK(!smac_world_set_alloc(&w, 1, 50, 0, 50));
    CHECK(b->drones == 1 && (b->state_flags & SMAC_BASE_FLAG_RIOT));
    models[1].deltas[SMAC_SOCIO_POLICE] = -2;
    CHECK(!smac_world_set_alloc(&w, 1, 50, 0, 50));
    CHECK(b->drones == 2 && (b->state_flags & SMAC_BASE_FLAG_RIOT));
    models[1].deltas[SMAC_SOCIO_POLICE] = 3;
    CHECK(!smac_world_set_alloc(&w, 1, 50, 0, 50));
    CHECK(!b->drones && !(b->state_flags & (SMAC_BASE_FLAG_RIOT | SMAC_BASE_FLAG_GOLDEN_AGE)));
    CHECK(smac_world_faction_social(&w, 1, SMAC_SOCIO_ECONOMY) == 0);
    const int32_t normal_energy = b->energy_net;
    CHECK(!smac_world_set_alloc(&w, 1, 20, 50, 30));
    CHECK(b->talents == 2 && (b->state_flags & SMAC_BASE_FLAG_GOLDEN_AGE));
    CHECK(b->energy_net == normal_energy + 1);
    free(round_trip(&w, &copy, &len));

    worked = 0;
    for (uint8_t s = 0; s < SMAC_SIM_BASE_RADIUS_TILES; ++s)
        if (b->worked_mask & (UINT32_C(1) << s)) ++worked;
    CHECK(worked > 1);
    models[1].deltas[SMAC_SOCIO_ECONOMY] = 1;
    CHECK(!smac_world_set_alloc(&w, 1, 50, 0, 50));
    CHECK(smac_world_faction_social(&w, 1, SMAC_SOCIO_ECONOMY) == 1);
    CHECK(!(b->state_flags & SMAC_BASE_FLAG_GOLDEN_AGE));
    CHECK(b->energy_net == normal_energy + 1);
    CHECK(!smac_world_set_alloc(&w, 1, 20, 50, 30));
    CHECK(b->state_flags & SMAC_BASE_FLAG_GOLDEN_AGE);
    CHECK(b->energy_net == normal_energy + worked);
    models[1].deltas[SMAC_SOCIO_ECONOMY] = 0;
    CHECK(!smac_world_set_alloc(&w, 1, 20, 50, 30));
    /* Planned, the growth facility and Golden Age each contribute +2. */
    b->nutrients_stored = 100;
    b->minerals_stored = 0;
    CHECK(b->nutrients_net >= 2 && b->nutrients_net < 32);
    advance(&w, 1);
    CHECK(b->pop_size == 4 && b->nutrients_stored > 100);
    CHECK(!smac_world_toggle_worked(&w, base, slot));
    CHECK(b->specialist_count == 1 && (b->state_flags & SMAC_BASE_FLAG_GOLDEN_AGE));
    CHECK(b->eco_damage > 0);

    models[1].deltas[SMAC_SOCIO_POLICE] = 2;
    CHECK(!smac_world_set_alloc(&w, 1, 20, 50, 30));
    uint8_t *data = round_trip(&w, &copy, &len);
    const uint8_t v3_header[] = {'S', 'M', 'A', 'C', 'S', 'I', 'M', 0, 3, 0, 0, 0};
    CHECK(len >= sizeof(v3_header) && !memcmp(data, v3_header, sizeof(v3_header)));
    uint8_t *resaved = NULL;
    size_t resaved_len;
    CHECK(!smac_world_save_native(&copy, &resaved, &resaved_len));
    CHECK(len == resaved_len && !memcmp(data, resaved, len));
    free(resaved);

    /* v2 puts allocation in the last four bytes of each faction record.
       The specialist count starts the final base's v2 fields. */
    const size_t faction_bytes = 47 + SMAC_RULES_MAX_ID + 2 * SMAC_RULES_MAX_NAME;
    const size_t alloc_econ = 105 + 13 * w.tile_count + 2 * faction_bytes - 4;
    const size_t specialist_count = len - (8 + 1 + SMAC_SIM_MAX_BASE_SPECS + 3 + 8);
    CHECK(alloc_econ < len && data[alloc_econ] == f->alloc_econ);
    CHECK(specialist_count < len && data[specialist_count] == b->specialist_count);
    data[alloc_econ] = 21;
    rewrite_native_checksum(data, len);
    REJECT(copy, smac_world_load_native(data, len, &test_rules, &copy));
    data[alloc_econ] = 60;
    data[alloc_econ + 1] = 10;
    data[alloc_econ + 2] = 30;
    rewrite_native_checksum(data, len);
    REJECT(copy, smac_world_load_native(data, len, &test_rules, &copy));
    data[alloc_econ] = f->alloc_econ;
    data[alloc_econ + 1] = f->alloc_psych;
    data[alloc_econ + 2] = f->alloc_labs;
    data[specialist_count] = UINT8_MAX;
    rewrite_native_checksum(data, len);
    REJECT(copy, smac_world_load_native(data, len, &test_rules, &copy));
    data[specialist_count] = b->specialist_count;
    data[specialist_count + 1] = UINT8_MAX;
    rewrite_native_checksum(data, len);
    REJECT(copy, smac_world_load_native(data, len, &test_rules, &copy));
    data[specialist_count + 1] = b->specialist_types[0];
    rewrite_native_checksum(data, len);
    citizens[b->specialist_types[0]].obsolete_idx = 0;
    REJECT(copy, smac_world_load_native(data, len, &test_rules, &copy));
    citizens[b->specialist_types[0]].obsolete_idx = -1;
    free(data);

    CHECK(!smac_world_set_base_prod(&w, base, 0, 0));
    b->nutrients_stored = 0;
    b->minerals_stored = total;
    uint32_t colony = w.next_unit_id;
    advance(&w, 1);
    CHECK(w.next_unit_id == colony + 1);
    CHECK(w.units[0].id == colony);
    place(&w, 0, 6, 4);
    uint32_t hq;
    CHECK(!smac_world_found_base(&w, colony, NULL, &hq));
    CHECK(!smac_world_set_base_prod(&w, hq, 1, 0));
    w.bases[1].minerals_stored = 5 * 9;
    CHECK(w.bases[0].energy_ineff == 0);
    CHECK(w.bases[0].facilities_mask[0] & UINT64_C(1));
    CHECK(!smac_world_set_alloc(&w, 1, 20, 50, 30));
    advance(&w, 1);
    CHECK(!(w.bases[0].facilities_mask[0] & UINT64_C(1)));
    CHECK(w.bases[1].facilities_mask[0] & UINT64_C(1));
    CHECK(w.bases[0].energy_ineff == w.bases[0].energy_net * 3 / 16 &&
          w.bases[0].energy_ineff > 0);

    b = &w.bases[0];
    smac_sim_base *home = &w.bases[1];
    uint16_t sentry = w.units[1].proto_id;
    place(&w, 1, home->x, home->y);
    models[1].deltas[SMAC_SOCIO_POLICE] = 3;
    b->pop_size = 3;
    smac_sim_auto_assign_workers(&w, 0);
    CHECK(!smac_world_set_alloc(&w, 1, 50, 0, 50));
    CHECK(!smac_world_set_base_prod(&w, base, 1, 2));
    b->nutrients_stored = 0;
    b->minerals_stored = 0;
    CHECK(b->minerals_net < total);
    CHECK(b->drones > 0 && (b->state_flags & SMAC_BASE_FLAG_RIOT));
    uint8_t unsuppressed_drones = b->drones;

    /* Fill the support budget, then add the garrison last so it is disbanded first. */
    int32_t support_budget = home->minerals_net + smac_sim_base_free_support(&w, 1);
    for (int32_t i = 0; i < support_budget; ++i)
        CHECK(!smac_sim_add_unit(&w, 1, sentry, home->x, home->y, 1, NULL));
    size_t garrison = w.unit_count;
    CHECK(!smac_sim_add_unit(&w, 1, sentry, b->x, b->y, 1, NULL));
    CHECK(w.unit_count == garrison + 1);
    home->minerals_stored = 0;
    CHECK(f->difficulty == 5 && b->psych_out == 0 && w.protos[sentry].offense > 0);
    for (uint8_t triad = 1; triad <= 2; ++triad) {
        w.protos[sentry].triad = triad;
        CHECK(!smac_world_set_alloc(&w, 1, 50, 0, 50));
        CHECK(b->drones == unsuppressed_drones);
    }
    w.protos[sentry].triad = 0;
    CHECK(!smac_world_set_alloc(&w, 1, 50, 0, 50));
    CHECK(home->minerals_net == -1);
    CHECK(!b->drones && !(b->state_flags & SMAC_BASE_FLAG_RIOT));
    advance(&w, 1);
    CHECK(!w.units[garrison].alive);
    CHECK(b->drones == unsuppressed_drones && (b->state_flags & SMAC_BASE_FLAG_RIOT));
    free(round_trip(&w, &copy, &len));

    /* Planned and the growth facility give +4 growth with zero psych. */
    f->difficulty = 2;
    CHECK(!smac_world_set_alloc(&w, 1, 50, 0, 50));
    CHECK(b->facilities_mask[0] & (UINT64_C(1) << 1));
    CHECK(!(b->state_flags & (SMAC_BASE_FLAG_RIOT | SMAC_BASE_FLAG_GOLDEN_AGE)));
    uint8_t pop_before_growth = b->pop_size;
    b->nutrients_stored = (pop_before_growth + 1) * 6 - b->nutrients_net;
    advance(&w, 1);
    CHECK(b->pop_size == pop_before_growth + 1 && b->nutrients_stored == 0);

    b->facilities_mask[0] &= ~(UINT64_C(1) << 1);
    models[6].deltas[SMAC_SOCIO_GROWTH] = -3;
    CHECK(!smac_world_set_alloc(&w, 1, 50, 0, 50));
    CHECK(smac_world_faction_social(&w, 1, SMAC_SOCIO_GROWTH) == -3);
    CHECK(!(b->state_flags & (SMAC_BASE_FLAG_RIOT | SMAC_BASE_FLAG_GOLDEN_AGE)));
    pop_before_growth = b->pop_size;
    b->nutrients_stored = (pop_before_growth + 1) * 13 + 1;
    CHECK(b->nutrients_net > 0);
    int32_t expected_nutrients = b->nutrients_stored + b->nutrients_net;
    advance(&w, 1);
    CHECK(b->pop_size == pop_before_growth && b->nutrients_stored == expected_nutrients);

    f->difficulty = 5;
    models[1].deltas[SMAC_SOCIO_POLICE] = -2;
    home->pop_size = 1;
    home->worked_mask = 1u;
    home->specialist_count = 0;
    CHECK(!smac_world_set_alloc(&w, 1, 50, 0, 50));
    CHECK(b->psych_out == 0 && b->drones > 0 && (b->state_flags & SMAC_BASE_FLAG_RIOT));
    CHECK(!(home->state_flags & SMAC_BASE_FLAG_RIOT) && home->minerals_net >= 0);
    CHECK(!smac_world_set_base_prod(&w, hq, 1, 3));
    home->minerals_stored = total;
    advance(&w, 1);
    CHECK(smac_world_faction_social(&w, 1, SMAC_SOCIO_PROBE) == 2);
    CHECK(b->drones > 0 && !(b->state_flags & SMAC_BASE_FLAG_RIOT));
    free(round_trip(&w, &copy, &len));

    smac_rule_row pop_limit = test_rows[12];
    test_rows[12] = (smac_rule_row){.col_count = 1, .is_num = {1}, .values = {UINT8_MAX}};
    models[6].deltas[SMAC_SOCIO_GROWTH] = 0;
    b->pop_size = SMAC_SIM_BASE_RADIUS_TILES;
    b->specialist_count = 0;
    /* Fill every slot the public API accepts, excluding the free center. */
    unsigned workers = 0;
    for (uint8_t s = 1; s < SMAC_SIM_BASE_RADIUS_TILES; ++s) {
        uint32_t bit = UINT32_C(1) << s;
        if (!(b->worked_mask & bit)) (void)smac_world_toggle_worked(&w, base, s);
        if (b->worked_mask & bit) ++workers;
    }
    CHECK(workers > 7);
    b->pop_size = (uint8_t)workers;
    CHECK(!smac_world_set_alloc(&w, 1, 50, 0, 50));
    CHECK(!smac_world_set_base_prod(&w, base, 1, 1));
    b->minerals_stored = 0;
    b->nutrients_stored = (b->pop_size + 1) * 10 - b->nutrients_net;
    uint32_t full_worked_mask = b->worked_mask;
    advance(&w, 1);
    CHECK(b->pop_size == workers + 1 && b->worked_mask == full_worked_mask);
    CHECK(b->specialist_count >= 1 && workers + b->specialist_count == b->pop_size);
    CHECK(b->specialist_types[0] == 2);
    int32_t engineer_econ = b->economy_out, engineer_labs = b->labs_out;
    CHECK(!smac_world_set_specialist(&w, base, 0, 5));
    CHECK(b->economy_out == engineer_econ - 2 && b->labs_out == engineer_labs - 2);
    CHECK(!smac_world_set_specialist(&w, base, 0, 2));
    b->pop_size = UINT8_MAX - 1;
    b->specialist_count = (uint8_t)(b->pop_size - workers);
    uint8_t default_spec = smac_sim_default_specialist(&w, b->faction_id);
    memset(b->specialist_types, default_spec, b->specialist_count);
    CHECK(workers + b->specialist_count == UINT8_MAX - 1);
    CHECK(!smac_world_set_alloc(&w, 1, 50, 0, 50));
    b->nutrients_stored = (b->pop_size + 1) * 10 - b->nutrients_net;
    advance(&w, 1);
    CHECK(b->pop_size == UINT8_MAX && b->worked_mask == full_worked_mask);
    CHECK(workers + b->specialist_count == UINT8_MAX);
    test_rows[12] = pop_limit;
    free(round_trip(&w, &copy, &len));

    smac_world_free(&copy);
    smac_world_free(&w);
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

static void test_l3_former_work_rates(smac_world *w, smac_terrain_order terrain[19])
{
    smac_sim_unit *u = &w->units[0];
    smac_sim_tile *t = smac_world_tile_at(w, u->x, u->y);
    smac_sim_proto *p = &w->protos[u->proto_id];
    const uint32_t id = u->id;
#define TURNS(slot) smac_world_terraform_turns(w, id, (slot))
    t->items = SMAC_ITEM_UNIT;
    t->rockiness = 2;
    CHECK(TURNS(5) == 7 && TURNS(2) == 8 && TURNS(18) == 6);
    t->rockiness = 0;
    CHECK(TURNS(5) == 6 && TURNS(2) == 6);
    p->ability_flags = 0x00000001u; /* SMAC_ABIL_SUPER_FORMER */
    CHECK(TURNS(5) == 3);
    t->items |= SMAC_ITEM_FUNGUS;
    p->ability_flags = 0x00002000u; /* SMAC_ABIL_FUNGICIDE_TANKS */
    CHECK(TURNS(10) == 3 && TURNS(5) == 6);
    p->ability_flags = 0;

    static const uint8_t early[] = {12, 14, 16, 17};
    for (size_t k = 0; k < w->tile_count; ++k) w->tiles[k].altitude_level = 4;
    for (size_t i = 0; i < sizeof(early); ++i) {
        terrain[early[i]].preq_idx = 0;
        CHECK(TURNS(early[i]) == -1);
    }
    smac_sim_base project = {.alive = 1, .faction_id = 1, .facilities_mask = {1}};
    w->bases = &project;
    w->base_count = 1;
    CHECK(TURNS(10) == 6 && TURNS(5) == 4);
    t->items &= ~SMAC_ITEM_FUNGUS;
    CHECK(TURNS(2) == 4);
    for (size_t i = 0; i < sizeof(early); ++i) {
        CHECK(TURNS(early[i]) == 4);
        terrain[early[i]].preq_idx = SMAC_PREQ_NONE;
    }
    w->bases = NULL;
    w->base_count = 0;
    for (size_t k = 0; k < w->tile_count; ++k) w->tiles[k].altitude_level = 3;

    CHECK(!smac_world_start_terraform(w, id, 5));
    advance(w, 1);
    CHECK(u->terraform_turns == 10 && !(t->items & SMAC_ITEM_ROAD));
    w->units[1] = *u;
    w->units[1].id = 2;
    w->units[1].order = SMAC_ORDER_NONE;
    w->units[1].terraform_turns = 0;
    w->unit_count = 2;
    CHECK(!smac_world_start_terraform(w, 2, 5));
    CHECK(w->units[1].terraform_turns == 10);
    w->rules_fingerprint = smac_rules_fingerprint(w->rules);
    check_round_trip(w);
    uint8_t *data = NULL;
    size_t len;
    CHECK(!smac_world_save_native(w, &data, &len));
    data[len - 8 - 27 + 7] = SMAC_ORDER_TERRAFORM_BASE + 19;
    rewrite_native_checksum(data, len);
    smac_world copy = {0};
    CHECK(smac_world_load_native(data, len, w->rules, &copy) != 0);
    free(data);
    advance(w, 2);
    CHECK(u->terraform_turns == 2 && w->units[1].terraform_turns == 2);
    advance(w, 1);
    CHECK((t->items & SMAC_ITEM_ROAD) && !u->order && !w->units[1].order);
#undef TURNS
}

static void test_l3_terraforming_and_rates(void)
{
    smac_terrain_order terrain[19] = {0};
    smac_facility project = {.name = "Weather Paradigm", .is_project = 1};
    smac_faction faction = {.file_stem = "former", .mods = {{.kind = "TERRAFORM"}}};
    smac_rules rules = {.terrain = terrain, .terrain_count = 19,
                       .facilities = &project, .facility_count = 1,
                       .factions = &faction, .faction_count = 1};
    smac_sim_tile tiles[32] = {0};
    smac_sim_proto former = {.active = 1, .plan = 9};
    smac_sim_unit units[2] = {{.id = 1, .alive = 1, .faction_id = 1, .x = 4, .y = 4,
                             .hp = 10, .max_hp = 10, .home_base_id = -1,
                             .moves_thirds = 3, .max_moves_thirds = 3}};
    smac_world w = {.rules = &rules, .rng = {.s = {1}}, .axis_x = 8, .axis_y = 8,
                    .tile_count = 32,
                    .tiles = tiles, .protos = &former, .proto_count = 1, .units = units,
                    .unit_count = 1, .unit_cap = 2, .active_faction = 1, .next_unit_id = 3,
                    .next_base_id = 1, .factions = {[1] = {.active = 1, .alloc_econ = 50,
                                                           .alloc_labs = 50,
                                                           .file_stem = "former"}}};
    for (size_t i = 0; i < 32; ++i) tiles[i].altitude_level = 3;
    for (size_t i = 0; i < 19; ++i)
        terrain[i] = (smac_terrain_order){.preq_idx = SMAC_PREQ_NONE,
                                        .sea_preq_idx = SMAC_PREQ_NONE, .turns = 6};
    smac_sim_tile *t = smac_world_tile_at(&w, 4, 4);
    smac_sim_tile *east = smac_world_tile_at(&w, 6, 4);
    t->items = SMAC_ITEM_UNIT;
    t->owner = -1;
#define DENY(slot) do { \
    CHECK(!smac_world_can_terraform(&w, 1, (slot))); \
    CHECK(smac_world_start_terraform(&w, 1, (slot)) != 0); \
} while (0)
#define START(slot) do { \
    int32_t cost = smac_world_terraform_cost(&w, 1, (slot)); \
    int32_t credits = w.factions[1].energy_credits; \
    CHECK(cost >= 0); \
    CHECK(smac_world_can_terraform(&w, 1, (slot))); \
    CHECK(!smac_world_start_terraform(&w, 1, (slot))); \
    CHECK(w.factions[1].energy_credits == credits - cost); \
} while (0)
#define FINISH(slot) do { \
    START(slot); \
    advance(&w, 6); \
    CHECK(!units[0].order && !units[0].terraform_turns); \
} while (0)
    units[0].hp = 5;
    START(5);
    for (unsigned turn = 0; turn < 5; ++turn) {
        advance(&w, 1);
        CHECK(units[0].terraform_turns > 0 && units[0].hp == 5);
    }
    advance(&w, 1);
    CHECK((t->items & SMAC_ITEM_ROAD) && !units[0].order && units[0].hp == 5);
    advance(&w, 1);
    CHECK(units[0].hp == 6);
    units[0].hp = units[0].max_hp;
    t->items &= ~SMAC_ITEM_ROAD;

    DENY(19); DENY(255); DENY(1); DENY(6); DENY(10); DENY(17); DENY(18);
    t->rockiness = 2;
    DENY(0);
    FINISH(18); CHECK(t->rockiness == 1 && smac_world_can_terraform(&w, 1, 0));
    FINISH(18); CHECK(t->rockiness == 0);
    static const struct { uint8_t slot; uint32_t item; } orders[] = {
        {0, SMAC_ITEM_FARM}, {1, SMAC_ITEM_ENRICHER}, {2, SMAC_ITEM_MINE},
        {3, SMAC_ITEM_SOLAR}, {4, SMAC_ITEM_FOREST}, {5, SMAC_ITEM_ROAD},
        {6, SMAC_ITEM_MAGTUBE}, {7, SMAC_ITEM_BUNKER}, {8, SMAC_ITEM_AIRBASE},
        {9, SMAC_ITEM_SENSOR}, {11, SMAC_ITEM_FUNGUS}, {13, SMAC_ITEM_MIRROR},
        {15, SMAC_ITEM_RIVER | SMAC_ITEM_RIVER_SRC},
    };
    for (size_t i = 0; i < sizeof(orders) / sizeof(*orders); ++i) {
        FINISH(orders[i].slot);
        CHECK((t->items & orders[i].item) == orders[i].item);
        DENY(orders[i].slot);
        if (orders[i].slot == 3) CHECK(!(t->items & SMAC_ITEM_MINE));
        if (orders[i].slot == 9) {
            CHECK(t->owner == 1);
            w.unit_count = 0;
            CHECK(smac_world_tile_in_sight(&w, 6, 4, 1));
            w.unit_count = 1;
        }
        if (orders[i].slot == 11) {
            FINISH(10);
            CHECK(!(t->items & SMAC_ITEM_FUNGUS));
        }
    }
    FINISH(2); CHECK((t->items & SMAC_ITEM_MINE) && !(t->items & SMAC_ITEM_MIRROR));
    FINISH(3); CHECK(!(t->items & SMAC_ITEM_MINE));
    FINISH(2); CHECK(!(t->items & (SMAC_ITEM_SOLAR | SMAC_ITEM_MIRROR)));
    FINISH(13); CHECK(!(t->items & (SMAC_ITEM_MINE | SMAC_ITEM_SOLAR)));
    FINISH(3); CHECK(!(t->items & SMAC_ITEM_MIRROR));
    FINISH(13); CHECK(!(t->items & (SMAC_ITEM_MINE | SMAC_ITEM_SOLAR)));
    east->items = SMAC_ITEM_ROAD | SMAC_ITEM_MAGTUBE;
    CHECK(!smac_world_move_unit(&w, 1, SMAC_DIR_E, NULL) && units[0].x == 6);
    CHECK(units[0].moves_thirds == 3);
    CHECK(!smac_world_move_unit(&w, 1, SMAC_DIR_W, NULL) && units[0].x == 4);

    t->items = SMAC_ITEM_UNIT | SMAC_ITEM_FOREST | SMAC_ITEM_FARM;
    t->rainfall_raw = 0x40;
    FINISH(12);
    CHECK(!(t->items & SMAC_ITEM_FOREST) && (t->items & SMAC_ITEM_CONDENSER));
    CHECK(t->rainfall_raw == 0x80);
    for (smac_dir dir = SMAC_DIR_N; dir < SMAC_DIR_COUNT; ++dir) {
        int32_t x, y;
        CHECK(!smac_world_step(&w, 4, 4, dir, &x, &y));
        CHECK(smac_world_tile_at(&w, x, y)->rainfall_raw == 0x40);
    }
    smac_tile_yield yield;
    CHECK(!smac_world_tile_yield(&w, 4, 4, 1, &yield) && yield.nutrients == 4);

    east->items = SMAC_ITEM_BOREHOLE;
    DENY(14);
    east->items = 0;
    t->altitude_level = 4;
    DENY(14);
    w.factions[1].energy_credits = 0;
    CHECK(smac_world_terraform_cost(&w, 1, 16) > 0);
    CHECK(!smac_world_can_terraform(&w, 1, 16));
    REJECT(w, smac_world_start_terraform(&w, 1, 16));
    int32_t lower_cost = smac_world_terraform_cost(&w, 1, 17);
    CHECK(lower_cost > 0);
    CHECK(!smac_world_can_terraform(&w, 1, 17));
    REJECT(w, smac_world_start_terraform(&w, 1, 17));
    w.factions[1].energy_credits = lower_cost;
    FINISH(17); CHECK(t->altitude_level == 3);
    FINISH(14); CHECK(t->items & SMAC_ITEM_BOREHOLE);
    int32_t base_cost = smac_world_terraform_cost(&w, 1, 16);
    CHECK(base_cost > 0);
    faction.mod_count = 1;
    int32_t discounted_cost = smac_world_terraform_cost(&w, 1, 16);
    CHECK(discounted_cost == (base_cost + 1) / 2);
    w.factions[1].energy_credits = discounted_cost;
    units[1] = units[0];
    units[1].id = 2;
    w.unit_count = 2;
    START(16);
    CHECK(smac_world_terraform_cost(&w, 2, 16) == 0);
    CHECK(smac_world_can_terraform(&w, 2, 16));
    CHECK(!smac_world_start_terraform(&w, 2, 16));
    CHECK(w.factions[1].energy_credits == 0);
    advance(&w, 6);
    CHECK(t->altitude_level == 4 && !units[0].order && !units[1].order);
    w.unit_count = 1;
    faction.mod_count = 0;

    former.triad = 1;
    t->items = SMAC_ITEM_UNIT;
    t->altitude_level = east->altitude_level = 2;
    FINISH(0); CHECK(t->items & SMAC_ITEM_FARM);
    units[1] = units[0];
    units[1].id = 2;
    units[1].order = SMAC_ORDER_HOLD;
    w.unit_count = 2;
    w.factions[1].energy_credits = smac_world_terraform_cost(&w, 1, 16);
    CHECK(w.factions[1].energy_credits > 0);
    FINISH(16);
    CHECK(t->altitude_level == 3 && !(t->items & SMAC_ITEM_UNIT));
    CHECK(units[0].x == 6 && units[0].y == 4 && (east->items & SMAC_ITEM_UNIT));
    CHECK(units[1].x == 6 && units[1].y == 4 && units[1].order == SMAC_ORDER_NONE);
    w.unit_count = 1;
    w.factions[1].energy_credits = smac_world_terraform_cost(&w, 1, 17);
    CHECK(w.factions[1].energy_credits > 0);
    FINISH(17); CHECK(east->altitude_level == 1);

    former.triad = 0;
    east->altitude_level = 3;
    test_l3_former_work_rates(&w, terrain);
#undef FINISH
#undef START
#undef DENY
}

static void test_imported_sensor_visibility(void)
{
    smac_map_tile sav_tiles[72] = {0};
    smac_sav sav = {
        .map = {.axis_x = 12, .axis_y = 12, .tiles = sav_tiles, .tile_count = COUNT(sav_tiles)},
        .factions = {{.active = 1}},
        .human_players_mask = 0x02
    };
    for (size_t i = 0; i < COUNT(sav_tiles); ++i) {
        sav_tiles[i].raw[0] = 3u << 5;
        sav_tiles[i].raw[7] = (uint8_t)(int8_t)-1;
    }
    size_t owned, unowned;
    CHECK(!smac_map_tile_index(&sav.map, 4, 4, &owned));
    CHECK(!smac_map_tile_index(&sav.map, 10, 10, &unowned));
    sav_tiles[owned].raw[7] = 1;
    sav_tiles[owned].raw[10] = (uint8_t)(SMAC_ITEM_SENSOR >> 16);
    sav_tiles[unowned].raw[10] = (uint8_t)(SMAC_ITEM_SENSOR >> 16);

    smac_world svw = {0};
    CHECK(!smac_world_init_from_sav(&svw, &rules, &sav, seed, 0x02));
    CHECK(smac_world_tile_in_sight(&svw, 4, 4, 1));
    CHECK(smac_world_tile_visible(&svw, 4, 4, 1));
    CHECK(smac_world_tile_in_sight(&svw, 4, 0, 1));
    CHECK(smac_world_tile_visible(&svw, 4, 0, 1));
    CHECK(!smac_world_tile_in_sight(&svw, 10, 10, 1));
    CHECK(!smac_world_tile_visible(&svw, 10, 10, 1));
    smac_world_free(&svw);
}

static void test_captured_sensor_visibility(void)
{
    smac_sim_tile tiles[72] = {0};
    smac_sim_proto proto = {.active = 1, .offense = 1, .preq_tech = SMAC_PREQ_NONE};
    smac_sim_unit unit = {.id = 1, .alive = 1, .faction_id = 1, .x = 2, .y = 6,
                          .hp = 10, .max_hp = 10, .moves_thirds = 3, .max_moves_thirds = 3,
                          .home_base_id = -1};
    smac_sim_base base = {.id = 1, .alive = 1, .faction_id = 2, .x = 4, .y = 6,
                          .pop_size = 1, .worked_mask = 1};
    smac_world w = {.rules = &rules, .axis_x = 12, .axis_y = 12,
                    .tile_count = COUNT(tiles), .tiles = tiles,
                    .protos = &proto, .proto_count = 1, .units = &unit, .unit_count = 1,
                    .bases = &base, .base_count = 1, .active_faction = 1,
                    .factions = {[1] = {.active = 1}, [2] = {.active = 1}}};
    for (size_t i = 0; i < COUNT(tiles); ++i) {
        tiles[i].altitude_level = 3;
        tiles[i].owner = -1;
    }
    smac_sim_tile *center = smac_world_tile_at(&w, 4, 6);
    center->owner = 2;
    center->items = SMAC_ITEM_BASE;
    /* The (1, -3) base-radius offset puts the sensor within reach of (4, 0). */
    smac_sim_tile *sensor = smac_world_tile_at(&w, 5, 3);
    sensor->owner = 2;
    sensor->items = SMAC_ITEM_SENSOR | SMAC_ITEM_BASE_RADIUS;
    CHECK(!smac_world_tile_visible(&w, 4, 0, 1));
    CHECK(!smac_world_tile_in_sight(&w, 4, 0, 1));

    smac_combat_result result;
    CHECK(!smac_world_move_unit(&w, 1, SMAC_DIR_E, &result));
    CHECK(result.base_captured && smac_world_tile_at_const(&w, 5, 3)->owner == 1);
    CHECK(smac_world_tile_visible(&w, 4, 0, 1));
    CHECK(smac_world_tile_in_sight(&w, 4, 0, 1));
}

static void test_l3_orders_pods_ecology_and_v3(void)
{
    test_imported_sensor_visibility();
    test_captured_sensor_visibility();

    enum { ROAD_SLOT = 5, HEADER_BYTES = 105, TILE_BYTES = 13, TILE_ITEMS = 9,
           UNIT_BYTES = 27, UNIT_ORDER = 7, UNIT_STATE_FLAGS = 26, CHECKSUM_BYTES = 8 };
    smac_terrain_order terrain[ROAD_SLOT + 1] = {
        [ROAD_SLOT] = {.preq_idx = SMAC_PREQ_NONE, .turns = 6}
    };
    smac_resource_info resources[9] = {
        [1] = {.nutrients = 2, .minerals = 1, .energy = 1},
        [8] = {.minerals = 240, .energy = 6}
    };
    smac_rules rules = {.terrain = terrain, .terrain_count = ROAD_SLOT + 1,
                       .resources = resources, .resource_count = 9};
    smac_sim_proto protos[] = {
        {.active = 1, .plan = 9, .speed = 1, .offense = 1, .defense = 4,
         .cost = 100, .preq_tech = SMAC_PREQ_NONE},
        {.active = 1, .speed = 1, .is_psi_weapon = 1, .name = "Mind Worms"}
    };
    smac_sim_tile tiles[32] = {0};
    const smac_sim_unit attacker = {.id = 1, .alive = 1, .faction_id = 1,
                                    .x = 4, .y = 4, .hp = 10, .max_hp = 10,
                                    .moves_thirds = 3, .max_moves_thirds = 3,
                                    .home_base_id = -1};
    smac_sim_unit defender = attacker;
    defender.id = 2;
    defender.faction_id = 2;
    defender.x = 6;
    smac_sim_unit units[3];
    smac_world w = {.rules = &rules, .rng = {.s = {1}}, .axis_x = 8, .axis_y = 8,
                    .tile_count = 32, .tiles = tiles, .protos = protos, .proto_count = 2,
                    .units = units, .unit_count = 2, .unit_cap = 3, .active_faction = 1,
                    .next_unit_id = 3, .next_base_id = 1,
                    .factions = {[1] = {.active = 1, .alloc_econ = 50, .alloc_labs = 50},
                                 [2] = {.active = 1, .alloc_econ = 50, .alloc_labs = 50}}};
    for (size_t i = 0; i < w.tile_count; ++i) tiles[i].altitude_level = 3;
    smac_sim_tile *center = smac_world_tile_at(&w, 4, 4);
    smac_sim_tile *east = smac_world_tile_at(&w, 6, 4);
    east->owner = 2;

    const uint32_t defenses[] = {0, SMAC_ITEM_BUNKER, SMAC_ITEM_SENSOR};
    uint32_t strengths[3];
    smac_combat_result combat_out = {0};
    for (size_t i = 0; i < sizeof(defenses) / sizeof(*defenses); ++i) {
        units[0] = attacker;
        units[1] = defender;
        center->items = SMAC_ITEM_UNIT;
        east->items = SMAC_ITEM_UNIT | defenses[i];
        w.rng = (smac_rng){.s = {1}};
        CHECK(smac_world_tile_in_sight(&w, 6, 0, 2) == (defenses[i] == SMAC_ITEM_SENSOR));
        CHECK(!smac_world_move_unit(&w, 1, SMAC_DIR_E, &combat_out));
        CHECK(combat_out.happened);
        strengths[i] = combat_out.defender_strength;
    }
    CHECK(strengths[0] > 0);
    CHECK(strengths[1] * 2u == strengths[0] * 3u);
    CHECK(strengths[2] * 4u == strengths[0] * 5u);

    units[0] = attacker;
    units[1] = defender;
    units[1].x = 0;
    smac_sim_tile *far = smac_world_tile_at(&w, 0, 4);
    far->items = SMAC_ITEM_UNIT;
    east->items = 0;
    CHECK(!smac_world_tile_in_sight(&w, 4, 0, 1));
    protos[0].ability_flags = SMAC_ABIL_DEEP_RADAR;
    CHECK(smac_world_tile_in_sight(&w, 4, 0, 1));
    CHECK(!smac_world_set_unit_order(&w, 1, SMAC_ORDER_HOLD));
    const uint32_t healing_sites[] = {0, SMAC_ITEM_AIRBASE, SMAC_ITEM_MONOLITH};
    for (size_t i = 0; i < sizeof(healing_sites) / sizeof(*healing_sites); ++i) {
        center->items = SMAC_ITEM_UNIT | healing_sites[i];
        units[0].hp = 5;
        CHECK(!smac_world_end_turn(&w));
        CHECK(units[0].hp == (i == 0 ? 6 : 7));
        CHECK(!smac_world_end_turn(&w));
        CHECK(units[0].order == SMAC_ORDER_HOLD);
    }

    CHECK(!smac_world_set_unit_order(&w, 1, SMAC_ORDER_SENTRY));
    CHECK(!smac_world_end_turn(&w));
    CHECK(units[0].order == SMAC_ORDER_SENTRY);
    CHECK(!smac_world_move_unit(&w, 2, SMAC_DIR_W, NULL));
    CHECK(units[0].order == SMAC_ORDER_NONE && units[0].terraform_turns == 0);
    CHECK(!smac_world_end_turn(&w));
    CHECK(!smac_world_set_unit_order(&w, 1, SMAC_ORDER_SENTRY));
    advance(&w, 2);
    CHECK(units[0].order == SMAC_ORDER_NONE && units[0].terraform_turns == 0);

    w.unit_count = 1;
    w.factions[2].active = 0;
    east->items = 0;
    smac_sim_tile *monolith = smac_world_tile_at(&w, 4, 2);
    monolith->items = SMAC_ITEM_MONOLITH;
    units[0].hp = 5;
    CHECK(units[0].morale == 0);
    CHECK(!smac_world_move_unit(&w, 1, SMAC_DIR_N, NULL));
    CHECK(units[0].x == 4 && units[0].y == 2);
    CHECK(units[0].hp == units[0].max_hp && units[0].morale == 1);
    CHECK((units[0].state_flags & SMAC_UNIT_FLAG_MONOLITH) != 0);

    CHECK(east->items == 0);
    CHECK(!(center->items & (SMAC_ITEM_BASE | SMAC_ITEM_SUPPLY_POD)));
    advance(&w, 1);
    CHECK(!smac_world_move_unit(&w, 1, SMAC_DIR_S, NULL));
    CHECK(units[0].x == 4 && units[0].y == 4);
    advance(&w, 1);
    units[0].hp = 5;
    CHECK(!smac_world_move_unit(&w, 1, SMAC_DIR_N, NULL));
    CHECK(units[0].hp == units[0].max_hp && units[0].morale == 1);
    CHECK((units[0].state_flags & SMAC_UNIT_FLAG_MONOLITH) != 0);

    advance(&w, 1);
    CHECK(!smac_world_move_unit(&w, 1, SMAC_DIR_S, NULL));
    advance(&w, 1);
    units[0].state_flags &= (uint8_t)~SMAC_UNIT_FLAG_MONOLITH;
    units[0].morale = 5;
    CHECK(!smac_world_move_unit(&w, 1, SMAC_DIR_N, NULL));
    CHECK(units[0].morale == 6);
    CHECK((units[0].state_flags & SMAC_UNIT_FLAG_MONOLITH) != 0);

    advance(&w, 1);
    CHECK(!smac_world_move_unit(&w, 1, SMAC_DIR_S, NULL));
    advance(&w, 1);
    units[0].state_flags &= (uint8_t)~SMAC_UNIT_FLAG_MONOLITH;
    units[0].hp = 5;
    CHECK(!smac_world_move_unit(&w, 1, SMAC_DIR_N, NULL));
    CHECK(units[0].hp == units[0].max_hp && units[0].morale == 6);
    CHECK((units[0].state_flags & SMAC_UNIT_FLAG_MONOLITH) == 0);

    CHECK(units[0].x == 4 && units[0].y == 2);
    units[0].morale = 1;
    units[0].state_flags |= SMAC_UNIT_FLAG_MONOLITH;
    advance(&w, 1);

    smac_sim_tile *pod = smac_world_tile_at(&w, 6, 2);
    pod->items = SMAC_ITEM_SUPPLY_POD;
    smac_world_tile_at(&w, 0, 2)->items = SMAC_ITEM_SUPPLY_POD;
    w.rng = (smac_rng){.s = {1}};
    CHECK(!smac_world_move_unit(&w, 1, SMAC_DIR_E, &combat_out));
    CHECK(!(pod->items & SMAC_ITEM_SUPPLY_POD) && combat_out.pod_outcome != SMAC_POD_NONE);
    w.rules_fingerprint = smac_rules_fingerprint(&rules);
    uint8_t *data = NULL;
    size_t len;
    smac_world copy = {0};
    CHECK(!smac_world_save_native(&w, &data, &len));
    CHECK(!smac_world_load_native(data, len, &rules, &copy));
    CHECK((copy.units[0].state_flags & SMAC_UNIT_FLAG_MONOLITH) != 0);
    free(data);
    CHECK(smac_world_hash(&w) == smac_world_hash(&copy));
    advance(&w, 1);
    advance(&copy, 1);
    smac_combat_result replay_out = {0};
    CHECK(!smac_world_move_unit(&w, 1, SMAC_DIR_E, &combat_out));
    CHECK(!smac_world_move_unit(&copy, 1, SMAC_DIR_E, &replay_out));
    CHECK(combat_out.pod_outcome != SMAC_POD_NONE &&
          replay_out.pod_outcome == combat_out.pod_outcome);
    CHECK(smac_world_hash(&w) == smac_world_hash(&copy));

    advance(&w, 1);
    CHECK(!smac_world_start_terraform(&w, 1, ROAD_SLOT));
    CHECK(!smac_world_save_native(&w, &data, &len));
    /* With no base records, the unit records end immediately before the checksum. */
    const size_t order = len - CHECKSUM_BYTES - w.unit_count * UNIT_BYTES + UNIT_ORDER;
    CHECK(data[order] == SMAC_ORDER_TERRAFORM_BASE + ROAD_SLOT && data[order + 1] > 0);
    CHECK(!smac_world_load_native(data, len, &rules, &copy));
#ifndef REJECT
#define REJECT(world, load) do { \
    uint64_t before = smac_world_hash(&(world)); \
    CHECK((load) != 0); \
    CHECK(smac_world_hash(&(world)) == before); \
} while (0)
#define UNDEF_L3_REJECT
#endif
    data[order] = 3;
    rewrite_native_checksum(data, len);
    REJECT(copy, smac_world_load_native(data, len, &rules, &copy));
    data[order] = SMAC_ORDER_NONE;
    rewrite_native_checksum(data, len);
    REJECT(copy, smac_world_load_native(data, len, &rules, &copy));
    data[order] = SMAC_ORDER_TERRAFORM_BASE + ROAD_SLOT;
    const size_t flags = len - CHECKSUM_BYTES - w.unit_count * UNIT_BYTES + UNIT_STATE_FLAGS;
    const uint8_t saved_flags = data[flags];
    data[flags] = 0x04u;
    rewrite_native_checksum(data, len);
    REJECT(copy, smac_world_load_native(data, len, &rules, &copy));
    data[flags] = saved_flags;
    uint8_t saved_morale = data[order - 1];
    data[order - 1] = 7;
    rewrite_native_checksum(data, len);
    REJECT(copy, smac_world_load_native(data, len, &rules, &copy));
    data[order - 1] = saved_morale;
    size_t tile_idx;
    CHECK(!smac_world_tile_index(&w, units[0].x, units[0].y, &tile_idx));
    data[HEADER_BYTES + tile_idx * TILE_BYTES + TILE_ITEMS + 1] |= SMAC_ITEM_ROAD >> 8;
    rewrite_native_checksum(data, len);
    REJECT(copy, smac_world_load_native(data, len, &rules, &copy));
#ifdef UNDEF_L3_REJECT
#undef UNDEF_L3_REJECT
#undef REJECT
#endif
    free(data);
    smac_world_free(&copy);
    CHECK(!smac_world_set_unit_order(&w, 1, SMAC_ORDER_NONE));

    const smac_sim_unit saved_unit = units[0];
    const uint32_t center_items = center->items, east_items = east->items;
    place(&w, 0, 4, 4);
    center->items = SMAC_ITEM_UNIT | SMAC_ITEM_MAGTUBE;
    east->items = SMAC_ITEM_MAGTUBE;
    units[0].hp = 5;
    units[0].moves_thirds = units[0].max_moves_thirds;
    CHECK(!smac_world_move_unit(&w, 1, SMAC_DIR_E, NULL));
    CHECK(units[0].x == 6 && units[0].y == 4);
    CHECK(units[0].moves_thirds == units[0].max_moves_thirds &&
          (units[0].state_flags & SMAC_UNIT_FLAG_MOVED) != 0);
    CHECK(!smac_world_save_native(&w, &data, &len));
    CHECK(!smac_world_load_native(data, len, &rules, &copy));
    free(data);
    CHECK(smac_world_hash(&w) == smac_world_hash(&copy));
    CHECK(copy.units[0].state_flags & SMAC_UNIT_FLAG_MOVED);
    smac_world_free(&copy);
    advance(&w, 1);
    CHECK(units[0].hp == 5 && !(units[0].state_flags & SMAC_UNIT_FLAG_MOVED));
    advance(&w, 1);
    CHECK(units[0].hp == 6);
    place(&w, 0, saved_unit.x, saved_unit.y);
    units[0] = saved_unit;
    center->items = center_items;
    east->items = east_items;

    /* Leave exactly one eligible bloom tile, worked by the active base. */
    smac_sim_base base = {.id = 1, .alive = 1, .faction_id = 1, .pop_size = 1,
                          .worked_mask = 1};
    w.bases = &base;
    w.base_count = w.base_cap = 1;
    w.next_base_id = 2;
    for (size_t i = 0; i < w.tile_count; ++i) tiles[i].items |= SMAC_ITEM_MONOLITH;
    smac_world_tile_at(&w, 0, 0)->items = SMAC_ITEM_BASE;
    smac_sim_tile *worked = smac_world_tile_at(&w, 2, 0);
    worked->items = SMAC_ITEM_BOREHOLE;
    CHECK(!smac_world_toggle_worked(&w, 1, SMAC_DIR_E + 1));
    CHECK(base.eco_damage >= 200 && base.minerals_net == 241 && base.energy_net == 7);
    CHECK(!smac_world_end_turn(&w));
    CHECK((worked->items & SMAC_ITEM_FUNGUS) && !(worked->items & SMAC_ITEM_BOREHOLE));
    CHECK(base.minerals_net == 1 && base.energy_net == 1 && base.eco_damage == 0);
    CHECK(w.unit_count == 2 && units[1].alive && units[1].faction_id == 0);
    CHECK(units[1].proto_id == 1 && units[1].x == 2 && units[1].y == 0);
}

int main(void)
{
    test_hotseat_and_topology();
    test_found_move_zoc_combat_and_growth();
    test_faction_calibration();
    test_l3_socio_economy_and_hurry();
    test_l3_terraforming_and_rates();
    test_l3_orders_pods_ecology_and_v3();
    test_native_save_reload_and_corruption();
    test_owner_real_world();
    return EXIT_SUCCESS;
}
