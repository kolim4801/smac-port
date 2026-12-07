/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "sim/world.h"
#include "sim/internal.h"
#include "vfs/vfs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(e) do { if (!(e)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #e); exit(1); } } while (0)
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
enum { SIDE = 32, TILES = SIDE * SIDE / 2 };

static smac_rule_row rows[70] = {
    [0]={1,{1},{3}}, [1]={1,{1},{2}}, [5]={1,{1},{10}}, [6]={1,{1},{10}},
    [7]={1,{1},{100}}, [9]={1,{1},{-1}}, [12]={1,{1},{7}}, [13]={1,{1},{14}},
    [14]={1,{1},{50}}, [15]={1,{1},{50}}, [16]={1,{1},{50}}, [17]={2,{1,1},{3,2}},
    [20]={1,{1},{10}}, [21]={1,{1},{25}}, [29]={1,{1},{25}}, [41]={1,{1},{10}},
    [59]={1,{1},{1}}, [61]={1,{1},{1}}, [69]={1,{1},{1}},
};
static smac_resource_info resources[9] = {
    [0]={"Water",1,0,0,0}, [1]={"Base",2,1,1,0}, [2]={"Bonus",2,2,2,0},
    [3]={"Forest",1,2,1,0}, [4]={"Tanks",1,1,1,0}, [7]={"Mono",2,2,2,0}, [8]={"Bore",0,6,6,0},
};
#define NONE SMAC_PREQ_NONE
static smac_chassis chassis[3] = {
    {"Foot",.speed=1,.preq_idx=NONE}, {"Speeder",.speed=2,.preq_idx=NONE}, {"Hull",.speed=2,.triad=1,.preq_idx=NONE},
};
static smac_reactor reactors[1] = {{"Fission",.power=1,.preq_idx=NONE}};
static smac_weapon weapons[4] = {
    {"Tool",.mode=8,.cost=1,.preq_idx=NONE}, {"Hand",.offense=1,.cost=1,.preq_idx=NONE},
    {"Laser",.offense=2,.cost=2,.preq_idx=NONE}, {"Psi",.offense=-1,.cost=2,.preq_idx=NONE},
};
static smac_defense defenses[3] = {
    {"Scout",.defense=1,.cost=1,.preq_idx=NONE}, {"Synth",.defense=2,.cost=2,.preq_idx=NONE},
    {"Psi",.defense=-1,.cost=2,.preq_idx=NONE},
};
static smac_unit_proto units[5] = {
    {"Settler","Foot","Tool","Scout",.plan=8,.cost=4,.preq_idx=NONE},
    {"Former","Foot","Tool","Scout",.plan=9,.cost=2,.preq_idx=NONE},
    {"Scout","Foot","Hand","Scout",.cost=2,.preq_idx=NONE},
    {"PsiUnit","Foot","Psi","Psi",.preq_idx=SMAC_PREQ_DISABLE},
    {"LaserUnit","Foot","Laser","Scout",.cost=3,.preq_idx=NONE},
};
static const smac_facility facilities[55] = {
    [0]={"Headquarters",5,.preq_idx=NONE}, [1]={"Children's Creche",5,.preq_idx=NONE},
    [23]={"Hab Complex",8,.preq_idx=NONE}, [24]={"Habitation Dome",16,.preq_idx=NONE},
    [49]={"Planetary Datalinks",30,.preq_idx=NONE,.is_project=1},
    [51]={"Ascetic Virtues",30,.preq_idx=NONE,.is_project=1},
};
static smac_citizen citizens[2] = {
    {"Worker",.preq_idx=NONE,.obsolete_idx=NONE}, {"Doctor",.preq_idx=NONE,.obsolete_idx=NONE,.psych=2,.is_specialist=1},
};
static smac_tech techs[6] = {
    {"T0","T0",.preq1_idx=NONE,.preq2_idx=NONE}, {"T1","T1",.preq1_idx=NONE,.preq2_idx=NONE},
    {"T2","T2",.preq1_idx=NONE,.preq2_idx=NONE}, {"T3","T3",.preq1_idx=NONE,.preq2_idx=NONE},
    {"T4","T4",.preq1_idx=NONE,.preq2_idx=NONE}, {"T5","T5",.preq1_idx=NONE,.preq2_idx=NONE},
};
static const smac_socio_model models[16] = {
    {"Frontier",.deltas={0}}, {"Police State",.deltas={[SMAC_SOCIO_POLICE]=2,[SMAC_SOCIO_SUPPORT]=2,[SMAC_SOCIO_EFFIC]=-2}},
    {"Democratic",.deltas={[SMAC_SOCIO_EFFIC]=2,[SMAC_SOCIO_GROWTH]=2,[SMAC_SOCIO_SUPPORT]=-2}},
    {"Fundamentalist",.deltas={[SMAC_SOCIO_MORALE]=1,[SMAC_SOCIO_PROBE]=2,[SMAC_SOCIO_RESEARCH]=-2}},
    {"Simple",.deltas={0}}, {"Free Market",.deltas={[SMAC_SOCIO_ECONOMY]=2,[SMAC_SOCIO_PLANET]=-3,[SMAC_SOCIO_POLICE]=-5}},
    {"Planned",.deltas={[SMAC_SOCIO_GROWTH]=2,[SMAC_SOCIO_INDUSTRY]=1,[SMAC_SOCIO_EFFIC]=-2}},
    {"Green",.deltas={[SMAC_SOCIO_PLANET]=2,[SMAC_SOCIO_EFFIC]=2,[SMAC_SOCIO_GROWTH]=-2}},
    {"Survival",.deltas={0}}, {"Power",.deltas={[SMAC_SOCIO_MORALE]=2,[SMAC_SOCIO_SUPPORT]=2,[SMAC_SOCIO_INDUSTRY]=-2}},
    {"Knowledge",.deltas={[SMAC_SOCIO_RESEARCH]=2,[SMAC_SOCIO_EFFIC]=1,[SMAC_SOCIO_PROBE]=-2}},
    {"Wealth",.deltas={[SMAC_SOCIO_INDUSTRY]=1,[SMAC_SOCIO_ECONOMY]=1,[SMAC_SOCIO_MORALE]=-2}},
    {"None",.deltas={0}},
    {"Cybernetic",.deltas={[SMAC_SOCIO_EFFIC]=2,[SMAC_SOCIO_PLANET]=2,[SMAC_SOCIO_RESEARCH]=2,[SMAC_SOCIO_POLICE]=-3}},
    {"Eudaimonic",.deltas={[SMAC_SOCIO_GROWTH]=2,[SMAC_SOCIO_ECONOMY]=2,[SMAC_SOCIO_INDUSTRY]=2,[SMAC_SOCIO_MORALE]=-2}},
    {"Thought Control",.deltas={[SMAC_SOCIO_POLICE]=2,[SMAC_SOCIO_MORALE]=2,[SMAC_SOCIO_PROBE]=2,[SMAC_SOCIO_SUPPORT]=-3}},
};

static void make_rules(smac_rules *out, smac_faction *facs, size_t nfacs,
                       smac_socio_model out_models[16], smac_facility out_facs[55])
{
    memcpy(out_facs, facilities, sizeof facilities);
    for (size_t i = 0; i < COUNT(facilities); ++i)
        if (!out_facs[i].name[0]) out_facs[i].preq_idx = SMAC_PREQ_DISABLE;
    memcpy(out_models, models, sizeof models);
    for (size_t i = 0; i < COUNT(models); ++i) {
        out_models[i].category_idx = (int32_t)(i / 4);
        out_models[i].slot_idx = (int32_t)(i % 4);
        out_models[i].preq_idx = NONE;
    }
    *out = (smac_rules){
        .rules=rows,.rule_count=COUNT(rows), .resources=resources,.resource_count=COUNT(resources),
        .chassis=chassis,.chassis_count=COUNT(chassis), .reactors=reactors,.reactor_count=COUNT(reactors),
        .weapons=weapons,.weapon_count=COUNT(weapons), .defenses=defenses,.defense_count=COUNT(defenses),
        .units=units,.unit_count=COUNT(units), .facilities=out_facs,.facility_count=COUNT(facilities),
        .citizens=citizens,.citizen_count=COUNT(citizens), .techs=techs,.tech_count=COUNT(techs),
        .socio_models=out_models,.socio_model_count=COUNT(models), .factions=facs,.faction_count=nfacs,
    };
}

static void setup_world_n(smac_world *w, const smac_rules *rules, uint8_t human_mask)
{
    smac_map_tile tiles[TILES] = {0};
    for (size_t i = 0; i < COUNT(tiles); ++i) tiles[i].raw[0] = 3u << 5;
    smac_map map = {.axis_x=SIDE,.axis_y=SIDE,.tiles=tiles,.tile_count=COUNT(tiles)};
    CHECK(smac_world_init_from_map(w, rules, &map, 1, human_mask) == 0);
    for (uint8_t fac = 1; fac < SMAC_SIM_MAX_FACTIONS; ++fac) {
        if (!w->factions[fac].active) continue;
        w->factions[fac].difficulty = 0;
        w->factions[fac].alloc_psych = 0;
    }
}

static void setup_world(smac_world *w, const smac_rules *rules)
{
    setup_world_n(w, rules, 2);
}

static uint32_t find_unit(const smac_world *w, uint8_t fac, uint8_t plan)
{
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (u->alive && u->faction_id == fac && w->protos[u->proto_id].plan == plan) return u->id;
    }
    CHECK(0);
    return 0;
}

static void test_fungus_and_base_modifiers(void)
{
    smac_faction faction = {.file_stem="fixture",.mod_count=3,
        .mods={{"FUNGNUTRIENT","1"},{"FUNGMINERALS","2"},{"FUNGENERGY","1"}}};
    smac_rules rules;
    smac_socio_model out_models[16];
    smac_facility out_facs[55];
    smac_world w = {0};
    make_rules(&rules, &faction, 1, out_models, out_facs);
    setup_world(&w, &rules);

    smac_sim_tile *tile = smac_world_tile_at(&w, 0, 0);
    smac_sim_tile original = *tile;
    static const struct { uint32_t items; uint8_t altitude, fac, n, m, e; } yields[] = {
        {0,3,0,0,0,0}, {0,3,1,1,2,1}, {0,2,1,2,2,1},
        {SMAC_ITEM_BASE,3,1,2,1,1}, {SMAC_ITEM_MONOLITH,3,1,2,2,2}, {SMAC_ITEM_BOREHOLE,3,1,0,6,6},
    };
    for (size_t i = 0; i < COUNT(yields); ++i) {
        smac_tile_yield y;
        tile->items = SMAC_ITEM_FUNGUS | yields[i].items;
        tile->altitude_level = yields[i].altitude;
        CHECK(smac_world_tile_yield(&w, 0, 0, yields[i].fac, &y) == 0);
        CHECK(y.nutrients == yields[i].n && y.minerals == yields[i].m && y.energy == yields[i].e);
    }
    *tile = original;

    CHECK(smac_world_move_unit(&w, find_unit(&w, 1, 0), SMAC_DIR_E, NULL) == 0);
    CHECK(smac_world_found_base(&w, find_unit(&w, 1, 8), "Test Base", NULL) == 0);
    smac_sim_base *base = &w.bases[0];
    faction.mod_count = 1;
    faction.mods[0] = (smac_faction_mod){"DRONE","4"};
    const uint8_t drone_pops[] = {3,4,8}, drones[] = {0,1,2};
    for (size_t i = 0; i < COUNT(drone_pops); ++i) {
        base->pop_size = drone_pops[i];
        /* Reserve two zero-psych specialists at pop 8 to isolate faction drones. */
        base->specialist_count = base->pop_size == 8 ? 2 : 0;
        smac_sim_recalc_base(&w, 0);
        CHECK(base->drones == drones[i]);
    }
    faction.mods[1] = (smac_faction_mod){"NODRONE","2"};
    faction.mod_count = 2;
    smac_sim_recalc_base(&w, 0);
    CHECK(base->drones == 0);
    base->pop_size = 3;
    base->specialist_count = 0;
    smac_sim_recalc_base(&w, 0);
    CHECK(base->drones == 0);

    faction.mod_count = 1;
    faction.mods[0] = (smac_faction_mod){"TALENT","4"};
    const uint8_t talent_pops[] = {1,4,5}, talents[] = {1,1,2};
    for (size_t i = 0; i < COUNT(talent_pops); ++i) {
        base->pop_size = talent_pops[i];
        smac_sim_recalc_base(&w, 0);
        CHECK(base->talents == talents[i]);
    }
    int32_t labs = base->labs_out;
    faction.mods[1] = (smac_faction_mod){"RESEARCH","3"};
    faction.mod_count = 2;
    smac_sim_recalc_base(&w, 0);
    CHECK(base->labs_out == labs + 3);
    smac_world_free(&w);
}

static void test_social_immunity_robust_impunity_penalty(void)
{
    smac_faction faction = {.file_stem="fixture",.mod_count=1,.mods={{"IMMUNITY","EFFIC"}}};
    smac_rules rules;
    smac_socio_model out_models[16];
    smac_facility out_facs[55];
    smac_world w = {0};
    make_rules(&rules, &faction, 1, out_models, out_facs);
    setup_world(&w, &rules);

    uint8_t socio[SMAC_RULES_SOCIO_CATEGORIES] = {1, 2};
    CHECK(smac_world_preview_social(&w, 1, socio, SMAC_SOCIO_EFFIC) == 0);
    socio[1] = 3;
    CHECK(smac_world_preview_social(&w, 1, socio, SMAC_SOCIO_EFFIC) == 2);
    faction.mods[0] = (smac_faction_mod){"IMMUNITY","ENERGY"};
    out_models[11].deltas[SMAC_SOCIO_ECONOMY] = -2;
    socio[2] = 3;
    CHECK(smac_world_preview_social(&w, 1, socio, SMAC_SOCIO_ECONOMY) == 0);
    socio[2] = 0;

    faction.mods[0] = (smac_faction_mod){"ROBUST","EFFIC"};
    const int32_t effic[] = {-1, -2, 1};
    const uint8_t economy[] = {0, 2, 3};
    for (size_t i = 0; i < COUNT(effic); ++i) {
        socio[1] = economy[i];
        CHECK(smac_world_preview_social(&w, 1, socio, SMAC_SOCIO_EFFIC) == effic[i]);
    }
    faction.mods[0] = (smac_faction_mod){"IMPUNITY","Police State"};
    socio[1] = 2;
    CHECK(smac_world_preview_social(&w, 1, socio, SMAC_SOCIO_EFFIC) == -2);
    CHECK(smac_world_preview_social(&w, 1, socio, SMAC_SOCIO_POLICE) == 2);
    CHECK(smac_world_preview_social(&w, 1, socio, SMAC_SOCIO_GROWTH) == 2);
    CHECK(smac_world_preview_social(&w, 1, socio, SMAC_SOCIO_INDUSTRY) == 1);
    faction.mods[0] = (smac_faction_mod){"PENALTY","Police State"};
    socio[1] = 0;
    CHECK(smac_world_preview_social(&w, 1, socio, SMAC_SOCIO_EFFIC) == -4);
    CHECK(smac_world_preview_social(&w, 1, socio, SMAC_SOCIO_POLICE) == 2);
    faction.aversion = (smac_faction_pref){.model="Free Market"};
    CHECK(smac_world_socio_model_legal(&w, 1, 1, 1) == 0);
    CHECK(smac_world_socio_model_legal(&w, 1, 1, 2) == 1);
    smac_world_free(&w);
}

static void test_start_bonuses_pop_limits_and_economy_mods(void)
{
    smac_faction faction = {.file_stem="fixture",.mod_count=4,
        .mods={{"ENERGY","100"},{"TECH","T0"},{"TECH","1"},{"UNIT","1"}}};
    smac_rules rules;
    smac_rule_row out_rows[COUNT(rows)];
    smac_socio_model out_models[16];
    smac_facility out_facs[55];
    smac_world w = {0};
    make_rules(&rules, &faction, 1, out_models, out_facs);
    memcpy(out_rows, rows, sizeof rows);
    out_rows[7].values[0] = 1000; /* First tech costs 100 at neutral research. */
    rules.rules = out_rows;
    setup_world(&w, &rules);
    smac_sim_faction *f = &w.factions[1];
    CHECK(f->energy_credits == 110);
    CHECK(f->tech_count == 2 && smac_world_faction_has_tech(&w, 1, 0));
    size_t units_owned = 0;
    for (size_t i = 0; i < w.unit_count; ++i)
        if (w.units[i].alive && w.units[i].faction_id == 1) ++units_owned;
    CHECK(units_owned >= 3);
    CHECK(find_unit(&w, 1, 9) != 0);

    faction.mod_count = 1;
    faction.mods[0] = (smac_faction_mod){"TECHCOST","100"};
    setup_world(&w, &rules);
    CHECK(f->tech_count == 0 && smac_world_faction_social(&w, 1, SMAC_SOCIO_RESEARCH) == 0);
    f->research_accum = 110;
    CHECK(smac_world_end_turn(&w) == 0 && f->tech_count == 1);
    faction.mods[0] = (smac_faction_mod){"TECHCOST","125"};
    setup_world(&w, &rules);
    f->research_accum = 110;
    CHECK(smac_world_end_turn(&w) == 0 && f->tech_count == 0);
    f->research_accum = 125;
    CHECK(smac_world_end_turn(&w) == 0 && f->tech_count == 1);

    faction.mods[0] = (smac_faction_mod){"INTEREST","10"};
    f->energy_credits = 100;
    CHECK(smac_world_end_turn(&w) == 0 && f->energy_credits == 110);
    faction.mods[0] = (smac_faction_mod){"INTEREST","-10"};
    f->energy_credits = 100;
    CHECK(smac_world_end_turn(&w) == 0 && f->energy_credits == 90);

    CHECK(smac_world_move_unit(&w, find_unit(&w, 1, 0), SMAC_DIR_E, NULL) == 0);
    CHECK(smac_world_found_base(&w, find_unit(&w, 1, 8), "Test Base", NULL) == 0);
    smac_sim_base *base = &w.bases[0];
    CHECK(base->pop_size == 1);
    base->prod_is_facility = 1;
    base->prod_id = 23;
    base->minerals_stored = 0;
    const smac_faction_mod hurry[] = {{"HURRY","100"},{"HURRY","125"},{"HURRY","80"}};
    const int32_t prices[] = {180, 225, 144};
    for (size_t i = 0; i < COUNT(hurry); ++i) {
        int32_t cost;
        faction.mods[0] = hurry[i];
        CHECK(smac_world_hurry_cost(&w, base->id, &cost) == 0 && cost == prices[i]);
    }

    base->prod_is_facility = 0;
    base->prod_id = 2;
    faction.mod_count = 3;
    faction.mods[0] = (smac_faction_mod){"POPULATION","3"};
    faction.mods[1] = (smac_faction_mod){"SOCIAL","++GROWTH"};
    faction.mods[2] = (smac_faction_mod){"NODRONE","20"};
    f->socio[1] = 2;
    CHECK(smac_world_faction_social(&w, 1, SMAC_SOCIO_GROWTH) == 4);
    base->facilities_mask[0] |= UINT64_C(1) << 1;
    base->nutrients_stored = 1000;
    base->pop_size = 4;
    CHECK(smac_world_end_turn(&w) == 0 && base->pop_size == 4);
    base->facilities_mask[0] |= UINT64_C(1) << 23;
    base->pop_size = 10;
    CHECK(smac_world_end_turn(&w) == 0 && base->pop_size == 11);
    CHECK(smac_world_end_turn(&w) == 0 && base->pop_size == 11);
    faction.mods[0] = (smac_faction_mod){"POPULATION","-2"};
    base->facilities_mask[0] &= ~(UINT64_C(1) << 23);
    base->pop_size = 8;
    CHECK(smac_world_end_turn(&w) == 0 && base->pop_size == 9);
    CHECK(smac_world_end_turn(&w) == 0 && base->pop_size == 9);

    CHECK(smac_sim_add_base(&w, 1, (base->x + 4) % SIDE, base->y, "Second Base", 1, NULL) == 0);
    faction.mods[0] = (smac_faction_mod){"INTEREST","0"};
    f->alloc_econ = 0;
    f->alloc_labs = 100;
    for (size_t i = 0; i < w.base_count; ++i) w.bases[i].facilities_mask[0] = 0;
    f->energy_credits = 100;
    CHECK(smac_world_end_turn(&w) == 0 && f->energy_credits == 102);
    smac_world_free(&w);
}

static void test_combat_fanatic_and_sharetech(void)
{
    smac_faction facs[4] = {
        {.file_stem="FAC1",.mod_count=2,.mods={{"FANATIC","0"},{"RESEARCH","4"}}},
        {.file_stem="FAC2"},
        {.file_stem="FAC3",.mod_count=1,.mods={{"SHARETECH","2"}}},
        {.file_stem="FAC4",.mod_count=2,.mods={{"SHARETECH","2"},{"TECHSHARE","0"}}},
    };
    smac_rules rules;
    smac_socio_model out_models[16];
    smac_facility out_facs[55];
    smac_world w = {0};
    make_rules(&rules, facs, COUNT(facs), out_models, out_facs);
    setup_world_n(&w, &rules, 0);

    size_t scout;
    CHECK(smac_sim_find_unit_index(&w, find_unit(&w, 1, 0), &scout) == 0);
    int32_t x = w.units[scout].x, y = w.units[scout].y, dx, dy;
    w.year = 2105;
    CHECK(smac_sim_add_base(&w, 1, x, y, "Base 1", 1, NULL) == 0);
    CHECK(w.bases[0].labs_out > 0);
    CHECK(smac_world_end_turn(&w) == 0 && w.factions[1].research_accum == 0);
    for (unsigned fac = 2; fac <= 4; ++fac) CHECK(smac_world_end_turn(&w) == 0);
    CHECK(w.active_faction == 1);
    w.year = 2110;
    CHECK(smac_world_end_turn(&w) == 0 && w.factions[1].research_accum > 0);

    uint32_t att, def;
    size_t ai, di;
    smac_combat_result odds;
    CHECK(smac_world_step(&w, x, y, SMAC_DIR_E, &dx, &dy) == 0);
    CHECK(smac_sim_add_unit(&w, 1, 4, x, y, -1, &att) == 0);
    CHECK(smac_sim_add_unit(&w, 2, 2, dx, dy, -1, &def) == 0);
    CHECK(smac_sim_find_unit_index(&w, att, &ai) == 0);
    CHECK(smac_sim_find_unit_index(&w, def, &di) == 0);
    w.units[ai].morale = w.units[di].morale = 2;
    CHECK(smac_world_combat_odds(&w, att, dx, dy, 0, &odds) == 0);
    CHECK(odds.defender_id == def && odds.attacker_strength == 250);
    facs[0].mod_count = 0;
    CHECK(smac_world_combat_odds(&w, att, dx, dy, 0, &odds) == 0 && odds.attacker_strength == 200);
    w.protos[3].preq_tech = NONE;
    w.units[ai].proto_id = 3;
    CHECK(smac_world_combat_odds(&w, att, dx, dy, 0, &odds) == 0);
    CHECK(odds.attacker_strength == 300 && odds.defender_strength == 200);
    facs[0].mods[0] = facs[1].mods[0] = (smac_faction_mod){"PSI","25"};
    facs[0].mod_count = facs[1].mod_count = 1;
    CHECK(smac_world_combat_odds(&w, att, dx, dy, 0, &odds) == 0);
    CHECK(odds.attacker_strength == 375 && odds.defender_strength == 250);

    const smac_faction_mod morale[] = {{"SOCIAL","--MORALE"},{"MORALE","0"},{"MORALE","2"}};
    const uint8_t expected[] = {1, 2, 3, 4};
    for (size_t i = 0; i < COUNT(expected); ++i) {
        facs[0].mods[0] = morale[i == 3 ? 2 : 0];
        facs[0].mods[1] = morale[i == 0 || i == 3 ? 1 : i];
        facs[0].mod_count = i == 1 || i == 2 ? 2 : 1;
        smac_sim_unit u = {.alive=1,.faction_id=1,.proto_id=2,.morale=2};
        smac_sim_apply_base_morale(&w, &w.bases[0], &u);
        CHECK(u.morale == expected[i]);
    }

    smac_sim_grant_tech(&w, 1, 0);
    smac_sim_grant_tech(&w, 2, 0);
    CHECK(smac_world_faction_has_tech(&w, 3, 0) && !smac_world_faction_has_tech(&w, 4, 0));
    for (unsigned fac = 1; fac <= 2; ++fac)
        w.factions[4].diplo_flags[fac] |= SMAC_DIPLO_COMMLINK | SMAC_DIPLO_INFILTRATED;
    CHECK(smac_world_end_turn(&w) == 0 && smac_world_end_turn(&w) == 0 && w.active_faction == 4);
    CHECK(!smac_world_faction_has_tech(&w, 4, 0));
    CHECK(smac_world_end_turn(&w) == 0 && smac_world_faction_has_tech(&w, 4, 0));
    smac_world_free(&w);
}

static void test_ai_faction_interactions(void)
{
    smac_faction facs[7] = {
        {.file_stem="FAC1",.ai={1,1,0,2,0},.mod_count=1,.mods={{"IMMUNITY","EFFIC"}}},
        {.file_stem="FAC2",.ai={1,1,0,2,0}},
        {.file_stem="FAC3",.ai={1,1,0,2,0},.mod_count=2,.mods={{"FANATIC","0"},{"SOCIAL","++EFFIC"}}},
        {.file_stem="FAC4"}, {.file_stem="FAC5"}, {.file_stem="FAC6"}, {.file_stem="FAC7"},
    };
    smac_rules rules;
    smac_socio_model out_models[16];
    smac_facility out_facs[55];
    smac_world w = {0}, w1 = {0}, w2 = {0};
    make_rules(&rules, facs, COUNT(facs), out_models, out_facs);
    for (size_t i = 8; i < COUNT(out_models); ++i)
        if (i % 4) out_models[i].preq_idx = SMAC_PREQ_DISABLE;
    setup_world_n(&w, &rules, 0);
    for (uint8_t fac = 1; fac <= COUNT(facs); ++fac) w.factions[fac].energy_credits = 300;
    w.year = 2105;
    /* Politics scores: Police State 10 with immunity (4 without), Democratic 6. */
    CHECK(smac_world_ai_take_turn(&w, NULL) == 0);
    CHECK(w.factions[1].socio[0] == 1 && w.factions[1].socio[1] == 2);
    CHECK(smac_world_faction_social(&w, 1, SMAC_SOCIO_EFFIC) == 0);
    CHECK(smac_world_end_turn(&w) == 0 && w.active_faction == 2);
    CHECK(smac_world_ai_take_turn(&w, NULL) == 0);
    CHECK(w.factions[2].socio[0] == 2 && w.factions[2].socio[1] == 2);
    CHECK(smac_world_end_turn(&w) == 0 && w.active_faction == 3);
    CHECK(smac_world_ai_take_turn(&w, NULL) == 0);
    CHECK(w.factions[3].alloc_econ == 100 && w.factions[3].alloc_labs == 0);
    w.year = 2110;
    w.factions[3].energy_credits = 100;
    CHECK(smac_world_ai_take_turn(&w, NULL) == 0 && w.factions[3].alloc_labs > 0);

    facs[0].mods[facs[0].mod_count++] = (smac_faction_mod){"POPULATION","3"};
    facs[1].mods[facs[1].mod_count++] = (smac_faction_mod){"POPULATION","-2"};
    setup_world_n(&w, &rules, 0);
    for (uint8_t fac = 1; fac <= 2; ++fac) {
        size_t scout;
        CHECK(w.active_faction == fac);
        CHECK(smac_sim_find_unit_index(&w, find_unit(&w, fac, 0), &scout) == 0);
        int32_t x = w.units[scout].x, y = w.units[scout].y;
        uint32_t bid;
        CHECK(smac_sim_add_base(&w, fac, x, y, "Test Base", 4, &bid) == 0);
        /* Fill the governor's expansion quota so the cap can drive production. */
        for (unsigned i = 0; i < 2; ++i) CHECK(smac_sim_add_unit(&w, fac, 0, x, y, -1, NULL) == 0);
        CHECK(smac_world_set_base_prod(&w, bid, 0, 0) == 0);
        CHECK(smac_world_ai_govern_base(&w, bid, SMAC_GOV_PROD) == 0);
        const smac_sim_base *b = &w.bases[fac - 1];
        CHECK((b->prod_is_facility && b->prod_id == 23) == (fac == 1));
        CHECK(smac_world_end_turn(&w) == 0);
    }

    smac_world *worlds[] = {&w1, &w2};
    for (size_t i = 0; i < COUNT(worlds); ++i) {
        smac_world *run = worlds[i];
        setup_world_n(run, &rules, 0);
        for (uint8_t fac = 1; fac <= COUNT(facs); ++fac) run->factions[fac].energy_credits = 300;
        uint32_t end = run->turn + 10;
        while (run->turn < end) {
            CHECK(smac_world_ai_take_turn(run, NULL) == 0);
            CHECK(smac_world_end_turn(run) == 0);
        }
    }
    CHECK(smac_world_hash(&w1) == smac_world_hash(&w2));
    uint8_t *buf = NULL;
    size_t len = 0;
    CHECK(smac_world_save_native(&w1, &buf, &len) == 0);
    CHECK(smac_world_load_native(buf, len, &rules, &w) == 0);
    CHECK(smac_world_hash(&w1) == smac_world_hash(&w));
    free(buf);
    smac_world_free(&w);
    smac_world_free(&w1);
    smac_world_free(&w2);
}

static const char *path_for_hash(const smac_vfs *vfs, uint64_t want)
{
    for (size_t i = 0; i < smac_vfs_count(vfs); ++i) {
        const char *path = smac_vfs_entry_path(vfs, i);
        uint64_t hash = 14695981039346656037ULL;
        for (const unsigned char *p = (const unsigned char *)path; *p; ++p) {
            unsigned byte = *p;
            if (byte >= 'A' && byte <= 'Z') byte += 'a' - 'A';
            if (byte == '\\') byte = '/';
            hash ^= byte;
            hash *= 1099511628211ULL;
        }
        if (hash == want) return path;
    }
    return NULL;
}

static void test_owner_base7_factions(void)
{
    const char *dir = getenv("SMAC_OWNER_DIR");
    if (!dir || !*dir) return;
    smac_vfs *vfs = smac_vfs_open(dir, NULL);
    CHECK(vfs);
    const char *rpath = path_for_hash(vfs, UINT64_C(0xe1161c9015027a4d));
    const char *mpath = path_for_hash(vfs, UINT64_C(0xbe37d52f6712c58c));
    CHECK(rpath && mpath);
    smac_rules r = {0};
    smac_map map = {0};
    uint8_t *buf = NULL;
    size_t len = 0;
    CHECK(smac_rules_load(vfs, rpath, &r) == 0);
    CHECK(smac_vfs_read_file(vfs, mpath, SMAC_MAP_MAX_FILE_BYTES, &buf, &len) == 0);
    CHECK(smac_map_decode(buf, len, &map) == 0);
    free(buf);
    CHECK(r.faction_count == 7);
    smac_world w = {0};
    CHECK(smac_world_init_from_map(&w, &r, &map, 0x4242, 0) == 0);

    size_t b[8] = {0};
    uint32_t bid[8] = {0};
    int32_t x = 0, y = 0, dx = 0, dy = 0;
    smac_sim_tile *land = NULL, *adjacent = NULL;
    const uint32_t occupied = SMAC_ITEM_UNIT | SMAC_ITEM_BASE;
    const size_t width = w.axis_x / 2;
    for (size_t i = 0; i < w.tile_count && !adjacent; ++i) {
        land = &w.tiles[i];
        if (land->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX || (land->items & occupied)) continue;
        y = (int32_t)(i / width);
        x = (int32_t)(2 * (i % width)) + (y & 1);
        if (smac_world_step(&w, x, y, SMAC_DIR_E, &dx, &dy) != 0) continue;
        smac_sim_tile *tile = smac_world_tile_at(&w, dx, dy);
        if (tile && tile != land && tile->altitude_level > SMAC_MAP_SEA_LEVEL_MAX &&
            !(tile->items & occupied)) adjacent = tile;
    }
    CHECK(adjacent);
    smac_sim_tile saved = *land;
    smac_tile_yield y0, y1, y2;
    land->items = SMAC_ITEM_FUNGUS;
    CHECK(smac_world_tile_yield(&w, x, y, 0, &y0) == 0 && y0.nutrients == 0);
    CHECK(smac_world_tile_yield(&w, x, y, 1, &y1) == 0 && y1.nutrients == 2);
    CHECK(smac_world_tile_yield(&w, x, y, 2, &y2) == 0 && y2.nutrients == 0);
    *land = saved;
    CHECK(smac_world_faction_social(&w, 1, SMAC_SOCIO_PLANET) == 1);
    CHECK(smac_world_faction_social(&w, 1, SMAC_SOCIO_EFFIC) == 2);
    CHECK(smac_world_faction_social(&w, 1, SMAC_SOCIO_MORALE) == -1);
    CHECK(smac_world_faction_social(&w, 1, SMAC_SOCIO_POLICE) == -1);

    size_t proto = 0;
    for (; proto < w.proto_count; ++proto) {
        const smac_sim_proto *p = &w.protos[proto];
        if (p->active && p->triad == 0 && p->speed == 1 && p->offense == 1 &&
            p->defense == 1 && !p->ability_flags && !p->is_psi_weapon && !p->is_psi_armor) break;
    }
    CHECK(proto < w.proto_count);
    uint32_t att, def;
    size_t ai, di;
    land->altitude_level = adjacent->altitude_level = 4;
    land->rockiness = adjacent->rockiness = 0;
    land->items = adjacent->items = SMAC_ITEM_UNIT;
    CHECK(smac_sim_add_unit(&w, 6, (uint16_t)proto, x, y, -1, &att) == 0);
    CHECK(smac_sim_add_unit(&w, 2, (uint16_t)proto, dx, dy, -1, &def) == 0);
    CHECK(smac_sim_find_unit_index(&w, att, &ai) == 0);
    CHECK(smac_sim_find_unit_index(&w, def, &di) == 0);
    w.units[ai].morale = w.units[di].morale = 2;
    smac_combat_result odds;
    CHECK(smac_world_combat_odds(&w, att, dx, dy, 0, &odds) == 0);
    CHECK(odds.defender_id == def && odds.attacker_strength == 125 && odds.defender_strength == 100);

    uint8_t fac = 1;
    for (size_t i = 0; i < w.tile_count && fac <= 7; ++i) {
        if (fac == 5) ++fac;
        if (w.tiles[i].altitude_level <= SMAC_MAP_SEA_LEVEL_MAX ||
            (w.tiles[i].items & occupied)) continue;
        y = (int32_t)(i / width);
        x = (int32_t)(2 * (i % width)) + (y & 1);
        w.factions[fac].difficulty = w.factions[fac].alloc_psych = 0;
        b[fac] = w.base_count;
        CHECK(smac_sim_add_base(&w, fac, x, y, NULL, 1, &bid[fac]) == 0);
        ++fac;
    }
    CHECK(fac == 8);
    uint8_t choices[] = {1, 2, 0, 0};
    CHECK(smac_world_preview_social(&w, 2, choices, SMAC_SOCIO_EFFIC) == 0);
    choices[1] = 3;
    CHECK(smac_world_preview_social(&w, 2, choices, SMAC_SOCIO_EFFIC) == 2);
    CHECK(smac_sim_base_has_facility(&w.bases[b[2]], 3));
    CHECK(w.factions[3].tech_count == 2 && smac_sim_base_has_facility(&w.bases[b[3]], 7));
    w.bases[b[3]].pop_size = 3;
    smac_sim_recalc_base(&w, b[3]);
    CHECK(w.bases[b[3]].drones == 0);
    w.bases[b[3]].pop_size = 4;
    smac_sim_recalc_base(&w, b[3]);
    CHECK(w.bases[b[3]].drones == 1);

    int32_t low, mid;
    CHECK(w.factions[4].energy_credits == 110);
    smac_sim_base_pop_limits(&w, 4, &low, &mid);
    CHECK(low == 4 && mid == 11);
    w.factions[1].diplo_flags[4] = w.factions[4].diplo_flags[1] =
        SMAC_DIPLO_COMMLINK | SMAC_DIPLO_TREATY;
    smac_sim_recalc_commerce_group(&w, 1);
    CHECK(smac_world_base_commerce(&w, bid[4]) == smac_world_base_commerce(&w, bid[1]) + 1);

    const char *aversion = r.factions[0].aversion.model;
    size_t model = 0;
    while (model < r.socio_model_count && strcmp(r.socio_models[model].name, aversion)) ++model;
    CHECK(*aversion && model < r.socio_model_count);
    int32_t preq = r.socio_models[model].preq_idx;
    CHECK(preq >= SMAC_PREQ_NONE);
    if (preq >= 0) smac_sim_grant_tech(&w, 1, preq);
    CHECK(smac_world_socio_model_legal(&w, 1, (uint8_t)(model / 4), (uint8_t)(model % 4)) == 0);

    CHECK(smac_sim_faction_has_freeproto(&w, 5) == 1);
    size_t wp = 0, df = 0;
    while (wp < r.weapon_count && r.weapons[wp].preq_idx < 0) ++wp;
    while (df < r.defense_count && r.defenses[df].preq_idx < 0) ++df;
    CHECK(wp < r.weapon_count && df < r.defense_count && wp <= UINT8_MAX && df <= UINT8_MAX);
    smac_proto_spec spec = {.weapon_id = (uint8_t)wp, .armor_id = (uint8_t)df};
    uint16_t p1, p5;
    for (fac = 1; fac <= 5; fac += 4) {
        smac_sim_grant_tech(&w, fac, r.weapons[wp].preq_idx);
        smac_sim_grant_tech(&w, fac, r.defenses[df].preq_idx);
        w.active_faction = fac;
        CHECK(smac_world_design_proto(&w, fac, &spec, fac == 1 ? &p1 : &p5) == 0);
    }
    CHECK(smac_sim_proto_needs_prototyping(&w, 1, p1) == 1 &&
          smac_sim_proto_needs_prototyping(&w, 5, p5) == 0);

    smac_sim_base_pop_limits(&w, 7, &low, &mid);
    CHECK(low == 9 && mid == 16);
    CHECK(w.bases[b[7]].talents == 1);
    w.bases[b[7]].pop_size = w.bases[b[1]].pop_size = 5;
    smac_sim_recalc_base(&w, b[7]);
    CHECK(w.bases[b[7]].talents == 2);
    CHECK(smac_world_council_votes(&w, 1) == 5);
    CHECK(smac_world_council_votes(&w, 7) == smac_world_council_votes(&w, 1) * 2);

    w.factions[6].alloc_econ = 0;
    w.factions[6].alloc_labs = 100;
    w.active_faction = 6;
    CHECK(w.year < 2110);
    CHECK(smac_world_end_turn(&w) == 0 && w.factions[6].research_accum == 0);
    for (unsigned turn = 0; turn < 6; ++turn) CHECK(smac_world_end_turn(&w) == 0);
    CHECK(w.active_faction == 6);
    w.year = 2110;
    CHECK(smac_world_end_turn(&w) == 0 && w.factions[6].research_accum > 0);
    smac_world_free(&w);

    smac_world a1 = {0}, a2 = {0};
    smac_world *runs[] = {&a1, &a2};
    for (size_t i = 0; i < COUNT(runs); ++i) {
        smac_world *run = runs[i];
        CHECK(smac_world_init_from_map(run, &r, &map, 0x4242, 0) == 0);
        for (unsigned round = 0; round < 6; ++round) {
            for (unsigned turn = 0; turn < 7; ++turn) {
                CHECK(smac_world_ai_take_turn(run, NULL) == 0);
                CHECK(smac_world_end_turn(run) == 0);
            }
            CHECK(smac_world_ai_run_native_turn(run, NULL) == 0);
        }
    }
    CHECK(smac_world_hash(&a1) == smac_world_hash(&a2) && a1.base_count >= 7);
    buf = NULL;
    CHECK(smac_world_save_native(&a1, &buf, &len) == 0);
    CHECK(smac_world_load_native(buf, len, &r, &w) == 0);
    CHECK(smac_world_hash(&a1) == smac_world_hash(&w));
    free(buf);
    smac_world_free(&w);
    smac_world_free(&a1);
    smac_world_free(&a2);
    smac_map_free(&map);
    smac_rules_free(&r);
    smac_vfs_close(vfs);
}

int main(void)
{
    test_fungus_and_base_modifiers();
    test_social_immunity_robust_impunity_penalty();
    test_start_bonuses_pop_limits_and_economy_mods();
    test_combat_fanatic_and_sharetech();
    test_ai_faction_interactions();
    test_owner_base7_factions();
    return 0;
}
