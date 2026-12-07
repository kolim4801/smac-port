/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <SDL.h>

#include "input/input.h"
#include "render/iso.h"
#include "render/render.h"
#include "rules/rules.h"
#include "sim/world.h"
#include "ui/game_ui.h"
#include "ui/internal.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "test_parity_matrix:%d: CHECK failed: %s\n", __LINE__, #expr); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

enum { MATRIX_W = 800, MATRIX_H = 600 };

static uint64_t fnv1a_pixels(const uint32_t *px, size_t n)
{
    uint64_t h = UINT64_C(0xcbf29ce484222325);
    for (size_t i = 0; i < n; ++i) {
        uint32_t v = px[i];
        h ^= v & 0xFFu;
        h *= UINT64_C(0x100000001b3);
        h ^= (v >> 8) & 0xFFu;
        h *= UINT64_C(0x100000001b3);
        h ^= (v >> 16) & 0xFFu;
        h *= UINT64_C(0x100000001b3);
        h ^= (v >> 24) & 0xFFu;
        h *= UINT64_C(0x100000001b3);
    }
    return h;
}

static void set_none_preq(char id_out[SMAC_RULES_MAX_ID], int32_t *idx_out)
{
    snprintf(id_out, SMAC_RULES_MAX_ID, "None");
    *idx_out = SMAC_PREQ_NONE;
}

static void init_matrix_rules(smac_rules *r)
{
    memset(r, 0, sizeof(*r));
    r->is_expansion = 1;

    r->rule_count = 1;
    r->rules = calloc(1, sizeof(*r->rules));
    CHECK(r->rules);
    r->rules[0].col_count = 1;
    r->rules[0].is_num[0] = 1;
    r->rules[0].values[0] = 3;

    r->world_size_count = 1;
    r->world_sizes = calloc(1, sizeof(*r->world_sizes));
    CHECK(r->world_sizes);
    snprintf(r->world_sizes[0].name, sizeof(r->world_sizes[0].name), "Matrix");
    r->world_sizes[0].width = 32;
    r->world_sizes[0].height = 64;

    r->tech_count = 4;
    r->techs = calloc(4, sizeof(*r->techs));
    CHECK(r->techs);
    for (size_t i = 0; i < 4; ++i) {
        snprintf(r->techs[i].name, sizeof(r->techs[i].name), "MTech %zu", i);
        snprintf(r->techs[i].id, sizeof(r->techs[i].id), "MT%zu", i);
        set_none_preq(r->techs[i].preq1_id, &r->techs[i].preq1_idx);
        set_none_preq(r->techs[i].preq2_id, &r->techs[i].preq2_idx);
    }

    r->chassis_count = 1;
    r->chassis = calloc(1, sizeof(*r->chassis));
    CHECK(r->chassis);
    snprintf(r->chassis[0].name, sizeof(r->chassis[0].name), "MChassis");
    r->chassis[0].speed = 1;
    r->chassis[0].cost = 2;
    set_none_preq(r->chassis[0].preq_id, &r->chassis[0].preq_idx);

    r->reactor_count = 1;
    r->reactors = calloc(1, sizeof(*r->reactors));
    CHECK(r->reactors);
    snprintf(r->reactors[0].name, sizeof(r->reactors[0].name), "MReactor");
    snprintf(r->reactors[0].short_name, sizeof(r->reactors[0].short_name), "MR1");
    r->reactors[0].power = 1;
    set_none_preq(r->reactors[0].preq_id, &r->reactors[0].preq_idx);

    r->weapon_count = 2;
    r->weapons = calloc(2, sizeof(*r->weapons));
    CHECK(r->weapons);
    for (size_t i = 0; i < 2; ++i) {
        snprintf(r->weapons[i].name, sizeof(r->weapons[i].name), "MWeap %zu", i);
        snprintf(r->weapons[i].short_name, sizeof(r->weapons[i].short_name), "MW%zu", i);
        r->weapons[i].offense = i == 0 ? 1 : 0;
        r->weapons[i].mode = i == 1 ? 8 : 0;
        r->weapons[i].cost = 2;
        set_none_preq(r->weapons[i].preq_id, &r->weapons[i].preq_idx);
    }

    r->defense_count = 1;
    r->defenses = calloc(1, sizeof(*r->defenses));
    CHECK(r->defenses);
    snprintf(r->defenses[0].name, sizeof(r->defenses[0].name), "MArmor");
    snprintf(r->defenses[0].short_name, sizeof(r->defenses[0].short_name), "MA1");
    r->defenses[0].defense = 1;
    r->defenses[0].cost = 1;
    set_none_preq(r->defenses[0].preq_id, &r->defenses[0].preq_idx);

    r->ability_count = 1;
    r->abilities = calloc(1, sizeof(*r->abilities));
    CHECK(r->abilities);
    snprintf(r->abilities[0].name, sizeof(r->abilities[0].name), "MAbil");
    snprintf(r->abilities[0].abbrev, sizeof(r->abilities[0].abbrev), "MA");
    snprintf(r->abilities[0].desc, sizeof(r->abilities[0].desc), "Matrix ability");
    r->abilities[0].cost = 1;
    set_none_preq(r->abilities[0].preq_id, &r->abilities[0].preq_idx);

    r->unit_count = 2;
    r->units = calloc(2, sizeof(*r->units));
    CHECK(r->units);
    for (size_t i = 0; i < 2; ++i) {
        snprintf(r->units[i].name, sizeof(r->units[i].name), "MUnit %zu", i);
        snprintf(r->units[i].chassis_name, sizeof(r->units[i].chassis_name), "MChassis");
        snprintf(r->units[i].weapon_name, sizeof(r->units[i].weapon_name), "MWeap %zu", i);
        snprintf(r->units[i].defense_name, sizeof(r->units[i].defense_name), "MArmor");
        r->units[i].cost = 2;
        r->units[i].plan = i == 0 ? 0 : 8;
        set_none_preq(r->units[i].preq_id, &r->units[i].preq_idx);
    }

    size_t total_fac = SMAC_RULES_EXP_FACILITY_SLOTS + SMAC_RULES_EXP_PROJECT_SLOTS;
    r->facility_count = total_fac;
    r->facilities = calloc(total_fac, sizeof(*r->facilities));
    CHECK(r->facilities);
    for (size_t i = 0; i < total_fac; ++i) {
        snprintf(r->facilities[i].name, sizeof(r->facilities[i].name), "MFac %zu", i);
        snprintf(r->facilities[i].desc, sizeof(r->facilities[i].desc), "Matrix facility");
        r->facilities[i].cost = 3;
        r->facilities[i].is_project = (i >= SMAC_RULES_EXP_FACILITY_SLOTS) ? 1 : 0;
        set_none_preq(r->facilities[i].preq_id, &r->facilities[i].preq_idx);
        set_none_preq(r->facilities[i].free_tech_id, &r->facilities[i].free_tech_idx);
    }

    r->faction_count = 2;
    r->factions = calloc(2, sizeof(*r->factions));
    CHECK(r->factions);
    for (size_t i = 0; i < 2; ++i) {
        char stem[SMAC_RULES_MAX_ID], name[SMAC_RULES_MAX_NAME], leader[SMAC_RULES_MAX_NAME];
        snprintf(stem, sizeof(stem), "mfac%zu", i + 1);
        snprintf(name, sizeof(name), "Matrix Fac %zu", i + 1);
        snprintf(leader, sizeof(leader), "Matrix Leader %zu", i + 1);
        CHECK(smac_faction_init_default(&r->factions[i], stem, name, leader) == 0);
        const char *bn = i == 0 ? "Matrix HQ" : "Matrix Two";
        CHECK(smac_faction_set_base_names(&r->factions[i], &bn, 1, &bn, 1) == 0);
    }

    r->terrain_count = SMAC_RULES_TERRAIN_SLOTS;
    r->terrain = calloc(SMAC_RULES_TERRAIN_SLOTS, sizeof(*r->terrain));
    CHECK(r->terrain);
    for (size_t i = 0; i < SMAC_RULES_TERRAIN_SLOTS; ++i) {
        snprintf(r->terrain[i].name, sizeof(r->terrain[i].name), "MTerr %zu", i);
        snprintf(r->terrain[i].sea_name, sizeof(r->terrain[i].sea_name), "MSea %zu", i);
        snprintf(r->terrain[i].order_str, sizeof(r->terrain[i].order_str), "MOrd %zu", i);
        snprintf(r->terrain[i].letter, sizeof(r->terrain[i].letter), "%c", (int)('a' + i));
        snprintf(r->terrain[i].shortcut, sizeof(r->terrain[i].shortcut), "Ctrl-%zu", i);
        r->terrain[i].turns = 2;
        set_none_preq(r->terrain[i].preq_id, &r->terrain[i].preq_idx);
        set_none_preq(r->terrain[i].sea_preq_id, &r->terrain[i].sea_preq_idx);
    }

    r->resource_count = SMAC_RULES_RESOURCE_SLOTS;
    r->resources = calloc(SMAC_RULES_RESOURCE_SLOTS, sizeof(*r->resources));
    CHECK(r->resources);
    for (size_t i = 0; i < SMAC_RULES_RESOURCE_SLOTS; ++i)
        snprintf(r->resources[i].name, sizeof(r->resources[i].name), "MRes %zu", i);

    r->has_worldbuilder = 1;
    for (size_t i = 0; i < SMAC_RULES_WORLDBUILDER_ROWS; ++i)
        r->worldbuilder.params[i] = 10;
    for (size_t k = 0; k < 5u; ++k)
        r->worldbuilder.continent_ratios[k] = 10;

    r->time_control_count = SMAC_RULES_TIMECONTROL_SLOTS;
    r->time_controls = calloc(SMAC_RULES_TIMECONTROL_SLOTS, sizeof(*r->time_controls));
    CHECK(r->time_controls);
    for (size_t i = 0; i < SMAC_RULES_TIMECONTROL_SLOTS; ++i)
        snprintf(r->time_controls[i].name, sizeof(r->time_controls[i].name), "MTC %zu", i);

    r->citizen_count = SMAC_RULES_CITIZEN_SLOTS;
    r->citizens = calloc(SMAC_RULES_CITIZEN_SLOTS, sizeof(*r->citizens));
    CHECK(r->citizens);
    for (size_t i = 0; i < SMAC_RULES_CITIZEN_SLOTS; ++i) {
        snprintf(r->citizens[i].singular, sizeof(r->citizens[i].singular), "MCit%zu", i);
        snprintf(r->citizens[i].plural, sizeof(r->citizens[i].plural), "MCits%zu", i);
        int sp = (i < SMAC_RULES_SPECIALIST_SLOTS) ? 1 : 0;
        r->citizens[i].is_specialist = sp;
        r->citizens[i].econ = sp ? 2 : 0;
        set_none_preq(r->citizens[i].preq_id, &r->citizens[i].preq_idx);
        set_none_preq(r->citizens[i].obsolete_id, &r->citizens[i].obsolete_idx);
    }

    r->socio_model_count = SMAC_RULES_SOCIO_MODELS;
    r->socio_models = calloc(SMAC_RULES_SOCIO_MODELS, sizeof(*r->socio_models));
    CHECK(r->socio_models);
    for (size_t i = 0; i < SMAC_RULES_SOCIO_MODELS; ++i) {
        snprintf(r->socio_models[i].name, sizeof(r->socio_models[i].name), "MModel %zu", i);
        r->socio_models[i].category_idx = (int32_t)(i / 4u);
        r->socio_models[i].slot_idx = (int32_t)(i % 4u);
        set_none_preq(r->socio_models[i].preq_id, &r->socio_models[i].preq_idx);
    }

    for (size_t i = 0; i < SMAC_RULES_DIFF_LEVELS; ++i)
        snprintf(r->diff_levels[i], sizeof(r->diff_levels[i]), "MD%zu", i);
    for (size_t i = 0; i < SMAC_RULES_DIFF_ADJECTIVES; ++i)
        snprintf(r->diff_adjectives[i], sizeof(r->diff_adjectives[i]), "MA%zu", i);

    r->natural_landmark_count = 1;
    r->natural_landmarks = calloc(1, sizeof(*r->natural_landmarks));
    CHECK(r->natural_landmarks);
    snprintf(r->natural_landmarks[0].name, sizeof(r->natural_landmarks[0].name), "MCrater");
    snprintf(r->natural_landmarks[0].short_name, sizeof(r->natural_landmarks[0].short_name), "MC");

    r->proposal_count = 1;
    r->proposals = calloc(1, sizeof(*r->proposals));
    CHECK(r->proposals);
    snprintf(r->proposals[0].name, sizeof(r->proposals[0].name), "MCharter");
    set_none_preq(r->proposals[0].preq_id, &r->proposals[0].preq_idx);
    snprintf(r->proposals[0].desc, sizeof(r->proposals[0].desc), "Matrix proposal");

    /* Synthetic UI fixture: owner-data validation requires original model names. */
}

static void init_matrix_world(const smac_rules *r, smac_world *w, uint32_t *out_base)
{
    smac_world_gen_opts opts = {
        .axis_x = 32, .axis_y = 64, .ocean_level = 1,
        .erosion_level = 1, .cloud_cover = 1, .native_life = 0, .difficulty = 2
    };
    CHECK(smac_world_init_generated(w, r, &opts, 0x503AULL, 0x02u) == 0);
    CHECK(smac_editor_set_visibility(w, 1, 1) == 0);
    CHECK(smac_editor_set_elevation(w, 6, 6, 1, 5) == 0);
    uint32_t b = 0, u = 0;
    CHECK(smac_editor_place_base(w, 1, 6, 6, "Parity Base", 4, &b) == 0);
    CHECK(smac_editor_spawn_unit(w, 1, 0, 8, 6, 1, &u) == 0);
    CHECK(smac_editor_set_energy(w, 1, 500) == 0);
    if (out_base)
        *out_base = b;
}

static void verify_renderer_parity_matrix(const smac_rules *rules)
{
    smac_world w = {0};
    uint32_t base_id = 0;
    init_matrix_world(rules, &w, &base_id);

    smac_ui_state ui;
    smac_ui_init(&ui, &w, NULL, MATRIX_W, MATRIX_H);
    smac_iso_assets assets;
    smac_iso_assets_init(&assets);

    size_t n = (size_t)MATRIX_W * MATRIX_H;
    uint32_t *fb_a = calloc(n, sizeof(*fb_a));
    uint32_t *fb_b = calloc(n, sizeof(*fb_b));
    CHECK(fb_a && fb_b);

    const smac_ui_screen screens[5] = {
        SMAC_UI_SCREEN_MAP,
        SMAC_UI_SCREEN_BASE,
        SMAC_UI_SCREEN_MENU,
        SMAC_UI_SCREEN_SOCIO,
        SMAC_UI_SCREEN_WORKSHOP
    };
    uint64_t soft_digests[5] = {0};

#ifndef SMAC_NO_SDL_BACKENDS
    CHECK(SDL_Init(SDL_INIT_VIDEO) == 0);
    SDL_Window *win = SDL_CreateWindow("parity matrix", 0, 0, MATRIX_W, MATRIX_H,
                                        SDL_WINDOW_HIDDEN | SDL_WINDOW_OPENGL);
    CHECK(win != NULL);
    struct smac_renderer *soft = smac_renderer_create(SMAC_RENDER_SOFT, NULL, MATRIX_W, MATRIX_H, 0);
    struct smac_renderer *gles2 = smac_renderer_create(SMAC_RENDER_GLES2, win, MATRIX_W, MATRIX_H, 0);
    CHECK(soft && gles2);
    uint32_t *soft_px = malloc(n * sizeof(*soft_px));
    uint32_t *gles2_px = malloc(n * sizeof(*gles2_px));
    CHECK(soft_px && gles2_px);
    CHECK(strcmp(smac_renderer_name(soft), "soft") == 0);
    CHECK(strcmp(smac_renderer_name(gles2), "gles2") == 0);
#endif

    for (size_t s = 0; s < 5; ++s) {
        ui.screen = SMAC_UI_SCREEN_MAP;
        ui.viewer_faction = 1;
        switch (screens[s]) {
        case SMAC_UI_SCREEN_BASE:
            smac_ui_open_base_screen(&ui, base_id);
            break;
        case SMAC_UI_SCREEN_MENU:
            CHECK(smac_ui_handle_event(&ui, &w, NULL,
                                       &(smac_input_event){.cmd = SMAC_CMD_MENU}) == 1);
            break;
        case SMAC_UI_SCREEN_SOCIO:
            smac_ui_open_socio(&ui, &w);
            break;
        case SMAC_UI_SCREEN_WORKSHOP:
            smac_ui_open_workshop(&ui, &w);
            break;
        default:
            break;
        }
        CHECK(smac_ui_render(&ui, &w, &assets, fb_a, MATRIX_W, MATRIX_H) == 0);
        CHECK(smac_ui_render(&ui, &w, &assets, fb_b, MATRIX_W, MATRIX_H) == 0);
        CHECK(memcmp(fb_a, fb_b, n * sizeof(*fb_a)) == 0);
        soft_digests[s] = fnv1a_pixels(fb_a, n);

#ifndef SMAC_NO_SDL_BACKENDS
        CHECK(smac_renderer_draw_rgba(soft, fb_a, MATRIX_W, MATRIX_H) == 0);
        CHECK(smac_renderer_draw_rgba(gles2, fb_a, MATRIX_W, MATRIX_H) == 0);
        CHECK(smac_renderer_readback(soft, soft_px, n) == 0);
        CHECK(smac_renderer_readback(gles2, gles2_px, n) == 0);
        CHECK(memcmp(soft_px, gles2_px, n * sizeof(*soft_px)) == 0);
#endif
    }
    for (size_t i = 0; i < 5; ++i)
        for (size_t j = i + 1; j < 5; ++j)
            CHECK(soft_digests[i] != soft_digests[j]);

#ifndef SMAC_NO_SDL_BACKENDS
    free(gles2_px);
    free(soft_px);
    smac_renderer_destroy(gles2);
    smac_renderer_destroy(soft);
    SDL_DestroyWindow(win);
    SDL_Quit();
#endif

    free(fb_b);
    free(fb_a);
    smac_iso_assets_free(&assets);
    smac_ui_free(&ui);
    smac_world_free(&w);
}

typedef struct {
    struct smac_input *in;
    smac_ui_state *ui;
    smac_world *w;
    smac_device_kind kind;
    smac_touch touch;
    int pure_touch;
    uint32_t time_ms;
} matrix_trace;

static void deliver_event(matrix_trace *t, const smac_input_event *ev, smac_command expected)
{
    smac_seats *seats = smac_input_seats(t->in);
    const smac_device *dev = smac_seats_device(seats, ev->device);
    CHECK(ev->cmd == expected);
    CHECK(dev != NULL && dev->kind == t->kind);
    CHECK(ev->player == 1 && ev->epoch == seats->epoch);
    CHECK(ev->instance == dev->instance && ev->generation == dev->generation);
    CHECK(smac_ui_handle_event(t->ui, t->w, seats, ev) == (expected == SMAC_CMD_CURSOR ? 0 : 1));
}

static void feed_sdl(matrix_trace *t, const SDL_Event *event, smac_command expected)
{
    smac_input_event ev;
    smac_input_handle_sdl(t->in, event);
    if (expected != SMAC_CMD_NONE) {
        CHECK(smac_input_next(t->in, &ev) == 1);
        deliver_event(t, &ev, expected);
    }
    CHECK(smac_input_next(t->in, &ev) == 0);
}

static void press_button(matrix_trace *t, SDL_Scancode key, SDL_GameControllerButton button,
                          smac_command expected)
{
    SDL_Event event = {0};
    if (t->kind == SMAC_DEV_MOUSE_KB) {
        event.type = SDL_KEYDOWN;
        event.key.keysym.scancode = key;
    } else {
        CHECK(t->kind == SMAC_DEV_CONTROLLER);
        event.type = SDL_CONTROLLERBUTTONDOWN;
        event.cbutton.which = 77;
        event.cbutton.button = (Uint8)button;
    }
    feed_sdl(t, &event, expected);
}

static void finger_sample(matrix_trace *t, Uint32 type, unsigned finger, float x, float y,
                           smac_command expected)
{
    t->time_ms += 50u;
    if (t->pure_touch) {
        smac_input_event ev = {0};
        int produced = 0;
        if (type == SDL_FINGERDOWN)
            smac_touch_down(&t->touch, finger, x, y, t->time_ms);
        else if (type == SDL_FINGERMOTION)
            produced = smac_touch_move(&t->touch, finger, x, y, t->time_ms, &ev);
        else {
            CHECK(type == SDL_FINGERUP);
            produced = smac_touch_up(&t->touch, finger, x, y, t->time_ms, &ev);
        }
        CHECK(produced == (expected != SMAC_CMD_NONE));
        if (produced) {
            /* Add only the seat envelope; preserve the recognizer's command and geometry. */
            smac_seats *seats = smac_input_seats(t->in);
            int idx = smac_seats_find_kind(seats, SMAC_DEV_TOUCH);
            const smac_device *dev = smac_seats_device(seats, idx);
            CHECK(dev != NULL && smac_seats_authoritative(seats, idx));
            ev.device = idx;
            ev.player = dev->player;
            ev.epoch = seats->epoch;
            ev.instance = dev->instance;
            ev.generation = dev->generation;
            deliver_event(t, &ev, expected);
        }
    } else {
        SDL_Event event = {0};
        event.type = type;
        event.tfinger.touchId = 7;
        event.tfinger.fingerId = (SDL_FingerID)(42u + finger);
        event.tfinger.x = x / MATRIX_W;
        event.tfinger.y = y / MATRIX_H;
        event.tfinger.timestamp = t->time_ms;
        feed_sdl(t, &event, expected);
    }
}

static void click_rect(matrix_trace *t, const smac_ui_rect *rect)
{
    int x = rect->x + rect->w / 2, y = rect->y + rect->h / 2;
    if (t->kind == SMAC_DEV_TOUCH) {
        finger_sample(t, SDL_FINGERDOWN, 0, (float)x, (float)y, SMAC_CMD_NONE);
        finger_sample(t, SDL_FINGERUP, 0, (float)x, (float)y, SMAC_CMD_SELECT);
    } else {
        CHECK(t->kind == SMAC_DEV_MOUSE_KB);
        SDL_Event event = {0};
        event.type = SDL_MOUSEMOTION;
        event.motion.x = x;
        event.motion.y = y;
        feed_sdl(t, &event, SMAC_CMD_CURSOR);
        event = (SDL_Event){0};
        event.type = SDL_MOUSEBUTTONDOWN;
        event.button.button = SDL_BUTTON_LEFT;
        event.button.x = x;
        event.button.y = y;
        feed_sdl(t, &event, SMAC_CMD_SELECT);
    }
}

static uint64_t trace_pixels(matrix_trace *t)
{
    size_t n = (size_t)MATRIX_W * MATRIX_H;
    uint32_t *fb = calloc(n, sizeof(*fb));
    CHECK(fb != NULL);
    smac_iso_assets assets;
    smac_iso_assets_init(&assets);
    CHECK(smac_ui_render(t->ui, t->w, &assets, fb, MATRIX_W, MATRIX_H) == 0);
    uint64_t hash = fnv1a_pixels(fb, n);
    smac_iso_assets_free(&assets);
    free(fb);
    return hash;
}

static void verify_camera_trace(matrix_trace *t)
{
    smac_bindings bindings;
    smac_bindings_defaults(&bindings);
    uint64_t world_hash = smac_world_hash(t->w);
    uint64_t before = trace_pixels(t);
    CHECK(t->ui->cam.pan_px_x == 0);
    if (t->kind != SMAC_DEV_TOUCH) {
        smac_seats *seats = smac_input_seats(t->in);
        int idx = smac_seats_find_kind(seats, t->kind);
        const smac_device *dev = smac_seats_device(seats, idx);
        CHECK(dev != NULL);
        /* PAN geometry is normalized here; SDL button/wheel translation is
         * exercised independently by the same trace. */
        smac_input_event ev = {
            .cmd = SMAC_CMD_PAN, .dx = 24, .dy = -12,
            .device = idx, .player = dev->player, .epoch = seats->epoch,
            .instance = dev->instance, .generation = dev->generation
        };
        deliver_event(t, &ev, SMAC_CMD_PAN);
    } else {
        finger_sample(t, SDL_FINGERDOWN, 0, 200.0f, 200.0f, SMAC_CMD_NONE);
        finger_sample(t, SDL_FINGERMOTION, 0, 224.0f, 188.0f, SMAC_CMD_PAN);
        finger_sample(t, SDL_FINGERUP, 0, 224.0f, 188.0f, SMAC_CMD_NONE);
    }
    CHECK(t->ui->cam.pan_px_x != 0);
    CHECK(t->ui->cam.pan_px_x == 24);
    CHECK(trace_pixels(t) != before);

    before = trace_pixels(t);
    uint16_t tile_w = t->ui->cam.tile_w;
    if (t->kind == SMAC_DEV_MOUSE_KB) {
        SDL_Event event = {0};
        event.type = SDL_MOUSEWHEEL;
        event.wheel.y = 1;
        feed_sdl(t, &event, SMAC_CMD_ZOOM_IN);
    } else if (t->kind == SMAC_DEV_CONTROLLER) {
        press_button(t, SDL_SCANCODE_UNKNOWN, SDL_CONTROLLER_BUTTON_LEFTSHOULDER, bindings.pad[SMAC_PAD_LEFTSHOULDER]);
    } else {
        finger_sample(t, SDL_FINGERDOWN, 0, 200.0f, 200.0f, SMAC_CMD_NONE);
        finger_sample(t, SDL_FINGERDOWN, 1, 300.0f, 200.0f, SMAC_CMD_NONE);
        finger_sample(t, SDL_FINGERMOTION, 1, 325.0f, 200.0f, SMAC_CMD_ZOOM);
    }
    CHECK(t->ui->cam.tile_w > tile_w);
    CHECK(trace_pixels(t) != before);

    before = trace_pixels(t);
    uint16_t zoomed_w = t->ui->cam.tile_w;
    if (t->kind == SMAC_DEV_MOUSE_KB) {
        SDL_Event event = {0};
        event.type = SDL_MOUSEWHEEL;
        event.wheel.y = -1;
        feed_sdl(t, &event, SMAC_CMD_ZOOM_OUT);
    } else if (t->kind == SMAC_DEV_CONTROLLER) {
        press_button(t, SDL_SCANCODE_UNKNOWN, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, bindings.pad[SMAC_PAD_RIGHTSHOULDER]);
    } else {
        finger_sample(t, SDL_FINGERMOTION, 1, 300.0f, 200.0f, SMAC_CMD_ZOOM);
        finger_sample(t, SDL_FINGERUP, 1, 300.0f, 200.0f, SMAC_CMD_NONE);
        finger_sample(t, SDL_FINGERUP, 0, 200.0f, 200.0f, SMAC_CMD_NONE);
    }
    CHECK(t->ui->cam.tile_w < zoomed_w && t->ui->cam.tile_w == tile_w);
    CHECK(trace_pixels(t) != before);
    CHECK(smac_world_hash(t->w) == world_hash);
}

static void run_button_trace(const smac_rules *rules, int mode, uint64_t *out_hash,
                             smac_ui_screen *out_screen, uint32_t *out_turn, int32_t *out_pan)
{
    smac_world w = {0};
    init_matrix_world(rules, &w, NULL);

    struct smac_input *in = smac_input_create(MATRIX_W, MATRIX_H);
    CHECK(in != NULL);
    smac_seats *seats = smac_input_seats(in);
    int dev_pad = smac_seats_register(seats, SMAC_DEV_CONTROLLER, "Matrix pad", 77);
    CHECK(dev_pad >= 0);
    CHECK(smac_seats_adopt(seats, dev_pad, 1) == 0);

    smac_ui_state ui;
    smac_ui_init(&ui, &w, seats, MATRIX_W, MATRIX_H);
    ui.prefs.confirm_actions = 0;
    ui.prefs.pause_end_turn = 0;
    matrix_trace t = {
        .in = in, .ui = &ui, .w = &w,
        .kind = mode == 0 ? SMAC_DEV_MOUSE_KB : mode == 1 ? SMAC_DEV_CONTROLLER : SMAC_DEV_TOUCH,
        .pure_touch = mode == 2
    };
    smac_touch_init(&t.touch);
    smac_bindings bindings;
    smac_bindings_defaults(&bindings);
    verify_camera_trace(&t);

    smac_ui_layout lay;
    smac_ui_compute_layout_for_ui(&ui, MATRIX_W, MATRIX_H, &lay);

    if (mode < 2) {
        press_button(&t, SDL_SCANCODE_ESCAPE, SDL_CONTROLLER_BUTTON_START,
                         mode == 0 ? bindings.kb[SMAC_KB_ESCAPE] : bindings.pad[SMAC_PAD_START]);
        CHECK(ui.screen == SMAC_UI_SCREEN_MENU);
        for (int s = 0; s < SMAC_UI_MENU_SOCIO; ++s) {
            press_button(&t, SDL_SCANCODE_DOWN, SDL_CONTROLLER_BUTTON_DPAD_DOWN,
                         mode == 0 ? bindings.kb[SMAC_KB_DOWN] : bindings.pad[SMAC_PAD_DPDOWN]);
        }
        CHECK(ui.menu_cursor == SMAC_UI_MENU_SOCIO);
        press_button(&t, SDL_SCANCODE_RETURN, SDL_CONTROLLER_BUTTON_A,
                         mode == 0 ? bindings.kb[SMAC_KB_RETURN] : bindings.pad[SMAC_PAD_A]);
        CHECK(ui.screen == SMAC_UI_SCREEN_SOCIO);

        if (mode == 0) {
            click_rect(&t, &lay.socio_cells[0][1]);
            click_rect(&t, &lay.socio_apply_btn);
        } else {
            press_button(&t, SDL_SCANCODE_RIGHT, SDL_CONTROLLER_BUTTON_DPAD_RIGHT,
                         mode == 0 ? bindings.kb[SMAC_KB_RIGHT] : bindings.pad[SMAC_PAD_DPRIGHT]);
            press_button(&t, SDL_SCANCODE_RETURN, SDL_CONTROLLER_BUTTON_A,
                         mode == 0 ? bindings.kb[SMAC_KB_RETURN] : bindings.pad[SMAC_PAD_A]);
            for (unsigned i = 0; i < 2; ++i)
                press_button(&t, SDL_SCANCODE_UNKNOWN, SDL_CONTROLLER_BUTTON_Y, bindings.pad[SMAC_PAD_Y]);
            CHECK(ui.socio_focus_zone == 2 && ui.socio_btn_idx == 0);
            press_button(&t, SDL_SCANCODE_RETURN, SDL_CONTROLLER_BUTTON_A,
                         mode == 0 ? bindings.kb[SMAC_KB_RETURN] : bindings.pad[SMAC_PAD_A]);
        }
    } else {
        click_rect(&t, &lay.bar_buttons[SMAC_UI_BAR_MENU]);
        CHECK(ui.screen == SMAC_UI_SCREEN_MENU);
        click_rect(&t, &lay.menu_items[SMAC_UI_MENU_SOCIO]);
        CHECK(ui.screen == SMAC_UI_SCREEN_SOCIO);
        click_rect(&t, &lay.socio_cells[0][1]);
        click_rect(&t, &lay.socio_apply_btn);
    }
    CHECK(ui.screen == SMAC_UI_SCREEN_MAP);
    CHECK(w.factions[1].socio[0] == 1);

    CHECK(w.turn == 1u);
    {
        if (mode < 2) {
            press_button(&t, SDL_SCANCODE_ESCAPE, SDL_CONTROLLER_BUTTON_START,
                         mode == 0 ? bindings.kb[SMAC_KB_ESCAPE] : bindings.pad[SMAC_PAD_START]);
            CHECK(ui.screen == SMAC_UI_SCREEN_MENU);
            for (int i = 0; i < SMAC_UI_MENU_END_TURN; ++i)
                press_button(&t, SDL_SCANCODE_DOWN, SDL_CONTROLLER_BUTTON_DPAD_DOWN,
                         mode == 0 ? bindings.kb[SMAC_KB_DOWN] : bindings.pad[SMAC_PAD_DPDOWN]);
            CHECK(ui.menu_cursor == SMAC_UI_MENU_END_TURN);
            press_button(&t, SDL_SCANCODE_RETURN, SDL_CONTROLLER_BUTTON_A,
                         mode == 0 ? bindings.kb[SMAC_KB_RETURN] : bindings.pad[SMAC_PAD_A]);
        } else {
            click_rect(&t, &lay.bar_buttons[SMAC_UI_BAR_END_TURN]);
        }
        CHECK(w.turn == 2u);
        CHECK(smac_ui_advance_ai_and_handover(&ui, &w, seats) == 0);
        CHECK(w.turn == 2u);
        CHECK(ui.viewer_faction == 1 && w.active_faction == 1);
        CHECK(ui.screen == SMAC_UI_SCREEN_MAP);
        CHECK(seats->active_player == 1);
    }

    *out_hash = smac_world_hash(&w);
    *out_screen = ui.screen;
    *out_turn = w.turn;
    *out_pan = ui.cam.pan_px_x;

    smac_ui_free(&ui);
    smac_world_free(&w);
    CHECK(smac_input_dropped(in) == 0);
    smac_input_destroy(in);
}

static void verify_sdl_adapter(void)
{
    struct smac_input *in = smac_input_create(MATRIX_W, MATRIX_H);
    CHECK(in != NULL);

    smac_bindings bindings;
    smac_bindings_defaults(&bindings);
    const SDL_Scancode keys[] = {
        SDL_SCANCODE_ESCAPE, SDL_SCANCODE_DOWN, SDL_SCANCODE_RIGHT,
        SDL_SCANCODE_RETURN, SDL_SCANCODE_SPACE
    };
    const smac_kb_key triggers[] = {
        SMAC_KB_ESCAPE, SMAC_KB_DOWN, SMAC_KB_RIGHT, SMAC_KB_RETURN, SMAC_KB_SPACE
    };
    smac_input_event translated;
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); ++i) {
        SDL_Event event = {0};
        event.type = SDL_KEYDOWN;
        event.key.keysym.scancode = keys[i];
        smac_input_handle_sdl(in, &event);
        CHECK(smac_input_next(in, &translated) == 1);
        CHECK(translated.cmd == bindings.kb[triggers[i]]);
        CHECK(smac_input_next(in, &translated) == 0);
    }
    int pad = smac_seats_register(smac_input_seats(in), SMAC_DEV_CONTROLLER,
                                  "Matrix pad", 77);
    CHECK(pad >= 0);
    CHECK(smac_seats_adopt(smac_input_seats(in), pad, 1) == 0);
    const SDL_GameControllerButton buttons[] = {
        SDL_CONTROLLER_BUTTON_START, SDL_CONTROLLER_BUTTON_DPAD_DOWN,
        SDL_CONTROLLER_BUTTON_DPAD_RIGHT, SDL_CONTROLLER_BUTTON_A,
        SDL_CONTROLLER_BUTTON_B, SDL_CONTROLLER_BUTTON_Y,
        SDL_CONTROLLER_BUTTON_LEFTSHOULDER, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER
    };
    const smac_pad_button pad_triggers[] = {
        SMAC_PAD_START, SMAC_PAD_DPDOWN, SMAC_PAD_DPRIGHT, SMAC_PAD_A,
        SMAC_PAD_B, SMAC_PAD_Y, SMAC_PAD_LEFTSHOULDER, SMAC_PAD_RIGHTSHOULDER
    };
    for (size_t i = 0; i < sizeof(buttons) / sizeof(buttons[0]); ++i) {
        SDL_Event event = {0};
        event.type = SDL_CONTROLLERBUTTONDOWN;
        event.cbutton.which = 77;
        event.cbutton.button = (Uint8)buttons[i];
        smac_input_handle_sdl(in, &event);
        CHECK(smac_input_next(in, &translated) == 1);
        CHECK(translated.cmd == bindings.pad[pad_triggers[i]]);
        CHECK(smac_input_next(in, &translated) == 0);
    }
    for (int right = 0; right < 2; ++right) {
        SDL_Event event = {0};
        event.type = SDL_MOUSEBUTTONDOWN;
        event.button.button = right ? SDL_BUTTON_RIGHT : SDL_BUTTON_LEFT;
        event.button.x = 120;
        event.button.y = 140;
        smac_input_handle_sdl(in, &event);
        CHECK(smac_input_next(in, &translated) == 1);
        CHECK(translated.cmd == (right ? SMAC_CMD_CONTEXT : SMAC_CMD_SELECT));
        CHECK(translated.x == 120 && translated.y == 140);
        CHECK(smac_input_next(in, &translated) == 0);
    }

    SDL_Event syn_motion = {0};
    syn_motion.type = SDL_MOUSEMOTION;
    syn_motion.motion.which = SDL_TOUCH_MOUSEID;
    syn_motion.motion.x = 120;
    syn_motion.motion.y = 140;
    smac_input_handle_sdl(in, &syn_motion);

    SDL_Event syn_btn = {0};
    syn_btn.type = SDL_MOUSEBUTTONDOWN;
    syn_btn.button.which = SDL_TOUCH_MOUSEID;
    syn_btn.button.button = SDL_BUTTON_LEFT;
    syn_btn.button.x = 120;
    syn_btn.button.y = 140;
    smac_input_handle_sdl(in, &syn_btn);

    smac_input_event out = {0};
    CHECK(smac_input_next(in, &out) == 0);

    SDL_Event real_finger_down = {0};
    real_finger_down.type = SDL_FINGERDOWN;
    real_finger_down.tfinger.fingerId = 42;
    real_finger_down.tfinger.x = 0.5f;
    real_finger_down.tfinger.y = 0.5f;
    real_finger_down.tfinger.timestamp = 100u;
    smac_input_handle_sdl(in, &real_finger_down);

    SDL_Event real_finger_up = {0};
    real_finger_up.type = SDL_FINGERUP;
    real_finger_up.tfinger.fingerId = 42;
    real_finger_up.tfinger.x = 0.5f;
    real_finger_up.tfinger.y = 0.5f;
    real_finger_up.tfinger.timestamp = 180u;
    smac_input_handle_sdl(in, &real_finger_up);

    CHECK(smac_input_next(in, &out) == 1 && out.cmd == SMAC_CMD_SELECT);
    CHECK(smac_input_next(in, &out) == 0);

    smac_input_destroy(in);
}

int main(void)
{
    smac_rules rules;
    init_matrix_rules(&rules);

    verify_renderer_parity_matrix(&rules);

    uint64_t h_kb = 0, h_pad = 0, h_touch = 0, h_sdl_touch = 0;
    smac_ui_screen s_kb = SMAC_UI_SCREEN_MAP, s_pad = SMAC_UI_SCREEN_MAP;
    smac_ui_screen s_touch = SMAC_UI_SCREEN_MAP, s_sdl_touch = SMAC_UI_SCREEN_MAP;
    uint32_t t_kb = 0, t_pad = 0, t_touch = 0, t_sdl_touch = 0;
    int32_t p_kb = 0, p_pad = 0, p_touch = 0, p_sdl_touch = 0;
    run_button_trace(&rules, 0, &h_kb, &s_kb, &t_kb, &p_kb);
    run_button_trace(&rules, 1, &h_pad, &s_pad, &t_pad, &p_pad);
    run_button_trace(&rules, 2, &h_touch, &s_touch, &t_touch, &p_touch);
    run_button_trace(&rules, 3, &h_sdl_touch, &s_sdl_touch, &t_sdl_touch, &p_sdl_touch);

    CHECK(p_kb == p_pad && p_pad == p_touch && p_touch == p_sdl_touch);
    CHECK(h_kb == h_pad && h_pad == h_touch && h_touch == h_sdl_touch);
    CHECK(s_kb == s_pad && s_pad == s_touch && s_touch == s_sdl_touch && s_kb == SMAC_UI_SCREEN_MAP);
    CHECK(t_kb == 2u && t_pad == 2u && t_touch == 2u && t_sdl_touch == 2u);

    verify_sdl_adapter();
    smac_rules_free(&rules);
    SDL_Quit();

#ifdef SMAC_NO_SDL_BACKENDS
    printf("parity_matrix: software & kb/pad/pure-touch/sdl-touch hash %016llx ok\n", (unsigned long long)h_kb);
#else
    printf("parity_matrix: soft/gles2 & kb/pad/pure-touch/sdl-touch hash %016llx ok\n", (unsigned long long)h_kb);
#endif
    return EXIT_SUCCESS;
}
