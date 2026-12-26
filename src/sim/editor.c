/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "sim/internal.h"
#include "fmt/txt.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ENTITY_ITEMS (SMAC_ITEM_BASE | SMAC_ITEM_UNIT | SMAC_ITEM_BASE_RADIUS)
#define PRODUCTIVE_ITEMS (SMAC_ITEM_FARM | SMAC_ITEM_ENRICHER | SMAC_ITEM_MINE | \
                          SMAC_ITEM_SOLAR | SMAC_ITEM_MIRROR | SMAC_ITEM_CONDENSER)
#define COVER_ITEMS (SMAC_ITEM_FOREST | SMAC_ITEM_FUNGUS | SMAC_ITEM_BOREHOLE)
#define SEA_ITEMS (SMAC_ITEM_FARM | SMAC_ITEM_MINE | SMAC_ITEM_SOLAR | SMAC_ITEM_FUNGUS | \
                   SMAC_ITEM_SUPPLY_POD | SMAC_ITEM_SENSOR | SMAC_ITEM_BONUS_RES)
#define LAND_ITEMS (SMAC_ITEM_RIVER | SMAC_ITEM_RIVER_SRC | SMAC_ITEM_ROAD | SMAC_ITEM_MAGTUBE | \
                    SMAC_ITEM_FOREST | SMAC_ITEM_BOREHOLE | SMAC_ITEM_MIRROR | SMAC_ITEM_CONDENSER | \
                    SMAC_ITEM_BUNKER | SMAC_ITEM_AIRBASE | SMAC_ITEM_ENRICHER)
#define EDITABLE_ITEMS (SEA_ITEMS | LAND_ITEMS | SMAC_ITEM_MONOLITH)

static void write_u32le(uint8_t *dst, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i)
        dst[i] = (uint8_t)(value >> (8u * i));
}

static int valid_map(const smac_world *w)
{
    return w && w->tiles && w->axis_x >= 2u && w->axis_x <= SMAC_MAP_MAX_AXIS &&
           w->axis_x % 2u == 0u && w->axis_y >= 2u && w->axis_y <= SMAC_MAP_MAX_AXIS &&
           w->tile_count == w->axis_x * w->axis_y / 2u;
}

static uint32_t abstract_axis(uint32_t axis)
{
    uint32_t extent = ((axis / 5u) + 1u) & ~1u;
    if (extent < 2u) extent = 2u;
    return extent > axis ? axis : extent;
}

int smac_world_export_map(const smac_world *w, uint32_t flags, uint32_t seed, smac_map *out_map)
{
    if (!out_map || !valid_map(w) || w->landmark_count > SMAC_MAP_MAX_LANDMARKS)
        return -1;

    smac_map map = {0};
    map.version = SMAC_MAP_VERSION;
    map.axis_x = w->axis_x;
    map.axis_y = w->axis_y;
    map.flags = flags;
    map.seed = seed;
    map.size_code = w->axis_x <= 32u ? 0u : w->axis_x <= 40u ? 1u :
                    w->axis_x <= 64u ? 2u : w->axis_x <= 80u ? 3u : 4u;
    map.tile_count = w->tile_count;
    map.area_tiles = (uint32_t)map.tile_count;
    while ((map.area_sq_root + 1u) * (map.area_sq_root + 1u) <= map.area_tiles)
        ++map.area_sq_root;
    map.abstract_x = abstract_axis(map.axis_x);
    map.abstract_y = abstract_axis(map.axis_y);
    map.abstract_tiles = map.abstract_x * map.abstract_y / 2u;
    map.abstract_len = map.abstract_tiles;
    write_u32le(map.header_tail, map.abstract_x);
    write_u32le(map.header_tail + 4, map.abstract_y);
    write_u32le(map.header_tail + 8, map.abstract_tiles);
    map.landmark_count = w->landmark_count;
    memcpy(map.landmarks, w->landmarks, map.landmark_count * sizeof map.landmarks[0]);

    map.tiles = calloc(map.tile_count, sizeof *map.tiles);
    map.abstract_area = calloc(map.abstract_len, 1);
    if (!map.tiles || !map.abstract_area) {
        smac_map_free(&map);
        return -1;
    }

    for (size_t i = 0; i < map.tile_count; ++i) {
        const smac_sim_tile *t = &w->tiles[i];
        uint8_t *raw = map.tiles[i].raw;
        raw[0] = (uint8_t)((t->altitude_level & 7u) << 5);
        raw[1] = t->contour;
        raw[3] = t->region;
        raw[4] = t->visibility_mask;
        raw[5] = (uint8_t)((t->rockiness & 3u) << 6);
        raw[6] = t->rainfall_raw;
        raw[7] = (uint8_t)t->owner;
        write_u32le(raw + 8, t->items & ~ENTITY_ITEMS);
        raw[12] = (uint8_t)t->landmarks;
        raw[13] = (uint8_t)(t->landmarks >> 8);
    }

    smac_map_free(out_map);
    *out_map = map;
    return 0;
}

static int elevation_blocked(const smac_world *w, const smac_sim_tile *t,
                             int32_t x, int32_t y, int sea)
{
    if (t->items & SMAC_ITEM_BASE) return 0;
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (!u->alive || u->transport_id || u->x != x || u->y != y ||
            u->proto_id >= w->proto_count)
            continue;
        if (w->protos[u->proto_id].triad == (sea ? 0 : 1)) return 1;
    }
    return 0;
}

static void paint_item(smac_sim_tile *t, uint32_t bit, int add)
{
    if (add) {
        if (bit & SMAC_ITEM_BONUS_RES) t->items &= ~SMAC_ITEM_BONUS_RES;
        if (bit & COVER_ITEMS) t->items &= ~(COVER_ITEMS | PRODUCTIVE_ITEMS);
        if (bit & PRODUCTIVE_ITEMS) t->items &= ~COVER_ITEMS;
        t->items |= bit;
        if (bit == SMAC_ITEM_ENRICHER) t->items |= SMAC_ITEM_FARM;
        if (bit == SMAC_ITEM_MAGTUBE) t->items |= SMAC_ITEM_ROAD;
        if (bit == SMAC_ITEM_RIVER_SRC) t->items |= SMAC_ITEM_RIVER;
    } else {
        t->items &= ~bit;
        if (bit == SMAC_ITEM_FARM) t->items &= ~SMAC_ITEM_ENRICHER;
        if (bit == SMAC_ITEM_ROAD) t->items &= ~SMAC_ITEM_MAGTUBE;
        if (bit == SMAC_ITEM_RIVER) t->items &= ~SMAC_ITEM_RIVER_SRC;
    }
}

enum brush_edit { EDIT_ELEVATION, EDIT_ROCKINESS, EDIT_RAINFALL, EDIT_ITEM };

static int edit_brush(smac_world *w, int32_t x, int32_t y, uint8_t radius,
                      enum brush_edit edit, uint32_t value, int add)
{
    /* A radius-two diamond has 25 tiles on the staggered grid. */
    struct { int32_t x, y; } changed[25];
    size_t count = 0;
    if (radius > 2 || !valid_map(w) || !smac_world_tile_at(w, x, y)) return -1;

    x = smac_world_wrap_x(w, x);
    int32_t reach = 2 * radius;
    int32_t span = (int32_t)w->axis_x / 2;
    for (int32_t dy = -reach; dy <= reach; ++dy) {
        for (int32_t dx = -reach; dx <= reach; ++dx) {
            /* Visit each column at most once on narrow wrapped maps. */
            if (dx < -span || dx >= span) continue;
            int32_t nx = smac_world_wrap_x(w, x + dx);
            int32_t ny = y + dy;
            smac_sim_tile *t = smac_world_tile_at(w, nx, ny);
            if (!t || smac_sim_distance(w, x, y, nx, ny) > radius) continue;

            int sea = t->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX;
            if (edit == EDIT_ELEVATION) {
                sea = value <= SMAC_MAP_SEA_LEVEL_MAX;
                if (elevation_blocked(w, t, nx, ny, sea)) continue;
                t->altitude_level = (uint8_t)value;
                t->contour = (uint8_t)(value * 32u);
                if (sea) {
                    t->rockiness = 0;
                    t->items &= ~LAND_ITEMS;
                }
            } else {
                if (sea && (edit != EDIT_ITEM || (value & SEA_ITEMS) == 0)) continue;
                if (edit == EDIT_ITEM) paint_item(t, value, add);
                else if (edit == EDIT_ROCKINESS) t->rockiness = (uint8_t)value;
                else t->rainfall_raw = (uint8_t)value;
            }
            changed[count].x = nx;
            changed[count++].y = ny;
        }
    }

    if (radius == 0 && count == 0) return -1;
    for (size_t i = 0; i < count; ++i) {
        smac_sim_cancel_illegal_terraforms(w, changed[i].x, changed[i].y);
        smac_sim_recalc_bases_near_tile(w, changed[i].x, changed[i].y);
    }
    if (edit == EDIT_ITEM && value == SMAC_ITEM_SENSOR)
        smac_sim_reveal_owned_sensors(w);
    return 0;
}

int smac_editor_set_elevation(smac_world *w, int32_t x, int32_t y, uint8_t radius,
                               uint8_t altitude_level)
{
    if (altitude_level > 7) return -1;
    return edit_brush(w, x, y, radius, EDIT_ELEVATION, altitude_level, 0);
}

int smac_editor_set_rockiness(smac_world *w, int32_t x, int32_t y, uint8_t radius,
                               uint8_t rockiness)
{
    if (rockiness > SMAC_MAP_ROCK_ROCKY) return -1;
    return edit_brush(w, x, y, radius, EDIT_ROCKINESS, rockiness, 0);
}

int smac_editor_set_rainfall(smac_world *w, int32_t x, int32_t y, uint8_t radius,
                               uint8_t rainfall_raw)
{
    return edit_brush(w, x, y, radius, EDIT_RAINFALL, rainfall_raw, 0);
}

int smac_editor_paint_item(smac_world *w, int32_t x, int32_t y, uint8_t radius,
                            uint32_t item_bit, int add)
{
    if (!(item_bit & EDITABLE_ITEMS) || (item_bit & (item_bit - 1u))) return -1;
    return edit_brush(w, x, y, radius, EDIT_ITEM, item_bit, add);
}

int smac_editor_set_landmark(smac_world *w, int32_t x, int32_t y, uint16_t lm_bit,
                             const char *name_opt, int add)
{
    if (!valid_map(w)) return -1;
    uint16_t mask = w->ruleset_is_expansion ? SMAC_LM_EXPANSION_MASK : SMAC_LM_BASE_MASK;
    if (!(lm_bit & mask) || (lm_bit & (lm_bit - 1u))) return -1;
    int32_t wx = smac_world_wrap_x(w, x);
    smac_sim_tile *t = smac_world_tile_at(w, wx, y);
    if (!t) return -1;

    size_t i = 0;
    while (i < w->landmark_count &&
           (w->landmarks[i].x != wx || w->landmarks[i].y != y))
        ++i;

    if (add) {
        t->landmarks |= lm_bit;
        if (i == w->landmark_count && i < SMAC_MAP_MAX_LANDMARKS) {
            w->landmarks[i] = (smac_map_landmark){.x = wx, .y = y};
            ++w->landmark_count;
            if (!name_opt || !name_opt[0]) name_opt = "Landmark";
        }
        if (i < w->landmark_count && name_opt) {
            char *name = w->landmarks[i].name;
            size_t len = 0;
            while (len < sizeof w->landmarks[i].name - 1 && name_opt[len]) ++len;
            memmove(name, name_opt, len);
            name[len] = '\0';
        }
    } else {
        t->landmarks &= (uint16_t)~lm_bit;
        if (!t->landmarks && i < w->landmark_count) {
            --w->landmark_count;
            memmove(&w->landmarks[i], &w->landmarks[i + 1],
                    (w->landmark_count - i) * sizeof w->landmarks[0]);
        }
    }
    smac_sim_recalc_bases_near_tile(w, wx, y);
    return 0;
}

int smac_editor_set_visibility(smac_world *w, uint8_t faction_id, int reveal)
{
    if (!valid_map(w) || faction_id >= SMAC_SIM_MAX_FACTIONS ||
        (faction_id && !w->factions[faction_id].active))
        return -1;

    uint8_t mask = 0;
    if (faction_id) {
        mask = (uint8_t)(1u << faction_id);
    } else {
        for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f)
            if (w->factions[f].active) mask |= (uint8_t)(1u << f);
    }

    if (reveal) {
        for (size_t i = 0; i < w->tile_count; ++i)
            w->tiles[i].visibility_mask |= mask;
    } else {
        for (size_t i = 0; i < w->tile_count; ++i)
            w->tiles[i].visibility_mask &= (uint8_t)~mask;
        for (size_t i = 0; i < w->base_count; ++i) {
            const smac_sim_base *b = &w->bases[i];
            if (b->alive && (mask & (1u << b->faction_id)))
                smac_sim_reveal_around(w, b->x, b->y, 2, b->faction_id);
        }
        for (size_t i = 0; i < w->unit_count; ++i) {
            const smac_sim_unit *u = &w->units[i];
            if (u->alive && (mask & (1u << u->faction_id)))
                smac_sim_reveal_around(w, u->x, u->y, smac_sim_unit_sight_radius(w, u),
                                       u->faction_id);
        }
        smac_sim_reveal_owned_sensors(w);
    }
    return 0;
}

int smac_editor_clear_enhancements(smac_world *w)
{
    if (!valid_map(w)) return -1;

    size_t half_x = w->axis_x / 2u;
    for (size_t i = 0; i < w->tile_count; ++i) {
        int32_t ty = (int32_t)(i / half_x);
        int32_t tx = 2 * (int32_t)(i % half_x) + (ty & 1);
        w->tiles[i].items &= ~(EDITABLE_ITEMS & ~ENTITY_ITEMS);
        smac_sim_cancel_illegal_terraforms(w, tx, ty);
    }
    for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f)
        if (w->factions[f].active) smac_sim_recalc_faction_bases(w, f);
    return 0;
}

int smac_editor_clear_entities(smac_world *w)
{
    if (!valid_map(w)) return -1;

    w->unit_count = 0;
    w->base_count = 0;
    for (size_t i = 0; i < w->tile_count; ++i) {
        w->tiles[i].items &= ~ENTITY_ITEMS;
        w->tiles[i].owner = -1;
    }
    memset(w->offers, 0, sizeof w->offers);
    w->council = (smac_council_state){0};
    w->victory_type = 0;
    w->victory_faction = 0;
    w->victory_turn = 0;
    w->victory_winners_mask = 0;
    w->game_continued = 0;
    w->corner_market_faction = 0;
    w->corner_market_turn = 0;
    w->council_defied_mask = 0;
    w->council_supreme_leader = 0;
    for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f) {
        if (!w->factions[f].active) continue;
        w->factions[f].eliminated = 0;
        w->factions[f].captured_by = 0;
    }
    smac_sim_repair_active_faction(w);
    smac_sim_sync_active_seat(w);
    return 0;
}

int smac_editor_regenerate_map(smac_world *w, const smac_world_gen_opts *opts,
                               uint64_t seed)
{
    if (!w || !w->rules || !opts) return -1;

    uint8_t human_mask = 0;
    for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f)
        if (w->factions[f].active && w->factions[f].is_human)
            human_mask |= (uint8_t)(1u << f);
    return smac_world_init_generated(w, w->rules, opts, seed, human_mask);
}

int smac_editor_spawn_unit(smac_world *w, uint8_t faction_id, uint16_t proto_id,
                            int32_t x, int32_t y, uint8_t morale, uint32_t *out_unit_id)
{
    if (!valid_map(w) || faction_id >= SMAC_SIM_MAX_FACTIONS ||
        (faction_id && !w->factions[faction_id].active) ||
        proto_id >= w->proto_count || !w->protos[proto_id].active || morale > 6)
        return -1;

    int32_t wx = smac_world_wrap_x(w, x);
    const smac_sim_tile *t = smac_world_tile_at_const(w, wx, y);
    if (!t || !smac_sim_tile_passable_for_triad(w, wx, y, t, w->protos[proto_id].triad))
        return -1;
    if (t->items & SMAC_ITEM_BASE) {
        uint32_t base_id;
        size_t idx;
        if (!faction_id || smac_world_find_base_at(w, wx, y, &base_id) != 0 ||
            smac_sim_find_base_index(w, base_id, &idx) != 0 ||
            w->bases[idx].faction_id != faction_id)
            return -1;
    }
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (u->alive && u->x == wx && u->y == y && u->faction_id != faction_id)
            return -1;
    }

    smac_sim_faction *faction = &w->factions[faction_id];
    uint8_t eliminated = faction->eliminated;
    uint8_t captured_by = faction->captured_by;
    if (faction_id) {
        faction->eliminated = 0;
        faction->captured_by = 0;
    }
    uint32_t uid;
    if (smac_sim_add_unit(w, faction_id, proto_id, wx, y, -1, &uid) != 0) {
        if (faction_id) {
            faction->eliminated = eliminated;
            faction->captured_by = captured_by;
        }
        return -1;
    }
    size_t idx;
    if (smac_sim_find_unit_index(w, uid, &idx) == 0) {
        smac_sim_unit *u = &w->units[idx];
        u->morale = morale;
        smac_sim_reveal_around(w, wx, y, smac_sim_unit_sight_radius(w, u), faction_id);
    }
    smac_sim_update_contacts(w);
    smac_sim_sync_active_seat(w);
    if (out_unit_id) *out_unit_id = uid;
    return 0;
}

int smac_editor_remove_unit(smac_world *w, uint32_t unit_id)
{
    size_t idx;
    if (!w || smac_sim_find_unit_index(w, unit_id, &idx) != 0) return -1;

    uint8_t fac = w->units[idx].faction_id;
    int other_survives = 0;
    for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f) {
        if (f != fac && w->factions[f].active && !w->factions[f].eliminated) {
            other_survives = 1;
            break;
        }
    }

    smac_sim_kill_unit(w, &w->units[idx]);
    if (fac > 0 && fac < SMAC_SIM_MAX_FACTIONS && w->factions[fac].active &&
        w->factions[fac].eliminated) {
        int any_survives = 0;
        if (other_survives) {
            for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f) {
                if (w->factions[f].active && !w->factions[f].eliminated) {
                    any_survives = 1;
                    break;
                }
            }
        }
        if (!any_survives) {
            w->factions[fac].eliminated = 0;
            w->factions[fac].captured_by = 0;
        }
    }
    smac_sim_repair_active_faction(w);
    smac_sim_sync_active_seat(w);
    return 0;
}

int smac_editor_place_base(smac_world *w, uint8_t faction_id, int32_t x, int32_t y,
                            const char *name, uint8_t pop_size, uint32_t *out_base_id)
{
    if (!valid_map(w) || !faction_id || faction_id >= SMAC_SIM_MAX_FACTIONS ||
        !w->factions[faction_id].active || pop_size < 1 || pop_size > 32)
        return -1;

    int32_t wx = smac_world_wrap_x(w, x);
    const smac_sim_tile *t = smac_world_tile_at_const(w, wx, y);
    if (!t || (t->items & SMAC_ITEM_BASE)) return -1;
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (u->alive && u->x == wx && u->y == y && u->faction_id != faction_id)
            return -1;
    }

    uint32_t bid;
    if (smac_sim_add_base(w, faction_id, wx, y, name, pop_size, &bid) != 0) return -1;
    smac_sim_cancel_illegal_terraforms(w, wx, y);
    smac_sim_update_contacts(w);
    smac_sim_sync_active_seat(w);
    if (out_base_id) *out_base_id = bid;
    return 0;
}

int smac_editor_remove_base(smac_world *w, uint32_t base_id)
{
    size_t idx;
    if (!valid_map(w) || smac_sim_find_base_index(w, base_id, &idx) != 0) return -1;

    smac_sim_base *b = &w->bases[idx];
    uint8_t fac = b->faction_id;
    int other_survives = 0;
    for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f) {
        if (f != fac && w->factions[f].active && !w->factions[f].eliminated) {
            other_survives = 1;
            break;
        }
    }

    b->alive = 0;
    smac_sim_tile *t = smac_world_tile_at(w, b->x, b->y);
    if (t) t->items &= ~SMAC_ITEM_BASE;
    for (size_t i = 0; i < w->unit_count; ++i)
        if (w->units[i].home_base_id == (int16_t)idx) w->units[i].home_base_id = -1;

    uint8_t destroyed[(SMAC_SIM_MAX_BASES + 7) / 8] = {0};
    uint8_t fac_lost[SMAC_SIM_MAX_FACTIONS] = {0};
    destroyed[idx / 8] |= (uint8_t)(1u << (idx % 8));
    fac_lost[fac] = 1;
    smac_sim_destroy_base_cleanup(w, 0, 0, -1, fac_lost, destroyed);

    int any_survives = 0;
    if (other_survives) {
        for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f) {
            if (w->factions[f].active && !w->factions[f].eliminated) {
                any_survives = 1;
                break;
            }
        }
    }
    if (!any_survives) {
        w->factions[fac].eliminated = 0;
        w->factions[fac].captured_by = 0;
    }
    smac_sim_repair_active_faction(w);
    smac_sim_sync_active_seat(w);
    return 0;
}

int smac_editor_set_scenario_rules(smac_world *w, const smac_scenario_state *cfg)
{
    if (!w || !cfg || cfg->active > 1u) return -1;
    if (!cfg->active) {
        if (w->victory_type == SMAC_VICTORY_SCENARIO) return -1;
        w->scenario = (smac_scenario_state){0};
        return 0;
    }
    if ((cfg->end_year && cfg->end_year < cfg->start_year) ||
        cfg->objective_victory_count < 0 ||
        cfg->objective_victory_count > SMAC_SCENARIO_OBJ_DISABLED ||
        cfg->objective_instant_count < 0 ||
        cfg->objective_instant_count > SMAC_SCENARIO_OBJ_DISABLED) return -1;
    w->scenario = *cfg;
    return 0;
}

int smac_editor_set_base_objective(smac_world *w, uint32_t base_id, int is_objective)
{
    size_t bi;
    if (!w || smac_sim_find_base_index(w, base_id, &bi) != 0 ||
        !w->bases[bi].alive) return -1;
    if (is_objective)
        w->bases[bi].state_flags |= SMAC_BASE_FLAG_OBJECTIVE;
    else
        w->bases[bi].state_flags &= ~SMAC_BASE_FLAG_OBJECTIVE;
    return 0;
}

int smac_editor_set_base_facility(smac_world *w, uint32_t base_id,
                                  uint16_t facility_id, int present)
{
    size_t idx;
    if (!w || !w->rules || !w->rules->facilities ||
        smac_sim_find_base_index(w, base_id, &idx) != 0 ||
        facility_id >= 128 || facility_id >= w->rules->facility_count ||
        !w->rules->facilities[facility_id].name[0])
        return -1;

    if (present && w->rules->facilities[facility_id].is_project) {
        for (size_t i = 0; i < w->base_count; ++i)
            if (i != idx && w->bases[i].alive &&
                smac_sim_base_has_facility(&w->bases[i], facility_id))
                return -1;
    }

    smac_sim_base *b = &w->bases[idx];
    uint64_t bit = UINT64_C(1) << (facility_id % 64u);
    if (present) b->facilities_mask[facility_id / 64u] |= bit;
    else b->facilities_mask[facility_id / 64u] &= ~bit;

    if (b->prod_is_facility && b->prod_id == facility_id)
        smac_sim_set_default_production(w, b);
    smac_sim_recalc_faction_bases(w, b->faction_id);
    smac_sim_recalc_network_backbone(w);
    return 0;
}

int smac_editor_set_energy(smac_world *w, uint8_t faction_id, int32_t energy_credits)
{
    if (!w || !faction_id || faction_id >= SMAC_SIM_MAX_FACTIONS ||
        !w->factions[faction_id].active || energy_credits < 0)
        return -1;

    w->factions[faction_id].energy_credits = energy_credits;
    return 0;
}

int smac_editor_set_tech(smac_world *w, uint8_t faction_id, int32_t tech_idx, int granted)
{
    if (!w || !w->rules || !faction_id || faction_id >= SMAC_SIM_MAX_FACTIONS ||
        !w->factions[faction_id].active || tech_idx < 0 || tech_idx >= 128 ||
        (size_t)tech_idx >= w->rules->tech_count)
        return -1;

    if (granted) {
        smac_sim_grant_tech(w, faction_id, tech_idx);
    } else {
        smac_sim_faction *f = &w->factions[faction_id];
        uint64_t bit = UINT64_C(1) << (tech_idx % 64);
        if (f->tech_mask[tech_idx / 64] & bit) {
            f->tech_mask[tech_idx / 64] &= ~bit;
            --f->tech_count;
        }
        if (f->research_target == tech_idx) f->research_target = -1;

        uint8_t default_specialist = smac_sim_default_specialist(w, faction_id);
        for (size_t i = 0; i < w->base_count; ++i) {
            smac_sim_base *b = &w->bases[i];
            if (!b->alive || b->faction_id != faction_id) continue;
            for (uint8_t s = 0; s < b->specialist_count; ++s) {
                if (!smac_sim_specialist_legal(w, faction_id, b->specialist_types[s]))
                    b->specialist_types[s] = default_specialist;
            }
            if (!smac_sim_base_can_build(w, b, b->prod_is_facility, b->prod_id))
                smac_sim_set_default_production(w, b);
        }
        smac_sim_recalc_faction_bases(w, faction_id);
    }
    return 0;
}

int smac_editor_set_diplomacy(smac_world *w, uint8_t faction_a, uint8_t faction_b,
                             uint16_t stance_flag)
{
    if (!w || !faction_a || faction_a >= SMAC_SIM_MAX_FACTIONS ||
        !faction_b || faction_b >= SMAC_SIM_MAX_FACTIONS || faction_a == faction_b ||
        !w->factions[faction_a].active || !w->factions[faction_b].active)
        return -1;

    switch (stance_flag) {
    case 0:
    case SMAC_DIPLO_COMMLINK:
    case SMAC_DIPLO_TRUCE:
    case SMAC_DIPLO_TREATY:
    case SMAC_DIPLO_PACT:
    case SMAC_DIPLO_VENDETTA:
        break;
    default:
        return -1;
    }

    const uint8_t from[] = {faction_a, faction_b};
    const uint8_t to[] = {faction_b, faction_a};
    for (size_t i = 0; i < 2; ++i) {
        smac_sim_faction *f = &w->factions[from[i]];
        uint8_t other = to[i];
        if (!stance_flag) {
            f->diplo_flags[other] = 0;
            f->truce_turns[other] = 0;
            f->loan_turns[other] = 0;
            f->loan_payment[other] = 0;
            f->attitude[other] = 0;
        } else {
            f->diplo_flags[other] &= (uint16_t)~(SMAC_DIPLO_TRUCE | SMAC_DIPLO_TREATY |
                                                SMAC_DIPLO_PACT | SMAC_DIPLO_VENDETTA);
            f->diplo_flags[other] |= SMAC_DIPLO_COMMLINK | stance_flag;
            f->truce_turns[other] = stance_flag == SMAC_DIPLO_TRUCE ? 10 : 0;
            if (stance_flag != SMAC_DIPLO_PACT)
                f->diplo_flags[other] &= (uint16_t)~SMAC_DIPLO_SURRENDERED;
        }
    }
    smac_sim_recalc_commerce_group(w, faction_a);
    smac_sim_recalc_commerce_group(w, faction_b);
    return 0;
}

int smac_editor_set_turn_year(smac_world *w, uint32_t turn, uint32_t year)
{
    if (!w || (w->victory_type != SMAC_VICTORY_NONE && turn < w->victory_turn) ||
        (w->corner_market_faction && turn >= w->corner_market_turn))
        return -1;

    w->turn = turn;
    w->year = year;
    return 0;
}

int smac_editor_set_game_rules(smac_world *w, uint32_t game_rules)
{
    if (!w || (game_rules & ~(uint32_t)SMAC_RULE_VALID_MASK)) return -1;

    w->game_rules = game_rules;
    if (!(game_rules & SMAC_RULE_VICTORY_DIPLOMATIC)) {
        w->council_supreme_leader = 0;
        w->council_defied_mask = 0;
    }
    return 0;
}

int smac_editor_set_difficulty(smac_world *w, uint8_t faction_id, uint8_t difficulty)
{
    if (!w || difficulty >= SMAC_RULES_DIFF_LEVELS || faction_id >= SMAC_SIM_MAX_FACTIONS ||
        (faction_id && !w->factions[faction_id].active))
        return -1;

    for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f) {
        if (!w->factions[f].active || (faction_id && faction_id != f)) continue;
        w->factions[f].difficulty = difficulty;
        smac_sim_recalc_faction_bases(w, f);
    }
    return 0;
}

int smac_editor_set_active_faction(smac_world *w, uint8_t faction_id)
{
    if (!w || !faction_id || faction_id >= SMAC_SIM_MAX_FACTIONS ||
        !w->factions[faction_id].active || w->factions[faction_id].eliminated)
        return -1;

    w->active_faction = faction_id;
    smac_sim_sync_active_seat(w);
    return 0;
}

int smac_editor_eliminate_faction(smac_world *w, uint8_t faction_id, uint8_t captor_faction)
{
    if (!w || !faction_id || faction_id >= SMAC_SIM_MAX_FACTIONS ||
        !w->factions[faction_id].active || w->factions[faction_id].eliminated ||
        (captor_faction && (captor_faction == faction_id ||
                            captor_faction >= SMAC_SIM_MAX_FACTIONS ||
                            !w->factions[captor_faction].active ||
                            w->factions[captor_faction].eliminated)))
        return -1;

    int other_survives = 0;
    for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f) {
        if (f != faction_id && w->factions[f].active && !w->factions[f].eliminated) {
            other_survives = 1;
            break;
        }
    }
    if (!other_survives) return -1;

    for (size_t i = 0; i < w->unit_count; ++i)
        if (w->units[i].alive && w->units[i].faction_id == faction_id)
            smac_sim_kill_unit(w, &w->units[i]);

    uint8_t destroyed[(SMAC_SIM_MAX_BASES + 7) / 8] = {0};
    uint8_t fac_lost[SMAC_SIM_MAX_FACTIONS] = {0};
    for (size_t i = 0; i < w->base_count; ++i) {
        smac_sim_base *b = &w->bases[i];
        if (!b->alive || b->faction_id != faction_id) continue;
        b->alive = 0;
        smac_sim_tile *t = smac_world_tile_at(w, b->x, b->y);
        if (t) t->items &= ~SMAC_ITEM_BASE;
        destroyed[i / 8] |= (uint8_t)(1u << (i % 8));
        fac_lost[faction_id] = 1;
    }
    if (fac_lost[faction_id]) {
        for (size_t i = 0; i < w->unit_count; ++i) {
            int16_t home = w->units[i].home_base_id;
            if (home >= 0 && (size_t)home < w->base_count &&
                (destroyed[home / 8] & (1u << (home % 8))))
                w->units[i].home_base_id = -1;
        }
        smac_sim_destroy_base_cleanup(w, 0, 0, -1, fac_lost, destroyed);
    }

    for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f)
        if (f != faction_id && w->factions[f].captured_by == faction_id)
            w->factions[f].captured_by = 0;

    if (w->corner_market_faction == faction_id) {
        w->corner_market_faction = 0;
        w->corner_market_turn = 0;
    }
    w->council_defied_mask &= (uint8_t)~(1u << faction_id);
    if (w->council_supreme_leader == faction_id || !w->council_defied_mask) {
        w->council_supreme_leader = 0;
        w->council_defied_mask = 0;
    }
    if (w->council.governor_faction == faction_id) w->council.governor_faction = 0;

    smac_sim_prune_council_faction(w, faction_id);
    smac_sim_prune_stale_offers(w);
    w->factions[faction_id].eliminated = 1;
    w->factions[faction_id].captured_by = captor_faction;
    (void)smac_world_check_victory(w);
    smac_sim_repair_active_faction(w);
    return 0;
}

static int valid_identity_name(const char *name)
{
    if (!name) return 1;
    if (!name[0] || name[0] == ' ') return 0;
    for (size_t i = 0; name[i]; ++i) {
        unsigned char c = (unsigned char)name[i];
        if (i >= SMAC_RULES_MAX_NAME - 1u || c < 0x20 || c == 0x7f ||
            c == ',' || c == '#' || c == ';' ||
            (c == ' ' && !name[i + 1])) return 0;
    }
    return 1;
}

int smac_editor_edit_faction_identity(smac_world *w, uint8_t faction_id,
                                      const char *formal_name, const char *leader_name)
{
    if (!w || !faction_id || faction_id >= SMAC_SIM_MAX_FACTIONS ||
        !w->factions[faction_id].active || !valid_identity_name(formal_name) ||
        !valid_identity_name(leader_name))
        return -1;

    smac_sim_faction *f = &w->factions[faction_id];
    char formal[SMAC_RULES_MAX_NAME] = {0}, leader[SMAC_RULES_MAX_NAME] = {0};
    if (formal_name) memcpy(formal, formal_name, strlen(formal_name));
    if (leader_name) memcpy(leader, leader_name, strlen(leader_name));
    smac_faction *custom = w->custom_factions[faction_id];
    if (formal_name) {
        memcpy(f->formal_name, formal, sizeof formal);
        if (custom) memcpy(custom->formal_name, formal, sizeof formal);
    }
    if (leader_name) {
        memcpy(f->leader_name, leader, sizeof leader);
        if (custom) memcpy(custom->leader_name, leader, sizeof leader);
    }
    return 0;
}

int smac_editor_set_faction_rules(smac_world *w, uint8_t faction_id, const smac_faction *fac)
{
    if (!w || !w->rules || !faction_id || faction_id >= SMAC_SIM_MAX_FACTIONS ||
        !w->factions[faction_id].active || !fac || smac_faction_validate(w->rules, fac))
        return -1;

    char *probe = NULL;
    size_t probe_len = 0;
    if (smac_faction_serialize(fac, &probe, &probe_len) ||
        !probe_len || probe_len > SMAC_TXT_MAX_FILE_BYTES) {
        free(probe);
        return -1;
    }
    free(probe);

    if (w->victory_type == SMAC_VICTORY_PROGENITOR && w->victory_faction == faction_id) {
        size_t m = 0;
        while (m < fac->mod_count && !smac_txt_ieq(fac->mods[m].kind, "ALIEN")) ++m;
        if (m == fac->mod_count) return -1;
    }

    smac_faction *copy = calloc(1, sizeof *copy);
    if (!copy || smac_faction_clone(fac, copy)) {
        free(copy);
        return -1;
    }
    smac_faction_free(w->custom_factions[faction_id]);
    free(w->custom_factions[faction_id]);
    w->custom_factions[faction_id] = copy;

    smac_sim_faction *f = &w->factions[faction_id];
    snprintf(f->file_stem, sizeof f->file_stem, "%s", copy->file_stem);
    snprintf(f->formal_name, sizeof f->formal_name, "%s", copy->formal_name);
    snprintf(f->leader_name, sizeof f->leader_name, "%s", copy->leader_name);

    uint8_t cap = (uint8_t)smac_sim_alloc_cap(w, faction_id);
    uint8_t *slots[3] = {&f->alloc_labs, &f->alloc_econ, &f->alloc_psych};
    int32_t excess = 0;
    for (size_t i = 0; i < 3; ++i) {
        if (*slots[i] > cap) {
            excess += *slots[i] - cap;
            *slots[i] = cap;
        }
    }
    for (size_t i = 0; i < 3 && excess > 0; ++i) {
        int32_t room = (int32_t)cap - *slots[i];
        int32_t add = excess < room ? excess : room;
        *slots[i] = (uint8_t)(*slots[i] + add);
        excess -= add;
    }

    for (size_t i = 0; i < w->unit_count; ++i) {
        smac_sim_unit *u = &w->units[i];
        if (!u->alive || u->faction_id != faction_id) continue;
        int32_t moves = smac_sim_unit_max_moves_thirds(w, u);
        u->max_moves_thirds = moves < 0 ? 0 : moves > INT16_MAX ? INT16_MAX : (int16_t)moves;
        if (u->moves_thirds > u->max_moves_thirds) u->moves_thirds = u->max_moves_thirds;
        if (u->air_turns_out) {
            int32_t max_range = smac_sim_air_max_range(w, u);
            if (u->proto_id >= w->proto_count || w->protos[u->proto_id].triad != 2 || max_range <= 0)
                u->air_turns_out = 0;
            else if (u->air_turns_out >= (uint8_t)max_range)
                u->air_turns_out = (uint8_t)(max_range - 1);
        }
        if (u->transport_id) {
            size_t ti;
            if (smac_sim_find_unit_index(w, u->transport_id, &ti) ||
                !smac_sim_transport_can_carry(w, &w->units[ti], u) ||
                smac_sim_transport_load_count(w, u->transport_id) >
                    smac_sim_transport_capacity(w, &w->units[ti]))
                u->transport_id = 0;
        }
        if (u->order >= SMAC_ORDER_TERRAFORM_BASE &&
            !smac_sim_terraform_tile_legal(w, u, (uint8_t)(u->order - SMAC_ORDER_TERRAFORM_BASE))) {
            u->order = SMAC_ORDER_NONE;
            u->terraform_turns = 0;
        }
    }

    uint8_t default_spec = smac_sim_default_specialist(w, faction_id);
    for (size_t i = 0; i < w->base_count; ++i) {
        smac_sim_base *b = &w->bases[i];
        if (!b->alive || b->faction_id != faction_id) continue;
        for (size_t s = 0; s < b->specialist_count; ++s) {
            if (!smac_sim_specialist_legal(w, faction_id, b->specialist_types[s]))
                b->specialist_types[s] = default_spec;
        }
        if (!smac_sim_base_can_build(w, b, b->prod_is_facility, b->prod_id))
            smac_sim_set_default_production(w, b);
    }
    for (size_t i = 0; i < w->base_count; ++i)
        if (w->bases[i].alive) smac_sim_recalc_base(w, i);
    return 0;
}
