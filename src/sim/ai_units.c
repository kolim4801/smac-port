/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "sim/internal.h"

#include <limits.h>
#include <stddef.h>
#include <stdint.h>

static int is_war_enemy(const smac_world *w, uint8_t fac, uint8_t other)
{
    return other == 0 || (other != fac &&
                          (smac_world_diplo_flags(w, fac, other) & SMAC_DIPLO_VENDETTA));
}

static int ascii_lower(unsigned char c)
{
    return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c;
}

static int ci_contains(const char *hay, const char *needle)
{
    do {
        const char *h = hay, *n = needle;
        while (*h && *n && ascii_lower((unsigned char)*h) == ascii_lower((unsigned char)*n)) {
            ++h;
            ++n;
        }
        if (!*n) return 1;
    } while (*hay++);
    return 0;
}

static const smac_sim_unit *ai_movable_unit(const smac_world *w, uint32_t id)
{
    size_t i;
    if (smac_sim_find_unit_index(w, id, &i)) return NULL;
    const smac_sim_unit *u = &w->units[i];
    return u->alive && !u->transport_id && u->moves_thirds > 0 &&
           u->proto_id < w->proto_count ? u : NULL;
}

static int non_pact_foreign(const smac_world *w, uint8_t fac, uint8_t other)
{
    return fac != other && !smac_sim_is_pact(w, fac, other);
}

static const smac_sim_base *ai_base_at(const smac_world *w, int32_t x, int32_t y)
{
    uint32_t id;
    size_t i;
    return !smac_world_find_base_at(w, x, y, &id) &&
           !smac_sim_find_base_index(w, id, &i) ? &w->bases[i] : NULL;
}

static int tile_blocked_non_attack(const smac_world *w, int32_t x, int32_t y,
                                   uint8_t fac, const smac_sim_proto *p)
{
    x = smac_world_wrap_x(w, x);
    const smac_sim_tile *t = smac_world_tile_at_const(w, x, y);
    if (!t || !smac_sim_tile_passable_for_triad(w, x, y, t, p->triad)) return 1;
    const smac_sim_base *b = ai_base_at(w, x, y);
    if (b && non_pact_foreign(w, fac, b->faction_id)) return 1;
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (u->alive && u->x == x && u->y == y && non_pact_foreign(w, fac, u->faction_id))
            return 1;
    }
    return 0;
}

static int step_toward(smac_world *w, uint32_t unit_id, int32_t tx, int32_t ty,
                       int32_t px, int32_t py, smac_ai_turn_stats *stats)
{
    const smac_sim_unit *u = ai_movable_unit(w, unit_id);
    if (!u) return 0;
    int32_t cur_dist = smac_sim_distance(w, u->x, u->y, tx, ty);
    int64_t best = INT64_MAX;
    smac_dir best_dir = SMAC_DIR_COUNT, reverse = SMAC_DIR_COUNT;
    for (smac_dir dir = SMAC_DIR_N; dir < SMAC_DIR_COUNT; ++dir) {
        int32_t x, y;
        if (smac_world_step(w, u->x, u->y, dir, &x, &y) ||
            (x == u->x && y == u->y)) continue;
        int32_t dist = smac_sim_distance(w, x, y, tx, ty);
        if (dist > cur_dist || tile_blocked_non_attack(w, x, y, u->faction_id,
                                                       &w->protos[u->proto_id])) continue;
        if (x == px && y == py) {
            reverse = dir;
            continue;
        }
        uint32_t items = smac_world_tile_at_const(w, x, y)->items;
        int64_t score = (int64_t)dist * 16 + ((items & SMAC_ITEM_FUNGUS) ? 4 : 0) -
                        ((items & SMAC_ITEM_MAGTUBE) ? 4 : (items & SMAC_ITEM_ROAD) ? 2 : 0);
        if (score < best) {
            best = score;
            best_dir = dir;
        }
    }
    if (best_dir == SMAC_DIR_COUNT) best_dir = reverse;
    if (best_dir == SMAC_DIR_COUNT || smac_world_move_unit(w, unit_id, best_dir, NULL)) return 0;
    ++stats->units_moved;
    return 1;
}

static int ai_colony_score_coastal_bonus(const smac_world *w, int32_t x, int32_t y)
{
    for (smac_dir d = SMAC_DIR_N; d < SMAC_DIR_COUNT; ++d) {
        int32_t sx, sy;
        if (!smac_world_step(w, x, y, d, &sx, &sy) && (sx != x || sy != y)) {
            const smac_sim_tile *st = smac_world_tile_at_const(w, sx, sy);
            if (st && st->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX) return 2;
        }
    }
    return 0;
}

static int64_t colony_score(const smac_world *w, const smac_sim_unit *u, int32_t x, int32_t y)
{
    const smac_sim_tile *t = smac_world_tile_at_const(w, x, y);
    const smac_sim_proto *p = &w->protos[u->proto_id];
    if (!t || (t->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX) != p->triad ||
        tile_blocked_non_attack(w, x, y, u->faction_id, p)) return INT64_MIN;
    int32_t nearest = INT32_MAX;
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        if (!b->alive) continue;
        int32_t dist = smac_sim_distance(w, x, y, b->x, b->y);
        if (dist <= 1) return INT64_MIN;
        if (dist < nearest) nearest = dist;
    }
    smac_tile_yield yield;
    if (smac_world_tile_yield(w, x, y, u->faction_id, &yield)) return INT64_MIN;
    return (int64_t)yield.nutrients * 4 + (int64_t)yield.minerals * 3 +
           (int64_t)yield.energy * 2 + ((t->items & SMAC_ITEM_NUTRIENT_RES) ? 2 : 0) +
           ((t->items & SMAC_ITEM_MINERAL_RES) ? 2 : 0) +
           ((t->items & SMAC_ITEM_ENERGY_RES) ? 2 : 0) + ((t->items & SMAC_ITEM_RIVER) ? 2 : 0) +
           (p->triad == 1 && t->altitude_level == SMAC_MAP_SEA_LEVEL_MAX ? 3 : 0) +
           (w->smart_ai && nearest >= 3 && nearest <= 6 ? 4 : nearest >= 3 ? 2 : 0) -
           2 * smac_sim_distance(w, u->x, u->y, x, y) +
           (w->smart_ai && p->triad == 0 ? ai_colony_score_coastal_bonus(w, x, y) : 0);
}


static inline void automate_colony(smac_world *w, uint32_t unit_id, smac_ai_turn_stats *stats)
{
    const smac_sim_unit *u = ai_movable_unit(w, unit_id);
    if (!u) return;
    int64_t best = INT64_MIN, here = colony_score(w, u, u->x, u->y);
    int32_t tx = u->x, ty = u->y, px = -1, py = -1;
    for (int dy = -4; dy <= 4; ++dy) {
        for (int dx = -4; dx <= 4; ++dx) {
            int32_t x = smac_world_wrap_x(w, u->x + dx), y = u->y + dy;
            int64_t score = colony_score(w, u, x, y);
            if (score > best) {
                best = score;
                tx = x;
                ty = y;
            }
        }
    }
    if (best == INT64_MIN) return;
    if (here != INT64_MIN && here >= best - 2) {
        tx = u->x;
        ty = u->y;
    }
    for (int moves = 0; moves <= 8 && (u = ai_movable_unit(w, unit_id)); ++moves) {
        int32_t x = u->x, y = u->y;
        if (x == tx && y == ty) {
            if (!smac_world_found_base(w, unit_id, NULL, NULL)) ++stats->bases_founded;
            return;
        }
        if (moves == 8 || !step_toward(w, unit_id, tx, ty, px, py, stats)) return;
        px = x;
        py = y;
    }
}

static int terraform_site_value(const smac_world *w, uint8_t fac, int32_t x, int32_t y)
{
    int value = 0;
    const smac_sim_tile *t = smac_world_tile_at_const(w, x, y);
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        if (!b->alive || b->faction_id != fac) continue;
        int32_t dist = smac_sim_distance(w, x, y, b->x, b->y);
        if (dist > 2) continue;
        if (dist == 1) value = 1;
        for (uint8_t slot = 1; slot < SMAC_SIM_BASE_RADIUS_TILES; ++slot) {
            int32_t dx, dy;
            if ((b->worked_mask & (UINT32_C(1) << slot)) &&
                !smac_sim_base_radius_offset(slot, &dx, &dy) &&
                smac_world_wrap_x(w, b->x + dx) == x && b->y + dy == y) {
                value = 2;
                goto found;
            }
        }
    }
found:
    if (w->smart_ai && value > 0 && t && (t->items & SMAC_ITEM_BASE_RADIUS) &&
        (t->items & (SMAC_ITEM_NUTRIENT_RES | SMAC_ITEM_MINERAL_RES | SMAC_ITEM_ENERGY_RES)))
        ++value;
    return value;
}

enum { NEED_NUTRIENTS = 1, NEED_MINERALS = 2, TERRAFORM_DEFICIT_BONUS = 4 };

static int terraform_base_needs(const smac_world *w, uint8_t fac, int32_t x, int32_t y)
{
    int needs = 0;
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        if (!b->alive || b->faction_id != fac || smac_sim_distance(w, x, y, b->x, b->y) > 2)
            continue;
        int deficit = (b->nutrients_net < 0 ? NEED_NUTRIENTS : 0) |
                      (b->minerals_net <= 2 ? NEED_MINERALS : 0);
        if (!(deficit & ~needs)) continue;
        for (uint8_t slot = 1; slot < SMAC_SIM_BASE_RADIUS_TILES; ++slot) {
            int32_t dx, dy;
            if (!smac_sim_base_radius_offset(slot, &dx, &dy) &&
                smac_world_wrap_x(w, b->x + dx) == x && b->y + dy == y) {
                needs |= deficit;
                break;
            }
        }
        if (needs == (NEED_NUTRIENTS | NEED_MINERALS)) break;
    }
    return needs;
}

static int pick_tile_terraform(const smac_world *w, const smac_sim_unit *u,
                               int32_t x, int32_t y, int *score)
{
    const smac_sim_tile *t = smac_world_tile_at_const(w, x, y);
    smac_tile_yield yield;
    if (!t || !w->rules || !w->rules->terrain ||
        smac_world_tile_yield(w, x, y, u->faction_id, &yield)) return -1;

    uint32_t items = t->items;
    int sea = t->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX;
    int total_y = yield.nutrients + yield.minerals + yield.energy;
    int needs = w->smart_ai ? terraform_base_needs(w, u->faction_id, x, y) : 0;
    const struct { const char *land, *sea; int wanted, resource; } priorities[] = {
        {"road", "road", !(items & SMAC_ITEM_ROAD) && terraform_site_value(w, u->faction_id, x, y), 0},
        {"remove fungus", "remove fungus", (items & SMAC_ITEM_FUNGUS) &&
         smac_world_faction_social(w, u->faction_id, SMAC_SOCIO_PLANET) < 2, 0},
        {"borehole", "kelp", w->smart_ai && !sea && !(items & SMAC_ITEM_BOREHOLE) &&
         t->rockiness == 0, NEED_MINERALS},
        {"condenser", "kelp", w->smart_ai && !sea && !(items & SMAC_ITEM_CONDENSER) &&
         !(items & SMAC_ITEM_FOREST) && yield.nutrients < 2, NEED_NUTRIENTS},
        {"farm", "kelp", !(items & SMAC_ITEM_FARM) && yield.nutrients < 2, NEED_NUTRIENTS},
        {"mine", "platform", !(items & SMAC_ITEM_MINE) &&
         (t->rockiness >= 2 || (items & SMAC_ITEM_MINERAL_RES) || (needs & NEED_MINERALS)),
         NEED_MINERALS},
        {"solar", "tidal", !(items & SMAC_ITEM_SOLAR), 0},
        {"forest", "forest", !(items & SMAC_ITEM_FOREST), 0},
        {"sensor", "sensor", !(items & SMAC_ITEM_SENSOR), 0}
    };
    smac_sim_unit candidate = *u;
    candidate.x = (int16_t)x;
    candidate.y = (int16_t)y;
    int fallback = -1;
    for (size_t j = 0; j < sizeof priorities / sizeof priorities[0]; ++j) {
        if (!priorities[j].wanted) continue;
        if (w->smart_ai && total_y >= 5 && j != 0 && j != 8) continue;
        for (size_t i = 0; i < w->rules->terrain_count && i <= UINT8_MAX; ++i) {
            const smac_terrain_order *order = &w->rules->terrain[i];
            if (!ci_contains(sea ? order->sea_name : order->name,
                             sea ? priorities[j].sea : priorities[j].land)) continue;
            uint8_t idx = (uint8_t)i;
            if (x == u->x && y == u->y) {
                if (!smac_world_can_terraform(w, u->id, idx) ||
                    smac_world_terraform_cost(w, u->id, idx) >
                    w->factions[u->faction_id].energy_credits / 2) continue;
            } else {
                /* These improvement orders have zero energy cost. */
                if (!smac_sim_terraform_tile_legal(w, &candidate, idx)) continue;
            }
            if (!needs) return idx;
            if (needs & priorities[j].resource) {
                if (score) *score += TERRAFORM_DEFICIT_BONUS;
                return idx;
            }
            if (fallback < 0) fallback = idx;
            break;
        }
    }
    return fallback;
}

static inline void automate_former(smac_world *w, uint32_t unit_id, smac_ai_turn_stats *stats)
{
    const smac_sim_unit *u = ai_movable_unit(w, unit_id);
    if (!u || u->order >= SMAC_ORDER_TERRAFORM_BASE) return;
    int best = INT_MIN;
    int32_t tx = u->x, ty = u->y, px = -1, py = -1;
    for (int dy = -6; dy <= 6; ++dy) {
        for (int dx = -6; dx <= 6; ++dx) {
            int32_t x = smac_world_wrap_x(w, u->x + dx), y = u->y + dy;
            int32_t dist = smac_sim_distance(w, u->x, u->y, x, y);
            if (dist > 3 || x > INT16_MAX || y > INT16_MAX ||
                tile_blocked_non_attack(w, x, y, u->faction_id, &w->protos[u->proto_id])) continue;
            int busy = 0;
            for (size_t i = 0; i < w->unit_count; ++i) {
                const smac_sim_unit *v = &w->units[i];
                if (v != u && v->alive && v->faction_id == u->faction_id &&
                    v->x == x && v->y == y && v->order >= SMAC_ORDER_TERRAFORM_BASE) busy = 1;
            }
            const smac_sim_tile *t = smac_world_tile_at_const(w, x, y);
            int score = (w->smart_ai ? 6 : 4) * terraform_site_value(w, u->faction_id, x, y) +
                        ((t->items & SMAC_ITEM_BASE_RADIUS) ? 4 : 0) - dist;
            if (busy || score + (w->smart_ai ? TERRAFORM_DEFICIT_BONUS : 0) <= best) continue;
            if (pick_tile_terraform(w, u, x, y, &score) >= 0 && score > best) {
                best = score;
                tx = x;
                ty = y;
            }
        }
    }
    if (best == INT_MIN) return;
    for (int moves = 0; moves <= 6 && (u = ai_movable_unit(w, unit_id)); ++moves) {
        int32_t x = u->x, y = u->y;
        if (x == tx && y == ty) {
            int idx = pick_tile_terraform(w, u, x, y, NULL);
            if (idx >= 0 && !smac_world_start_terraform(w, unit_id, (uint8_t)idx))
                ++stats->terraforms_started;
            return;
        }
        if (moves == 6 || !step_toward(w, unit_id, tx, ty, px, py, stats)) return;
        px = x;
        py = y;
    }
}

static int probe_hostile(const smac_world *w, uint8_t fac, uint8_t other)
{
    return other && non_pact_foreign(w, fac, other) &&
           (is_war_enemy(w, fac, other) || smac_world_faction_attitude(w, fac, other) < -15);
}

static int probe_adjacent(smac_world *w, const smac_sim_unit *u, smac_ai_turn_stats *stats)
{
    static const uint8_t missions[] = {
        SMAC_PROBE_INFILTRATE, SMAC_PROBE_STEAL_TECH, SMAC_PROBE_MIND_CONTROL,
        SMAC_PROBE_SUBVERT_UNIT, SMAC_PROBE_DRAIN_ENERGY, SMAC_PROBE_SABOTAGE, SMAC_PROBE_INCITE_RIOTS
    };
    for (smac_dir dir = SMAC_DIR_N; dir < SMAC_DIR_COUNT; ++dir) {
        int32_t x, y;
        if (smac_world_step(w, u->x, u->y, dir, &x, &y)) continue;
        const smac_sim_base *b = ai_base_at(w, x, y);
        int hostile = 0, need_infil = 0;
        if (b && non_pact_foreign(w, u->faction_id, b->faction_id)) {
            hostile = probe_hostile(w, u->faction_id, b->faction_id);
            need_infil = !(smac_world_diplo_flags(w, u->faction_id, b->faction_id) &
                           SMAC_DIPLO_INFILTRATED);
        }
        for (size_t i = 0; !b && !hostile && i < w->unit_count; ++i) {
            const smac_sim_unit *v = &w->units[i];
            hostile = v->alive && !v->transport_id && v->x == x && v->y == y &&
                      probe_hostile(w, u->faction_id, v->faction_id);
        }
        if (!hostile && !need_infil) continue;
        for (size_t i = 0; i < sizeof missions / sizeof missions[0]; ++i) {
            if (!hostile && missions[i] != SMAC_PROBE_INFILTRATE) continue;
            smac_probe_order order = {
                .mission = missions[i], .target_x = x, .target_y = y,
                .target_tech = -1, .target_facility = -1
            };
            if (!smac_world_can_probe(w, u->id, &order)) continue;
            int reserve = order.mission == SMAC_PROBE_MIND_CONTROL ? 100 :
                          order.mission == SMAC_PROBE_SUBVERT_UNIT ? 80 : 0;
            if (reserve && (int64_t)smac_world_probe_cost(w, u->id, &order) + reserve >
                w->factions[u->faction_id].energy_credits) continue;
            if (!smac_world_probe_action(w, u->id, &order, NULL)) {
                ++stats->probe_ops;
                return 1;
            }
        }
    }
    return 0;
}

static int ai_knows_base(const smac_world *w, uint8_t fac, const smac_sim_base *b)
{
    return smac_world_tile_visible(w, b->x, b->y, fac) ||
           smac_world_has_infiltration(w, fac, b->faction_id);
}

static inline void automate_probe(smac_world *w, uint32_t unit_id, smac_ai_turn_stats *stats)
{
    int32_t px = -1, py = -1;
    for (int moves = 0; moves <= 4; ++moves) {
        const smac_sim_unit *u = ai_movable_unit(w, unit_id);
        if (!u || probe_adjacent(w, u, stats) || moves == 4) return;
        const smac_sim_base *target = NULL;
        int32_t best = INT32_MAX;
        for (size_t i = 0; i < w->base_count; ++i) {
            const smac_sim_base *b = &w->bases[i];
            uint8_t fac = u->faction_id, other = b->faction_id;
            if (!b->alive || !other || !non_pact_foreign(w, fac, other) ||
                !ai_knows_base(w, fac, b) ||
                (!probe_hostile(w, fac, other) &&
                 (smac_world_diplo_flags(w, fac, other) & SMAC_DIPLO_INFILTRATED))) continue;
            int32_t dist = smac_sim_distance(w, u->x, u->y, b->x, b->y);
            if (dist < best) {
                best = dist;
                target = b;
            }
        }
        int32_t x = u->x, y = u->y;
        if (!target || !step_toward(w, unit_id, target->x, target->y, px, py, stats)) return;
        px = x;
        py = y;
    }
}

static int transport_land(smac_world *w, const smac_sim_unit *u, smac_ai_turn_stats *stats)
{
    if (!smac_world_unload_transport(w, u->id)) return 1;
    int landed = 0;
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *v = &w->units[i];
        if (!v->alive || v->transport_id != u->id || v->proto_id >= w->proto_count ||
            w->protos[v->proto_id].triad != 0) continue;
        for (smac_dir dir = SMAC_DIR_N; dir < SMAC_DIR_COUNT; ++dir) {
            int32_t x, y;
            if (smac_world_step(w, u->x, u->y, dir, &x, &y)) continue;
            const smac_sim_tile *t = smac_world_tile_at_const(w, x, y);
            if (!t || t->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX ||
                tile_blocked_non_attack(w, x, y, u->faction_id, &w->protos[v->proto_id])) continue;
            if (!smac_world_move_unit(w, v->id, dir, NULL)) {
                ++stats->units_moved;
                landed = 1;
                break;
            }
        }
    }
    return landed;
}

static inline void automate_transport(smac_world *w, uint32_t unit_id, smac_ai_turn_stats *stats)
{
    const smac_sim_unit *u = ai_movable_unit(w, unit_id);
    if (!u) return;
    const smac_sim_proto *p = &w->protos[u->proto_id];
    int32_t best = INT32_MAX, tx = u->x, ty = u->y;
    if (smac_sim_transport_load_count(w, unit_id)) {
        if (transport_land(w, u, stats)) return;
        for (int32_t y = 0; (uint32_t)y < w->axis_y; ++y) {
            for (int32_t x = y & 1; (uint32_t)x < w->axis_x; x += 2) {
                const smac_sim_tile *t = smac_world_tile_at_const(w, x, y);
                if (!t || t->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX ||
                    !smac_world_tile_visible(w, x, y, u->faction_id)) continue;
                const smac_sim_base *b = ai_base_at(w, x, y);
                if (b && !is_war_enemy(w, u->faction_id, b->faction_id)) continue;
                for (smac_dir dir = SMAC_DIR_N; dir < SMAC_DIR_COUNT; ++dir) {
                    int32_t nx, ny;
                    if (smac_world_step(w, x, y, dir, &nx, &ny)) continue;
                    int32_t dist = smac_sim_distance(w, u->x, u->y, nx, ny);
                    if (dist > 0 && dist < best &&
                        !tile_blocked_non_attack(w, nx, ny, u->faction_id, p)) {
                        best = dist;
                        tx = nx;
                        ty = ny;
                    }
                }
            }
        }
    } else {
        for (size_t i = 0; i < w->base_count; ++i) {
            const smac_sim_base *b = &w->bases[i];
            if (!b->alive || b->faction_id != u->faction_id ||
                tile_blocked_non_attack(w, b->x, b->y, u->faction_id, p)) continue;
            int32_t dist = smac_sim_distance(w, u->x, u->y, b->x, b->y);
            if (dist >= best) continue;
            for (size_t j = 0; j < w->unit_count; ++j) {
                const smac_sim_unit *v = &w->units[j];
                if (v->alive && !v->transport_id && v->faction_id == u->faction_id &&
                    v->x == b->x && v->y == b->y && v->proto_id < w->proto_count &&
                    w->protos[v->proto_id].triad == 0) {
                    best = dist;
                    tx = b->x;
                    ty = b->y;
                    break;
                }
            }
        }
    }
    if (best != INT32_MAX) step_toward(w, unit_id, tx, ty, -1, -1, stats);
    u = ai_movable_unit(w, unit_id);
    if (u && smac_sim_transport_load_count(w, unit_id)) transport_land(w, u, stats);
}

typedef struct ai_destination {
    int32_t x, y, distance;
} ai_destination;

static int native_can_enter(const smac_world *w, int32_t x, int32_t y,
                            const smac_sim_tile *t, uint8_t triad)
{
    if (!t) return 0;
    if (triad == 2) return 1;
    if (triad == 1)
        return t->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX ||
               ((t->items & SMAC_ITEM_BASE) &&
                smac_sim_tile_passable_for_triad(w, x, y, t, 1));
    return t->altitude_level > SMAC_MAP_SEA_LEVEL_MAX;
}

static void ai_consider_destination(const smac_world *w, const smac_sim_unit *u,
                                    int32_t x, int32_t y, ai_destination *best)
{
    int32_t distance = smac_sim_distance(w, u->x, u->y, x, y);
    const smac_sim_tile *t = smac_world_tile_at_const(w, x, y);
    if (distance < best->distance && t &&
        smac_sim_tile_passable_for_triad(w, x, y, t, w->protos[u->proto_id].triad))
        *best = (ai_destination){x, y, distance};
}

static ai_destination ai_enemy_destination(const smac_world *w, const smac_sim_unit *u,
                                           int32_t limit)
{
    ai_destination best = {0, 0, limit};
    uint8_t fac = u->faction_id;
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        if (b->alive &&
            (fac ? is_war_enemy(w, fac, b->faction_id) && ai_knows_base(w, fac, b) :
             b->faction_id > 0 && native_can_enter(w, b->x, b->y,
                                                  smac_world_tile_at_const(w, b->x, b->y),
                                                  w->protos[u->proto_id].triad)))
            ai_consider_destination(w, u, b->x, b->y, &best);
    }
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *v = &w->units[i];
        if (v->alive && !v->transport_id &&
            (fac ? is_war_enemy(w, fac, v->faction_id) &&
                   smac_world_tile_in_sight(w, v->x, v->y, fac) :
             v->faction_id > 0 && !ai_base_at(w, v->x, v->y) &&
             native_can_enter(w, v->x, v->y, smac_world_tile_at_const(w, v->x, v->y),
                              w->protos[u->proto_id].triad)))
            ai_consider_destination(w, u, v->x, v->y, &best);
    }
    return best;
}

static ai_destination ai_refuge(const smac_world *w, const smac_sim_unit *u, int air)
{
    ai_destination best = {0, 0, INT32_MAX};
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        if (b->alive && b->faction_id == u->faction_id)
            ai_consider_destination(w, u, b->x, b->y, &best);
    }
    if (air) {
        for (int32_t y = 0; (uint32_t)y < w->axis_y; ++y) {
            for (int32_t x = y & 1; (uint32_t)x < w->axis_x; x += 2) {
                const smac_sim_tile *t = smac_world_tile_at_const(w, x, y);
                if (t && (t->items & SMAC_ITEM_AIRBASE) &&
                    smac_sim_distance(w, u->x, u->y, x, y) < best.distance &&
                    !tile_blocked_non_attack(w, x, y, u->faction_id, &w->protos[u->proto_id]))
                    ai_consider_destination(w, u, x, y, &best);
            }
        }
    }
    return best;
}

static int ai_bombard(const smac_world *w, const smac_sim_unit *u,
                      uint8_t other, int32_t x, int32_t y)
{
    int32_t distance = smac_sim_distance(w, u->x, u->y, x, y);
    return distance >= 1 && distance <= 2 && is_war_enemy(w, u->faction_id, other) &&
           smac_world_can_bombard(w, u->id, x, y);
}

static int ai_try_bombard(smac_world *w, const smac_sim_unit *u)
{
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *v = &w->units[i];
        if (v->alive && !v->transport_id &&
            smac_world_tile_in_sight(w, v->x, v->y, u->faction_id) &&
            ai_bombard(w, u, v->faction_id, v->x, v->y))
            return !smac_world_bombard(w, u->id, v->x, v->y, NULL);
    }
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        if (b->alive && ai_knows_base(w, u->faction_id, b) &&
            ai_bombard(w, u, b->faction_id, b->x, b->y))
            return !smac_world_bombard(w, u->id, b->x, b->y, NULL);
    }
    return 0;
}

static smac_dir ai_attack_direction(const smac_world *w, const smac_sim_unit *u)
{
    uint8_t fac = u->faction_id;
    const smac_faction *f = smac_sim_faction_rules(w, fac);
    int threshold = 100 - (f ? f->ai[0] : 0) * 15 - w->factions[fac].difficulty * 3;
    if (w->smart_ai && u->hp * 3 < u->max_hp * 2) threshold += 35;
    if (threshold < 70) threshold = 70;
    if (threshold > 120) threshold = 120;

    smac_dir best = SMAC_DIR_COUNT;
    uint64_t best_attack = 0, best_defense = 1;
    for (smac_dir dir = SMAC_DIR_N; dir < SMAC_DIR_COUNT; ++dir) {
        int32_t x, y;
        if (smac_world_step(w, u->x, u->y, dir, &x, &y) ||
            (x == u->x && y == u->y)) continue;
        size_t defender = smac_sim_strongest_enemy(w, x, y, fac, u, 0);
        const smac_sim_base *b = ai_base_at(w, x, y);
        smac_combat_result odds;
        if (defender == w->unit_count) {
            if (b && is_war_enemy(w, fac, b->faction_id) &&
                smac_sim_strongest_enemy(w, x, y, fac, NULL, 0) == w->unit_count &&
                smac_world_combat_odds(w, u->id, x, y, 0, &odds) == -1)
                return dir;
        } else if (is_war_enemy(w, fac, w->units[defender].faction_id) &&
                   !smac_world_combat_odds(w, u->id, x, y, 0, &odds) &&
                   (uint64_t)odds.attacker_strength * 100 >=
                       (uint64_t)odds.defender_strength * (unsigned)threshold &&
                   (best == SMAC_DIR_COUNT ||
                    odds.attacker_strength * best_defense > odds.defender_strength * best_attack)) {
            best = dir;
            best_attack = odds.attacker_strength;
            best_defense = odds.defender_strength;
        }
    }
    return best;
}

static void automate_combat(smac_world *w, uint32_t unit_id, smac_ai_turn_stats *stats)
{
    int32_t px = -1, py = -1;
    for (int step = 0; step < 12; ++step) {
        const smac_sim_unit *u = ai_movable_unit(w, unit_id);
        if (!u) break;
        const smac_sim_proto *p = &w->protos[u->proto_id];
        uint8_t fac = u->faction_id;
        int32_t ox = u->x, oy = u->y;
        if (p->triad == 2) {
            int32_t mr = smac_sim_air_max_range(w, u);
            if (mr > 0 && (int32_t)u->air_turns_out + 1 >= mr) {
                ai_destination refuge = ai_refuge(w, u, 1);
                if (refuge.distance == 0 || refuge.distance == INT32_MAX ||
                    !step_toward(w, unit_id, refuge.x, refuge.y, px, py, stats))
                    break;
                const smac_sim_unit *after = ai_movable_unit(w, unit_id);
                if (!after || after->air_turns_out == 0 ||
                    (after->x == refuge.x && after->y == refuge.y))
                    break;
                px = ox;
                py = oy;
                continue;
            }
        }

        const smac_sim_base *b = ai_base_at(w, ox, oy);
        if (b && b->faction_id == fac && p->triad == 0 && (p->offense > 0 || p->is_psi_weapon)) {
            size_t count = 0;
            for (size_t i = 0; i < w->unit_count; ++i) {
                const smac_sim_unit *v = &w->units[i];
                if (!v->alive || v->transport_id || v->faction_id != fac ||
                    v->x != ox || v->y != oy || v->proto_id >= w->proto_count) continue;
                const smac_sim_proto *vp = &w->protos[v->proto_id];
                if (vp->triad == 0 && (vp->offense > 0 || vp->is_psi_weapon)) ++count;
            }
            if (count == 1) {
                smac_world_set_unit_order(w, unit_id, SMAC_ORDER_HOLD);
                break;
            }
        }
        if (ai_try_bombard(w, u)) {
            ++stats->combats;
            break;
        }

        smac_dir dir = ai_attack_direction(w, u);
        if (dir != SMAC_DIR_COUNT) {
            smac_combat_result cr = {0};
            size_t ui;
            if (smac_world_attack_unit(w, unit_id, dir, 0, &cr)) break;
            if (cr.happened) ++stats->combats;
            if (!cr.happened || cr.base_captured ||
                (!smac_sim_find_unit_index(w, unit_id, &ui) &&
                 (w->units[ui].x != ox || w->units[ui].y != oy)))
                ++stats->units_moved;
            px = ox;
            py = oy;
            continue;
        }

        ai_destination best = {0, 0, INT32_MAX};
        if (((!w->smart_ai && u->hp * 2 < u->max_hp) ||
             (w->smart_ai && u->hp * 3 < u->max_hp * 2)) &&
            !smac_sim_proto_is_ogre(w, u->proto_id) &&
            (!b || b->faction_id != fac)) {
            best = ai_refuge(w, u, 0);
        } else {
            int at_war = 0;
            for (uint8_t other = 1; other < SMAC_SIM_MAX_FACTIONS; ++other)
                if (is_war_enemy(w, fac, other)) at_war = 1;
            if (at_war) {
                best = ai_enemy_destination(w, u, INT32_MAX);
            }
            if (best.distance == INT32_MAX) {
                for (int32_t dy = -4; dy <= 4; ++dy) {
                    for (int32_t dx = -4; dx <= 4; ++dx) {
                        int32_t x = smac_world_wrap_x(w, ox + dx), y = oy + dy;
                        int32_t distance = smac_sim_distance(w, ox, oy, x, y);
                        if (!distance || distance > 4 || distance >= best.distance ||
                            tile_blocked_non_attack(w, x, y, fac, p)) continue;
                        const smac_sim_tile *t = smac_world_tile_at_const(w, x, y);
                        if ((t->items & SMAC_ITEM_SUPPLY_POD) ||
                            ((t->items & SMAC_ITEM_MONOLITH) &&
                             !(u->state_flags & SMAC_UNIT_FLAG_MONOLITH)) ||
                            !smac_world_tile_visible(w, x, y, fac))
                            best = (ai_destination){x, y, distance};
                    }
                }
            }
        }
        if (best.distance == INT32_MAX ||
            !step_toward(w, unit_id, best.x, best.y, px, py, stats)) break;
        px = ox;
        py = oy;
    }
}

static int64_t crawler_tile_score(const smac_world *w, const smac_sim_unit *u,
                                  const smac_sim_tile *tile, const int weights[3],
                                  smac_unit_order *best_order)
{
    uint32_t improvements = SMAC_ITEM_FARM | SMAC_ITEM_ENRICHER | SMAC_ITEM_MINE |
                            SMAC_ITEM_SOLAR | SMAC_ITEM_FOREST | SMAC_ITEM_BOREHOLE |
                            SMAC_ITEM_MIRROR | SMAC_ITEM_CONDENSER | SMAC_ITEM_MONOLITH;
    int32_t minimum = (tile->items & (SMAC_ITEM_BONUS_RES | improvements)) ? 1 : 2;
    int64_t best = 0;
    for (smac_unit_order order = SMAC_ORDER_CONVOY_NUTRIENTS;
         order <= SMAC_ORDER_CONVOY_ENERGY; ++order) {
        int32_t amount;
        if (!smac_sim_convoy_tile_legal(w, u, (uint8_t)order, &amount) || amount < minimum)
            continue;
        int64_t score = (int64_t)amount * weights[order - SMAC_ORDER_CONVOY_NUTRIENTS];
        if (score > best) {
            best = score;
            *best_order = order;
        }
    }
    return best;
}

static int crawler_tile_occupied(const smac_world *w, int32_t x, int32_t y)
{
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (u->alive && !u->transport_id && u->y == y && smac_world_wrap_x(w, u->x) == x &&
            u->proto_id < w->proto_count && w->protos[u->proto_id].plan == 10) return 1;
    }
    return 0;
}

static void automate_crawler(smac_world *w, uint32_t unit_id, smac_ai_turn_stats *stats)
{
    size_t i;
    if (smac_sim_find_unit_index(w, unit_id, &i)) return;
    const smac_sim_unit *u = &w->units[i];
    if (smac_sim_is_convoy_order(u->order)) {
        if (smac_sim_convoy_tile_legal(w, u, u->order, NULL)) return;
        smac_world_set_unit_order(w, unit_id, SMAC_ORDER_NONE);
    }
    if (u->transport_id || u->moves_thirds <= 0 || u->home_base_id < 0 ||
        (size_t)u->home_base_id >= w->base_count) return;
    const smac_sim_base *home = &w->bases[u->home_base_id];
    if (!home->alive || home->faction_id != u->faction_id) return;
    const int weights[] = {home->nutrients_net <= 1 ? 4 : 1,
                           home->minerals_net <= 4 ? 3 : 2, 2};
    const smac_sim_tile *tile = smac_world_tile_at_const(w, u->x, u->y);
    smac_unit_order order = SMAC_ORDER_NONE;
    if (tile && crawler_tile_score(w, u, tile, weights, &order) > 0) {
        smac_world_set_unit_order(w, unit_id, order);
        return;
    }

    enum { radius = 6 };
    int64_t best = 0;
    int32_t tx = u->x, ty = u->y, best_distance = INT32_MAX;
    uint8_t triad = w->protos[u->proto_id].triad;
    smac_sim_unit candidate = *u;
    for (int32_t dy = -2 * radius; dy <= 2 * radius; ++dy) {
        for (int32_t dx = -2 * radius; dx <= 2 * radius; ++dx) {
            int32_t x = smac_world_wrap_x(w, u->x + dx), y = u->y + dy;
            int32_t distance = smac_sim_distance(w, u->x, u->y, x, y);
            if (!distance || distance > radius) continue;
            tile = smac_world_tile_at_const(w, x, y);
            if (!tile || (tile->items & SMAC_ITEM_BASE) ||
                !smac_sim_tile_passable_for_triad(w, x, y, tile, triad)) continue;
            candidate.x = (int16_t)x;
            candidate.y = (int16_t)y;
            smac_unit_order candidate_order = SMAC_ORDER_NONE;
            int64_t score = crawler_tile_score(w, &candidate, tile, weights, &candidate_order);
            if (!score || score < best || (score == best && distance >= best_distance) ||
                ((tile->items & SMAC_ITEM_UNIT) && crawler_tile_occupied(w, x, y))) continue;
            best = score;
            best_distance = distance;
            tx = x;
            ty = y;
            order = candidate_order;
        }
    }
    if (best && step_toward(w, unit_id, tx, ty, -1, -1, stats) &&
        !smac_sim_find_unit_index(w, unit_id, &i) && w->units[i].x == tx && w->units[i].y == ty)
        smac_world_set_unit_order(w, unit_id, order);
}

int smac_sim_ai_automate_unit_stats(smac_world *w, uint32_t unit_id, smac_ai_turn_stats *stats)
{
    smac_ai_turn_stats local = {0};
    if (!stats) stats = &local;
    size_t ui;
    if (!w || !w->rules || smac_sim_find_unit_index(w, unit_id, &ui)) return -1;
    const smac_sim_unit *u = &w->units[ui];
    if (!u->faction_id || u->faction_id >= SMAC_SIM_MAX_FACTIONS ||
        u->faction_id != w->active_faction || u->proto_id >= w->proto_count ||
        !w->factions[u->faction_id].active || w->factions[u->faction_id].eliminated)
        return -1;
    const smac_sim_proto *p = &w->protos[u->proto_id];
    if (w->smart_ai && p->plan == 10) {
        automate_crawler(w, unit_id, stats);
        return 0;
    }
    if (u->transport_id || u->moves_thirds <= 0 || smac_sim_is_convoy_order(u->order)) return 0;

    if (p->plan == 8) automate_colony(w, unit_id, stats);
    else if (p->plan == 9) automate_former(w, unit_id, stats);
    else if (smac_sim_is_probe(w, p)) automate_probe(w, unit_id, stats);
    else if (smac_sim_transport_capacity(w, u) > 0 && p->offense == 0 && !p->is_psi_weapon)
        automate_transport(w, unit_id, stats);
    else automate_combat(w, unit_id, stats);
    return 0;
}

int smac_world_ai_automate_unit(smac_world *w, uint32_t unit_id)
{
    return smac_sim_ai_automate_unit_stats(w, unit_id, NULL);
}

static void native_move(smac_world *w, smac_sim_unit *u, int32_t x, int32_t y)
{
    int32_t ox = u->x, oy = u->y;
    u->x = (int16_t)x;
    u->y = (int16_t)y;
    if (smac_sim_transport_capacity(w, u)) {
        for (size_t i = 0; i < w->unit_count; ++i) {
            smac_sim_unit *p = &w->units[i];
            if (p->alive && p->transport_id == u->id) {
                p->x = u->x;
                p->y = u->y;
            }
        }
    }
    smac_sim_refresh_unit_tile_flag(w, ox, oy);
    smac_sim_refresh_unit_tile_flag(w, x, y);
}

static void native_raid_base(smac_world *w, smac_sim_unit *u, size_t bi)
{
    smac_sim_base *b = &w->bases[bi];
    uint8_t old_fac = b->faction_id;
    if (b->pop_size > 1) {
        --b->pop_size;
        smac_sim_adjust_workers(w, bi);
        smac_sim_recalc_base(w, bi);
    } else {
        b->alive = 0;
        smac_sim_tile *bt = smac_world_tile_at(w, b->x, b->y);
        if (bt) bt->items &= ~SMAC_ITEM_BASE;
        for (size_t i = 0; i < w->unit_count; ++i) {
            smac_sim_unit *supported = &w->units[i];
            if (supported->home_base_id != (int16_t)bi) continue;
            supported->home_base_id = -1;
            if (smac_sim_is_convoy_order(supported->order)) {
                supported->order = SMAC_ORDER_NONE;
                supported->terraform_turns = 0;
            }
        }
        uint8_t destroyed[(SMAC_SIM_MAX_BASES + 7) / 8] = {0};
        uint8_t fac_lost[SMAC_SIM_MAX_FACTIONS] = {0};
        destroyed[bi / 8] |= (uint8_t)(1u << (bi % 8));
        fac_lost[old_fac] = 1;
        smac_sim_destroy_base_cleanup(w, 0, 0, -1, fac_lost, destroyed);
    }
    smac_sim_kill_unit(w, u);
}

static int native_try_bombard(smac_world *w, size_t ui)
{
    const smac_sim_unit *u = &w->units[ui];
    int32_t fallback_x = 0, fallback_y = 0;
    int have_fallback = 0;
    for (int32_t dy = -4; dy <= 4; ++dy) {
        for (int32_t dx = -4; dx <= 4; ++dx) {
            int32_t bx = smac_world_wrap_x(w, u->x + dx), by = u->y + dy;
            if (!smac_world_tile_at_const(w, bx, by)) continue;
            int32_t distance = smac_sim_distance(w, u->x, u->y, bx, by);
            if ((distance != 1 && distance != 2) ||
                !smac_sim_can_bombard_idx(w, ui, bx, by)) continue;
            for (size_t i = 0; i < w->unit_count; ++i) {
                const smac_sim_unit *v = &w->units[i];
                if (v->alive && !v->transport_id && v->faction_id > 0 &&
                    v->x == bx && v->y == by)
                    return smac_sim_bombard_idx(w, ui, bx, by, NULL) == 0;
            }
            if (!have_fallback) {
                fallback_x = bx;
                fallback_y = by;
                have_fallback = 1;
            }
        }
    }
    return have_fallback && smac_sim_bombard_idx(w, ui, fallback_x, fallback_y, NULL) == 0;
}

static void native_take_steps(smac_world *w, uint32_t uid, smac_ai_turn_stats *stats)
{
    for (int step = 0; step < 6; ++step) {
        size_t ui;
        if (!ai_movable_unit(w, uid) || smac_sim_find_unit_index(w, uid, &ui)) break;
        smac_sim_unit *u = &w->units[ui];
        const smac_sim_proto *p = &w->protos[u->proto_id];
        if (!p->speed) break;
        if (smac_sim_proto_is_psi_artillery(w, u->proto_id) && native_try_bombard(w, ui)) {
            ++stats->combats;
            break;
        }

        ai_destination choices[SMAC_DIR_COUNT];
        uint32_t count = 0, fungi = 0;
        size_t defender = w->unit_count, bi = w->base_count;
        int32_t tx = 0, ty = 0;
        for (smac_dir dir = SMAC_DIR_N; dir < SMAC_DIR_COUNT; ++dir) {
            int32_t x, y;
            if (smac_world_step(w, u->x, u->y, dir, &x, &y) ||
                (x == u->x && y == u->y) || x > INT16_MAX || y > INT16_MAX) continue;
            const smac_sim_tile *t = smac_world_tile_at_const(w, x, y);
            const smac_sim_base *b = ai_base_at(w, x, y);
            if (!native_can_enter(w, x, y, t, p->triad)) continue;
            defender = smac_sim_strongest_enemy(w, x, y, 0, u, 0);
            if (defender < w->unit_count) {
                tx = x;
                ty = y;
                break;
            }
            if (smac_sim_strongest_enemy(w, x, y, 0, NULL, 0) < w->unit_count) continue;
            if (b) {
                if (b->faction_id > 0 && bi == w->base_count) bi = (size_t)(b - w->bases);
                continue;
            }
            if (t->items & SMAC_ITEM_FUNGUS) {
                if (fungi < count) choices[count] = choices[fungi];
                choices[fungi++] = (ai_destination){x, y, 0};
            } else {
                choices[count] = (ai_destination){x, y, 0};
            }
            ++count;
        }
        if (defender < w->unit_count) {
            smac_combat_result cr = {0};
            smac_sim_resolve_combat(w, ui, defender, tx, ty, 0, &cr);
            if (!smac_sim_find_unit_index(w, uid, &ui) && w->units[ui].alive) {
                u = &w->units[ui];
                u->moves_thirds = 0;
                if (!ai_base_at(w, tx, ty) &&
                    smac_sim_strongest_enemy(w, tx, ty, 0, NULL, 0) == w->unit_count)
                    native_move(w, u, tx, ty);
            }
            ++stats->combats;
            break;
        }
        if (bi < w->base_count) {
            ++stats->combats;
            native_raid_base(w, u, bi);
            break;
        }
        if (!count) break;
        ai_destination target = ai_enemy_destination(w, u, 7);
        uint32_t pick = count;
        int32_t best = target.distance;
        if (target.distance < 7) {
            for (uint32_t i = 0; i < count; ++i) {
                int32_t distance = smac_sim_distance(w, choices[i].x, choices[i].y,
                                                    target.x, target.y);
                if (distance < best) {
                    best = distance;
                    pick = i;
                }
            }
        }
        if (pick == count) pick = smac_rng_below(&w->rng, fungi ? fungi : count);
        native_move(w, u, choices[pick].x, choices[pick].y);
        u->moves_thirds = u->moves_thirds > 3 ? u->moves_thirds - 3 : 0;
        ++stats->units_moved;
    }
}

static void native_spread_fungus(smac_world *w, int32_t x, int32_t y, smac_sim_tile *t)
{
    t->items &= ~(SMAC_ITEM_FARM | SMAC_ITEM_ENRICHER | SMAC_ITEM_MINE |
                  SMAC_ITEM_SOLAR | SMAC_ITEM_FOREST | SMAC_ITEM_CONDENSER |
                  SMAC_ITEM_MIRROR);
    t->items |= SMAC_ITEM_FUNGUS;
    smac_sim_cancel_illegal_terraforms(w, x, y);
    smac_sim_recalc_bases_near_tile(w, x, y);
}

static void native_fungal_tower_turn(smac_world *w, uint32_t uid)
{
    size_t ui;
    if (smac_sim_find_unit_index(w, uid, &ui)) return;
    smac_sim_unit *u = &w->units[ui];
    if (!u->alive || u->faction_id != 0) return;

    int32_t tx = u->x, ty = u->y;
    smac_sim_tile *t = smac_world_tile_at(w, tx, ty);
    if (!t) return;
    if (!(t->items & (SMAC_ITEM_FUNGUS | SMAC_ITEM_BASE | SMAC_ITEM_MONOLITH |
                      SMAC_ITEM_BOREHOLE)))
        native_spread_fungus(w, tx, ty, t);

    ai_destination empty[SMAC_DIR_COUNT], spreadable[SMAC_DIR_COUNT];
    uint32_t adj_fungus = 0, empty_count = 0, spread_count = 0;
    for (smac_dir dir = SMAC_DIR_N; dir < SMAC_DIR_COUNT; ++dir) {
        int32_t nx, ny;
        if (smac_world_step(w, tx, ty, dir, &nx, &ny) ||
            (nx == tx && ny == ty)) continue;
        const smac_sim_tile *nt = smac_world_tile_at_const(w, nx, ny);
        if (!nt) continue;
        if (nt->items & SMAC_ITEM_FUNGUS) {
            ++adj_fungus;
            if (!ai_base_at(w, nx, ny) && !smac_sim_tile_has_any_unit(w, nx, ny))
                empty[empty_count++] = (ai_destination){nx, ny, 0};
        } else if (!(nt->items & (SMAC_ITEM_BASE | SMAC_ITEM_MONOLITH | SMAC_ITEM_BOREHOLE))) {
            spreadable[spread_count++] = (ai_destination){nx, ny, 0};
        }
    }

    uint8_t morale = adj_fungus > 6 ? 6 : (uint8_t)adj_fungus;
    if (u->morale < morale) u->morale = morale;
    uint32_t denom = w->native_life_bias > 0 ? 2u : w->native_life_bias < 0 ? 6u : 4u;
    if (smac_rng_below(&w->rng, denom) != 0) return;
    if (spread_count) {
        ai_destination site = spreadable[smac_rng_below(&w->rng, spread_count)];
        native_spread_fungus(w, site.x, site.y, smac_world_tile_at(w, site.x, site.y));
        return;
    }
    if (adj_fungus < 4 || !empty_count) return;

    uint32_t native_count = 0;
    for (size_t i = 0; i < w->unit_count; ++i)
        if (w->units[i].alive && w->units[i].faction_id == 0) ++native_count;
    if (native_count >= 64) return;

    ai_destination site = empty[smac_rng_below(&w->rng, empty_count)];
    int32_t sx = site.x, sy = site.y;
    t = smac_world_tile_at(w, sx, sy);
    int sea = t->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX;
    if (!w->proto_count) return;
    uint16_t protos[SMAC_SIM_MAX_PROTOS];
    uint32_t proto_count = 0;
    for (size_t i = 0; i < w->proto_count && proto_count < SMAC_SIM_MAX_PROTOS; ++i) {
        const smac_sim_proto *p = &w->protos[i];
        if (p->active && p->is_psi_weapon && p->speed > 0 &&
            (sea ? p->triad == 1 : (p->triad == 0 || (w->turn >= 60 && p->triad == 2))))
            protos[proto_count++] = (uint16_t)i;
    }
    if (proto_count) {
        uint16_t pid = protos[smac_rng_below(&w->rng, proto_count)];
        smac_sim_add_unit(w, 0, pid, sx, sy, -1, NULL);
    }
}

size_t smac_sim_ai_native_prepare(smac_world *w, uint32_t *out_ids, size_t max_ids)
{
    size_t count = 0;
    for (size_t i = 0; i < w->unit_count && count < max_ids; ++i) {
        smac_sim_unit *u = &w->units[i];
        if (!u->alive || u->faction_id != 0) continue;
        out_ids[count++] = u->id;
        u->moves_thirds = u->max_moves_thirds;
        u->state_flags &= (uint8_t)~SMAC_UNIT_FLAG_MOVED;
        const smac_sim_tile *t = smac_world_tile_at_const(w, u->x, u->y);
        if (t && (t->items & SMAC_ITEM_FUNGUS) && !smac_sim_proto_is_ogre(w, u->proto_id)) {
            int heal = u->max_hp / 5;
            int hp = u->hp + (heal > 0 ? heal : 1);
            u->hp = (int16_t)(hp < u->max_hp ? hp : u->max_hp);
        }
    }
    return count;
}

void smac_sim_ai_native_step_unit(smac_world *w, uint32_t unit_id, smac_ai_turn_stats *stats)
{
    size_t ui;
    if (smac_sim_find_unit_index(w, unit_id, &ui)) return;
    if (smac_sim_proto_is_fungal_tower(w, w->units[ui].proto_id))
        native_fungal_tower_turn(w, unit_id);
    else
        native_take_steps(w, unit_id, stats);
}

int smac_world_ai_run_native_turn(smac_world *w, smac_ai_turn_stats *stats_out)
{
    if (!w || !w->rules) return -1;
    smac_ai_turn_stats stats = {0};
    uint32_t ids[SMAC_SIM_MAX_UNITS];
    size_t count = smac_sim_ai_native_prepare(w, ids, SMAC_SIM_MAX_UNITS);
    for (size_t i = 0; i < count; ++i)
        smac_sim_ai_native_step_unit(w, ids[i], &stats);
    if (stats_out) *stats_out = stats;
    return 0;
}
