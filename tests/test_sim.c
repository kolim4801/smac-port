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
enum {
    HEADER_BYTES = 105, TILE_BYTES = 13, TILE_ITEMS = 9, CHECKSUM_BYTES = 8,
    FACTION_BYTES = 148 + SMAC_RULES_MAX_ID + 2 * SMAC_RULES_MAX_NAME,
    DIPLO_TAIL_BYTES = 1368,
    PROTO_BYTES = 56, UNIT_BYTES = 32, UNIT_ORDER = 7, UNIT_STATE_FLAGS = 26
};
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
    CHECK(!smac_world_init_from_map(&w, &rules, &map, seed, 0xfe));
    for (unsigned f = 1; f <= 7; ++f)
        CHECK(w.factions[f].is_human == 1 && w.factions[f].hotseat_seat == f);
    smac_world_free(&w);
    CHECK(!smac_world_init_from_map(&w, &rules, &map, seed, 0x7e));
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
    const uint8_t v12_header[] = {'S', 'M', 'A', 'C', 'S', 'I', 'M', 0, 12, 0, 0, 0};
    CHECK(SMAC_SIM_NATIVE_VERSION == 12);
    CHECK(len >= sizeof(v12_header) && !memcmp(data, v12_header, sizeof(v12_header)));
    uint8_t *resaved = NULL;
    size_t resaved_len;
    CHECK(!smac_world_save_native(&copy, &resaved, &resaved_len));
    CHECK(len == resaved_len && !memcmp(data, resaved, len));
    free(resaved);

    /* Allocation and difficulty precede the 16 bytes of tried component masks. */
    const size_t alloc_econ = HEADER_BYTES + TILE_BYTES * w.tile_count + 2 * FACTION_BYTES - 105;
    const size_t specialist_count = len - (CHECKSUM_BYTES + DIPLO_TAIL_BYTES + 1 + SMAC_SIM_MAX_BASE_SPECS + 3 + 8 + 2);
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

static void check_owner_basic_proto_costs(const smac_rules *r)
{
    smac_world w = {0};
    CHECK(!smac_sim_populate_protos_from_rules(&w, r));
    size_t basic_count = 0;
    for (size_t i = 0; i < r->unit_count; ++i) {
        const smac_sim_proto *p = &w.protos[i];
        if (!p->active) continue;
        const int32_t cost = smac_sim_calc_proto_cost(r, p->chassis_id, p->weapon_id,
                                                      p->armor_id, p->reactor_id,
                                                      p->ability_flags);
        CHECK(cost > 0 && cost == p->cost);
        if (p->triad == 0 && p->speed == 1 && p->offense == 1 && p->defense == 1 &&
            p->ability_flags == 0) {
            CHECK(cost == 1);
            ++basic_count;
        }
    }
    CHECK(basic_count > 0);
    smac_world_free(&w);
}

static void check_owner_concept24_costs(const smac_rules *r)
{
    size_t foot = r->chassis_count, fast = foot;
    size_t weapon = r->weapon_count, light = r->defense_count, heavy = light;
    for (size_t i = 0; i < r->chassis_count; ++i) {
        const smac_chassis *ch = &r->chassis[i];
        if (ch->triad != 0 || ch->missile) continue;
        if (ch->speed == 1 && ch->cost == 1) foot = i;
        if (ch->speed == 2 && ch->cost == 2) fast = i;
    }
    for (size_t i = 0; i < r->weapon_count; ++i)
        if (r->weapons[i].offense == 4 && r->weapons[i].cost == 4) weapon = i;
    for (size_t i = 0; i < r->defense_count; ++i) {
        if (r->defenses[i].defense == 1 && r->defenses[i].cost == 1) light = i;
        if (r->defenses[i].defense == 3 && r->defenses[i].cost == 3) heavy = i;
    }
    CHECK(foot < r->chassis_count && fast < r->chassis_count && weapon < r->weapon_count);
    CHECK(light < r->defense_count && heavy < r->defense_count);
    CHECK(r->reactor_count > 0 && r->reactors[0].power == 1);
    CHECK(smac_sim_calc_proto_cost(r, (uint8_t)fast, (uint8_t)weapon, (uint8_t)heavy, 0, 0) == 7);
    CHECK(smac_sim_calc_proto_cost(r, (uint8_t)fast, (uint8_t)weapon, (uint8_t)light, 0, 0) == 3);
    CHECK(smac_sim_calc_proto_cost(r, (uint8_t)foot, (uint8_t)weapon, (uint8_t)heavy, 0, 0) == 4);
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
    CHECK(!smac_rules_load(vfs, path_for_hash(vfs, UINT64_C(0x1685918632c7e40f)), &expansion));
    check_owner_basic_proto_costs(&base);
    check_owner_basic_proto_costs(&expansion);
    check_owner_concept24_costs(&base);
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
    data[len - CHECKSUM_BYTES - DIPLO_TAIL_BYTES - UNIT_BYTES + UNIT_ORDER] = SMAC_ORDER_TERRAFORM_BASE + 19;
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

static void test_l3_orders_pods_ecology_and_v4(void)
{
    test_imported_sensor_visibility();
    test_captured_sensor_visibility();

    enum { ROAD_SLOT = 5 };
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
    const size_t order = len - CHECKSUM_BYTES - DIPLO_TAIL_BYTES - w.unit_count * UNIT_BYTES + UNIT_ORDER;
    CHECK(order == HEADER_BYTES + 40 * w.landmark_count + TILE_BYTES * w.tile_count +
                   SMAC_SIM_MAX_FACTIONS * FACTION_BYTES + PROTO_BYTES * w.proto_count +
                   UNIT_ORDER);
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
    const size_t flags = len - CHECKSUM_BYTES - DIPLO_TAIL_BYTES - w.unit_count * UNIT_BYTES + UNIT_STATE_FLAGS;
    const uint8_t saved_flags = data[flags];
    data[flags] = 0x08u;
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

static void test_l3_workshop_prototypes_and_upgrades(void)
{
    enum { GRAFT, FRAME, GUN, ARMOR, RADAR, TECH_COUNT };
    enum { JET = 4, GRAV };
    enum { STANDARD_JET = 4, NANO_JET, GRAVSHIP };
    static smac_tech techs[TECH_COUNT] = {
        [GRAFT] = {.name = "Neural Grafting", .id = "Neural"},
        [FRAME] = {.id = "Frame"}, [GUN] = {.id = "Gun"},
        [ARMOR] = {.id = "Armor"}, [RADAR] = {.id = "Radar"}
    };
    static smac_rule_row workshop_rows[53] = {
        [0] = {1, {1}, {3}}, [14] = {1, {1}, {50}},
        [52] = {.col_count = 1, .raw = {"Neural"}}
    };
    static smac_chassis frames[] = {
        {.name = "Foot", .speed = 1, .cost = 1, .preq_idx = SMAC_PREQ_NONE},
        {.name = "Wheel", .speed = 2, .cost = 3, .preq_idx = FRAME},
        {.name = "Hull", .speed = 2, .triad = 1, .cargo = 1, .preq_idx = SMAC_PREQ_NONE},
        {.name = "Missile", .speed = 4, .triad = 2, .missile = 1,
         .preq_idx = SMAC_PREQ_NONE},
        [JET] = {.speed = 2, .triad = 2, .range = 2, .preq_idx = SMAC_PREQ_NONE},
        [GRAV] = {.speed = 2, .triad = 2, .range = 0, .preq_idx = SMAC_PREQ_NONE}
    };
    static smac_weapon modules[] = {
        {.name = "Tool", .mode = 9, .cost = 1, .preq_idx = SMAC_PREQ_NONE},
        {.name = "Kinetic", .offense = 1, .cost = 1, .preq_idx = SMAC_PREQ_NONE},
        {.name = "Cannon", .offense = 4, .cost = 4, .preq_idx = GUN},
        {.name = "Laser", .offense = 6, .cost = 6, .preq_idx = GUN},
        {.name = "Payload", .offense = 99, .cost = 8, .preq_idx = SMAC_PREQ_NONE},
        {.name = "Transport", .mode = 7, .cost = 2, .preq_idx = SMAC_PREQ_NONE},
        {.name = "Mental", .offense = -1, .cost = 1, .preq_idx = SMAC_PREQ_NONE}
    };
    static smac_defense armor[] = {
        {.name = "Bare", .cost = 1, .preq_idx = SMAC_PREQ_NONE},
        {.name = "Shell", .defense = 1, .cost = 1, .preq_idx = SMAC_PREQ_NONE},
        {.name = "Plate", .defense = 2, .cost = 2, .preq_idx = ARMOR},
        {.name = "Mesh", .defense = 4, .cost = 4, .preq_idx = ARMOR},
        {.name = "Ward", .defense = -1, .cost = 1, .preq_idx = SMAC_PREQ_NONE}
    };
    static smac_reactor power[] = {
        {.power = 1, .preq_idx = SMAC_PREQ_NONE}, {.power = 2, .preq_idx = SMAC_PREQ_NONE}
    };
    static smac_ability abilities[23] = {
        [1] = {.name = "Deep Radar", .preq_idx = RADAR, .flags = 0x009},
        [2] = {.name = "Cloaking", .preq_idx = SMAC_PREQ_NONE, .flags = 0x009},
        [16] = {.name = "Clean Reactor", .preq_idx = SMAC_PREQ_NONE, .flags = 0x009},
        [22] = {.name = "Non-Lethal", .preq_idx = SMAC_PREQ_NONE, .flags = 0x009}
    };
    static smac_facility projects[] = {
        {.name = "Skunkworks", .preq_idx = SMAC_PREQ_NONE},
        {.name = "Nano Factory", .preq_idx = SMAC_PREQ_NONE, .is_project = 1}
    };
    smac_faction workshop_factions[COUNT(factions)];
    memcpy(workshop_factions, factions, sizeof workshop_factions);
    smac_rules r = rules;
    r.rules = workshop_rows; r.rule_count = COUNT(workshop_rows);
    r.techs = techs; r.tech_count = COUNT(techs);
    r.chassis = frames; r.chassis_count = COUNT(frames);
    r.weapons = modules; r.weapon_count = COUNT(modules);
    r.defenses = armor; r.defense_count = COUNT(armor);
    r.reactors = power; r.reactor_count = COUNT(power);
    r.abilities = abilities; r.ability_count = COUNT(abilities);
    r.facilities = projects; r.facility_count = COUNT(projects);
    r.factions = workshop_factions;

    smac_map_tile tiles[60];
    smac_map map = synthetic_map(tiles);
    smac_world w = {0};
    CHECK(!smac_world_init_from_map(&w, &r, &map, seed, 0x02));
    w.active_faction = 1;
    smac_sim_faction *f = &w.factions[1];
    smac_proto_spec spec = {.chassis_id = 1, .weapon_id = 2, .armor_id = 2,
                            .ability_flags = SMAC_ABIL_DEEP_RADAR, .name = "Cannon Rover"};
    const uint64_t component_techs = (UINT64_C(1) << FRAME) | (UINT64_C(1) << GUN) |
                                     (UINT64_C(1) << ARMOR) | (UINT64_C(1) << RADAR);
    for (unsigned i = FRAME; i < TECH_COUNT; ++i) {
        f->tech_mask[0] = component_techs & ~(UINT64_C(1) << i);
        CHECK(!smac_world_proto_legal(&w, 1, &spec));
    }
    f->tech_mask[0] = component_techs;
    CHECK(smac_world_proto_legal(&w, 1, &spec));
    spec.ability_flags |= SMAC_ABIL_CLOAKING;
    CHECK(!smac_world_proto_legal(&w, 1, &spec));
    f->tech_mask[0] |= UINT64_C(1) << GRAFT;
    f->tech_count = TECH_COUNT;
    CHECK(smac_world_proto_legal(&w, 1, &spec));

    smac_proto_spec bad = spec;
    bad.chassis_id = 2;
    CHECK(!smac_world_proto_legal(&w, 1, &bad));
    bad = (smac_proto_spec){.weapon_id = 5};
    CHECK(!smac_world_proto_legal(&w, 1, &bad));
    bad = (smac_proto_spec){.weapon_id = 0, .ability_flags = SMAC_ABIL_DEEP_RADAR};
    CHECK(!smac_world_proto_legal(&w, 1, &bad));
    bad = (smac_proto_spec){.chassis_id = 3, .weapon_id = 4};
    CHECK(smac_world_proto_legal(&w, 1, &bad));
    bad.armor_id = 1;
    CHECK(!smac_world_proto_legal(&w, 1, &bad));
    bad.armor_id = 0;
    bad.ability_flags = SMAC_ABIL_DEEP_RADAR;
    CHECK(!smac_world_proto_legal(&w, 1, &bad));
    bad.ability_flags = 0;
    bad.weapon_id = 2;
    CHECK(!smac_world_proto_legal(&w, 1, &bad));
    bad.chassis_id = 0;
    bad.weapon_id = 4;
    CHECK(!smac_world_proto_legal(&w, 1, &bad));

    uint16_t old, duplicate, reuse, target, sea, role, carrier, smaller;
    CHECK(!smac_world_design_proto(&w, 1, &spec, &old) && old >= 64);
    strcpy(spec.name, "Renamed Rover");
    CHECK(!smac_world_design_proto(&w, 1, &spec, &duplicate) && duplicate == old);
    CHECK(!strcmp(w.protos[old].name, spec.name));
    spec.name[0] = '\0';
    CHECK(!smac_world_design_proto(&w, 1, &spec, &duplicate) && duplicate == old);
    CHECK(!strcmp(w.protos[old].name, "Renamed Rover"));

    w.bases = calloc(2, sizeof *w.bases);
    CHECK(w.bases);
    w.base_count = 1;
    w.base_cap = 2;
    w.next_base_id = 3;
    smac_sim_base *base = &w.bases[0];
    *base = (smac_sim_base){.id = 1, .alive = 1, .faction_id = 1, .pop_size = 1,
                            .worked_mask = 1, .prod_id = 2};
    smac_world_tile_at(&w, 0, 0)->items |= SMAC_ITEM_BASE;
    size_t normal_idx = w.unit_count;
    base->minerals_stored = smac_world_proto_build_cost(&w, 1, 2);
    CHECK(base->minerals_stored > 0 && !smac_world_end_turn(&w));
    CHECK(w.unit_count == normal_idx + 1 && w.units[normal_idx].proto_id == 2);
    uint8_t normal_morale = w.units[normal_idx].morale;

    w.active_faction = 1;
    CHECK(!smac_world_set_base_prod(&w, 1, 0, old));
    int32_t rows_cost = w.protos[old].cost;
    int32_t row_minerals = smac_world_proto_build_cost(&w, 1, 2) / w.protos[2].cost;
    int32_t normal_cost = rows_cost * row_minerals;
    int32_t prototype_cost = (rows_cost + (rows_cost + 1) / 2) * row_minerals;
    CHECK(row_minerals > 0 && prototype_cost > normal_cost);
    CHECK(smac_world_proto_build_cost(&w, 1, old) == prototype_cost);
    base->facilities_mask[0] = UINT64_C(1);
    CHECK(smac_world_proto_build_cost(&w, 1, old) == normal_cost);
    base->facilities_mask[0] = 0;
    base->minerals_stored = normal_cost;
    size_t rover_idx = w.unit_count;
    CHECK(!smac_world_end_turn(&w));
    CHECK(w.unit_count == rover_idx && !(w.protos[old].flags & SMAC_PROTO_FLAG_PROTOTYPED));
    w.active_faction = 1;
    base->minerals_stored = prototype_cost;
    CHECK(!smac_world_end_turn(&w));
    CHECK(w.unit_count == rover_idx + 1 && w.units[rover_idx].proto_id == old);
    CHECK(w.units[rover_idx].morale == (normal_morale < 6 ? normal_morale + 1 : 6));
    CHECK(w.protos[old].flags & SMAC_PROTO_FLAG_PROTOTYPED);
    CHECK((f->tried_chassis_mask & (UINT32_C(1) << 1)) &&
          (f->tried_weapon_mask & (UINT64_C(1) << 2)) &&
          (f->tried_armor_mask & (UINT32_C(1) << 2)));

    w.active_faction = 1;
    spec.ability_flags = 0;
    CHECK(!smac_world_design_proto(&w, 1, &spec, &reuse) && reuse != old);
    CHECK(smac_world_proto_build_cost(&w, 1, reuse) == w.protos[reuse].cost * row_minerals);
    CHECK(!smac_world_set_proto_obsolete(&w, 1, old, 1));
    CHECK(!smac_sim_base_can_build(&w, base, 0, old));
    CHECK(!smac_world_set_proto_obsolete(&w, 1, old, 0));
    CHECK(smac_sim_base_can_build(&w, base, 0, old));
    CHECK(smac_world_retire_proto(&w, 1, old) != 0);
    CHECK(w.protos[3].active && smac_world_retire_proto(&w, 1, 3) != 0);

    spec = (smac_proto_spec){.weapon_id = 3, .armor_id = 3, .reactor_id = 1};
    CHECK(!smac_world_design_proto(&w, 1, &spec, &target));
    smac_sim_unit *rover = &w.units[rover_idx];
    CHECK(smac_world_upgrade_cost(&w, rover->id, target) < 0);
    w.bases[1] = (smac_sim_base){.id = 2, .alive = 1, .faction_id = 1, .x = 4,
                                 .pop_size = 1, .worked_mask = 1};
    w.base_count = 2;
    smac_world_tile_at(&w, 4, 0)->items |= SMAC_ITEM_BASE;
    CHECK(smac_world_proto_build_cost(&w, 1, target) > w.protos[target].cost * row_minerals);
    CHECK(smac_world_proto_build_cost(&w, 2, target) > w.protos[target].cost * row_minerals);
    strcpy(workshop_factions[0].mods[0].kind, "FREEPROTO");
    workshop_factions[0].mod_count = 1;
    CHECK(smac_world_proto_build_cost(&w, 1, target) == w.protos[target].cost * row_minerals);
    CHECK(smac_world_proto_build_cost(&w, 2, target) == w.protos[target].cost * row_minerals);
    CHECK(!smac_sim_proto_needs_prototyping(&w, 1, target));
    spec.chassis_id = 2;
    CHECK(!smac_world_design_proto(&w, 1, &spec, &sea));
    spec = (smac_proto_spec){.weapon_id = 0};
    CHECK(!smac_world_design_proto(&w, 1, &spec, &role));
    spec = (smac_proto_spec){.chassis_id = 2, .weapon_id = 5, .reactor_id = 1};
    CHECK(!smac_world_design_proto(&w, 1, &spec, &carrier));
    spec.reactor_id = 0;
    CHECK(!smac_world_design_proto(&w, 1, &spec, &smaller));
    workshop_factions[0].mod_count = 0;
    smac_sim_mark_proto_tried(&w, 1, target);
    CHECK(smac_world_upgrade_cost(&w, rover->id, sea) < 0);
    CHECK(smac_world_upgrade_cost(&w, rover->id, role) < 0);

    int32_t full = (2 + 2 + w.protos[target].cost) * 10;
    CHECK(full == 70 && smac_world_upgrade_cost(&w, rover->id, target) == full);
    uint64_t saved_techs = f->tech_mask[0];
    int16_t saved_preq = w.protos[2].preq_tech;
    w.protos[2].preq_tech = GUN;
    CHECK(smac_world_upgrade_cost(&w, rover->id, 2) > 0);
    f->tech_mask[0] &= ~(UINT64_C(1) << GUN);
    CHECK(smac_world_upgrade_cost(&w, rover->id, target) == -1);
    CHECK(smac_world_upgrade_cost(&w, rover->id, 2) == -1);
    f->tech_mask[0] = saved_techs;
    w.protos[2].preq_tech = saved_preq;

    f->energy_credits = full;
    w.active_faction = 2;
    CHECK(smac_world_upgrade_cost(&w, rover->id, target) == full);
    REJECT(w, smac_world_set_proto_obsolete(&w, 1, old, 1));
    REJECT(w, smac_world_retire_proto(&w, 1, reuse));
    REJECT(w, smac_world_upgrade_unit(&w, rover->id, target));
    REJECT(w, smac_world_upgrade_proto(&w, 1, old, target));
    w.active_faction = 1;

    f->energy_credits = full - 1;
    REJECT(w, smac_world_upgrade_unit(&w, rover->id, target));
    f->energy_credits = full;
    place(&w, rover_idx, 2, 0);
    REJECT(w, smac_world_upgrade_unit(&w, rover->id, target));
    place(&w, rover_idx, 0, 0);
    rover->hp = 3;
    rover->moves_thirds = rover->max_moves_thirds - 2;
    rover->state_flags = 0;
    smac_sim_unit before_upgrade = *rover;
    CHECK(!smac_world_upgrade_unit(&w, rover->id, target));
    CHECK(!f->energy_credits && rover->proto_id == target && rover->max_hp == 20 && rover->hp == 6);
    CHECK(rover->max_moves_thirds == before_upgrade.max_moves_thirds - 3 &&
          rover->moves_thirds == rover->max_moves_thirds - 2 &&
          (rover->state_flags & SMAC_UNIT_FLAG_MOVED));

    base->facilities_mask[0] = UINT64_C(1) << 1;
    place(&w, rover_idx, 2, 0);
    CHECK(smac_world_upgrade_cost(&w, rover->id, 2) == 10);
    rover->hp = 1;
    f->energy_credits = 10;
    CHECK(!smac_world_upgrade_unit(&w, rover->id, 2));
    CHECK(!f->energy_credits && rover->proto_id == 2 && rover->max_hp == 10 && rover->hp == 1);
    CHECK(smac_world_upgrade_cost(&w, rover->id, target) == 50);
    *rover = before_upgrade;
    place(&w, rover_idx, 2, 0);
    int32_t discounted = (full / 20) * 10;
    CHECK(smac_world_upgrade_cost(&w, rover->id, target) == discounted && discounted == 30);

    if (w.unit_cap - w.unit_count < 2) {
        size_t capacity = w.unit_count + 2;
        smac_sim_unit *expanded = realloc(w.units, capacity * sizeof *expanded);
        CHECK(expanded);
        w.units = expanded;
        w.unit_cap = capacity;
        rover = &w.units[rover_idx];
    }
    size_t carrier_idx = w.unit_count++;
    size_t passenger_idx = w.unit_count++;
    w.units[carrier_idx] = (smac_sim_unit){
        .id = w.next_unit_id++, .alive = 1, .faction_id = 1, .proto_id = carrier,
        .x = 2, .hp = 20, .max_hp = 20, .moves_thirds = 6, .max_moves_thirds = 6
    };
    w.units[passenger_idx] = *rover;
    w.units[passenger_idx].id = w.next_unit_id++;
    uint32_t carrier_id = w.units[carrier_idx].id;
    CHECK(w.protos[carrier].carry_capacity == 2 && w.protos[smaller].carry_capacity == 1);
    int32_t transport_cost = smac_world_upgrade_cost(&w, carrier_id, smaller);
    CHECK(transport_cost > 0);
    f->energy_credits = transport_cost;
    rover->transport_id = carrier_id;
    w.units[passenger_idx].transport_id = carrier_id;
    REJECT(w, smac_world_upgrade_unit(&w, carrier_id, smaller));
    w.units[passenger_idx].transport_id = 0;
    CHECK(!smac_world_upgrade_unit(&w, carrier_id, smaller) && !f->energy_credits);
    CHECK(w.units[carrier_idx].proto_id == smaller && rover->transport_id == carrier_id);
    rover->transport_id = 0;

    f->energy_credits = discounted * 2 - 1;
    CHECK(!smac_world_upgrade_proto(&w, 1, old, target));
    CHECK(rover->proto_id == target && w.units[passenger_idx].proto_id == old &&
          f->energy_credits == discounted - 1);
    ++f->energy_credits;
    CHECK(!smac_world_upgrade_proto(&w, 1, old, target));
    CHECK(w.units[passenger_idx].proto_id == target && !f->energy_credits);
    CHECK(!smac_world_set_base_prod(&w, 1, 0, old));
    CHECK(!smac_world_retire_proto(&w, 1, old));
    CHECK(!w.protos[old].active && (base->prod_is_facility || base->prod_id != old));

    base->facilities_mask[0] |= UINT64_C(1) << 1;
    w.protos[STANDARD_JET] = (smac_sim_proto){
        .active = 1, .chassis_id = JET, .weapon_id = 1, .armor_id = 1,
        .triad = 2, .speed = 2, .cost = 2, .offense = 1, .defense = 1,
        .preq_tech = SMAC_PREQ_NONE
    };
    w.protos[NANO_JET] = w.protos[STANDARD_JET];
    w.protos[NANO_JET].ability_flags = SMAC_ABIL_FUEL_NANOCELLS;
    w.protos[GRAVSHIP] = w.protos[STANDARD_JET];
    w.protos[GRAVSHIP].chassis_id = GRAV;
    uint32_t air_id;
    CHECK(!smac_sim_add_unit(&w, 1, NANO_JET, 6, 0, -1, &air_id));
    size_t air_idx;
    CHECK(!smac_sim_find_unit_index(&w, air_id, &air_idx));
    smac_sim_unit *air = &w.units[air_idx];
    air->air_turns_out = 2;
    CHECK(air->max_hp == 10 && air->hp == 10 && air->moves_thirds == 6);
    CHECK(smac_sim_air_max_range(&w, air) == 3);
    smac_sim_unit air_target = *air;
    air_target.proto_id = STANDARD_JET;
    CHECK(smac_sim_air_max_range(&w, &air_target) == 2);
    air_target.proto_id = GRAVSHIP;
    CHECK(smac_sim_air_max_range(&w, &air_target) == 0);
    int32_t jet_cost = smac_world_upgrade_cost(&w, air_id, STANDARD_JET);
    int32_t grav_cost = smac_world_upgrade_cost(&w, air_id, GRAVSHIP);
    CHECK(jet_cost > 0 && grav_cost > 0);
    f->energy_credits = jet_cost + grav_cost;
    REJECT(w, smac_world_upgrade_unit(&w, air_id, STANDARD_JET));
    CHECK(!smac_world_upgrade_unit(&w, air_id, GRAVSHIP));
    CHECK(air->proto_id == GRAVSHIP && air->air_turns_out == 0 && f->energy_credits == jet_cost);

    uint16_t garrison_proto;
    spec = (smac_proto_spec){.weapon_id = 3, .armor_id = 3, .reactor_id = 1,
                            .ability_flags = SMAC_ABIL_CLEAN_REACTOR | SMAC_ABIL_NON_LETHAL};
    CHECK(!smac_world_design_proto(&w, 1, &spec, &garrison_proto));
    smac_sim_mark_proto_tried(&w, 1, garrison_proto);
    rover = &w.units[rover_idx];
    place(&w, rover_idx, 4, 0);
    CHECK(rover->proto_id == target && rover->home_base_id == 0);
    uint8_t saved_econ = f->alloc_econ, saved_labs = f->alloc_labs, saved_psych = f->alloc_psych;
    uint8_t saved_difficulty = f->difficulty, saved_pop = w.bases[1].pop_size;
    smac_faction saved_faction_rules = workshop_factions[0];
    strcpy(workshop_factions[0].mods[0].kind, "SOCIAL");
    strcpy(workshop_factions[0].mods[0].value, "--SUPPORT");
    workshop_factions[0].mod_count = 1;
    f->alloc_econ = f->alloc_labs = 50;
    f->alloc_psych = 0;
    f->difficulty = 5;
    w.bases[1].pop_size = 4;
    smac_sim_recalc_faction_bases(&w, 1);
    int32_t home_minerals = base->minerals_net;
    int32_t garrison_drones = w.bases[1].drones;
    CHECK(garrison_drones == 2);
    int32_t garrison_cost = smac_world_upgrade_cost(&w, rover->id, garrison_proto);
    CHECK(garrison_cost > 0);
    f->energy_credits = garrison_cost;
    CHECK(!smac_world_upgrade_unit(&w, rover->id, garrison_proto));
    CHECK(rover->proto_id == garrison_proto && rover->home_base_id == 0);
    CHECK(base->minerals_net == home_minerals + 1);
    CHECK(w.bases[1].drones == garrison_drones - 1);
    workshop_factions[0] = saved_faction_rules;
    f->alloc_econ = saved_econ;
    f->alloc_labs = saved_labs;
    f->alloc_psych = saved_psych;
    f->difficulty = saved_difficulty;
    w.bases[1].pop_size = saved_pop;

    smac_sim_refresh_unit_tile_flag(&w, 0, 0);
    smac_sim_refresh_unit_tile_flag(&w, 2, 0);
    w.rules_fingerprint = smac_rules_fingerprint(&r);
    smac_sim_recalc_faction_bases(&w, 1);
    smac_sim_sync_active_seat(&w);
    smac_sim_refresh_unit_tile_flag(&w, 4, 0);
    smac_sim_refresh_unit_tile_flag(&w, 6, 0);
    check_round_trip(&w);
    smac_world_free(&w);
}

static void test_l3_abilities_and_v4_roundtrip(void)
{
    enum { SCOUT = 2, CARRIER = 4, JET, PROBE_WEAPON = 3 };
    static smac_rule_row ability_rows[51] = {
        [0] = {1, {1}, {3}}, [6] = {1, {1}, {100}},
        [50] = {.col_count = 1, .raw = {"CentPsi"}}
    };
    static smac_tech tech[] = {{.id = "CentPsi"}};
    static smac_facility projects[] = {
        {.name = "Xenoempathy Dome", .is_project = 1, .preq_idx = SMAC_PREQ_NONE},
        {.name = "Nano Factory", .is_project = 1, .preq_idx = SMAC_PREQ_NONE}
    };
    static smac_chassis frames[] = {{.speed = 1}, {.speed = 1, .triad = 2, .range = 2}};
    static smac_faction faction[] = {
        {.file_stem = "FAC1", .mods = {{"SOCIAL", "--SUPPORT"}, {"SOCIAL", "+POLICE"}},
         .mod_count = 2}
    };
    smac_weapon modules[PROBE_WEAPON + 1] = {0};
    memcpy(modules, weapons, sizeof weapons);
    modules[PROBE_WEAPON].mode = 11;
    smac_rules r = rules;
    r.rules = ability_rows; r.rule_count = COUNT(ability_rows);
    r.techs = tech; r.tech_count = COUNT(tech);
    r.facilities = projects; r.facility_count = COUNT(projects);
    r.chassis = frames; r.chassis_count = COUNT(frames);
    r.weapons = modules; r.weapon_count = COUNT(modules);
    r.factions = faction; r.faction_count = COUNT(faction);

    smac_world w = {0}, copy = {0};
    setup(&w);
    for (uint8_t fac = 3; fac < SMAC_SIM_MAX_FACTIONS; ++fac) w.factions[fac].active = 0;
    for (size_t i = 0; i < w.unit_count; ++i) smac_sim_kill_unit(&w, &w.units[i]);
    w.active_faction = 1;
    smac_sim_sync_active_seat(&w);
    w.factions[1].eliminated = 0;
    w.factions[2].eliminated = 0;
    w.victory_type = SMAC_VICTORY_NONE;
    w.victory_faction = 0;
    w.victory_turn = 0;
    w.victory_winners_mask = 0;
    w.rules = &r;
    smac_sim_proto *p = &w.protos[SCOUT];
    smac_sim_unit sample = {.proto_id = SCOUT, .faction_id = 1};
    const struct { uint32_t ability; uint8_t triad, speed, morale, mp; } movement[] = {
        {0, 0, 2, 5, 2}, {0, 0, 2, 6, 3},
        {SMAC_ABIL_ANTIGRAV, 0, 2, 0, 3}, {SMAC_ABIL_ANTIGRAV, 1, 2, 0, 3},
        {SMAC_ABIL_ANTIGRAV, 2, 2, 0, 4},
        {SMAC_ABIL_SLOW_UNIT, 0, 2, 0, 1}, {SMAC_ABIL_SLOW_UNIT, 0, 1, 0, 1}
    };
    for (size_t i = 0; i < COUNT(movement); ++i) {
        p->ability_flags = movement[i].ability;
        p->triad = movement[i].triad; p->speed = movement[i].speed;
        sample.morale = movement[i].morale;
        CHECK(smac_sim_unit_max_moves_thirds(&w, &sample) == 3 * movement[i].mp);
    }
    p->ability_flags = SMAC_ABIL_HIGH_MORALE;
    uint32_t scout, guard, carrier, passenger, jet;
    CHECK(!smac_sim_add_unit(&w, 1, SCOUT, 0, 0, -1, &scout));
    CHECK(!smac_sim_add_unit(&w, 2, SCOUT, 1, 1, -1, &guard));
    smac_sim_unit *u = w.units;
    CHECK(u[0].morale == 1);
    for (unsigned i = 0; i < 3; ++i) {
        p->ability_flags = i == 1 ? SMAC_ABIL_CLOAKING : 0;
        if (i == 2) { p->offense = 0; p->weapon_id = PROBE_WEAPON; }
        place(&w, 0, 0, 0);
        u[0].moves_thirds = u[0].max_moves_thirds;
        CHECK((smac_world_move_unit(&w, scout, SMAC_DIR_E, NULL) == 0) == (i != 0));
    }
    p->offense = 1; p->weapon_id = 1;
    CHECK(smac_world_disband_unit(&w, guard) != 0 && u[1].alive);
    smac_sim_kill_unit(&w, &u[1]);

    CHECK(!smac_sim_add_base(&w, 1, 0, 4, "Old Home", 1, NULL));
    CHECK(!smac_sim_add_base(&w, 1, 6, 4, "New Home", 4, NULL));
    w.factions[1].eliminated = 0;
    w.factions[2].eliminated = 0;
    w.active_faction = 1;
    smac_sim_sync_active_seat(&w);
    w.victory_type = SMAC_VICTORY_NONE;
    w.victory_faction = 0;
    w.victory_turn = 0;
    w.victory_winners_mask = 0;
    CHECK(!smac_sim_add_base(&w, 2, 11, 9, "Rival Home", 1, NULL));
    smac_sim_faction *f = &w.factions[1];
    smac_sim_base *b = w.bases;
    smac_sim_tile *dst = smac_world_tile_at(&w, 2, 0);
    const struct { uint32_t items, ability; uint8_t rocky, tech, project, cost; } terrain[] = {
        {0, 0, 2, 0, 0, 6}, {0, SMAC_ABIL_ANTIGRAV, 2, 0, 0, 3},
        {SMAC_ITEM_FUNGUS, 0, 0, 0, 0, 6}, {SMAC_ITEM_FUNGUS, 0, 0, 1, 0, 3},
        {SMAC_ITEM_FUNGUS, 0, 0, 0, 1, 1}
    };
    for (size_t i = 0; i < COUNT(terrain); ++i) {
        place(&w, 0, 0, 0);
        dst->items |= terrain[i].items; dst->rockiness = terrain[i].rocky;
        p->ability_flags = terrain[i].ability;
        f->tech_mask[0] = f->tech_count = terrain[i].tech;
        b[0].facilities_mask[0] = terrain[i].project;
        u[0].moves_thirds = u[0].max_moves_thirds = 6;
        CHECK(!smac_world_move_unit(&w, scout, SMAC_DIR_E, NULL));
        CHECK(u[0].moves_thirds == 6 - terrain[i].cost);
    }

    place(&w, 0, 6, 4);
    u[0].home_base_id = 0;
    f->difficulty = 5; f->alloc_psych = 0; f->alloc_econ = f->alloc_labs = 50;
    smac_sim_recalc_faction_bases(&w, 1);
    CHECK(b[1].drones == 2);
    p->ability_flags = SMAC_ABIL_NON_LETHAL;
    int32_t old_min = b[0].minerals_net, new_min = b[1].minerals_net;
    CHECK(!smac_world_set_home_base(&w, scout) && u[0].home_base_id == 1);
    CHECK(b[0].minerals_net == old_min + 1 && b[1].minerals_net == new_min - 1);
    CHECK(b[1].drones == 1);
    w.protos[CARRIER] = (smac_sim_proto){.active = 1, .triad = 1, .speed = 1,
        .plan = 7, .carry_capacity = 2, .ability_flags = SMAC_ABIL_REPAIR_BAY};
    CHECK(!smac_sim_add_unit(&w, 1, CARRIER, 6, 4, -1, &carrier));
    u = w.units;
    CHECK(!smac_world_board_transport(&w, scout, carrier));
    CHECK(b[1].drones == 3);
    CHECK(!smac_world_unload_transport(&w, carrier));
    CHECK(u[0].transport_id == 0 && b[1].drones == 1);
    smac_sim_proto saved_jet = w.protos[JET];
    w.protos[JET] = *p;
    w.protos[JET].ability_flags = 0;
    uint32_t normal_id;
    CHECK(!smac_sim_add_unit(&w, 1, JET, 6, 4, -1, &normal_id));
    u = w.units;
    size_t normal_idx;
    CHECK(!smac_sim_find_unit_index(&w, normal_id, &normal_idx));
    b[1].pop_size = 6;

    faction[0].mod_count = 1;
    CHECK(smac_world_faction_social(&w, 1, SMAC_SOCIO_POLICE) == 0);
    smac_sim_recalc_base(&w, 1);
    CHECK(b[1].drones == 3);
    u[0].proto_id = JET;
    u[normal_idx].proto_id = SCOUT;
    smac_sim_recalc_base(&w, 1);
    CHECK(b[1].drones == 3);

    faction[0].mod_count = 2;
    CHECK(smac_world_faction_social(&w, 1, SMAC_SOCIO_POLICE) == 1);
    u[0].proto_id = SCOUT;
    smac_sim_recalc_base(&w, 1);
    CHECK(b[1].drones == 1);
    CHECK(!smac_world_board_transport(&w, scout, carrier));
    CHECK(b[1].drones == 3);
    CHECK(!smac_world_unload_transport(&w, carrier));
    CHECK(b[1].drones == 1);

    smac_sim_kill_unit(&w, &w.units[normal_idx]);
    w.protos[JET] = saved_jet;
    b[1].pop_size = 4;
    CHECK(!smac_world_board_transport(&w, scout, carrier));
    CHECK(b[1].drones == 3);
    CHECK(!smac_sim_add_unit(&w, 1, SCOUT, 6, 4, -1, &passenger));
    u = w.units;
    CHECK(normal_idx == 2 && u[2].id == passenger);
    CHECK(!smac_world_board_transport(&w, passenger, carrier));
    smac_world_tile_at(&w, 8, 4)->altitude_level = 0;
    CHECK(!smac_world_move_unit(&w, carrier, SMAC_DIR_E, NULL));
    u[0].hp = 3; u[2].hp = 1; u[2].max_hp = 4;
    CHECK((u[0].state_flags & u[2].state_flags & SMAC_UNIT_FLAG_MOVED) != 0);
    b[1].pop_size = 1;
    smac_sim_auto_assign_workers(&w, 1);
    advance(&w, 2);
    CHECK(u[0].hp == 5 && u[2].hp == 2);
    CHECK(!smac_world_move_unit(&w, scout, SMAC_DIR_N, NULL));
    new_min = b[1].minerals_net;
    CHECK(!smac_world_disband_unit(&w, scout) && !u[0].alive);
    CHECK(b[1].minerals_net == new_min + 1);
    CHECK(!(smac_world_tile_at(&w, 8, 2)->items & SMAC_ITEM_UNIT));

    w.protos[JET] = (smac_sim_proto){.active = 1, .chassis_id = 1, .triad = 2, .speed = 1};
    CHECK(!smac_sim_add_unit(&w, 1, JET, 4, 8, -1, &jet) && u[0].id == jet);
    CHECK(smac_world_tile_at(&w, 4, 8)->owner != 1);
    b[0].facilities_mask[0] |= UINT64_C(2);
    u[0].hp = 1;
    advance(&w, 2);
    CHECK(u[0].alive && u[0].hp == u[0].max_hp && u[0].air_turns_out == 1);
    u[0].state_flags |= SMAC_UNIT_FLAG_DROPPED;
    smac_sim_mark_proto_tried(&w, 1, SCOUT);
    p->flags = SMAC_PROTO_FLAG_PROTOTYPED; p->obsolete_mask = 1u << 1;
    w.rules_fingerprint = smac_rules_fingerprint(&r);
    check_round_trip(&w);
    size_t len;
    uint8_t *data = round_trip(&w, &copy, &len);
    size_t proto = HEADER_BYTES + 40 * w.landmark_count + TILE_BYTES * w.tile_count +
                   SMAC_SIM_MAX_FACTIONS * FACTION_BYTES;
    size_t unit = proto + PROTO_BYTES * w.proto_count;
    const struct { size_t offset; uint8_t bytes[4]; size_t count; } invalid[] = {
        {proto + SCOUT * PROTO_BYTES + 54, {0x02}, 1},
        {unit + UNIT_STATE_FLAGS, {0x08}, 1},
        {unit + 2 * UNIT_BYTES + 27, {0xad, 0xde, 0, 0}, 4},
        {unit + 31, {2}, 1}
    };
    for (size_t i = 0; i < COUNT(invalid); ++i) {
        uint8_t saved[4], *field = data + invalid[i].offset;
        memcpy(saved, field, invalid[i].count);
        memcpy(field, invalid[i].bytes, invalid[i].count);
        rewrite_native_checksum(data, len);
        REJECT(copy, smac_world_load_native(data, len, &r, &copy));
        memcpy(field, saved, invalid[i].count);
    }
    free(data);
    smac_world_free(&copy);
    smac_world_free(&w);
}

static void test_l3_transport_air_drop_and_movement(void)
{
    enum { FOOT, HULL, JET, COPTER, GRAVSHIP, MISSILE, FRAME_COUNT };
    enum { INFANTRY, SHIP, CARRIER, NEEDLEJET, HELICOPTER, GRAV, ROCKET, GUARD, NANO };
    enum { PASSENGER, TRANSPORT, RESCUE, AIRCRAFT, ENEMY, BASE_JET, AIRBASE_JET,
           CARRIER_JET, EXTENDED_JET, ROTOR, GRAV_UNIT, PAYLOAD, STRANDED_MISSILE };
    static smac_rule_row rows[57] = {
        [0] = {1, {1}, {3}}, [4] = {1, {1}, {8}}, [28] = {1, {1}, {50}},
        [50] = {.col_count = 1, .raw = {"CentPsi"}},
        [56] = {.col_count = 1, .raw = {"Gravity"}}
    };
    static smac_tech techs[] = {{.id = "CentPsi"}, {.id = "Gravity"}};
    static smac_facility projects[] = {
        {.name = "Space Elevator", .is_project = 1, .preq_idx = SMAC_PREQ_NONE}
    };
    static smac_chassis frames[FRAME_COUNT] = {
        [FOOT] = {.speed = 4}, [HULL] = {.speed = 4, .triad = 1, .cargo = 2},
        [JET] = {.speed = 8, .triad = 2, .range = 2},
        [COPTER] = {.speed = 8, .triad = 2, .range = 1},
        [GRAVSHIP] = {.speed = 8, .triad = 2},
        [MISSILE] = {.speed = 8, .triad = 2, .missile = 1}
    };
    static smac_weapon modules[] = {{.offense = 99}, {.mode = 7}, {.offense = 12}};
    static smac_reactor reactors[] = {{.power = 1}, {.power = 4}};
    const smac_sim_proto prototypes[] = {
        [INFANTRY] = {.active = 1, .speed = 4, .offense = 99, .defense = 1},
        [SHIP] = {.active = 1, .chassis_id = HULL, .weapon_id = 1, .triad = 1,
                  .speed = 4, .plan = 7, .carry_capacity = 2},
        [CARRIER] = {.active = 1, .chassis_id = HULL, .weapon_id = 1, .triad = 1,
                     .speed = 4, .plan = 7, .carry_capacity = 3,
                     .ability_flags = SMAC_ABIL_CARRIER_DECK | SMAC_ABIL_HEAVY_TRANSPORT},
        [NEEDLEJET] = {.active = 1, .chassis_id = JET, .triad = 2,
                       .speed = 8, .offense = 99, .defense = 1},
        [HELICOPTER] = {.active = 1, .chassis_id = COPTER, .triad = 2, .speed = 8},
        [GRAV] = {.active = 1, .chassis_id = GRAVSHIP, .triad = 2, .speed = 8},
        [ROCKET] = {.active = 1, .chassis_id = MISSILE, .weapon_id = 2,
                    .triad = 2, .speed = 8, .offense = 12},
        [GUARD] = {.active = 1, .speed = 1, .offense = 1, .defense = 1},
        [NANO] = {.active = 1, .chassis_id = JET, .triad = 2, .speed = 8,
                  .ability_flags = SMAC_ABIL_FUEL_NANOCELLS}
    };
    smac_rules r = rules;
    r.rules = rows; r.rule_count = COUNT(rows);
    r.techs = techs; r.tech_count = COUNT(techs);
    r.facilities = projects; r.facility_count = COUNT(projects);
    r.chassis = frames; r.chassis_count = COUNT(frames);
    r.weapons = modules; r.weapon_count = COUNT(modules);
    r.reactors = reactors; r.reactor_count = COUNT(reactors);
    r.defense_count = 1;

    smac_world w = {0};
    setup(&w);
    for (uint8_t fac = 3; fac < SMAC_SIM_MAX_FACTIONS; ++fac)
        w.factions[fac].active = 0;
    w.rules = &r;
    w.active_faction = 1;
    /* Keep (20, 0) ten steps from (0, 0) even across the map seam. */
    w.axis_x = 48;
    w.axis_y = 10;
    w.tile_count = w.axis_x * w.axis_y / 2;
    smac_sim_tile *tiles = realloc(w.tiles, w.tile_count * sizeof *tiles);
    CHECK(tiles);
    w.tiles = tiles;
    for (size_t i = 0; i < w.tile_count; ++i)
        tiles[i] = (smac_sim_tile){.altitude_level = 3, .owner = -1};
    for (int16_t x = 2; x <= 10; x += 2)
        smac_world_tile_at(&w, x, 2)->altitude_level = 0;
    CHECK(w.proto_count >= COUNT(prototypes));
    memcpy(w.protos, prototypes, sizeof prototypes);
    w.bases = calloc(2, sizeof *w.bases);
    CHECK(w.bases);
    w.base_count = w.base_cap = 2;
    w.next_base_id = 3;
    w.bases[0] = (smac_sim_base){.id = 1, .alive = 1, .faction_id = 1,
                                 .pop_size = 1, .worked_mask = 1, .prod_id = INFANTRY};
    w.bases[1] = (smac_sim_base){.id = 2, .alive = 1, .faction_id = 2, .x = 16, .y = 4,
                                 .pop_size = 1, .worked_mask = 1, .prod_id = GUARD};
    smac_world_tile_at(&w, 0, 0)->items = SMAC_ITEM_BASE;
    smac_world_tile_at(&w, 0, 0)->owner = 1;
    smac_world_tile_at(&w, 16, 4)->items = SMAC_ITEM_BASE;
    smac_world_tile_at(&w, 16, 4)->owner = 2;
    smac_world_tile_at(&w, 0, 4)->items = SMAC_ITEM_AIRBASE;
    smac_world_tile_at(&w, 0, 4)->owner = 1;
    for (size_t i = 0; i < w.unit_count; ++i) {
        w.units[i] = (smac_sim_unit){.id = (uint32_t)i + 1, .faction_id = 1,
                                     .hp = 10, .max_hp = 10, .morale = 2,
                                     .moves_thirds = 12, .max_moves_thirds = 12,
                                     .home_base_id = -1};
    }
    smac_sim_unit *u = w.units;
    smac_sim_unit *passenger = &u[PASSENGER], *ship = &u[TRANSPORT];
    smac_sim_unit *carrier = &u[RESCUE], *air = &u[AIRCRAFT], *enemy = &u[ENEMY];
    passenger->alive = ship->alive = carrier->alive = air->alive = 1;
    ship->proto_id = SHIP;
    carrier->proto_id = CARRIER;
    air->proto_id = NEEDLEJET;
    place(&w, PASSENGER, 2, 0);
    place(&w, TRANSPORT, 2, 2);
    place(&w, RESCUE, 8, 2);
    place(&w, AIRCRAFT, 8, 2);
    CHECK(smac_sim_calc_proto_carry(&r, HULL, 1, 0, SMAC_ABIL_HEAVY_TRANSPORT) == 3);
    CHECK(smac_sim_transport_capacity(&w, ship) == 2);
    CHECK(smac_sim_transport_capacity(&w, carrier) == 3);
    CHECK(!smac_sim_transport_can_carry(&w, ship, air));
    CHECK(smac_sim_transport_can_carry(&w, carrier, air));
    CHECK(!smac_world_move_unit(&w, passenger->id, SMAC_DIR_S, NULL));
    CHECK(passenger->transport_id == ship->id && passenger->x == 2 && passenger->y == 2);
    CHECK(!smac_world_move_unit(&w, ship->id, SMAC_DIR_E, NULL));
    CHECK(ship->x == 4 && passenger->x == ship->x && passenger->y == ship->y);
    passenger->moves_thirds = passenger->max_moves_thirds;
    CHECK(!smac_world_move_unit(&w, passenger->id, SMAC_DIR_N, NULL));
    CHECK(!passenger->transport_id && passenger->x == 4 && passenger->y == 0);

    place(&w, PASSENGER, 4, 2);
    CHECK(!smac_world_board_transport(&w, passenger->id, ship->id));
    enemy->alive = 1;
    enemy->faction_id = 2;
    enemy->proto_id = GUARD;
    enemy->hp = 1;
    place(&w, ENEMY, 4, 0);
    passenger->moves_thirds = passenger->max_moves_thirds;
    CHECK(smac_world_move_unit(&w, passenger->id, SMAC_DIR_N, NULL) != 0);
    CHECK(passenger->transport_id == ship->id && enemy->alive);
    w.protos[INFANTRY].ability_flags = SMAC_ABIL_AMPHIBIOUS;
    smac_combat_result combat = {0};
    CHECK(!smac_world_move_unit(&w, passenger->id, SMAC_DIR_N, &combat));
    CHECK(combat.happened && combat.attacker_won && !enemy->alive);
    CHECK(!passenger->transport_id && passenger->y == 0);

    /* Launch once into empty ocean and again directly into combat. */
    CHECK(!smac_world_board_transport(&w, air->id, carrier->id));
    air->moves_thirds = air->max_moves_thirds;
    CHECK(!smac_world_move_unit(&w, air->id, SMAC_DIR_E, NULL));
    CHECK(air->x == 10 && air->y == 2 && !air->transport_id);
    place(&w, AIRCRAFT, 8, 2);
    CHECK(!smac_world_board_transport(&w, air->id, carrier->id));
    air->moves_thirds = air->max_moves_thirds;
    enemy->alive = 1;
    enemy->hp = 1;
    enemy->proto_id = SHIP;
    place(&w, ENEMY, 10, 2);
    CHECK(!smac_world_move_unit(&w, air->id, SMAC_DIR_E, &combat));
    CHECK(combat.happened && combat.attacker_won && !air->transport_id);
    smac_sim_kill_unit(&w, air);

    /* Unload at a port, then exercise each outcome when a transport is lost. */
    place(&w, TRANSPORT, 0, 0);
    place(&w, PASSENGER, 0, 0);
    passenger->moves_thirds = passenger->max_moves_thirds;
    CHECK(!smac_world_board_transport(&w, passenger->id, ship->id));
    CHECK(!smac_world_unload_transport(&w, ship->id));
    CHECK(passenger->alive && !passenger->transport_id && passenger->x == 0 && passenger->y == 0);
    const int16_t loss_sites[][2] = {{4, 2}, {0, 0}, {0, 4}, {8, 2}};
    for (size_t i = 0; i < COUNT(loss_sites); ++i) {
        ship->alive = passenger->alive = 1;
        passenger->moves_thirds = passenger->max_moves_thirds;
        place(&w, TRANSPORT, loss_sites[i][0], loss_sites[i][1]);
        place(&w, PASSENGER, ship->x, ship->y);
        CHECK(!smac_world_board_transport(&w, passenger->id, ship->id));
        smac_sim_kill_unit(&w, ship);
        CHECK(!ship->alive && passenger->alive == (i != 0));
        if (passenger->alive)
            CHECK(passenger->transport_id == (i == 3 ? carrier->id : 0));
    }
    smac_sim_kill_unit(&w, passenger);

    /* Run the endurance cases in parallel over the same faction turns. */
    const uint16_t flight_protos[] = {
        NEEDLEJET, NEEDLEJET, NEEDLEJET, NANO, HELICOPTER, GRAV, ROCKET, ROCKET
    };
    const int16_t flight_sites[][2] = {
        {0, 0}, {0, 4}, {8, 2}, {4, 2}, {6, 2}, {10, 2}, {12, 0}, {2, 2}
    };
    for (size_t i = 0; i < COUNT(flight_protos); ++i) {
        size_t index = BASE_JET + i;
        u[index].alive = 1;
        u[index].proto_id = flight_protos[i];
        place(&w, index, flight_sites[i][0], flight_sites[i][1]);
    }
    u[BASE_JET].air_turns_out = u[AIRBASE_JET].air_turns_out = u[CARRIER_JET].air_turns_out = 1;
    CHECK(!smac_world_board_transport(&w, u[CARRIER_JET].id, carrier->id));
    CHECK(smac_sim_air_max_range(&w, &u[BASE_JET]) == 2);
    CHECK(smac_sim_air_max_range(&w, &u[EXTENDED_JET]) == 3);
    enemy->proto_id = GUARD;
    enemy->alive = 1;
    enemy->hp = 1;
    place(&w, ENEMY, 14, 0);
    CHECK(!smac_world_move_unit(&w, u[PAYLOAD].id, SMAC_DIR_E, &combat));
    CHECK(combat.happened && combat.attacker_won && !u[PAYLOAD].alive);
    advance(&w, 2);
    for (size_t i = BASE_JET; i <= CARRIER_JET; ++i)
        CHECK(u[i].alive && u[i].air_turns_out == 0);
    CHECK(u[EXTENDED_JET].alive && u[EXTENDED_JET].air_turns_out == 1);
    CHECK(u[ROTOR].alive && u[ROTOR].hp == 7 && !u[STRANDED_MISSILE].alive);
    CHECK(u[GRAV_UNIT].alive && u[GRAV_UNIT].air_turns_out == 0);
    CHECK(!smac_world_move_unit(&w, u[BASE_JET].id, SMAC_DIR_E, NULL));
    advance(&w, 2);
    CHECK(u[BASE_JET].alive && u[BASE_JET].air_turns_out == 1);
    CHECK(u[EXTENDED_JET].alive && u[EXTENDED_JET].air_turns_out == 2);
    CHECK(u[ROTOR].alive && u[ROTOR].hp == 4);
    CHECK(u[GRAV_UNIT].alive && u[GRAV_UNIT].air_turns_out == 0);
    advance(&w, 2);
    CHECK(!u[BASE_JET].alive && !u[EXTENDED_JET].alive);
    CHECK(u[ROTOR].alive && u[ROTOR].hp == 1);
    CHECK(u[GRAV_UNIT].alive && u[GRAV_UNIT].air_turns_out == 0);
    advance(&w, 2);
    CHECK(!u[ROTOR].alive && u[GRAV_UNIT].alive && u[GRAV_UNIT].air_turns_out == 0);

    passenger->alive = 1;
    passenger->transport_id = 0;
    passenger->state_flags = 0;
    passenger->moves_thirds = passenger->max_moves_thirds;
    place(&w, PASSENGER, 0, 0);
    CHECK(!smac_world_can_airdrop(&w, passenger->id, 4, 0));
    w.protos[INFANTRY].ability_flags = SMAC_ABIL_DROP_PODS;
    CHECK(smac_world_can_airdrop(&w, passenger->id, 4, 0));
    passenger->state_flags = SMAC_UNIT_FLAG_MOVED;
    CHECK(!smac_world_can_airdrop(&w, passenger->id, 4, 0));
    passenger->state_flags = SMAC_UNIT_FLAG_DROPPED;
    CHECK(!smac_world_can_airdrop(&w, passenger->id, 4, 0));
    passenger->state_flags = 0;
    --passenger->moves_thirds;
    CHECK(!smac_world_can_airdrop(&w, passenger->id, 4, 0));
    ++passenger->moves_thirds;
    place(&w, PASSENGER, 2, 0);
    CHECK(!smac_world_can_airdrop(&w, passenger->id, 4, 0));
    place(&w, PASSENGER, 0, 4);
    CHECK(smac_world_can_airdrop(&w, passenger->id, 4, 0));
    smac_world_tile_at(&w, 0, 4)->owner = 2;
    CHECK(!smac_world_can_airdrop(&w, passenger->id, 4, 0));
    smac_world_tile_at(&w, 0, 4)->owner = 1;
    place(&w, PASSENGER, 0, 0);

    CHECK(smac_sim_distance(&w, 0, 0, 20, 0) == 10);
    CHECK(!smac_world_can_airdrop(&w, passenger->id, 20, 0));
    w.factions[1].tech_mask[0] |= UINT64_C(1) << 1;
    CHECK(smac_world_can_airdrop(&w, passenger->id, 20, 0));
    w.factions[1].tech_mask[0] &= ~(UINT64_C(1) << 1);
    CHECK(!smac_world_can_airdrop(&w, passenger->id, 20, 0));
    w.bases[0].facilities_mask[0] |= UINT64_C(1);
    CHECK(smac_world_can_airdrop(&w, passenger->id, 20, 0));

    enemy->alive = 1;
    enemy->proto_id = NEEDLEJET;
    place(&w, ENEMY, 16, 4);
    CHECK(smac_world_can_airdrop(&w, passenger->id, 12, 4));
    w.protos[NEEDLEJET].ability_flags = SMAC_ABIL_AIR_SUPERIORITY;
    CHECK(!smac_world_can_airdrop(&w, passenger->id, 12, 4));
    CHECK(smac_world_can_airdrop(&w, passenger->id, 10, 4));
    smac_sim_kill_unit(&w, enemy);

    const struct {
        int16_t x, y, max_hp, damage;
        uint8_t reactor_id;
        int8_t owner;
    } landings[] = {
        {4, 0, 10, 2, 0, -1}, {4, 0, 40, 10, 1, -1},
        {4, 0, 10, 2, 0, 2}, {0, 0, 10, 0, 0, 1}, {0, 4, 10, 0, 0, 1}
    };
    for (size_t i = 0; i < COUNT(landings); ++i) {
        place(&w, PASSENGER, 0, landings[i].y == 0 && landings[i].x == 0 ? 4 : 0);
        passenger->state_flags = 0;
        passenger->moves_thirds = passenger->max_moves_thirds;
        passenger->max_hp = passenger->hp = landings[i].max_hp;
        w.protos[INFANTRY].reactor_id = landings[i].reactor_id;
        smac_world_tile_at(&w, landings[i].x, landings[i].y)->owner = landings[i].owner;
        CHECK(!smac_world_airdrop_unit(&w, passenger->id, landings[i].x, landings[i].y));
        CHECK(passenger->hp == passenger->max_hp - landings[i].damage);
        CHECK(passenger->x == landings[i].x && passenger->y == landings[i].y);
        CHECK(passenger->moves_thirds == passenger->max_moves_thirds);
        CHECK(passenger->state_flags & SMAC_UNIT_FLAG_DROPPED);
    }
    CHECK(!smac_world_can_airdrop(&w, passenger->id, 4, 0));
    CHECK(smac_world_airdrop_unit(&w, passenger->id, 4, 0) != 0);
    CHECK(!smac_world_move_unit(&w, passenger->id, SMAC_DIR_E, NULL));
    enemy->alive = 1;
    enemy->proto_id = GUARD;
    enemy->hp = 1;
    place(&w, ENEMY, 4, 4);
    passenger->morale = 4;
    smac_sim_unit dropped = *passenger, defender = *enemy;
    smac_rng before_attack = w.rng;
    CHECK(!smac_world_move_unit(&w, passenger->id, SMAC_DIR_E, &combat));
    CHECK(combat.happened);
    uint32_t penalized_strength = combat.attacker_strength;
    *passenger = dropped;
    *enemy = defender;
    w.rng = before_attack;
    passenger->state_flags &= (uint8_t)~SMAC_UNIT_FLAG_DROPPED;
    smac_sim_refresh_unit_tile_flag(&w, passenger->x, passenger->y);
    smac_sim_refresh_unit_tile_flag(&w, enemy->x, enemy->y);
    CHECK(!smac_world_move_unit(&w, passenger->id, SMAC_DIR_E, &combat));
    /* Open ground gives 12375 before the drop penalty and morale multiplier. */
    CHECK(combat.happened && combat.attacker_strength == 12375 * 1250 / 1000);
    CHECK(penalized_strength == (12375 * 50 / 100) * 1250 / 1000);

    smac_world_free(&w);
    test_l3_abilities_and_v4_roundtrip();
}

static void test_l3_combat_modifiers_morale_and_psi(void)
{
    enum {
        PERIMETER, CITIZENS, NAVAL_YARD, MARITIME, AEROSPACE, TACHYON, CRECHE,
        DREAM_TWISTER, NEURAL_AMPLIFIER, COMMAND_CENTER, BIOENHANCEMENT,
        COMMAND_NEXUS, CYBORG_FACTORY, BIOLOGY_LAB, CENTAURI_PRESERVE,
        TEMPLE_OF_PLANET, PHOLUS_MUTAGEN
    };
#define FACILITY_BIT(id) (UINT64_C(1) << (id))
    static smac_facility combat_facilities[] = {
        [PERIMETER] = {.name = "Perimeter Defense"},
        [CITIZENS] = {.name = "Citizens' Defense Force", .is_project = 1},
        [NAVAL_YARD] = {.name = "Naval Yard"},
        [MARITIME] = {.name = "Maritime Control Center", .is_project = 1},
        [AEROSPACE] = {.name = "Aerospace Complex"},
        [TACHYON] = {.name = "Tachyon Field"},
        [CRECHE] = {.name = "Children's Creche"},
        [DREAM_TWISTER] = {.name = "Dream Twister", .is_project = 1},
        [NEURAL_AMPLIFIER] = {.name = "Neural Amplifier", .is_project = 1},
        [COMMAND_CENTER] = {.name = "Command Center"},
        [BIOENHANCEMENT] = {.name = "Bioenhancement Center"},
        [COMMAND_NEXUS] = {.name = "Command Nexus", .is_project = 1},
        [CYBORG_FACTORY] = {.name = "Cyborg Factory", .is_project = 1},
        [BIOLOGY_LAB] = {.name = "Biology Lab"},
        [CENTAURI_PRESERVE] = {.name = "Centauri Preserve"},
        [TEMPLE_OF_PLANET] = {.name = "Temple of Planet"},
        [PHOLUS_MUTAGEN] = {.name = "Pholus Mutagen", .is_project = 1}
    };
    smac_rule_row combat_rows[42] = {
        [17] = {2, {1, 1}, {3, 2}, {{0}}},
        [21] = {1, {1}, {25}, {{0}}}, [27] = {1, {1}, {25}, {{0}}},
        [38] = {1, {1}, {100}, {{0}}}, [41] = {1, {1}, {10}, {{0}}}
    };
    smac_faction combat_factions[] = {{.file_stem = "ATT"}, {.file_stem = "DEF"}};
    smac_rules combat_rules = rules;
    combat_rules.rules = combat_rows;
    combat_rules.rule_count = COUNT(combat_rows);
    combat_rules.facilities = combat_facilities;
    combat_rules.facility_count = COUNT(combat_facilities);
    combat_rules.factions = combat_factions;
    combat_rules.faction_count = COUNT(combat_factions);

    smac_sim_tile tiles[60] = {0};
    smac_sim_proto protos[2];
    smac_sim_unit combat_units[] = {
        {.id = 1, .alive = 1, .faction_id = 1, .morale = 2, .x = 0, .y = 4,
         .hp = 10, .max_hp = 10, .moves_thirds = 3, .max_moves_thirds = 3, .home_base_id = -1},
        {.id = 2, .alive = 1, .faction_id = 2, .morale = 2, .proto_id = 1, .x = 2, .y = 4,
         .hp = 1, .max_hp = 10, .home_base_id = -1}
    };
    smac_sim_base bases[] = {
        {.id = 1, .faction_id = 2, .x = 2, .y = 4},
        {.id = 2, .alive = 1, .faction_id = 2, .x = 8, .y = 8},
        {.id = 3, .alive = 1, .faction_id = 1, .x = 6, .y = 8}
    };
    smac_world w = {
        .rules = &combat_rules, .active_faction = 1, .axis_x = 12, .axis_y = 10,
        .tiles = tiles, .tile_count = COUNT(tiles), .protos = protos, .proto_count = COUNT(protos),
        .units = combat_units, .unit_count = COUNT(combat_units),
        .bases = bases, .base_count = COUNT(bases),
        .factions = {[1] = {.active = 1, .file_stem = "ATT"},
                     [2] = {.active = 1, .file_stem = "DEF"}}
    };
    smac_sim_tile *src = smac_world_tile_at(&w, 0, 4), *dst = smac_world_tile_at(&w, 2, 4);
    *src = (smac_sim_tile){.altitude_level = 4, .items = SMAC_ITEM_UNIT};
    smac_rng_seed(&w.rng, seed);

    static const struct {
        uint32_t attack, defense, items, att_ability, def_ability;
        uint64_t facility, def_project, att_project;
        uint8_t att_triad, def_triad, fast, noncombat, psi, native;
        smac_faction_mod att_mod, def_mod;
    } odds[] = {
        {.attack = 400, .defense = 400},
        {.attack = 500, .defense = 500, .items = SMAC_ITEM_BASE},
        {.attack = 500, .defense = 800, .items = SMAC_ITEM_BASE,
         .facility = FACILITY_BIT(PERIMETER)},
        {.attack = 500, .defense = 800, .items = SMAC_ITEM_BASE,
         .def_project = FACILITY_BIT(CITIZENS)},
        {.attack = 1000, .defense = 500, .items = SMAC_ITEM_BASE, .def_triad = 1},
        {.attack = 1000, .defense = 800, .items = SMAC_ITEM_BASE, .def_triad = 1,
         .facility = FACILITY_BIT(NAVAL_YARD)},
        {.attack = 1000, .defense = 800, .items = SMAC_ITEM_BASE, .def_triad = 1,
         .def_project = FACILITY_BIT(MARITIME)},
        {.attack = 500, .defense = 800, .items = SMAC_ITEM_BASE, .def_triad = 2,
         .facility = FACILITY_BIT(AEROSPACE)},
        {.attack = 500, .defense = 1200, .items = SMAC_ITEM_BASE,
         .facility = FACILITY_BIT(PERIMETER) | FACILITY_BIT(TACHYON)},
        /* Blink removes facility/project multipliers and leaves rules 21, 27 and 38 active. */
        {.attack = 500, .defense = 500, .items = SMAC_ITEM_BASE, .att_ability = SMAC_ABIL_BLINK,
         .facility = FACILITY_BIT(PERIMETER) | FACILITY_BIT(TACHYON),
         .def_project = FACILITY_BIT(CITIZENS)},
        {.attack = 1000, .defense = 500, .items = SMAC_ITEM_BASE, .att_ability = SMAC_ABIL_BLINK,
         .def_triad = 1, .facility = FACILITY_BIT(NAVAL_YARD) | FACILITY_BIT(TACHYON),
         .def_project = FACILITY_BIT(MARITIME)},
        {.attack = 500, .defense = 500, .items = SMAC_ITEM_BASE, .att_ability = SMAC_ABIL_BLINK,
         .def_triad = 2, .facility = FACILITY_BIT(AEROSPACE) | FACILITY_BIT(TACHYON)},
        {.attack = 500, .defense = 562, .items = SMAC_ITEM_BASE, .facility = FACILITY_BIT(CRECHE)},
        {.attack = 400, .defense = 600, .items = SMAC_ITEM_FOREST},
        {.attack = 400, .defense = 800, .att_triad = 2, .def_ability = SMAC_ABIL_AAA},
        {.attack = 400, .defense = 400, .att_triad = 2, .def_ability = SMAC_ABIL_AAA,
         .att_ability = SMAC_ABIL_DISSOCIATIVE},
        {.attack = 500, .defense = 600, .fast = 1, .def_ability = SMAC_ABIL_COMM_JAMMER},
        {.attack = 500, .defense = 400, .fast = 1, .def_ability = SMAC_ABIL_COMM_JAMMER,
         .att_ability = SMAC_ABIL_DISSOCIATIVE},
        {.attack = 800, .defense = 600, .att_triad = 2, .def_triad = 2,
         .att_ability = SMAC_ABIL_AIR_SUPERIORITY},
        {.attack = 200, .defense = 400, .att_triad = 2, .att_ability = SMAC_ABIL_AIR_SUPERIORITY},
        {.attack = 200, .defense = 400, .att_triad = 2, .att_ability = SMAC_ABIL_AIR_SUPERIORITY,
         .def_triad = 1},
        {.def_triad = 2}, /* Aircraft in the open require Air Superiority. */
        {.attack = 400, .defense = 400, .def_triad = 2, .items = SMAC_ITEM_AIRBASE},
        {.attack = 400, .defense = 200, .noncombat = 1},
        {.attack = 400, .defense = 300, .att_ability = SMAC_ABIL_SOPORIFIC},
        {.attack = 500, .defense = 400, .att_mod = {"FANATIC", ""}},
        {.attack = 500, .defense = 400, .att_mod = {"OFFENSE", "125"}},
        {.attack = 400, .defense = 500, .def_mod = {"DEFENSE", "125"}},
        {.attack = 300, .defense = 200, .psi = 1},
        {.attack = 360, .defense = 200, .psi = 1, .att_mod = {"SOCIAL", "++PLANET"}},
        {.attack = 300, .defense = 300, .psi = 1, .native = 1, .items = SMAC_ITEM_FUNGUS},
        {.attack = 300, .defense = 240, .psi = 1, .items = SMAC_ITEM_FUNGUS,
         .def_mod = {"SOCIAL", "++PLANET"}},
        {.attack = 300, .defense = 200, .psi = 1, .native = 1, .att_ability = SMAC_ABIL_SOPORIFIC},
        {.attack = 450, .defense = 200, .psi = 1, .att_ability = SMAC_ABIL_EMPATH},
        {.attack = 300, .defense = 200, .psi = 1, .att_ability = SMAC_ABIL_EMPATH,
         .def_ability = SMAC_ABIL_DISSOCIATIVE},
        {.attack = 300, .defense = 300, .psi = 1, .def_ability = SMAC_ABIL_TRANCE},
        {.attack = 300, .defense = 200, .psi = 1, .def_ability = SMAC_ABIL_TRANCE,
         .att_ability = SMAC_ABIL_DISSOCIATIVE},
        {.attack = 450, .defense = 200, .psi = 1, .att_project = FACILITY_BIT(DREAM_TWISTER)},
        {.attack = 300, .defense = 300, .psi = 1, .def_project = FACILITY_BIT(NEURAL_AMPLIFIER)},
        {.attack = 300, .defense = 250, .psi = 1, .items = SMAC_ITEM_SENSOR},
        {.attack = 400, .defense = 400, .att_ability = SMAC_ABIL_NERVE_GAS}
    };
    smac_combat_result combat;
    for (size_t i = 0; i < COUNT(odds); ++i) {
        protos[0] = (smac_sim_proto){.active = 1, .offense = 4, .triad = odds[i].att_triad,
            .speed = odds[i].fast ? 2 : 1, .ability_flags = odds[i].att_ability,
            .is_psi_weapon = odds[i].psi};
        protos[1] = (smac_sim_proto){.active = 1, .defense = 4, .triad = odds[i].def_triad,
            .speed = 1, .offense = odds[i].noncombat ? 0 : 6, .ability_flags = odds[i].def_ability,
            .is_psi_weapon = odds[i].native};
        combat_units[1].faction_id = odds[i].native ? 0 : 2;
        *dst = (smac_sim_tile){.items = SMAC_ITEM_UNIT | odds[i].items, .owner = 2,
            .altitude_level = odds[i].def_triad == 1 && !(odds[i].items & SMAC_ITEM_BASE) ? 0 : 4};
        bases[0].alive = (odds[i].items & SMAC_ITEM_BASE) != 0;
        bases[0].facilities_mask[0] = odds[i].facility;
        bases[1].facilities_mask[0] = odds[i].def_project;
        bases[2].facilities_mask[0] = odds[i].att_project;
        combat_factions[0].mods[0] = odds[i].att_mod;
        combat_factions[1].mods[0] = odds[i].def_mod;
        combat_factions[0].mod_count = combat_factions[1].mod_count = 1;
        uint64_t before = smac_world_hash(&w);
        smac_rng rng_before = w.rng;
        int rc = smac_world_combat_odds(&w, combat_units[0].id, 2, 4, 0, &combat);
        if (odds[i].attack && (rc || combat.attacker_strength != odds[i].attack ||
                              combat.defender_strength != odds[i].defense))
            fprintf(stderr, "combat odds case %zu\n", i);
        if (odds[i].attack) {
            CHECK(!rc && combat.attacker_strength == odds[i].attack &&
                  combat.defender_strength == odds[i].defense);
        } else {
            CHECK(rc != 0);
        }
        CHECK(smac_world_hash(&w) == before && !memcmp(w.rng.s, rng_before.s, sizeof w.rng.s));
    }

    static const struct {
        uint8_t morale, triad, psi;
        uint64_t facility, project;
        smac_faction_mod social;
    } production[] = {
        {.morale = 2},
        {.morale = 4, .facility = FACILITY_BIT(COMMAND_CENTER)},
        {.morale = 4, .triad = 1, .facility = FACILITY_BIT(NAVAL_YARD)},
        {.morale = 4, .triad = 2, .facility = FACILITY_BIT(AEROSPACE)},
        {.morale = 4, .facility = FACILITY_BIT(BIOENHANCEMENT)},
        {.morale = 4, .project = FACILITY_BIT(COMMAND_NEXUS)},
        {.morale = 4, .triad = 1, .project = FACILITY_BIT(MARITIME)},
        {.morale = 4, .project = FACILITY_BIT(CYBORG_FACTORY)},
        {.morale = 3, .psi = 1, .facility = FACILITY_BIT(BIOLOGY_LAB)},
        {.morale = 3, .psi = 1, .facility = FACILITY_BIT(CENTAURI_PRESERVE)},
        {.morale = 3, .psi = 1, .facility = FACILITY_BIT(TEMPLE_OF_PLANET)},
        /* Pholus gives one breeding level and one PLANET level. */
        {.morale = 4, .psi = 1, .project = FACILITY_BIT(PHOLUS_MUTAGEN)},
        {.morale = 3, .psi = 1, .social = {"SOCIAL", "+PLANET"}},
        {.morale = 1, .social = {"SOCIAL", "--MORALE"}},
        {.morale = 3, .facility = FACILITY_BIT(COMMAND_CENTER) | FACILITY_BIT(BIOENHANCEMENT),
         .social = {"SOCIAL", "--MORALE"}}
    };
    bases[0].alive = 1;
    bases[0].faction_id = 1;
    for (size_t i = 0; i < COUNT(production); ++i) {
        smac_sim_unit produced = combat_units[0];
        protos[0].triad = production[i].triad;
        protos[0].is_psi_weapon = production[i].psi;
        bases[0].facilities_mask[0] = production[i].facility;
        bases[2].facilities_mask[0] = production[i].project;
        combat_factions[0].mods[0] = production[i].social;
        smac_sim_apply_base_morale(&w, &bases[0], &produced);
        CHECK(produced.morale == production[i].morale);
    }
#undef FACILITY_BIT

    combat_factions[0].mod_count = combat_factions[1].mod_count = 0;
    bases[0].alive = 0;
    bases[0].facilities_mask[0] = bases[2].facilities_mask[0] = 0;
    protos[0].ability_flags = 0;
    REJECT(w, smac_world_attack_unit(&w, 1, SMAC_DIR_E, 1, &combat));
    protos[0].ability_flags = SMAC_ABIL_NERVE_GAS;
    combat_units[1].faction_id = 0;
    CHECK(smac_world_combat_odds(&w, 1, 2, 4, 1, &combat) != 0);
    REJECT(w, smac_world_attack_unit(&w, 1, SMAC_DIR_E, 1, &combat));
    combat_units[1].faction_id = 2;
    protos[0].triad = 0;
    protos[0].ability_flags = SMAC_ABIL_HEAVY_ARTILLERY;
    CHECK(smac_world_combat_odds(&w, 1, 2, 4, 0, &combat) != 0);
    protos[0].ability_flags = SMAC_ABIL_NERVE_GAS;

    const smac_sim_unit attacker = combat_units[0], defender = combat_units[1];
    for (int gas = 0; gas <= 1; ++gas) {
        combat_units[0] = attacker;
        combat_units[1] = defender;
        src->items = dst->items = SMAC_ITEM_UNIT;
        /* Seed 1 wins the first round and rolls zero for promotion at morale 2. */
        smac_rng_seed(&w.rng, 1);
        CHECK(!smac_world_attack_unit(&w, 1, SMAC_DIR_E, gas, &combat));
        CHECK(combat.happened && combat.attacker_won && combat.rounds == 1 &&
              combat.attacker_strength == (gas ? 600u : 400u) && combat.defender_strength == 400);
        CHECK(combat.promoted == 1 && combat_units[0].morale == 3);
    }
}

static void test_l3_artillery_capture_withdrawal_and_busters(void)
{
    enum { BOMBARD, DUEL, AIR_BOMBARD, AIR_STACK, WITHDRAW, COLLATERAL,
           ARTIFACT, PEARLS, NATIVE, MARINE, CAPTURE, BUSTER };
    enum { DUEL_OFFENSE = 3, DUEL_DEFENSE, WITHDRAW_CARGO, MARINE_WAVE };
    static const struct {
        int action, variant;
        uint32_t shelter;
        int hp, strength;
    } cases[] = {
        {BOMBARD, 0, SMAC_ITEM_BASE, 5, 100000}, {BOMBARD, 0, SMAC_ITEM_BUNKER, 5, 100000},
        {BOMBARD, 0, 0, 1, 100000}, {BOMBARD, 1, 0, 1, 150000}, /* Two levels uphill. */
        {BOMBARD, 2, 0, 0, 150000}, {DUEL, 0, 0, 0, 100000}, {DUEL, 2, 0, 0, 150000},
        {DUEL, DUEL_OFFENSE, 0, 0, 100000}, {DUEL, DUEL_DEFENSE, 0, 0, 100000},
        {AIR_BOMBARD, 0, 0, 0, 0}, {AIR_BOMBARD, 2, 0, 0, 0},
        {AIR_BOMBARD, 0, SMAC_ITEM_AIRBASE, 0, 0}, {AIR_BOMBARD, 0, SMAC_ITEM_BASE, 0, 0},
        {AIR_STACK, 0, 0, 0, 0},
        {WITHDRAW, 0, 0, 5, 0}, {WITHDRAW, 1, 0, 0, 0},
        {WITHDRAW, WITHDRAW_CARGO, 0, 0, 0},
        {COLLATERAL, 0, 0, 9, 0}, {COLLATERAL, 0, SMAC_ITEM_BASE, 10, 0},
        {COLLATERAL, 0, SMAC_ITEM_BUNKER, 10, 0},
        {ARTIFACT, 0, 0, 1, 0}, {PEARLS, 0, 0, 0, 0}, {NATIVE, 0, 0, 10, 0},
        {MARINE, 2, 0, 2, 0}, {MARINE, MARINE_WAVE, 0, 0, 0},
        {CAPTURE, 0, SMAC_ITEM_BASE, 3, 0},
        {CAPTURE, 1, SMAC_ITEM_BASE, 2, 0}, {BUSTER, 0, SMAC_ITEM_BASE, 0, 0},
        {BUSTER, 1, SMAC_ITEM_BASE, 0, 0}
    };
    static smac_rule_row combat_rows[65] = {
        [0] = {1, {1}, {3}, {{0}}}, [2] = {2, {1, 1}, {3, 2}, {{0}}},
        [3] = {1, {1}, {2}, {{0}}}, [30] = {1, {1}, {50}, {{0}}},
        [31] = {1, {1}, {25}, {{0}}}, [62] = {1, {1}, {50}, {{0}}},
        [63] = {1, {1}, {99}, {{0}}}, [64] = {1, {1}, {100}, {{0}}}
    };
    static smac_chassis frames[] = {{.speed = 1}, {.speed = 2, .triad = 2, .missile = 1}};
    static smac_facility defense_pod[] = {{.name = "Headquarters"}, {.name = "Orbital Defense Pod"}};
    smac_faction combat_factions[] = {{.file_stem = "FAC1", .mods = {{"SOCIAL", "++PLANET"}}},
                                     {.file_stem = "FAC2", .mods = {
                                         {"OFFENSE", "125"}, {"FANATIC", "0"}, {"DEFENSE", "125"}}}};
    smac_rules r = rules;
    r.rules = combat_rows; r.rule_count = COUNT(combat_rows);
    r.chassis = frames; r.chassis_count = COUNT(frames);
    r.facilities = defense_pod; r.facility_count = COUNT(defense_pod);
    r.factions = combat_factions; r.faction_count = COUNT(combat_factions);

    for (size_t i = 0; i < COUNT(cases); ++i) {
        int action = cases[i].action, variant = cases[i].variant;
        int sea = variant == 2;
        int stacked = action == BOMBARD || action == COLLATERAL ||
                      action == MARINE || action == AIR_STACK ||
                      (action == WITHDRAW && variant == WITHDRAW_CARGO);
        int16_t rain_x = (int16_t)(6 + 2 * variant), safe_y = (int16_t)(8 + 2 * variant);
        smac_sim_tile tiles[96];
        smac_sim_proto p[] = {
            {.active = 1, .speed = 1, .offense = 1000, .defense = 1},
            {.active = 1, .speed = 1, .offense = 1, .defense = 1},
            {.active = 1, .speed = 1, .offense = 1, .defense = 1}
        };
        smac_sim_unit u[4] = {0}, *att = &u[0], *def = &u[1], *other = &u[2];
        smac_sim_base b[4] = {0};
        smac_world w = {
            .rules = &r, .active_faction = 1, .axis_x = 16, .axis_y = 12,
            .tiles = tiles, .tile_count = COUNT(tiles), .protos = p, .proto_count = COUNT(p),
            .units = u, .unit_count = COUNT(u), .bases = b, .base_count = COUNT(b),
            .next_unit_id = 5, .next_base_id = 5,
            .factions = {[1] = {.active = 1, .alloc_labs = 50, .alloc_econ = 50, .file_stem = "FAC1"},
                         [2] = {.active = 1, .alloc_labs = 50, .alloc_econ = 50, .file_stem = "FAC2"}}
        };
        combat_factions[0].mod_count = action == NATIVE;
        combat_factions[1].mod_count = variant == DUEL_DEFENSE ? 3 : variant == DUEL_OFFENSE ? 2 : 0;
        w.rules_fingerprint = smac_rules_fingerprint(&r);
        smac_rng_seed(&w.rng, 1); /* Wins a one-round fight, then rolls 27 for native capture. */
        for (size_t j = 0; j < COUNT(tiles); ++j)
            tiles[j] = (smac_sim_tile){.altitude_level = 4, .owner = -1};
        for (size_t j = 0; j < COUNT(u); ++j)
            u[j] = (smac_sim_unit){.id = (uint32_t)j + 1, .faction_id = j ? 2 : 1,
                .proto_id = j < 3 ? (uint16_t)j : 0, .x = j ? 4 : 2, .y = 4, .morale = 2,
                .hp = 10, .max_hp = 10, .moves_thirds = 3, .max_moves_thirds = 3, .home_base_id = -1,
                .alive = j < 2 || (j == 2 && stacked)};
        smac_sim_tile *src = smac_world_tile_at(&w, 2, 4), *dst = smac_world_tile_at(&w, 4, 4);
        src->items = SMAC_ITEM_UNIT;
        dst->items = SMAC_ITEM_UNIT | cases[i].shelter;
        if (cases[i].shelter == SMAC_ITEM_BASE)
            b[0] = (smac_sim_base){.id = 1, .alive = 1, .faction_id = 2, .x = 4, .y = 4,
                .pop_size = 4, .worked_mask = 1};
        smac_combat_result combat;

        if (action == BOMBARD || action == DUEL) {
            p[0].ability_flags = SMAC_ABIL_HEAVY_ARTILLERY;
            p[1].triad = p[2].triad = sea;
            if (action == BOMBARD && sea) p[1].offense = p[2].offense = 0;
            if (action == DUEL && !sea) p[1].ability_flags = SMAC_ABIL_HEAVY_ARTILLERY;
            if (sea) dst->altitude_level = 0;
            if (action == BOMBARD && !variant && !cases[i].shelter) {
                REJECT(w, smac_world_move_unit(&w, att->id, SMAC_DIR_E, &combat));
                w.active_faction = 2;
                REJECT(w, smac_world_bombard(&w, att->id, 4, 4, &combat));
                w.active_faction = 1;
                place(&w, 0, 10, 4);
                REJECT(w, smac_world_bombard(&w, att->id, 4, 4, &combat));
                place(&w, 0, 2, 4);
            }
            if (variant == 1) {
                place(&w, 0, 0, 4);
                smac_world_tile_at(&w, 0, 4)->altitude_level = 6;
            }
            CHECK(!smac_world_bombard(&w, att->id, 4, 4, &combat));
            CHECK(combat.attacker_strength == (uint32_t)cases[i].strength && combat.attacker_won);
            CHECK(combat.artillery_duel == (action == DUEL) && def->hp == cases[i].hp);
            if (action == DUEL)
                CHECK(combat.defender_strength == (variant == DUEL_DEFENSE ? 125u : 100u) &&
                      !def->alive);
            else CHECK(combat.collateral_hits == 2 && other->hp == def->hp &&
                       def->alive == (def->hp > 0) && other->alive == def->alive);
        } else if (action == AIR_BOMBARD || action == AIR_STACK) {
            smac_sim_unit *aircraft = action == AIR_STACK ? other : def;
            p[aircraft->proto_id].triad = 2;
            p[0].ability_flags = SMAC_ABIL_HEAVY_ARTILLERY;
            if (sea) dst->altitude_level = 0;
            if (action == AIR_BOMBARD && !cases[i].shelter) {
                CHECK(!smac_world_can_bombard(&w, att->id, 4, 4));
                CHECK(smac_world_bombard(&w, att->id, 4, 4, &combat) != 0);
                CHECK(aircraft->alive && aircraft->hp == aircraft->max_hp);
                continue;
            }

            smac_sim_unit ready_attacker = *att;
            CHECK(smac_world_can_bombard(&w, att->id, 4, 4));
            CHECK(!smac_world_bombard(&w, att->id, 4, 4, &combat));
            CHECK(combat.happened && combat.defender_id == def->id &&
                  combat.collateral_hits == 1 && def->hp < def->max_hp);
            if (action == AIR_STACK) {
                CHECK(def->alive && aircraft->alive && aircraft->hp == aircraft->max_hp);
                *att = ready_attacker;
                p[0].ability_flags = 0;
                CHECK(!smac_world_attack_unit(&w, att->id, SMAC_DIR_E, 0, &combat));
                CHECK(combat.attacker_won && combat.defender_id == def->id && !def->alive);
                CHECK(combat.collateral_hits == 0 && aircraft->alive &&
                      aircraft->hp == aircraft->max_hp);
            }
        } else if (action == BUSTER) {
            const uint32_t improvements = SMAC_ITEM_FARM | SMAC_ITEM_ROAD | SMAC_ITEM_SENSOR;
            p[0] = (smac_sim_proto){.active = 1, .chassis_id = 1, .triad = 2, .speed = 2,
                .offense = 99, .reactor_id = (uint8_t)variant};
            att->moves_thirds = att->max_moves_thirds = 6;
            u[3] = *att; u[3].id = 4;
            b[1] = b[0]; b[1].id = 2; b[1].x = rain_x; b[1].facilities_mask[0] = 2;
            smac_sim_tile *ring = smac_world_tile_at(&w, rain_x, 4);
            ring->owner = 2;
            ring->items = SMAC_ITEM_BASE | improvements | SMAC_ITEM_BASE_RADIUS;
            dst->owner = 2;
            dst->items |= improvements | SMAC_ITEM_BASE_RADIUS;
            smac_sim_tile *contested = smac_world_tile_at(&w, 5, 7);
            uint8_t contested_slot = variant ? 9 : 2;
            contested->owner = 2;
            contested->items |= SMAC_ITEM_BASE_RADIUS;
            smac_world_tile_at(&w, 4, safe_y - 2)->items = improvements;
            for (size_t j = 2; j < COUNT(b); ++j) {
                b[j] = (smac_sim_base){.alive = 1, .id = (uint32_t)j + 1, .faction_id = 1,
                    .x = (int16_t)(2 * j), .y = safe_y, .pop_size = 2, .worked_mask = 3,
                    .specialist_count = 1};
                smac_world_tile_at(&w, b[j].x, safe_y)->items = SMAC_ITEM_BASE;
            }
            for (size_t j = 0; j < COUNT(b); ++j) smac_sim_recalc_base(&w, j);
            CHECK(smac_world_combat_odds(&w, att->id, 4, 4, 0, &combat) != 0);
            REJECT(w, smac_world_move_unit(&w, att->id, SMAC_DIR_E, &combat));
            REJECT(w, smac_world_attack_unit(&w, att->id, SMAC_DIR_E, 0, &combat));
            w.active_faction = 2;
            REJECT(w, smac_world_launch_planet_buster(&w, att->id, 6, 4, &combat));
            w.active_faction = 1;
            CHECK(smac_world_can_launch_planet_buster(&w, att->id, 6, 4));
            CHECK(!smac_world_can_launch_planet_buster(&w, att->id, 8, 4));
            CHECK(!smac_world_launch_planet_buster(&w, att->id, 6, 4, &combat));
            CHECK(combat.happened && !combat.attacker_won && !att->alive &&
                  def->alive && b[0].alive && b[1].alive && !b[1].facilities_mask[0]);
            CHECK(smac_world_toggle_worked(&w, b[2].id, contested_slot) != 0);
            /* Stale worker claims on the two surviving base centers. */
            b[2].worked_mask |= 1u << 3; b[3].worked_mask |= 1u << 7;
            CHECK(!smac_world_launch_planet_buster(&w, u[3].id, 4, 4, &combat));
            CHECK(combat.attacker_won && !u[3].alive && !def->alive && !b[0].alive && !b[1].alive);
            CHECK(dst->altitude_level == 2 && ring->altitude_level == 3 && !dst->items && !ring->items);
            CHECK(dst->owner == -1 && !(dst->items & SMAC_ITEM_BASE_RADIUS));
            CHECK(ring->owner == -1 && !(ring->items & SMAC_ITEM_BASE_RADIUS));
            CHECK(contested->owner == 1 && (contested->items & SMAC_ITEM_BASE_RADIUS));
            CHECK(b[2].alive && b[3].alive && !(b[2].worked_mask & (1u << 3)) &&
                  !(b[3].worked_mask & (1u << 7)));
            CHECK(smac_world_toggle_worked(&w, b[2].id, contested_slot) == 0 &&
                  (b[2].worked_mask & (1u << contested_slot)));
        } else {
            def->hp = action == WITHDRAW ? 6 : 1;
            if (action == WITHDRAW) {
                p[0].is_psi_weapon = variant == 1;
                if (p[0].is_psi_weapon) p[0].offense = 0;
                p[1].speed = 2;
                def->max_moves_thirds = 6;
                if (variant == WITHDRAW_CARGO) {
                    p[1].carry_capacity = 1;
                    other->transport_id = def->id;
                }
            }
            if (action == COLLATERAL) p[1].defense = 20;
            if (action == ARTIFACT) { p[1].plan = 12; p[1].offense = 0; }
            if (action == PEARLS || action == NATIVE) def->faction_id = 0;
            if (action == MARINE) {
                src->altitude_level = dst->altitude_level = 0;
                p[0].triad = p[1].triad = 1; p[0].ability_flags = SMAC_ABIL_MARINE;
                if (variant == MARINE_WAVE) p[1].ability_flags = SMAC_ABIL_DISSOCIATIVE;
                p[1].carry_capacity = 1; other->transport_id = def->id;
            }
            if (action == CAPTURE) {
                p[0].ability_flags = SMAC_ABIL_NERVE_GAS;
                b[1] = b[0]; b[1].id = 2; b[1].x = 10;
                smac_world_tile_at(&w, 10, 4)->items = SMAC_ITEM_BASE;
                w.factions[2].energy_credits = 60;
            }
            for (size_t j = 0; j < COUNT(b); ++j)
                if (b[j].alive) smac_sim_recalc_base(&w, j);
            CHECK(!smac_world_attack_unit(&w, att->id, SMAC_DIR_E, action == CAPTURE && variant, &combat));
            CHECK(combat.attacker_won && combat.defender_id == def->id);
            if (action == WITHDRAW && !variant)
                CHECK(combat.withdrew && def->alive && def->hp == cases[i].hp &&
                      def->x == 4 && def->y == 2 && att->x == 4 && att->y == 4);
            if (action == WITHDRAW && variant)
                CHECK(combat.withdrew == 0 && !def->alive);
            if (action == WITHDRAW && variant == WITHDRAW_CARGO)
                CHECK(other->alive && !other->transport_id && other->x == 4 && other->y == 4);
            if (action == COLLATERAL)
                CHECK(!def->alive && other->alive && other->hp == cases[i].hp &&
                      combat.collateral_hits == !cases[i].shelter);
            if (action == ARTIFACT || action == NATIVE || (action == MARINE && variant != MARINE_WAVE))
                CHECK(combat.captured_unit && def->alive && def->faction_id == 1 && def->hp == cases[i].hp);
            if (action == ARTIFACT) CHECK(!combat.rounds);
            if (action == PEARLS)
                CHECK(!def->alive && combat.energy_loot == 10 * (def->morale + 1) &&
                      w.factions[1].energy_credits == combat.energy_loot);
            if (action == MARINE && variant != MARINE_WAVE)
                CHECK(!other->alive && !other->transport_id);
            if (action == MARINE && variant == MARINE_WAVE)
                CHECK(!combat.captured_unit && !def->alive && !other->alive && !other->transport_id);
            if (action == CAPTURE)
                CHECK(b[0].faction_id == 1 && b[0].pop_size == cases[i].hp &&
                      combat.energy_loot == 30 && w.factions[2].energy_credits == 30 &&
                      w.factions[1].energy_credits == 30);
        }
        if (action == WITHDRAW || action == MARINE || action == BUSTER) check_round_trip(&w);
    }
}

int main(void)
{
    test_hotseat_and_topology();
    test_found_move_zoc_combat_and_growth();
    test_faction_calibration();
    test_l3_socio_economy_and_hurry();
    test_l3_terraforming_and_rates();
    test_l3_orders_pods_ecology_and_v4();
    test_l3_workshop_prototypes_and_upgrades();
    test_l3_transport_air_drop_and_movement();
    test_l3_combat_modifiers_morale_and_psi();
    test_l3_artillery_capture_withdrawal_and_busters();
    test_native_save_reload_and_corruption();
    test_owner_real_world();
    return EXIT_SUCCESS;
}
