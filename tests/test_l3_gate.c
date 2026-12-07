/* SPDX-License-Identifier: GPL-3.0-or-later */
#define _POSIX_C_SOURCE 200809L
#include "core/replay.h"
#include "sim/internal.h"
#include "ui/internal.h"
#include "ui/session.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#define CHECK(e) do { if (!(e)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #e); exit(1); } } while (0)
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define NONE SMAC_PREQ_NONE
static char g_tmp_dir[192];
static char g_tmp_save[256];

static void cleanup_tmp(void) {
    if (g_tmp_save[0]) { (void)remove(g_tmp_save); g_tmp_save[0] = '\0'; }
    if (g_tmp_dir[0]) { (void)rmdir(g_tmp_dir); g_tmp_dir[0] = '\0'; }
}

static void setup_temp_save(smac_ui_state *ui) {
    const char *tmpdir = getenv("TMPDIR");
    char dir[sizeof g_tmp_dir] = {0};
    int len = snprintf(dir, sizeof dir, "%s/smac_l3_gate_XXXXXX",
                       tmpdir && *tmpdir ? tmpdir : "/tmp");
    CHECK(len > 0 && (size_t)len < sizeof dir);
    CHECK(mkdtemp(dir) == dir);
    memcpy(g_tmp_dir, dir, sizeof g_tmp_dir);
    len = snprintf(g_tmp_save, sizeof g_tmp_save, "%s/save.smac", g_tmp_dir);
    CHECK(len > 0 && (size_t)len < sizeof g_tmp_save);
    CHECK(smac_ui_set_save_path(ui, g_tmp_save) == 0);
}

static void teardown_temp_save(void) {
    CHECK(remove(g_tmp_save) == 0 && rmdir(g_tmp_dir) == 0);
    g_tmp_save[0] = g_tmp_dir[0] = '\0';
}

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
static smac_reactor reactors[] = {{"Fission",.power=1,.preq_idx=NONE}};
static smac_weapon weapons[] = {
    {"Tool",.mode=8,.cost=1,.preq_idx=NONE}, {"Hand",.offense=1,.cost=1,.preq_idx=NONE},
    {"Form",.mode=9,.cost=1,.preq_idx=NONE}, {"Probe",.mode=11,.cost=1,.preq_idx=NONE},
};
static smac_defense defenses[] = {{"Bare",.defense=1,.cost=1,.preq_idx=NONE}};
static smac_ability abilities[] = {{"Deep Radar",.cost=1,.preq_idx=NONE,.flags=9}};
static smac_unit_proto units[4] = {
    {"Colony","Foot","Tool","Bare",.plan=8,.cost=4,.preq_idx=NONE}, {"Scout","Foot","Hand","Bare",.cost=2,.preq_idx=NONE},
    {"Former","Foot","Form","Bare",.plan=9,.cost=2,.preq_idx=NONE}, {"Probe","Foot","Probe","Bare",.plan=11,.cost=3,.preq_idx=NONE}};
static smac_facility facilities[55] = {
    [0]={"Headquarters",5,.preq_idx=NONE}, [1]={"Recycling Tanks",4,.preq_idx=NONE},
    [2]={"Recreation Commons",4,.preq_idx=NONE}, [23]={"Hab Complex",8,.preq_idx=NONE}, [24]={"Habitation Dome",16,.preq_idx=NONE},
};
static smac_tech techs[6] = {
    {"T0","T0",.preq1_idx=NONE,.preq2_idx=NONE,.flags=0x001}, {"T1","T1",.preq1_idx=0,.preq2_idx=NONE},
    {"T2","T2",.preq1_idx=0,.preq2_idx=NONE,.flags=0x008}, {"T3","T3",.preq1_idx=NONE,.preq2_idx=NONE,.flags=0x040},
    {"T4","T4",.preq1_idx=NONE,.preq2_idx=NONE,.flags=0x080}, {"T5","T5",.preq1_idx=NONE,.preq2_idx=NONE,.flags=0x100},
};
static smac_faction factions[7] = {
    {"FAC1","FAC1","FAC1",.mods={{"FUNGNUTRIENT","1"},{"TECH","1"}},.mod_count=2},
    {"FAC2","FAC2","FAC2",.mods={{"POPULATION","2"},{"HURRY","80"}},.mod_count=2},
    {"FAC3","FAC3","FAC3",.mods={{"FANATIC","1"},{"MORALE","1"}},.mod_count=2},
    {"FAC4","FAC4","FAC4",.mods={{"SHARETECH","1"}},.mod_count=1},
    {"FAC5","FAC5","FAC5",.mods={{"ECONOMY","1"}},.mod_count=1},
    {"FAC6","FAC6","FAC6",.mods={{"NODRONE","1"}},.mod_count=1},
    {"FAC7","FAC7","FAC7",.mods={{"PLANET","1"}},.mod_count=1},
};
_Static_assert(SMAC_SIM_MAX_FACTIONS == 8, "world.factions holds slots 0..7");
static smac_socio_model socio_models[16];
static smac_citizen citizens[2] = {{"Worker",.preq_idx=NONE,.obsolete_idx=NONE}, {"Doctor",.preq_idx=NONE,.obsolete_idx=NONE,.is_specialist=1,.psych=2}};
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
    for (size_t i = 0; i < rules.facility_count; ++i)
        if (!facilities[i].name[0]) facilities[i].preq_idx = SMAC_PREQ_DISABLE;
    for (size_t i = 0; i < rules.socio_model_count; ++i)
        socio_models[i] = (smac_socio_model) {.category_idx=i / 4,.slot_idx=i % 4,.preq_idx=NONE};
}
typedef struct { smac_world world; smac_ui_state ui; smac_seats seats; int device; } gate_fix;
static struct smac_replay gate_replay;
static inline int ev_send(gate_fix *f, int dev, smac_command cmd, int x, int y) {
    const smac_device *device = smac_seats_device(&f->seats, dev);
    CHECK(device);
    smac_input_event ev = {.cmd=cmd,.device=dev,.x=x,.y=y,.player=device->player};
    return smac_ui_handle_event(&f->ui, &f->world, &f->seats, &ev);
}
#define PRESS(cmd) CHECK(ev_send(f, f->device, (cmd), 0, 0) == 1)
static inline void click(gate_fix *f, smac_ui_rect rect) {
    int x = rect.x + rect.w / 2, y = rect.y + rect.h / 2;
    CHECK(rect.w > 0 && rect.h > 0);
    const smac_device *d = smac_seats_device(&f->seats, f->device);
    CHECK(d);
    if (d->kind == SMAC_DEV_MOUSE_KB)
        CHECK(ev_send(f, f->device, SMAC_CMD_CURSOR, x, y) == 0);
    CHECK(ev_send(f, f->device, SMAC_CMD_SELECT, x, y) == 1);
}
static inline void pad_menu_select(gate_fix *f, unsigned item) {
    CHECK(item < SMAC_UI_MENU_COUNT);
    for (unsigned i = 0; i <= SMAC_UI_MENU_COUNT &&
         (f->ui.cursor_from_pointer || f->ui.menu_cursor != item); ++i)
        PRESS(SMAC_CMD_CURSOR_DOWN);
    CHECK(!f->ui.cursor_from_pointer && f->ui.menu_cursor == item);
    PRESS(SMAC_CMD_SELECT);
}
static inline void open_menu_item(gate_fix *f, unsigned item, int pad) {
    smac_ui_layout lay;
    CHECK(item < SMAC_UI_MENU_COUNT);
    PRESS(SMAC_CMD_MENU);
    if (pad) pad_menu_select(f, item); else {
        smac_ui_compute_layout_for_ui(&f->ui, f->ui.viewport_w, f->ui.viewport_h, &lay);
        click(f, lay.menu_items[item]);
    }
}
static inline void render_views(gate_fix *f, smac_ui_screen screen) {
    static uint32_t fb[800 * 600];
    smac_iso_assets assets = {0};
    CHECK(f->ui.screen == screen);
    CHECK(smac_ui_render(&f->ui, &f->world, &assets, fb, 800, 600) == 0);
    CHECK(smac_ui_render(&f->ui, &f->world, &assets, fb, 320, 240) == 0);
}
static inline void mix_hash(uint8_t tag, uint64_t h) { smac_replay_mix_u64(&gate_replay, tag, h); }

static void init_gate_world(gate_fix *f, smac_device_kind kind, unsigned faction,
                            const smac_world_gen_opts *opts, uint64_t seed) {
    CHECK(smac_world_init_generated(&f->world, &rules, opts, seed, 1u << faction) == 0);
    /* Match the requested player number to the faction ID in both runs. */
    f->world.factions[faction].hotseat_seat = faction;
    smac_seats_init(&f->seats);
    f->device = smac_seats_register(&f->seats, kind, "Gate", 0);
    CHECK(f->device >= 0 && smac_seats_adopt(&f->seats, f->device, faction) == 0);
    smac_ui_init(&f->ui, &f->world, &f->seats, 800, 600);
}

static void test_l3_e2e_run_a_per_input_mode(void) {
    const smac_world_gen_opts opts = {
        .world_size_idx=0, .ocean_level=1, .erosion_level=1, .cloud_cover=1,
        .native_life=1, .difficulty=2, .game_rules=SMAC_RULE_DEFAULT_VICTORY,
    };
    const struct { unsigned item; smac_ui_screen screen; } views[] = {
        {SMAC_UI_MENU_SOCIO, SMAC_UI_SCREEN_SOCIO}, {SMAC_UI_MENU_WORKSHOP, SMAC_UI_SCREEN_WORKSHOP},
        {SMAC_UI_MENU_RESEARCH, SMAC_UI_SCREEN_RESEARCH}, {SMAC_UI_MENU_DATALINKS, SMAC_UI_SCREEN_DATALINKS},
        {SMAC_UI_MENU_REPORTS, SMAC_UI_SCREEN_REPORTS},
    };
    uint64_t expected[3] = {0};
    for (smac_device_kind kind = SMAC_DEV_MOUSE_KB; kind <= SMAC_DEV_TOUCH; ++kind) {
        gate_fix fixture = {0}, *f = &fixture;
        smac_ui_layout lay;
        int pad = kind == SMAC_DEV_CONTROLLER;
        init_gate_world(f, kind, 1, &opts, 0xA101ULL);
        setup_temp_save(&f->ui);
        smac_ui_compute_layout_for_ui(&f->ui, 800, 600, &lay);
        render_views(f, SMAC_UI_SCREEN_MAP);
        if (pad) {
            PRESS(SMAC_CMD_CONTEXT); PRESS(SMAC_CMD_CURSOR_RIGHT); PRESS(SMAC_CMD_SELECT);
            PRESS(SMAC_CMD_CURSOR_RIGHT); PRESS(SMAC_CMD_SELECT);
        } else {
            click(f, lay.bar_buttons[SMAC_UI_BAR_FOUND_BASE]);
            click(f, lay.bar_buttons[SMAC_UI_BAR_OPEN_BASE]);
        }
        CHECK(f->world.base_count == 1);
        render_views(f, SMAC_UI_SCREEN_BASE);
        unsigned slot = 1;
        uint32_t worked = f->world.bases[0].worked_mask;
        while (slot < SMAC_SIM_BASE_RADIUS_TILES && !(worked & (1u << slot))) ++slot;
        CHECK(slot < SMAC_SIM_BASE_RADIUS_TILES);
        if (pad) {
            for (unsigned i = 1; i < slot; ++i) PRESS(SMAC_CMD_CURSOR_RIGHT);
            PRESS(SMAC_CMD_SELECT); PRESS(SMAC_CMD_CONTEXT);
            PRESS(SMAC_CMD_CURSOR_DOWN); PRESS(SMAC_CMD_CURSOR_DOWN);
            PRESS(SMAC_CMD_SELECT); PRESS(SMAC_CMD_CANCEL);
        } else {
            click(f, lay.base_slots[slot]); click(f, lay.base_prod_rows[2]); click(f, lay.base_close_btn);
        }
        CHECK(f->world.bases[0].worked_mask == (worked ^ (1u << slot)));
        uint64_t h0 = smac_world_hash(&f->world);
        for (size_t i = 0; i < COUNT(views); ++i) {
            open_menu_item(f, views[i].item, pad);
            render_views(f, views[i].screen);
            PRESS(SMAC_CMD_CANCEL);
        }
        uint32_t saved_turn = f->world.turn;
        open_menu_item(f, SMAC_UI_MENU_SAVE, pad);
        if (pad) open_menu_item(f, SMAC_UI_MENU_END_TURN, 1);
        else click(f, lay.bar_buttons[SMAC_UI_BAR_END_TURN]);
        CHECK(smac_world_hash(&f->world) != h0);
        open_menu_item(f, SMAC_UI_MENU_LOAD, pad);
        CHECK(f->world.turn == saved_turn && smac_world_hash(&f->world) == h0);
        int32_t cm_cost = smac_world_corner_market_cost(&f->world, 1);
        CHECK(cm_cost > 0);
        f->world.factions[1].energy_credits = cm_cost + 500;
        open_menu_item(f, SMAC_UI_MENU_CORNER_MARKET, pad);
        CHECK(f->world.corner_market_faction == 1);
        for (unsigned i = 0; i < 25 && f->ui.screen != SMAC_UI_SCREEN_ENDING; ++i) {
            if (pad) open_menu_item(f, SMAC_UI_MENU_END_TURN, 1);
            else click(f, lay.bar_buttons[SMAC_UI_BAR_END_TURN]);
        }
        CHECK(f->world.victory_type == SMAC_VICTORY_ECONOMIC);
        uint64_t h1 = smac_world_hash(&f->world);
        render_views(f, SMAC_UI_SCREEN_ENDING);
        if (pad) PRESS(SMAC_CMD_SELECT); else click(f, lay.ending_continue_btn);
        CHECK(f->world.game_continued == 1);
        uint64_t h2 = smac_world_hash(&f->world);
        uint64_t hashes[] = {h0, h1, h2};
        for (size_t i = 0; i < COUNT(hashes); ++i) {
            if (kind == SMAC_DEV_MOUSE_KB) mix_hash((uint8_t)(i + 1), expected[i] = hashes[i]);
            else CHECK(hashes[i] == expected[i]);
        }
        teardown_temp_save();
        smac_ui_free(&f->ui);
        smac_world_free(&f->world);
    }
}

static void test_l3_e2e_run_b_per_input_mode(void) {
    const smac_world_gen_opts opts = {
        .world_size_idx=0, .ocean_level=1, .erosion_level=1, .cloud_cover=1,
        .native_life=1, .difficulty=4, .game_rules=SMAC_RULE_DEFAULT_VICTORY | SMAC_RULE_RANDOM_EVENTS,
    };
    const struct { unsigned item; smac_ui_screen screen; } views[] = {
        {SMAC_UI_MENU_ORDERS, SMAC_UI_SCREEN_ORDERS}, {SMAC_UI_MENU_DIPLO, SMAC_UI_SCREEN_DIPLO},
        {SMAC_UI_MENU_COUNCIL, SMAC_UI_SCREEN_COUNCIL}, {SMAC_UI_MENU_PREFS, SMAC_UI_SCREEN_PREFS},
        {SMAC_UI_MENU_FILES, SMAC_UI_SCREEN_FILES},
    };
    uint64_t expected[2] = {0};
    for (smac_device_kind kind = SMAC_DEV_MOUSE_KB; kind <= SMAC_DEV_TOUCH; ++kind) {
        gate_fix fixture = {0}, *f = &fixture;
        smac_ui_layout lay;
        int pad = kind == SMAC_DEV_CONTROLLER;
        init_gate_world(f, kind, 2, &opts, 0xB202ULL);
        setup_temp_save(&f->ui);
        CHECK(smac_ui_advance_ai_and_handover(&f->ui, &f->world, &f->seats) == 0);
        CHECK(f->world.active_faction == 2 && f->ui.screen == SMAC_UI_SCREEN_MAP && f->ui.selected_unit_id != 0);
        smac_ui_compute_layout_for_ui(&f->ui, 800, 600, &lay);
        for (size_t i = 0; i < COUNT(views); ++i) {
            open_menu_item(f, views[i].item, pad);
            render_views(f, views[i].screen);
            PRESS(SMAC_CMD_CANCEL);
        }
        uint64_t h_save = smac_world_hash(&f->world);
        uint32_t saved_turn = f->world.turn;
        open_menu_item(f, SMAC_UI_MENU_SAVE, pad);
        for (unsigned i = 0; i < 2; ++i) open_menu_item(f, SMAC_UI_MENU_END_TURN, pad);
        CHECK(f->world.turn == saved_turn + 2);
        open_menu_item(f, SMAC_UI_MENU_LOAD, pad);
        CHECK(f->world.turn == saved_turn && smac_world_hash(&f->world) == h_save);
        open_menu_item(f, SMAC_UI_MENU_RETIRE, pad);
        if (pad) PRESS(SMAC_CMD_SELECT); else click(f, lay.menu_items[SMAC_UI_MENU_RETIRE]);
        CHECK(f->world.victory_type == SMAC_VICTORY_RETIREMENT);
        render_views(f, SMAC_UI_SCREEN_ENDING);
        PRESS(SMAC_CMD_CANCEL);
        CHECK(f->ui.quit_requested == 1);
        uint64_t hashes[] = {h_save, smac_world_hash(&f->world)};
        for (size_t i = 0; i < COUNT(hashes); ++i) {
            if (kind == SMAC_DEV_MOUSE_KB) mix_hash((uint8_t)(i + 4), expected[i] = hashes[i]);
            else CHECK(hashes[i] == expected[i]);
        }
        teardown_temp_save();
        smac_ui_free(&f->ui);
        smac_world_free(&f->world);
    }
}

static void find_clear_land(const smac_world *w, int32_t *ox, int32_t *oy) {
    for (int32_t y = 2; y + 2 < (int32_t)w->axis_y; ++y)
        for (int32_t x = y & 1; x < (int32_t)w->axis_x; x += 2) {
            const smac_sim_tile *t = smac_world_tile_at_const(w, x, y);
            CHECK(t);
            uint32_t id;
            if (t->altitude_level > SMAC_MAP_SEA_LEVEL_MAX && t->owner <= 0 &&
                !(t->items & (SMAC_ITEM_BASE | SMAC_ITEM_UNIT | SMAC_ITEM_FUNGUS |
                              SMAC_ITEM_MONOLITH | SMAC_ITEM_BOREHOLE)) &&
                smac_world_find_unit_at(w, x, y, 0, &id) && smac_world_find_base_at(w, x, y, &id)) {
                *ox = x; *oy = y; return;
            }
        }
    CHECK(0);
}

static void step_to_faction(smac_world *w, uint8_t fac) {
    for (unsigned i = 0; i < SMAC_SIM_MAX_FACTIONS && w->active_faction != fac; ++i)
        CHECK(!smac_world_end_turn(w));
    CHECK(w->active_faction == fac);
}

static void advance_rounds(smac_world *w, unsigned rounds) {
    uint32_t target = w->turn + rounds;
    for (unsigned i = 0; i < rounds * SMAC_SIM_MAX_FACTIONS && w->turn < target; ++i)
        CHECK(!smac_world_end_turn(w));
    CHECK(w->turn == target);
}

static void test_l3_rare_sunspots_eco_and_mods(void) {
    smac_world w = {0}, loaded = {0}, w2 = {0};
    smac_world_gen_opts opts = {.world_size_idx=0, .difficulty=2,
        .game_rules=SMAC_RULE_DEFAULT_VICTORY | SMAC_RULE_RANDOM_EVENTS};
    CHECK(!smac_world_init_generated(&w, &rules, &opts, 0xC303ULL, 0));
    w.sunspot_turns = 2;
    for (uint8_t fac = 2; fac < SMAC_SIM_MAX_FACTIONS; ++fac)
        w.factions[1].diplo_flags[fac] = w.factions[fac].diplo_flags[1] = SMAC_DIPLO_COMMLINK;
    smac_diplo_offer offer = {.kind=SMAC_OFFER_TREATY, .from_faction=1, .to_faction=2, .give_tech=-1, .want_tech=-1};
    CHECK(smac_world_propose_diplomacy(&w, &offer, NULL, NULL) < 0);
    CHECK(!smac_world_can_convene_council(&w, 1, SMAC_PROPOSAL_ELECT_GOVERNOR));
    uint8_t *buf = NULL; size_t len = 0;
    CHECK(!smac_world_save_native(&w, &buf, &len) && len > SMAC_SIM_NATIVE_MAGIC_LEN && buf[SMAC_SIM_NATIVE_MAGIC_LEN] == 10);
    CHECK(!smac_world_load_native(buf, len, &rules, &loaded) && smac_world_hash(&w) == smac_world_hash(&loaded));
    advance_rounds(&loaded, 2);
    CHECK(!loaded.sunspot_turns && smac_world_can_convene_council(&loaded, 1, SMAC_PROPOSAL_ELECT_GOVERNOR));
    CHECK(!smac_world_propose_diplomacy(&loaded, &offer, NULL, NULL));
    mix_hash(6, smac_world_hash(&loaded)); smac_world_free(&loaded); free(buf);

    int32_t x = 0, y = 0, dx = 0, dy = 0;
    find_clear_land(&w, &x, &y);
    CHECK(!smac_sim_add_base(&w, 1, x, y, "Eco", 5, NULL));
    for (uint8_t slot = 1; slot <= 4; ++slot) {
        CHECK(!smac_world_base_radius_offset(slot, &dx, &dy));
        smac_sim_tile *t = smac_world_tile_at(&w, x + dx, y + dy);
        CHECK(t);
        t->items |= SMAC_ITEM_BOREHOLE;
    }
    w.bases[0].worked_mask = 1u | 0x1Eu; w.native_life_bias = 1;
    w.turn = 59; w.year = 2159; smac_sim_recalc_base(&w, 0);
    int32_t eco = w.bases[0].eco_damage; CHECK(eco > 0);
    w.turn = 60; w.year = 2160; smac_sim_recalc_base(&w, 0); CHECK(w.bases[0].eco_damage == 2 * eco);
    w.turn = 80; w.year = 2180; smac_sim_recalc_base(&w, 0); CHECK(w.bases[0].eco_damage == eco);

    find_clear_land(&w, &x, &y);
    smac_sim_tile *t = smac_world_tile_at(&w, x, y);
    CHECK(t);
    uint32_t saved_items = t->items;
    t->items = SMAC_ITEM_FUNGUS;
    smac_tile_yield yield;
    CHECK(!smac_world_tile_yield(&w, x, y, 1, &yield) && yield.nutrients == 1);
    CHECK(!smac_world_tile_yield(&w, x, y, 2, &yield) && yield.nutrients == 0);
    smac_sim_grant_tech(&w, 1, 5);
    smac_sim_grant_tech(&w, 2, 5);
    CHECK(!smac_world_tile_yield(&w, x, y, 1, &yield) && yield.nutrients == 2);
    CHECK(!smac_world_tile_yield(&w, x, y, 2, &yield) && yield.nutrients == 1);
    t->items = saved_items;

    int32_t costs[2] = {0};
    for (uint8_t fac = 2; fac <= 5; fac += 3) {
        uint32_t id; size_t idx = w.base_count;
        size_t ci = (fac == 2) ? 0u : 1u;
        find_clear_land(&w, &x, &y); CHECK(!smac_sim_add_base(&w, fac, x, y, "Hab", 1, &id));
        smac_sim_base *b = &w.bases[idx];
        b->prod_is_facility = 1; b->prod_id = 23; b->minerals_stored = 0;
        step_to_faction(&w, fac); CHECK(!smac_world_hurry_cost(&w, id, &costs[ci]));
        b->pop_size = 5; b->nutrients_stored = 1000;
        w.factions[fac].alloc_econ = 0;
        w.factions[fac].alloc_labs = 0;
        w.factions[fac].alloc_psych = 100;
        b->facilities_mask[0] |= UINT64_C(1) << 22;
        CHECK(!smac_world_end_turn(&w) && b->pop_size == (fac == 2 ? 5 : 7));
    }
    CHECK(costs[0] > 0 && costs[1] > 0 && costs[0] * 5 == costs[1] * 4);

    find_clear_land(&w, &x, &y); CHECK(!smac_sim_add_base(&w, 3, x, y, "Labs", 2, NULL));
    CHECK(!smac_world_base_radius_offset(1, &dx, &dy));
    t = smac_world_tile_at(&w, x + dx, y + dy);
    CHECK(t);
    t->items |= SMAC_ITEM_BOREHOLE;
    CHECK(w.base_count == 4);
    w.bases[3].worked_mask = 3;
    w.bases[3].facilities_mask[0] |= UINT64_C(1) << 2;
    smac_sim_faction *f3 = &w.factions[3];
    f3->alloc_econ = f3->alloc_psych = 0; f3->alloc_labs = 100;
    smac_sim_recalc_base(&w, 3); CHECK(w.bases[3].labs_out > 0);
    step_to_faction(&w, 3); w.year = 2105;
    CHECK(!smac_world_end_turn(&w) && f3->research_accum == 0);
    step_to_faction(&w, 3); w.year = 2110;
    CHECK(!smac_world_end_turn(&w) && f3->research_accum > 0);

    int32_t ax = 0, ay = -1, bx = 0, by = 0;
    for (int32_t ty = 0; ty < (int32_t)w.axis_y && ay < 0; ++ty)
        for (int32_t tx = ty & 1; tx < (int32_t)w.axis_x; tx += 2) {
            const smac_sim_tile *a = smac_world_tile_at_const(&w, tx, ty);
            CHECK(!smac_world_step(&w, tx, ty, SMAC_DIR_E, &bx, &by));
            const smac_sim_tile *b = smac_world_tile_at_const(&w, bx, by);
            CHECK(a && b);
            uint32_t id;
            if (a->altitude_level > SMAC_MAP_SEA_LEVEL_MAX && !a->items &&
                a->altitude_level == b->altitude_level && !b->items &&
                smac_world_find_unit_at(&w, tx, ty, 0, &id) != 0 &&
                smac_world_find_base_at(&w, tx, ty, &id) != 0 &&
                smac_world_find_unit_at(&w, bx, by, 0, &id) != 0 &&
                smac_world_find_base_at(&w, bx, by, &id) != 0) { ax = tx; ay = ty; break; }
        }
    uint32_t att; size_t ai; smac_combat_result odds;
    CHECK(ay >= 0 && !smac_sim_add_unit(&w, 3, 1, ax, ay, -1, &att));
    CHECK(!smac_sim_add_unit(&w, 5, 1, bx, by, -1, NULL) && !smac_sim_find_unit_index(&w, att, &ai));
    w.units[ai].morale = 2;
    CHECK(!smac_world_combat_odds(&w, att, bx, by, 0, &odds) && odds.attacker_strength == 125);

    opts.game_rules = SMAC_RULE_DEFAULT_VICTORY;
    CHECK(!smac_world_init_generated(&w2, &rules, &opts, 0xD404ULL, 0));
    for (size_t i = 0; i < w2.tile_count; ++i) w2.tiles[i].visibility_mask = 0;
    step_to_faction(&w2, 5);
    CHECK(smac_world_faction_has_tech(&w2, 4, 0));
    /* Clear tech masks so FAC5 is the first discoverer of 0x001 bonus tech T0. */
    for (uint8_t fac = 1; fac < SMAC_SIM_MAX_FACTIONS; ++fac) { w2.factions[fac].tech_mask[0] = 0; w2.factions[fac].tech_count = 0; }
    w2.factions[5].research_target = 0; w2.factions[5].research_accum = 10;
    CHECK(!smac_world_end_turn(&w2) && w2.factions[5].tech_count == 2);
    smac_sim_grant_tech(&w2, 5, 2);
    for (size_t i = 0; i < w2.tile_count; ++i) CHECK(w2.tiles[i].visibility_mask & (1u << 5));
    mix_hash(7, smac_world_hash(&w2)); smac_world_free(&w2); smac_world_free(&w);
}

static void test_l3_rare_coop_and_probe_framing(void) {
    smac_world w = {0}, loaded = {0};
    smac_world_gen_opts opts = {.world_size_idx=0, .difficulty=2, .game_rules=SMAC_RULE_DEFAULT_VICTORY};
    CHECK(!smac_world_init_generated(&w, &rules, &opts, 0xE505ULL, 0));
    w.factions[1].diplo_flags[2] = w.factions[2].diplo_flags[1] = SMAC_DIPLO_PACT;
    for (uint8_t fac = 3; fac < SMAC_SIM_MAX_FACTIONS; ++fac) w.factions[fac].eliminated = 1;
    CHECK(smac_world_check_victory(&w) == 1 && w.victory_type == SMAC_VICTORY_CONQUEST &&
          w.victory_winners_mask == 0x06);
    w.victory_type = w.victory_faction = w.victory_winners_mask = 0;
    w.victory_turn = 0;
    CHECK(!smac_world_set_game_rules(&w, SMAC_RULE_DEFAULT_VICTORY & ~SMAC_RULE_VICTORY_COOPERATIVE));
    CHECK(smac_world_check_victory(&w) == 0);

    w.factions[3].eliminated = w.factions[4].eliminated = 0;
    int32_t tx = 0, ty = -1, px = 0, py = 0;
    const uint32_t blocked_items = SMAC_ITEM_FUNGUS | SMAC_ITEM_BASE | SMAC_ITEM_UNIT;
    for (int32_t y = 2; y + 2 < (int32_t)w.axis_y && ty < 0; ++y)
        for (int32_t x = y & 1; x < (int32_t)w.axis_x; x += 2) {
            if (smac_world_step(&w, x, y, SMAC_DIR_E, &px, &py)) continue;
            const smac_sim_tile *target = smac_world_tile_at_const(&w, x, y);
            const smac_sim_tile *probe = smac_world_tile_at_const(&w, px, py);
            CHECK(target && probe);
            uint32_t id;
            if (target->altitude_level > SMAC_MAP_SEA_LEVEL_MAX &&
                probe->altitude_level > SMAC_MAP_SEA_LEVEL_MAX &&
                !((target->items | probe->items) & blocked_items) &&
                smac_world_find_unit_at(&w, x, y, 0, &id) && smac_world_find_base_at(&w, x, y, &id) &&
                smac_world_find_unit_at(&w, px, py, 0, &id) && smac_world_find_base_at(&w, px, py, &id)) {
                tx = x; ty = y; break;
            }
        }
    CHECK(ty >= 0 && !smac_sim_add_base(&w, 4, tx, ty, "Probe Target", 1, NULL));
    w.factions[1].diplo_flags[2] = w.factions[2].diplo_flags[1] = SMAC_DIPLO_COMMLINK;
    w.factions[1].diplo_flags[4] = w.factions[4].diplo_flags[1] = SMAC_DIPLO_TREATY;
    w.factions[2].diplo_flags[4] = w.factions[4].diplo_flags[2] = SMAC_DIPLO_COMMLINK;
    step_to_faction(&w, 1);
    smac_probe_order ord = {.mission=SMAC_PROBE_DRAIN_ENERGY, .target_x=tx, .target_y=ty,
        .target_tech=-1, .target_facility=-1, .frame_faction=2, .high_security=1};
    smac_probe_result res = {0};
    uint32_t pid = 0;
    for (unsigned attempt = 0; attempt < 40 && !res.exposed; ++attempt) {
        size_t ui = 0;
        if (!pid || smac_sim_find_unit_index(&w, pid, &ui) != 0) {
            CHECK(!smac_sim_add_unit(&w, 1, 3, px, py, -1, &pid));
            CHECK(!smac_sim_find_unit_index(&w, pid, &ui));
        }
        w.units[ui].morale = 2;
        w.units[ui].moves_thirds = 6;
        w.factions[1].energy_credits = w.factions[4].energy_credits = 5000;
        CHECK(!smac_world_probe_action(&w, pid, &ord, &res) && res.executed);
    }
    CHECK(res.exposed == 1 && res.framed_faction == 2);
    CHECK((smac_world_diplo_flags(&w, 2, 4) & SMAC_DIPLO_VENDETTA) != 0);
    uint8_t *buf = NULL; size_t len = 0;
    CHECK(SMAC_SIM_NATIVE_VERSION == 10 && !smac_world_save_native(&w, &buf, &len) &&
          len > SMAC_SIM_NATIVE_MAGIC_LEN && buf[SMAC_SIM_NATIVE_MAGIC_LEN] == 10);
    CHECK(!smac_world_load_native(buf, len, &rules, &loaded) && smac_world_hash(&w) == smac_world_hash(&loaded));
    mix_hash(8, smac_world_hash(&loaded)); free(buf); smac_world_free(&loaded); smac_world_free(&w);
}

static int read_proc_kib(const char *prefix, size_t *out_kib) {
    FILE *file = fopen("/proc/self/status", "r");
    if (!file) return -1;
    char line[256], unit[8];
    size_t len = strlen(prefix), value;
    int rc = -1;
    while (fgets(line, sizeof line, file)) {
        if (strncmp(line, prefix, len) || sscanf(line + len, "%zu %7s", &value, unit) != 2 ||
            strcmp(unit, "kB")) continue;
        *out_kib = value;
        rc = 0;
        break;
    }
    fclose(file);
    return rc;
}

static void test_l3_owner_e2e_and_metrics(void) {
    const char *dir = getenv("SMAC_OWNER_DIR");
    if (!dir || !*dir) return;
    smac_session s = {0};
    CHECK(!smac_session_open(&s, &(smac_session_cfg){.data_dir = dir, .use_worldgen = 1,
        .has_seed = 1, .seed = 0x534d4143ULL, .vw = 800, .vh = 600,
        .gen_opts = {.world_size_idx = 2, .ocean_level = 1, .erosion_level = 1, .cloud_cover = 1,
            .native_life = 1, .difficulty = 2, .game_rules = SMAC_RULE_DEFAULT_VICTORY | SMAC_RULE_RANDOM_EVENTS}}, NULL));
    CHECK(s.world.axis_x == 80 && s.world.axis_y == 80 && s.world.tile_count == 3200);
    for (unsigned f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f) CHECK(s.world.factions[f].active);
    for (unsigned r = 0; r < 10; ++r) {
        uint32_t prev = s.world.turn;
        for (unsigned step = 0; step < SMAC_SIM_MAX_FACTIONS && s.world.turn == prev; ++step) {
            smac_sim_faction *f = &s.world.factions[s.world.active_faction];
            uint8_t was_human = f->is_human;
            f->is_human = 0;
            CHECK(!smac_world_ai_take_turn(&s.world, NULL));
            f->is_human = was_human;
            CHECK(!smac_world_end_turn(&s.world));
        }
        CHECK(s.world.turn == prev + 1 && !smac_world_ai_run_native_turn(&s.world, NULL));
        if (r == 4) {
            smac_world chk = {0};
            uint8_t *buf = NULL; size_t len = 0;
            CHECK(!smac_world_save_native(&s.world, &buf, &len) &&
                  !smac_world_load_native(buf, len, &s.rules, &chk));
            CHECK(smac_world_hash(&chk) == smac_world_hash(&s.world));
            free(buf); smac_world_free(&chk);
        }
    }
    for (unsigned i = 0; i < 30; ++i) {
        CHECK(smac_ui_handle_event(&s.ui, &s.world, NULL, &(smac_input_event){.cmd = SMAC_CMD_PAN, .dx = 12}) == 1);
        CHECK(!smac_session_render(&s));
    }
    size_t bytes = 0, rss = 0, hwm = 0;
    for (size_t i = 0; i < SMAC_VOXEL_CACHE_CAPACITY; ++i) {
        const smac_voxel_sprite *sprite = &s.assets.voxel_cache.entries[i].sprite;
        if (sprite->rgba) bytes += (size_t)sprite->width * sprite->height * sizeof *sprite->rgba;
    }
    CHECK(bytes <= 1024u * 1024u && !read_proc_kib("VmRSS:", &rss) && !read_proc_kib("VmHWM:", &hwm));
#if defined(__SANITIZE_ADDRESS__)
#define SMAC_HAVE_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define SMAC_HAVE_ASAN 1
#endif
#endif
#ifndef SMAC_HAVE_ASAN
    CHECK(rss <= 192u * 1024u && hwm <= 320u * 1024u);
#endif
    printf("l3_owner_perf: rss_mib=%.1f hwm_mib=%.1f voxel_kib=%.1f ok\n", rss / 1024.0, hwm / 1024.0, bytes / 1024.0);
    printf("L3_OWNER_DIGEST=%016" PRIx64 "\n", smac_world_hash(&s.world));
    smac_session_close(&s);
}

int main(void) {
    CHECK(atexit(cleanup_tmp) == 0);
    test_l3_owner_e2e_and_metrics();
    init_rules();
    smac_replay_init(&gate_replay);
    test_l3_e2e_run_a_per_input_mode();
    test_l3_e2e_run_b_per_input_mode();
    test_l3_rare_sunspots_eco_and_mods();
    test_l3_rare_coop_and_probe_framing();
    printf("L3_GATE_DIGEST=%016" PRIx64 "\n", smac_replay_digest(&gate_replay));
    return 0;
}
