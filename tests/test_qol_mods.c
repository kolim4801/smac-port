/* SPDX-License-Identifier: GPL-3.0-or-later */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <dirent.h>

#include "ui/internal.h"
#include "vfs/vfs.h"
#include "sim/world.h"
#include "rules/rules.h"

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "CHECK failed: %s at %s:%d\n", #expr, __FILE__, __LINE__); exit(EXIT_FAILURE); } } while (0)

static void set_none_preq(char id_out[SMAC_RULES_MAX_ID], int32_t *idx_out)
{
    snprintf(id_out, SMAC_RULES_MAX_ID, "None");
    *idx_out = SMAC_PREQ_NONE;
}

static void init_test_rules(smac_rules *r)
{
    memset(r, 0, sizeof(*r));
    r->is_expansion = 0;

    r->rule_count = 1;
    r->rules = calloc(1, sizeof(*r->rules));
    CHECK(r->rules);
    r->rules[0].col_count = 1;
    r->rules[0].is_num[0] = 1;
    r->rules[0].values[0] = 3;

    r->world_size_count = 1;
    r->world_sizes = calloc(1, sizeof(*r->world_sizes));
    CHECK(r->world_sizes);
    snprintf(r->world_sizes[0].name, sizeof(r->world_sizes[0].name), "Audit");
    r->world_sizes[0].width = 24;
    r->world_sizes[0].height = 24;

    r->tech_count = 4;
    r->techs = calloc(4, sizeof(*r->techs));
    CHECK(r->techs);
    for (size_t i = 0; i < 4; ++i) {
        snprintf(r->techs[i].name, sizeof(r->techs[i].name), "Tech %zu", i);
        snprintf(r->techs[i].id, sizeof(r->techs[i].id), "T%zu", i);
        set_none_preq(r->techs[i].preq1_id, &r->techs[i].preq1_idx);
        set_none_preq(r->techs[i].preq2_id, &r->techs[i].preq2_idx);
    }

    r->chassis_count = 3;
    r->chassis = calloc(3, sizeof(*r->chassis));
    CHECK(r->chassis);
    for (size_t i = 0; i < 3; ++i) {
        snprintf(r->chassis[i].name, sizeof(r->chassis[i].name), "Chassis %zu", i);
        r->chassis[i].speed = 2;
        r->chassis[i].triad = (int32_t)i;
        r->chassis[i].range = i == 2 ? 2 : 0;
        r->chassis[i].cost = 2;
        set_none_preq(r->chassis[i].preq_id, &r->chassis[i].preq_idx);
    }

    r->reactor_count = 1;
    r->reactors = calloc(1, sizeof(*r->reactors));
    CHECK(r->reactors);
    snprintf(r->reactors[0].name, sizeof(r->reactors[0].name), "Reactor 1");
    snprintf(r->reactors[0].short_name, sizeof(r->reactors[0].short_name), "R1");
    r->reactors[0].power = 1;
    set_none_preq(r->reactors[0].preq_id, &r->reactors[0].preq_idx);

    r->weapon_count = 4;
    r->weapons = calloc(4, sizeof(*r->weapons));
    CHECK(r->weapons);
    for (size_t i = 0; i < 4; ++i) {
        snprintf(r->weapons[i].name, sizeof(r->weapons[i].name), "Weapon %zu", i);
        snprintf(r->weapons[i].short_name, sizeof(r->weapons[i].short_name), "W%zu", i);
        r->weapons[i].offense = i == 0 ? 1 : 0;
        r->weapons[i].mode = i == 1 ? 8 : i == 2 ? 11 : i == 3 ? 7 : 0;
        r->weapons[i].cost = 2;
        set_none_preq(r->weapons[i].preq_id, &r->weapons[i].preq_idx);
    }

    r->defense_count = 1;
    r->defenses = calloc(1, sizeof(*r->defenses));
    CHECK(r->defenses);
    snprintf(r->defenses[0].name, sizeof(r->defenses[0].name), "Armor 1");
    snprintf(r->defenses[0].short_name, sizeof(r->defenses[0].short_name), "A1");
    r->defenses[0].defense = 1;
    r->defenses[0].cost = 1;
    set_none_preq(r->defenses[0].preq_id, &r->defenses[0].preq_idx);

    r->ability_count = 1;
    r->abilities = calloc(1, sizeof(*r->abilities));
    CHECK(r->abilities);
    snprintf(r->abilities[0].name, sizeof(r->abilities[0].name), "Ability 1");
    snprintf(r->abilities[0].abbrev, sizeof(r->abilities[0].abbrev), "AB1");
    snprintf(r->abilities[0].desc, sizeof(r->abilities[0].desc), "Audit ability");
    r->abilities[0].cost = 1;
    set_none_preq(r->abilities[0].preq_id, &r->abilities[0].preq_idx);

    r->unit_count = 4;
    r->units = calloc(4, sizeof(*r->units));
    CHECK(r->units);
    for (size_t i = 0; i < 4; ++i) {
        snprintf(r->units[i].name, sizeof(r->units[i].name), "Unit %zu", i);
        snprintf(r->units[i].chassis_name, sizeof(r->units[i].chassis_name), "Chassis 0");
        snprintf(r->units[i].weapon_name, sizeof(r->units[i].weapon_name), "Weapon %zu", i);
        snprintf(r->units[i].defense_name, sizeof(r->units[i].defense_name), "Armor 1");
        r->units[i].cost = 2;
        r->units[i].plan = i == 0 ? 0 : (i == 1 ? 8 : (i == 2 ? 11 : 9));
        set_none_preq(r->units[i].preq_id, &r->units[i].preq_idx);
    }

    size_t fac_slots = SMAC_RULES_BASE_FACILITY_SLOTS;
    size_t proj_slots = SMAC_RULES_BASE_PROJECT_SLOTS;
    r->facility_count = fac_slots + proj_slots;
    r->facilities = calloc(r->facility_count, sizeof(*r->facilities));
    CHECK(r->facilities);
    for (size_t i = 0; i < r->facility_count; ++i) {
        snprintf(r->facilities[i].name, sizeof(r->facilities[i].name), "Facility %zu", i);
        snprintf(r->facilities[i].desc, sizeof(r->facilities[i].desc), "Facility desc");
        r->facilities[i].cost = 3;
        r->facilities[i].maint = 1;
        r->facilities[i].is_project = (i >= fac_slots) ? 1 : 0;
        set_none_preq(r->facilities[i].preq_id, &r->facilities[i].preq_idx);
        set_none_preq(r->facilities[i].free_tech_id, &r->facilities[i].free_tech_idx);
    }

    r->faction_count = 7;
    r->factions = calloc(7, sizeof(*r->factions));
    CHECK(r->factions);
    for (size_t i = 0; i < 7; ++i) {
        char stem[SMAC_RULES_MAX_ID];
        char name[SMAC_RULES_MAX_NAME];
        char leader[SMAC_RULES_MAX_NAME];
        snprintf(stem, sizeof(stem), "fac%zu", i + 1);
        snprintf(name, sizeof(name), "Faction %zu", i + 1);
        snprintf(leader, sizeof(leader), "Leader %zu", i + 1);
        CHECK(smac_faction_init_default(&r->factions[i], stem, name, leader) == 0);
        const char *land = "Alpha Base";
        CHECK(smac_faction_set_base_names(&r->factions[i], &land, 1, &land, 1) == 0);
    }

    r->terrain_count = SMAC_RULES_TERRAIN_SLOTS;
    r->terrain = calloc(SMAC_RULES_TERRAIN_SLOTS, sizeof(*r->terrain));
    CHECK(r->terrain);
    for (size_t i = 0; i < SMAC_RULES_TERRAIN_SLOTS; ++i) {
        snprintf(r->terrain[i].name, sizeof(r->terrain[i].name), "Build Road %zu", i);
        snprintf(r->terrain[i].sea_name, sizeof(r->terrain[i].sea_name), "Sea Order %zu", i);
        snprintf(r->terrain[i].order_str, sizeof(r->terrain[i].order_str), "Ordering %zu", i);
        snprintf(r->terrain[i].letter, sizeof(r->terrain[i].letter), "%c", (int)('a' + i));
        snprintf(r->terrain[i].shortcut, sizeof(r->terrain[i].shortcut), "Ctrl-%zu", i);
        r->terrain[i].turns = 2;
        set_none_preq(r->terrain[i].preq_id, &r->terrain[i].preq_idx);
        set_none_preq(r->terrain[i].sea_preq_id, &r->terrain[i].sea_preq_idx);
    }

    r->resource_count = SMAC_RULES_RESOURCE_SLOTS;
    r->resources = calloc(SMAC_RULES_RESOURCE_SLOTS, sizeof(*r->resources));
    CHECK(r->resources);
    for (size_t i = 0; i < SMAC_RULES_RESOURCE_SLOTS; ++i) {
        snprintf(r->resources[i].name, sizeof(r->resources[i].name), "Res %zu", i);
        r->resources[i].nutrients = 1;
        r->resources[i].minerals = 1;
        r->resources[i].energy = 1;
    }

    r->has_worldbuilder = 1;
    for (size_t i = 0; i < SMAC_RULES_WORLDBUILDER_ROWS; ++i)
        r->worldbuilder.params[i] = 10;
    for (size_t k = 0; k < 5u; ++k)
        r->worldbuilder.continent_ratios[k] = 10;

    r->time_control_count = SMAC_RULES_TIMECONTROL_SLOTS;
    r->time_controls = calloc(SMAC_RULES_TIMECONTROL_SLOTS, sizeof(*r->time_controls));
    CHECK(r->time_controls);
    for (size_t i = 0; i < SMAC_RULES_TIMECONTROL_SLOTS; ++i)
        snprintf(r->time_controls[i].name, sizeof(r->time_controls[i].name), "TC %zu", i);

    r->citizen_count = SMAC_RULES_CITIZEN_SLOTS;
    r->citizens = calloc(SMAC_RULES_CITIZEN_SLOTS, sizeof(*r->citizens));
    CHECK(r->citizens);
    for (size_t i = 0; i < SMAC_RULES_CITIZEN_SLOTS; ++i) {
        snprintf(r->citizens[i].singular, sizeof(r->citizens[i].singular), "Cit%zu", i);
        snprintf(r->citizens[i].plural, sizeof(r->citizens[i].plural), "Cits%zu", i);
        int specialist = (i < SMAC_RULES_SPECIALIST_SLOTS) ? 1 : 0;
        r->citizens[i].is_specialist = specialist;
        r->citizens[i].econ = specialist ? 2 : 0;
        set_none_preq(r->citizens[i].preq_id, &r->citizens[i].preq_idx);
        set_none_preq(r->citizens[i].obsolete_id, &r->citizens[i].obsolete_idx);
    }

    static const char *const socio_names[SMAC_RULES_SOCIO_MODELS] = {
        "FRONTIER", "POLICE STATE", "DEMOCRACY", "FUNDAMENTALISM",
        "SIMPLE", "FREE MARKET", "PLANNED", "GREEN",
        "SURVIVAL", "POWER", "KNOWLEDGE", "WEALTH",
        "NONE", "CYBERNETIC", "EUDAIMONIC", "THOUGHT CONTROL"
    };
    r->socio_model_count = SMAC_RULES_SOCIO_MODELS;
    r->socio_models = calloc(SMAC_RULES_SOCIO_MODELS, sizeof(*r->socio_models));
    CHECK(r->socio_models);
    for (size_t i = 0; i < SMAC_RULES_SOCIO_MODELS; ++i) {
        snprintf(r->socio_models[i].name, sizeof(r->socio_models[i].name), "%s", socio_names[i]);
        r->socio_models[i].category_idx = (int32_t)(i / 4u);
        r->socio_models[i].slot_idx = (int32_t)(i % 4u);
        set_none_preq(r->socio_models[i].preq_id, &r->socio_models[i].preq_idx);
    }

    for (size_t i = 0; i < SMAC_RULES_DIFF_LEVELS; ++i)
        snprintf(r->diff_levels[i], sizeof(r->diff_levels[i]), "Diff%zu", i);
    for (size_t i = 0; i < SMAC_RULES_DIFF_ADJECTIVES; ++i)
        snprintf(r->diff_adjectives[i], sizeof(r->diff_adjectives[i]), "Adj%zu", i);

    r->natural_landmark_count = 1;
    r->natural_landmarks = calloc(1, sizeof(*r->natural_landmarks));
    CHECK(r->natural_landmarks);
    snprintf(r->natural_landmarks[0].name, sizeof(r->natural_landmarks[0].name), "Crater");
    snprintf(r->natural_landmarks[0].short_name, sizeof(r->natural_landmarks[0].short_name), "CR");

    r->proposal_count = 1;
    r->proposals = calloc(1, sizeof(*r->proposals));
    CHECK(r->proposals);
    snprintf(r->proposals[0].name, sizeof(r->proposals[0].name), "Charter");
    set_none_preq(r->proposals[0].preq_id, &r->proposals[0].preq_idx);
    snprintf(r->proposals[0].desc, sizeof(r->proposals[0].desc), "Audit proposal");

    CHECK(smac_rules_validate(r) == 0);
}

static void recursive_rm(const char *path)
{
    DIR *d = opendir(path);
    if (!d) return;
    struct dirent *de;
    while ((de = readdir(d))) {
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) continue;
        char sub[512];
        snprintf(sub, sizeof(sub), "%s/%s", path, de->d_name);
        struct stat st;
        if (lstat(sub, &st) == 0 && S_ISDIR(st.st_mode)) recursive_rm(sub);
        else unlink(sub);
    }
    closedir(d);
    rmdir(path);
}

static void test_zoom_and_shader(void)
{
    smac_iso_camera cam = {0};
    smac_ui_set_zoom_step(&cam, 2);
    CHECK(cam.zoom_step == 2 && cam.tile_w == 80 && cam.tile_h == 40 && cam.elev_px == 10);
    smac_ui_set_zoom_step(&cam, 0);
    CHECK(cam.zoom_step == 0 && cam.tile_w == 40 && cam.tile_h == 20 && cam.elev_px == 5);
    smac_ui_set_zoom_step(&cam, 4);
    CHECK(cam.zoom_step == 4 && cam.tile_w == 128 && cam.tile_h == 64 && cam.elev_px == 16);
    smac_ui_set_zoom_step(&cam, 99);
    CHECK(cam.zoom_step == 4);

    uint32_t orig[256], buf1[256], buf2[256];
    for (int i = 0; i < 256; ++i) orig[i] = 0x8090A0FFu;
    memcpy(buf1, orig, sizeof(orig));
    smac_ui_apply_shader_fb(buf1, 16, 16, 0);
    CHECK(memcmp(buf1, orig, sizeof(orig)) == 0);

    memcpy(buf1, orig, sizeof(orig));
    smac_ui_apply_shader_fb(buf1, 16, 16, 1);
    CHECK(memcmp(buf1, orig, sizeof(orig)) != 0);
    for (int i = 0; i < 256; ++i) CHECK((buf1[i] & 0xFF) == 0xFF);

    memcpy(buf2, orig, sizeof(orig));
    smac_ui_apply_shader_fb(buf2, 16, 16, 2);
    CHECK(memcmp(buf2, orig, sizeof(orig)) != 0);
    CHECK(memcmp(buf1, buf2, sizeof(orig)) != 0);
    for (int i = 0; i < 256; ++i) CHECK((buf2[i] & 0xFF) == 0xFF);
}

static void write_file_txt(const char *dir, const char *rel, const char *txt)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/%s", dir, rel);
    FILE *f = fopen(path, "w");
    CHECK(f != NULL);
    fputs(txt, f);
    fclose(f);
}

static void test_multi_overlay_and_mods_ui(void)
{
    char root[256];
    snprintf(root, sizeof(root), "%s/qol-XXXXXX", SMAC_TEST_SCRATCH_DIR);
    CHECK(mkdtemp(root) != NULL);

    char base[512], ov1[512], ov2[512], ov3[512], sym_path[512];
    snprintf(base, sizeof(base), "%s/base", root);
    snprintf(ov1, sizeof(ov1), "%s/ov1", root);
    snprintf(ov2, sizeof(ov2), "%s/ov2", root);
    snprintf(ov3, sizeof(ov3), "%s/ov3", root);
    snprintf(sym_path, sizeof(sym_path), "%s/sym", root);

    mkdir(base, 0700); mkdir(ov1, 0700); mkdir(ov2, 0700); mkdir(ov3, 0700);
    write_file_txt(base, "shared.txt", "base");
    write_file_txt(base, "only_base.txt", "b");
    write_file_txt(ov1, "shared.txt", "ov1");
    write_file_txt(ov2, "shared.txt", "ov2");
    write_file_txt(ov3, "shared.txt", "ov3");
    symlink("ov1", sym_path);

    const char *ovs[3] = {ov1, ov2, ov3};
    smac_vfs *vfs = smac_vfs_open_overlays(base, ovs, 3);
    CHECK(vfs != NULL);

    uint8_t *rbuf; size_t rlen;
    CHECK(smac_vfs_read_file(vfs, "shared.txt", 64, &rbuf, &rlen) == 0);
    CHECK(rlen == 3 && memcmp(rbuf, "ov3", 3) == 0); free(rbuf);
    CHECK(smac_vfs_read_file(vfs, "only_base.txt", 64, &rbuf, &rlen) == 0);
    CHECK(rlen == 1 && memcmp(rbuf, "b", 1) == 0); free(rbuf);
    smac_vfs_close(vfs);

    const char *ov_sym = sym_path;
    CHECK(smac_vfs_open_overlays(base, &ov_sym, 1) == NULL);

    char mods_dir[512], saves_dir[512], alpha[640], beta[640];
    snprintf(mods_dir, sizeof(mods_dir), "%s/Mods", root);
    snprintf(saves_dir, sizeof(saves_dir), "%s/saves", root);
    mkdir(mods_dir, 0700); mkdir(saves_dir, 0700);
    snprintf(alpha, sizeof(alpha), "%s/pack_alpha", mods_dir);
    snprintf(beta, sizeof(beta), "%s/pack_beta", mods_dir);
    mkdir(alpha, 0700); mkdir(beta, 0700);

    smac_ui_state ui = {0};
    snprintf(ui.data_dir, sizeof(ui.data_dir), "%s", root);
    smac_ui_set_save_dir(&ui, saves_dir);
    smac_ui_open_mods(&ui);
    CHECK(ui.mods_count == 2);
    
    smac_ui_layout lay;
    smac_ui_compute_layout_for_ui(&ui, 1024, 768, &lay);

    smac_input_event ev = {0};
    ev.cmd = SMAC_CMD_SELECT;
    smac_ui_handle_mods_event(&ui, NULL, NULL, &lay, &ev);
    CHECK(ui.mods_enabled[0]);

    ev.cmd = SMAC_CMD_CONTEXT;
    smac_ui_handle_mods_event(&ui, NULL, NULL, &lay, &ev);
    ev.cmd = SMAC_CMD_CURSOR_RIGHT;
    smac_ui_handle_mods_event(&ui, NULL, NULL, &lay, &ev);
    smac_ui_handle_mods_event(&ui, NULL, NULL, &lay, &ev);
    smac_ui_handle_mods_event(&ui, NULL, NULL, &lay, &ev);
    ev.cmd = SMAC_CMD_SELECT;
    smac_ui_handle_mods_event(&ui, NULL, NULL, &lay, &ev);
    CHECK(ui.mods_apply_requested);

    char cfg[640], cbuf[1024];
    snprintf(cfg, sizeof(cfg), "%s/mods.cfg", saves_dir);
    FILE *f = fopen(cfg, "r");
    CHECK(f != NULL);
    CHECK(fgets(cbuf, sizeof(cbuf), f) != NULL);
    CHECK(strstr(cbuf, "pack_alpha") != NULL);
    fclose(f);

    smac_ui_free(&ui);
    recursive_rm(root);
}

static void test_prefs_autosave_and_48_roster(void)
{
    char root[256];
    snprintf(root, sizeof(root), "%s/roster-XXXXXX", SMAC_TEST_SCRATCH_DIR);
    CHECK(mkdtemp(root) != NULL);

    smac_rules rules;
    init_test_rules(&rules);
    CHECK(SMAC_RULES_MAX_FACTIONS == 48);

    smac_faction custom = {0};
    CHECK(smac_faction_init_default(&custom, "CUSTMOD", "Custom Modders", "Leader Mod") == 0);
    char *txt; size_t txt_len;
    CHECK(smac_faction_serialize(&custom, &txt, &txt_len) == 0);

    char base_empty[512], ov1[512];
    snprintf(base_empty, sizeof(base_empty), "%s/base", root);
    snprintf(ov1, sizeof(ov1), "%s/ov1", root);
    mkdir(base_empty, 0700); mkdir(ov1, 0700);
    write_file_txt(ov1, "CUSTMOD.txt", txt);
    free(txt);
    smac_faction_free(&custom);

    const char *ovs[1] = {ov1};
    smac_vfs *ovfs = smac_vfs_open_overlays(base_empty, ovs, 1);
    CHECK(ovfs != NULL);
    CHECK(smac_rules_load_faction_roster(&rules, ovfs) == 0);
    CHECK(rules.faction_count == 8);
    CHECK(strcmp(rules.factions[7].file_stem, "CUSTMOD") == 0);

    smac_world w = {0};
    smac_world_gen_opts opts = {
        .axis_x = 32, .axis_y = 64, .ocean_level = 1, .erosion_level = 1,
        .cloud_cover = 1, .native_life = 0, .difficulty = 2,
        .has_faction_roster = 1, .faction_roster = {7, 1, 2, 3, 4, 5, 6}
    };
    CHECK(smac_world_init_generated(&w, &rules, &opts, 123ULL, 0x02u) == 0);
    CHECK(strcmp(w.factions[1].file_stem, "CUSTMOD") == 0);

    smac_seats seats; smac_seats_init(&seats); int dev = smac_seats_register(&seats, SMAC_DEV_MOUSE_KB, "Mouse+KB", SMAC_SEAT_MOUSE_INSTANCE); CHECK(dev >= 0); CHECK(smac_seats_adopt(&seats, dev, 1) == 0); CHECK(smac_seats_set_active(&seats, 1) == 0);

    smac_ui_state ui = {0};
    smac_ui_init(&ui, &w, &seats, 1024, 768);
    char saves[512];
    snprintf(saves, sizeof(saves), "%s/saves", root);
    mkdir(saves, 0700);
    smac_ui_set_save_dir(&ui, saves);

    smac_ui_open_prefs(&ui);
    CHECK(SMAC_UI_PREFS_ROW_COUNT == 14);
    
    smac_input_event ev = { .device = dev, .player = 1, .epoch = seats.epoch, .instance = SMAC_SEAT_MOUSE_INSTANCE, .generation = seats.dev[dev].generation };
    ui.prefs_row = 3; // Autosave row
    ev.cmd = SMAC_CMD_SELECT;
    smac_ui_handle_event(&ui, &w, &seats, &ev);
    CHECK(ui.prefs.autosave_turn);

    ui.prefs_row = 5; // Yields row
    smac_ui_handle_event(&ui, &w, &seats, &ev);
    CHECK(ui.prefs.show_yields);

    ui.prefs_row = 12;
    smac_ui_handle_event(&ui, &w, &seats, &ev);
    CHECK(ui.prefs.split_screen);
    smac_ui_handle_event(&ui, &w, &seats, &ev);

    ui.prefs_row = 13;
    ui.prefs.graphics_mode = 2;
    smac_ui_handle_event(&ui, &w, &seats, &ev);
    CHECK(ui.prefs.graphics_mode == 0);
    smac_ui_handle_event(&ui, &w, &seats, &ev);
    CHECK(ui.prefs.graphics_mode == 1);
    smac_ui_handle_event(&ui, &w, &seats, &ev);
    CHECK(ui.prefs.graphics_mode == 2);

    for (int i = 0; i < 4; ++i) {
        CHECK(smac_ui_end_turn_and_advance(&ui, &w, &seats) == 0);
    }

    char as1[640], as2[640], as3[640];
    snprintf(as1, sizeof(as1), "%s/autosave_1.smacsim", saves);
    snprintf(as2, sizeof(as2), "%s/autosave_2.smacsim", saves);
    snprintf(as3, sizeof(as3), "%s/autosave_3.smacsim", saves);
    CHECK(access(as1, F_OK) == 0);
    CHECK(access(as2, F_OK) == 0);
    CHECK(access(as3, F_OK) == 0);

    smac_ui_free(&ui);
    smac_world_free(&w);
    smac_rules_free(&rules);
    smac_vfs_close(ovfs);
    recursive_rm(root);
}

static void test_windows_save_path(void)
{
    smac_ui_state ui;
    memset(&ui, 0, sizeof(ui));
    CHECK(smac_ui_set_save_path(&ui, "C:\\saves\\x.smac") == 0);
    CHECK(strcmp(ui.save_dir, "C:\\saves") == 0);
}

static void test_radial_terraform_order(void)
{
    smac_rules rules;
    init_test_rules(&rules);

    smac_world w;
    memset(&w, 0, sizeof(w));
    smac_world_gen_opts opts = {
        .axis_x = 32, .axis_y = 64, .ocean_level = 1, .erosion_level = 1,
        .cloud_cover = 1, .native_life = 0, .difficulty = 2,
        .has_faction_roster = 1, .faction_roster = {0, 1, 2, 3, 4, 5, 6}
    };
    CHECK(smac_world_init_generated(&w, &rules, &opts, 456ULL, 0x02u) == 0);

    smac_seats seats;
    smac_seats_init(&seats);
    int dev = smac_seats_register(&seats, SMAC_DEV_MOUSE_KB, "Mouse+KB", SMAC_SEAT_MOUSE_INSTANCE);
    CHECK(dev >= 0);
    CHECK(smac_seats_adopt(&seats, dev, 1) == 0);
    CHECK(smac_seats_set_active(&seats, 1) == 0);

    smac_ui_state ui;
    memset(&ui, 0, sizeof(ui));
    smac_ui_init(&ui, &w, &seats, 1024, 768);

    uint32_t former_id = 0;
    int32_t fx = w.units[0].x;
    int32_t fy = w.units[0].y;
    smac_sim_tile *ft = smac_world_tile_at(&w, fx, fy);
    CHECK(ft != NULL);
    ft->altitude_level = 4;
    ft->rockiness = 0;
    ft->items &= ~(SMAC_ITEM_BASE | SMAC_ITEM_FARM | SMAC_ITEM_ROAD | SMAC_ITEM_BOREHOLE | SMAC_ITEM_FUNGUS | SMAC_ITEM_MONOLITH);
    CHECK(smac_editor_spawn_unit(&w, w.active_faction, 3, fx, fy, 1, &former_id) == 0);

    ui.selected_unit_id = former_id;
    ui.radial_open = 1;
    ui.radial_cursor = 3;

    smac_input_event ev = {
        .device = dev,
        .player = 1,
        .epoch = seats.epoch,
        .instance = SMAC_SEAT_MOUSE_INSTANCE,
        .generation = seats.dev[dev].generation,
        .cmd = SMAC_CMD_SELECT
    };

    int res = smac_ui_handle_event(&ui, &w, &seats, &ev);
    CHECK(res == 1);
    CHECK(strstr(ui.status_msg, "Terraforming started") != NULL);

    smac_ui_free(&ui);
    smac_world_free(&w);
    smac_rules_free(&rules);
}

static void test_mod_overlay_discovery_and_persistence(void)
{
    char root[256];
    snprintf(root, sizeof(root), "%s/modsdisc-XXXXXX", SMAC_TEST_SCRATCH_DIR);
    CHECK(mkdtemp(root) != NULL);

    char mods_dir[512], saves_dir[512];
    snprintf(mods_dir, sizeof(mods_dir), "%s/Mods", root);
    snprintf(saves_dir, sizeof(saves_dir), "%s/saves", root);
    mkdir(mods_dir, 0700);
    mkdir(saves_dir, 0700);

    static const char *const mod_names[10] = {
        "mod_j_z", "mod_i_y", "mod_h_x", "mod_g_w", "mod_f_v",
        "mod_e_u", "mod_d_t", "mod_c_s", "mod_b_r", "mod_a_q"
    };
    for (int i = 0; i < 10; ++i) {
        char mod_path[640];
        snprintf(mod_path, sizeof(mod_path), "%s/%s", mods_dir, mod_names[i]);
        mkdir(mod_path, 0700);
    }

    smac_ui_state ui;
    memset(&ui, 0, sizeof(ui));
    snprintf(ui.data_dir, sizeof(ui.data_dir), "%s", root);
    smac_ui_set_save_dir(&ui, saves_dir);

    smac_ui_open_mods(&ui);
    CHECK(ui.mods_count == 10);

    CHECK(strcmp(ui.mods_names[0], "mod_a_q") == 0);
    CHECK(strcmp(ui.mods_names[1], "mod_b_r") == 0);
    CHECK(strcmp(ui.mods_names[8], "mod_i_y") == 0);
    CHECK(strcmp(ui.mods_names[9], "mod_j_z") == 0);

    smac_ui_layout lay;
    smac_ui_compute_layout_for_ui(&ui, 1024, 768, &lay);

    smac_input_event ev = {0};

    ev.cmd = SMAC_CMD_CURSOR_DOWN;
    for (int i = 0; i < 9; ++i) {
        smac_ui_handle_mods_event(&ui, NULL, NULL, &lay, &ev);
    }
    CHECK(ui.mods_cursor == 9);

    ev.cmd = SMAC_CMD_SELECT;
    smac_ui_handle_mods_event(&ui, NULL, NULL, &lay, &ev);
    CHECK(ui.mods_enabled[9] == 1);

    ev.cmd = SMAC_CMD_CONTEXT;
    smac_ui_handle_mods_event(&ui, NULL, NULL, &lay, &ev);
    CHECK(ui.mods_focus_zone == 1);

    ev.cmd = SMAC_CMD_CURSOR_DOWN;
    smac_ui_handle_mods_event(&ui, NULL, NULL, &lay, &ev);
    CHECK(ui.mods_btn_idx == 1);

    ev.cmd = SMAC_CMD_SELECT;
    smac_ui_handle_mods_event(&ui, NULL, NULL, &lay, &ev);
    CHECK(ui.mods_cursor == 8);
    CHECK(ui.mods_enabled[8] == 1);
    CHECK(strcmp(ui.mods_names[8], "mod_j_z") == 0);

    ev.cmd = SMAC_CMD_CURSOR_DOWN;
    smac_ui_handle_mods_event(&ui, NULL, NULL, &lay, &ev);
    smac_ui_handle_mods_event(&ui, NULL, NULL, &lay, &ev);
    CHECK(ui.mods_btn_idx == 3);

    ev.cmd = SMAC_CMD_SELECT;
    smac_ui_handle_mods_event(&ui, NULL, NULL, &lay, &ev);
    CHECK(ui.mods_apply_requested == 1);

    smac_ui_open_mods(&ui);
    CHECK(ui.mods_count == 10);
    CHECK(ui.mods_enabled[0] == 1);
    CHECK(strcmp(ui.mods_names[0], "mod_j_z") == 0);
    CHECK(ui.mods_enabled[1] == 0);
    CHECK(strcmp(ui.mods_names[1], "mod_a_q") == 0);
    CHECK(strcmp(ui.mods_names[9], "mod_i_y") == 0);

    smac_ui_free(&ui);
    recursive_rm(root);
}

int main(void)
{
    test_zoom_and_shader();
    test_multi_overlay_and_mods_ui();
    test_prefs_autosave_and_48_roster();
    test_windows_save_path();
    test_radial_terraform_order();
    test_mod_overlay_discovery_and_persistence();
    return 0;
}
