/* SPDX-License-Identifier: GPL-3.0-or-later */
#define _POSIX_C_SOURCE 200809L
#include "sim/internal.h"
#include "ui/internal.h"
#include "ui/session.h"

#include <SDL2/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "%s:%d: %s\n", __func__, __LINE__, #expr); exit(EXIT_FAILURE); \
} } while (0)
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
static uint32_t fb[800 * 600];

#define ROW(n) {.col_count = 1, .is_num = {1}, .values = {n}}
static smac_rule_row hs_rows[70] = {
    [0] = ROW(3), [5] = ROW(10), [6] = ROW(10), [14] = ROW(50), [15] = ROW(50),
    [16] = ROW(50), [20] = ROW(10), [45] = ROW(20), [59] = ROW(1), [61] = ROW(1),
    [52] = {.col_count = 1, .raw = {"Optics"}}
};
#undef ROW
static smac_tech hs_techs[2] = {
    {"Doctrine", "Doc", .preq1_idx = SMAC_PREQ_NONE, .preq2_idx = SMAC_PREQ_NONE},
    {"Optics", "Optics", .preq1_idx = SMAC_PREQ_NONE, .preq2_idx = SMAC_PREQ_NONE}
};
static smac_citizen hs_citizens[2] = {
    {"Worker", .preq_idx = SMAC_PREQ_NONE, .obsolete_idx = -1},
    {"Technician", .is_specialist = 1, .econ = 3, .preq_idx = SMAC_PREQ_NONE, .obsolete_idx = -1}
};
#define DISABLED {.preq_idx = SMAC_PREQ_DISABLE}
static smac_socio_model hs_socio[16] = {
    {"Frontier", .preq_idx = SMAC_PREQ_NONE}, DISABLED, DISABLED, DISABLED,
    {"Simple", .preq_idx = SMAC_PREQ_NONE}, DISABLED, DISABLED, DISABLED,
    {"Simple", .preq_idx = SMAC_PREQ_NONE}, DISABLED, DISABLED, DISABLED,
    {"Simple", .preq_idx = SMAC_PREQ_NONE}, DISABLED, DISABLED, DISABLED
};
#undef DISABLED
static smac_chassis hs_chassis[2] = {
    {"Infantry", .speed = 1, .preq_idx = SMAC_PREQ_NONE},
    {"Speeder", .speed = 2, .preq_idx = SMAC_PREQ_NONE}
};
static smac_reactor hs_reactors[1] = {{"Fission", .power = 1, .preq_idx = SMAC_PREQ_NONE}};
static smac_weapon hs_weapons[4] = {
    {"Colony Pod", .mode = 8, .preq_idx = SMAC_PREQ_NONE},
    {"Hand Weapons", .offense = 1, .cost = 1, .preq_idx = SMAC_PREQ_NONE},
    {"Terraform", .mode = 9, .preq_idx = SMAC_PREQ_NONE},
    {"Probe", .mode = 11, .preq_idx = SMAC_PREQ_NONE}
};
static smac_defense hs_defenses[1] = {
    {"Scout Armor", .defense = 1, .cost = 1, .preq_idx = SMAC_PREQ_NONE}
};
static smac_unit_proto hs_units[2] = {
    {"Colony Pod", "Infantry", "Colony Pod", "Scout Armor", .plan = 8, .cost = 2, .preq_idx = SMAC_PREQ_NONE},
    {"Scout Patrol", "Infantry", "Hand Weapons", "Scout Armor", .cost = 2, .preq_idx = SMAC_PREQ_NONE}
};
static smac_facility hs_facs[1] = {
    {"Recreation Commons", .cost = 4, .preq_idx = SMAC_PREQ_NONE, .free_tech_idx = SMAC_PREQ_NONE}
};
static smac_faction hs_factions[6] = {
    {.file_stem = "FAC1"}, {.file_stem = "FAC2"}, {.file_stem = "FAC3"},
    {.file_stem = "FAC4"}, {.file_stem = "FAC5"}, {.file_stem = "FAC6"}
};
static smac_rules hs_rules = {
    .rules = hs_rows, .rule_count = COUNT(hs_rows), .techs = hs_techs, .tech_count = COUNT(hs_techs),
    .citizens = hs_citizens, .citizen_count = COUNT(hs_citizens),
    .socio_models = hs_socio, .socio_model_count = COUNT(hs_socio),
    .chassis = hs_chassis, .chassis_count = COUNT(hs_chassis),
    .reactors = hs_reactors, .reactor_count = COUNT(hs_reactors),
    .weapons = hs_weapons, .weapon_count = COUNT(hs_weapons),
    .defenses = hs_defenses, .defense_count = COUNT(hs_defenses),
    .units = hs_units, .unit_count = COUNT(hs_units),
    .facilities = hs_facs, .facility_count = COUNT(hs_facs),
    .factions = hs_factions, .faction_count = COUNT(hs_factions)
};

typedef struct { smac_world world; smac_ui_state ui; smac_seats seats; int device; } fixture;

static void place(smac_world *w, size_t i, int16_t x, int16_t y)
{
    smac_sim_unit *u = &w->units[i];
    int16_t old_x = u->x, old_y = u->y;
    u->x = x;
    u->y = y;
    smac_sim_refresh_unit_tile_flag(w, old_x, old_y);
    smac_sim_refresh_unit_tile_flag(w, x, y);
}

static void setup_world(smac_world *w, uint8_t mask, uint64_t seed)
{
    smac_map_tile tiles[60];
    for (size_t i = 0; i < COUNT(tiles); ++i)
        tiles[i] = (smac_map_tile){{4u << 5, 0, 0, 1, 0, 0, 0x80, 0xff}};
    smac_map map = {.axis_x = 12, .axis_y = 10, .tiles = tiles, .tile_count = COUNT(tiles)};
    CHECK(smac_world_init_from_map(w, &hs_rules, &map, seed, mask) == 0);
    for (size_t i = 0; i < w->unit_count; ++i) place(w, i, 2 * (i % 6), 2 * (i / 6));
}

static int event(fixture *f, int dev, smac_command cmd, int x, int y)
{
    smac_input_event ev = {.cmd = cmd, .device = dev, .x = x, .y = y,
                           .player = smac_seats_device(&f->seats, dev)->player};
    return smac_ui_handle_event(&f->ui, &f->world, &f->seats, &ev);
}

static void click(fixture *f, int dev, smac_ui_rect r)
{
    int x = r.x + r.w / 2, y = r.y + r.h / 2;
    CHECK(r.w > 0 && r.h > 0);
    if (smac_seats_device(&f->seats, dev)->kind == SMAC_DEV_MOUSE_KB)
        CHECK(event(f, dev, SMAC_CMD_CURSOR, x, y) == 0);
    CHECK(event(f, dev, SMAC_CMD_SELECT, x, y) == 1);
}

static void render_both(fixture *f, smac_ui_screen s)
{
    smac_iso_assets assets = {0};
    CHECK(f->ui.screen == s);
    CHECK(smac_ui_render(&f->ui, &f->world, &assets, fb, 800, 600) == 0);
    CHECK(smac_ui_render(&f->ui, &f->world, &assets, fb, 320, 240) == 0);
}

static void check_curtain_frame(fixture *f, smac_ui_screen s, uint8_t pending)
{
    smac_ui_layout lay;
    smac_iso_assets assets = {0};
    CHECK(f->ui.screen == s && f->ui.pending_faction == pending);
    CHECK(f->ui.viewer_faction == 0 && f->seats.active_player == 0);
    smac_ui_compute_layout(640, 480, &lay);
    CHECK(smac_ui_render(&f->ui, &f->world, &assets, fb, 640, 480) == 0);
    for (int y = 0; y < 480; ++y)
        for (int x = 0; x < 640; ++x)
            if (!smac_ui_rect_contains(&lay.handover_panel, x, y))
                CHECK(fb[y * 640 + x] == 0x141A24FFu);
}

#define PRESS(dev, cmd) CHECK(event(&f, dev, SMAC_CMD_##cmd, 0, 0) == 1)
static void test_hotseat_setup_adoption_and_exclusivity(void)
{
    fixture f = {0};
    smac_ui_layout lay;
    setup_world(&f.world, 0x06, 101);
    smac_seats_init(&f.seats);
    int mouse = smac_seats_register(&f.seats, SMAC_DEV_MOUSE_KB, "Mouse", SMAC_SEAT_MOUSE_INSTANCE);
    int pad1 = smac_seats_register(&f.seats, SMAC_DEV_CONTROLLER, "Pad 1", 101);
    int pad2 = smac_seats_register(&f.seats, SMAC_DEV_CONTROLLER, "Pad 2", 102);
    int touch = smac_seats_register(&f.seats, SMAC_DEV_TOUCH, "Touch", SMAC_SEAT_TOUCH_INSTANCE);
    CHECK(mouse >= 0 && pad1 >= 0 && pad2 >= 0 && touch >= 0);
    const smac_device *m = smac_seats_device(&f.seats, mouse);
    const smac_device *p1 = smac_seats_device(&f.seats, pad1);
    const smac_device *p2 = smac_seats_device(&f.seats, pad2);
    const smac_device *t = smac_seats_device(&f.seats, touch);
    CHECK(!smac_seats_adopt(&f.seats, pad1, 1) && !smac_seats_adopt(&f.seats, mouse, 1));
    CHECK(!smac_seats_set_shared(&f.seats, mouse, 1) && p2->player == 0 && t->player == 0);
    smac_ui_init(&f.ui, &f.world, &f.seats, 800, 600);
    smac_ui_compute_layout_for_ui(&f.ui, 800, 600, &lay);
    CHECK(event(&f, pad2, SMAC_CMD_SELECT, 0, 0) == 0);
    CHECK(event(&f, touch, SMAC_CMD_SELECT, 0, 0) == 0);
    check_curtain_frame(&f, SMAC_UI_SCREEN_HANDOVER, 1);
    PRESS(pad1, SELECT);
    CHECK(f.ui.viewer_faction == 1 && f.seats.active_player == 1);

    PRESS(pad1, CONTEXT);
    PRESS(pad1, CURSOR_LEFT);
    PRESS(pad1, SELECT);
    CHECK(f.ui.screen == SMAC_UI_SCREEN_MENU);
    for (unsigned i = SMAC_UI_MENU_HOTSEAT; i < SMAC_UI_MENU_COUNT; ++i) PRESS(pad1, CURSOR_UP);
    PRESS(pad1, SELECT);
    CHECK(f.ui.screen == SMAC_UI_SCREEN_HOTSEAT);
    click(&f, mouse, lay.hotseat_rows[2]);
    click(&f, mouse, lay.hotseat_btns[2]);
    CHECK(p2->player == 1);
    click(&f, mouse, lay.hotseat_btns[3]);
    CHECK(p2->player == 0);
    click(&f, mouse, lay.hotseat_rows[0]);
    click(&f, mouse, lay.hotseat_btns[4]);
    CHECK(m->shared == 0);
    click(&f, mouse, lay.hotseat_btns[4]);
    CHECK(m->shared == 1);
    click(&f, mouse, lay.hotseat_rows[3]);
    click(&f, mouse, lay.hotseat_btns[2]);
    CHECK(t->player == 1);
    PRESS(mouse, CANCEL);
    PRESS(touch, MENU);
    click(&f, touch, lay.menu_items[SMAC_UI_MENU_HOTSEAT]);
    render_both(&f, SMAC_UI_SCREEN_HOTSEAT);
    click(&f, touch, lay.hotseat_rows[3]);
    click(&f, touch, lay.hotseat_btns[3]);
    CHECK(t->player == 0);
    click(&f, mouse, lay.hotseat_btns[5]);
    CHECK(f.ui.screen == SMAC_UI_SCREEN_MAP);

    CHECK(smac_ui_end_turn_and_advance(&f.ui, &f.world, &f.seats) == 0);
    CHECK(p1->player == 1 && p1->shared == 0);
    CHECK(event(&f, pad1, SMAC_CMD_SELECT, 0, 0) == 0);
    check_curtain_frame(&f, SMAC_UI_SCREEN_HANDOVER, 2);
    PRESS(mouse, SELECT);
    CHECK(m->player == 2 && m->shared == 1 && f.ui.viewer_faction == 2 && f.seats.active_player == 2);

    PRESS(mouse, MENU);
    smac_ui_rect item = lay.menu_items[SMAC_UI_MENU_HOTSEAT];
    CHECK(event(&f, touch, SMAC_CMD_SELECT, item.x + item.w / 2, item.y + item.h / 2) == 0);
    click(&f, mouse, item);
    CHECK(f.ui.screen == SMAC_UI_SCREEN_HOTSEAT);
    click(&f, mouse, lay.hotseat_rows[1]);
    for (int btn = 2; btn <= 4; ++btn) {
        click(&f, mouse, lay.hotseat_btns[btn]);
        CHECK(p1->player == 1 && p1->shared == 0);
        CHECK(strcmp(f.ui.status_msg, btn == 3 ? "Not your device" : "Device owned by another seat") == 0);
    }
    click(&f, mouse, lay.hotseat_rows[2]);
    click(&f, mouse, lay.hotseat_btns[2]);
    CHECK(p2->player == 2);
    click(&f, mouse, lay.hotseat_rows[3]);
    click(&f, mouse, lay.hotseat_btns[2]);
    CHECK(t->player == 2);
    click(&f, touch, lay.hotseat_btns[3]);
    CHECK(t->player == 0);
    click(&f, mouse, lay.hotseat_rows[0]);
    click(&f, mouse, lay.hotseat_btns[3]);
    CHECK(m->player == 0 && p2->player == 2 && f.ui.screen == SMAC_UI_SCREEN_HOTSEAT);
    CHECK(event(&f, mouse, SMAC_CMD_SELECT, 0, 0) == 0);
    PRESS(pad2, CONTEXT);
    PRESS(pad2, CURSOR_DOWN);
    PRESS(pad2, CURSOR_DOWN);
    PRESS(pad2, SELECT);
    PRESS(pad2, CURSOR_RIGHT);
    PRESS(pad2, SELECT);
    CHECK(p2->player == 0 && f.ui.reconnect_return_screen == SMAC_UI_SCREEN_MAP);
    check_curtain_frame(&f, SMAC_UI_SCREEN_RECONNECT, 2);
    smac_ui_free(&f.ui);
    smac_world_free(&f.world);
}

static void test_hotseat_curtain_zero_leakage_and_inactive_noise(void)
{
    static const smac_command cmds[] = {
        SMAC_CMD_SELECT, SMAC_CMD_CANCEL, SMAC_CMD_CONTEXT, SMAC_CMD_MENU,
        SMAC_CMD_CURSOR_UP, SMAC_CMD_CURSOR_DOWN, SMAC_CMD_CURSOR_LEFT,
        SMAC_CMD_CURSOR_RIGHT, SMAC_CMD_PAN, SMAC_CMD_ZOOM_IN, SMAC_CMD_ZOOM_OUT
    };
    static const smac_ui_screen screens[] = {
        SMAC_UI_SCREEN_MAP, SMAC_UI_SCREEN_BASE, SMAC_UI_SCREEN_MENU,
        SMAC_UI_SCREEN_SOCIO, SMAC_UI_SCREEN_WORKSHOP, SMAC_UI_SCREEN_DIPLO,
        SMAC_UI_SCREEN_COUNCIL, SMAC_UI_SCREEN_ORDERS, SMAC_UI_SCREEN_RESEARCH,
        SMAC_UI_SCREEN_DATALINKS, SMAC_UI_SCREEN_REPORTS, SMAC_UI_SCREEN_PREFS,
        SMAC_UI_SCREEN_FILES, SMAC_UI_SCREEN_TEXT_ENTRY, SMAC_UI_SCREEN_HOTSEAT,
        SMAC_UI_SCREEN_EDITOR
    };
    fixture f = {0};
    uint32_t b1;
    setup_world(&f.world, 0x06, 202);
    CHECK(smac_sim_add_base(&f.world, 1, 4, 4, "Home", 3, &b1) == 0);
    smac_seats_init(&f.seats);
    int pad1 = smac_seats_register(&f.seats, SMAC_DEV_CONTROLLER, "Pad 1", 101);
    int pad2 = smac_seats_register(&f.seats, SMAC_DEV_CONTROLLER, "Pad 2", 102);
    CHECK(pad1 >= 0 && pad2 >= 0);
    CHECK(!smac_seats_adopt(&f.seats, pad1, 1));
    CHECK(!smac_seats_adopt(&f.seats, pad2, 2));
    smac_ui_init(&f.ui, &f.world, &f.seats, 800, 600);
    CHECK(smac_ui_set_save_dir(&f.ui, ".") == 0);
    PRESS(pad1, SELECT);

    for (size_t s = 0; s < COUNT(screens); ++s) {
        switch (screens[s]) {
        case SMAC_UI_SCREEN_MAP:
            break;
        case SMAC_UI_SCREEN_BASE:
            smac_ui_open_base_screen(&f.ui, b1);
            break;
        case SMAC_UI_SCREEN_MENU:
            f.ui.screen = SMAC_UI_SCREEN_MENU;
            break;
        case SMAC_UI_SCREEN_SOCIO:
            smac_ui_open_socio(&f.ui, &f.world);
            break;
        case SMAC_UI_SCREEN_WORKSHOP:
            smac_ui_open_workshop(&f.ui, &f.world);
            break;
        case SMAC_UI_SCREEN_DIPLO:
            smac_ui_open_diplo(&f.ui, &f.world);
            break;
        case SMAC_UI_SCREEN_COUNCIL:
            smac_ui_open_council(&f.ui, &f.world);
            break;
        case SMAC_UI_SCREEN_ORDERS:
            f.ui.selected_unit_id = f.world.units[0].id;
            CHECK(smac_ui_open_orders(&f.ui, &f.world));
            break;
        case SMAC_UI_SCREEN_RESEARCH:
            smac_ui_open_research(&f.ui, &f.world);
            break;
        case SMAC_UI_SCREEN_DATALINKS:
            smac_ui_open_datalinks(&f.ui, &f.world, 0, 0);
            break;
        case SMAC_UI_SCREEN_REPORTS:
            smac_ui_open_reports(&f.ui, &f.world, 0);
            break;
        case SMAC_UI_SCREEN_PREFS:
            smac_ui_open_prefs(&f.ui);
            break;
        case SMAC_UI_SCREEN_FILES:
            smac_ui_open_files(&f.ui);
            break;
        case SMAC_UI_SCREEN_TEXT_ENTRY:
            smac_ui_open_text_entry(&f.ui, SMAC_UI_TEXT_RENAME_BASE,
                                    SMAC_UI_SCREEN_REPORTS, b1, "Home");
            break;
        case SMAC_UI_SCREEN_HOTSEAT:
            smac_ui_open_hotseat(&f.ui, &f.seats);
            break;
        case SMAC_UI_SCREEN_EDITOR:
            smac_ui_open_editor(&f.ui, &f.world);
            break;
        default:
            CHECK(0);
        }

        uint64_t h = smac_world_hash(&f.world);
        smac_ui_screen sc = f.ui.screen;
        CHECK(sc == screens[s]);
        for (size_t c = 0; c < COUNT(cmds); ++c) {
            CHECK(event(&f, pad2, cmds[c], 120, 120) == 0);
            CHECK(f.ui.screen == sc);
            CHECK(smac_world_hash(&f.world) == h);
        }
    }

    f.ui.cam.center_x = 4;
    f.ui.cam.center_y = 4;
    f.ui.cam.pan_px_x = 12;
    f.ui.cam.pan_px_y = 8;
    f.ui.cursor_x = 4;
    f.ui.cursor_y = 4;
    f.ui.pointer_x = 99;
    f.ui.pointer_y = 77;
    f.ui.cursor_from_pointer = 1;
    f.ui.pointer_device = pad1;
    f.ui.selected_unit_id = f.world.units[0].id;
    f.ui.open_base_id = b1;
    f.ui.menu_cursor = 5;
    f.ui.socio_draft[0] = 1;
    strcpy(f.ui.text_buf, "Secret");
    f.ui.menu_confirm_retire = 1;
    f.ui.orders_confirm_disband = 1;
    f.ui.confirm_end_turn = 1;
    strcpy(f.ui.status_msg, "Private info");

    CHECK(smac_ui_end_turn_and_advance(&f.ui, &f.world, &f.seats) == 0);
    check_curtain_frame(&f, SMAC_UI_SCREEN_HANDOVER, 2);
    CHECK(f.ui.cam.center_x == 0 && f.ui.cam.center_y == 0 &&
          f.ui.cam.pan_px_x == 0 && f.ui.cam.pan_px_y == 0);
    CHECK(f.ui.cursor_x == 0 && f.ui.cursor_y == 0 &&
          f.ui.pointer_x == 0 && f.ui.pointer_y == 0);
    CHECK(!f.ui.cursor_from_pointer && f.ui.pointer_device == -1);
    CHECK(!f.ui.selected_unit_id && !f.ui.open_base_id &&
          !f.ui.menu_cursor && !f.ui.socio_draft[0]);
    CHECK(!f.ui.text_buf[0] && !f.ui.status_msg[0] && !f.ui.menu_confirm_retire &&
          !f.ui.orders_confirm_disband && !f.ui.confirm_end_turn);
    smac_ui_free(&f.ui);
    smac_world_free(&f.world);
}

static void test_hotseat_sdl_queue_stale_input_and_touch_mouse_dedup(void)
{
    struct smac_input *in = smac_input_create(800, 600);
    CHECK(in);
    smac_seats *seats = smac_input_seats(in);
    int mouse = smac_seats_find(seats, SMAC_SEAT_MOUSE_INSTANCE);
    CHECK(mouse >= 0);
    CHECK(seats->active_player == 1);

    SDL_Event e = {.key = {.type = SDL_KEYDOWN, .keysym = {.scancode = SDL_SCANCODE_M}}};
    smac_input_handle_sdl(in, &e);
    e.key.type = SDL_KEYUP;
    smac_input_handle_sdl(in, &e);
    CHECK(!smac_seats_set_active(seats, 2));
    smac_input_event ev;
    CHECK(smac_input_next(in, &ev) == 0);

    CHECK(!smac_seats_set_active(seats, 1));
    e.key.type = SDL_KEYDOWN;
    e.key.keysym.scancode = SDL_SCANCODE_RETURN;
    smac_input_handle_sdl(in, &e);
    e.key.type = SDL_KEYUP;
    smac_input_handle_sdl(in, &e);
    CHECK(!smac_seats_set_shared(seats, mouse, 1));
    CHECK(smac_input_next(in, &ev) == 0);

    e = (SDL_Event){.tfinger = {
        .type = SDL_FINGERDOWN, .timestamp = 100, .fingerId = 0, .x = 0.5f, .y = 0.5f
    }};
    smac_input_handle_sdl(in, &e);
    e.tfinger.type = SDL_FINGERUP;
    e.tfinger.timestamp = 150;
    smac_input_handle_sdl(in, &e);
    e = (SDL_Event){.button = {
        .type = SDL_MOUSEBUTTONDOWN, .which = SDL_TOUCH_MOUSEID,
        .button = SDL_BUTTON_LEFT, .x = 400, .y = 300
    }};
    smac_input_handle_sdl(in, &e);
    CHECK(smac_input_next(in, &ev) == 1 && ev.cmd == SMAC_CMD_SELECT);
    CHECK(smac_input_next(in, &ev) == 0);
    smac_input_destroy(in);
}

static void test_hotseat_disconnect_and_neutral_recovery(void)
{
    fixture f = {0};
    uint32_t b1;
    setup_world(&f.world, 0x06, 404);
    CHECK(smac_sim_add_base(&f.world, 1, 4, 4, "Home", 3, &b1) == 0);

    smac_seats_init(&f.seats);
    int pad1 = smac_seats_register(&f.seats, SMAC_DEV_CONTROLLER, "Pad 1", 101);
    int pad2 = smac_seats_register(&f.seats, SMAC_DEV_CONTROLLER, "Pad 2", 102);
    CHECK(pad1 >= 0 && pad2 >= 0);
    CHECK(smac_seats_adopt(&f.seats, pad1, 1) == 0);
    CHECK(smac_seats_adopt(&f.seats, pad2, 2) == 0);
    smac_ui_init(&f.ui, &f.world, &f.seats, 800, 600);
    PRESS(pad1, SELECT);
    smac_ui_open_base_screen(&f.ui, b1);
    CHECK(f.ui.screen == SMAC_UI_SCREEN_BASE);

    CHECK(smac_seats_unregister(&f.seats, pad1) == 0);
    CHECK(smac_ui_sync_seats(&f.ui, &f.world, &f.seats) == 1);
    check_curtain_frame(&f, SMAC_UI_SCREEN_RECONNECT, 1);
    CHECK(f.ui.reconnect_return_screen == SMAC_UI_SCREEN_BASE);
    CHECK(event(&f, pad2, SMAC_CMD_SELECT, 0, 0) == 0);

    int pad1b = smac_seats_register(&f.seats, SMAC_DEV_CONTROLLER, "Pad 1B", 105);
    CHECK(pad1b >= 0);
    CHECK(event(&f, pad1b, SMAC_CMD_CURSOR, 100, 100) == 0);
    CHECK(event(&f, pad1b, SMAC_CMD_CURSOR_RIGHT, 0, 0) == 0);
    CHECK(event(&f, pad1b, SMAC_CMD_MENU, 0, 0) == 0);
    CHECK(event(&f, pad1b, SMAC_CMD_CANCEL, 0, 0) == 0);
    PRESS(pad1b, SELECT);
    CHECK(smac_seats_device(&f.seats, pad1b)->player == 1 &&
          f.seats.active_player == 1 && f.ui.viewer_faction == 1 &&
          f.ui.screen == SMAC_UI_SCREEN_BASE && f.ui.open_base_id == b1);

    PRESS(pad1b, CANCEL);
    CHECK(f.ui.screen == SMAC_UI_SCREEN_MAP);
    CHECK(smac_seats_unregister(&f.seats, pad1b) == 0);
    CHECK(smac_ui_sync_seats(&f.ui, &f.world, &f.seats) == 1);
    check_curtain_frame(&f, SMAC_UI_SCREEN_RECONNECT, 1);
    int pad1c = smac_seats_register(&f.seats, SMAC_DEV_CONTROLLER, "Pad 1C", 106);
    CHECK(pad1c >= 0);
    PRESS(pad1c, SELECT);
    CHECK(f.ui.screen == SMAC_UI_SCREEN_MAP && f.ui.viewer_faction == 1);

    smac_ui_free(&f.ui);
    smac_world_free(&f.world);
}

static void test_hotseat_save_resume_and_revalidation(void)
{
    fixture f = {0};
    setup_world(&f.world, 0x0e, 505);
    smac_sim_establish_contact(&f.world, 1, 2);
    f.world.factions[1].energy_credits = 200;
    smac_sim_grant_tech(&f.world, 1, 0);

    smac_seats_init(&f.seats);
    int pad1 = smac_seats_register(&f.seats, SMAC_DEV_CONTROLLER, "Pad 1", 101);
    int pad2 = smac_seats_register(&f.seats, SMAC_DEV_CONTROLLER, "Pad 2", 102);
    int pad3 = smac_seats_register(&f.seats, SMAC_DEV_CONTROLLER, "Pad 3", 103);
    CHECK(pad1 >= 0 && pad2 >= 0 && pad3 >= 0);
    CHECK(smac_seats_adopt(&f.seats, pad1, 1) == 0);
    CHECK(smac_seats_adopt(&f.seats, pad2, 2) == 0);
    CHECK(smac_seats_adopt(&f.seats, pad3, 3) == 0);
    smac_ui_init(&f.ui, &f.world, &f.seats, 800, 600);
    PRESS(pad1, SELECT);

    smac_diplo_offer prop = {
        .kind = SMAC_OFFER_TREATY, .from_faction = 1, .to_faction = 2,
        .give_energy = 25, .give_tech = 0, .want_tech = -1
    };
    uint32_t offer_id = 0;
    CHECK(smac_world_propose_diplomacy(&f.world, &prop, &offer_id, NULL) == 0 &&
          f.world.offers[0].active);
    CHECK(smac_ui_end_turn_and_advance(&f.ui, &f.world, &f.seats) == 0);
    PRESS(pad2, SELECT);
    CHECK(f.ui.viewer_faction == 2);

    const char *td = getenv("TMPDIR");
    const char *base = td && *td ? td : "/tmp";
    char dir_tmpl[192], save_path[224];
    int len = snprintf(dir_tmpl, sizeof dir_tmpl, "%s/smac_hs_XXXXXX", base);
    CHECK(len >= 0 && (size_t)len < sizeof dir_tmpl);
    CHECK(mkdtemp(dir_tmpl) != NULL);
    len = snprintf(save_path, sizeof save_path, "%s/save.smac", dir_tmpl);
    CHECK(len >= 0 && (size_t)len < sizeof save_path);
    CHECK(smac_ui_set_save_path(&f.ui, save_path) == 0 &&
          smac_ui_do_save(&f.ui, &f.world) == 1 && access(save_path, F_OK) == 0);
    uint64_t saved_hash = smac_world_hash(&f.world);
    smac_ui_free(&f.ui);
    smac_world_free(&f.world);

    fixture f2 = {0};
    setup_world(&f2.world, 0x0e, 505);
    smac_seats_init(&f2.seats);
    int pad1b = smac_seats_register(&f2.seats, SMAC_DEV_CONTROLLER, "Pad 1", 101);
    int pad3b = smac_seats_register(&f2.seats, SMAC_DEV_CONTROLLER, "Pad 3", 103);
    int mouse2 = smac_seats_register(&f2.seats, SMAC_DEV_MOUSE_KB, "Mouse",
                                    SMAC_SEAT_MOUSE_INSTANCE);
    CHECK(pad1b >= 0 && pad3b >= 0 && mouse2 >= 0);
    CHECK(smac_seats_adopt(&f2.seats, pad1b, 1) == 0);
    CHECK(smac_seats_adopt(&f2.seats, pad3b, 3) == 0);
    CHECK(smac_seats_set_shared(&f2.seats, mouse2, 1) == 0);
    smac_ui_init(&f2.ui, &f2.world, &f2.seats, 800, 600);
    CHECK(smac_ui_set_save_path(&f2.ui, save_path) == 0 &&
          smac_ui_do_load(&f2.ui, &f2.world, &f2.seats) == 1);
    check_curtain_frame(&f2, SMAC_UI_SCREEN_HANDOVER, 2);
    CHECK(event(&f2, pad1b, SMAC_CMD_SELECT, 0, 0) == 0);
    CHECK(event(&f2, mouse2, SMAC_CMD_SELECT, 0, 0) == 1);
    CHECK(f2.ui.viewer_faction == 2 && f2.seats.active_player == 2);
    CHECK(f2.world.offers[0].active && f2.world.offers[0].give_energy == 25 &&
          smac_world_hash(&f2.world) == saved_hash);

    smac_ui_free(&f2.ui);
    smac_world_free(&f2.world);
    CHECK(remove(save_path) == 0 && rmdir(dir_tmpl) == 0);
}

static int adopt_hotseat_pad(smac_seats *seats, const char *name, int instance,
                             unsigned player)
{
    int pad = smac_seats_register(seats, SMAC_DEV_CONTROLLER, name, instance);
    CHECK(pad >= 0);
    CHECK(smac_seats_adopt(seats, pad, player) == 0);
    return pad;
}

static void test_hotseat_elimination_retire_and_revival_continuity(void)
{
    fixture f = {0};
    setup_world(&f.world, 0x0e, 606);
    f.world.turn = 1;
    f.world.game_rules = SMAC_RULE_VICTORY_CONQUEST;
    smac_seats_init(&f.seats);
    int pad1 = adopt_hotseat_pad(&f.seats, "Pad 1", 101, 1);
    int pad2 = adopt_hotseat_pad(&f.seats, "Pad 2", 102, 2);
    int pad3 = adopt_hotseat_pad(&f.seats, "Pad 3", 103, 3);
    smac_ui_init(&f.ui, &f.world, &f.seats, 800, 600);
    PRESS(pad1, SELECT);

    f.ui.selected_unit_id = f.world.units[0].id;
    f.ui.cursor_x = f.world.units[0].x;
    f.ui.cursor_y = f.world.units[0].y;
    PRESS(pad1, MENU);
    for (unsigned i = SMAC_UI_MENU_ORDERS; i < SMAC_UI_MENU_COUNT; ++i)
        PRESS(pad1, CURSOR_UP);
    PRESS(pad1, SELECT);
    CHECK(f.ui.screen == SMAC_UI_SCREEN_ORDERS);
    for (unsigned i = 0; i < 4; ++i)
        PRESS(pad1, CURSOR_DOWN);
    PRESS(pad1, SELECT);
    CHECK(f.ui.screen == SMAC_UI_SCREEN_ORDERS && f.ui.orders_confirm_disband == 1 &&
          !f.world.factions[1].eliminated);
    PRESS(pad1, SELECT);
    CHECK(f.world.factions[1].eliminated == 1 && f.world.active_faction == 2);
    check_curtain_frame(&f, SMAC_UI_SCREEN_HANDOVER, 2);
    CHECK(event(&f, pad1, SMAC_CMD_SELECT, 0, 0) == 0);

    PRESS(pad2, SELECT);
    PRESS(pad2, MENU);
    for (unsigned i = SMAC_UI_MENU_RETIRE; i < SMAC_UI_MENU_COUNT; ++i)
        PRESS(pad2, CURSOR_UP);
    PRESS(pad2, SELECT);
    CHECK(f.ui.screen == SMAC_UI_SCREEN_MENU && f.ui.menu_confirm_retire == 1);
    PRESS(pad2, SELECT);
    CHECK(f.world.factions[2].is_human == 0 && f.world.factions[2].hotseat_seat == 0 &&
          f.world.active_faction == 3);
    check_curtain_frame(&f, SMAC_UI_SCREEN_HANDOVER, 3);

    PRESS(pad3, SELECT);
    f.world.factions[1].eliminated = 0;
    CHECK(smac_sim_add_base(&f.world, 1, 2, 2, "Revived", 2, NULL) == 0);
    PRESS(pad3, CONTEXT);
    PRESS(pad3, CURSOR_LEFT);
    PRESS(pad3, CURSOR_LEFT);
    PRESS(pad3, SELECT);
    CHECK(f.world.active_faction == 1);
    check_curtain_frame(&f, SMAC_UI_SCREEN_HANDOVER, 1);
    PRESS(pad1, SELECT);
    CHECK(f.ui.viewer_faction == 1 && f.seats.active_player == 1 &&
          f.ui.screen == SMAC_UI_SCREEN_MAP);

    smac_ui_free(&f.ui);
    smac_world_free(&f.world);
}

static void add_hotseat_bases(smac_world *world)
{
    for (uint8_t fac = 1; fac <= 6; ++fac)
        CHECK(smac_sim_add_base(world, fac, 2 * (int16_t)(fac - 1), 4, "Base", 2, NULL) == 0);
}

static int register_shared_hotseat_mouse(smac_seats *seats)
{
    int mouse = smac_seats_register(seats, SMAC_DEV_MOUSE_KB, "Mouse", SMAC_SEAT_MOUSE_INSTANCE);
    CHECK(mouse >= 0);
    CHECK(smac_seats_set_shared(seats, mouse, 1) == 0);
    return mouse;
}

static void test_hotseat_100_handovers_six_human_and_mixed_ai(void)
{
    uint64_t six_human_hash = 0;
    for (int pass = 0; pass < 2; ++pass) {
        fixture f = {0};
        setup_world(&f.world, 0x7e, 707);
        add_hotseat_bases(&f.world);
        smac_sim_establish_contact(&f.world, 1, 2);
        f.world.factions[1].energy_credits = 200;
        smac_sim_grant_tech(&f.world, 1, 0);
        smac_diplo_offer prop = {
            .kind = SMAC_OFFER_TREATY, .from_faction = 1, .to_faction = 2,
            .give_energy = 25, .give_tech = 0, .want_tech = -1
        };
        CHECK(smac_world_propose_diplomacy(&f.world, &prop, NULL, NULL) == 0 &&
              f.world.offers[0].active);

        smac_seats_init(&f.seats);
        int devs[6];
        devs[0] = adopt_hotseat_pad(&f.seats, "Pad 1", 101, 1);
        devs[1] = adopt_hotseat_pad(&f.seats, "Pad 2", 102, 2);
        devs[2] = adopt_hotseat_pad(&f.seats, "Pad 3", 103, 3);
        int mouse = register_shared_hotseat_mouse(&f.seats);
        devs[3] = devs[4] = devs[5] = mouse;
        smac_ui_init(&f.ui, &f.world, &f.seats, 800, 600);

        for (unsigned i = 0; i < 108; ++i) {
            uint8_t cur = f.world.active_faction;
            unsigned seat = f.world.factions[cur].hotseat_seat;
            CHECK(seat >= 1 && seat <= COUNT(devs));
            int act = devs[seat - 1];
            int wrong = seat == 1 ? devs[1] : devs[0];
            CHECK(f.ui.screen == SMAC_UI_SCREEN_HANDOVER && f.ui.pending_faction == cur &&
                  f.ui.viewer_faction == 0 && f.seats.active_player == 0 &&
                  !f.ui.cam.center_x && !f.ui.cam.center_y && !f.ui.status_msg[0]);
            CHECK(event(&f, wrong, SMAC_CMD_SELECT, 0, 0) == 0);
            PRESS(act, SELECT);
            CHECK(f.ui.screen == SMAC_UI_SCREEN_MAP && f.ui.viewer_faction == cur);
            CHECK(event(&f, wrong, SMAC_CMD_SELECT, 0, 0) == 0 &&
                  event(&f, wrong, SMAC_CMD_MENU, 0, 0) == 0);
            PRESS(act, CONTEXT);
            PRESS(act, CURSOR_LEFT);
            PRESS(act, CURSOR_LEFT);
            PRESS(act, SELECT);
        }

        uint64_t hash = smac_world_hash(&f.world);
        if (pass == 0)
            six_human_hash = hash;
        else
            CHECK(hash == six_human_hash);
        smac_ui_free(&f.ui);
        smac_world_free(&f.world);
    }

    uint64_t mixed_ai_hash = 0;
    for (int pass = 0; pass < 2; ++pass) {
        fixture f = {0};
        setup_world(&f.world, 0x2a, 808);
        add_hotseat_bases(&f.world);
        smac_seats_init(&f.seats);
        int pad1 = adopt_hotseat_pad(&f.seats, "Pad 1", 101, 1);
        int mouse = register_shared_hotseat_mouse(&f.seats);
        int devs[] = {pad1, mouse, mouse};
        smac_ui_init(&f.ui, &f.world, &f.seats, 800, 600);

        for (unsigned i = 0; i < 102; ++i) {
            uint8_t cur = f.world.active_faction;
            CHECK(f.world.factions[cur].is_human);
            unsigned seat = f.world.factions[cur].hotseat_seat;
            CHECK(seat >= 1 && seat <= COUNT(devs));
            int act = devs[seat - 1];
            int wrong = seat == 1 ? mouse : pad1;
            CHECK(f.ui.screen == SMAC_UI_SCREEN_HANDOVER && f.ui.pending_faction == cur &&
                  f.ui.viewer_faction == 0 && f.seats.active_player == 0);
            if (seat > 1)
                CHECK(event(&f, pad1, SMAC_CMD_SELECT, 0, 0) == 0);
            PRESS(act, SELECT);
            CHECK(f.ui.viewer_faction == cur);
            CHECK(event(&f, wrong, SMAC_CMD_SELECT, 0, 0) == 0 &&
                  event(&f, wrong, SMAC_CMD_MENU, 0, 0) == 0);
            PRESS(act, CONTEXT);
            PRESS(act, CURSOR_LEFT);
            PRESS(act, CURSOR_LEFT);
            PRESS(act, SELECT);
            CHECK(f.seats.active_player == 0);
        }

        uint64_t hash = smac_world_hash(&f.world);
        if (pass == 0)
            mixed_ai_hash = hash;
        else
            CHECK(hash == mixed_ai_hash);
        smac_ui_free(&f.ui);
        smac_world_free(&f.world);
    }
}

int main(void)
{
    test_hotseat_setup_adoption_and_exclusivity();
    test_hotseat_curtain_zero_leakage_and_inactive_noise();
    test_hotseat_sdl_queue_stale_input_and_touch_mouse_dedup();
    test_hotseat_disconnect_and_neutral_recovery();
    test_hotseat_save_resume_and_revalidation();
    test_hotseat_elimination_retire_and_revival_continuity();
    test_hotseat_100_handovers_six_human_and_mixed_ai();
    return EXIT_SUCCESS;
}
