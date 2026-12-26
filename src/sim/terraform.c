/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "sim/internal.h"

#include <ctype.h>

#define PRODUCTIVE_ITEMS (SMAC_ITEM_FARM | SMAC_ITEM_ENRICHER | SMAC_ITEM_MINE | \
                          SMAC_ITEM_SOLAR | SMAC_ITEM_CONDENSER | SMAC_ITEM_MIRROR)
#define FUNGUS_CLEARS (PRODUCTIVE_ITEMS | SMAC_ITEM_FOREST | SMAC_ITEM_BOREHOLE)

static int id_equal(const char *a, const char *b)
{
    while (*a && *b && tolower((unsigned char)*a) == tolower((unsigned char)*b)) {
        ++a;
        ++b;
    }
    return *a == *b;
}

static int faction_has_rule_tech(const smac_world *w, uint8_t fac, size_t rule_idx)
{
    const smac_rules *rules = w->rules;
    if (!rules || !rules->rules || rule_idx >= rules->rule_count) return 1;
    const char *id = rules->rules[rule_idx].raw[0];
    if (!*id || id_equal(id, "None")) return 1;
    if (id_equal(id, "Disable") || !rules->techs) return 0;
    for (size_t t = 0; t < rules->tech_count; ++t) {
        if (id_equal(id, rules->techs[t].id))
            return smac_sim_faction_has_tech(w, fac, (int16_t)t);
    }
    return 0;
}

static int has_weather_paradigm_early(const smac_world *w, uint8_t fac, uint8_t slot)
{
    return (slot == 12 || slot == 14 || slot == 16 || slot == 17) &&
           smac_sim_faction_has_project(w, fac, "Weather Paradigm");
}

static int tile_is_sea(const smac_sim_tile *t)
{
    return t->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX;
}

static int unit_on_tile(const smac_world *w, const smac_sim_unit *u, int32_t x, int32_t y)
{
    return u->alive && u->y == y && smac_world_wrap_x(w, u->x) == x;
}

static int tile_has_enemy(const smac_world *w, int32_t x, int32_t y, uint8_t fac)
{
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (u->faction_id != fac && unit_on_tile(w, u, x, y)) return 1;
    }
    return 0;
}

static int find_sea_destination(const smac_world *w, int32_t x, int32_t y, uint8_t fac,
                                int32_t *out_x, int32_t *out_y)
{
    x = smac_world_wrap_x(w, x);
    for (smac_dir dir = SMAC_DIR_N; dir < SMAC_DIR_COUNT; ++dir) {
        int32_t nx, ny;
        if (smac_world_step(w, x, y, dir, &nx, &ny) || (nx == x && ny == y))
            continue;
        const smac_sim_tile *nt = smac_world_tile_at_const(w, nx, ny);
        if (!nt || !tile_is_sea(nt) || (nt->items & SMAC_ITEM_BASE) ||
            tile_has_enemy(w, nx, ny, fac))
            continue;
        *out_x = nx;
        *out_y = ny;
        return 1;
    }
    return 0;
}

static int borehole_neighbors_legal(const smac_world *w, int32_t x, int32_t y,
                                    uint8_t altitude)
{
    for (smac_dir dir = SMAC_DIR_N; dir < SMAC_DIR_COUNT; ++dir) {
        int32_t nx, ny;
        if (smac_world_step(w, x, y, dir, &nx, &ny)) continue;
        const smac_sim_tile *nt = smac_world_tile_at_const(w, nx, ny);
        if (nt && ((nt->items & SMAC_ITEM_BOREHOLE) ||
                   (!tile_is_sea(nt) && nt->altitude_level < altitude)))
            return 0;
    }
    return 1;
}

static int fungus_allows_order(const smac_world *w, const smac_sim_unit *u,
                               const smac_sim_tile *t, uint8_t slot, int sea)
{
    if (slot == 10) return (t->items & SMAC_ITEM_FUNGUS) != 0;
    if (slot == 11)
        return !(t->items & (SMAC_ITEM_FUNGUS | SMAC_ITEM_MONOLITH | SMAC_ITEM_BOREHOLE));
    if (!(t->items & SMAC_ITEM_FUNGUS) || slot == 16 || slot == 17) return 1;
    return (slot == 5 && !sea && faction_has_rule_tech(w, u->faction_id, 51)) ||
           faction_has_rule_tech(w, u->faction_id, 49);
}

static int slot_is_legal(const smac_world *w, const smac_sim_unit *u,
                         const smac_sim_tile *t, uint8_t slot, int sea)
{
    uint32_t items = t->items;
    int sea_improvement_legal = !sea || t->altitude_level == SMAC_MAP_SEA_LEVEL_MAX ||
                                (smac_sim_faction_is_aquatic(w, u->faction_id) &&
                                 faction_has_rule_tech(w, u->faction_id, 57));
    switch (slot) {
    case 0:
        return !(items & (SMAC_ITEM_FARM | SMAC_ITEM_BOREHOLE)) &&
               (sea ? sea_improvement_legal : t->rockiness < 2);
    case 1:
        return !sea && (items & SMAC_ITEM_FARM) && !(items & SMAC_ITEM_ENRICHER);
    case 2:
        return !(items & (SMAC_ITEM_MINE | SMAC_ITEM_BOREHOLE)) && sea_improvement_legal;
    case 3:
        return !(items & (SMAC_ITEM_SOLAR | SMAC_ITEM_BOREHOLE)) && sea_improvement_legal;
    case 4:
        return !sea && !(items & (SMAC_ITEM_FOREST | SMAC_ITEM_BOREHOLE));
    case 5:
        return !sea && !(items & SMAC_ITEM_ROAD);
    case 6:
        return !sea && (items & SMAC_ITEM_ROAD) && !(items & SMAC_ITEM_MAGTUBE);
    case 7:
        return !sea && !(items & (SMAC_ITEM_BUNKER | SMAC_ITEM_BOREHOLE));
    case 8:
        return !sea && !(items & (SMAC_ITEM_AIRBASE | SMAC_ITEM_BOREHOLE));
    case 9:
        return !sea && !(items & SMAC_ITEM_SENSOR);
    case 10:
    case 11:
        return 1;
    case 12:
        return !sea && !(items & (SMAC_ITEM_CONDENSER | SMAC_ITEM_BOREHOLE));
    case 13:
        return !sea && !(items & (SMAC_ITEM_MIRROR | SMAC_ITEM_BOREHOLE));
    case 14:
        return !sea && !(items & SMAC_ITEM_BOREHOLE) &&
               borehole_neighbors_legal(w, u->x, u->y, t->altitude_level);
    case 15:
        return !sea && !(items & (SMAC_ITEM_RIVER | SMAC_ITEM_RIVER_SRC | SMAC_ITEM_BOREHOLE));
    case 16: {
        int32_t nx, ny;
        return t->altitude_level < 7 &&
               (t->altitude_level != SMAC_MAP_SEA_LEVEL_MAX ||
                find_sea_destination(w, u->x, u->y, u->faction_id, &nx, &ny));
    }
    case 17:
        return t->altitude_level > (sea ? 0 : SMAC_MAP_SEA_LEVEL_MAX + 1);
    case 18:
        return !sea && t->rockiness > 0;
    default:
        return 0;
    }
}

int smac_sim_terraform_tile_legal(const smac_world *w, const smac_sim_unit *u, uint8_t terrain_idx)
{
    if (!w || !u || !u->alive || u->transport_id || u->faction_id == 0 || u->faction_id >= SMAC_SIM_MAX_FACTIONS ||
        !w->protos || u->proto_id >= w->proto_count || terrain_idx >= 19 ||
        !w->rules || !w->rules->terrain || terrain_idx >= w->rules->terrain_count)
        return 0;
    const smac_sim_proto *p = &w->protos[u->proto_id];
    if (!p->active || p->plan != 9) return 0;

    const smac_sim_tile *t = smac_world_tile_at_const(w, u->x, u->y);
    if (!t || (t->items & SMAC_ITEM_BASE) ||
        tile_has_enemy(w, smac_world_wrap_x(w, u->x), u->y, u->faction_id))
        return 0;
    int sea = tile_is_sea(t);
    if (p->triad != (sea ? 1 : 0)) return 0;

    const smac_terrain_order *ord = &w->rules->terrain[terrain_idx];
    int32_t preq = sea ? ord->sea_preq_idx : ord->preq_idx;
    if (preq == SMAC_PREQ_DISABLE) return 0;
    if (preq != SMAC_PREQ_NONE && !smac_sim_faction_has_tech(w, u->faction_id, (int16_t)preq) &&
        !has_weather_paradigm_early(w, u->faction_id, terrain_idx))
        return 0;
    if ((t->items & SMAC_ITEM_MONOLITH) && terrain_idx != 5 && terrain_idx != 6)
        return 0;

    return fungus_allows_order(w, u, t, terrain_idx, sea) &&
           slot_is_legal(w, u, t, terrain_idx, sea);
}

static uint16_t work_needed(const smac_world *w, const smac_sim_tile *t, uint8_t terrain_idx)
{
    int32_t turns = w->rules->terrain[terrain_idx].turns;
    int64_t base = turns > 0 ? turns : 1;
    if (!tile_is_sea(t) && t->rockiness >= 2 && terrain_idx != 18)
        base += terrain_idx == 5 ? 1 : 2;
    int64_t work = base * 2;
    return work > UINT16_MAX ? UINT16_MAX : (uint16_t)work;
}

static int32_t former_rate(const smac_world *w, const smac_sim_unit *u, uint8_t terrain_idx)
{
    uint32_t abil = smac_sim_unit_abilities(w, u);
    int32_t rate = 2;
    if (terrain_idx != 10 && smac_sim_faction_has_project(w, u->faction_id, "Weather Paradigm"))
        rate = 3;
    if (abil & SMAC_ABIL_SUPER_FORMER) rate *= 2;
    if (terrain_idx == 10 && (abil & SMAC_ABIL_FUNGICIDE_TANKS)) rate *= 2;
    return rate;
}

static int in_terraform_group(const smac_world *w, const smac_sim_unit *u,
                              uint8_t fac, int32_t x, int32_t y, uint8_t order)
{
    return u->faction_id == fac && u->order == order && unit_on_tile(w, u, x, y);
}

static int faction_has_terraform_discount(const smac_world *w, uint8_t fac)
{
    const smac_faction *f = smac_sim_faction_rules(w, fac);
    if (!f) return 0;
    for (size_t m = 0; m < f->mod_count && m < SMAC_RULES_MAX_MODS; ++m) {
        const smac_faction_mod *mod = &f->mods[m];
        if (id_equal(mod->kind, "TERRAFORM")) return 1;
    }
    return 0;
}

static int32_t elevation_cost(const smac_world *w, const smac_sim_unit *u, uint8_t slot)
{
    if (slot != 16 && slot != 17) return 0;

    int32_t x = smac_world_wrap_x(w, u->x);
    uint8_t order = (uint8_t)(SMAC_ORDER_TERRAFORM_BASE + slot);
    for (size_t i = 0; i < w->unit_count; ++i)
        if (in_terraform_group(w, &w->units[i], u->faction_id, x, u->y, order))
            return 0;

    int32_t dist = 16;
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        if (!b->alive || b->faction_id != u->faction_id) continue;
        int32_t base_dist = smac_sim_distance(w, u->x, u->y, b->x, b->y);
        if (base_dist < dist) dist = base_dist;
    }
    if (dist < 1) dist = 1;

    const smac_sim_tile *t = smac_world_tile_at_const(w, u->x, u->y);
    int32_t elev = (int32_t)t->altitude_level - SMAC_MAP_SEA_LEVEL_MAX;
    int32_t step = slot == 16 ? elev + 1 : elev;
    int32_t h = (step < 0 ? -step : step) + 1;
    int32_t cost = (dist + 2) * h * 4;
    if (faction_has_terraform_discount(w, u->faction_id)) {
        cost = (cost + 1) / 2;
        if (cost < 1) cost = 1;
    }
    return cost;
}

static int can_start_terraform(const smac_world *w, const smac_sim_unit *u, uint8_t terrain_idx)
{
    return !u->transport_id && u->faction_id == w->active_faction && u->moves_thirds > 0 &&
           smac_sim_terraform_tile_legal(w, u, terrain_idx) &&
           w->factions[u->faction_id].energy_credits >= elevation_cost(w, u, terrain_idx);
}

int smac_world_can_terraform(const smac_world *w, uint32_t unit_id, uint8_t terrain_idx)
{
    size_t i;
    return w && !smac_sim_find_unit_index(w, unit_id, &i) &&
           can_start_terraform(w, &w->units[i], terrain_idx);
}

int32_t smac_world_terraform_turns(const smac_world *w, uint32_t unit_id, uint8_t terrain_idx)
{
    size_t i;
    if (!w || smac_sim_find_unit_index(w, unit_id, &i)) return -1;
    const smac_sim_unit *u = &w->units[i];
    if (!smac_sim_terraform_tile_legal(w, u, terrain_idx)) return -1;
    int32_t work = work_needed(w, smac_world_tile_at_const(w, u->x, u->y), terrain_idx);
    int32_t rate = former_rate(w, u, terrain_idx);
    return (work + rate - 1) / rate;
}

int32_t smac_world_terraform_cost(const smac_world *w, uint32_t unit_id, uint8_t terrain_idx)
{
    size_t i;
    if (!w || smac_sim_find_unit_index(w, unit_id, &i) ||
        !smac_sim_terraform_tile_legal(w, &w->units[i], terrain_idx))
        return -1;
    return elevation_cost(w, &w->units[i], terrain_idx);
}

int smac_world_start_terraform(smac_world *w, uint32_t unit_id, uint8_t terrain_idx)
{
    size_t i;
    if (!w || smac_sim_find_unit_index(w, unit_id, &i)) return -1;
    smac_sim_unit *u = &w->units[i];
    if (!can_start_terraform(w, u, terrain_idx)) return -1;
    int32_t cost = elevation_cost(w, u, terrain_idx);
    w->factions[u->faction_id].energy_credits -= cost;

    int32_t x = smac_world_wrap_x(w, u->x);
    uint8_t order = (uint8_t)(SMAC_ORDER_TERRAFORM_BASE + terrain_idx);
    uint16_t work = work_needed(w, smac_world_tile_at_const(w, x, u->y), terrain_idx);
    for (size_t k = 0; k < w->unit_count; ++k) {
        const smac_sim_unit *other = &w->units[k];
        if (in_terraform_group(w, other, u->faction_id, x, u->y, order) &&
            other->terraform_turns > 0 && other->terraform_turns < work)
            work = other->terraform_turns;
    }
    u->order = order;
    u->terraform_turns = work;
    u->moves_thirds = 0;
    return 0;
}

int smac_sim_is_convoy_order(uint8_t order)
{
    return order >= SMAC_ORDER_CONVOY_NUTRIENTS && order <= SMAC_ORDER_CONVOY_ENERGY;
}

static int base_tile_worked(const smac_world *w, const smac_sim_tile *tile)
{
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        if (!b->alive) continue;
        for (uint8_t slot = 0; slot < SMAC_SIM_BASE_RADIUS_TILES; ++slot) {
            if (!(b->worked_mask & (1u << slot))) continue;
            int32_t dx, dy;
            smac_sim_base_radius_offset(slot, &dx, &dy);
            if (tile == smac_world_tile_at_const(w, b->x + dx, b->y + dy)) return 1;
        }
    }
    return 0;
}

int smac_sim_convoy_tile_legal(const smac_world *w, const smac_sim_unit *u, uint8_t order,
                               int32_t *out_amount)
{
    if (!w || !u || !smac_sim_is_convoy_order(order) || !u->alive || u->transport_id ||
        u->faction_id == 0 || u->faction_id >= SMAC_SIM_MAX_FACTIONS ||
        !w->protos || u->proto_id >= w->proto_count || w->protos[u->proto_id].plan != 10 ||
        u->home_base_id < 0 || (size_t)u->home_base_id >= w->base_count)
        return 0;
    const smac_sim_base *home = &w->bases[u->home_base_id];
    if (!home->alive || home->faction_id != u->faction_id) return 0;

    const smac_sim_tile *t = smac_world_tile_at_const(w, u->x, u->y);
    if (!t || (t->items & SMAC_ITEM_BASE) || base_tile_worked(w, t)) return 0;

    int32_t x = smac_world_wrap_x(w, u->x);
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *v = &w->units[i];
        if (v == u || !unit_on_tile(w, v, x, u->y)) continue;
        if (smac_sim_is_convoy_order(v->order) ||
            (v->faction_id != u->faction_id && !smac_sim_is_pact(w, u->faction_id, v->faction_id)))
            return 0;
    }

    smac_tile_yield y;
    if (smac_world_tile_yield(w, u->x, u->y, u->faction_id, &y) != 0) return 0;
    int32_t amt = y.energy;
    if (order == SMAC_ORDER_CONVOY_NUTRIENTS) amt = y.nutrients;
    if (order == SMAC_ORDER_CONVOY_MINERALS) amt = y.minerals;
    if (amt <= 0) return 0;
    if (out_amount) *out_amount = amt;
    return 1;
}

int smac_world_can_convoy(const smac_world *w, uint32_t unit_id, smac_unit_order order,
                          int32_t *out_amount)
{
    size_t i;
    if (!w || order < SMAC_ORDER_CONVOY_NUTRIENTS || order > SMAC_ORDER_CONVOY_ENERGY ||
        smac_sim_find_unit_index(w, unit_id, &i)) return 0;
    const smac_sim_unit *u = &w->units[i];
    return u->faction_id == w->active_faction &&
           smac_sim_convoy_tile_legal(w, u, (uint8_t)order, out_amount);
}

int smac_world_set_unit_order(smac_world *w, uint32_t unit_id, smac_unit_order order)
{
    size_t i;
    int convoy = order >= SMAC_ORDER_CONVOY_NUTRIENTS && order <= SMAC_ORDER_CONVOY_ENERGY;
    if (!w || smac_sim_find_unit_index(w, unit_id, &i) ||
        (!convoy && order != SMAC_ORDER_NONE && order != SMAC_ORDER_HOLD && order != SMAC_ORDER_SENTRY))
        return -1;
    smac_sim_unit *u = &w->units[i];
    if (u->faction_id != w->active_faction) return -1;
    if (convoy && !smac_sim_convoy_tile_legal(w, u, (uint8_t)order, NULL)) return -1;
    int was_convoying = smac_sim_is_convoy_order(u->order);
    u->order = (uint8_t)order;
    u->terraform_turns = 0;
    if (convoy) u->moves_thirds = 0;
    if ((convoy || was_convoying) && u->home_base_id >= 0 &&
        (size_t)u->home_base_id < w->base_count && w->bases[u->home_base_id].alive)
        smac_sim_recalc_base(w, (size_t)u->home_base_id);
    return 0;
}

static void clear_terraform_order(smac_sim_unit *u)
{
    u->order = SMAC_ORDER_NONE;
    u->terraform_turns = 0;
}

static void relocate_sea_units(smac_world *w, int32_t x, int32_t y, uint8_t fac)
{
    int32_t nx, ny;
    if (!find_sea_destination(w, x, y, fac, &nx, &ny)) return;
    for (size_t i = 0; i < w->unit_count; ++i) {
        smac_sim_unit *u = &w->units[i];
        if (!unit_on_tile(w, u, x, y) || u->proto_id >= w->proto_count ||
            w->protos[u->proto_id].triad != 1)
            continue;
        u->x = (int16_t)nx;
        u->y = (int16_t)ny;
        clear_terraform_order(u);
        smac_sim_reveal_around(w, nx, ny, smac_sim_unit_sight_radius(w, u), u->faction_id);
    }
    smac_sim_refresh_unit_tile_flag(w, x, y);
    smac_sim_refresh_unit_tile_flag(w, nx, ny);
}

static void increase_rainfall(smac_sim_tile *t)
{
    if (!t || tile_is_sea(t)) return;
    unsigned rainfall = t->rainfall_raw + 0x40u;
    t->rainfall_raw = rainfall > 0xFFu ? 0xFFu : (uint8_t)rainfall;
}

static void condense_rainfall(smac_world *w, int32_t x, int32_t y, smac_sim_tile *t)
{
    smac_sim_tile *affected[SMAC_DIR_COUNT + 1] = {t};
    size_t count = 1;
    increase_rainfall(t);
    for (smac_dir dir = SMAC_DIR_N; dir < SMAC_DIR_COUNT; ++dir) {
        int32_t nx, ny;
        if (smac_world_step(w, x, y, dir, &nx, &ny)) continue;
        smac_sim_tile *nt = smac_world_tile_at(w, nx, ny);
        if (!nt || tile_is_sea(nt)) continue;
        size_t i = 0;
        while (i < count && affected[i] != nt) ++i;
        if (i < count) continue;
        affected[count++] = nt;
        increase_rainfall(nt);
    }
}

static void apply_terraform_effect(smac_world *w, uint8_t fac, int32_t x, int32_t y, uint8_t slot)
{
    static const struct {
        uint32_t clear;
        uint32_t set;
    } changes[19] = {
        [0] = {SMAC_ITEM_FOREST | SMAC_ITEM_BOREHOLE, SMAC_ITEM_FARM},
        [1] = {SMAC_ITEM_FOREST | SMAC_ITEM_BOREHOLE, SMAC_ITEM_ENRICHER},
        [2] = {SMAC_ITEM_FOREST | SMAC_ITEM_BOREHOLE | SMAC_ITEM_SOLAR | SMAC_ITEM_MIRROR,
               SMAC_ITEM_MINE},
        [3] = {SMAC_ITEM_FOREST | SMAC_ITEM_BOREHOLE | SMAC_ITEM_MINE | SMAC_ITEM_MIRROR,
               SMAC_ITEM_SOLAR},
        [4] = {PRODUCTIVE_ITEMS | SMAC_ITEM_BOREHOLE, SMAC_ITEM_FOREST},
        [5] = {0, SMAC_ITEM_ROAD},
        [6] = {0, SMAC_ITEM_ROAD | SMAC_ITEM_MAGTUBE},
        [7] = {0, SMAC_ITEM_BUNKER},
        [8] = {0, SMAC_ITEM_AIRBASE},
        [9] = {0, SMAC_ITEM_SENSOR},
        [10] = {SMAC_ITEM_FUNGUS, 0},
        [11] = {FUNGUS_CLEARS, SMAC_ITEM_FUNGUS},
        [12] = {SMAC_ITEM_FOREST | SMAC_ITEM_BOREHOLE, SMAC_ITEM_CONDENSER},
        [13] = {SMAC_ITEM_FOREST | SMAC_ITEM_BOREHOLE | SMAC_ITEM_MINE | SMAC_ITEM_SOLAR,
                SMAC_ITEM_MIRROR},
        [14] = {PRODUCTIVE_ITEMS | SMAC_ITEM_FOREST | SMAC_ITEM_BUNKER | SMAC_ITEM_AIRBASE,
                SMAC_ITEM_BOREHOLE},
        [15] = {0, SMAC_ITEM_RIVER | SMAC_ITEM_RIVER_SRC},
    };
    smac_sim_tile *t = smac_world_tile_at(w, x, y);
    int had_forest = (t->items & SMAC_ITEM_FOREST) != 0;
    t->items = (t->items & ~changes[slot].clear) | changes[slot].set;
    switch (slot) {
    case 9:
        if (t->owner < 0) t->owner = (int8_t)fac;
        if (t->owner > 0 && t->owner < SMAC_SIM_MAX_FACTIONS &&
            w->factions[t->owner].active)
            smac_sim_reveal_around(w, x, y, 2, (uint8_t)t->owner);
        break;
    case 12:
        condense_rainfall(w, x, y, t);
        break;
    case 16:
        if (t->altitude_level == SMAC_MAP_SEA_LEVEL_MAX) {
            relocate_sea_units(w, x, y, fac);
            t->items &= ~(PRODUCTIVE_ITEMS | SMAC_ITEM_BOREHOLE);
        }
        if (t->altitude_level < 7) ++t->altitude_level;
        break;
    case 17:
        --t->altitude_level;
        break;
    case 18:
        --t->rockiness;
        break;
    }
    if (had_forest && !(t->items & (SMAC_ITEM_FOREST | SMAC_ITEM_FUNGUS)) &&
        !tile_is_sea(t)) {
        int32_t harvest = smac_sim_rule_i32(w->rules, 46, 0, 5);
        smac_sim_base *nearest = NULL;
        int32_t nearest_dist = 3;
        for (size_t i = 0; harvest > 0 && i < w->base_count; ++i) {
            smac_sim_base *b = &w->bases[i];
            if (!b->alive || b->faction_id != fac) continue;
            int32_t dist = smac_sim_distance(w, x, y, b->x, b->y);
            if (dist < nearest_dist) {
                nearest = b;
                nearest_dist = dist;
            }
        }
        if (nearest) {
            int64_t minerals = (int64_t)nearest->minerals_stored + harvest;
            nearest->minerals_stored = minerals > INT32_MAX ? INT32_MAX : (int32_t)minerals;
        }
    }
    smac_sim_cancel_illegal_terraforms(w, x, y);
    smac_sim_recalc_bases_near_tile(w, x, y);
}

void smac_sim_cancel_illegal_terraforms(smac_world *w, int32_t x, int32_t y)
{
    for (size_t i = 0; i < w->unit_count; ++i) {
        smac_sim_unit *u = &w->units[i];
        if (!u->alive || u->order < SMAC_ORDER_TERRAFORM_BASE ||
            smac_sim_distance(w, u->x, u->y, x, y) > 1)
            continue;
        uint8_t slot = (uint8_t)(u->order - SMAC_ORDER_TERRAFORM_BASE);
        if (!smac_sim_terraform_tile_legal(w, u, slot)) clear_terraform_order(u);
    }
}

static int earlier_group_member(const smac_world *w, size_t lead, int32_t x)
{
    const smac_sim_unit *u = &w->units[lead];
    for (size_t k = 0; k < lead; ++k) {
        if (in_terraform_group(w, &w->units[k], u->faction_id, x, u->y, u->order))
            return 1;
    }
    return 0;
}

static void advance_terraform_group(smac_world *w, size_t lead, int32_t x)
{
    const smac_sim_unit *u = &w->units[lead];
    int32_t y = u->y;
    uint8_t fac = u->faction_id;
    uint8_t order = u->order;
    uint8_t slot = (uint8_t)(order - SMAC_ORDER_TERRAFORM_BASE);
    int legal = smac_sim_terraform_tile_legal(w, u, slot);
    uint32_t rate = 0;
    uint16_t rem = u->terraform_turns;
    if (legal) {
        for (size_t k = lead; k < w->unit_count; ++k) {
            const smac_sim_unit *member = &w->units[k];
            if (!in_terraform_group(w, member, fac, x, y, order)) continue;
            if (member->terraform_turns < rem) rem = member->terraform_turns;
            if (member->proto_id < w->proto_count)
                rate += (uint32_t)former_rate(w, member, slot);
        }
    }

    uint16_t next = legal && rem > rate ? (uint16_t)(rem - rate) : 0;
    for (size_t k = lead; k < w->unit_count; ++k) {
        smac_sim_unit *member = &w->units[k];
        if (!in_terraform_group(w, member, fac, x, y, order)) continue;
        if (legal) {
            member->moves_thirds = 0;
            member->state_flags |= SMAC_UNIT_FLAG_MOVED;
        }
        if (next)
            member->terraform_turns = next;
        else
            clear_terraform_order(member);
    }
    if (legal && !next) apply_terraform_effect(w, fac, x, y, slot);
}

void smac_sim_advance_terraforming(smac_world *w, uint8_t faction_id)
{
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (!u->alive || u->faction_id != faction_id || u->order < SMAC_ORDER_TERRAFORM_BASE)
            continue;
        int32_t x = smac_world_wrap_x(w, u->x);
        if (!earlier_group_member(w, i, x)) advance_terraform_group(w, i, x);
    }
}

size_t smac_sim_pick_native_eco_proto(smac_world *w, uint8_t triad)
{
    if (!w->proto_count) return w->proto_count;
    uint16_t choices[SMAC_SIM_MAX_PROTOS];
    size_t count = 0;
    for (size_t i = 0; i < w->proto_count && count < SMAC_SIM_MAX_PROTOS; ++i) {
        const smac_sim_proto *p = &w->protos[i];
        if (p->active && p->triad == triad && p->is_psi_weapon && p->speed > 0)
            choices[count++] = (uint16_t)i;
    }
    if (!count) return w->proto_count;
    size_t pick = w->ruleset_is_expansion && count > 1
        ? smac_rng_below(&w->rng, (uint32_t)count) : 0;
    return choices[pick];
}

static void base_slot_coords(const smac_world *w, const smac_sim_base *b, uint8_t slot,
                             int32_t *x, int32_t *y)
{
    smac_sim_base_radius_offset(slot, x, y);
    *x = smac_world_wrap_x(w, b->x + *x);
    *y += b->y;
}

void smac_sim_check_base_ecology(smac_world *w, size_t base_idx)
{
    if (!w || base_idx >= w->base_count) return;
    const smac_sim_base *b = &w->bases[base_idx];
    if (!b->alive || b->eco_damage <= 0) return;
    if (smac_rng_next(&w->rng) % 1000u >= (uint64_t)b->eco_damage * 5u) return;

    const smac_sim_tile *bt = smac_world_tile_at_const(w, b->x, b->y);
    int allow_sea = (bt && tile_is_sea(bt)) || w->ruleset_is_expansion;
    uint8_t slots[SMAC_SIM_BASE_RADIUS_TILES - 1];
    size_t count = 0;
    for (uint8_t slot = 1; slot < SMAC_SIM_BASE_RADIUS_TILES; ++slot) {
        int32_t x, y;
        base_slot_coords(w, b, slot, &x, &y);
        const smac_sim_tile *t = smac_world_tile_at_const(w, x, y);
        if (t && (allow_sea || !tile_is_sea(t)) &&
            !(t->items & (SMAC_ITEM_BASE | SMAC_ITEM_MONOLITH | SMAC_ITEM_FUNGUS)))
            slots[count++] = slot;
    }
    if (!count) return;

    uint8_t pick = slots[smac_rng_next(&w->rng) % count];
    int32_t x, y;
    base_slot_coords(w, b, pick, &x, &y);
    smac_sim_tile *t = smac_world_tile_at(w, x, y);
    t->items = (t->items & ~FUNGUS_CLEARS) | SMAC_ITEM_FUNGUS;
    smac_sim_cancel_illegal_terraforms(w, x, y);
    smac_sim_recalc_bases_near_tile(w, x, y);

    if (tile_has_enemy(w, x, y, 0)) return;
    uint8_t triad = tile_is_sea(t) ? 1 : 0;
    size_t worm_proto = smac_sim_pick_native_eco_proto(w, triad);
    if (worm_proto < w->proto_count)
        smac_sim_add_unit(w, 0, (uint16_t)worm_proto, x, y, -1, NULL);
}
