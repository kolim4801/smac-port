/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "sim/world.h"
#include "sim/internal.h"
#include "core/replay.h"
#include "native_save_fixture.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(e) do { if (!(e)) { fprintf(stderr, "%s:%d: %s\n", __func__, __LINE__, #e); exit(EXIT_FAILURE); } } while (0)
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

static smac_rule_row rows[70] = {
    [0]={1,{1},{3}}, [1]={1,{1},{2}}, [2]={2,{3,2},{3,2}}, [5]={1,{1},{100}}, [6]={1,{1},{2}}, [7]={1,{1},{10}}, [12]={1,{1},{4}}, [13]={1,{1},{8}}, [17]={2,{1,1},{3,2}}, [21]={1,{1},{25}}, [59]={1,{1},{1}}, [61]={1,{1},{1}}, [69]={1,{1},{1}}
};
static smac_resource_info resources[9] = {
    [0]={"Water",1,0,0,0}, [1]={"Center",3,2,3,0}, [2]={"Flat",1,1,1,0}, [3]={"Moist",2,1,1,0}
};
static smac_chassis chassis[] = {
    {.name="Foot",.speed=1,.triad=0,.preq_idx=SMAC_PREQ_NONE},
    {.name="Speeder",.speed=2,.triad=0,.preq_idx=SMAC_PREQ_NONE},
    {.name="Hull",.speed=2,.triad=1,.preq_idx=SMAC_PREQ_NONE},
    {.name="Jet",.speed=4,.triad=2,.range=2,.preq_idx=SMAC_PREQ_NONE}
};
static smac_reactor reactors[] = {
    {.name="Fission",.power=1,.preq_idx=SMAC_PREQ_NONE},
    {.name="Fusion",.power=2,.preq_idx=5}
};
static smac_weapon weapons[] = {
    {.name="Tool",.preq_idx=SMAC_PREQ_NONE},
    {.name="Hand",.offense=1,.preq_idx=SMAC_PREQ_NONE},
    {.name="Laser",.offense=2,.preq_idx=SMAC_PREQ_NONE},
    {.name="Particle",.offense=4,.preq_idx=5},
    {.name="Probe Team",.mode=11,.preq_idx=SMAC_PREQ_NONE},
    {.name="Transport",.mode=7,.preq_idx=SMAC_PREQ_NONE}
};
static smac_defense defenses[] = {
    {.name="Scout",.defense=1,.preq_idx=SMAC_PREQ_NONE},
    {.name="Synth",.defense=3,.preq_idx=6}
};
static smac_unit_proto units[7] = {
    {.name="Settler", .chassis_name="Foot", .weapon_name="Tool", .defense_name="Scout", .plan=8, .cost=4, .preq_idx=SMAC_PREQ_NONE},
    {.name="Former", .chassis_name="Foot", .weapon_name="Tool", .defense_name="Scout", .plan=9, .cost=2, .preq_idx=SMAC_PREQ_NONE},
    {.name="Scout", .chassis_name="Foot", .weapon_name="Hand", .defense_name="Scout", .plan=0, .cost=2, .preq_idx=SMAC_PREQ_NONE},
    {.name="Rover", .chassis_name="Speeder", .weapon_name="Laser", .defense_name="Scout", .plan=0, .cost=3, .preq_idx=SMAC_PREQ_NONE},
    {.name="Probe", .chassis_name="Speeder", .weapon_name="Probe Team", .defense_name="Scout", .plan=11, .cost=3, .preq_idx=SMAC_PREQ_NONE},
    {.name="Transport", .chassis_name="Hull", .weapon_name="Transport", .defense_name="Scout", .plan=7, .carry=2, .cost=3, .preq_idx=SMAC_PREQ_NONE},
    {.name="Jet", .chassis_name="Jet", .weapon_name="Laser", .defense_name="Scout", .plan=4, .cost=4, .preq_idx=SMAC_PREQ_NONE}
};
static smac_facility facilities[8] = {
    {.name="Headquarters", .cost=50, .preq_idx=SMAC_PREQ_NONE},
    {.name="Recreation Commons", .cost=40, .preq_idx=SMAC_PREQ_NONE},
    {.name="Recycling Tanks", .cost=40, .preq_idx=SMAC_PREQ_NONE},
    {.name="Perimeter Defense", .cost=50, .preq_idx=SMAC_PREQ_NONE},
    {.name="Network Node", .cost=50, .preq_idx=SMAC_PREQ_NONE},
    {.name="Children's Creche", .cost=40, .preq_idx=SMAC_PREQ_NONE},
    {.name="Stockpile Energy", .cost=0, .preq_idx=SMAC_PREQ_NONE},
    {.name="Telepathic Matrix", .is_project=1, .cost=100, .preq_idx=SMAC_PREQ_NONE}
};
static smac_citizen citizens[2] = {
    {.singular="Worker", .is_specialist=0, .preq_idx=SMAC_PREQ_NONE, .obsolete_idx=-1},
    {.singular="Doctor", .is_specialist=1, .psych=2, .preq_idx=SMAC_PREQ_NONE, .obsolete_idx=-1}
};
static smac_terrain_order terrain[15] = {
    [0]={"Farm", .turns=2, .preq_idx=SMAC_PREQ_NONE, .sea_preq_idx=SMAC_PREQ_NONE},
    [2]={"Mine", .turns=2, .preq_idx=SMAC_PREQ_NONE, .sea_preq_idx=SMAC_PREQ_NONE},
    [3]={"Solar Collector", .turns=2, .preq_idx=SMAC_PREQ_NONE, .sea_preq_idx=SMAC_PREQ_NONE},
    [4]={"Forest", .turns=2, .preq_idx=SMAC_PREQ_NONE, .sea_preq_idx=SMAC_PREQ_NONE},
    [5]={"Road", .turns=1, .preq_idx=SMAC_PREQ_NONE, .sea_preq_idx=SMAC_PREQ_DISABLE},
    [6]={"Sensor", .turns=1, .preq_idx=SMAC_PREQ_NONE, .sea_preq_idx=SMAC_PREQ_DISABLE},
    [14]={"Thermal Borehole", .turns=4, .preq_idx=SMAC_PREQ_NONE, .sea_preq_idx=SMAC_PREQ_DISABLE}
};
static smac_tech techs[7] = {
    [0] = {.preq1_idx=SMAC_PREQ_NONE, .preq2_idx=SMAC_PREQ_NONE}, [1] = {.preq1_idx=SMAC_PREQ_NONE, .preq2_idx=SMAC_PREQ_NONE},
    [2] = {.flags=0x10, .preq1_idx=SMAC_PREQ_NONE, .preq2_idx=SMAC_PREQ_NONE}, [3] = {.preq1_idx=SMAC_PREQ_NONE, .preq2_idx=SMAC_PREQ_NONE},
    [4] = {.preq1_idx=SMAC_PREQ_NONE, .preq2_idx=SMAC_PREQ_NONE}, [5] = {.preq1_idx=0, .preq2_idx=SMAC_PREQ_NONE}, [6] = {.preq1_idx=2, .preq2_idx=SMAC_PREQ_NONE}
};
static smac_faction factions[7] = {
    {.file_stem = "FAC1", .ai = {1, 1, 0, 0, 0}, .favored = {.category = "Politics", .model = "Police State"},
     .aversion = {.category = "Politics", .model = "Democratic"}},
    {.file_stem = "FAC2", .ai = {-1, 0, 1, 0, 0}, .favored = {.category = "Politics", .model = "Democratic"}},
    {.file_stem = "FAC3", .ai = {0, 0, 0, 1, 1}},
    {.file_stem = "FAC4", .ai = {0, 1, 1, 1, 1}}, {.file_stem = "FAC5", .ai = {0, 1, 1, 1, 1}},
    {.file_stem = "FAC6", .ai = {0, 1, 1, 1, 1}}, {.file_stem = "FAC7", .ai = {0, 1, 1, 1, 1}}
};
static smac_rules rules;

static smac_map make_map() {
    static smac_map_tile tiles[48*48/2];
    for(size_t i=0; i<48*48/2; ++i) tiles[i] = (smac_map_tile){{4u << 5, 0, 0, 1, 0, 0, 0x80, 0xff}};
    return (smac_map){.axis_x=48, .axis_y=48, .tiles=tiles, .tile_count=48*48/2};
}

static smac_socio_model models[SMAC_RULES_SOCIO_MODELS];

static void place(smac_world *w, size_t index, int16_t x, int16_t y) {
    int16_t old_x = w->units[index].x, old_y = w->units[index].y;
    w->units[index].x = x; w->units[index].y = y;
    smac_sim_refresh_unit_tile_flag(w, old_x, old_y);
    smac_sim_refresh_unit_tile_flag(w, x, y);
}

static size_t unit_of(smac_world *w, uint8_t faction, uint16_t proto) {
    for(size_t i=0; i<w->unit_count; ++i) if(w->units[i].faction_id == faction && w->units[i].proto_id == proto) return i;
    return 0;
}

static void setup(smac_world *w, uint64_t seed) {
    smac_world_free(w); *w = (smac_world){0};
    for (size_t i = 0; i < COUNT(models); ++i) {
        models[i].category_idx = (int32_t)(i / 4);
        models[i].slot_idx = (int32_t)(i % 4);
        models[i].preq_idx = (i == 1 || i == 2) ? 4 : SMAC_PREQ_NONE;
    }
    for (size_t i = 0; i < COUNT(terrain); ++i)
        if (!terrain[i].name[0])
            terrain[i].preq_idx = terrain[i].sea_preq_idx = SMAC_PREQ_DISABLE;

    rules = (smac_rules){
        .rules = rows, .rule_count = COUNT(rows),
        .resources = resources, .resource_count = COUNT(resources),
        .chassis = chassis, .chassis_count = COUNT(chassis),
        .reactors = reactors, .reactor_count = COUNT(reactors),
        .weapons = weapons, .weapon_count = COUNT(weapons),
        .defenses = defenses, .defense_count = COUNT(defenses),
        .units = units, .unit_count = COUNT(units),
        .facilities = facilities, .facility_count = COUNT(facilities),
        .citizens = citizens, .citizen_count = COUNT(citizens),
        .terrain = terrain, .terrain_count = COUNT(terrain),
        .factions = factions, .faction_count = COUNT(factions),
        .techs = techs, .tech_count = COUNT(techs),
        .socio_models = models, .socio_model_count = COUNT(models)
    };
    smac_map map = make_map();
    CHECK(smac_world_init_from_map(w, &rules, &map, seed, 0) == 0);
    for (size_t i = 0; i < w->unit_count; ++i) {
        uint8_t f = w->units[i].faction_id;
        place(w, i, (int16_t)(4 + (f - 1) % 4 * 10), (int16_t)(4 + (f - 1) / 4 * 24));
    }
}


static void rewrite_native_checksum(uint8_t *buf, size_t len) {
    struct smac_replay h;
    smac_replay_init(&h);
    smac_replay_mix_mem(&h, buf, len - 8);
    uint64_t d = smac_replay_digest(&h);
    for (unsigned i = 0; i < 8; ++i) buf[len - 8 + i] = (uint8_t)(d >> (8 * i));
}

static uint32_t found_for(smac_world *w, uint8_t fac, int16_t x, int16_t y) {
    uint8_t saved = w->active_faction;
    w->active_faction = fac;
    size_t i = unit_of(w, fac, 0);
    place(w, i, x, y);
    uint32_t bid = 0;
    CHECK(smac_world_found_base(w, w->units[i].id, NULL, &bid) == 0);
    w->active_faction = saved;
    return bid;
}

static void test_persist_v11_and_v10_compat(void) {
    smac_world w = {0};
    setup(&w, 123);
    uint64_t h0 = smac_world_hash(&w);
    w.smart_ai = 1; w.bugfix_rules = 1;
    uint8_t *buf = NULL; size_t len = 0;
    CHECK(smac_world_save_native(&w, &buf, &len) == 0);
    smac_world loaded = {0};
    CHECK(smac_world_load_native(buf, len, &rules, &loaded) == 0);
    CHECK(loaded.smart_ai == 1 && loaded.bugfix_rules == 1);
    CHECK(smac_world_hash(&w) == smac_world_hash(&loaded));
    CHECK(smac_world_hash(&w) != h0);
    smac_world_free(&loaded);
    free(buf);

    setup(&w, 123);
    w.smart_ai = 0; w.bugfix_rules = 0;
    CHECK(smac_world_save_native(&w, &buf, &len) == 0);
    buf[len - 10] = 2;
    rewrite_native_checksum(buf, len);
    smac_world bad = {0};
    CHECK(smac_world_load_native(buf, len, &rules, &bad) < 0);
    smac_world_free(&bad);
    free(buf);

    setup(&w, 123);
    CHECK(smac_world_save_native(&w, &buf, &len) == 0);
    len = strip_v12_native_fields(buf, len, &w);
    buf[8] = 11;
    rewrite_native_checksum(buf, len);
    smac_world v11 = {0};
    CHECK(smac_world_load_native(buf, len, &rules, &v11) == 0);
    CHECK(v11.smart_ai == 0 && v11.bugfix_rules == 0);
    smac_world_free(&v11);
    buf[8] = 10;
    size_t v10_len = len - 2;
    rewrite_native_checksum(buf, v10_len);
    smac_world v10 = {0};
    CHECK(smac_world_load_native(buf, v10_len, &rules, &v10) == 0);
    CHECK(v10.smart_ai == 0 && v10.bugfix_rules == 0);
    smac_world_free(&v10);
    free(buf);
    smac_world_free(&w);
}

static void test_smart_ai_determinism_and_growth(void) {
    smac_world w1 = {0}, w2 = {0}, w3 = {0};
    setup(&w1, 22); setup(&w2, 22);
    for (int i = 0; i < 6; ++i) {
        CHECK(smac_world_ai_take_turn(&w1, NULL) == 0 && smac_world_end_turn(&w1) == 0);
        CHECK(smac_world_ai_take_turn(&w2, NULL) == 0 && smac_world_end_turn(&w2) == 0);
    }
    CHECK(smac_world_hash(&w1) == smac_world_hash(&w2));

    setup(&w3, 22);
    w3.smart_ai = 1;
    smac_sim_grant_tech(&w3, 1, 5);
    smac_sim_grant_tech(&w3, 1, 6);
    w3.factions[1].energy_credits = 300;
    for (int i = 0; i < 14; ++i) {
        CHECK(smac_world_ai_take_turn(&w3, NULL) == 0 && smac_world_end_turn(&w3) == 0);
    }
    CHECK(w3.turn >= 1 && w3.base_count >= 1);
    uint8_t *buf = NULL; size_t len = 0;
    CHECK(smac_world_save_native(&w3, &buf, &len) == 0);
    smac_world loaded = {0};
    CHECK(smac_world_load_native(buf, len, &rules, &loaded) == 0 && loaded.smart_ai == 1);
    smac_world_free(&loaded); free(buf);
    smac_world_free(&w1); smac_world_free(&w2); smac_world_free(&w3);
}

static void test_bugfix_rules_cases(void) {
    smac_world w = {0};
    setup(&w, 33);

    /* 1. Combat sensor-in-base guard */
    uint32_t bid2 = found_for(&w, 2, 16, 4);
    size_t bi2 = 0;
    CHECK(smac_sim_find_base_index(&w, bid2, &bi2) == 0);
    w.bases[bi2].pop_size = 2;
    size_t s1_idx = unit_of(&w, 1, 2);
    size_t s2_idx = unit_of(&w, 2, 2);
    place(&w, s1_idx, 15, 3);
    place(&w, s2_idx, 16, 4);
    smac_world_tile_at(&w, 16, 4)->items |= SMAC_ITEM_SENSOR;
    w.factions[1].diplo_flags[2] |= (SMAC_DIPLO_COMMLINK | SMAC_DIPLO_VENDETTA);
    w.factions[2].diplo_flags[1] |= (SMAC_DIPLO_COMMLINK | SMAC_DIPLO_VENDETTA);
    uint32_t att_id = w.units[s1_idx].id;
    smac_combat_result odds0 = {0}, odds1 = {0};
    w.bugfix_rules = 0; CHECK(smac_world_combat_odds(&w, att_id, 16, 4, 0, &odds0) == 0);
    w.bugfix_rules = 1; CHECK(smac_world_combat_odds(&w, att_id, 16, 4, 0, &odds1) == 0);
    CHECK(odds1.defender_strength < odds0.defender_strength);

    /* 2. Stockpile switch zeroing + carryover mineral cap */
    uint32_t bid1 = found_for(&w, 1, 4, 4);
    size_t bi1 = 0;
    CHECK(smac_sim_find_base_index(&w, bid1, &bi1) == 0);
    w.bases[bi1].minerals_stored = 25;
    CHECK(smac_world_set_base_prod(&w, bid1, 1, 6) == 0);
    w.bugfix_rules = 1;
    CHECK(smac_world_set_base_prod(&w, bid1, 0, 1) == 0);
    CHECK(w.bases[bi1].minerals_stored == 0);
    w.bases[bi1].minerals_stored = 80;
    size_t alive_before = 0, alive_after = 0;
    for (size_t i = 0; i < w.unit_count; ++i)
        if (w.units[i].alive && w.units[i].faction_id == 1) ++alive_before;
    CHECK(smac_world_end_turn(&w) == 0);
    for (size_t i = 0; i < w.unit_count; ++i)
        if (w.units[i].alive && w.units[i].faction_id == 1) ++alive_after;
    CHECK(alive_after > alive_before && w.bases[bi1].minerals_stored <= 10);

    /* 3. Probe Telepathic Matrix vs Genetic Plague */
    w.active_faction = 1;
    smac_sim_grant_tech(&w, 1, 2);
    w.factions[1].energy_credits = 500;
    w.bases[bi2].facilities_mask[0] |= (UINT64_C(1) << 7);
    uint32_t probe_uid = 0;
    CHECK(smac_sim_add_unit(&w, 1, 4, 15, 3, (int16_t)bi1, &probe_uid) == 0);
    smac_probe_order order = {.mission = SMAC_PROBE_GENETIC_PLAGUE, .target_x = 16, .target_y = 4};
    w.bugfix_rules = 0; CHECK(smac_world_can_probe(&w, probe_uid, &order) == 1);
    w.bugfix_rules = 1; CHECK(smac_world_can_probe(&w, probe_uid, &order) == 0);

    /* 4. Workshop reactor upgrade delta */
    smac_sim_grant_tech(&w, 1, 5);
    uint16_t p1 = 0, p2 = 0;
    smac_proto_spec spec1 = {.chassis_id = 0, .weapon_id = 2, .armor_id = 0, .reactor_id = 0};
    smac_proto_spec spec2 = {.chassis_id = 0, .weapon_id = 2, .armor_id = 0, .reactor_id = 1};
    CHECK(smac_world_design_proto(&w, 1, &spec1, &p1) == 0);
    CHECK(smac_world_design_proto(&w, 1, &spec2, &p2) == 0);
    smac_sim_mark_proto_tried(&w, 1, p1);
    smac_sim_mark_proto_tried(&w, 1, p2);
    uint32_t upg_uid = 0;
    CHECK(smac_sim_add_unit(&w, 1, p1, 4, 4, (int16_t)bi1, &upg_uid) == 0);
    w.bugfix_rules = 0; int32_t c0 = smac_world_upgrade_cost(&w, upg_uid, p2);
    w.bugfix_rules = 1; int32_t c1 = smac_world_upgrade_cost(&w, upg_uid, p2);
    CHECK(c0 > 0 && c1 == c0 + 10);

    smac_world_free(&w);
}

static void test_smart_ai_alloc_overflow_clamp(void) {
    smac_world w = {0};
    setup(&w, 44);
    w.smart_ai = 1;
    w.active_faction = 1;
    w.factions[1].energy_credits = 0;
    uint32_t bid = found_for(&w, 1, 4, 4);
    size_t bi = 0;
    CHECK(smac_sim_find_base_index(&w, bid, &bi) == 0);
    w.bases[bi].state_flags |= SMAC_BASE_FLAG_RIOT;
    CHECK(smac_world_ai_take_turn(&w, NULL) == 0);
    uint8_t econ = w.factions[1].alloc_econ;
    uint8_t psych = w.factions[1].alloc_psych;
    uint8_t labs = w.factions[1].alloc_labs;
    CHECK((unsigned)econ + psych + labs == 100u);
    CHECK(labs <= 100);
    smac_world_free(&w);
}

static void test_smart_ai_coastal_land_base_naval_design(void) {
    smac_world w = {0};
    setup(&w, 55);
    w.smart_ai = 1;
    w.active_faction = 1;
    (void)found_for(&w, 1, 4, 4);
    smac_sim_tile *btile = smac_world_tile_at(&w, 4, 4);
    CHECK(btile != NULL);
    btile->altitude_level = 4;
    smac_sim_tile *adjtile = smac_world_tile_at(&w, 4, 6);
    CHECK(adjtile != NULL);
    adjtile->altitude_level = 0;
    CHECK(smac_world_ai_take_turn(&w, NULL) == 0);
    int found_naval = 0;
    for (size_t i = 64; i < w.proto_count && i / 64 == 1; ++i) {
        if (w.protos[i].active && w.protos[i].triad == 1) {
            found_naval = 1;
            break;
        }
    }
    CHECK(found_naval == 1);
    smac_world_free(&w);
}

static void test_smart_ai_flat_land_borehole_eligibility(void) {
    smac_world w = {0};
    setup(&w, 66);
    w.smart_ai = 1;
    w.active_faction = 1;
    uint32_t bid = found_for(&w, 1, 4, 4);
    size_t bi = 0;
    CHECK(smac_sim_find_base_index(&w, bid, &bi) == 0);
    int32_t dx = 0, dy = 0;
    smac_sim_base_radius_offset(1, &dx, &dy);
    int32_t tx = 4 + dx, ty = 4 + dy;
    w.bases[bi].worked_mask = UINT32_C(1) | (UINT32_C(1) << 1);
    smac_sim_tile *tile = smac_world_tile_at(&w, tx, ty);
    CHECK(tile != NULL);
    tile->rockiness = 0;
    tile->altitude_level = 4;
    tile->items |= SMAC_ITEM_BASE_RADIUS | SMAC_ITEM_ROAD;
    uint32_t former_uid = 0;
    CHECK(smac_sim_add_unit(&w, 1, 1, tx, ty, (int16_t)bi, &former_uid) == 0);
    w.factions[1].energy_credits = 200;
    CHECK(smac_world_ai_take_turn(&w, NULL) == 0);
    size_t f_idx = 0;
    CHECK(smac_sim_find_unit_index(&w, former_uid, &f_idx) == 0);
    CHECK(w.units[f_idx].order == SMAC_ORDER_TERRAFORM_BASE + 14);
    smac_world_free(&w);
}

int main(void) {
    test_persist_v11_and_v10_compat();
    test_smart_ai_determinism_and_growth();
    test_bugfix_rules_cases();
    test_smart_ai_alloc_overflow_clamp();
    test_smart_ai_coastal_land_base_naval_design();
    test_smart_ai_flat_land_borehole_eligibility();
    printf("test_smart_ai passed\n");
    return 0;
}
