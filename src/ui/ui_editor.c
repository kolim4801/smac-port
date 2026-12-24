/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ui/internal.h"
#include "fmt/txt.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { MAP, ENTITIES, SCENARIO, FACTION };
enum { ELEVATION, ROCKINESS, RAINFALL, ITEM, LANDMARK };
enum { SPAWN, REMOVE_UNIT, PLACE_BASE, REMOVE_BASE, ADD_FACILITY, REMOVE_FACILITY };
enum { EXPORT_MAP, LOAD_MAP, CLEAR_ITEMS, CLEAR_ENTITIES, REGENERATE };
enum { ROWS, TABS, BUTTONS };
enum { APPLY, PAINT, UNDO, SAVE, LOAD, PLAYTEST };

/* Independent selectors share the editor's spare byte. */
enum { ENTITY_MASK = 7, MAP_SHIFT = 3, MAP_MASK = 7 << MAP_SHIFT, BATCH_MASK = 1 << 6 };

static const char *const tabs[] = {"Map", "Entities", "Scenario", "Faction"};
static const char *const buttons[] = {"Apply", "Paint", "Undo", "Save", "Load", "Playtest"};
static const char *const labels[][6] = {
    {"Brush Kind", "Value", "Size", "Mode", "Visibility", "File / Clear"},
    {"Target Fac", "Action", "Proto", "Facility", "Base Name", "Batch"},
    {"Turn / Year", "Energy", "Tech", "Diplomacy", "Difficulty", "Rules / Side"},
    {"Target Fac", "Formal Name", "Leader Name", "Status / Elim", "Export .TXT", "Reload .TXT"}
};
static const char *const brushes[] = {"Elevation", "Rockiness", "Rainfall", "Item", "Landmark"};
static const char *const sizes[] = {"1x1", "3x3", "5x5"};
static const char *const map_actions[] = {"Export .MP", "Load .MP", "Clear Items",
                                         "Clear Entities", "Regen Map"};
static const char *const entity_actions[] = {"Spawn Unit", "Remove Unit", "Place Base",
                                             "Remove Base", "Add Facility", "Remove Facility"};
static const char *const stances[] = {"None", "Contact", "Truce", "Treaty", "Pact", "Vendetta"};
static const uint16_t stance_flags[] = {
    0, SMAC_DIPLO_COMMLINK, SMAC_DIPLO_TRUCE, SMAC_DIPLO_TREATY,
    SMAC_DIPLO_PACT, SMAC_DIPLO_VENDETTA
};
static const struct { uint32_t bit; const char *name; } items[] = {
    {SMAC_ITEM_FARM, "Farm"}, {SMAC_ITEM_ENRICHER, "Enricher"}, {SMAC_ITEM_MINE, "Mine"},
    {SMAC_ITEM_FUNGUS, "Fungus"}, {SMAC_ITEM_SOLAR, "Solar"}, {SMAC_ITEM_RIVER, "River"},
    {SMAC_ITEM_RIVER_SRC, "River Source"}, {SMAC_ITEM_MONOLITH, "Monolith"},
    {SMAC_ITEM_BUNKER, "Bunker"}, {SMAC_ITEM_AIRBASE, "Airbase"}, {SMAC_ITEM_ROAD, "Road"},
    {SMAC_ITEM_FOREST, "Forest"}, {SMAC_ITEM_SENSOR, "Sensor"}, {SMAC_ITEM_MAGTUBE, "Magtube"},
    {SMAC_ITEM_SUPPLY_POD, "Supply Pod"}, {SMAC_ITEM_BOREHOLE, "Borehole"},
    {SMAC_ITEM_MIRROR, "Mirror"}, {SMAC_ITEM_CONDENSER, "Condenser"},
    {SMAC_ITEM_NUTRIENT_RES, "Nutrient Bonus"}, {SMAC_ITEM_MINERAL_RES, "Mineral Bonus"},
    {SMAC_ITEM_ENERGY_RES, "Energy Bonus"}
};
static const char *const landmarks[] = {
    "Crater", "Volcano", "Jungle", "Uranium", "Sargasso", "Ruins", "Dunes", "Freshwater",
    "Mesa", "Canyon", "Geothermal", "Ridge", "Borehole", "Nexus", "Unity", "Fossil"
};

static int status(smac_ui_state *ui, const char *message)
{
    snprintf(ui->status_msg, sizeof ui->status_msg, "%s", message);
    return 1;
}

static unsigned cycle(unsigned idx, unsigned count, int dir)
{
    return count ? (idx + count + dir) % count : 0;
}

static int active(const smac_world *w, unsigned f)
{
    return f > 0 && f < SMAC_SIM_MAX_FACTIONS && w->factions[f].active;
}

static int live_human(const smac_world *w, unsigned f)
{
    return active(w, f) && w->factions[f].is_human && !w->factions[f].eliminated;
}

static int sync_editor_seat(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt,
                            int force_load_curtain)
{
    if (w->victory_type && !w->game_continued) {
        ui->editor_paint_mode = ui->editor_omniscient = 0;
        ui->viewer_faction = 0;
        smac_ui_enter_ending(ui, w, seats_opt);
        return 1;
    }
    if (!live_human(w, w->active_faction)) {
        ui->editor_paint_mode = ui->editor_omniscient = 0;
        if (force_load_curtain && smac_ui_count_humans(w) >= 2)
            ui->viewer_faction = 0;
        (void)smac_ui_advance_ai_and_handover(ui, w, seats_opt);
        if (force_load_curtain && ui->screen != SMAC_UI_SCREEN_HANDOVER &&
            ui->screen != SMAC_UI_SCREEN_ENDING && smac_ui_count_humans(w) >= 2 &&
            live_human(w, w->active_faction))
            smac_ui_enter_curtain(ui, w->active_faction, seats_opt);
        return 1;
    }
    unsigned f = w->active_faction;
    if (((f != ui->viewer_faction || force_load_curtain) && smac_ui_count_humans(w) >= 2) ||
        (f != ui->viewer_faction && ui->viewer_faction &&
         ui->viewer_faction < SMAC_SIM_MAX_FACTIONS &&
         (!w->factions[ui->viewer_faction].is_human ||
          w->factions[ui->viewer_faction].eliminated))) {
        ui->editor_paint_mode = ui->editor_omniscient = 0;
        smac_ui_enter_curtain(ui, f, seats_opt);
        return 1;
    }
    ui->viewer_faction = (uint8_t)f;
    ui->pending_faction = 0;
    if (seats_opt) smac_seats_set_active(seats_opt, w->factions[f].hotseat_seat);
    if (smac_ui_sync_seats(ui, w, seats_opt)) return 1;
    return 0;
}

static unsigned next_faction(const smac_world *w, unsigned f, int dir, int allow_native)
{
    for (unsigned i = 0; i < SMAC_SIM_MAX_FACTIONS; ++i) {
        f = cycle(f, SMAC_SIM_MAX_FACTIONS, dir);
        if ((!f && allow_native) || active(w, f)) return f;
    }
    return 0;
}

static unsigned brush_values(const smac_ui_state *ui, const smac_world *w)
{
    switch (ui->editor_brush_kind) {
    case ELEVATION: return 8;
    case ROCKINESS: case RAINFALL: return 3;
    case ITEM: return sizeof items / sizeof items[0];
    default: return w->ruleset_is_expansion ? 16 : 12;
    }
}

static unsigned tech_count(const smac_world *w)
{
    if (!w->rules || !w->rules->techs) return 0;
    return w->rules->tech_count > 128 ? 128 : (unsigned)w->rules->tech_count;
}

static unsigned choice_count(const smac_world *w, int facility)
{
    if (!facility) return w->protos ? (unsigned)w->proto_count : 0;
    if (!w->rules || !w->rules->facilities) return 0;
    return w->rules->facility_count > 128 ? 128 : (unsigned)w->rules->facility_count;
}

static const char *choice_name(const smac_world *w, int facility, unsigned idx)
{
    if (idx >= choice_count(w, facility)) return NULL;
    if (facility)
        return w->rules->facilities[idx].name[0] ? w->rules->facilities[idx].name : NULL;
    return w->protos[idx].active ? w->protos[idx].name : NULL;
}

static unsigned next_choice(const smac_world *w, int facility, unsigned idx, int dir)
{
    unsigned count = choice_count(w, facility);
    for (unsigned i = 0; i < count; ++i) {
        idx = cycle(idx, count, dir);
        if (choice_name(w, facility, idx)) return idx;
    }
    return 0;
}

static void clamp_choices(smac_ui_state *ui, const smac_world *w)
{
    if (ui->editor_brush_kind > LANDMARK) ui->editor_brush_kind = ELEVATION;
    if (ui->editor_brush_radius > 2) ui->editor_brush_radius = 2;
    if (ui->editor_brush_val >= brush_values(ui, w)) ui->editor_brush_val = 0;
    if (!choice_name(w, 0, ui->editor_proto_idx))
        ui->editor_proto_idx = next_choice(w, 0, 0, 1);
    if (!choice_name(w, 1, ui->editor_facility_idx))
        ui->editor_facility_idx = next_choice(w, 1, 0, 1);
    if (ui->editor_tech_idx < 0 || (unsigned)ui->editor_tech_idx >= tech_count(w))
        ui->editor_tech_idx = 0;
    if ((ui->editor_target_faction || ui->editor_tab != ENTITIES) &&
        !active(w, ui->editor_target_faction))
        ui->editor_target_faction = next_faction(w, 0, 1, 0);
}

void smac_ui_editor_free_buffers(smac_ui_state *ui)
{
    if (!ui) return;
    free(ui->editor_undo_buf);
    free(ui->editor_redo_buf);
    ui->editor_undo_buf = ui->editor_redo_buf = NULL;
    ui->editor_undo_len = ui->editor_redo_len = 0;
}

void smac_ui_editor_scrub(smac_ui_state *ui)
{
    if (!ui) return;
    smac_ui_editor_free_buffers(ui);
    ui->editor_paint_mode = ui->editor_omniscient = 0;
    ui->editor_tab = ui->editor_focus_zone = ui->editor_row = ui->editor_btn_idx = 0;
    ui->editor_brush_kind = ui->editor_brush_radius = ui->editor_brush_val = ui->editor_brush_erase = 0;
    ui->editor_target_faction = ui->editor_diplo_stance = ui->editor_fac_ai_row = 0;
    ui->editor_proto_idx = ui->editor_facility_idx = ui->editor_tech_idx = 0;
    ui->editor_base_name[0] = ui->editor_last_map_file[0] = ui->editor_last_faction_file[0] = '\0';
}

void smac_ui_open_editor(smac_ui_state *ui, const smac_world *w)
{
    if (!ui || !w) return;
    ui->screen = SMAC_UI_SCREEN_EDITOR;
    ui->editor_focus_zone = ROWS;
    ui->editor_row = ui->editor_paint_mode = 0;
    if (ui->editor_tab > FACTION) ui->editor_tab = MAP;
    if (!active(w, ui->editor_target_faction))
        ui->editor_target_faction = next_faction(w, 0, 1, 0);
    if (!ui->editor_base_name[0])
        snprintf(ui->editor_base_name, sizeof ui->editor_base_name, "Scenario Base");
    clamp_choices(ui, w);
}

typedef struct editor_snapshot {
    uint8_t *buf;
    size_t len;
} editor_snapshot;

static int push_undo(smac_ui_state *ui, editor_snapshot before, int rc, const char *message)
{
    if (rc) {
        free(before.buf);
        return status(ui, "Edit failed");
    }
    smac_ui_editor_free_buffers(ui);
    ui->editor_undo_buf = before.buf;
    ui->editor_undo_len = before.len;
    return status(ui, message);
}

static void world_replaced(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt,
                            int force_load_curtain)
{
    clamp_choices(ui, w);
    ui->selected_unit_id = ui->open_base_id = 0;
    if (!smac_world_tile_at_const(w, ui->cursor_x, ui->cursor_y))
        smac_ui_center_on(ui, w, 0, 0);
    else
        smac_ui_center_on(ui, w, ui->cursor_x, ui->cursor_y);
    (void)sync_editor_seat(ui, w, seats_opt, force_load_curtain);
}

static int do_undo(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt)
{
    int undo = ui->editor_undo_buf && ui->editor_undo_len;
    editor_snapshot restore = undo ?
        (editor_snapshot){ui->editor_undo_buf, ui->editor_undo_len} :
        (editor_snapshot){ui->editor_redo_buf, ui->editor_redo_len};
    if (!restore.buf || !restore.len) return status(ui, "Nothing to undo");

    editor_snapshot current = {0};
    if (smac_world_save_native(w, &current.buf, &current.len))
        return status(ui, "Snapshot failed");
    if (smac_world_load_native(restore.buf, restore.len, w->rules, w)) {
        free(current.buf);
        return status(ui, "Restore failed");
    }
    smac_ui_editor_free_buffers(ui);
    if (undo) {
        ui->editor_redo_buf = current.buf;
        ui->editor_redo_len = current.len;
    } else {
        ui->editor_undo_buf = current.buf;
        ui->editor_undo_len = current.len;
    }
    ui->screen = SMAC_UI_SCREEN_EDITOR;
    status(ui, undo ? "Undone" : "Redone");
    world_replaced(ui, w, seats_opt, 0);
    return 1;
}

static int join_path(const smac_ui_state *ui, const char *name, const char *ext,
                     char *path, size_t capacity)
{
    size_t n = strlen(name), e = strlen(ext);
    if (!ui->save_dir[0] || !n || n > 40 || strstr(name, "..") ||
        strspn(name, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-") != n)
        return -1;

    const char *tail = n >= e ? name + n - e : "";
    size_t i = 0;
    while (*tail && ext[i] &&
           (*tail == ext[i] ||
            (*tail >= 'a' && *tail <= 'z' && *tail - 'a' + 'A' == ext[i]) ||
            (*tail >= 'A' && *tail <= 'Z' && *tail - 'A' + 'a' == ext[i]))) {
        ++tail;
        ++i;
    }
    int written = snprintf(path, capacity, "%s/%s%s", ui->save_dir, name, i == e ? "" : ext);
    return written < 0 || (size_t)written >= capacity ? -1 : 0;
}

static int write_file(const char *path, const void *buf, size_t len)
{
    FILE *file = fopen(path, "wb");
    if (!file) return -1;
    int rc = fwrite(buf, 1, len, file) == len ? 0 : -1;
    return fclose(file) ? -1 : rc;
}

static int read_file(const char *path, size_t limit, editor_snapshot *data)
{
    FILE *file = fopen(path, "rb");
    if (!file) return -1;

    long length = -1;
    if (!fseek(file, 0, SEEK_END)) length = ftell(file);
    if (length <= 0 || (uintmax_t)length > limit || fseek(file, 0, SEEK_SET)) {
        fclose(file);
        return -1;
    }

    size_t len = (size_t)length;
    uint8_t *buf = malloc(len);
    int ok = buf && fread(buf, 1, len, file) == len && fgetc(file) == EOF && !ferror(file);
    if (fclose(file) || !ok) {
        free(buf);
        return -1;
    }
    *data = (editor_snapshot){buf, len};
    return 0;
}

static unsigned scenario_faction(const smac_ui_state *ui, const smac_world *w)
{
    return active(w, ui->editor_target_faction) ? ui->editor_target_faction : w->active_faction;
}

static int tech_owned(const smac_sim_faction *f, unsigned tech)
{
    return !!(f->tech_mask[tech / 64] & (UINT64_C(1) << (tech % 64)));
}

static int paint_tile(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt, int32_t x, int32_t y)
{
    if (ui->editor_tab != MAP && ui->editor_tab != ENTITIES)
        return status(ui, "Choose a Map or Entities tool");
    if (!smac_world_tile_at_const(w, x, y)) return status(ui, "No tile selected");

    editor_snapshot before = {0};
    if (smac_world_save_native(w, &before.buf, &before.len))
        return status(ui, "Snapshot failed");

    int rc = -1;
    if (ui->editor_tab == MAP) {
        uint8_t radius = ui->editor_brush_radius, value = ui->editor_brush_val;
        int add = !ui->editor_brush_erase;
        switch (ui->editor_brush_kind) {
        case ELEVATION: rc = smac_editor_set_elevation(w, x, y, radius, add ? value : 0); break;
        case ROCKINESS: rc = smac_editor_set_rockiness(w, x, y, radius, add ? value : 0); break;
        case RAINFALL: rc = smac_editor_set_rainfall(w, x, y, radius, (uint8_t)((add ? value : 0) * 0x40u)); break;
        case ITEM: rc = smac_editor_paint_item(w, x, y, radius, items[value].bit, add); break;
        case LANDMARK:
            rc = smac_editor_set_landmark(w, x, y, (uint16_t)(1u << value), landmarks[value], add);
            break;
        }
    } else {
        unsigned f = ui->editor_target_faction;
        unsigned action = ui->editor_fac_ai_row & ENTITY_MASK;
        switch (action) {
        case SPAWN:
            rc = smac_editor_spawn_unit(w, f, ui->editor_proto_idx, x, y, 0, NULL);
            break;
        case PLACE_BASE:
            rc = smac_editor_place_base(w, f, x, y, ui->editor_base_name, 1, NULL);
            break;
        case REMOVE_UNIT:
            for (size_t i = 0; i < w->unit_count; ++i) {
                const smac_sim_unit *u = &w->units[i];
                if (u->alive && u->x == x && u->y == y) {
                    rc = smac_editor_remove_unit(w, u->id);
                    break;
                }
            }
            break;
        case REMOVE_BASE: case ADD_FACILITY: case REMOVE_FACILITY:
            for (size_t i = 0; i < w->base_count; ++i) {
                const smac_sim_base *b = &w->bases[i];
                if (!b->alive || b->x != x || b->y != y) continue;
                if (action == REMOVE_BASE) rc = smac_editor_remove_base(w, b->id);
                else rc = smac_editor_set_base_facility(w, b->id, ui->editor_facility_idx,
                                                        action == ADD_FACILITY);
                break;
            }
            break;
        }
    }
    int res = push_undo(ui, before, rc, "Applied");
    if (!rc) (void)sync_editor_seat(ui, w, seats_opt, 0);
    return res;
}

static unsigned map_action(const smac_ui_state *ui)
{
    return (ui->editor_fac_ai_row & MAP_MASK) >> MAP_SHIFT;
}

static int adjust_row(smac_ui_state *ui, smac_world *w, int dir)
{
    unsigned row = ui->editor_row, f = scenario_faction(ui, w);
    uint8_t *selectors = &ui->editor_fac_ai_row;
    switch (ui->editor_tab) {
    case MAP:
        switch (row) {
        case 0:
            ui->editor_brush_kind = cycle(ui->editor_brush_kind, 5, dir);
            if (ui->editor_brush_val >= brush_values(ui, w))
                ui->editor_brush_val = brush_values(ui, w) - 1;
            break;
        case 1: ui->editor_brush_val = cycle(ui->editor_brush_val, brush_values(ui, w), dir); break;
        case 2: ui->editor_brush_radius = cycle(ui->editor_brush_radius, 3, dir); break;
        case 3: ui->editor_brush_erase ^= 1; break;
        case 4: ui->editor_omniscient ^= 1; break;
        case 5: *selectors = (*selectors & ~MAP_MASK) | (cycle(map_action(ui), 5, dir) << MAP_SHIFT); break;
        }
        break;
    case ENTITIES:
        switch (row) {
        case 0: ui->editor_target_faction = next_faction(w, ui->editor_target_faction, dir, 1); break;
        case 1: *selectors = (*selectors & ~ENTITY_MASK) | cycle(*selectors & ENTITY_MASK, 6, dir); break;
        case 2: ui->editor_proto_idx = next_choice(w, 0, ui->editor_proto_idx, dir); break;
        case 3: ui->editor_facility_idx = next_choice(w, 1, ui->editor_facility_idx, dir); break;
        case 5: *selectors ^= BATCH_MASK; break;
        }
        break;
    case FACTION:
        if (row == 0) ui->editor_target_faction = next_faction(w, ui->editor_target_faction, dir, 0);
        break;
    case SCENARIO: {
        if (row == 2) { ui->editor_tech_idx = cycle(ui->editor_tech_idx, tech_count(w), dir); break; }
        if (row == 3) { ui->editor_diplo_stance = cycle(ui->editor_diplo_stance, 6, dir); break; }
        if (row == 0 && ((dir < 0 && (!w->turn || !w->year)) ||
                         (dir > 0 && (w->turn == UINT32_MAX || w->year == UINT32_MAX)))) return 0;
        if ((row == 1 || row == 4) && !active(w, f)) return status(ui, "No faction selected");
        int64_t energy = (int64_t)w->factions[f].energy_credits + 100 * dir;
        editor_snapshot before = {0};
        if (smac_world_save_native(w, &before.buf, &before.len)) return status(ui, "Snapshot failed");
        int rc = row == 0 ? smac_editor_set_turn_year(w, w->turn + dir, w->year + dir) :
                 row == 1 ? smac_editor_set_energy(w, f, energy < 0 ? 0 : energy > INT32_MAX ? INT32_MAX : (int32_t)energy) :
                 row == 4 ? smac_editor_set_difficulty(w, f, cycle(w->factions[f].difficulty, SMAC_RULES_DIFF_LEVELS, dir)) :
                 smac_editor_set_game_rules(w, w->game_rules ^ SMAC_RULE_VICTORY_TRANSCENDENCE);
        return push_undo(ui, before, rc, "Scenario updated");
    }
    }
    return 1;
}

static int prompt(smac_ui_state *ui, uint8_t purpose, unsigned target, const char *initial)
{
    smac_ui_open_text_entry(ui, purpose, SMAC_UI_SCREEN_EDITOR, target, initial);
    return 1;
}

static int activate_row(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt)
{
    unsigned row = ui->editor_row, tab = ui->editor_tab, action = map_action(ui);
    unsigned f = scenario_faction(ui, w), tech = ui->editor_tech_idx;
    if (tab == MAP && row == 5 && action <= LOAD_MAP)
        return prompt(ui, SMAC_UI_TEXT_EDITOR_MAP_EXPORT, action,
                      ui->editor_last_map_file[0] ? ui->editor_last_map_file : "MAP1");
    if (tab == ENTITIES && row == 4)
        return prompt(ui, SMAC_UI_TEXT_EDITOR_BASE, 0, ui->editor_base_name);
    if (tab == FACTION) {
        if (!active(w, f)) return status(ui, "No faction selected");
        if (row == 1 || row == 2)
            return prompt(ui, row == 1 ? SMAC_UI_TEXT_EDITOR_FACTION_NAME : SMAC_UI_TEXT_EDITOR_LEADER_NAME,
                          f, row == 1 ? w->factions[f].formal_name : w->factions[f].leader_name);
        if (row >= 4) return prompt(ui, SMAC_UI_TEXT_EDITOR_FACTION_SAVE, row - 4,
                                    ui->editor_last_faction_file[0] ? ui->editor_last_faction_file : "FACTION");
    }
    if (!((tab == MAP && row >= 4) || (tab == ENTITIES && row == 5) ||
          (tab == SCENARIO && (row == 2 || row == 3 || row == 5)) || (tab == FACTION && row == 3)))
        return 0;
    editor_snapshot before = {0};
    if (smac_world_save_native(w, &before.buf, &before.len)) return status(ui, "Snapshot failed");
    int rc = -1;
    if (tab == MAP && row == 4) rc = smac_editor_set_visibility(w, 0, ui->editor_omniscient);
    else if (tab == MAP && action == REGENERATE) {
        smac_world_gen_opts opts = {.world_size_idx = 0, .ocean_level = 1, .erosion_level = 1,
            .cloud_cover = 1, .native_life = 1, .difficulty = 2, .game_rules = w->game_rules};
        rc = smac_editor_regenerate_map(w, &opts, w->rng.s[0] | 1u);
    } else if (tab == MAP || tab == ENTITIES) {
        int entities = tab == MAP ? action == CLEAR_ENTITIES : !!(ui->editor_fac_ai_row & BATCH_MASK);
        rc = entities ? smac_editor_clear_entities(w) : smac_editor_clear_enhancements(w);
    } else if (tab == FACTION) rc = smac_editor_eliminate_faction(w, f, 0);
    else if (row == 2 && active(w, f) && tech < tech_count(w))
        rc = smac_editor_set_tech(w, f, tech, !tech_owned(&w->factions[f], tech));
    else if (row == 3) {
        if (f == w->active_faction) f = next_faction(w, f, 1, 0);
        rc = smac_editor_set_diplomacy(w, w->active_faction, f, stance_flags[ui->editor_diplo_stance]);
    } else if (row == 5) {
        for (unsigned i = 0; i < SMAC_SIM_MAX_FACTIONS; ++i) {
            f = next_faction(w, i ? f : w->active_faction, 1, 0);
            if (!(rc = smac_editor_set_active_faction(w, f))) break;
        }
    }
    int res = push_undo(ui, before, rc, "Applied");
    if (!rc) {
        if (tab == MAP && action == REGENERATE) world_replaced(ui, w, seats_opt, 1);
        else (void)sync_editor_seat(ui, w, seats_opt, 0);
    }
    return res;
}

static int activate_button(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt)
{
    switch (ui->editor_btn_idx) {
    case APPLY: return ui->editor_tab <= ENTITIES ? paint_tile(ui, w, seats_opt, ui->cursor_x, ui->cursor_y) : activate_row(ui, w, seats_opt);
    case PAINT: ui->editor_paint_mode = 1; ui->screen = SMAC_UI_SCREEN_MAP; return status(ui, "Paint mode");
    case UNDO: return do_undo(ui, w, seats_opt);
    case SAVE: case LOAD: {
        int load = ui->editor_btn_idx == LOAD;
        if (ui->save_dir[0]) return prompt(ui, SMAC_UI_TEXT_EDITOR_SAVE, load, "SCEN1");
        int rc = load ? smac_ui_do_load(ui, w, seats_opt) : smac_ui_do_save(ui, w);
        if (load && !strcmp(ui->status_msg, "Checkpoint loaded") && ui->screen == SMAC_UI_SCREEN_MAP) {
            ui->screen = SMAC_UI_SCREEN_EDITOR;
            world_replaced(ui, w, seats_opt, 0);
        } else if (!load) {
            ui->screen = SMAC_UI_SCREEN_EDITOR;
        }
        return rc;
    }
    case PLAYTEST:
        ui->editor_paint_mode = ui->editor_omniscient = 0;
        ui->screen = SMAC_UI_SCREEN_MAP;
        if (sync_editor_seat(ui, w, seats_opt, 0)) return 1;
        ui->selected_unit_id = 0;
        smac_ui_select_next_unit(ui, w);
        return 1;
    }
    return 0;
}

int smac_ui_editor_submit_text(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt)
{
    unsigned purpose = ui->text_purpose, target = ui->text_target_id;
    const char *name = ui->text_buf;
    if (!name[0]) return status(ui, "Enter a name");
    if (purpose == SMAC_UI_TEXT_EDITOR_BASE) {
        snprintf(ui->editor_base_name, sizeof ui->editor_base_name, "%.*s", (int)sizeof ui->editor_base_name - 1, name);
        ui->screen = SMAC_UI_SCREEN_EDITOR;
        return status(ui, "Base name set");
    }
    int identity = purpose == SMAC_UI_TEXT_EDITOR_FACTION_NAME || purpose == SMAC_UI_TEXT_EDITOR_LEADER_NAME;
    int map_file = purpose == SMAC_UI_TEXT_EDITOR_MAP_EXPORT, faction_file = purpose == SMAC_UI_TEXT_EDITOR_FACTION_SAVE;
    char path[sizeof ui->save_dir + 48] = {0};
    if (!identity && join_path(ui, name, map_file ? ".MP" : faction_file ? ".txt" : ".smac", path, sizeof path))
        return status(ui, "Invalid filename or save directory");
    editor_snapshot before = {0}, data = {0};
    if ((identity || target) && smac_world_save_native(w, &before.buf, &before.len))
        return status(ui, "Snapshot failed");
    int rc = -1;
    if (identity) {
        if (active(w, target)) rc = smac_editor_edit_faction_identity(w, target,
            purpose == SMAC_UI_TEXT_EDITOR_FACTION_NAME ? name : NULL,
            purpose == SMAC_UI_TEXT_EDITOR_LEADER_NAME ? name : NULL);
    } else if (map_file) {
        smac_map map = {0};
        if (target) {
            uint8_t humans = 0;
            for (unsigned f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f)
                if (active(w, f) && w->factions[f].is_human) humans |= 1u << f;
            if (!read_file(path, SMAC_MAP_MAX_FILE_BYTES, &data) && !smac_map_decode(data.buf, data.len, &map))
                rc = smac_world_init_from_map(w, w->rules, &map, w->rng.s[0] | 1u, humans);
        } else if (!smac_world_export_map(w, 0, 0u, &map) &&
                   !smac_map_encode(&map, &data.buf, &data.len)) rc = write_file(path, data.buf, data.len);
        smac_map_free(&map);
    } else if (faction_file) {
        unsigned f = scenario_faction(ui, w);
        smac_faction fac = {0};
        const char *slash = strrchr(path, '/');
        const char *base = slash ? slash + 1 : path;
        size_t blen = strlen(base);
        size_t len = blen > 4 ? blen - 4 : 0;
        char stem[SMAC_RULES_MAX_ID];
        if (active(w, f) && len && len < sizeof stem) {
            snprintf(stem, sizeof stem, "%.*s", (int)len, base);
            if (target) {
                if (!read_file(path, SMAC_TXT_MAX_FILE_BYTES, &data)) {
                    smac_txt_doc doc = {0};
                    if (!smac_txt_parse(data.buf, data.len, &doc) && doc.section_count &&
                        !smac_faction_parse_text(stem, doc.sections[0].name, data.buf, data.len, &fac)) {
                        rc = smac_editor_set_faction_rules(w, (uint8_t)f, &fac);
                    }
                    smac_txt_free(&doc);
                }
            } else {
                char *out = NULL;
                const smac_faction *cur = smac_world_faction_rules(w, (uint8_t)f);
                const smac_sim_faction *slot = &w->factions[f];
                int export_rc = cur ? smac_faction_clone(cur, &fac) :
                    smac_faction_init_default(&fac, stem, slot->formal_name, slot->leader_name);
                if (!export_rc) {
                    snprintf(fac.file_stem, sizeof fac.file_stem, "%s", stem);
                    if (slot->formal_name[0])
                        snprintf(fac.formal_name, sizeof fac.formal_name, "%s", slot->formal_name);
                    if (slot->leader_name[0])
                        snprintf(fac.leader_name, sizeof fac.leader_name, "%s", slot->leader_name);
                    if (!smac_faction_serialize(&fac, &out, &data.len))
                        rc = write_file(path, out, data.len);
                }
                free(out);
            }
        }
        smac_faction_free(&fac);
    } else if (target) {
        if (!read_file(path, SMAC_SIM_MAX_NATIVE_BYTES, &data)) rc = smac_world_load_native(data.buf, data.len, w->rules, w);
    } else if (!smac_world_save_native(w, &data.buf, &data.len)) rc = write_file(path, data.buf, data.len);
    free(data.buf);
    if (rc) { free(before.buf); return status(ui, identity ? "Edit failed" : "File operation failed"); }
    if (map_file) snprintf(ui->editor_last_map_file, sizeof ui->editor_last_map_file, "%.40s", name);
    if (faction_file) snprintf(ui->editor_last_faction_file, sizeof ui->editor_last_faction_file, "%.40s", name);
    if (!target && !identity && !map_file && !faction_file) {
        size_t path_len = strlen(path);
        if (path_len < sizeof ui->save_path) memcpy(ui->save_path, path, path_len + 1);
    }
    ui->screen = SMAC_UI_SCREEN_EDITOR;
    before.buf ? push_undo(ui, before, 0, "Applied") : status(ui, "File saved");
    if (target && !identity && !faction_file) world_replaced(ui, w, seats_opt, 1);
    else if (faction_file && target) (void)sync_editor_seat(ui, w, seats_opt, 0);
    return 1;
}
static int select_editor_control(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt,
                                 const smac_ui_layout *lay, int32_t x, int32_t y)
{
    for (unsigned i = 0; i < 4; ++i) {
        if (!smac_ui_rect_contains(&lay->editor_tabs[i], x, y)) continue;
        ui->editor_tab = i; ui->editor_row = 0; ui->editor_focus_zone = TABS;
        return 1;
    }
    for (unsigned i = 0; i < 6; ++i) {
        smac_ui_rect prev = lay->editor_prev[i], next = lay->editor_next[i];
        int32_t left = lay->editor_panel.x + 12;
        smac_ui_rect body = {left, prev.y, next.x - left, prev.h};
        int dir = smac_ui_rect_contains(&prev, x, y) ? -1 :
                  smac_ui_rect_contains(&next, x, y) ? 1 : 0;
        if (!dir && !smac_ui_rect_contains(&body, x, y)) continue;
        ui->editor_row = i; ui->editor_focus_zone = ROWS;
        if (dir) return adjust_row(ui, w, dir);
        activate_row(ui, w, seats_opt); return 1;
    }
    for (unsigned i = 0; i < 6; ++i) {
        if (!smac_ui_rect_contains(&lay->editor_btns[i], x, y)) continue;
        ui->editor_btn_idx = i; ui->editor_focus_zone = BUTTONS;
        return activate_button(ui, w, seats_opt);
    }
    return 0;
}
int smac_ui_handle_editor_event(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt,
                                const smac_ui_layout *lay, const smac_input_event *ev)
{
    switch (ev->cmd) {
    case SMAC_CMD_CANCEL: case SMAC_CMD_NAV_BACK: case SMAC_CMD_MENU:
        ui->editor_paint_mode = ui->editor_omniscient = 0;
        ui->screen = SMAC_UI_SCREEN_MAP;
        (void)sync_editor_seat(ui, w, seats_opt, 0); return 1;
    case SMAC_CMD_CONTEXT:
        ui->cursor_from_pointer = 0;
        ui->editor_focus_zone = cycle(ui->editor_focus_zone, 3, 1); return 1;
    case SMAC_CMD_CURSOR_UP: case SMAC_CMD_CURSOR_DOWN: {
        static const uint8_t zones[][3] = {{ROWS, BUTTONS, ROWS}, {ROWS, ROWS, TABS}};
        int down = ev->cmd == SMAC_CMD_CURSOR_DOWN;
        ui->cursor_from_pointer = 0;
        if (ui->editor_focus_zone == ROWS) ui->editor_row = cycle(ui->editor_row, 6, down ? 1 : -1);
        else ui->editor_focus_zone = zones[down][ui->editor_focus_zone];
        return 1;
    }
    case SMAC_CMD_CURSOR_LEFT: case SMAC_CMD_CURSOR_RIGHT: {
        int dir = ev->cmd == SMAC_CMD_CURSOR_LEFT ? -1 : 1;
        ui->cursor_from_pointer = 0;
        if (ui->editor_focus_zone == ROWS) return adjust_row(ui, w, dir);
        if (ui->editor_focus_zone == TABS) {
            ui->editor_tab = cycle(ui->editor_tab, 4, dir); ui->editor_row = 0;
        } else ui->editor_btn_idx = cycle(ui->editor_btn_idx, 6, dir);
        return 1;
    }
    case SMAC_CMD_SELECT:
        if (ui->cursor_from_pointer)
            return select_editor_control(ui, w, seats_opt, lay, (int32_t)ev->x, (int32_t)ev->y);
        if (ui->editor_focus_zone == ROWS) return activate_row(ui, w, seats_opt);
        if (ui->editor_focus_zone == BUTTONS) return activate_button(ui, w, seats_opt);
        ui->editor_focus_zone = ROWS; return 1;
    default: return 0;
    }
}
static void editor_pan(smac_iso_camera *cam, const smac_world *w, int32_t dx, int32_t dy)
{
    if (!w->axis_x || !w->axis_y || !cam->tile_w || !cam->tile_h) return;
    int64_t px = (int64_t)cam->pan_px_x + dx, py = (int64_t)cam->pan_px_y + dy;
    int64_t sx = px / cam->tile_w, sy = py / cam->tile_h;
    int64_t new_x = cam->center_x + 2 * sx, target_y = cam->center_y + 2 * sy;
    int64_t max_y = (int64_t)w->axis_y - 1, tile_h = cam->tile_h;
    int64_t new_y = target_y < 0 ? 0 : target_y > max_y ? max_y : target_y;
    cam->pan_px_x = (int32_t)(px % cam->tile_w);
    cam->pan_px_y = (int32_t)(new_y == target_y ? py % tile_h :
                             py < -tile_h ? -tile_h : py > tile_h ? tile_h : py);
    if ((new_x + new_y) & 1) { ++new_x; cam->pan_px_x -= cam->tile_w / 2; }
    cam->center_x = smac_world_wrap_x(w, (int32_t)(new_x % w->axis_x));
    cam->center_y = (int32_t)new_y;
}
int smac_ui_handle_editor_map_event(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt,
                                    const smac_ui_layout *lay, const smac_input_event *ev)
{
    switch (ev->cmd) {
    case SMAC_CMD_CANCEL: case SMAC_CMD_NAV_BACK: case SMAC_CMD_MENU:
        ui->editor_paint_mode = 0;
        ui->screen = SMAC_UI_SCREEN_EDITOR; return 1;
    case SMAC_CMD_PAN: editor_pan(&ui->cam, w, (int32_t)ev->dx, (int32_t)ev->dy); return 1;
    case SMAC_CMD_ZOOM: case SMAC_CMD_ZOOM_IN: case SMAC_CMD_ZOOM_OUT: {
        ui->cam_zoom_tw = ui->cam_zoom_prev_tw = 0.0f;
        ui->cam_zoom_base_tw = 0u;
        float width = ui->cam.tile_w;
        if (ev->cmd == SMAC_CMD_ZOOM) width *= ev->zoom;
        else width += ev->cmd == SMAC_CMD_ZOOM_IN ? 16 : -16;
        ui->cam.tile_w = !(width >= 32) ? 32 : width > 128 ? 128 : (uint16_t)width;
        ui->cam.tile_h = ui->cam.tile_w / 2;
        ui->cam.elev_px = ui->cam.tile_w / 8; return 1;
    }
    case SMAC_CMD_CONTEXT:
        ui->editor_brush_erase ^= 1;
        return status(ui, ui->editor_brush_erase ? "Erase mode" : "Place mode");
    case SMAC_CMD_CURSOR_UP: case SMAC_CMD_CURSOR_DOWN:
    case SMAC_CMD_CURSOR_LEFT: case SMAC_CMD_CURSOR_RIGHT: {
        static const smac_dir dirs[] = {SMAC_DIR_NW, SMAC_DIR_SE, SMAC_DIR_SW, SMAC_DIR_NE};
        smac_dir dir = dirs[ev->cmd - SMAC_CMD_CURSOR_UP];
        smac_dir fallback = dir == SMAC_DIR_NW || dir == SMAC_DIR_SW ? SMAC_DIR_W : SMAC_DIR_E;
        int32_t x = ui->cursor_x, y = ui->cursor_y;
        if (smac_world_step(w, x, y, dir, &x, &y)) smac_world_step(w, x, y, fallback, &x, &y);
        ui->cursor_from_pointer = 0;
        smac_ui_center_on(ui, w, x, y); return 1;
    }
    case SMAC_CMD_SELECT: {
        if (!ui->cursor_from_pointer) return paint_tile(ui, w, seats_opt, ui->cursor_x, ui->cursor_y);
        int32_t px = (int32_t)ev->x, py = (int32_t)ev->y, tx, ty;
        if (smac_ui_rect_contains(&lay->bar_buttons[SMAC_UI_BAR_MENU], px, py) ||
            (lay->has_console && smac_ui_rect_contains(&lay->console_m_btn, px, py)) ||
            py < lay->top_bar.h) {
            ui->editor_paint_mode = 0;
            ui->screen = SMAC_UI_SCREEN_EDITOR; return 1;
        }
        if (lay->has_console) {
            if (smac_ui_rect_contains(&lay->console_grid_btn, px, py)) {
                ui->prefs.show_grid = !ui->prefs.show_grid;
                ui->cam.hide_grid = !ui->prefs.show_grid;
                return status(ui, ui->prefs.show_grid ? "Grid on" : "Grid off");
            }
            if (smac_ui_rect_contains(&lay->console_globe_btn, px, py)) {
                ui->show_minimap = !ui->show_minimap;
                return 1;
            }
        }
        smac_ui_rect map = lay->minimap;
        if (ui->show_minimap && smac_ui_rect_contains(&map, px, py)) {
            int32_t width = map.w - 2, height = map.h - 2;
            if (width > 0 && height > 0 && w->axis_x / 2u && w->axis_y) {
                int32_t mx = px - map.x - 1, my = py - map.y - 1;
                mx = mx < 0 ? 0 : mx >= width ? width - 1 : mx;
                my = my < 0 ? 0 : my >= height ? height - 1 : my;
                ty = (int32_t)((uint64_t)my * w->axis_y / (uint32_t)height);
                tx = (int32_t)(2u * ((uint64_t)mx * (w->axis_x / 2u) / (uint32_t)width)) + (ty & 1);
                smac_ui_center_on(ui, w, tx, ty);
            }
            return 1;
        }
        smac_iso_camera cam;
        smac_ui_display_camera(ui, lay, ui->viewport_w, ui->viewport_h, &cam);
        int32_t bx = px, by = py;
        smac_ui_unzoom_map_point(ui, lay, ui->viewport_w, ui->viewport_h, px, py, &bx, &by);
        if (smac_iso_pick_tile(w, &cam, ui->editor_omniscient ? 0 : ui->viewer_faction,
                               ui->viewport_w, ui->viewport_h, bx, by, &tx, &ty)) return 0;
        smac_ui_center_on(ui, w, tx, ty);
        return paint_tile(ui, w, seats_opt, tx, ty);
    }
    default: return 0;
    }
}
static const char *editor_value(const smac_ui_state *ui, const smac_world *w, unsigned row,
                                char *buf, size_t cap)
{
    static const char *const rock[] = {"Flat", "Rolling", "Rocky"}, *const rain[] = {"Arid", "Moist", "Rainy"};
    unsigned f = scenario_faction(ui, w), v = ui->editor_brush_val;
    const smac_sim_faction *fac = &w->factions[f];
    switch (ui->editor_tab) {
    case MAP:
        switch (row) {
        case 0: return brushes[ui->editor_brush_kind];
        case 1:
            switch (ui->editor_brush_kind) {
            case ROCKINESS: return rock[v];
            case RAINFALL: return rain[v];
            case ITEM: return items[v].name;
            case LANDMARK: return landmarks[v];
            default: snprintf(buf, cap, "Level %u", v); return buf;
            }
        case 2: return sizes[ui->editor_brush_radius];
        case 3: return ui->editor_brush_erase ? "Erase" : "Place";
        case 4: return ui->editor_omniscient ? "Omniscient" : "Faction view";
        default: return map_actions[map_action(ui)];
        }
    case ENTITIES:
        switch (row) {
        case 0: return ui->editor_target_faction ? fac->formal_name : "Native Life";
        case 1: return entity_actions[ui->editor_fac_ai_row & ENTITY_MASK];
        case 2: case 3: {
            const char *name = choice_name(w, row == 3, row == 3 ? ui->editor_facility_idx : ui->editor_proto_idx);
            return name ? name : "None";
        }
        case 4: return ui->editor_base_name;
        default: return ui->editor_fac_ai_row & BATCH_MASK ? "Clear Entities" : "Clear Items";
        }
    case SCENARIO:
        switch (row) {
        case 0: snprintf(buf, cap, "%" PRIu32 " / %" PRIu32, w->turn, w->year); return buf;
        case 1: snprintf(buf, cap, "%" PRId32 " credits", fac->energy_credits); return buf;
        case 2: return (unsigned)ui->editor_tech_idx < tech_count(w) ? w->rules->techs[ui->editor_tech_idx].name : "None";
        case 3: return stances[ui->editor_diplo_stance];
        case 4: snprintf(buf, cap, "Level %u", (unsigned)fac->difficulty + 1); return buf;
        default: return w->game_rules & SMAC_RULE_VICTORY_TRANSCENDENCE ? "Transcendence on" : "Transcendence off";
        }
    default:
        switch (row) {
        case 0: case 1: return active(w, f) ? fac->formal_name : "None";
        case 2: return fac->leader_name;
        case 3: return fac->eliminated ? "Eliminated" : fac->active ? "Active" : "Inactive";
        default: return ui->editor_last_faction_file[0] ? ui->editor_last_faction_file : "Choose filename";
        }
    }
}
void smac_ui_render_editor(const smac_ui_state *ui, const smac_world *w, const smac_ui_layout *lay,
                           smac_iso_assets *assets, uint32_t *fb, unsigned vw, unsigned vh)
{
    smac_ui_rect panel = lay->editor_panel;
    if (panel.w <= 0 || panel.h <= 0) return;
    smac_ui_draw_popup_chrome(assets, fb, vw, vh, panel);
    smac_ui_draw_label_color(assets, fb, vw, vh, (smac_ui_rect){panel.x + 20, panel.y + 6, panel.w - 40,
        smac_ui_text_height(assets, SMAC_ISO_FONT_UI, vw, vh, 32)}, "Scenario Editor", 0, 0x8EAAD8FFu);
    for (unsigned i = 0; i < 4; ++i)
        smac_ui_draw_button(assets, fb, vw, vh, lay->editor_tabs[i], tabs[i], ui->editor_tab == i);
    for (unsigned r = 0; r < 6; ++r) {
        smac_ui_rect prev = lay->editor_prev[r], next = lay->editor_next[r];
        smac_ui_rect label = {panel.x + 20, prev.y, prev.x - panel.x - 24, prev.h};
        smac_ui_rect value = {prev.x + prev.w, prev.y, next.x - prev.x - prev.w, prev.h};
        int focus = ui->editor_focus_zone == ROWS && ui->editor_row == r;
        char buf[64];
        smac_ui_draw_label(assets, fb, vw, vh, label, labels[ui->editor_tab][r], 0);
        smac_ui_draw_button(assets, fb, vw, vh, prev, "<", focus);
        smac_ui_draw_label(assets, fb, vw, vh, value, editor_value(ui, w, r, buf, sizeof buf), 1);
        smac_ui_draw_button(assets, fb, vw, vh, next, ">", focus);
    }
    for (unsigned b = 0; b < 6; ++b)
        smac_ui_draw_button(assets, fb, vw, vh, lay->editor_btns[b], buttons[b],
                            ui->editor_focus_zone == BUTTONS && ui->editor_btn_idx == b);
}
