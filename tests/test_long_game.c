/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "rules/rules.h"
#include "sim/world.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "test_long_game:%d: CHECK failed: %s\n", __LINE__, #expr); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

static void set_none_preq(char id_out[SMAC_RULES_MAX_ID], int32_t *idx_out)
{
    snprintf(id_out, SMAC_RULES_MAX_ID, "None");
    *idx_out = SMAC_PREQ_NONE;
}

static void init_long_rules(smac_rules *r, int is_exp, int with_alien, size_t fac_count)
{
    memset(r, 0, sizeof(*r));
    r->is_expansion = is_exp ? 1 : 0;

    r->rule_count = 1;
    r->rules = calloc(1, sizeof(*r->rules));
    CHECK(r->rules);
    r->rules[0].col_count = 1;
    r->rules[0].is_num[0] = 1;
    r->rules[0].values[0] = 3;

    r->world_size_count = 1;
    r->world_sizes = calloc(1, sizeof(*r->world_sizes));
    CHECK(r->world_sizes);
    snprintf(r->world_sizes[0].name, sizeof(r->world_sizes[0].name), "Long");
    r->world_sizes[0].width = 32;
    r->world_sizes[0].height = 64;

    r->tech_count = 6;
    r->techs = calloc(r->tech_count, sizeof(*r->techs));
    CHECK(r->techs);
    for (size_t i = 0; i < r->tech_count; ++i) {
        snprintf(r->techs[i].name, sizeof(r->techs[i].name), "LTech %zu", i);
        snprintf(r->techs[i].id, sizeof(r->techs[i].id), "LT%zu", i);
        set_none_preq(r->techs[i].preq1_id, &r->techs[i].preq1_idx);
        set_none_preq(r->techs[i].preq2_id, &r->techs[i].preq2_idx);
    }

    r->chassis_count = 2;
    r->chassis = calloc(2, sizeof(*r->chassis));
    CHECK(r->chassis);
    for (size_t i = 0; i < 2; ++i) {
        snprintf(r->chassis[i].name, sizeof(r->chassis[i].name), "LChassis %zu", i);
        r->chassis[i].speed = i == 0 ? 1 : 2;
        r->chassis[i].triad = 0;
        r->chassis[i].cost = 2;
        set_none_preq(r->chassis[i].preq_id, &r->chassis[i].preq_idx);
    }

    r->reactor_count = 1;
    r->reactors = calloc(1, sizeof(*r->reactors));
    CHECK(r->reactors);
    snprintf(r->reactors[0].name, sizeof(r->reactors[0].name), "LReactor");
    snprintf(r->reactors[0].short_name, sizeof(r->reactors[0].short_name), "LR1");
    r->reactors[0].power = 1;
    set_none_preq(r->reactors[0].preq_id, &r->reactors[0].preq_idx);

    r->weapon_count = 3;
    r->weapons = calloc(3, sizeof(*r->weapons));
    CHECK(r->weapons);
    for (size_t i = 0; i < 3; ++i) {
        snprintf(r->weapons[i].name, sizeof(r->weapons[i].name), "LWeap %zu", i);
        snprintf(r->weapons[i].short_name, sizeof(r->weapons[i].short_name), "LW%zu", i);
        r->weapons[i].offense = i == 0 ? 2 : 0;
        r->weapons[i].mode = i == 1 ? 8 : i == 2 ? 7 : 0; /* combat, colony, former */
        r->weapons[i].cost = 2;
        set_none_preq(r->weapons[i].preq_id, &r->weapons[i].preq_idx);
    }

    r->defense_count = 1;
    r->defenses = calloc(1, sizeof(*r->defenses));
    CHECK(r->defenses);
    snprintf(r->defenses[0].name, sizeof(r->defenses[0].name), "LArmor");
    snprintf(r->defenses[0].short_name, sizeof(r->defenses[0].short_name), "LA1");
    r->defenses[0].defense = 1;
    r->defenses[0].cost = 1;
    set_none_preq(r->defenses[0].preq_id, &r->defenses[0].preq_idx);

    r->ability_count = 1;
    r->abilities = calloc(1, sizeof(*r->abilities));
    CHECK(r->abilities);
    snprintf(r->abilities[0].name, sizeof(r->abilities[0].name), "LAbil");
    snprintf(r->abilities[0].abbrev, sizeof(r->abilities[0].abbrev), "LA");
    snprintf(r->abilities[0].desc, sizeof(r->abilities[0].desc), "Long ability");
    r->abilities[0].cost = 1;
    set_none_preq(r->abilities[0].preq_id, &r->abilities[0].preq_idx);

    r->unit_count = 3;
    r->units = calloc(3, sizeof(*r->units));
    CHECK(r->units);
    for (size_t i = 0; i < 3; ++i) {
        snprintf(r->units[i].name, sizeof(r->units[i].name), "LUnit %zu", i);
        snprintf(r->units[i].chassis_name, sizeof(r->units[i].chassis_name), "LChassis 0");
        snprintf(r->units[i].weapon_name, sizeof(r->units[i].weapon_name), "LWeap %zu", i);
        snprintf(r->units[i].defense_name, sizeof(r->units[i].defense_name), "LArmor");
        r->units[i].cost = 2;
        r->units[i].plan = i == 0 ? 0 : (i == 1 ? 8 : 9);
        set_none_preq(r->units[i].preq_id, &r->units[i].preq_idx);
    }

    size_t fac_slots = is_exp ? SMAC_RULES_EXP_FACILITY_SLOTS : SMAC_RULES_BASE_FACILITY_SLOTS;
    size_t proj_slots = is_exp ? SMAC_RULES_EXP_PROJECT_SLOTS : SMAC_RULES_BASE_PROJECT_SLOTS;
    r->facility_count = fac_slots + proj_slots;
    r->facilities = calloc(r->facility_count, sizeof(*r->facilities));
    CHECK(r->facilities);
    for (size_t i = 0; i < r->facility_count; ++i) {
        if (i == 0)
            snprintf(r->facilities[i].name, sizeof(r->facilities[i].name), "Headquarters");
        else if (i == 10)
            snprintf(r->facilities[i].name, sizeof(r->facilities[i].name), "Subspace Generator");
        else if (i == fac_slots)
            snprintf(r->facilities[i].name, sizeof(r->facilities[i].name), "Voice of Planet");
        else if (i == fac_slots + 1u)
            snprintf(r->facilities[i].name, sizeof(r->facilities[i].name), "Ascent to Transcendence");
        else
            snprintf(r->facilities[i].name, sizeof(r->facilities[i].name), "LFacItem %zu", i);
        snprintf(r->facilities[i].desc, sizeof(r->facilities[i].desc), "Long facility desc");
        r->facilities[i].cost = (i == fac_slots || i == fac_slots + 1u) ? 1 : 3;
        r->facilities[i].maint = 1;
        r->facilities[i].is_project = (i >= fac_slots) ? 1 : 0;
        set_none_preq(r->facilities[i].preq_id, &r->facilities[i].preq_idx);
        set_none_preq(r->facilities[i].free_tech_id, &r->facilities[i].free_tech_idx);
    }

    CHECK(fac_count >= 2 && fac_count <= 7);
    r->faction_count = fac_count;
    r->factions = calloc(fac_count, sizeof(*r->factions));
    CHECK(r->factions);
    for (size_t i = 0; i < fac_count; ++i) {
        char stem[SMAC_RULES_MAX_ID];
        char name[SMAC_RULES_MAX_NAME];
        char leader[SMAC_RULES_MAX_NAME];
        char bname[32];
        snprintf(stem, sizeof(stem), "lfac%zu", i + 1);
        snprintf(name, sizeof(name), "Long Fac %zu", i + 1);
        snprintf(leader, sizeof(leader), "Long Leader %zu", i + 1);
        snprintf(bname, sizeof(bname), "Long Base %zu", i + 1);
        CHECK(smac_faction_init_default(&r->factions[i], stem, name, leader) == 0);
        const char *bn = bname;
        CHECK(smac_faction_set_base_names(&r->factions[i], &bn, 1, &bn, 1) == 0);
        if (with_alien && i + 1 == fac_count) {
            snprintf(r->factions[i].mods[0].kind, sizeof(r->factions[i].mods[0].kind), "ALIEN");
            snprintf(r->factions[i].mods[0].value, sizeof(r->factions[i].mods[0].value), "0");
            r->factions[i].mod_count = 1;
        }
    }

    r->terrain_count = SMAC_RULES_TERRAIN_SLOTS;
    r->terrain = calloc(SMAC_RULES_TERRAIN_SLOTS, sizeof(*r->terrain));
    CHECK(r->terrain);
    for (size_t i = 0; i < SMAC_RULES_TERRAIN_SLOTS; ++i) {
        snprintf(r->terrain[i].name, sizeof(r->terrain[i].name), "LTerrain %zu", i);
        snprintf(r->terrain[i].sea_name, sizeof(r->terrain[i].sea_name), "LSea %zu", i);
        snprintf(r->terrain[i].order_str, sizeof(r->terrain[i].order_str), "LOrder %zu", i);
        snprintf(r->terrain[i].letter, sizeof(r->terrain[i].letter), "%c", (int)('a' + i));
        snprintf(r->terrain[i].shortcut, sizeof(r->terrain[i].shortcut), "Ctrl-%zu", i);
        r->terrain[i].turns = 2;
        set_none_preq(r->terrain[i].preq_id, &r->terrain[i].preq_idx);
        set_none_preq(r->terrain[i].sea_preq_id, &r->terrain[i].sea_preq_idx);
    }

    r->resource_count = SMAC_RULES_RESOURCE_SLOTS;
    r->resources = calloc(SMAC_RULES_RESOURCE_SLOTS, sizeof(*r->resources));
    CHECK(r->resources);
    for (size_t i = 0; i < SMAC_RULES_RESOURCE_SLOTS; ++i) {
        snprintf(r->resources[i].name, sizeof(r->resources[i].name), "LRes %zu", i);
        r->resources[i].nutrients = 1;
        r->resources[i].minerals = 1;
        r->resources[i].energy = 1;
    }

    r->has_worldbuilder = 1;
    for (size_t i = 0; i < SMAC_RULES_WORLDBUILDER_ROWS; ++i)
        r->worldbuilder.params[i] = 10;
    for (size_t k = 0; k < 5u; ++k)
        r->worldbuilder.continent_ratios[k] = 10;

    r->time_control_count = SMAC_RULES_TIMECONTROL_SLOTS;
    r->time_controls = calloc(SMAC_RULES_TIMECONTROL_SLOTS, sizeof(*r->time_controls));
    CHECK(r->time_controls);
    for (size_t i = 0; i < SMAC_RULES_TIMECONTROL_SLOTS; ++i)
        snprintf(r->time_controls[i].name, sizeof(r->time_controls[i].name), "LTC %zu", i);

    r->citizen_count = SMAC_RULES_CITIZEN_SLOTS;
    r->citizens = calloc(SMAC_RULES_CITIZEN_SLOTS, sizeof(*r->citizens));
    CHECK(r->citizens);
    for (size_t i = 0; i < SMAC_RULES_CITIZEN_SLOTS; ++i) {
        snprintf(r->citizens[i].singular, sizeof(r->citizens[i].singular), "LCit%zu", i);
        snprintf(r->citizens[i].plural, sizeof(r->citizens[i].plural), "LCits%zu", i);
        int specialist = (i < SMAC_RULES_SPECIALIST_SLOTS) ? 1 : 0;
        r->citizens[i].is_specialist = specialist;
        r->citizens[i].econ = specialist ? 2 : 0;
        set_none_preq(r->citizens[i].preq_id, &r->citizens[i].preq_idx);
        set_none_preq(r->citizens[i].obsolete_id, &r->citizens[i].obsolete_idx);
    }

    static const char *const socio_names[SMAC_RULES_SOCIO_MODELS] = {
        "FRONTIER", "POLICE STATE", "DEMOCRACY", "FUNDAMENTALISM",
        "SIMPLE", "FREE MARKET", "PLANNED", "GREEN",
        "SURVIVAL", "POWER", "KNOWLEDGE", "WEALTH",
        "NONE", "CYBERNETIC", "EUDAIMONIC", "THOUGHT CONTROL"
    };
    r->socio_model_count = SMAC_RULES_SOCIO_MODELS;
    r->socio_models = calloc(SMAC_RULES_SOCIO_MODELS, sizeof(*r->socio_models));
    CHECK(r->socio_models);
    for (size_t i = 0; i < SMAC_RULES_SOCIO_MODELS; ++i) {
        snprintf(r->socio_models[i].name, sizeof(r->socio_models[i].name), "%s", socio_names[i]);
        r->socio_models[i].category_idx = (int32_t)(i / 4u);
        r->socio_models[i].slot_idx = (int32_t)(i % 4u);
        set_none_preq(r->socio_models[i].preq_id, &r->socio_models[i].preq_idx);
    }

    for (size_t i = 0; i < SMAC_RULES_DIFF_LEVELS; ++i)
        snprintf(r->diff_levels[i], sizeof(r->diff_levels[i]), "LDiff%zu", i);
    for (size_t i = 0; i < SMAC_RULES_DIFF_ADJECTIVES; ++i)
        snprintf(r->diff_adjectives[i], sizeof(r->diff_adjectives[i]), "LAdj%zu", i);

    r->natural_landmark_count = 1;
    r->natural_landmarks = calloc(1, sizeof(*r->natural_landmarks));
    CHECK(r->natural_landmarks);
    snprintf(r->natural_landmarks[0].name, sizeof(r->natural_landmarks[0].name), "LCrater");
    snprintf(r->natural_landmarks[0].short_name, sizeof(r->natural_landmarks[0].short_name), "LC");

    r->proposal_count = 1;
    r->proposals = calloc(1, sizeof(*r->proposals));
    CHECK(r->proposals);
    snprintf(r->proposals[0].name, sizeof(r->proposals[0].name), "LCharter");
    set_none_preq(r->proposals[0].preq_id, &r->proposals[0].preq_idx);
    snprintf(r->proposals[0].desc, sizeof(r->proposals[0].desc), "Long proposal");

    CHECK(smac_rules_validate(r) == 0);
}

static void step_one_round(smac_world *w, size_t nfactions, smac_ai_turn_stats *acc)
{
    CHECK(smac_world_ai_run_native_turn(w, acc) == 0);
    for (size_t turn_i = 0; turn_i < nfactions; ++turn_i) {
        if (w->factions[w->active_faction].active && !w->factions[w->active_faction].eliminated) {
            smac_ai_turn_stats st = {0};
            CHECK(smac_world_ai_take_turn(w, &st) == 0);
            acc->bases_founded += st.bases_founded;
            acc->units_moved += st.units_moved;
            acc->combats += st.combats;
            acc->terraforms_started += st.terraforms_started;
            acc->prod_changes += st.prod_changes;
            acc->research_picks += st.research_picks;
        }
        CHECK(smac_world_end_turn(w) == 0);
    }
}

static void spawn_extra_units(smac_world *w)
{
    size_t init_units = w->unit_count;
    for (size_t i = 0; i < init_units; ++i) {
        if (w->units[i].alive && w->units[i].proto_id == 0) {
            uint32_t extra = 0;
            CHECK(smac_editor_spawn_unit(w, w->units[i].faction_id, 0,
                                         w->units[i].x, w->units[i].y, 1, &extra) == 0);
            CHECK(smac_editor_spawn_unit(w, w->units[i].faction_id, 2,
                                         w->units[i].x, w->units[i].y, 1, &extra) == 0);
        }
    }
}

static uint64_t verify_long_trace(int is_exp, uint8_t diff, size_t nfactions, uint64_t seed)
{
    smac_rules rules;
    init_long_rules(&rules, is_exp, is_exp, nfactions);
    smac_world_gen_opts opts = {
        .axis_x = 32, .axis_y = 64, .ocean_level = 1,
        .erosion_level = 1, .cloud_cover = 1, .native_life = 1, .difficulty = diff
    };

    smac_world w = {0};
    smac_world reloaded = {0};
    CHECK(smac_world_init_generated(&w, &rules, &opts, seed, 0x00u) == 0);
    spawn_extra_units(&w);
    smac_ai_turn_stats acc_a = {0};
    smac_ai_turn_stats acc_b = {0};

    /* Advance 10 full rounds cleanly, then checkpoint via Native Save. */
    for (int r = 0; r < 10; ++r)
        step_one_round(&w, nfactions, &acc_a);
    CHECK(w.turn == 11u);
    CHECK(acc_a.bases_founded > 0u || w.base_count > 0u);
    CHECK(acc_a.units_moved > 0u);

    uint8_t *snap = NULL;
    size_t snap_len = 0;
    CHECK(smac_world_save_native(&w, &snap, &snap_len) == 0);
    CHECK(snap && snap_len > 0u);
    CHECK(smac_world_load_native(snap, snap_len, &rules, &reloaded) == 0);
    free(snap);
    CHECK(smac_world_hash(&reloaded) == smac_world_hash(&w));

    /* Continue 12 more rounds identically on both continuous and reloaded worlds. */
    for (int r = 0; r < 12; ++r) {
        step_one_round(&w, nfactions, &acc_a);
        step_one_round(&reloaded, nfactions, &acc_b);
        CHECK(smac_world_hash(&reloaded) == smac_world_hash(&w));
    }
    CHECK(w.turn == 23u);
    uint64_t final_hash = smac_world_hash(&w);

    /* Independent replay from initial seed must match bit-for-bit. */
    smac_world w_dup = {0};
    CHECK(smac_world_init_generated(&w_dup, &rules, &opts, seed, 0x00u) == 0);
    spawn_extra_units(&w_dup);
    smac_ai_turn_stats acc_dup = {0};
    for (int r = 0; r < 22; ++r)
        step_one_round(&w_dup, nfactions, &acc_dup);
    CHECK(smac_world_hash(&w_dup) == final_hash);

    smac_world_free(&w_dup);
    smac_world_free(&reloaded);
    smac_world_free(&w);
    smac_rules_free(&rules);
    return final_hash;
}

static void verify_all_five_endings(void)
{
    smac_rules rules;
    init_long_rules(&rules, 1, 0, 4);
    smac_world_gen_opts opts = {
        .axis_x = 32, .axis_y = 64, .ocean_level = 1,
        .erosion_level = 1, .cloud_cover = 1, .native_life = 0, .difficulty = 2
    };

    /* 1. Conquest victory */
    {
        smac_world w = {0};
        CHECK(smac_world_init_generated(&w, &rules, &opts, 0xC011ULL, 0x02u) == 0);
        for (uint8_t f = 2; f <= 4; ++f)
            CHECK(smac_editor_eliminate_faction(&w, f, 1) == 0);
        CHECK(smac_world_check_victory(&w) == 1);
        CHECK(w.victory_type == SMAC_VICTORY_CONQUEST);
        CHECK(smac_world_can_continue(&w) == 1);
        smac_score_report rep = {0};
        CHECK(smac_world_compute_score(&w, 1, &rep) == 0 && rep.is_winner);
        smac_world_free(&w);
    }

    /* 2. Economic (Corner Global Energy Market) victory */
    {
        smac_world w = {0};
        CHECK(smac_world_init_generated(&w, &rules, &opts, 0xEC02ULL, 0x02u) == 0);
        CHECK(smac_editor_set_elevation(&w, 6, 6, 1, 5) == 0);
        uint32_t b = 0;
        CHECK(smac_editor_place_base(&w, 1, 6, 6, "Market HQ", 6, &b) == 0);
        CHECK(smac_editor_set_base_facility(&w, b, 0, 1) == 0);
        int32_t cost = smac_world_corner_market_cost(&w, 1);
        CHECK(cost > 0);
        CHECK(smac_editor_set_energy(&w, 1, cost + 1000) == 0);
        CHECK(smac_world_can_corner_market(&w, 1) == 1);
        CHECK(smac_world_corner_market(&w) == 0);
        for (int r = 0; r < 24 && !w.victory_type; ++r) {
            for (int f = 0; f < 4; ++f)
                CHECK(smac_world_end_turn(&w) == 0);
        }
        CHECK(w.victory_type == SMAC_VICTORY_ECONOMIC);
        smac_world_free(&w);
    }

    /* 3. Diplomatic (Supreme Leader council vote) victory */
    {
        smac_world w = {0};
        CHECK(smac_world_init_generated(&w, &rules, &opts, 0xD103ULL, 0x02u) == 0);
        CHECK(smac_editor_set_elevation(&w, 6, 6, 1, 5) == 0);
        CHECK(smac_editor_set_elevation(&w, 12, 12, 1, 5) == 0);
        uint32_t b1 = 0, b2 = 0;
        CHECK(smac_editor_place_base(&w, 1, 6, 6, "Council Seat", 16, &b1) == 0);
        CHECK(smac_editor_place_base(&w, 2, 12, 12, "Junior Member", 2, &b2) == 0);
        for (uint8_t b = 2; b <= 4; ++b)
            CHECK(smac_editor_set_diplomacy(&w, 1, b, SMAC_DIPLO_PACT) == 0);
        for (uint8_t a = 2; a <= 4; ++a)
            for (uint8_t b = (uint8_t)(a + 1u); b <= 4; ++b)
                CHECK(smac_editor_set_diplomacy(&w, a, b, SMAC_DIPLO_TREATY) == 0);
        CHECK(smac_world_can_convene_council(&w, 1, SMAC_PROPOSAL_SUPREME_LEADER) == 1);
        CHECK(smac_world_convene_council(&w, SMAC_PROPOSAL_SUPREME_LEADER) == 0);
        if (w.council.session_active)
            CHECK(smac_world_cast_council_vote(&w, 1) == 0);
        CHECK(w.victory_type == SMAC_VICTORY_DIPLOMATIC);
        smac_world_free(&w);
    }

    /* 4. Transcendence victory */
    {
        smac_world w = {0};
        CHECK(smac_world_init_generated(&w, &rules, &opts, 0x7A04ULL, 0x02u) == 0);
        CHECK(smac_editor_set_elevation(&w, 6, 6, 1, 5) == 0);
        uint32_t b = 0;
        CHECK(smac_editor_place_base(&w, 1, 6, 6, "Voice Core", 8, &b) == 0);
        CHECK(smac_editor_set_base_facility(&w, b, (uint16_t)SMAC_RULES_EXP_FACILITY_SLOTS, 1) == 0);
        CHECK(smac_world_set_base_prod(&w, b, 1, (uint16_t)(SMAC_RULES_EXP_FACILITY_SLOTS + 1u)) == 0);
        for (int r = 0; r < 16 && !w.victory_type; ++r) {
            for (int f = 0; f < 4 && !w.victory_type; ++f)
                CHECK(smac_world_end_turn(&w) == 0);
        }
        CHECK(w.victory_type == SMAC_VICTORY_TRANSCENDENCE);
        smac_world_free(&w);
    }
    smac_rules_free(&rules);

    /* 5. Progenitor (Alien Subspace Generator) victory */
    {
        smac_rules exp_rules;
        init_long_rules(&exp_rules, 1, 1, 4);
        smac_world w = {0};
        CHECK(smac_world_init_generated(&w, &exp_rules, &opts, 0xA105ULL, 0x02u) == 0);
        for (int k = 0; k < 6; ++k) {
            int32_t bx = 4 + (k % 3) * 6;
            int32_t by = 8 + (k / 3) * 8;
            CHECK(smac_editor_set_elevation(&w, bx, by, 1, 5) == 0);
            uint32_t bid = 0;
            CHECK(smac_editor_place_base(&w, 4, bx, by, "Subspace Node", 12, &bid) == 0);
            CHECK(smac_editor_set_base_facility(&w, bid, 10, 1) == 0);
        }
        CHECK(smac_world_subspace_generator_count(&w, 4) >= 6);
        CHECK(smac_world_check_victory(&w) == 1);
        CHECK(w.victory_type == SMAC_VICTORY_PROGENITOR);
        smac_world_free(&w);
        smac_rules_free(&exp_rules);
    }
}

int main(void)
{
    uint64_t h_base0 = verify_long_trace(0, 0, 5, 0x1001ULL);
    uint64_t h_exp3 = verify_long_trace(1, 3, 7, 0x1002ULL);
    uint64_t h_exp5 = verify_long_trace(1, 5, 6, 0x1003ULL);
    CHECK(h_base0 != h_exp3 && h_exp3 != h_exp5);

    verify_all_five_endings();

    printf("long_game: base/exp diff {0,3,5} 22-round hashes %016llx/%016llx/%016llx & 5 endings ok\n",
           (unsigned long long)h_base0, (unsigned long long)h_exp3, (unsigned long long)h_exp5);
    return EXIT_SUCCESS;
}
