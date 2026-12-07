/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "sim/world.h"
#include "sim/internal.h"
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

static const smac_rule_row rows[71] = {
    [0]={1,{1},.values={3}}, [1]={1,{1},.values={2}}, [5]={1,{1},.values={10}},
    [6]={1,{1},.values={10}}, [7]={1,{1},.values={100}}, [9]={1,{1},.values={-1}},
    [12]={1,{1},.values={7}}, [13]={1,{1},.values={14}}, [17]={2,{1,1},.values={3,2}},
    [20]={1,{1},.values={10}}, [21]={1,{1},.values={25}}, [29]={1,{1},.values={25}},
    [40]={1,{1},.values={25}}, [41]={1,{1},.values={10}}, [45]={1,{1},.values={20}},
    [57]={1,{1},.raw={"T0"}}, [59]={1,{1},.values={1}}, [61]={1,{1},.values={1}},
    [69]={1,{1},.values={1}}, [70]={1,{1},.values={10}},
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

enum { CH_FOOT, CH_ROVER, CH_JET, CH_MISSILE };
static smac_chassis chassis[4] = {
    [CH_FOOT]={"Foot",.triad=0,.speed=1,.cost=1,.preq_idx=NONE},
    [CH_ROVER]={"Rover",.triad=0,.speed=2,.cost=2,.preq_idx=NONE},
    [CH_JET]={"Jet",.triad=2,.speed=8,.range=2,.cost=8,.preq_idx=NONE},
    [CH_MISSILE]={"Missile",.triad=2,.speed=8,.range=1,.missile=1,.cost=12,.preq_idx=NONE},
};

static smac_reactor reactors[2] = {
    {"R1",.power=1,.preq_idx=NONE}, {"R2",.power=2,.preq_idx=NONE},
};

enum { WP_HAND, WP_CANNON, WP_CONV, WP_BUSTER, WP_PSI, WP_PROBE, WP_COLONY, WP_FORMER };
static smac_weapon weapons[8] = {
    [WP_HAND]={"Hand","Gun",.offense=1,.cost=1,.preq_idx=NONE},
    [WP_CANNON]={"Cannon","Cannon",.offense=4,.cost=4,.preq_idx=NONE},
    [WP_CONV]={"Conventional Payload","Conv",.offense=12,.cost=12,.preq_idx=NONE},
    [WP_BUSTER]={"Buster","Buster",.offense=99,.cost=4,.preq_idx=NONE},
    [WP_PSI]={"Psi","Psi",.offense=-1,.mode=2,.cost=10,.preq_idx=NONE},
    [WP_PROBE]={"Probe","Probe",.mode=11,.cost=4,.preq_idx=NONE},
    [WP_COLONY]={"Colony","Colony",.mode=8,.cost=10,.preq_idx=NONE},
    [WP_FORMER]={"Formers","Formers",.mode=9,.cost=6,.preq_idx=NONE},
};

static smac_defense defenses[2] = {
    {"Scout","Scout",.defense=1,.cost=1,.preq_idx=NONE},
    {"PsiDef","PsiDef",.defense=-1,.mode=2,.cost=6,.preq_idx=NONE},
};

#define PLACEHOLDER {"A",.preq_idx=NONE}
static smac_ability abilities[29] = {
    [0]=PLACEHOLDER, [1]=PLACEHOLDER, [2]=PLACEHOLDER, [3]=PLACEHOLDER, [4]=PLACEHOLDER,
    [5]={"AirSup",.cost=1,.preq_idx=NONE,.flags=0x00Fu},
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
    {"Former","Foot","Formers","Scout",.plan=9,.preq_idx=NONE},
    {"Scout","Foot","Hand","Scout",.plan=3,.preq_idx=NONE},
    {"Worm","Foot","Psi","PsiDef",.cost=8,.icon=3,.preq_idx=NONE},
};

enum {
    FAC_HQ=0, FAC_BANK=6, FAC_ODP=27, FAC_STOCK=28, FAC_COVERT=33, FAC_BROOD=34,
    FAC_AQUA=35, FAC_TRUNK=36, FAC_THERMO=37, FAC_FLECH=38, FAC_SUB=39, FAC_GEO=40,
    FAC_HS=50, FAC_MANIFOLD=51, FAC_NETHACK=52, FAC_CLOUD=53, FAC_GRID=54
};
static const smac_facility facilities[60] = {
    [FAC_HQ]={"Headquarters",.cost=5,.preq_idx=NONE,.free_tech_idx=NONE},
    [FAC_BANK]={"Energy Bank",.cost=8,.maint=1,.preq_idx=NONE,.free_tech_idx=NONE},
    [FAC_ODP]={"Orbital Defense Pod",.cost=12,.preq_idx=NONE,.free_tech_idx=NONE},
    [FAC_STOCK]={"Stockpile Energy",.cost=0,.maint=0,.preq_idx=NONE,.free_tech_idx=NONE},
    [FAC_COVERT]={"Covert Ops Center",.cost=10,.maint=2,.preq_idx=NONE,.free_tech_idx=NONE},
    [FAC_BROOD]={"Brood Pit",.cost=8,.maint=2,.preq_idx=NONE,.free_tech_idx=NONE},
    [FAC_AQUA]={"Aquafarm",.cost=8,.maint=1,.preq_idx=NONE,.free_tech_idx=NONE},
    [FAC_TRUNK]={"Subsea Trunkline",.cost=12,.maint=4,.preq_idx=NONE,.free_tech_idx=NONE},
    [FAC_THERMO]={"Thermocline Transducer",.cost=8,.maint=0,.preq_idx=NONE,.free_tech_idx=NONE},
    [FAC_FLECH]={"Flechette Defense System",.cost=12,.maint=2,.preq_idx=NONE,.free_tech_idx=NONE},
    [FAC_SUB]={"Subspace Generator",.cost=60,.maint=5,.preq_idx=NONE,.free_tech_idx=NONE},
    [FAC_GEO]={"Geosynchronous Survey Pod",.cost=16,.maint=4,.preq_idx=NONE,.free_tech_idx=NONE},
    [FAC_HS]={"Hunter-Seeker Algorithm",.is_project=1,.preq_idx=NONE,.free_tech_idx=NONE},
    [FAC_MANIFOLD]={"The Manifold Harmonics",.is_project=1,.preq_idx=NONE,.free_tech_idx=NONE},
    [FAC_NETHACK]={"The Nethack Terminus",.is_project=1,.preq_idx=NONE,.free_tech_idx=NONE},
    [FAC_CLOUD]={"The Cloudbase Academy",.is_project=1,.preq_idx=NONE,.free_tech_idx=NONE},
    [FAC_GRID]={"The Planetary Energy Grid",.is_project=1,.preq_idx=NONE,.free_tech_idx=NONE},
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
                              smac_facility out_facs[60], smac_socio_model out_models[16],
                              smac_rule_row out_rows[71], smac_proposal out_props[SMAC_PROPOSAL_COUNT])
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
    _Static_assert(SMAC_SIM_NATIVE_VERSION == 10, "expected native save version 10");
    smac_world copy = {0};
    uint8_t *buf = NULL;
    size_t len = 0;

    CHECK(smac_world_save_native(w, &buf, &len) == 0);
    CHECK(smac_world_load_native(buf, len, w->rules, &copy) == 0);
    CHECK(smac_world_hash(w) == smac_world_hash(&copy));
    smac_world_free(&copy);
    free(buf);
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
            tiles[y * (SIDE / 2) + x].raw[0] = (uint8_t)((y < SIDE / 2 ? 2 : 3) << 5);
    smac_map map = {.axis_x=SIDE,.axis_y=SIDE,.tiles=tiles,.tile_count=COUNT(tiles)};
    CHECK(smac_world_init_from_map(w, r, &map, 1, human_mask) == 0);
    for (size_t i = 0; i < TILES; ++i) w->tiles[i].owner = -1;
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

static inline uint16_t design_for(smac_world *w, uint8_t fac, uint8_t ch, uint8_t wp,
                                  uint8_t ar, uint32_t abil)
{
    uint8_t prior = w->active_faction;
    uint16_t id;
    set_active_faction(w, fac);
    CHECK(smac_world_design_proto(w, fac, &(smac_proto_spec){
        .chassis_id = ch, .weapon_id = wp, .armor_id = ar, .ability_flags = abil,
    }, &id) == 0);
    set_active_faction(w, prior);
    return id;
}

static void test_sea_and_base_facilities(void)
{
    smac_faction facs[2] = {
        {.file_stem = "H1"},
        {.file_stem = "A2", .mod_count = 1, .mods = {{"ALIEN", ""}}},
    };
    smac_rules r;
    smac_facility facility_rows[60];
    smac_socio_model model_rows[16];
    smac_rule_row rule_rows[71];
    smac_proposal proposal_rows[SMAC_PROPOSAL_COUNT];
    smac_world w = {0};
    init_rules(&r, facs, COUNT(facs), facility_rows, model_rows, rule_rows, proposal_rows);
    init_mixed_world(&w, &r, (1u << 1) | (1u << 2));

    uint32_t turn = w.turn;
    w.turn = 0;
    for (size_t i = 0; i < w.unit_count; ++i)
        smac_sim_kill_unit(&w, &w.units[i]);
    w.turn = turn;
    set_active_faction(&w, 1);

    uint32_t b1_id, b2_id;
    CHECK(smac_sim_add_base(&w, 1, 10, 16, "B1", 5, &b1_id) == 0);
    CHECK(smac_sim_add_base(&w, 2, 20, 22, "B2", 9, &b2_id) == 0);
    smac_sim_base *b1 = base_by_id(&w, b1_id);
    smac_sim_base *b2 = base_by_id(&w, b2_id);
    const struct {
        int32_t x, y;
        uint32_t item;
    } sea_tiles[] = {
        {10, 14, SMAC_ITEM_FARM}, {11, 15, SMAC_ITEM_MINE},
        {9, 15, SMAC_ITEM_SOLAR}, {10, 18, SMAC_ITEM_FARM},
    };
    b1->worked_mask = 1u;
    for (size_t i = 0; i < COUNT(sea_tiles); ++i) {
        smac_sim_tile *tile = smac_world_tile_at(&w, sea_tiles[i].x, sea_tiles[i].y);
        CHECK(tile != NULL);
        tile->items |= sea_tiles[i].item;
        uint8_t slot;
        for (slot = 1; slot < SMAC_SIM_BASE_RADIUS_TILES; ++slot) {
            int32_t dx, dy;
            CHECK(smac_world_base_radius_offset(slot, &dx, &dy) == 0);
            if (10 + dx == sea_tiles[i].x && 16 + dy == sea_tiles[i].y) {
                b1->worked_mask |= 1u << slot;
                break;
            }
        }
        CHECK(slot < SMAC_SIM_BASE_RADIUS_TILES);
    }
    smac_sim_recalc_base(&w, 0);
    int32_t n0 = b1->nutrients_net, m0 = b1->minerals_net, e0 = b1->energy_net;
    b1->facilities_mask[0] |= UINT64_C(1) << FAC_AQUA;
    smac_sim_recalc_base(&w, 0);
    CHECK(b1->nutrients_net == n0 + 1);
    b1->facilities_mask[0] |= UINT64_C(1) << FAC_TRUNK;
    smac_sim_recalc_base(&w, 0);
    CHECK(b1->minerals_net == m0 + 1);
    b1->facilities_mask[0] |= UINT64_C(1) << FAC_THERMO;
    smac_sim_recalc_base(&w, 0);
    CHECK(b1->energy_net == e0 + 1);
    smac_sim_auto_assign_workers(&w, 0);
    b1->facilities_mask[0] = UINT64_C(1);
    b1->worked_mask = 1u;
    for (size_t i = 0; i < COUNT(sea_tiles); ++i)
        smac_world_tile_at(&w, sea_tiles[i].x, sea_tiles[i].y)->items &= ~sea_tiles[i].item;

    uint32_t worm_id, scout1_id, scout2_id, attacker_id;
    CHECK(smac_sim_add_unit(&w, 1, 3, 10, 16, -1, &worm_id) == 0);
    smac_sim_unit *worm = unit_by_id(&w, worm_id);
    worm->morale = 2;
    smac_sim_apply_base_morale(&w, b1, worm);
    int morale_without = worm->morale;
    int32_t raw_without = smac_sim_base_unit_raw_cost(&w, b1, 3);
    CHECK(raw_without > 0);
    b1->facilities_mask[0] |= UINT64_C(1) << FAC_BROOD;
    CHECK(smac_sim_base_unit_raw_cost(&w, b1, 3) == (raw_without * 3) / 4);
    worm->morale = 2;
    smac_sim_apply_base_morale(&w, b1, worm);
    CHECK(worm->morale == morale_without + 1);

    b1->facilities_mask[0] &= ~(UINT64_C(1) << FAC_BROOD);
    b1->pop_size = 6;
    CHECK(smac_sim_add_unit(&w, 1, 2, 10, 16, -1, &scout1_id) == 0);
    CHECK(smac_sim_add_unit(&w, 1, 2, 10, 16, -1, &scout2_id) == 0);
    CHECK(smac_world_set_alloc(&w, 1, 50, 0, 50) == 0);
    CHECK(b1->drones == 1);
    b1->facilities_mask[0] |= UINT64_C(1) << FAC_BROOD;
    smac_sim_recalc_base(&w, 0);
    CHECK(b1->drones == 0);

    model_rows[1].deltas[SMAC_SOCIO_PLANET] = -2;
    w.factions[1].socio[0] = 1;
    smac_sim_tile *center = smac_world_tile_at(&w, 10, 16);
    center->items |= SMAC_ITEM_FUNGUS;
    unit_by_id(&w, worm_id)->morale = 1;
    CHECK(smac_sim_add_unit(&w, 2, 2, 12, 16, -1, &attacker_id) == 0);
    smac_combat_result odds;
    CHECK(smac_world_combat_odds(&w, attacker_id, 10, 16, 0, &odds) == 0);
    CHECK(odds.defender_id == worm_id);
    uint32_t dfs_with = odds.defender_strength;
    b1->facilities_mask[0] &= ~(UINT64_C(1) << FAC_BROOD);
    CHECK(smac_world_combat_odds(&w, attacker_id, 10, 16, 0, &odds) == 0);
    CHECK(odds.defender_id == worm_id);
    uint32_t dfs_without = odds.defender_strength;
    CHECK(dfs_with > dfs_without);
    CHECK(dfs_with == 300 && dfs_without == 262);
    smac_sim_kill_unit(&w, unit_by_id(&w, worm_id));
    smac_sim_kill_unit(&w, unit_by_id(&w, scout1_id));
    smac_sim_kill_unit(&w, unit_by_id(&w, scout2_id));
    smac_sim_kill_unit(&w, unit_by_id(&w, attacker_id));
    center->items &= ~SMAC_ITEM_FUNGUS;
    w.factions[1].socio[0] = 0;
    model_rows[1].deltas[SMAC_SOCIO_PLANET] = 0;
    b1->pop_size = 1;

    uint32_t probe_id;
    uint16_t probe_proto = design_for(&w, 1, CH_ROVER, WP_PROBE, 0, 0);
    CHECK(smac_sim_add_unit(&w, 1, probe_proto, 10, 16, -1, &probe_id) == 0);
    smac_sim_unit *probe = unit_by_id(&w, probe_id);
    probe->morale = 2;
    smac_sim_apply_base_morale(&w, b1, probe);
    morale_without = probe->morale;
    b1->facilities_mask[0] |= UINT64_C(1) << FAC_COVERT;
    probe->morale = 2;
    smac_sim_apply_base_morale(&w, b1, probe);
    CHECK(probe->morale == morale_without + 2);
    smac_sim_kill_unit(&w, probe);
    b1->facilities_mask[0] &= ~(UINT64_C(1) << FAC_COVERT);

    probe_proto = design_for(&w, 2, CH_ROVER, WP_PROBE, 0, 0);
    CHECK(smac_sim_add_unit(&w, 2, probe_proto, 12, 16, -1, &probe_id) == 0);
    w.factions[2].energy_credits = 10000;
    set_active_faction(&w, 2);
    const smac_probe_order order = {
        .mission = SMAC_PROBE_MIND_CONTROL, .target_x = 10, .target_y = 16,
    };
    /* Remove HQ immunity and hold the facility count constant for both quotes. */
    b1->facilities_mask[0] = UINT64_C(1) << FAC_BANK;
    smac_sim_recalc_base(&w, 0);
    int32_t cost_before = smac_world_probe_cost(&w, probe_id, &order);
    CHECK(cost_before > 0);
    b1->facilities_mask[0] = UINT64_C(1) << FAC_COVERT;
    int32_t cost_after = smac_world_probe_cost(&w, probe_id, &order);
    CHECK(cost_after == cost_before * 2);
    smac_sim_kill_unit(&w, unit_by_id(&w, probe_id));
    b1->facilities_mask[0] = UINT64_C(1);
    set_active_faction(&w, 1);

    b1->pop_size = 12;
    CHECK(!smac_world_base_can_build(&w, b1_id, 1, FAC_SUB));
    CHECK(!smac_world_base_can_build(&w, b2_id, 1, FAC_SUB));
    b2->pop_size = 10;
    CHECK(smac_world_base_can_build(&w, b2_id, 1, FAC_SUB));
    rule_rows[70].values[0] = 12;
    CHECK(!smac_world_base_can_build(&w, b2_id, 1, FAC_SUB));
    b2->pop_size = 12;
    CHECK(smac_world_base_can_build(&w, b2_id, 1, FAC_SUB));
    rule_rows[70].values[0] = 10;
    b1->pop_size = 1;

    smac_world_tile_at(&w, 16, 16)->visibility_mask &= (uint8_t)~(1u << 1);
    CHECK(!smac_world_tile_in_sight(&w, 16, 16, 1));
    CHECK(!smac_sim_tile_has_friendly_sensor(&w, 14, 16, 1));
    CHECK(smac_world_set_base_prod(&w, b1_id, 1, FAC_GEO) == 0);
    b1->minerals_stored = 160;
    CHECK(smac_world_end_turn(&w) == 0);
    CHECK(smac_world_end_turn(&w) == 0);
    CHECK(smac_sim_base_has_facility(base_by_id(&w, b1_id), FAC_GEO));
    CHECK(smac_world_tile_visible(&w, 16, 16, 1));
    CHECK(smac_world_tile_in_sight(&w, 16, 16, 1));
    CHECK(smac_sim_tile_has_friendly_sensor(&w, 14, 16, 1));

    CHECK(smac_sim_add_unit(&w, 1, 2, 14, 16, -1, &scout1_id) == 0);
    CHECK(smac_sim_add_unit(&w, 2, 2, 16, 16, -1, &attacker_id) == 0);
    unit_by_id(&w, scout1_id)->morale = 2;
    unit_by_id(&w, attacker_id)->morale = 2;
    CHECK(smac_world_combat_odds(&w, attacker_id, 14, 16, 0, &odds) == 0);
    CHECK(odds.defender_strength == 125);
    smac_world_free(&w);
}

static void test_flechette_and_manifold_cloudbase(void)
{
    smac_faction facs[3] = {{.file_stem = "H1"}, {.file_stem = "H2"}, {.file_stem = "H3"}};
    smac_rules r;
    smac_facility facility_rows[60];
    smac_socio_model model_rows[16];
    smac_rule_row rule_rows[71];
    smac_proposal proposal_rows[SMAC_PROPOSAL_COUNT];
    smac_world w = {0};
    init_rules(&r, facs, COUNT(facs), facility_rows, model_rows, rule_rows, proposal_rows);
    init_mixed_world(&w, &r, (1u << 1) | (1u << 2) | (1u << 3));

    uint32_t turn = w.turn;
    w.turn = 0;
    for (size_t i = 0; i < w.unit_count; ++i)
        smac_sim_kill_unit(&w, &w.units[i]);
    w.turn = turn;
    set_active_faction(&w, 1);

    uint32_t b1_id, b2_id, b3_id, b4_id, b5_id;
    CHECK(smac_sim_add_base(&w, 1, 10, 16, "B1", 1, &b1_id) == 0);
    CHECK(smac_sim_add_base(&w, 1, 16, 18, "B2", 1, &b2_id) == 0);
    CHECK(smac_sim_add_base(&w, 1, 20, 16, "B3", 1, &b3_id) == 0);
    CHECK(smac_sim_add_base(&w, 2, 20, 26, "B4", 1, &b4_id) == 0);
    CHECK(smac_sim_add_base(&w, 3, 12, 18, "B5", 1, &b5_id) == 0);
    smac_sim_base *b1 = base_by_id(&w, b1_id);
    smac_sim_base *b2 = base_by_id(&w, b2_id);
    smac_sim_base *b3 = base_by_id(&w, b3_id);
    smac_sim_base *b5 = base_by_id(&w, b5_id);
    CHECK(smac_sim_base_has_facility(b1, FAC_HQ));
    CHECK(smac_sim_base_has_facility(base_by_id(&w, b4_id), FAC_HQ));

    const uint64_t flech = UINT64_C(1) << FAC_FLECH;
    const uint64_t odp = UINT64_C(1) << FAC_ODP;
    const uint64_t manifold = UINT64_C(1) << FAC_MANIFOLD;
    uint32_t scout_id, missile_id;
    uint16_t conv = design_for(&w, 2, CH_MISSILE, WP_CONV, 0, 0);
    CHECK(smac_sim_add_unit(&w, 1, 2, 14, 16, -1, &scout_id) == 0);
    CHECK(smac_sim_add_unit(&w, 2, conv, 12, 16, -1, &missile_id) == 0);
    unit_by_id(&w, scout_id)->morale = 2;
    unit_by_id(&w, missile_id)->morale = 2;
    smac_combat_result odds;
    CHECK(smac_world_combat_odds(&w, missile_id, 14, 16, 0, &odds) == 0);
    CHECK(odds.defender_strength == 100);
    b1->facilities_mask[0] |= flech;
    CHECK(smac_world_combat_odds(&w, missile_id, 14, 16, 0, &odds) == 0);
    CHECK(odds.defender_strength == 150);
    b2->facilities_mask[0] |= flech;
    CHECK(smac_world_combat_odds(&w, missile_id, 14, 16, 0, &odds) == 0);
    CHECK(odds.defender_strength == 225);
    b1->facilities_mask[0] &= ~flech;
    b2->facilities_mask[0] &= ~flech;
    b3->facilities_mask[0] |= flech;
    CHECK(smac_world_combat_odds(&w, missile_id, 14, 16, 0, &odds) == 0);
    CHECK(odds.defender_strength == 100);
    smac_sim_kill_unit(&w, unit_by_id(&w, missile_id));
    b3->facilities_mask[0] &= ~flech;

    set_active_faction(&w, 2);
    uint16_t buster = design_for(&w, 2, CH_MISSILE, WP_BUSTER, 0, 0);
    smac_combat_result cr;
    smac_sim_tile blast_tiles[TILES];
    smac_sim_tile *target = smac_world_tile_at(&w, 14, 16);
    target->altitude_level = 3;
    memcpy(blast_tiles, w.tiles, sizeof blast_tiles);
    b5->facilities_mask[0] |= flech;
    for (uint32_t seed = 1; seed <= 8; ++seed) {
        smac_rng_seed(&w.rng, seed);
        CHECK(smac_sim_add_unit(&w, 2, buster, 12, 16, -1, &missile_id) == 0);
        CHECK(smac_world_launch_planet_buster(&w, missile_id, 14, 16, &cr) == 0);
        CHECK(cr.happened && cr.attacker_won && target->altitude_level < 3);
        memcpy(w.tiles, blast_tiles, sizeof blast_tiles);
        CHECK(smac_sim_add_unit(&w, 1, 2, 14, 16, -1, &scout_id) == 0);
        unit_by_id(&w, scout_id)->morale = 2;
    }
    b5->facilities_mask[0] &= ~flech;
    b1->facilities_mask[0] |= flech;

    unsigned hits[2] = {0};
    for (size_t i = 0; i < COUNT(hits); ++i) {
        for (uint32_t seed = 1; seed <= 32; ++seed) {
            smac_rng_seed(&w.rng, seed);
            CHECK(smac_sim_add_unit(&w, 2, buster, 12, 16, -1, &missile_id) == 0);
            CHECK(smac_world_launch_planet_buster(&w, missile_id, 14, 16, &cr) == 0);
            CHECK(cr.happened);
            CHECK(b1->facilities_mask[0] & flech);
            if (!cr.attacker_won) {
                CHECK(target->altitude_level == 3);
                ++hits[i];
            } else {
                CHECK(target->altitude_level < 3);
                memcpy(w.tiles, blast_tiles, sizeof blast_tiles);
                CHECK(smac_sim_add_unit(&w, 1, 2, 14, 16, -1, &scout_id) == 0);
                unit_by_id(&w, scout_id)->morale = 2;
            }
        }
        if (i == 0) {
            CHECK(hits[0] > 0 && hits[0] < 32);
            b2->facilities_mask[0] |= flech;
        }
    }
    CHECK(hits[1] >= hits[0]);
    b1->facilities_mask[0] |= odp;
    CHECK(smac_sim_add_unit(&w, 2, buster, 12, 16, -1, &missile_id) == 0);
    CHECK(smac_world_launch_planet_buster(&w, missile_id, 14, 16, &cr) == 0);
    CHECK(cr.happened && !cr.attacker_won);
    CHECK(!(b1->facilities_mask[0] & odp));
    CHECK(b1->facilities_mask[0] & flech);
    set_active_faction(&w, 1);
    b1->facilities_mask[0] &= ~flech;
    b2->facilities_mask[0] &= ~flech;
    smac_sim_kill_unit(&w, unit_by_id(&w, scout_id));

    b1->facilities_mask[0] |= manifold;
    smac_world_tile_at(&w, 20, 20)->items = SMAC_ITEM_FUNGUS;
    smac_world_tile_at(&w, 22, 20)->items = SMAC_ITEM_MONOLITH;
    model_rows[1].deltas[SMAC_SOCIO_PLANET] = 1;
    model_rows[2].deltas[SMAC_SOCIO_PLANET] = 2;
    model_rows[3].deltas[SMAC_SOCIO_PLANET] = 3;
    model_rows[5].deltas[SMAC_SOCIO_PLANET] = -1;
    const struct {
        uint8_t slot0, slot1;
        smac_tile_yield fungus, monolith;
    } yields[] = {
        {0, 1, {0, 0, 0}, {2, 2, 2}},
        {0, 0, {0, 0, 1}, {2, 2, 3}},
        {1, 0, {1, 0, 1}, {3, 2, 3}},
        {2, 0, {1, 1, 1}, {3, 3, 3}},
        {3, 0, {1, 1, 2}, {3, 3, 4}},
    };
    for (size_t i = 0; i < COUNT(yields); ++i) {
        smac_tile_yield yield;
        w.factions[1].socio[0] = yields[i].slot0;
        w.factions[1].socio[1] = yields[i].slot1;
        CHECK(smac_world_tile_yield(&w, 20, 20, 1, &yield) == 0);
        CHECK(yield.nutrients == yields[i].fungus.nutrients &&
              yield.minerals == yields[i].fungus.minerals &&
              yield.energy == yields[i].fungus.energy);
        CHECK(smac_world_tile_yield(&w, 22, 20, 1, &yield) == 0);
        CHECK(yield.nutrients == yields[i].monolith.nutrients &&
              yield.minerals == yields[i].monolith.minerals &&
              yield.energy == yields[i].monolith.energy);
    }
    w.factions[1].socio[0] = w.factions[1].socio[1] = 0;

    b1->facilities_mask[0] &= ~manifold;
    b1->facilities_mask[0] |= UINT64_C(1) << FAC_CLOUD;
    uint16_t jet1 = design_for(&w, 1, CH_JET, WP_HAND, 0, 0);
    uint16_t jet2 = design_for(&w, 2, CH_JET, WP_HAND, 0, 0);
    uint32_t j1, j2;
    CHECK(smac_sim_add_unit(&w, 1, jet1, 10, 16, -1, &j1) == 0);
    CHECK(smac_sim_add_unit(&w, 2, jet2, 12, 16, -1, &j2) == 0);
    CHECK(smac_sim_unit_max_moves_thirds(&w, unit_by_id(&w, j1)) == 30);
    CHECK(smac_sim_unit_max_moves_thirds(&w, unit_by_id(&w, j2)) == 24);
    unit_by_id(&w, j1)->morale = 2;
    smac_sim_apply_base_morale(&w, b1, unit_by_id(&w, j1));
    CHECK(unit_by_id(&w, j1)->morale == 4);
    unit_by_id(&w, j1)->morale = 2;
    unit_by_id(&w, j2)->morale = 2;
    CHECK(smac_world_combat_odds(&w, j2, 10, 16, 0, &odds) == 0);
    CHECK(odds.defender_strength == 200);
    smac_world_free(&w);
}

static void test_energy_grid_and_nethack(void)
{
    smac_faction facs[2] = {{.file_stem = "H1"}, {.file_stem = "H2"}};
    smac_rules r;
    smac_facility facility_rows[60];
    smac_socio_model model_rows[16];
    smac_rule_row rule_rows[71];
    smac_proposal proposal_rows[SMAC_PROPOSAL_COUNT];
    smac_world w = {0};
    init_rules(&r, facs, COUNT(facs), facility_rows, model_rows, rule_rows, proposal_rows);
    init_mixed_world(&w, &r, (1u << 1) | (1u << 2));
    uint32_t turn = w.turn;
    w.turn = 0;
    for (size_t i = 0; i < w.unit_count; ++i)
        smac_sim_kill_unit(&w, &w.units[i]);
    w.turn = turn;
    set_active_faction(&w, 1);

    uint32_t b1_id, b2_id, b3_id, b4_id;
    CHECK(smac_sim_add_base(&w, 1, 10, 16, "B1", 4, &b1_id) == 0);
    CHECK(smac_sim_add_base(&w, 1, 18, 16, "B2", 1, &b2_id) == 0);
    CHECK(smac_sim_add_base(&w, 2, 10, 26, "B3", 1, &b3_id) == 0);
    CHECK(smac_sim_add_base(&w, 2, 14, 16, "B4", 2, &b4_id) == 0);
    smac_sim_base *b1 = base_by_id(&w, b1_id), *b2 = base_by_id(&w, b2_id);
    const uint64_t bank = UINT64_C(1) << FAC_BANK, grid = UINT64_C(1) << FAC_GRID;
    const uint64_t nethack = UINT64_C(1) << FAC_NETHACK;
    base_by_id(&w, b4_id)->facilities_mask[0] = bank;
    CHECK(smac_sim_base_has_facility(b1, FAC_HQ));
    CHECK(smac_sim_base_has_facility(base_by_id(&w, b3_id), FAC_HQ));

    b1->worked_mask = 1u;
    for (uint8_t slot = 1; slot < SMAC_SIM_BASE_RADIUS_TILES; ++slot) {
        int32_t dx, dy;
        CHECK(smac_world_base_radius_offset(slot, &dx, &dy) == 0);
        if ((dy == 0 && (dx == 2 || dx == -2)) || (dx == 1 && dy == 1)) {
            smac_sim_tile *tile = smac_world_tile_at(&w, 10 + dx, 16 + dy);
            tile->rockiness = 2;
            tile->items |= SMAC_ITEM_MINE | SMAC_ITEM_SOLAR | SMAC_ITEM_RIVER | SMAC_ITEM_ENERGY_RES;
            b1->worked_mask |= 1u << slot;
        }
    }
    CHECK(smac_world_set_alloc(&w, 1, 50, 0, 50) == 0);
    smac_sim_recalc_base(&w, 0);
    int32_t econ_base = b1->economy_out;
    CHECK(econ_base >= 2);
    b2->facilities_mask[0] |= grid;
    smac_sim_recalc_base(&w, 0);
    int32_t econ_grid = b1->economy_out;
    CHECK(econ_grid > econ_base);
    b1->facilities_mask[0] |= bank;
    smac_sim_recalc_base(&w, 0);
    CHECK(b1->economy_out == econ_grid);
    b1->facilities_mask[0] &= ~bank;
    b2->facilities_mask[0] &= ~grid;
    smac_sim_recalc_base(&w, 0);

    int32_t mnet = b1->minerals_net, hurry_ec = 0;
    CHECK(mnet >= 8);
    b1->nutrients_stored = 0;
    CHECK(smac_world_set_base_prod(&w, b1_id, 1, FAC_STOCK) == 0);
    CHECK(smac_world_hurry_cost(&w, b1_id, &hurry_ec) != 0);
    b1->minerals_stored = 7;
    b2->prod_is_facility = 0;
    b2->prod_id = 2;
    int32_t ec0 = w.factions[1].energy_credits, econ0 = b1->economy_out, b2_econ0 = b2->economy_out;
    CHECK(smac_world_end_turn(&w) == 0);
    CHECK(smac_world_end_turn(&w) == 0);
    b1 = base_by_id(&w, b1_id);
    b2 = base_by_id(&w, b2_id);
    CHECK(!smac_sim_base_has_facility(b1, FAC_STOCK));
    CHECK(b1->prod_is_facility && b1->prod_id == FAC_STOCK);
    CHECK(b1->minerals_stored == 7);
    CHECK(w.factions[1].energy_credits - ec0 == econ0 + b2_econ0 + mnet / 2);
    b2->facilities_mask[0] |= grid;
    smac_sim_recalc_faction_bases(&w, 1);
    int32_t ec1 = w.factions[1].energy_credits, econ1 = b1->economy_out, b2_econ1 = b2->economy_out;
    int32_t mnet1 = b1->minerals_net;
    CHECK(smac_world_end_turn(&w) == 0);
    CHECK(smac_world_end_turn(&w) == 0);
    b1 = base_by_id(&w, b1_id);
    b2 = base_by_id(&w, b2_id);
    CHECK(w.factions[1].energy_credits - ec1 == econ1 + b2_econ1 + (mnet1 * 5) / 8);
    CHECK((mnet1 * 5) / 8 > mnet1 / 2);

    w.factions[2].is_human = 0;
    set_active_faction(&w, 2);
    smac_sim_base *b4 = base_by_id(&w, b4_id);
    b4->prod_is_facility = 1;
    b4->prod_id = FAC_STOCK;
    b4->minerals_stored = 0;
    CHECK(smac_world_ai_govern_base(&w, b4_id, SMAC_GOV_PROD) == 0);
    CHECK(!(b4->prod_is_facility && b4->prod_id == FAC_STOCK));
    w.factions[2].is_human = 1;
    set_active_faction(&w, 1);

    b2->facilities_mask[0] &= ~grid;
    uint16_t p1_proto, p2_proto;
    smac_proto_spec spec = {.chassis_id = CH_ROVER, .weapon_id = WP_PROBE};
    CHECK(smac_world_design_proto(&w, 1, &spec, &p1_proto) == 0);
    spec.reactor_id = 1;
    CHECK(smac_world_design_proto(&w, 1, &spec, &p2_proto) == 0);
    uint32_t p1_id, p2_id;
    CHECK(smac_sim_add_unit(&w, 1, p1_proto, 10, 16, -1, &p1_id) == 0);
    CHECK(smac_sim_add_unit(&w, 1, p2_proto, 12, 16, -1, &p2_id) == 0);
    smac_sim_unit *p1 = unit_by_id(&w, p1_id);
    p1->morale = 2;
    smac_sim_apply_base_morale(&w, b1, p1);
    int morale = p1->morale;
    b2->facilities_mask[0] |= nethack;
    p1->morale = 2;
    smac_sim_apply_base_morale(&w, b1, p1);
    CHECK(p1->morale == morale + 1);
    b2->facilities_mask[0] &= ~nethack;
    smac_sim_kill_unit(&w, p1);
    CHECK(smac_sim_add_unit(&w, 1, p1_proto, 12, 16, -1, &p1_id) == 0);
    w.factions[1].energy_credits = 10000;
    const smac_probe_order ord = {.mission = SMAC_PROBE_MIND_CONTROL, .target_x = 14, .target_y = 16};
    int32_t c0 = smac_world_probe_cost(&w, p1_id, &ord);
    CHECK(c0 > 0);
    b2->facilities_mask[0] |= nethack;
    CHECK(smac_world_probe_cost(&w, p1_id, &ord) == (c0 * 75) / 100);
    b2->facilities_mask[0] &= ~nethack;
    base_by_id(&w, b3_id)->facilities_mask[0] |= UINT64_C(1) << FAC_HS;
    CHECK(smac_world_probe_cost(&w, p1_id, &ord) == -1);
    CHECK(smac_world_probe_cost(&w, p2_id, &ord) == -1);
    b2->facilities_mask[0] |= nethack;
    CHECK(smac_world_probe_cost(&w, p1_id, &ord) == -1);
    CHECK(smac_world_probe_cost(&w, p2_id, &ord) > 0);
    smac_sim_recalc_faction_bases(&w, 1);
    smac_sim_recalc_faction_bases(&w, 2);
    check_round_trip(&w);
    smac_world_free(&w);
}

static void test_owner_expansion_facilities_and_techs(void)
{
    const char *dir = getenv("SMAC_OWNER_DIR");
    if (!dir || !*dir) return;

    smac_vfs *vfs = smac_vfs_open(dir, NULL);
    CHECK(vfs);
    const char *base_path = path_for_hash(vfs, UINT64_C(0xe1161c9015027a4d));
    const char *exp_path = path_for_hash(vfs, UINT64_C(0x1685918632c7e40f));
    CHECK(base_path && exp_path);
    smac_rules rb = {0}, re = {0};
    CHECK(smac_rules_load(vfs, base_path, &rb) == 0);
    CHECK(smac_rules_load(vfs, exp_path, &re) == 0);
    CHECK(!rb.is_expansion && rb.facility_count == 71u && rb.tech_count == 89u);
    CHECK(re.is_expansion && re.facility_count == 133u && re.tech_count == 89u);

    for (size_t i = 0; i < 33; ++i) {
        CHECK(re.facilities[i].cost == rb.facilities[i].cost &&
              re.facilities[i].maint == rb.facilities[i].maint &&
              !rb.facilities[i].is_project && !re.facilities[i].is_project);
    }

    const int exp_costs[8] = {10, 8, 8, 12, 8, 12, 60, 16};
    const int exp_maint[8] = {2, 2, 1, 4, 0, 2, 5, 4};
    for (size_t i = 0; i < COUNT(exp_costs); ++i) {
        const smac_facility *f = &re.facilities[33 + i];
        CHECK(!f->is_project && f->preq_idx != SMAC_PREQ_DISABLE &&
              f->cost == exp_costs[i] && f->maint == exp_maint[i]);
    }
    for (size_t i = 41; i <= 63; ++i)
        CHECK(re.facilities[i].preq_idx == SMAC_PREQ_DISABLE);

    for (size_t i = 0; i < 4; ++i) {
        const smac_facility *fb = &rb.facilities[33 + i];
        const smac_facility *fe = &re.facilities[64 + i];
        CHECK(!fb->is_project && fb->cost == 12 && fb->maint == 0);
        CHECK(!fe->is_project && fe->cost == 12 && fe->maint == 0);
    }
    const smac_facility *fb = &rb.facilities[37];
    const smac_facility *fe = &re.facilities[68];
    CHECK(!fb->is_project && fb->cost == 0 && fb->maint == 0 && fb->preq_idx == NONE);
    CHECK(!fe->is_project && fe->cost == 0 && fe->maint == 0 && fe->preq_idx == NONE);

    for (size_t i = 0; i < 33; ++i) {
        CHECK(rb.facilities[38 + i].is_project && re.facilities[69 + i].is_project &&
              re.facilities[69 + i].cost == rb.facilities[38 + i].cost);
    }
    const int proj_costs[4] = {50, 40, 30, 30};
    for (size_t i = 0; i < COUNT(proj_costs); ++i) {
        const smac_facility *f = &re.facilities[102 + i];
        CHECK(f->is_project && f->preq_idx != SMAC_PREQ_DISABLE && f->cost == proj_costs[i]);
    }
    for (size_t i = 106; i <= 132; ++i)
        CHECK(re.facilities[i].is_project && re.facilities[i].preq_idx == SMAC_PREQ_DISABLE);

    for (size_t i = 78; i <= 86; ++i) {
        CHECK(rb.techs[i].preq1_idx == SMAC_PREQ_DISABLE &&
              rb.techs[i].preq2_idx == SMAC_PREQ_DISABLE);
        CHECK(re.techs[i].preq1_idx != SMAC_PREQ_DISABLE);
    }
    CHECK(re.techs[78].preq1_idx == NONE && re.techs[78].preq2_idx == NONE);
    CHECK((re.techs[84].flags & 0x001u) != 0);
    CHECK(rb.techs[87].preq1_idx == SMAC_PREQ_DISABLE &&
          re.techs[87].preq1_idx == SMAC_PREQ_DISABLE);
    const struct {
        size_t idx;
        int32_t expected;
    } changed_preqs[] = {{17, 80}, {34, 85}, {56, 84}, {61, 81}};
    for (size_t i = 0; i < COUNT(changed_preqs); ++i) {
        size_t idx = changed_preqs[i].idx;
        int32_t expected = changed_preqs[i].expected;
        CHECK(re.techs[idx].preq1_idx == expected && rb.techs[idx].preq1_idx != expected);
    }

    smac_world w = {0};
    init_mixed_world(&w, &re, 0x06u);
    uint32_t turn = w.turn;
    w.turn = 0;
    for (size_t i = 0; i < w.unit_count; ++i)
        smac_sim_kill_unit(&w, &w.units[i]);
    w.turn = turn;
    set_active_faction(&w, 1);

    uint32_t b1_id;
    CHECK(smac_sim_add_base(&w, 1, 10, 16, "B1", 4, &b1_id) == 0);
    CHECK(smac_world_set_base_prod(&w, b1_id, 1, 68) == 0);
    for (int32_t t = 0; t <= 86; ++t) {
        if (t != 84 && t != 85)
            smac_sim_grant_tech(&w, 1, t);
    }
    w.factions[1].research_target = 84;
    w.factions[1].research_accum = 1000000;
    CHECK(smac_world_end_turn(&w) == 0);
    CHECK(smac_sim_faction_has_tech(&w, 1, 84) && smac_sim_faction_has_tech(&w, 1, 85));
    set_active_faction(&w, 1);

    smac_sim_base *b1 = base_by_id(&w, b1_id);
    const size_t slots[] = {40, 102, 105};
    for (size_t i = 0; i < COUNT(slots); ++i) {
        size_t slot = slots[i];
        b1->facilities_mask[slot / 64] |= UINT64_C(1) << (slot % 64);
    }
    smac_sim_recalc_base(&w, 0);
    CHECK(smac_world_tile_in_sight(&w, 16, 16, 1));
    CHECK(smac_sim_tile_has_friendly_sensor(&w, 14, 16, 1));

    uint64_t digest = smac_world_hash(&w);
    check_round_trip(&w);
    printf("L4_EXP_FAC_DIGEST=%016" PRIx64 "\n", digest);
    smac_world_free(&w);
    smac_rules_free(&re);
    smac_rules_free(&rb);
    smac_vfs_close(vfs);
}

int main(void)
{
    test_sea_and_base_facilities();
    test_flechette_and_manifold_cloudbase();
    test_energy_grid_and_nethack();
    test_owner_expansion_facilities_and_techs();
    return 0;
}
