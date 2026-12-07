/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Synthetic hotseat acceptance. No SDL/video/audio initialization: LSan stays
 * enabled, and every owned UI/world allocation is released by teardown. */
#include "sim/internal.h"
#include "ui/internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(e) do { if (!(e)) { \
    fprintf(stderr, "%s:%d: %s\n", __func__, __LINE__, #e); \
    exit(EXIT_FAILURE); \
} } while (0)
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define ROW(n) {.col_count = 1, .is_num = {1}, .values = {n}}
static smac_rule_row rows[70] = {
    [0] = ROW(3), [5] = ROW(10), [6] = ROW(10),
    [14] = ROW(50), [15] = ROW(50), [16] = ROW(50),
    [20] = ROW(10), [45] = ROW(20), [59] = ROW(1), [61] = ROW(1)
};
#undef ROW
static smac_chassis chassis[] = {
    {.name = "TestFrame", .speed = 1, .preq_idx = SMAC_PREQ_NONE}
};
static smac_reactor reactors[] = {
    {.name = "TestPower", .power = 1, .preq_idx = SMAC_PREQ_NONE}
};
static smac_weapon weapons[] = {
    {.name = "TestTool", .mode = 8, .preq_idx = SMAC_PREQ_NONE},
    {.name = "TestSensor", .mode = 11, .preq_idx = SMAC_PREQ_NONE},
    {.name = "TestWeapon", .offense = 1, .cost = 1, .preq_idx = SMAC_PREQ_NONE}
};
static smac_defense defenses[] = {
    {.name = "TestArmor", .defense = 1, .cost = 1, .preq_idx = SMAC_PREQ_NONE}
};
static smac_unit_proto units[] = {
    {.name = "TestBuilder", .chassis_name = "TestFrame", .weapon_name = "TestTool",
     .defense_name = "TestArmor", .plan = 8, .cost = 2, .preq_idx = SMAC_PREQ_NONE},
    {.name = "TestAgent", .chassis_name = "TestFrame", .weapon_name = "TestSensor",
     .defense_name = "TestArmor", .plan = 11, .cost = 2, .preq_idx = SMAC_PREQ_NONE},
    {.name = "TestGuard", .chassis_name = "TestFrame", .weapon_name = "TestWeapon",
     .defense_name = "TestArmor", .cost = 2, .preq_idx = SMAC_PREQ_NONE}
};
static smac_facility facilities[] = {
    {.name = "TestFacility", .cost = 20, .preq_idx = SMAC_PREQ_NONE,
     .free_tech_idx = SMAC_PREQ_NONE}
};
static smac_faction factions[] = {
    {.file_stem = "TEST1"}, {.file_stem = "TEST2"}, {.file_stem = "TEST3"},
    {.file_stem = "TEST4"}, {.file_stem = "TEST5"}
};
static smac_rules rules = {
    .rules = rows, .rule_count = COUNT(rows),
    .chassis = chassis, .chassis_count = COUNT(chassis),
    .reactors = reactors, .reactor_count = COUNT(reactors),
    .weapons = weapons, .weapon_count = COUNT(weapons),
    .defenses = defenses, .defense_count = COUNT(defenses),
    .units = units, .unit_count = COUNT(units),
    .facilities = facilities, .facility_count = COUNT(facilities),
    .factions = factions, .faction_count = COUNT(factions)
};

enum { WIDTH = 40, HEIGHT = 24, TILE_COUNT = WIDTH * HEIGHT / 2 };
typedef struct {
    smac_world world;
    smac_ui_state ui;
    smac_seats seats;
    int device[SMAC_INPUT_MAX_PLAYERS + 1];
    uint32_t base[SMAC_SIM_MAX_FACTIONS];
} fixture;

static void setup(fixture *f, uint8_t mask, int first_is_pad)
{
    static const smac_device_kind kinds[] = {
        SMAC_DEV_MOUSE_KB, SMAC_DEV_CONTROLLER, SMAC_DEV_TOUCH, SMAC_DEV_CONTROLLER
    };
    smac_map_tile tiles[TILE_COUNT];
    for (size_t i = 0; i < COUNT(tiles); ++i)
        tiles[i] = (smac_map_tile){{4u << 5, 0, 0, 1, 0, 0, 0x80, 0xff}};
    smac_map map = {.axis_x = WIDTH, .axis_y = HEIGHT,
                    .tiles = tiles, .tile_count = COUNT(tiles)};
    CHECK(smac_world_init_from_map(&f->world, &rules, &map, 704, mask) == 0);
    f->world.game_rules = 0;
    for (size_t i = 0; i < f->world.unit_count; ++i) {
        smac_sim_unit *u = &f->world.units[i];
        int16_t old_x = u->x, old_y = u->y;
        u->x = (int16_t)(4 + 6 * (u->faction_id - 1));
        u->y = 8;
        smac_sim_refresh_unit_tile_flag(&f->world, old_x, old_y);
        smac_sim_refresh_unit_tile_flag(&f->world, u->x, u->y);
    }
    smac_seats_init(&f->seats);
    for (uint8_t fac = 1; fac <= COUNT(factions); ++fac) {
        unsigned seat = f->world.factions[fac].hotseat_seat;
        if (!seat) continue;
        CHECK(seat <= COUNT(kinds));
        smac_device_kind kind = seat == 1 && first_is_pad ? SMAC_DEV_CONTROLLER : kinds[seat - 1];
        int32_t instance = kind == SMAC_DEV_MOUSE_KB ? SMAC_SEAT_MOUSE_INSTANCE :
                           kind == SMAC_DEV_TOUCH ? SMAC_SEAT_TOUCH_INSTANCE : (int32_t)(100 + seat);
        int dev = smac_seats_register(&f->seats, kind, "TestDevice", instance);
        CHECK(dev >= 0 && smac_seats_adopt(&f->seats, dev, seat) == 0);
        f->device[seat] = dev;
        CHECK(smac_sim_add_base(&f->world, fac, 4 + 6 * (fac - 1), 8,
                               "TestBase", 3, &f->base[fac]) == 0);
    }
    smac_ui_init(&f->ui, &f->world, &f->seats, 800, 600);
}

static void teardown(fixture *f)
{
    smac_ui_free(&f->ui);
    smac_world_free(&f->world);
}

static smac_input_event command(const fixture *f, int dev, smac_command cmd)
{
    const smac_device *d = smac_seats_device(&f->seats, dev);
    CHECK(d != NULL);
    return (smac_input_event){
        .cmd = cmd, .device = dev, .player = d->player,
        .epoch = f->seats.epoch, .instance = d->instance, .generation = d->generation,
        .x = 320, .y = 240, .dx = 23, .dy = -17, .zoom = 1.25f
    };
}

static void press(fixture *f, unsigned seat, smac_command cmd)
{
    smac_input_event ev = command(f, f->device[seat], cmd);
    CHECK(smac_ui_handle_event(&f->ui, &f->world, &f->seats, &ev) == 1);
}

/* Compare the whole UI (including cursors/camera/drafts), seat registry,
 * world header and canonical world digest, rather than just the screen. */
static void reject(fixture *f, const smac_input_event *ev)
{
    unsigned char ui[sizeof(f->ui)], world[sizeof(f->world)], seats[sizeof(f->seats)];
    uint64_t hash = smac_world_hash(&f->world);
    memcpy(ui, &f->ui, sizeof ui);
    memcpy(world, &f->world, sizeof world);
    memcpy(seats, &f->seats, sizeof seats);
    CHECK(smac_ui_handle_event(&f->ui, &f->world, &f->seats, ev) == 0);
    CHECK(memcmp(ui, &f->ui, sizeof ui) == 0);
    CHECK(memcmp(world, &f->world, sizeof world) == 0);
    CHECK(memcmp(seats, &f->seats, sizeof seats) == 0);
    CHECK(smac_world_hash(&f->world) == hash);
}

static void curtain(const fixture *f, smac_ui_screen screen, uint8_t pending)
{
    CHECK(f->ui.screen == screen && f->ui.pending_faction == pending);
    CHECK(f->ui.viewer_faction == 0 && f->seats.active_player == 0);
    CHECK(f->world.active_faction == pending);
    CHECK(f->world.active_seat_player == f->world.factions[pending].hotseat_seat);
}

static void confirm(fixture *f, uint8_t fac)
{
    unsigned seat = f->world.factions[fac].hotseat_seat;
    curtain(f, SMAC_UI_SCREEN_HANDOVER, fac);
    press(f, seat, SMAC_CMD_SELECT);
    CHECK(f->ui.screen == SMAC_UI_SCREEN_MAP && f->ui.viewer_faction == fac);
    CHECK(f->seats.active_player == seat && f->ui.pending_faction == 0);
}

static void inactive_noise(fixture *f, unsigned seat)
{
    /* Interleave every inactive device's commands in the same epoch. */
    for (int cmd = SMAC_CMD_CURSOR; cmd <= SMAC_CMD_ZOOM_OUT; ++cmd) {
        for (int dev = 0; dev < SMAC_INPUT_MAX_DEVICES; ++dev) {
            const smac_device *d = smac_seats_device(&f->seats, dev);
            if (!d || d->player == seat) continue;
            smac_input_event ev = command(f, dev, (smac_command)cmd);
            reject(f, &ev);
        }
    }
}

static void stale_noise(fixture *f, unsigned seat)
{
    int dev = f->device[seat];
    smac_input_event saved = command(f, dev, SMAC_CMD_SELECT);
    CHECK(smac_seats_adopt(&f->seats, dev, 0) == 0);
    CHECK(smac_seats_adopt(&f->seats, dev, seat) == 0);
    CHECK(f->seats.epoch == saved.epoch);
    CHECK(f->seats.dev[dev].instance == saved.instance);
    CHECK(f->seats.dev[dev].player == saved.player);
    CHECK(f->seats.dev[dev].generation != saved.generation);
    CHECK(smac_ui_sync_seats(&f->ui, &f->world, &f->seats) == 0);
    for (int cmd = SMAC_CMD_CURSOR; cmd <= SMAC_CMD_ZOOM_OUT; ++cmd) {
        smac_input_event ev = command(f, dev, (smac_command)cmd);
        /* Only the epoch differs, including when the same player returns. */
        ev.epoch = saved.epoch > 1 ? saved.epoch - 1 : saved.epoch + 1;
        reject(f, &ev);
        ev = command(f, dev, (smac_command)cmd);
        ev.instance += 900;
        reject(f, &ev);
        ev = saved;
        ev.cmd = (smac_command)cmd;
        reject(f, &ev);
    }
}

static void end_turn(fixture *f)
{
    /* Use the real map action bar for every input family. */
    unsigned seat = f->seats.active_player;
    CHECK(f->ui.screen == SMAC_UI_SCREEN_MAP && seat != 0);
    int dev = f->device[seat];
    if (f->seats.dev[dev].kind != SMAC_DEV_CONTROLLER) {
        smac_ui_layout lay;
        smac_ui_compute_layout_for_ui(&f->ui, 800, 600, &lay);
        smac_ui_rect r = lay.bar_buttons[SMAC_UI_BAR_END_TURN];
        CHECK(r.w > 0 && r.h > 0);
        smac_input_event ev = command(f, dev, SMAC_CMD_SELECT);
        ev.x = (float)(r.x + r.w / 2);
        ev.y = (float)(r.y + r.h / 2);
        if (f->seats.dev[dev].kind == SMAC_DEV_MOUSE_KB) {
            ev.cmd = SMAC_CMD_CURSOR;
            CHECK(smac_ui_handle_event(&f->ui, &f->world, &f->seats, &ev) == 0);
            ev.cmd = SMAC_CMD_SELECT;
        }
        CHECK(smac_ui_handle_event(&f->ui, &f->world, &f->seats, &ev) == 1);
        return;
    }
    press(f, seat, SMAC_CMD_CONTEXT);
    press(f, seat, SMAC_CMD_CURSOR_LEFT);
    press(f, seat, SMAC_CMD_CURSOR_LEFT);
    press(f, seat, SMAC_CMD_SELECT);
}

static size_t bases_of(const fixture *f, uint8_t fac)
{
    size_t n = 0;
    for (size_t i = 0; i < f->world.base_count; ++i)
        if (f->world.bases[i].alive && f->world.bases[i].faction_id == fac) ++n;
    return n;
}

static void test_mixed_ai_and_handover(void)
{
    fixture f = {0};
    setup(&f, 0x2a, 0); /* Humans 1/3/5, AI 2/4. */
    CHECK(smac_ui_count_humans(&f.world) == 3);
    CHECK(!f.world.factions[2].is_human && !f.world.factions[4].is_human);
    CHECK(bases_of(&f, 2) == 0 && bases_of(&f, 4) == 0);
    uint32_t turn = f.world.turn;
    confirm(&f, 1);
    /* Stop directly on AI 2, then exercise the named AI orchestration API. */
    CHECK(smac_world_end_turn(&f.world) == 0 && f.world.active_faction == 2);
    CHECK(smac_ui_advance_ai_and_handover(&f.ui, &f.world, &f.seats) == 0);
    CHECK(bases_of(&f, 2) > 0 && f.world.factions[2].bases_founded > 0);
    curtain(&f, SMAC_UI_SCREEN_HANDOVER, 3);
    inactive_noise(&f, 2);
    confirm(&f, 3);
    end_turn(&f);
    CHECK(bases_of(&f, 4) > 0 && f.world.factions[4].bases_founded > 0);
    curtain(&f, SMAC_UI_SCREEN_HANDOVER, 5);
    inactive_noise(&f, 3);
    confirm(&f, 5);
    end_turn(&f);
    CHECK(f.world.turn == turn + 1);
    confirm(&f, 1);
    /* A second complete round proves continued AI/human cursor progress. */
    end_turn(&f);
    confirm(&f, 3);
    end_turn(&f);
    confirm(&f, 5);
    end_turn(&f);
    CHECK(f.world.turn == turn + 2);
    confirm(&f, 1);
    teardown(&f);
}

static void test_noise_across_epochs(void)
{
    fixture f = {0};
    setup(&f, 0x1e, 0); /* Four humans: mouse, pad, touch, second pad. */
    smac_input_event previous[4];
    for (unsigned seat = 1; seat <= 4; ++seat)
        previous[seat - 1] = command(&f, f.device[seat], SMAC_CMD_SELECT);
    for (unsigned step = 0; step < 8; ++step) {
        uint8_t fac = (uint8_t)(1 + step % 4);
        unsigned seat = f.world.factions[fac].hotseat_seat;
        curtain(&f, SMAC_UI_SCREEN_HANDOVER, fac);
        inactive_noise(&f, seat);
        stale_noise(&f, seat);
        if (step >= 4) reject(&f, &previous[seat - 1]);
        confirm(&f, fac);
        inactive_noise(&f, seat);
        stale_noise(&f, seat);
        reject(&f, &previous[seat - 1]);
        previous[seat - 1] = command(&f, f.device[seat], SMAC_CMD_SELECT);
        /* Recycle the active slot: retain the old physical instance's event.
         * Refresh only its generation to isolate the instance check. */
        int dev = f.device[seat];
        smac_input_event old = command(&f, dev, SMAC_CMD_MENU);
        smac_device d = f.seats.dev[dev];
        CHECK(smac_seats_unregister(&f.seats, dev) == 0);
        CHECK(smac_seats_register(&f.seats, d.kind, "TestReplacement", d.instance + 1000) == dev);
        CHECK(smac_seats_adopt(&f.seats, dev, seat) == 0);
        CHECK(smac_ui_sync_seats(&f.ui, &f.world, &f.seats) == 0);
        reject(&f, &old);
        old.generation = f.seats.dev[dev].generation;
        reject(&f, &old);
        end_turn(&f);
    }
    confirm(&f, 1);
    teardown(&f);
}

static void test_disconnect_and_reconnect(void)
{
    fixture f = {0};
    setup(&f, 0x2a, 1);
    confirm(&f, 1);
    smac_ui_open_base_screen(&f.ui, f.base[1]);
    for (unsigned pass = 0; pass < 2; ++pass) {
        smac_ui_screen screen = pass == 0 ? SMAC_UI_SCREEN_BASE : SMAC_UI_SCREEN_MENU;
        CHECK(f.ui.screen == screen);
        smac_ui_state before = f.ui;
        uint64_t hash = smac_world_hash(&f.world);
        int dev = f.device[1];
        smac_input_event old = command(&f, dev, SMAC_CMD_SELECT);
        CHECK(smac_seats_unregister(&f.seats, dev) == 0);
        CHECK(!smac_seats_has_player_device(&f.seats, 1));
        CHECK(smac_ui_sync_seats(&f.ui, &f.world, &f.seats) == 1);
        curtain(&f, SMAC_UI_SCREEN_RECONNECT, 1);
        CHECK(f.ui.reconnect_return_screen == screen);
        reject(&f, &old);
        inactive_noise(&f, 1);
        CHECK(smac_seats_register(&f.seats, SMAC_DEV_CONTROLLER, "TestReconnect", 500 + (int32_t)pass) == dev);
        CHECK(smac_seats_adopt(&f.seats, dev, 1) == 0);
        CHECK(smac_ui_sync_seats(&f.ui, &f.world, &f.seats) == 0);
        stale_noise(&f, 1);
        smac_input_event menu = command(&f, dev, SMAC_CMD_MENU);
        reject(&f, &menu);
        press(&f, 1, SMAC_CMD_SELECT);
        CHECK(f.ui.screen == screen && f.ui.viewer_faction == 1 && f.seats.active_player == 1);
        CHECK(f.ui.reconnect_return_screen == screen && f.ui.open_base_id == before.open_base_id);
        CHECK(f.ui.selected_unit_id == before.selected_unit_id && f.ui.menu_cursor == before.menu_cursor);
        CHECK(f.ui.cursor_x == before.cursor_x && f.ui.cursor_y == before.cursor_y);
        CHECK(memcmp(&f.ui.cam, &before.cam, sizeof before.cam) == 0);
        CHECK(smac_world_hash(&f.world) == hash);
        press(&f, 1, SMAC_CMD_CANCEL);
        CHECK(f.ui.screen == SMAC_UI_SCREEN_MAP);
        if (pass == 0) press(&f, 1, SMAC_CMD_MENU);
    }
    /* Disconnect the incoming player's sole pad while the curtain is up. */
    end_turn(&f);
    curtain(&f, SMAC_UI_SCREEN_HANDOVER, 3);
    int dev = f.device[2];
    smac_input_event old = command(&f, dev, SMAC_CMD_SELECT);
    CHECK(smac_seats_unregister(&f.seats, dev) == 0);
    CHECK(smac_ui_sync_seats(&f.ui, &f.world, &f.seats) == 0);
    curtain(&f, SMAC_UI_SCREEN_HANDOVER, 3);
    reject(&f, &old);
    inactive_noise(&f, 2);
    CHECK(smac_seats_register(&f.seats, SMAC_DEV_CONTROLLER, "TestHandoverPad", 700) == dev);
    CHECK(smac_seats_adopt(&f.seats, dev, 2) == 0);
    CHECK(smac_ui_sync_seats(&f.ui, &f.world, &f.seats) == 0);
    reject(&f, &old);
    confirm(&f, 3);
    /* Disconnect just after confirmation, on the new handover epoch. */
    CHECK(smac_seats_unregister(&f.seats, dev) == 0);
    CHECK(smac_ui_sync_seats(&f.ui, &f.world, &f.seats) == 1);
    curtain(&f, SMAC_UI_SCREEN_RECONNECT, 3);
    CHECK(f.ui.reconnect_return_screen == SMAC_UI_SCREEN_MAP);
    inactive_noise(&f, 2);
    CHECK(smac_seats_register(&f.seats, SMAC_DEV_CONTROLLER, "TestFinalPad", 701) == dev);
    CHECK(smac_seats_adopt(&f.seats, dev, 2) == 0);
    press(&f, 2, SMAC_CMD_SELECT);
    CHECK(f.ui.screen == SMAC_UI_SCREEN_MAP && f.ui.viewer_faction == 3);
    CHECK(f.seats.active_player == 2);
    end_turn(&f);
    confirm(&f, 5);
    end_turn(&f);
    confirm(&f, 1);
    teardown(&f);
}

static void test_elimination_and_liberation(void)
{
    fixture f = {0};
    setup(&f, 0x2a, 0);
    confirm(&f, 1);
    uint8_t seat = f.world.factions[1].hotseat_seat;
    uint32_t turn = f.world.turn;
    CHECK(smac_editor_eliminate_faction(&f.world, 1, 4) == 0);
    CHECK(f.world.factions[1].active && f.world.factions[1].is_human);
    CHECK(f.world.factions[1].eliminated && f.world.factions[1].captured_by == 4);
    CHECK(f.world.factions[1].hotseat_seat == seat);
    CHECK(smac_ui_advance_ai_and_handover(&f.ui, &f.world, &f.seats) == 0);
    confirm(&f, 3);
    end_turn(&f);
    confirm(&f, 5);
    end_turn(&f);
    CHECK(f.world.turn == turn + 1); /* Eliminated human is skipped at wrap. */
    confirm(&f, 3);
    CHECK(bases_of(&f, 4) > 0);
    end_turn(&f);
    confirm(&f, 5);
    /* Captor's facility zero is the mission's HQ prerequisite. */
    uint32_t target = 0;
    int32_t tx = 0, ty = 0;
    for (size_t i = 0; i < f.world.base_count; ++i) {
        const smac_sim_base *b = &f.world.bases[i];
        if (b->alive && b->faction_id == 4) { target = b->id; tx = b->x; ty = b->y; break; }
    }
    CHECK(target != 0 && smac_editor_set_base_facility(&f.world, target, 0, 1) == 0);
    smac_probe_order order = {.mission = SMAC_PROBE_FREE_LEADER,
        .target_x = tx, .target_y = ty, .target_faction = 1,
        .target_tech = -1, .target_facility = -1};
    smac_probe_result result = {0};
    /* Find a deterministic successful RNG seed without mutating the world;
     * the mission still performs its real validation, RNG and spawn path. */
    smac_rng seeded = {0};
    for (uint64_t seed = 1; seed <= 100; ++seed) {
        smac_rng_seed(&seeded, seed);
        smac_rng trial = seeded;
        if (smac_rng_below(&trial, 100) < 10) break;
        CHECK(seed < 100);
    }
    uint32_t agent;
    CHECK(smac_editor_spawn_unit(&f.world, 5, 1, tx - 2, ty, 6, &agent) == 0);
    f.world.rng = seeded;
    uint32_t revived_id = f.world.next_unit_id;
    CHECK(smac_world_can_probe(&f.world, agent, &order));
    CHECK(smac_world_probe_action(&f.world, agent, &order, &result) == 0);
    CHECK(result.executed && result.succeeded && result.liberated_faction == 1);
    size_t revived_index;
    CHECK(smac_sim_find_unit_index(&f.world, revived_id, &revived_index) == 0);
    const smac_sim_unit *revived = &f.world.units[revived_index];
    CHECK(revived->alive && revived->faction_id == 1 && f.world.protos[revived->proto_id].plan == 8);
    CHECK(f.world.factions[1].active && f.world.factions[1].is_human);
    CHECK(!f.world.factions[1].eliminated && !f.world.factions[1].captured_by);
    CHECK(f.world.factions[1].hotseat_seat == seat);
    CHECK(f.world.active_faction == 5 && f.seats.active_player == 3);
    turn = f.world.turn;
    end_turn(&f);
    CHECK(f.world.turn == turn + 1);
    curtain(&f, SMAC_UI_SCREEN_HANDOVER, 1);
    inactive_noise(&f, seat);
    confirm(&f, 1);
    CHECK(f.ui.selected_unit_id == revived_id && f.world.active_seat_player == seat);
    /* The restored human can finish a turn and returns again next round. */
    end_turn(&f);
    confirm(&f, 3);
    end_turn(&f);
    confirm(&f, 5);
    end_turn(&f);
    confirm(&f, 1);
    CHECK(f.world.turn == turn + 2);
    teardown(&f);
}

int main(void)
{
    test_mixed_ai_and_handover();
    test_noise_across_epochs();
    test_disconnect_and_reconnect();
    test_elimination_and_liberation();
    puts("hotseat_flows: ok");
    return EXIT_SUCCESS;
}
