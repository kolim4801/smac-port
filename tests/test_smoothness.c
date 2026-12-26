/* SPDX-License-Identifier: GPL-3.0-or-later */
#define _POSIX_C_SOURCE 200809L

#define SDL_MAIN_HANDLED
#include <SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio/audio.h"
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
    memset(a, 0x5A, sizeof a);
    memset(b, 0x5A, sizeof b);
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

static void test_async_ai_parity(void)
{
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

static void test_live_shimmer_and_zrow_parity(void)
{
    smac_world w;
    init_render_world(&w, 1, 0);
    for (size_t i = 0; i < w.tile_count; ++i) {
        smac_sim_tile *t = &w.tiles[i];
        t->altitude_level = (uint8_t)(1 + i % 2);
        t->contour = (uint8_t)(40 + i % 19);
        if (i % 7 == 0) { t->altitude_level = 5; t->contour = 90; }
        if (i % 11 == 0) t->visibility_mask = 0;
    }
    smac_sim_tile *monolith = smac_world_tile_at(&w, 40, 20);
    CHECK(monolith);
    monolith->items |= SMAC_ITEM_MONOLITH;
    monolith->visibility_mask = 0x02;
    const unsigned ticks[] = {0, 4, 6, 8, 12, 16, 18, 24};
    for (int sprites = 0; sprites < 2; ++sprites) {
        smac_iso_assets cached, uncached;
        smac_iso_assets_init(&cached);
        smac_iso_assets_init(&uncached);
        uncached.terrain_cache_disabled = 1;
        if (sprites) {
            cached.has_terrain_atlases = uncached.has_terrain_atlases = 1;
            for (size_t i = 0; i < SMAC_TER_COUNT; ++i) {
                cached.ter_sprites[i].rgba = malloc(sizeof(uint32_t));
                uncached.ter_sprites[i].rgba = malloc(sizeof(uint32_t));
                CHECK(cached.ter_sprites[i].rgba && uncached.ter_sprites[i].rgba);
                *cached.ter_sprites[i].rgba = *uncached.ter_sprites[i].rgba = 0x8090a0ffu;
                cached.ter_sprites[i].w = cached.ter_sprites[i].h = 1;
                uncached.ter_sprites[i].w = uncached.ter_sprites[i].h = 1;
            }
        }
        smac_iso_camera cam = {.center_x = 40, .center_y = 20, .tile_w = 80,
            .tile_h = 40, .elev_px = 10, .anim_enabled = 1, .clip_h = HEIGHT - 40,
            .hover_valid = 1, .hover_x = 40, .hover_y = 20};
        for (size_t i = 0; i < COUNT(ticks); ++i) {
            cam.anim_tick = ticks[i];
            cam.pan_px_x = (int)i * 3;
            cam.pan_px_y = (int)i * 2;
            cam.hover_x = (int16_t)(40 + (i % 2 ? 2 : 0));
            check_terrain_frame(&w, &cached, &uncached, &cam, 40, 20, "shimmer", i);
            CHECK(cached.zrow_scratch == NULL);
            if (sprites && ticks[i] == 4) CHECK(cached.cache_anim_phase == 0);
        }
        smac_iso_assets_free(&uncached);
        smac_iso_assets_free(&cached);
    }
    smac_world_free(&w);
}

static void test_console_and_minimap_cache_parity(void)
{
    enum { W = 800, H = 600 };
    uint32_t *a = malloc((size_t)W * H * sizeof *a);
    uint32_t *b = malloc((size_t)W * H * sizeof *b);
    CHECK(a && b);
    smac_world w;
    init_render_world(&w, 1, 2);
    w.bases[0] = (smac_sim_base){.id = 1, .alive = 1, .faction_id = 1, .x = 0, .y = 20, .name = "Edge"};
    w.bases[1] = (smac_sim_base){.id = 2, .alive = 1, .faction_id = 1, .x = 40, .y = 20, .name = "Interior"};
    for (size_t i = 0; i < w.base_count; ++i)
        smac_world_tile_at(&w, w.bases[i].x, w.bases[i].y)->items |= SMAC_ITEM_BASE;
    smac_iso_assets assets;
    smac_iso_assets_init(&assets);
    assets.console_bezel.w = 1024;
    assets.console_bezel.h = 257;
    assets.console_bezel.rgba = calloc(1024u * 257u, sizeof(uint32_t));
    CHECK(assets.console_bezel.rgba);
    for (unsigned y = 0; y < 257; ++y)
        for (unsigned x = 0; x < 1024; ++x)
            if ((y >= 60 || (y >= 40 && x % 100 < 15)) &&
                !(y > 100 && y < 180 && x > 300 && x < 450))
                assets.console_bezel.rgba[(size_t)y * 1024 + x] = 0x345678ffu;
    const unsigned sizes[][2] = {{640, 480}, {800, 600}};
    for (size_t i = 0; i < COUNT(sizes); ++i) {
        unsigned width = sizes[i][0], height = sizes[i][1];
        unsigned bh = 257u * width / 1024u;
        size_t bytes = (size_t)width * height * sizeof *a;
        memset(a, 0x42, bytes); memset(b, 0x42, bytes);
        smac_iso_blit_sprite(a, width, height, &assets.console_bezel, 0, (int32_t)(height - bh), width, bh);
        smac_iso_blit_console_bezel(&assets, b, width, height, (int32_t)(height - bh), width, bh);
        CHECK(memcmp(a, b, bytes) == 0);
    }
    smac_ui_state ui = {0};
    smac_ui_init(&ui, &w, NULL, 640, 480);
    ui.show_minimap = 1;
    for (int i = 0; i < 3; ++i) {
        ui.cam.pan_px_x = i * 7;
        ui.cam.pan_px_y = i * 3;
        assets.minimap_valid = 0;
        CHECK(smac_ui_render(&ui, &w, &assets, a, 640, 480) == 0);
        CHECK(assets.console_scaled_rgba && assets.console_opaque_y > 0 && assets.minimap_valid == 1);
        CHECK(smac_ui_render(&ui, &w, &assets, b, 640, 480) == 0);
        CHECK(memcmp(a, b, 640u * 480u * sizeof *a) == 0);
    }
    smac_ui_free(&ui);
    smac_iso_assets_free(&assets);
    smac_world_free(&w);
    free(b); free(a);
}

static void test_dirty_rect_simd_and_video_parity(void)
{
    const unsigned w = 640, h = 480;
    const size_t n = (size_t)w * h;
    uint32_t *pixels = malloc(n * sizeof *pixels), *expected = malloc(n * sizeof *expected);
    uint32_t *out = malloc(n * sizeof *out), *reference = malloc(n * sizeof *reference);
    uint32_t *base = malloc(n * sizeof *base);
    uint32_t *video = malloc(160u * 120u * sizeof *video), *bar = malloc(640u * 20u * sizeof *bar);
    CHECK(pixels && expected && out && reference && base && video && bar);
    fill_pixels(video, 160u * 120u); fill_pixels(bar, 640u * 20u);
    struct smac_renderer *renderers[2] = {smac_renderer_create(SMAC_RENDER_SOFT, NULL, w, h, 0), NULL};
    size_t count = 1;
#if defined(__linux__) && !defined(SMAC_NO_SDL_BACKENDS)
    CHECK(SDL_Init(SDL_INIT_VIDEO) == 0);
    SDL_Window *window = SDL_CreateWindow("dirty parity", SDL_WINDOWPOS_UNDEFINED,
        SDL_WINDOWPOS_UNDEFINED, (int)w, (int)h, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
    CHECK(window);
    renderers[1] = smac_renderer_create(SMAC_RENDER_GLES2, window, w, h, 0);
    CHECK(renderers[1]);
    count = 2;
#endif
    CHECK(renderers[0]);
    const unsigned widths[] = {317, 321, 400};
    for (size_t k = 0; k < COUNT(widths); ++k) {
        fill_pixels(pixels, n);
        memcpy(base, pixels, n * sizeof *base);
        for (size_t i = 0; i < n; ++i) expected[i] = pixels[i] | 0xffu;
        for (unsigned y = 7; y < 24; ++y)
            for (unsigned x = 5; x < 5 + widths[k]; ++x) {
                size_t p = (size_t)y * w + x;
                pixels[p] ^= 0x55aa5500u;
                expected[p] = pixels[p] | 0xffu;
            }
        for (size_t j = 0; j < count; ++j) {
            struct smac_renderer *r = renderers[j];
            CHECK(smac_renderer_draw_rgba_rect(r, NULL, w, h, 0, 0, 1, 1) == -1);
            CHECK(smac_renderer_draw_rgba_rect(r, pixels, w, h, 0, 0, 0, 1) == -1);
            CHECK(smac_renderer_draw_rgba_rect(r, pixels, w, h, 0, 0, 1, 0) == -1);
            CHECK(smac_renderer_draw_rgba_rect(r, pixels, w, h, w - 1, 0, 2, 1) == -1);
            CHECK(smac_renderer_draw_rgba_rect(r, pixels, w, h, 0, h - 1, 1, 2) == -1);
            CHECK(smac_renderer_draw_rgba_rect(r, pixels, w - 1, h, 0, 0, 1, 1) == -1);
            CHECK(smac_renderer_draw_rgba_rect(r, pixels, w, h - 1, 0, 0, 1, 1) == -1);
            CHECK(smac_renderer_draw_rgba(r, base, w, h) == 0);
            CHECK(smac_renderer_draw_rgba_rect(r, pixels, w, h, 5, 7, widths[k], 17) == 0);
            CHECK(smac_renderer_readback(r, out, n) == 0);
            CHECK(smac_renderer_present_cached(r) == 0);
            CHECK(memcmp(out, expected, n * sizeof *out) == 0);
            if (j == 0) memcpy(reference, out, n * sizeof *out);
            else CHECK(memcmp(out, reference, n * sizeof *out) == 0);
        }
    }
    for (size_t mode = 0; mode < 3; ++mode) {
        for (size_t j = 0; j < count; ++j) {
            struct smac_renderer *r = renderers[j];
            CHECK(smac_renderer_draw_video(r, NULL, 160, 120, 0, 0, 160, 120, NULL, 0) == -1);
            CHECK(smac_renderer_draw_video(r, video, 0, 120, 0, 0, 160, 120, NULL, 0) == -1);
            CHECK(smac_renderer_draw_video(r, video, 160, 120, 0, 0, 0, 120, NULL, 0) == -1);
            CHECK(smac_renderer_draw_video(r, video, 160, 120, 0, 0, 160, 120, NULL, 20) == -1);
            CHECK(smac_renderer_draw_video(r, video, 160, 120, 0, 0, 160, 120, bar, h + 1) == -1);
            CHECK(smac_renderer_draw_video(r, video, 160, 120, 0, 0,
                mode == 0 ? 160 : 320, mode == 0 ? 120 : 240, bar, mode == 1 ? 20 : 0) == 0);
            CHECK(smac_renderer_readback(r, out, n) == 0);
            CHECK(smac_renderer_present_cached(r) == 0);
            if (j == 0) memcpy(reference, out, n * sizeof *out);
            else CHECK(memcmp(out, reference, n * sizeof *out) == 0);
        }
    }
    for (size_t j = 0; j < count; ++j) smac_renderer_destroy(renderers[j]);
#if defined(__linux__) && !defined(SMAC_NO_SDL_BACKENDS)
    SDL_DestroyWindow(window);
    SDL_Quit();
#endif
    free(bar); free(video); free(base); free(reference); free(out); free(expected); free(pixels);
}

struct lock_probe { int depth; int max_depth; unsigned locks; unsigned unlocks; };

static void probe_lock(void *user)
{
    struct lock_probe *p = user;
    CHECK(p->depth == 0);
    ++p->depth;
    if (p->depth > p->max_depth) p->max_depth = p->depth;
    ++p->locks;
}

static void probe_unlock(void *user)
{
    struct lock_probe *p = user;
    CHECK(p->depth == 1);
    --p->depth;
    ++p->unlocks;
}

static void test_audio_lock_hook(void)
{
    smac_audio_engine a, b;
    struct lock_probe p = {0};
    int16_t samples[512], pcm_a[512], pcm_b[512], pcm_b2[256];
    for (size_t i = 0; i < COUNT(samples); ++i) samples[i] = (int16_t)(i * 31);
    smac_audio_init(&a, NULL, 123);
    smac_audio_init(&b, NULL, 123);
    smac_audio_set_lock(&b, probe_lock, probe_unlock, &p);
    smac_audio_engine *engines[] = {&a, &b};
    const smac_audio_cue cues[] = {SMAC_AUDIO_CUE_MENU_CLICK, SMAC_AUDIO_CUE_BATTLE_A, SMAC_AUDIO_CUE_BATTLE_B};
    for (size_t i = 0; i < COUNT(engines); ++i) {
        smac_audio_engine *e = engines[i];
        for (size_t j = 0; j < COUNT(cues); ++j)
            CHECK(smac_audio_register_pcm(e, smac_audio_cue_hash(cues[j]), samples, COUNT(samples), 22050, 1) == 0);
        CHECK(smac_audio_play_cue(e, SMAC_AUDIO_CUE_MENU_CLICK) == 0);
        CHECK(smac_audio_play_battle(e) == 0);
        CHECK(smac_audio_queue_speech_pcm(e, 1, samples, COUNT(samples), 22050, 1, 0) == 0);
        smac_audio_skip_speech(e);
        CHECK(smac_audio_queue_speech_pcm(e, 2, samples, COUNT(samples), 22050, 1, 0) == 0);
        smac_audio_clear_speech(e);
        smac_audio_stop_music(e);
    }
    CHECK(smac_audio_mix(&a, pcm_a, 256) == 256);
    CHECK(smac_audio_mix(&b, pcm_b, 256) == 256);
    CHECK(p.locks > 0 && p.locks == p.unlocks && p.depth == 0 && p.max_depth == 1);
    CHECK(memcmp(pcm_a, pcm_b, sizeof pcm_a) == 0);
    unsigned locks = p.locks;
    /* Simulate the external audio lock without invoking the configured hook. */
    p.depth = 1;
    CHECK(smac_audio_mix_locked(&b, pcm_b2, 128) == 128);
    p.depth = 0;
    CHECK(p.locks == locks && p.locks == p.unlocks);
    smac_audio_free(&b);
    smac_audio_free(&a);
    CHECK(p.depth == 0 && p.locks == p.unlocks);
}

static void test_trackpad_hover_and_zoom_interp(void)
{
    struct smac_input *in = smac_input_create(640, 480);
    CHECK(in);
    smac_input_set_desktop_smooth(in, 1);
    smac_input_set_map_mode(in, 1);
    SDL_Event wheel = {0};
    smac_input_event ev;
    wheel.type = SDL_MOUSEWHEEL;
    wheel.wheel.y = 1;
    smac_input_handle_sdl(in, &wheel);
    CHECK(smac_input_next(in, &ev) && ev.cmd == SMAC_CMD_ZOOM_IN);
    CHECK(!smac_input_next(in, &ev));
#if SDL_VERSION_ATLEAST(2, 0, 18)
    wheel.wheel.y = 0;
    wheel.wheel.preciseY = 0.25f;
    smac_input_handle_sdl(in, &wheel);
    CHECK(!smac_input_next(in, &ev));
    smac_input_handle_sdl(in, &wheel);
    CHECK(smac_input_next(in, &ev) && ev.cmd == SMAC_CMD_ZOOM_IN);
    CHECK(!smac_input_next(in, &ev));
    wheel.wheel.preciseX = 0.5f;
    wheel.wheel.preciseY = -0.25f;
    smac_input_handle_sdl(in, &wheel);
    CHECK(smac_input_next(in, &ev) && ev.cmd == SMAC_CMD_PAN && ev.dx > 0 && ev.dy > 0);
    CHECK(!smac_input_next(in, &ev));
    wheel.wheel.preciseY = 0.0f;
    wheel.wheel.direction = SDL_MOUSEWHEEL_FLIPPED;
    smac_input_handle_sdl(in, &wheel);
    CHECK(smac_input_next(in, &ev) && ev.cmd == SMAC_CMD_PAN && ev.dx < 0);
    CHECK(!smac_input_next(in, &ev));
#endif
    smac_world w;
    init_render_world(&w, 1, 0);
    w.units[0] = unit_at(1, 1, 40, 20);
    smac_ui_state ui = {0};
    smac_ui_init(&ui, &w, NULL, 640, 480);
    ui.cam_smooth_enabled = 1;
    uint64_t hash = smac_world_hash(&w);
    smac_rng rng = w.rng;
    CHECK(smac_ui_handle_event(&ui, &w, NULL, &(smac_input_event){
        .cmd = SMAC_CMD_ZOOM, .zoom = 1.13f, .x = 320, .y = 160}) == 1);
    CHECK(ui.cam.tile_w >= 40 && ui.cam.tile_w <= 128 && ui.cam.tile_w % 4 == 0);
    CHECK(ui.cam.tile_h == ui.cam.tile_w / 2 && ui.cam.tile_h % 2 == 0);
    uint32_t *frame = calloc(640u * 480u, sizeof *frame);
    CHECK(frame);
    CHECK(smac_iso_render_world(&w, NULL, &ui.cam, 1, -1, -1, frame, 640, 480) == 0);
    CHECK(ui.cam_zoom_tw > 0.0f);
    for (int i = 0; i < 64 && ui.cam_zoom_tw > 0.0f; ++i) smac_ui_tick_camera(&ui, &w);
    CHECK(ui.cam_zoom_tw == 0.0f);
    CHECK(smac_world_hash(&w) == hash && memcmp(&w.rng, &rng, sizeof rng) == 0);
    smac_input_event cursor = {.cmd = SMAC_CMD_CURSOR, .x = 320, .y = 160};
    CHECK(smac_ui_handle_event(&ui, &w, NULL, &cursor) == 1 && ui.hover_valid == 1);
    cursor.x += 1;
    CHECK(smac_ui_handle_event(&ui, &w, NULL, &cursor) == 0 && ui.hover_valid == 1);
    CHECK(smac_world_hash(&w) == hash && memcmp(&w.rng, &rng, sizeof rng) == 0);
    (void)smac_ui_handle_event(&ui, &w, NULL, &(smac_input_event){.cmd = SMAC_CMD_CURSOR_RIGHT});
    CHECK(ui.hover_valid == 0);
    free(frame);
    smac_ui_free(&ui);
    smac_world_free(&w);
    smac_input_destroy(in);
}

static void test_sliced_ai_and_move_fx_parity(void)
{
    smac_map_tile tiles[240];
    for (size_t i = 0; i < COUNT(tiles); ++i)
        tiles[i] = (smac_map_tile){{4u << 5, 0, 0, 1, 0, 0, 0x80, 0xff}};
    smac_map map = {.axis_x = 24, .axis_y = 20, .tiles = tiles, .tile_count = COUNT(tiles)};
    smac_world worlds[3] = {{0}};
    smac_ui_state ui[3] = {{0}};
    for (size_t k = 0; k < COUNT(worlds); ++k) {
        smac_world *w = &worlds[k];
        CHECK(smac_world_init_from_map(w, &rules, &map, 123, 0x02) == 0);
        CHECK(smac_editor_place_base(w, 2, 12, 10, "AI", 2, NULL) == 0);
        CHECK(smac_editor_spawn_unit(w, 1, 1, 10, 10, 1, NULL) == 0);
        for (int i = 0; i < 16; ++i)
            CHECK(smac_editor_spawn_unit(w, 2, 1, 12 + 2 * (i % 4), 10 + 2 * (i / 4), 1, NULL) == 0);
        smac_ui_init(&ui[k], w, NULL, 640, 480);
        smac_ui_center_on(&ui[k], w, 12, 10);
        ui[k].async_ai_turns = k != 0;
    }
    ui[2].cam_smooth_enabled = 1;
    ui[2].ai_move_anim_enabled = 1;
    CHECK(smac_ui_end_turn_and_advance(&ui[0], &worlds[0], NULL) == 0);
    for (size_t k = 1; k < COUNT(worlds); ++k) {
        CHECK(smac_ui_end_turn_and_advance(&ui[k], &worlds[k], NULL) == 0);
        int steps = 0, visible = 0;
        while (ui[k].ai_turn_pending && steps < 1000) {
            CHECK(smac_ui_step_ai_turn(&ui[k], &worlds[k], NULL) >= 0);
            ++steps;
            if (ui[k].anim_unit_id) {
                CHECK(ui[k].anim_duration_ms == 90);
                visible = 1;
                ui[k].anim_progress_ms = 90;
                ui[k].anim_unit_id = 0;
                ui[k].anim_progress_ms = 0;
            }
        }
        CHECK(!ui[k].ai_turn_pending && steps > 2);
        if (k == 2) CHECK(visible);
        CHECK(worlds[k].turn == worlds[0].turn);
        CHECK(smac_world_hash(&worlds[k]) == smac_world_hash(&worlds[0]));
        CHECK(memcmp(&worlds[k].rng, &worlds[0].rng, sizeof worlds[0].rng) == 0);
    }
    for (size_t k = 0; k < COUNT(worlds); ++k) {
        smac_ui_free(&ui[k]);
        smac_world_free(&worlds[k]);
    }
}


static void test_vfs_hash_and_audio_preload(void)
{
    CHECK(smac_vfs_path_hash(NULL) == 0 && smac_vfs_path_hash("") == 0);
    uint64_t hash = smac_vfs_path_hash("fx/click.wav");
    CHECK(hash == smac_vfs_path_hash("FX\\Click.WAV"));
    CHECK(hash == smac_audio_path_hash("fx/click.wav"));
    CHECK(!smac_vfs_find_by_hash(NULL, 1));
    CHECK(!smac_audio_find_vfs_by_hash(NULL, 1));
    smac_audio_engine a, b;
    struct lock_probe p = {0};
    int16_t ramp[64], out_a[256], out_b[256];
    for (size_t i = 0; i < COUNT(ramp); ++i) {
        const int16_t values[] = {0, 10000, 0, -10000};
        ramp[i] = values[i % COUNT(values)];
    }
    smac_audio_init(&a, NULL, 123);
    smac_audio_init(&b, NULL, 123);
    CHECK(smac_audio_preload_sample_pinned(&b, 0, 1) == -1);
    smac_audio_set_lock(&b, probe_lock, probe_unlock, &p);
    smac_audio_engine *engines[] = {&a, &b};
    for (size_t i = 0; i < COUNT(engines); ++i) {
        smac_audio_engine *e = engines[i];
        CHECK(smac_audio_register_pcm(e, hash, ramp, COUNT(ramp), 22050, 1) == 0);
        CHECK(smac_audio_register_pcm(e, hash + 1, ramp, COUNT(ramp), 44100, 1) == 0);
        CHECK(smac_audio_play_wav_hash(e, hash, 0, 255) == 0);
        CHECK(smac_audio_play_wav_hash(e, hash + 1, 0, 255) == 0);
        CHECK(smac_audio_queue_speech_pcm(e, 2, ramp, COUNT(ramp), 44100, 1, 0) == 0);
        CHECK(smac_audio_queue_speech_hash(e, 3, 0, 0) == 0);
    }
    unsigned locks = p.locks, unlocks = p.unlocks;
    CHECK(smac_audio_find_cached_sample(&b, hash) >= 0);
    CHECK(smac_audio_find_cached_sample(&b, 0) < 0);
    CHECK(p.locks == locks && p.unlocks == unlocks);
    CHECK(smac_audio_mix(&a, out_a, 128) == 128);
    CHECK(smac_audio_mix(&b, out_b, 128) == 128);
    CHECK(memcmp(out_a, out_b, sizeof out_a) == 0);
    CHECK(smac_audio_preload_sample_pinned(&b, hash, 1) == 0);
    int pinned_slot = smac_audio_find_cached_sample(&b, hash);
    CHECK(pinned_slot >= 0 && b.cache[pinned_slot].pinned == 1u);
    for (size_t i = 0u; i < SMAC_AUDIO_CACHE_SLOTS; ++i)
        CHECK(smac_audio_register_pcm(&b, hash + 2u + i, ramp, COUNT(ramp), 22050, 1) == 0);
    pinned_slot = smac_audio_find_cached_sample(&b, hash);
    CHECK(pinned_slot >= 0 && b.cache[pinned_slot].pinned == 1u);
    smac_audio_unpin_all_unlocked(&b);
    CHECK(b.cache[pinned_slot].pinned == 0u);
    b.music.active = 1u;
    b.music.theme_gen = 7u;
    smac_audio_pending_note note = {.path_hash = hash, .theme_gen = 7u, .note_gen = 1u,
                                    .gain = 100u, .channel = 1u, .key = 60u};
    smac_audio_queue_pending_note_unlocked(&b, &note);
    note.gain = 120u;
    smac_audio_queue_pending_note_unlocked(&b, &note);
    CHECK(b.pending_note_count == 1u && b.pending_notes[0].gain == 120u);
    note = (smac_audio_pending_note){.path_hash = hash, .theme_gen = 7u, .note_gen = 1u,
                                     .amb_flags = 1u, .gain = 110u, .channel = 2u, .key = 62u};
    b.music.key_note_gen[2][62] = 1u;
    smac_audio_queue_pending_note_unlocked(&b, &note);
    CHECK(b.pending_note_count == 2u);
    smac_audio_cancel_pending_note_unlocked(&b, 1u, 60u);
    CHECK(b.pending_note_count == 1u && b.pending_notes[0].channel == 2u);
    note = (smac_audio_pending_note){.path_hash = hash, .theme_gen = 7u, .note_gen = 1u,
                                     .gain = 90u, .channel = 3u, .key = 64u};
    smac_audio_queue_pending_note_unlocked(&b, &note);
    CHECK(b.pending_note_count == 2u);
    b.music.key_note_gen[3][64] = 1u;
    note = (smac_audio_pending_note){.path_hash = hash, .theme_gen = 7u, .note_gen = 1u,
                                     .amb_flags = 0u, .gain = 80u, .channel = 4u, .key = 65u};
    smac_audio_queue_pending_note_unlocked(&b, &note);
    b.music.key_held[4][65 >> 3] |= (uint8_t)(1u << (65 & 7));
    b.music.key_note_gen[4][65] = 2u;
    for (size_t i = 0u; i < SMAC_AUDIO_MAX_VOICES; ++i)
        b.voices[i].active = 0u;
    smac_audio_service_reloads(&b);
    CHECK(b.pending_note_count == 0u);
    int oneshot_started = 0, released_started = 0, stale_started = 0;
    for (size_t i = 0u; i < SMAC_AUDIO_MAX_VOICES; ++i) {
        const smac_audio_voice *v = &b.voices[i];
        if (v->active && v->is_amb && v->channel == 2u && v->key == 62u)
            oneshot_started = 1;
        if (v->active && v->channel == 3u && v->key == 64u)
            released_started = 1;
        if (v->active && v->channel == 4u && v->key == 65u)
            stale_started = 1;
    }
    CHECK(oneshot_started && !released_started && !stale_started);
    smac_audio_engine c;
    const int16_t full_scale[] = {32767, -32768, 32767, -32768};
    int16_t out_c[32];
    smac_audio_init(&c, NULL, 1);
    CHECK(smac_audio_register_pcm(&c, hash, full_scale, COUNT(full_scale), 22050, 1) == 0);
    c.sfx_vol = 300;
    c.master_vol = 300;
    CHECK(smac_audio_play_wav_hash(&c, hash, 0, 255) == 0);
    CHECK(smac_audio_mix(&c, out_c, 16) == 16);
    CHECK(out_c[0] == 32767 && out_c[2] == -32768);
    smac_audio_free(&c);
    smac_audio_free(&b);
    smac_audio_free(&a);
    CHECK(p.locks == p.unlocks && p.depth == 0 && p.max_depth == 1);
}

static void check_v101_input(void)
{
    struct smac_input *in = smac_input_create(640, 480);
    CHECK(in);
    smac_input_set_desktop_smooth(in, 1);
    smac_input_set_map_mode(in, 1);
    smac_input_event ev;

    /* S08: the drag threshold still includes the initial travel. */
    mouse_event(in, SDL_MOUSEBUTTONDOWN, 64, 80);
    for (int i = 1; i <= 500; ++i)
        mouse_event(in, SDL_MOUSEMOTION, 64 + i, 80 + i / 2);
    mouse_event(in, SDL_MOUSEBUTTONUP, 564, 330);
    CHECK(smac_input_dropped(in) == 0);
    CHECK(smac_input_next(in, &ev) && ev.cmd == SMAC_CMD_PAN);
    CHECK(ev.dx == -500.0f && ev.dy == -250.0f && ev.x == 564.0f && ev.y == 330.0f);
    CHECK(!smac_input_next(in, &ev));

    /* S10: sample the radial deadzone and response through the tick path. */
    smac_seats *seats = smac_input_seats(in);
    int pad = smac_seats_register(seats, SMAC_DEV_CONTROLLER, "Smoothness pad", 77);
    CHECK(pad >= 0 && smac_seats_adopt(seats, pad, 1) == 0);
    SDL_Event axis = {0};
    axis.type = SDL_CONTROLLERAXISMOTION;
    axis.caxis.which = 77;
    axis.caxis.axis = SDL_CONTROLLER_AXIS_LEFTX;
    axis.caxis.value = 8500;
    smac_input_handle_sdl(in, &axis);
    smac_input_poll(in);
    CHECK(smac_input_next(in, &ev) && ev.cmd == SMAC_CMD_CURSOR && ev.device == pad);
    CHECK(ev.dx > 0.0f && ev.dx < 1.2f && ev.dy == 0.0f);
    CHECK(!smac_input_next(in, &ev));

    axis.caxis.value = 5500;
    smac_input_handle_sdl(in, &axis);
    axis.caxis.axis = SDL_CONTROLLER_AXIS_LEFTY;
    smac_input_handle_sdl(in, &axis);
    smac_input_poll(in);
    CHECK(!smac_input_next(in, &ev));

    /* Each component alone is below the deadzone, but the vector exceeds it. */
    axis.caxis.value = 6500;
    smac_input_handle_sdl(in, &axis);
    axis.caxis.axis = SDL_CONTROLLER_AXIS_LEFTX;
    smac_input_handle_sdl(in, &axis);
    smac_input_poll(in);
    CHECK(smac_input_next(in, &ev) && ev.cmd == SMAC_CMD_CURSOR);
    CHECK(ev.dx > 0.0f && fabsf(ev.dx - ev.dy) < 0.001f);
    CHECK(!smac_input_next(in, &ev));

    axis.caxis.value = 32767;
    smac_input_handle_sdl(in, &axis);
    axis.caxis.axis = SDL_CONTROLLER_AXIS_LEFTY;
    axis.caxis.value = 0;
    smac_input_handle_sdl(in, &axis);
    smac_input_poll(in);
    CHECK(smac_input_next(in, &ev) && ev.cmd == SMAC_CMD_CURSOR);
    CHECK(fabsf(ev.dx - 12.0f) < 0.001f && ev.dy == 0.0f);
    CHECK(!smac_input_next(in, &ev));
    smac_input_destroy(in);
}

static void check_v101_audio(void)
{
    smac_audio_engine eng;
    struct lock_probe p = {0};
    int16_t samples[512], out[2 * 128];
    const uint64_t hash = smac_audio_path_hash("synthetic-tone.wav");
    for (size_t i = 0; i < COUNT(samples); ++i) samples[i] = INT16_MAX;
    smac_audio_init(&eng, NULL, 123);
    smac_audio_set_lock(&eng, probe_lock, probe_unlock, &p);

    /* S16: the same voice lasts across both ramps. */
    CHECK(smac_audio_register_pcm(&eng, hash, samples, COUNT(samples), SMAC_AUDIO_SAMPLE_RATE, 1) == 0);
    CHECK(smac_audio_play_wav_hash(&eng, hash, 0, 255) == 0);
    CHECK(eng.mute_gain_q8 == 256u);
    eng.muted = 1;
    CHECK(smac_audio_mix(&eng, out, 32) == 32 && eng.mute_gain_q8 == 192u);
    CHECK(out[0] > out[62] && out[62] > 0);
    CHECK(smac_audio_mix(&eng, out, 100) == 100 && eng.mute_gain_q8 == 0u);
    CHECK(out[0] > 0 && out[198] == 0 && out[199] == 0);
    eng.muted = 0;
    CHECK(smac_audio_mix(&eng, out, 128) == 128 && eng.mute_gain_q8 == 256u);
    CHECK(out[254] > out[0] && out[0] > 0);
    smac_audio_free(&eng);

    /* S18: a skipped speech clip starts the tail at the last mixed level. */
    smac_audio_init(&eng, NULL, 123);
    smac_audio_set_lock(&eng, probe_lock, probe_unlock, &p);
    for (size_t i = 0; i < COUNT(samples); ++i) samples[i] = 8000;
    CHECK(smac_audio_queue_speech_pcm(&eng, hash, samples, COUNT(samples), SMAC_AUDIO_SAMPLE_RATE, 1, 0) == 0);
    CHECK(smac_audio_mix(&eng, out, 8) == 8 && out[14] == 8000 && out[15] == 8000);
    unsigned locks = p.locks;
    smac_audio_skip_speech(&eng);
    CHECK(p.locks == locks + 1u && p.locks == p.unlocks && p.depth == 0);
    CHECK(!eng.speech_playing && eng.speech_declick_rem == 64u);
    CHECK(smac_audio_mix(&eng, out, 64) == 64);
    CHECK(out[0] == 8000 && out[1] == 8000 && out[126] == 0 && out[127] == 0);
    for (size_t i = 2; i < 128; i += 2)
        CHECK(out[i] < out[i - 2] && out[i] == out[i + 1]);
    CHECK(eng.speech_declick_rem == 0u);
    CHECK(smac_audio_mix(&eng, out, 1) == 1 && out[0] == 0 && out[1] == 0);

    /* S17: service at most two entries, then discard a superseded theme. */
    eng.music.active = 1u;
    eng.music.theme_gen = eng.preload_theme_gen = 7u;
    eng.preload_count = 3u;
    int slots[3];
    for (size_t i = 0; i < COUNT(slots); ++i) {
        eng.preload_queue[i] = hash + i;
        CHECK(smac_audio_register_pcm(&eng, hash + i, samples, 8, SMAC_AUDIO_SAMPLE_RATE, 1) == 0);
        slots[i] = smac_audio_find_cached_sample(&eng, hash + i);
        CHECK(slots[i] >= 0 && !eng.cache[slots[i]].pinned);
    }
    smac_audio_service_reloads(&eng);
    CHECK(eng.preload_count == 1u && eng.preload_head == 2u);
    CHECK(eng.cache[slots[0]].pinned && eng.cache[slots[1]].pinned && !eng.cache[slots[2]].pinned);
    ++eng.music.theme_gen;
    locks = p.locks;
    smac_audio_service_reloads(&eng);
    CHECK(eng.preload_count == 0u && eng.preload_head == 0u && eng.preload_theme_gen == 0u);
    CHECK(!eng.cache[slots[2]].pinned);
    CHECK(p.locks > locks && p.locks == p.unlocks && p.depth == 0);
    smac_audio_free(&eng);
    CHECK(p.locks == p.unlocks && p.depth == 0 && p.max_depth == 1);
}

static void test_smoothness_v101(void)
{
    check_v101_input();
    check_v101_audio();
}

static void test_terrain_hash_unit_invariance_and_tri_parity(void)
{
    smac_world w;
    init_render_world(&w, 2, 1);
    w.bases[0] = (smac_sim_base){.id = 1, .alive = 1, .faction_id = 1, .x = 40, .y = 20};
    w.units[0] = unit_at(1, 1, 40, 20);
    w.units[1] = unit_at(2, 2, 0, 0);
    uint64_t h0 = smac_iso_world_terrain_hash(&w, 1);
    uint64_t obs = smac_iso_world_terrain_hash(&w, 0);
    w.units[1].x = 2;
    CHECK(smac_iso_world_terrain_hash(&w, 1) == h0);
    CHECK(smac_iso_world_terrain_hash(&w, 0) == obs);
    w.units[0].x = 42;
    CHECK(smac_iso_world_terrain_hash(&w, 1) != h0);
    CHECK(smac_iso_world_terrain_hash(&w, 0) == obs);
    for (size_t i = 0; i < w.tile_count; ++i) {
        w.tiles[i].altitude_level = (uint8_t)(i % 5);
        w.tiles[i].contour = (uint8_t)(w.tiles[i].altitude_level * 20);
    }
    smac_iso_assets cached, uncached;
    smac_iso_assets_init(&cached);
    smac_iso_assets_init(&uncached);
    uncached.terrain_cache_disabled = 1;
    smac_iso_camera cam = {.center_x = 40, .center_y = 20, .tile_w = 80,
        .tile_h = 40, .elev_px = 10, .anim_enabled = 1, .anim_tick = 12,
        .hover_valid = 1, .hover_x = 40, .hover_y = 20};
    check_terrain_frame(&w, &cached, &uncached, &cam, 40, 20, "triangles", 0);
    CHECK(cached.last_frame_cursor_visible == uncached.last_frame_cursor_visible);
    CHECK(cached.last_frame_has_water_anim == uncached.last_frame_has_water_anim);
    smac_iso_assets_free(&uncached);
    smac_iso_assets_free(&cached);
    smac_world_free(&w);
}

static void test_cursor_coalesce_pinch_and_subpixel_pan(void)
{
    struct smac_input *in = smac_input_create(640, 480);
    CHECK(in);
    smac_input_set_desktop_smooth(in, 1);
    smac_input_set_map_mode(in, 1);
    for (int i = 0; i < 500; ++i) mouse_event(in, SDL_MOUSEMOTION, 10 + i, 10 + i / 2);
    smac_input_event ev;
    CHECK(smac_input_dropped(in) == 0);
    CHECK(smac_input_next(in, &ev) && ev.cmd == SMAC_CMD_CURSOR);
    CHECK(ev.x == 509 && ev.y == 259 && ev.dx == 509 - 320 && ev.dy == 259 - 240);
    CHECK(!smac_input_next(in, &ev));
    SDL_Event gesture = {0};
    gesture.type = SDL_MULTIGESTURE;
    gesture.mgesture.numFingers = 2;
    gesture.mgesture.dDist = 0.05f;
    gesture.mgesture.x = gesture.mgesture.y = 0.5f;
    smac_input_handle_sdl(in, &gesture);
    CHECK(smac_input_next(in, &ev) && ev.cmd == SMAC_CMD_ZOOM && ev.zoom > 1.0f);
    key_event(in, SDL_SCANCODE_D);
    smac_input_poll(in);
    CHECK(smac_input_next(in, &ev) && ev.cmd == SMAC_CMD_PAN);
    float dx = ev.dx;
    smac_input_set_pan_scale(in, 2.0f);
    smac_input_poll(in);
    CHECK(smac_input_next(in, &ev) && ev.cmd == SMAC_CMD_PAN && ev.dx == 2.0f * dx);
    smac_world w;
    init_render_world(&w, 1, 0);
    w.units[0] = unit_at(1, 1, 40, 20);
    smac_ui_state ui = {0};
    smac_ui_init(&ui, &w, NULL, 640, 480);
    smac_ui_center_on(&ui, &w, 40, 20);
    int x = ui.cam.pan_px_x, y = ui.cam.pan_px_y;
    uint64_t hash = smac_world_hash(&w);
    smac_rng rng = w.rng;
    for (int i = 0; i < 40; ++i)
        CHECK(smac_ui_handle_event(&ui, &w, NULL, &(smac_input_event){
            .cmd = SMAC_CMD_PAN, .dx = 0.35f, .dy = 0.25f}) == 1);
    CHECK(ui.cam.pan_px_x == x + 14 && ui.cam.pan_px_y == y + 10);
    CHECK(smac_world_hash(&w) == hash && memcmp(&w.rng, &rng, sizeof rng) == 0);
    smac_ui_free(&ui);
    smac_world_free(&w);
    smac_input_destroy(in);
}

static void test_console_surface_and_ui_voxel_cache(void)
{
    enum { W = 640, H = 480 };
    uint32_t *a = calloc((size_t)W * H, sizeof *a);
    uint32_t *b = calloc((size_t)W * H, sizeof *b);
    CHECK(a && b);
    smac_world w;
    init_render_world(&w, 1, 0);
    w.units[0] = unit_at(1, 1, 40, 20);
    smac_iso_assets cached, uncached;
    smac_iso_assets_init(&cached);
    smac_iso_assets_init(&uncached);
    smac_iso_assets *assets[] = {&cached, &uncached};
    for (size_t i = 0; i < COUNT(assets); ++i) {
        install_cube(assets[i]);
        assets[i]->models[SMAC_ISO_MODEL_INFANTRY].frame_count = 1;
        assets[i]->models[SMAC_ISO_MODEL_INFANTRY].frame_count_total = 1;
        assets[i]->console_bezel.w = 1024;
        assets[i]->console_bezel.h = 257;
        assets[i]->console_bezel.rgba = calloc(1024u * 257u, sizeof(uint32_t));
        CHECK(assets[i]->console_bezel.rgba);
        for (unsigned y = 60; y < 257; ++y)
            for (unsigned x = 0; x < 1024; ++x)
                assets[i]->console_bezel.rgba[(size_t)y * 1024 + x] = 0x345678ffu;
    }
    cached.scratch_enabled = 1;
    uncached.scratch_enabled = 0;
    smac_ui_state ui = {0};
    smac_ui_init(&ui, &w, NULL, W, H);
    smac_ui_center_on(&ui, &w, 40, 20);
    ui.show_minimap = 1;
    CHECK(smac_iso_prebake_idle_unit(&w, &cached, &ui.cam, 1, W, H) == 1);
    CHECK(smac_iso_prebake_idle_unit(&w, &cached, &ui.cam, 1, W, H) == 0);
    CHECK(smac_ui_render(&ui, &w, &cached, a, W, H) == 0);
    CHECK(cached.last_frame_has_ui_anim == 0u);
    CHECK(cached.console_surface_rgba);
    ui.cam.pan_px_x += 9;
    CHECK(smac_ui_render(&ui, &w, &cached, a, W, H) == 0);
    CHECK(smac_ui_render(&ui, &w, &uncached, b, W, H) == 0);
    CHECK(memcmp(a, b, (size_t)W * H * sizeof *a) == 0);
    cached.models[SMAC_ISO_MODEL_INFANTRY].frame_count = 2;
    cached.models[SMAC_ISO_MODEL_INFANTRY].frame_count_total = 2;
    ui.selected_unit_id = w.units[0].id;
    CHECK(smac_ui_render(&ui, &w, &cached, a, W, H) == 0);
    CHECK(cached.last_frame_has_ui_anim == 1u);
    CHECK(smac_ui_render(&ui, &w, &cached, a, W, H) == 0);
    CHECK(cached.last_frame_has_ui_anim == 1u);
    smac_ui_free(&ui);
    smac_iso_assets_free(&uncached);
    smac_iso_assets_free(&cached);
    smac_world_free(&w);
    free(b);
    free(a);
}

static void test_multi_rect_video_rgba32_shader_and_zoom(void)
{
    enum { W = 320, H = 240, N = W * H };
    uint32_t *base = malloc((size_t)N * sizeof *base);
    uint32_t *pixels = malloc((size_t)N * sizeof *pixels);
    uint32_t *out = malloc((size_t)N * sizeof *out);
    uint32_t *ref = malloc((size_t)N * sizeof *ref);
    uint8_t *video = malloc((size_t)N * 4);
    CHECK(base && pixels && out && ref && video);
    fill_pixels(base, N);
    for (size_t i = 0; i < N; ++i) {
        base[i] |= 0xffu;
        pixels[i] = base[i] ^ 0x55555500u;
        video[i * 4] = (uint8_t)(base[i] >> 24);
        video[i * 4 + 1] = (uint8_t)(base[i] >> 16);
        video[i * 4 + 2] = (uint8_t)(base[i] >> 8);
        video[i * 4 + 3] = 255;
    }
    struct smac_renderer *rs[2] = {smac_renderer_create(SMAC_RENDER_SOFT, NULL, W, H, 0), NULL};
    size_t count = 1;
    CHECK(rs[0]);
#if defined(__linux__) && !defined(SMAC_NO_SDL_BACKENDS)
    SDL_Window *window = NULL;
    if (SDL_Init(SDL_INIT_VIDEO) == 0) {
        window = SDL_CreateWindow("pack v4", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED,
                                  W, H, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
        if (window) {
            rs[1] = smac_renderer_create(SMAC_RENDER_GLES2, window, W, H, 0);
            CHECK(rs[1]);
            count = 2;
        }
    }
#endif
    struct smac_rect rects[2] = {{3, 5, 20, 10}, {100, 120, 25, 30}};
    struct smac_rect bad = {W - 1, 0, 2, 1};
    for (size_t j = 0; j < count; ++j) {
        struct smac_renderer *r = rs[j];
        CHECK(smac_renderer_draw_rgba(r, base, W, H) == 0);
        CHECK(smac_renderer_draw_rgba_rects(r, pixels, W, H, rects, 0) == -1);
        CHECK(smac_renderer_draw_rgba_rects(r, pixels, W, H, rects, 9) == -1);
        CHECK(smac_renderer_draw_rgba_rects(r, pixels, W, H, &bad, 1) == -1);
        CHECK(smac_renderer_draw_rgba_rects(r, pixels, W, H, rects, 2) == 0);
        CHECK(smac_renderer_readback(r, out, N) == 0);
        for (unsigned y = 0; y < H; ++y) for (unsigned x = 0; x < W; ++x) {
            int changed = (x >= 3 && x < 23 && y >= 5 && y < 15) ||
                          (x >= 100 && x < 125 && y >= 120 && y < 150);
            CHECK(out[(size_t)y * W + x] == (changed ? pixels : base)[(size_t)y * W + x]);
        }
        CHECK(smac_renderer_present_cached(r) == 0);
        CHECK(smac_renderer_set_shader_mode(r, 3) == -1);
        CHECK(smac_renderer_draw_video_rgba32(r, NULL, W, H, 0, 0, W, H, NULL, 0, 0) == -1);
        CHECK(smac_renderer_draw_video_rgba32(r, video, W, H, 0, 0, W, H, base, H + 1, 0) == -1);
    }
    for (unsigned mode = 0; mode < 3; ++mode) for (unsigned bar = 0; bar <= 20; bar += 20) {
        for (size_t j = 0; j < count; ++j) {
            struct smac_renderer *r = rs[j];
            CHECK(smac_renderer_set_shader_mode(r, (uint8_t)mode) == 0);
            CHECK(smac_renderer_draw_video_rgba32(r, video, W, H, 0, 0, W, H, base, bar, 0) == 0);
            CHECK(smac_renderer_readback(r, out, N) == 0);
            CHECK(smac_renderer_present_cached(r) == 0);
            if (!j) memcpy(ref, out, (size_t)N * sizeof *out);
            else if (mode < 2) CHECK(memcmp(ref, out, (size_t)N * sizeof *out) == 0);
            else {
                for (int i = 0; i < N; ++i) {
                    CHECK((out[i] & 0xFFu) == 0xFFu);
                    CHECK((ref[i] & 0xFFu) == 0xFFu);
                    for (int s = 24; s >= 8; s -= 8)
                        CHECK(abs((int)((ref[i] >> s) & 0xFFu) -
                                  (int)((out[i] >> s) & 0xFFu)) <= 1);
                }
            }
        }
        for (size_t j = 0; j < count; ++j) {
            struct smac_renderer *r = rs[j];
            CHECK(smac_renderer_draw_video(r, base, W, H, 0, 0, W, H, base, bar) == 0);
            CHECK(smac_renderer_readback(r, out, N) == 0);
            CHECK(smac_renderer_present_cached(r) == 0);
            if (!j) memcpy(ref, out, (size_t)N * sizeof *out);
            else if (mode < 2) CHECK(memcmp(ref, out, (size_t)N * sizeof *out) == 0);
            else {
                for (int i = 0; i < N; ++i) {
                    CHECK((out[i] & 0xFFu) == 0xFFu);
                    CHECK((ref[i] & 0xFFu) == 0xFFu);
                    for (int s = 24; s >= 8; s -= 8)
                        CHECK(abs((int)((ref[i] >> s) & 0xFFu) -
                                  (int)((out[i] >> s) & 0xFFu)) <= 1);
                }
            }
        }
    }
    for (size_t j = 0; j < count; ++j) {
        struct smac_renderer *r = rs[j];
        CHECK(smac_renderer_set_shader_mode(r, 0) == 0);
        CHECK(smac_renderer_draw_rgba_zoom(r, base, W, H, 180, 1.5f, 160, 90) == 0);
        CHECK(smac_renderer_readback(r, out, N) == 0);
        CHECK(memcmp(out + 180 * W, base + 180 * W, (size_t)60 * W * sizeof *out) == 0);
        CHECK(smac_renderer_present_cached(r) == 0);
        CHECK(smac_renderer_draw_rgba_zoom(r, NULL, W, H, 180, 1.0f, 160, 90) == 0);
        CHECK(smac_renderer_readback(r, out, N) == 0);
        CHECK(memcmp(out, base, (size_t)N * sizeof *out) == 0);
        CHECK(smac_renderer_present_cached(r) == 0);
        smac_renderer_destroy(r);
    }
#if defined(__linux__) && !defined(SMAC_NO_SDL_BACKENDS)
    if (window) SDL_DestroyWindow(window);
    SDL_Quit();
#endif
    free(video); free(ref); free(out); free(pixels); free(base);
}

static void test_gpu_zoom_hit_testing(void)
{
    enum { W = 640, H = 480 };
    smac_world w;
    init_render_world(&w, 1, 0);
    w.units[0] = unit_at(1, 1, 40, 20);
    smac_ui_state ui = {0};
    smac_ui_init(&ui, &w, NULL, W, H);
    smac_ui_center_on(&ui, &w, 40, 20);
    ui.cam_smooth_enabled = 1;
    ui.gpu_zoom_preview = 1;
    uint64_t hash = smac_world_hash(&w);
    smac_rng rng = w.rng;
    (void)smac_ui_handle_event(&ui, &w, NULL, &(smac_input_event){
        .cmd = SMAC_CMD_ZOOM_IN, .x = 140.0f, .y = 110.0f});
    smac_ui_tick_camera(&ui, &w);
    smac_ui_layout lay;
    smac_ui_compute_layout_for_ui(&ui, W, H, &lay);
    CHECK(!lay.has_console && lay.top_bar.h > 0 &&
          smac_ui_gpu_zoom_params(&ui, &lay, W, H, ui.render_alpha,
                                  NULL, NULL, NULL, NULL, NULL, NULL) == 0);
    smac_ui_free(&ui);
    smac_ui_init(&ui, &w, NULL, W, H);
    smac_ui_center_on(&ui, &w, 40, 20);
    ui.cam_smooth_enabled = 1;
    ui.gpu_zoom_preview = 1;
    ui.console_bezel_w = 1024;
    ui.console_bezel_h = 257;
    (void)smac_ui_handle_event(&ui, &w, NULL, &(smac_input_event){
        .cmd = SMAC_CMD_ZOOM_IN, .x = 140.0f, .y = 110.0f});
    smac_ui_tick_camera(&ui, &w);
    CHECK(ui.cam_zoom_tw > ui.cam_zoom_base_tw);
    smac_ui_compute_layout_for_ui(&ui, W, H, &lay);
    unsigned map_h;
    float zscale;
    int32_t sx, sy, sw, sh;
    CHECK(smac_ui_gpu_zoom_params(&ui, &lay, W, H, ui.render_alpha,
                                  &map_h, &zscale, &sx, &sy, &sw, &sh) == 1 && zscale > 1.05f);
    CHECK(lay.has_console && lay.top_bar.h == 0);
    for (int i = 0; i < SMAC_UI_BAR_COUNT; ++i)
        CHECK(lay.bar_buttons[i].y >= (int32_t)map_h);
    CHECK(lay.minimap.y >= (int32_t)map_h);
    smac_iso_camera base_cam;
    smac_ui_display_camera(&ui, &lay, W, H, &base_cam);
    int found = 0;
    int32_t px = 0, py = 0, target_tx = 0, target_ty = 0;
    for (int32_t dy = -10; dy <= 10 && !found; ++dy) {
        for (int32_t dx = -16; dx <= 16; ++dx) {
            int32_t tx = 40 + dx, ty = 20 + dy, bx0, by0;
            int32_t ubx, uby, rtx, rty, ptx, pty;
            if (((tx + ty) & 1) || tx < 0 || tx >= (int32_t)w.axis_x ||
                ty < 0 || ty >= (int32_t)w.axis_y ||
                smac_iso_tile_to_screen(&w, &base_cam, ui.viewer_faction, tx, ty,
                                        W, H, &bx0, &by0) != 0 ||
                bx0 < sx + 20 || bx0 >= sx + sw - 20 ||
                by0 < sy + 20 || by0 >= sy + sh - 20 ||
                by0 < lay.top_bar.h + 10 || by0 >= lay.bottom_bar.y - 10 ||
                (ui.show_minimap && smac_ui_rect_contains(&lay.minimap, bx0, by0)) ||
                abs(bx0 - 140) + abs(by0 - 110) < 80) continue;
            px = (int32_t)(((int64_t)(bx0 - sx) * W + sw / 2) / sw);
            py = (int32_t)(((int64_t)(by0 - sy) * (int64_t)map_h + sh / 2) / sh);
            if (px < 0 || px >= W || py < 0 || py >= (int32_t)map_h) continue;
            smac_ui_unzoom_map_point(&ui, &lay, W, H, px, py, &ubx, &uby);
            if (abs(ubx - bx0) > 1 || abs(uby - by0) > 1 ||
                smac_iso_pick_tile(&w, &base_cam, ui.viewer_faction, W, H, px, py,
                                   &rtx, &rty) != 0 || (rtx == tx && rty == ty) ||
                smac_iso_pick_tile(&w, &base_cam, ui.viewer_faction, W, H, ubx, uby,
                                   &ptx, &pty) != 0 || ptx != tx || pty != ty) continue;
            target_tx = tx;
            target_ty = ty;
            found = 1;
            break;
        }
    }
    CHECK(found);
    (void)smac_ui_handle_event(&ui, &w, NULL, &(smac_input_event){
        .cmd = SMAC_CMD_CURSOR, .x = (float)px, .y = (float)py});
    CHECK(ui.hover_valid && ui.hover_x == target_tx && ui.hover_y == target_ty);
    (void)smac_ui_handle_event(&ui, &w, NULL, &(smac_input_event){
        .cmd = SMAC_CMD_SELECT, .x = (float)px, .y = (float)py});
    CHECK(ui.cursor_x == target_tx && ui.cursor_y == target_ty);
    (void)smac_ui_handle_event(&ui, &w, NULL, &(smac_input_event){
        .cmd = SMAC_CMD_ZOOM_IN, .x = (float)px, .y = (float)py});
    (void)smac_ui_handle_event(&ui, &w, NULL, &(smac_input_event){
        .cmd = SMAC_CMD_CURSOR, .x = (float)px, .y = (float)py});
    CHECK(ui.hover_valid && ui.hover_x == target_tx && ui.hover_y == target_ty);
    for (int i = 0; i < 64 && ui.cam_zoom_tw > 0.0f; ++i) smac_ui_tick_camera(&ui, &w);
    CHECK(ui.cam_zoom_tw == 0.0f);
    (void)smac_ui_handle_event(&ui, &w, NULL, &(smac_input_event){
        .cmd = SMAC_CMD_CURSOR, .x = (float)px, .y = (float)py});
    CHECK(ui.hover_valid && ui.hover_x == target_tx && ui.hover_y == target_ty);
    CHECK(smac_world_hash(&w) == hash && memcmp(&w.rng, &rng, sizeof rng) == 0);
    smac_ui_free(&ui);
    smac_world_free(&w);
}

int main(void)
{
    test_terrain_cache();
    test_live_shimmer_and_zrow_parity();
    test_console_and_minimap_cache_parity();
    test_dirty_rect_simd_and_video_parity();
    test_voxel_cache();
    test_renderer_resize_and_cached();
    test_glide_zoom_and_move_fx();
    test_desktop_input();
    test_async_ai_parity();
    test_audio_lock_hook();
    test_trackpad_hover_and_zoom_interp();
    test_sliced_ai_and_move_fx_parity();
    test_vfs_hash_and_audio_preload();
    test_smoothness_v101();
    test_terrain_hash_unit_invariance_and_tri_parity();
    test_cursor_coalesce_pinch_and_subpixel_pan();
    test_console_surface_and_ui_voxel_cache();
    test_multi_rect_video_rgba32_shader_and_zoom();
    test_gpu_zoom_hit_testing();
    puts("smoothness: ok");
    return 0;
}
