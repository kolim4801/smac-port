/* SPDX-License-Identifier: GPL-3.0-or-later */
#define _POSIX_C_SOURCE 200809L
#include "sim/internal.h"
#include "ui/internal.h"
#include "ui/session.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "%s:%d: %s\n", __func__, __LINE__, #expr); exit(EXIT_FAILURE); \
} } while (0)
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

static smac_chassis chassis[] = {{.name = "Foot", .speed = 2}};
static smac_reactor reactors[] = {{.power = 1}};
static smac_weapon weapons[] = {{.name = "Colony Pod"}, {.name = "Hand Weapons", .offense = 1}};
static smac_defense defenses[] = {{.name = "Bare", .defense = 1}};
static smac_unit_proto units[] = {
    {.name = "Colony Pod", .chassis_name = "Foot", .weapon_name = "Colony Pod",
     .defense_name = "Bare", .plan = 8, .cost = 2, .preq_idx = SMAC_PREQ_NONE},
    {.name = "Infantry", .chassis_name = "Foot", .weapon_name = "Hand Weapons",
     .defense_name = "Bare", .cost = 2, .preq_idx = SMAC_PREQ_NONE}
};
static smac_facility facilities[] = {
    {.name = "Recycling Tanks", .cost = 4, .preq_idx = SMAC_PREQ_NONE},
    {.name = "Recreation Commons", .cost = 4, .preq_idx = SMAC_PREQ_NONE}
};
static smac_faction factions[6];
static smac_tech techs[] = {{.name = "Synthetic", .id = "Synth",
                            .preq1_idx = SMAC_PREQ_NONE, .preq2_idx = SMAC_PREQ_NONE}};
static const smac_rules rules = {
    .chassis = chassis, .chassis_count = COUNT(chassis), .reactors = reactors, .reactor_count = COUNT(reactors),
    .weapons = weapons, .weapon_count = COUNT(weapons), .defenses = defenses, .defense_count = COUNT(defenses),
    .units = units, .unit_count = COUNT(units), .facilities = facilities, .facility_count = COUNT(facilities),
    .factions = factions, .faction_count = COUNT(factions), .techs = techs, .tech_count = COUNT(techs)
};

typedef struct {
    smac_world world;
    smac_ui_state ui;
    smac_seats seats;
    int device;
} fixture;

static void place(smac_world *w, size_t i, int16_t x, int16_t y)
{
    smac_sim_unit *u = &w->units[i];
    int16_t old_x = u->x, old_y = u->y;
    uint32_t occupant;
    u->x = x;
    u->y = y;
    if (smac_world_find_unit_at(w, old_x, old_y, 0, &occupant))
        smac_world_tile_at(w, old_x, old_y)->items &= ~SMAC_ITEM_UNIT;
    smac_world_tile_at(w, x, y)->items |= SMAC_ITEM_UNIT;
}

static void setup_world(smac_world *w, uint8_t mask)
{
    smac_map_tile tiles[60];
    for (size_t i = 0; i < COUNT(tiles); ++i)
        tiles[i] = (smac_map_tile){{4u << 5, 0, 0, 1, 0, 0, 0x80, 0xff}};
    smac_map map = {.axis_x = 12, .axis_y = 10, .tiles = tiles, .tile_count = COUNT(tiles)};
    CHECK(smac_world_init_from_map(w, &rules, &map, 123, 0xfe) != 0);
    CHECK(!smac_world_init_from_map(w, &rules, &map, 123, mask));
    CHECK(w->unit_count == 12 && w->units[0].proto_id == 0 && w->units[1].proto_id == 1);
    for (size_t i = 2; i < w->unit_count; ++i) place(w, i, 2 * ((i - 2) % 6), i < 8 ? 8 : 6);
    place(w, 0, 4, 4);
    place(w, 1, 6, 4);
}

static int event(fixture *f, int dev, smac_command cmd, int x, int y)
{
    smac_input_event ev = {.cmd = cmd, .device = dev, .x = x, .y = y,
                           .player = smac_seats_device(&f->seats, dev)->player};
    return smac_ui_handle_event(&f->ui, &f->world, &f->seats, &ev);
}

#define PRESS(cmd) CHECK(event(&f, f.device, SMAC_CMD_##cmd, 0, 0) == 1)
static void click(fixture *f, smac_ui_rect r)
{
    int x = r.x + r.w / 2, y = r.y + r.h / 2;
    CHECK(r.w > 0 && r.h > 0);
    if (smac_seats_device(&f->seats, f->device)->kind == SMAC_DEV_MOUSE_KB)
        CHECK(event(f, f->device, SMAC_CMD_CURSOR, x, y) == 0);
    CHECK(event(f, f->device, SMAC_CMD_SELECT, x, y) == 1);
}

static void pad_menu_wrap_select(fixture *f, unsigned item)
{
    for (unsigned step = item; step < SMAC_UI_MENU_COUNT; ++step)
        CHECK(event(f, f->device, SMAC_CMD_CURSOR_UP, 0, 0) == 1);
    CHECK(event(f, f->device, SMAC_CMD_SELECT, 0, 0) == 1);
}

static uint32_t fb[800 * 600];

static void render(fixture *f, smac_ui_screen screen)
{
    smac_iso_assets assets = {0};
    CHECK(f->ui.screen == screen);
    CHECK(!smac_ui_render(&f->ui, &f->world, &assets, fb, 800, 600));
    CHECK(!smac_ui_render(&f->ui, &f->world, &assets, fb, 320, 240));
}

static void test_three_input_modes_equivalence(void)
{
    uint64_t expected_hash = 0;
    uint32_t expected_worked = 0;
    for (smac_device_kind kind = SMAC_DEV_MOUSE_KB; kind <= SMAC_DEV_TOUCH; ++kind) {
        fixture f = {0};
        int pad = kind == SMAC_DEV_CONTROLLER;
        smac_ui_layout lay;
        setup_world(&f.world, 0x02);
        smac_seats_init(&f.seats);
        f.device = smac_seats_register(&f.seats, kind, "Input", 1);
        CHECK(!smac_seats_adopt(&f.seats, f.device, 1));
        smac_ui_init(&f.ui, &f.world, &f.seats, 800, 600);
        smac_ui_compute_layout(800, 600, &lay);
        render(&f, SMAC_UI_SCREEN_MAP);
        PRESS(MAP_TOGGLE);
        CHECK(f.ui.show_minimap);
        render(&f, SMAC_UI_SCREEN_MAP);
        if (pad) {
            PRESS(CURSOR_RIGHT); PRESS(SELECT);
            PRESS(CONTEXT); PRESS(CURSOR_RIGHT); PRESS(SELECT);
            PRESS(CURSOR_DOWN); PRESS(SELECT);
        } else {
            int32_t x, y;
            CHECK(!smac_iso_tile_to_screen(&f.world, &f.ui.cam, 1, 5, 3, 800, 600, &x, &y));
            click(&f, (smac_ui_rect){x, y, 1, 1});
            click(&f, lay.bar_buttons[SMAC_UI_BAR_FOUND_BASE]);
            click(&f, lay.bar_buttons[SMAC_UI_BAR_OPEN_BASE]);
        }
        CHECK(f.world.base_count == 1 && f.world.bases[0].x == 5 && f.world.bases[0].y == 3);
        render(&f, SMAC_UI_SCREEN_BASE);
        uint32_t worked = f.world.bases[0].worked_mask;
        unsigned slot = 1;
        while (slot < SMAC_SIM_BASE_RADIUS_TILES && !(worked & (1u << slot))) ++slot;
        CHECK(slot < SMAC_SIM_BASE_RADIUS_TILES);
        if (pad) {
            for (unsigned i = 1; i < slot; ++i) { PRESS(CURSOR_RIGHT); }
            PRESS(SELECT); PRESS(CONTEXT); PRESS(CURSOR_DOWN); PRESS(CURSOR_DOWN); PRESS(SELECT);
            PRESS(MENU); PRESS(MENU);
        } else {
            click(&f, lay.base_slots[slot]);
            click(&f, lay.base_prod_rows[2]);
            click(&f, lay.base_close_btn);
            click(&f, lay.bar_buttons[SMAC_UI_BAR_MENU]);
        }
        CHECK(f.world.bases[0].worked_mask == (worked ^ (1u << slot)));
        CHECK(f.world.bases[0].prod_is_facility && f.world.bases[0].prod_id == 0);
        render(&f, SMAC_UI_SCREEN_MENU);
        uint64_t saved = smac_world_hash(&f.world);
        if (pad) { PRESS(CURSOR_DOWN); PRESS(SELECT); }
        else click(&f, lay.menu_items[SMAC_UI_MENU_SAVE]);
        CHECK(f.ui.checkpoint_len > 0);
        if (pad) { PRESS(CURSOR_RIGHT); PRESS(SELECT); PRESS(MENU); }
        else {
            click(&f, lay.bar_buttons[SMAC_UI_BAR_END_TURN]);
            click(&f, lay.bar_buttons[SMAC_UI_BAR_MENU]);
        }
        CHECK(smac_world_hash(&f.world) != saved);
        if (pad) pad_menu_wrap_select(&f, SMAC_UI_MENU_LOAD);
        else click(&f, lay.menu_items[SMAC_UI_MENU_LOAD]);
        CHECK(f.ui.screen == SMAC_UI_SCREEN_MAP && smac_world_hash(&f.world) == saved);
        CHECK(f.world.base_count == 1 && f.world.bases[0].prod_is_facility && f.world.bases[0].prod_id == 0);
        CHECK(f.world.units[1].alive && f.world.units[1].x == 6 && f.world.units[1].y == 4);
        if (kind == SMAC_DEV_MOUSE_KB) { expected_hash = saved; expected_worked = f.world.bases[0].worked_mask; }
        CHECK(saved == expected_hash && f.world.bases[0].worked_mask == expected_worked);
        smac_ui_free(&f.ui);
        smac_world_free(&f.world);
    }
}

static void check_curtain(fixture *f, unsigned pending)
{
    smac_ui_layout lay;
    smac_iso_assets assets = {0};
    CHECK(f->ui.screen == SMAC_UI_SCREEN_HANDOVER && f->ui.pending_faction == pending);
    CHECK(f->ui.viewer_faction == 0 && f->seats.active_player == 0);
    smac_ui_compute_layout(640, 480, &lay);
    CHECK(!smac_ui_render(&f->ui, &f->world, &assets, fb, 640, 480));
    for (int y = 0; y < 480; ++y)
        for (int x = 0; x < 640; ++x)
            if (!smac_ui_rect_contains(&lay.handover_panel, x, y)) CHECK(fb[y * 640 + x] == 0x141A24FFu);
}

static void test_hotseat_handover_and_authority(void)
{
    fixture f = {0};
    setup_world(&f.world, 0x7e);
    CHECK(smac_ui_count_humans(&f.world) == 6 && SMAC_INPUT_MAX_PLAYERS == 6);
    smac_seats_init(&f.seats);
    int pad1 = smac_seats_register(&f.seats, SMAC_DEV_CONTROLLER, "Pad 1", 1);
    int pad2 = smac_seats_register(&f.seats, SMAC_DEV_CONTROLLER, "Pad 2", 2);
    int mouse = smac_seats_register(&f.seats, SMAC_DEV_MOUSE_KB, "Mouse", SMAC_SEAT_MOUSE_INSTANCE);
    CHECK(smac_seats_register(&f.seats, SMAC_DEV_TOUCH, "Touch", SMAC_SEAT_TOUCH_INSTANCE) >= 0);
    CHECK(mouse >= 0 && !smac_seats_adopt(&f.seats, pad1, 1) && !smac_seats_adopt(&f.seats, pad2, 2));
    smac_ui_init(&f.ui, &f.world, &f.seats, 640, 480);
    CHECK(event(&f, pad2, SMAC_CMD_SELECT, 0, 0) == 0); check_curtain(&f, 1);
    f.device = pad1; PRESS(SELECT);
    CHECK(f.ui.viewer_faction == 1 && f.seats.active_player == 1);
    uint64_t saved = smac_world_hash(&f.world);
    CHECK(event(&f, pad2, SMAC_CMD_CURSOR_RIGHT, 0, 0) == 0);
    CHECK(event(&f, pad2, SMAC_CMD_MENU, 0, 0) == 0);
    CHECK(event(&f, pad2, SMAC_CMD_SELECT, 0, 0) == 0 && smac_world_hash(&f.world) == saved);
    PRESS(MENU); PRESS(CURSOR_DOWN); PRESS(SELECT); CHECK(f.ui.checkpoint_len > 0);
    PRESS(MENU); pad_menu_wrap_select(&f, SMAC_UI_MENU_END_TURN); check_curtain(&f, 2);
    f.device = pad2; PRESS(SELECT); PRESS(MENU); pad_menu_wrap_select(&f, SMAC_UI_MENU_END_TURN);
    check_curtain(&f, 3);
    CHECK(event(&f, mouse, SMAC_CMD_SELECT, 320, 300) == 1);
    CHECK(f.ui.viewer_faction == 3 && f.seats.active_player == 3 && smac_seats_device(&f.seats, mouse)->player == 3);
    f.device = mouse; PRESS(MENU); PRESS(CURSOR_DOWN); PRESS(CURSOR_DOWN); PRESS(SELECT);
    CHECK(smac_world_hash(&f.world) == saved); check_curtain(&f, 1);
    smac_ui_free(&f.ui); smac_world_free(&f.world);
}

static void test_ending_and_retire_ui_modes(void)
{
    uint64_t retirement_hash = 0, continued_hash = 0, corner_hash = 0;
    for (smac_device_kind kind = SMAC_DEV_MOUSE_KB; kind <= SMAC_DEV_TOUCH; ++kind) {
        fixture f = {0};
        int pad = kind == SMAC_DEV_CONTROLLER;
        smac_ui_layout lay;
        smac_ui_compute_layout(800, 600, &lay);
        setup_world(&f.world, 0x02);
        smac_seats_init(&f.seats);
        f.device = smac_seats_register(&f.seats, kind, "Input", 1);
        CHECK(!smac_seats_adopt(&f.seats, f.device, 1));
        smac_ui_init(&f.ui, &f.world, &f.seats, 800, 600);

        PRESS(MENU);
        if (pad) pad_menu_wrap_select(&f, SMAC_UI_MENU_RETIRE);
        else click(&f, lay.menu_items[SMAC_UI_MENU_RETIRE]);
        CHECK(f.world.victory_type == SMAC_VICTORY_RETIREMENT && !smac_world_can_continue(&f.world));
        render(&f, SMAC_UI_SCREEN_ENDING);
        PRESS(CANCEL);
        CHECK(f.ui.quit_requested == 1);
        uint64_t hash = smac_world_hash(&f.world);
        if (kind == SMAC_DEV_MOUSE_KB) retirement_hash = hash;
        CHECK(hash == retirement_hash);
        smac_ui_free(&f.ui);
        smac_world_free(&f.world);

        setup_world(&f.world, 0x02);
        f.world.turn = 5;
        f.world.year = 2105;
        for (unsigned i = 2; i <= 6; ++i) f.world.factions[i].eliminated = 1;
        CHECK(smac_world_check_victory(&f.world) == 1);
        CHECK(f.world.victory_type == SMAC_VICTORY_CONQUEST);
        int other = smac_seats_register(&f.seats, SMAC_DEV_CONTROLLER, "Seat 2", 2);
        CHECK(!smac_seats_adopt(&f.seats, other, 2));
        smac_ui_init(&f.ui, &f.world, &f.seats, 800, 600);
        CHECK(smac_world_can_continue(&f.world) && f.ui.ending_cursor == 0);
        render(&f, SMAC_UI_SCREEN_ENDING);
        CHECK(event(&f, other, SMAC_CMD_SELECT, 0, 0) == 0);
        CHECK(f.ui.screen == SMAC_UI_SCREEN_ENDING && smac_world_can_continue(&f.world));
        if (pad) { PRESS(SELECT); }
        else click(&f, lay.ending_continue_btn);
        CHECK(f.world.game_continued == 1 && f.ui.screen == SMAC_UI_SCREEN_MAP && !f.ui.quit_requested);
        hash = smac_world_hash(&f.world);
        if (kind == SMAC_DEV_MOUSE_KB) continued_hash = hash;
        CHECK(hash == continued_hash);

        /* Reopen the conquest ending to exercise the other choice. */
        f.world.game_continued = 0;
        smac_ui_free(&f.ui);
        smac_ui_init(&f.ui, &f.world, &f.seats, 800, 600);
        CHECK(f.ui.screen == SMAC_UI_SCREEN_ENDING);
        if (pad) { PRESS(CURSOR_DOWN); PRESS(SELECT); }
        else click(&f, lay.ending_quit_btn);
        CHECK(f.ui.quit_requested == 1 && !f.world.game_continued);
        smac_ui_free(&f.ui);
        smac_world_free(&f.world);

        setup_world(&f.world, 0x02);
        CHECK(!smac_sim_add_base(&f.world, 1, 4, 4, "Capital", 2, NULL));
        f.world.bases[0].facilities_mask[0] |= UINT64_C(1);
        smac_seats_init(&f.seats);
        f.device = smac_seats_register(&f.seats, kind, "Input", 1);
        CHECK(!smac_seats_adopt(&f.seats, f.device, 1));
        smac_ui_init(&f.ui, &f.world, &f.seats, 800, 600);

        f.world.factions[1].energy_credits = 0;
        PRESS(MENU);
        render(&f, SMAC_UI_SCREEN_MENU);
        if (pad) pad_menu_wrap_select(&f, SMAC_UI_MENU_CORNER_MARKET);
        else click(&f, lay.menu_items[SMAC_UI_MENU_CORNER_MARKET]);
        CHECK(!f.world.corner_market_faction && f.ui.screen == SMAC_UI_SCREEN_MAP);

        int32_t cost = smac_world_corner_market_cost(&f.world, 1);
        CHECK(cost > 0);
        f.world.factions[1].energy_credits = cost;
        PRESS(MENU);
        if (pad) pad_menu_wrap_select(&f, SMAC_UI_MENU_CORNER_MARKET);
        else click(&f, lay.menu_items[SMAC_UI_MENU_CORNER_MARKET]);
        CHECK(f.world.corner_market_faction == 1 && f.world.corner_market_turn == f.world.turn + 20 &&
              f.world.factions[1].energy_credits == 0 && f.ui.screen == SMAC_UI_SCREEN_MAP);
        hash = smac_world_hash(&f.world);
        if (kind == SMAC_DEV_MOUSE_KB) corner_hash = hash;
        CHECK(hash == corner_hash);
        smac_ui_free(&f.ui);
        smac_world_free(&f.world);
    }

    fixture f = {0};
    smac_ui_layout lay;
    setup_world(&f.world, 0x06);
    smac_seats_init(&f.seats);
    f.device = smac_seats_register(&f.seats, SMAC_DEV_MOUSE_KB, "Seat 1", SMAC_SEAT_MOUSE_INSTANCE);
    int pad = smac_seats_register(&f.seats, SMAC_DEV_CONTROLLER, "Seat 2", 2);
    CHECK(!smac_seats_adopt(&f.seats, f.device, 1));
    CHECK(!smac_seats_adopt(&f.seats, pad, 2));
    smac_ui_init(&f.ui, &f.world, &f.seats, 800, 600);
    smac_ui_compute_layout(800, 600, &lay);

    check_curtain(&f, 1);
    PRESS(SELECT);
    CHECK(f.ui.screen == SMAC_UI_SCREEN_MAP && f.ui.viewer_faction == 1);
    PRESS(MENU);
    click(&f, lay.menu_items[SMAC_UI_MENU_RETIRE]);
    CHECK(f.world.factions[1].is_human == 0 && f.world.factions[1].hotseat_seat == 0 &&
          !f.world.factions[1].eliminated);
    CHECK(f.world.active_faction == 2);
    check_curtain(&f, 2);
    CHECK(event(&f, f.device, SMAC_CMD_SELECT, 0, 0) == 0);
    CHECK(event(&f, pad, SMAC_CMD_SELECT, 0, 0) == 1);
    CHECK(f.ui.screen == SMAC_UI_SCREEN_MAP && f.ui.viewer_faction == 2 && f.seats.active_player == 2);
    smac_ui_free(&f.ui);
    smac_world_free(&f.world);

    setup_world(&f.world, 0x06);
    uint32_t base_id;
    CHECK(!smac_sim_add_base(&f.world, 3, 8, 2, "Outpost", 2, &base_id));
    for (size_t i = 0; i < f.world.unit_count; ++i) {
        smac_sim_unit *u = &f.world.units[i];
        if (u->faction_id >= 3) smac_sim_kill_unit(&f.world, u);
    }
    smac_sim_check_eliminations(&f.world);
    CHECK(f.world.units[0].faction_id == 1 && f.world.protos[f.world.units[0].proto_id].plan == 8);
    /* Defer elimination until the round rolls over. */
    f.world.turn = 0;
    smac_sim_kill_unit(&f.world, &f.world.units[0]);
    f.world.turn = 1;
    f.world.active_faction = 2;
    smac_sim_sync_active_seat(&f.world);
    smac_ui_init(&f.ui, &f.world, &f.seats, 800, 600);
    check_curtain(&f, 2);
    CHECK(event(&f, pad, SMAC_CMD_SELECT, 0, 0) == 1);
    CHECK(f.ui.screen == SMAC_UI_SCREEN_MAP && f.ui.viewer_faction == 2);

    unsigned ai_econ = f.world.factions[3].alloc_econ;
    CHECK(smac_ui_end_turn_and_advance(&f.ui, &f.world, &f.seats) == 0);
    CHECK(f.world.factions[3].alloc_econ != ai_econ);
    CHECK(f.world.turn == 2 && f.world.factions[1].eliminated == 1 && f.world.active_faction == 2);
    CHECK(f.ui.screen == SMAC_UI_SCREEN_MAP && f.ui.viewer_faction == 2 && f.seats.active_player == 2);

    f.ui.screen = SMAC_UI_SCREEN_HANDOVER;
    f.ui.pending_faction = 1;
    f.world.active_faction = 1;
    CHECK(event(&f, f.device, SMAC_CMD_SELECT, 0, 0) == 0);
    smac_ui_free(&f.ui);
    smac_world_free(&f.world);

    setup_world(&f.world, 0x06);
    for (unsigned faction = 3; faction <= 6; ++faction)
        f.world.factions[faction].eliminated = 1;
    f.world.factions[1].diplo_flags[2] = f.world.factions[2].diplo_flags[1] =
        SMAC_DIPLO_COMMLINK | SMAC_DIPLO_PACT;
    CHECK(smac_world_check_victory(&f.world) == 1);
    CHECK(f.world.victory_type == SMAC_VICTORY_CONQUEST);
    f.world.active_faction = 2;
    smac_sim_sync_active_seat(&f.world);
    smac_ui_init(&f.ui, &f.world, &f.seats, 800, 600);

    check_curtain(&f, 2);
    CHECK(event(&f, f.device, SMAC_CMD_SELECT, 0, 0) == 0);
    CHECK(event(&f, pad, SMAC_CMD_SELECT, 0, 0) == 1);
    CHECK(f.ui.screen == SMAC_UI_SCREEN_ENDING && f.ui.viewer_faction == 2 && f.seats.active_player == 2);

    CHECK(smac_ui_do_save(&f.ui, &f.world) == 1 && f.ui.checkpoint_len > 0);
    CHECK(smac_ui_do_load(&f.ui, &f.world, &f.seats) == 1);
    check_curtain(&f, 2);
    CHECK(event(&f, f.device, SMAC_CMD_SELECT, 0, 0) == 0);
    CHECK(event(&f, pad, SMAC_CMD_SELECT, 0, 0) == 1);
    CHECK(f.ui.screen == SMAC_UI_SCREEN_ENDING && f.ui.viewer_faction == 2 && f.seats.active_player == 2);
    smac_ui_free(&f.ui);
    smac_world_free(&f.world);
}

static void test_disk_save_and_device_switch(void)
{
    fixture f1 = {0};
    char path[sizeof f1.ui.save_path];
    char dir_tmpl[sizeof path - (sizeof "/save.smac" - 1)];
    const char *tmpdir = getenv("TMPDIR");
    int len = snprintf(dir_tmpl, sizeof dir_tmpl, "%s/smac_ui_test_XXXXXX",
                       tmpdir && *tmpdir ? tmpdir : ".");
    CHECK(len > 0 && (size_t)len < sizeof dir_tmpl);
    CHECK(mkdtemp(dir_tmpl) != NULL);
    len = snprintf(path, sizeof path, "%s/save.smac", dir_tmpl);
    CHECK(len > 0 && (size_t)len < sizeof path);

    setup_world(&f1.world, 0x02);
    smac_seats_init(&f1.seats);
    f1.device = smac_seats_register(&f1.seats, SMAC_DEV_MOUSE_KB, "Mouse", SMAC_SEAT_MOUSE_INSTANCE);
    int pad = smac_seats_register(&f1.seats, SMAC_DEV_CONTROLLER, "Pad", 1);
    CHECK(!smac_seats_adopt(&f1.seats, f1.device, 1));
    CHECK(!smac_seats_adopt(&f1.seats, pad, 1));
    smac_ui_init(&f1.ui, &f1.world, &f1.seats, 800, 600);
    CHECK(smac_ui_set_save_path(&f1.ui, path) == 0);
    char oversized[261];
    memset(oversized, 'x', sizeof oversized - 1);
    oversized[sizeof oversized - 1] = '\0';
    CHECK(smac_ui_set_save_path(&f1.ui, oversized) == -1);
    CHECK(strcmp(f1.ui.save_path, path) == 0);

    CHECK(event(&f1, f1.device, SMAC_CMD_CURSOR, 10, 10) == 0);
    CHECK(f1.ui.cursor_from_pointer == 1);
    CHECK(event(&f1, pad, SMAC_CMD_CONTEXT, 0, 0) == 1);
    CHECK(f1.ui.bar_focus == 1);
    CHECK(event(&f1, pad, SMAC_CMD_CURSOR_RIGHT, 0, 0) == 1);
    CHECK(f1.ui.bar_index == SMAC_UI_BAR_FOUND_BASE);
    CHECK(event(&f1, f1.device, SMAC_CMD_CURSOR, 10, 10) == 0);
    CHECK(f1.ui.cursor_from_pointer == 1);
    CHECK(event(&f1, pad, SMAC_CMD_SELECT, 10, 10) == 1);
    CHECK(f1.ui.cursor_from_pointer == 0 && f1.world.base_count == 1);

    smac_ui_layout lay;
    smac_ui_compute_layout(800, 600, &lay);
    CHECK(event(&f1, pad, SMAC_CMD_MENU, 0, 0) == 1);
    CHECK(f1.ui.screen == SMAC_UI_SCREEN_MENU);
    click(&f1, lay.menu_items[SMAC_UI_MENU_SAVE]);
    CHECK(f1.world.base_count == 1 && f1.ui.checkpoint_len > 0);
    uint64_t saved = smac_world_hash(&f1.world);
    smac_ui_free(&f1.ui);
    smac_world_free(&f1.world);

    fixture f2 = {0};
    setup_world(&f2.world, 0x02);
    smac_seats_init(&f2.seats);
    f2.device = smac_seats_register(&f2.seats, SMAC_DEV_MOUSE_KB, "Mouse", SMAC_SEAT_MOUSE_INSTANCE);
    CHECK(!smac_seats_adopt(&f2.seats, f2.device, 1));
    smac_ui_init(&f2.ui, &f2.world, &f2.seats, 800, 600);
    CHECK(smac_ui_set_save_path(&f2.ui, path) == 0);
    CHECK(f2.world.base_count == 0);
    CHECK(event(&f2, f2.device, SMAC_CMD_MENU, 0, 0) == 1);
    CHECK(f2.ui.screen == SMAC_UI_SCREEN_MENU);
    click(&f2, lay.menu_items[SMAC_UI_MENU_LOAD]);
    CHECK(f2.world.base_count == 1 && smac_world_hash(&f2.world) == saved);
    smac_ui_free(&f2.ui);
    smac_world_free(&f2.world);
    CHECK(remove(path) == 0);
    CHECK(rmdir(dir_tmpl) == 0);

    fixture ai = {0};
    setup_world(&ai.world, 0x04);
    CHECK(ai.world.active_faction == 1);
    smac_seats_init(&ai.seats);
    ai.device = smac_seats_register(&ai.seats, SMAC_DEV_MOUSE_KB, "Mouse", SMAC_SEAT_MOUSE_INSTANCE);
    CHECK(!smac_seats_adopt(&ai.seats, ai.device, 1));
    smac_ui_init(&ai.ui, &ai.world, &ai.seats, 640, 480);
    CHECK(ai.ui.screen == SMAC_UI_SCREEN_HANDOVER && ai.ui.viewer_faction == 0 &&
          ai.seats.active_player == 0);
    CHECK(event(&ai, ai.device, SMAC_CMD_SELECT, 0, 0) == 0 && ai.world.active_faction == 1);
    CHECK(smac_ui_advance_ai_and_handover(&ai.ui, &ai.world, &ai.seats) == 0);
    CHECK(ai.world.active_faction == 2 && ai.ui.viewer_faction == 2 &&
          ai.ui.screen == SMAC_UI_SCREEN_MAP && ai.seats.active_player == 1);
    smac_ui_free(&ai.ui);
    smac_world_free(&ai.world);
}

static void test_owner_session_optional(void)
{
    const char *dir = getenv("SMAC_OWNER_DIR"), *ppm = getenv("SMAC_DUMP_UI_PPM");
    if (!dir || !*dir) return;
    smac_session s = {0};
    CHECK(!smac_session_open(&s, &(smac_session_cfg){.data_dir = dir, .vw = 800, .vh = 600, .human_mask = 0x02}, NULL));
    #define OWNER(command) CHECK(smac_ui_handle_event(&s.ui, &s.world, NULL, &(smac_input_event){.cmd = command}) == 1)
    CHECK(s.ui.screen == SMAC_UI_SCREEN_MAP && !smac_session_render(&s));
    OWNER(SMAC_CMD_MAP_TOGGLE); CHECK(!smac_session_render(&s));
    const smac_sim_unit *u = smac_ui_find_unit(&s.world, s.ui.selected_unit_id);
    OWNER(SMAC_CMD_CONTEXT); OWNER(SMAC_CMD_CURSOR_RIGHT);
    if (u && s.world.protos[u->proto_id].plan == 8) { OWNER(SMAC_CMD_SELECT); CHECK(s.world.base_count > 0); }
    OWNER(SMAC_CMD_CURSOR_RIGHT); OWNER(SMAC_CMD_SELECT);
    CHECK(s.ui.screen == SMAC_UI_SCREEN_BASE && !smac_session_render(&s));
    if (ppm && *ppm) CHECK(!smac_session_write_ppm(&s, ppm));
    uint64_t saved = smac_world_hash(&s.world);
    OWNER(SMAC_CMD_MENU); OWNER(SMAC_CMD_MENU); OWNER(SMAC_CMD_CURSOR_DOWN); OWNER(SMAC_CMD_SELECT);
    CHECK(s.ui.checkpoint_len > 0);
    OWNER(SMAC_CMD_MENU); OWNER(SMAC_CMD_CURSOR_DOWN); OWNER(SMAC_CMD_CURSOR_DOWN); OWNER(SMAC_CMD_SELECT);
    CHECK(s.ui.screen == SMAC_UI_SCREEN_MAP && smac_world_hash(&s.world) == saved);
    smac_session_close(&s);
    #undef OWNER
}

int main(void)
{
    test_three_input_modes_equivalence();
    test_hotseat_handover_and_authority();
    test_ending_and_retire_ui_modes();
    test_disk_save_and_device_switch();
    test_owner_session_optional();
    return EXIT_SUCCESS;
}
