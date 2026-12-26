/* SPDX-License-Identifier: GPL-3.0-or-later */
#define _POSIX_C_SOURCE 200809L
#include "core/replay.h"
#include "native_save_fixture.h"
#include "fmt/txt.h"
#include "sim/internal.h"
#include "ui/internal.h"
#include "vfs/vfs.h"
#include <unistd.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(e) do { if (!(e)) { \
    fprintf(stderr, "%s:%d: %s\n", __func__, __LINE__, #e); exit(EXIT_FAILURE); \
} } while (0)
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define NONE SMAC_PREQ_NONE
static smac_rule_row rows[70] = {
    [0]={1,{1},{3}}, [1]={1,{1},{2}}, [5]={1,{1},{10}}, [6]={1,{1},{10}},
    [7]={1,{1},{100}}, [9]={1,{1},{-1}}, [12]={1,{1},{7}}, [13]={1,{1},{14}},
    [14]={1,{1},{50}}, [15]={1,{1},{50}}, [16]={1,{1},{50}}, [17]={2,{1,1},{3,2}},
    [20]={1,{1},{10}}, [21]={1,{1},{25}}, [29]={1,{1},{25}}, [41]={1,{1},{10}},
    [59]={1,{1},{1}}, [61]={1,{1},{1}}, [69]={1,{1},{1}}};
static smac_resource_info resources[9] = {
    [0]={"Water",1,0,0,0}, [1]={"Base",2,1,1,0}, [2]={"Bonus",2,2,2,0},
    [3]={"Forest",1,2,1,0}, [4]={"Tanks",1,1,1,0}, [7]={"Mono",2,2,2,0}, [8]={"Bore",0,6,6,0}};
static smac_chassis chassis[] = {{"Foot",.speed=1,.preq_idx=NONE}, {"Speeder",.speed=2,.preq_idx=NONE}, {"Foil",.speed=2,.triad=1,.preq_idx=NONE}};
static smac_reactor reactors[] = {{"Core",.power=1,.preq_idx=NONE}};
static smac_weapon weapons[] = {
    {"Tool",.mode=8,.cost=1,.preq_idx=NONE}, {"Hand",.offense=1,.cost=1,.preq_idx=NONE},
    {"Form",.mode=9,.cost=1,.preq_idx=NONE}, {"Probe",.mode=11,.cost=1,.preq_idx=NONE},
};
static smac_defense defenses[] = {{"Bare",.defense=1,.cost=1,.preq_idx=NONE}};
static smac_ability abilities[] = {{"Sight",.cost=1,.preq_idx=NONE,.flags=9}};
static smac_unit_proto units[] = {
    {"Colony","Foot","Tool","Bare",.plan=8,.cost=4,.preq_idx=NONE}, {"Scout","Foot","Hand","Bare",.cost=2,.preq_idx=NONE},
    {"Former","Foot","Form","Bare",.plan=9,.cost=2,.preq_idx=NONE}, {"Probe","Foot","Probe","Bare",.plan=11,.cost=3,.preq_idx=NONE},
    {"SeaColony","Foil","Tool","Bare",.plan=8,.cost=4,.preq_idx=NONE}};
static smac_facility facilities[55] = {
    [0]={"HQ",5,.preq_idx=NONE}, [1]={"Tanks",4,.preq_idx=NONE},
    [2]={"Recreation",4,.preq_idx=NONE}, [23]={"Hab",8,.preq_idx=NONE}, [38]={"Project X",16,.preq_idx=NONE,.is_project=1},
};
static smac_tech techs[6] = {
    {"T0","T0",.preq1_idx=NONE,.preq2_idx=NONE,.flags=0x001}, {"T1","T1",.preq1_idx=0,.preq2_idx=NONE},
    {"T2","T2",.preq1_idx=0,.preq2_idx=NONE,.flags=0x008}, {"T3","T3",.preq1_idx=NONE,.preq2_idx=NONE,.flags=0x040},
    {"T4","T4",.preq1_idx=NONE,.preq2_idx=NONE,.flags=0x080}, {"T5","T5",.preq1_idx=NONE,.preq2_idx=NONE,.flags=0x100},
};
static smac_faction factions[3];
_Static_assert(SMAC_SIM_MAX_FACTIONS == 8, "world.factions holds slots 0..7");
static smac_socio_model socio_models[16];
static smac_citizen citizens[] = {{"Worker",.preq_idx=NONE,.obsolete_idx=NONE}, {"Helper",.preq_idx=NONE,.obsolete_idx=NONE,.is_specialist=1,.psych=2},
    {"Expert",.preq_idx=5,.obsolete_idx=NONE,.is_specialist=1,.labs=2}};
static smac_world_size world_sizes[5] = {{"Size 1",16,32}, {"Size 2",24,48}, {"Size 3",32,64}, {"Size 4",48,96}, {"Size 5",64,128}};
static smac_rules rules = {
    .rules=rows,.rule_count=COUNT(rows), .resources=resources,.resource_count=COUNT(resources),
    .chassis=chassis,.chassis_count=COUNT(chassis), .reactors=reactors,.reactor_count=COUNT(reactors),
    .weapons=weapons,.weapon_count=COUNT(weapons), .defenses=defenses,.defense_count=COUNT(defenses),
    .abilities=abilities,.ability_count=COUNT(abilities), .units=units,.unit_count=COUNT(units),
    .facilities=facilities,.facility_count=COUNT(facilities), .techs=techs,.tech_count=COUNT(techs),
    .factions=factions,.faction_count=COUNT(factions), .socio_models=socio_models,.socio_model_count=COUNT(socio_models),
    .citizens=citizens,.citizen_count=COUNT(citizens), .world_sizes=world_sizes,.world_size_count=COUNT(world_sizes),
};
static inline void init_rules(void) {
    const char *const stems[] = {"GROUP1", "GROUP2", "GROUP3"};
    for (size_t i = 0; i < COUNT(factions); ++i)
        CHECK(!smac_faction_init_default(&factions[i], stems[i], stems[i], "Leader"));
    for (size_t i = 0; i < rules.facility_count; ++i)
        if (!facilities[i].name[0]) facilities[i].preq_idx = SMAC_PREQ_DISABLE;
    for (size_t i = 0; i < rules.socio_model_count; ++i)
        socio_models[i] = (smac_socio_model) {.category_idx=i / 4,.slot_idx=i % 4,.preq_idx=NONE};
}

enum { COLONY, SCOUT, FORMER, PROBE, SEA_COLONY };
static const smac_world_gen_opts opts = {
    .world_size_idx = 0, .ocean_level = 1, .erosion_level = 1, .cloud_cover = 1,
    .native_life = 1, .difficulty = 2, .no_landmarks = 1,
};
static struct smac_replay replay;

static void generated(smac_world *w, uint8_t humans)
{
    CHECK(!smac_world_init_generated(w, &rules, &opts, UINT64_C(0xe4170), humans));
}

static void native_roundtrip(smac_world *w)
{
    uint8_t *data = NULL;
    size_t len = 0;
    uint64_t before = smac_world_hash(w);
    _Static_assert(SMAC_SIM_NATIVE_VERSION == 12, "expected native save version 12");
    CHECK(!smac_world_save_native(w, &data, &len));
    CHECK(!smac_world_load_native(data, len, w->rules, w));
    CHECK(smac_world_hash(w) == before);
    free(data);
}

static void map_reencode(const uint8_t *data, size_t len, smac_map *map)
{
    uint8_t *encoded = NULL;
    size_t size = 0;
    CHECK(!smac_map_decode(data, len, map));
    CHECK(!smac_map_encode(map, &encoded, &size));
    CHECK(size == len && !memcmp(data, encoded, len));
    free(encoded);
}

static void play_turns(smac_world *w, unsigned count)
{
    uint32_t target = w->turn + count;
    for (unsigned i = 0; w->turn < target && i < count * SMAC_SIM_MAX_FACTIONS; ++i)
        CHECK(!smac_world_end_turn(w));
    CHECK(w->turn == target);
}

static void test_map_editor_and_mp_roundtrip(void)
{
    smac_world w = {0}, copy = {0};
    smac_map mp = {0}, decoded = {0};
    const int x = 8, y = 16;
    const uint32_t entities = SMAC_ITEM_BASE | SMAC_ITEM_UNIT | SMAC_ITEM_BASE_RADIUS;
    uint32_t unit;
    generated(&w, 0x02);
    CHECK(!smac_editor_clear_entities(&w));
    smac_sim_tile *t = smac_world_tile_at(&w, x, y);
    const unsigned sizes[] = {1, 9, 25};
    for (uint8_t radius = 0; radius <= 2; ++radius) {
        uint8_t alt = (uint8_t)(7 - radius);
        size_t changed = 0;
        CHECK(!smac_editor_set_elevation(&w, x, y, radius, alt));
        for (int dy = -4; dy <= 4; ++dy) {
            for (int dx = -4; dx <= 4; ++dx) {
                smac_sim_tile *p = smac_world_tile_at(&w, x + dx, y + dy);
                if (!p || smac_sim_distance(&w, x, y, x + dx, y + dy) > radius)
                    continue;
                CHECK(p->altitude_level == alt && p->contour == alt * 32u);
                ++changed;
            }
        }
        CHECK(changed == sizes[radius]);
    }
    CHECK(!smac_editor_spawn_unit(&w, 1, SCOUT, x, y, 2, &unit));
    CHECK(smac_editor_set_elevation(&w, x, y, 0, 2) == -1);
    CHECK(t->altitude_level == 5 && t->contour == 160);
    CHECK(!smac_editor_remove_unit(&w, unit));
    CHECK(!smac_editor_set_rockiness(&w, x, y, 0, 2) && t->rockiness == 2);
    for (unsigned rain = 0; rain <= 0x80; rain += 0x40) {
        CHECK(!smac_editor_set_rainfall(&w, x, y, 0, (uint8_t)rain));
        CHECK(t->rainfall_raw == rain);
    }
    CHECK(!smac_editor_paint_item(&w, x, y, 0, SMAC_ITEM_ROAD, 1));
    CHECK(!smac_editor_set_elevation(&w, x, y, 0, 2));
    CHECK(t->contour == 64 && !t->rockiness && !(t->items & SMAC_ITEM_ROAD));
    CHECK(smac_editor_set_rockiness(&w, x, y, 0, 2) == -1);
    CHECK(smac_editor_paint_item(&w, x, y, 0, SMAC_ITEM_ROAD, 1) == -1);
    CHECK(!smac_editor_paint_item(&w, x, y, 0, SMAC_ITEM_FARM, 1));
    CHECK(t->items & SMAC_ITEM_FARM);
    CHECK(!smac_editor_spawn_unit(&w, 1, SEA_COLONY, x, y, 2, &unit));
    CHECK(smac_editor_set_elevation(&w, x, y, 0, 3) == -1);
    CHECK(!smac_editor_remove_unit(&w, unit));
    CHECK(!smac_editor_set_elevation(&w, x, y, 0, 3));
    CHECK(t->contour == 96 && !t->rockiness && !(t->items & SMAC_ITEM_ROAD));

    const uint32_t conflicts[] = {SMAC_ITEM_FARM, SMAC_ITEM_FUNGUS, SMAC_ITEM_BOREHOLE};
    for (size_t i = 0; i < COUNT(conflicts); ++i) {
        CHECK(!smac_editor_paint_item(&w, x, y, 0, SMAC_ITEM_FOREST, 1));
        CHECK((t->items & (conflicts[i] | SMAC_ITEM_FOREST)) == SMAC_ITEM_FOREST);
        CHECK(!smac_editor_paint_item(&w, x, y, 0, conflicts[i], 1));
        CHECK((t->items & (conflicts[i] | SMAC_ITEM_FOREST)) == conflicts[i]);
    }
    const uint32_t dependent[] = {SMAC_ITEM_ENRICHER, SMAC_ITEM_MAGTUBE, SMAC_ITEM_RIVER_SRC};
    const uint32_t required[] = {SMAC_ITEM_FARM, SMAC_ITEM_ROAD, SMAC_ITEM_RIVER};
    for (size_t i = 0; i < COUNT(dependent); ++i) {
        uint32_t both = dependent[i] | required[i];
        CHECK(!smac_editor_paint_item(&w, x, y, 0, dependent[i], 1));
        CHECK((t->items & both) == both);
        CHECK(!smac_editor_paint_item(&w, x, y, 0, required[i], 0));
        CHECK(!(t->items & both));
    }
    const uint32_t invalid[] = {SMAC_ITEM_BASE, SMAC_ITEM_UNIT, SMAC_ITEM_BASE_RADIUS};
    for (size_t i = 0; i < COUNT(invalid); ++i)
        CHECK(smac_editor_paint_item(&w, x, y, 0, invalid[i], 1) == -1);
    CHECK(smac_editor_paint_item(&w, x, y, 0, entities, 1) == -1);

    CHECK(!w.ruleset_is_expansion && !w.landmark_count);
    CHECK(smac_editor_set_landmark(&w, x, y, SMAC_LM_NEXUS, "Marker", 1) == -1);
    CHECK(!smac_editor_set_landmark(&w, x, y, SMAC_LM_CRATER, "Marker", 1));
    CHECK(w.landmark_count == 1 && !strcmp(w.landmarks[0].name, "Marker"));
    CHECK(!smac_editor_set_landmark(&w, x, y, SMAC_LM_CRATER, NULL, 0));
    CHECK(!w.landmark_count && !t->landmarks);
    CHECK(!smac_editor_set_visibility(&w, 1, 1));
    for (size_t i = 0; i < w.tile_count; ++i) CHECK(w.tiles[i].visibility_mask & 2);
    CHECK(!smac_editor_set_visibility(&w, 1, 0));
    for (size_t i = 0; i < w.tile_count; ++i) CHECK(!(w.tiles[i].visibility_mask & 2));

    CHECK(!smac_editor_place_base(&w, 1, x, y, "Test Base", 2, NULL));
    CHECK(!smac_editor_spawn_unit(&w, 1, SCOUT, x, y, 2, NULL));
    CHECK(!smac_editor_paint_item(&w, x, y, 0, SMAC_ITEM_FARM, 1));
    CHECK(!smac_editor_clear_enhancements(&w));
    CHECK(!(t->items & SMAC_ITEM_FARM) && (t->items & SMAC_ITEM_BASE));
    CHECK(!smac_editor_clear_entities(&w));
    CHECK(!w.base_count && !w.unit_count);
    for (size_t i = 0; i < w.tile_count; ++i)
        CHECK(!(w.tiles[i].items & entities) && w.tiles[i].owner == -1);
    native_roundtrip(&w);
    uint64_t cleared = smac_world_hash(&w);
    smac_replay_mix_u64(&replay, 1, cleared);
    CHECK(!smac_editor_regenerate_map(&w, &opts, UINT64_C(0xe4171)));
    CHECK(w.unit_count && smac_world_hash(&w) != cleared);
    CHECK(!smac_editor_clear_entities(&w));
    CHECK(!smac_editor_set_elevation(&w, x, y, 0, 6));
    CHECK(!smac_editor_set_rockiness(&w, x, y, 0, 1));
    CHECK(!smac_editor_set_rainfall(&w, x, y, 0, 0x40));
    CHECK(!smac_editor_set_landmark(&w, x, y, SMAC_LM_CRATER, "Export Marker", 1));
    CHECK(!smac_editor_paint_item(&w, x, y, 0, SMAC_ITEM_SUPPLY_POD, 1));
    CHECK(!smac_editor_paint_item(&w, x, y, 0, SMAC_ITEM_ENERGY_RES, 1));
    uint8_t *data = NULL;
    size_t len = 0;
    CHECK(!smac_world_export_map(&w, 0, 0, &mp));
    CHECK(!smac_map_encode(&mp, &data, &len));
    map_reencode(data, len, &decoded);
    CHECK(!smac_world_init_from_map(&copy, &rules, &decoded, 7, 0x02));
    t = smac_world_tile_at(&copy, x, y);
    CHECK(t->altitude_level == 6 && t->contour == 192 &&
          t->rockiness == 1 && t->rainfall_raw == 0x40);
    CHECK((t->items & SMAC_ITEM_BONUS_RES) == SMAC_ITEM_ENERGY_RES);
    CHECK((t->items & SMAC_ITEM_SUPPLY_POD) && t->landmarks == SMAC_LM_CRATER);
    CHECK(copy.landmark_count == 1 && copy.landmarks[0].x == x &&
          copy.landmarks[0].y == y && !strcmp(copy.landmarks[0].name, "Export Marker"));
    smac_replay_mix_mem(&replay, data, len);
    smac_replay_mix_u64(&replay, 2, smac_world_hash(&copy));
    free(data);
    smac_map_free(&decoded);
    smac_map_free(&mp);
    smac_world_free(&copy);
    smac_world_free(&w);
}

static void test_scenario_state_and_entities(void)
{
    smac_world w = {0};
    uint32_t scout, b1, b2;
    size_t scout_idx, b1_idx, b2_idx;

    generated(&w, 0x06);
    CHECK(!smac_editor_clear_entities(&w));
    for (uint8_t f = 1; f <= 3; ++f)
        CHECK(w.factions[f].active && !w.factions[f].eliminated);

    CHECK(!smac_editor_set_elevation(&w, 8, 16, 0, 1));
    CHECK(smac_editor_spawn_unit(&w, 1, SCOUT, 8, 16, 4, NULL) == -1);
    CHECK(!smac_editor_set_elevation(&w, 8, 16, 0, 4));
    CHECK(!smac_editor_spawn_unit(&w, 1, SCOUT, 8, 16, 4, &scout));
    CHECK(!smac_sim_find_unit_index(&w, scout, &scout_idx));
    CHECK(w.units[scout_idx].morale == 4);

    CHECK(!smac_editor_set_elevation(&w, 12, 16, 0, 1));
    CHECK(!smac_editor_eliminate_faction(&w, 3, 2));
    CHECK(w.factions[3].eliminated && w.factions[3].captured_by == 2);
    CHECK(!smac_editor_spawn_unit(&w, 3, SEA_COLONY, 12, 16, 0, NULL));
    CHECK(!w.factions[3].eliminated && !w.factions[3].captured_by);

    CHECK(!smac_editor_set_elevation(&w, 20, 20, 0, 4));
    CHECK(!smac_editor_spawn_unit(&w, 2, COLONY, 20, 20, 0, NULL));
    CHECK(!smac_editor_set_elevation(&w, 14, 16, 0, 4));
    CHECK(!smac_editor_place_base(&w, 1, 8, 16, "Capital One", 2, &b1));
    CHECK(!smac_editor_place_base(&w, 1, 14, 16, "Outpost Two", 1, &b2));
    CHECK(!smac_sim_find_base_index(&w, b1, &b1_idx));
    CHECK(!smac_sim_find_base_index(&w, b2, &b2_idx));
    w.units[scout_idx].home_base_id = (int16_t)b2_idx;

    CHECK(!smac_editor_set_base_facility(&w, b1, 38, 1));
    CHECK(smac_sim_base_has_facility(&w.bases[b1_idx], 38));
    CHECK(smac_editor_set_base_facility(&w, b2, 38, 1) == -1);
    CHECK(!smac_editor_set_base_facility(&w, b1, 1, 1));
    CHECK(smac_sim_base_has_facility(&w.bases[b1_idx], 1));
    CHECK(!smac_editor_set_base_facility(&w, b1, 1, 0));
    CHECK(!smac_sim_base_has_facility(&w.bases[b1_idx], 1));

    CHECK(smac_world_tile_at(&w, 14, 16)->items & SMAC_ITEM_BASE_RADIUS);
    CHECK(!smac_editor_remove_base(&w, b2));
    CHECK(!w.factions[1].minor_atrocities && !w.factions[1].major_atrocities && !w.factions[1].sanctions_turns && w.factions[1].integrity == 4 && w.units[scout_idx].home_base_id == -1);
    CHECK(!(smac_world_tile_at(&w, 14, 16)->items &
            (SMAC_ITEM_BASE | SMAC_ITEM_BASE_RADIUS)));
    CHECK(smac_world_tile_at(&w, 8, 16)->items & SMAC_ITEM_BASE_RADIUS);

    CHECK(smac_editor_set_energy(&w, 1, -1) == -1);
    CHECK(!smac_editor_set_energy(&w, 1, 750) && w.factions[1].energy_credits == 750);
    CHECK(!smac_editor_set_tech(&w, 1, 5, 1));
    CHECK(smac_world_faction_has_tech(&w, 1, 5));
    CHECK(!smac_editor_set_active_faction(&w, 1));
    if (!w.bases[b1_idx].specialist_count) {
        uint8_t slot = 1;
        while (slot < SMAC_SIM_BASE_RADIUS_TILES &&
               !(w.bases[b1_idx].worked_mask & (UINT32_C(1) << slot)))
            ++slot;
        CHECK(slot < SMAC_SIM_BASE_RADIUS_TILES);
        CHECK(!smac_world_toggle_worked(&w, b1, slot));
    }
    CHECK(!smac_world_set_specialist(&w, b1, 0, 2));
    CHECK(w.bases[b1_idx].specialist_types[0] == 2);
    CHECK(!smac_editor_set_tech(&w, 1, 5, 0));
    CHECK(!smac_world_faction_has_tech(&w, 1, 5));
    CHECK(w.bases[b1_idx].specialist_count && w.bases[b1_idx].specialist_types[0] != 2);

    const uint16_t stances[] = {0, SMAC_DIPLO_COMMLINK, SMAC_DIPLO_TRUCE,
                               SMAC_DIPLO_TREATY, SMAC_DIPLO_PACT, SMAC_DIPLO_VENDETTA};
    for (size_t i = 0; i < COUNT(stances); ++i) {
        uint16_t flags = stances[i] ? SMAC_DIPLO_COMMLINK | stances[i] : 0;
        uint8_t truce = stances[i] == SMAC_DIPLO_TRUCE ? 10 : 0;
        CHECK(!smac_editor_set_diplomacy(&w, 1, 2, stances[i]));
        CHECK(w.factions[1].diplo_flags[2] == flags && w.factions[2].diplo_flags[1] == flags);
        CHECK(w.factions[1].truce_turns[2] == truce && w.factions[2].truce_turns[1] == truce);
    }
    CHECK(!smac_editor_set_turn_year(&w, 12, 2112));
    CHECK(w.turn == 12 && w.year == 2112);
    CHECK(!smac_editor_set_game_rules(&w, w.game_rules | SMAC_RULE_VICTORY_DIPLOMATIC));
    w.council_supreme_leader = 1;
    w.council_defied_mask = 1u << 2;
    CHECK(!smac_editor_set_game_rules(&w, w.game_rules & ~(uint32_t)SMAC_RULE_VICTORY_DIPLOMATIC));
    CHECK(!(w.game_rules & SMAC_RULE_VICTORY_DIPLOMATIC));
    CHECK(!w.council_supreme_leader && !w.council_defied_mask);
    CHECK(!smac_editor_set_difficulty(&w, 1, 4) && w.factions[1].difficulty == 4);
    CHECK(!smac_editor_set_active_faction(&w, 2) && w.active_faction == 2);
    CHECK(!smac_editor_edit_faction_identity(&w, 2, "New Group", "New Leader"));
    CHECK(!smac_editor_edit_faction_identity(&w, 2, NULL, NULL));
    CHECK(smac_editor_edit_faction_identity(&w, 2, "", NULL) == -1);
    CHECK(smac_editor_edit_faction_identity(&w, 2, NULL, "") == -1);
    const char *const invalid_identities[] = {
        "Bad,Name", "Bad#Name", "Bad;Name", "Bad\nName", " Lead", "Trail ",
    };
    for (size_t i = 0; i < COUNT(invalid_identities); ++i) {
        CHECK(smac_editor_edit_faction_identity(&w, 2, invalid_identities[i], NULL) == -1);
        CHECK(smac_editor_edit_faction_identity(&w, 2, NULL, invalid_identities[i]) == -1);
    }
    CHECK(!strcmp(w.factions[2].formal_name, "New Group"));
    CHECK(!strcmp(w.factions[2].leader_name, "New Leader"));

    CHECK(!smac_editor_place_base(&w, 3, 12, 16, "Sea Outpost", 1, NULL));
    CHECK(!smac_editor_eliminate_faction(&w, 3, 2));
    CHECK(smac_world_leader_captor(&w, 3) == 2);
    CHECK(!smac_editor_eliminate_faction(&w, 2, 0));
    CHECK(!w.factions[3].captured_by);
    CHECK(smac_editor_eliminate_faction(&w, 1, 0) == -1);

    native_roundtrip(&w);
    smac_replay_mix_u64(&replay, 3, smac_world_hash(&w));
    smac_world_free(&w);
}

static void test_faction_editor_roundtrip_and_playtest(void)
{
    smac_faction custom = {0}, parsed = {0}, original = {0};
    const smac_faction_mod mods[] = {
        {"TECH", "T1"}, {"SOCIAL", "+INDUSTRY"}, {"FREEFAC", "2"},
        {"FREEPROTO", "1"}, {"COMMERCE", "1"},
    };
    const char *const land[] = {"Custom Alpha", "Custom Beta"};
    const char *const water[] = {"Custom Sea"};
    char *serialized = NULL;
    size_t len = 0;

    CHECK(!smac_faction_init_default(&custom, "CUSTOM1", "Custom Alliance", "Commander Nova"));
    custom.mod_count = COUNT(mods);
    memcpy(custom.mods, mods, sizeof mods);
    CHECK(!smac_faction_set_base_names(&custom, land, COUNT(land), water, COUNT(water)));
    CHECK(!smac_faction_validate(&rules, &custom));
    CHECK(!smac_faction_serialize(&custom, &serialized, &len));
    CHECK(!smac_faction_parse_text(custom.file_stem, custom.section_key,
                                  (const uint8_t *)serialized, len, &parsed));
    CHECK(!strcmp(parsed.file_stem, custom.file_stem));
    CHECK(!strcmp(parsed.section_key, custom.section_key));
    CHECK(!strcmp(parsed.formal_name, custom.formal_name));
    CHECK(!strcmp(parsed.leader_name, custom.leader_name));
    CHECK(parsed.mod_count == custom.mod_count);
    for (size_t i = 0; i < custom.mod_count; ++i) {
        CHECK(!strcmp(parsed.mods[i].kind, custom.mods[i].kind));
        CHECK(!strcmp(parsed.mods[i].value, custom.mods[i].value));
    }
    CHECK(parsed.base_name_count == custom.base_name_count);
    CHECK(parsed.water_base_name_count == custom.water_base_name_count);
    for (size_t i = 0; i < custom.base_name_count; ++i)
        CHECK(!strcmp(parsed.base_names[i], custom.base_names[i]));
    for (size_t i = 0; i < custom.water_base_name_count; ++i)
        CHECK(!strcmp(parsed.water_base_names[i], custom.water_base_names[i]));
    free(serialized);
    smac_faction_free(&parsed);

    smac_faction bad_def = {0};
    CHECK(!smac_faction_init_default(&bad_def, "VALID", "Valid Name", "Valid Leader"));
    unsigned char before[sizeof bad_def];
    memcpy(before, &bad_def, sizeof before);
    const char *const invalid_fields[] = {
        " Lead", "Trail ", "\tTab", "Tab\t", "Bad\rName", "Bad\nName",
        "Bad\vName", "Bad\fName", "Bad\x01Name", "Bad\x7fName",
        "Bad,Name", "Bad#Name", "Bad;Name", "",
    };
    for (size_t i = 0; i < COUNT(invalid_fields); ++i) {
        CHECK(smac_faction_init_default(&bad_def, invalid_fields[i], "Valid Name", "Valid Leader") == -1);
        CHECK(!memcmp(before, &bad_def, sizeof before));
        CHECK(smac_faction_init_default(&bad_def, "VALID", invalid_fields[i], "Valid Leader") == -1);
        CHECK(!memcmp(before, &bad_def, sizeof before));
        CHECK(smac_faction_init_default(&bad_def, "VALID", "Valid Name", invalid_fields[i]) == -1);
        CHECK(!memcmp(before, &bad_def, sizeof before));
    }
    strcpy(bad_def.formal_name, " Trail ");
    CHECK(smac_faction_serialize(&bad_def, &serialized, &len) == -1);
    strcpy(bad_def.formal_name, "Valid Name");
    strcpy(bad_def.leader_name, " Trail ");
    CHECK(smac_faction_serialize(&bad_def, &serialized, &len) == -1);
    smac_faction_free(&bad_def);

    const char *const invalid_names[] = {"Bad,Name", "Bad#Name", "Bad;Name", "Bad\nName", ""};
    for (size_t i = 0; i < COUNT(invalid_names); ++i)
        CHECK(smac_faction_set_base_names(&custom, &invalid_names[i], 1, water, COUNT(water)) == -1);
    CHECK(smac_faction_set_base_names(&custom, NULL, 0, water, COUNT(water)) == -1);

    smac_faction invalid = custom;
    invalid.mods[0] = (smac_faction_mod){"TECH", "UNKNOWN"};
    CHECK(smac_faction_validate(&rules, &invalid) == -1);

    smac_faction duplicate = custom;
    strcpy(duplicate.file_stem, factions[0].file_stem);
    CHECK(smac_rules_replace_faction(&rules, 1, &duplicate) == -1);
    duplicate = custom;
    strcpy(duplicate.section_key, factions[0].section_key);
    CHECK(smac_rules_replace_faction(&rules, 1, &duplicate) == -1);
    CHECK(!smac_rules_replace_faction(&rules, 0, &custom));

    smac_world w = {0};
    generated(&w, 0x02);
    CHECK(smac_world_faction_has_tech(&w, 1, 1));
    CHECK(!smac_editor_set_active_faction(&w, 1));
    size_t colony = 0;
    while (colony < w.unit_count &&
           (!w.units[colony].alive || w.units[colony].faction_id != 1 ||
            w.units[colony].proto_id != COLONY))
        ++colony;
    CHECK(colony < w.unit_count);
    uint32_t base_id;
    size_t base_idx;
    CHECK(!smac_world_found_base(&w, w.units[colony].id, NULL, &base_id));
    CHECK(!smac_sim_find_base_index(&w, base_id, &base_idx));
    CHECK(smac_sim_base_has_facility(&w.bases[base_idx], 1));
    CHECK(!strcmp(w.bases[base_idx].name, "Custom Alpha"));

    play_turns(&w, 3);
    native_roundtrip(&w);
    smac_replay_mix_u64(&replay, 4, smac_world_hash(&w));
    smac_world_free(&w);

    CHECK(!smac_faction_init_default(&original, "GROUP1", "GROUP1", "Leader"));
    CHECK(!smac_rules_replace_faction(&rules, 0, &original));
    smac_faction_free(&original);
    smac_faction_free(&custom);
}

static int editor_ui_send(smac_ui_state *ui, smac_world *w, smac_seats *seats,
                          int dev, smac_command cmd, int x, int y,
                          float dx, float dy, float zoom)
{
    const smac_device *d = smac_seats_device(seats, dev);
    CHECK(d);
    smac_input_event ev = {.cmd = cmd, .device = dev, .player = d->player,
                           .x = (float)x, .y = (float)y, .dx = dx, .dy = dy,
                           .zoom = zoom};
    return smac_ui_handle_event(ui, w, seats, &ev);
}

static void editor_ui_press(smac_ui_state *ui, smac_world *w, smac_seats *seats,
                            int dev, smac_command cmd)
{
    CHECK(editor_ui_send(ui, w, seats, dev, cmd, 0, 0, 0, 0, 0) == 1);
}

static void editor_ui_click(smac_ui_state *ui, smac_world *w, smac_seats *seats,
                            int dev, smac_ui_rect rect)
{
    int x = rect.x + rect.w / 2, y = rect.y + rect.h / 2;
    if (smac_seats_device(seats, dev)->kind == SMAC_DEV_MOUSE_KB)
        CHECK(editor_ui_send(ui, w, seats, dev, SMAC_CMD_CURSOR, x, y, 0, 0, 0) >= 0);
    CHECK(editor_ui_send(ui, w, seats, dev, SMAC_CMD_SELECT, x, y, 0, 0, 0) == 1);
}

static void editor_ui_open(smac_ui_state *ui, smac_world *w, smac_seats *seats,
                           int dev, const smac_ui_layout *lay)
{
    editor_ui_press(ui, w, seats, dev, SMAC_CMD_MENU);
    CHECK(ui->screen == SMAC_UI_SCREEN_MENU);
    if (smac_seats_device(seats, dev)->kind == SMAC_DEV_CONTROLLER) {
        for (unsigned i = 0; i < SMAC_UI_MENU_COUNT && ui->menu_cursor != SMAC_UI_MENU_EDITOR; ++i)
            editor_ui_press(ui, w, seats, dev, SMAC_CMD_CURSOR_UP);
        CHECK(ui->menu_cursor == SMAC_UI_MENU_EDITOR);
        editor_ui_press(ui, w, seats, dev, SMAC_CMD_SELECT);
    } else {
        editor_ui_click(ui, w, seats, dev, lay->menu_items[SMAC_UI_MENU_EDITOR]);
    }
    CHECK(ui->screen == SMAC_UI_SCREEN_EDITOR);
}

static void editor_ui_confirm(smac_ui_state *ui, smac_world *w, smac_seats *seats,
                              int dev, const smac_ui_layout *lay)
{
    CHECK(ui->screen == SMAC_UI_SCREEN_TEXT_ENTRY);
    int scenario_load = ui->text_purpose == SMAC_UI_TEXT_EDITOR_SAVE && ui->text_target_id == 1;
    if (smac_seats_device(seats, dev)->kind == SMAC_DEV_CONTROLLER) {
        editor_ui_press(ui, w, seats, dev, SMAC_CMD_CONTEXT);
        editor_ui_press(ui, w, seats, dev, SMAC_CMD_CURSOR_RIGHT);
        editor_ui_press(ui, w, seats, dev, SMAC_CMD_CURSOR_RIGHT);
        editor_ui_press(ui, w, seats, dev, SMAC_CMD_SELECT);
    } else {
        editor_ui_click(ui, w, seats, dev, lay->text_btns[2]);
    }
    CHECK(ui->screen == SMAC_UI_SCREEN_EDITOR ||
          (scenario_load && ui->screen == SMAC_UI_SCREEN_HANDOVER));
}

static void check_faction_payload(const smac_faction *actual, const smac_faction *expected)
{
    CHECK(actual);
    CHECK(!strcmp(actual->section_key, expected->section_key));
    CHECK(!strcmp(actual->formal_name, expected->formal_name));
    CHECK(!strcmp(actual->leader_name, expected->leader_name));
    for (size_t i = 0; i < COUNT(expected->ai); ++i)
        CHECK(actual->ai[i] == expected->ai[i]);
    const smac_faction_pref *actual_prefs[] = {&actual->favored, &actual->aversion};
    const smac_faction_pref *expected_prefs[] = {&expected->favored, &expected->aversion};
    for (size_t i = 0; i < COUNT(expected_prefs); ++i) {
        CHECK(!strcmp(actual_prefs[i]->category, expected_prefs[i]->category));
        CHECK(!strcmp(actual_prefs[i]->model, expected_prefs[i]->model));
        CHECK(!strcmp(actual_prefs[i]->emphasis, expected_prefs[i]->emphasis));
    }
    CHECK(actual->mod_count == expected->mod_count);
    for (size_t i = 0; i < expected->mod_count; ++i) {
        CHECK(!strcmp(actual->mods[i].kind, expected->mods[i].kind));
        CHECK(!strcmp(actual->mods[i].value, expected->mods[i].value));
    }
    CHECK(actual->base_name_count == expected->base_name_count);
    CHECK(actual->water_base_name_count == expected->water_base_name_count);
    for (size_t i = 0; i < expected->base_name_count; ++i)
        CHECK(!strcmp(actual->base_names[i], expected->base_names[i]));
    for (size_t i = 0; i < expected->water_base_name_count; ++i)
        CHECK(!strcmp(actual->water_base_names[i], expected->water_base_names[i]));
}

enum { NATIVE_CHECKSUM_BYTES = 8 };

static void rewrite_native_checksum(uint8_t *data, size_t len)
{
    size_t end = len - NATIVE_CHECKSUM_BYTES;
    struct smac_replay hash;
    smac_replay_init(&hash);
    smac_replay_mix_mem(&hash, data, end);
    uint64_t digest = smac_replay_digest(&hash);
    for (size_t i = 0; i < NATIVE_CHECKSUM_BYTES; ++i)
        data[end + i] = (uint8_t)(digest >> (8u * i));
}

static void check_native_v8(smac_world *w)
{
    uint8_t *data = NULL;
    size_t len = 0;
    uint64_t hash = smac_world_hash(w);
    CHECK(!smac_world_save_native(w, &data, &len));
    CHECK(len > SMAC_SIM_NATIVE_MAGIC_LEN + 4u + NATIVE_CHECKSUM_BYTES);
    CHECK(data[SMAC_SIM_NATIVE_MAGIC_LEN] == 12 && data[len - NATIVE_CHECKSUM_BYTES - 4] == 0 && data[len - NATIVE_CHECKSUM_BYTES - 3] == 0 && data[len - NATIVE_CHECKSUM_BYTES - 2] == 0 && data[len - NATIVE_CHECKSUM_BYTES - 1] == 0);
    /* Drop the custom faction mask, scenario marker and two option bytes. */
    len = strip_v12_native_fields(data, len, w) - 4;
    data[SMAC_SIM_NATIVE_MAGIC_LEN] = 8;
    rewrite_native_checksum(data, len);
    CHECK(!smac_world_load_native(data, len, w->rules, w));
    CHECK(smac_world_hash(w) == hash);
    for (size_t i = 0; i < COUNT(w->custom_factions); ++i)
        CHECK(!w->custom_factions[i]);
    smac_replay_mix_u64(&replay, 6, hash);
    free(data);
}

static void check_malformed_native_factions(smac_world *w)
{
    uint8_t *data = NULL;
    char *blob = NULL;
    size_t len = 0, blob_len = 0;
    CHECK(!smac_world_save_native(w, &data, &len));
    CHECK(!smac_faction_serialize(w->custom_factions[1], &blob, &blob_len));
    const size_t header = 2u * SMAC_RULES_MAX_ID + 4u;
    CHECK(len > NATIVE_CHECKSUM_BYTES + blob_len + header);
    const size_t text = len - NATIVE_CHECKSUM_BYTES - 3 - blob_len;
    const size_t mask = text - header - 1;
    CHECK(data[mask] == 0x02 && data[len - NATIVE_CHECKSUM_BYTES - 3] == 0 && data[len - NATIVE_CHECKSUM_BYTES - 2] == 0 && data[len - NATIVE_CHECKSUM_BYTES - 1] == 0 && !memcmp(data + text, blob, blob_len));
    const char *section_end = strchr(blob, '\n');
    CHECK(section_end && section_end[1] == w->factions[1].formal_name[0]);
    const size_t formal = text + (size_t)(section_end + 1 - blob);
    CHECK(!w->factions[7].active);

    uint8_t *bad = malloc(len + 1);
    CHECK(bad);
    uint8_t before[sizeof *w];
    memcpy(before, w, sizeof before);
    uint64_t hash = smac_world_hash(w);
    enum { SLOT_ZERO, INACTIVE, TRUNCATED, CORRUPT_TXT, IDENTITY, EXTRA, CASE_COUNT };
    for (int i = 0; i < CASE_COUNT; ++i) {
        size_t bad_len = len;
        memcpy(bad, data, len);
        switch (i) {
        case SLOT_ZERO: bad[mask] |= 0x01; break;
        case INACTIVE: bad[mask] = 0x80; break;
        case TRUNCATED: --bad_len; break;
        case CORRUPT_TXT: bad[text] = 0; break;
        case IDENTITY: bad[formal] = bad[formal] == 'X' ? 'Y' : 'X'; break;
        case EXTRA: bad[len - NATIVE_CHECKSUM_BYTES] = 0; ++bad_len; break;
        }
        rewrite_native_checksum(bad, bad_len);
        CHECK(smac_world_load_native(bad, bad_len, w->rules, w) == -1);
        CHECK(!memcmp(before, w, sizeof before) && smac_world_hash(w) == hash);
    }
    free(bad);
    free(blob);
    free(data);
}

static void submit_editor_text(smac_ui_state *ui, smac_world *w, smac_seats *seats,
                               smac_ui_text_purpose purpose,
                               uint32_t target, const char *name, const char *status)
{
    ui->screen = SMAC_UI_SCREEN_TEXT_ENTRY;
    ui->text_purpose = (uint8_t)purpose;
    ui->text_target_id = target;
    CHECK(strlen(name) < sizeof ui->text_buf);
    strcpy(ui->text_buf, name);
    CHECK(smac_ui_editor_submit_text(ui, w, seats) == 1);
    CHECK(ui->screen == SMAC_UI_SCREEN_EDITOR && !strcmp(ui->status_msg, status));
}

static void test_custom_faction_ui_and_native(void)
{
    smac_faction custom = {0}, replacement = {0}, parsed = {0};
    const char *const custom_land[] = {"Copper Ridge", "Copper Vale"};
    const char *const custom_water[] = {"Copper Shoal", "Copper Reach"};
    const char *const replacement_land[] = {"Quartz Basin", "Quartz Hill"};
    const char *const replacement_water[] = {"Quartz Bank", "Quartz Deep"};
    const int32_t custom_ai[] = {-1, 0, 0, 1, 0};
    const int32_t replacement_ai[] = {1, 1, 0, 0, 1};
    CHECK(!smac_faction_init_default(&custom, "COPPER", "Copper League", "First Leader"));
    custom.mods[0] = (smac_faction_mod){"SOCIAL", "++ECONOMY"};
    custom.mods[1] = (smac_faction_mod){"SOCIAL", "+RESEARCH"};
    custom.mod_count = 2;
    custom.favored = (smac_faction_pref){"Economics", "Free Market", "ECONOMY"};
    custom.aversion = (smac_faction_pref){"Values", "Power", "SUPPORT"};
    memcpy(custom.ai, custom_ai, sizeof custom.ai);
    CHECK(!smac_faction_set_base_names(&custom, custom_land, COUNT(custom_land),
                                       custom_water, COUNT(custom_water)));

    CHECK(!smac_faction_init_default(&replacement, "QUARTZ", "Quartz Union", "Second Leader"));
    replacement.mods[0] = (smac_faction_mod){"SOCIAL", "--ECONOMY"};
    replacement.mods[1] = (smac_faction_mod){"SOCIAL", "+INDUSTRY"};
    replacement.mod_count = 2;
    replacement.favored = (smac_faction_pref){"Values", "Wealth", "INDUSTRY"};
    replacement.aversion = (smac_faction_pref){"Economics", "Green", "PLANET"};
    memcpy(replacement.ai, replacement_ai, sizeof replacement.ai);
    CHECK(!smac_faction_set_base_names(&replacement, replacement_land, COUNT(replacement_land),
                                       replacement_water, COUNT(replacement_water)));

    smac_world w = {0};
    generated(&w, 0x02);
    check_native_v8(&w);
    CHECK(!smac_editor_clear_entities(&w));
    CHECK(!smac_editor_set_active_faction(&w, 1));
    CHECK(!smac_editor_set_elevation(&w, 8, 16, 0, 4));
    CHECK(!smac_editor_set_elevation(&w, 14, 16, 0, 4));
    uint32_t existing, colony, founded;
    size_t base_idx, founded_idx;
    CHECK(!smac_editor_place_base(&w, 1, 8, 16, "Fixture Base", 2, &existing));
    CHECK(!smac_sim_find_base_index(&w, existing, &base_idx));
    CHECK(!smac_editor_spawn_unit(&w, 1, COLONY, 14, 16, 0, &colony));
    CHECK(!smac_editor_set_faction_rules(&w, 1, &custom));
    w.factions[1].hotseat_seat = 1;
    smac_sim_sync_active_seat(&w);

    smac_seats seats;
    smac_seats_init(&seats);
    int dev = smac_seats_register(&seats, SMAC_DEV_MOUSE_KB, "Editor", 1);
    CHECK(dev >= 0);
    smac_seats_adopt(&seats, dev, 1);
    smac_ui_state ui;
    smac_ui_layout lay;
    smac_ui_init(&ui, &w, &seats, 800, 600);
    smac_ui_compute_layout_for_ui(&ui, 800, 600, &lay);
    editor_ui_open(&ui, &w, &seats, dev, &lay);
    ui.editor_target_faction = 1;

    const smac_ui_text_purpose purposes[] = {
        SMAC_UI_TEXT_EDITOR_FACTION_NAME, SMAC_UI_TEXT_EDITOR_LEADER_NAME,
    };
    const char *const names[] = {"Copper Assembly", "Commander Copper"};
    char *identities[] = {custom.formal_name, custom.leader_name};
    for (size_t i = 0; i < COUNT(purposes); ++i) {
        char prior[SMAC_RULES_MAX_NAME];
        strcpy(prior, identities[i]);
        uint64_t before = smac_world_hash(&w);
        for (unsigned attempt = 0; attempt < 2; ++attempt) {
            submit_editor_text(&ui, &w, &seats, purposes[i], 1, names[i], "Applied");
            strcpy(identities[i], names[i]);
            check_faction_payload(w.custom_factions[1], &custom);
            CHECK(!strcmp(w.factions[1].formal_name, custom.formal_name));
            CHECK(!strcmp(w.factions[1].leader_name, custom.leader_name));
            if (!attempt) {
                editor_ui_click(&ui, &w, &seats, dev, lay.editor_btns[2]);
                CHECK(!strcmp(ui.status_msg, "Undone") && smac_world_hash(&w) == before);
                strcpy(identities[i], prior);
                check_faction_payload(w.custom_factions[1], &custom);
                CHECK(!strcmp(w.factions[1].formal_name, custom.formal_name));
                CHECK(!strcmp(w.factions[1].leader_name, custom.leader_name));
            }
        }
    }

    const char *tmp = getenv("TMPDIR");
    char tmpdir[256], export_path[sizeof tmpdir + 16], reload_path[sizeof export_path];
    int n = snprintf(tmpdir, sizeof tmpdir, "%s/smac-faction-XXXXXX",
                     tmp && *tmp ? tmp : "/srv/storage/tmp");
    CHECK(n > 0 && (size_t)n < sizeof tmpdir && mkdtemp(tmpdir));
    snprintf(export_path, sizeof export_path, "%s/EXPORT.txt", tmpdir);
    snprintf(reload_path, sizeof reload_path, "%s/QUARTZ.txt", tmpdir);
    CHECK(!smac_ui_set_save_dir(&ui, tmpdir));
    submit_editor_text(&ui, &w, &seats, SMAC_UI_TEXT_EDITOR_FACTION_SAVE, 0, "EXPORT", "File saved");
    FILE *fp = fopen(export_path, "rb");
    CHECK(fp && !fseek(fp, 0, SEEK_END));
    long file_len = ftell(fp);
    CHECK(file_len > 0 && file_len <= SMAC_TXT_MAX_FILE_BYTES && !fseek(fp, 0, SEEK_SET));
    uint8_t *exported = malloc((size_t)file_len);
    CHECK(exported && fread(exported, 1, (size_t)file_len, fp) == (size_t)file_len);
    CHECK(!fclose(fp));
    CHECK(!unlink(export_path));
    smac_txt_doc doc = {0};
    CHECK(!smac_txt_parse(exported, (size_t)file_len, &doc) && doc.section_count);
    CHECK(!smac_faction_parse_text("EXPORT", doc.sections[0].name, exported, (size_t)file_len, &parsed));
    CHECK(!strcmp(parsed.file_stem, "EXPORT"));
    check_faction_payload(&parsed, &custom);
    smac_txt_free(&doc);
    smac_faction_free(&parsed);
    free(exported);

    char *serialized = NULL;
    size_t len = 0;
    CHECK(!smac_faction_serialize(&replacement, &serialized, &len));
    fp = fopen(reload_path, "wb");
    CHECK(fp && fwrite(serialized, 1, len, fp) == len);
    CHECK(!fclose(fp));
    free(serialized);

    uint64_t before_reload = smac_world_hash(&w);
    int32_t before_energy = w.bases[base_idx].energy_net;
    CHECK(smac_world_faction_social(&w, 1, SMAC_SOCIO_ECONOMY) == 2);
    submit_editor_text(&ui, &w, &seats, SMAC_UI_TEXT_EDITOR_FACTION_SAVE, 1, "QUARTZ", "Applied");
    CHECK(!unlink(reload_path));
    CHECK(!rmdir(tmpdir));
    CHECK(smac_world_faction_rules(&w, 1) == w.custom_factions[1]);
    check_faction_payload(smac_world_faction_rules(&w, 1), &replacement);
    CHECK(!strcmp(w.factions[1].file_stem, replacement.file_stem));
    CHECK(!strcmp(w.factions[1].formal_name, replacement.formal_name));
    CHECK(!strcmp(w.factions[1].leader_name, replacement.leader_name));
    CHECK(smac_world_faction_social(&w, 1, SMAC_SOCIO_ECONOMY) == -2);
    CHECK(w.bases[base_idx].energy_net < before_energy);
    CHECK(!smac_world_found_base(&w, colony, NULL, &founded));
    CHECK(!smac_sim_find_base_index(&w, founded, &founded_idx));
    CHECK(!strcmp(w.bases[founded_idx].name, replacement_land[0]));

    uint64_t custom_hash = smac_world_hash(&w);
    smac_faction *saved = w.custom_factions[1];
    w.custom_factions[1] = NULL;
    uint64_t default_hash = smac_world_hash(&w);
    w.custom_factions[1] = saved;
    CHECK(custom_hash != default_hash);
    native_roundtrip(&w);
    CHECK(smac_world_hash(&w) == custom_hash);
    check_faction_payload(w.custom_factions[1], &replacement);
    check_malformed_native_factions(&w);
    smac_replay_mix_u64(&replay, 7, custom_hash);

    editor_ui_click(&ui, &w, &seats, dev, lay.editor_btns[2]);
    CHECK(!strcmp(ui.status_msg, "Undone") && smac_world_hash(&w) == before_reload);
    check_faction_payload(w.custom_factions[1], &custom);
    CHECK(!strcmp(w.factions[1].file_stem, custom.file_stem));
    CHECK(!strcmp(w.factions[1].formal_name, custom.formal_name));
    CHECK(!strcmp(w.factions[1].leader_name, custom.leader_name));
    CHECK(w.bases[base_idx].energy_net == before_energy);
    smac_replay_mix_u64(&replay, 8, smac_world_hash(&w));
    smac_ui_free(&ui);
    smac_world_free(&w);
    smac_faction_free(&replacement);
    smac_faction_free(&custom);
}

static void test_editor_ui_all_input_modes(void)
{
    static const smac_device_kind kinds[] = {
        SMAC_DEV_MOUSE_KB, SMAC_DEV_CONTROLLER, SMAC_DEV_TOUCH
    };
    uint32_t *fb = malloc(800u * 600u * sizeof *fb);
    CHECK(fb);
    for (size_t i = 0; i < COUNT(kinds); ++i) {
        smac_device_kind kind = kinds[i];
        int pad = kind == SMAC_DEV_CONTROLLER;
        const char *tmp = getenv("TMPDIR");
        char tmpdir[256], save_path[sizeof tmpdir + 16];
        char map_path[sizeof save_path], faction_path[sizeof save_path];
        int n = snprintf(tmpdir, sizeof tmpdir, "%s/smac-editor-XXXXXX",
                         tmp && *tmp ? tmp : "/srv/storage/tmp");
        CHECK(n > 0 && (size_t)n < sizeof tmpdir && mkdtemp(tmpdir));
        snprintf(save_path, sizeof save_path, "%s/SCEN1.smac", tmpdir);
        snprintf(map_path, sizeof map_path, "%s/MAP1.MP", tmpdir);
        snprintf(faction_path, sizeof faction_path, "%s/FACTION.txt", tmpdir);

        smac_world w = {0};
        generated(&w, 0x02);
        w.factions[1].hotseat_seat = 1;
        smac_seats seats;
        smac_seats_init(&seats);
        int dev = smac_seats_register(&seats, kind, "Ed", 1);
        CHECK(dev >= 0);
        smac_seats_adopt(&seats, dev, 1);
        smac_ui_state ui;
        smac_ui_layout lay;
        smac_iso_assets assets = {0};
        smac_ui_init(&ui, &w, &seats, 800, 600);
        CHECK(!smac_ui_set_save_dir(&ui, tmpdir));
        smac_ui_compute_layout_for_ui(&ui, 800, 600, &lay);
        editor_ui_open(&ui, &w, &seats, dev, &lay);

        if (pad) {
            for (unsigned row = 0; row < 4; ++row)
                editor_ui_press(&ui, &w, &seats, dev, SMAC_CMD_CURSOR_DOWN);
            editor_ui_press(&ui, &w, &seats, dev, SMAC_CMD_CURSOR_RIGHT);
            for (unsigned row = 0; row < 2; ++row)
                editor_ui_press(&ui, &w, &seats, dev, SMAC_CMD_CURSOR_DOWN);
        } else {
            editor_ui_click(&ui, &w, &seats, dev, lay.editor_next[4]);
        }
        CHECK(ui.editor_omniscient);
        CHECK(!smac_ui_render(&ui, &w, &assets, fb, 800, 600));
        CHECK(!smac_ui_render(&ui, &w, &assets, fb, 320, 240));
        smac_ui_resize(&ui, 800, 600);

        if (pad) {
            editor_ui_press(&ui, &w, &seats, dev, SMAC_CMD_CURSOR_DOWN);
            editor_ui_press(&ui, &w, &seats, dev, SMAC_CMD_CURSOR_LEFT);
            editor_ui_press(&ui, &w, &seats, dev, SMAC_CMD_CURSOR_DOWN);
            editor_ui_press(&ui, &w, &seats, dev, SMAC_CMD_CURSOR_RIGHT);
            editor_ui_press(&ui, &w, &seats, dev, SMAC_CMD_CONTEXT);
            editor_ui_press(&ui, &w, &seats, dev, SMAC_CMD_CONTEXT);
            editor_ui_press(&ui, &w, &seats, dev, SMAC_CMD_CURSOR_RIGHT);
            editor_ui_press(&ui, &w, &seats, dev, SMAC_CMD_SELECT);
        } else {
            editor_ui_click(&ui, &w, &seats, dev, lay.editor_prev[1]);
            editor_ui_click(&ui, &w, &seats, dev, lay.editor_next[2]);
            editor_ui_click(&ui, &w, &seats, dev, lay.editor_btns[1]);
        }
        CHECK(ui.editor_brush_val == 7 && ui.editor_brush_radius == 1);
        CHECK(ui.screen == SMAC_UI_SCREEN_MAP && ui.editor_paint_mode == 1);
        uint64_t h0 = smac_world_hash(&w);
        CHECK(editor_ui_send(&ui, &w, &seats, dev, SMAC_CMD_PAN, 0, 0, 4, 2, 0) == 1);
        CHECK(editor_ui_send(&ui, &w, &seats, dev, SMAC_CMD_ZOOM, 0, 0, 0, 0, 1.25f) == 1);
        CHECK(smac_world_hash(&w) == h0);
        if (pad)
            editor_ui_press(&ui, &w, &seats, dev, SMAC_CMD_SELECT);
        else
            editor_ui_click(&ui, &w, &seats, dev, (smac_ui_rect){400, 300, 1, 1});
        uint64_t h1 = smac_world_hash(&w);
        CHECK(h1 != h0);
        editor_ui_press(&ui, &w, &seats, dev, SMAC_CMD_MENU);
        CHECK(ui.screen == SMAC_UI_SCREEN_EDITOR && !ui.editor_paint_mode);

        if (pad)
            editor_ui_press(&ui, &w, &seats, dev, SMAC_CMD_CURSOR_RIGHT);
        for (unsigned j = 0; j < 2; ++j) {
            if (pad)
                editor_ui_press(&ui, &w, &seats, dev, SMAC_CMD_SELECT);
            else
                editor_ui_click(&ui, &w, &seats, dev, lay.editor_btns[2]);
            CHECK(smac_world_hash(&w) == (j ? h1 : h0));
        }

        if (pad) {
            editor_ui_press(&ui, &w, &seats, dev, SMAC_CMD_CURSOR_RIGHT);
            editor_ui_press(&ui, &w, &seats, dev, SMAC_CMD_SELECT);
        } else {
            editor_ui_click(&ui, &w, &seats, dev, lay.editor_btns[3]);
        }
        editor_ui_confirm(&ui, &w, &seats, dev, &lay);
        CHECK(!access(save_path, F_OK));

        if (pad) {
            editor_ui_press(&ui, &w, &seats, dev, SMAC_CMD_CURSOR_UP);
            for (unsigned row = ui.editor_row; row < 5; ++row)
                editor_ui_press(&ui, &w, &seats, dev, SMAC_CMD_CURSOR_DOWN);
            editor_ui_press(&ui, &w, &seats, dev, SMAC_CMD_SELECT);
        } else {
            smac_ui_rect row = lay.editor_prev[5];
            editor_ui_click(&ui, &w, &seats, dev, (smac_ui_rect){row.x - 1, row.y, 1, row.h});
        }
        editor_ui_confirm(&ui, &w, &seats, dev, &lay);
        FILE *fp = fopen(map_path, "rb");
        CHECK(fp && !fseek(fp, 0, SEEK_END));
        long len = ftell(fp);
        CHECK(len > 0 && len <= SMAC_MAP_MAX_FILE_BYTES && !fseek(fp, 0, SEEK_SET));
        uint8_t *data = malloc((size_t)len);
        CHECK(data && fread(data, 1, (size_t)len, fp) == (size_t)len);
        CHECK(!fclose(fp));
        smac_map map = {0};
        CHECK(!smac_map_decode(data, (size_t)len, &map));
        smac_map_free(&map);
        free(data);

        if (pad) {
            editor_ui_press(&ui, &w, &seats, dev, SMAC_CMD_CONTEXT);
            editor_ui_press(&ui, &w, &seats, dev, SMAC_CMD_CURSOR_LEFT);
            editor_ui_press(&ui, &w, &seats, dev, SMAC_CMD_SELECT);
            editor_ui_press(&ui, &w, &seats, dev, SMAC_CMD_CURSOR_UP);
        } else {
            editor_ui_click(&ui, &w, &seats, dev, lay.editor_tabs[3]);
        }
        CHECK(ui.editor_tab == 3);
        for (unsigned row = 4; row <= 5; ++row) {
            if (pad) {
                editor_ui_press(&ui, &w, &seats, dev,
                                row == 4 ? SMAC_CMD_CURSOR_UP : SMAC_CMD_CURSOR_DOWN);
                editor_ui_press(&ui, &w, &seats, dev, SMAC_CMD_SELECT);
            } else {
                smac_ui_rect prev = lay.editor_prev[row];
                editor_ui_click(&ui, &w, &seats, dev, (smac_ui_rect){prev.x - 1, prev.y, 1, prev.h});
            }
            editor_ui_confirm(&ui, &w, &seats, dev, &lay);
            CHECK(!access(faction_path, F_OK));
        }
        CHECK(!strcmp(ui.status_msg, "Applied"));

        if (pad) {
            editor_ui_press(&ui, &w, &seats, dev, SMAC_CMD_CONTEXT);
            editor_ui_press(&ui, &w, &seats, dev, SMAC_CMD_CONTEXT);
            editor_ui_press(&ui, &w, &seats, dev, SMAC_CMD_CURSOR_RIGHT);
            editor_ui_press(&ui, &w, &seats, dev, SMAC_CMD_SELECT);
        } else {
            editor_ui_click(&ui, &w, &seats, dev, lay.editor_btns[4]);
        }
        editor_ui_confirm(&ui, &w, &seats, dev, &lay);
        CHECK(smac_world_hash(&w) == h1);
        if (pad) {
            editor_ui_press(&ui, &w, &seats, dev, SMAC_CMD_CURSOR_RIGHT);
            editor_ui_press(&ui, &w, &seats, dev, SMAC_CMD_SELECT);
        } else {
            editor_ui_click(&ui, &w, &seats, dev, lay.editor_btns[5]);
        }
        CHECK(ui.screen == SMAC_UI_SCREEN_MAP && !ui.editor_paint_mode && !ui.editor_omniscient);
        play_turns(&w, 2);
        smac_replay_mix_u64(&replay, 5, smac_world_hash(&w));

        CHECK(!unlink(save_path));
        CHECK(!unlink(map_path));
        CHECK(!unlink(faction_path));
        CHECK(!rmdir(tmpdir));
        smac_ui_free(&ui);
        smac_iso_assets_free(&assets);
        smac_world_free(&w);
    }
    free(fb);

    smac_world w = {0};
    generated(&w, 0x06);
    w.factions[1].hotseat_seat = 1;
    w.factions[2].hotseat_seat = 2;
    smac_seats seats;
    smac_seats_init(&seats);
    int pad1 = smac_seats_register(&seats, SMAC_DEV_CONTROLLER, "Pad 1", 1);
    int pad2 = smac_seats_register(&seats, SMAC_DEV_CONTROLLER, "Pad 2", 2);
    CHECK(pad1 >= 0 && pad2 >= 0);
    smac_seats_adopt(&seats, pad1, 1);
    smac_seats_adopt(&seats, pad2, 2);
    smac_ui_state ui;
    smac_ui_layout lay;
    smac_ui_init(&ui, &w, &seats, 800, 600);
    CHECK(ui.screen == SMAC_UI_SCREEN_HANDOVER);
    editor_ui_press(&ui, &w, &seats, pad1, SMAC_CMD_SELECT);
    smac_ui_compute_layout_for_ui(&ui, 800, 600, &lay);
    editor_ui_open(&ui, &w, &seats, pad1, &lay);
    CHECK(editor_ui_send(&ui, &w, &seats, pad2, SMAC_CMD_SELECT, 0, 0, 0, 0, 0) == 0);
    smac_ui_scrub_drafts(&ui);
    CHECK(!ui.editor_paint_mode && !ui.editor_omniscient && !ui.editor_undo_buf && !ui.editor_redo_buf);
    smac_ui_free(&ui);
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

static int has_mp_ext(const char *path)
{
    size_t len = strlen(path);
    if (len < 3) return 0;
    const char *ext = path + len - 3;
    return ext[0] == '.' && (ext[1] == 'm' || ext[1] == 'M') &&
           (ext[2] == 'p' || ext[2] == 'P');
}

static void test_owner_editor_roundtrip(void)
{
    const char *dir = getenv("SMAC_OWNER_DIR");
    if (!dir || !*dir) return;

    smac_vfs *vfs = smac_vfs_open(dir, NULL);
    CHECK(vfs);
    const char *rules_path = path_for_hash(vfs, UINT64_C(0x1685918632c7e40f));
    CHECK(rules_path);

    smac_map first_mp = {0};
    size_t found_mp = 0;
    for (size_t i = 0; i < smac_vfs_count(vfs); ++i) {
        const char *p = smac_vfs_entry_path(vfs, i);
        if (!has_mp_ext(p)) continue;

        uint8_t *data = NULL;
        size_t len = 0;
        CHECK(!smac_vfs_read_file(vfs, p, SMAC_MAP_MAX_FILE_BYTES, &data, &len));
        smac_map mp = {0};
        map_reencode(data, len, &mp);
        if (found_mp == 0) first_mp = mp;
        else smac_map_free(&mp);
        ++found_mp;
        free(data);
    }
    CHECK(found_mp > 0);

    smac_rules owner_rules = {0};
    CHECK(!smac_rules_load(vfs, rules_path, &owner_rules));
    for (size_t i = 0; i < owner_rules.faction_count; ++i) {
        const smac_faction *faction = &owner_rules.factions[i];
        char *serialized = NULL;
        size_t len = 0;
        smac_txt_doc doc = {0};
        smac_faction parsed = {0};
        CHECK(!smac_faction_serialize(faction, &serialized, &len));
        CHECK(!smac_txt_parse((const uint8_t *)serialized, len, &doc) && doc.section_count);
        CHECK(!smac_faction_parse_text(faction->file_stem, doc.sections[0].name,
                                       (const uint8_t *)serialized, len, &parsed));
        CHECK(!smac_faction_validate(&owner_rules, &parsed));
        smac_faction_free(&parsed);
        smac_txt_free(&doc);
        free(serialized);
    }
    smac_faction cust = {0};
    CHECK(!smac_faction_init_default(&cust, "CUSTOWN", "Custom Owners", "Owner Leader"));
    CHECK(!smac_rules_replace_faction(&owner_rules, 0, &cust));
    CHECK(!smac_rules_validate(&owner_rules));

    smac_world w = {0};
    CHECK(!smac_world_init_from_map(&w, &owner_rules, &first_mp, UINT64_C(0x12345), 0x02));
    CHECK(!smac_editor_set_elevation(&w, 10, 16, 0, 5));
    CHECK(!smac_editor_place_base(&w, 1, 10, 16, "Owner Scenario Base", 2, NULL));
    CHECK(!smac_editor_set_faction_rules(&w, 1, &cust));
    smac_faction_free(&cust);
    native_roundtrip(&w);
    play_turns(&w, 3);

    smac_world_free(&w);
    smac_map_free(&first_mp);
    smac_rules_free(&owner_rules);
    smac_vfs_close(vfs);
}

static void test_editor_hotseat_handover_and_seats(void)
{
    /* A: Rules / Side must hide the outgoing player's editor state. */
    smac_world w = {0};
    generated(&w, 0x06);
    w.factions[1].hotseat_seat = 1;
    w.factions[2].hotseat_seat = 2;
    CHECK(!smac_editor_set_active_faction(&w, 1));
    CHECK(w.active_faction == 1);
    smac_seats seats;
    smac_seats_init(&seats);
    int dev1 = smac_seats_register(&seats, SMAC_DEV_MOUSE_KB, "Player 1", 1);
    int dev2 = smac_seats_register(&seats, SMAC_DEV_MOUSE_KB, "Player 2", 2);
    CHECK(dev1 >= 0 && dev2 >= 0);
    CHECK(!smac_seats_set_shared(&seats, dev1, 0));
    CHECK(!smac_seats_set_shared(&seats, dev2, 0));
    smac_seats_adopt(&seats, dev1, 1);
    smac_seats_adopt(&seats, dev2, 2);
    smac_ui_state ui;
    smac_ui_layout lay;
    smac_ui_init(&ui, &w, &seats, 800, 600);
    CHECK(ui.screen == SMAC_UI_SCREEN_HANDOVER && ui.pending_faction == 1);
    editor_ui_press(&ui, &w, &seats, dev1, SMAC_CMD_SELECT);
    CHECK(ui.screen == SMAC_UI_SCREEN_MAP && ui.viewer_faction == 1 && seats.active_player == 1);
    smac_ui_compute_layout_for_ui(&ui, 800, 600, &lay);
    editor_ui_open(&ui, &w, &seats, dev1, &lay);
    ui.editor_omniscient = 1;
    editor_ui_click(&ui, &w, &seats, dev1, lay.editor_tabs[2]);
    editor_ui_click(&ui, &w, &seats, dev1,
                    (smac_ui_rect){lay.editor_prev[5].x - 20, lay.editor_prev[5].y,
                                   16, lay.editor_prev[5].h});
    CHECK(w.active_faction == 2);
    CHECK(ui.screen == SMAC_UI_SCREEN_HANDOVER && ui.pending_faction == 2);
    CHECK(ui.viewer_faction == 0 && ui.editor_omniscient == 0);
    CHECK(ui.editor_undo_buf == NULL && ui.editor_redo_buf == NULL);
    CHECK(seats.active_player == 0);
    uint32_t *fb = malloc(800u * 600u * sizeof *fb);
    CHECK(fb);
    smac_iso_assets assets = {0};
    CHECK(smac_ui_render(&ui, &w, &assets, fb, 800, 600) == 0 && fb[0] == 0x141A24FFu);
    CHECK(editor_ui_send(&ui, &w, &seats, dev1, SMAC_CMD_SELECT, 0, 0, 0, 0, 0) == 0);
    CHECK(ui.screen == SMAC_UI_SCREEN_HANDOVER && ui.viewer_faction == 0);
    CHECK(editor_ui_send(&ui, &w, &seats, dev2, SMAC_CMD_SELECT, 0, 0, 0, 0, 0) == 1);
    CHECK(ui.screen == SMAC_UI_SCREEN_MAP && ui.viewer_faction == 2 && seats.active_player == 2);

    /* B: Loading a scenario through text entry requires a fresh handover. */
    const char *tmp = getenv("TMPDIR");
    char tmpdir[256], path[sizeof tmpdir + 16];
    int n = snprintf(tmpdir, sizeof tmpdir, "%s/smac-handover-XXXXXX",
                     tmp && *tmp ? tmp : "/srv/storage/tmp");
    CHECK(n > 0 && (size_t)n < sizeof tmpdir && mkdtemp(tmpdir));
    CHECK(!smac_ui_set_save_dir(&ui, tmpdir));
    editor_ui_open(&ui, &w, &seats, dev2, &lay);
    editor_ui_click(&ui, &w, &seats, dev2, lay.editor_btns[3]);
    editor_ui_confirm(&ui, &w, &seats, dev2, &lay);
    CHECK(ui.screen == SMAC_UI_SCREEN_EDITOR && ui.viewer_faction == 2);
    n = snprintf(path, sizeof path, "%s/SCEN1.smac", tmpdir);
    CHECK(n > 0 && (size_t)n < sizeof path && !access(path, F_OK));
    ui.editor_omniscient = 1;
    editor_ui_click(&ui, &w, &seats, dev2, lay.editor_btns[4]);
    editor_ui_confirm(&ui, &w, &seats, dev2, &lay);
    CHECK(ui.screen == SMAC_UI_SCREEN_HANDOVER && ui.pending_faction == 2);
    CHECK(ui.viewer_faction == 0 && ui.editor_omniscient == 0 && seats.active_player == 0);
    CHECK(smac_ui_render(&ui, &w, &assets, fb, 800, 600) == 0 && fb[0] == 0x141A24FFu);
    CHECK(editor_ui_send(&ui, &w, &seats, dev1, SMAC_CMD_SELECT, 0, 0, 0, 0, 0) == 0);
    CHECK(ui.screen == SMAC_UI_SCREEN_HANDOVER && ui.viewer_faction == 0);
    CHECK(editor_ui_send(&ui, &w, &seats, dev2, SMAC_CMD_SELECT, 0, 0, 0, 0, 0) == 1);
    CHECK(ui.screen == SMAC_UI_SCREEN_MAP && ui.viewer_faction == 2 && seats.active_player == 2);
    CHECK(!unlink(path));
    CHECK(!rmdir(tmpdir));
    smac_replay_mix_u64(&replay, 10, smac_world_hash(&w));
    smac_ui_free(&ui);
    smac_world_free(&w);

    /* C: An unassigned single-player device must enter reconnect on load. */
    w = (smac_world){0};
    generated(&w, 0x02);
    w.factions[1].hotseat_seat = 1;
    n = snprintf(tmpdir, sizeof tmpdir, "%s/smac-reconnect-XXXXXX",
                 tmp && *tmp ? tmp : "/srv/storage/tmp");
    CHECK(n > 0 && (size_t)n < sizeof tmpdir && mkdtemp(tmpdir));
    smac_seats_init(&seats);
    dev1 = smac_seats_register(&seats, SMAC_DEV_MOUSE_KB, "Player 1", 1);
    CHECK(dev1 >= 0);
    CHECK(!smac_seats_set_shared(&seats, dev1, 0));
    smac_seats_adopt(&seats, dev1, 1);
    smac_ui_init(&ui, &w, &seats, 800, 600);
    CHECK(!smac_ui_set_save_dir(&ui, tmpdir));
    submit_editor_text(&ui, &w, &seats, SMAC_UI_TEXT_EDITOR_SAVE, 0, "SP1", "File saved");
    smac_seats_adopt(&seats, dev1, 0);
    ui.screen = SMAC_UI_SCREEN_TEXT_ENTRY;
    ui.text_purpose = SMAC_UI_TEXT_EDITOR_SAVE;
    ui.text_target_id = 1;
    strcpy(ui.text_buf, "SP1");
    CHECK(smac_ui_editor_submit_text(&ui, &w, &seats) == 1);
    CHECK(ui.screen == SMAC_UI_SCREEN_RECONNECT && ui.viewer_faction == 0 && seats.active_player == 0);
    CHECK(smac_ui_render(&ui, &w, &assets, fb, 800, 600) == 0 && fb[0] == 0x141A24FFu);
    n = snprintf(path, sizeof path, "%s/SP1.smac", tmpdir);
    CHECK(n > 0 && (size_t)n < sizeof path);
    CHECK(!unlink(path));
    CHECK(!rmdir(tmpdir));
    smac_replay_mix_u64(&replay, 11, smac_world_hash(&w));
    free(fb);
    smac_ui_free(&ui);
    smac_world_free(&w);
}

int main(void)
{
    init_rules();
    smac_replay_init(&replay);
    test_map_editor_and_mp_roundtrip();
    test_scenario_state_and_entities();
    test_faction_editor_roundtrip_and_playtest();
    test_custom_faction_ui_and_native();
    test_editor_ui_all_input_modes();
    test_owner_editor_roundtrip();
    test_editor_hotseat_handover_and_seats();
    uint64_t digest = smac_replay_digest(&replay);
    printf("L4_EDITOR_DIGEST=%016" PRIx64 "\n", digest);
    for (size_t i = 0; i < COUNT(factions); ++i) smac_faction_free(&factions[i]);
    return EXIT_SUCCESS;
}
