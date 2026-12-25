/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fmt/hd_img.h"
#include "platform/platform.h"
#include "render/iso.h"
#include "render/postfx.h"
#include "render/voxel.h"
#include "ui/internal.h"

#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); \
    exit(EXIT_FAILURE); } } while (0)

enum { W = 640, H = 480, N = W * H };

static void scene(void)
{
    static const smac_rules rules = {0};
    smac_world w = {0};
    smac_ui_state ui = {0};
    smac_iso_assets a;
    uint32_t *frames[4];
    smac_iso_assets_init(&a);
    w.rules = &rules; w.axis_x = 24; w.axis_y = 24;
    w.tile_count = 12u * 24u;
    w.tiles = calloc(w.tile_count, sizeof *w.tiles);
    w.units = calloc(2, sizeof *w.units);
    w.protos = calloc(2, sizeof *w.protos);
    w.bases = calloc(1, sizeof *w.bases);
    CHECK(w.tiles && w.units && w.protos && w.bases);
    w.active_faction = 1; w.factions[1].active = 1; w.factions[1].is_human = 1;
    w.factions[2].active = 1;
    for (size_t i = 0; i < w.tile_count; ++i) {
        w.tiles[i].visibility_mask = 0xfe;
        w.tiles[i].altitude_level = (i % 12u < 3u) ? 0 : 3;
        w.tiles[i].contour = (uint8_t)(i % 7u * 16u);
        w.tiles[i].owner = (i % 12u < 6u) ? 1 : 2;
    }
    w.tiles[10 * 12 + 5].items = SMAC_ITEM_FUNGUS;
    w.tiles[11 * 12 + 5].items = SMAC_ITEM_BOREHOLE;
    w.tiles[12 * 12 + 5].items = SMAC_ITEM_MONOLITH;
    w.tiles[9 * 12 + 5].altitude_level = 6;
    w.tiles[9 * 12 + 5].rockiness = 2;
    w.tiles[10 * 12 + 7].visibility_mask = 0;
    w.unit_count = w.unit_cap = w.proto_count = 2;
    w.base_count = w.base_cap = 1;
    w.protos[0] = (smac_sim_proto){.active = 1, .chassis_id = 1, .speed = 2, .offense = 1, .defense = 1};
    w.protos[1] = (smac_sim_proto){.active = 1, .triad = 2, .speed = 4, .offense = 1, .defense = 1};
    w.units[0] = (smac_sim_unit){.id = 1, .alive = 1, .faction_id = 1, .x = 10, .y = 10, .hp = 10, .max_hp = 10};
    w.units[1] = (smac_sim_unit){.id = 2, .alive = 1, .faction_id = 1, .proto_id = 1, .x = 12, .y = 10, .hp = 10, .max_hp = 10};
    w.bases[0] = (smac_sim_base){.id = 1, .alive = 1, .faction_id = 1, .x = 10, .y = 12, .pop_size = 3, .name = "Test"};
    ui.screen = SMAC_UI_SCREEN_MAP; ui.viewer_faction = 1;
    ui.cursor_x = 10; ui.cursor_y = 10;
    ui.viewport_w = W; ui.viewport_h = H;
    ui.cam.anim_enabled = 1;
    smac_ui_center_on(&ui, &w, 10, 10);
    for (unsigned i = 0; i < 4; ++i) { frames[i] = malloc(N * sizeof **frames); CHECK(frames[i]); }
    uint64_t hash = smac_world_hash(&w);
    smac_rng rng = w.rng;
    for (unsigned i = 0; i < 3; ++i) {
        ui.prefs.graphics_mode = (uint8_t)i; ui.anim_tick = 0;
        CHECK(smac_ui_render(&ui, &w, &a, frames[i], W, H) == 0);
        CHECK(smac_world_hash(&w) == hash && memcmp(&w.rng, &rng, sizeof rng) == 0);
        for (unsigned j = 0; j < i; ++j) CHECK(memcmp(frames[i], frames[j], N * sizeof **frames) != 0);
    }
    ui.anim_tick = 12;
    CHECK(smac_ui_render(&ui, &w, &a, frames[3], W, H) == 0);
    CHECK(memcmp(frames[2], frames[3], N * sizeof **frames) != 0);
    CHECK(smac_world_hash(&w) == hash && memcmp(&w.rng, &rng, sizeof rng) == 0);
    smac_iso_set_unit_facing(&a, 1, 10, 10, 12, 10);
    smac_sim_unit u = {.id = 1, .x = 12, .y = 10};
    uint8_t east = smac_iso_get_unit_facing(&a, &u);
    smac_iso_set_unit_facing(&a, 1, 10, 10, 8, 10);
    u.x = 8;
    uint8_t west = smac_iso_get_unit_facing(&a, &u);
    CHECK(east < 8 && west < 8 && east != west);
    static const uint8_t kinds[] = {0, 2, 3, 4};
    for (unsigned i = 0; i < 4; ++i) {
        smac_ui_record_combat_fx_ex(&ui, 10, 10, 12, 10, 0, kinds[i], "");
        ui.fx_ticks_left = 8; ui.fx_shake_ticks = 0;
        CHECK(smac_ui_render(&ui, &w, &a, frames[i], W, H) == 0);
        for (unsigned j = 0; j < i; ++j) CHECK(memcmp(frames[i], frames[j], N * sizeof **frames) != 0);
    }
    for (unsigned i = 0; i < 4; ++i) free(frames[i]);
    smac_iso_assets_free(&a);
    smac_world_free(&w);
}

static void voxel(void)
{
    smac_cvr m = {0};
    smac_voxel_sprite s[2] = {{0}, {0}};
    smac_voxel_cache cache;
    m.frame_count = m.object_count = m.lod_count = m.frame_count_total = 1;
    m.voxel_count = 4;
    m.objects = calloc(1, sizeof *m.objects); m.lods = calloc(1, sizeof *m.lods);
    m.frames = calloc(1, sizeof *m.frames); m.voxels = calloc(4, sizeof *m.voxels);
    CHECK(m.objects && m.lods && m.frames && m.voxels);
    m.objects[0].lod_count = 1; m.lods[0].voxel_count = 4; m.lods[0].voxel_scale = 1.0f;
    m.frames[0].matrix[0] = m.frames[0].matrix[4] = m.frames[0].matrix[8] = 1.0f;
    for (unsigned i = 0; i < 4; ++i) {
        m.voxels[i] = (smac_cvr_voxel){.x = (int16_t)(i * 3), .y = (int16_t)(i % 2), .z = (int16_t)(i * 2), .color_index = 100, .normal_index = (uint16_t)(i * 100)};
    }
    for (unsigned i = 0; i < 256; ++i) {
        for (unsigned c = 0; c < 3; ++c) m.palette.rgb[i * 3 + c] = (uint8_t)i;
        for (unsigned row = 0; row < SMAC_CVR_SHADE_LEVELS; ++row) m.palette.shade_index[row * 256 + i] = (uint8_t)(32 + row * 6);
    }
    for (unsigned q = 0; q < 2; ++q) {
        CHECK(smac_voxel_rasterize_ex(&m, 0, 0.0f, 0xff0000u, 48, 36, (uint8_t)q, &s[q]) == 0);
        size_t nonzero = 0;
        for (size_t i = 0; i < 48u * 36u; ++i) nonzero += s[q].rgba[i] != 0;
        CHECK(nonzero > 0);
    }
    CHECK(memcmp(s[0].rgba, s[1].rgba, 48u * 36u * sizeof(uint32_t)) != 0);
    smac_voxel_cache_init(&cache);
    const smac_voxel_sprite *classic = smac_voxel_cache_get_ex(&cache, 1, &m, 0, 0, 0xff0000u, 48, 36, 0);
    const smac_voxel_sprite *hd = smac_voxel_cache_get_ex(&cache, 1, &m, 0, 0, 0xff0000u, 48, 36, 1);
    CHECK(classic && hd && classic != hd && cache.count == 2);
    CHECK(smac_voxel_cache_peek_ex(&cache, 1, 0, 0, 0xff0000u, 48, 36, 0) == classic);
    CHECK(smac_voxel_cache_peek_ex(&cache, 1, 0, 0, 0xff0000u, 48, 36, 1) == hd);
    smac_voxel_cache_free(&cache);
    smac_voxel_sprite_free(&s[0]); smac_voxel_sprite_free(&s[1]); smac_cvr_free(&m);
}

static void postfx(void)
{
    uint32_t pixels[16 * 16], before[16 * 16];
    smac_iso_assets a;
    smac_iso_assets_init(&a);
    for (size_t i = 0; i < 16u * 16u; ++i) pixels[i] = 0x80a0c0ffu;
    memcpy(before, pixels, sizeof pixels);
    for (uint8_t mode = 0; mode < 2; ++mode) {
        smac_postfx_apply_map(pixels, 16, 16, 8, &a, NULL, NULL, 1, 0, mode);
        CHECK(memcmp(pixels, before, sizeof pixels) == 0);
    }
    smac_postfx_apply_map(pixels, 16, 16, 8, &a, NULL, NULL, 1, 0, 2);
    CHECK(memcmp(pixels + 8 * 16, before + 8 * 16, 8 * 16 * sizeof(uint32_t)) == 0);
    smac_iso_assets_free(&a);
}

static uint32_t crc32_bytes(const uint8_t *p, size_t n)
{
    uint32_t crc = 0xffffffffu;
    for (size_t i = 0; i < n; ++i) {
        crc ^= p[i];
        for (unsigned b = 0; b < 8; ++b) crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return crc ^ 0xffffffffu;
}

static void be32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}

static size_t chunk(uint8_t *p, const char *type, const uint8_t *data, size_t n)
{
    be32(p, (uint32_t)n); memcpy(p + 4, type, 4);
    if (n) memcpy(p + 8, data, n);
    be32(p + 8 + n, crc32_bytes(p + 4, n + 4));
    return n + 12;
}

static void images(void)
{
    uint8_t bmp[70] = {'B','M',70,0,0,0,0,0,0,0,54,0,0,0,40,0,0,0,2,0,0,0,2,0,0,0,1,0,24,0};
    uint8_t tga[34] = {0,0,2,0,0,0,0,0,0,0,0,0,2,0,2,0,32,0x28};
    uint8_t png[128] = {137,80,78,71,13,10,26,10};
    const uint8_t ihdr[13] = {0,0,0,2,0,0,0,2,8,2,0,0,0};
    const uint8_t raw[14] = {0,255,0,0,0,255,0,0,0,0,255,255,255,255};
    uint8_t z[25] = {0x78,0x01,0x01,14,0,0xf1,0xff};
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < sizeof raw; ++i) { a = (a + raw[i]) % 65521u; b = (b + a) % 65521u; }
    memcpy(z + 7, raw, sizeof raw); be32(z + 21, (b << 16) | a);
    size_t n = 8; n += chunk(png + n, "IHDR", ihdr, sizeof ihdr);
    n += chunk(png + n, "IDAT", z, sizeof z); n += chunk(png + n, "IEND", NULL, 0);
    for (size_t i = 54; i < sizeof bmp; ++i) bmp[i] = (uint8_t)(i * 3u);
    for (size_t i = 18; i < sizeof tga; ++i) tga[i] = (uint8_t)(i * 5u);
    const uint8_t *data[] = {bmp, tga, png};
    size_t lengths[] = {sizeof bmp, sizeof tga, n};
    for (unsigned i = 0; i < 3; ++i) {
        smac_hd_image img = {0};
        CHECK(smac_hd_img_decode(data[i], lengths[i], &img) == 0);
        CHECK(img.width == 2 && img.height == 2 && img.rgba);
        smac_hd_img_free(&img);
        CHECK(smac_hd_img_decode(data[i], lengths[i] / 2, &img) == -1);
        CHECK(!img.rgba && !img.width && !img.height);
        smac_hd_img_free(&img);
    }
    png[29] ^= 1u;
    smac_hd_image bad = {0};
    CHECK(smac_hd_img_decode(png, n, &bad) == -1);
    smac_hd_img_free(&bad);
}

int main(void)
{
    smac_settings s;
    scene(); voxel(); postfx(); images();
    smac_settings_defaults(&s);
    smac_settings_parse(&s, "[video]\ngraphics_mode = 1\nhd_pack = /opt/hd\n");
    CHECK(s.graphics_mode == 1 && strcmp(s.hd_pack, "/opt/hd") == 0);
    smac_settings_parse(&s, "[video]\ngraphics_mode = 9\n");
    CHECK(s.graphics_mode == 2);
    puts("graphics_hd: ok");
    return 0;
}
