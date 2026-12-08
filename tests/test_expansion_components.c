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

static const smac_rule_row rows[70] = {
    [0]={1,{1},.values={3}}, [1]={1,{1},.values={2}}, [5]={1,{1},.values={10}},
    [6]={1,{1},.values={10}}, [7]={1,{1},.values={100}}, [9]={1,{1},.values={-1}},
    [12]={1,{1},.values={7}}, [13]={1,{1},.values={14}}, [17]={2,{1,1},.values={3,2}},
    [18]={2,{1,1},.values={1,1}}, [19]={2,{1,1},.values={1,1}},
    [20]={1,{1},.values={10}}, [21]={1,{1},.values={25}}, [29]={1,{1},.values={25}},
    [25]={1,{1},.values={25}}, [32]={1,{1},.values={50}},
    [33]={1,{1},.values={50}}, [37]={1,{1},.values={50}},
    [41]={1,{1},.values={10}}, [45]={1,{1},.values={20}}, [52]={1,{1},.raw={"T3"}},
    [57]={1,{1},.raw={"T4"}}, [59]={1,{1},.values={1}}, [61]={1,{1},.values={1}},
    [69]={1,{1},.values={1}},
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

enum { TPAY, TRES, TPUL, TMAX, TALT };
static smac_tech techs[5] = {
    [TPAY]={"T0","T0",.preq1_idx=NONE,.preq2_idx=NONE},
    [TRES]={"T1","T1",.preq1_idx=NONE,.preq2_idx=NONE},
    [TPUL]={"T2","T2",.preq1_idx=NONE,.preq2_idx=NONE},
    [TMAX]={"T3","T3",.preq1_idx=NONE,.preq2_idx=NONE},
    [TALT]={"T4","T4",.preq1_idx=NONE,.preq2_idx=NONE},
};

static const smac_proposal proposals[SMAC_PROPOSAL_COUNT] = {
    {.preq_idx=NONE}, {.preq_idx=NONE}, {.preq_idx=NONE}, {.preq_idx=NONE},
    {.preq_idx=NONE}, {.preq_idx=NONE}, {.preq_idx=NONE}, {.preq_idx=NONE},
    {.preq_idx=NONE}, {.preq_idx=NONE},
};
static const smac_socio_model socio_models[16] = {0};

enum { CH_FOOT, CH_ROVER, CH_FOIL, CH_JET, CH_COPTER, CH_GRAV, CH_MISSILE };
static smac_chassis chassis[7] = {
    [CH_FOOT]={"Foot",.triad=0,.speed=1,.cost=1,.preq_idx=NONE},
    [CH_ROVER]={"Rover",.triad=0,.speed=2,.cost=2,.preq_idx=NONE},
    [CH_FOIL]={"Hull",.triad=1,.speed=2,.cargo=2,.cost=2,.preq_idx=NONE},
    [CH_JET]={"Jet",.triad=2,.speed=8,.range=2,.cost=8,.preq_idx=NONE},
    [CH_COPTER]={"Copter",.triad=2,.speed=8,.range=1,.cost=8,.preq_idx=NONE},
    [CH_GRAV]={"Grav",.triad=2,.speed=8,.range=0,.cost=8,.preq_idx=NONE},
    [CH_MISSILE]={"Missile",.triad=2,.speed=8,.range=1,.missile=1,.cost=12,.preq_idx=NONE},
};

static smac_reactor reactors[4] = {
    {"R1",.power=1,.preq_idx=NONE}, {"R2",.power=2,.preq_idx=NONE},
    {"R3",.power=3,.preq_idx=NONE}, {"R4",.power=4,.preq_idx=NONE},
};

enum {
    WP_HAND, WP_CANNON, WP_RES_LASER, WP_RES_BOLT, WP_DISRUPTOR, WP_PSI,
    WP_CONVENTIONAL, WP_TECTONIC, WP_FUNGAL, WP_PROBE, WP_FORMER, WP_COLONY, WP_TRANSPORT
};
static smac_weapon weapons[13] = {
    [WP_HAND]={"Hand","Gun",.offense=1,.cost=1,.preq_idx=NONE},
    [WP_CANNON]={"Cannon","Cannon",.offense=4,.cost=4,.preq_idx=NONE},
    [WP_RES_LASER]={"Resonance Laser","R-Laser",.offense=6,.mode=1,.cost=8,.preq_idx=TRES},
    [WP_RES_BOLT]={"Resonance Bolt","R-Bolt",.offense=12,.mode=1,.cost=16,.preq_idx=TRES},
    [WP_DISRUPTOR]={"Disruptor","Disruptor",.offense=30,.mode=1,.cost=40,.preq_idx=TRES},
    [WP_PSI]={"Psi Attack","Psi",.offense=-1,.mode=2,.cost=10,.preq_idx=NONE},
    [WP_CONVENTIONAL]={"Conventional Payload","Conv",.offense=12,.cost=12,.preq_idx=NONE},
    [WP_TECTONIC]={"Tectonic Payload","Tectonic",.mode=13,.cost=24,.preq_idx=TPAY},
    [WP_FUNGAL]={"Fungal Payload","Fungal",.mode=14,.cost=24,.preq_idx=TPAY},
    [WP_PROBE]={"Probe Team","Probe",.mode=11,.cost=4,.preq_idx=NONE},
    [WP_FORMER]={"Formers","Formers",.mode=9,.cost=6,.preq_idx=NONE},
    [WP_COLONY]={"Colony","Colony",.mode=8,.cost=10,.preq_idx=NONE},
    [WP_TRANSPORT]={"Transport","Transport",.mode=7,.cost=4,.preq_idx=NONE},
};

enum { AR_SCOUT, AR_PLASMA, AR_PULSE3, AR_RES3, AR_PULSE8, AR_RES8, AR_PSI };
static smac_defense defenses[7] = {
    [AR_SCOUT]={"No Armor","Scout",.defense=1,.cost=1,.preq_idx=NONE},
    [AR_PLASMA]={"Plasma Steel","Plasma",.defense=3,.mode=2,.cost=3,.preq_idx=NONE},
    [AR_PULSE3]={"Pulse 3 Armor","3-Pulse",.defense=3,.mode=1,.cost=5,.preq_idx=TPUL},
    [AR_RES3]={"Resonance 3 Armor","3-Res",.defense=3,.mode=1,.cost=5,.preq_idx=TRES},
    [AR_PULSE8]={"Pulse 8 Armor","8-Pulse",.defense=8,.mode=1,.cost=11,.preq_idx=TPUL},
    [AR_RES8]={"Resonance 8 Armor","8-Res",.defense=8,.mode=1,.cost=11,.preq_idx=TRES},
    [AR_PSI]={"Psi Defense","PsiDef",.defense=-1,.mode=2,.cost=6,.preq_idx=NONE},
};

#define PLACEHOLDER {"A",.preq_idx=NONE}
static smac_ability abilities[29] = {
    [0]=PLACEHOLDER, [1]=PLACEHOLDER, [2]=PLACEHOLDER, [3]=PLACEHOLDER, [4]=PLACEHOLDER,
    [5]={"AirSup",.cost=1,.preq_idx=NONE,.flags=0x00Fu},
    [6]=PLACEHOLDER, [7]=PLACEHOLDER, [8]=PLACEHOLDER,
    [9]={"CommJam",.cost=-1,.preq_idx=NONE,.flags=0x0B9u},
    [10]=PLACEHOLDER,
    [11]={"Empath",.cost=2,.preq_idx=NONE,.flags=0x08Fu},
    [12]=PLACEHOLDER, [13]=PLACEHOLDER, [14]=PLACEHOLDER,
    [15]={"HeavyArty",.cost=-7,.preq_idx=NONE,.flags=0x089u},
    [16]=PLACEHOLDER, [17]=PLACEHOLDER,
    [18]={"Trance",.cost=-1,.preq_idx=NONE,.flags=0x0BFu},
    [19]=PLACEHOLDER, [20]=PLACEHOLDER, [21]=PLACEHOLDER, [22]=PLACEHOLDER, [23]=PLACEHOLDER,
    [24]={"Soporific",.cost=1,.preq_idx=NONE,.flags=0x04Du},
    [25]={"Dissociative",.cost=2,.preq_idx=NONE,.flags=0x03Fu},
    [26]={"Marine",.cost=1,.preq_idx=NONE,.flags=0x04Au},
    [27]={"Nanocell",.cost=1,.preq_idx=NONE,.flags=0x03Cu},
    [28]={"Algorithmic",.cost=1,.preq_idx=NONE,.flags=0x83Fu},
};
#undef PLACEHOLDER

static smac_unit_proto units[6] = {
    {"Colony","Foot","Colony","Scout",.plan=8,.preq_idx=NONE},
    {"Former","Foot","Formers","Scout",.plan=9,.preq_idx=NONE},
    {"Scout","Foot","Hand","Scout",.plan=3,.preq_idx=NONE},
    {"Transport","Hull","Transport","Scout",.plan=7,.carry=2,.preq_idx=NONE},
    {"Worm","Foot","Psi Attack","Psi Defense",.icon=3,.preq_idx=SMAC_PREQ_DISABLE},
    {"SeaSwarm","Hull","Psi Attack","Psi Defense",.icon=4,.preq_idx=SMAC_PREQ_DISABLE},
};

static const smac_facility facilities[55] = {
    [0]={"Headquarters",.preq_idx=NONE,.free_tech_idx=NONE},
    [10]={"Orbital Defense Pod",.preq_idx=NONE,.free_tech_idx=NONE},
    [50]={"Hunter-Seeker Algorithm",.is_project=1,.cost=30,.preq_idx=NONE,.free_tech_idx=NONE},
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

static void init_rules(smac_rules *r, smac_faction *facs, size_t nfacs,
                             smac_facility out_facs[55], smac_socio_model out_models[16],
                             smac_rule_row out_rows[70], smac_proposal out_props[SMAC_PROPOSAL_COUNT])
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

static void set_active_faction(smac_world *w, uint8_t fac)
{
    w->active_faction = fac;
    smac_sim_sync_active_seat(w);
}

static void check_round_trip(const smac_world *w)
{
    _Static_assert(SMAC_SIM_NATIVE_VERSION == 11, "expected native save version 11");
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

static void init_mixed_world(smac_world *w, const smac_rules *r, uint8_t human_mask)
{
    smac_map_tile tiles[TILES] = {0};
    for (size_t y = 0; y < SIDE; ++y)
        for (size_t x = 0; x < SIDE / 2; ++x)
            tiles[y * (SIDE / 2) + x].raw[0] = (uint8_t)((y < SIDE / 2 ? 2 : 3) << 5);
    smac_map map = {.axis_x=SIDE,.axis_y=SIDE,.tiles=tiles,.tile_count=COUNT(tiles)};
    CHECK(smac_world_init_from_map(w, r, &map, 1, human_mask) == 0);
    for (size_t i = 0; i < TILES; ++i) w->tiles[i].owner = -1;
}

static smac_sim_unit *unit_by_id(smac_world *w, uint32_t id)
{
    size_t idx = 0;
    CHECK(smac_sim_find_unit_index(w, id, &idx) == 0);
    return &w->units[idx];
}

static void grant_all_techs(smac_world *w, uint8_t fac)
{
    for (int32_t t = 0; t < 5; ++t)
        smac_sim_grant_tech(w, fac, t);
}

static void test_workshop_components_and_abilities(void)
{
    smac_faction facs[2] = {{.file_stem = "H1"}, {.file_stem = "H2"}};
    smac_rules r;
    smac_facility rule_facilities[55];
    smac_socio_model rule_models[16];
    smac_rule_row rule_rows[70];
    smac_proposal rule_proposals[SMAC_PROPOSAL_COUNT];
    smac_world w = {0};

    init_rules(&r, facs, COUNT(facs), rule_facilities, rule_models, rule_rows, rule_proposals);
    init_mixed_world(&w, &r, 1u << 1);
    set_active_faction(&w, 1);

    const uint8_t resonance_weapons[] = {WP_RES_LASER, WP_RES_BOLT, WP_DISRUPTOR};
    const uint8_t gated_armor[] = {AR_RES3, AR_RES8, AR_PULSE3, AR_PULSE8};
    const uint8_t payloads[] = {WP_TECTONIC, WP_FUNGAL};
    smac_proto_spec spec = {.chassis_id = CH_ROVER, .weapon_id = WP_HAND};

    for (size_t i = 0; i < COUNT(resonance_weapons); ++i) {
        spec.weapon_id = resonance_weapons[i];
        CHECK(!smac_world_proto_legal(&w, 1, &spec));
    }
    spec.weapon_id = WP_HAND;
    for (size_t i = 0; i < COUNT(gated_armor); ++i) {
        spec.armor_id = gated_armor[i];
        CHECK(!smac_world_proto_legal(&w, 1, &spec));
    }
    spec = (smac_proto_spec){.chassis_id = CH_MISSILE};
    for (size_t i = 0; i < COUNT(payloads); ++i) {
        spec.weapon_id = payloads[i];
        CHECK(!smac_world_proto_legal(&w, 1, &spec));
    }

    grant_all_techs(&w, 1);

    const int32_t payload_costs[] = {12, 24, 36, 48};
    for (size_t i = 0; i < COUNT(payloads); ++i) {
        spec = (smac_proto_spec){.chassis_id = CH_FOOT, .weapon_id = payloads[i]};
        CHECK(!smac_world_proto_legal(&w, 1, &spec));
        spec.chassis_id = CH_JET;
        CHECK(!smac_world_proto_legal(&w, 1, &spec));
        spec.chassis_id = CH_MISSILE;
        spec.armor_id = AR_PLASMA;
        CHECK(!smac_world_proto_legal(&w, 1, &spec));
        spec.armor_id = 0;
        spec.ability_flags = SMAC_ABIL_DEEP_RADAR;
        CHECK(!smac_world_proto_legal(&w, 1, &spec));
        spec.ability_flags = 0;
        for (uint8_t reactor = 0; reactor < COUNT(payload_costs); ++reactor) {
            spec.reactor_id = reactor;
            CHECK(smac_world_proto_legal(&w, 1, &spec));
            CHECK(smac_world_proto_cost(&w, &spec) == payload_costs[reactor]);
        }
    }

    spec = (smac_proto_spec){
        .chassis_id = CH_ROVER, .weapon_id = WP_DISRUPTOR, .armor_id = AR_PLASMA,
    };
    CHECK(smac_world_proto_legal(&w, 1, &spec));
    CHECK(smac_world_proto_cost(&w, &spec) == 52);

    const struct {
        uint32_t ability;
        uint8_t chassis_id, weapon_id, armor_id;
        int legal;
    } ability_cases[] = {
        {SMAC_ABIL_SOPORIFIC, CH_FOOT, WP_HAND, AR_SCOUT, 1},
        {SMAC_ABIL_SOPORIFIC, CH_JET, WP_HAND, AR_SCOUT, 1},
        {SMAC_ABIL_SOPORIFIC, CH_FOIL, WP_HAND, AR_SCOUT, 0},
        {SMAC_ABIL_SOPORIFIC, CH_FOOT, WP_FORMER, AR_SCOUT, 0},
        {SMAC_ABIL_SOPORIFIC, CH_FOOT, WP_COLONY, AR_SCOUT, 0},
        {SMAC_ABIL_SOPORIFIC, CH_ROVER, WP_PROBE, AR_SCOUT, 0},
        {SMAC_ABIL_DISSOCIATIVE, CH_FOOT, WP_HAND, AR_SCOUT, 1},
        {SMAC_ABIL_DISSOCIATIVE, CH_FOIL, WP_HAND, AR_SCOUT, 1},
        {SMAC_ABIL_DISSOCIATIVE, CH_JET, WP_HAND, AR_SCOUT, 1},
        {SMAC_ABIL_DISSOCIATIVE, CH_FOOT, WP_PSI, AR_PSI, 1},
        {SMAC_ABIL_MARINE, CH_FOIL, WP_HAND, AR_SCOUT, 1},
        {SMAC_ABIL_MARINE, CH_FOOT, WP_HAND, AR_SCOUT, 0},
        {SMAC_ABIL_MARINE, CH_JET, WP_HAND, AR_SCOUT, 0},
        {SMAC_ABIL_MARINE, CH_FOIL, WP_TRANSPORT, AR_SCOUT, 0},
        {SMAC_ABIL_MARINE, CH_FOIL, WP_PROBE, AR_SCOUT, 0},
        {SMAC_ABIL_FUEL_NANOCELLS, CH_JET, WP_HAND, AR_SCOUT, 1},
        {SMAC_ABIL_FUEL_NANOCELLS, CH_COPTER, WP_HAND, AR_SCOUT, 1},
        {SMAC_ABIL_FUEL_NANOCELLS, CH_FOOT, WP_HAND, AR_SCOUT, 0},
        {SMAC_ABIL_FUEL_NANOCELLS, CH_FOIL, WP_HAND, AR_SCOUT, 0},
        {SMAC_ABIL_FUEL_NANOCELLS, CH_MISSILE, WP_CONVENTIONAL, AR_SCOUT, 0},
        {SMAC_ABIL_ALGORITHMIC, CH_ROVER, WP_PROBE, AR_SCOUT, 1},
        {SMAC_ABIL_ALGORITHMIC, CH_JET, WP_PROBE, AR_SCOUT, 1},
        {SMAC_ABIL_ALGORITHMIC, CH_FOOT, WP_HAND, AR_SCOUT, 0},
        {SMAC_ABIL_ALGORITHMIC, CH_FOOT, WP_FORMER, AR_SCOUT, 0},
        {SMAC_ABIL_ALGORITHMIC, CH_FOOT, WP_COLONY, AR_SCOUT, 0},
        {SMAC_ABIL_ALGORITHMIC, CH_FOIL, WP_TRANSPORT, AR_SCOUT, 0},
    };
    for (size_t i = 0; i < COUNT(ability_cases); ++i) {
        spec = (smac_proto_spec){
            .chassis_id = ability_cases[i].chassis_id,
            .weapon_id = ability_cases[i].weapon_id,
            .armor_id = ability_cases[i].armor_id,
            .ability_flags = ability_cases[i].ability,
        };
        CHECK(smac_world_proto_legal(&w, 1, &spec) == ability_cases[i].legal);
    }

    uint16_t tec1, tec2, fung, conv;
    spec = (smac_proto_spec){.chassis_id = CH_MISSILE, .weapon_id = WP_TECTONIC};
    CHECK(smac_world_design_proto(&w, 1, &spec, &tec1) == 0);
    spec.reactor_id = 1;
    CHECK(smac_world_design_proto(&w, 1, &spec, &tec2) == 0);
    spec.reactor_id = 0;
    spec.weapon_id = WP_FUNGAL;
    CHECK(smac_world_design_proto(&w, 1, &spec, &fung) == 0);
    spec.weapon_id = WP_CONVENTIONAL;
    CHECK(smac_world_design_proto(&w, 1, &spec, &conv) == 0);

    smac_sim_mark_proto_tried(&w, 1, tec1);
    smac_sim_mark_proto_tried(&w, 1, tec2);
    smac_sim_mark_proto_tried(&w, 1, fung);
    smac_sim_mark_proto_tried(&w, 1, conv);

    uint32_t mid;
    CHECK(smac_sim_add_base(&w, 1, 10, 20, "Home", 1, NULL) == 0);
    CHECK(smac_sim_add_unit(&w, 1, tec1, 10, 20, -1, &mid) == 0);
    CHECK(smac_world_upgrade_cost(&w, mid, tec2) > 0);
    CHECK(smac_world_upgrade_cost(&w, mid, fung) < 0);
    CHECK(smac_world_upgrade_cost(&w, mid, conv) < 0);

    smac_world_free(&w);
}

static uint16_t design_for(smac_world *w, uint8_t fac, uint8_t ch, uint8_t wp,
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

static void test_resonance_pulse_and_abilities_combat(void)
{
    smac_faction facs[2] = {{.file_stem = "H1"}, {.file_stem = "H2"}};
    smac_rules r;
    smac_facility rule_facilities[55];
    smac_socio_model rule_models[16];
    smac_rule_row rule_rows[70];
    smac_proposal rule_proposals[SMAC_PROPOSAL_COUNT];
    smac_ability combat_abilities[COUNT(abilities)];
    smac_world w = {0};

    init_rules(&r, facs, COUNT(facs), rule_facilities, rule_models, rule_rows, rule_proposals);
    memcpy(combat_abilities, abilities, sizeof combat_abilities);
    /* Allow the synthetic psi artillery loadouts in this combat fixture. */
    combat_abilities[15].flags &= ~0x080u;
    combat_abilities[18].flags &= ~0x080u;
    r.abilities = combat_abilities;
    init_mixed_world(&w, &r, (1u << 1) | (1u << 2));
    grant_all_techs(&w, 1);
    grant_all_techs(&w, 2);
    set_active_faction(&w, 1);

    const uint32_t diss = SMAC_ABIL_DISSOCIATIVE;
    const uint32_t arty = SMAC_ABIL_HEAVY_ARTILLERY;
    const uint16_t laser = design_for(&w, 1, CH_FOOT, WP_RES_LASER, AR_SCOUT, 0);
    const uint16_t empath = design_for(&w, 1, CH_FOOT, WP_HAND, AR_SCOUT, SMAC_ABIL_EMPATH);
    const uint16_t psi_att = design_for(&w, 1, CH_FOOT, WP_PSI, AR_PSI, 0);
    const uint16_t psi_diss_att = design_for(&w, 1, CH_FOOT, WP_PSI, AR_PSI, diss);
    const uint16_t rover = design_for(&w, 1, CH_ROVER, WP_CANNON, AR_SCOUT, 0);
    const uint16_t rover_diss = design_for(&w, 1, CH_ROVER, WP_CANNON, AR_SCOUT, diss);
    const uint16_t foot = design_for(&w, 1, CH_FOOT, WP_CANNON, AR_SCOUT, 0);
    const uint16_t jet = design_for(&w, 1, CH_JET, WP_CANNON, AR_SCOUT, 0);
    const uint16_t disruptor = design_for(&w, 1, CH_FOOT, WP_DISRUPTOR, AR_PLASMA, 0);
    const uint16_t gas = design_for(&w, 1, CH_FOOT, WP_HAND, AR_SCOUT, SMAC_ABIL_SOPORIFIC);
    const uint16_t psi_def = design_for(&w, 2, CH_FOOT, WP_PSI, AR_PSI, 0);
    const uint16_t psi_diss_def = design_for(&w, 2, CH_FOOT, WP_PSI, AR_PSI, diss);
    const uint16_t plasma = design_for(&w, 2, CH_FOOT, WP_HAND, AR_PLASMA, 0);
    const uint16_t plasma_diss = design_for(&w, 2, CH_FOOT, WP_HAND, AR_PLASMA, diss);
    const uint16_t resonance = design_for(&w, 2, CH_FOOT, WP_HAND, AR_RES3, 0);
    const uint16_t trance = design_for(&w, 2, CH_FOOT, WP_HAND, AR_SCOUT, SMAC_ABIL_TRANCE);
    const uint16_t pulse = design_for(&w, 2, CH_FOOT, WP_HAND, AR_PULSE3, 0);
    const uint16_t pulse_jammer =
        design_for(&w, 2, CH_FOOT, WP_HAND, AR_PULSE3, SMAC_ABIL_COMM_JAMMER);

    const struct {
        uint16_t attacker, defender;
        uint32_t atk, dfs;
        uint8_t defender_faction;
    } odds[] = {
        /* Resonance weapon and Empath. */
        {laser, psi_def, 375, 200, 2},
        {laser, psi_diss_def, 375, 0, 2},
        {empath, psi_def, 450, 0, 2},
        {empath, psi_diss_def, 300, 0, 2},
        {laser, plasma, 600, 300, 2},
        /* Resonance armor and Trance. */
        {psi_att, resonance, 300, 250, 2},
        {psi_diss_att, resonance, 0, 250, 2},
        {psi_att, trance, 0, 300, 2},
        {psi_diss_att, trance, 0, 200, 2},
        {rover, resonance, 0, 300, 2},
        /* Pulse armor and Comm Jammer. */
        {rover, plasma, 0, 300, 2},
        {rover, pulse, 0, 375, 2},
        {rover_diss, pulse, 0, 375, 2},
        {rover, pulse_jammer, 0, 562, 2},
        {rover_diss, pulse_jammer, 0, 375, 2},
        {foot, pulse, 0, 300, 2},
        {jet, pulse, 0, 300, 2},
        {disruptor, plasma, 3000, 0, 2},
        /* Soporific Gas Pods. */
        {gas, plasma, 0, 225, 2},
        {gas, 4, 0, 200, 0},
        {gas, plasma_diss, 0, 300, 2},
    };
    for (size_t i = 0; i < COUNT(odds); ++i) {
        uint32_t att, def;
        smac_combat_result cr = {0};
        CHECK(smac_sim_add_unit(&w, 1, odds[i].attacker, 10, 20, -1, &att) == 0);
        CHECK(smac_sim_add_unit(&w, odds[i].defender_faction, odds[i].defender,
                                12, 20, -1, &def) == 0);
        unit_by_id(&w, att)->morale = 2;
        unit_by_id(&w, def)->morale = 2;
        CHECK(smac_world_combat_odds(&w, att, 12, 20, 0, &cr) == 0);
        CHECK(!odds[i].atk || cr.attacker_strength == odds[i].atk);
        CHECK(!odds[i].dfs || cr.defender_strength == odds[i].dfs);
        smac_sim_kill_unit(&w, unit_by_id(&w, att));
        smac_sim_kill_unit(&w, unit_by_id(&w, def));
    }

    const struct {
        uint16_t attacker, defender;
        uint32_t atk, dfs;
    } duels[] = {
        {design_for(&w, 1, CH_FOOT, WP_RES_LASER, AR_SCOUT, arty),
         design_for(&w, 2, CH_FOOT, WP_PSI, AR_PSI, arty | diss), 375, 200},
        {design_for(&w, 1, CH_FOOT, WP_PSI, AR_PSI, arty | diss),
         design_for(&w, 2, CH_FOOT, WP_PSI, AR_RES3, arty | SMAC_ABIL_TRANCE), 300, 250},
    };
    for (size_t i = 0; i < COUNT(duels); ++i) {
        uint32_t att, def;
        smac_combat_result cr = {0};
        CHECK(smac_sim_add_unit(&w, 1, duels[i].attacker, 10, 20, -1, &att) == 0);
        CHECK(smac_sim_add_unit(&w, 2, duels[i].defender, 14, 20, -1, &def) == 0);
        unit_by_id(&w, att)->morale = 2;
        unit_by_id(&w, def)->morale = 2;
        CHECK(smac_world_bombard(&w, att, 14, 20, &cr) == 0);
        CHECK(cr.artillery_duel == 1 && cr.attacker_strength == duels[i].atk &&
              cr.defender_strength == duels[i].dfs);
        smac_sim_kill_unit(&w, unit_by_id(&w, cr.attacker_won ? att : def));
    }

    const uint16_t marine =
        design_for(&w, 1, CH_FOIL, WP_CANNON, AR_SCOUT, SMAC_ABIL_MARINE);
    const uint16_t foils[] = {
        design_for(&w, 2, CH_FOIL, WP_HAND, AR_SCOUT, 0),
        design_for(&w, 2, CH_FOIL, WP_HAND, AR_SCOUT, diss),
    };
    for (size_t i = 0; i < COUNT(foils); ++i) {
        int won = 0;
        for (uint64_t seed = 1; seed <= 32 && !won; ++seed) {
            uint32_t att, def;
            smac_combat_result cr = {0};
            smac_rng_seed(&w.rng, seed);
            CHECK(smac_sim_add_unit(&w, 1, marine, 10, 4, -1, &att) == 0);
            CHECK(smac_sim_add_unit(&w, 2, foils[i], 12, 4, -1, &def) == 0);
            unit_by_id(&w, att)->morale = 6;
            unit_by_id(&w, att)->hp = 10;
            unit_by_id(&w, def)->morale = 0;
            unit_by_id(&w, def)->hp = 1;
            CHECK(smac_world_attack_unit(&w, att, SMAC_DIR_E, 0, &cr) == 0);
            CHECK(cr.happened);
            won = cr.attacker_won;
            if (won) {
                CHECK(cr.captured_unit == (i == 0));
                smac_sim_kill_unit(&w, unit_by_id(&w, att));
            }
            if (!won || cr.captured_unit)
                smac_sim_kill_unit(&w, unit_by_id(&w, def));
        }
        CHECK(won);
    }

    const struct {
        uint8_t chassis_id;
        int32_t base_range, extended_range;
    } ranges[] = {{CH_JET, 2, 3}, {CH_COPTER, 1, 2}, {CH_GRAV, 0, 0}};
    for (size_t i = 0; i < COUNT(ranges); ++i) {
        smac_sim_unit air = {.faction_id = 1};
        air.proto_id = design_for(&w, 1, ranges[i].chassis_id, WP_HAND, AR_SCOUT, 0);
        CHECK(smac_sim_air_max_range(&w, &air) == ranges[i].base_range);
        air.proto_id = design_for(&w, 1, ranges[i].chassis_id, WP_HAND, AR_SCOUT,
                                  SMAC_ABIL_FUEL_NANOCELLS);
        CHECK(smac_sim_air_max_range(&w, &air) == ranges[i].extended_range);
    }

    uint32_t hq, target;
    size_t base_idx;
    CHECK(smac_sim_add_base(&w, 2, 20, 26, "HQ", 1, &hq) == 0);
    CHECK(smac_sim_find_base_index(&w, hq, &base_idx) == 0);
    w.bases[base_idx].facilities_mask[0] |= UINT64_C(1);
    CHECK(smac_sim_add_base(&w, 2, 14, 22, "Target", 1, &target) == 0);
    CHECK(smac_sim_find_base_index(&w, target, &base_idx) == 0);
    w.bases[base_idx].facilities_mask[0] |= UINT64_C(1) << 50;
    w.factions[2].socio[1] = 3;
    w.factions[1].energy_credits = 10000;
    /* Leave one tech available to steal after the workshop setup. */
    w.factions[1].tech_mask[0] &= ~(UINT64_C(1) << TALT);
    set_active_faction(&w, 1);

    const uint16_t probes[] = {
        design_for(&w, 1, CH_ROVER, WP_PROBE, AR_SCOUT, 0),
        design_for(&w, 1, CH_ROVER, WP_PROBE, AR_SCOUT, SMAC_ABIL_ALGORITHMIC),
    };
    for (size_t i = 0; i < COUNT(probes); ++i) {
        uint32_t probe;
        smac_probe_order order = {
            .mission = SMAC_PROBE_STEAL_TECH, .target_x = 14, .target_y = 22,
            .target_tech = TALT, .target_facility = -1,
        };
        CHECK(smac_sim_add_unit(&w, 1, probes[i], 12, 22, -1, &probe) == 0);
        CHECK(smac_world_can_probe(&w, probe, &order) == (i == 1));
        order.mission = SMAC_PROBE_MIND_CONTROL;
        CHECK(smac_world_can_probe(&w, probe, &order) == (i == 1));
        smac_sim_kill_unit(&w, unit_by_id(&w, probe));
    }

    smac_world_free(&w);
}

static void test_tectonic_and_fungal_payloads(void)
{
    smac_faction facs[2] = {{.file_stem = "H1"}, {.file_stem = "H2"}};
    smac_rules r;
    smac_facility rule_facilities[55];
    smac_socio_model rule_models[16];
    smac_rule_row rule_rows[70];
    smac_proposal rule_proposals[SMAC_PROPOSAL_COUNT];
    smac_world w = {0};

    init_rules(&r, facs, COUNT(facs), rule_facilities, rule_models, rule_rows, rule_proposals);
    init_mixed_world(&w, &r, (1u << 1) | (1u << 2));
    grant_all_techs(&w, 1);
    grant_all_techs(&w, 2);
    set_active_faction(&w, 1);

    uint32_t land_base, sea_base;
    CHECK(smac_sim_add_base(&w, 1, 10, 20, "F1", 1, NULL) == 0);
    CHECK(smac_sim_add_base(&w, 2, 20, 20, "F2", 1, &land_base) == 0);
    for (size_t i = 0; i < w.unit_count; ++i)
        smac_sim_kill_unit(&w, &w.units[i]);

    uint16_t tec4, fung4;
    const uint16_t tec1 = design_for(&w, 1, CH_MISSILE, WP_TECTONIC, AR_SCOUT, 0);
    const uint16_t fung1 = design_for(&w, 1, CH_MISSILE, WP_FUNGAL, AR_SCOUT, 0);
    CHECK(smac_world_design_proto(&w, 1, &(smac_proto_spec){
        .chassis_id = CH_MISSILE, .weapon_id = WP_TECTONIC, .reactor_id = 3,
    }, &tec4) == 0);
    CHECK(smac_world_design_proto(&w, 1, &(smac_proto_spec){
        .chassis_id = CH_MISSILE, .weapon_id = WP_FUNGAL, .reactor_id = 3,
    }, &fung4) == 0);
    const uint16_t foil = design_for(&w, 2, CH_FOIL, WP_HAND, AR_SCOUT, 0);
    const uint16_t guard = design_for(&w, 2, CH_FOOT, WP_HAND, AR_SCOUT, 0);

    uint32_t tec_id, guard_id;
    CHECK(smac_sim_add_unit(&w, 1, tec1, 10, 20, -1, &tec_id) == 0);
    CHECK(smac_sim_add_unit(&w, 2, guard, 12, 20, -1, &guard_id) == 0);
    /* The map wraps, so (28, 20) is seven steps away. Allow six. */
    unit_by_id(&w, tec_id)->moves_thirds = 18;
    CHECK(!smac_world_can_launch_payload(&w, tec_id, 10, 20));
    CHECK(!smac_world_can_launch_payload(&w, tec_id, 28, 20));
    CHECK(!smac_world_can_launch_payload(&w, tec_id, 20, 20));
    CHECK(!smac_world_can_launch_payload(&w, tec_id, 12, 20));
    CHECK(smac_world_attack_unit(&w, tec_id, SMAC_DIR_E, 0, NULL) != 0);
    smac_sim_kill_unit(&w, unit_by_id(&w, guard_id));
    CHECK(smac_world_can_launch_payload(&w, tec_id, 12, 20));
    smac_sim_kill_unit(&w, unit_by_id(&w, tec_id));

    smac_combat_result cr = {0};
    smac_sim_tile *dst = smac_world_tile_at(&w, 14, 6);
    dst->altitude_level = 2;
    dst->items = SMAC_ITEM_FARM | SMAC_ITEM_SOLAR | SMAC_ITEM_SENSOR;
    dst->owner = 2;
    CHECK(smac_sim_add_unit(&w, 1, tec1, 10, 6, -1, &tec_id) == 0);
    CHECK(smac_world_launch_payload(&w, tec_id, 14, 6, &cr) == 0);
    CHECK(cr.happened && cr.attacker_won);
    CHECK(dst->altitude_level == 3);
    CHECK(!(dst->items & (SMAC_ITEM_FARM | SMAC_ITEM_SOLAR)));
    CHECK(dst->items & SMAC_ITEM_SENSOR);
    CHECK(w.factions[1].diplo_flags[2] & SMAC_DIPLO_VENDETTA);
    CHECK(!(w.factions[1].diplo_flags[2] & SMAC_DIPLO_ATROCITY_VICTIM));

    w.factions[1].diplo_flags[2] = 0;
    w.factions[2].diplo_flags[1] = 0;
    dst = smac_world_tile_at(&w, 14, 10);
    dst->altitude_level = 2;
    dst->items = SMAC_ITEM_MINE | SMAC_ITEM_FARM;
    smac_sim_tile *empty_sea = smac_world_tile_at(&w, 16, 10);
    smac_sim_tile *foil_sea = smac_world_tile_at(&w, 12, 10);
    smac_sim_tile *base_sea = smac_world_tile_at(&w, 14, 8);
    empty_sea->altitude_level = 1;
    foil_sea->altitude_level = 1;
    base_sea->altitude_level = 1;
    CHECK(smac_sim_add_unit(&w, 2, foil, 12, 10, -1, NULL) == 0);
    CHECK(smac_sim_add_base(&w, 2, 14, 8, "Sea", 1, &sea_base) == 0);
    CHECK(smac_sim_add_unit(&w, 1, tec4, 10, 10, -1, &tec_id) == 0);
    CHECK(smac_world_launch_payload(&w, tec_id, 14, 10, &cr) == 0);
    CHECK(cr.happened && cr.attacker_won);
    CHECK(dst->altitude_level == 6);
    CHECK(!(dst->items & (SMAC_ITEM_MINE | SMAC_ITEM_FARM)));
    CHECK(empty_sea->altitude_level == 5);
    CHECK(foil_sea->altitude_level == SMAC_MAP_SEA_LEVEL_MAX);
    CHECK(base_sea->altitude_level == SMAC_MAP_SEA_LEVEL_MAX);

    const uint64_t pod = UINT64_C(1) << 10;
    size_t base_idx;
    CHECK(smac_sim_find_base_index(&w, sea_base, &base_idx) == 0);
    w.bases[base_idx].facilities_mask[0] |= pod;
    dst->altitude_level = 1;
    CHECK(smac_sim_add_unit(&w, 1, tec1, 10, 10, -1, &tec_id) == 0);
    CHECK(smac_world_launch_payload(&w, tec_id, 14, 10, &cr) == 0);
    CHECK(cr.happened && !cr.attacker_won);
    CHECK(!(w.bases[base_idx].facilities_mask[0] & pod));
    CHECK(dst->altitude_level == 1);

    const uint32_t improvements = SMAC_ITEM_FARM | SMAC_ITEM_ROAD | SMAC_ITEM_MINE;
    dst = smac_world_tile_at(&w, 20, 24);
    dst->items = improvements;
    dst->owner = 2;
    smac_sim_tile *monolith = smac_world_tile_at(&w, 22, 24);
    monolith->items = SMAC_ITEM_MONOLITH;
    smac_sim_tile *neighbors[SMAC_DIR_COUNT];
    for (smac_dir dir = SMAC_DIR_N; dir < SMAC_DIR_COUNT; ++dir) {
        int32_t x, y;
        CHECK(smac_world_step(&w, 20, 24, dir, &x, &y) == 0);
        neighbors[dir] = smac_world_tile_at(&w, x, y);
        neighbors[dir]->items &= ~SMAC_ITEM_FUNGUS;
    }

    uint32_t fung_id;
    CHECK(smac_sim_add_unit(&w, 1, fung1, 16, 24, -1, &fung_id) == 0);
    CHECK(smac_world_launch_payload(&w, fung_id, 20, 24, &cr) == 0);
    CHECK(cr.happened && cr.attacker_won);
    CHECK(dst->items & SMAC_ITEM_FUNGUS);
    CHECK(!(dst->items & improvements));
    for (size_t i = 0; i < COUNT(neighbors); ++i)
        CHECK(!(neighbors[i]->items & SMAC_ITEM_FUNGUS));
    CHECK(monolith->items & SMAC_ITEM_MONOLITH);
    CHECK(!(w.factions[1].diplo_flags[2] & SMAC_DIPLO_ATROCITY_VICTIM));

    dst->items &= ~SMAC_ITEM_FUNGUS;
    /* The first launch only spawns units on the impact tile. */
    for (size_t i = 0; i < w.unit_count; ++i) {
        smac_sim_unit *u = &w.units[i];
        if (u->alive && u->x == 20 && u->y == 24)
            smac_sim_kill_unit(&w, u);
    }
    CHECK(smac_sim_add_unit(&w, 1, fung4, 16, 24, -1, &fung_id) == 0);
    CHECK(smac_world_launch_payload(&w, fung_id, 20, 24, &cr) == 0);
    CHECK(cr.happened && cr.attacker_won);
    CHECK(dst->items & SMAC_ITEM_FUNGUS);
    size_t spread = 0;
    for (size_t i = 0; i < COUNT(neighbors); ++i)
        spread += !!(neighbors[i]->items & SMAC_ITEM_FUNGUS);
    CHECK(spread == 3);
    CHECK(monolith->items == SMAC_ITEM_MONOLITH);

    const int32_t native_y[] = {26, 4};
    for (size_t triad = 0; triad < COUNT(native_y); ++triad) {
        int32_t y = native_y[triad];
        dst = smac_world_tile_at(&w, 20, y);
        dst->items &= ~SMAC_ITEM_FUNGUS;
        int spawned = 0;
        for (uint64_t seed = 1; seed <= 64 && !spawned; ++seed) {
            smac_rng_seed(&w.rng, seed);
            CHECK(smac_sim_add_unit(&w, 1, fung1, 16, y, -1, &fung_id) == 0);
            CHECK(smac_world_launch_payload(&w, fung_id, 20, y, &cr) == 0);
            CHECK(cr.happened && cr.attacker_won);
            for (size_t i = 0; i < w.unit_count; ++i) {
                smac_sim_unit *u = &w.units[i];
                if (!u->alive || u->x != 20 || u->y != y) continue;
                CHECK(u->faction_id == 0);
                CHECK(w.protos[u->proto_id].is_psi_weapon);
                CHECK(w.protos[u->proto_id].triad == triad);
                spawned = 1;
                smac_sim_kill_unit(&w, u);
            }
            dst->items &= ~SMAC_ITEM_FUNGUS;
        }
        CHECK(spawned);
    }

    CHECK(smac_sim_find_base_index(&w, land_base, &base_idx) == 0);
    w.bases[base_idx].facilities_mask[0] |= pod;
    dst = smac_world_tile_at(&w, 22, 20);
    dst->items &= ~SMAC_ITEM_FUNGUS;
    CHECK(!smac_sim_tile_has_any_unit(&w, 22, 20));
    CHECK(smac_sim_add_unit(&w, 1, fung1, 18, 20, -1, &fung_id) == 0);
    CHECK(smac_world_launch_payload(&w, fung_id, 22, 20, &cr) == 0);
    CHECK(cr.happened && !cr.attacker_won);
    CHECK(!(dst->items & SMAC_ITEM_FUNGUS));

    w.bases[base_idx].facilities_mask[0] |= pod;
    smac_world_tile_at(&w, 24, 20)->owner = 2;
    dst = smac_world_tile_at(&w, 26, 20);
    dst->owner = -1;
    dst->items &= ~SMAC_ITEM_FUNGUS;
    CHECK(smac_sim_add_unit(&w, 1, fung1, 22, 20, -1, &fung_id) == 0);
    CHECK(smac_world_launch_payload(&w, fung_id, 26, 20, &cr) == 0);
    CHECK(cr.happened && !cr.attacker_won);
    CHECK(!(w.bases[base_idx].facilities_mask[0] & pod));
    CHECK(!(smac_world_tile_at(&w, 26, 20)->items & SMAC_ITEM_FUNGUS));

    CHECK(smac_sim_add_unit(&w, 1, tec4, 10, 20, -1, NULL) == 0);
    design_for(&w, 1, CH_FOOT, WP_RES_LASER, AR_PULSE8, 0);
    check_round_trip(&w);
    smac_world_free(&w);
}

static void test_owner_expansion_components(void)
{
    const char *dir;
    if (!(dir = getenv("SMAC_OWNER_DIR")) || !*dir) return;

    smac_vfs *vfs = smac_vfs_open(dir, NULL);
    CHECK(vfs);
    const char *base_path = path_for_hash(vfs, UINT64_C(0xe1161c9015027a4d));
    const char *exp_path = path_for_hash(vfs, UINT64_C(0x1685918632c7e40f));
    CHECK(base_path && exp_path);

    smac_rules rb = {0}, re = {0};
    CHECK(smac_rules_load(vfs, base_path, &rb) == 0);
    CHECK(smac_rules_load(vfs, exp_path, &re) == 0);
    CHECK(rb.is_expansion == 0 && rb.ability_count == 24);
    CHECK(re.is_expansion == 1 && re.ability_count == 29);
    for (size_t i = 0; i < rb.weapon_count; ++i) {
        const smac_weapon *wp = &rb.weapons[i];
        CHECK(wp->offense != 30 && wp->mode != 13 && wp->mode != 14);
        CHECK(!(wp->offense == 6 && wp->cost == 8));
        CHECK(!(wp->offense == 12 && wp->cost == 16));
    }
    for (size_t i = 0; i < rb.defense_count; ++i) {
        const smac_defense *ar = &rb.defenses[i];
        CHECK(!(ar->defense == 3 && ar->cost == 5));
        CHECK(!(ar->defense == 8 && ar->cost == 11));
    }

    const uint32_t flags[] = {0x04Du, 0x03Fu, 0x04Au, 0x03Cu, 0x83Fu};
    for (size_t i = 0; i < COUNT(flags); ++i)
        CHECK(re.abilities[24 + i].flags == flags[i]);

    size_t res_w = 0, str_w = 0, tec_count = 0, fung_count = 0;
    size_t tec_w = SIZE_MAX, fung_w = SIZE_MAX, probe_w = SIZE_MAX;
    size_t gun_w = SIZE_MAX, psi_w = SIZE_MAX;
    CHECK(re.weapon_count <= UINT8_MAX + 1u);
    for (size_t i = 0; i < re.weapon_count; ++i) {
        const smac_weapon *wp = &re.weapons[i];
        res_w += (wp->offense == 6 && wp->cost == 8) ||
                 (wp->offense == 12 && wp->cost == 16);
        str_w += wp->offense == 30 && wp->cost == 40;
        if (wp->offense == 0 && wp->mode == 13 && wp->cost == 24) {
            tec_w = i;
            ++tec_count;
        }
        if (wp->offense == 0 && wp->mode == 14 && wp->cost == 24) {
            fung_w = i;
            ++fung_count;
        }
        if (wp->offense == 0 && wp->mode == 11) probe_w = i;
        if (wp->offense == 1) gun_w = i;
        if (wp->offense < 0) psi_w = i;
    }
    CHECK(res_w == 2 && str_w == 1 && tec_count == 1 && fung_count == 1);
    CHECK(probe_w != SIZE_MAX && gun_w != SIZE_MAX && psi_w != SIZE_MAX);

    size_t armor3[2], armor3_count = 0, armor8_count = 0;
    size_t scout_a = SIZE_MAX, plasma_a = SIZE_MAX, psi_a = SIZE_MAX;
    CHECK(re.defense_count <= UINT8_MAX + 1u);
    for (size_t i = 0; i < re.defense_count; ++i) {
        const smac_defense *ar = &re.defenses[i];
        if (ar->defense == 3 && ar->cost == 5) {
            CHECK(armor3_count < COUNT(armor3));
            armor3[armor3_count++] = i;
        }
        armor8_count += ar->defense == 8 && ar->cost == 11;
        if (ar->defense == 1) scout_a = i;
        if (ar->defense == 3 && ar->cost == 3) plasma_a = i;
        if (ar->defense < 0) psi_a = i;
    }
    CHECK(armor3_count == COUNT(armor3) && armor8_count == 2);
    CHECK(scout_a != SIZE_MAX && plasma_a != SIZE_MAX && psi_a != SIZE_MAX);

    size_t foot_c = SIZE_MAX, rover_c = SIZE_MAX, missile_c = SIZE_MAX;
    CHECK(re.chassis_count <= UINT8_MAX + 1u);
    for (size_t i = 0; i < re.chassis_count; ++i) {
        const smac_chassis *ch = &re.chassis[i];
        if (ch->triad == 0 && ch->speed == 1 && !ch->missile) foot_c = i;
        if (ch->triad == 0 && ch->speed > 1 && !ch->missile && rover_c == SIZE_MAX)
            rover_c = i;
        if (ch->missile == 1 && ch->triad == 2) missile_c = i;
    }
    CHECK(foot_c != SIZE_MAX && rover_c != SIZE_MAX && missile_c != SIZE_MAX);

    smac_world w = {0};
    init_mixed_world(&w, &re, (1u << 1) | (1u << 2));
    /* Clearing starting colonies must not eliminate their factions. */
    const uint32_t turn = w.turn;
    w.turn = 0;
    for (size_t i = 0; i < w.unit_count; ++i)
        smac_sim_kill_unit(&w, &w.units[i]);
    w.turn = turn;
    for (int32_t t = 0; (size_t)t < re.tech_count; ++t) {
        smac_sim_grant_tech(&w, 1, t);
        smac_sim_grant_tech(&w, 2, t);
    }

    uint16_t o1 = UINT16_MAX, o2 = UINT16_MAX, o3 = UINT16_MAX, worm = UINT16_MAX;
    for (size_t i = 0; i < re.unit_count && i < w.proto_count; ++i) {
        const smac_sim_proto *p = &w.protos[i];
        if (!p->active) continue;
        if (re.units[i].icon == 6) {
            if (p->offense == 6) o1 = (uint16_t)i;
            if (p->offense == 12) o2 = (uint16_t)i;
            if (p->offense == 30) o3 = (uint16_t)i;
        }
        if (re.units[i].icon == 3 && p->triad == 0 && p->is_psi_weapon)
            worm = (uint16_t)i;
    }
    CHECK(o1 != UINT16_MAX && o2 != UINT16_MAX && o3 != UINT16_MAX && worm != UINT16_MAX);
    CHECK(w.protos[o2].ability_flags & SMAC_ABIL_DISSOCIATIVE);

    const uint16_t foot = design_for(&w, 1, foot_c, gun_w, scout_a, 0);
    const uint16_t rover = design_for(&w, 1, rover_c, gun_w, scout_a, 0);
    const uint16_t plasma = design_for(&w, 2, foot_c, gun_w, plasma_a, 0);
    const uint16_t armor_first = design_for(&w, 2, foot_c, gun_w, armor3[0], 0);
    const uint16_t armor_second = design_for(&w, 2, foot_c, gun_w, armor3[1], 0);
    enum {
        BASE_ATK, HEAVY_ATK, BASE_DFS, HEAVY_DFS, DISS_DFS,
        BASE_CONV_DFS, FIRST_DFS, SECOND_DFS, STRONG_ATK, ODDS_COUNT
    };
    const struct {
        uint16_t attacker, defender;
        uint8_t attacker_faction, defender_faction;
    } odds[ODDS_COUNT] = {
        [BASE_ATK] = {foot, worm, 1, 2},
        [HEAVY_ATK] = {o1, worm, 1, 2},
        [BASE_DFS] = {worm, foot, 2, 1},
        [HEAVY_DFS] = {worm, o1, 2, 1},
        [DISS_DFS] = {worm, o2, 2, 1},
        [BASE_CONV_DFS] = {rover, plasma, 1, 2},
        [FIRST_DFS] = {rover, armor_first, 1, 2},
        [SECOND_DFS] = {rover, armor_second, 1, 2},
        [STRONG_ATK] = {o3, plasma, 1, 2},
    };
    smac_combat_result cr[ODDS_COUNT] = {0};
    for (size_t i = 0; i < COUNT(odds); ++i) {
        uint32_t att, def;
        CHECK(smac_sim_add_unit(&w, odds[i].attacker_faction, odds[i].attacker,
                                10, 20, -1, &att) == 0);
        CHECK(smac_sim_add_unit(&w, odds[i].defender_faction, odds[i].defender,
                                12, 20, -1, &def) == 0);
        unit_by_id(&w, att)->morale = 2;
        unit_by_id(&w, def)->morale = 2;
        CHECK(smac_world_combat_odds(&w, att, 12, 20, 0, &cr[i]) == 0);
        CHECK(cr[i].defender_id == def);
        smac_sim_kill_unit(&w, unit_by_id(&w, att));
        smac_sim_kill_unit(&w, unit_by_id(&w, def));
    }
    const uint32_t base_atk = cr[BASE_ATK].attacker_strength;
    const uint32_t base_dfs = cr[BASE_DFS].defender_strength;
    CHECK(cr[HEAVY_ATK].attacker_strength == base_atk * 125 / 100);
    CHECK(cr[HEAVY_DFS].defender_strength == base_dfs * 125 / 100);
    CHECK(cr[DISS_DFS].defender_strength >= base_dfs * 125 / 100);
    const uint32_t base_conv_dfs = cr[BASE_CONV_DFS].defender_strength;
    const uint32_t pulse_dfs = base_conv_dfs * 125 / 100;
    const uint32_t first_dfs = cr[FIRST_DFS].defender_strength;
    const uint32_t second_dfs = cr[SECOND_DFS].defender_strength;
    CHECK(pulse_dfs > base_conv_dfs);
    CHECK((first_dfs == pulse_dfs && second_dfs == base_conv_dfs) ||
          (second_dfs == pulse_dfs && first_dfs == base_conv_dfs));
    CHECK(cr[STRONG_ATK].attacker_strength >= 3000);

    set_active_faction(&w, 1);
    CHECK(!smac_world_proto_legal(&w, 1, &(smac_proto_spec){
        .chassis_id = foot_c, .weapon_id = gun_w, .armor_id = scout_a,
        .ability_flags = SMAC_ABIL_ALGORITHMIC,
    }));
    CHECK(smac_world_proto_legal(&w, 1, &(smac_proto_spec){
        .chassis_id = rover_c, .weapon_id = probe_w, .armor_id = scout_a,
        .ability_flags = SMAC_ABIL_ALGORITHMIC,
    }));

    CHECK(re.reactor_count > 0);
    const uint8_t reactor = re.reactor_count > 3 ? 3 : (uint8_t)(re.reactor_count - 1);
    const int32_t power = re.reactors[reactor].power;
    CHECK(power >= 3);
    uint16_t tec, fung;
    CHECK(smac_world_design_proto(&w, 1, &(smac_proto_spec){
        .chassis_id = missile_c, .weapon_id = tec_w, .reactor_id = reactor,
    }, &tec) == 0);
    CHECK(smac_world_design_proto(&w, 1, &(smac_proto_spec){
        .chassis_id = missile_c, .weapon_id = fung_w, .reactor_id = 0,
    }, &fung) == 0);
    uint32_t missile;
    smac_sim_tile *dst = smac_world_tile_at(&w, 14, 6);
    CHECK(dst && dst->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX);
    const int32_t alt = dst->altitude_level;
    CHECK(smac_sim_add_unit(&w, 1, tec, 10, 6, -1, &missile) == 0);
    CHECK(smac_world_launch_payload(&w, missile, 14, 6, NULL) == 0);
    CHECK(dst->altitude_level == alt + power);
    dst = smac_world_tile_at(&w, 20, 24);
    CHECK(dst && dst->altitude_level > SMAC_MAP_SEA_LEVEL_MAX);
    CHECK(!(dst->items & SMAC_ITEM_FUNGUS));
    CHECK(smac_sim_add_unit(&w, 1, fung, 16, 24, -1, &missile) == 0);
    CHECK(smac_world_launch_payload(&w, missile, 20, 24, NULL) == 0);
    CHECK(dst->items & SMAC_ITEM_FUNGUS);

    uint64_t digest = smac_world_hash(&w);
    check_round_trip(&w);
    printf("L4_EXP_COMP_DIGEST=%016" PRIx64 "\n", digest);
    smac_world_free(&w);
    smac_rules_free(&re);
    smac_rules_free(&rb);
    smac_vfs_close(vfs);
}

int main(void)
{
    test_workshop_components_and_abilities();
    test_resonance_pulse_and_abilities_combat();
    test_tectonic_and_fungal_payloads();
    test_owner_expansion_components();
    return 0;
}
