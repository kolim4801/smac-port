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
    [20]={1,{1},.values={10}}, [21]={1,{1},.values={25}}, [29]={1,{1},.values={25}},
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

#define TECH(id) {id,id,.preq1_idx=NONE,.preq2_idx=NONE}
static smac_tech techs[8] = {
    TECH("T0"), TECH("T1"), TECH("T2"), TECH("T3"),
    TECH("T4"), TECH("T5"), TECH("PrPsych"), TECH("FldMod"),
};
#undef TECH

static const smac_proposal proposals[SMAC_PROPOSAL_COUNT] = {
    {.preq_idx=NONE}, {.preq_idx=NONE}, {.preq_idx=NONE}, {.preq_idx=NONE},
    {.preq_idx=NONE}, {.preq_idx=NONE}, {.preq_idx=NONE}, {.preq_idx=NONE},
    {.preq_idx=NONE}, {.preq_idx=NONE},
};
static const smac_socio_model socio_models[16] = {0};

static smac_chassis chassis[4] = {
    {"Foot",.triad=0,.speed=1,.preq_idx=NONE},
    {"Rover",.triad=0,.speed=2,.preq_idx=NONE},
    {"Hull",.triad=1,.speed=2,.cargo=2,.preq_idx=NONE},
    {"Skywing",.triad=2,.speed=8,.range=0,.preq_idx=NONE},
};
static smac_reactor reactors[3] = {
    {"R1",.power=1,.preq_idx=NONE},
    {"R2",.power=2,.preq_idx=NONE},
    {"R3",.power=3,.preq_idx=NONE},
};
static smac_weapon weapons[9] = {
    {"Colony",.mode=8,.cost=1,.preq_idx=NONE},
    {"Former",.mode=9,.cost=1,.preq_idx=NONE},
    {"Transport",.mode=7,.cost=1,.preq_idx=NONE},
    {"Hand",.offense=1,.cost=1,.preq_idx=NONE},
    {"Psi",.offense=-1,.cost=2,.preq_idx=NONE},
    {"RL1",.offense=6,.cost=2,.preq_idx=NONE},
    {"RL2",.offense=12,.cost=3,.preq_idx=NONE},
    {"StrW",.offense=30,.cost=4,.preq_idx=NONE},
    {"RelicPkg",.mode=12,.cost=1,.preq_idx=NONE},
};
static smac_defense defenses[5] = {
    {"Scout",.defense=1,.cost=1,.preq_idx=NONE},
    {"Psi",.defense=-1,.cost=2,.preq_idx=NONE},
    {"Armor3",.defense=3,.cost=2,.preq_idx=NONE},
    {"Armor8",.defense=8,.cost=3,.preq_idx=NONE},
    {"Stasis",.defense=16,.cost=4,.preq_idx=NONE},
};
static smac_ability abilities[29] = {
    [5]={"AirSup",.preq_idx=NONE,.flags=0x0024u},
    [6]={"Sub",.preq_idx=NONE,.flags=0x004Au},
    [11]={"Empath",.preq_idx=NONE,.flags=0x000Fu},
    [15]={"Artillery",.preq_idx=NONE,.flags=0x0009u},
    [19]={"HeavyTrans",.preq_idx=NONE,.flags=0x0127u},
    [21]={"RepairBay",.preq_idx=NONE,.flags=0x002Au},
    [22]={"NonLethal",.preq_idx=NONE,.flags=0x000Bu},
    [25]={"Dissociative",.preq_idx=NONE,.flags=0x000Bu},
};

enum {
    PROTO_COLONY, PROTO_FORMER, PROTO_SCOUT, PROTO_WORM,
    PROTO_SEA_TRANS, PROTO_SKY_SWARM, PROTO_SEA_HUNTER, PROTO_PSI_ARTY,
    PROTO_OGRE1, PROTO_OGRE2, PROTO_OGRE3, PROTO_TOWER,
    PROTO_RELIC, PROTO_POD_LAND, PROTO_POD_SEA, PROTO_REPAIR_TRANS
};

static smac_unit_proto units[16] = {
    [PROTO_COLONY]={"Colony","Foot","Colony","Scout",.plan=8,.cost=4,.preq_idx=NONE},
    [PROTO_FORMER]={"Former","Foot","Former","Scout",.plan=9,.cost=2,.preq_idx=NONE},
    [PROTO_SCOUT]={"Scout","Foot","Hand","Scout",.plan=3,.cost=2,.preq_idx=NONE},
    [PROTO_WORM]={"Worm","Foot","Psi","Psi",.icon=3,.preq_idx=SMAC_PREQ_DISABLE},
    [PROTO_SEA_TRANS]={"SeaTrans","Hull","Psi","Psi",.plan=7,.carry=4,.preq_idx=SMAC_PREQ_DISABLE},
    [PROTO_SKY_SWARM]={"SkySwarm","Skywing","Psi","Psi",.preq_idx=SMAC_PREQ_DISABLE,
                       .ability_bits=SMAC_ABIL_AIR_SUPERIORITY},
    [PROTO_SEA_HUNTER]={"SeaHunter","Hull","Psi","Psi",.icon=4,.preq_idx=SMAC_PREQ_DISABLE,
                        .ability_bits=SMAC_ABIL_SUBMARINE},
    [PROTO_PSI_ARTY]={"PsiArty","Foot","Psi","Psi",.icon=5,.preq_idx=SMAC_PREQ_DISABLE,
                      .ability_bits=SMAC_ABIL_HEAVY_ARTILLERY},
    [PROTO_OGRE1]={"Heavy1","Foot","RL1","Armor3",.icon=6,.preq_idx=SMAC_PREQ_DISABLE,
                   .ability_bits=SMAC_ABIL_NON_LETHAL},
    [PROTO_OGRE2]={"Heavy2","Foot","RL2","Armor8",.icon=6,.preq_idx=SMAC_PREQ_DISABLE,
                   .ability_bits=SMAC_ABIL_NON_LETHAL | SMAC_ABIL_DISSOCIATIVE},
    [PROTO_OGRE3]={"Heavy3","Rover","StrW","Stasis",.icon=6,.preq_idx=SMAC_PREQ_DISABLE,
                   .ability_bits=SMAC_ABIL_NON_LETHAL | SMAC_ABIL_DISSOCIATIVE},
    [PROTO_TOWER]={"TowerUnit","Foot","Psi","Psi",.icon=1,.preq_idx=SMAC_PREQ_DISABLE},
    [PROTO_RELIC]={"RelicUnit","Foot","RelicPkg","Scout",.plan=12,.icon=2,.preq_idx=SMAC_PREQ_DISABLE},
    [PROTO_POD_LAND]={"PodLand","Rover","Hand","Scout",.plan=3,.icon=-1,.preq_idx=SMAC_PREQ_DISABLE},
    [PROTO_POD_SEA]={"PodSea","Hull","Transport","Scout",.plan=7,.carry=2,.icon=-1,.preq_idx=SMAC_PREQ_DISABLE},
    [PROTO_REPAIR_TRANS]={"RepairTrans","Hull","Transport","Scout",.plan=7,.carry=2,
                          .preq_idx=NONE,.icon=0,.ability_bits=SMAC_ABIL_REPAIR_BAY},
};

enum { REPAIR_PROJECT = 50 };
static const smac_facility facilities[55] = {
    [0]={"HQ",.cost=5,.preq_idx=NONE,.free_tech_idx=NONE},
    [REPAIR_PROJECT]={"Nano Factory",.is_project=1,.preq_idx=NONE,.free_tech_idx=NONE},
    [51]={"Dream Twister",.is_project=1,.preq_idx=NONE,.free_tech_idx=NONE},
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

static void init_world_rules(smac_rules *r, int is_exp, smac_faction *facs, size_t nfacs,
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
        .is_expansion=is_exp,.rules=out_rows,.rule_count=COUNT(rows),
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
}

static smac_sim_unit *unit_by_id(smac_world *w, uint32_t id)
{
    size_t idx = 0;
    CHECK(smac_sim_find_unit_index(w, id, &idx) == 0);
    return &w->units[idx];
}

static void test_expansion_landmarks(void)
{
    smac_faction facs[2] = {
        {.file_stem = "HUM"},
        {.file_stem = "ALI", .mod_count = 1, .mods = {{"ALIEN", ""}}},
    };
    smac_rules r;
    smac_facility out_facs[55];
    smac_socio_model out_models[16];
    smac_rule_row out_rows[70];
    smac_proposal out_props[SMAC_PROPOSAL_COUNT];
    smac_world_gen_opts opts = {
        .world_size_idx = 4, .ocean_level = 1, .erosion_level = 1,
        .cloud_cover = 1, .native_life = 1, .difficulty = 2,
        .game_rules = SMAC_RULE_DEFAULT_VICTORY,
    };
    smac_map map = {0};

    init_world_rules(&r, 0, facs, COUNT(facs), out_facs, out_models, out_rows, out_props);
    CHECK(smac_map_generate(&r, &opts, 42, &map) == 0);
    CHECK(map.landmark_count == 12);
    uint32_t mask = 0;
    for (size_t i = 0; i < map.tile_count; ++i)
        mask |= smac_tile_landmarks(&map.tiles[i]);
    CHECK(mask == SMAC_LM_BASE_MASK);
    smac_map_free(&map);

    init_world_rules(&r, 1, facs, COUNT(facs), out_facs, out_models, out_rows, out_props);
    CHECK(smac_map_generate(&r, &opts, 42, &map) == 0);
    CHECK(map.landmark_count == 16);
    mask = 0;
    for (size_t i = 0; i < map.tile_count; ++i)
        mask |= smac_tile_landmarks(&map.tiles[i]);
    CHECK(mask == SMAC_LM_EXPANSION_MASK);

    smac_world mw = {0};
    CHECK(smac_world_init_from_map(&mw, &r, &map, 1, 0) == 0);
    smac_sim_tile *tile = smac_world_tile_at(&mw, mw.landmarks[12].x, mw.landmarks[12].y);
    CHECK(tile && (tile->landmarks & SMAC_LM_BOREHOLE));
    CHECK(tile->items & SMAC_ITEM_BOREHOLE);
    smac_tile_yield y0 = {0}, y1 = {0};
    CHECK(smac_world_tile_yield(&mw, mw.landmarks[12].x, mw.landmarks[12].y,
                               1, &y1) == 0);
    CHECK(y1.nutrients == 0 && y1.minerals == 6 && y1.energy == 6);

    tile = smac_world_tile_at(&mw, mw.landmarks[14].x, mw.landmarks[14].y);
    CHECK(tile && (tile->landmarks & SMAC_LM_UNITY));
    CHECK(tile->items & SMAC_ITEM_SUPPLY_POD);

    tile = smac_world_tile_at(&mw, mw.landmarks[15].x, mw.landmarks[15].y);
    CHECK(tile && (tile->landmarks & SMAC_LM_FOSSIL));
    CHECK(tile->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX);
    tile->landmarks = 0;
    CHECK(smac_world_tile_yield(&mw, mw.landmarks[15].x, mw.landmarks[15].y,
                               1, &y0) == 0);
    tile->landmarks = SMAC_LM_FOSSIL;
    CHECK(smac_world_tile_yield(&mw, mw.landmarks[15].x, mw.landmarks[15].y,
                               1, &y1) == 0);
    CHECK(y1.nutrients == y0.nutrients && y1.minerals == y0.minerals + 1 &&
          y1.energy == y0.energy);
    smac_world_free(&mw);
    smac_map_free(&map);

    smac_world w = {0};
    init_mixed_world(&w, &r, 1u << 1);
    tile = smac_world_tile_at(&w, 16, 20);
    CHECK(tile);
    tile->owner = -1;
    tile->landmarks = SMAC_LM_NEXUS;
    for (uint8_t faction = 1; faction <= 2; ++faction) {
        CHECK(smac_world_faction_social(&w, faction, SMAC_SOCIO_PLANET) == 0);
        CHECK(smac_world_faction_social(&w, faction, SMAC_SOCIO_RESEARCH) == 0);
    }
    CHECK(smac_sim_add_base(&w, 1, 10, 20, "Home", 1, NULL) == 0);
    CHECK(smac_sim_add_base(&w, 1, 16, 20, "Second", 1, NULL) == 0);
    CHECK(smac_world_faction_social(&w, 1, SMAC_SOCIO_PLANET) == 1);
    CHECK(smac_world_faction_social(&w, 1, SMAC_SOCIO_RESEARCH) == 0);
    smac_sim_transfer_base(&w, 1, 2);
    CHECK(smac_world_faction_social(&w, 1, SMAC_SOCIO_PLANET) == 0);
    CHECK(smac_world_faction_social(&w, 2, SMAC_SOCIO_PLANET) == 1);
    CHECK(smac_world_faction_social(&w, 2, SMAC_SOCIO_RESEARCH) == 1);
    check_round_trip(&w);
    smac_world_free(&w);
}

static void adv_round(smac_world *w)
{
    for (uint8_t faction = 1; faction <= 2; ++faction) {
        set_active_faction(w, faction);
        CHECK(smac_world_end_turn(w) == 0);
    }
    set_active_faction(w, 1);
}

static void place_unit(smac_world *w, uint32_t unit_id, int32_t x, int32_t y)
{
    smac_sim_unit *u = unit_by_id(w, unit_id);
    int32_t old_x = u->x;
    int32_t old_y = u->y;
    u->x = (int16_t)x;
    u->y = (int16_t)y;
    u->transport_id = 0;
    u->state_flags &= (uint8_t)~SMAC_UNIT_FLAG_MOVED;
    u->moves_thirds = u->max_moves_thirds;
    smac_sim_refresh_unit_tile_flag(w, old_x, old_y);
    smac_sim_refresh_unit_tile_flag(w, x, y);
}

static void test_battle_ogres(void)
{
    smac_faction facs[2] = {
        {.file_stem = "HUM"},
        {.file_stem = "ALI", .mod_count = 1, .mods = {{"ALIEN", ""}}},
    };
    smac_rules r;
    smac_facility out_facs[55];
    smac_socio_model out_models[16];
    smac_rule_row out_rows[70];
    smac_proposal out_props[SMAC_PROPOSAL_COUNT];
    smac_world w = {0};
    init_world_rules(&r, 1, facs, COUNT(facs), out_facs, out_models, out_rows, out_props);
    init_mixed_world(&w, &r, 1u << 1);

    CHECK(w.protos[PROTO_OGRE1].reactor_id == 0);
    CHECK(w.protos[PROTO_OGRE2].reactor_id == 1);
    CHECK(w.protos[PROTO_OGRE3].reactor_id == 2);
    uint32_t ogre1_id = 0, ogre2_id = 0, ogre3_id = 0, scout_id = 0, trans_id = 0;
    CHECK(smac_sim_add_unit(&w, 1, PROTO_OGRE1, 12, 20, -1, &ogre1_id) == 0);
    CHECK(smac_sim_add_unit(&w, 1, PROTO_OGRE2, 14, 20, -1, &ogre2_id) == 0);
    CHECK(smac_sim_add_unit(&w, 1, PROTO_OGRE3, 16, 20, -1, &ogre3_id) == 0);
    CHECK(unit_by_id(&w, ogre1_id)->max_hp == 10);
    CHECK(unit_by_id(&w, ogre2_id)->max_hp == 20);
    CHECK(unit_by_id(&w, ogre3_id)->max_hp == 30);
    smac_sim_kill_unit(&w, unit_by_id(&w, ogre2_id));
    smac_sim_kill_unit(&w, unit_by_id(&w, ogre3_id));

    CHECK(smac_sim_add_unit(&w, 1, PROTO_SCOUT, 12, 20, -1, &scout_id) == 0);
    CHECK(smac_sim_add_base(&w, 1, 10, 20, "Home", 1, NULL) == 0);
    unit_by_id(&w, ogre1_id)->hp = 4;
    unit_by_id(&w, scout_id)->hp = 4;
    CHECK(smac_world_upgrade_unit(&w, ogre1_id, PROTO_OGRE2) == -1);

    adv_round(&w);
    CHECK(unit_by_id(&w, scout_id)->hp > 4 && unit_by_id(&w, ogre1_id)->hp == 4);

    place_unit(&w, ogre1_id, 10, 20);
    place_unit(&w, scout_id, 10, 20);
    unit_by_id(&w, scout_id)->hp = 4;
    adv_round(&w);
    CHECK(unit_by_id(&w, scout_id)->hp > 4 && unit_by_id(&w, ogre1_id)->hp == 4);

    w.bases[0].facilities_mask[0] |= UINT64_C(1) << REPAIR_PROJECT;
    unit_by_id(&w, scout_id)->hp = 4;
    adv_round(&w);
    CHECK(unit_by_id(&w, scout_id)->hp == 10 && unit_by_id(&w, ogre1_id)->hp == 4);
    w.bases[0].facilities_mask[0] &= ~(UINT64_C(1) << REPAIR_PROJECT);

    smac_sim_tile *coast = smac_world_tile_at(&w, 12, 14);
    CHECK(coast);
    coast->altitude_level = SMAC_MAP_SEA_LEVEL_MAX + 1;
    CHECK(smac_sim_add_unit(&w, 1, PROTO_REPAIR_TRANS, 12, 12, -1, &trans_id) == 0);
    place_unit(&w, ogre1_id, 12, 14);
    place_unit(&w, scout_id, 12, 14);
    unit_by_id(&w, ogre1_id)->state_flags = 0;
    unit_by_id(&w, scout_id)->state_flags = 0;
    CHECK(smac_world_move_unit(&w, ogre1_id, SMAC_DIR_N, NULL) == 0);
    CHECK(smac_world_move_unit(&w, scout_id, SMAC_DIR_N, NULL) == 0);
    CHECK(unit_by_id(&w, ogre1_id)->transport_id == trans_id);
    CHECK(unit_by_id(&w, scout_id)->transport_id == trans_id);
    unit_by_id(&w, scout_id)->hp = 4;
    adv_round(&w);
    adv_round(&w);
    CHECK(unit_by_id(&w, scout_id)->hp > 4 && unit_by_id(&w, ogre1_id)->hp == 4);

    place_unit(&w, ogre1_id, 14, 20);
    unit_by_id(&w, ogre1_id)->moves_thirds = 3;
    smac_sim_tile *monolith = smac_world_tile_at(&w, 16, 20);
    CHECK(monolith);
    monolith->items |= SMAC_ITEM_MONOLITH;
    CHECK(smac_world_move_unit(&w, ogre1_id, SMAC_DIR_E, NULL) == 0);
    CHECK(unit_by_id(&w, ogre1_id)->x == 16 && unit_by_id(&w, ogre1_id)->y == 20);
    CHECK(unit_by_id(&w, ogre1_id)->hp == 4);
    CHECK(unit_by_id(&w, ogre1_id)->morale == 1);
    CHECK(unit_by_id(&w, ogre1_id)->state_flags & SMAC_UNIT_FLAG_MONOLITH);

    check_round_trip(&w);
    smac_world_free(&w);
}

static void test_expansion_native_units(void)
{
    smac_faction facs[2] = {
        {.file_stem = "HUM"},
        {.file_stem = "ALI", .mod_count = 1, .mods = {{"ALIEN", ""}}},
    };
    smac_rules r;
    smac_facility out_facs[55];
    smac_socio_model out_models[16];
    smac_rule_row out_rows[70];
    smac_proposal out_props[SMAC_PROPOSAL_COUNT];
    smac_world w = {0};
    init_world_rules(&r, 1, facs, COUNT(facs), out_facs, out_models, out_rows, out_props);
    out_models[1].deltas[SMAC_SOCIO_PLANET] = 3;
    init_mixed_world(&w, &r, 1u << 1);

    uint32_t tw_id, ftw_id, f2s_id, s1_id, worm_id, target_tw, sp_tw;
    CHECK(smac_sim_add_unit(&w, 0, PROTO_TOWER, 16, 20, -1, &tw_id) == 0);
    CHECK(unit_by_id(&w, tw_id)->max_moves_thirds == 0);
    CHECK(smac_sim_add_unit(&w, 1, PROTO_TOWER, 4, 20, -1, &ftw_id) == 0);
    CHECK(smac_sim_add_unit(&w, 2, PROTO_SCOUT, 6, 20, -1, &f2s_id) == 0);
    CHECK(smac_world_move_unit(&w, ftw_id, SMAC_DIR_W, NULL) == -1);
    CHECK(smac_world_upgrade_unit(&w, ftw_id, PROTO_WORM) == -1);
    CHECK(!smac_sim_can_attack_unit(&w, unit_by_id(&w, ftw_id), unit_by_id(&w, f2s_id),
                                   smac_world_tile_at_const(&w, 6, 20)));
    smac_sim_kill_unit(&w, unit_by_id(&w, ftw_id));
    smac_sim_kill_unit(&w, unit_by_id(&w, f2s_id));

    CHECK(smac_sim_add_unit(&w, 1, PROTO_SCOUT, 15, 19, -1, &s1_id) == 0);
    CHECK(smac_world_move_unit(&w, s1_id, SMAC_DIR_S, NULL) == -1);
    CHECK(smac_sim_add_unit(&w, 0, PROTO_WORM, 20, 20, -1, &worm_id) == 0);
    CHECK(smac_sim_add_unit(&w, 0, PROTO_TOWER, 20, 24, -1, &target_tw) == 0);
    smac_combat_result worm_odds = {0}, tw_odds = {0};
    place_unit(&w, s1_id, 18, 20);
    CHECK(smac_world_combat_odds(&w, s1_id, 20, 20, 0, &worm_odds) == 0);
    place_unit(&w, s1_id, 18, 24);
    CHECK(smac_world_combat_odds(&w, s1_id, 20, 24, 0, &tw_odds) == 0);
    CHECK(tw_odds.defender_strength * 2u == worm_odds.defender_strength * 3u);

    w.factions[1].socio[0] = 1;
    int worm_captured = 0;
    size_t idx;
    for (uint64_t seed = 1; seed <= 32 && !worm_captured; ++seed) {
        smac_rng_seed(&w.rng, seed);
        if (smac_sim_find_unit_index(&w, worm_id, &idx) != 0 || w.units[idx].hp <= 0)
            CHECK(smac_sim_add_unit(&w, 0, PROTO_WORM, 20, 20, -1, &worm_id) == 0);
        unit_by_id(&w, worm_id)->hp = 1;
        if (smac_sim_find_unit_index(&w, s1_id, &idx) != 0 || w.units[idx].hp <= 0)
            CHECK(smac_sim_add_unit(&w, 1, PROTO_SCOUT, 18, 20, -1, &s1_id) == 0);
        place_unit(&w, s1_id, 18, 20);
        unit_by_id(&w, s1_id)->hp = 10;

        smac_combat_result cr = {0};
        CHECK(smac_world_move_unit(&w, s1_id, SMAC_DIR_E, &cr) == 0);
        if (cr.captured_unit) {
            for (size_t i = 0; i < w.unit_count; ++i) {
                smac_sim_unit *u = &w.units[i];
                if (u->hp > 0 && u->faction_id == 1 && u->proto_id == PROTO_WORM) {
                    smac_sim_kill_unit(&w, u);
                    worm_captured = 1;
                    break;
                }
            }
        }
    }
    CHECK(worm_captured);
    if (smac_sim_find_unit_index(&w, worm_id, &idx) == 0 && w.units[idx].hp > 0)
        smac_sim_kill_unit(&w, &w.units[idx]);

    int tower_looted = 0;
    for (uint64_t seed = 1; seed <= 12; ++seed) {
        smac_rng_seed(&w.rng, seed);
        if (smac_sim_find_unit_index(&w, target_tw, &idx) != 0 || w.units[idx].hp <= 0)
            CHECK(smac_sim_add_unit(&w, 0, PROTO_TOWER, 20, 24, -1, &target_tw) == 0);
        unit_by_id(&w, target_tw)->hp = 1;
        if (smac_sim_find_unit_index(&w, s1_id, &idx) != 0 || w.units[idx].hp <= 0)
            CHECK(smac_sim_add_unit(&w, 1, PROTO_SCOUT, 18, 24, -1, &s1_id) == 0);
        place_unit(&w, s1_id, 18, 24);
        unit_by_id(&w, s1_id)->hp = 10;

        smac_combat_result cr = {0};
        CHECK(smac_world_move_unit(&w, s1_id, SMAC_DIR_E, &cr) == 0);
        CHECK(!cr.captured_unit);
        if (cr.attacker_won) {
            CHECK(cr.energy_loot == 10);
            tower_looted = 1;
        }
    }
    CHECK(tower_looted);
    if (smac_sim_find_unit_index(&w, target_tw, &idx) == 0 && w.units[idx].hp > 0)
        smac_sim_kill_unit(&w, &w.units[idx]);
    if (smac_sim_find_unit_index(&w, s1_id, &idx) == 0 && w.units[idx].hp > 0)
        smac_sim_kill_unit(&w, &w.units[idx]);
    smac_sim_kill_unit(&w, unit_by_id(&w, tw_id));

    CHECK(smac_sim_add_unit(&w, 0, PROTO_TOWER, 16, 26, -1, &sp_tw) == 0);
    w.native_life_bias = 1;
    int adjacent_fungus = 0, spawned = 0;
    for (int turn = 0; turn < 60; ++turn) {
        smac_world_ai_run_native_turn(&w, NULL);
        for (int dy = -2; dy <= 2; ++dy) {
            for (int dx = -2; dx <= 2; ++dx) {
                if ((dx || dy) && (dx + dy) % 2 == 0 && dx * dx + dy * dy <= 4) {
                    if (smac_world_tile_at_const(&w, 16 + dx, 26 + dy)->items & SMAC_ITEM_FUNGUS)
                        adjacent_fungus = 1;
                }
            }
        }
        for (size_t i = 0; i < w.unit_count; ++i) {
            const smac_sim_unit *u = &w.units[i];
            if (u->hp > 0 && u->faction_id == 0 && u->proto_id != PROTO_TOWER &&
                u->max_moves_thirds > 0 && abs(u->x - 16) <= 4 && abs(u->y - 26) <= 4)
                spawned = 1;
        }
        if (adjacent_fungus && spawned && unit_by_id(&w, sp_tw)->morale >= 4 &&
            (smac_world_tile_at_const(&w, 16, 26)->items & SMAC_ITEM_FUNGUS))
            break;
    }
    CHECK(smac_world_tile_at_const(&w, 16, 26)->items & SMAC_ITEM_FUNGUS);
    CHECK(unit_by_id(&w, sp_tw)->morale >= 4);
    CHECK(adjacent_fungus && spawned);
    w.native_life_bias = 0;
    smac_world_free(&w);
    init_mixed_world(&w, &r, 1u << 1);

    uint32_t arty_id, f2a;
    CHECK(smac_sim_add_base(&w, 1, 10, 20, "Home", 1, NULL) == 0);
    CHECK(smac_sim_add_unit(&w, 1, PROTO_PSI_ARTY, 10, 20, -1, &arty_id) == 0);
    CHECK(smac_sim_add_base(&w, 2, 16, 22, "Rival", 1, NULL) == 0);
    CHECK(smac_sim_add_unit(&w, 2, PROTO_SCOUT, 12, 20, -1, &f2a) == 0);
    CHECK(smac_world_move_unit(&w, arty_id, SMAC_DIR_E, NULL) == -1);
    place_unit(&w, f2a, 14, 20);
    CHECK(smac_world_can_bombard(&w, arty_id, 14, 20) == 1);
    smac_combat_result b1 = {0}, b2 = {0}, b3 = {0};
    CHECK(smac_world_bombard(&w, arty_id, 14, 20, &b1) == 0);
    w.bases[0].facilities_mask[0] |= UINT64_C(1) << 51;
    place_unit(&w, arty_id, 10, 20);
    unit_by_id(&w, f2a)->hp = 10;
    CHECK(smac_world_bombard(&w, arty_id, 14, 20, &b2) == 0);
    CHECK(b2.attacker_strength > b1.attacker_strength);

    const uint32_t improvements = SMAC_ITEM_FARM | SMAC_ITEM_ROAD | SMAC_ITEM_SENSOR;
    smac_sim_tile *tile = smac_world_tile_at(&w, 12, 22);
    tile->owner = 2;
    tile->items |= improvements;
    place_unit(&w, arty_id, 10, 20);
    CHECK(smac_world_can_bombard(&w, arty_id, 12, 22) == 1);
    CHECK(smac_world_bombard(&w, arty_id, 12, 22, &b3) == 0);
    CHECK((tile->items & improvements) == 0);

    smac_sim_tile *ptile = smac_world_tile_at(&w, 14, 20);
    ptile->owner = 1;
    ptile->items |= SMAC_ITEM_FARM | SMAC_ITEM_ROAD;
    place_unit(&w, f2a, 14, 20);
    unit_by_id(&w, f2a)->hp = 10;
    place_unit(&w, arty_id, 10, 20);
    b3 = (smac_combat_result){0};
    CHECK(smac_world_bombard(&w, arty_id, 14, 20, &b3) == 0);
    CHECK(b3.happened == 1 &&
          (ptile->items & (SMAC_ITEM_FARM | SMAC_ITEM_ROAD)) == (SMAC_ITEM_FARM | SMAC_ITEM_ROAD));

    uint16_t prev12 = w.factions[1].diplo_flags[2], prev21 = w.factions[2].diplo_flags[1];
    w.factions[1].diplo_flags[2] = w.factions[2].diplo_flags[1] = SMAC_DIPLO_COMMLINK | SMAC_DIPLO_PACT;
    place_unit(&w, f2a, 16, 22);
    uint32_t pact_worm = 0;
    CHECK(smac_sim_add_unit(&w, 0, PROTO_WORM, 14, 20, -1, &pact_worm) == 0);
    ptile->owner = 2;
    place_unit(&w, arty_id, 10, 20);
    b3 = (smac_combat_result){0};
    CHECK(smac_world_bombard(&w, arty_id, 14, 20, &b3) == 0);
    CHECK(b3.happened == 1 &&
          (ptile->items & (SMAC_ITEM_FARM | SMAC_ITEM_ROAD)) == (SMAC_ITEM_FARM | SMAC_ITEM_ROAD));
    smac_sim_kill_unit(&w, unit_by_id(&w, pact_worm));
    ptile->owner = -1;
    ptile->items &= ~(SMAC_ITEM_FARM | SMAC_ITEM_ROAD);
    w.factions[1].diplo_flags[2] = prev12;
    w.factions[2].diplo_flags[1] = prev21;

    smac_ai_turn_stats nstats = {0};
    CHECK(smac_sim_add_unit(&w, 0, PROTO_PSI_ARTY, 4, 28, -1, NULL) == 0);
    tile = smac_world_tile_at(&w, 8, 28);
    tile->owner = 2;
    tile->items |= SMAC_ITEM_FARM | SMAC_ITEM_MINE;
    smac_world_ai_run_native_turn(&w, &nstats);
    CHECK(nstats.combats >= 1);
    CHECK((tile->items & (SMAC_ITEM_FARM | SMAC_ITEM_MINE)) == 0);

    uint32_t isle1, pw_id, nat_isle, nat_pw;
    CHECK(w.protos[PROTO_SEA_TRANS].carry_capacity == 4);
    CHECK(smac_sim_add_unit(&w, 1, PROTO_SEA_TRANS, 10, 8, -1, &isle1) == 0);
    unit_by_id(&w, isle1)->morale = 0;
    CHECK(smac_sim_transport_capacity(&w, unit_by_id(&w, isle1)) == 1);
    unit_by_id(&w, isle1)->morale = 3;
    CHECK(smac_sim_transport_capacity(&w, unit_by_id(&w, isle1)) == 4);
    unit_by_id(&w, isle1)->morale = 6;
    CHECK(smac_sim_transport_capacity(&w, unit_by_id(&w, isle1)) == 7);
    unit_by_id(&w, isle1)->morale = 1;
    CHECK(smac_sim_add_unit(&w, 1, PROTO_WORM, 10, 8, -1, &pw_id) == 0);
    CHECK(smac_world_board_transport(&w, pw_id, isle1) == 0);
    CHECK(smac_world_move_unit(&w, isle1, SMAC_DIR_E, NULL) == 0);
    CHECK(unit_by_id(&w, pw_id)->x == 12 && unit_by_id(&w, pw_id)->y == 8);

    CHECK(smac_sim_add_unit(&w, 0, PROTO_SEA_TRANS, 18, 8, -1, &nat_isle) == 0);
    CHECK(smac_sim_add_unit(&w, 0, PROTO_WORM, 18, 8, -1, &nat_pw) == 0);
    unit_by_id(&w, nat_pw)->transport_id = nat_isle;
    smac_world_ai_run_native_turn(&w, NULL);
    CHECK(unit_by_id(&w, nat_pw)->x == unit_by_id(&w, nat_isle)->x &&
          unit_by_id(&w, nat_pw)->y == unit_by_id(&w, nat_isle)->y);
    check_round_trip(&w);

    const size_t coast_bi = w.base_count;
    CHECK(smac_sim_add_base(&w, 2, 22, 16, "Coast", 2, NULL) == 0);
    CHECK(smac_sim_add_unit(&w, 0, PROTO_SEA_HUNTER, 22, 14, -1, NULL) == 0);
    nstats = (smac_ai_turn_stats){0};
    smac_world_ai_run_native_turn(&w, &nstats);
    CHECK(nstats.combats >= 1 && w.bases[coast_bi].pop_size == 1);

    const size_t sea_bi = w.base_count;
    smac_world_tile_at(&w, 26, 6)->altitude_level = 2;
    CHECK(smac_sim_add_base(&w, 1, 26, 6, "Offshore", 1, NULL) == 0);
    w.bases[sea_bi].eco_damage = 250;
    smac_sim_check_base_ecology(&w, sea_bi);
    int sea_spawned = 0;
    for (size_t i = 0; i < w.unit_count; ++i) {
        const smac_sim_unit *u = &w.units[i];
        int dx = u->x - 26;
        int dy = u->y - 6;
        if (u->hp <= 0 || u->faction_id != 0 || dx * dx + dy * dy > 10)
            continue;
        tile = smac_world_tile_at(&w, u->x, u->y);
        if (tile->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX && (tile->items & SMAC_ITEM_FUNGUS) &&
            w.protos[u->proto_id].triad == 1 && w.protos[u->proto_id].is_psi_weapon)
            sea_spawned = 1;
    }
    CHECK(sea_spawned);

    uint32_t sky1, sky2;
    CHECK(smac_sim_add_unit(&w, 1, PROTO_SKY_SWARM, 6, 22, -1, &sky1) == 0);
    CHECK(smac_sim_air_max_range(&w, unit_by_id(&w, sky1)) == 0);
    for (int y = 22; y > 14; y -= 2)
        CHECK(smac_world_move_unit(&w, sky1, SMAC_DIR_N, NULL) == 0);
    CHECK(unit_by_id(&w, sky1)->x == 6 && unit_by_id(&w, sky1)->y == 14);
    CHECK(smac_sim_add_unit(&w, 2, PROTO_SKY_SWARM, 8, 14, -1, &sky2) == 0);
    CHECK(smac_sim_can_attack_unit(&w, unit_by_id(&w, sky1), unit_by_id(&w, sky2),
                                  smac_world_tile_at_const(&w, 8, 14)) == 1);
    CHECK(unit_by_id(&w, sky1)->air_turns_out == 0);
    adv_round(&w);
    CHECK(unit_by_id(&w, sky1)->air_turns_out == 0);
    check_round_trip(&w);

    w.protos[PROTO_SCOUT].ability_flags = SMAC_ABIL_HEAVY_ARTILLERY;
    w.protos[PROTO_SCOUT].triad = 0;
    w.protos[PROTO_SCOUT].is_psi_weapon = 0;
    w.protos[PROTO_SCOUT].is_psi_armor = 0;
    w.protos[PROTO_SCOUT].offense = 4;
    w.protos[PROTO_SCOUT].defense = 1;
    set_active_faction(&w, 1);
    for (size_t i = w.unit_count; i > 0; --i) {
        smac_sim_unit *u = &w.units[i - 1];
        if (u->alive && u->y == 26 && (u->x == 24 || u->x == 28))
            smac_sim_kill_unit(&w, u);
    }

    uint32_t d_att, d_def;
    smac_combat_result duel1 = {0}, duel2 = {0};
    CHECK(smac_sim_add_unit(&w, 1, PROTO_PSI_ARTY, 24, 26, -1, &d_att) == 0);
    CHECK(smac_sim_add_unit(&w, 2, PROTO_SCOUT, 28, 26, -1, &d_def) == 0);
    CHECK(smac_world_bombard(&w, d_att, 28, 26, &duel1) == 0);
    CHECK(duel1.artillery_duel == 1);
    smac_sim_kill_unit(&w, unit_by_id(&w, duel1.attacker_won ? d_att : d_def));

    w.protos[PROTO_SCOUT].offense = 16;
    CHECK(smac_sim_add_unit(&w, 1, PROTO_PSI_ARTY, 24, 26, -1, &d_att) == 0);
    CHECK(smac_sim_add_unit(&w, 2, PROTO_SCOUT, 28, 26, -1, &d_def) == 0);
    CHECK(smac_world_bombard(&w, d_att, 28, 26, &duel2) == 0);
    CHECK(duel2.artillery_duel == 1);
    CHECK(duel1.attacker_strength == duel2.attacker_strength);
    CHECK(duel1.defender_strength == duel2.defender_strength);
    CHECK(duel1.defender_strength < 400);
    smac_world_free(&w);
}

static size_t count_alive(const smac_world *w)
{
    size_t alive = 0;
    for (size_t i = 0; i < w->unit_count; ++i)
        alive += w->units[i].alive;
    return alive;
}

static void clear_pod_units(smac_world *w, uint32_t scout_id, uint32_t ship_id)
{
    for (size_t i = w->unit_count; i > 0; --i) {
        smac_sim_unit *u = &w->units[i - 1];
        if (u->alive && u->id != scout_id && u->id != ship_id)
            smac_sim_kill_unit(w, u);
    }
}

static void reset_land_pod(smac_world *w, uint32_t scout_id, uint32_t ship_id)
{
    clear_pod_units(w, scout_id, ship_id);
    for (int dy = -2; dy <= 2; ++dy) {
        for (int dx = -2; dx <= 2; ++dx) {
            if ((dx + dy) % 2 == 0 && dx * dx + dy * dy <= 4) {
                smac_world_tile_at(w, 14 + dx, 20 + dy)->items &=
                    ~(SMAC_ITEM_BONUS_RES | SMAC_ITEM_FUNGUS);
            }
        }
    }
    smac_world_tile_at(w, 14, 20)->items |= SMAC_ITEM_SUPPLY_POD;
    place_unit(w, scout_id, 12, 20);
}

static void test_expansion_pods(void)
{
    smac_faction facs[2] = {
        {.file_stem = "HUM"},
        {.file_stem = "ALI", .mod_count = 1, .mods = {{"ALIEN", ""}}},
    };
    smac_rules r;
    smac_facility out_facs[55];
    smac_socio_model out_models[16];
    smac_rule_row out_rows[70];
    smac_proposal out_props[SMAC_PROPOSAL_COUNT];
    smac_world w = {0};
    init_world_rules(&r, 1, facs, COUNT(facs), out_facs, out_models, out_rows, out_props);
    init_mixed_world(&w, &r, 1u << 1);

    uint32_t scout_id, ship_id;
    CHECK(smac_sim_add_base(&w, 1, 10, 20, "Home", 1, NULL) == 0);
    CHECK(smac_sim_add_unit(&w, 1, PROTO_SCOUT, 12, 20, -1, &scout_id) == 0);
    CHECK(smac_sim_add_unit(&w, 1, PROTO_SEA_HUNTER, 12, 8, -1, &ship_id) == 0);

    int got_artifact = 0, got_ogre1 = 0, got_tower = 0;
    int got_land_unit = 0, got_land_worms = 0;
    uint64_t ogre_seed = 0;
    for (uint64_t seed = 1; seed <= 256; ++seed) {
        reset_land_pod(&w, scout_id, ship_id);
        w.turn = 1;
        smac_rng_seed(&w.rng, seed);
        size_t before_units = count_alive(&w);
        smac_combat_result cr = {0};
        CHECK(smac_world_move_unit(&w, scout_id, SMAC_DIR_E, &cr) == 0);

        int found = 0;
        for (size_t i = 0; i < w.unit_count; ++i) {
            const smac_sim_unit *u = &w.units[i];
            if (!(u->alive && u->id != scout_id && u->id != ship_id))
                continue;
            switch (cr.pod_outcome) {
            case SMAC_POD_ARTIFACT:
                found |= u->faction_id == 1 && u->proto_id == PROTO_RELIC &&
                         u->x == 14 && u->y == 20;
                break;
            case SMAC_POD_OGRE:
                found |= u->faction_id == 1 && u->proto_id == PROTO_OGRE1;
                break;
            case SMAC_POD_TOWER: {
                int dx = u->x - 14;
                int dy = u->y - 20;
                int distance_sq = dx * dx + dy * dy;
                found |= u->faction_id == 0 && u->proto_id == PROTO_TOWER &&
                         distance_sq > 0 && distance_sq <= 4 &&
                         (smac_world_tile_at_const(&w, u->x, u->y)->items & SMAC_ITEM_FUNGUS);
                break;
            }
            case SMAC_POD_UNIT:
                found |= u->faction_id == 1 && u->proto_id == PROTO_POD_LAND;
                break;
            case SMAC_POD_WORMS:
                found |= u->faction_id == 0 && w.protos[u->proto_id].triad == 0 &&
                         w.protos[u->proto_id].is_psi_weapon && w.protos[u->proto_id].speed > 0;
                break;
            default:
                break;
            }
        }
        switch (cr.pod_outcome) {
        case SMAC_POD_ARTIFACT: got_artifact = 1; break;
        case SMAC_POD_OGRE: got_ogre1 = 1; ogre_seed = seed; break;
        case SMAC_POD_TOWER: got_tower = 1; break;
        case SMAC_POD_UNIT: got_land_unit = 1; break;
        case SMAC_POD_WORMS: got_land_worms = 1; break;
        default: continue;
        }
        CHECK(count_alive(&w) > before_units && found);
    }
    CHECK(got_artifact && got_ogre1 && got_tower && got_land_unit && got_land_worms);

    const int ogre_turns[] = {45, 85};
    const int ogre_protos[] = {PROTO_OGRE2, PROTO_OGRE3};
    for (size_t tier = 0; tier < COUNT(ogre_turns); ++tier) {
        reset_land_pod(&w, scout_id, ship_id);
        w.turn = ogre_turns[tier];
        smac_rng_seed(&w.rng, ogre_seed);
        smac_combat_result cr = {0};
        CHECK(smac_world_move_unit(&w, scout_id, SMAC_DIR_E, &cr) == 0);
        CHECK(cr.pod_outcome == SMAC_POD_OGRE);
        int found = 0;
        for (size_t i = 0; i < w.unit_count; ++i) {
            const smac_sim_unit *u = &w.units[i];
            found |= u->alive && u->faction_id == 1 && u->proto_id == ogre_protos[tier];
        }
        CHECK(found);
    }

    int got_sea_unit = 0, got_sea_worms = 0;
    for (uint64_t seed = 1; seed <= 256; ++seed) {
        clear_pod_units(&w, scout_id, ship_id);
        smac_world_tile_at(&w, 14, 8)->items = SMAC_ITEM_SUPPLY_POD;
        place_unit(&w, ship_id, 12, 8);
        w.turn = 1;
        smac_rng_seed(&w.rng, seed);
        smac_combat_result cr = {0};
        CHECK(smac_world_move_unit(&w, ship_id, SMAC_DIR_E, &cr) == 0);
        CHECK(cr.pod_outcome != SMAC_POD_ARTIFACT && cr.pod_outcome != SMAC_POD_OGRE &&
              cr.pod_outcome != SMAC_POD_TOWER);
        int found = 0;
        for (size_t i = 0; i < w.unit_count; ++i) {
            const smac_sim_unit *u = &w.units[i];
            if (!u->alive)
                continue;
            if (cr.pod_outcome == SMAC_POD_UNIT)
                found |= u->faction_id == 1 && u->proto_id == PROTO_POD_SEA;
            if (cr.pod_outcome == SMAC_POD_WORMS)
                found |= u->faction_id == 0 && w.protos[u->proto_id].triad == 1 &&
                         w.protos[u->proto_id].is_psi_weapon && w.protos[u->proto_id].speed > 0;
        }
        if (cr.pod_outcome == SMAC_POD_UNIT) {
            CHECK(found);
            got_sea_unit = 1;
        } else if (cr.pod_outcome == SMAC_POD_WORMS) {
            CHECK(found);
            got_sea_worms = 1;
        }
    }
    CHECK(got_sea_unit && got_sea_worms);

    clear_pod_units(&w, scout_id, ship_id);
    check_round_trip(&w);
    smac_world_free(&w);
}

static void test_owner_expansion_world(void)
{
    const char *dir = getenv("SMAC_OWNER_DIR");
    if (!dir || !*dir)
        return;

    smac_vfs *vfs = smac_vfs_open(dir, NULL);
    CHECK(vfs);
    const char *path = path_for_hash(vfs, UINT64_C(0x1685918632c7e40f));
    CHECK(path);
    smac_rules r = {0};
    CHECK(smac_rules_load(vfs, path, &r) == 0);
    CHECK(r.is_expansion == 1);

    smac_world_gen_opts opts = {
        .world_size_idx = 4, .ocean_level = 1, .erosion_level = 1,
        .cloud_cover = 1, .native_life = 1, .difficulty = 2,
        .game_rules = SMAC_RULE_DEFAULT_VICTORY,
    };
    uint64_t seed = UINT64_C(0x2468ace013579bdf);
    smac_map map = {0};
    smac_world w = {0};
    CHECK(smac_map_generate(&r, &opts, seed, &map) == 0);
    CHECK(smac_world_init_from_map(&w, &r, &map, seed, 0) == 0);

    unsigned heavy_count = 0, reactor_mask = 0;
    int defense = 0, transport = 0, artillery = 0, submarine = 0, air = 0;
    for (size_t i = 0; i < r.unit_count && i < w.proto_count; ++i) {
        if (r.units[i].icon == 6) {
            unsigned reactor = w.protos[i].reactor_id;
            CHECK(reactor < 3);
            reactor_mask |= 1u << reactor;
            ++heavy_count;
        }
        if (!w.protos[i].is_psi_weapon)
            continue;
        defense |= r.units[i].icon == 1 && w.protos[i].speed == 0;
        transport |= w.protos[i].triad == 1 && w.protos[i].plan == 7 &&
                     w.protos[i].carry_capacity == 4;
        artillery |= r.units[i].icon == 5 &&
                     (w.protos[i].ability_flags & SMAC_ABIL_HEAVY_ARTILLERY);
        submarine |= r.units[i].icon == 4 && w.protos[i].triad == 1 &&
                     (w.protos[i].ability_flags & SMAC_ABIL_SUBMARINE);
        air |= w.protos[i].triad == 2 &&
               (w.protos[i].ability_flags & SMAC_ABIL_AIR_SUPERIORITY);
    }
    CHECK(heavy_count == 3 && reactor_mask == 7);
    CHECK(defense && transport && artillery && submarine && air);

    CHECK(w.landmark_count == 16);
    uint32_t mask = 0;
    for (size_t i = 0; i < map.tile_count; ++i)
        mask |= w.tiles[i].landmarks;
    CHECK(mask == SMAC_LM_EXPANSION_MASK);

    smac_sim_tile *tile = smac_world_tile_at(&w, w.landmarks[12].x, w.landmarks[12].y);
    CHECK(tile && (tile->items & SMAC_ITEM_BOREHOLE));
    smac_tile_yield base = {0}, actual = {0};
    CHECK(smac_world_tile_yield(&w, w.landmarks[12].x, w.landmarks[12].y,
                               1, &actual) == 0);
    CHECK(actual.nutrients == 0 && actual.minerals == 2 && actual.energy == 2);
    uint64_t saved_tech_mask[2] = {
        w.factions[1].tech_mask[0], w.factions[1].tech_mask[1]
    };
    uint32_t saved_tech_count = w.factions[1].tech_count;
    int32_t mineral_tech = smac_sim_rule_tech_idx(w.rules, 54);
    int32_t energy_tech = smac_sim_rule_tech_idx(w.rules, 55);
    CHECK(mineral_tech >= 0 && mineral_tech < 128);
    CHECK(energy_tech >= 0 && energy_tech < 128);
    if (mineral_tech >= 0 && mineral_tech < 128)
        w.factions[1].tech_mask[(unsigned)mineral_tech / 64] |=
            UINT64_C(1) << ((unsigned)mineral_tech % 64);
    if (energy_tech >= 0 && energy_tech < 128)
        w.factions[1].tech_mask[(unsigned)energy_tech / 64] |=
            UINT64_C(1) << ((unsigned)energy_tech % 64);
    w.factions[1].tech_count = 0;
    for (unsigned i = 0; i < 2; ++i) {
        uint64_t bits = w.factions[1].tech_mask[i];
        while (bits) {
            bits &= bits - 1;
            ++w.factions[1].tech_count;
        }
    }
    CHECK(smac_world_tile_yield(&w, w.landmarks[12].x, w.landmarks[12].y,
                               1, &actual) == 0);
    CHECK(actual.nutrients == 0 && actual.minerals == 6 && actual.energy == 6);
    w.factions[1].tech_mask[0] = saved_tech_mask[0];
    w.factions[1].tech_mask[1] = saved_tech_mask[1];
    w.factions[1].tech_count = saved_tech_count;

    tile = smac_world_tile_at(&w, w.landmarks[14].x, w.landmarks[14].y);
    CHECK(tile && (tile->items & SMAC_ITEM_SUPPLY_POD));
    tile = smac_world_tile_at(&w, w.landmarks[15].x, w.landmarks[15].y);
    CHECK(tile && tile->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX);
    uint16_t landmarks = tile->landmarks;
    tile->landmarks = 0;
    CHECK(smac_world_tile_yield(&w, w.landmarks[15].x, w.landmarks[15].y,
                               1, &base) == 0);
    tile->landmarks = landmarks;
    CHECK(smac_world_tile_yield(&w, w.landmarks[15].x, w.landmarks[15].y,
                               1, &actual) == 0);
    CHECK(actual.minerals == base.minerals + 1);
    smac_world_free(&w);
    smac_map_free(&map);

    opts.world_size_idx = 2;
    seed = UINT64_C(0x13579bdf2468ace0);
    map = (smac_map){0};
    CHECK(smac_map_generate(&r, &opts, seed, &map) == 0);
    smac_world run1 = {0}, run2 = {0};
    smac_world *runs[] = {&run1, &run2};
    for (size_t n = 0; n < COUNT(runs); ++n) {
        smac_world *run = runs[n];
        CHECK(smac_world_init_from_map(run, &r, &map, seed, 0) == 0);
        for (int round = 0; round < 5; ++round) {
            uint32_t t0 = run->turn;
            for (int i = 0; i < 7 && run->turn == t0; ++i) {
                CHECK(smac_world_ai_take_turn(run, NULL) == 0);
                CHECK(smac_world_end_turn(run) == 0);
            }
            CHECK(smac_world_ai_run_native_turn(run, NULL) == 0);
        }
    }
    uint64_t digest = smac_world_hash(&run1);
    CHECK(run1.turn == 6 && digest == smac_world_hash(&run2));
    check_round_trip(&run1);
    printf("L4_EXP_WORLD_DIGEST=%016" PRIx64 "\n", digest);
    smac_world_free(&run1);
    smac_world_free(&run2);
    smac_map_free(&map);
    smac_rules_free(&r);
    smac_vfs_close(vfs);
}

int main(void)
{
    test_expansion_landmarks();
    test_battle_ogres();
    test_expansion_native_units();
    test_expansion_pods();
    test_owner_expansion_world();
    return 0;
}
