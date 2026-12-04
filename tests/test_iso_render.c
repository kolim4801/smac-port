/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "render/iso.h"
#include "render/render.h"
#include "vfs/vfs.h"

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "%s:%d: %s: %s\n", __FILE__, __LINE__, __func__, #expr); \
    exit(EXIT_FAILURE); \
} } while (0)

static void test_voxel_and_lru(void)
{
    smac_cvr_object object = {.lod_count = 1};
    smac_cvr_lod lod = {.voxel_scale = 1, .dims = {2, 2, 2}, .voxel_count = 8};
    smac_cvr_frame frame = {.matrix = {1, 0, 0, 0, 1, 0, 0, 0, 1}};
    smac_cvr_voxel voxels[8];
    smac_cvr model = {
        .version = 1, .palette = {.start_index = 1, .color_count = 255},
        .frame_count = 1, .objects = &object, .object_count = 1,
        .lods = &lod, .lod_count = 1, .voxels = voxels, .voxel_count = 8,
        .frames = &frame, .frame_count_total = 1
    };
    for (int i = 0; i < 8; ++i)
        voxels[i] = (smac_cvr_voxel){
            .x = i & 1, .y = (i >> 1) & 1, .z = i >> 2, .color_index = 149
        };
    memset(model.palette.rgb, 176, sizeof model.palette.rgb);
    for (size_t i = 0; i < sizeof model.palette.shade_index; ++i)
        model.palette.shade_index[i] = (uint8_t)(i % SMAC_CVR_PALETTE_COLORS);
    smac_voxel_sprite red = {0}, green = {0};
    CHECK(smac_voxel_rasterize(&model, 0, 0, 0xff0000, 32, 24, &red) == 0);
    CHECK(red.width == 32 && red.height == 24 && red.rgba);
    unsigned char saved[sizeof red];
    uint32_t pixels[32 * 24];
    memcpy(saved, &red, sizeof saved);
    memcpy(pixels, red.rgba, sizeof pixels);
    const uint16_t bad_widths[] = {7, 200};
    for (size_t i = 0; i < sizeof bad_widths / sizeof bad_widths[0]; ++i) {
        CHECK(smac_voxel_rasterize(&model, 0, 0, 0xff0000, bad_widths[i], 24, &red) < 0);
        CHECK(memcmp(saved, &red, sizeof saved) == 0);
        CHECK(memcmp(pixels, red.rgba, sizeof pixels) == 0);
    }
    CHECK(smac_voxel_rasterize(&model, 0, 0, 0x00ff00, 32, 24, &green) == 0);
    CHECK(green.width == 32 && green.height == 24 && green.rgba);
    size_t opaque = 0;
    for (size_t i = 0; i < 32u * 24u; ++i) {
        CHECK((red.rgba[i] != 0) == (green.rgba[i] != 0));
        if (red.rgba[i] != 0) {
            ++opaque;
            CHECK(red.rgba[i] == 0xfe0000ffu && green.rgba[i] == 0x00fe00ffu);
        }
    }
    CHECK(opaque >= 120);
    smac_voxel_sprite_free(&green);
    smac_voxel_sprite_free(&red);
    smac_voxel_cache cache;
    smac_voxel_cache_init(&cache);
    const smac_voxel_sprite *hot = smac_voxel_cache_get(&cache, 1, &model, 0, 0, 0xff0000, 32, 24);
    CHECK(hot);
    for (uint64_t key = 2; key <= 70; ++key) {
        const smac_voxel_sprite *sprite =
            smac_voxel_cache_get(&cache, key, &model, 0, 0, 0xff0000, 32, 24);
        CHECK(sprite && sprite != hot);
        CHECK(smac_voxel_cache_get(&cache, key, &model, 0, 0, 0xff0000, 32, 24) == sprite);
        CHECK(smac_voxel_cache_get(&cache, 1, &model, 0, 0, 0xff0000, 32, 24) == hot);
    }
    CHECK(cache.count == SMAC_VOXEL_CACHE_CAPACITY && cache.count == 64);
    smac_voxel_cache_free(&cache);
    CHECK(cache.count == 0 && cache.tick == 0);
    for (size_t j = 0; j < SMAC_VOXEL_CACHE_CAPACITY; ++j)
        CHECK(!cache.entries[j].used && !cache.entries[j].sprite.rgba);
}

static void check_backends(const uint32_t *frame, unsigned w, unsigned h)
{
    const enum smac_render_path paths[] = {SMAC_RENDER_SOFT, SMAC_RENDER_SOFT, SMAC_RENDER_GLES2};
    const char *names[] = {"soft", "soft", "gles2"};
    const size_t count = (size_t)w * h;
    const size_t bytes = count * sizeof *frame;
    uint32_t *alpha_frame = malloc(bytes);
    uint32_t *readback[2] = {malloc(bytes), malloc(bytes)};
    uint32_t *gles2_readback = malloc(bytes);
    const uint32_t *frames[] = {frame, alpha_frame};
    CHECK(alpha_frame && readback[0] && readback[1] && gles2_readback);
    memcpy(alpha_frame, frame, bytes);
    alpha_frame[0] = (frame[0] & ~0xFFu) | 0x40u;

    for (size_t i = 0; i < sizeof paths / sizeof paths[0]; ++i) {
        SDL_Window *window = NULL;
        const int is_gles2 = paths[i] == SMAC_RENDER_GLES2;
        if (i == 1)
            CHECK(SDL_Init(SDL_INIT_VIDEO) == 0);
        SDL_ClearError();
        if (i != 0) {
            Uint32 flags = SDL_WINDOW_HIDDEN | (is_gles2 ? SDL_WINDOW_OPENGL : 0);
            window = SDL_CreateWindow("Isometric render test", 0, 0, (int)w, (int)h, flags);
            CHECK(window != NULL);
        }
        struct smac_renderer *renderer = smac_renderer_create(paths[i], window, w, h, 0);
        if (is_gles2) {
            const struct smac_renderer *gles2 = renderer;
            CHECK(gles2 != NULL);
        }
        CHECK(renderer && strcmp(smac_renderer_name(renderer), names[i]) == 0);
        for (size_t j = 0; j < sizeof frames / sizeof frames[0]; ++j) {
            uint32_t *pixels = is_gles2 ? gles2_readback : readback[j];
            CHECK(smac_renderer_draw_rgba(renderer, frames[j], w, h) == 0);
            if (j == 0) {
                CHECK(smac_renderer_draw_rgba(renderer, NULL, w, h) == -1);
                CHECK(smac_renderer_draw_rgba(renderer, frame, w - 1, h) == -1);
                CHECK(smac_renderer_draw_rgba(renderer, frame, w, h - 1) == -1);
            }
            CHECK(smac_renderer_readback(renderer, pixels, count) == 0);
            if (is_gles2)
                CHECK(memcmp(readback[j], pixels, bytes) == 0);
            else if (j == 0)
                CHECK(memcmp(frame, pixels, bytes) == 0);
            else
                CHECK(pixels[0] == (alpha_frame[0] | 0xFFu));
        }
        smac_renderer_destroy(renderer);
        if (window)
            SDL_DestroyWindow(window);
    }
    SDL_Quit();
    free(alpha_frame);
    free(readback[0]);
    free(readback[1]);
    free(gles2_readback);
}

static void test_iso_synthetic_and_backends(void)
{
    enum { W = 320, H = 240 };
    smac_sim_tile tiles[12 * 10 / 2];
    smac_sim_base base = {.id = 1, .alive = 1, .faction_id = 1, .pop_size = 1, .y = 2, .name = "Test Base"};
    smac_sim_unit units[] = {
        {.id = 1, .alive = 1, .faction_id = 1, .x = 1, .y = 3, .hp = 10, .max_hp = 10},
        {.id = 2, .alive = 1, .faction_id = 2, .x = 4, .y = 8, .hp = 10, .max_hp = 10},
        {.id = 3, .alive = 1, .faction_id = 2, .x = 8, .y = 8, .hp = 10, .max_hp = 10}
    };
    smac_world world = {
        .axis_x = 12, .axis_y = 10, .tiles = tiles, .tile_count = sizeof tiles / sizeof tiles[0],
        .bases = &base, .base_count = 1, .base_cap = 1, .units = units, .unit_count = 3, .unit_cap = 3
    };
    for (size_t i = 0; i < world.tile_count; ++i)
        tiles[i] = (smac_sim_tile){.altitude_level = 3, .visibility_mask = 1u << 1};
    smac_world_tile_at(&world, 2, 2)->altitude_level = 1;
    smac_world_tile_at(&world, 2, 4)->altitude_level = 5;
    smac_world_tile_at(&world, 10, 4)->items = SMAC_ITEM_FUNGUS;
    smac_world_tile_at(&world, 0, 4)->items = SMAC_ITEM_FARM | SMAC_ITEM_ROAD;
    smac_world_tile_at(&world, 0, 2)->items = SMAC_ITEM_BASE;
    smac_world_tile_at(&world, 4, 8)->visibility_mask = 0;
    smac_iso_camera camera = {.center_x = 0, .center_y = 4, .elev_px = SMAC_ISO_DEFAULT_ELEV_PX};
    const int32_t pick_x[] = {0, 2, 10};
    for (size_t i = 0; i < sizeof pick_x / sizeof pick_x[0]; ++i) {
        int32_t x = pick_x[i], sx, sy, tx, ty;
        CHECK(smac_iso_tile_to_screen(&world, &camera, 0, x, 4, W, H, &sx, &sy) == 0);
        CHECK(smac_iso_pick_tile(&world, &camera, 0, W, H, sx, sy, &tx, &ty) == 0);
        CHECK(tx == x && ty == 4);
    }
    uint32_t *frame = malloc(W * H * sizeof *frame), *other = malloc(W * H * sizeof *other);
    CHECK(frame && other);
    CHECK(smac_iso_render_world(&world, NULL, &camera, 1, -1, -1, frame, W, H) == 0);
    for (size_t i = 1; i < 3; ++i) {
        CHECK(smac_world_tile_visible(&world, units[i].x, units[i].y, 1) == (i == 2));
        CHECK(!smac_world_tile_in_sight(&world, units[i].x, units[i].y, 1));
        units[i].alive = 0;
        CHECK(smac_iso_render_world(&world, NULL, &camera, 1, -1, -1, other, W, H) == 0);
        CHECK(memcmp(frame, other, W * H * sizeof *frame) == 0);
        units[i].alive = 1;
    }
    CHECK(smac_iso_render_world(&world, NULL, &camera, 0, -1, -1, other, W, H) == 0);
    CHECK(memcmp(frame, other, W * H * sizeof *frame) != 0);
    check_backends(frame, W, H);
    free(other);
    free(frame);
}

static const char *find_hash(const smac_vfs *vfs, uint64_t target)
{
    for (size_t i = 0; i < smac_vfs_count(vfs); ++i) {
        const char *path = smac_vfs_entry_path(vfs, i);
        uint64_t hash = UINT64_C(14695981039346656037);
        for (const unsigned char *p = (const unsigned char *)path; *p; ++p) {
            unsigned c = *p;
            if (c >= 0x41 && c <= 0x5a)
                c += 0x20;
            hash = (hash ^ c) * UINT64_C(1099511628211);
        }
        if (hash == target)
            return path;
    }
    return NULL;
}

static void test_owner_real_assets(void)
{
    const char *root = getenv("SMAC_OWNER_DIR");
    if (!root || !*root)
        return;
    smac_vfs *vfs = smac_vfs_open(root, NULL);
    CHECK(vfs);
    smac_rules rules = {0};
    const char *path = find_hash(vfs, UINT64_C(0xe1161c9015027a4d));
    CHECK(path && smac_rules_load(vfs, path, &rules) == 0);
    const uint64_t hashes[] = {
        UINT64_C(0xbe37d52f6712c58c), UINT64_C(0x132112a6d33b1799), UINT64_C(0x6c0b013a45b13ad2),
        UINT64_C(0xbfb6b95810e10e32), UINT64_C(0x6d8b97facfee39cf), UINT64_C(0x81b04a837086f074),
        UINT64_C(0xddbd8d8794cabae4), UINT64_C(0xd727482d80d6289c), UINT64_C(0xe34e18119890cc11)
    };
    const unsigned slots[] = {SMAC_ISO_MODEL_COLONY, SMAC_ISO_MODEL_INFANTRY, SMAC_ISO_MODEL_ROVER,
                              SMAC_ISO_MODEL_FOIL, SMAC_ISO_MODEL_AIR, SMAC_ISO_MODEL_NATIVE};
    smac_map map = {0};
    smac_iso_assets assets;
    smac_iso_assets_init(&assets);
    for (size_t i = 0; i < sizeof hashes / sizeof hashes[0]; ++i) {
        uint8_t *data;
        size_t len;
        path = find_hash(vfs, hashes[i]);
        CHECK(path && smac_vfs_read_file(vfs, path, SMAC_MAP_MAX_FILE_BYTES, &data, &len) == 0);
        if (i == 0)
            CHECK(smac_map_decode(data, len, &map) == 0);
        else if (i == 1)
            CHECK(smac_iso_assets_load_terrain_pcx(&assets, data, len) == 0);
        else if (i == 2) {
            int rc = smac_iso_assets_load_font_ttf(&assets, data, len, 10);
            CHECK(rc == 0 || rc == SMAC_TTF_ERR_UNAVAILABLE);
        } else
            CHECK(smac_iso_assets_load_model_cvr(&assets, slots[i - 3], data, len) == 0);
        free(data);
    }
    smac_world world = {0};
    CHECK(smac_world_init_from_map(&world, &rules, &map, 1, 1u << 1) == 0);
    /* World initialization spawns faction 1's colony before its escort. */
    CHECK(world.unit_count && world.units[0].faction_id == 1);
    CHECK(smac_world_found_base(&world, world.units[0].id, "Test Base", NULL) == 0);
    CHECK(world.base_count == 1 && world.bases[0].faction_id == 1);
    smac_iso_camera camera = { .center_x = world.bases[0].x, .center_y = world.bases[0].y,
                               .elev_px = SMAC_ISO_DEFAULT_ELEV_PX };
    enum { W = 800, H = 600 };
    uint32_t *frame = malloc(W * H * sizeof *frame);
    CHECK(frame && smac_iso_render_world(&world, &assets, &camera, 0, -1, -1, frame, W, H) == 0);
    CHECK(assets.voxel_cache.count > 0);
    check_backends(frame, W, H);
    const char *dump = getenv("SMAC_DUMP_ISO_PPM");
    if (dump) {
        FILE *ppm = fopen(dump, "wb");
        CHECK(ppm && fprintf(ppm, "P6\n%d %d\n255\n", W, H) > 0);
        for (size_t i = 0; i < W * H; ++i) {
            uint32_t px = frame[i];
            unsigned char rgb[] = {(unsigned char)(px >> 24), (unsigned char)(px >> 16), (unsigned char)(px >> 8)};
            CHECK(fwrite(rgb, 1, sizeof rgb, ppm) == sizeof rgb);
        }
        CHECK(fclose(ppm) == 0);
    }
    free(frame);
    smac_world_free(&world);
    smac_iso_assets_free(&assets);
    smac_map_free(&map);
    smac_rules_free(&rules);
    smac_vfs_close(vfs);
}

int main(void)
{
    test_voxel_and_lru();
    test_iso_synthetic_and_backends();
    test_owner_real_assets();
    return EXIT_SUCCESS;
}
