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

static void test_stealth_and_orbit(const smac_rules *r, smac_facility *fr)
{
    smac_world w = {0};
    uint32_t base_id, sub_id, scout_id;
    size_t index;
    init_mixed_world(&w, r, (1u << 1) | (1u << 2));
    for (size_t i = 0; i < w.unit_count; ++i) smac_sim_kill_unit(&w, &w.units[i]);
    set_active_faction(&w, 1);
    CHECK(smac_sim_add_base(&w, 1, 10, 16, "Orbit", 3, &base_id) == 0);
    CHECK(smac_sim_find_base_index(&w, base_id, &index) == 0);
    smac_sim_base *b = &w.bases[index];

    /* A submarine in the base radius is in sight, but remains concealed. */
    CHECK(smac_sim_add_unit(&w, 2, 2, 13, 17, -1, &sub_id) == 0);
    w.protos[2].triad = 1;
    w.protos[2].ability_flags |= SMAC_ABIL_SUBMARINE;
    CHECK(smac_world_tile_in_sight(&w, 13, 17, 1));
    CHECK(!smac_world_unit_visible_to(&w, sub_id, 1));
    CHECK(smac_world_unit_visible_to(&w, sub_id, 2));
    CHECK(smac_sim_add_unit(&w, 1, 1, 12, 16, -1, &scout_id) == 0);
    CHECK(smac_world_unit_visible_to(&w, sub_id, 1));
    unit_by_id(&w, scout_id)->x = 10;
    CHECK(!smac_world_unit_visible_to(&w, sub_id, 1));
    w.protos[1].offense = 1;
    const smac_sim_tile *target = smac_world_tile_at_const(&w, 13, 17);
    CHECK(!smac_sim_can_attack_unit(&w, unit_by_id(&w, scout_id), unit_by_id(&w, sub_id), target));
    w.protos[1].ability_flags |= SMAC_ABIL_HEAVY_ARTILLERY;
    CHECK(!smac_world_can_bombard(&w, scout_id, 13, 17));
    w.protos[1].ability_flags |= SMAC_ABIL_DEEP_RADAR;
    CHECK(smac_world_unit_visible_to(&w, sub_id, 1));
    CHECK(smac_world_can_bombard(&w, scout_id, 13, 17));
    w.protos[1].ability_flags &= ~SMAC_ABIL_HEAVY_ARTILLERY;
    CHECK(smac_sim_can_attack_unit(&w, unit_by_id(&w, scout_id), unit_by_id(&w, sub_id), target));
    w.protos[1].ability_flags &= ~SMAC_ABIL_DEEP_RADAR;
    smac_sim_tile *tile = smac_world_tile_at(&w, 13, 17);
    CHECK(tile != NULL);
    CHECK(tile->owner == 1);
    tile->items |= SMAC_ITEM_SENSOR;
    tile->owner = 2;
    CHECK(!smac_world_unit_visible_to(&w, sub_id, 1));
    tile->owner = 1;
    CHECK(smac_world_unit_visible_to(&w, sub_id, 1));
    smac_sim_kill_unit(&w, unit_by_id(&w, scout_id));
    smac_sim_kill_unit(&w, unit_by_id(&w, sub_id));

    fr[41] = (smac_facility){"Aerospace Complex",.preq_idx=NONE,.free_tech_idx=NONE};
    smac_sim_recalc_base(&w, index);
    int32_t n = b->nutrients_net, m = b->minerals_net, e = b->energy_net;
    w.factions[1].sat_hydro = 2;
    w.factions[1].sat_nessus = 2;
    w.factions[1].sat_power = 2;
    smac_sim_recalc_base(&w, index);
    CHECK(b->nutrients_net == n + 1 && b->minerals_net == m + 1 && b->energy_net == e + 1);
    b->facilities_mask[0] |= UINT64_C(1) << 41;
    smac_sim_recalc_base(&w, index);
    CHECK(b->nutrients_net == n + 2 && b->minerals_net == m + 2 && b->energy_net == e + 2);
    w.factions[1].sat_hydro = 10;
    w.factions[1].sat_nessus = 10;
    w.factions[1].sat_power = 10;
    smac_sim_recalc_base(&w, index);
    CHECK(b->nutrients_net == n + 3 && b->minerals_net == m + 3 && b->energy_net == e + 3);
    b->facilities_mask[0] &= ~(UINT64_C(1) << 41);
    smac_sim_recalc_base(&w, index);
    CHECK(b->nutrients_net == n + 3 && b->minerals_net == m + 3 && b->energy_net == e + 3);
    smac_world_free(&w);
}

static void test_project_yields(const smac_rules *r, smac_facility *fr)
{
    static const char *const names[] = {
        "Merchant Exchange", "Supercollider", "Theory of Everything",
        "Singularity Inductor", "Bulk Matter Transmitter"
    };
    smac_world w = {0};
    uint32_t id;
    size_t index;
    for (size_t i = 0; i < COUNT(names); ++i) {
        fr[42 + i] = (smac_facility){.is_project=1,.preq_idx=NONE,.free_tech_idx=NONE};
        snprintf(fr[42 + i].name, sizeof fr[42 + i].name, "%s", names[i]);
    }
    init_mixed_world(&w, r, 1u << 1);
    for (size_t i = 0; i < w.unit_count; ++i) smac_sim_kill_unit(&w, &w.units[i]);
    CHECK(smac_sim_add_base(&w, 1, 10, 16, "Projects", 3, &id) == 0);
    CHECK(smac_sim_find_base_index(&w, id, &index) == 0);
    smac_sim_base *b = &w.bases[index];
    smac_sim_recalc_base(&w, index);
    int32_t energy = b->energy_net;
    b->facilities_mask[0] |= UINT64_C(1) << 42;
    smac_sim_recalc_base(&w, index);
    CHECK(b->energy_net > energy);
    int32_t labs = b->labs_out;
    b->facilities_mask[0] |= UINT64_C(1) << 43;
    smac_sim_recalc_base(&w, index);
    CHECK(b->labs_out > labs);
    labs = b->labs_out;
    b->facilities_mask[0] |= UINT64_C(1) << 44;
    smac_sim_recalc_base(&w, index);
    CHECK(b->labs_out > labs);
    int32_t minerals = b->minerals_net;
    b->facilities_mask[0] |= UINT64_C(1) << 46;
    smac_sim_recalc_base(&w, index);
    CHECK(b->minerals_net >= minerals + 2);
    minerals = b->minerals_net;
    b->facilities_mask[0] |= UINT64_C(1) << 45;
    smac_sim_recalc_base(&w, index);
    CHECK(b->minerals_net > minerals);
    smac_world_free(&w);
}

static void test_remaining_projects(const smac_rules *r, smac_facility *fr,
                                    smac_socio_model *models)
{
    static const char *const names[] = {
        "Human Genome Project", "Virtual World", "Planetary Transit System",
        "Longevity Vaccine", "Universal Translator", "Network Backbone",
        "Cloning Vats", "Self-Aware Colony"
    };
    smac_world w = {0};
    uint32_t id, unit, founded;
    size_t index;
    for (size_t i = 0; i < COUNT(names); ++i) {
        fr[42 + i] = (smac_facility){.cost=1,.is_project=1,.preq_idx=NONE,.free_tech_idx=NONE};
        snprintf(fr[42 + i].name, sizeof fr[42 + i].name, "%s", names[i]);
    }
    fr[1] = (smac_facility){"Network Node",.preq_idx=NONE,.free_tech_idx=NONE};
    init_mixed_world(&w, r, 1u << 1);
    for (size_t i = 0; i < w.unit_count; ++i) smac_sim_kill_unit(&w, &w.units[i]);
    set_active_faction(&w, 1);
    CHECK(smac_sim_add_base(&w, 1, 10, 16, "Projects", 5, &id) == 0);
    CHECK(smac_sim_find_base_index(&w, id, &index) == 0);
    smac_sim_base *b = &w.bases[index];
    w.factions[1].difficulty = 5;
    smac_sim_recalc_base(&w, index);
    int talents = b->talents;
    b->facilities_mask[0] |= UINT64_C(1) << 42;
    smac_sim_recalc_base(&w, index);
    CHECK(b->talents > talents);
    b->facilities_mask[0] |= UINT64_C(1) << 1;
    smac_sim_recalc_base(&w, index);
    int drones = b->drones;
    b->facilities_mask[0] |= UINT64_C(1) << 43;
    smac_sim_recalc_base(&w, index);
    CHECK(b->drones < drones);
    b->facilities_mask[0] |= UINT64_C(1) << 44;
    CHECK(smac_sim_add_unit(&w, 1, 0, 16, 16, -1, &unit) == 0);
    CHECK(smac_world_found_base(&w, unit, "Transit", &founded) == 0);
    CHECK(base_by_id(&w, founded)->pop_size == 3);
    b = base_by_id(&w, id);
    w.factions[1].socio[1] = 1;
    int alloc_econ = w.factions[1].alloc_econ;
    int alloc_psych = w.factions[1].alloc_psych;
    int alloc_labs = w.factions[1].alloc_labs;
    w.factions[1].alloc_econ = 100;
    w.factions[1].alloc_psych = 0;
    w.factions[1].alloc_labs = 0;
    w.factions[1].sat_power = 4;
    smac_sim_recalc_base(&w, index);
    int economy = b->economy_out;
    b->facilities_mask[0] |= UINT64_C(1) << 45;
    smac_sim_recalc_base(&w, index);
    CHECK(b->economy_out > economy);
    w.factions[1].sat_power = 0;
    w.factions[1].alloc_econ = alloc_econ;
    w.factions[1].alloc_psych = alloc_psych;
    w.factions[1].alloc_labs = alloc_labs;

    w.factions[1].difficulty = 0;
    CHECK(smac_world_set_base_prod(&w, id, 1, 46) == 0);
    b->minerals_stored = 100;
    uint32_t tech_count = w.factions[1].tech_count;
    CHECK(smac_world_end_turn(&w) == 0);
    CHECK(w.factions[1].tech_count == tech_count + 2);
    set_active_faction(&w, 1);
    b = base_by_id(&w, id);
    snprintf(models[12].name, sizeof models[12].name, "Cybernetic");
    models[12].deltas[SMAC_SOCIO_ECONOMY] = -2;
    CHECK(smac_world_faction_social(&w, 1, SMAC_SOCIO_ECONOMY) == -2);
    b->facilities_mask[0] |= UINT64_C(1) << 47;
    CHECK(smac_world_faction_social(&w, 1, SMAC_SOCIO_ECONOMY) == 0);
    snprintf(models[8].name, sizeof models[8].name, "Power");
    models[8].deltas[SMAC_SOCIO_GROWTH] = -2;
    CHECK(smac_world_faction_social(&w, 1, SMAC_SOCIO_GROWTH) == -2);
    b->facilities_mask[0] |= UINT64_C(1) << 48;
    CHECK(smac_world_faction_social(&w, 1, SMAC_SOCIO_GROWTH) == 0);

    /* The colony suppresses a drone even without a garrison. */
    w.factions[1].difficulty = 5;
    b->facilities_mask[0] &= ~((UINT64_C(1) << 42) | (UINT64_C(1) << 43) |
                                (UINT64_C(1) << 44) | (UINT64_C(1) << 45));
    smac_sim_recalc_base(&w, index);
    drones = b->drones;
    b->facilities_mask[0] |= UINT64_C(1) << 49;
    smac_sim_recalc_base(&w, index);
    CHECK(b->drones < drones);
    b->facilities_mask[0] &= ~(UINT64_C(1) << 49);
    /* Two garrisons suppress an extra drone with the colony's police bonus. */
    CHECK(smac_sim_add_unit(&w, 1, 2, 10, 16, -1, &unit) == 0);
    CHECK(smac_sim_add_unit(&w, 1, 2, 10, 16, -1, &unit) == 0);
    smac_sim_recalc_base(&w, index);
    drones = b->drones;
    b->facilities_mask[0] |= UINT64_C(1) << 49;
    smac_sim_recalc_base(&w, index);
    CHECK(b->drones < drones);
    smac_world_free(&w);
}

static void test_orbital_production(const smac_rules *r, smac_facility *fr)
{
    smac_world w = {0};
    uint32_t id, target, missile;
    size_t dead_index;
    int32_t normal, discounted;
    fr[41] = (smac_facility){"Aerospace Complex",.preq_idx=NONE,.free_tech_idx=NONE};
    fr[42] = (smac_facility){"Space Elevator",.is_project=1,.preq_idx=NONE,.free_tech_idx=NONE};
    init_mixed_world(&w, r, (1u << 1) | (1u << 2));
    for (size_t i = 0; i < w.unit_count; ++i) smac_sim_kill_unit(&w, &w.units[i]);
    set_active_faction(&w, 1);
    CHECK(smac_sim_add_base(&w, 1, 10, 16, "Launch", 3, &id) == 0);
    CHECK(smac_sim_add_base(&w, 2, 14, 16, "Target", 3, &target) == 0);
    smac_sim_base *b = base_by_id(&w, id);
    CHECK(!smac_world_base_can_build(&w, id, 1, FAC_ODP));
    b->facilities_mask[0] |= UINT64_C(1) << 41;
    CHECK(smac_world_set_base_prod(&w, id, 1, FAC_ODP) == 0);
    b->minerals_stored = 10;
    CHECK(smac_world_hurry_cost(&w, id, &normal) == 0);
    b->facilities_mask[0] |= UINT64_C(1) << 42;
    b->facilities_mask[0] &= ~(UINT64_C(1) << 41);
    CHECK(smac_world_base_can_build(&w, id, 1, FAC_ODP));
    CHECK(smac_world_hurry_cost(&w, id, &discounted) == 0);
    int32_t full = fr[FAC_ODP].cost * smac_sim_prod_row_mult(&w, 1);
    CHECK(normal == 2 * (full - 10));
    CHECK(discounted == 2 * ((full + 1) / 2 - 10));
    b->minerals_stored = (full + 1) / 2;
    CHECK(smac_world_end_turn(&w) == 0);
    CHECK(w.factions[1].sat_defense == 1);
    set_active_faction(&w, 1);
    CHECK(smac_world_base_can_build(&w, id, 1, FAC_ODP));
    CHECK(smac_world_set_base_prod(&w, id, 1, FAC_ODP) == 0);
    b->minerals_stored = (full + 1) / 2;
    CHECK(smac_world_end_turn(&w) == 0);
    CHECK(w.factions[1].sat_defense == 2);
    set_active_faction(&w, 2);
    uint16_t proto = design_for(&w, 2, CH_MISSILE, WP_BUSTER, 0, 0);
    CHECK(smac_sim_add_unit(&w, 2, proto, 14, 16, -1, &missile) == 0);
    CHECK(smac_world_launch_planet_buster(&w, missile, 10, 16, NULL) == 0);
    CHECK(smac_sim_find_unit_index(&w, missile, &dead_index) != 0);
    CHECK(w.factions[1].sat_defense == 1);
    CHECK(base_by_id(&w, id)->alive && base_by_id(&w, target)->alive);
    smac_world_free(&w);
}

static void test_phase_a_parity(void)
{
    smac_faction facs[2] = {{.file_stem="H1"}, {.file_stem="H2"}};
    smac_rules r;
    smac_facility fr[60];
    smac_socio_model models[16];
    smac_rule_row rr[71];
    smac_proposal props[SMAC_PROPOSAL_COUNT];
    smac_world w = {0};
    uint32_t id1, id2;
    size_t i1, i2;
    init_rules(&r, facs, COUNT(facs), fr, models, rr, props);
    fr[42] = (smac_facility){"Space Elevator",.is_project=1,.preq_idx=NONE};
    fr[43] = (smac_facility){"Clinical Immortality",.is_project=1,.preq_idx=NONE};
    init_mixed_world(&w, &r, 1u << 1);
    {
        smac_sim_tile *tile = smac_world_tile_at(&w, 10, 16);
        CHECK(tile != NULL);
        smac_sim_tile saved_tile = *tile;
        smac_tile_yield yield;
        tile->altitude_level = SMAC_MAP_SEA_LEVEL_MAX + 1;
        tile->rockiness = 2;
        tile->items = SMAC_ITEM_MINE;
        CHECK(!smac_world_tile_yield(&w, 10, 16, 0, &yield) && yield.minerals == 4);
        tile->items |= SMAC_ITEM_ROAD;
        CHECK(!smac_world_tile_yield(&w, 10, 16, 0, &yield) && yield.minerals == 5);
        tile->items |= SMAC_ITEM_BONUS_RES | SMAC_ITEM_MINERAL_RES;
        CHECK(!smac_world_tile_yield(&w, 10, 16, 0, &yield) &&
              yield.minerals == 5 + resources[2].minerals + 1);

        smac_rules cap_rules = r;
        smac_rule_row cap_rows[58];
        smac_tech cap_techs[COUNT(techs)];
        memcpy(cap_rows, rr, sizeof cap_rows);
        memcpy(cap_techs, techs, sizeof cap_techs);
        strcpy(cap_techs[0].id, "Tech0");
        for (size_t i = 53; i <= 55; ++i) strcpy(cap_rows[i].raw[0], "Tech0");
        cap_rules.rules = cap_rows;
        cap_rules.rule_count = COUNT(cap_rows);
        cap_rules.techs = cap_techs;
        w.rules = &cap_rules;
        uint64_t saved_tech_mask = w.factions[1].tech_mask[0];
        w.factions[1].tech_mask[0] &= ~UINT64_C(1);
        tile->items = SMAC_ITEM_MINE | SMAC_ITEM_ROAD;
        CHECK(!smac_world_tile_yield(&w, 10, 16, 1, &yield) && yield.minerals == 2);
        tile->items = SMAC_ITEM_BOREHOLE;
        CHECK(!smac_world_tile_yield(&w, 10, 16, 1, &yield) &&
              yield.minerals == 2 && yield.energy == 2);
        w.factions[1].tech_mask[0] |= UINT64_C(1);
        CHECK(!smac_world_tile_yield(&w, 10, 16, 1, &yield) &&
              yield.minerals == 6 && yield.energy == 6);
        tile->items = SMAC_ITEM_MINE | SMAC_ITEM_ROAD;
        CHECK(!smac_world_tile_yield(&w, 10, 16, 1, &yield) && yield.minerals == 5);
        w.factions[1].tech_mask[0] = saved_tech_mask;
        w.rules = &r;
        *tile = saved_tile;
    }
    for (size_t i = 0; i < w.unit_count; ++i) smac_sim_kill_unit(&w, &w.units[i]);
    CHECK(smac_sim_add_base(&w, 1, 10, 16, "Phase A", 4, &id1) == 0);
    CHECK(smac_sim_add_base(&w, 1, 20, 16, "Neighbor", 4, &id2) == 0);
    CHECK(smac_sim_find_base_index(&w, id1, &i1) == 0);
    CHECK(smac_sim_find_base_index(&w, id2, &i2) == 0);
    smac_sim_base *b = &w.bases[i1], *other = &w.bases[i2];
    b->worked_mask = 1u;
    for (uint8_t slot = 1; slot <= 4; ++slot) {
        int32_t dx, dy;
        CHECK(smac_sim_base_radius_offset(slot, &dx, &dy) == 0);
        smac_sim_tile *tile = smac_world_tile_at(&w, b->x + dx, b->y + dy);
        CHECK(tile != NULL);
        tile->altitude_level = SMAC_MAP_SEA_LEVEL_MAX + 1;
        tile->items = SMAC_ITEM_MINE | (slot == 1 ? SMAC_ITEM_FOREST : 0);
        b->worked_mask |= 1u << slot;
    }
    smac_sim_recalc_base(&w, i1);
    int nutrients = b->nutrients_net, energy = b->energy_net, eco = b->eco_damage;
    CHECK(eco > 0);
    b->facilities_mask[0] = UINT64_C(1) << 12;
    smac_sim_recalc_base(&w, i1);
    CHECK(b->nutrients_net == nutrients + 1 && b->eco_damage * 2 == eco);
    b->facilities_mask[0] = UINT64_C(1) << 13;
    smac_sim_recalc_base(&w, i1);
    CHECK(b->eco_damage * 2 == eco);
    b->facilities_mask[0] |= UINT64_C(1) << 12;
    smac_sim_recalc_base(&w, i1);
    CHECK(b->nutrients_net == nutrients + 2 && b->energy_net == energy + 1 &&
          b->eco_damage == 0);

    b->facilities_mask[0] = 0;
    b->pop_size = 20;
    w.factions[1].difficulty = 5;
    w.factions[1].sat_power = 20;
    w.factions[1].alloc_econ = 0;
    w.factions[1].alloc_psych = 100;
    w.factions[1].alloc_labs = 0;
    smac_sim_recalc_base(&w, i1);
    int psych = b->psych_out;
    CHECK(psych >= 4);
    for (unsigned slot = 16; slot <= 17; ++slot) {
        b->facilities_mask[0] = UINT64_C(1) << slot;
        smac_sim_recalc_base(&w, i1);
        CHECK(b->psych_out == psych * 125 / 100);
    }
    w.factions[1].alloc_econ = 100;
    w.factions[1].alloc_psych = 0;
    b->facilities_mask[0] = 0;
    smac_sim_recalc_base(&w, i1);
    int drones = b->drones;
    CHECK(drones > 1 && drones < b->pop_size);
    for (unsigned slot = 16; slot <= 17; ++slot) {
        b->facilities_mask[0] = UINT64_C(1) << slot;
        smac_sim_recalc_base(&w, i1);
        CHECK(b->drones == drones - 1);
    }
    b->facilities_mask[0] = UINT64_C(1) << 21;
    smac_sim_recalc_base(&w, i1);
    CHECK(b->drones == drones + 1);

    b->facilities_mask[0] = 0;
    w.factions[1].sat_power = 0;
    smac_sim_recalc_base(&w, i1);
    smac_sim_recalc_base(&w, i2);
    int host_econ = b->economy_out, other_econ = other->economy_out;
    CHECK(host_econ > 0);
    b->facilities_mask[0] = UINT64_C(1) << 42;
    smac_sim_recalc_base(&w, i1);
    smac_sim_recalc_base(&w, i2);
    CHECK(b->economy_out == host_econ * 2 && other->economy_out == other_econ);

    b->facilities_mask[0] = 0;
    b->pop_size = 4;
    w.factions[1].difficulty = 0;
    smac_sim_recalc_base(&w, i1);
    smac_sim_recalc_base(&w, i2);
    int host_talents = b->talents, other_talents = other->talents;
    b->facilities_mask[0] = UINT64_C(1) << 43;
    smac_sim_recalc_base(&w, i1);
    smac_sim_recalc_base(&w, i2);
    CHECK(b->talents == host_talents + 1 && other->talents == other_talents + 1);
    smac_world_free(&w);
}

int main(void)
{
    smac_faction facs[2] = {{.file_stem="H1"}, {.file_stem="H2"}};
    smac_rules r;
    smac_facility fr[60];
    smac_socio_model models[16];
    smac_rule_row rr[71];
    smac_proposal props[SMAC_PROPOSAL_COUNT];
    smac_world w = {0}, copy = {0};
    uint32_t b1, b2, uid, count;
    int32_t cost, before;
    uint8_t *save = NULL;
    size_t save_len = 0, dead_index;
    _Static_assert(SMAC_SIM_NATIVE_VERSION == 12, "expected native version 12");
    init_rules(&r, facs, COUNT(facs), fr, models, rr, props);
    test_stealth_and_orbit(&r, fr);
    test_project_yields(&r, fr);
    test_remaining_projects(&r, fr, models);
    init_rules(&r, facs, COUNT(facs), fr, models, rr, props);
    test_orbital_production(&r, fr);
    init_rules(&r, facs, COUNT(facs), fr, models, rr, props);
    fr[1] = (smac_facility){"Network Node",.cost=8,.preq_idx=NONE,.free_tech_idx=NONE};
    fr[2] = (smac_facility){"Psi Gate",.cost=10,.preq_idx=NONE,.free_tech_idx=NONE};
    init_mixed_world(&w, &r, (1u << 1) | (1u << 2));
    w.turn = 0;
    for (size_t i = 0; i < w.unit_count; ++i) smac_sim_kill_unit(&w, &w.units[i]);
    w.turn = 1;
    set_active_faction(&w, 1);
    CHECK(smac_sim_add_base(&w, 1, 10, 16, "B1", 5, &b1) == 0);
    CHECK(smac_sim_add_base(&w, 1, 14, 16, "B2", 5, &b2) == 0);
    smac_sim_base *base = base_by_id(&w, b1);
    base->facilities_mask[0] |= (UINT64_C(1) << 1) | (UINT64_C(1) << 2) |
                                (UINT64_C(1) << FAC_BANK);
    base_by_id(&w, b2)->facilities_mask[0] |= UINT64_C(1) << 2;

    uint16_t old = design_for(&w, 1, CH_ROVER, WP_HAND, 0, 0);
    uint16_t target = design_for(&w, 1, CH_ROVER, WP_CANNON, 0, 0);
    smac_sim_mark_proto_tried(&w, 1, target);
    CHECK(smac_world_rename_proto(&w, 1, old, "Custom") == 0);
    CHECK(smac_world_set_base_prod(&w, b1, 0, old) == 0);
    CHECK(smac_world_upgrade_proto_preview(&w, 1, old, target, &count, &cost) == 0);
    CHECK(count == 0 && cost == 0);
    CHECK(smac_world_upgrade_proto(&w, 1, old, target) == 0);
    CHECK(!base->prod_is_facility && base->prod_id == target);

    base->prod_is_facility = 1; base->prod_id = FAC_HS;
    CHECK(smac_sim_add_unit(&w, 1, 2, 10, 16, -1, &uid) == 0);
    before = base->minerals_stored;
    cost = smac_sim_base_unit_raw_cost(&w, base, 2) * smac_sim_prod_row_mult(&w, 1);
    CHECK(cost > 0 && smac_world_disband_unit(&w, uid) == 0);
    CHECK(base->minerals_stored - before == cost / 2);
    w.protos[2].plan = 10;
    CHECK(smac_sim_add_unit(&w, 1, 2, 10, 16, -1, &uid) == 0);
    CHECK(smac_world_can_cash_crawler(&w, uid, &cost));
    before = base->minerals_stored;
    CHECK(smac_world_disband_unit(&w, uid) == 0 && base->minerals_stored - before == cost);
    w.protos[2].plan = 12;
    CHECK(smac_sim_add_unit(&w, 1, 2, 10, 16, -1, &uid) == 0);
    uint64_t known = w.factions[1].tech_mask[0];
    CHECK(smac_world_link_artifact(&w, uid) == 0);
    CHECK(w.factions[1].tech_mask[0] != known && smac_sim_find_unit_index(&w, uid, &dead_index) != 0);
    CHECK(smac_sim_add_unit(&w, 1, 2, 10, 16, -1, &uid) == 0);
    before = base->minerals_stored;
    CHECK(smac_world_cash_artifact(&w, uid) == 0);
    CHECK(base->minerals_stored == before + 50 && smac_sim_find_unit_index(&w, uid, &dead_index) != 0);
    base->facilities_mask[0] |= UINT64_C(1) << FAC_HS;
    w.protos[2].plan = 3;

    CHECK(!smac_world_can_sell_facility(&w, b1, FAC_HQ, NULL));
    CHECK(!smac_world_can_sell_facility(&w, b1, FAC_HS, NULL));
    before = w.factions[1].energy_credits;
    CHECK(smac_world_sell_facility(&w, b1, FAC_BANK) == 0);
    CHECK(w.factions[1].energy_credits == before + fr[FAC_BANK].cost * 10);
    CHECK(!smac_world_can_sell_facility(&w, b1, 1, NULL));
    base->probe_riot_turns = 5;
    char model_name[sizeof models[1].name];
    memcpy(model_name, models[1].name, sizeof model_name);
    snprintf(models[1].name, sizeof models[1].name, "Democratic");
    w.factions[1].socio[0] = 1;
    CHECK(!smac_world_can_nerve_staple(&w, b1));
    CHECK(smac_world_nerve_staple(&w, b1) == -1);
    memcpy(models[1].name, model_name, sizeof model_name);
    w.factions[1].socio[0] = 0;
    CHECK(smac_world_nerve_staple(&w, b1) == 0);
    CHECK(base->nerve_staple_turns == 10 && !base->probe_riot_turns && !base->drones &&
          !(base->state_flags & SMAC_BASE_FLAG_RIOT));
    CHECK(smac_sim_add_unit(&w, 1, 2, 10, 16, -1, &uid) == 0);
    CHECK(smac_world_psi_gate_unit(&w, uid, b2) == 0);
    CHECK(unit_by_id(&w, uid)->x == 14 && unit_by_id(&w, uid)->y == 16 &&
          unit_by_id(&w, uid)->moves_thirds == 0);
    uint8_t sea_base_altitude = smac_world_tile_at(&w, 14, 16)->altitude_level;
    smac_world_tile_at(&w, 14, 16)->altitude_level = SMAC_MAP_SEA_LEVEL_MAX;
    CHECK(smac_sim_add_unit(&w, 1, 2, 10, 16, -1, &uid) == 0);
    CHECK(!smac_world_can_psi_gate(&w, uid, b2));
    CHECK(smac_world_psi_gate_unit(&w, uid, b2) == -1);
    unit_by_id(&w, uid)->x = 14;
    smac_sim_refresh_unit_tile_flag(&w, 10, 16);
    w.protos[2].triad = 1;
    unit_by_id(&w, uid)->moves_thirds = 3;
    uint8_t inland_altitude = smac_world_tile_at(&w, 10, 16)->altitude_level;
    uint8_t neighbor_altitude[SMAC_DIR_COUNT] = {0};
    smac_world_tile_at(&w, 10, 16)->altitude_level = SMAC_MAP_SEA_LEVEL_MAX + 1;
    for (smac_dir dir = SMAC_DIR_N; dir < SMAC_DIR_COUNT; ++dir) {
        int32_t x, y;
        if (!smac_world_step(&w, 10, 16, dir, &x, &y)) {
            neighbor_altitude[dir] = smac_world_tile_at(&w, x, y)->altitude_level;
            smac_world_tile_at(&w, x, y)->altitude_level = SMAC_MAP_SEA_LEVEL_MAX + 1;
        }
    }
    CHECK(!smac_world_can_psi_gate(&w, uid, b1));
    for (smac_dir dir = SMAC_DIR_N; dir < SMAC_DIR_COUNT; ++dir) {
        int32_t x, y;
        if (!smac_world_step(&w, 10, 16, dir, &x, &y))
            smac_world_tile_at(&w, x, y)->altitude_level = neighbor_altitude[dir];
    }
    smac_world_tile_at(&w, 10, 16)->altitude_level = inland_altitude;
    smac_world_tile_at(&w, 14, 16)->altitude_level = sea_base_altitude;
    w.protos[2].triad = 0;
    smac_sim_kill_unit(&w, unit_by_id(&w, uid));

    w.factions[1].sat_hydro = 1; w.factions[1].sat_nessus = 2;
    w.factions[1].sat_power = 3; w.factions[1].sat_defense = 4;
    smac_sim_recalc_faction_bases(&w, 1);
    CHECK(smac_world_save_native(&w, &save, &save_len) == 0);
    CHECK(smac_world_load_native(save, save_len, &r, &copy) == 0);
    CHECK(copy.factions[1].sat_hydro == 1 && copy.factions[1].sat_nessus == 2 &&
          copy.factions[1].sat_power == 3 && copy.factions[1].sat_defense == 4);
    CHECK(base_by_id(&copy, b1)->nerve_staple_turns == 10 &&
          (base_by_id(&copy, b1)->state_flags & SMAC_BASE_FLAG_SOLD_FAC));
    CHECK(strcmp(copy.protos[old].name, "Custom") == 0);
    smac_world_free(&copy); free(save);
    fr[55] = (smac_facility){"Sky Hydroponics Lab",.preq_idx=NONE,.free_tech_idx=NONE};
    fr[56] = (smac_facility){"Nessus Mining Station",.preq_idx=NONE,.free_tech_idx=NONE};
    fr[57] = (smac_facility){"Orbital Power Transmitter",.preq_idx=NONE,.free_tech_idx=NONE};
    w.rules_fingerprint = smac_rules_fingerprint(&r);
    uint64_t orbital_bits = (UINT64_C(1) << FAC_ODP) | (UINT64_C(1) << 55) |
                            (UINT64_C(1) << 56) | (UINT64_C(1) << 57);
    base_by_id(&w, b1)->facilities_mask[0] |= orbital_bits;
    CHECK(smac_world_save_native(&w, &save, &save_len) == 0);
    save_len = strip_v12_native_fields(save, save_len, &w);
    save[8] = 11;
    struct smac_replay hash;
    smac_replay_init(&hash);
    smac_replay_mix_mem(&hash, save, save_len - 8);
    uint64_t digest = smac_replay_digest(&hash);
    for (unsigned i = 0; i < 8; ++i) save[save_len - 8 + i] = (uint8_t)(digest >> (8 * i));
    CHECK(smac_world_load_native(save, save_len, &r, &copy) == 0);
    CHECK(copy.factions[1].sat_hydro == 1 && copy.factions[1].sat_nessus == 1 &&
          copy.factions[1].sat_power == 1 && copy.factions[1].sat_defense == 1 &&
          !(base_by_id(&copy, b1)->facilities_mask[0] & orbital_bits));
    smac_world_free(&copy); free(save);
    base_by_id(&w, b1)->facilities_mask[0] &= ~orbital_bits;
    CHECK(smac_world_end_turn(&w) == 0 && smac_world_end_turn(&w) == 0);
    CHECK(base_by_id(&w, b1)->nerve_staple_turns == 9 &&
          !(base_by_id(&w, b1)->state_flags & SMAC_BASE_FLAG_SOLD_FAC));
    CHECK(smac_sim_add_unit(&w, 1, 2, 10, 16, -1, &uid) == 0);
    CHECK(smac_world_psi_gate_unit(&w, uid, b2) == 0);
    smac_world_free(&w);
    test_phase_a_parity();
    return 0;
}
