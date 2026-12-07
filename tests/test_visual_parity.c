/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <inttypes.h>
#ifndef SMAC_NO_SDL_BACKENDS
#include <SDL.h>
#endif
#include "core/replay.h"
#include "fmt/cvr.h"
#include "fmt/pcx.h"
#include "fmt/sav.h"
#include "render/iso.h"
#include "render/render.h"
#include "ui/session.h"
#include "ui/internal.h"
#include "vfs/vfs.h"

#define CHECK(e) do { if (!(e)) { \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #e); \
    exit(EXIT_FAILURE); \
} } while (0)

enum { WIDTH = 1024, HEIGHT = 768, PIXELS = WIDTH * HEIGHT };
static struct smac_replay replay;

#ifndef SMAC_NO_SDL_BACKENDS
static void check_backends(const uint32_t *frame, unsigned w, unsigned h)
{
    size_t n = (size_t)w * h;
    uint32_t *soft_px = malloc(n * sizeof *soft_px);
    uint32_t *gles2_px = malloc(n * sizeof *gles2_px);
    CHECK(soft_px && gles2_px);
    CHECK(SDL_Init(SDL_INIT_VIDEO) == 0);
    SDL_Window *win = SDL_CreateWindow("visual parity", 0, 0, (int)w, (int)h,
                                       SDL_WINDOW_HIDDEN | SDL_WINDOW_OPENGL);
    CHECK(win);
    struct smac_renderer *soft = smac_renderer_create(SMAC_RENDER_SOFT, NULL, w, h, 0);
    struct smac_renderer *gles2 = smac_renderer_create(SMAC_RENDER_GLES2, win, w, h, 0);
    CHECK(soft && gles2);
    CHECK(strcmp(smac_renderer_name(soft), "soft") == 0);
    CHECK(strcmp(smac_renderer_name(gles2), "gles2") == 0);
    CHECK(smac_renderer_draw_rgba(soft, frame, w, h) == 0);
    CHECK(smac_renderer_draw_rgba(gles2, frame, w, h) == 0);
    CHECK(smac_renderer_readback(soft, soft_px, n) == 0);
    CHECK(smac_renderer_readback(gles2, gles2_px, n) == 0);
    CHECK(memcmp(soft_px, gles2_px, n * 4u) == 0);
    smac_renderer_destroy(gles2);
    smac_renderer_destroy(soft);
    SDL_DestroyWindow(win);
    SDL_Quit();
    free(gles2_px);
    free(soft_px);
}
#endif

/* Mix numeric words explicitly: native byte order never enters the digest. */
static void mix_pixels(const uint32_t *px, size_t n)
{
    for (size_t i = 0; i < n; ++i)
        smac_replay_mix_u32(&replay, 1, px[i]);
}

static void check_fonts(void)
{
    smac_iso_assets assets;
    uint32_t guarded[256 * 64 + 2];
    smac_iso_assets_init(&assets);
    for (int role = SMAC_ISO_FONT_UI; role <= SMAC_ISO_FONT_TITLE; ++role) {
        memset(guarded, 0, sizeof guarded);
        guarded[0] = guarded[256 * 64 + 1] = 0x12345678u;
        int32_t width = smac_iso_measure_text_ex(&assets, role, "Ab09");
        int32_t height = smac_iso_font_line_height(&assets, role);
        CHECK(width > 0 && width < 248 && height > 0 && height < 56);
        smac_iso_draw_text_ex(&assets, role, guarded + 1, 256, 64, 4, 4,
                              "Ab09", 0xE0C080FFu);
        size_t writes = 0;
        for (size_t i = 0; i < 256u * 64u; ++i) {
            if (guarded[i + 1]) {
                CHECK(i % 256 >= 4 && i / 256 >= 4);
                ++writes;
            }
        }
        CHECK(writes > 0);
        CHECK(guarded[0] == 0x12345678u && guarded[256 * 64 + 1] == 0x12345678u);
        smac_replay_mix_i32(&replay, 2, width);
        smac_replay_mix_i32(&replay, 3, height);
        mix_pixels(guarded + 1, 256u * 64u);
    }
    smac_iso_assets_free(&assets);
}

static void make_model(smac_cvr *m)
{
    static const int shifts[4] = {0, 2, -2, 1};
    *m = (smac_cvr){0};
    m->frame_count = 4;
    m->object_count = m->lod_count = 1;
    m->voxel_count = 8;
    m->frame_count_total = 4;
    m->objects = calloc(1, sizeof *m->objects);
    m->lods = calloc(1, sizeof *m->lods);
    m->voxels = calloc(8, sizeof *m->voxels);
    m->frames = calloc(4, sizeof *m->frames);
    CHECK(m->objects && m->lods && m->voxels && m->frames);
    m->objects[0].lod_count = 1;
    m->lods[0].voxel_scale = 1.0f;
    m->lods[0].voxel_count = 8;
    for (unsigned i = 0; i < 4; ++i) {
        m->frames[i].translation[0] = (float)shifts[i];
        m->frames[i].matrix[0] = 1.0f;
        m->frames[i].matrix[4] = 1.0f;
        /* Translation alone is removed by sprite fitting. Vary the pose too. */
        m->frames[i].matrix[8] = 1.0f + (float)i * 0.25f;
    }
    for (unsigned i = 0; i < 8; ++i) {
        m->voxels[i] = (smac_cvr_voxel){
            .x = (int16_t)(i * 3), .y = (int16_t)(i % 3),
            .z = (int16_t)((i % 2) * 4), .color_index = 245,
            .normal_index = (uint16_t)(((i % 3 == 0 ? 0u : i % 3 == 1 ? 16u : 31u) << 6) | (i * 7))
        };
    }
    for (unsigned i = 0; i < 256; ++i)
        for (unsigned c = 0; c < 3; ++c)
            m->palette.rgb[i * 3 + c] = (uint8_t)i;
    for (unsigned row = 0; row < SMAC_CVR_SHADE_LEVELS; ++row)
        for (unsigned i = 0; i < 256; ++i)
            m->palette.shade_index[row * 256 + i] = (uint8_t)(32 + row * 6);
}

static void check_trim(smac_cvr *m)
{
    for (unsigned pass = 0; pass < 2; ++pass) {
        smac_voxel_sprite red = {0}, green = {0};
        for (size_t i = 0; i < m->voxel_count; ++i)
            m->voxels[i].color_index = pass ? 149 : 245;
        CHECK(smac_voxel_rasterize(m, 0, 0.0f, 0xff0000u, 64, 64, &red) == 0);
        CHECK(smac_voxel_rasterize(m, 0, 0.0f, 0x00ff00u, 64, 64, &green) == 0);
        CHECK(memcmp(red.rgba, green.rgba, 64u * 64u * 4u) != 0);
        unsigned first = 0, different = 0, writes = 0;
        for (size_t i = 0; i < 64u * 64u; ++i) {
            uint32_t p = red.rgba[i];
            if (!(p & 255u)) continue;
            unsigned lum = ((p >> 24) * 77u + ((p >> 16) & 255u) * 150u +
                            ((p >> 8) & 255u) * 29u) >> 8;
            CHECK((p >> 24) > 0 && (p & 0x00ffff00u) == 0);
            if (writes && lum != first) different = 1;
            if (!writes) first = lum;
            ++writes;
        }
        CHECK(writes && different);
        mix_pixels(red.rgba, 64u * 64u);
        mix_pixels(green.rgba, 64u * 64u);
        smac_voxel_sprite_free(&red);
        smac_voxel_sprite_free(&green);
    }
}

static void check_synthetic_scene(void)
{
    static const smac_rules rules = {0};
    smac_world w = {0};
    smac_ui_state ui = {0};
    smac_iso_assets assets;
    smac_iso_assets_init(&assets);
    w.rules = &rules;
    w.axis_x = 12;
    w.axis_y = 80;
    w.tile_count = 6u * 80u;
    w.tiles = calloc(w.tile_count, sizeof *w.tiles);
    w.units = calloc(1, sizeof *w.units);
    w.protos = calloc(1, sizeof *w.protos);
    w.bases = calloc(1, sizeof *w.bases);
    CHECK(w.tiles && w.units && w.protos && w.bases);
    w.active_faction = 1;
    w.factions[1].active = 1;
    w.factions[1].is_human = 1;
    for (size_t i = 0; i < w.tile_count; ++i) {
        w.tiles[i].visibility_mask = 0xfe;
        w.tiles[i].altitude_level = 3;
        w.tiles[i].owner = 1;
    }
    w.unit_count = w.unit_cap = w.proto_count = w.base_count = w.base_cap = 1;
    w.protos[0] = (smac_sim_proto){.active = 1, .speed = 1, .offense = 1, .defense = 1};
    w.units[0] = (smac_sim_unit){.id = 1, .alive = 1, .faction_id = 1,
        .x = 2, .y = 74, .hp = 8, .max_hp = 10, .moves_thirds = 3, .max_moves_thirds = 3};
    w.bases[0] = (smac_sim_base){.id = 1, .alive = 1, .faction_id = 1,
        .x = 4, .y = 74, .pop_size = 3, .name = "Test"};
    w.tiles[74 * 6 + 1].items = SMAC_ITEM_BUNKER | SMAC_ITEM_SENSOR;
    w.tiles[73 * 6 + 1].items = SMAC_ITEM_AIRBASE;
    ui.screen = SMAC_UI_SCREEN_MAP;
    ui.viewer_faction = 1;
    ui.selected_unit_id = 1;
    ui.cursor_x = 2;
    ui.cursor_y = 74;
    ui.viewport_w = WIDTH;
    ui.viewport_h = HEIGHT;
    ui.console_bezel_w = WIDTH;
    ui.console_bezel_h = 257;
    assets.console_bezel = (smac_iso_sprite){.w = WIDTH, .h = 257,
        .rgba = calloc(WIDTH * 257u, sizeof(uint32_t))};
    CHECK(assets.console_bezel.rgba);
    smac_ui_center_on(&ui, &w, 2, 74);
    smac_ui_layout lay;
    smac_ui_compute_layout_for_ui(&ui, WIDTH, HEIGHT, &lay);
    CHECK(lay.has_console == 1 && ui.cam.view_h == (uint16_t)lay.bottom_bar.y);
    int32_t sx, sy, px_t, py_t;
    CHECK(smac_iso_tile_to_screen(&w, &ui.cam, 1, 2, 74, WIDTH, HEIGHT, &sx, &sy) == 0);
    CHECK(sy >= 0 && sy < lay.bottom_bar.y - 16);
    CHECK(smac_iso_pick_tile(&w, &ui.cam, 1, WIDTH, HEIGHT, sx, sy, &px_t, &py_t) == 0 &&
          px_t == 2 && py_t == 74);
    smac_replay_mix_i32(&replay, 4, sx);
    smac_replay_mix_i32(&replay, 5, sy);
    smac_replay_mix_i32(&replay, 6, ui.cam.center_y);
    smac_replay_mix_u32(&replay, 7, ui.cam.view_h);
    make_model(&assets.models[SMAC_ISO_MODEL_INFANTRY]);
    assets.has_model[SMAC_ISO_MODEL_INFANTRY] = 1;
    check_trim(&assets.models[SMAC_ISO_MODEL_INFANTRY]);
    for (unsigned i = SMAC_TER_BUNKER; i <= SMAC_TER_SENSOR; ++i) {
        smac_iso_sprite *sp = &assets.ter_sprites[i];
        *sp = (smac_iso_sprite){.w = 8, .h = 8, .anchor_x = 4, .anchor_y = 4,
                              .rgba = malloc(64 * sizeof(uint32_t))};
        CHECK(sp->rgba);
        for (unsigned p = 0; p < 64; ++p) sp->rgba[p] = 0x804020ffu + (i << 16);
    }
    uint32_t *frames[4];
    uint64_t wh0 = smac_world_hash(&w);
    smac_rng rng0 = w.rng;
    for (unsigned i = 0; i < 4; ++i) {
        frames[i] = malloc(PIXELS * sizeof(uint32_t));
        CHECK(frames[i]);
        ui.anim_tick = i * 6;
        CHECK(smac_ui_render(&ui, &w, &assets, frames[i], WIDTH, HEIGHT) == 0);
        CHECK(smac_world_hash(&w) == wh0 && !memcmp(&w.rng, &rng0, sizeof rng0));
        CHECK(assets.voxel_cache.count <= SMAC_VOXEL_CACHE_CAPACITY);
        mix_pixels(frames[i], PIXELS);
    }
    CHECK(memcmp(frames[0], frames[1], PIXELS * 4u) != 0);
#ifndef SMAC_NO_SDL_BACKENDS
    check_backends(frames[1], WIDTH, HEIGHT);
#endif
    /* Suppress the cursor to ensure the model itself animates. */
    ui.cursor_x = ui.cursor_y = -1;
    ui.anim_tick = 0;
    CHECK(smac_ui_render(&ui, &w, &assets, frames[2], WIDTH, HEIGHT) == 0);
    ui.anim_tick = 6;
    CHECK(smac_ui_render(&ui, &w, &assets, frames[3], WIDTH, HEIGHT) == 0);
    CHECK(memcmp(frames[2], frames[3], PIXELS * 4u) != 0);
    /* Conversely, freeze the model and check only the cursor pulse. */
    assets.models[SMAC_ISO_MODEL_INFANTRY].frame_count = 1;
    ui.cursor_x = 2;
    ui.cursor_y = 74;
    ui.anim_tick = 0;
    CHECK(smac_ui_render(&ui, &w, &assets, frames[2], WIDTH, HEIGHT) == 0);
    ui.anim_tick = 6;
    CHECK(smac_ui_render(&ui, &w, &assets, frames[3], WIDTH, HEIGHT) == 0);
    CHECK(memcmp(frames[2], frames[3], PIXELS * 4u) != 0);
    assets.models[SMAC_ISO_MODEL_INFANTRY].frame_count = 4;
    CHECK(smac_world_hash(&w) == wh0 && !memcmp(&w.rng, &rng0, sizeof rng0));
    /* Freeze presentation time while comparing unit order badges. */
    ui.anim_tick = 0;
    for (unsigned i = 0; i < 3; ++i) {
        static const uint8_t orders[] = {SMAC_ORDER_NONE, SMAC_ORDER_HOLD, SMAC_ORDER_SENTRY};
        w.units[0].order = orders[i];
        wh0 = smac_world_hash(&w);
        CHECK(smac_ui_render(&ui, &w, &assets, frames[i], WIDTH, HEIGHT) == 0);
        CHECK(smac_world_hash(&w) == wh0 && !memcmp(&w.rng, &rng0, sizeof rng0));
        mix_pixels(frames[i], PIXELS);
    }
    CHECK(memcmp(frames[0], frames[1], PIXELS * 4u) != 0);
    CHECK(memcmp(frames[0], frames[2], PIXELS * 4u) != 0);
    CHECK(memcmp(frames[1], frames[2], PIXELS * 4u) != 0);
    w.units[0].order = SMAC_ORDER_TERRAFORM_BASE;
    wh0 = smac_world_hash(&w);
    CHECK(smac_ui_render(&ui, &w, &assets, frames[3], WIDTH, HEIGHT) == 0);
    for (unsigned i = 0; i < 3; ++i)
        CHECK(memcmp(frames[i], frames[3], PIXELS * 4u) != 0);
    CHECK(smac_world_hash(&w) == wh0 && !memcmp(&w.rng, &rng0, sizeof rng0));
    CHECK(assets.voxel_cache.count <= SMAC_VOXEL_CACHE_CAPACITY);
    mix_pixels(frames[3], PIXELS);
    for (unsigned i = 0; i < 4; ++i) free(frames[i]);
    smac_ui_free(&ui);
    smac_iso_assets_free(&assets);
    smac_world_free(&w);
}

static const char *find_hash(const smac_vfs *vfs, uint64_t wanted)
{
    const char *found = NULL;
    for (size_t i = 0; i < smac_vfs_count(vfs); ++i) {
        const char *path = smac_vfs_entry_path(vfs, i);
        uint64_t h = UINT64_C(14695981039346656037);
        for (const unsigned char *p = (const unsigned char *)path; *p; ++p) {
            unsigned char c = *p;
            if (c >= 'A' && c <= 'Z') c = (unsigned char)(c + ('a' - 'A'));
            h = (h ^ c) * UINT64_C(1099511628211);
        }
        if (h == wanted) { CHECK(!found); found = path; }
    }
    return found;
}

static uint8_t *read_hash(const smac_vfs *vfs, uint64_t hash, size_t *len)
{
    const char *path = find_hash(vfs, hash);
    uint8_t *buf = NULL;
    CHECK(path);
    CHECK(smac_vfs_read_file(vfs, path, 16u * 1024u * 1024u, &buf, len) == 0);
    return buf;
}

static void check_owner_assets(smac_vfs *vfs)
{
    smac_iso_assets a;
    size_t len;
    smac_iso_assets_init(&a);
    uint8_t *buf = read_hash(vfs, UINT64_C(0x132112a6d33b1799), &len);
    CHECK(smac_iso_assets_load_terrain_pcx(&a, buf, len) == 0);
    free(buf);
    for (unsigned i = 0; i < SMAC_ISO_BIOME_COUNT; ++i) {
        CHECK(a.has_biome[i] == 1 && a.biomes[i].rgba);
        uint32_t p = a.biomes[i].avg_rgba;
        unsigned r = p >> 24, g = (p >> 16) & 255u, b = (p >> 8) & 255u;
        if (i == SMAC_ISO_BIOME_DEEP_SEA || i == SMAC_ISO_BIOME_SHELF) {
            CHECK(b > r && g > r);
            smac_iso_swatch sw = a.biomes[i];
            for (size_t p = 0; p < (size_t)sw.width * sw.height; ++p) {
                uint32_t px = sw.rgba[p];
                unsigned r = (px >> 24) & 255u;
                unsigned g = (px >> 16) & 255u;
                unsigned b = (px >> 8) & 255u;
                CHECK(!((r >= 240u) && (g <= 16u) && (b >= 240u)));
            }
        }
        if (i == SMAC_ISO_BIOME_ARID) CHECK(r > g && r > b && r >= 70 && r <= 120);
        if (i == SMAC_ISO_BIOME_FUNGUS) CHECK(r > g + 40 && r > b + 40);
    }
    CHECK(((a.biomes[SMAC_ISO_BIOME_RAINY].avg_rgba >> 16) & 255u) >=
          ((a.biomes[SMAC_ISO_BIOME_ARID].avg_rgba >> 16) & 255u));
    buf = read_hash(vfs, UINT64_C(0xf2d1957bb36954fe), &len);
    CHECK(smac_iso_assets_load_ter_pcx(&a, buf, len) == 0);
    free(buf);
    for (unsigned i = 0; i < SMAC_TER_COUNT; ++i) CHECK(a.ter_sprites[i].rgba);
    static const uint64_t fonts[] = {UINT64_C(0x6c0b013a45b13ad2),
        UINT64_C(0x00bbbb035e884870), UINT64_C(0x3cb096124faefc54)};
    for (unsigned i = 0; i < 3; ++i) {
        buf = read_hash(vfs, fonts[i], &len);
        int rc = i == 0 ? smac_iso_assets_load_font_ttf(&a, buf, len, 12) :
                 i == 1 ? smac_iso_assets_load_bold_font_ttf(&a, buf, len, 12) :
                          smac_iso_assets_load_title_font_ttf(&a, buf, len, 20);
        free(buf);
        CHECK(rc == 0 || rc == SMAC_TTF_ERR_UNAVAILABLE);
        if (rc == 0) {
            const smac_ttf *font = i == 0 ? &a.font : i == 1 ? &a.bold_font : &a.title_font;
            CHECK(font->line_height > 0);
            CHECK(smac_iso_font_line_height(&a, (int)i) > 0);
            CHECK(smac_iso_measure_text_ex(&a, (int)i, "Ab09") > 0);
        }
    }
    smac_iso_assets_free(&a);
}

static char *fixture_path(const smac_vfs *vfs, const char *root, uint64_t hash)
{
    const char *rel = find_hash(vfs, hash);
    CHECK(rel);
    const char *prefix = root[0] == '/' ? "" : getenv("PWD");
    CHECK(prefix && (root[0] == '/' || prefix[0] == '/'));
    size_t n = strlen(prefix) + strlen(root) + strlen(rel) + 3;
    char *path = malloc(n);
    CHECK(path);
    CHECK(snprintf(path, n, "%s%s%s/%s", prefix, *prefix ? "/" : "", root, rel) > 0);
    return path;
}

static unsigned selected_slot(const smac_world *w, const smac_sim_unit *u)
{
    const smac_sim_proto *p = u->proto_id < w->proto_count ? &w->protos[u->proto_id] : NULL;
    if (p && p->plan == 8) return SMAC_ISO_MODEL_COLONY;
    if (p && p->plan == 9) return SMAC_ISO_MODEL_FORMER;
    if (!u->faction_id || (p && p->is_psi_weapon)) return SMAC_ISO_MODEL_NATIVE;
    if (p && p->triad == 2) return SMAC_ISO_MODEL_AIR;
    if (p && p->triad == 1) return SMAC_ISO_MODEL_FOIL;
    return p && p->speed >= 2 ? SMAC_ISO_MODEL_ROVER : SMAC_ISO_MODEL_INFANTRY;
}

static void check_owner_frame(smac_session *s)
{
    uint32_t *first = malloc(PIXELS * sizeof *first);
    CHECK(first);
    uint64_t hash = smac_world_hash(&s->world);
    smac_rng rng = s->world.rng;
    s->ui.anim_tick = 0;
    CHECK(smac_session_render(s) == 0);
    memcpy(first, s->fb, PIXELS * sizeof *first);
    s->ui.anim_tick = 6;
    CHECK(smac_session_render(s) == 0);
    const smac_sim_unit *selected = smac_ui_find_unit(&s->world, s->ui.selected_unit_id);
    if (selected) {
        unsigned slot = selected_slot(&s->world, selected);
        if (s->assets.has_model[slot] && s->assets.models[slot].frame_count > 1)
            CHECK(memcmp(first, s->fb, PIXELS * sizeof *first) != 0);
    }
    CHECK(smac_world_hash(&s->world) == hash && !memcmp(&s->world.rng, &rng, sizeof rng));
    CHECK(s->assets.voxel_cache.count <= SMAC_VOXEL_CACHE_CAPACITY);
#ifndef SMAC_NO_SDL_BACKENDS
    check_backends(s->fb, WIDTH, HEIGHT);
#endif
    free(first);
}

static void check_owner(void)
{
    const char *dir = getenv("SMAC_OWNER_DIR");
    if (!dir || !*dir) return;
    smac_vfs *vfs = smac_vfs_open(dir, NULL);
    CHECK(vfs);
    check_owner_assets(vfs);
    smac_vfs_close(vfs);
    const char *fixtures = getenv("SMAC_FIXTURE_DIR");
    char *paths[2] = {NULL, NULL};
    if (fixtures && *fixtures) {
        vfs = smac_vfs_open(fixtures, NULL);
        CHECK(vfs);
        paths[0] = fixture_path(vfs, fixtures, UINT64_C(0x60062f525328191f));
        paths[1] = fixture_path(vfs, fixtures, UINT64_C(0x9fbd887fe1cb8e20));
        smac_vfs_close(vfs);
    }
    smac_session sessions[2] = {0};
    for (unsigned i = 0; i < 2; ++i) {
        smac_session_cfg cfg = {.data_dir = dir, .scenario_rel = paths[i],
            .use_expansion = (uint8_t)i, .vw = WIDTH, .vh = HEIGHT,
            .use_worldgen = (uint8_t)(i == 1 && !paths[i]), .has_seed = 1, .seed = 123};
        CHECK(smac_session_open(&sessions[i], &cfg, NULL) == 0);
        CHECK(sessions[i].assets.console_bezel.rgba);
        check_owner_frame(&sessions[i]);
    }
    const smac_iso_sprite *a = &sessions[0].assets.console_bezel;
    const smac_iso_sprite *b = &sessions[1].assets.console_bezel;
    CHECK(a->w != b->w || a->h != b->h ||
          memcmp(a->rgba, b->rgba, (size_t)a->w * a->h * 4u) != 0);
    if (paths[1] && sessions[1].world.base_count > 0) {
        smac_session *s = &sessions[1];
        const smac_sim_base *base = &s->world.bases[0];
        smac_ui_layout lay;
        smac_ui_compute_layout_for_ui(&s->ui, WIDTH, HEIGHT, &lay);
        CHECK(lay.has_console);
        int32_t sx, sy;
        CHECK(smac_iso_tile_to_screen(&s->world, &s->ui.cam, s->ui.viewer_faction,
              base->x, base->y, WIDTH, HEIGHT, &sx, &sy) == 0);
        CHECK(sy >= 0 && sy < lay.bottom_bar.y - 32);
    }
    for (unsigned i = 0; i < 2; ++i) {
        smac_session_close(&sessions[i]);
        free(paths[i]);
    }
}

int main(void)
{
    smac_replay_init(&replay);
    check_fonts();
    check_synthetic_scene();
    check_owner();
    printf("L4_VISUAL_DIGEST=%016" PRIx64 "\n", smac_replay_digest(&replay));
    return EXIT_SUCCESS;
}
