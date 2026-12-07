/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "input/input.h"
#include "rules/rules.h"
#include "sim/world.h"
#include "ui/internal.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(cond) do {                                                     \
    if (!(cond)) {                                                           \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond);             \
        goto cleanup;                                                        \
    }                                                                        \
} while (0)

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define NONE SMAC_PREQ_NONE

static smac_rule_row g_rows[70] = {
    [0] = {1, {1}, {3}}, [1] = {1, {1}, {2}}, [5] = {1, {1}, {10}}, [6] = {1, {1}, {10}},
    [7] = {1, {1}, {100}}, [9] = {1, {1}, {-1}}, [12] = {1, {1}, {7}}, [13] = {1, {1}, {14}},
    [14] = {1, {1}, {50}}, [15] = {1, {1}, {50}}, [16] = {1, {1}, {50}}, [17] = {2, {1, 1}, {3, 2}},
    [20] = {1, {1}, {10}}, [21] = {1, {1}, {25}}, [29] = {1, {1}, {25}}, [41] = {1, {1}, {10}},
    [59] = {1, {1}, {1}}, [61] = {1, {1}, {1}}, [69] = {1, {1}, {1}}
};
static smac_resource_info g_res[9] = {
    [0] = {"Water", 1, 0, 0, 0}, [1] = {"Base", 2, 1, 1, 0}, [2] = {"Bonus", 2, 2, 2, 0},
    [3] = {"Forest", 1, 2, 1, 0}, [4] = {"Tanks", 1, 1, 1, 0}, [7] = {"Mono", 2, 2, 2, 0},
    [8] = {"Bore", 0, 6, 6, 0}
};
static smac_chassis g_chassis[] = {
    {"Foot", .speed = 1, .preq_idx = NONE},
    {"Foil", .speed = 2, .triad = 1, .preq_idx = NONE}
};
static smac_reactor g_reactors[] = {{"Core", .power = 1, .preq_idx = NONE}};
static smac_weapon g_weapons[] = {
    {"Tool", .mode = 8, .cost = 1, .preq_idx = NONE},
    {"Hand", .offense = 1, .cost = 1, .preq_idx = NONE},
    {"Probe", .mode = 11, .cost = 1, .preq_idx = NONE}
};
static smac_defense g_defenses[] = {{"Bare", .defense = 1, .cost = 1, .preq_idx = NONE}};
static smac_ability g_abilities[] = {{"Sight", .cost = 1, .preq_idx = NONE, .flags = 9}};
static smac_unit_proto g_units[] = {
    {"Colony", "Foot", "Tool", "Bare", .plan = 8, .cost = 4, .preq_idx = NONE},
    {"Scout", "Foot", "Hand", "Bare", .cost = 2, .preq_idx = NONE},
    {"Probe", "Foot", "Probe", "Bare", .plan = 11, .cost = 3, .preq_idx = NONE},
    {"SeaColony", "Foil", "Tool", "Bare", .plan = 8, .cost = 4, .preq_idx = NONE}
};
static smac_facility g_facilities[55] = {
    [0] = {"HQ", 5, .preq_idx = NONE},
    [1] = {"Tanks", 4, .preq_idx = NONE},
    [38] = {"Project X", 16, .preq_idx = NONE, .is_project = 1}
};
static smac_tech g_techs[6] = {
    {"T0", "T0", .preq1_idx = NONE, .preq2_idx = NONE, .flags = 0x001},
    {"T1", "T1", .preq1_idx = 0, .preq2_idx = NONE}
};
static smac_faction g_factions[3];
static smac_socio_model g_socio[16];
static smac_citizen g_citizens[] = {
    {"Worker", .preq_idx = NONE, .obsolete_idx = NONE},
    {"Helper", .preq_idx = NONE, .obsolete_idx = NONE, .is_specialist = 1, .psych = 2}
};
static smac_world_size g_world_sizes[5] = {
    {"Size 1", 16, 32}, {"Size 2", 24, 48}, {"Size 3", 32, 64},
    {"Size 4", 48, 96}, {"Size 5", 64, 128}
};

static void init_synth_rules(smac_rules *rules, int expansion)
{
    memset(rules, 0, sizeof *rules);
    memset(g_factions, 0, sizeof g_factions);
    const char *const stems[] = {"GROUP1", "GROUP2", "GROUP3"};
    for (size_t i = 0; i < COUNT(g_factions); ++i) {
        if (smac_faction_init_default(&g_factions[i], stems[i], stems[i], "Leader") != 0)
            abort();
    }
    if (expansion) {
        snprintf(g_factions[1].mods[0].kind, sizeof g_factions[1].mods[0].kind, "ALIEN");
        g_factions[1].mod_count = 1u;
    }
    for (size_t i = 0; i < COUNT(g_facilities); ++i)
        if (!g_facilities[i].name[0]) g_facilities[i].preq_idx = SMAC_PREQ_DISABLE;
    for (size_t i = 0; i < COUNT(g_socio); ++i)
        g_socio[i] = (smac_socio_model){.category_idx = i / 4u, .slot_idx = i % 4u, .preq_idx = NONE};
    rules->rules = g_rows; rules->rule_count = COUNT(g_rows);
    rules->resources = g_res; rules->resource_count = COUNT(g_res);
    rules->chassis = g_chassis; rules->chassis_count = COUNT(g_chassis);
    rules->reactors = g_reactors; rules->reactor_count = COUNT(g_reactors);
    rules->weapons = g_weapons; rules->weapon_count = COUNT(g_weapons);
    rules->defenses = g_defenses; rules->defense_count = COUNT(g_defenses);
    rules->abilities = g_abilities; rules->ability_count = COUNT(g_abilities);
    rules->units = g_units; rules->unit_count = COUNT(g_units);
    rules->facilities = g_facilities; rules->facility_count = COUNT(g_facilities);
    rules->techs = g_techs; rules->tech_count = COUNT(g_techs);
    rules->factions = g_factions; rules->faction_count = COUNT(g_factions);
    rules->socio_models = g_socio; rules->socio_model_count = COUNT(g_socio);
    rules->citizens = g_citizens; rules->citizen_count = COUNT(g_citizens);
    rules->world_sizes = g_world_sizes; rules->world_size_count = COUNT(g_world_sizes);
}

static void free_synth_factions(void)
{
    for (size_t i = 0; i < COUNT(g_factions); ++i)
        smac_faction_free(&g_factions[i]);
}

static int seed_world(const smac_rules *rules, smac_world *w, int expansion)
{
    memset(w, 0, sizeof *w);
    smac_world_gen_opts opts = {
        .world_size_idx = 0,
        .ocean_level = 1,
        .erosion_level = 1,
        .cloud_cover = 1,
        .native_life = 1,
        .difficulty = 2,
        .game_rules = SMAC_RULE_VICTORY_CONQUEST | SMAC_RULE_VICTORY_TRANSCENDENCE
    };
    if (smac_world_init_generated(w, rules, &opts, UINT64_C(0x13572468), 0x02u) != 0)
        return -1;
    w->ruleset_is_expansion = (uint32_t)(expansion ? 1u : 0u);
    return 0;
}

static int send_cmd(smac_ui_state *ui, smac_world *w, smac_seats *seats,
                    int dev, smac_command cmd, float x, float y,
                    float dx, float dy, float zoom)
{
    const smac_device *d = smac_seats_device(seats, dev);
    if (!d) return -1;
    smac_input_event ev = {
        .cmd = cmd,
        .device = dev,
        .player = d->player,
        .epoch = seats->epoch,
        .instance = d->instance,
        .generation = d->generation,
        .x = x,
        .y = y,
        .dx = dx,
        .dy = dy,
        .zoom = zoom
    };
    return smac_ui_handle_event(ui, w, seats, &ev);
}

static int tap_rect(smac_ui_state *ui, smac_world *w, smac_seats *seats,
                    int dev, smac_ui_rect r)
{
    float cx = (float)(r.x + r.w / 2);
    float cy = (float)(r.y + r.h / 2);
    return send_cmd(ui, w, seats, dev, SMAC_CMD_SELECT, cx, cy, 0.0f, 0.0f, 0.0f);
}

static int test_touch_only_editor_and_authority(void)
{
    int result = 1;
    smac_rules rules;
    smac_world w = {0};
    smac_ui_state ui = {0};
    smac_ui_layout lay;
    smac_seats seats;

    init_synth_rules(&rules, 0);
    CHECK(seed_world(&rules, &w, 0) == 0);
    smac_seats_init(&seats);
    int touch_dev = smac_seats_register(&seats, SMAC_DEV_TOUCH, "touchscreen", SMAC_SEAT_TOUCH_INSTANCE);
    int noise_pad = smac_seats_register(&seats, SMAC_DEV_CONTROLLER, "unowned-pad", 99);
    CHECK(touch_dev >= 0 && noise_pad >= 0);
    CHECK(smac_seats_adopt(&seats, touch_dev, 1u) == 0);

    smac_ui_init(&ui, &w, &seats, 800u, 600u);
    smac_ui_compute_layout_for_ui(&ui, 800u, 600u, &lay);

    /* Open Game Menu -> Editor via direct touch taps (no cursor hover). */
    CHECK(tap_rect(&ui, &w, &seats, touch_dev, lay.bar_buttons[SMAC_UI_BAR_MENU]) == 1);
    CHECK(ui.screen == SMAC_UI_SCREEN_MENU && ui.cursor_from_pointer == 1);
    CHECK(tap_rect(&ui, &w, &seats, touch_dev, lay.menu_items[SMAC_UI_MENU_EDITOR]) == 1);
    CHECK(ui.screen == SMAC_UI_SCREEN_EDITOR);

    /* Unauthorized pad noise must be rejected cleanly inside editor. */
    uint64_t world_before = smac_world_hash(&w);
    CHECK(send_cmd(&ui, &w, &seats, noise_pad, SMAC_CMD_CANCEL, 0, 0, 0, 0, 0) == 0);
    CHECK(send_cmd(&ui, &w, &seats, noise_pad, SMAC_CMD_CURSOR_RIGHT, 0, 0, 0, 0, 0) == 0);
    CHECK(ui.screen == SMAC_UI_SCREEN_EDITOR && smac_world_hash(&w) == world_before);

    /* Switch to Entities tab, edit base name via touch virtual keyboard. */
    CHECK(tap_rect(&ui, &w, &seats, touch_dev, lay.editor_tabs[1]) == 1);
    CHECK(ui.editor_tab == 1u);
    CHECK(tap_rect(&ui, &w, &seats, touch_dev,
                   (smac_ui_rect){lay.editor_panel.x + 20, lay.editor_prev[4].y,
                                  lay.editor_prev[4].h, lay.editor_prev[4].h}) == 1);
    CHECK(ui.screen == SMAC_UI_SCREEN_TEXT_ENTRY);
    CHECK(tap_rect(&ui, &w, &seats, touch_dev, lay.text_keys[0][0]) == 1);
    CHECK(tap_rect(&ui, &w, &seats, touch_dev, lay.text_btns[2]) == 1);
    CHECK(ui.screen == SMAC_UI_SCREEN_EDITOR && ui.editor_base_name[0] != '\0');

    /* Paint mode via touch tap, pan, pinch-zoom, long-press erase toggle, grid toggle, M-button exit. */
    CHECK(tap_rect(&ui, &w, &seats, touch_dev, lay.editor_btns[1]) == 1);
    CHECK(ui.screen == SMAC_UI_SCREEN_MAP && ui.editor_paint_mode == 1);
    CHECK(send_cmd(&ui, &w, &seats, touch_dev, SMAC_CMD_PAN, 0, 0, 24.0f, 12.0f, 0.0f) == 1);
    CHECK(send_cmd(&ui, &w, &seats, touch_dev, SMAC_CMD_ZOOM, 400.0f, 220.0f, 0.0f, 0.0f, 1.25f) == 1);

    uint8_t prev_erase = ui.editor_brush_erase;
    CHECK(send_cmd(&ui, &w, &seats, touch_dev, SMAC_CMD_CONTEXT, 400.0f, 220.0f, 0, 0, 0) == 1);
    CHECK(ui.editor_brush_erase != prev_erase);
    CHECK(send_cmd(&ui, &w, &seats, touch_dev, SMAC_CMD_CONTEXT, 400.0f, 220.0f, 0, 0, 0) == 1);
    CHECK(ui.editor_brush_erase == prev_erase);

    smac_ui_compute_layout_for_ui(&ui, 800u, 600u, &lay);
    int grid_before = ui.prefs.show_grid;
    if (lay.has_console) {
        CHECK(tap_rect(&ui, &w, &seats, touch_dev, lay.console_grid_btn) == 1);
        CHECK(ui.prefs.show_grid == !grid_before);
        CHECK(tap_rect(&ui, &w, &seats, touch_dev, lay.console_m_btn) == 1);
    } else {
        CHECK(send_cmd(&ui, &w, &seats, touch_dev, SMAC_CMD_NAV_BACK, 0, 0, 0, 0, 0) == 1);
    }
    CHECK(ui.screen == SMAC_UI_SCREEN_EDITOR && ui.editor_paint_mode == 0);

    /* Switch back to Map tab, enter Paint, tap center viewport tile to paint, Undo, and Playtest. */
    CHECK(tap_rect(&ui, &w, &seats, touch_dev, lay.editor_tabs[0]) == 1);
    CHECK(tap_rect(&ui, &w, &seats, touch_dev, lay.editor_btns[1]) == 1);
    uint64_t pre_paint_hash = smac_world_hash(&w);
    CHECK(send_cmd(&ui, &w, &seats, touch_dev, SMAC_CMD_SELECT, 400.0f, 200.0f, 0, 0, 0) == 1);
    CHECK(smac_world_hash(&w) != pre_paint_hash);
    CHECK(send_cmd(&ui, &w, &seats, touch_dev, SMAC_CMD_CANCEL, 0, 0, 0, 0, 0) == 1);
    CHECK(ui.screen == SMAC_UI_SCREEN_EDITOR);
    CHECK(tap_rect(&ui, &w, &seats, touch_dev, lay.editor_btns[2]) == 1);
    CHECK(smac_world_hash(&w) == pre_paint_hash);
    CHECK(tap_rect(&ui, &w, &seats, touch_dev, lay.editor_btns[5]) == 1);
    CHECK(ui.screen == SMAC_UI_SCREEN_MAP && ui.editor_paint_mode == 0);

    result = 0;

cleanup:
    smac_ui_free(&ui);
    smac_world_free(&w);
    free_synth_factions();
    return result;
}

static int test_gamepad_only_expansion_editor(void)
{
    int result = 1;
    smac_rules rules;
    smac_world w = {0};
    smac_ui_state ui = {0};
    smac_seats seats;

    init_synth_rules(&rules, 1);
    CHECK(seed_world(&rules, &w, 1) == 0);
    smac_seats_init(&seats);
    int pad_p1 = smac_seats_register(&seats, SMAC_DEV_CONTROLLER, "xbox-handheld", 10);
    int kb_p2 = smac_seats_register(&seats, SMAC_DEV_MOUSE_KB, "mouse+kb", SMAC_SEAT_MOUSE_INSTANCE);
    CHECK(pad_p1 >= 0 && kb_p2 >= 0);
    CHECK(smac_seats_adopt(&seats, pad_p1, 1u) == 0);
    CHECK(smac_seats_adopt(&seats, kb_p2, 2u) == 0);

    smac_ui_init(&ui, &w, &seats, 800u, 600u);

    /* Unauthorized player-2 mouse+kb cannot open menu or alter cursor. */
    CHECK(send_cmd(&ui, &w, &seats, kb_p2, SMAC_CMD_MENU, 0, 0, 0, 0, 0) == 0);
    CHECK(ui.screen == SMAC_UI_SCREEN_MAP);

    /* Gamepad opens Menu -> steps to Editor -> opens Editor. */
    CHECK(send_cmd(&ui, &w, &seats, pad_p1, SMAC_CMD_MENU, 0, 0, 0, 0, 0) == 1);
    CHECK(ui.screen == SMAC_UI_SCREEN_MENU);
    for (unsigned i = 0; i < SMAC_UI_MENU_COUNT && ui.menu_cursor != SMAC_UI_MENU_EDITOR; ++i)
        CHECK(send_cmd(&ui, &w, &seats, pad_p1, SMAC_CMD_CURSOR_UP, 0, 0, 0, 0, 0) == 1);
    CHECK(ui.menu_cursor == SMAC_UI_MENU_EDITOR);
    CHECK(send_cmd(&ui, &w, &seats, pad_p1, SMAC_CMD_SELECT, 0, 0, 0, 0, 0) == 1);
    CHECK(ui.screen == SMAC_UI_SCREEN_EDITOR);

    /* Navigate via D-pad/CONTEXT to Scenario tab, increase credits cleanly. */
    int32_t before_ec = w.factions[1].energy_credits;
    CHECK(send_cmd(&ui, &w, &seats, pad_p1, SMAC_CMD_CONTEXT, 0, 0, 0, 0, 0) == 1);
    CHECK(send_cmd(&ui, &w, &seats, pad_p1, SMAC_CMD_CURSOR_RIGHT, 0, 0, 0, 0, 0) == 1);
    CHECK(send_cmd(&ui, &w, &seats, pad_p1, SMAC_CMD_CURSOR_RIGHT, 0, 0, 0, 0, 0) == 1);
    CHECK(ui.editor_tab == 2u);
    CHECK(send_cmd(&ui, &w, &seats, pad_p1, SMAC_CMD_SELECT, 0, 0, 0, 0, 0) == 1);
    CHECK(send_cmd(&ui, &w, &seats, pad_p1, SMAC_CMD_CURSOR_DOWN, 0, 0, 0, 0, 0) == 1);
    CHECK(send_cmd(&ui, &w, &seats, pad_p1, SMAC_CMD_CURSOR_RIGHT, 0, 0, 0, 0, 0) == 1);
    CHECK(w.factions[1].energy_credits == before_ec + 100);

    /* Switch to Paint mode via button zone, move cursor via D-pad, paint tile without pointer. */
    CHECK(send_cmd(&ui, &w, &seats, pad_p1, SMAC_CMD_CURSOR_UP, 0, 0, 0, 0, 0) == 1);
    CHECK(send_cmd(&ui, &w, &seats, pad_p1, SMAC_CMD_CONTEXT, 0, 0, 0, 0, 0) == 1);
    CHECK(send_cmd(&ui, &w, &seats, pad_p1, SMAC_CMD_CURSOR_LEFT, 0, 0, 0, 0, 0) == 1);
    CHECK(send_cmd(&ui, &w, &seats, pad_p1, SMAC_CMD_CURSOR_LEFT, 0, 0, 0, 0, 0) == 1);
    CHECK(send_cmd(&ui, &w, &seats, pad_p1, SMAC_CMD_CONTEXT, 0, 0, 0, 0, 0) == 1);
    CHECK(send_cmd(&ui, &w, &seats, pad_p1, SMAC_CMD_CURSOR_RIGHT, 0, 0, 0, 0, 0) == 1);
    CHECK(send_cmd(&ui, &w, &seats, pad_p1, SMAC_CMD_SELECT, 0, 0, 0, 0, 0) == 1);
    CHECK(ui.editor_paint_mode == 1 && ui.screen == SMAC_UI_SCREEN_MAP);

    CHECK(send_cmd(&ui, &w, &seats, pad_p1, SMAC_CMD_CURSOR_RIGHT, 0, 0, 0, 0, 0) == 1);
    uint64_t h0 = smac_world_hash(&w);
    CHECK(send_cmd(&ui, &w, &seats, pad_p1, SMAC_CMD_SELECT, 0, 0, 0, 0, 0) == 1);
    CHECK(smac_world_hash(&w) != h0);

    CHECK(send_cmd(&ui, &w, &seats, pad_p1, SMAC_CMD_CANCEL, 0, 0, 0, 0, 0) == 1);
    CHECK(ui.screen == SMAC_UI_SCREEN_EDITOR);
    CHECK(send_cmd(&ui, &w, &seats, pad_p1, SMAC_CMD_NAV_BACK, 0, 0, 0, 0, 0) == 1);
    CHECK(ui.screen == SMAC_UI_SCREEN_MAP && ui.editor_paint_mode == 0);
    result = 0;

cleanup:
    smac_ui_free(&ui);
    smac_world_free(&w);
    free_synth_factions();
    return result;
}

int main(void)
{
    if (test_touch_only_editor_and_authority() != 0) return 1;
    if (test_gamepad_only_expansion_editor() != 0) return 1;
    return 0;
}
