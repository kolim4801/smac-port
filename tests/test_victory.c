/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "sim/world.h"
#include "sim/internal.h"
#include "core/replay.h"
#include "native_save_fixture.h"
#include "vfs/vfs.h"

#include <limits.h>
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
enum { SIDE = 48, TILES = 1152 };
enum { SETTLER, SCOUT };
enum { TECH_ECON = 0, TECH_MIND, TECH_THRESH, TECH_TRANT };
enum { FAC_HQ = 0, FAC_TANKS, FAC_VOICE, FAC_ASCENT };

static smac_rule_row rows[70] = {
    [0] = {.col_count = 1, .is_num = {1}, .values = {3}},
    [1] = {.col_count = 1, .is_num = {1}, .values = {2}},
    [5] = {.col_count = 1, .is_num = {1}, .values = {100}},
    [6] = {.col_count = 1, .is_num = {1}, .values = {2}},
    [7] = {.col_count = 1, .is_num = {1}, .values = {10}},
    [12] = {.col_count = 1, .is_num = {1}, .values = {7}},
    [13] = {.col_count = 1, .is_num = {1}, .values = {14}},
    [20] = {.col_count = 1, .is_num = {1}, .values = {10}},
    [45] = {.col_count = 1, .is_num = {1}, .values = {20}},
    [48] = {.col_count = 1, .is_num = {1}, .values = {20}},
    [58] = {.col_count = 1, .raw = {"PlaEcon"}},
    [66] = {.col_count = 1, .is_num = {1}, .values = {2100}},
    [67] = {.col_count = 1, .is_num = {1}, .values = {2600}},
    [68] = {.col_count = 1, .is_num = {1}, .values = {2500}},
    [69] = {.col_count = 1, .is_num = {1}, .values = {1}}
};
static smac_tech techs[] = {
    [TECH_ECON] = {.name = "Planetary Economics", .id = "PlaEcon", .ai = {0, 0, 1, 0},
                   .flags = 0x04u, .preq1_idx = SMAC_PREQ_NONE, .preq2_idx = SMAC_PREQ_NONE},
    [TECH_MIND] = {.name = "Mind/Machine", .id = "MindMac", .ai = {0, 1, 0, 0},
                   .preq1_idx = SMAC_PREQ_NONE, .preq2_idx = SMAC_PREQ_NONE},
    [TECH_THRESH] = {.name = "Threshold", .id = "Thresh", .ai = {0, 1, 0, 0},
                     .preq1_idx = SMAC_PREQ_NONE, .preq2_idx = SMAC_PREQ_NONE},
    [TECH_TRANT] = {.name = "Transcendent Thought", .id = "TranT", .ai = {0, 1, 0, 0},
                    .preq1_idx = TECH_THRESH, .preq2_idx = SMAC_PREQ_NONE}
};
static smac_resource_info resources[9] = {
    [1] = {.name = "Center", .nutrients = 2, .minerals = 2, .energy = 1},
    [2] = {.name = "Flat", .nutrients = 2, .minerals = 1, .energy = 1}
};
static smac_chassis chassis[] = {{.name = "Foot", .speed = 1, .preq_idx = SMAC_PREQ_NONE}};
static smac_reactor reactors[] = {{.name = "Fission", .power = 1, .preq_idx = SMAC_PREQ_NONE}};
static smac_weapon weapons[] = {
    {.name = "Tool", .preq_idx = SMAC_PREQ_NONE},
    {.name = "Hand", .offense = 1, .preq_idx = SMAC_PREQ_NONE}
};
static smac_defense defenses[] = {{.name = "Scout", .defense = 1, .preq_idx = SMAC_PREQ_NONE}};
static smac_unit_proto units[] = {
    [SETTLER] = {.name = "Settler", .chassis_name = "Foot", .weapon_name = "Tool",
                 .defense_name = "Scout", .plan = 8, .cost = 4, .preq_idx = SMAC_PREQ_NONE},
    [SCOUT] = {.name = "Scout", .chassis_name = "Foot", .weapon_name = "Hand",
               .defense_name = "Scout", .cost = 2, .preq_idx = SMAC_PREQ_NONE}
};
static smac_facility facilities[] = {
    [FAC_HQ] = {.name = "Headquarters", .cost = 5, .maint = 0, .preq_idx = SMAC_PREQ_NONE},
    [FAC_TANKS] = {.name = "Recycling Tanks", .cost = 4, .preq_idx = SMAC_PREQ_NONE},
    [FAC_VOICE] = {.name = "The Voice of Planet", .cost = 60,
                   .is_project = 1, .preq_idx = TECH_THRESH},
    [FAC_ASCENT] = {.name = "The Ascent to Transcendence", .cost = 200,
                    .is_project = 1, .preq_idx = TECH_THRESH}
};
static smac_proposal proposals[SMAC_PROPOSAL_COUNT] = {
    [SMAC_PROPOSAL_ELECT_GOVERNOR] = {.preq_idx = SMAC_PREQ_NONE},
    [SMAC_PROPOSAL_SUPREME_LEADER] = {.preq_idx = TECH_MIND},
    [SMAC_PROPOSAL_SALVAGE_CORE] = {.preq_idx = SMAC_PREQ_NONE},
    [SMAC_PROPOSAL_GLOBAL_TRADE_PACT] = {.preq_idx = SMAC_PREQ_NONE},
    [SMAC_PROPOSAL_REPEAL_TRADE_PACT] = {.preq_idx = SMAC_PREQ_NONE},
    [SMAC_PROPOSAL_LAUNCH_SOLAR_SHADE] = {.preq_idx = SMAC_PREQ_NONE},
    [SMAC_PROPOSAL_INCREASE_SOLAR_SHADE] = {.preq_idx = SMAC_PREQ_NONE},
    [SMAC_PROPOSAL_MELT_POLAR_CAPS] = {.preq_idx = SMAC_PREQ_NONE},
    [SMAC_PROPOSAL_REPEAL_CHARTER] = {.preq_idx = SMAC_PREQ_NONE},
    [SMAC_PROPOSAL_REINSTATE_CHARTER] = {.preq_idx = SMAC_PREQ_NONE}
};
static smac_citizen citizens[] = {
    {.singular = "Worker", .preq_idx = SMAC_PREQ_NONE, .obsolete_idx = -1}
};
static smac_terrain_order terrain[20];
static smac_faction factions[] = {
    {.file_stem = "FAC1"}, {.file_stem = "FAC2"}, {.file_stem = "FAC3"},
    {.file_stem = "FAC4"}, {.file_stem = "FAC5"}, {.file_stem = "FAC6"},
    {.file_stem = "FAC7"}
};
static smac_socio_model models[] = {{.name = "Frontier", .preq_idx = SMAC_PREQ_NONE}};
static const smac_rules rules = {
    .rules = rows, .rule_count = COUNT(rows), .resources = resources, .resource_count = COUNT(resources),
    .chassis = chassis, .chassis_count = COUNT(chassis), .reactors = reactors, .reactor_count = COUNT(reactors),
    .weapons = weapons, .weapon_count = COUNT(weapons), .defenses = defenses, .defense_count = COUNT(defenses),
    .units = units, .unit_count = COUNT(units), .facilities = facilities, .facility_count = COUNT(facilities),
    .citizens = citizens, .citizen_count = COUNT(citizens), .terrain = terrain, .terrain_count = COUNT(terrain),
    .factions = factions, .faction_count = COUNT(factions), .techs = techs, .tech_count = COUNT(techs),
    .socio_models = models, .socio_model_count = COUNT(models),
    .proposals = proposals, .proposal_count = COUNT(proposals)
};

static smac_map synthetic_map(smac_map_tile tiles[TILES])
{
    for (size_t i = 0; i < TILES; ++i)
        tiles[i] = (smac_map_tile){{4u << 5, 0, 0, 1, 0, 0, 0x80, 0xff}};
    return (smac_map){.axis_x = SIDE, .axis_y = SIDE, .tiles = tiles, .tile_count = TILES};
}

static void rewrite_native_checksum(uint8_t *buf, size_t len)
{
    struct smac_replay hash;
    smac_replay_init(&hash);
    CHECK(len >= 8);
    len -= 8;
    smac_replay_mix_mem(&hash, buf, len);
    uint64_t digest = smac_replay_digest(&hash);
    for (unsigned i = 0; i < 8; ++i) buf[len + i] = (uint8_t)(digest >> (8 * i));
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

static size_t unit_of(const smac_world *w, uint8_t faction, uint8_t plan)
{
    for (size_t i = 0; i < w->unit_count; ++i)
        if (w->units[i].alive && w->units[i].faction_id == faction &&
            w->protos[w->units[i].proto_id].plan == plan) return i;
    CHECK(0);
    return 0;
}

static void stance(smac_world *w, uint8_t a, uint8_t b, uint16_t flags)
{
    w->factions[a].diplo_flags[b] = w->factions[b].diplo_flags[a] = SMAC_DIPLO_COMMLINK | flags;
    w->factions[a].truce_turns[b] = w->factions[b].truce_turns[a] = flags == SMAC_DIPLO_TRUCE ? 15 : 0;
    smac_sim_recalc_faction_bases(w, a);
    smac_sim_recalc_faction_bases(w, b);
}

static void setup(smac_world *w, uint8_t human_mask)
{
    smac_world_free(w);
    *w = (smac_world){0};
    smac_map_tile tiles[TILES];
    smac_map map = synthetic_map(tiles);
    for (size_t i = 0; i < COUNT(terrain); ++i)
        terrain[i].preq_idx = terrain[i].sea_preq_idx = SMAC_PREQ_DISABLE;
    CHECK(!smac_world_init_from_map(w, &rules, &map, UINT64_C(0x123456789abcdef0), human_mask));
    for (size_t i = 0; i < w->unit_count; ++i) {
        uint8_t f = w->units[i].faction_id;
        place(w, i, (int16_t)(4 + (f - 1) % 4 * 10), (int16_t)(4 + (f - 1) / 4 * 24));
    }
}

static void remove_colonies(smac_world *w, uint8_t first)
{
    for (size_t i = 0; i < w->unit_count; ++i)
        if (w->units[i].alive && w->units[i].faction_id >= first &&
            w->protos[w->units[i].proto_id].plan == 8)
            smac_sim_kill_unit(w, &w->units[i]);
    smac_sim_check_eliminations(w);
}

static uint32_t add_base(smac_world *w, uint8_t faction, int16_t x, uint8_t pop)
{
    uint32_t id;
    CHECK(!smac_sim_add_base(w, faction, x, 12, "Outpost", pop, &id));
    return id;
}

static smac_sim_base *base(smac_world *w, uint32_t id)
{
    size_t i;
    CHECK(!smac_sim_find_base_index(w, id, &i));
    return &w->bases[i];
}

static smac_score_report score(const smac_world *w, uint8_t faction)
{
    smac_score_report result;
    CHECK(!smac_world_compute_score(w, faction, &result));
    return result;
}

static void test_conquest_and_cooperative_conquest(void)
{
    smac_world w = {0};
    setup(&w, 0x02);
    REJECT(w, smac_world_set_game_rules(&w, UINT32_C(0x80000000)));
    uint32_t no_conquest = SMAC_RULE_DEFAULT_VICTORY & ~SMAC_RULE_VICTORY_CONQUEST;
    CHECK(!smac_world_set_game_rules(&w, no_conquest));
    CHECK(w.game_rules == no_conquest);
    remove_colonies(&w, 2);
    CHECK(smac_world_faction_alive(&w, 1) && !smac_world_faction_alive(&w, 2));
    CHECK(!smac_world_check_victory(&w) && w.victory_type == SMAC_VICTORY_NONE);
    CHECK(!smac_world_set_game_rules(&w, SMAC_RULE_DEFAULT_VICTORY));
    CHECK(smac_world_check_victory(&w) == 1);
    CHECK(w.victory_type == SMAC_VICTORY_CONQUEST && w.victory_faction == 1);
    CHECK(w.victory_winners_mask == (1u << 1));
    CHECK(score(&w, 1).victory_bonus == 1000 - 2 * (int32_t)w.victory_turn);

    setup(&w, 0x06);
    remove_colonies(&w, 3);
    add_base(&w, 2, 14, 2);
    stance(&w, 1, 2, SMAC_DIPLO_VENDETTA);
    next_faction(&w, 2);
    const smac_diplo_offer surrender = {
        .kind = SMAC_OFFER_SURRENDER, .from_faction = 2, .to_faction = 1,
        .give_tech = -1, .want_tech = -1
    };
    uint32_t offer_id;
    CHECK(!smac_world_propose_diplomacy(&w, &surrender, &offer_id, NULL));
    next_faction(&w, 1);
    CHECK(!smac_world_respond_offer(&w, offer_id, 1));
    CHECK(w.victory_type == SMAC_VICTORY_CONQUEST && w.victory_faction == 1);
    CHECK(w.victory_winners_mask == (1u << 1));
    CHECK(score(&w, 1).surrendered_citizens == 2);

    setup(&w, 0x02);
    remove_colonies(&w, 5);
    add_base(&w, 1, 4, 2);
    add_base(&w, 2, 14, 3);
    add_base(&w, 3, 24, 5);
    for (uint8_t a = 1; a <= 4; ++a)
        for (uint8_t b = a + 1; b <= 4; ++b)
            stance(&w, a, b, SMAC_DIPLO_PACT);
    CHECK(!smac_world_check_victory(&w));
    remove_colonies(&w, 4);
    CHECK(w.victory_type == SMAC_VICTORY_CONQUEST && w.victory_faction == 3);
    CHECK(w.victory_winners_mask == 0x0e && smac_world_is_cooperative_victory(&w) == 1);
    int32_t pool = 1000 - 2 * (int32_t)w.victory_turn;
    CHECK(score(&w, 1).victory_bonus == 2 * pool / 10);
    CHECK(score(&w, 2).victory_bonus == 3 * pool / 10);
    CHECK(score(&w, 3).victory_bonus == 5 * pool / 10);
    smac_world_free(&w);
}

static void test_economic_victory_and_hq_foil(void)
{
    smac_world w = {0};
    setup(&w, 0x06);
    remove_colonies(&w, 4);
    uint32_t hq = add_base(&w, 1, 4, 1);
    uint32_t spare = add_base(&w, 1, 34, 1);
    CHECK(smac_world_corner_market_cost(&w, 1) == 1000);
    uint32_t ally = add_base(&w, 2, 14, 2);
    uint32_t rival = add_base(&w, 3, 24, 2);
    CHECK(!smac_world_can_corner_market(&w, 1));
    smac_sim_grant_tech(&w, 1, TECH_ECON);
    base(&w, hq)->facilities_mask[0] &= ~(UINT64_C(1) << FAC_HQ);
    CHECK(!smac_world_can_corner_market(&w, 1));
    base(&w, hq)->facilities_mask[0] |= UINT64_C(1) << FAC_HQ;
    CHECK(!smac_world_set_game_rules(&w, SMAC_RULE_DEFAULT_VICTORY & ~SMAC_RULE_VICTORY_ECONOMIC));
    CHECK(!smac_world_can_corner_market(&w, 1));
    CHECK(!smac_world_set_game_rules(&w, SMAC_RULE_DEFAULT_VICTORY & ~SMAC_RULE_VICTORY_COOPERATIVE));
    stance(&w, 1, 2, SMAC_DIPLO_PACT);
    int32_t full_cost = smac_world_corner_market_cost(&w, 1);
    CHECK(!smac_world_set_game_rules(&w, SMAC_RULE_DEFAULT_VICTORY));
    int32_t cost = smac_world_corner_market_cost(&w, 1);
    CHECK(full_cost > cost && cost > 1000);
    CHECK(smac_world_can_corner_market(&w, 1));
    w.factions[1].energy_credits = cost - 1;
    REJECT(w, smac_world_corner_market(&w));
    w.factions[1].energy_credits = cost + 17;
    CHECK(!smac_world_corner_market(&w));
    CHECK(w.turn == 1 && w.corner_market_faction == 1 && w.corner_market_turn == 21);
    CHECK(w.factions[1].energy_credits == 17);

    stance(&w, 1, 3, 0);
    next_faction(&w, 3);
    CHECK(!smac_world_ai_take_turn(&w, NULL));
    CHECK(smac_world_diplo_flags(&w, 3, 1) & SMAC_DIPLO_VENDETTA);
    next_faction(&w, 1);
    int32_t credits = w.factions[1].energy_credits;
    CHECK(!smac_world_obliterate_base(&w, hq));
    CHECK(smac_world_faction_alive(&w, 1) && base(&w, spare)->alive);
    CHECK(w.corner_market_faction == 0 && w.corner_market_turn == 0);
    CHECK(w.factions[1].energy_credits == credits);

    base(&w, spare)->facilities_mask[0] |= UINT64_C(1) << FAC_HQ;
    w.factions[1].energy_credits = smac_world_corner_market_cost(&w, 1);
    CHECK(!smac_world_corner_market(&w));
    uint32_t deadline = w.corner_market_turn;
    CHECK(deadline == w.turn + 20);
    while (w.turn < deadline) {
        CHECK(w.victory_type == SMAC_VICTORY_NONE);
        advance(&w, 1);
    }
    CHECK(w.victory_type == SMAC_VICTORY_ECONOMIC && w.victory_faction == 1);
    CHECK(w.victory_turn == deadline && w.victory_winners_mask == 0x06);
    int32_t bonus = 1200 - 2 * (int32_t)w.victory_turn;
    smac_score_report primary = score(&w, 1);
    CHECK(primary.victory_bonus == bonus);
    CHECK(primary.pact_citizens == base(&w, ally)->pop_size && primary.pact_citizens > 0);
    CHECK(primary.other_citizens == base(&w, rival)->pop_size / 2);
    CHECK(score(&w, 2).victory_bonus == bonus / 2);
    smac_world_free(&w);
}

static void setup_council_defiance(smac_world *w, uint8_t last_faction,
                                  uint32_t *leader_base, uint32_t *defiant_base)
{
    setup(w, 0x02);
    remove_colonies(w, last_faction + 1);
    *leader_base = add_base(w, 1, 4, 12);
    add_base(w, 2, 14, 2);
    *defiant_base = add_base(w, 3, 24, 3);
    smac_sim_grant_tech(w, 1, TECH_MIND);
    stance(w, 1, 2, SMAC_DIPLO_PACT);
    stance(w, 1, 3, 0);
    stance(w, 2, 3, 0);
    w->factions[3].diplo_flags[1] |= SMAC_DIPLO_ATROCITY_VICTIM;
    w->factions[1].energy_credits = 100;
    if (last_faction == 4) {
        add_base(w, 4, 34, 1);
        stance(w, 1, 4, SMAC_DIPLO_TREATY);
        stance(w, 2, 4, 0);
        stance(w, 3, 4, 0);
        w->factions[4].attitude[1] = 30;
    }
}

static void elect_defied_leader(smac_world *w)
{
    CHECK(smac_world_can_convene_council(w, 1, SMAC_PROPOSAL_SUPREME_LEADER));
    CHECK(!smac_world_convene_council(w, SMAC_PROPOSAL_SUPREME_LEADER));
    CHECK(w->council.candidate_a == 1 && w->council.candidate_b == 3);
    CHECK(!smac_world_cast_council_vote(w, 1));
    CHECK(w->council.last_passed == 1);
    CHECK(w->council_supreme_leader == 1);
    CHECK(w->council_defied_mask == (1u << 3));
    CHECK(w->victory_type == SMAC_VICTORY_NONE);
}

static void test_diplomatic_victory_and_council_defiance(void)
{
    smac_world w = {0};
    uint32_t leader_base, defiant_base;
    setup_council_defiance(&w, 4, &leader_base, &defiant_base);

    CHECK(!smac_world_set_game_rules(&w, SMAC_RULE_DEFAULT_VICTORY & ~SMAC_RULE_VICTORY_DIPLOMATIC));
    CHECK(!smac_world_can_convene_council(&w, 1, SMAC_PROPOSAL_SUPREME_LEADER));
    CHECK(!smac_world_set_game_rules(&w, SMAC_RULE_DEFAULT_VICTORY));

    elect_defied_leader(&w);
    CHECK((smac_world_diplo_flags(&w, 1, 3) & SMAC_DIPLO_VENDETTA) &&
          (smac_world_diplo_flags(&w, 2, 3) & SMAC_DIPLO_VENDETTA));
    check_round_trip(&w);
    next_faction(&w, 3);
    smac_sim_kill_unit(&w, &w.units[unit_of(&w, 3, 8)]);
    CHECK(!smac_world_obliterate_base(&w, defiant_base));
    CHECK(!smac_world_faction_alive(&w, 3));
    CHECK(smac_world_faction_alive(&w, 4));
    CHECK(!(smac_world_diplo_flags(&w, 1, 4) & SMAC_DIPLO_PACT));
    CHECK(w.council_supreme_leader == 0 && w.council_defied_mask == 0);
    CHECK(w.victory_type == SMAC_VICTORY_DIPLOMATIC && w.victory_faction == 1);
    CHECK(w.victory_winners_mask == 0x06);

    setup_council_defiance(&w, 4, &leader_base, &defiant_base);
    elect_defied_leader(&w);
    next_faction(&w, 3);
    const smac_diplo_offer surrender = {
        .kind = SMAC_OFFER_SURRENDER, .from_faction = 3, .to_faction = 1,
        .give_tech = -1, .want_tech = -1
    };
    uint32_t offer_id;
    CHECK(!smac_world_propose_diplomacy(&w, &surrender, &offer_id, NULL));
    next_faction(&w, 1);
    CHECK(!smac_world_respond_offer(&w, offer_id, 1));
    CHECK(w.council_supreme_leader == 0 && w.council_defied_mask == 0);
    CHECK(w.victory_type == SMAC_VICTORY_DIPLOMATIC && w.victory_faction == 1);

    setup_council_defiance(&w, 3, &leader_base, &defiant_base);
    elect_defied_leader(&w);
    smac_sim_kill_unit(&w, &w.units[unit_of(&w, 1, 8)]);
    CHECK(!smac_world_obliterate_base(&w, leader_base));
    CHECK(!smac_world_faction_alive(&w, 1));
    CHECK(w.council_supreme_leader == 0 && w.council_defied_mask == 0);

    setup(&w, 0x02);
    remove_colonies(&w, 4);
    add_base(&w, 1, 4, 12);
    add_base(&w, 2, 14, 2);
    add_base(&w, 3, 24, 3);
    smac_sim_grant_tech(&w, 1, TECH_MIND);
    stance(&w, 1, 2, SMAC_DIPLO_PACT);
    stance(&w, 1, 3, SMAC_DIPLO_TREATY);
    stance(&w, 2, 3, 0);
    w.factions[3].attitude[1] = 30;
    CHECK(!smac_world_convene_council(&w, SMAC_PROPOSAL_SUPREME_LEADER));
    CHECK(w.council.candidate_a == 1 && w.council.candidate_b == 3);
    CHECK(!smac_world_cast_council_vote(&w, 1));
    CHECK(w.victory_type == SMAC_VICTORY_DIPLOMATIC && w.victory_faction == 1);
    CHECK(w.victory_winners_mask == 0x06 && smac_world_is_cooperative_victory(&w));

    int32_t bonus = 1200 - 2 * (int32_t)w.victory_turn;
    smac_score_report s1 = score(&w, 1), s2 = score(&w, 2);
    CHECK(s1.victory_bonus == bonus);
    CHECK(s1.pact_citizens == 2 && s1.other_citizens == 1 && s2.victory_bonus == bonus / 2);

    setup(&w, 0x0e);
    remove_colonies(&w, 4);
    uint32_t elim_base;
    CHECK(!smac_sim_add_base(&w, 1, 4, 4, "Outpost", 4, NULL));
    CHECK(!smac_sim_add_base(&w, 2, 14, 4, "Outpost", 4, NULL));
    CHECK(!smac_sim_add_base(&w, 3, 24, 4, "Outpost", 4, &elim_base));
    stance(&w, 1, 2, SMAC_DIPLO_COMMLINK);
    stance(&w, 1, 3, SMAC_DIPLO_COMMLINK);
    stance(&w, 2, 3, SMAC_DIPLO_COMMLINK);
    CHECK(!smac_world_convene_council(&w, SMAC_PROPOSAL_GLOBAL_TRADE_PACT));
    CHECK(!smac_world_cast_council_vote(&w, 1));
    next_faction(&w, 2);
    CHECK(!smac_world_cast_council_vote(&w, 1));
    CHECK(w.council.session_active == 1);

    next_faction(&w, 3);
    for (size_t i = 0; i < w.unit_count; ++i)
        if (w.units[i].alive && w.units[i].faction_id == 3 &&
            w.protos[w.units[i].proto_id].plan == 8)
            smac_sim_kill_unit(&w, &w.units[i]);
    CHECK(!smac_world_obliterate_base(&w, elim_base));
    CHECK(!smac_world_faction_alive(&w, 3));
    CHECK(w.council.session_active == 0);
    CHECK(w.council.last_passed == 1);
    CHECK(w.council.global_trade_pact == 1);
    check_round_trip(&w);
    smac_world_free(&w);
}

static void test_transcendence_and_repeatable_trant(void)
{
    smac_world w = {0};
    setup(&w, 0x02);
    remove_colonies(&w, 4);
    uint32_t b1 = add_base(&w, 1, 4, 3);
    uint32_t b2 = add_base(&w, 2, 14, 2);
    add_base(&w, 3, 24, 1);
    stance(&w, 1, 2, SMAC_DIPLO_PACT);
    smac_sim_grant_tech(&w, 1, TECH_THRESH);
    CHECK(!smac_world_base_can_build(&w, b1, 1, FAC_ASCENT));

    smac_sim_grant_tech(&w, 2, TECH_THRESH);
    base(&w, b2)->prod_is_facility = 1;
    base(&w, b2)->prod_id = FAC_VOICE;
    base(&w, b2)->minerals_stored = 10000;
    next_faction(&w, 2);
    advance(&w, 1);
    CHECK(smac_sim_base_has_facility(base(&w, b2), FAC_VOICE));
    CHECK(w.victory_type == SMAC_VICTORY_NONE);
    CHECK(smac_world_base_can_build(&w, b1, 1, FAC_ASCENT));
    CHECK(!smac_world_set_game_rules(&w, SMAC_RULE_DEFAULT_VICTORY & ~SMAC_RULE_VICTORY_TRANSCENDENCE));
    CHECK(!smac_world_base_can_build(&w, b1, 1, FAC_ASCENT));
    CHECK(!smac_world_set_game_rules(&w, SMAC_RULE_DEFAULT_VICTORY));

    smac_sim_grant_tech(&w, 1, TECH_ECON);
    smac_sim_grant_tech(&w, 1, TECH_MIND);
    CHECK(!smac_sim_faction_has_tech(&w, 1, TECH_TRANT));
    CHECK(w.factions[1].transcendent_thoughts == 0);
    next_faction(&w, 1);
    w.factions[1].research_target = TECH_TRANT;
    w.factions[1].research_accum = 200;
    advance(&w, 1);
    uint16_t thoughts = w.factions[1].transcendent_thoughts;
    CHECK(thoughts >= 1 && smac_sim_faction_has_tech(&w, 1, TECH_TRANT));
    next_faction(&w, 1);
    w.factions[1].research_accum = 200;
    advance(&w, 1);
    CHECK(w.factions[1].transcendent_thoughts > thoughts);

    next_faction(&w, 1);
    base(&w, b1)->prod_is_facility = 1;
    base(&w, b1)->prod_id = FAC_ASCENT;
    base(&w, b1)->minerals_stored = 10000;
    advance(&w, 1);
    CHECK(w.victory_type == SMAC_VICTORY_TRANSCENDENCE && w.victory_faction == 1 &&
          w.victory_winners_mask == 0x06);
    int32_t pool = 2000 - 2 * (int32_t)w.victory_turn;
    smac_score_report s1 = score(&w, 1), s2 = score(&w, 2);
    int32_t pop1 = s1.own_citizens, pop2 = s2.own_citizens;
    CHECK(pop1 > 0 && pop2 > 0);
    CHECK(s1.victory_bonus == pop1 * pool / (pop1 + pop2) &&
          s2.victory_bonus == pop2 * pool / (pop1 + pop2));
    CHECK(s1.transcendent_points == 10 * (int32_t)w.factions[1].transcendent_thoughts &&
          w.factions[1].transcendent_thoughts >= 2);
    smac_world_free(&w);
}

static void test_time_retirement_defeat_continue_and_scoring(void)
{
    smac_world w = {0};
    setup(&w, 0x02);
    remove_colonies(&w, 3);
    add_base(&w, 1, 4, 4);
    add_base(&w, 2, 14, 2);
    w.factions[1].difficulty = 2;
    CHECK(smac_world_mandatory_retirement_year(&w) == 2600);
    w.year = 2579;
    CHECK(smac_world_retirement_warning_years(&w) == 0);
    w.year = 2580;
    CHECK(smac_world_retirement_warning_years(&w) == 20);
    w.year = 2599;
    CHECK(smac_world_retirement_warning_years(&w) == 1);

    w.factions[1].difficulty = 3;
    CHECK(smac_world_mandatory_retirement_year(&w) == 2500);
    w.year = 2480;
    CHECK(smac_world_retirement_warning_years(&w) == 20);
    w.year = 2499;
    advance(&w, 2);
    CHECK(w.year == 2500 && w.victory_type == SMAC_VICTORY_TIME && w.victory_faction == 1);
    CHECK(smac_world_retirement_warning_years(&w) == 0 && smac_world_can_continue(&w));

    CHECK(!smac_world_continue_after_victory(&w));
    CHECK(w.game_continued == 1 && !smac_world_can_continue(&w));
    advance(&w, 2);
    CHECK(w.victory_type == SMAC_VICTORY_TIME && w.game_continued == 1);

    CHECK(!smac_world_retire(&w, 1));
    CHECK(w.victory_type == SMAC_VICTORY_RETIREMENT && w.victory_faction == 1);
    CHECK(w.game_continued == 0 && !smac_world_can_continue(&w));
    CHECK(score(&w, 1).own_citizens >= 4);

    setup(&w, 0x06);
    remove_colonies(&w, 4);
    uint32_t retired_base = add_base(&w, 1, 4, 2);
    add_base(&w, 2, 14, 2);
    add_base(&w, 3, 24, 2);
    CHECK(!smac_world_retire(&w, 1));
    CHECK(w.factions[1].is_human == 0 && w.factions[1].hotseat_seat == 0);
    CHECK(w.factions[1].eliminated == 0 && w.victory_type == SMAC_VICTORY_NONE);
    CHECK(w.active_faction == 1 && w.active_seat_player == 0);
    CHECK(base(&w, retired_base)->alive);
    smac_ai_turn_stats ai_stats = {0};
    CHECK(!smac_world_ai_take_turn(&w, &ai_stats));
    CHECK(!smac_world_end_turn(&w));
    CHECK(w.active_faction == 2 && w.active_seat_player == 2);
    CHECK(!smac_world_retire(&w, 2));
    CHECK(w.victory_type == SMAC_VICTORY_RETIREMENT && w.victory_faction == 2);

    setup(&w, 0x02);
    remove_colonies(&w, 3);
    uint32_t hb = add_base(&w, 1, 4, 2);
    add_base(&w, 2, 14, 2);
    smac_sim_kill_unit(&w, &w.units[unit_of(&w, 1, 8)]);
    CHECK(smac_world_faction_alive(&w, 1));
    CHECK(!smac_world_obliterate_base(&w, hb));
    CHECK(!smac_world_faction_alive(&w, 1));
    CHECK(w.victory_type == SMAC_VICTORY_DEFEAT && w.victory_faction == 0 &&
          !smac_world_can_continue(&w));

    setup(&w, 0x02);
    remove_colonies(&w, 5);
    uint32_t b1 = add_base(&w, 1, 4, 4);
    add_base(&w, 2, 14, 2);
    add_base(&w, 3, 24, 3);
    add_base(&w, 4, 34, 5);
    smac_sim_grant_tech(&w, 1, TECH_ECON);
    smac_sim_grant_tech(&w, 1, TECH_THRESH);
    w.factions[1].transcendent_thoughts = 1;
    base(&w, b1)->facilities_mask[0] |= (UINT64_C(1) << FAC_TANKS) | (UINT64_C(1) << FAC_VOICE);
    stance(&w, 1, 2, SMAC_DIPLO_PACT);
    w.factions[3].diplo_flags[1] |= SMAC_DIPLO_COMMLINK | SMAC_DIPLO_PACT | SMAC_DIPLO_SURRENDERED;
    w.factions[1].diplo_flags[3] |= SMAC_DIPLO_COMMLINK | SMAC_DIPLO_PACT;
    stance(&w, 1, 4, SMAC_DIPLO_TREATY);
    smac_sim_recalc_faction_bases(&w, 1);
    int32_t comm = smac_world_base_commerce(&w, b1);
    CHECK(comm > 0);
    w.turn = 10;
    w.victory_type = SMAC_VICTORY_ECONOMIC;
    w.victory_faction = 1;
    w.victory_turn = 10;
    w.victory_winners_mask = 0x06;
    smac_score_report rep = score(&w, 1);
    CHECK(rep.own_citizens == 4 && rep.pact_citizens == 2 && rep.other_citizens == 2);
    CHECK(rep.surrendered_citizens == 3 && rep.commerce_points == comm);
    CHECK(rep.tech_points == 2 && rep.transcendent_points == 10 && rep.project_points == 25);
    CHECK(rep.victory_bonus == 1180 && !rep.iron_man_bonus);
    int32_t raw = rep.own_citizens + rep.pact_citizens + rep.other_citizens +
                  rep.surrendered_citizens + rep.commerce_points + rep.tech_points +
                  rep.transcendent_points + rep.project_points + rep.victory_bonus;
    CHECK(rep.total_score == raw);
    CHECK(!smac_world_set_game_rules(&w, SMAC_RULE_DEFAULT_VICTORY | SMAC_RULE_IRON_MAN));
    smac_score_report iron = score(&w, 1);
    CHECK(iron.iron_man == 1 && iron.iron_man_bonus == raw && iron.total_score == 2 * raw);
    for (uint8_t d = 0; d < SMAC_RULES_DIFF_LEVELS; ++d) {
        w.factions[1].difficulty = d;
        smac_score_report dr = score(&w, 1);
        CHECK(dr.rating_percent == (int32_t)((int64_t)dr.total_score * (25 * (d + 2)) / 1000));
    }

    setup(&w, 0x06);
    remove_colonies(&w, 4);
    add_base(&w, 2, 14, 2);
    add_base(&w, 3, 24, 2);
    /* Defer elimination until the round rolls over. */
    w.turn = 0;
    smac_sim_kill_unit(&w, &w.units[unit_of(&w, 1, 8)]);
    w.turn = 1;
    next_faction(&w, 3);
    CHECK(!smac_world_end_turn(&w));
    CHECK(w.turn == 2 && w.factions[1].eliminated == 1 &&
          w.victory_type == SMAC_VICTORY_NONE && w.active_faction == 2 &&
          w.active_seat_player == 2);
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
                byte += 'a' - 'A';
            hash ^= byte;
            hash *= UINT64_C(1099511628211);
        }
        if (hash == want)
            return path;
    }
    return NULL;
}

static void test_persistence_v6_v5_compat_and_owner_smoke(void)
{
    enum {
        HEADER_BYTES = 105, CHECKSUM_BYTES = 8,
        DIPLO_TAIL_BYTES = 1368
    };
    smac_world w = {0};
    setup(&w, 0x02);
    remove_colonies(&w, 4);
    uint32_t hq = add_base(&w, 1, 4, 2);
    CHECK(smac_sim_base_has_facility(base(&w, hq), FAC_HQ));
    add_base(&w, 2, 14, 2);
    smac_sim_grant_tech(&w, 1, TECH_ECON);
    w.factions[1].energy_credits = 5000;
    CHECK(!smac_world_corner_market(&w));
    check_round_trip(&w);

    uint8_t *buf;
    size_t len;
    CHECK(!smac_world_save_native(&w, &buf, &len));
    CHECK(len >= HEADER_BYTES + DIPLO_TAIL_BYTES + CHECKSUM_BYTES);
    size_t tail_end = len - CHECKSUM_BYTES - 4;
    buf[tail_end - 21] = SMAC_VICTORY_COUNT;
    rewrite_native_checksum(buf, len);
    REJECT(w, smac_world_load_native(buf, len, &rules, &w));
    buf[tail_end - 21] = SMAC_VICTORY_NONE;

    buf[tail_end - 16] = 0x80u;
    rewrite_native_checksum(buf, len);
    REJECT(w, smac_world_load_native(buf, len, &rules, &w));
    buf[tail_end - 16] = (uint8_t)(w.game_rules >> 24);

    uint8_t *cturn = buf + tail_end - 8;
    uint8_t saved_cturn[4];
    memcpy(saved_cturn, cturn, sizeof saved_cturn);
    memset(cturn, 0, sizeof saved_cturn);
    rewrite_native_checksum(buf, len);
    REJECT(w, smac_world_load_native(buf, len, &rules, &w));
    memcpy(cturn, saved_cturn, sizeof saved_cturn);

    size_t faction_start = HEADER_BYTES + 13 * w.tile_count;
    size_t eliminated_1 = faction_start + NATIVE_FACTION_BYTES_V12 + NATIVE_FACTION_BYTES_V11 - 2;
    buf[eliminated_1] = 2;
    rewrite_native_checksum(buf, len);
    REJECT(w, smac_world_load_native(buf, len, &rules, &w));
    buf[eliminated_1] = 0;

    const struct { uint8_t leader, defied_mask; } invalid_defiance[] = {
        {0, 0x08},
        {1, 0},
        {3, 0x08}
    };
    for (size_t i = 0; i < COUNT(invalid_defiance); ++i) {
        buf[tail_end - 3] = invalid_defiance[i].leader;
        buf[tail_end - 4] = invalid_defiance[i].defied_mask;
        rewrite_native_checksum(buf, len);
        REJECT(w, smac_world_load_native(buf, len, &rules, &w));
    }
    buf[tail_end - 3] = buf[tail_end - 4] = 0;
    rewrite_native_checksum(buf, len);
    smac_world restored = {0};
    CHECK(!smac_world_load_native(buf, len, &rules, &restored));
    CHECK(smac_world_hash(&w) == smac_world_hash(&restored));
    smac_world_free(&restored);
    free(buf);

    w.factions[1].transcendent_thoughts = 3;
    w.victory_type = SMAC_VICTORY_CONQUEST;
    w.victory_faction = 1;
    w.victory_turn = w.turn;
    w.victory_winners_mask = 0x02;
    check_round_trip(&w);

    CHECK(!smac_world_save_native(&w, &buf, &len));
    len = strip_v12_native_fields(buf, len, &w);
    size_t v5_len = len - SMAC_SIM_MAX_FACTIONS * 4 - 23;
    uint8_t *v5 = malloc(v5_len);
    CHECK(v5);
    size_t src = faction_start, dst = faction_start;
    memcpy(v5, buf, faction_start);
    for (size_t i = 0; i < SMAC_SIM_MAX_FACTIONS; ++i) {
        memcpy(v5 + dst, buf + src, NATIVE_FACTION_BYTES_V11 - 4);
        src += NATIVE_FACTION_BYTES_V11;
        dst += NATIVE_FACTION_BYTES_V11 - 4;
    }
    memcpy(v5 + dst, buf + src, (len - CHECKSUM_BYTES - 23) - src);
    free(buf);
    v5[8] = 5;
    rewrite_native_checksum(v5, v5_len);
    smac_world v5w = {0};
    CHECK(!smac_world_load_native(v5, v5_len, &rules, &v5w));
    CHECK(v5w.game_rules == SMAC_RULE_DEFAULT_VICTORY &&
          v5w.victory_type == SMAC_VICTORY_CONQUEST && v5w.victory_winners_mask == 0x02);
    free(v5);
    smac_world_free(&v5w);

    w.game_continued = 1;
    check_round_trip(&w);
    CHECK(!smac_world_retire(&w, 1));
    CHECK(w.victory_type == SMAC_VICTORY_RETIREMENT);
    check_round_trip(&w);

    setup(&w, 0x02);
    remove_colonies(&w, 3);
    uint32_t hb = add_base(&w, 1, 4, 2);
    add_base(&w, 2, 14, 2);
    smac_sim_kill_unit(&w, &w.units[unit_of(&w, 1, 8)]);
    CHECK(!smac_world_obliterate_base(&w, hb));
    CHECK(w.victory_type == SMAC_VICTORY_DEFEAT);
    check_round_trip(&w);

    const char *dir = getenv("SMAC_OWNER_DIR");
    if (!dir || !*dir) {
        smac_world_free(&w);
        return;
    }
    smac_world_free(&w);

    smac_vfs *vfs = smac_vfs_open(dir, NULL);
    CHECK(vfs);
    const char *rpath = path_for_hash(vfs, UINT64_C(0xe1161c9015027a4d));
    const char *mpath = path_for_hash(vfs, UINT64_C(0xbe37d52f6712c58c));
    CHECK(rpath && mpath);
    smac_rules orules = {0};
    CHECK(!smac_rules_load(vfs, rpath, &orules));
    smac_map omap = {0};
    CHECK(!smac_vfs_read_file(vfs, mpath, SMAC_MAP_MAX_FILE_BYTES, &buf, &len));
    CHECK(!smac_map_decode(buf, len, &omap));
    free(buf);

    CHECK(orules.rule_count > 68 && orules.rules[48].values[0] == 20);
    CHECK(smac_sim_rule_tech_idx(&orules, 58) >= 0);
    CHECK(orules.rules[67].values[0] == 2600 && orules.rules[68].values[0] == 2500);

    smac_world ow = {0};
    CHECK(!smac_world_init_from_map(&ow, &orules, &omap, 0x42, 0x02));
    size_t voice = orules.facility_count, ascent = orules.facility_count;
    size_t trant = orules.tech_count;
    for (size_t i = 0; i < orules.facility_count; ++i) {
        if (strstr(orules.facilities[i].name, "Voice of Planet"))
            voice = i;
        if (strstr(orules.facilities[i].name, "Ascent to Transcendence"))
            ascent = i;
    }
    for (size_t i = 0; i < orules.tech_count; ++i)
        if (!strcmp(orules.techs[i].id, "TranT"))
            trant = i;
    CHECK(voice < orules.facility_count && voice < 128);
    CHECK(ascent < orules.facility_count && ascent < 128);
    CHECK(trant < orules.tech_count);

    uint32_t b1 = add_base(&ow, 1, 4, 2);
    uint32_t b2 = add_base(&ow, 2, 14, 2);
    smac_sim_grant_tech(&ow, 1, orules.facilities[ascent].preq_idx);
    CHECK(!smac_world_base_can_build(&ow, b1, 1, (uint16_t)ascent));
    base(&ow, b2)->facilities_mask[voice / 64] |= UINT64_C(1) << (voice % 64);
    CHECK(smac_world_base_can_build(&ow, b1, 1, (uint16_t)ascent));

    next_faction(&ow, 1);
    base(&ow, b1)->prod_is_facility = 1;
    base(&ow, b1)->prod_id = (uint16_t)ascent;
    base(&ow, b1)->minerals_stored = 10000;
    advance(&ow, 1);
    CHECK(ow.victory_type == SMAC_VICTORY_TRANSCENDENCE && ow.victory_faction == 1);
    CHECK(score(&ow, 1).victory_bonus == 2000 - 2 * (int32_t)ow.victory_turn);
    CHECK(smac_sim_is_transcendent_thought(&ow, trant) == 1);
    smac_world_free(&ow);
    smac_rules_free(&orules);
    smac_map_free(&omap);
    smac_vfs_close(vfs);
}

int main(void)
{
    test_conquest_and_cooperative_conquest();
    test_economic_victory_and_hq_foil();
    test_diplomatic_victory_and_council_defiance();
    test_transcendence_and_repeatable_trant();
    test_time_retirement_defeat_continue_and_scoring();
    test_persistence_v6_v5_compat_and_owner_smoke();
    return EXIT_SUCCESS;
}
