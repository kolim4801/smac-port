/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "audio/audio.h"
#include "fmt/scenario_txt.h"
#include "render/voxel.h"
#include "sim/internal.h"
#include "ui/internal.h"
#include "ui/session.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __func__, __LINE__, #x); return 1; } } while (0)

static int test_audio_ring_and_mix(void)
{
    smac_ui_state ui = {0};
    smac_audio_engine eng;
    int16_t pcm[1024], out[512];
    for (unsigned i = 0; i < 20; ++i) {
        if (i % 3 == 0) smac_ui_emit_audio_cue(&ui, (uint8_t)i);
        else if (i % 3 == 1) smac_ui_emit_audio_battle(&ui);
        else smac_ui_emit_audio_speech(&ui, "synthetic.wav", 0);
    }
    CHECK(ui.audio_evt_count == SMAC_UI_AUDIO_EVT_CAP);
    CHECK(ui.audio_evts[0].kind == SMAC_UI_AEVT_BATTLE);
    smac_ui_clear_audio_evts(&ui);
    CHECK(ui.audio_evt_count == 0);
    for (size_t i = 0; i < 1024; ++i) pcm[i] = (i & 8u) ? 4000 : -4000;
    smac_audio_init(&eng, NULL, 123);
    CHECK(smac_audio_register_pcm(&eng, 1, pcm, 1024, 44100, 1) == 0);
    CHECK(smac_audio_play_wav_hash(&eng, 1, 0, 255) == 0);
    CHECK(smac_audio_queue_speech_pcm(&eng, 2, pcm, 1024, 44100, 1, 0) == 0);
    CHECK(smac_audio_mix(&eng, out, 256) == 256);
    size_t i = 0; while (i < 512 && out[i] == 0) ++i;
    CHECK(i < 512 && eng.music_duck_q8 < 256);
    smac_audio_free(&eng);
    return 0;
}

static int test_dialog_cap_and_directives(void)
{
    size_t cap = 1200u * 100u, len = 0;
    char *text = malloc(cap);
    smac_dialog_script script = {0};
    CHECK(text != NULL);
    for (unsigned i = 0; i < 1200; ++i) {
        int n = snprintf(text + len, cap - len,
            "#SEC%u\n#itemlist\n#x -5\n#y -5\n#default 0\n#END\n#caption Cap\nHello world\n", i);
        CHECK(n > 0 && (size_t)n < cap - len);
        len += (size_t)n;
    }
    CHECK(smac_dialog_script_parse((const uint8_t *)text, len, &script) == 0);
    CHECK(script.entry_count == 1200);
    const smac_dialog_entry *entry = smac_dialog_script_find(&script, "SEC1199");
    CHECK(entry && entry->body && !strstr(entry->body, "itemlist") &&
          !strstr(entry->body, "-5") && strstr(entry->body, "Hello world"));
    smac_dialog_script_free(&script);
    free(text);
    return 0;
}

static int test_modal_popup(void)
{
    smac_sim_tile tiles[8] = {0};
    smac_world world = {.active_faction = 1, .axis_x = 4, .axis_y = 4,
                        .tiles = tiles, .tile_count = 8};
    smac_ui_state ui;
    smac_iso_assets assets;
    uint32_t *fb = calloc(640u * 480u, sizeof *fb);
    CHECK(fb != NULL);
    for (size_t i = 0; i < 8; ++i) {
        tiles[i].altitude_level = 4; tiles[i].visibility_mask = 0xff;
    }
    world.factions[1].active = 1; world.factions[1].is_human = 1;
    smac_iso_assets_init(&assets);
    smac_ui_init(&ui, &world, NULL, 640, 480);
    ui.viewer_faction = 1;
    smac_ui_open_modal(&ui, 1, 0, "Test Tech", "Line one\nLine two");
    CHECK(smac_ui_render(&ui, &world, &assets, fb, 640, 480) == 0);
    size_t i = 0; while (i < 640u * 480u && !fb[i]) ++i;
    CHECK(i < 640u * 480u);
    CHECK(smac_ui_handle_event(&ui, &world, NULL, &(smac_input_event){.cmd = SMAC_CMD_CURSOR_RIGHT}) == 0 && ui.modal_open);
    CHECK(smac_ui_handle_event(&ui, &world, NULL, &(smac_input_event){.cmd = SMAC_CMD_SELECT}) == 1 && !ui.modal_open);
    smac_ui_free(&ui); smac_iso_assets_free(&assets); free(fb);
    return 0;
}

static int test_composite_cvr_budget(void)
{
    smac_cvr_object objects[2] = {{.lod_count = 1}, {.name = "gun_mount", .frame_offset = 1}};
    smac_cvr_object weapon_obj = {.lod_count = 1};
    smac_cvr_lod lod = {.voxel_scale = 1, .dims = {2, 2, 2}, .voxel_count = 2};
    smac_cvr_voxel voxels[2] = {{.color_index = 149}, {.x = 1, .z = 1, .color_index = 149}};
    smac_cvr_frame frames[2] = {
        {.matrix = {1,0,0, 0,1,0, 0,0,1}},
        {.translation = {0,0,6}, .matrix = {1,0,0, 0,1,0, 0,0,1}}
    };
    smac_cvr chassis = {.frame_count = 1, .objects = objects, .object_count = 2,
        .lods = &lod, .lod_count = 1, .voxels = voxels, .voxel_count = 2,
        .frames = frames, .frame_count_total = 2};
    chassis.palette.start_index = 1; chassis.palette.color_count = 255;
    memset(chassis.palette.rgb, 176, sizeof chassis.palette.rgb);
    for (size_t i = 0; i < sizeof chassis.palette.shade_index; ++i)
        chassis.palette.shade_index[i] = (uint8_t)(i % 256u);
    smac_cvr weapon = chassis;
    weapon.objects = &weapon_obj; weapon.object_count = 1; weapon.frame_count_total = 1;
    smac_voxel_part parts[2] = {{.cvr = &chassis}, {.cvr = &weapon, .hardpoint_hint = "gun_mount", .offset = {1,0,0}}};
    smac_voxel_sprite single = {0}, composite = {0};
    smac_voxel_cache cache;
    CHECK(smac_voxel_rasterize(&chassis, 0, 0, 0xff0000, 64, 64, &single) == 0);
    CHECK(smac_voxel_rasterize_composite(parts, 2, 0, 0, 0xff0000, 64, 64, &composite) == 0);
    CHECK(single.rgba && composite.rgba && memcmp(single.rgba, composite.rgba, 64u * 64u * sizeof(uint32_t)) != 0);
    smac_voxel_cache_init(&cache);
    for (uint64_t i = 0; i < 80; ++i)
        CHECK(smac_voxel_cache_get_composite(&cache, i + 1, parts, 2, 0, 0, 0xff0000, 64, 64));
    size_t bytes = 0;
    for (size_t i = 0; i < SMAC_VOXEL_CACHE_CAPACITY; ++i)
        if (cache.entries[i].used) bytes += (size_t)cache.entries[i].sprite.width * cache.entries[i].sprite.height * sizeof(uint32_t);
    CHECK(cache.count <= SMAC_VOXEL_CACHE_CAPACITY && bytes <= 1024u * 1024u);
    smac_voxel_cache_free(&cache); smac_voxel_sprite_free(&single); smac_voxel_sprite_free(&composite);
    return 0;
}

static int test_portrait_flc_inactive(void)
{
    smac_portrait_flc p;
    smac_iso_sprite sprite = {0};
    smac_portrait_flc_init(&p);
    CHECK(smac_portrait_flc_sprite(&p, &sprite) == 0 && !sprite.rgba);
    CHECK(smac_portrait_flc_step(&p, 100) == 0);
    smac_portrait_flc_close(&p); smac_portrait_flc_close(&p);
    return 0;
}

static uint64_t pixel_hash(const uint32_t *p, size_t count)
{
    uint64_t h = UINT64_C(14695981039346656037);
    for (size_t i = 0; i < count; ++i)
        for (unsigned j = 0; j < 4; ++j) { h ^= (p[i] >> (j * 8)) & 255u; h *= UINT64_C(1099511628211); }
    return h;
}

static uint64_t region_hash(const uint32_t *fb, unsigned vw, unsigned x0,
                            unsigned x1, unsigned vh)
{
    uint64_t h = UINT64_C(14695981039346656037);
    for (unsigned y = 0; y < vh; ++y)
        for (unsigned x = x0; x < x1; ++x)
            for (unsigned j = 0; j < 4; ++j) {
                h ^= (fb[(size_t)y * vw + x] >> (j * 8)) & 255u;
                h *= UINT64_C(1099511628211);
            }
    return h;
}

static int test_split_screen_fow_isolation(void)
{
    smac_sim_tile tiles[288] = {0};
    smac_sim_unit units[2] = {
        {.alive = 1, .faction_id = 1, .proto_id = 0, .hp = 10, .max_hp = 10, .x = 2, .y = 2},
        {.alive = 1, .faction_id = 2, .proto_id = 0, .hp = 10, .max_hp = 10, .x = 20, .y = 20}
    };
    smac_sim_proto proto = {.active = 1, .speed = 1};
    smac_world world = {.axis_x = 24, .axis_y = 24, .tiles = tiles, .tile_count = 288,
                        .units = units, .unit_count = 2, .protos = &proto, .proto_count = 1,
                        .active_faction = 1};
    smac_ui_state ui;
    smac_iso_assets assets;
    uint32_t *fb = calloc(640u * 480u, sizeof *fb);
    CHECK(fb != NULL);
    world.factions[1] = (smac_sim_faction){.active = 1, .is_human = 1, .formal_name = "First"};
    world.factions[2] = (smac_sim_faction){.active = 1, .is_human = 1, .formal_name = "Second"};
    for (size_t i = 0; i < world.tile_count; ++i) {
        int ty = (int)(i / 12u), tx = (int)(i % 12u) * 2 + (ty & 1);
        tiles[i].altitude_level = 4;
        if (abs(tx - 2) <= 3 && abs(ty - 2) <= 3) tiles[i].visibility_mask |= 1u << 1;
        if (abs(tx - 20) <= 3 && abs(ty - 20) <= 3) tiles[i].visibility_mask |= 1u << 2;
    }
    smac_sim_tile *tile1 = smac_world_tile_at(&world, 2, 2);
    smac_sim_tile *tile2 = smac_world_tile_at(&world, 20, 20);
    CHECK(tile1 && tile2);
    tile1->items |= SMAC_ITEM_UNIT; tile2->items |= SMAC_ITEM_UNIT;
    smac_iso_assets_init(&assets);
    smac_ui_init(&ui, &world, NULL, 640, 480);
    ui.prefs.split_screen = 1; ui.viewer_faction = 1;
    ui.cursor_x = 2; ui.cursor_y = 2;
    ui.cam.center_x = 2; ui.cam.center_y = 2; ui.split_cam_init = 0;
    CHECK(smac_ui_render(&ui, &world, &assets, fb, 640, 480) == 0);
    uint64_t left0 = region_hash(fb, 640, 0, 320, 480);
    uint64_t right0 = region_hash(fb, 640, 320, 640, 480);
    CHECK(left0 != 0 && right0 != 0 && left0 != right0);
    units[1].alive = 0; tile2->items &= ~SMAC_ITEM_UNIT;
    CHECK(smac_ui_render(&ui, &world, &assets, fb, 640, 480) == 0);
    CHECK(region_hash(fb, 640, 0, 320, 480) == left0);
    units[1].alive = 1; tile2->items |= SMAC_ITEM_UNIT;
    units[0].alive = 0; tile1->items &= ~SMAC_ITEM_UNIT;
    CHECK(smac_ui_render(&ui, &world, &assets, fb, 640, 480) == 0);
    CHECK(region_hash(fb, 640, 320, 640, 480) == right0);
    smac_ui_free(&ui); smac_iso_assets_free(&assets); free(fb);
    return 0;
}

static int test_base_aerial_modes(void)
{
    smac_facility facilities[2] = {{.name = "Facility A"}, {.name = "Facility B"}};
    smac_rules rules = {.facilities = facilities, .facility_count = 2};
    smac_sim_tile tiles[8] = {0};
    smac_sim_base base = {.id = 1, .alive = 1, .faction_id = 1, .pop_size = 2,
                          .facilities_mask = {3}, .name = "Test Base"};
    smac_world world = {.rules = &rules, .axis_x = 4, .axis_y = 4, .tiles = tiles,
                        .tile_count = 8, .active_faction = 1, .bases = &base, .base_count = 1};
    smac_ui_state ui;
    smac_iso_assets assets;
    uint64_t hashes[3];
    uint32_t *fb = calloc(1024u * 768u, sizeof *fb);
    CHECK(fb != NULL);
    for (size_t i = 0; i < 8; ++i) {
        tiles[i].altitude_level = 4; tiles[i].visibility_mask = 0xff;
    }
    world.factions[1].active = 1; world.factions[1].is_human = 1;
    smac_iso_assets_init(&assets); smac_ui_init(&ui, &world, NULL, 1024, 768);
    ui.screen = SMAC_UI_SCREEN_BASE; ui.open_base_id = 1; ui.viewer_faction = 1;
    for (unsigned i = 0; i < 3; ++i) {
        ui.base_view_mode = (uint8_t)i;
        CHECK(smac_ui_render(&ui, &world, &assets, fb, 1024, 768) == 0);
        hashes[i] = pixel_hash(fb, 1024u * 768u);
        CHECK(hashes[i] != 0);
    }
    CHECK(hashes[0] != hashes[1] && hashes[1] != hashes[2] && hashes[0] != hashes[2]);
    CHECK(smac_ui_handle_event(&ui, &world, NULL, &(smac_input_event){.cmd = SMAC_CMD_ZOOM_IN}) == 1 && ui.base_view_mode == 0);
    CHECK(smac_ui_handle_event(&ui, &world, NULL, &(smac_input_event){.cmd = SMAC_CMD_ZOOM_OUT}) == 1 && ui.base_view_mode == 2);
    smac_ui_free(&ui); smac_iso_assets_free(&assets); free(fb);
    return 0;
}

static int test_supply_crawler_convoy(void)
{
    const smac_rules rules = {0};
    smac_sim_tile tiles[8] = {0};
    smac_sim_base base = {.id = 1, .alive = 1, .faction_id = 1, .pop_size = 1,
                          .worked_mask = 1};
    smac_sim_proto proto = {.active = 1, .plan = 10, .speed = 1};
    smac_sim_unit unit = {.id = 1, .alive = 1, .faction_id = 1, .x = 2,
                          .hp = 10, .max_hp = 10, .moves_thirds = 3,
                          .max_moves_thirds = 3, .home_base_id = 0};
    smac_world w = {.rules = &rules, .rules_fingerprint = smac_rules_fingerprint(&rules),
                    .axis_x = 4, .axis_y = 4, .tiles = tiles, .tile_count = 8,
                    .bases = &base, .base_count = 1, .next_base_id = 2,
                    .units = &unit, .unit_count = 1, .next_unit_id = 2,
                    .protos = &proto, .proto_count = 1, .active_faction = 1,
                    .rng = {.s = {1}}};
    w.factions[1] = (smac_sim_faction){.active = 1, .alloc_econ = 50, .alloc_labs = 50};
    for (size_t i = 0; i < w.tile_count; ++i) tiles[i].altitude_level = 4;
    smac_world_tile_at(&w, 0, 0)->items = SMAC_ITEM_BASE;
    smac_world_tile_at(&w, 2, 0)->items = SMAC_ITEM_UNIT | SMAC_ITEM_MINERAL_RES;
    smac_sim_recalc_base(&w, 0);
    const int32_t minerals = base.minerals_net;
    const int32_t nutrients = base.nutrients_net;
    const int32_t energy = base.energy_net;

    int32_t amt = 0;
    CHECK(smac_world_can_convoy(&w, unit.id, SMAC_ORDER_CONVOY_MINERALS, &amt) && amt > 0);
    CHECK(smac_world_set_unit_order(&w, unit.id, SMAC_ORDER_CONVOY_MINERALS) == 0);
    CHECK(unit.order == SMAC_ORDER_CONVOY_MINERALS && unit.moves_thirds == 0);
    CHECK(base.minerals_net == minerals + amt);
    CHECK(base.nutrients_net == nutrients && base.energy_net == energy);

    uint8_t *data = NULL;
    size_t len = 0;
    smac_world copy = {0};
    CHECK(smac_world_save_native(&w, &data, &len) == 0);
    int loaded = smac_world_load_native(data, len, &rules, &copy);
    free(data);
    CHECK(loaded == 0);
    CHECK(copy.unit_count == 1 && copy.units[0].order == SMAC_ORDER_CONVOY_MINERALS);
    CHECK(copy.base_count == 1 && copy.bases[0].minerals_net == minerals + amt);
    smac_world_free(&copy);

    CHECK(smac_world_set_unit_order(&w, unit.id, SMAC_ORDER_NONE) == 0);
    CHECK(unit.order == SMAC_ORDER_NONE && base.minerals_net == minerals);

    proto.plan = 0;
    CHECK(!smac_world_can_convoy(&w, unit.id, SMAC_ORDER_CONVOY_MINERALS, NULL));
    CHECK(smac_world_set_unit_order(&w, unit.id, SMAC_ORDER_CONVOY_MINERALS) != 0);
    return 0;
}

static int test_owner_corpus(const char *dir)
{
    static const char *names[] = {"Blurbs.txt", "blurbsx.txt", "Interlude.txt", "interludex.txt", "Script.txt", "xscript.txt", "GAIANS.TXT"};
    smac_vfs *vfs = smac_vfs_open(dir, NULL);
    smac_portrait_flc portrait;
    smac_iso_sprite sprite = {0};
    CHECK(vfs != NULL);
    for (size_t i = 0; i < sizeof names / sizeof names[0]; ++i) {
        const char *path = smac_vfs_find_by_hash(vfs, smac_vfs_path_hash(names[i]));
        uint8_t *buf = NULL; size_t len = 0;
        smac_dialog_script script = {0};
        CHECK(path && smac_vfs_read_file(vfs, path, 16u * 1024u * 1024u, &buf, &len) == 0);
        CHECK(smac_dialog_script_parse(buf, len, &script) == 0);
        if (i == 4 || i == 5) CHECK(script.entry_count > 1024);
        smac_dialog_script_free(&script); free(buf);
    }
    smac_portrait_flc_init(&portrait);
    CHECK(smac_portrait_flc_open_vfs(&portrait, vfs, "gaians") == 0);
    for (unsigned i = 0; i < 30; ++i) CHECK(smac_portrait_flc_step(&portrait, 100) >= 0);
    CHECK(smac_portrait_flc_sprite(&portrait, &sprite) == 1 && sprite.rgba);
    smac_portrait_flc_close(&portrait); smac_vfs_close(vfs);
    smac_session *s = calloc(1, sizeof *s);
    CHECK(s != NULL);
    smac_session_cfg cfg = {.data_dir = dir, .use_worldgen = 1, .vw = 1024, .vh = 768};
    CHECK(smac_session_open(s, &cfg, NULL) == 0);
    CHECK(s->blurbs_script.entry_count && s->interlude_script.entry_count);
    CHECK(s->assets.has_chassis_cvr[0] && s->assets.has_weapon_cvr[0]);
    CHECK(smac_iso_assets_get_thumb_pcx(&s->assets, NULL, "techs/tech000.pcx"));
    CHECK(smac_iso_assets_get_thumb_pcx(&s->assets, NULL, "facs/fac000.pcx"));
    uint64_t before = smac_world_hash(&s->world);
    CHECK(smac_portrait_flc_open_vfs(&s->leader_flc, s->vfs, "gaians") == 0);
    CHECK(smac_portrait_flc_sprite(&s->leader_flc, &s->assets.active_portrait_flc) == 1);
    s->assets.active_portrait_faction = 1;
    s->ui.screen = SMAC_UI_SCREEN_SETUP; CHECK(smac_session_render(s) == 0);
    s->ui.screen = SMAC_UI_SCREEN_DIPLO; CHECK(smac_session_render(s) == 0);
    CHECK(smac_world_hash(&s->world) == before);
    smac_sim_base temporary = {.id = 1, .alive = 1, .pop_size = 1,
                               .name = "Test Base"};
    smac_sim_base *saved_bases = s->world.bases;
    size_t saved_count = s->world.base_count;
    if (!saved_count) {
        temporary.faction_id = s->world.active_faction;
        s->world.bases = &temporary;
        s->world.base_count = 1;
    }
    s->ui.screen = SMAC_UI_SCREEN_BASE; s->ui.base_view_mode = 1;
    s->ui.open_base_id = s->world.bases[0].id;
    uint64_t base_before = smac_world_hash(&s->world);
    CHECK(smac_session_render(s) == 0);
    CHECK(smac_world_hash(&s->world) == base_before);
    s->world.bases = saved_bases; s->world.base_count = saved_count;
    CHECK(smac_world_hash(&s->world) == before);
    smac_session_close(s); free(s);
    return 0;
}

int main(void)
{
    const char *dir = getenv("SMAC_TEST_DATA_DIR");
    if (test_audio_ring_and_mix() || test_dialog_cap_and_directives() || test_modal_popup() ||
        test_composite_cvr_budget() || test_portrait_flc_inactive() || test_base_aerial_modes() ||
        test_supply_crawler_convoy() || test_split_screen_fow_isolation() ||
        (dir && *dir && test_owner_corpus(dir))) return 1;
    return 0;
}
