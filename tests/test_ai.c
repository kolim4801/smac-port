/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "sim/world.h"
#include "sim/internal.h"
#include "vfs/vfs.h"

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
    CHECK((e) != 0); \
    CHECK(!memcmp(snapshot, &(w), sizeof(w)) && smac_world_hash(&(w)) == before); \
} while (0)

enum { SIDE = 48, TILES = SIDE * SIDE / 2 };
enum { SETTLER = 0, FORMER, SCOUT, ROVER, PROBE, WORM, TRANSPORT, JET };
enum { TECH_MIL = 0, TECH_SCI, TECH_ECO, TECH_COL, TECH_SOC, TECH_WEP, TECH_ARM };
enum { FAC_HQ = 0, FAC_REC, FAC_HAB, FAC_PERIM, FAC_NODE, FAC_CRECHE, FAC_NEXUS };

static smac_rule_row rows[70] = {
    [0] = {1, {1}, {3}}, [5] = {1, {1}, {100}}, [6] = {1, {1}, {2}},
    [7] = {1, {1}, {10}}, [12] = {1, {1}, {4}}, [13] = {1, {1}, {8}},
    [17] = {2, {1, 1}, {3, 2}}, [21] = {1, {1}, {25}},
    [59] = {1, {1}, {1}}, [61] = {1, {1}, {1}}, [69] = {1, {1}, {1}}
};
static smac_resource_info resources[9] = {
    [0] = {"Water", 1, 0, 0, 0}, [1] = {"Center", 3, 2, 3, 0},
    [2] = {"Flat", 1, 1, 1, 0}, [3] = {"Moist", 2, 1, 1, 0}
};
static smac_chassis chassis[] = {
    {.name = "Foot", .speed = 1, .preq_idx = SMAC_PREQ_NONE},
    {.name = "Speeder", .speed = 2, .preq_idx = SMAC_PREQ_NONE},
    {.name = "Hull", .speed = 2, .triad = 1, .preq_idx = SMAC_PREQ_NONE},
    {.name = "Jet", .speed = 4, .triad = 2, .range = 2, .preq_idx = SMAC_PREQ_NONE}
};
static smac_reactor reactors[] = {
    {.name = "Fission", .power = 1, .preq_idx = SMAC_PREQ_NONE},
    {.name = "Fusion", .power = 2, .preq_idx = TECH_WEP}
};
static smac_weapon weapons[] = {
    {.name = "Tool", .preq_idx = SMAC_PREQ_NONE},
    {.name = "Hand", .offense = 1, .preq_idx = SMAC_PREQ_NONE},
    {.name = "Laser", .offense = 2, .preq_idx = SMAC_PREQ_NONE},
    {.name = "Particle", .offense = 4, .preq_idx = TECH_WEP},
    {.name = "Probe Team", .mode = 11, .preq_idx = SMAC_PREQ_NONE},
    {.name = "Transport", .mode = 7, .preq_idx = SMAC_PREQ_NONE},
    {.name = "Psi", .offense = -1, .preq_idx = SMAC_PREQ_NONE}
};
static smac_defense defenses[] = {
    {.name = "Scout", .defense = 1, .preq_idx = SMAC_PREQ_NONE},
    {.name = "Synth", .defense = 3, .preq_idx = TECH_ARM},
    {.name = "Psi", .defense = -1, .preq_idx = SMAC_PREQ_NONE}
};
static smac_unit_proto units[] = {
    [SETTLER] = {.name = "Settler", .chassis_name = "Foot", .weapon_name = "Tool",
                 .defense_name = "Scout", .plan = 8, .cost = 4, .preq_idx = SMAC_PREQ_NONE},
    [FORMER] = {.name = "Former", .chassis_name = "Foot", .weapon_name = "Tool",
                .defense_name = "Scout", .plan = 9, .cost = 2, .preq_idx = SMAC_PREQ_NONE},
    [SCOUT] = {.name = "Scout", .chassis_name = "Foot", .weapon_name = "Hand",
               .defense_name = "Scout", .plan = 0, .cost = 2, .preq_idx = SMAC_PREQ_NONE},
    [ROVER] = {.name = "Rover", .chassis_name = "Speeder", .weapon_name = "Laser",
               .defense_name = "Scout", .plan = 0, .cost = 3, .preq_idx = SMAC_PREQ_NONE},
    [PROBE] = {.name = "Probe", .chassis_name = "Speeder", .weapon_name = "Probe Team",
               .defense_name = "Scout", .plan = 11, .cost = 3, .preq_idx = SMAC_PREQ_NONE},
    [WORM] = {.name = "Worm", .chassis_name = "Foot", .weapon_name = "Psi",
              .defense_name = "Psi", .plan = 0, .cost = 3, .preq_idx = SMAC_PREQ_DISABLE},
    [TRANSPORT] = {.name = "Transport", .chassis_name = "Hull", .weapon_name = "Transport",
                   .defense_name = "Scout", .plan = 7, .carry = 2, .cost = 3, .preq_idx = SMAC_PREQ_NONE},
    [JET] = {.name = "Jet", .chassis_name = "Jet", .weapon_name = "Laser",
             .defense_name = "Scout", .plan = 4, .cost = 4, .preq_idx = SMAC_PREQ_NONE}
};
static smac_facility facilities[] = {
    [FAC_HQ] = {.name = "Headquarters", .cost = 50, .preq_idx = SMAC_PREQ_NONE},
    [FAC_REC] = {.name = "Recreation Commons", .cost = 40, .desc = "Reduces Drones", .preq_idx = SMAC_PREQ_NONE},
    [FAC_HAB] = {.name = "Hab Complex", .cost = 60, .desc = "Increase Population Limit", .preq_idx = SMAC_PREQ_NONE},
    [FAC_PERIM] = {.name = "Perimeter Defense", .cost = 50, .desc = "Defense +100%", .preq_idx = SMAC_PREQ_NONE},
    [FAC_NODE] = {.name = "Network Node", .cost = 50, .desc = "Labs Bonus", .preq_idx = SMAC_PREQ_NONE},
    [FAC_CRECHE] = {.name = "Children's Creche", .cost = 40, .desc = "Growth/Effic/Morale", .preq_idx = SMAC_PREQ_NONE},
    [FAC_NEXUS] = {.name = "The Command Nexus", .is_project = 1, .cost = 100,
                   .ai = {1, 2, 0, -1, 0}, .preq_idx = SMAC_PREQ_NONE}
};
static smac_citizen citizens[] = {
    {.singular = "Worker", .is_specialist = 0, .preq_idx = SMAC_PREQ_NONE, .obsolete_idx = -1},
    {.singular = "Doctor", .is_specialist = 1, .psych = 2, .preq_idx = SMAC_PREQ_NONE, .obsolete_idx = -1}
};
static smac_terrain_order terrain[12] = {
    [0] = {.name = "Farm", .turns = 2, .preq_idx = SMAC_PREQ_NONE, .sea_preq_idx = SMAC_PREQ_NONE},
    [2] = {.name = "Mine", .turns = 2, .preq_idx = SMAC_PREQ_NONE, .sea_preq_idx = SMAC_PREQ_NONE},
    [3] = {.name = "Solar Collector", .turns = 2, .preq_idx = SMAC_PREQ_NONE, .sea_preq_idx = SMAC_PREQ_NONE},
    [4] = {.name = "Forest", .turns = 2, .preq_idx = SMAC_PREQ_NONE, .sea_preq_idx = SMAC_PREQ_NONE},
    [5] = {.name = "Road", .turns = 1, .preq_idx = SMAC_PREQ_NONE, .sea_preq_idx = SMAC_PREQ_DISABLE}
};
static smac_tech techs[] = {
    [TECH_MIL] = {.ai = {4, 0, 0, 0}, .preq1_idx = SMAC_PREQ_NONE, .preq2_idx = SMAC_PREQ_NONE, .flags = 1},
    [TECH_SCI] = {.ai = {0, 4, 0, 0}, .preq1_idx = SMAC_PREQ_NONE, .preq2_idx = SMAC_PREQ_NONE},
    [TECH_ECO] = {.ai = {0, 0, 4, 0}, .preq1_idx = SMAC_PREQ_NONE, .preq2_idx = SMAC_PREQ_NONE},
    [TECH_COL] = {.ai = {0, 0, 0, 4}, .preq1_idx = SMAC_PREQ_NONE, .preq2_idx = SMAC_PREQ_NONE},
    [TECH_SOC] = {.ai = {1, 2, 1, 0}, .preq1_idx = SMAC_PREQ_NONE, .preq2_idx = SMAC_PREQ_NONE},
    [TECH_WEP] = {.ai = {2, 1, 0, 0}, .preq1_idx = TECH_MIL, .preq2_idx = SMAC_PREQ_NONE},
    [TECH_ARM] = {.ai = {1, 0, 1, 0}, .preq1_idx = TECH_ECO, .preq2_idx = SMAC_PREQ_NONE}
};
static smac_faction factions[7] = {
    {.file_stem = "FAC1", .ai = {1, 1, 0, 0, 0}, .favored = {.category = "Politics", .model = "Police State"},
     .aversion = {.category = "Politics", .model = "Democratic"}},
    {.file_stem = "FAC2", .ai = {-1, 0, 1, 0, 0}, .favored = {.category = "Politics", .model = "Democratic"}},
    {.file_stem = "FAC3", .ai = {0, 0, 0, 1, 1}},
    {.file_stem = "FAC4", .ai = {0, 1, 1, 1, 1}}, {.file_stem = "FAC5", .ai = {0, 1, 1, 1, 1}},
    {.file_stem = "FAC6", .ai = {0, 1, 1, 1, 1}}, {.file_stem = "FAC7", .ai = {0, 1, 1, 1, 1}}
};
static smac_socio_model models[SMAC_RULES_SOCIO_MODELS] = {
    [0] = {.name = "Frontier"},
    [1] = {.name = "Police State", .deltas = {[SMAC_SOCIO_POLICE] = 2, [SMAC_SOCIO_SUPPORT] = 2, [SMAC_SOCIO_EFFIC] = -2}},
    [2] = {.name = "Democratic", .deltas = {[SMAC_SOCIO_EFFIC] = 2, [SMAC_SOCIO_GROWTH] = 2, [SMAC_SOCIO_SUPPORT] = -2}},
    [5] = {.name = "Planned", .deltas = {[SMAC_SOCIO_GROWTH] = 2, [SMAC_SOCIO_INDUSTRY] = 1}}
};
static const smac_rules rules = {
    .rules = rows, .rule_count = COUNT(rows), .resources = resources, .resource_count = COUNT(resources),
    .chassis = chassis, .chassis_count = COUNT(chassis), .reactors = reactors, .reactor_count = COUNT(reactors),
    .weapons = weapons, .weapon_count = COUNT(weapons), .defenses = defenses, .defense_count = COUNT(defenses),
    .units = units, .unit_count = COUNT(units), .facilities = facilities, .facility_count = COUNT(facilities),
    .citizens = citizens, .citizen_count = COUNT(citizens), .terrain = terrain, .terrain_count = COUNT(terrain),
    .factions = factions, .faction_count = COUNT(factions), .techs = techs, .tech_count = COUNT(techs),
    .socio_models = models, .socio_model_count = COUNT(models)
};

static smac_map synthetic_map(smac_map_tile tiles[TILES])
{
    for (size_t i = 0; i < TILES; ++i)
        tiles[i] = (smac_map_tile){{4u << 5, 0, 0, 1, 0, 0, 0x80, 0xff}};
    return (smac_map){.axis_x = SIDE, .axis_y = SIDE, .tiles = tiles, .tile_count = TILES};
}

static void check_round_trip(smac_world *w)
{
    uint8_t *buf, *again;
    size_t len, again_len;
    smac_world loaded = {0};
    CHECK(!smac_world_save_native(w, &buf, &len));
    CHECK(!smac_world_load_native(buf, len, w->rules, &loaded));
    CHECK(smac_world_hash(w) == smac_world_hash(&loaded));
    CHECK(!smac_world_save_native(&loaded, &again, &again_len));
    CHECK(len == again_len && !memcmp(buf, again, len));
    free(again);
    free(buf);
    smac_world_free(w);
    *w = loaded;
}

static void advance(smac_world *w, unsigned seats)
{
    while (seats--) CHECK(!smac_world_end_turn(w));
}

static void next_faction(smac_world *w, uint8_t faction)
{
    for (unsigned i = 0; w->active_faction != faction; ++i) {
        CHECK(i < SMAC_SIM_MAX_FACTIONS);
        advance(w, 1);
    }
}

static void place(smac_world *w, size_t index, int16_t x, int16_t y)
{
    smac_sim_unit *u = &w->units[index];
    int16_t old_x = u->x, old_y = u->y;
    u->x = x;
    u->y = y;
    smac_sim_refresh_unit_tile_flag(w, old_x, old_y);
    smac_sim_refresh_unit_tile_flag(w, x, y);
}

static size_t unit_of(const smac_world *w, uint8_t faction, uint16_t proto)
{
    for (size_t i = 0; i < w->unit_count; ++i)
        if (w->units[i].alive && w->units[i].faction_id == faction &&
            w->units[i].proto_id == proto) return i;
    CHECK(0);
    return 0;
}

static uint32_t found(smac_world *w, int16_t x, int16_t y)
{
    size_t i = unit_of(w, w->active_faction, SETTLER);
    uint32_t id;
    place(w, i, x, y);
    CHECK(!smac_world_found_base(w, w->units[i].id, NULL, &id));
    return id;
}

static void setup(smac_world *w, uint64_t seed, uint8_t human_mask)
{
    smac_world_free(w);
    *w = (smac_world){0};
    smac_map_tile tiles[TILES];
    smac_map map = synthetic_map(tiles);
    for (size_t i = 0; i < COUNT(models); ++i) {
        models[i].category_idx = (int32_t)(i / 4);
        models[i].slot_idx = (int32_t)(i % 4);
        models[i].preq_idx = (i == 1 || i == 2) ? TECH_SOC : SMAC_PREQ_NONE;
    }
    for (size_t i = 0; i < COUNT(terrain); ++i)
        if (!terrain[i].name[0])
            terrain[i].preq_idx = terrain[i].sea_preq_idx = SMAC_PREQ_DISABLE;
    CHECK(!smac_world_init_from_map(w, &rules, &map, seed, human_mask));
    for (size_t i = 0; i < w->unit_count; ++i) {
        uint8_t f = w->units[i].faction_id;
        place(w, i, (int16_t)(4 + (f - 1) % 4 * 10), (int16_t)(4 + (f - 1) / 4 * 24));
    }
}

static void test_ai_research_socio_alloc_and_design(void)
{
    smac_world w = {0};
    smac_ai_turn_stats stats;
    int32_t tech;
    setup(&w, 11, 0);
    CHECK(!smac_world_ai_choose_research(&w, 1, &tech) && tech == TECH_MIL);
    /* Democratic gives TECH_SOC priority until faction 2 knows it. */
    CHECK(!smac_world_ai_choose_research(&w, 2, &tech) && tech == TECH_SOC);
    smac_sim_grant_tech(&w, 2, TECH_SOC);
    CHECK(!smac_world_ai_choose_research(&w, 2, &tech) && tech == TECH_SCI);
    for (size_t i = 0; i < rules.tech_count; ++i)
        smac_sim_grant_tech(&w, 1, (int32_t)i);
    CHECK(smac_world_ai_choose_research(&w, 1, &tech) == -1);

    setup(&w, 11, 0);
    smac_sim_grant_tech(&w, 1, TECH_SOC);
    smac_sim_grant_tech(&w, 1, TECH_WEP);
    smac_sim_grant_tech(&w, 1, TECH_ARM);
    w.factions[1].energy_credits = 300;
    CHECK(!smac_world_ai_take_turn(&w, &stats));
    CHECK(w.factions[1].socio[0] == 1 && stats.socio_changes >= 1);
    CHECK(stats.designs_created >= 1);
    int upgraded = 0;
    for (size_t i = 64; i < w.proto_count && i < 128; ++i) {
        const smac_sim_proto *p = &w.protos[i];
        if (p->active && (p->weapon_id == 3 || p->armor_id == 1 || p->reactor_id == 1))
            upgraded = 1;
    }
    CHECK(upgraded);
    check_round_trip(&w);

    next_faction(&w, 2);
    smac_sim_grant_tech(&w, 2, TECH_SOC);
    w.factions[2].energy_credits = 300;
    size_t rioting = w.base_count;
    found(&w, 14, 4);
    CHECK(!smac_sim_add_unit(&w, 2, SETTLER, 20, 10, -1, NULL));
    found(&w, 20, 10);
    w.factions[2].difficulty = 5;
    w.bases[rioting].pop_size = 5;
    smac_sim_adjust_workers(&w, rioting);
    smac_sim_recalc_base(&w, rioting);
    smac_sim_recalc_base(&w, rioting + 1);
    CHECK((w.bases[rioting].state_flags & SMAC_BASE_FLAG_RIOT) &&
          !(w.bases[rioting + 1].state_flags & SMAC_BASE_FLAG_RIOT));
    CHECK(!smac_world_ai_take_turn(&w, &stats));
    CHECK(w.factions[2].socio[0] == 2);
    CHECK(w.factions[2].alloc_labs >= w.factions[2].alloc_econ);
    smac_world_free(&w);
}

static void test_ai_governor(void)
{
    smac_world w = {0};
    int32_t cost;
    setup(&w, 11, 0x06);
    REJECT(w, smac_world_ai_govern_base(&w, UINT32_MAX, SMAC_GOV_PROD));

    size_t guard = unit_of(&w, 1, SCOUT);
    place(&w, guard, 10, 10);
    uint32_t bid = found(&w, 10, 10);
    next_faction(&w, 2);
    REJECT(w, smac_world_ai_govern_base(&w, bid, SMAC_GOV_PROD));
    next_faction(&w, 1);
    place(&w, guard, 12, 10);

    smac_sim_base *b = &w.bases[0];
    CHECK(!smac_world_set_base_prod(&w, bid, 0, SETTLER));
    CHECK(!smac_world_ai_govern_base(&w, bid, SMAC_GOV_PROD));
    CHECK(b->prod_is_facility == 0 && b->prod_id < w.proto_count);
    CHECK(w.protos[b->prod_id].plan <= 2 && w.protos[b->prod_id].offense > 0);

    w.factions[1].difficulty = 5;
    b->pop_size = 5;
    smac_sim_adjust_workers(&w, 0);
    smac_sim_recalc_base(&w, 0);
    CHECK(b->drones > b->talents && (b->state_flags & SMAC_BASE_FLAG_RIOT));
    CHECK(!smac_world_ai_govern_base(&w, bid, SMAC_GOV_CITIZENS));
    CHECK(b->specialist_count > 0 && !(b->state_flags & SMAC_BASE_FLAG_RIOT));

    place(&w, guard, 10, 10);
    w.factions[1].energy_credits = 300;
    b->minerals_stored = 0;
    CHECK(!smac_world_hurry_cost(&w, bid, &cost) && cost > 0 && cost <= 100);
    CHECK(!smac_world_ai_govern_base(&w, bid, SMAC_GOV_HURRY));
    CHECK(b->minerals_stored > 0 && (b->state_flags & SMAC_BASE_FLAG_HURRIED));
    CHECK(w.factions[1].energy_credits == 300 - cost && w.factions[1].energy_credits >= 15);
    smac_world_free(&w);
}

static void test_ai_unit_automation_and_probe(void)
{
    smac_world w = {0};
    size_t idx;
    uint32_t former, enemy_scout, rover, probe;
    setup(&w, 21, 0);

    CHECK(!smac_world_ai_automate_unit(&w, w.units[unit_of(&w, 1, SETTLER)].id));
    CHECK(w.base_count == 1);

    idx = unit_of(&w, 1, SCOUT);
    place(&w, idx, 4, 4);
    CHECK(!smac_world_ai_automate_unit(&w, w.units[idx].id));
    CHECK(w.units[idx].x == 4 && w.units[idx].y == 4 && w.units[idx].order == SMAC_ORDER_HOLD);

    CHECK(!smac_sim_add_unit(&w, 1, FORMER, 6, 4, -1, &former));
    for (int turn = 0; turn < 3; ++turn) {
        if (turn > 0) advance(&w, 7);
        CHECK(!smac_world_ai_automate_unit(&w, former));
        CHECK(!smac_sim_find_unit_index(&w, former, &idx));
        if (w.units[idx].order >= SMAC_ORDER_TERRAFORM_BASE) break;
    }
    CHECK(w.units[idx].order >= SMAC_ORDER_TERRAFORM_BASE);

    CHECK(!smac_sim_add_unit(&w, 4, SCOUT, 10, 4, -1, &enemy_scout));
    w.factions[1].diplo_flags[4] = w.factions[4].diplo_flags[1] =
        SMAC_DIPLO_COMMLINK | SMAC_DIPLO_VENDETTA;
    CHECK(!smac_sim_add_unit(&w, 1, ROVER, 8, 4, -1, &rover));
    CHECK(!smac_sim_find_unit_index(&w, rover, &idx));
    w.units[idx].morale = 4;
    CHECK(!smac_world_ai_automate_unit(&w, rover));
    CHECK(smac_sim_find_unit_index(&w, enemy_scout, &idx) != 0);

    next_faction(&w, 4);
    found(&w, 24, 12);
    next_faction(&w, 1);
    for (int attempt = 0; attempt < 8 &&
         !(smac_world_diplo_flags(&w, 1, 4) & SMAC_DIPLO_INFILTRATED); ++attempt) {
        CHECK(!smac_sim_add_unit(&w, 1, PROBE, 22, 12, -1, &probe));
        CHECK(!smac_sim_find_unit_index(&w, probe, &idx));
        w.units[idx].morale = 5;
        CHECK(!smac_world_ai_automate_unit(&w, probe));
    }
    CHECK(smac_world_diplo_flags(&w, 1, 4) & SMAC_DIPLO_INFILTRATED);

    next_faction(&w, 2);
    found(&w, 14, 12);
    next_faction(&w, 1);
    CHECK(!(smac_world_diplo_flags(&w, 1, 2) & SMAC_DIPLO_VENDETTA) && smac_world_faction_attitude(&w, 1, 2) >= 0);
    CHECK(!(smac_world_diplo_flags(&w, 1, 2) & SMAC_DIPLO_VENDETTA));
    for (int attempt = 0; attempt < 8 &&
         !(smac_world_diplo_flags(&w, 1, 2) & SMAC_DIPLO_INFILTRATED); ++attempt) {
        CHECK(!smac_sim_add_unit(&w, 1, PROBE, 12, 12, -1, &probe));
        CHECK(!smac_sim_find_unit_index(&w, probe, &idx));
        w.units[idx].morale = 5;
        CHECK(!smac_world_ai_automate_unit(&w, probe));
    }
    CHECK(smac_world_diplo_flags(&w, 1, 2) & SMAC_DIPLO_INFILTRATED);

    uint32_t jet;
    CHECK(!smac_sim_add_unit(&w, 1, JET, 10, 4, -1, &jet));
    CHECK(!smac_sim_find_unit_index(&w, jet, &idx));
    w.units[idx].air_turns_out = 1;
    CHECK(!smac_world_ai_automate_unit(&w, jet));
    CHECK(!smac_sim_find_unit_index(&w, jet, &idx));
    CHECK(w.units[idx].x == 4 && w.units[idx].y == 4 && w.units[idx].air_turns_out == 0);
    smac_world_free(&w);
}

static void test_ai_diplomacy_council_and_human_guard(void)
{
    smac_world w = {0};
    smac_ai_turn_stats stats = {0};
    uint32_t rover;
    setup(&w, 33, 0x02);
    REJECT(w, smac_world_ai_take_turn(&w, &stats));

    setup(&w, 33, 0);
    found(&w, 4, 4);
    CHECK(!smac_sim_add_unit(&w, 1, ROVER, 6, 4, -1, &rover));
    CHECK(!smac_sim_add_unit(&w, 1, ROVER, 6, 4, -1, &rover));
    CHECK(!smac_sim_add_unit(&w, 1, ROVER, 6, 4, -1, &rover));
    next_faction(&w, 4);
    found(&w, 14, 12);
    next_faction(&w, 1);

    w.factions[1].diplo_flags[2] = w.factions[2].diplo_flags[1] = SMAC_DIPLO_COMMLINK;
    w.factions[1].diplo_flags[4] = w.factions[4].diplo_flags[1] = SMAC_DIPLO_COMMLINK;
    w.factions[1].attitude[4] = w.factions[4].attitude[1] = -25;
    w.factions[1].attitude[2] = -5;
    w.factions[2].energy_credits = 100;
    w.offers[0] = (smac_diplo_offer){
        .id = 99, .active = 1, .kind = SMAC_OFFER_GIFT,
        .from_faction = 2, .to_faction = 1, .give_energy = 25,
        .give_tech = -1, .want_tech = -1,
    };
    w.next_offer_id = 100;
    w.council = (smac_council_state){
        .session_active = 1, .caller_faction = 2,
        .proposal_idx = SMAC_PROPOSAL_GLOBAL_TRADE_PACT, .eligible_mask = 0x16u,
    };

    int32_t ec0 = w.factions[1].energy_credits;
    CHECK(!smac_world_ai_take_turn(&w, &stats));
    CHECK(!w.offers[0].active && w.factions[1].energy_credits == ec0 + 25);
    CHECK((w.council.voted_mask & (1u << 1)) != 0);
    CHECK((smac_world_diplo_flags(&w, 1, 4) & SMAC_DIPLO_VENDETTA) != 0);

    memset(w.offers, 0, sizeof(w.offers));
    w.next_offer_id = 204;
    smac_sim_grant_tech(&w, 1, TECH_MIL);
    smac_sim_grant_tech(&w, 3, TECH_SCI);
    w.factions[1].diplo_flags[3] = w.factions[3].diplo_flags[1] = SMAC_DIPLO_COMMLINK;
    w.factions[1].attitude[2] = 60;
    w.factions[1].attitude[3] = 10;
    w.factions[2].energy_credits = 100;
    w.offers[0] = (smac_diplo_offer){
        .id = 201, .active = 1, .kind = SMAC_OFFER_TRADE,
        .from_faction = 2, .to_faction = 1, .give_tech = -1, .want_tech = TECH_MIL, .give_energy = 0,
    };
    w.offers[1] = (smac_diplo_offer){
        .id = 202, .active = 1, .kind = SMAC_OFFER_TRADE,
        .from_faction = 2, .to_faction = 1, .give_tech = -1, .want_tech = TECH_MIL, .give_energy = 10,
    };
    w.offers[2] = (smac_diplo_offer){
        .id = 203, .active = 1, .kind = SMAC_OFFER_TRADE,
        .from_faction = 3, .to_faction = 1, .give_tech = TECH_SCI, .want_tech = TECH_MIL,
    };
    CHECK(!smac_world_ai_take_turn(&w, &stats));
    CHECK(!w.offers[0].active && !w.offers[1].active && !w.offers[2].active);
    CHECK(!smac_sim_faction_has_tech(&w, 2, TECH_MIL));
    CHECK(smac_sim_faction_has_tech(&w, 1, TECH_SCI) && smac_sim_faction_has_tech(&w, 3, TECH_MIL));
    smac_world_free(&w);
}

static void test_ai_native_life(void)
{
    smac_world w = {0};
    smac_ai_turn_stats stats = {0};
    uint32_t scout, wid, wid2;
    size_t idx;
    setup(&w, 44, 0);
    CHECK(!smac_sim_add_unit(&w, 1, SCOUT, 10, 10, -1, &scout));
    CHECK(!smac_sim_add_unit(&w, 0, WORM, 12, 10, -1, &wid));
    CHECK(!smac_world_ai_run_native_turn(&w, &stats) && stats.combats >= 1);

    setup(&w, 45, 0);
    found(&w, 4, 4);
    place(&w, unit_of(&w, 1, SCOUT), 10, 10);
    w.bases[0].pop_size = 2;
    smac_sim_adjust_workers(&w, 0);
    smac_sim_recalc_base(&w, 0);

    CHECK(!smac_sim_add_unit(&w, 0, WORM, 6, 4, -1, &wid));
    CHECK(!smac_world_ai_run_native_turn(&w, &stats));
    CHECK(w.bases[0].alive && w.bases[0].pop_size == 1 &&
          w.bases[0].faction_id == 1 && stats.combats >= 1);
    CHECK(smac_sim_find_unit_index(&w, wid, &idx) != 0);
    check_round_trip(&w);

    CHECK(!smac_sim_add_unit(&w, 0, WORM, 6, 4, -1, &wid2));
    CHECK(!smac_world_ai_run_native_turn(&w, &stats));
    CHECK(!w.bases[0].alive && !(smac_world_tile_at_const(&w, 4, 4)->items & SMAC_ITEM_BASE) &&
          smac_sim_find_unit_index(&w, wid2, &idx) != 0);
    check_round_trip(&w);
    smac_world_tile_at(&w, 6, 6)->altitude_level = 0;
    uint32_t sbid;
    CHECK(!smac_sim_add_base(&w, 1, 6, 6, "Sea", 1, &sbid));
    uint32_t wsea;
    CHECK(!smac_sim_add_unit(&w, 0, WORM, 8, 6, -1, &wsea));
    CHECK(!smac_world_ai_run_native_turn(&w, &stats));
    size_t sbi;
    CHECK(!smac_sim_find_base_index(&w, sbid, &sbi) &&
          w.bases[sbi].alive && w.bases[sbi].pop_size == 1);
    smac_world_free(&w);
}

static const char *path_for_hash(const smac_vfs *vfs, uint64_t want)
{
    for (size_t i = 0; i < smac_vfs_count(vfs); ++i) {
        const char *path = smac_vfs_entry_path(vfs, i);
        uint64_t hash = UINT64_C(14695981039346656037);
        for (const unsigned char *p = (const unsigned char *)path; *p; ++p) {
            unsigned byte = *p;
            if (byte >= 'A' && byte <= 'Z')
                byte += 0x20;
            hash ^= byte;
            hash *= UINT64_C(1099511628211);
        }
        if (hash == want)
            return path;
    }
    return NULL;
}

static void test_ai_multiturn_determinism_and_owner_smoke(void)
{
    smac_world w1 = {0}, w2 = {0};
    setup(&w1, 0x77, 0);
    setup(&w2, 0x77, 0);
    for (unsigned r = 0; r < 15; ++r) {
        for (unsigned s = 0; s < 7; ++s) {
            CHECK(!smac_world_ai_take_turn(&w1, NULL));
            CHECK(!smac_world_end_turn(&w1));
            CHECK(!smac_world_ai_take_turn(&w2, NULL));
            CHECK(!smac_world_end_turn(&w2));
        }
        CHECK(!smac_world_ai_run_native_turn(&w1, NULL));
        CHECK(!smac_world_ai_run_native_turn(&w2, NULL));
    }
    CHECK(smac_world_hash(&w1) == smac_world_hash(&w2));
    CHECK(w1.turn == 16 && w1.base_count >= 7);
    uint32_t total_res = 0;
    for (size_t i = 0; i < COUNT(w1.factions); ++i) {
        if (w1.factions[i].active)
            total_res += w1.factions[i].research_accum + w1.factions[i].tech_count;
    }
    CHECK(total_res > 0);
    check_round_trip(&w1);
    smac_world_free(&w1);
    smac_world_free(&w2);

    const char *dir = getenv("SMAC_OWNER_DIR");
    if (!dir || !*dir)
        return;

    smac_vfs *vfs = smac_vfs_open(dir, NULL);
    CHECK(vfs);
    smac_rules orules = {0};
    const char *rpath = path_for_hash(vfs, UINT64_C(0xe1161c9015027a4d));
    CHECK(rpath);
    CHECK(!smac_rules_load(vfs, rpath, &orules));
    const char *mpath = path_for_hash(vfs, UINT64_C(0xbe37d52f6712c58c));
    CHECK(mpath);
    uint8_t *buf = NULL;
    size_t len = 0;
    CHECK(!smac_vfs_read_file(vfs, mpath, SMAC_MAP_MAX_FILE_BYTES, &buf, &len));
    smac_map omap = {0};
    CHECK(!smac_map_decode(buf, len, &omap));
    free(buf);

    smac_world ow = {0};
    CHECK(!smac_world_init_from_map(&ow, &orules, &omap, 0x1234, 0x02));
    for (unsigned r = 0; r < 5; ++r) {
        for (unsigned s = 0; s < 7; ++s) {
            if (!ow.factions[ow.active_faction].is_human)
                CHECK(!smac_world_ai_take_turn(&ow, NULL));
            CHECK(!smac_world_end_turn(&ow));
        }
        CHECK(!smac_world_ai_run_native_turn(&ow, NULL));
    }
    CHECK(ow.base_count > 0);
    check_round_trip(&ow);
    smac_world_free(&ow);
    smac_map_free(&omap);
    smac_rules_free(&orules);
    smac_vfs_close(vfs);
}

int main(void)
{
    test_ai_research_socio_alloc_and_design();
    test_ai_governor();
    test_ai_unit_automation_and_probe();
    test_ai_diplomacy_council_and_human_guard();
    test_ai_native_life();
    test_ai_multiturn_determinism_and_owner_smoke();
    return EXIT_SUCCESS;
}
