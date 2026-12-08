/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "audio/audio.h"
#include "fmt/amb.h"
#include "fmt/cvr.h"
#include "fmt/flc.h"
#include "fmt/map.h"
#include "fmt/mp3.h"
#include "fmt/pcx.h"
#include "fmt/sav.h"
#include "fmt/scenario_txt.h"
#include "fmt/ttf.h"
#include "fmt/txt.h"
#include "fmt/wav.h"
#include "fmt/wve.h"
#include "input/input.h"
#include "render/iso.h"
#include "rules/rules.h"
#include "sim/world.h"
#include "ui/game_ui.h"
#include "ui/internal.h"
#include "ui/session.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "test_catalogue_audit:%d: CHECK failed: %s\n", __LINE__, #expr); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

enum { FB_W = 640, FB_H = 480, AUDIT_TECHS = 4, AUDIT_UNITS = 3 };

static void set_none_preq(char id_out[SMAC_RULES_MAX_ID], int32_t *idx_out)
{
    snprintf(id_out, SMAC_RULES_MAX_ID, "None");
    *idx_out = SMAC_PREQ_NONE;
}

static void init_audit_rules(smac_rules *r, int is_exp)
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
    snprintf(r->world_sizes[0].name, sizeof(r->world_sizes[0].name), "Audit");
    r->world_sizes[0].width = 24;
    r->world_sizes[0].height = 24;

    r->tech_count = AUDIT_TECHS;
    r->techs = calloc(AUDIT_TECHS, sizeof(*r->techs));
    CHECK(r->techs);
    for (size_t i = 0; i < AUDIT_TECHS; ++i) {
        snprintf(r->techs[i].name, sizeof(r->techs[i].name), "Tech %zu", i);
        snprintf(r->techs[i].id, sizeof(r->techs[i].id), "T%zu", i);
        set_none_preq(r->techs[i].preq1_id, &r->techs[i].preq1_idx);
        set_none_preq(r->techs[i].preq2_id, &r->techs[i].preq2_idx);
    }

    r->chassis_count = 3;
    r->chassis = calloc(3, sizeof(*r->chassis));
    CHECK(r->chassis);
    for (size_t i = 0; i < 3; ++i) {
        snprintf(r->chassis[i].name, sizeof(r->chassis[i].name), "Chassis %zu", i);
        r->chassis[i].speed = 2;
        r->chassis[i].triad = (int32_t)i;
        r->chassis[i].range = i == 2 ? 2 : 0;
        r->chassis[i].cost = 2;
        set_none_preq(r->chassis[i].preq_id, &r->chassis[i].preq_idx);
    }

    r->reactor_count = 1;
    r->reactors = calloc(1, sizeof(*r->reactors));
    CHECK(r->reactors);
    snprintf(r->reactors[0].name, sizeof(r->reactors[0].name), "Reactor 1");
    snprintf(r->reactors[0].short_name, sizeof(r->reactors[0].short_name), "R1");
    r->reactors[0].power = 1;
    set_none_preq(r->reactors[0].preq_id, &r->reactors[0].preq_idx);

    r->weapon_count = 4;
    r->weapons = calloc(4, sizeof(*r->weapons));
    CHECK(r->weapons);
    for (size_t i = 0; i < 4; ++i) {
        snprintf(r->weapons[i].name, sizeof(r->weapons[i].name), "Weapon %zu", i);
        snprintf(r->weapons[i].short_name, sizeof(r->weapons[i].short_name), "W%zu", i);
        r->weapons[i].offense = i == 0 ? 1 : 0;
        r->weapons[i].mode = i == 1 ? 8 : i == 2 ? 11 : i == 3 ? 7 : 0; /* combat, colony, probe, former */
        r->weapons[i].cost = 2;
        set_none_preq(r->weapons[i].preq_id, &r->weapons[i].preq_idx);
    }

    r->defense_count = 1;
    r->defenses = calloc(1, sizeof(*r->defenses));
    CHECK(r->defenses);
    snprintf(r->defenses[0].name, sizeof(r->defenses[0].name), "Armor 1");
    snprintf(r->defenses[0].short_name, sizeof(r->defenses[0].short_name), "A1");
    r->defenses[0].defense = 1;
    r->defenses[0].cost = 1;
    set_none_preq(r->defenses[0].preq_id, &r->defenses[0].preq_idx);

    r->ability_count = 1;
    r->abilities = calloc(1, sizeof(*r->abilities));
    CHECK(r->abilities);
    snprintf(r->abilities[0].name, sizeof(r->abilities[0].name), "Ability 1");
    snprintf(r->abilities[0].abbrev, sizeof(r->abilities[0].abbrev), "AB1");
    snprintf(r->abilities[0].desc, sizeof(r->abilities[0].desc), "Audit ability");
    r->abilities[0].cost = 1;
    set_none_preq(r->abilities[0].preq_id, &r->abilities[0].preq_idx);

    r->unit_count = 4;
    r->units = calloc(4, sizeof(*r->units));
    CHECK(r->units);
    for (size_t i = 0; i < 4; ++i) {
        snprintf(r->units[i].name, sizeof(r->units[i].name), "Unit %zu", i);
        snprintf(r->units[i].chassis_name, sizeof(r->units[i].chassis_name), "Chassis 0");
        snprintf(r->units[i].weapon_name, sizeof(r->units[i].weapon_name), "Weapon %zu", i);
        snprintf(r->units[i].defense_name, sizeof(r->units[i].defense_name), "Armor 1");
        r->units[i].cost = 2;
        r->units[i].plan = i == 0 ? 0 : (i == 1 ? 8 : (i == 2 ? 11 : 9));
        set_none_preq(r->units[i].preq_id, &r->units[i].preq_idx);
    }

    size_t fac_slots = is_exp ? SMAC_RULES_EXP_FACILITY_SLOTS : SMAC_RULES_BASE_FACILITY_SLOTS;
    size_t proj_slots = is_exp ? SMAC_RULES_EXP_PROJECT_SLOTS : SMAC_RULES_BASE_PROJECT_SLOTS;
    r->facility_count = fac_slots + proj_slots;
    r->facilities = calloc(r->facility_count, sizeof(*r->facilities));
    CHECK(r->facilities);
    for (size_t i = 0; i < r->facility_count; ++i) {
        snprintf(r->facilities[i].name, sizeof(r->facilities[i].name), "Facility %zu", i);
        snprintf(r->facilities[i].desc, sizeof(r->facilities[i].desc), "Facility desc");
        r->facilities[i].cost = 3;
        r->facilities[i].maint = 1;
        r->facilities[i].is_project = (i >= fac_slots) ? 1 : 0;
        set_none_preq(r->facilities[i].preq_id, &r->facilities[i].preq_idx);
        set_none_preq(r->facilities[i].free_tech_id, &r->facilities[i].free_tech_idx);
    }

    r->faction_count = 3;
    r->factions = calloc(3, sizeof(*r->factions));
    CHECK(r->factions);
    for (size_t i = 0; i < 3; ++i) {
        char stem[SMAC_RULES_MAX_ID];
        char name[SMAC_RULES_MAX_NAME];
        char leader[SMAC_RULES_MAX_NAME];
        snprintf(stem, sizeof(stem), "fac%zu", i + 1);
        snprintf(name, sizeof(name), "Faction %zu", i + 1);
        snprintf(leader, sizeof(leader), "Leader %zu", i + 1);
        CHECK(smac_faction_init_default(&r->factions[i], stem, name, leader) == 0);
        const char *land = i == 0 ? "Alpha Base" : i == 1 ? "Beta Base" : "Gamma Base";
        CHECK(smac_faction_set_base_names(&r->factions[i], &land, 1, &land, 1) == 0);
    }

    r->terrain_count = SMAC_RULES_TERRAIN_SLOTS;
    r->terrain = calloc(SMAC_RULES_TERRAIN_SLOTS, sizeof(*r->terrain));
    CHECK(r->terrain);
    for (size_t i = 0; i < SMAC_RULES_TERRAIN_SLOTS; ++i) {
        snprintf(r->terrain[i].name, sizeof(r->terrain[i].name), "Order %zu", i);
        snprintf(r->terrain[i].sea_name, sizeof(r->terrain[i].sea_name), "Sea Order %zu", i);
        snprintf(r->terrain[i].order_str, sizeof(r->terrain[i].order_str), "Ordering %zu", i);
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
        snprintf(r->resources[i].name, sizeof(r->resources[i].name), "Res %zu", i);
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
        snprintf(r->time_controls[i].name, sizeof(r->time_controls[i].name), "TC %zu", i);

    r->citizen_count = SMAC_RULES_CITIZEN_SLOTS;
    r->citizens = calloc(SMAC_RULES_CITIZEN_SLOTS, sizeof(*r->citizens));
    CHECK(r->citizens);
    for (size_t i = 0; i < SMAC_RULES_CITIZEN_SLOTS; ++i) {
        snprintf(r->citizens[i].singular, sizeof(r->citizens[i].singular), "Cit%zu", i);
        snprintf(r->citizens[i].plural, sizeof(r->citizens[i].plural), "Cits%zu", i);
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
        snprintf(r->diff_levels[i], sizeof(r->diff_levels[i]), "Diff%zu", i);
    for (size_t i = 0; i < SMAC_RULES_DIFF_ADJECTIVES; ++i)
        snprintf(r->diff_adjectives[i], sizeof(r->diff_adjectives[i]), "Adj%zu", i);

    r->natural_landmark_count = 1;
    r->natural_landmarks = calloc(1, sizeof(*r->natural_landmarks));
    CHECK(r->natural_landmarks);
    snprintf(r->natural_landmarks[0].name, sizeof(r->natural_landmarks[0].name), "Crater");
    snprintf(r->natural_landmarks[0].short_name, sizeof(r->natural_landmarks[0].short_name), "CR");

    r->proposal_count = 1;
    r->proposals = calloc(1, sizeof(*r->proposals));
    CHECK(r->proposals);
    snprintf(r->proposals[0].name, sizeof(r->proposals[0].name), "Charter");
    set_none_preq(r->proposals[0].preq_id, &r->proposals[0].preq_idx);
    snprintf(r->proposals[0].desc, sizeof(r->proposals[0].desc), "Audit proposal");

    CHECK(smac_rules_validate(r) == 0);
}

static smac_input_event make_ev(const smac_seats *s, int dev_idx, smac_command cmd)
{
    const smac_device *d = smac_seats_device(s, dev_idx);
    return (smac_input_event){
        .cmd = cmd, .device = dev_idx,
        .player = d ? d->player : 0u,
        .epoch = s ? s->epoch : 0u,
        .instance = d ? d->instance : 0,
        .generation = d ? d->generation : 0u
    };
}

static size_t count_nonzero_pixels(const uint32_t *fb, size_t n)
{
    size_t hits = 0;
    for (size_t i = 0; i < n; ++i) {
        if (fb[i] != 0u)
            ++hits;
    }
    return hits;
}

static void audit_all_screens_and_commands(void)
{
    smac_rules rules;
    init_audit_rules(&rules, 1);

    smac_world_gen_opts opts = {
        .axis_x = 32, .axis_y = 64, .ocean_level = 1,
        .erosion_level = 1, .cloud_cover = 1, .native_life = 0, .difficulty = 2
    };
    smac_world world = {0};
    CHECK(smac_world_init_generated(&world, &rules, &opts, 0xA0D17ULL, 0x02u) == 0);
    CHECK(smac_editor_set_visibility(&world, 1, 1) == 0);
    CHECK(smac_editor_set_energy(&world, 1, 500) == 0);

    /* Ensure land tiles at (6,6) and (10,10) before placing bases and units. */
    CHECK(smac_editor_set_elevation(&world, 6, 6, 1, 5) == 0);
    CHECK(smac_editor_set_elevation(&world, 10, 10, 1, 5) == 0);
    CHECK(smac_editor_set_elevation(&world, 8, 10, 0, 5) == 0);
    CHECK(smac_editor_set_elevation(&world, 6, 8, 0, 5) == 0);
    CHECK(smac_editor_set_rockiness(&world, 6, 8, 0, 0) == 0);
    CHECK(smac_editor_paint_item(&world, 6, 8, 0, SMAC_ITEM_FUNGUS, 0) == 0);
    uint32_t b1 = 0, b2 = 0, u_form = 0, u_probe = 0, u_real_former = 0;
    CHECK(smac_editor_place_base(&world, 1, 6, 6, "Audit One", 4, &b1) == 0);
    CHECK(smac_editor_place_base(&world, 2, 10, 10, "Audit Two", 3, &b2) == 0);
    CHECK(smac_editor_spawn_unit(&world, 1, 0, 6, 6, 1, &u_form) == 0);
    CHECK(smac_editor_spawn_unit(&world, 1, 2, 8, 10, 1, &u_probe) == 0);
    CHECK(smac_editor_spawn_unit(&world, 1, 3, 6, 8, 1, &u_real_former) == 0);

    smac_seats seats;
    smac_seats_init(&seats);
    int kbd = smac_seats_register(&seats, SMAC_DEV_MOUSE_KB, "Mouse+KB", SMAC_SEAT_MOUSE_INSTANCE);
    int pad = smac_seats_register(&seats, SMAC_DEV_CONTROLLER, "Gamepad", 1);
    CHECK(kbd >= 0 && pad >= 0);
    CHECK(smac_seats_adopt(&seats, kbd, 1) == 0);
    CHECK(smac_seats_adopt(&seats, pad, 1) == 0);
    CHECK(smac_seats_set_active(&seats, 1) == 0);

    smac_ui_state ui;
    smac_ui_init(&ui, &world, &seats, FB_W, FB_H);
    smac_iso_assets assets;
    smac_iso_assets_init(&assets);
    uint32_t *fb = calloc((size_t)FB_W * FB_H, sizeof(*fb));
    CHECK(fb);

    /* Exercise every single smac_ui_screen (0..21). */
    for (int scr = SMAC_UI_SCREEN_MAP; scr <= SMAC_UI_SCREEN_MULTIPLAYER; ++scr) {
        ui.screen = SMAC_UI_SCREEN_MAP;
        ui.viewer_faction = 1;
        ui.selected_unit_id = u_form;
        ui.cursor_x = 6;
        ui.cursor_y = 6;

        switch ((smac_ui_screen)scr) {
        case SMAC_UI_SCREEN_MAP:
            break;
        case SMAC_UI_SCREEN_BASE:
            smac_ui_open_base_screen(&ui, b1);
            break;
        case SMAC_UI_SCREEN_HANDOVER:
            ui.screen = SMAC_UI_SCREEN_HANDOVER;
            ui.viewer_faction = 0;
            ui.pending_faction = 1;
            break;
        case SMAC_UI_SCREEN_MENU: {
            smac_input_event mev = make_ev(&seats, kbd, SMAC_CMD_MENU);
            CHECK(smac_ui_handle_event(&ui, &world, &seats, &mev) >= 0);
            break;
        }
        case SMAC_UI_SCREEN_ENDING:
            ui.screen = SMAC_UI_SCREEN_ENDING;
            break;
        case SMAC_UI_SCREEN_SOCIO:
            smac_ui_open_socio(&ui, &world);
            break;
        case SMAC_UI_SCREEN_WORKSHOP:
            smac_ui_open_workshop(&ui, &world);
            break;
        case SMAC_UI_SCREEN_DIPLO:
            smac_ui_open_diplo(&ui, &world);
            break;
        case SMAC_UI_SCREEN_COUNCIL:
            smac_ui_open_council(&ui, &world);
            break;
        case SMAC_UI_SCREEN_ORDERS:
            CHECK(smac_ui_open_orders(&ui, &world) == 1);
            break;
        case SMAC_UI_SCREEN_PROBE:
            CHECK(smac_ui_open_probe(&ui, &world, u_probe, 10, 10) == 1);
            break;
        case SMAC_UI_SCREEN_RESEARCH:
            smac_ui_open_research(&ui, &world);
            break;
        case SMAC_UI_SCREEN_DATALINKS:
            smac_ui_open_datalinks(&ui, &world, 0, 0);
            break;
        case SMAC_UI_SCREEN_REPORTS:
            smac_ui_open_reports(&ui, &world, 0);
            break;
        case SMAC_UI_SCREEN_PREFS:
            smac_ui_open_prefs(&ui);
            break;
        case SMAC_UI_SCREEN_TEXT_ENTRY:
            smac_ui_open_text_entry(&ui, SMAC_UI_TEXT_RENAME_BASE, SMAC_UI_SCREEN_MAP, b1, "Test");
            break;
        case SMAC_UI_SCREEN_FILES:
            smac_ui_open_files(&ui);
            break;
        case SMAC_UI_SCREEN_RECONNECT:
            ui.screen = SMAC_UI_SCREEN_RECONNECT;
            ui.reconnect_return_screen = SMAC_UI_SCREEN_MAP;
            break;
        case SMAC_UI_SCREEN_HOTSEAT:
            smac_ui_open_hotseat(&ui, &seats);
            break;
        case SMAC_UI_SCREEN_EDITOR:
            smac_ui_open_editor(&ui, &world);
            break;
        case SMAC_UI_SCREEN_TITLE:
            ui.screen = SMAC_UI_SCREEN_TITLE;
            break;
        case SMAC_UI_SCREEN_SETUP:
            ui.screen = SMAC_UI_SCREEN_SETUP;
            break;
        case SMAC_UI_SCREEN_MODS:
            smac_ui_open_mods(&ui);
            break;
        case SMAC_UI_SCREEN_MULTIPLAYER:
            smac_ui_open_multiplayer(&ui);
            break;
        }
        CHECK(ui.screen == (smac_ui_screen)scr);
        memset(fb, 0, (size_t)FB_W * FB_H * sizeof(*fb));
        CHECK(smac_ui_render(&ui, &world, &assets, fb, FB_W, FB_H) == 0);
        CHECK(count_nonzero_pixels(fb, (size_t)FB_W * FB_H) > 500u);

        smac_command probe_cmd = (scr == SMAC_UI_SCREEN_HANDOVER || scr == SMAC_UI_SCREEN_ENDING ||
                                  scr == SMAC_UI_SCREEN_RECONNECT)
                                 ? SMAC_CMD_CANCEL
                                 : SMAC_CMD_CURSOR_DOWN;
        smac_input_event pev = make_ev(&seats, kbd, probe_cmd);
        int rc = smac_ui_handle_event(&ui, &world, &seats, &pev);
        CHECK(rc >= 0);
    }

    /* Exercise every single smac_command (0..15) on active map screen. */
    ui.screen = SMAC_UI_SCREEN_MAP;
    ui.viewer_faction = 1;
    ui.bar_focus = 0;
    for (int cmd = SMAC_CMD_NONE; cmd <= SMAC_CMD_ZOOM_OUT; ++cmd) {
        ui.screen = SMAC_UI_SCREEN_MAP;
        ui.bar_focus = 0;
        smac_input_event ev = make_ev(&seats, (cmd == SMAC_CMD_PAN) ? pad : kbd, (smac_command)cmd);
        ev.x = 320.0f;
        ev.y = 240.0f;
        ev.dx = 8.0f;
        ev.dy = 8.0f;
        ev.zoom = 1.1f;
        int rc = smac_ui_handle_event(&ui, &world, &seats, &ev);
        if (cmd == SMAC_CMD_NONE) {
            CHECK(rc == 0);
        } else {
            CHECK(rc >= 0);
        }
    }

    /* Exercise unit orders, terraforming, base production/specialist/hurry/research/social/score. */
    CHECK(smac_world_set_unit_order(&world, u_form, SMAC_ORDER_HOLD) == 0);
    CHECK(smac_world_set_unit_order(&world, u_form, SMAC_ORDER_SENTRY) == 0);
    CHECK(smac_world_set_unit_order(&world, u_form, SMAC_ORDER_NONE) == 0);
    CHECK(smac_world_set_unit_order(&world, u_form, SMAC_ORDER_TERRAFORM_BASE) == -1);
    CHECK(smac_world_can_terraform(&world, u_real_former, 0) == 1);
    CHECK(smac_world_start_terraform(&world, u_real_former, 0) == 0);
    CHECK(smac_world_set_base_prod(&world, b1, 1, 0) == 0);
    CHECK(smac_world_set_base_prod(&world, b1, 0, 0) == 0);
    CHECK(smac_world_hurry_prod(&world, b1) == 0);
    CHECK(smac_world_set_research(&world, 1, 0) == 0);
    uint8_t socio[SMAC_RULES_SOCIO_CATEGORIES] = {1, 0, 0, 0};
    CHECK(smac_world_set_socio(&world, 1, socio) == 0);
    CHECK(smac_world_set_alloc(&world, 1, 40, 30, 30) == 0);
    for (uint8_t slot = 1; slot < SMAC_SIM_BASE_RADIUS_TILES; ++slot) {
        if (smac_world_toggle_worked(&world, b1, slot) == 0)
            break;
    }
    CHECK(smac_world_set_specialist(&world, b1, 0, 0) == 0);
    smac_score_report rep = {0};
    CHECK(smac_world_compute_score(&world, 1, &rep) == 0);

    free(fb);
    smac_iso_assets_free(&assets);
    smac_ui_free(&ui);
    smac_world_free(&world);
    smac_rules_free(&rules);
}

static void audit_format_parsers(void)
{
    /* .txt valid parse + bounds rejection */
    const char txt_src[] = "#AUDIT\r\n1, 2\r\n";
    smac_txt_doc txt = {0};
    CHECK(smac_txt_parse((const uint8_t *)txt_src, sizeof(txt_src) - 1, &txt) == 0);
    CHECK(smac_txt_find_section(&txt, "AUDIT") != NULL);
    smac_txt_free(&txt);
    CHECK(smac_txt_parse((const uint8_t *)"", 0, &txt) == 0);
    CHECK(txt.section_count == 0);
    smac_txt_free(&txt);
    CHECK(smac_txt_parse(NULL, 1, &txt) != 0);

    /* Non-stub bounded error handling across all binary format decoders */
    uint8_t zero[16] = {0};
    smac_pcx_image pcx = {0};
    CHECK(smac_pcx_decode(zero, sizeof(zero), &pcx) != 0);
    smac_pcx_free(&pcx);

    smac_cvr cvr = {0};
    CHECK(smac_cvr_parse(zero, sizeof(zero), &cvr) != 0);
    smac_cvr_free(&cvr);

    smac_map map = {0};
    CHECK(smac_map_decode(zero, sizeof(zero), &map) != 0);
    smac_map_free(&map);

    smac_sav sav = {0};
    CHECK(smac_sav_decode(zero, sizeof(zero), SMAC_SAV_VARIANT_SMAC, &sav) != 0);
    smac_sav_free(&sav);

    smac_wav wav = {0};
    CHECK(smac_wav_decode(zero, sizeof(zero), &wav) != 0);
    smac_wav_free(&wav);

    smac_mp3 mp3 = {0};
    CHECK(smac_mp3_decode(zero, sizeof(zero), &mp3) != 0);
    smac_mp3_free(&mp3);

    smac_amb amb = {0};
    CHECK(smac_amb_parse(zero, sizeof(zero), &amb) != 0);
    smac_amb_free(&amb);

    smac_wve wve = {0};
    CHECK(smac_wve_open(zero, sizeof(zero), &wve) != 0);
    smac_wve_close(&wve);

    smac_flc flc = {0};
    CHECK(smac_flc_open(zero, sizeof(zero), &flc) != 0);
    smac_flc_close(&flc);

    smac_ttf ttf = {0};
    CHECK(smac_ttf_open(zero, sizeof(zero), 13, &ttf) != 0);
    smac_ttf_close(&ttf);

    smac_dialog_script dlg = {0};
    const char dlg_src[] = "#AUDIT_DLG\r\n#TEXT\r\nHello.\r\n";
    CHECK(smac_dialog_script_parse((const uint8_t *)dlg_src, sizeof(dlg_src) - 1, &dlg) == 0);
    smac_dialog_script_free(&dlg);
    CHECK(smac_dialog_script_parse(NULL, 1, &dlg) != 0);
    smac_dialog_script_free(&dlg);
}

static void audit_opt_in_owner(void)
{
    const char *dir = getenv("SMAC_OWNER_DIR");
    if (!dir || !*dir)
        return;

    smac_session sess = {0};
    CHECK(smac_session_open(&sess, &(smac_session_cfg){.data_dir = dir, .vw = FB_W, .vh = FB_H}, NULL) == 0);
    CHECK(smac_rules_validate(&sess.rules) == 0);
    CHECK(sess.rules.tech_count >= 50);
    CHECK(sess.rules.facility_count >= SMAC_RULES_BASE_FACILITY_SLOTS);
    CHECK(sess.rules.faction_count >= 7);
    smac_session_close(&sess);
}

int main(void)
{
    audit_all_screens_and_commands();
    audit_format_parsers();
    audit_opt_in_owner();
    printf("catalogue_audit: 22 screens, 16 cmds, 19 rules families, 12 parsers ok\n");
    return EXIT_SUCCESS;
}
