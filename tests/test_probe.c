/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "sim/world.h"
#include "sim/internal.h"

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
#define REJECT_PROBE(w, id, order, result) do { \
    CHECK(smac_world_probe_cost(&(w), (id), &(order)) == -1 && \
          !smac_world_can_probe(&(w), (id), &(order))); \
    REJECT(w, smac_world_probe_action(&(w), (id), &(order), &(result))); \
} while (0)

enum { SIDE = 48, TILES = SIDE * SIDE / 2 };
enum { SETTLER = 0, PROBE, SEAPROBE, GUARD, SHIP };
enum { FAC_HQ = 0, FAC_COVERT, FAC_BIO, FAC_CMD, FAC_NETHACK, FAC_HUNTER,
       FAC_TELEPATHIC, FAC_NODE, FAC_CRECHE };

static smac_rule_row rows[70] = {
    [0] = {1, {1}, {3}}, [5] = {1, {1}, {100}}, [6] = {1, {1}, {2}},
    [17] = {2, {1, 1}, {3, 2}},
    [59] = {1, {1}, {1}}, [61] = {1, {1}, {1}}, [69] = {1, {1}, {1}}
};
static smac_resource_info resources[9] = {
    [0] = {"Water", 1, 0, 0, 0}, [1] = {"Center", 3, 2, 3, 0}
};
static smac_chassis chassis[] = {
    {.name = "Foot", .speed = 1}, {.name = "Speeder", .speed = 2},
    {.name = "Hull", .speed = 2, .triad = 1}
};
static smac_reactor reactors[] = {{.power = 1}, {.power = 2}};
static smac_weapon weapons[] = {
    {.name = "Tool"}, {.name = "Probe Team", .mode = 11}, {.name = "Laser", .offense = 4},
    {.name = "Transport", .mode = 7}
};
static smac_defense defenses[] = {{.name = "Scout", .defense = 1}};
static smac_unit_proto units[] = {
    [SETTLER] = {.name = "Settler", .chassis_name = "Foot", .weapon_name = "Tool",
                 .defense_name = "Scout", .plan = 8, .cost = 4, .preq_idx = SMAC_PREQ_NONE},
    [PROBE] = {.name = "Probe", .chassis_name = "Speeder", .weapon_name = "Probe Team",
               .defense_name = "Scout", .plan = 11, .cost = 4, .preq_idx = SMAC_PREQ_NONE},
    [SEAPROBE] = {.name = "SeaProbe", .chassis_name = "Hull", .weapon_name = "Probe Team",
                  .defense_name = "Scout", .plan = 11, .cost = 4, .preq_idx = SMAC_PREQ_NONE},
    [GUARD] = {.name = "Guard", .chassis_name = "Foot", .weapon_name = "Laser",
               .defense_name = "Scout", .cost = 4, .preq_idx = SMAC_PREQ_NONE},
    [SHIP] = {.name = "Ship", .chassis_name = "Hull", .weapon_name = "Transport",
              .defense_name = "Scout", .plan = 7, .carry = 2, .cost = 4, .preq_idx = SMAC_PREQ_NONE}
};
static smac_facility facilities[] = {
    [FAC_HQ] = {.name = "Headquarters", .cost = 50, .preq_idx = SMAC_PREQ_NONE},
    [FAC_COVERT] = {.name = "Covert Ops Center", .cost = 50, .preq_idx = SMAC_PREQ_NONE},
    [FAC_BIO] = {.name = "Bioenhancement Center", .cost = 50, .preq_idx = SMAC_PREQ_NONE},
    [FAC_CMD] = {.name = "Command Center", .cost = 50, .preq_idx = SMAC_PREQ_NONE},
    [FAC_NETHACK] = {.name = "Nethack Terminus", .is_project = 1, .cost = 50, .preq_idx = SMAC_PREQ_NONE},
    [FAC_HUNTER] = {.name = "Hunter-Seeker Algorithm", .is_project = 1, .cost = 50, .preq_idx = SMAC_PREQ_NONE},
    [FAC_TELEPATHIC] = {.name = "Telepathic Matrix", .is_project = 1, .cost = 50, .preq_idx = SMAC_PREQ_NONE},
    [FAC_NODE] = {.name = "Network Node", .cost = 50, .preq_idx = SMAC_PREQ_NONE},
    [FAC_CRECHE] = {.name = "Children's Creche", .cost = 50, .preq_idx = SMAC_PREQ_NONE}
};
static smac_tech techs[] = {
    {.name = "PlaNets", .preq1_idx = SMAC_PREQ_NONE, .preq2_idx = SMAC_PREQ_NONE},
    {.name = "Poly", .flags = 0x02u, .preq1_idx = SMAC_PREQ_NONE, .preq2_idx = SMAC_PREQ_NONE},
    {.name = "BioEng", .flags = 0x10u, .preq1_idx = SMAC_PREQ_NONE, .preq2_idx = SMAC_PREQ_NONE},
    {.name = "Biogen", .flags = 0x20u, .preq1_idx = SMAC_PREQ_NONE, .preq2_idx = SMAC_PREQ_NONE},
    {.name = "SharedTech", .preq1_idx = SMAC_PREQ_NONE, .preq2_idx = SMAC_PREQ_NONE}
};
static smac_faction factions[7] = {
    {.file_stem = "FAC1"},
    {.file_stem = "FAC2", .mods = {{.kind = "MINDCONTROL", .value = "0"}}, .mod_count = 1},
    {.file_stem = "FAC3", .mods = {{.kind = "PROBECOST", .value = "75"}}, .mod_count = 1},
    {.file_stem = "FAC4"}, {.file_stem = "FAC5"}, {.file_stem = "FAC6"}, {.file_stem = "FAC7"}
};
static smac_socio_model models[SMAC_RULES_SOCIO_MODELS];
static const smac_rules rules = {
    .rules = rows, .rule_count = COUNT(rows), .resources = resources, .resource_count = COUNT(resources),
    .chassis = chassis, .chassis_count = COUNT(chassis), .reactors = reactors, .reactor_count = COUNT(reactors),
    .weapons = weapons, .weapon_count = COUNT(weapons), .defenses = defenses, .defense_count = COUNT(defenses),
    .units = units, .unit_count = COUNT(units), .facilities = facilities, .facility_count = COUNT(facilities),
    .factions = factions, .faction_count = COUNT(factions), .techs = techs, .tech_count = COUNT(techs),
    .socio_models = models, .socio_model_count = COUNT(models)
};

static smac_map synthetic_map(smac_map_tile tiles[TILES])
{
    for (size_t i = 0; i < TILES; ++i)
        tiles[i] = (smac_map_tile){{4u << 5, 0, 0, 1, 0, 0, 0x80, 0xff}};
    return (smac_map){.axis_x = SIDE, .axis_y = SIDE, .tiles = tiles, .tile_count = TILES};
}

static inline void check_round_trip(smac_world *w)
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

static inline void next_faction(smac_world *w, uint8_t faction)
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

static size_t unit_of(const smac_world *w, uint8_t faction, uint8_t plan)
{
    for (size_t i = 0; i < w->unit_count; ++i)
        if (w->units[i].alive && w->units[i].faction_id == faction &&
            w->protos[w->units[i].proto_id].plan == plan) return i;
    CHECK(0);
    return 0;
}

static inline uint32_t found(smac_world *w, int16_t x, int16_t y)
{
    size_t i = unit_of(w, w->active_faction, 8);
    uint32_t id;
    place(w, i, x, y);
    CHECK(!smac_world_found_base(w, w->units[i].id, NULL, &id));
    return id;
}

static inline void stance(smac_world *w, uint8_t a, uint8_t b, uint16_t flags)
{
    w->factions[a].diplo_flags[b] = w->factions[b].diplo_flags[a] = SMAC_DIPLO_COMMLINK | flags;
    w->factions[a].truce_turns[b] = w->factions[b].truce_turns[a] = flags == SMAC_DIPLO_TRUCE ? 15 : 0;
    smac_sim_recalc_faction_bases(w, a);
    smac_sim_recalc_faction_bases(w, b);
}

static inline uint32_t add_probe(smac_world *w, uint8_t faction, int sea, int16_t x, int16_t y)
{
    uint32_t id;
    CHECK(!smac_sim_add_unit(w, faction, sea ? SEAPROBE : PROBE, x, y, -1, &id));
    return id;
}

static inline size_t find_unit(const smac_world *w, uint32_t id)
{
    size_t index;
    CHECK(!smac_sim_find_unit_index(w, id, &index));
    return index;
}

static inline void setup(smac_world *w, uint64_t seed_val)
{
    smac_world_free(w);
    *w = (smac_world){0};
    rows[59].values[0] = 1;
    smac_map_tile tiles[TILES];
    smac_map map = synthetic_map(tiles);
    if (seed_val == 3)
        for (size_t x = 8; x <= 12; x += 2)
            tiles[6 * (SIDE / 2) + x / 2] = (smac_map_tile){{0, 0, 0, 1, 0, 0, 0x80, 0xff}};
    for (size_t i = 0; i < COUNT(models); ++i) {
        models[i].category_idx = i / 4;
        models[i].slot_idx = i % 4;
        models[i].preq_idx = SMAC_PREQ_NONE;
    }
    models[1].deltas[SMAC_SOCIO_PROBE] = 2;
    models[2].deltas[SMAC_SOCIO_PROBE] = 3;
    models[3].deltas[SMAC_SOCIO_MORALE] = 2;
    models[4].deltas[SMAC_SOCIO_PROBE] = -2;
    models[5].deltas[SMAC_SOCIO_PROBE] = -1;
    models[6].deltas[SMAC_SOCIO_PROBE] = 1;
    CHECK(!smac_world_init_from_map(w, &rules, &map, seed_val, 0x06));
    for (size_t i = 0; i < w->unit_count; ++i) {
        uint8_t f = w->units[i].faction_id;
        place(w, i, (int16_t)(4 + (f - 1) % 4 * 10), (int16_t)(4 + (f - 1) / 4 * 24));
    }
}

static void test_probe_zoc_morale_and_preconditions(void)
{
    smac_world w = {0};
    uint32_t gid, pid, enemy;
    setup(&w, 1);
    CHECK(!smac_sim_add_unit(&w, 1, GUARD, 8, 4, -1, &gid));
    pid = add_probe(&w, 1, 0, 8, 4);
    CHECK(!smac_sim_add_unit(&w, 2, GUARD, 9, 3, -1, &enemy));
    CHECK(!smac_sim_add_unit(&w, 2, GUARD, 9, 5, -1, &enemy));
    REJECT(w, smac_world_move_unit(&w, gid, SMAC_DIR_E, NULL));
    CHECK(!smac_world_move_unit(&w, pid, SMAC_DIR_E, NULL));
    size_t i = find_unit(&w, pid);
    CHECK(w.units[i].x == 10 && w.units[i].y == 4);

    setup(&w, 2);
    uint32_t b1 = found(&w, 4, 4);
    w.bases[0].facilities_mask[0] |= UINT64_C(1) << FAC_CMD;
    w.factions[1].socio[0] = 3;
    CHECK(!smac_world_set_base_prod(&w, b1, 0, PROBE));
    w.bases[0].minerals_stored = 200;
    advance(&w, 1);
    i = unit_of(&w, 1, 11);
    CHECK(w.units[i].morale == 0 && w.units[i].max_moves_thirds == 6);
    pid = w.units[i].id;
    next_faction(&w, 1);
    w.factions[1].socio[0] = 1; w.factions[1].socio[1] = 3;
    w.bases[0].facilities_mask[0] |= (UINT64_C(1) << FAC_COVERT) |
        (UINT64_C(1) << FAC_NETHACK) | (UINT64_C(1) << FAC_BIO);
    w.bases[0].minerals_stored = 200;
    CHECK(!smac_world_set_base_prod(&w, b1, 0, PROBE));
    advance(&w, 1);
    for (i = 0; i < w.unit_count; ++i)
        if (w.units[i].alive && w.units[i].faction_id == 1 && w.units[i].id != pid &&
            w.units[i].proto_id == PROBE) break;
    CHECK(i < w.unit_count && w.units[i].morale == 6 && w.units[i].max_moves_thirds == 9);

    uint32_t ship, cargo;
    setup(&w, 3);
    found(&w, 4, 4);
    next_faction(&w, 4); found(&w, 10, 4);
    next_faction(&w, 2); found(&w, 24, 12);
    next_faction(&w, 1);
    w.bases[1].pop_size = 4;
    smac_sim_adjust_workers(&w, 1);
    smac_sim_recalc_base(&w, 1);
    pid = add_probe(&w, 1, 0, 8, 4);
    CHECK(!smac_sim_add_unit(&w, 1, GUARD, 8, 4, -1, &gid));
    smac_probe_order ord = {.target_x = 10, .target_y = 4, .target_tech = -1, .target_facility = -1};
    smac_probe_result res = {0};
    REJECT_PROBE(w, gid, ord, res);
    ord.target_x = 12; REJECT_PROBE(w, pid, ord, res); ord.target_x = 10;
    CHECK(!smac_sim_add_unit(&w, 1, SHIP, 8, 6, -1, &ship));
    cargo = add_probe(&w, 1, 0, 8, 6);
    CHECK(!smac_world_board_transport(&w, cargo, ship));
    REJECT_PROBE(w, cargo, ord, res);
    ord.target_y = 6;
    place(&w, find_unit(&w, pid), 9, 5);
    REJECT_PROBE(w, pid, ord, res);
    place(&w, find_unit(&w, pid), 8, 4);
    ord.target_y = 4;
    uint32_t spid = add_probe(&w, 1, 1, 10, 6);
    CHECK(smac_world_probe_cost(&w, spid, &ord) == 0);
    w.factions[1].diplo_flags[4] |= SMAC_DIPLO_INFILTRATED;
    REJECT_PROBE(w, pid, ord, res);
    w.factions[1].diplo_flags[4] &= ~SMAC_DIPLO_INFILTRATED;
    ord.mission = SMAC_PROBE_STEAL_TECH;
    REJECT_PROBE(w, pid, ord, res);
    smac_sim_grant_tech(&w, 4, 1);
    CHECK(smac_world_probe_cost(&w, pid, &ord) == 0);
    rows[59].values[0] = 0;
    REJECT_PROBE(w, pid, ord, res);
    rows[59].values[0] = 1;
    ord.mission = SMAC_PROBE_SABOTAGE; w.bases[1].minerals_stored = 0;
    w.bases[1].facilities_mask[0] = 0;
    REJECT_PROBE(w, pid, ord, res);
    w.bases[1].minerals_stored = 10; w.bases[1].facilities_mask[0] = UINT64_C(1) << FAC_HUNTER;
    ord.target_facility = FAC_HUNTER;
    REJECT_PROBE(w, pid, ord, res);
    ord.target_facility = -1; w.bases[1].facilities_mask[0] = 0;
    CHECK(smac_world_probe_cost(&w, pid, &ord) == 0);
    ord.mission = SMAC_PROBE_DRAIN_ENERGY; w.factions[4].energy_credits = 0;
    REJECT_PROBE(w, pid, ord, res);
    w.factions[4].energy_credits = 100;
    CHECK(smac_world_probe_cost(&w, pid, &ord) == 0);
    ord.mission = SMAC_PROBE_INCITE_RIOTS;
    CHECK(smac_world_can_probe(&w, pid, &ord));
    w.bases[1].facilities_mask[0] = UINT64_C(1) << FAC_TELEPATHIC;
    REJECT_PROBE(w, pid, ord, res);
    w.bases[1].facilities_mask[0] = 0;
    ord.mission = SMAC_PROBE_ASSASSINATE; w.units[find_unit(&w, pid)].morale = 1;
    w.factions[4].research_accum = 80;
    REJECT_PROBE(w, pid, ord, res);
    w.units[find_unit(&w, pid)].morale = 3; w.factions[4].research_accum = 0;
    REJECT_PROBE(w, pid, ord, res);
    w.factions[4].research_accum = 80;
    CHECK(smac_world_probe_cost(&w, pid, &ord) == 0);
    ord.mission = SMAC_PROBE_GENETIC_PLAGUE;
    REJECT_PROBE(w, pid, ord, res);
    smac_sim_grant_tech(&w, 1, 2);
    w.bases[1].pop_size = 1;
    REJECT_PROBE(w, pid, ord, res);
    w.bases[1].pop_size = 4;
    CHECK(smac_world_probe_cost(&w, pid, &ord) == 0);
    ord.mission = SMAC_PROBE_MIND_CONTROL; w.bases[1].facilities_mask[0] = UINT64_C(1) << FAC_HQ;
    REJECT_PROBE(w, pid, ord, res);
    uint32_t pid2 = add_probe(&w, 1, 0, 22, 12);
    w.bases[2].facilities_mask[0] = 0;
    ord.target_x = 24; ord.target_y = 12;
    REJECT_PROBE(w, pid2, ord, res);
    ord.target_x = 10; ord.target_y = 4;
    w.bases[1].facilities_mask[0] = UINT64_C(1) << FAC_HUNTER;
    REJECT_PROBE(w, pid, ord, res);
    w.protos[PROBE].ability_flags |= SMAC_ABIL_ALGORITHMIC;
    CHECK(smac_world_probe_cost(&w, pid, &ord) > 0);
    w.protos[PROBE].ability_flags &= ~SMAC_ABIL_ALGORITHMIC;
    w.bases[0].facilities_mask[0] |= UINT64_C(1) << FAC_NETHACK;
    REJECT_PROBE(w, pid, ord, res);
    w.protos[PROBE].reactor_id = 1;
    CHECK(smac_world_probe_cost(&w, pid, &ord) > 0);
    w.protos[PROBE].reactor_id = 0;
    w.bases[0].facilities_mask[0] &= ~(UINT64_C(1) << FAC_NETHACK);
    w.bases[1].facilities_mask[0] = 0; w.factions[4].socio[0] = 2; w.factions[4].socio[1] = 3;
    REJECT_PROBE(w, pid, ord, res);
    w.protos[PROBE].ability_flags |= SMAC_ABIL_ALGORITHMIC;
    CHECK(smac_world_probe_cost(&w, pid, &ord) > 0);
    w.protos[PROBE].ability_flags &= ~SMAC_ABIL_ALGORITHMIC; w.factions[4].socio[0] = 0; w.factions[4].socio[1] = 3;
    int32_t c_base = smac_world_probe_cost(&w, pid, &ord);
    CHECK(c_base > 0);
    w.factions[1].energy_credits = c_base - 1;
    CHECK(!smac_world_can_probe(&w, pid, &ord));
    REJECT(w, smac_world_probe_action(&w, pid, &ord, &res));
    w.bases[1].facilities_mask[0] = UINT64_C(1) << FAC_COVERT;
    CHECK(smac_world_probe_cost(&w, pid, &ord) > c_base * 2);
    w.bases[1].facilities_mask[0] = 0; w.factions[4].socio[1] = 0;
    CHECK(smac_world_probe_cost(&w, pid, &ord) == c_base / 2);
    w.factions[4].socio[1] = 3; ord.high_security = 1;
    CHECK(smac_world_probe_cost(&w, pid, &ord) == c_base * 2);
    ord.high_security = 0; w.bases[0].facilities_mask[0] |= UINT64_C(1) << FAC_NETHACK;
    CHECK(smac_world_probe_cost(&w, pid, &ord) == c_base * 75 / 100);
    w.bases[0].facilities_mask[0] &= ~(UINT64_C(1) << FAC_NETHACK);
    uint32_t pid3 = add_probe(&w, 3, 0, 8, 4);
    w.active_faction = 3;
    CHECK(smac_world_probe_cost(&w, pid3, &ord) == c_base * 75 / 100);
    w.active_faction = 1;
    ord.mission = SMAC_PROBE_SUBVERT_UNIT; ord.target_x = 9; ord.target_y = 3;
    CHECK(!smac_sim_add_unit(&w, 4, GUARD, 9, 3, -1, &enemy));
    int32_t subvert = smac_world_probe_cost(&w, pid, &ord);
    CHECK(subvert > 0);
    w.protos[GUARD].ability_flags |= SMAC_ABIL_POLYMORPHIC;
    CHECK(smac_world_probe_cost(&w, pid, &ord) == subvert * 2);
    w.protos[GUARD].ability_flags &= ~SMAC_ABIL_POLYMORPHIC;
    CHECK(!smac_sim_add_unit(&w, 4, SHIP, 12, 6, -1, &ship));
    w.active_faction = 4;
    CHECK(!smac_world_board_transport(&w, add_probe(&w, 4, 0, 12, 6), ship));
    w.active_faction = 1;
    ord.target_x = 12; ord.target_y = 6;
    REJECT_PROBE(w, spid, ord, res);
    w.active_faction = 4;
    CHECK(!smac_sim_add_unit(&w, 4, SETTLER, 14, 2, -1, &enemy));
    CHECK(!smac_world_found_base(&w, enemy, NULL, NULL));
    w.active_faction = 1;
    place(&w, find_unit(&w, spid), 12, 2);
    ord.mission = SMAC_PROBE_INFILTRATE; ord.target_x = 14; ord.target_y = 2;
    REJECT_PROBE(w, spid, ord, res);
    smac_world_free(&w);
}

static void run_until_success(smac_world *w, int16_t px, int16_t py,
                              const smac_probe_order *ord, smac_probe_result *out)
{
    for (int attempt = 0; attempt < 16; ++attempt) {
        uint32_t pid = add_probe(w, 1, 0, px, py);
        w->units[find_unit(w, pid)].morale = 5;
        memset(out, 0, sizeof(*out));
        CHECK(!smac_world_probe_action(w, pid, ord, out));
        CHECK(out->executed);
        if (out->succeeded) return;
    }
    CHECK(0);
}

static void test_probe_missions_and_persistence(void)
{
    smac_world w = {0};
    smac_probe_result res;
    smac_probe_order ord = {.mission = SMAC_PROBE_INFILTRATE, .target_x = 10, .target_y = 4,
                            .target_tech = -1, .target_facility = -1};
    setup(&w, 7);
    found(&w, 4, 4); next_faction(&w, 4); found(&w, 10, 4); next_faction(&w, 2); found(&w, 24, 12); next_faction(&w, 1);
    w.bases[1].pop_size = 6;
    smac_sim_adjust_workers(&w, 1);
    smac_sim_recalc_base(&w, 1);
    w.factions[1].socio[0] = 1; w.factions[1].socio[1] = 3;
    w.protos[PROBE].ability_flags |= SMAC_ABIL_ALGORITHMIC;
    run_until_success(&w, 8, 4, &ord, &res);
    CHECK(smac_world_diplo_flags(&w, 1, 4) & SMAC_DIPLO_INFILTRATED);
    check_round_trip(&w);

    smac_sim_grant_tech(&w, 4, 1);
    smac_sim_grant_tech(&w, 4, 4);
    ord.mission = SMAC_PROBE_STEAL_TECH;
    ord.target_tech = 4;
    run_until_success(&w, 8, 4, &ord, &res);
    CHECK(res.stolen_tech == 4 && smac_sim_faction_has_tech(&w, 1, 4));
    ord.target_tech = -1;

    w.bases[1].minerals_stored = 25;
    w.bases[1].facilities_mask[0] |= UINT64_C(1) << FAC_NODE;
    ord.mission = SMAC_PROBE_SABOTAGE;
    run_until_success(&w, 8, 4, &ord, &res);
    CHECK(w.bases[1].minerals_stored == 0 && res.destroyed_facility == -1);
    ord.target_facility = FAC_NODE;
    run_until_success(&w, 8, 4, &ord, &res);
    CHECK(res.destroyed_facility == FAC_NODE && !smac_sim_base_has_facility(&w.bases[1], FAC_NODE));
    ord.target_facility = -1;

    w.factions[4].energy_credits = 200;
    int32_t ec1 = w.factions[1].energy_credits;
    ord.mission = SMAC_PROBE_DRAIN_ENERGY;
    run_until_success(&w, 8, 4, &ord, &res);
    CHECK(res.energy_stolen > 0 && w.factions[4].energy_credits == 200 - res.energy_stolen &&
          w.factions[1].energy_credits == ec1 + res.energy_stolen);

    ord.mission = SMAC_PROBE_INCITE_RIOTS;
    run_until_success(&w, 8, 4, &ord, &res);
    uint8_t rt = w.bases[1].probe_riot_turns;
    CHECK(rt >= 2);
    check_round_trip(&w);
    advance(&w, 7);
    CHECK(w.bases[1].probe_riot_turns == rt - 1);

    w.factions[4].research_accum = 100;
    ord.mission = SMAC_PROBE_ASSASSINATE;
    run_until_success(&w, 8, 4, &ord, &res);
    CHECK(res.research_lost > 0 && w.factions[4].research_accum == 100 - res.research_lost);

    smac_sim_grant_tech(&w, 1, 2);
    ord.mission = SMAC_PROBE_GENETIC_PLAGUE;
    run_until_success(&w, 8, 4, &ord, &res);
    CHECK(w.bases[1].pop_size == 3 && res.atrocity == 1 && w.factions[1].minor_atrocities > 0);
    check_round_trip(&w);

    uint32_t enemy;
    CHECK(!smac_sim_add_unit(&w, 4, GUARD, 10, 6, 1, &enemy));
    w.factions[1].energy_credits = 5000;
    ord.mission = SMAC_PROBE_SUBVERT_UNIT; ord.target_x = 10; ord.target_y = 6;
    run_until_success(&w, 9, 5, &ord, &res);
    CHECK(res.energy_spent > 0 && res.subverted_id == enemy &&
          w.units[find_unit(&w, enemy)].faction_id == 1 &&
          w.units[find_unit(&w, enemy)].home_base_id == -1);
    check_round_trip(&w);

    w.bases[1].facilities_mask[0] &= ~(UINT64_C(1) << FAC_HQ);
    uint32_t gar, third;
    CHECK(!smac_sim_add_unit(&w, 4, GUARD, 10, 4, -1, &gar));
    CHECK(!smac_sim_add_unit(&w, 2, GUARD, 10, 4, -1, &third));
    w.factions[1].energy_credits = 5000;
    ord.mission = SMAC_PROBE_MIND_CONTROL; ord.target_x = 10; ord.target_y = 4;
    run_until_success(&w, 8, 4, &ord, &res);
    CHECK(res.energy_spent > 0 && res.subverted_id == w.bases[1].id &&
          w.bases[1].faction_id == 1 && w.bases[1].probe_riot_turns == 0);
    CHECK(w.units[find_unit(&w, gar)].faction_id == 1 && w.units[find_unit(&w, gar)].home_base_id == 1);
    CHECK(w.units[find_unit(&w, third)].x != 10 || w.units[find_unit(&w, third)].y != 4);
    check_round_trip(&w);
    smac_world_free(&w);
}

static void test_probe_interception_and_framing(void)
{
    smac_world w = {0};
    int att_win = 0, def_win = 0;
    for (uint64_t seed = 10; seed < 60 && (!att_win || !def_win); ++seed) {
        setup(&w, seed);
        found(&w, 4, 4); next_faction(&w, 4); found(&w, 10, 4); next_faction(&w, 1);
        stance(&w, 1, 4, SMAC_DIPLO_TREATY);
        uint32_t dpid = add_probe(&w, 4, 0, 10, 4);
        uint32_t apid = add_probe(&w, 1, 0, 8, 4);
        smac_probe_order ord = {
            .mission = SMAC_PROBE_INFILTRATE,
            .target_x = 10,
            .target_y = 4,
            .target_tech = -1,
            .target_facility = -1,
        };
        smac_probe_result res = {0};
        CHECK(!smac_world_probe_action(&w, apid, &ord, &res));
        CHECK(res.executed && res.intercepted && !res.succeeded &&
              !(smac_world_diplo_flags(&w, 1, 4) & SMAC_DIPLO_INFILTRATED));
        CHECK(res.exposed == 1 && res.framed_faction == 0);
        CHECK((smac_world_diplo_flags(&w, 1, 4) & SMAC_DIPLO_VENDETTA) != 0);
        CHECK((smac_world_diplo_flags(&w, 1, 4) & SMAC_DIPLO_TREATY) == 0);
        size_t dead_idx;
        if (res.interception_won) {
            CHECK(res.interception_won == 1 && res.probe_survived == 1);
            CHECK(w.units[find_unit(&w, apid)].alive);
            CHECK(smac_sim_find_unit_index(&w, dpid, &dead_idx) != 0);
            att_win = 1;
        } else {
            CHECK(res.interception_won == 0 && res.probe_survived == 0);
            CHECK(smac_sim_find_unit_index(&w, apid, &dead_idx) != 0);
            CHECK(w.units[find_unit(&w, dpid)].alive);
            def_win = 1;
        }
        check_round_trip(&w);
        smac_world_free(&w);
    }
    CHECK(att_win && def_win);

    setup(&w, 21);
    found(&w, 4, 4); next_faction(&w, 4); found(&w, 10, 4); next_faction(&w, 1);
    stance(&w, 1, 2, 0);
    stance(&w, 1, 4, SMAC_DIPLO_TREATY);
    w.factions[4].energy_credits = 5000;
    uint32_t p = add_probe(&w, 1, 0, 8, 4);
    smac_probe_order ord = {
        .mission = SMAC_PROBE_DRAIN_ENERGY,
        .target_x = 10,
        .target_y = 4,
        .target_tech = -1,
        .target_facility = -1,
    };
    smac_probe_result res = {0};
    ord.frame_faction = 1;
    REJECT_PROBE(w, p, ord, res);
    ord.frame_faction = 4;
    REJECT_PROBE(w, p, ord, res);
    ord.frame_faction = 3;
    REJECT_PROBE(w, p, ord, res);
    ord.frame_faction = 2;
    w.units[find_unit(&w, p)].morale = 1;
    REJECT_PROBE(w, p, ord, res);

    w.units[find_unit(&w, p)].morale = 2;
    ord.high_security = 1;
    CHECK(!smac_world_probe_action(&w, p, &ord, &res) && res.executed);
    for (int i = 0; i < 40 && !res.exposed; ++i) {
        p = add_probe(&w, 1, 0, 8, 4);
        w.units[find_unit(&w, p)].morale = 2;
        w.factions[4].energy_credits = 5000;
        CHECK(!smac_world_probe_action(&w, p, &ord, &res) && res.executed);
    }

    CHECK(res.exposed == 1 && res.framed_faction == 2);
    CHECK((smac_world_diplo_flags(&w, 2, 4) & SMAC_DIPLO_VENDETTA) != 0);
    CHECK((smac_world_diplo_flags(&w, 1, 4) & SMAC_DIPLO_VENDETTA) == 0);
    CHECK((smac_world_diplo_flags(&w, 1, 4) & SMAC_DIPLO_TREATY) != 0);
    check_round_trip(&w);
    smac_world_free(&w);
}

static void test_probe_determinism(void)
{
    smac_world w1 = {0}, w2 = {0};
    smac_probe_result res1, res2;
    smac_world *worlds[] = {&w1, &w2};
    smac_probe_result *results[] = {&res1, &res2};
    smac_probe_order ord = {.target_x = 10, .target_y = 4, .target_tech = -1, .target_facility = -1};
    for (size_t i = 0; i < COUNT(worlds); ++i) {
        smac_world *w = worlds[i];
        setup(w, 0x55aa);
        found(w, 4, 4); next_faction(w, 4); found(w, 10, 4); next_faction(w, 1);
        smac_sim_grant_tech(w, 4, 1);
        w->factions[4].energy_credits = 100;
    }
    const enum smac_probe_mission missions[] = {SMAC_PROBE_STEAL_TECH, SMAC_PROBE_DRAIN_ENERGY};
    for (size_t m = 0; m < COUNT(missions); ++m) {
        ord.mission = missions[m];
        for (size_t i = 0; i < COUNT(worlds); ++i) {
            uint32_t pid = add_probe(worlds[i], 1, 0, 8, 4);
            memset(results[i], 0, sizeof(*results[i]));
            CHECK(!smac_world_probe_action(worlds[i], pid, &ord, results[i]));
        }
        CHECK(!memcmp(&res1, &res2, sizeof(res1)) && smac_world_hash(&w1) == smac_world_hash(&w2));
    }
    smac_world_free(&w1); smac_world_free(&w2);
}

int main(void)
{
    test_probe_zoc_morale_and_preconditions();
    test_probe_missions_and_persistence();
    test_probe_interception_and_framing();
    test_probe_determinism();
    return EXIT_SUCCESS;
}
