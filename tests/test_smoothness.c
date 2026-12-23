/* SPDX-License-Identifier: GPL-3.0-or-later */
#define _POSIX_C_SOURCE 200809L

#define SDL_MAIN_HANDLED
#include <SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "render/render.h"
#include "ui/internal.h"

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "%s:%d: %s: %s\n", __FILE__, __LINE__, __func__, #expr); \
    exit(EXIT_FAILURE); \
} } while (0)
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

enum { WIDTH = 320, HEIGHT = 240 };
typedef uint32_t map_frame[WIDTH * HEIGHT];

static void init_render_world(smac_world *w, size_t unit_count, size_t base_count)
{
    *w = (smac_world){
        .axis_x = 80, .axis_y = 40, .tile_count = 40 * 40,
        .unit_count = unit_count, .unit_cap = unit_count,
        .base_count = base_count, .base_cap = base_count, .active_faction = 1
    };
    w->tiles = calloc(w->tile_count, sizeof *w->tiles);
    w->units = calloc(unit_count, sizeof *w->units);
    w->bases = base_count ? calloc(base_count, sizeof *w->bases) : NULL;
    CHECK(w->tiles && w->units && (!base_count || w->bases));
    w->factions[1] = (smac_sim_faction){.active = 1, .is_human = 1, .hotseat_seat = 1};
    w->factions[2].active = 1;
    smac_rng_seed(&w->rng, 12345);
    for (size_t i = 0; i < w->tile_count; ++i)
        w->tiles[i] = (smac_sim_tile){.altitude_level = 3, .contour = 64,
                                      .visibility_mask = 0x06, .owner = -1};
}

static smac_sim_unit unit_at(uint32_t id, uint8_t faction, int16_t x, int16_t y)
{
    return (smac_sim_unit){
        .id = id, .alive = 1, .faction_id = faction, .x = x, .y = y,
        .hp = 10, .max_hp = 10, .moves_thirds = 3, .max_moves_thirds = 3,
        .home_base_id = -1
    };
}

static void check_terrain_frame(const smac_world *w, smac_iso_assets *cached,
                                smac_iso_assets *uncached, const smac_iso_camera *cam,
                                int x, int y, const char *phase, size_t step)
{
    map_frame a, b;
    CHECK(smac_iso_render_world(w, cached, cam, 1, x, y, a, WIDTH, HEIGHT) == 0);
    CHECK(smac_iso_render_world(w, uncached, cam, 1, x, y, b, WIDTH, HEIGHT) == 0);
    CHECK(cached->terrain_cache_valid && !uncached->terrain_cache_valid);
    if (memcmp(a, b, sizeof a) != 0) {
        size_t i = 0;
        while (a[i] == b[i]) ++i;
        fprintf(stderr, "Terrain parity (%s, step %zu) differs at (%zu, %zu)\n",
                phase, step, i % WIDTH, i / WIDTH);
        exit(EXIT_FAILURE);
    }
}

static void test_terrain_cache(void)
{
    smac_world w;
    init_render_world(&w, 3, 2);
    for (size_t i = 0; i < w.tile_count; ++i) {
        smac_sim_tile *t = &w.tiles[i];
        unsigned col = (unsigned)i % 40u, row = (unsigned)i / 40u;
        t->altitude_level = (uint8_t)(2 + (col + 2 * row) % 4);
        t->contour = (uint8_t)(20 * t->altitude_level - 4 + row % 7);
        t->rainfall_raw = (uint8_t)((col + row) % 3);
        t->owner = col < 2 || col >= 39 ? 1 : 2;
        t->items = col % 3 == 0 ? SMAC_ITEM_ROAD | SMAC_ITEM_MAGTUBE :
                   col % 3 == 1 ? SMAC_ITEM_ROAD : SMAC_ITEM_FUNGUS;
    }
    w.bases[0] = (smac_sim_base){.id = 1, .alive = 1, .faction_id = 1,
                                 .x = 2, .y = 18, .pop_size = 3, .name = "East"};
    w.bases[1] = (smac_sim_base){.id = 2, .alive = 1, .faction_id = 2,
                                 .x = 2, .y = 20, .pop_size = 2, .name = "West"};
    w.units[0] = unit_at(1, 1, 76, 20);
    w.units[1] = unit_at(2, 2, 78, 20);
    w.units[2] = unit_at(3, 2, 72, 24);
    for (size_t i = 0; i < w.base_count; ++i)
        smac_world_tile_at(&w, w.bases[i].x, w.bases[i].y)->items |= SMAC_ITEM_BASE;
    for (size_t i = 0; i < w.unit_count; ++i)
        smac_world_tile_at(&w, w.units[i].x, w.units[i].y)->items |= SMAC_ITEM_UNIT;
    CHECK(smac_world_tile_in_sight(&w, 78, 20, 1));
    CHECK(smac_world_tile_visible(&w, 72, 24, 1));
    CHECK(!smac_world_tile_in_sight(&w, 72, 24, 1));

    smac_iso_assets cached, uncached;
    smac_iso_assets_init(&cached);
    smac_iso_assets_init(&uncached);
    cached.terrain_cache_disabled = 0;
    uncached.terrain_cache_disabled = 1;
    smac_iso_camera cam = {.center_y = 20, .tile_w = 80, .tile_h = 40, .elev_px = 10};
    CHECK((w.axis_x / 2 * cam.tile_w) % 6 != 0);

    check_terrain_frame(&w, &cached, &uncached, &cam, 0, 20, "initial", 0);
    const int pans[][2] = {{12, 0}, {-12, 0}, {8, 6}, {-10, -7}};
    for (size_t i = 0; i < COUNT(pans); ++i) {
        cam.pan_px_x += pans[i][0];
        cam.pan_px_y += pans[i][1];
        check_terrain_frame(&w, &cached, &uncached, &cam, 0, 20, "pan", i);
    }
    const int seam[][2] = {{0, 0}, {78, 0}, {0, 0}, {0, -40}, {78, 0}, {0, -40}};
    cam.pan_px_y = 0;
    for (size_t i = 0; i < COUNT(seam); ++i) {
        cam.center_x = seam[i][0];
        cam.pan_px_x = seam[i][1];
        check_terrain_frame(&w, &cached, &uncached, &cam, 0, 20, "seam", i);
    }

    cam.anim_enabled = 1;
    const int cursors[][2] = {{0, 20}, {78, 20}, {76, 20}, {0, 38}, {0, 40}};
    for (unsigned tick = 0; tick <= 4; tick += 4) {
        cam.anim_tick = tick;
        for (size_t i = 0; i < COUNT(cursors); ++i)
            check_terrain_frame(&w, &cached, &uncached, &cam, cursors[i][0],
                                cursors[i][1], "cursor", tick + i);
    }
    const uint16_t widths[] = {80, 96, 64};
    for (size_t i = 0; i < COUNT(widths); ++i) {
        cam.tile_w = widths[i];
        cam.tile_h = widths[i] / 2;
        cam.elev_px = widths[i] / 8;
        check_terrain_frame(&w, &cached, &uncached, &cam, 0, 20, "zoom", i);
    }
    for (unsigned tick = 0; tick <= 12; tick += 6) {
        cam.anim_tick = tick;
        check_terrain_frame(&w, &cached, &uncached, &cam, 0, 20, "water", tick);
    }
    smac_sim_tile *tile = smac_world_tile_at(&w, 0, 20);
    tile->altitude_level = 5;
    tile->contour = 99;
    check_terrain_frame(&w, &cached, &uncached, &cam, 0, 20, "elevation", 0);
    tile->visibility_mask &= (uint8_t)~(1u << 1);
    check_terrain_frame(&w, &cached, &uncached, &cam, 0, 20, "exploration", 0);
    w.units[0].alive = 0;
    CHECK(!smac_world_tile_in_sight(&w, 78, 20, 1));
    check_terrain_frame(&w, &cached, &uncached, &cam, 0, 20, "sight", 0);

    smac_iso_assets_free(&uncached);
    smac_iso_assets_free(&cached);
    smac_world_free(&w);
}

static void install_cube(smac_iso_assets *assets)
{
    smac_cvr *model = &assets->models[SMAC_ISO_MODEL_INFANTRY];
    *model = (smac_cvr){
        .version = 1, .palette = {.start_index = 1, .color_count = 255},
        .frame_count = 2, .object_count = 1, .lod_count = 1,
        .voxel_count = 8, .frame_count_total = 2
    };
    model->objects = calloc(model->object_count, sizeof *model->objects);
    model->lods = calloc(model->lod_count, sizeof *model->lods);
    model->voxels = calloc(model->voxel_count, sizeof *model->voxels);
    model->frames = calloc(model->frame_count_total, sizeof *model->frames);
    CHECK(model->objects && model->lods && model->voxels && model->frames);
    model->objects[0].lod_count = 1;
    model->lods[0] = (smac_cvr_lod){.voxel_scale = 1, .dims = {2, 2, 2}, .voxel_count = 8};
    model->frames[0] = (smac_cvr_frame){.matrix = {1, 0, 0, 0, 1, 0, 0, 0, 1}};
    model->frames[1] = (smac_cvr_frame){
        .translation = {0.25f, 0, 0.125f},
        .matrix = {0.96f, -0.28f, 0, 0.28f, 0.96f, 0, 0, 0, 1}
    };
    for (int i = 0; i < 8; ++i)
        model->voxels[i] = (smac_cvr_voxel){
            .x = i & 1, .y = (i >> 1) & 1, .z = i >> 2, .color_index = (uint8_t)(149 + i)
        };
    for (size_t i = 0; i < sizeof model->palette.rgb; ++i)
        model->palette.rgb[i] = (uint8_t)(64 + i % 160);
    for (size_t i = 0; i < sizeof model->palette.shade_index; ++i)
        model->palette.shade_index[i] = (uint8_t)(i % SMAC_CVR_PALETTE_COLORS);
    assets->has_model[SMAC_ISO_MODEL_INFANTRY] = 1;
}

static void test_voxel_cache(void)
{
    smac_iso_assets assets;
    smac_iso_assets_init(&assets);
    install_cube(&assets);
    const smac_cvr *model = &assets.models[SMAC_ISO_MODEL_INFANTRY];
    smac_voxel_sprite first = {0}, repeat = {0}, second = {0};
    const uint32_t rgb = 0xd06020;
    CHECK(smac_voxel_rasterize(model, 0, 45, rgb, 32, 24, &first) == 0);
    CHECK(smac_voxel_rasterize(model, 0, 45, rgb, 32, 24, &repeat) == 0);
    CHECK(smac_voxel_rasterize(model, 1, 45, rgb, 32, 24, &second) == 0);
    CHECK(memcmp(first.rgba, repeat.rgba, 32 * 24 * sizeof *first.rgba) == 0);
    CHECK(memcmp(first.rgba, second.rgba, 32 * 24 * sizeof *first.rgba) != 0);
    smac_voxel_sprite_free(&second);
    smac_voxel_sprite_free(&repeat);
    smac_voxel_sprite_free(&first);

    smac_voxel_cache cache;
    smac_voxel_cache_init(&cache);
    CHECK(smac_voxel_cache_peek(&cache, 1, 0, 1, rgb, 32, 24) == NULL);
    CHECK(cache.count == 0);
    const smac_voxel_sprite *hit = smac_voxel_cache_get(&cache, 1, model, 0, 1, rgb, 32, 24);
    CHECK(hit && smac_voxel_cache_peek(&cache, 1, 0, 1, rgb, 32, 24) == hit);
    CHECK(smac_voxel_cache_peek(&cache, 1, 1, 1, rgb, 32, 24) == NULL);
    smac_voxel_cache_free(&cache);

    smac_world w;
    init_render_world(&w, 2, 0);
    w.units[0] = unit_at(1, 1, 38, 20);
    w.units[1] = unit_at(2, 1, 42, 20);
    smac_iso_camera cam = {.center_x = 40, .center_y = 20, .anim_tick = 6};
    assets.voxel_bake_budget = 1;
    map_frame fb, baked;
    for (unsigned i = 0; i < 3; ++i) {
        CHECK(smac_iso_render_world(&w, &assets, &cam, 1, -1, -1, fb, WIDTH, HEIGHT) == 0);
        CHECK(assets.voxel_cache.count == (i == 0 ? 1u : 2u));
        CHECK(assets.voxel_bakes_this_frame == (i < 2 ? 1 : 0));
        CHECK(assets.voxel_bake_deferred == (i == 0));
        if (i == 1) memcpy(baked, fb, sizeof fb);
        if (i == 2) CHECK(memcmp(baked, fb, sizeof fb) == 0);
    }
    smac_iso_assets_free(&assets);
    smac_world_free(&w);
}

static void fill_pixels(uint32_t *p, size_t n)
{
    for (size_t i = 0; i < n; ++i)
        p[i] = (uint32_t)(i * 2654435761u);
}

static void test_renderer_resize_and_cached(void)
{
    const size_t cap = 640u * 480u;
    uint32_t *pixels = malloc(cap * sizeof *pixels);
    uint32_t *out = malloc(cap * sizeof *out);
    CHECK(pixels && out);
    struct smac_renderer *r = smac_renderer_create(SMAC_RENDER_SOFT, NULL, 320, 240, 0);
    CHECK(r);
    struct smac_scene scene;
    smac_scene_test_pattern(&scene, 320, 240);
    CHECK(smac_renderer_draw(r, &scene) == 0);
    CHECK(smac_renderer_readback(r, out, 320u * 240u) == 0);
    CHECK(smac_renderer_resize(r, 640, 480) == 0);
    CHECK(smac_renderer_resize(r, 400, 300) == 0);
    CHECK(smac_renderer_resize(r, 0, 100) == -1);
    fill_pixels(pixels, 400u * 300u);
    CHECK(smac_renderer_draw_rgba(r, pixels, 400, 300) == 0);
    CHECK(smac_renderer_present_cached(r) == 0);
    CHECK(smac_renderer_readback(r, out, 400u * 300u) == 0);
    for (size_t i = 0; i < 400u * 300u; ++i)
        CHECK(out[i] == (pixels[i] | 0xffu));
    smac_renderer_destroy(r);
#if defined(__linux__) && !defined(SMAC_NO_SDL_BACKENDS)
    CHECK(SDL_Init(SDL_INIT_VIDEO) == 0);
    SDL_Window *window = SDL_CreateWindow("smoothness", SDL_WINDOWPOS_UNDEFINED,
        SDL_WINDOWPOS_UNDEFINED, 640, 480,
        SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN);
    CHECK(window);
    struct smac_renderer *soft = smac_renderer_create(SMAC_RENDER_SOFT, NULL, 320, 240, 0);
    struct smac_renderer *gles = smac_renderer_create(SMAC_RENDER_GLES2, window, 320, 240, 0);
    CHECK(soft && gles);
    uint32_t *other = malloc(cap * sizeof *other);
    CHECK(other);
    const unsigned sizes[][2] = {{320, 240}, {640, 480}, {400, 300}};
    for (size_t i = 0; i < COUNT(sizes); ++i) {
        unsigned width = sizes[i][0], height = sizes[i][1];
        size_t n = (size_t)width * height;
        if (i) {
            SDL_SetWindowSize(window, (int)width, (int)height);
            CHECK(smac_renderer_resize(soft, width, height) == 0);
            CHECK(smac_renderer_resize(gles, width, height) == 0);
        }
        if (i == 2) {
            CHECK(smac_renderer_resize(soft, 0, 100) == -1);
            CHECK(smac_renderer_resize(gles, 0, 100) == -1);
        }
        fill_pixels(pixels, n);
        CHECK(smac_renderer_draw_rgba(soft, pixels, width, height) == 0);
        CHECK(smac_renderer_readback(soft, out, n) == 0);
        CHECK(smac_renderer_present_cached(soft) == 0);
        CHECK(smac_renderer_draw_rgba(gles, pixels, width, height) == 0);
        CHECK(smac_renderer_readback(gles, other, n) == 0);
        CHECK(smac_renderer_present_cached(gles) == 0);
        if (memcmp(out, other, n * sizeof *out) != 0) {
            fprintf(stderr, "resize parity fail %ux%u\n", width, height);
            exit(EXIT_FAILURE);
        }
    }
    free(other);
    smac_renderer_destroy(gles);
    smac_renderer_destroy(soft);
    SDL_DestroyWindow(window);
    SDL_Quit();
#endif
    free(out);
    free(pixels);
}

static void test_glide_zoom_and_move_fx(void)
{
    smac_world w;
    init_render_world(&w, 1, 0);
    w.units[0] = unit_at(1, 1, 38, 20);
    smac_iso_assets assets;
    smac_iso_assets_init(&assets);
    install_cube(&assets);
    smac_ui_state ui;
    smac_ui_init(&ui, &w, NULL, WIDTH, HEIGHT);
    ui.cam_smooth_enabled = 1;
    uint64_t wh0 = smac_world_hash(&w);
    smac_rng rng0 = w.rng;
    smac_ui_center_on(&ui, &w, 44, 24);
    CHECK(ui.cam_glide_x != 0.0f || ui.cam_glide_y != 0.0f);
    CHECK(ui.disp_glide_px_x != 0 || ui.disp_glide_px_y != 0);
    for (int i = 0; i < 64 && (ui.cam_glide_x != 0.0f || ui.cam_glide_y != 0.0f); ++i)
        smac_ui_tick_camera(&ui, &w);
    CHECK(ui.cam_glide_x == 0.0f && ui.cam_glide_y == 0.0f);
    smac_ui_tick_camera(&ui, &w);
    CHECK(ui.disp_glide_px_x == 0 && ui.disp_glide_px_y == 0);
    CHECK(smac_world_hash(&w) == wh0 && memcmp(&w.rng, &rng0, sizeof rng0) == 0);
    int32_t tx0, ty0, tx1, ty1, sx, sy;
    int px = WIDTH / 4, py = HEIGHT / 3;
    CHECK(smac_iso_pick_tile(&w, &ui.cam, 1, WIDTH, HEIGHT, px, py, &tx0, &ty0) == 0);
    CHECK(smac_ui_handle_event(&ui, &w, NULL, &(smac_input_event){
        .cmd = SMAC_CMD_ZOOM_IN, .x = (float)px, .y = (float)py}) == 1);
    CHECK(smac_iso_tile_to_screen(&w, &ui.cam, 1, tx0, ty0, WIDTH, HEIGHT, &sx, &sy) == 0);
    CHECK(abs(sx - px) <= 8 && abs(sy - py) <= 8);
    CHECK(smac_iso_pick_tile(&w, &ui.cam, 1, WIDTH, HEIGHT, px, py, &tx1, &ty1) == 0);
    CHECK(tx0 == tx1 && ty0 == ty1);
    w.units[0].x = 40;
    w.units[0].y = 20;
    wh0 = smac_world_hash(&w);
    smac_ui_center_on(&ui, &w, 40, 20);
    ui.cam_glide_x = ui.cam_glide_y = ui.cam_glide_prev_x = ui.cam_glide_prev_y = 0.0f;
    ui.disp_glide_px_x = ui.disp_glide_px_y = 0;
    smac_ui_record_move_fx(&ui, w.units[0].id, 38, 20, 40, 20);
    ui.anim_prev_progress_ms = 0;
    ui.anim_progress_ms = 90;
    ui.anim_duration_ms = 180;
    map_frame f0, f1, f2;
    ui.render_alpha = 0.0f;
    CHECK(smac_ui_render(&ui, &w, &assets, f0, WIDTH, HEIGHT) == 0);
    ui.render_alpha = 0.5f;
    CHECK(smac_ui_render(&ui, &w, &assets, f1, WIDTH, HEIGHT) == 0);
    ui.render_alpha = 1.0f;
    CHECK(smac_ui_render(&ui, &w, &assets, f2, WIDTH, HEIGHT) == 0);
    CHECK(memcmp(f0, f1, sizeof f0) && memcmp(f1, f2, sizeof f1) && memcmp(f0, f2, sizeof f0));
    CHECK(smac_world_hash(&w) == wh0 && memcmp(&w.rng, &rng0, sizeof rng0) == 0);
    smac_ui_free(&ui);
    smac_iso_assets_free(&assets);
    smac_world_free(&w);
}

static void mouse_event(struct smac_input *in, Uint32 type, int x, int y)
{
    SDL_Event e = {0};
    e.type = type;
    if (type == SDL_MOUSEMOTION) { e.motion.x = x; e.motion.y = y; }
    else { e.button.button = SDL_BUTTON_RIGHT; e.button.x = x; e.button.y = y; }
    smac_input_handle_sdl(in, &e);
}

static void key_event(struct smac_input *in, SDL_Scancode code)
{
    SDL_Event e = {0};
    e.type = SDL_KEYDOWN;
    e.key.keysym.scancode = code;
    smac_input_handle_sdl(in, &e);
}

static void test_desktop_input(void)
{
    struct smac_input *in = smac_input_create(640, 480);
    CHECK(in);
    smac_input_set_desktop_smooth(in, 1);
    smac_input_set_map_mode(in, 1);
    smac_input_event ev;
    mouse_event(in, SDL_MOUSEBUTTONDOWN, 200, 200);
    mouse_event(in, SDL_MOUSEMOTION, 212, 204);
    mouse_event(in, SDL_MOUSEBUTTONUP, 212, 204);
    int pan = 0;
    while (smac_input_next(in, &ev)) {
        CHECK(ev.cmd != SMAC_CMD_CONTEXT);
        if (ev.cmd == SMAC_CMD_PAN) { CHECK(ev.dx < 0 && ev.dy < 0); ++pan; }
    }
    CHECK(pan);
    mouse_event(in, SDL_MOUSEBUTTONDOWN, 200, 200);
    mouse_event(in, SDL_MOUSEMOTION, 201, 201);
    mouse_event(in, SDL_MOUSEBUTTONUP, 201, 201);
    CHECK(smac_input_next(in, &ev) && ev.cmd == SMAC_CMD_CONTEXT);
    CHECK(!smac_input_next(in, &ev));
    key_event(in, SDL_SCANCODE_W);
    key_event(in, SDL_SCANCODE_D);
    smac_input_poll(in);
    CHECK(smac_input_next(in, &ev) && ev.cmd == SMAC_CMD_PAN && ev.dx > 0 && ev.dy < 0);
    CHECK(!smac_input_next(in, &ev));
    smac_input_set_map_mode(in, 0);
    smac_input_poll(in);
    CHECK(!smac_input_next(in, &ev));
    smac_input_set_map_mode(in, 1);
    key_event(in, SDL_SCANCODE_W);
    CHECK(smac_seats_set_active(smac_input_seats(in), 2) == 0);
    smac_input_poll(in);
    CHECK(!smac_input_next(in, &ev));
    CHECK(smac_seats_set_active(smac_input_seats(in), 1) == 0);
    smac_input_set_edge_scroll(in, 1);
    mouse_event(in, SDL_MOUSEMOTION, 2, 240);
    CHECK(smac_input_next(in, &ev) && ev.cmd == SMAC_CMD_CURSOR);
    CHECK(!smac_input_next(in, &ev));
    smac_input_poll(in);
    CHECK(smac_input_next(in, &ev) && ev.cmd == SMAC_CMD_PAN && ev.dx < 0);
    CHECK(!smac_input_next(in, &ev));
    SDL_Event leave = {0};
    leave.type = SDL_WINDOWEVENT;
    leave.window.event = SDL_WINDOWEVENT_LEAVE;
    smac_input_handle_sdl(in, &leave);
    smac_input_poll(in);
    CHECK(!smac_input_next(in, &ev));
    smac_input_set_viewport(in, 320, 240);
    SDL_Event sz = {0};
    sz.type = SDL_WINDOWEVENT;
    sz.window.event = SDL_WINDOWEVENT_SIZE_CHANGED;
    sz.window.data1 = 160;
    sz.window.data2 = 120;
    smac_input_handle_sdl(in, &sz);
    smac_input_set_edge_scroll(in, 1);
    mouse_event(in, SDL_MOUSEMOTION, 80, 60);
    CHECK(smac_input_next(in, &ev) && ev.cmd == SMAC_CMD_CURSOR &&
          ev.x == 80.0f && ev.y == 60.0f);
    CHECK(!smac_input_next(in, &ev));
    mouse_event(in, SDL_MOUSEMOTION, 155, 60);
    CHECK(smac_input_next(in, &ev) && ev.cmd == SMAC_CMD_CURSOR);
    CHECK(!smac_input_next(in, &ev));
    smac_input_poll(in);
    CHECK(smac_input_next(in, &ev) && ev.cmd == SMAC_CMD_PAN && ev.dx > 0);
    CHECK(!smac_input_next(in, &ev));
    key_event(in, SDL_SCANCODE_W);
    smac_input_handle_sdl(in, &leave);
    smac_input_poll(in);
    CHECK(smac_input_next(in, &ev) && ev.cmd == SMAC_CMD_PAN && ev.dy < 0 &&
          !smac_input_next(in, &ev));
    SDL_Event ku = {0};
    ku.type = SDL_KEYUP;
    ku.key.keysym.scancode = SDL_SCANCODE_W;
    smac_input_handle_sdl(in, &ku);
    smac_input_poll(in);
    CHECK(!smac_input_next(in, &ev));
    smac_input_destroy(in);
}

static void test_async_ai_parity(void)
{
    static smac_chassis chassis[] = {{.name = "Foot", .speed = 2}};
    static smac_reactor reactors[] = {{.power = 1}};
    static smac_weapon weapons[] = {{.name = "Colony Pod"}, {.name = "Hand Weapons", .offense = 1}};
    static smac_defense defenses[] = {{.name = "Bare", .defense = 1}};
    static smac_unit_proto units[] = {
        {.name = "Colony Pod", .chassis_name = "Foot", .weapon_name = "Colony Pod", .defense_name = "Bare", .plan = 8, .cost = 2, .preq_idx = SMAC_PREQ_NONE},
        {.name = "Infantry", .chassis_name = "Foot", .weapon_name = "Hand Weapons", .defense_name = "Bare", .cost = 2, .preq_idx = SMAC_PREQ_NONE}
    };
    static smac_faction factions[6];
    static smac_tech techs[] = {{.name = "Synthetic", .id = "Synth", .preq1_idx = SMAC_PREQ_NONE, .preq2_idx = SMAC_PREQ_NONE}};
    static const smac_rules rules = {
        .chassis = chassis, .chassis_count = COUNT(chassis), .reactors = reactors, .reactor_count = COUNT(reactors),
        .weapons = weapons, .weapon_count = COUNT(weapons), .defenses = defenses, .defense_count = COUNT(defenses),
        .units = units, .unit_count = COUNT(units), .factions = factions, .faction_count = COUNT(factions),
        .techs = techs, .tech_count = COUNT(techs)
    };
    smac_map_tile tiles[60];
    for (size_t i = 0; i < COUNT(tiles); ++i)
        tiles[i] = (smac_map_tile){{4u << 5, 0, 0, 1, 0, 0, 0x80, 0xff}};
    smac_map map = {.axis_x = 12, .axis_y = 10, .tiles = tiles, .tile_count = COUNT(tiles)};
    smac_world wa = {0}, wb = {0};
    CHECK(smac_world_init_from_map(&wa, &rules, &map, 123, 0x02) == 0);
    CHECK(smac_world_init_from_map(&wb, &rules, &map, 123, 0x02) == 0);
    smac_ui_state a = {0}, b = {0};
    struct smac_input *in = smac_input_create(WIDTH, HEIGHT);
    CHECK(in);
    smac_seats *seats = smac_input_seats(in);
    smac_input_set_desktop_smooth(in, 1);
    smac_input_set_map_mode(in, 1);
    smac_ui_init(&a, &wa, NULL, WIDTH, HEIGHT);
    smac_ui_init(&b, &wb, seats, WIDTH, HEIGHT);
    a.async_ai_turns = 0;
    b.async_ai_turns = 1;
    CHECK(smac_ui_end_turn_and_advance(&a, &wa, NULL) == 0);
    CHECK(smac_ui_end_turn_and_advance(&b, &wb, seats) == 0);
    CHECK(b.ai_turn_pending == 1);
    CHECK(seats->active_player == 0);
    CHECK(smac_ui_handle_event(&b, &wb, seats, &(smac_input_event){.cmd = SMAC_CMD_SELECT}) == 0);
    key_event(in, SDL_SCANCODE_D);
    smac_input_poll(in);
    smac_input_event ev;
    CHECK(smac_input_next(in, &ev) && ev.cmd == SMAC_CMD_PAN && ev.dx > 0);
    CHECK(smac_ui_handle_event(&b, &wb, seats, &ev) == 1);
    SDL_Event ku = {0};
    ku.type = SDL_KEYUP;
    ku.key.keysym.scancode = SDL_SCANCODE_D;
    smac_input_handle_sdl(in, &ku);
    int steps = 0;
    while (b.ai_turn_pending && steps < 32) {
        CHECK(smac_ui_step_ai_turn(&b, &wb, seats) >= 0);
        ++steps;
    }
    CHECK(!b.ai_turn_pending && steps > 1);
    CHECK(wb.turn == wa.turn && wb.active_faction == wa.active_faction);
    CHECK(smac_world_hash(&wb) == smac_world_hash(&wa));
    for (unsigned f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f)
        wb.factions[f].is_human = 0;
    CHECK(smac_ui_end_turn_and_advance(&b, &wb, seats) == 0);
    int limit_steps = 0;
    while (b.ai_turn_pending && limit_steps < 2 * SMAC_SIM_MAX_FACTIONS + 2) {
        CHECK(smac_ui_step_ai_turn(&b, &wb, seats) >= 0);
        ++limit_steps;
    }
    CHECK(!b.ai_turn_pending && limit_steps <= 2 * SMAC_SIM_MAX_FACTIONS + 2);
    smac_ui_free(&b);
    smac_input_destroy(in);
    smac_ui_free(&a);
    smac_world_free(&wb);
    smac_world_free(&wa);
}

int main(void)
{
    test_terrain_cache();
    test_voxel_cache();
    test_renderer_resize_and_cached();
    test_glide_zoom_and_move_fx();
    test_desktop_input();
    test_async_ai_parity();
    puts("smoothness: ok");
    return 0;
}
