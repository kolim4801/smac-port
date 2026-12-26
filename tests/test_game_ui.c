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

static smac_rule_row rich_rows[70] = {
    [0] = {.col_count = 1, .is_num = {1}, .values = {3}},
    [5] = {.col_count = 1, .is_num = {1}, .values = {10}},
    [6] = {.col_count = 1, .is_num = {1}, .values = {10}},
    [14] = {.col_count = 1, .is_num = {1}, .values = {50}},
    [15] = {.col_count = 1, .is_num = {1}, .values = {50}},
    [16] = {.col_count = 1, .is_num = {1}, .values = {50}},
    [20] = {.col_count = 1, .is_num = {1}, .values = {10}},
    [52] = {.col_count = 1, .raw = {"Optics"}}
};
static smac_tech rich_techs[2] = {
    {"Doctrine", "Doc", .preq1_idx = SMAC_PREQ_NONE, .preq2_idx = SMAC_PREQ_NONE},
    {"Optics", "Optics", .preq1_idx = 0, .preq2_idx = SMAC_PREQ_NONE}
};
static smac_citizen rich_citizens[3] = {
    {"Worker", .preq_idx = SMAC_PREQ_NONE, .obsolete_idx = -1},
    {"Technician", .is_specialist = 1, .econ = 3, .preq_idx = SMAC_PREQ_NONE, .obsolete_idx = -1},
    {"Librarian", .is_specialist = 1, .labs = 3, .preq_idx = SMAC_PREQ_NONE, .obsolete_idx = -1}
};
static smac_socio_model rich_socio[16] = {
    [0] = {"Frontier", .preq_idx = SMAC_PREQ_NONE},
    [1] = {"Police State", .preq_idx = SMAC_PREQ_NONE,
           .deltas = {[SMAC_SOCIO_POLICE] = 2, [SMAC_SOCIO_EFFIC] = -2}},
    [2] = {"Democratic", .preq_idx = SMAC_PREQ_NONE},
    [3] = {"Fundamentalist", .preq_idx = 1},
    [4] = {"Simple", .preq_idx = SMAC_PREQ_NONE},
    [5] = {.preq_idx = SMAC_PREQ_DISABLE},
    [6] = {.preq_idx = SMAC_PREQ_DISABLE},
    [7] = {.preq_idx = SMAC_PREQ_DISABLE},
    [8] = {"Simple", .preq_idx = SMAC_PREQ_NONE},
    [9] = {.preq_idx = SMAC_PREQ_DISABLE},
    [10] = {.preq_idx = SMAC_PREQ_DISABLE},
    [11] = {.preq_idx = SMAC_PREQ_DISABLE},
    [12] = {"Simple", .preq_idx = SMAC_PREQ_NONE},
    [13] = {.preq_idx = SMAC_PREQ_DISABLE},
    [14] = {.preq_idx = SMAC_PREQ_DISABLE},
    [15] = {.preq_idx = SMAC_PREQ_DISABLE}
};
static smac_chassis rich_chassis[2] = {
    {"Infantry", .speed = 1, .preq_idx = SMAC_PREQ_NONE},
    {"Speeder", .speed = 2, .preq_idx = SMAC_PREQ_NONE}
};
static smac_reactor rich_reactors[2] = {
    {"Fission", .power = 1, .preq_idx = SMAC_PREQ_NONE},
    {"Fusion", .power = 2, .preq_idx = 1}
};
static smac_weapon rich_weapons[3] = {
    {"Colony Pod", .mode = 8, .preq_idx = SMAC_PREQ_NONE},
    {"Hand Weapons", .offense = 1, .cost = 1, .preq_idx = SMAC_PREQ_NONE},
    {"Laser", .offense = 2, .cost = 2, .preq_idx = SMAC_PREQ_NONE}
};
static smac_defense rich_defenses[2] = {
    {"Scout Armor", .defense = 1, .cost = 1, .preq_idx = SMAC_PREQ_NONE},
    {"Synthmetal", .defense = 2, .cost = 2, .preq_idx = SMAC_PREQ_NONE}
};
static smac_ability rich_abilities[2] = {
    {"Deep Radar", .cost = 1, .preq_idx = SMAC_PREQ_NONE, .flags = 0x008u | 0x001u},
    {"Artillery", .cost = 1, .preq_idx = 1, .flags = 0x008u | 0x001u}
};
static smac_unit_proto rich_units[2] = {
    {"Colony Pod", "Infantry", "Colony Pod", "Scout Armor",
     .plan = 8, .cost = 2, .preq_idx = SMAC_PREQ_NONE},
    {"Scout Patrol", "Infantry", "Hand Weapons", "Scout Armor",
     .cost = 2, .preq_idx = SMAC_PREQ_NONE}
};
static smac_facility rich_facs[2] = {
    {"Recycling Tanks", .cost = 4, .preq_idx = SMAC_PREQ_NONE, .free_tech_idx = SMAC_PREQ_NONE},
    {"Recreation Commons", .cost = 4, .preq_idx = SMAC_PREQ_NONE, .free_tech_idx = SMAC_PREQ_NONE}
};
static smac_faction rich_factions[6] = {
    [0] = {.file_stem = "FAC1", .aversion = {.model = "Democratic"},
           .mods = {{.kind = "FREEPROTO", .value = "1"}}, .mod_count = 1}
};
static const smac_rules rich_rules = {
    .rules = rich_rows, .rule_count = COUNT(rich_rows),
    .techs = rich_techs, .tech_count = COUNT(rich_techs),
    .citizens = rich_citizens, .citizen_count = COUNT(rich_citizens),
    .socio_models = rich_socio, .socio_model_count = COUNT(rich_socio),
    .chassis = rich_chassis, .chassis_count = COUNT(rich_chassis),
    .reactors = rich_reactors, .reactor_count = COUNT(rich_reactors),
    .weapons = rich_weapons, .weapon_count = COUNT(rich_weapons),
    .defenses = rich_defenses, .defense_count = COUNT(rich_defenses),
    .abilities = rich_abilities, .ability_count = COUNT(rich_abilities),
    .units = rich_units, .unit_count = COUNT(rich_units),
    .facilities = rich_facs, .facility_count = COUNT(rich_facs),
    .factions = rich_factions, .faction_count = COUNT(rich_factions)
};

static smac_rule_row l3b_rows[60] = {
    [0] = {.col_count = 1, .is_num = {1}, .values = {3}},
    [5] = {.col_count = 1, .is_num = {1}, .values = {10}},
    [6] = {.col_count = 1, .is_num = {1}, .values = {10}},
    [45] = {.col_count = 1, .is_num = {1}, .values = {20}},
    [59] = {.col_count = 1, .is_num = {1}, .values = {1}}
};
static smac_tech l3b_techs[2] = {
    {.name = "Doctrine", .id = "Doc", .preq1_idx = SMAC_PREQ_NONE, .preq2_idx = SMAC_PREQ_NONE},
    {.name = "Optics", .id = "Optics", .preq1_idx = SMAC_PREQ_NONE, .preq2_idx = SMAC_PREQ_NONE}
};
static smac_chassis l3b_chassis[2] = {
    {.name = "Infantry", .speed = 1, .preq_idx = SMAC_PREQ_NONE},
    {.name = "Speeder", .speed = 2, .preq_idx = SMAC_PREQ_NONE}
};
static smac_reactor l3b_reactors[1] = {
    {.name = "Fission", .power = 1, .preq_idx = SMAC_PREQ_NONE}
};
static smac_weapon l3b_weapons[4] = {
    {.name = "Colony Pod", .mode = 8, .preq_idx = SMAC_PREQ_NONE},
    {.name = "Hand Weapons", .offense = 1, .cost = 1, .preq_idx = SMAC_PREQ_NONE},
    {.name = "Terraform", .mode = 9, .preq_idx = SMAC_PREQ_NONE},
    {.name = "Probe", .mode = 11, .preq_idx = SMAC_PREQ_NONE}
};
static smac_defense l3b_defenses[1] = {
    {.name = "Scout Armor", .defense = 1, .cost = 1, .preq_idx = SMAC_PREQ_NONE}
};
static smac_unit_proto l3b_units[3] = {
    {"Colony Pod", "Infantry", "Colony Pod", "Scout Armor",
     .plan = 8, .cost = 2, .preq_idx = SMAC_PREQ_NONE},
    {"Former", "Infantry", "Terraform", "Scout Armor",
     .plan = 9, .cost = 2, .preq_idx = SMAC_PREQ_NONE},
    {"Probe Team", "Speeder", "Probe", "Scout Armor",
     .plan = 11, .cost = 3, .preq_idx = SMAC_PREQ_NONE}
};
static smac_terrain_order l3b_terrain[19] = {
    [0] = {.name = "Farm", .preq_idx = SMAC_PREQ_NONE, .sea_preq_idx = SMAC_PREQ_DISABLE, .turns = 4},
    [1] = {.preq_idx = SMAC_PREQ_DISABLE, .sea_preq_idx = SMAC_PREQ_DISABLE},
    [2] = {.preq_idx = SMAC_PREQ_DISABLE, .sea_preq_idx = SMAC_PREQ_DISABLE},
    [3] = {.preq_idx = SMAC_PREQ_DISABLE, .sea_preq_idx = SMAC_PREQ_DISABLE},
    [4] = {.preq_idx = SMAC_PREQ_DISABLE, .sea_preq_idx = SMAC_PREQ_DISABLE},
    [5] = {.name = "Road", .preq_idx = SMAC_PREQ_NONE, .sea_preq_idx = SMAC_PREQ_DISABLE, .turns = 2},
    [6] = {.preq_idx = SMAC_PREQ_DISABLE, .sea_preq_idx = SMAC_PREQ_DISABLE},
    [7] = {.preq_idx = SMAC_PREQ_DISABLE, .sea_preq_idx = SMAC_PREQ_DISABLE},
    [8] = {.preq_idx = SMAC_PREQ_DISABLE, .sea_preq_idx = SMAC_PREQ_DISABLE},
    [9] = {.preq_idx = SMAC_PREQ_DISABLE, .sea_preq_idx = SMAC_PREQ_DISABLE},
    [10] = {.preq_idx = SMAC_PREQ_DISABLE, .sea_preq_idx = SMAC_PREQ_DISABLE},
    [11] = {.preq_idx = SMAC_PREQ_DISABLE, .sea_preq_idx = SMAC_PREQ_DISABLE},
    [12] = {.preq_idx = SMAC_PREQ_DISABLE, .sea_preq_idx = SMAC_PREQ_DISABLE},
    [13] = {.preq_idx = SMAC_PREQ_DISABLE, .sea_preq_idx = SMAC_PREQ_DISABLE},
    [14] = {.preq_idx = SMAC_PREQ_DISABLE, .sea_preq_idx = SMAC_PREQ_DISABLE},
    [15] = {.preq_idx = SMAC_PREQ_DISABLE, .sea_preq_idx = SMAC_PREQ_DISABLE},
    [16] = {.preq_idx = SMAC_PREQ_DISABLE, .sea_preq_idx = SMAC_PREQ_DISABLE},
    [17] = {.preq_idx = SMAC_PREQ_DISABLE, .sea_preq_idx = SMAC_PREQ_DISABLE},
    [18] = {.preq_idx = SMAC_PREQ_DISABLE, .sea_preq_idx = SMAC_PREQ_DISABLE},
};
static smac_facility l3b_facs[1] = {
    {.name = "Recreation Commons", .cost = 4, .preq_idx = SMAC_PREQ_NONE, .free_tech_idx = SMAC_PREQ_NONE}
};
static smac_faction l3b_factions[6] = {
    {.file_stem = "FAC1"}, {.file_stem = "FAC2"}, {.file_stem = "FAC3"},
    {.file_stem = "FAC4"}, {.file_stem = "FAC5"}, {.file_stem = "FAC6"}
};
static const smac_rules l3b_rules = {
    .rules = l3b_rows, .rule_count = COUNT(l3b_rows),
    .techs = l3b_techs, .tech_count = COUNT(l3b_techs),
    .chassis = l3b_chassis, .chassis_count = COUNT(l3b_chassis),
    .reactors = l3b_reactors, .reactor_count = COUNT(l3b_reactors),
    .weapons = l3b_weapons, .weapon_count = COUNT(l3b_weapons),
    .defenses = l3b_defenses, .defense_count = COUNT(l3b_defenses),
    .units = l3b_units, .unit_count = COUNT(l3b_units),
    .terrain = l3b_terrain, .terrain_count = COUNT(l3b_terrain),
    .facilities = l3b_facs, .facility_count = COUNT(l3b_facs),
    .factions = l3b_factions, .faction_count = COUNT(l3b_factions)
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
    static smac_faction factions7[7];
    smac_rules rules7 = rules;
    rules7.factions = factions7;
    rules7.faction_count = 7;
    CHECK(!smac_world_init_from_map(w, &rules7, &map, 123, 0xfe));
    CHECK(SMAC_INPUT_MAX_PLAYERS == 7 && smac_ui_count_humans(w) == 7);
    smac_world_free(w);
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
    smac_iso_assets_free(&assets);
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
    smac_iso_assets_free(&assets);
}

static void test_hotseat_handover_and_authority(void)
{
    fixture f = {0};
    setup_world(&f.world, 0x7e);
    CHECK(smac_ui_count_humans(&f.world) == 6 && SMAC_INPUT_MAX_PLAYERS == 7);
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
        CHECK(f.ui.screen == SMAC_UI_SCREEN_MENU && f.ui.menu_confirm_retire == 1 &&
              !f.world.victory_type && !strcmp(f.ui.status_msg, "Press Retire again to confirm"));
        render(&f, SMAC_UI_SCREEN_MENU);
        if (pad) { PRESS(SELECT); }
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
    CHECK(f.ui.menu_confirm_retire == 1 && f.world.active_faction == 1 &&
          f.ui.screen == SMAC_UI_SCREEN_MENU);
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

static void test_base_sell_selection(void)
{
    fixture f = {0};
    smac_facility sell_facs[] = {
        {.name = "Headquarters"},
        {.name = "Recycling Tanks", .cost = 4},
        {.name = "Recreation Commons", .cost = 4}
    };
    smac_rules sell_rules = rules;
    sell_rules.facilities = sell_facs;
    sell_rules.facility_count = COUNT(sell_facs);
    setup_world(&f.world, 0x02);
    f.world.rules = &sell_rules;
    CHECK(!smac_sim_add_base(&f.world, 1, 4, 4, "Capital", 2, NULL));
    f.world.bases[0].facilities_mask[0] |= UINT64_C(6);
    smac_seats_init(&f.seats);
    f.device = smac_seats_register(&f.seats, SMAC_DEV_MOUSE_KB, "Mouse", 1);
    CHECK(!smac_seats_adopt(&f.seats, f.device, 1));
    smac_ui_init(&f.ui, &f.world, &f.seats, 800, 600);
    f.ui.prefs.confirm_actions = 0;
    smac_ui_layout lay;
    smac_ui_compute_layout(800, 600, &lay);
    click(&f, lay.bar_buttons[SMAC_UI_BAR_OPEN_BASE]);
    CHECK(f.ui.screen == SMAC_UI_SCREEN_BASE);
    click(&f, lay.base_actions[SMAC_UI_BASE_ACT_SELL_FAC]);
    CHECK(f.ui.base_confirm_sell == 1 && (f.world.bases[0].facilities_mask[0] & 6) == 6);
    PRESS(CONTEXT);
    CHECK(f.ui.base_sell_idx == 1);
    PRESS(CANCEL);
    CHECK(!f.ui.base_confirm_sell && !f.ui.base_sell_idx && f.ui.screen == SMAC_UI_SCREEN_BASE);
    click(&f, lay.base_actions[SMAC_UI_BASE_ACT_SELL_FAC]);
    PRESS(CONTEXT);
    click(&f, lay.base_actions[SMAC_UI_BASE_ACT_SELL_FAC]);
    CHECK((f.world.bases[0].facilities_mask[0] & 6) == 2);
    smac_ui_free(&f.ui);
    smac_world_free(&f.world);
}

static void test_l3_screens_base_socio_workshop(void)
{
    uint64_t base_hash = 0, socio_hash = 0, ws_hash = 0;
    for (smac_device_kind kind = SMAC_DEV_MOUSE_KB; kind <= SMAC_DEV_TOUCH; ++kind) {
        fixture f = {0};
        int pad = kind == SMAC_DEV_CONTROLLER;
        smac_map_tile tiles[60];
        for (size_t i = 0; i < COUNT(tiles); ++i)
            tiles[i] = (smac_map_tile){{4u << 5, 0, 0, 1, 0, 0, 0x80, 0xff}};
        smac_map map = {.axis_x = 12, .axis_y = 10, .tiles = tiles, .tile_count = COUNT(tiles)};
        CHECK(!smac_world_init_from_map(&f.world, &rich_rules, &map, 123, 0x02));
        smac_sim_faction *fac = &f.world.factions[1];
        fac->energy_credits = 1000;
        uint32_t b1, b2;
        CHECK(!smac_sim_add_base(&f.world, 1, 4, 4, "Capital", 3, &b1));
        CHECK(!smac_sim_add_base(&f.world, 1, 8, 4, "Outpost", 1, &b2));
        smac_sim_base *base = &f.world.bases[0];
        unsigned toggled = 0;
        for (unsigned slot = 1; slot < SMAC_SIM_BASE_RADIUS_TILES && toggled < 2; ++slot) {
            if ((base->worked_mask & (1u << slot)) && !smac_world_toggle_worked(&f.world, b1, slot))
                ++toggled;
        }
        CHECK(toggled == 2 && base->specialist_count == 2);
        CHECK(f.world.unit_count > 1 && f.world.units[1].proto_id == 1);
        place(&f.world, 1, 4, 4);

        smac_seats_init(&f.seats);
        f.device = smac_seats_register(&f.seats, kind, "Input", 1);
        int other = smac_seats_register(&f.seats, SMAC_DEV_CONTROLLER, "Seat 2", 2);
        CHECK(!smac_seats_adopt(&f.seats, f.device, 1) && !smac_seats_adopt(&f.seats, other, 2));
        smac_ui_init(&f.ui, &f.world, &f.seats, 800, 600);
        smac_ui_layout lay;
        smac_ui_compute_layout(800, 600, &lay);

        /* P-34: Base Screen controls. */
        if (pad) {
            PRESS(CONTEXT); PRESS(CURSOR_RIGHT); PRESS(CURSOR_RIGHT); PRESS(SELECT);
        } else click(&f, lay.bar_buttons[SMAC_UI_BAR_OPEN_BASE]);
        CHECK(f.ui.open_base_id == b1);
        render(&f, SMAC_UI_SCREEN_BASE);
        CHECK(event(&f, other, SMAC_CMD_SELECT, 0, 0) == 0);
        if (pad) {
            PRESS(CONTEXT); PRESS(CONTEXT); PRESS(CURSOR_RIGHT); PRESS(SELECT);
        } else click(&f, lay.base_actions[SMAC_UI_BASE_ACT_HURRY]);
        CHECK(base->state_flags & SMAC_BASE_FLAG_HURRIED);
        uint8_t spec0 = base->specialist_types[0];
        uint8_t spec1 = base->specialist_types[1];
        if (pad) { PRESS(CURSOR_RIGHT); PRESS(SELECT); }
        else click(&f, lay.base_actions[SMAC_UI_BASE_ACT_SPEC]);
        CHECK(base->specialist_types[0] != spec0 && base->specialist_types[1] == spec1);
        spec0 = base->specialist_types[0];
        if (pad) { PRESS(CURSOR_RIGHT); PRESS(SELECT); }
        else click(&f, lay.base_actions[SMAC_UI_BASE_ACT_SPEC_SLOT]);
        CHECK(f.ui.base_spec_slot == 1);
        if (pad) { PRESS(CURSOR_LEFT); PRESS(SELECT); }
        else click(&f, lay.base_actions[SMAC_UI_BASE_ACT_SPEC]);
        CHECK(base->specialist_types[0] == spec0 && base->specialist_types[1] != spec1);
        if (pad) { PRESS(CURSOR_RIGHT); PRESS(CURSOR_RIGHT); PRESS(SELECT); }
        else click(&f, lay.base_actions[SMAC_UI_BASE_ACT_GOVERNOR]);
        CHECK(!strcmp(f.ui.status_msg, "Governor applied"));
        if (pad) { PRESS(CURSOR_RIGHT); PRESS(CURSOR_RIGHT); PRESS(SELECT); }
        else click(&f, lay.base_actions[SMAC_UI_BASE_ACT_NEXT_BASE]);
        CHECK(f.ui.open_base_id == b2 && f.ui.base_spec_slot == 0);
        if (pad) { PRESS(CURSOR_LEFT); PRESS(SELECT); }
        else click(&f, lay.base_actions[SMAC_UI_BASE_ACT_PREV_BASE]);
        CHECK(f.ui.open_base_id == b1 && f.ui.base_spec_slot == 0);
        if (pad) { PRESS(CURSOR_RIGHT); PRESS(CURSOR_RIGHT); PRESS(CURSOR_RIGHT); PRESS(CURSOR_RIGHT); PRESS(SELECT); }
        else click(&f, lay.base_actions[SMAC_UI_BASE_ACT_CLOSE]);
        CHECK(f.ui.screen == SMAC_UI_SCREEN_MAP);
        if (kind == SMAC_DEV_MOUSE_KB) base_hash = smac_world_hash(&f.world);
        CHECK(smac_world_hash(&f.world) == base_hash);

        /* P-35: Social Engineering choices and allocation. */
        PRESS(MENU);
        if (pad) pad_menu_wrap_select(&f, SMAC_UI_MENU_SOCIO);
        else click(&f, lay.menu_items[SMAC_UI_MENU_SOCIO]);
        render(&f, SMAC_UI_SCREEN_SOCIO);
        CHECK(event(&f, other, SMAC_CMD_SELECT, 0, 0) == 0);
        if (pad) { PRESS(CURSOR_RIGHT); PRESS(CURSOR_RIGHT); PRESS(SELECT); }
        else click(&f, lay.socio_cells[0][2]);
        CHECK(f.ui.socio_draft[0] == 0);
        if (pad) { PRESS(CURSOR_RIGHT); PRESS(SELECT); }
        else click(&f, lay.socio_cells[0][3]);
        CHECK(f.ui.socio_draft[0] == 0);
        if (pad) { PRESS(CURSOR_LEFT); PRESS(CURSOR_LEFT); PRESS(SELECT); }
        else click(&f, lay.socio_cells[0][1]);
        CHECK(f.ui.socio_draft[0] == 1);
        int32_t credits = fac->energy_credits;
        if (pad) {
            PRESS(CONTEXT); PRESS(CURSOR_UP); PRESS(CURSOR_LEFT); PRESS(CONTEXT); PRESS(SELECT);
        } else {
            click(&f, lay.socio_alloc_dec[2]);
            click(&f, lay.socio_apply_btn);
        }
        CHECK(f.ui.screen == SMAC_UI_SCREEN_MAP);
        CHECK(fac->socio[0] == 1 && fac->energy_credits == credits - 20);
        CHECK(fac->alloc_econ == 60 && fac->alloc_labs == 40);
        CHECK(smac_world_faction_social(&f.world, 1, SMAC_SOCIO_POLICE) == 2);
        if (kind == SMAC_DEV_MOUSE_KB) socio_hash = smac_world_hash(&f.world);
        CHECK(smac_world_hash(&f.world) == socio_hash);

        /* P-25/35: Design Workshop lifecycle. */
        PRESS(MENU);
        if (pad) pad_menu_wrap_select(&f, SMAC_UI_MENU_WORKSHOP);
        else click(&f, lay.menu_items[SMAC_UI_MENU_WORKSHOP]);
        render(&f, SMAC_UI_SCREEN_WORKSHOP);
        CHECK(event(&f, other, SMAC_CMD_SELECT, 0, 0) == 0);
        if (pad) {
            PRESS(CURSOR_DOWN); PRESS(SELECT); PRESS(CONTEXT);
            for (unsigned row = 1; row <= 4; ++row) {
                PRESS(CURSOR_DOWN); PRESS(CURSOR_RIGHT);
            }
        } else {
            click(&f, lay.ws_proto_rows[1]);
            for (unsigned row = 1; row <= 4; ++row) click(&f, lay.ws_comp_next[row]);
        }
        CHECK(f.ui.ws_weapon == 2 && f.ui.ws_armor == 1 && f.ui.ws_abil1 == 1);
        CHECK(f.ui.ws_reactor == 0);
        if (pad) { PRESS(CONTEXT); PRESS(SELECT); }
        else click(&f, lay.ws_btns[0]);
        const uint16_t custom_id = 64, unused_id = 65;
        CHECK(f.world.proto_count > unused_id && f.world.protos[custom_id].active);
        const smac_sim_proto *custom = &f.world.protos[custom_id];
        CHECK(custom->weapon_id == 2 && custom->armor_id == 1 &&
              custom->reactor_id == 0 && custom->ability_flags == 1);
        if (pad) { PRESS(CURSOR_RIGHT); PRESS(SELECT); }
        else click(&f, lay.ws_btns[1]);
        CHECK(custom->obsolete_mask & 0x02);
        if (pad) { PRESS(SELECT); }
        else click(&f, lay.ws_btns[1]);
        CHECK(!(custom->obsolete_mask & 0x02));
        if (pad) {
            PRESS(CONTEXT); PRESS(CURSOR_UP); PRESS(SELECT);
            PRESS(CONTEXT); PRESS(CURSOR_DOWN); PRESS(CURSOR_DOWN); PRESS(CURSOR_RIGHT);
            PRESS(CONTEXT); PRESS(CURSOR_LEFT); PRESS(SELECT);
        } else {
            click(&f, lay.ws_proto_rows[1]);
            click(&f, lay.ws_comp_next[0]);
            click(&f, lay.ws_btns[0]);
        }
        CHECK(f.world.protos[unused_id].active && f.world.protos[unused_id].chassis_id == 1 &&
              f.world.protos[unused_id].weapon_id == 1 && f.world.protos[unused_id].armor_id == 0);

        int32_t ws_credits = fac->energy_credits;
        if (pad) {
            PRESS(CONTEXT); PRESS(CURSOR_UP); PRESS(CURSOR_UP); PRESS(SELECT);
            PRESS(CONTEXT); PRESS(CONTEXT); PRESS(CURSOR_RIGHT); PRESS(CURSOR_RIGHT);
            PRESS(CURSOR_RIGHT); PRESS(SELECT);
        } else {
            click(&f, lay.ws_proto_rows[1]);
            click(&f, lay.ws_btns[3]);
        }
        CHECK(f.world.units[1].proto_id == 1 && fac->energy_credits == ws_credits &&
              !strcmp(f.ui.status_msg, "Cannot upgrade units"));

        if (pad) {
            PRESS(CONTEXT); PRESS(CONTEXT);
            for (unsigned row = 1; row <= 4; ++row) { PRESS(CURSOR_DOWN); PRESS(CURSOR_RIGHT); }
            PRESS(CONTEXT);
        } else {
            for (unsigned row = 1; row <= 4; ++row) click(&f, lay.ws_comp_next[row]);
        }
        CHECK(f.ui.ws_chassis == 0 && f.ui.ws_weapon == 2 && f.ui.ws_armor == 1 &&
              f.ui.ws_reactor == 0 && f.ui.ws_abil1 == 1);

        int32_t upgrade_cost = smac_world_upgrade_cost(&f.world, f.world.units[1].id, custom_id);
        char expected_status[128];
        int32_t alt_cost = smac_world_upgrade_cost(&f.world, f.world.units[1].id, unused_id);
        CHECK(alt_cost > 0 && upgrade_cost > alt_cost && upgrade_cost <= ws_credits);
        fac->energy_credits = upgrade_cost - 1;
        smac_sim_proto saved_custom = f.world.protos[custom_id];
        memset(&f.world.protos[custom_id], 0, sizeof f.world.protos[custom_id]);
        smac_sim_proto before_upgrade[64];
        memcpy(before_upgrade, &f.world.protos[64], sizeof before_upgrade);
        size_t proto_count = f.world.proto_count;
        if (pad) { PRESS(SELECT); } else click(&f, lay.ws_btns[3]);
        snprintf(expected_status, sizeof expected_status, "Need %d EC", (int)upgrade_cost);
        CHECK(f.world.units[1].proto_id == 1 && fac->energy_credits == upgrade_cost - 1 &&
              !strcmp(f.ui.status_msg, expected_status));
        CHECK(f.world.proto_count == proto_count && !f.world.protos[custom_id].active &&
              !memcmp(before_upgrade, &f.world.protos[64], sizeof before_upgrade));
        f.world.protos[custom_id] = saved_custom;

        fac->energy_credits = ws_credits;
        if (pad) { PRESS(SELECT); } else click(&f, lay.ws_btns[3]);
        snprintf(expected_status, sizeof expected_status, "Upgraded %u unit(s) (-%d EC)", 1u, (int)upgrade_cost);
        CHECK(f.world.units[1].proto_id == custom_id && fac->energy_credits == ws_credits - upgrade_cost &&
              !strcmp(f.ui.status_msg, expected_status));

        if (pad) {
            PRESS(CONTEXT); PRESS(CURSOR_DOWN); PRESS(CURSOR_DOWN); PRESS(SELECT);
            PRESS(CONTEXT); PRESS(CONTEXT); PRESS(CURSOR_LEFT); PRESS(SELECT);
        } else {
            click(&f, lay.ws_proto_rows[3]);
            click(&f, lay.ws_btns[2]);
        }
        CHECK(!f.world.protos[unused_id].active);
        if (pad) { PRESS(CURSOR_RIGHT); PRESS(CURSOR_RIGHT); PRESS(CURSOR_RIGHT); PRESS(SELECT); }
        else click(&f, lay.ws_btns[5]);
        CHECK(f.ui.screen == SMAC_UI_SCREEN_MAP);
        if (kind == SMAC_DEV_MOUSE_KB) ws_hash = smac_world_hash(&f.world);
        CHECK(smac_world_hash(&f.world) == ws_hash);
        smac_ui_free(&f.ui);
        smac_world_free(&f.world);
    }

    fixture f = {0};
    setup_world(&f.world, 0x06);
    smac_seats_init(&f.seats);
    memset(f.ui.socio_draft, 1, sizeof f.ui.socio_draft);
    memset(f.ui.socio_alloc, 1, sizeof f.ui.socio_alloc);
    f.ui.ws_chassis = f.ui.ws_weapon = f.ui.ws_armor = f.ui.ws_reactor = 1;
    f.ui.ws_abil1 = f.ui.ws_abil2 = 1;
    f.ui.base_spec_slot = 1;
    smac_ui_init(&f.ui, &f.world, &f.seats, 800, 600);
    CHECK(f.ui.screen == SMAC_UI_SCREEN_HANDOVER);
    CHECK(!f.ui.base_spec_slot);
    for (size_t i = 0; i < COUNT(f.ui.socio_draft); ++i) CHECK(f.ui.socio_draft[i] == 0);
    for (size_t i = 0; i < COUNT(f.ui.socio_alloc); ++i) CHECK(f.ui.socio_alloc[i] == 0);
    CHECK(!f.ui.ws_chassis && !f.ui.ws_weapon && !f.ui.ws_armor && !f.ui.ws_reactor &&
          !f.ui.ws_abil1 && !f.ui.ws_abil2);
    smac_ui_free(&f.ui);
    smac_world_free(&f.world);
}

static void test_l3_screens_diplo_council_orders_probe(void)
{
    uint64_t diplo_hash = 0, council_hash = 0, orders_hash = 0, probe_hash = 0, hotseat_hash = 0;
    for (smac_device_kind kind = SMAC_DEV_MOUSE_KB; kind <= SMAC_DEV_TOUCH; ++kind) {
        fixture f = {0};
        int pad = kind == SMAC_DEV_CONTROLLER;
        smac_map_tile tiles[60];
        for (size_t i = 0; i < COUNT(tiles); ++i)
            tiles[i] = (smac_map_tile){{4u << 5, 0, 0, 1, 0, 0, 0x80, 0xff}};
        smac_map map = {.axis_x = 12, .axis_y = 10, .tiles = tiles, .tile_count = COUNT(tiles)};
        CHECK(!smac_world_init_from_map(&f.world, &l3b_rules, &map, 777, 0x02));
        for (size_t i = 0; i < f.world.unit_count; ++i)
            place(&f.world, i, (int16_t)(2 * i), 0);
        for (uint8_t k = 2; k < SMAC_SIM_MAX_FACTIONS; ++k)
            if (f.world.factions[k].active) smac_sim_establish_contact(&f.world, 1, k);
        smac_sim_establish_contact(&f.world, 2, 3);

        uint32_t b1, b2, b2_target, b3;
        CHECK(!smac_sim_add_base(&f.world, 1, 4, 4, "Home", 8, &b1));
        CHECK(!smac_sim_add_base(&f.world, 2, 8, 4, "AiHQ", 3, &b2));
        CHECK(!smac_sim_add_base(&f.world, 2, 5, 5, "AiOutpost", 2, &b2_target));
        CHECK(!smac_sim_add_base(&f.world, 3, 8, 8, "Ai3", 2, &b3));
        smac_sim_grant_tech(&f.world, 1, 0);
        smac_sim_grant_tech(&f.world, 2, 1);
        f.world.factions[1].energy_credits = 500;
        f.world.factions[2].energy_credits = 200;
        f.world.factions[3].energy_credits = 200;

        uint32_t former_id = 0, probe_id = 0;
        size_t former_idx = f.world.unit_count;
        CHECK(!smac_sim_add_unit(&f.world, 1, 1, 2, 4, 0, &former_id));
        CHECK(!smac_sim_add_unit(&f.world, 1, 2, 4, 6, 0, &probe_id));
        smac_seats_init(&f.seats);
        f.device = smac_seats_register(&f.seats, kind, "Input", 1);
        int other = smac_seats_register(&f.seats, SMAC_DEV_CONTROLLER, "Seat 2", 2);
        CHECK(!smac_seats_adopt(&f.seats, f.device, 1) && !smac_seats_adopt(&f.seats, other, 2));
        smac_ui_init(&f.ui, &f.world, &f.seats, 800, 600);
        smac_ui_layout lay;
        smac_ui_compute_layout(800, 600, &lay);

        PRESS(MENU);
        if (pad) pad_menu_wrap_select(&f, SMAC_UI_MENU_DIPLO);
        else click(&f, lay.menu_items[SMAC_UI_MENU_DIPLO]);
        render(&f, SMAC_UI_SCREEN_DIPLO);
        CHECK(event(&f, other, SMAC_CMD_SELECT, 0, 0) == 0);
        if (kind == SMAC_DEV_MOUSE_KB) {
            CHECK(event(&f, f.device, SMAC_CMD_CURSOR, 0, 0) == 0 && f.ui.cursor_from_pointer);
            PRESS(CONTEXT);
            CHECK(!f.ui.cursor_from_pointer && f.ui.diplo_focus_zone == 1);
            PRESS(CONTEXT); PRESS(CONTEXT);
            CHECK(f.ui.diplo_focus_zone == 0);
        }
        if (pad) {
            PRESS(CONTEXT);
            PRESS(CURSOR_DOWN); PRESS(CURSOR_DOWN); PRESS(CURSOR_DOWN);
            PRESS(CURSOR_RIGHT); PRESS(CONTEXT); PRESS(SELECT);
        } else {
            click(&f, lay.diplo_param_next[3]);
            click(&f, lay.diplo_btns[0]);
        }
        CHECK(!strcmp(f.ui.status_msg, "Proposal accepted") &&
              (smac_world_diplo_flags(&f.world, 1, 2) & SMAC_DIPLO_TREATY) &&
              smac_world_faction_has_tech(&f.world, 2, 0));
        if (pad) {
            PRESS(CONTEXT); PRESS(CURSOR_DOWN); PRESS(CONTEXT); PRESS(CONTEXT);
            PRESS(CURSOR_RIGHT); PRESS(CURSOR_RIGHT); PRESS(CURSOR_RIGHT); PRESS(SELECT);
            PRESS(CURSOR_RIGHT); PRESS(CURSOR_RIGHT); PRESS(SELECT);
        } else {
            click(&f, lay.diplo_fac_rows[1]);
            click(&f, lay.diplo_btns[3]);
            click(&f, lay.diplo_btns[5]);
        }
        CHECK(f.ui.screen == SMAC_UI_SCREEN_MAP &&
              (smac_world_diplo_flags(&f.world, 1, 3) & SMAC_DIPLO_VENDETTA));
        if (kind == SMAC_DEV_MOUSE_KB) diplo_hash = smac_world_hash(&f.world);
        CHECK(smac_world_hash(&f.world) == diplo_hash);

        PRESS(MENU);
        if (pad) pad_menu_wrap_select(&f, SMAC_UI_MENU_COUNCIL);
        else click(&f, lay.menu_items[SMAC_UI_MENU_COUNCIL]);
        render(&f, SMAC_UI_SCREEN_COUNCIL);
        CHECK(event(&f, other, SMAC_CMD_SELECT, 0, 0) == 0);
        if (kind == SMAC_DEV_MOUSE_KB) {
            CHECK(event(&f, f.device, SMAC_CMD_CURSOR, 0, 0) == 0 && f.ui.cursor_from_pointer);
            PRESS(CONTEXT);
            CHECK(!f.ui.cursor_from_pointer && f.ui.council_focus_zone == 1);
            PRESS(CONTEXT);
            CHECK(f.ui.council_focus_zone == 0);
        }
        if (pad) { PRESS(SELECT); PRESS(SELECT); }
        else click(&f, lay.council_btns[2]);
        CHECK(f.world.council.session_active && f.world.council.candidate_a == 1);
        render(&f, SMAC_UI_SCREEN_COUNCIL);
        if (pad) { PRESS(SELECT); PRESS(CURSOR_LEFT); PRESS(SELECT); }
        else {
            click(&f, lay.council_btns[0]);
            click(&f, lay.council_btns[3]);
        }
        CHECK(f.ui.screen == SMAC_UI_SCREEN_MAP && !f.world.council.session_active &&
              f.world.council.governor_faction == 1);
        if (kind == SMAC_DEV_MOUSE_KB) council_hash = smac_world_hash(&f.world);
        CHECK(smac_world_hash(&f.world) == council_hash);

        if (pad) { PRESS(CONTEXT); PRESS(SELECT); PRESS(CONTEXT); }
        else click(&f, lay.bar_buttons[SMAC_UI_BAR_NEXT_UNIT]);
        CHECK(f.ui.selected_unit_id == former_id);
        PRESS(MENU);
        if (pad) pad_menu_wrap_select(&f, SMAC_UI_MENU_ORDERS);
        else click(&f, lay.menu_items[SMAC_UI_MENU_ORDERS]);
        render(&f, SMAC_UI_SCREEN_ORDERS);
        CHECK(event(&f, other, SMAC_CMD_SELECT, 0, 0) == 0);
        if (kind == SMAC_DEV_MOUSE_KB) {
            CHECK(event(&f, f.device, SMAC_CMD_CURSOR, 0, 0) == 0 && f.ui.cursor_from_pointer);
            PRESS(CONTEXT);
            CHECK(!f.ui.cursor_from_pointer && f.ui.orders_focus_zone == 1);
            PRESS(CONTEXT);
            CHECK(f.ui.orders_focus_zone == 0);
        }
        if (pad) { PRESS(CURSOR_DOWN); PRESS(CURSOR_DOWN); PRESS(CURSOR_DOWN); PRESS(SELECT); }
        else click(&f, lay.orders_rows[3]);
        CHECK(f.ui.screen == SMAC_UI_SCREEN_MAP && f.world.units[former_idx].order == SMAC_ORDER_TERRAFORM_BASE);
        PRESS(MENU);
        if (pad) pad_menu_wrap_select(&f, SMAC_UI_MENU_ORDERS);
        else click(&f, lay.menu_items[SMAC_UI_MENU_ORDERS]);
        if (pad) { PRESS(CURSOR_DOWN); PRESS(SELECT); }
        else click(&f, lay.orders_rows[1]);
        CHECK(f.ui.screen == SMAC_UI_SCREEN_MAP && f.world.units[former_idx].order == SMAC_ORDER_HOLD);
        if (kind == SMAC_DEV_MOUSE_KB) orders_hash = smac_world_hash(&f.world);
        CHECK(smac_world_hash(&f.world) == orders_hash);

        if (pad) { PRESS(CONTEXT); PRESS(SELECT); PRESS(CONTEXT); }
        else click(&f, lay.bar_buttons[SMAC_UI_BAR_NEXT_UNIT]);
        CHECK(f.ui.selected_unit_id == probe_id);
        if (pad) { PRESS(CURSOR_RIGHT); PRESS(SELECT); }
        else {
            int32_t sx, sy;
            CHECK(!smac_iso_tile_to_screen(&f.world, &f.ui.cam, 1, 5, 5, 800, 600, &sx, &sy));
            click(&f, (smac_ui_rect){sx, sy, 1, 1});
        }
        render(&f, SMAC_UI_SCREEN_PROBE);
        CHECK(event(&f, other, SMAC_CMD_SELECT, 0, 0) == 0);
        size_t target_bi = 2;
        CHECK(f.world.bases[target_bi].id == b2_target);
        int32_t saved_ec = f.world.factions[1].energy_credits;
        int32_t mc_cost = smac_world_probe_cost(&f.world, probe_id, &(smac_probe_order){
            .mission = SMAC_PROBE_MIND_CONTROL, .target_x = 5, .target_y = 5,
            .target_tech = -1, .target_facility = -1
        });
        CHECK(mc_cost > 0);
        f.world.factions[1].energy_credits = mc_cost - 1;
        if (pad) {
            for (int i = 0; i < 4; ++i) { PRESS(CURSOR_DOWN); }
            PRESS(CONTEXT); PRESS(CONTEXT); PRESS(SELECT);
        } else {
            click(&f, lay.probe_mission_rows[4]);
            click(&f, lay.probe_btns[0]);
        }
        CHECK(f.ui.screen == SMAC_UI_SCREEN_PROBE && f.world.bases[target_bi].faction_id == 2 &&
              f.world.factions[1].energy_credits == mc_cost - 1 &&
              !strcmp(f.ui.status_msg, "Cannot execute probe"));
        f.world.factions[1].energy_credits = saved_ec;
        if (pad) {
            PRESS(CONTEXT); PRESS(CURSOR_UP); PRESS(CURSOR_UP); PRESS(CURSOR_UP);
            PRESS(CONTEXT); PRESS(CONTEXT); PRESS(SELECT);
        } else {
            click(&f, lay.probe_mission_rows[1]);
            click(&f, lay.probe_btns[0]);
        }
        CHECK(f.ui.screen == SMAC_UI_SCREEN_MAP && smac_world_faction_has_tech(&f.world, 1, 1));
        if (kind == SMAC_DEV_MOUSE_KB) probe_hash = smac_world_hash(&f.world);
        CHECK(smac_world_hash(&f.world) == probe_hash);
        smac_ui_free(&f.ui);
        smac_world_free(&f.world);

        CHECK(!smac_world_init_from_map(&f.world, &l3b_rules, &map, 888, 0x06));
        CHECK(f.world.unit_count >= 6);
        for (size_t i = 0; i < 6; ++i)
            place(&f.world, i, 2 * (int16_t)i, 0);
        for (uint8_t k = 3; k < SMAC_SIM_MAX_FACTIONS; ++k)
            if (f.world.factions[k].active) f.world.factions[k].eliminated = 1;
        for (size_t k = 2; k < 6; ++k)
            smac_sim_kill_unit(&f.world, &f.world.units[k]);
        smac_sim_establish_contact(&f.world, 1, 2);
        uint32_t h1, h2;
        CHECK(!smac_sim_add_base(&f.world, 1, 4, 4, "H1", 3, &h1) &&
              !smac_sim_add_base(&f.world, 2, 8, 4, "H2", 2, &h2));
        smac_sim_grant_tech(&f.world, 1, 0);
        f.world.factions[1].energy_credits = f.world.factions[2].energy_credits = 500;
        smac_seats_init(&f.seats);
        int dev1 = smac_seats_register(&f.seats, kind, "P1", 1);
        int dev2 = smac_seats_register(&f.seats, kind, "P2", 2);
        smac_ui_init(&f.ui, &f.world, &f.seats, 800, 600);

        f.device = dev1;
        if (pad) { PRESS(SELECT); }
        else click(&f, lay.handover_ready_btn);
        CHECK(f.ui.viewer_faction == 1);
        PRESS(MENU);
        if (pad) pad_menu_wrap_select(&f, SMAC_UI_MENU_DIPLO);
        else click(&f, lay.menu_items[SMAC_UI_MENU_DIPLO]);
        if (pad) {
            PRESS(CONTEXT); PRESS(CURSOR_DOWN); PRESS(CURSOR_RIGHT);
            PRESS(CURSOR_DOWN); PRESS(CURSOR_DOWN); PRESS(CURSOR_RIGHT);
            PRESS(CONTEXT); PRESS(SELECT); PRESS(CANCEL);
        } else {
            click(&f, lay.diplo_param_next[1]);
            click(&f, lay.diplo_param_next[3]);
            click(&f, lay.diplo_btns[0]);
            click(&f, lay.diplo_btns[5]);
        }
        CHECK(f.world.offers[0].active && f.world.offers[0].give_energy == 25 &&
              f.world.offers[0].give_tech == 0);

        PRESS(MENU);
        if (pad) pad_menu_wrap_select(&f, SMAC_UI_MENU_COUNCIL);
        else click(&f, lay.menu_items[SMAC_UI_MENU_COUNCIL]);
        if (pad) {
            for (int i = 0; i < 3; ++i) { PRESS(CURSOR_DOWN); }
            PRESS(SELECT); PRESS(SELECT); PRESS(SELECT); PRESS(CANCEL);
        } else {
            click(&f, lay.council_rows[3]);
            click(&f, lay.council_btns[2]);
            click(&f, lay.council_btns[0]);
            click(&f, lay.council_btns[4]);
        }
        CHECK(f.world.council.session_active && f.world.council.voted_mask == 0x02);
        PRESS(MENU);
        if (pad) pad_menu_wrap_select(&f, SMAC_UI_MENU_END_TURN);
        else click(&f, lay.menu_items[SMAC_UI_MENU_END_TURN]);
        CHECK(f.ui.screen == SMAC_UI_SCREEN_HANDOVER && f.ui.pending_faction == 2);
        CHECK(!f.ui.diplo_focus_zone && !f.ui.diplo_fac_cursor && !f.ui.diplo_param_row &&
              !f.ui.diplo_btn_idx && !f.ui.diplo_offer_kind && !f.ui.diplo_give_ec_step &&
              !f.ui.diplo_want_ec_step && !f.ui.diplo_maps_mode &&
              f.ui.diplo_give_tech == -1 && f.ui.diplo_want_tech == -1);
        CHECK(!f.ui.council_focus_zone && !f.ui.council_cursor && !f.ui.council_scroll &&
              !f.ui.council_btn_idx);
        CHECK(!f.ui.orders_focus_zone && !f.ui.orders_cursor && !f.ui.orders_scroll &&
              !f.ui.orders_btn_idx);
        CHECK(!f.ui.probe_unit_id && !f.ui.probe_target_x && !f.ui.probe_target_y &&
              !f.ui.probe_focus_zone && !f.ui.probe_mission_cursor && !f.ui.probe_opt_row &&
              !f.ui.probe_btn_idx && !f.ui.probe_frame_faction && !f.ui.probe_high_security &&
              f.ui.probe_target_tech == -1 && f.ui.probe_target_facility == -1);

        f.device = dev2;
        if (pad) { PRESS(SELECT); }
        else click(&f, lay.handover_ready_btn);
        CHECK(f.ui.viewer_faction == 2);
        PRESS(MENU);
        if (pad) pad_menu_wrap_select(&f, SMAC_UI_MENU_DIPLO);
        else click(&f, lay.menu_items[SMAC_UI_MENU_DIPLO]);
        render(&f, SMAC_UI_SCREEN_DIPLO);
        if (pad) { PRESS(CONTEXT); PRESS(CONTEXT); PRESS(SELECT); }
        else click(&f, lay.diplo_btns[0]);
        CHECK(f.world.offers[0].active &&
              !strcmp(f.ui.status_msg, "Respond to incoming offer first"));
        if (pad) { PRESS(CURSOR_RIGHT); PRESS(SELECT); }
        else click(&f, lay.diplo_btns[1]);
        CHECK(!f.world.offers[0].active &&
              (smac_world_diplo_flags(&f.world, 1, 2) & SMAC_DIPLO_TREATY) &&
              smac_world_faction_has_tech(&f.world, 2, 0) &&
              f.world.factions[2].energy_credits == 525);
        if (pad) {
            PRESS(CONTEXT); PRESS(CONTEXT); PRESS(CURSOR_RIGHT);
            PRESS(CONTEXT); PRESS(CURSOR_LEFT); PRESS(SELECT);
        } else {
            click(&f, lay.diplo_param_next[0]);
            click(&f, lay.diplo_btns[0]);
        }
        CHECK(f.world.offers[0].active && f.world.offers[0].kind == SMAC_OFFER_PACT &&
              !strcmp(f.ui.status_msg, "Offer queued"));
        if (pad) { PRESS(CURSOR_RIGHT); PRESS(CURSOR_RIGHT); PRESS(SELECT); PRESS(CANCEL); }
        else { click(&f, lay.diplo_btns[2]); click(&f, lay.diplo_btns[5]); }
        CHECK(!f.world.offers[0].active && !strcmp(f.ui.status_msg, "Offer cancelled"));

        PRESS(MENU);
        if (pad) pad_menu_wrap_select(&f, SMAC_UI_MENU_COUNCIL);
        else click(&f, lay.menu_items[SMAC_UI_MENU_COUNCIL]);
        if (pad) { PRESS(SELECT); PRESS(CANCEL); }
        else {
            click(&f, lay.council_btns[0]);
            click(&f, lay.council_btns[3]);
        }
        CHECK(!f.world.council.session_active && f.world.council.global_trade_pact == 1);
        if (kind == SMAC_DEV_MOUSE_KB) hotseat_hash = smac_world_hash(&f.world);
        CHECK(smac_world_hash(&f.world) == hotseat_hash);
        smac_ui_free(&f.ui);
        smac_world_free(&f.world);
    }
}

static void test_l3_screens_research_datalinks_reports_prefs_text_files(void)
{
    const char *tmpdir = getenv("TMPDIR");
    const char *tmp = tmpdir && *tmpdir ? tmpdir : "/tmp";
    uint64_t final_hash = 0;
    for (smac_device_kind kind = SMAC_DEV_MOUSE_KB; kind <= SMAC_DEV_TOUCH; ++kind) {
        fixture f = {0};
        int pad = kind == SMAC_DEV_CONTROLLER;
        smac_map_tile tiles[60];
        for (size_t i = 0; i < COUNT(tiles); ++i)
            tiles[i] = (smac_map_tile){{4u << 5, 0, 0, 1, 0, 0, 0x80, 0xff}};
        smac_map map = {.axis_x = 12, .axis_y = 10, .tiles = tiles, .tile_count = COUNT(tiles)};
        CHECK(!smac_world_init_from_map(&f.world, &l3b_rules, &map, 909, 0x02));
        CHECK(f.world.unit_count >= 6);
        for (size_t i = 0; i < 6; ++i)
            place(&f.world, i, 2 * (int16_t)i, 0);

        uint32_t b1, b2;
        CHECK(!smac_sim_add_base(&f.world, 1, 4, 4, "Original", 3, &b1));
        CHECK(!smac_sim_add_base(&f.world, 2, 8, 4, "AiBase", 2, &b2));
        smac_sim_establish_contact(&f.world, 1, 2);
        f.world.factions[1].energy_credits = 500;

        char dir_tmpl[192];
        int dlen = snprintf(dir_tmpl, sizeof dir_tmpl, "%s/smac_files_XXXXXX", tmp);
        CHECK(dlen > 0 && (size_t)dlen < sizeof dir_tmpl && mkdtemp(dir_tmpl) != NULL);
        char notes_path[sizeof dir_tmpl + sizeof "/notes.txt"];
        int notes_len = snprintf(notes_path, sizeof notes_path, "%s/notes.txt", dir_tmpl);
        CHECK(notes_len > 0 && (size_t)notes_len < sizeof notes_path);
        FILE *notes = fopen(notes_path, "w");
        CHECK(notes != NULL && fputs("note\n", notes) >= 0 && fclose(notes) == 0);
        smac_seats_init(&f.seats);
        f.device = smac_seats_register(&f.seats, kind, "Input", 1);
        int other = smac_seats_register(&f.seats, SMAC_DEV_CONTROLLER, "Seat 2", 2);
        CHECK(!smac_seats_adopt(&f.seats, f.device, 1) && !smac_seats_adopt(&f.seats, other, 2));
        smac_ui_init(&f.ui, &f.world, &f.seats, 800, 600);
        CHECK(!smac_ui_set_save_dir(&f.ui, dir_tmpl));
        smac_ui_layout lay;
        smac_ui_compute_layout(800, 600, &lay);

#define OPEN_MENU(item) do { \
    PRESS(MENU); \
    if (pad) pad_menu_wrap_select(&f, SMAC_UI_MENU_##item); \
    else click(&f, lay.menu_items[SMAC_UI_MENU_##item]); \
} while (0)

        OPEN_MENU(RESEARCH);
        render(&f, SMAC_UI_SCREEN_RESEARCH);
        CHECK(event(&f, other, SMAC_CMD_SELECT, 0, 0) == 0);
        if (kind == SMAC_DEV_MOUSE_KB) {
            CHECK(event(&f, f.device, SMAC_CMD_CURSOR, 0, 0) == 0 && f.ui.cursor_from_pointer);
            PRESS(CONTEXT);
            CHECK(!f.ui.cursor_from_pointer && f.ui.research_focus_zone == 1);
            PRESS(CONTEXT);
            CHECK(f.ui.research_focus_zone == 0);
        }
        if (pad) { PRESS(CURSOR_DOWN); PRESS(SELECT); }
        else click(&f, lay.research_rows[1]);
        CHECK(f.ui.screen == SMAC_UI_SCREEN_MAP && f.world.factions[1].research_target == 1 &&
              !strcmp(f.ui.status_msg, "Research target updated"));

        OPEN_MENU(DATALINKS);
        render(&f, SMAC_UI_SCREEN_DATALINKS);
        CHECK(event(&f, other, SMAC_CMD_SELECT, 0, 0) == 0);
        if (kind == SMAC_DEV_MOUSE_KB) {
            CHECK(event(&f, f.device, SMAC_CMD_CURSOR, 0, 0) == 0 && f.ui.cursor_from_pointer);
            PRESS(CONTEXT);
            CHECK(!f.ui.cursor_from_pointer && f.ui.dl_focus_zone == 1);
            PRESS(CONTEXT);
            CHECK(f.ui.dl_focus_zone == 0);
        }
        if (pad) { PRESS(CURSOR_RIGHT); }
        else click(&f, lay.dl_btns[3]);
        CHECK(f.ui.dl_category == 1);
        render(&f, SMAC_UI_SCREEN_DATALINKS);
        if (pad) { PRESS(CONTEXT); PRESS(CURSOR_LEFT); PRESS(SELECT); }
        else click(&f, lay.dl_btns[4]);
        CHECK(f.ui.screen == SMAC_UI_SCREEN_MAP);

        OPEN_MENU(REPORTS);
        render(&f, SMAC_UI_SCREEN_REPORTS);
        CHECK(event(&f, other, SMAC_CMD_SELECT, 0, 0) == 0);
        for (int t = 1; t <= SMAC_UI_REP_TAB_COUNT; ++t) {
            int tab = t % SMAC_UI_REP_TAB_COUNT;
            if (pad) { PRESS(CURSOR_RIGHT); }
            else click(&f, lay.rep_tabs[tab]);
            CHECK(f.ui.rep_tab == tab);
            render(&f, SMAC_UI_SCREEN_REPORTS);
        }
        CHECK(event(&f, other, SMAC_CMD_SELECT, 0, 0) == 0);
        if (pad) { PRESS(CONTEXT); PRESS(CURSOR_LEFT); PRESS(CURSOR_LEFT); PRESS(SELECT); }
        else click(&f, lay.rep_btns[4]);
        render(&f, SMAC_UI_SCREEN_TEXT_ENTRY);
        CHECK(event(&f, other, SMAC_CMD_SELECT, 0, 0) == 0);
        CHECK(!strcmp(f.ui.text_buf, "Original"));
        if (pad) {
            PRESS(CONTEXT); PRESS(CURSOR_RIGHT); PRESS(SELECT); PRESS(CONTEXT);
            PRESS(CONTEXT); PRESS(CURSOR_RIGHT); PRESS(SELECT);
        } else {
            click(&f, lay.text_btns[1]);
            click(&f, lay.text_btns[2]);
        }
        CHECK(f.ui.screen == SMAC_UI_SCREEN_TEXT_ENTRY && !strcmp(f.ui.status_msg, "Invalid base name"));
        if (pad) {
            PRESS(CONTEXT);
            PRESS(SELECT);
            PRESS(CURSOR_DOWN); PRESS(CURSOR_RIGHT); PRESS(SELECT);
            for (int i = 0; i < 4; ++i) { PRESS(CURSOR_RIGHT); }
            PRESS(SELECT);
            PRESS(CURSOR_UP); PRESS(CURSOR_RIGHT); PRESS(CURSOR_RIGHT); PRESS(SELECT);
            PRESS(CURSOR_RIGHT); PRESS(CURSOR_RIGHT); PRESS(CURSOR_RIGHT); PRESS(SELECT);
            PRESS(CONTEXT); PRESS(SELECT);
        } else {
            click(&f, lay.text_keys[0][0]);
            click(&f, lay.text_keys[1][1]);
            click(&f, lay.text_keys[1][5]);
            click(&f, lay.text_keys[0][7]);
            click(&f, lay.text_keys[0][0]);
            click(&f, lay.text_btns[2]);
        }
        CHECK(f.ui.screen == SMAC_UI_SCREEN_REPORTS && !strcmp(f.world.bases[0].name, "ALPHA"));
        if (pad) {
            CHECK(f.ui.rep_focus_zone == 1 && f.ui.rep_btn_idx == 4);
            PRESS(CURSOR_LEFT); PRESS(SELECT);
        } else {
            click(&f, lay.rep_btns[3]);
        }
        CHECK(f.ui.screen == SMAC_UI_SCREEN_BASE && f.ui.open_base_id == b1);
        PRESS(CANCEL);

        CHECK(!f.ui.show_minimap && f.ui.prefs.show_grid && f.ui.prefs.confirm_actions &&
              !f.ui.prefs.autosave_turn && !f.ui.prefs.pause_end_turn);
        OPEN_MENU(PREFS);
        render(&f, SMAC_UI_SCREEN_PREFS);
        CHECK(event(&f, other, SMAC_CMD_SELECT, 0, 0) == 0);
        if (pad) {
            PRESS(SELECT);
            PRESS(CURSOR_DOWN); PRESS(SELECT);
            PRESS(CURSOR_DOWN); PRESS(CURSOR_DOWN); PRESS(SELECT);
        } else {
            click(&f, lay.prefs_next[0]);
            click(&f, lay.prefs_next[1]);
            click(&f, lay.prefs_next[3]);
        }
        CHECK(f.ui.show_minimap && !f.ui.prefs.show_grid && f.ui.prefs.autosave_turn);
        if (pad) { PRESS(CONTEXT); PRESS(CURSOR_RIGHT); PRESS(SELECT); }
        else click(&f, lay.prefs_btns[1]);
        CHECK(f.ui.screen == SMAC_UI_SCREEN_MAP);

        smac_iso_assets assets = {0};
        const size_t fb_bytes = 800u * 600u * sizeof(uint32_t);
        uint32_t *prev_fb = malloc(fb_bytes);
        CHECK(prev_fb != NULL);
        CHECK(!smac_ui_render(&f.ui, &f.world, &assets, fb, 800, 600));
        memcpy(prev_fb, fb, fb_bytes);
        OPEN_MENU(PREFS);
        if (pad) {
            PRESS(CURSOR_DOWN); PRESS(SELECT);
            PRESS(CONTEXT); PRESS(CURSOR_RIGHT); PRESS(SELECT);
        } else {
            click(&f, lay.prefs_next[1]);
            click(&f, lay.prefs_btns[1]);
        }
        CHECK(f.ui.screen == SMAC_UI_SCREEN_MAP && f.ui.prefs.show_grid);
        CHECK(!smac_ui_render(&f.ui, &f.world, &assets, fb, 800, 600));
        CHECK(memcmp(fb, prev_fb, fb_bytes) != 0);
        free(prev_fb);
        smac_iso_assets_free(&assets);

        OPEN_MENU(FILES);
        render(&f, SMAC_UI_SCREEN_FILES);
        CHECK(event(&f, other, SMAC_CMD_SELECT, 0, 0) == 0);
        uint64_t saved = smac_world_hash(&f.world);
        if (pad) { PRESS(CONTEXT); PRESS(CURSOR_RIGHT); PRESS(CURSOR_RIGHT); PRESS(SELECT); }
        else click(&f, lay.files_btns[2]);
        CHECK(f.ui.screen == SMAC_UI_SCREEN_TEXT_ENTRY && f.ui.text_purpose == SMAC_UI_TEXT_SAVE_SLOT);
        if (pad) {
            PRESS(CONTEXT); PRESS(CURSOR_RIGHT); PRESS(SELECT); PRESS(CONTEXT);
            PRESS(CURSOR_UP); PRESS(CURSOR_LEFT); PRESS(SELECT); PRESS(SELECT);
            PRESS(CONTEXT); PRESS(CURSOR_RIGHT); PRESS(SELECT);
        } else {
            click(&f, lay.text_btns[1]);
            click(&f, lay.text_keys[3][9]);
            click(&f, lay.text_keys[3][9]);
            click(&f, lay.text_btns[2]);
        }
        CHECK(f.ui.screen == SMAC_UI_SCREEN_TEXT_ENTRY && !strcmp(f.ui.status_msg, "Invalid save name"));
        if (pad) {
            PRESS(CURSOR_LEFT); PRESS(SELECT); PRESS(CONTEXT);
            PRESS(CURSOR_DOWN); PRESS(CURSOR_LEFT); PRESS(CURSOR_LEFT); PRESS(CURSOR_LEFT); PRESS(SELECT);
            for (int i = 0; i < 4; ++i) { PRESS(CURSOR_RIGHT); }
            PRESS(SELECT);
            PRESS(CURSOR_DOWN); PRESS(CURSOR_RIGHT); PRESS(CURSOR_RIGHT); PRESS(SELECT);
            PRESS(CURSOR_UP); PRESS(CURSOR_RIGHT); PRESS(CURSOR_RIGHT); PRESS(SELECT);
            PRESS(CURSOR_DOWN); PRESS(CURSOR_DOWN);
            for (int i = 0; i < 3; ++i) { PRESS(CURSOR_RIGHT); }
            PRESS(SELECT);
            PRESS(CONTEXT); PRESS(CURSOR_RIGHT); PRESS(SELECT);
        } else {
            click(&f, lay.text_btns[1]);
            click(&f, lay.text_keys[0][6]);
            click(&f, lay.text_keys[0][0]);
            click(&f, lay.text_keys[1][2]);
            click(&f, lay.text_keys[0][4]);
            click(&f, lay.text_keys[2][7]);
            click(&f, lay.text_btns[2]);
        }
        CHECK(f.ui.screen == SMAC_UI_SCREEN_FILES && !strcmp(f.ui.status_msg, "File saved"));
        char path[sizeof dir_tmpl + sizeof "/GAME1.smac"];
        int len = snprintf(path, sizeof path, "%s/GAME1.smac", dir_tmpl);
        CHECK(len > 0 && (size_t)len < sizeof path && access(path, F_OK) == 0);
        render(&f, SMAC_UI_SCREEN_FILES);
        if (pad) { PRESS(CURSOR_LEFT); PRESS(CURSOR_LEFT); PRESS(CURSOR_LEFT); PRESS(SELECT); }
        else click(&f, lay.files_btns[5]);
        CHECK(f.ui.screen == SMAC_UI_SCREEN_MAP);

        char auto_path[sizeof dir_tmpl + sizeof "/AUTO.smac"];
        len = snprintf(auto_path, sizeof auto_path, "%s/AUTO.smac", dir_tmpl);
        CHECK(len > 0 && (size_t)len < sizeof auto_path && f.ui.prefs.autosave_turn);
        CHECK(!smac_ui_set_save_path(&f.ui, auto_path));
        if (pad) {
            PRESS(CONTEXT); PRESS(CURSOR_LEFT); PRESS(CURSOR_LEFT);
            CHECK(f.ui.bar_index == SMAC_UI_BAR_END_TURN);
            PRESS(SELECT);
        } else {
            click(&f, lay.bar_buttons[SMAC_UI_BAR_END_TURN]);
        }
        CHECK(smac_world_hash(&f.world) != saved && access(auto_path, F_OK) == 0);
        CHECK(unlink(auto_path) == 0);
        char roll_path[sizeof dir_tmpl + sizeof "/autosave_1.smacsim"];
        len = snprintf(roll_path, sizeof roll_path, "%s/autosave_1.smacsim", dir_tmpl);
        CHECK(len > 0 && (size_t)len < sizeof roll_path && access(roll_path, F_OK) == 0);
        CHECK(unlink(roll_path) == 0);
        CHECK(!smac_ui_set_save_path(&f.ui, NULL));

        OPEN_MENU(FILES);
        if (pad) { PRESS(SELECT); PRESS(SELECT); }
        else { click(&f, lay.files_rows[0]); click(&f, lay.files_btns[3]); }
        CHECK(f.ui.screen == SMAC_UI_SCREEN_MAP && smac_world_hash(&f.world) == saved);

        OPEN_MENU(FILES);
        PRESS(CURSOR_DOWN);
        CHECK(f.ui.files_cursor == 0);
        if (pad) {
            PRESS(SELECT); PRESS(CURSOR_RIGHT); PRESS(SELECT);
        } else {
            click(&f, lay.files_btns[4]);
        }
        CHECK(access(path, F_OK) == 0 && access(notes_path, F_OK) == 0 &&
              !strcmp(f.ui.files_confirm_name, "GAME1.smac") &&
              !strcmp(f.ui.status_msg, "Press Delete again to confirm"));
        render(&f, SMAC_UI_SCREEN_FILES);
        if (pad) { PRESS(SELECT); }
        else click(&f, lay.files_btns[4]);
        CHECK(!f.ui.files_confirm_name[0] && !strcmp(f.ui.status_msg, "File deleted") &&
              access(path, F_OK) != 0 && access(notes_path, F_OK) == 0);
        if (pad) { PRESS(CURSOR_RIGHT); PRESS(SELECT); }
        else click(&f, lay.files_btns[5]);
        CHECK(f.ui.screen == SMAC_UI_SCREEN_MAP);
        CHECK(unlink(notes_path) == 0 && rmdir(dir_tmpl) == 0);

        OPEN_MENU(PREFS);
        CHECK(f.ui.prefs.show_grid && f.ui.prefs.autosave_turn && f.ui.show_minimap);
        if (pad) { PRESS(CONTEXT); PRESS(SELECT); }
        else click(&f, lay.prefs_btns[0]);
        CHECK(!f.ui.show_minimap && f.ui.prefs.show_grid && f.ui.prefs.confirm_actions &&
              !f.ui.prefs.autosave_turn && !f.ui.prefs.pause_end_turn);
        if (pad) { PRESS(CURSOR_RIGHT); PRESS(SELECT); }
        else click(&f, lay.prefs_btns[1]);
        CHECK(f.ui.screen == SMAC_UI_SCREEN_MAP);
#undef OPEN_MENU

        if (kind == SMAC_DEV_MOUSE_KB) final_hash = smac_world_hash(&f.world);
        CHECK(smac_world_hash(&f.world) == final_hash);
        smac_ui_free(&f.ui);
        smac_world_free(&f.world);
    }

    fixture f = {0};
    setup_world(&f.world, 0x06);
    smac_seats_init(&f.seats);
    f.device = smac_seats_register(&f.seats, SMAC_DEV_CONTROLLER, "Seat 1", 1);
    smac_ui_init(&f.ui, &f.world, &f.seats, 800, 600);
    check_curtain(&f, 1);
    CHECK(f.ui.prefs.show_grid && f.ui.prefs.confirm_actions && !f.ui.prefs.pause_end_turn);
    PRESS(SELECT);
    f.ui.prefs.pause_end_turn = 1;
    strcpy(f.ui.text_buf, "Private draft");
    strcpy(f.ui.files_confirm_name, "Private.smac");
    f.ui.menu_confirm_retire = f.ui.orders_confirm_disband = f.ui.confirm_end_turn = 1;
    f.ui.research_cursor = f.ui.dl_cursor = f.ui.rep_cursor = f.ui.files_cursor = 1;
    CHECK(!smac_ui_end_turn_and_advance(&f.ui, &f.world, &f.seats));
    check_curtain(&f, 2);
    CHECK(f.ui.prefs.show_grid && f.ui.prefs.confirm_actions && f.ui.prefs.pause_end_turn);
    CHECK(!f.ui.text_buf[0] && !f.ui.research_cursor && !f.ui.dl_cursor &&
          !f.ui.rep_cursor && !f.ui.files_cursor && !f.ui.files_confirm_name[0] &&
          !f.ui.menu_confirm_retire && !f.ui.orders_confirm_disband && !f.ui.confirm_end_turn);
    smac_ui_free(&f.ui);
    smac_world_free(&f.world);

    smac_ui_layout lay;
    smac_ui_compute_layout(800, 600, &lay);
    smac_seats_init(&f.seats);
    f.device = smac_seats_register(&f.seats, SMAC_DEV_MOUSE_KB, "Input", SMAC_SEAT_MOUSE_INSTANCE);
    CHECK(!smac_seats_adopt(&f.seats, f.device, 1));

    setup_world(&f.world, 0x02);
    smac_ui_init(&f.ui, &f.world, &f.seats, 800, 600);
    PRESS(MENU);
    click(&f, lay.menu_items[SMAC_UI_MENU_PREFS]);
    click(&f, lay.prefs_next[4]);
    CHECK(f.ui.prefs.pause_end_turn);
    click(&f, lay.prefs_btns[1]);
    CHECK(f.world.units[1].alive && f.world.units[1].moves_thirds > 0);
    uint32_t turn = f.world.turn;
    click(&f, lay.bar_buttons[SMAC_UI_BAR_END_TURN]);
    CHECK(f.ui.confirm_end_turn == 1 && f.world.turn == turn &&
          !strcmp(f.ui.status_msg, "Units have moves - press End Turn again"));
    PRESS(CANCEL);
    CHECK(!f.ui.confirm_end_turn && f.world.turn == turn);
    click(&f, lay.bar_buttons[SMAC_UI_BAR_END_TURN]);
    CHECK(f.ui.confirm_end_turn == 1 && f.world.turn == turn);
    click(&f, lay.bar_buttons[SMAC_UI_BAR_END_TURN]);
    CHECK(!f.ui.confirm_end_turn && f.world.turn == turn + 1);
    smac_ui_free(&f.ui);
    smac_world_free(&f.world);

    setup_world(&f.world, 0x02);
    smac_ui_init(&f.ui, &f.world, &f.seats, 800, 600);
    CHECK(f.ui.prefs.confirm_actions);
    f.ui.selected_unit_id = f.world.units[1].id;
    PRESS(MENU);
    click(&f, lay.menu_items[SMAC_UI_MENU_ORDERS]);
    click(&f, lay.orders_rows[3]);
    CHECK(f.world.units[1].alive && f.ui.orders_confirm_disband == 1 &&
          !strcmp(f.ui.status_msg, "Press Disband again to confirm"));
    render(&f, SMAC_UI_SCREEN_ORDERS);
    PRESS(CURSOR_UP);
    CHECK(!f.ui.orders_confirm_disband);
    PRESS(CURSOR_DOWN);
    PRESS(SELECT);
    CHECK(f.world.units[1].alive && f.ui.orders_confirm_disband == 1);
    PRESS(SELECT);
    CHECK(!f.world.units[1].alive);
    PRESS(MENU);
    click(&f, lay.menu_items[SMAC_UI_MENU_PREFS]);
    click(&f, lay.prefs_next[2]);
    CHECK(!f.ui.prefs.confirm_actions);
    click(&f, lay.prefs_btns[1]);
    PRESS(MENU);
    click(&f, lay.menu_items[SMAC_UI_MENU_RETIRE]);
    CHECK(f.world.victory_type == SMAC_VICTORY_RETIREMENT);
    smac_ui_free(&f.ui);
    smac_world_free(&f.world);

    char bulk_dir[192];
    int dlen = snprintf(bulk_dir, sizeof bulk_dir, "%s/smac_bulk_XXXXXX", tmp);
    CHECK(dlen > 0 && (size_t)dlen < sizeof bulk_dir && mkdtemp(bulk_dir) != NULL);
    char save_path[sizeof bulk_dir + sizeof "/save_35.smac"];
    for (int i = 35; i >= 1; --i) {
        int len = snprintf(save_path, sizeof save_path, "%s/save_%02d.smac", bulk_dir, i);
        CHECK(len > 0 && (size_t)len < sizeof save_path);
        FILE *save_file = fopen(save_path, "w");
        CHECK(save_file != NULL && fclose(save_file) == 0);
    }
    char unrelated_path[sizeof bulk_dir + sizeof "/unrelated.txt"];
    int len = snprintf(unrelated_path, sizeof unrelated_path, "%s/unrelated.txt", bulk_dir);
    CHECK(len > 0 && (size_t)len < sizeof unrelated_path);
    FILE *unrelated = fopen(unrelated_path, "w");
    CHECK(unrelated != NULL && fclose(unrelated) == 0);

    setup_world(&f.world, 0x02);
    smac_ui_init(&f.ui, &f.world, &f.seats, 800, 600);
    CHECK(!smac_ui_set_save_dir(&f.ui, bulk_dir));
    PRESS(MENU);
    click(&f, lay.menu_items[SMAC_UI_MENU_FILES]);
    for (int i = 0; i < 34; ++i) { PRESS(CURSOR_DOWN); }
    CHECK(f.ui.files_cursor == 34 && f.ui.files_scroll == 27);
    PRESS(CURSOR_DOWN);
    CHECK(f.ui.files_cursor == 34 && f.ui.files_scroll == 27);
    PRESS(SELECT);
    CHECK(f.ui.files_focus_zone == 1);
    PRESS(CURSOR_RIGHT);
    CHECK(f.ui.files_btn_idx == 4);
    PRESS(SELECT);
    len = snprintf(save_path, sizeof save_path, "%s/save_35.smac", bulk_dir);
    CHECK(len > 0 && (size_t)len < sizeof save_path && access(save_path, F_OK) == 0);
    CHECK(!strcmp(f.ui.files_confirm_name, "save_35.smac"));
    PRESS(SELECT);
    CHECK(access(save_path, F_OK) != 0 && access(unrelated_path, F_OK) == 0);
    PRESS(CURSOR_RIGHT);
    PRESS(SELECT);
    CHECK(f.ui.screen == SMAC_UI_SCREEN_MAP);
    for (int i = 1; i <= 34; ++i) {
        len = snprintf(save_path, sizeof save_path, "%s/save_%02d.smac", bulk_dir, i);
        CHECK(len > 0 && (size_t)len < sizeof save_path && unlink(save_path) == 0);
    }
    CHECK(unlink(unrelated_path) == 0);
    CHECK(rmdir(bulk_dir) == 0);
    smac_ui_free(&f.ui);
    smac_world_free(&f.world);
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
    OWNER(SMAC_CMD_MENU);
    for (unsigned i = 0; i < SMAC_UI_MENU_SOCIO; ++i) { OWNER(SMAC_CMD_CURSOR_DOWN); }
    OWNER(SMAC_CMD_SELECT);
    CHECK(s.ui.screen == SMAC_UI_SCREEN_SOCIO && !smac_session_render(&s));
    OWNER(SMAC_CMD_CANCEL);
    OWNER(SMAC_CMD_MENU);
    for (unsigned i = 0; i < SMAC_UI_MENU_WORKSHOP; ++i) { OWNER(SMAC_CMD_CURSOR_DOWN); }
    OWNER(SMAC_CMD_SELECT);
    CHECK(s.ui.screen == SMAC_UI_SCREEN_WORKSHOP && !smac_session_render(&s));
    OWNER(SMAC_CMD_CANCEL);
    CHECK(s.ui.screen == SMAC_UI_SCREEN_MAP);
    OWNER(SMAC_CMD_MENU);
    for (unsigned i = 0; i < SMAC_UI_MENU_DIPLO; ++i) { OWNER(SMAC_CMD_CURSOR_DOWN); }
    OWNER(SMAC_CMD_SELECT);
    CHECK(s.ui.screen == SMAC_UI_SCREEN_DIPLO && !smac_session_render(&s));
    OWNER(SMAC_CMD_CANCEL);
    OWNER(SMAC_CMD_MENU);
    for (unsigned i = 0; i < SMAC_UI_MENU_COUNCIL; ++i) { OWNER(SMAC_CMD_CURSOR_DOWN); }
    OWNER(SMAC_CMD_SELECT);
    CHECK(s.ui.screen == SMAC_UI_SCREEN_COUNCIL && !smac_session_render(&s));
    OWNER(SMAC_CMD_CANCEL);
    if (!s.ui.selected_unit_id) (void)smac_ui_select_next_unit(&s.ui, &s.world);
    if (s.ui.selected_unit_id) {
        OWNER(SMAC_CMD_MENU);
        for (unsigned i = 0; i < SMAC_UI_MENU_ORDERS; ++i) { OWNER(SMAC_CMD_CURSOR_DOWN); }
        OWNER(SMAC_CMD_SELECT);
        CHECK(s.ui.screen == SMAC_UI_SCREEN_ORDERS && !smac_session_render(&s));
        OWNER(SMAC_CMD_CANCEL);
    }
    const struct {
        unsigned menu;
        smac_ui_screen screen;
    } screens[] = {
        {SMAC_UI_MENU_RESEARCH, SMAC_UI_SCREEN_RESEARCH},
        {SMAC_UI_MENU_DATALINKS, SMAC_UI_SCREEN_DATALINKS},
        {SMAC_UI_MENU_REPORTS, SMAC_UI_SCREEN_REPORTS},
        {SMAC_UI_MENU_PREFS, SMAC_UI_SCREEN_PREFS},
    };
    for (size_t i = 0; i < COUNT(screens); ++i) {
        CHECK(s.ui.screen == SMAC_UI_SCREEN_MAP);
        OWNER(SMAC_CMD_MENU);
        for (unsigned j = 0; j < screens[i].menu; ++j) { OWNER(SMAC_CMD_CURSOR_DOWN); }
        OWNER(SMAC_CMD_SELECT);
        CHECK(s.ui.screen == screens[i].screen && !smac_session_render(&s));
        OWNER(SMAC_CMD_CANCEL);
    }
    CHECK(s.ui.screen == SMAC_UI_SCREEN_MAP);
    smac_session_close(&s);
    #undef OWNER
}

int main(void)
{
    test_three_input_modes_equivalence();
    test_hotseat_handover_and_authority();
    test_ending_and_retire_ui_modes();
    test_disk_save_and_device_switch();
    test_base_sell_selection();
    test_l3_screens_base_socio_workshop();
    test_l3_screens_diplo_council_orders_probe();
    test_l3_screens_research_datalinks_reports_prefs_text_files();
    test_owner_session_optional();
    return EXIT_SUCCESS;
}
