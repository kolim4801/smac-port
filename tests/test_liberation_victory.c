/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "sim/world.h"
#include "sim/internal.h"
#include "core/replay.h"
#include "native_save_fixture.h"
#include "vfs/vfs.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(e) do { if (!(e)) { \
    fprintf(stderr, "%s:%d: %s\n", __func__, __LINE__, #e); exit(EXIT_FAILURE); \
} } while (0)
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define NONE SMAC_PREQ_NONE

enum { SIDE = 32, TILES = SIDE * SIDE / 2 };

static const smac_rule_row rows[72] = {
    [0]={1,{1},.values={3}}, [5]={1,{1},.values={10}}, [6]={1,{1},.values={10}},
    [7]={1,{1},.values={100}}, [12]={1,{1},.values={7}}, [13]={1,{1},.values={14}},
    [17]={2,{1,1},.values={3,2}}, [20]={1,{1},.values={10}}, [21]={1,{1},.values={25}},
    [41]={1,{1},.values={10}}, [48]={1,{1},.values={20}},
    [57]={1,{1},.raw={"T0"}}, [58]={1,{1},.raw={"T0"}},
    [67]={1,{1},.values={2600}}, [68]={1,{1},.values={2500}}, [69]={1,{1},.values={1}},
    [70]={1,{1},.values={10}}, [71]={1,{1},.values={6}},
};
static smac_resource_info resources[9] = {
    {"Water",1,0,0,0}, {"Base",2,1,1,0}, {"Bonus",2,2,2,0},
    {"Forest",1,2,1,0}, {"Depot",1,1,1,0}, {"SpareA",0,0,0,0},
    {"SpareB",0,0,0,0}, {"Cache",2,2,2,0}, {"Vent",0,6,6,0},
};

#define OP(name, time) {name,.preq_idx=NONE,.sea_preq_idx=NONE,.turns=time}
static smac_terrain_order terrain[19] = {
    OP("Op0",2), OP("Op1",0), OP("Op2",2), OP("Op3",2), OP("Op4",0),
    OP("Op5",0), OP("Op6",0), OP("Op7",0), OP("Op8",0), OP("Op9",0),
    OP("Op10",0), OP("Op11",0), OP("Op12",0), OP("Op13",0), OP("Op14",0),
    OP("Op15",0), OP("Op16",0), OP("Op17",0), OP("Op18",0),
};
#undef OP

static smac_citizen citizens[2] = {
    {"Worker",.preq_idx=NONE,.obsolete_idx=NONE},
    {"Helper",.preq_idx=NONE,.obsolete_idx=NONE,.psych=2,.is_specialist=1},
};

static smac_tech techs[4] = {
    {"T0","T0",.preq1_idx=NONE,.preq2_idx=NONE},
    {"T1","T1",.preq1_idx=NONE,.preq2_idx=NONE},
    {"T2","T2",.preq1_idx=NONE,.preq2_idx=NONE},
    {"T3","T3",.preq1_idx=NONE,.preq2_idx=NONE},
};

static const smac_proposal proposals[SMAC_PROPOSAL_COUNT] = {
    {.preq_idx=NONE}, {.preq_idx=NONE}, {.preq_idx=NONE}, {.preq_idx=NONE},
    {.preq_idx=NONE}, {.preq_idx=NONE}, {.preq_idx=NONE}, {.preq_idx=NONE},
    {.preq_idx=NONE}, {.preq_idx=NONE},
};
static const smac_socio_model socio_models[16] = {0};

enum { CH_FOOT, CH_ROVER, CH_CRUISER };
static smac_chassis chassis[3] = {
    [CH_FOOT]={"Foot",.triad=0,.speed=1,.cost=1,.preq_idx=NONE},
    [CH_ROVER]={"Rover",.triad=0,.speed=2,.cost=2,.preq_idx=NONE},
    [CH_CRUISER]={"Cruiser",.triad=1,.speed=2,.cost=4,.preq_idx=NONE},
};

static smac_reactor reactors[1] = {
    {"R1",.power=1,.preq_idx=NONE},
};

enum { WP_HAND, WP_PROBE, WP_COLONY };
static smac_weapon weapons[3] = {
    [WP_HAND]={"Hand","Gun",.offense=1,.cost=1,.preq_idx=NONE},
    [WP_PROBE]={"Probe","Probe",.mode=11,.cost=4,.preq_idx=NONE},
    [WP_COLONY]={"Colony","Colony",.mode=8,.cost=10,.preq_idx=NONE},
};

static smac_defense defenses[1] = {
    {"Scout",.defense=1,.cost=1,.preq_idx=NONE},
};

#define PLACEHOLDER {"A",.preq_idx=NONE}
static smac_ability abilities[29] = {
    [0]=PLACEHOLDER, [1]=PLACEHOLDER, [2]=PLACEHOLDER, [3]=PLACEHOLDER, [4]=PLACEHOLDER,
    [5]=PLACEHOLDER,
    [6]=PLACEHOLDER, [7]=PLACEHOLDER, [8]=PLACEHOLDER, [9]=PLACEHOLDER, [10]=PLACEHOLDER,
    [11]=PLACEHOLDER, [12]=PLACEHOLDER, [13]=PLACEHOLDER, [14]=PLACEHOLDER, [15]=PLACEHOLDER,
    [16]=PLACEHOLDER, [17]=PLACEHOLDER, [18]=PLACEHOLDER, [19]=PLACEHOLDER, [20]=PLACEHOLDER,
    [21]=PLACEHOLDER, [22]=PLACEHOLDER, [23]=PLACEHOLDER, [24]=PLACEHOLDER, [25]=PLACEHOLDER,
    [26]=PLACEHOLDER, [27]=PLACEHOLDER,
    [28]={"Algorithmic",.cost=1,.preq_idx=NONE,.flags=0x83Fu},
};
#undef PLACEHOLDER

static smac_unit_proto units[4] = {
    {"Colony","Foot","Colony","Scout",.plan=8,.preq_idx=NONE},
    {"SeaColony","Cruiser","Colony","Scout",.plan=8,.preq_idx=NONE},
    {"Scout","Foot","Hand","Scout",.plan=3,.preq_idx=NONE},
    {"RoverProbe","Rover","Probe","Scout",.plan=11,.cost=6,.preq_idx=NONE},
};

enum {
    FAC_HQ=0, FAC_REC=5, FAC_TREE=10, FAC_HOLO=11, FAC_HAB=23,
    FAC_SUB=39, FAC_HS=41, FAC_VOICE=42, FAC_ASCENT=43,
};
static const smac_facility facilities[45] = {
    [FAC_HQ]={"Headquarters",.cost=5,.preq_idx=NONE,.free_tech_idx=NONE},
    [FAC_REC]={"Recreation Commons",.cost=4,.preq_idx=NONE,.free_tech_idx=NONE},
    [FAC_TREE]={"Tree Farm",.cost=12,.preq_idx=NONE,.free_tech_idx=NONE},
    [FAC_HOLO]={"Hologram Theatre",.cost=6,.preq_idx=NONE,.free_tech_idx=NONE},
    [FAC_HAB]={"Hab Complex",.cost=8,.preq_idx=NONE,.free_tech_idx=NONE},
    [FAC_SUB]={"Subspace Generator",.cost=60,.maint=5,.preq_idx=NONE,.free_tech_idx=NONE},
    [FAC_HS]={"Hunter-Seeker Algorithm",.is_project=1,.preq_idx=NONE,.free_tech_idx=NONE},
    [FAC_VOICE]={"The Voice of Planet",.is_project=1,.cost=60,.preq_idx=NONE,.free_tech_idx=NONE},
    [FAC_ASCENT]={"The Ascent to Transcendence",.is_project=1,.cost=200,.preq_idx=NONE,.free_tech_idx=NONE},
};

static smac_natural_landmark natural_landmarks[16] = {
    {"LM1","LM1"}, {"LM2","LM2"}, {"LM3","LM3"}, {"LM4","LM4"},
    {"LM5","LM5"}, {"LM6","LM6"}, {"LM7","LM7"}, {"LM8","LM8"},
    {"LM9","LM9"}, {"LM10","LM10"}, {"LM11","LM11"}, {"LM12","LM12"},
    {"LM13","LM13"}, {"LM14","LM14"}, {"LM15","LM15"}, {"LM16","LM16"},
};
static smac_world_size world_sizes[5] = {
    {"Size1",32,32}, {"Size2",40,40}, {"Size3",64,64}, {"Size4",80,80}, {"Size5",128,128},
};

static inline void init_rules(smac_rules *r, smac_faction *facs, size_t nfacs,
                              smac_facility out_facs[45], smac_socio_model out_models[16],
                              smac_rule_row out_rows[72], smac_proposal out_props[SMAC_PROPOSAL_COUNT])
{
    memcpy(out_facs, facilities, sizeof facilities);
    memcpy(out_models, socio_models, sizeof socio_models);
    memcpy(out_rows, rows, sizeof rows);
    memcpy(out_props, proposals, sizeof proposals);
    for (size_t i = 0; i < COUNT(facilities); ++i)
        if (!out_facs[i].name[0]) out_facs[i].preq_idx = SMAC_PREQ_DISABLE;
    for (size_t i = 0; i < COUNT(socio_models); ++i)
        out_models[i] = (smac_socio_model){"Model",.category_idx=(int32_t)(i/4),
                                          .slot_idx=(int32_t)(i%4),.preq_idx=NONE};
    *r = (smac_rules){
        .is_expansion=1,.rules=out_rows,.rule_count=COUNT(rows),
        .world_sizes=world_sizes,.world_size_count=COUNT(world_sizes),
        .resources=resources,.resource_count=COUNT(resources),
        .chassis=chassis,.chassis_count=COUNT(chassis),
        .reactors=reactors,.reactor_count=COUNT(reactors),
        .weapons=weapons,.weapon_count=COUNT(weapons),
        .defenses=defenses,.defense_count=COUNT(defenses),
        .abilities=abilities,.ability_count=COUNT(abilities),
        .units=units,.unit_count=COUNT(units),
        .facilities=out_facs,.facility_count=COUNT(facilities),
        .terrain=terrain,.terrain_count=COUNT(terrain),
        .citizens=citizens,.citizen_count=COUNT(citizens),
        .techs=techs,.tech_count=COUNT(techs),
        .proposals=out_props,.proposal_count=COUNT(proposals),
        .socio_models=out_models,.socio_model_count=COUNT(socio_models),
        .natural_landmarks=natural_landmarks,.natural_landmark_count=COUNT(natural_landmarks),
        .factions=facs,.faction_count=nfacs,
    };
}

static inline void set_active_faction(smac_world *w, uint8_t fac)
{
    w->active_faction = fac;
    smac_sim_sync_active_seat(w);
}

static inline void check_round_trip(const smac_world *w)
{
    _Static_assert(SMAC_SIM_NATIVE_VERSION == 12, "expected native save version 12");
    smac_world copy = {0};
    uint8_t *buf = NULL;
    size_t len = 0;

    CHECK(smac_world_save_native(w, &buf, &len) == 0);
    CHECK(smac_world_load_native(buf, len, w->rules, &copy) == 0);
    CHECK(smac_world_hash(w) == smac_world_hash(&copy));
    smac_world_free(&copy);
    free(buf);
}

static inline void rewrite_native_checksum(uint8_t *buf, size_t len)
{
    struct smac_replay hash;
    smac_replay_init(&hash);
    CHECK(len >= 8);
    len -= 8;
    smac_replay_mix_mem(&hash, buf, len);
    uint64_t digest = smac_replay_digest(&hash);
    for (unsigned i = 0; i < 8; ++i) buf[len + i] = (uint8_t)(digest >> (8 * i));
}

static inline const char *path_for_hash(const smac_vfs *vfs, uint64_t wanted)
{
    for (size_t i = 0; i < smac_vfs_count(vfs); ++i) {
        const char *path = smac_vfs_entry_path(vfs, i);
        uint64_t hash = UINT64_C(14695981039346656037);
        for (const unsigned char *p = (const unsigned char *)path; *p; ++p) {
            unsigned char c = *p;
            if (c >= 'A' && c <= 'Z') c = (unsigned char)(c - 'A' + 'a');
            if (c == '\\') c = '/';
            hash = (hash ^ c) * UINT64_C(1099511628211);
        }
        if (hash == wanted) return path;
    }
    return NULL;
}

static inline void init_mixed_world(smac_world *w, const smac_rules *r, uint8_t human_mask)
{
    smac_map_tile tiles[TILES] = {0};
    for (size_t y = 0; y < SIDE; ++y)
        for (size_t x = 0; x < SIDE / 2; ++x)
            tiles[y * (SIDE / 2) + x].raw[0] = (uint8_t)((y < 8 ? 2 : 3) << 5);
    smac_map map = {.axis_x=SIDE,.axis_y=SIDE,.tiles=tiles,.tile_count=COUNT(tiles)};
    CHECK(smac_world_init_from_map(w, r, &map, 1, human_mask) == 0);
    for (size_t i = 0; i < TILES; ++i) w->tiles[i].owner = -1;
}

static inline void clear_starting_units(smac_world *w)
{
    uint32_t turn = w->turn;
    w->turn = 0;
    for (size_t i = 0; i < w->unit_count; ++i)
        smac_sim_kill_unit(w, &w->units[i]);
    w->turn = turn;
}

static inline smac_sim_base *base_by_id(smac_world *w, uint32_t id)
{
    size_t idx = 0;
    CHECK(smac_sim_find_base_index(w, id, &idx) == 0);
    return &w->bases[idx];
}

static inline smac_sim_unit *unit_by_id(smac_world *w, uint32_t id)
{
    size_t idx = 0;
    CHECK(smac_sim_find_unit_index(w, id, &idx) == 0);
    return &w->units[idx];
}

static void test_leader_capture_and_liberation(void)
{
    smac_faction facs[4] = {
        {.file_stem="H1"}, {.file_stem="H2"}, {.file_stem="H3"},
        {.file_stem="A4", .mod_count=1, .mods={{"ALIEN",""}}},
    };
    smac_facility rule_facilities[45];
    smac_socio_model models[16];
    smac_rule_row rule_rows[72];
    smac_proposal rule_proposals[SMAC_PROPOSAL_COUNT];
    smac_rules r;
    smac_world w = {0};
    init_rules(&r, facs, COUNT(facs), rule_facilities, models, rule_rows, rule_proposals);
    init_mixed_world(&w, &r, (1u << 1) | (1u << 2) | (1u << 3));
    clear_starting_units(&w);
    w.turn = 10;
    w.game_rules = SMAC_RULE_DEFAULT_VICTORY;
    set_active_faction(&w, 1);

    smac_sim_grant_tech(&w, 3, 1);
    w.factions[3].diplo_flags[2] = w.factions[2].diplo_flags[3] =
        SMAC_DIPLO_COMMLINK | SMAC_DIPLO_TRUCE;
    w.factions[3].truce_turns[2] = w.factions[2].truce_turns[3] = 5;
    w.factions[3].loan_turns[1] = 3;
    w.factions[3].loan_payment[1] = 5;

    uint32_t b4;
    CHECK(smac_sim_add_base(&w, 1, 10, 16, "H1 HQ", 4, NULL) == 0);
    CHECK(smac_sim_add_base(&w, 1, 20, 16, "H1 Auxiliary", 2, NULL) == 0);
    CHECK(smac_sim_add_base(&w, 2, 10, 26, "H2 HQ", 4, NULL) == 0);
    CHECK(smac_sim_add_base(&w, 3, 14, 16, "H3 HQ", 2, NULL) == 0);
    CHECK(smac_sim_add_base(&w, 4, 20, 26, "A4 Base", 2, &b4) == 0);
    base_by_id(&w, b4)->facilities_mask[0] = 0;
    smac_sim_recalc_base(&w, 4);

    uint32_t scout_id, probe_id;
    smac_combat_result cr;
    CHECK(smac_sim_add_unit(&w, 1, 2, 12, 16, -1, &scout_id) == 0);
    CHECK(smac_world_attack_unit(&w, scout_id, SMAC_DIR_E, 0, &cr) == 0);
    CHECK(cr.base_captured && w.factions[3].eliminated == 1);
    CHECK(smac_world_leader_captor(&w, 3) == 1);

    uint16_t probe_proto;
    const smac_proto_spec spec = {
        .chassis_id=CH_ROVER, .weapon_id=WP_PROBE, .ability_flags=SMAC_ABIL_ALGORITHMIC,
    };
    smac_probe_order order = {.mission=SMAC_PROBE_MIND_CONTROL, .target_x=20, .target_y=26};
    smac_probe_result pres;
    CHECK(smac_world_design_proto(&w, 1, &spec, &probe_proto) == 0);
    CHECK(smac_sim_add_unit(&w, 1, probe_proto, 18, 26, -1, &probe_id) == 0);
    unit_by_id(&w, probe_id)->morale = 6;
    w.factions[1].energy_credits = 10000;
    smac_rng_seed(&w.rng, 1);
    CHECK(smac_world_probe_action(&w, probe_id, &order, &pres) == 0);
    CHECK(pres.succeeded && w.factions[4].eliminated == 1);
    CHECK(smac_world_leader_captor(&w, 4) == 1);

    w.council_supreme_leader = 2;
    w.council_defied_mask = 1u << 1;
    set_active_faction(&w, 2);
    CHECK(smac_world_design_proto(&w, 2, &spec, &probe_proto) == 0);
    order = (smac_probe_order){
        .mission=SMAC_PROBE_FREE_LEADER, .target_x=20, .target_y=16, .target_faction=3,
    };
    CHECK(smac_sim_add_unit(&w, 2, probe_proto, 18, 16, -1, &probe_id) == 0);
    CHECK(smac_world_probe_cost(&w, probe_id, &order) == -1);
    order.target_x = 10;
    CHECK(smac_sim_add_unit(&w, 2, probe_proto, 8, 16, -1, &probe_id) == 0);
    unit_by_id(&w, probe_id)->morale = 6;
    CHECK(smac_world_probe_cost(&w, probe_id, &order) == 0);
    smac_rng_seed(&w.rng, 1);
    CHECK(smac_world_probe_action(&w, probe_id, &order, &pres) == 0);
    CHECK(pres.succeeded && pres.liberated_faction == 3);
    CHECK(w.factions[3].eliminated == 0 && smac_world_leader_captor(&w, 3) == 0);
    CHECK(smac_world_faction_alive(&w, 3) == 1);
    CHECK(smac_world_faction_has_tech(&w, 2, 1));

    const uint16_t surrender = SMAC_DIPLO_COMMLINK | SMAC_DIPLO_PACT | SMAC_DIPLO_SURRENDERED;
    const uint16_t vendetta = SMAC_DIPLO_COMMLINK | SMAC_DIPLO_VENDETTA;
    CHECK((smac_world_diplo_flags(&w, 3, 2) & surrender) == surrender);
    CHECK(!(smac_world_diplo_flags(&w, 2, 3) & SMAC_DIPLO_SURRENDERED));
    CHECK((smac_world_diplo_flags(&w, 3, 1) & vendetta) == vendetta);
    CHECK(w.factions[3].truce_turns[2] == 0 && w.factions[2].truce_turns[3] == 0);
    CHECK(w.factions[3].loan_turns[1] == 0 && w.factions[3].loan_payment[1] == 0);

    for (unsigned i = 0; i < 8 && w.active_faction != 3; ++i)
        CHECK(smac_world_end_turn(&w) == 0);
    CHECK(w.active_faction == 3 && w.active_seat_player == w.factions[3].hotseat_seat);

    CHECK(w.council_supreme_leader == 2 && w.council_defied_mask == (1u << 1));
    set_active_faction(&w, 2);
    CHECK(smac_sim_add_unit(&w, 2, probe_proto, 8, 16, -1, &probe_id) == 0);
    unit_by_id(&w, probe_id)->morale = 6;
    order.target_faction = 4;
    smac_rng_seed(&w.rng, 1);
    CHECK(smac_world_probe_action(&w, probe_id, &order, &pres) == 0);
    CHECK(pres.succeeded && pres.liberated_faction == 4 && w.factions[4].eliminated == 0);
    CHECK(w.council_supreme_leader == 0 && w.council_defied_mask == 0);

    check_round_trip(&w);
    smac_world_free(&w);
    smac_faction sfacs[3] = {{.file_stem="H1"}, {.file_stem="H2"}, {.file_stem="H3"}};
    smac_rules sr;
    smac_world sw = {0};
    init_rules(&sr, sfacs, COUNT(sfacs), rule_facilities, models, rule_rows, rule_proposals);
    init_mixed_world(&sw, &sr, (1u << 1) | (1u << 2) | (1u << 3));
    clear_starting_units(&sw);
    sw.turn = 10;
    sw.game_rules = SMAC_RULE_DEFAULT_VICTORY;
    set_active_faction(&sw, 1);
    CHECK(smac_sim_add_base(&sw, 1, 10, 16, "H1 HQ", 4, NULL) == 0);
    CHECK(smac_sim_add_base(&sw, 2, 10, 26, "H2 HQ", 4, NULL) == 0);
    CHECK(smac_sim_add_base(&sw, 3, 14, 16, "H3 HQ", 2, NULL) == 0);
    CHECK(smac_sim_add_unit(&sw, 1, 2, 12, 16, -1, &scout_id) == 0);
    CHECK(smac_world_attack_unit(&sw, scout_id, SMAC_DIR_E, 0, &cr) == 0 && cr.base_captured);
    CHECK(smac_world_leader_captor(&sw, 3) == 1);
    for (size_t i = 0; i < TILES; ++i)
        if (sw.tiles[i].altitude_level > SMAC_MAP_SEA_LEVEL_MAX &&
            !(sw.tiles[i].items & SMAC_ITEM_BASE))
            sw.tiles[i].owner = 1;
    sw.bases[1].worked_mask = 1u;
    smac_sim_recalc_faction_bases(&sw, 1);
    smac_sim_recalc_faction_bases(&sw, 2);
    uint16_t f1_sea_proto;
    CHECK(smac_world_design_proto(&sw, 1,
          &(smac_proto_spec){.chassis_id=CH_CRUISER, .weapon_id=WP_COLONY}, &f1_sea_proto) == 0);
    CHECK(f1_sea_proto >= 64 && f1_sea_proto / 64 == 1);
    sw.protos[1].preq_tech = 2;
    set_active_faction(&sw, 2);
    CHECK(smac_world_design_proto(&sw, 2, &spec, &probe_proto) == 0);
    CHECK(smac_sim_add_unit(&sw, 2, probe_proto, 8, 16, -1, &probe_id) == 0);
    unit_by_id(&sw, probe_id)->morale = 6;
    order = (smac_probe_order){
        .mission=SMAC_PROBE_FREE_LEADER, .target_x=10, .target_y=16, .target_faction=3,
    };
    CHECK(smac_world_probe_cost(&sw, probe_id, &order) == -1);
    smac_sim_grant_tech(&sw, 3, 2);
    CHECK(smac_world_probe_cost(&sw, probe_id, &order) == 0);
    smac_rng_seed(&sw.rng, 1);
    CHECK(smac_world_probe_action(&sw, probe_id, &order, &pres) == 0);
    CHECK(pres.succeeded && pres.liberated_faction == 3 && sw.factions[3].eliminated == 0);
    size_t spawned = 0;
    for (size_t i = 0; i < sw.unit_count; ++i) {
        const smac_sim_unit *su = &sw.units[i];
        if (!su->alive || su->faction_id != 3) continue;
        const smac_sim_tile *st = smac_world_tile_at_const(&sw, su->x, su->y);
        CHECK(su->proto_id == 1 && su->proto_id != f1_sea_proto);
        CHECK(sw.protos[su->proto_id].plan == 8 && sw.protos[su->proto_id].triad == 1);
        CHECK(st && st->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX);
        ++spawned;
    }
    CHECK(spawned == 1);
    check_round_trip(&sw);
    smac_world_free(&sw);
}

static void test_progenitor_victory_and_restrictions(void)
{
    smac_faction facs[3] = {
        {.file_stem="H1"}, {.file_stem="A2", .mod_count=1, .mods={{"ALIEN",""}}},
        {.file_stem="H3"},
    };
    smac_facility rule_facilities[45];
    smac_socio_model models[16];
    smac_rule_row rule_rows[72];
    smac_proposal rule_proposals[SMAC_PROPOSAL_COUNT];
    smac_rules r;
    smac_world w = {0};
    init_rules(&r, facs, COUNT(facs), rule_facilities, models, rule_rows, rule_proposals);
    init_mixed_world(&w, &r, (1u << 1) | (1u << 2) | (1u << 3));
    clear_starting_units(&w);
    w.turn = 10;
    w.game_rules = SMAC_RULE_DEFAULT_VICTORY;
    set_active_faction(&w, 1);
    smac_sim_grant_tech(&w, 1, 0);
    smac_sim_grant_tech(&w, 2, 0);

    uint32_t b0_id, alien_base_ids[6];
    const int32_t sites[][2] = {{10,16}, {16,16}, {22,16}, {10,22}, {16,22}, {22,22}};
    CHECK(smac_sim_add_base(&w, 1, 4, 16, "H1 HQ", 4, &b0_id) == 0);
    CHECK(smac_sim_add_base(&w, 3, 4, 24, "H3 HQ", 2, NULL) == 0);
    for (size_t i = 0; i < COUNT(alien_base_ids); ++i) {
        CHECK(smac_sim_add_base(&w, 2, sites[i][0], sites[i][1], "A2 Base",
                                i == 5 ? 9 : 10, &alien_base_ids[i]) == 0);
    }
    const uint32_t b1_id = alien_base_ids[0], b6_id = alien_base_ids[5];
    smac_sim_base *b6 = base_by_id(&w, b6_id);
    CHECK(smac_world_can_corner_market(&w, 1) == 1);
    CHECK(smac_world_can_corner_market(&w, 2) == 0);

    CHECK(!smac_world_base_can_build(&w, b1_id, 1, FAC_VOICE));
    base_by_id(&w, b0_id)->facilities_mask[0] |= UINT64_C(1) << FAC_VOICE;
    CHECK(!smac_world_base_can_build(&w, b1_id, 1, FAC_ASCENT));
    CHECK(smac_world_base_can_build(&w, b1_id, 1, FAC_SUB));
    w.game_rules &= ~(uint32_t)SMAC_RULE_VICTORY_TRANSCENDENCE;
    CHECK(!smac_world_base_can_build(&w, b1_id, 1, FAC_SUB));
    for (size_t i = 0; i < COUNT(alien_base_ids); ++i)
        base_by_id(&w, alien_base_ids[i])->facilities_mask[0] |= UINT64_C(1) << FAC_SUB;
    b6->pop_size = 10;
    CHECK(smac_world_subspace_generator_count(&w, 2) == 6 && smac_world_check_victory(&w) == 0);
    b6->pop_size = 9;
    w.game_rules = SMAC_RULE_DEFAULT_VICTORY;

    w.factions[1].diplo_flags[2] = w.factions[2].diplo_flags[1] =
        SMAC_DIPLO_COMMLINK | SMAC_DIPLO_PACT;
    CHECK(smac_world_subspace_generator_count(&w, 2) == 5);
    CHECK(smac_world_check_victory(&w) == 0 && w.victory_type == SMAC_VICTORY_NONE);
    const uint64_t stab = (UINT64_C(1) << FAC_REC) | (UINT64_C(1) << FAC_TREE) |
                          (UINT64_C(1) << FAC_HOLO) | (UINT64_C(1) << FAC_HAB);
    for (size_t i = 0; i < COUNT(alien_base_ids); ++i) {
        smac_sim_base *ab = base_by_id(&w, alien_base_ids[i]);
        ab->facilities_mask[0] |= stab;
        ab->nutrients_stored = (i == 5 ? 200 : 50);
    }
    smac_sim_recalc_faction_bases(&w, 1);
    smac_sim_recalc_faction_bases(&w, 2);
    set_active_faction(&w, 2);
    CHECK(smac_world_end_turn(&w) == 0);
    CHECK(base_by_id(&w, b6_id)->pop_size == 10 && smac_world_subspace_generator_count(&w, 2) == 6);
    CHECK(w.victory_type == SMAC_VICTORY_PROGENITOR && w.victory_faction == 2);
    CHECK(w.victory_winners_mask == (1u << 2) && !smac_world_is_cooperative_victory(&w));
    smac_score_report s1, s2;
    CHECK(smac_world_compute_score(&w, 1, &s1) == 0 && smac_world_compute_score(&w, 2, &s2) == 0);
    CHECK(!s1.is_winner && s2.is_winner && s2.victory_bonus == 2000 - 2 * (int32_t)w.victory_turn);
    CHECK(smac_world_can_continue(&w) == 1 && smac_world_continue_after_victory(&w) == 0 &&
          w.game_continued == 1);

    check_round_trip(&w);
    rule_rows[70].values[0] = 12;
    rule_rows[71].values[0] = 2;
    w.rules_fingerprint = smac_rules_fingerprint(&r);
    w.victory_type = SMAC_VICTORY_NONE;
    w.victory_faction = 0;
    w.victory_turn = 0;
    w.victory_winners_mask = 0;
    w.game_continued = 0;
    CHECK(smac_world_subspace_generator_count(&w, 2) == 0);
    base_by_id(&w, b1_id)->pop_size = 12;
    base_by_id(&w, b6_id)->pop_size = 12;
    smac_sim_recalc_faction_bases(&w, 2);
    CHECK(smac_world_subspace_generator_count(&w, 2) == 2 &&
          smac_world_check_victory(&w) == 1 && w.victory_type == SMAC_VICTORY_PROGENITOR);
    check_round_trip(&w);
    smac_world_free(&w);
}

static void test_v8_persistence_and_v7_compat(void)
{
    smac_faction facs[3] = {
        {.file_stem="H1"}, {.file_stem="H2"},
        {.file_stem="A3", .mod_count=1, .mods={{"ALIEN",""}}},
    };
    smac_facility rule_facilities[45];
    smac_socio_model models[16];
    smac_rule_row rule_rows[72];
    smac_proposal rule_proposals[SMAC_PROPOSAL_COUNT];
    smac_rules r;
    smac_world w = {0}, bad = {0};
    init_rules(&r, facs, COUNT(facs), rule_facilities, models, rule_rows, rule_proposals);
    init_mixed_world(&w, &r, (1u << 1) | (1u << 2) | (1u << 3));
    clear_starting_units(&w);
    w.turn = 10;
    w.game_rules = SMAC_RULE_DEFAULT_VICTORY;
    set_active_faction(&w, 1);

    uint32_t b2, scout_id;
    smac_combat_result cr;
    CHECK(smac_sim_add_base(&w, 1, 10, 16, "H1 HQ", 4, NULL) == 0);
    CHECK(smac_sim_add_base(&w, 2, 14, 16, "H2 HQ", 2, &b2) == 0);
    CHECK(smac_sim_add_base(&w, 3, 20, 22, "A3 HQ", 2, NULL) == 0);
    CHECK(smac_sim_add_unit(&w, 1, 2, 12, 16, -1, &scout_id) == 0);
    CHECK(smac_world_attack_unit(&w, scout_id, SMAC_DIR_E, 0, &cr) == 0 && cr.base_captured);
    CHECK(w.factions[2].eliminated == 1 && smac_world_leader_captor(&w, 2) == 1);
    check_round_trip(&w);

    set_active_faction(&w, 3);
    /* Transfer the captured base so H1 HQ is faction 1's last base. */
    size_t b2_index;
    CHECK(smac_sim_find_base_index(&w, b2, &b2_index) == 0);
    smac_sim_transfer_base(&w, b2_index, 3);
    CHECK(smac_sim_add_unit(&w, 3, 2, 8, 16, -1, &scout_id) == 0);
    CHECK(smac_world_attack_unit(&w, scout_id, SMAC_DIR_E, 0, &cr) == 0 && cr.base_captured);
    CHECK(w.factions[1].eliminated == 1 && smac_world_leader_captor(&w, 1) == 3 &&
          smac_world_leader_captor(&w, 2) == 0);
    check_round_trip(&w);

    enum { HEADER_BYTES = 105, CHECKSUM_BYTES = 8 };
    uint8_t *buf = NULL;
    size_t len = 0;
    CHECK(smac_world_save_native(&w, &buf, &len) == 0);
    const size_t faction_start = HEADER_BYTES + 13 * w.tile_count;
    const size_t cap1 = faction_start + NATIVE_FACTION_BYTES_V12 + NATIVE_FACTION_BYTES_V11 - 1;
    const size_t cap3 = cap1 + 2 * NATIVE_FACTION_BYTES_V12;
    CHECK(len >= faction_start + SMAC_SIM_MAX_FACTIONS * NATIVE_FACTION_BYTES_V12 + CHECKSUM_BYTES);
    CHECK(buf[cap1] == 3 && buf[cap3] == 0);
    buf[cap3] = 1;
    rewrite_native_checksum(buf, len);
    CHECK(smac_world_load_native(buf, len, &r, &bad) < 0);
    buf[cap3] = 0;
    buf[cap1] = 1;
    rewrite_native_checksum(buf, len);
    CHECK(smac_world_load_native(buf, len, &r, &bad) < 0);
    buf[cap1] = 2;
    rewrite_native_checksum(buf, len);
    CHECK(smac_world_load_native(buf, len, &r, &bad) < 0);
    buf[cap1] = 3;
    rewrite_native_checksum(buf, len);

    uint8_t *v7 = malloc(len);
    CHECK(v7 != NULL);
    memcpy(v7, buf, len);
    const size_t legacy_len = strip_v12_native_fields(v7, len, &w);
    size_t src = faction_start, dst = faction_start;
    for (size_t i = 0; i < SMAC_SIM_MAX_FACTIONS; ++i) {
        memmove(v7 + dst, v7 + src, NATIVE_FACTION_BYTES_V11 - 1);
        src += NATIVE_FACTION_BYTES_V11;
        dst += NATIVE_FACTION_BYTES_V11 - 1;
    }
    const size_t post = legacy_len - CHECKSUM_BYTES - 4 - src;
    memmove(v7 + dst, v7 + src, post);
    const size_t v7_len = dst + post + CHECKSUM_BYTES;
    v7[8] = 7;
    rewrite_native_checksum(v7, v7_len);
    smac_world v7w = {0};
    CHECK(smac_world_load_native(v7, v7_len, &r, &v7w) == 0 &&
          v7w.factions[1].captured_by == 0 && v7w.factions[1].eliminated == 1);
    smac_world_free(&v7w);
    free(v7);
    free(buf);

    w.victory_type = SMAC_VICTORY_PROGENITOR;
    w.victory_faction = 3;
    w.victory_turn = w.turn;
    w.victory_winners_mask = (1u << 3);
    check_round_trip(&w);
    CHECK(smac_world_save_native(&w, &buf, &len) == 0);
    buf[len - CHECKSUM_BYTES - 15] = (1u << 3) | (1u << 2);
    rewrite_native_checksum(buf, len);
    CHECK(smac_world_load_native(buf, len, &r, &bad) < 0);
    free(buf);
    smac_world_free(&w);
}

static void test_owner_progenitor_and_liberation(void)
{
    const char *dir = getenv("SMAC_OWNER_DIR");
    if (!dir || !*dir) return;

    smac_vfs *vfs = smac_vfs_open(dir, NULL);
    CHECK(vfs);
    const char *path = path_for_hash(vfs, UINT64_C(0x1685918632c7e40f));
    smac_rules re = {0};
    CHECK(path && smac_rules_load(vfs, path, &re) == 0);
    CHECK(re.is_expansion && re.rule_count >= 72u &&
          re.rules[70].values[0] == 10 && re.rules[71].values[0] == 6 &&
          re.facility_count > 101u);

    smac_world w = {0};
    init_mixed_world(&w, &re, (1u << 1) | (1u << 3) | (1u << 6));
    clear_starting_units(&w);
    w.turn = 10;
    w.game_rules = SMAC_RULE_DEFAULT_VICTORY;
    CHECK(!smac_sim_faction_is_alien(&w, 1) && !smac_sim_faction_is_alien(&w, 3) &&
          smac_sim_faction_is_alien(&w, 6));

    size_t foot_c = SIZE_MAX, rover_c = SIZE_MAX;
    size_t gun_w = SIZE_MAX, probe_w = SIZE_MAX, scout_a = SIZE_MAX;
    for (size_t i = 0; i < re.chassis_count; ++i) {
        const smac_chassis *ch = &re.chassis[i];
        if (ch->preq_idx == SMAC_PREQ_DISABLE || ch->triad != 0 || ch->missile) continue;
        if (ch->speed == 1 && foot_c == SIZE_MAX) foot_c = i;
        if (ch->speed > 1 && rover_c == SIZE_MAX) rover_c = i;
    }
    for (size_t i = 0; i < re.weapon_count; ++i) {
        const smac_weapon *wp = &re.weapons[i];
        if (wp->preq_idx == SMAC_PREQ_DISABLE) continue;
        if (wp->offense == 1 && gun_w == SIZE_MAX) gun_w = i;
        if (wp->offense == 0 && wp->mode == 11 && probe_w == SIZE_MAX) probe_w = i;
    }
    for (size_t i = 0; i < re.defense_count; ++i) {
        const smac_defense *df = &re.defenses[i];
        if (df->defense == 1 && df->preq_idx != SMAC_PREQ_DISABLE) {
            scout_a = i;
            break;
        }
    }
    CHECK(foot_c <= UINT8_MAX && rover_c <= UINT8_MAX && gun_w <= UINT8_MAX &&
          probe_w <= UINT8_MAX && scout_a <= UINT8_MAX && re.ability_count > 28u);
    smac_sim_grant_tech(&w, 1, re.chassis[foot_c].preq_idx);
    smac_sim_grant_tech(&w, 1, re.weapons[gun_w].preq_idx);
    smac_sim_grant_tech(&w, 1, re.defenses[scout_a].preq_idx);
    smac_sim_grant_tech(&w, 6, re.chassis[rover_c].preq_idx);
    smac_sim_grant_tech(&w, 6, re.weapons[probe_w].preq_idx);
    smac_sim_grant_tech(&w, 6, re.defenses[scout_a].preq_idx);
    smac_sim_grant_tech(&w, 6, re.abilities[28].preq_idx);

    int16_t t_steal = -1;
    for (int16_t t = 0; t < 128 && (size_t)t < re.tech_count; ++t) {
        if (!smac_world_faction_has_tech(&w, 1, t) &&
            !smac_world_faction_has_tech(&w, 6, t)) {
            t_steal = t;
            break;
        }
    }
    CHECK(t_steal >= 0);
    smac_sim_grant_tech(&w, 3, t_steal);

    uint32_t b6_ids[6];
    const int32_t sites[][2] = {{10,24}, {16,24}, {22,24}, {10,28}, {16,28}, {22,28}};
    CHECK(smac_sim_add_base(&w, 1, 10, 16, "B1", 4, NULL) == 0);
    CHECK(smac_sim_add_base(&w, 3, 14, 16, "B3", 2, NULL) == 0);
    for (size_t i = 0; i < COUNT(b6_ids); ++i)
        CHECK(smac_sim_add_base(&w, 6, sites[i][0], sites[i][1], "B6", 10, &b6_ids[i]) == 0);

    uint16_t proto_id;
    uint32_t scout_id, probe_id;
    smac_combat_result cr;
    const smac_proto_spec scout = {
        .chassis_id=(uint8_t)foot_c, .weapon_id=(uint8_t)gun_w, .armor_id=(uint8_t)scout_a,
    };
    set_active_faction(&w, 1);
    CHECK(smac_world_design_proto(&w, 1, &scout, &proto_id) == 0);
    CHECK(smac_sim_add_unit(&w, 1, proto_id, 12, 16, -1, &scout_id) == 0);
    CHECK(smac_world_attack_unit(&w, scout_id, SMAC_DIR_E, 0, &cr) == 0 && cr.base_captured);
    CHECK(w.factions[3].eliminated == 1 && smac_world_leader_captor(&w, 3) == 1);

    const smac_proto_spec probe = {
        .chassis_id=(uint8_t)rover_c, .weapon_id=(uint8_t)probe_w, .armor_id=(uint8_t)scout_a,
        .ability_flags=SMAC_ABIL_ALGORITHMIC,
    };
    const smac_probe_order order = {
        .mission=SMAC_PROBE_FREE_LEADER, .target_x=10, .target_y=16, .target_faction=3,
    };
    smac_probe_result pres;
    set_active_faction(&w, 6);
    CHECK(smac_world_design_proto(&w, 6, &probe, &proto_id) == 0);
    CHECK(smac_sim_add_unit(&w, 6, proto_id, 8, 16, -1, &probe_id) == 0);
    unit_by_id(&w, probe_id)->morale = 6;
    smac_rng_seed(&w.rng, 1);
    CHECK(smac_world_probe_action(&w, probe_id, &order, &pres) == 0);
    CHECK(pres.succeeded && pres.liberated_faction == 3 && w.factions[3].eliminated == 0 &&
          smac_world_faction_has_tech(&w, 6, t_steal));

    CHECK(!smac_world_can_corner_market(&w, 6));
    CHECK(!smac_world_base_can_build(&w, b6_ids[0], 1, 100));
    for (size_t i = 0; i < COUNT(b6_ids); ++i)
        base_by_id(&w, b6_ids[i])->facilities_mask[0] |= UINT64_C(1) << 39;
    smac_sim_recalc_faction_bases(&w, 1);
    smac_sim_recalc_faction_bases(&w, 3);
    smac_sim_recalc_faction_bases(&w, 6);
    CHECK(smac_world_subspace_generator_count(&w, 6) == 6 && smac_world_check_victory(&w) == 1 &&
          w.victory_type == SMAC_VICTORY_PROGENITOR && w.victory_faction == 6 &&
          w.victory_winners_mask == (1u << 6));

    uint64_t digest = smac_world_hash(&w);
    check_round_trip(&w);
    printf("L4_LIB_VIC_DIGEST=%016" PRIx64 "\n", digest);
    smac_world_free(&w);
    smac_rules_free(&re);
    smac_vfs_close(vfs);
}

static void test_smax_victory_diplomacy_and_save_edges(void)
{
    smac_faction facs[8] = {
        {.file_stem="Unused0"}, {.file_stem="H1"}, {.file_stem="H2"},
        {.file_stem="Unused3"}, {.file_stem="Unused4"}, {.file_stem="Unused5"},
        {.file_stem="caretake", .mod_count=1, .mods={{"ALIEN",""}}},
        {.file_stem="usurper", .mod_count=1, .mods={{"ALIEN",""}}},
    };
    smac_facility rf[45]; smac_socio_model models[16]; smac_rule_row rr[72];
    smac_proposal rp[SMAC_PROPOSAL_COUNT]; smac_rules r;
    init_rules(&r, facs, COUNT(facs), rf, models, rr, rp);
    const int32_t xy[][2] = {{8,16},{14,16},{20,16},{26,16},{8,22},{14,22},{20,22},{26,22}};
    smac_world w = {0};
    init_mixed_world(&w, &r, (1u << 1) | (1u << 2));
    clear_starting_units(&w); w.turn = 10;
    w.game_rules = SMAC_RULE_DEFAULT_VICTORY | SMAC_RULE_VICTORY_COOPERATIVE;
    for (unsigned i = 0; i < 4; ++i)
        CHECK(smac_sim_add_base(&w, (uint8_t[]){1,2,6,7}[i], xy[i][0], xy[i][1], "Base", 4, NULL) == 0);
    int32_t cost = smac_world_corner_market_cost(&w, 1);
    w.factions[1].diplo_flags[6] = w.factions[6].diplo_flags[1] = SMAC_DIPLO_COMMLINK | SMAC_DIPLO_PACT;
    CHECK(smac_world_corner_market_cost(&w, 1) == cost);
    w.factions[1].diplo_flags[6] = w.factions[6].diplo_flags[1] = 0;
    w.factions[1].diplo_flags[2] = w.factions[2].diplo_flags[1] = SMAC_DIPLO_COMMLINK | SMAC_DIPLO_PACT;
    CHECK(smac_world_corner_market_cost(&w, 1) < cost);
    w.factions[1].diplo_flags[2] = w.factions[2].diplo_flags[1] = 0;
    w.factions[2].eliminated = 1; w.factions[7].eliminated = 1;
    w.factions[1].diplo_flags[6] = w.factions[6].diplo_flags[1] = SMAC_DIPLO_COMMLINK | SMAC_DIPLO_PACT;
    CHECK(smac_world_check_victory(&w) == 0);
    smac_sim_on_diplomatic_victory(&w, 6);
    CHECK(w.victory_type == SMAC_VICTORY_NONE);
    w.factions[6].eliminated = 1;
    smac_sim_on_diplomatic_victory(&w, 6);
    CHECK(w.victory_type == SMAC_VICTORY_NONE);
    w.factions[6].eliminated = 0;
    smac_sim_on_project_completed(&w, 6, FAC_ASCENT);
    CHECK(w.victory_type == SMAC_VICTORY_TRANSCENDENCE && w.victory_faction == 6 &&
          w.victory_winners_mask == (1u << 6));
    w.victory_type = SMAC_VICTORY_NONE; w.victory_faction = 0;
    w.victory_winners_mask = 0; w.victory_turn = 0;
    smac_sim_on_project_completed(&w, 1, FAC_ASCENT);
    CHECK(w.victory_type == SMAC_VICTORY_TRANSCENDENCE && w.victory_faction == 1 &&
          w.victory_winners_mask == (1u << 1));
    w.victory_type = SMAC_VICTORY_NONE; w.victory_faction = 0; w.victory_winners_mask = 0;
    for (unsigned i = 0; i < 6; ++i) {
        CHECK(smac_sim_add_base(&w, 6, xy[i][0], xy[i][1] + 8, "Alien", 10, NULL) == 0);
        w.bases[w.base_count - 1].facilities_mask[0] |= UINT64_C(1) << FAC_SUB;
    }
    w.factions[6].diplo_flags[1] |= SMAC_DIPLO_SURRENDERED;
    CHECK(smac_world_check_victory(&w) == 0);
    w.factions[6].diplo_flags[1] &= (uint16_t)~SMAC_DIPLO_SURRENDERED;
    CHECK(smac_world_check_victory(&w) == 1 && w.victory_type == SMAC_VICTORY_PROGENITOR);
    smac_world_free(&w);

    init_mixed_world(&w, &r, (1u << 1) | (1u << 2)); clear_starting_units(&w);
    w.turn = 10; w.game_rules = SMAC_RULE_DEFAULT_VICTORY;
    CHECK(smac_sim_add_base(&w, 1, 8, 16, "H1", 4, NULL) == 0);
    CHECK(smac_sim_add_base(&w, 2, 14, 16, "H2", 4, NULL) == 0);
    CHECK(smac_sim_add_base(&w, 6, 20, 16, "A6", 4, NULL) == 0);
    CHECK(smac_sim_add_base(&w, 7, 26, 16, "A7", 4, NULL) == 0);
    int32_t h1_att = smac_world_faction_attitude(&w, 1, 6);
    smac_sim_record_atrocity(&w, 6, 7, 0);
    CHECK(w.factions[6].sanctions_turns == 0 && w.factions[6].minor_atrocities == 0);
    CHECK(smac_world_faction_attitude(&w, 1, 6) == h1_att);
    CHECK((smac_world_diplo_flags(&w, 7, 6) & SMAC_DIPLO_ATROCITY_VICTIM) != 0 &&
          w.factions[7].attitude[6] == -100 && smac_world_faction_attitude(&w, 7, 6) <= -80);
    uint32_t alien_base = w.bases[2].id;
    set_active_faction(&w, 6);
    CHECK(smac_world_obliterate_base(&w, alien_base) == 0);
    CHECK(w.factions[6].sanctions_turns == 0 && w.factions[6].minor_atrocities == 0);
    w.factions[1].diplo_flags[2] = w.factions[2].diplo_flags[1] = SMAC_DIPLO_COMMLINK;
    set_active_faction(&w, 1);
    smac_diplo_offer offer = {.kind=SMAC_OFFER_GIFT, .from_faction=1, .to_faction=2,
                              .give_maps=1, .give_tech=-1, .want_tech=-1};
    uint32_t oid = 0; int accepted = 0;
    CHECK(smac_world_propose_diplomacy(&w, &offer, &oid, &accepted) == 0 && oid != 0);
    set_active_faction(&w, 2); w.sunspot_turns = 4;
    CHECK(smac_world_respond_offer(&w, oid, 1) == -1);
    w.sunspot_turns = 0;
    CHECK(smac_world_respond_offer(&w, oid, 1) == 0);
    w.factions[1].loan_turns[2] = w.factions[2].loan_turns[1] = 5;
    w.factions[1].loan_payment[2] = w.factions[2].loan_payment[1] = 10;
    set_active_faction(&w, 1);
    offer = (smac_diplo_offer){.kind=SMAC_OFFER_GIFT, .from_faction=1, .to_faction=2,
                               .give_maps=1, .give_tech=-1, .want_tech=-1};
    CHECK(smac_world_propose_diplomacy(&w, &offer, &oid, &accepted) == 0 && oid != 0);
    for (size_t i = 0; i < w.base_count; ++i) if (w.bases[i].faction_id == 2) w.bases[i].alive = 0;
    smac_sim_check_eliminations(&w);
    CHECK(w.factions[2].eliminated && !w.factions[1].loan_turns[2] &&
          !w.factions[2].loan_turns[1] && !w.factions[1].loan_payment[2] &&
          !w.factions[2].loan_payment[1]);
    int offer_live = 0;
    for (size_t i = 0; i < SMAC_SIM_MAX_OFFERS; ++i)
        if (w.offers[i].active && w.offers[i].id == oid) offer_live = 1;
    CHECK(!offer_live);
    smac_world_free(&w);

    /* Regression coverage for existing v12 Progenitor native-save validation. */
    init_mixed_world(&w, &r, (1u << 1) | (1u << 2)); clear_starting_units(&w);
    w.turn = 10; w.game_rules = SMAC_RULE_DEFAULT_VICTORY;
    for (unsigned i = 0; i < 4; ++i)
        CHECK(smac_sim_add_base(&w, (uint8_t[]){1,2,6,7}[i], xy[i][0], xy[i][1], "Base", 4, NULL) == 0);
    uint8_t *buf = NULL; size_t len = 0; smac_world loaded = {0};
    CHECK(smac_world_save_native(&w, &buf, &len) == 0 &&
          smac_world_load_native(buf, len, &r, &loaded) == 0);
    free(buf); buf = NULL;
    smac_world_free(&loaded);
#define REJECT_NATIVE() CHECK(smac_world_save_native(&w, &buf, &len) == -1 && buf == NULL)
    w.victory_type = SMAC_VICTORY_PROGENITOR;
    w.victory_faction = 1;
    w.victory_winners_mask = (uint8_t)(1u << 1);
    REJECT_NATIVE();
    w.victory_faction = 6;
    w.victory_winners_mask = (uint8_t)((1u << 1) | (1u << 6));
    REJECT_NATIVE();
#undef REJECT_NATIVE
    w.victory_type = SMAC_VICTORY_NONE; w.victory_faction = 0; w.victory_winners_mask = 0;
    CHECK(smac_world_save_native(&w, &buf, &len) == 0);
    free(buf);
    smac_world_free(&w);
}

int main(void)
{
    test_leader_capture_and_liberation();
    test_progenitor_victory_and_restrictions();
    test_v8_persistence_and_v7_compat();
    test_owner_progenitor_and_liberation();
    test_smax_victory_diplomacy_and_save_edges();
    return 0;
}
