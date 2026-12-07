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
#define REJECT(w, e) do { \
    unsigned char snapshot[sizeof(w)]; memcpy(snapshot, &(w), sizeof(w)); \
    uint64_t before = smac_world_hash(&(w)); CHECK((e) != 0); \
    CHECK(!memcmp(snapshot, &(w), sizeof(w)) && smac_world_hash(&(w)) == before); \
} while (0)
enum { SIDE = 32, TILES = SIDE * SIDE / 2 };
#define NONE SMAC_PREQ_NONE
static const smac_rule_row rows[70] = {
    [0]={1,{1},.values={3}}, [1]={1,{1},.values={2}}, [5]={1,{1},.values={10}}, [6]={1,{1},.values={10}},
    [7]={1,{1},.values={100}}, [9]={1,{1},.values={-1}}, [12]={1,{1},.values={7}}, [13]={1,{1},.values={14}},
    [17]={2,{1,1},.values={3,2}}, [20]={1,{1},.values={10}}, [21]={1,{1},.values={25}}, [29]={1,{1},.values={25}}, [41]={1,{1},.values={10}},
    [45]={1,{1},.values={20}}, [52]={1,{1},.raw={"T3"}}, [57]={1,{1},.raw={"T4"}}, [59]={1,{1},.values={1}}, [61]={1,{1},.values={1}}, [69]={1,{1},.values={1}},
};
static smac_resource_info resources[9] = {
    {"Water",1,0,0,0}, {"Base",2,1,1,0}, {"Bonus",2,2,2,0}, {"Forest",1,2,1,0}, {"Depot",1,1,1,0},
    {"SpareA",0,0,0,0}, {"SpareB",0,0,0,0}, {"Cache",2,2,2,0}, {"Vent",0,6,6,0},
};
static smac_chassis chassis[3] = {
    {"Foot",.triad=0,.speed=1,.preq_idx=NONE}, {"Hull",.triad=1,.speed=2,.cargo=2,.preq_idx=NONE}, {"Rocket",.triad=2,.speed=8,.missile=1,.preq_idx=NONE},
};
static smac_reactor reactors[1] = {{"Core",.power=1,.preq_idx=NONE}};
static smac_weapon weapons[8] = {
    {"Colony",.mode=8,.cost=1,.preq_idx=NONE}, {"Former",.mode=9,.cost=1,.preq_idx=NONE},
    {"Transport",.mode=7,.cost=1,.preq_idx=NONE}, {"Hand",.offense=1,.cost=1,.preq_idx=NONE},
    {"Heavy",.offense=10,.cost=2,.preq_idx=NONE}, {"Psi",.offense=-1,.cost=2,.preq_idx=NONE},
    {"Probe",.mode=11,.cost=1,.preq_idx=NONE}, {"Buster",.offense=99,.cost=4,.preq_idx=NONE},
};
static smac_defense defenses[2] = {
    {"Scout",.defense=1,.cost=1,.preq_idx=NONE}, {"Psi",.defense=-1,.cost=2,.preq_idx=NONE},
};
static smac_ability abilities[27] = {
    [0]={"Super Former",.cost=1,.preq_idx=NONE,.flags=0x0017u}, [1]={"Deep Radar",.cost=1,.preq_idx=NONE,.flags=0x043Fu},
    [19]={"Heavy Transport",.cost=1,.preq_idx=2,.flags=0x0127u},
    [26]={"Marine",.cost=1,.preq_idx=2,.flags=0x004Au},
};
static smac_unit_proto units[8] = {
    {"Colony","Foot","Colony","Scout",.plan=8,.cost=4,.preq_idx=NONE}, {"Former","Foot","Former","Scout",.plan=9,.cost=2,.preq_idx=NONE},
    {"Scout","Foot","Hand","Scout",.cost=2,.preq_idx=NONE}, {"PsiUnit","Foot","Psi","Psi",.preq_idx=SMAC_PREQ_DISABLE},
    {"HeavyUnit","Foot","Heavy","Scout",.icon=6,.preq_idx=SMAC_PREQ_DISABLE},
    {"FoilShip","Hull","Transport","Scout",.plan=7,.carry=2,.preq_idx=NONE},
    {"ProbeUnit","Foot","Probe","Scout",.plan=11,.preq_idx=NONE}, {"BusterUnit","Rocket","Buster","Scout",.plan=5,.preq_idx=NONE},
};
static const smac_facility facilities[55] = {
    [0]={"Headquarters",.cost=5,.preq_idx=NONE}, [1]={"RecHall",.preq_idx=NONE},
    [2]={"BankHall",.preq_idx=NONE}, [3]={"NodeHall",.preq_idx=NONE}, [4]={"BioHall",.preq_idx=NONE},
    [50]={"WonderOne",.preq_idx=NONE,.is_project=1}, [51]={"WonderTwo",.preq_idx=NONE,.is_project=1},
};
#define OP(name, time) {name,.preq_idx=NONE,.sea_preq_idx=NONE,.turns=time}
static smac_terrain_order terrain[19] = {
    OP("Op0",2), OP("Op1",0), OP("Op2",2), OP("Op3",2), OP("Op4",0), OP("Op5",0), OP("Op6",0),
    OP("Op7",0), OP("Op8",0), OP("Op9",0), OP("Op10",0), OP("Op11",0), OP("Op12",0),
    OP("Op13",0), OP("Op14",0), OP("Op15",0), OP("Op16",0), OP("Op17",0), OP("Op18",0),
};
static smac_citizen citizens[2] = {
    {"Worker",.preq_idx=NONE,.obsolete_idx=NONE}, {"Helper",.preq_idx=NONE,.obsolete_idx=NONE,.psych=2,.is_specialist=1},
};
#define TECH(id) {id,id,.preq1_idx=NONE,.preq2_idx=NONE}
static smac_tech techs[8] = {TECH("T0"), TECH("T1"), TECH("T2"), TECH("T3"), TECH("T4"), TECH("T5"), TECH("PrPsych"), TECH("FldMod")};
static const smac_proposal proposals[SMAC_PROPOSAL_COUNT] = {
    {.preq_idx=NONE}, {.preq_idx=NONE}, {.preq_idx=NONE}, {.preq_idx=NONE}, {.preq_idx=NONE}, {.preq_idx=NONE}, {.preq_idx=NONE}, {.preq_idx=NONE}, {.preq_idx=NONE}, {.preq_idx=NONE},
};
static const smac_socio_model socio_models[16] = {0};
static void init_exp_rules(smac_rules *r, smac_faction *facs, size_t nfacs,
                           smac_socio_model out_models[16], smac_facility out_facs[55],
                           smac_rule_row out_rows[70], smac_proposal out_props[SMAC_PROPOSAL_COUNT])
{
    memcpy(out_models, socio_models, sizeof socio_models); memcpy(out_facs, facilities, sizeof facilities);
    memcpy(out_rows, rows, sizeof rows); memcpy(out_props, proposals, sizeof proposals);
    for (size_t i = 0; i < COUNT(facilities); ++i)
        if (!out_facs[i].name[0]) out_facs[i].preq_idx = SMAC_PREQ_DISABLE;
    for (size_t i = 0; i < COUNT(socio_models); ++i)
        out_models[i] = (smac_socio_model){"Model",.category_idx=(int32_t)(i/4),.slot_idx=(int32_t)(i%4),.preq_idx=NONE};
    *r = (smac_rules){
        .is_expansion=1,.rules=out_rows,.rule_count=COUNT(rows),.resources=resources,.resource_count=COUNT(resources),
        .chassis=chassis,.chassis_count=COUNT(chassis),.reactors=reactors,.reactor_count=COUNT(reactors),
        .weapons=weapons,.weapon_count=COUNT(weapons),.defenses=defenses,.defense_count=COUNT(defenses),
        .abilities=abilities,.ability_count=COUNT(abilities),.units=units,.unit_count=COUNT(units),
        .facilities=out_facs,.facility_count=COUNT(facilities),.terrain=terrain,.terrain_count=COUNT(terrain),
        .citizens=citizens,.citizen_count=COUNT(citizens),.techs=techs,.tech_count=COUNT(techs),
        .proposals=out_props,.proposal_count=COUNT(proposals),.socio_models=out_models,.socio_model_count=COUNT(socio_models),
        .factions=facs,.faction_count=nfacs,
    };
}
static void init_mixed_world(smac_world *w, const smac_rules *r, uint8_t human_mask)
{
    smac_map_tile tiles[TILES] = {0};
    for (size_t y = 0; y < SIDE; ++y)
        for (size_t x = 0; x < SIDE/2; ++x)
            tiles[y*(SIDE/2)+x].raw[0] = (uint8_t)((y < SIDE/2 ? (y % 4 == 0 ? 2 : 1) : 3) << 5);
    smac_map map = {.axis_x=SIDE,.axis_y=SIDE,.tiles=tiles,.tile_count=COUNT(tiles)};
    CHECK(smac_world_init_from_map(w, r, &map, 1, human_mask) == 0);
}
static uint32_t find_fac_unit(const smac_world *w, uint8_t fac, uint8_t plan)
{
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (u->alive && u->faction_id == fac && w->protos[u->proto_id].plan == plan) return u->id;
    }
    CHECK(0); return 0;
}
static uint32_t find_fac_combat_unit(const smac_world *w, uint8_t fac)
{
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        const smac_sim_proto *p = &w->protos[u->proto_id];
        if (u->alive && u->faction_id == fac && (p->offense > 0 || p->is_psi_weapon)) return u->id;
    }
    CHECK(0); return 0;
}
static void set_active_faction(smac_world *w, uint8_t fac)
{
    w->active_faction = fac;
    smac_sim_sync_active_seat(w);
}

static void check_round_trip(const smac_world *w)
{
    smac_world copy = {0}; uint8_t *buf = NULL; size_t len = 0;
    _Static_assert(SMAC_SIM_NATIVE_VERSION == 10, "expected native save version 10");
    CHECK(smac_world_save_native(w, &buf, &len) == 0);
    CHECK(smac_world_load_native(buf, len, w->rules, &copy) == 0);
    CHECK(smac_world_hash(w) == smac_world_hash(&copy));
    smac_world_free(&copy); free(buf);
}
static void test_techsteal_techshare_wormpolice_revolt(void)
{
    smac_world w = {0};
    smac_rules r;
    smac_faction facs[4] = {
        {.file_stem="F1",.mods={{"TECHSTEAL","0"},{"TECH","T0"}},.mod_count=2},
        {.file_stem="F2",.mods={{"TECH","T0"},{"TECH","T1"}},.mod_count=2},
        {.file_stem="F3",.mods={{"TECH","T0"}},.mod_count=1},
        {.file_stem="F4"},
    };
    smac_socio_model models[16];
    smac_facility out_facs[55];
    smac_rule_row out_rows[70];
    smac_proposal props[SMAC_PROPOSAL_COUNT];
    uint32_t scout1, scout3;
    init_exp_rules(&r, facs, 3, models, out_facs, out_rows, props);
    out_rows[59].values[0] = 0;
    init_mixed_world(&w, &r, 0x0e);
    CHECK(!smac_sim_add_base(&w, 2, 6, 20, "Base A", 2, NULL));
    CHECK(!smac_sim_add_base(&w, 2, 14, 20, "Base B", 2, NULL));
    CHECK(!smac_sim_add_unit(&w, 1, 2, 4, 20, -1, &scout1));
    CHECK(!smac_sim_add_unit(&w, 3, 2, 12, 20, -1, &scout3));
    CHECK(!smac_world_move_unit(&w, scout1, SMAC_DIR_E, NULL) && w.bases[0].faction_id == 1);
    CHECK(smac_sim_faction_has_tech(&w, 1, 1));
    set_active_faction(&w, 3);
    CHECK(!smac_world_move_unit(&w, scout3, SMAC_DIR_E, NULL) && w.bases[1].faction_id == 3);
    CHECK(!smac_sim_faction_has_tech(&w, 3, 1));
    smac_world_free(&w);

    facs[0] = (smac_faction){.file_stem="F1",.mods={{"TECHSHARE","3"},{"WORMPOLICE","0"}},.mod_count=2};
    facs[1].mod_count = facs[2].mod_count = 0;
    r.faction_count = 4;
    init_mixed_world(&w, &r, 0x02);
    for (uint8_t f = 2; f <= 4; ++f) smac_sim_grant_tech(&w, f, 5);
    CHECK(!smac_sim_faction_has_tech(&w, 1, 5));
    for (uint8_t f = 2; f <= 3; ++f)
        w.factions[1].diplo_flags[f] = w.factions[f].diplo_flags[1] =
            SMAC_DIPLO_COMMLINK | SMAC_DIPLO_INFILTRATED;
    smac_sim_sync_tech_share(&w, 1);
    CHECK(!smac_sim_faction_has_tech(&w, 1, 5));
    uint32_t probe;
    size_t pi;
    CHECK(!smac_sim_add_base(&w, 4, 20, 20, "Base C", 1, NULL));
    CHECK(!smac_sim_add_unit(&w, 1, 6, 18, 20, -1, &probe));
    CHECK(!smac_sim_find_unit_index(&w, probe, &pi));
    w.units[pi].morale = 6;
    const smac_probe_order order = {.mission=SMAC_PROBE_INFILTRATE,.target_x=20,.target_y=20};
    for (int i = 0; i < 8 && !smac_world_has_infiltration(&w, 1, 4); ++i) {
        w.units[pi].moves_thirds = w.units[pi].max_moves_thirds;
        CHECK(!smac_world_probe_action(&w, probe, &order, NULL));
    }
    CHECK(smac_world_has_infiltration(&w, 1, 4));
    CHECK(smac_sim_faction_has_tech(&w, 1, 5));
    size_t b1 = w.base_count, b2 = b1 + 1;
    CHECK(!smac_sim_add_base(&w, 1, 4, 24, "Base D", 4, NULL));
    CHECK(!smac_sim_add_base(&w, 2, 14, 24, "Base E", 4, NULL));
    for (uint8_t f = 1; f <= 2; ++f) {
        size_t bi = b1 + f - 1;
        w.factions[f].difficulty = 5;
        w.factions[f].alloc_psych = 0;
        w.bases[bi].specialist_count = 0;
        w.bases[bi].worked_mask = 1;
        CHECK(!smac_sim_add_unit(&w, f, 3, w.bases[bi].x, 24, -1, NULL));
        smac_sim_recalc_base(&w, bi);
    }
    CHECK(w.bases[b1].drones == 1 && w.bases[b2].drones == 2);
    smac_world_free(&w);

    r.faction_count = 3;
    facs[0].mod_count = 0;
    facs[1] = (smac_faction){.file_stem="F2",.mods={{"REVOLT","75"}},.mod_count=1};
    for (int immune = 0; immune <= 1; ++immune) {
        if (immune) facs[0] = (smac_faction){.file_stem="F1",.mods={{"MINDCONTROL","0"}},.mod_count=1};
        init_mixed_world(&w, &r, 0);
        size_t hq = w.base_count, b_riot = hq + 1;
        CHECK(!smac_sim_add_base(&w, 1, 4, 20, "Base F", 8, NULL));
        CHECK(!smac_sim_add_base(&w, 1, 12, 20, "Base G", 8, NULL));
        CHECK(!smac_sim_add_base(&w, 2, 28, 28, "Base H", 1, NULL));
        CHECK(!smac_sim_add_base(&w, 3, 8, 24, "Base I", 1, NULL));
        for (uint8_t f = 1; f <= 3; ++f) {
            w.factions[f].difficulty = 5;
            w.factions[f].alloc_psych = 0;
        }
        w.bases[b_riot].worked_mask = 1;
        w.bases[b_riot].specialist_count = 0;
        w.bases[hq].nutrients_stored = w.bases[b_riot].nutrients_stored = 500;
        smac_sim_recalc_base(&w, hq);
        smac_sim_recalc_base(&w, b_riot);
        for (int i = 0; i < (immune ? 30 : 50) * 3 && w.bases[b_riot].faction_id == 1; ++i) {
            CHECK(!smac_world_end_turn(&w));
            w.bases[hq].nutrients_stored = w.bases[b_riot].nutrients_stored = 500;
        }
        CHECK(w.bases[hq].faction_id == 1 && w.bases[b_riot].faction_id == (immune ? 1 : 2));
        smac_world_free(&w);
    }
}
static void test_aquatic_and_freeabil(void)
{
    smac_world w = {0};
    smac_rules r;
    smac_faction facs[2];
    facs[0] = (smac_faction){.file_stem="F1",.mods={{"AQUATIC","0"},{"FREEABIL","26"},{"TECH","T0"},{"FREEABIL","19"}},.mod_count=4};
    facs[1] = (smac_faction){.file_stem="F2",.mods={{"TECH","T0"}},.mod_count=1};
    smac_socio_model models[16];
    smac_facility out_facs[55];
    smac_rule_row out_rows[70];
    smac_proposal props[SMAC_PROPOSAL_COUNT];
    init_exp_rules(&r, facs, COUNT(facs), models, out_facs, out_rows, props);
    init_mixed_world(&w, &r, 0x06);

    uint32_t pod = find_fac_unit(&w, 1, 8);
    size_t pi;
    CHECK(!smac_sim_find_unit_index(&w, pod, &pi));
    CHECK(w.protos[w.units[pi].proto_id].triad == 1);
    CHECK(smac_world_tile_at_const(&w, w.units[pi].x, w.units[pi].y)->altitude_level == SMAC_MAP_SEA_LEVEL_MAX);
    int colony_proto = -1, foil_proto = -1, former_proto = -1;
    for (int i = 64; i < 128; ++i) {
        const smac_sim_proto *p = &w.protos[i];
        if (!p->active || p->triad != 1 || !(p->flags & SMAC_PROTO_FLAG_PROTOTYPED) ||
            p->preq_tech != SMAC_PREQ_NONE) continue;
        if (p->plan == 8) colony_proto = i;
        if (p->plan == 9) former_proto = i;
        if (p->plan == 6) foil_proto = i;
    }
    CHECK(colony_proto >= 0 && former_proto >= 0 && foil_proto >= 0);
    CHECK(!smac_world_found_base(&w, pod, "SeaBase", NULL));
    CHECK(smac_world_tile_at_const(&w, w.bases[0].x, w.bases[0].y)->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX);

    int sx = -1, sy = -1, dx = -1, dy = -1;
    for (int y = 0; y < SIDE / 2 && (sx < 0 || dx < 0); ++y) {
        for (int x = y % 2; x + 6 < SIDE; x += 2) {
            const smac_sim_tile *tile = smac_world_tile_at_const(&w, x, y);
            int shelf = tile->altitude_level == 2 && !tile->items;
            int deep = tile->altitude_level == 1;
            for (int offset = 2; deep && offset <= 6; offset += 2)
                deep = smac_world_tile_at_const(&w, x + offset, y)->altitude_level == 1;
            for (size_t i = 0; i < w.base_count; ++i) {
                int bx = w.bases[i].x, by = w.bases[i].y;
                if (bx == x && by == y) shelf = 0;
                if (abs(by - y) > 4) continue;
                for (int offset = 0; offset <= 6; offset += 2) {
                    int distance = abs(bx - x - offset);
                    if (distance <= 4 || distance >= SIDE - 4) deep = 0;
                }
            }
            for (size_t i = 0; i < w.unit_count; ++i) {
                const smac_sim_unit *u = &w.units[i];
                if (!u->alive || u->y != y) continue;
                if (u->x == x) shelf = 0;
                if (u->x >= x && u->x <= x + 6) deep = 0;
            }
            if (shelf && sx < 0) { sx = x; sy = y; }
            if (deep && dx < 0) { dx = x; dy = y; }
        }
    }
    smac_tile_yield y1, y2;
    CHECK(sx >= 0 && dx >= 0);
    CHECK(smac_world_tile_yield(&w, sx, sy, 1, &y1) == 0 &&
          smac_world_tile_yield(&w, sx, sy, 2, &y2) == 0 && y1.minerals == y2.minerals + 1);
    CHECK(smac_world_tile_yield(&w, dx, dy, 1, &y1) == 0 && y1.minerals == 0);

    uint32_t sf1, sf2;
    CHECK(!smac_sim_add_unit(&w, 1, former_proto, dx, dy, -1, &sf1));
    CHECK(!smac_sim_add_unit(&w, 2, former_proto, dx + 2, dy, -1, &sf2));
    const int slots[] = {0, 2, 3};
    set_active_faction(&w, 1);
    for (size_t i = 0; i < COUNT(slots); ++i) CHECK(!smac_world_can_terraform(&w, sf1, slots[i]));
    set_active_faction(&w, 2);
    for (size_t i = 0; i < COUNT(slots); ++i) CHECK(!smac_world_can_terraform(&w, sf2, slots[i]));
    smac_sim_grant_tech(&w, 1, 4);
    smac_sim_grant_tech(&w, 2, 4);
    for (size_t i = 0; i < COUNT(slots); ++i) CHECK(!smac_world_can_terraform(&w, sf2, slots[i]));
    set_active_faction(&w, 1);
    for (size_t i = 0; i < COUNT(slots); ++i) CHECK(smac_world_can_terraform(&w, sf1, slots[i]) == 1);
    CHECK(!smac_world_start_terraform(&w, sf1, 0));
    for (int i = 0; i < 4; ++i) CHECK(!smac_world_end_turn(&w));
    CHECK(smac_world_tile_at_const(&w, dx, dy)->items & SMAC_ITEM_FARM);

    uint32_t foil_u = find_fac_unit(&w, 1, 6);
    size_t fi;
    CHECK(!smac_sim_find_unit_index(&w, foil_u, &fi));
    CHECK(!(smac_sim_unit_abilities(&w, &w.units[fi]) & SMAC_ABIL_MARINE));
    uint32_t transport;
    size_t ti;
    CHECK(!smac_sim_add_unit(&w, 1, 5, dx, dy, -1, &transport));
    CHECK(!smac_sim_find_unit_index(&w, transport, &ti));
    CHECK(smac_sim_transport_capacity(&w, &w.units[ti]) == 2);
    smac_sim_grant_tech(&w, 1, 2);
    CHECK(smac_sim_transport_capacity(&w, &w.units[ti]) == 3);
    CHECK(smac_sim_unit_abilities(&w, &w.units[fi]) & SMAC_ABIL_MARINE);
    smac_proto_spec spec = {.chassis_id=1,.weapon_id=3,.armor_id=0,.reactor_id=0,
                            .ability_flags=SMAC_ABIL_DEEP_RADAR | SMAC_ABIL_MARINE};
    CHECK(smac_world_proto_legal(&w, 1, &spec));
    uint16_t both, radar, heavy;
    CHECK(!smac_world_design_proto(&w, 1, &spec, &both));
    spec.ability_flags = SMAC_ABIL_DEEP_RADAR;
    CHECK(!smac_world_design_proto(&w, 1, &spec, &radar));
    CHECK(w.protos[both].cost == w.protos[radar].cost);

    spec.weapon_id = 4;
    spec.ability_flags = 0;
    CHECK(!smac_world_design_proto(&w, 1, &spec, &heavy));
    uint32_t hfoil, defender;
    size_t di;
    smac_combat_result cr;
    CHECK(!smac_sim_add_unit(&w, 1, heavy, dx + 4, dy, -1, &hfoil));
    CHECK(!smac_sim_add_unit(&w, 2, 5, dx + 6, dy, -1, &defender));
    CHECK(!smac_sim_find_unit_index(&w, defender, &di));
    w.units[di].hp = 1;
    CHECK(!smac_world_attack_unit(&w, hfoil, SMAC_DIR_E, 0, &cr) && cr.attacker_won && cr.captured_unit == 1);
    spec.weapon_id = 2;
    uint16_t transport_proto;
    CHECK(!smac_world_design_proto(&w, 1, &spec, &transport_proto));
    CHECK(w.protos[transport_proto].carry_capacity == 2);
    smac_sim_unit designed_transport = w.units[ti];
    designed_transport.proto_id = transport_proto;
    CHECK(smac_sim_transport_capacity(&w, &designed_transport) == 3);
    designed_transport.faction_id = 2;
    CHECK(smac_sim_transport_capacity(&w, &designed_transport) == 2);
    check_round_trip(&w);
    smac_world_free(&w);
}
static void test_progenitor_rules(void)
{
    smac_world w = {0};
    smac_rules r;
    smac_faction facs[5] = {
        {.file_stem="H1"}, {.file_stem="H2"}, {.file_stem="H3"},
        {.file_stem="A1",.mods={{"ALIEN","0"},{"DEFENSE","125"}},.mod_count=2},
        {.file_stem="A2",.mods={{"ALIEN","0"},{"OFFENSE","125"}},.mod_count=2},
    };
    smac_socio_model models[16];
    smac_facility out_facs[55];
    smac_rule_row out_rows[70];
    smac_proposal props[SMAC_PROPOSAL_COUNT];
    init_exp_rules(&r, facs, COUNT(facs), models, out_facs, out_rows, props);
    init_mixed_world(&w, &r, 0x0e);

    for (uint8_t f = 4; f <= 5; ++f) {
        CHECK(smac_sim_faction_has_tech(&w, f, 6) && smac_sim_faction_has_tech(&w, f, 7));
        for (int y = 0; y < SIDE; ++y)
            for (int x = y % 2; x < SIDE; x += 2)
                CHECK(smac_world_tile_visible(&w, x, y, f));
        int pods = 0, icon_units = 0;
        for (size_t i = 0; i < w.unit_count; ++i) {
            const smac_sim_unit *u = &w.units[i];
            if (!u->alive || u->faction_id != f) continue;
            if (w.protos[u->proto_id].plan == 8) {
                ++pods;
                CHECK(smac_sim_unit_sight_radius(&w, u) == 1);
            }
            if (u->proto_id == 4) {
                ++icon_units;
                CHECK(units[u->proto_id].icon == 6 && smac_sim_unit_sight_radius(&w, u) == 2);
            }
        }
        CHECK(pods == 2 && icon_units == 1);
    }

    size_t b4_hq = w.base_count, bg = b4_hq + 1;
    CHECK(!smac_sim_add_base(&w, 4, 4, 20, "Base J", 1, NULL));
    CHECK(!smac_sim_add_base(&w, 4, 12, 20, "Base K", 4, NULL));
    w.bases[bg].worked_mask = 1;
    w.bases[bg].specialist_count = 0;
    smac_sim_recalc_base(&w, bg);
    int e0 = w.bases[bg].energy_net;
    const int slots[] = {1, 3, 4, 50, 51};
    const int bonus[] = {1, 1, 2, 2, 7};
    for (size_t i = 0; i < COUNT(slots); ++i) {
        w.bases[bg].facilities_mask[slots[i] / 64] |= UINT64_C(1) << (slots[i] % 64);
        smac_sim_recalc_base(&w, bg);
        CHECK(w.bases[bg].energy_net == e0 + bonus[i]);
    }
    check_round_trip(&w);

    size_t b1 = w.base_count, b2 = b1 + 1;
    CHECK(!smac_sim_add_base(&w, 1, 4, 24, "Base L", 1, NULL));
    CHECK(!smac_sim_add_base(&w, 2, 12, 24, "Base M", 1, NULL));
    CHECK(!smac_sim_add_base(&w, 3, 20, 24, "Base N", 1, NULL));
    w.factions[1].diplo_flags[2] = w.factions[2].diplo_flags[1] = SMAC_DIPLO_COMMLINK | SMAC_DIPLO_TREATY;
    w.factions[1].diplo_flags[4] = w.factions[4].diplo_flags[1] = SMAC_DIPLO_COMMLINK | SMAC_DIPLO_PACT;
    smac_sim_recalc_commerce_group(&w, 1);
    smac_sim_recalc_faction_bases(&w, 4);
    CHECK(smac_world_base_commerce(&w, w.bases[bg].id) == 0);
    int c1 = smac_world_base_commerce(&w, w.bases[b1].id);
    CHECK(c1 > 0);
    w.factions[1].diplo_flags[4] = w.factions[4].diplo_flags[1] = 0;
    smac_sim_recalc_commerce_group(&w, 1);
    smac_sim_recalc_faction_bases(&w, 4);
    CHECK(smac_world_base_commerce(&w, w.bases[b1].id) == c1);

    set_active_faction(&w, 4);
    smac_sim_establish_contact(&w, 4, 5);
    CHECK(smac_world_diplo_flags(&w, 4, 5) & SMAC_DIPLO_VENDETTA);
    const int offers[] = {SMAC_OFFER_TRUCE, SMAC_OFFER_TREATY, SMAC_OFFER_PACT, SMAC_OFFER_SURRENDER};
    for (size_t i = 0; i < COUNT(offers); ++i) {
        smac_diplo_offer off = {.from_faction=4,.to_faction=5,.kind=(uint8_t)offers[i],
                               .give_tech=-1,.want_tech=-1};
        REJECT(w, smac_world_propose_diplomacy(&w, &off, NULL, NULL));
    }

    int att2 = w.factions[2].attitude[1];
    smac_sim_record_atrocity(&w, 1, 4, 0);
    CHECK(w.factions[1].minor_atrocities == 0 && w.factions[1].sanctions_turns == 0 &&
          (smac_world_diplo_flags(&w, 1, 4) & SMAC_DIPLO_VENDETTA) &&
          w.factions[4].attitude[1] == -100 && w.factions[2].attitude[1] == att2);
    smac_sim_record_atrocity(&w, 1, 4, 1);
    CHECK(w.factions[1].major_atrocities == 1 && w.factions[1].council_expelled == 1 &&
          w.factions[1].sanctions_turns == 20 && (smac_world_diplo_flags(&w, 1, 2) & SMAC_DIPLO_VENDETTA));

    w.factions[2].diplo_flags[3] = w.factions[3].diplo_flags[2] = SMAC_DIPLO_COMMLINK | SMAC_DIPLO_TREATY;
    w.factions[2].diplo_flags[4] = w.factions[4].diplo_flags[2] = SMAC_DIPLO_COMMLINK | SMAC_DIPLO_PACT;
    w.bases[b2].pop_size = 40;
    smac_sim_adjust_workers(&w, b2);
    smac_sim_recalc_base(&w, b2);
    CHECK(smac_world_council_votes(&w, 4) == 0);
    CHECK(!smac_world_can_convene_council(&w, 4, SMAC_PROPOSAL_ELECT_GOVERNOR));
    set_active_faction(&w, 2);
    CHECK(!smac_world_can_convene_council(&w, 2, SMAC_PROPOSAL_SUPREME_LEADER));
    set_active_faction(&w, 4);
    CHECK(!smac_world_obliterate_base(&w, w.bases[bg].id));
    CHECK(!smac_world_obliterate_base(&w, w.bases[b4_hq].id));
    for (uint8_t f = 4; f <= 5; ++f) {
        for (size_t i = 0; i < w.unit_count; ++i)
            if (w.units[i].alive && w.units[i].faction_id == f)
                smac_sim_kill_unit(&w, &w.units[i]);
        smac_sim_check_eliminations(&w);
        if (f == 4) {
            CHECK(w.factions[4].eliminated && !w.factions[5].eliminated);
            set_active_faction(&w, 2);
            CHECK(!smac_world_can_convene_council(&w, 2, SMAC_PROPOSAL_SUPREME_LEADER));
        }
    }
    CHECK(w.factions[4].eliminated && w.factions[5].eliminated);
    set_active_faction(&w, 2);
    CHECK(!smac_world_convene_council(&w, SMAC_PROPOSAL_SUPREME_LEADER));
    CHECK(!smac_world_cast_council_vote(&w, 2));
    set_active_faction(&w, 3);
    CHECK(!smac_world_cast_council_vote(&w, 2));
    CHECK(w.victory_type == SMAC_VICTORY_DIPLOMATIC && w.victory_faction == 2);
    check_round_trip(&w);
    smac_world_free(&w);
}
static const char *path_for_hash(const smac_vfs *vfs, uint64_t wanted)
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

static void test_owner_expansion7_factions(void)
{
    const char *dir = getenv("SMAC_OWNER_DIR");
    if (!dir || !*dir) return;

    smac_vfs *vfs = smac_vfs_open(dir, NULL);
    CHECK(vfs);
    const char *path = path_for_hash(vfs, UINT64_C(0x1685918632c7e40f));
    smac_rules r = {0};
    CHECK(path && !smac_rules_load(vfs, path, &r));
    CHECK(r.is_expansion == 1 && r.faction_count == 14);
    const smac_world_gen_opts opts = {
        .world_size_idx=2, .ocean_level=1, .erosion_level=1, .cloud_cover=1,
        .native_life=1, .difficulty=2, .game_rules=SMAC_RULE_DEFAULT_VICTORY,
    };
    const uint64_t seed = UINT64_C(0x9876543210abcdef);
    smac_world w = {0};
    CHECK(!smac_world_init_generated(&w, &r, &opts, seed, 0));

    CHECK(smac_sim_faction_has_mod(&w, 1, "TECHSTEAL") && !smac_sim_faction_is_alien(&w, 1));
    CHECK(smac_sim_faction_is_aquatic(&w, 2) && smac_sim_faction_has_mod(&w, 2, "FREEABIL"));
    size_t pi;
    CHECK(!smac_sim_find_unit_index(&w, find_fac_unit(&w, 2, 8), &pi));
    const smac_sim_unit *pod = &w.units[pi];
    CHECK(w.protos[pod->proto_id].triad == 1);
    const smac_sim_tile *tile = smac_world_tile_at_const(&w, pod->x, pod->y);
    CHECK(tile && tile->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX);
    const int plans[] = {8, 9, 6};
    for (size_t j = 0; j < COUNT(plans); ++j) {
        size_t matches = 0;
        for (size_t i = 128; i < 192; ++i) {
            const smac_sim_proto *p = &w.protos[i];
            if (p->active && p->triad == 1 && (p->flags & SMAC_PROTO_FLAG_PROTOTYPED) &&
                p->plan == plans[j]) ++matches;
        }
        CHECK(matches == 1);
    }
    CHECK(smac_sim_faction_has_mod(&w, 3, "NODRONE") && smac_sim_faction_has_mod(&w, 3, "REVOLT"));
    CHECK(smac_sim_faction_has_mod(&w, 4, "TECHSHARE") && smac_sim_faction_has_mod(&w, 4, "PROBECOST"));
    (void)find_fac_unit(&w, 4, 11);
    CHECK(smac_sim_faction_has_mod(&w, 5, "WORMPOLICE"));
    size_t psi = 0;
    for (size_t i = 0; i < w.unit_count; ++i) {
        const smac_sim_unit *u = &w.units[i];
        if (u->alive && u->faction_id == 5 && w.protos[u->proto_id].is_psi_weapon == 1) ++psi;
    }
    CHECK(psi > 0);

    for (uint8_t f = 6; f <= 7; ++f) {
        CHECK(smac_sim_faction_is_alien(&w, f) && w.factions[f].tech_count == 5);
        for (int y = 0; y < 32; y += 7)
            for (int x = y % 2; x < 32; x += 10)
                CHECK(smac_world_tile_visible(&w, x, y, f));
        size_t pods = 0, icon_units = 0;
        for (size_t i = 0; i < w.unit_count; ++i) {
            const smac_sim_unit *u = &w.units[i];
            if (!u->alive || u->faction_id != f) continue;
            if (w.protos[u->proto_id].plan == 8) ++pods;
            if ((size_t)u->proto_id < r.unit_count && r.units[u->proto_id].icon == 6) ++icon_units;
        }
        CHECK(pods == 2 && icon_units == 1);
    }
    smac_sim_establish_contact(&w, 6, 7);
    CHECK(smac_world_diplo_flags(&w, 6, 7) & SMAC_DIPLO_VENDETTA);
    uint32_t pod6 = find_fac_unit(&w, 6, 8), bid6;
    size_t b6 = w.base_count;
    set_active_faction(&w, 6);
    CHECK(!smac_world_found_base(&w, pod6, NULL, &bid6));
    CHECK(w.bases[b6].id == bid6);
    w.bases[b6].worked_mask = 1;
    w.bases[b6].specialist_count = 0;
    smac_sim_recalc_base(&w, b6);
    int base_e = w.bases[b6].energy_net;
    CHECK((w.bases[b6].facilities_mask[0] & (UINT64_C(1) | (UINT64_C(1) << 2))) ==
          (UINT64_C(1) | (UINT64_C(1) << 2)));
    w.bases[b6].facilities_mask[0] |= UINT64_C(1) << 1;
    smac_sim_recalc_base(&w, b6);
    CHECK(w.bases[b6].energy_net == base_e + 1);
    smac_world_free(&w);

    smac_world run1 = {0}, run2 = {0};
    smac_world *runs[] = {&run1, &run2};
    for (size_t j = 0; j < COUNT(runs); ++j) {
        smac_world *run = runs[j];
        CHECK(!smac_world_init_generated(run, &r, &opts, seed, 0));
        for (unsigned round = 0; round < 5; ++round) {
            uint32_t t0 = run->turn;
            for (size_t i = 0; i < 7 && run->turn == t0; ++i) {
                CHECK(!smac_world_ai_take_turn(run, NULL));
                CHECK(!smac_world_end_turn(run));
            }
            CHECK(!smac_world_ai_run_native_turn(run, NULL));
        }
    }
    CHECK(run1.turn == 6 && run1.base_count >= 7 && smac_world_hash(&run1) == smac_world_hash(&run2));
    check_round_trip(&run1);
    printf("L4_EXP_FACTIONS_DIGEST=%016" PRIx64 "\n", smac_world_hash(&run1));
    smac_world_free(&run1);
    smac_world_free(&run2);
    smac_rules_free(&r);
    smac_vfs_close(vfs);
}

int main(void)
{
    (void)find_fac_combat_unit;
    test_techsteal_techshare_wormpolice_revolt();
    test_aquatic_and_freeabil();
    test_progenitor_rules();
    test_owner_expansion7_factions();
    return 0;
}
