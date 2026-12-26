/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "sim/internal.h"
#include "fmt/txt.h"

#include <limits.h>

int smac_sim_is_probe(const smac_world *w, const smac_sim_proto *p)
{
    return p && p->active && !p->is_psi_weapon && p->offense == 0 &&
           (p->plan == 11 || (w && w->rules && w->rules->weapons &&
            p->weapon_id < w->rules->weapon_count && w->rules->weapons[p->weapon_id].mode == 11));
}

static int64_t clamp_i64(int64_t value, int64_t lo, int64_t hi)
{
    return value < lo ? lo : value > hi ? hi : value;
}

static int32_t clamp_i32(int64_t value, int32_t lo, int32_t hi)
{
    return (int32_t)clamp_i64(value, lo, hi);
}

static int active_fac(const smac_world *w, uint8_t fac)
{
    return fac > 0 && fac < SMAC_SIM_MAX_FACTIONS && w->factions[fac].active;
}

static const smac_faction_mod *find_mod(const smac_world *w, uint8_t fac, const char *kind)
{
    const smac_faction *f = smac_sim_faction_rules(w, fac);
    for (size_t i = 0; f && i < f->mod_count; ++i)
        if (smac_txt_ieq(f->mods[i].kind, kind)) return &f->mods[i];
    return NULL;
}

static int has_faction_mod(const smac_world *w, uint8_t fac, const char *kind)
{
    return find_mod(w, fac, kind) != NULL;
}

static int32_t mod_i32(const smac_world *w, uint8_t fac, const char *kind, int32_t fallback)
{
    const smac_faction_mod *mod = find_mod(w, fac, kind);
    int32_t value;
    return mod && !smac_txt_parse_i32(mod->value, &value) ? value : fallback;
}

static int32_t probe_cost_pct(const smac_world *w, uint8_t fac)
{
    return clamp_i32(mod_i32(w, fac, "PROBECOST", 100), 10, 500);
}

static int base_has_named(const smac_world *w, const smac_sim_base *b, const char *name)
{
    for (uint16_t i = 0; w->rules->facilities && i < 128 && i < w->rules->facility_count; ++i)
        if (smac_sim_base_has_facility(b, i) && smac_txt_ieq(w->rules->facilities[i].name, name))
            return 1;
    return 0;
}

static int32_t reactor_power_of(const smac_world *w, const smac_sim_proto *p)
{
    const smac_rules *r = w->rules;
    if (r->reactors && p->reactor_id < r->reactor_count && r->reactors[p->reactor_id].power >= 1)
        return r->reactors[p->reactor_id].power;
    return 1;
}

static int has_algorithmic(const smac_world *w, const smac_sim_unit *u)
{
    const smac_sim_proto *p = &w->protos[u->proto_id];
    return (smac_sim_unit_abilities(w, u) & SMAC_ABIL_ALGORITHMIC) ||
           (smac_sim_faction_has_project(w, u->faction_id, "Nethack Terminus") &&
            reactor_power_of(w, p) >= 2);
}

static int32_t effective_probe_soc(const smac_world *w, uint8_t fac, const smac_sim_base *b)
{
    int64_t rating = smac_world_faction_social(w, fac, SMAC_SOCIO_PROBE);
    return clamp_i32(rating + (b && base_has_named(w, b, "Covert Ops Center") ? 2 : 0),
                     INT32_MIN, INT32_MAX);
}

static int count_tech_flag(const smac_world *w, uint8_t fac, uint32_t bit)
{
    int count = 0;
    for (int16_t i = 0; w->rules->techs && i < 128 && (size_t)i < w->rules->tech_count; ++i)
        if ((w->rules->techs[i].flags & bit) && smac_sim_faction_has_tech(w, fac, i)) ++count;
    return count;
}

static int probe_can_reach(const smac_world *w, const smac_sim_proto *p,
                           int32_t tx, int32_t ty, const smac_sim_tile *dst)
{
    if (p->triad == 2) return 1;
    if (p->triad == 0)
        return dst->altitude_level > SMAC_MAP_SEA_LEVEL_MAX || (dst->items & SMAC_ITEM_BASE);
    if (p->triad != 1) return 0;
    if (dst->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX) return 1;
    if (!(dst->items & SMAC_ITEM_BASE)) return 0;
    for (smac_dir dir = SMAC_DIR_N; dir < SMAC_DIR_COUNT; ++dir) {
        int32_t nx, ny;
        if (smac_world_step(w, tx, ty, dir, &nx, &ny)) continue;
        const smac_sim_tile *neighbor = smac_world_tile_at_const(w, nx, ny);
        if (neighbor && neighbor->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX) return 1;
    }
    return 0;
}

static int target_base_at(const smac_world *w, int32_t tx, int32_t ty, uint8_t fac, size_t *bi)
{
    uint32_t id;
    if (smac_world_find_base_at(w, tx, ty, &id) || smac_sim_find_base_index(w, id, bi)) return 0;
    uint8_t other = w->bases[*bi].faction_id;
    return active_fac(w, other) && other != fac && !smac_sim_is_pact(w, fac, other);
}

static int find_lone_subvert_unit(const smac_world *w, int32_t tx, int32_t ty,
                                 uint8_t fac, size_t *ui)
{
    uint32_t id;
    if (!smac_world_find_base_at(w, tx, ty, &id)) return 0;
    *ui = w->unit_count;
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *tu = &w->units[i];
        if (!tu->alive || tu->x != tx || tu->y != ty) continue;
        if (tu->faction_id == fac || smac_sim_is_pact(w, fac, tu->faction_id)) return 0;
        if (tu->transport_id) continue;
        if (*ui != w->unit_count) return 0;
        *ui = i;
    }
    return *ui < w->unit_count && w->units[*ui].faction_id > 0 &&
           smac_sim_transport_load_count(w, w->units[*ui].id) == 0;
}

static size_t find_defending_probe(const smac_world *w, int32_t tx, int32_t ty, uint8_t target_fac)
{
    size_t best = w->unit_count;
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (!u->alive || u->transport_id || u->faction_id != target_fac || u->x != tx || u->y != ty ||
            u->proto_id >= w->proto_count || !smac_sim_is_probe(w, &w->protos[u->proto_id])) continue;
        if (best == w->unit_count || u->morale > w->units[best].morale ||
            (u->morale == w->units[best].morale && u->id < w->units[best].id)) best = i;
    }
    return best;
}

static int32_t hq_distance(const smac_world *w, uint8_t fac, int32_t tx, int32_t ty)
{
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        if (b->alive && b->faction_id == fac && smac_sim_base_has_facility(b, 0))
            return clamp_i32(smac_sim_distance(w, tx, ty, b->x, b->y), 1, 16);
    }
    return 16;
}

static int32_t scale_probe_cost(const smac_world *w, int64_t raw, uint8_t att_fac,
                                uint8_t def_fac, const smac_sim_base *b)
{
    static const int pct[] = {50, 75, 100, 150, 200};
    int32_t rating = clamp_i32(effective_probe_soc(w, def_fac, b), -2, 2);
    int64_t cost = raw * pct[rating + 2] / 100;
    cost = cost * probe_cost_pct(w, att_fac) / 100;
    if (smac_sim_faction_has_project(w, att_fac, "Nethack Terminus")) cost = cost * 75 / 100;
    return clamp_i32(cost, 1, INT32_MAX);
}

static int16_t first_stealable(const smac_world *w, uint8_t fac, uint8_t def, int16_t tech)
{
    if (!smac_sim_rule_i32(w->rules, 59, 0, 1)) return -1;
    for (int16_t i = 0; i < 128 && (size_t)i < w->rules->tech_count; ++i)
        if ((tech < 0 || tech == i) && smac_sim_faction_has_tech(w, def, i) &&
            !smac_sim_faction_has_tech(w, fac, i)) return i;
    return -1;
}

static int16_t first_sabotage_facility(const smac_world *w, const smac_sim_base *b)
{
    for (int16_t i = 0; w->rules->facilities && i < 128 && (size_t)i < w->rules->facility_count; ++i)
        if (!w->rules->facilities[i].is_project && smac_sim_base_has_facility(b, (uint16_t)i))
            return i;
    return -1;
}

static int can_sabotage(const smac_world *w, const smac_sim_base *b, int16_t facility)
{
    if (facility < 0) return b->minerals_stored > 0 || first_sabotage_facility(w, b) >= 0;
    return w->rules->facilities && (uint16_t)facility < 128 &&
           (size_t)facility < w->rules->facility_count && !w->rules->facilities[facility].is_project &&
           smac_sim_base_has_facility(b, (uint16_t)facility);
}

static uint8_t find_captured_leader(const smac_world *w, uint8_t def, uint8_t fac, uint8_t wanted)
{
    unsigned end = wanted ? (unsigned)wanted + 1 : SMAC_SIM_MAX_FACTIONS;
    for (unsigned f = wanted ? wanted : 1; f < end && f < SMAC_SIM_MAX_FACTIONS; ++f) {
        if (f != def && f != fac && w->factions[f].active && w->factions[f].eliminated &&
            w->factions[f].captured_by == def &&
            !(smac_sim_faction_is_alien(w, fac) && smac_sim_faction_is_alien(w, (uint8_t)f)))
            return (uint8_t)f;
    }
    return 0;
}

static int find_liberation_spawn_tile(const smac_world *w, uint8_t def, uint8_t fac,
                                      uint8_t triad, int32_t px, int32_t py,
                                      int32_t *out_x, int32_t *out_y)
{
    const smac_sim_base *anchor = NULL;
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        if (!b->alive || b->faction_id != fac) continue;
        if (!anchor) anchor = b;
        if (smac_sim_base_has_facility(b, 0)) {
            anchor = b;
            break;
        }
    }
    int32_t ax = anchor ? anchor->x : px;
    int32_t ay = anchor ? anchor->y : py;
    int best_tier = 3;
    int32_t best_dist = INT32_MAX;
    for (uint32_t y = 0; y < w->axis_y; ++y) {
        for (uint32_t hx = 0; hx < w->axis_x / 2; ++hx) {
            int32_t x = (int32_t)(hx * 2 + (y & 1));
            const smac_sim_tile *t = smac_world_tile_at_const(w, x, (int32_t)y);
            if (!t || (t->items & (SMAC_ITEM_BASE | SMAC_ITEM_UNIT)) || t->owner == (int8_t)def)
                continue;
            if (triad == 0 && t->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX) continue;
            if (triad == 1 && t->altitude_level > SMAC_MAP_SEA_LEVEL_MAX) continue;
            int tier = t->owner < 0 ? 0 : (t->owner == (int8_t)fac ? 1 : 2);
            int32_t dist = smac_sim_distance(w, ax, ay, x, (int32_t)y);
            if (tier < best_tier || (tier == best_tier && dist < best_dist)) {
                best_tier = tier;
                best_dist = dist;
                *out_x = x;
                *out_y = (int32_t)y;
            }
        }
    }
    return best_tier < 3;
}

static int proto_available_for_faction(const smac_world *w, uint8_t fac,
                                       size_t id, int allow_obsolete)
{
    const smac_sim_proto *p = &w->protos[id];
    return p->active && p->plan == 8 && (id < 64 || id / 64 == fac) &&
           (allow_obsolete || !(p->obsolete_mask & (1u << fac))) &&
           smac_sim_faction_has_tech(w, fac, p->preq_tech);
}

static int find_liberation_colony_and_tile(const smac_world *w, uint8_t lf,
                                          uint8_t def, uint8_t fac, int32_t px,
                                          int32_t py, uint16_t *out_proto,
                                          int32_t *out_x, int32_t *out_y)
{
    uint8_t want = smac_sim_faction_is_aquatic(w, lf) ? 1u : 0u;
    const uint8_t order[3] = {want, (uint8_t)(want ^ 1u), 2u};
    for (int allow_obsolete = 0; allow_obsolete < 2; ++allow_obsolete) {
        for (size_t k = 0; k < 3; ++k) {
            for (size_t i = 0; i < w->proto_count; ++i) {
                if (!proto_available_for_faction(w, lf, i, allow_obsolete) ||
                    w->protos[i].triad != order[k])
                    continue;
                if (find_liberation_spawn_tile(w, def, fac, order[k], px, py,
                                               out_x, out_y)) {
                    *out_proto = (uint16_t)i;
                    return 1;
                }
                break;
            }
        }
    }
    return 0;
}

static int validate_and_cost(const smac_world *w, uint32_t unit_id, const smac_probe_order *order,
                             size_t *out_ui, size_t *out_ti, uint8_t *out_target_fac,
                             int *out_is_base, int32_t *out_cost)
{
    size_t ui, ti;
    if (!w || !w->rules || !order || order->mission >= SMAC_PROBE_MISSION_COUNT ||
        order->high_security > 1 || smac_sim_find_unit_index(w, unit_id, &ui)) return -1;
    const smac_sim_unit *u = &w->units[ui];
    uint8_t fac = u->faction_id;
    if (!u->alive || u->moves_thirds <= 0 || u->transport_id || !active_fac(w, fac) ||
        fac != w->active_faction || u->proto_id >= w->proto_count) return -1;
    const smac_sim_proto *p = &w->protos[u->proto_id];
    int32_t tx = smac_world_wrap_x(w, order->target_x), ty = order->target_y;
    const smac_sim_tile *dst = smac_world_tile_at_const(w, tx, ty);
    if (!smac_sim_is_probe(w, p) || !dst || smac_sim_distance(w, u->x, u->y, tx, ty) != 1 ||
        !probe_can_reach(w, p, tx, ty, dst)) return -1;

    int is_base = order->mission != SMAC_PROBE_SUBVERT_UNIT;
    if (!(is_base ? target_base_at(w, tx, ty, fac, &ti)
                  : find_lone_subvert_unit(w, tx, ty, fac, &ti))) return -1;
    const smac_sim_base *b = is_base ? &w->bases[ti] : NULL;
    uint8_t def = b ? b->faction_id : w->units[ti].faction_id;
    uint8_t frame = order->frame_faction;
    if (!active_fac(w, def) ||
        (frame && (!active_fac(w, frame) || frame == fac || frame == def || u->morale < 2 ||
                   !(smac_world_diplo_flags(w, fac, frame) & SMAC_DIPLO_COMMLINK)))) return -1;
    if (w->bugfix_rules && order->mission == SMAC_PROBE_SUBVERT_UNIT && smac_sim_is_pact(w, fac, def)) return -1;
    if (smac_sim_faction_has_project(w, def, "Hunter-Seeker Algorithm") && !has_algorithmic(w, u))
        return -1;

    int64_t raw = 0;
    switch (order->mission) {
    case SMAC_PROBE_INFILTRATE:
        if (smac_world_diplo_flags(w, fac, def) & SMAC_DIPLO_INFILTRATED) return -1;
        break;
    case SMAC_PROBE_STEAL_TECH:
        if (first_stealable(w, fac, def, order->target_tech) < 0) return -1;
        break;
    case SMAC_PROBE_SABOTAGE:
        if (!can_sabotage(w, b, order->target_facility)) return -1;
        break;
    case SMAC_PROBE_DRAIN_ENERGY:
        if (w->factions[def].energy_credits <= 0) return -1;
        break;
    case SMAC_PROBE_INCITE_RIOTS:
        if (b->probe_riot_turns >= 255 ||
            smac_sim_faction_has_project(w, def, "Telepathic Matrix")) return -1;
        break;
    case SMAC_PROBE_ASSASSINATE:
        if (u->morale < 2 || w->factions[def].research_accum <= 0) return -1;
        break;
    case SMAC_PROBE_GENETIC_PLAGUE:
        if (b->pop_size <= 1 || !count_tech_flag(w, fac, 0x10u) ||
            (w->bugfix_rules && smac_sim_faction_has_project(w, def, "Telepathic Matrix"))) return -1;
        break;
    case SMAC_PROBE_FREE_LEADER: {
        if (!smac_sim_base_has_facility(b, 0)) return -1;
        uint8_t lf = find_captured_leader(w, def, fac, order->target_faction);
        if (!lf) return -1;
        uint16_t cp;
        int32_t sx, sy;
        if (w->unit_count >= SMAC_SIM_MAX_UNITS ||
            !find_liberation_colony_and_tile(w, lf, def, fac, u->x, u->y, &cp, &sx, &sy))
            return -1;
        break;
    }
    case SMAC_PROBE_MIND_CONTROL:
    case SMAC_PROBE_SUBVERT_UNIT:
        if (has_faction_mod(w, def, "MINDCONTROL") ||
            (effective_probe_soc(w, def, b) >= 3 && !has_algorithmic(w, u)))
            return -1;
        if (b) {
            if (smac_sim_base_has_facility(b, 0)) return -1;
            int fac_n = 0, proj_n = 0;
            for (uint16_t i = 0; w->rules->facilities && i < 128 && i < w->rules->facility_count; ++i) {
                if (!smac_sim_base_has_facility(b, i)) continue;
                if (w->rules->facilities[i].is_project) ++proj_n;
                else ++fac_n;
            }
            int64_t def_ec = w->factions[def].energy_credits > 0
                             ? w->factions[def].energy_credits / 4 : 0;
            raw = ((int64_t)b->pop_size * 100 + fac_n * 50 + proj_n * 200 + def_ec) *
                  16 / (hq_distance(w, def, tx, ty) + 2);
            if (b->state_flags & SMAC_BASE_FLAG_RIOT) raw /= 2;
            if (base_has_named(w, b, "Genejack Factory"))
                raw = raw > 1 ? (raw * 3 + 3) / 4 : 1;
            if (base_has_named(w, b, "Punishment Sphere")) raw = raw * 3 / 2;
        } else {
            const smac_sim_unit *tu = &w->units[ti];
            if (tu->proto_id >= w->proto_count || !w->protos[tu->proto_id].active) return -1;
            const smac_sim_proto *tp = &w->protos[tu->proto_id];
            raw = (int64_t)(tp->cost > 0 ? tp->cost : 1) * 40 + ((int64_t)tu->morale + 1) * 20;
            if (smac_sim_unit_abilities(w, tu) & SMAC_ABIL_POLYMORPHIC) raw *= 2;
        }
        if (order->high_security) raw *= 2;
        break;
    default:
        break;
    }

    *out_ui = ui;
    *out_ti = ti;
    *out_target_fac = def;
    *out_is_base = is_base;
    *out_cost = order->mission == SMAC_PROBE_MIND_CONTROL || order->mission == SMAC_PROBE_SUBVERT_UNIT
                ? scale_probe_cost(w, raw, fac, def, b) : 0;
    if (*out_cost > 0 && order->mission == SMAC_PROBE_MIND_CONTROL &&
        smac_sim_faction_has_project(w, def, "Self-Aware Colony"))
        *out_cost = clamp_i32((int64_t)*out_cost * 2, 1, INT32_MAX);
    return 0;
}

int32_t smac_world_probe_cost(const smac_world *w, uint32_t unit_id, const smac_probe_order *order)
{
    size_t ui, ti;
    uint8_t def;
    int is_base;
    int32_t cost;
    return validate_and_cost(w, unit_id, order, &ui, &ti, &def, &is_base, &cost) ? -1 : cost;
}

int smac_world_can_probe(const smac_world *w, uint32_t unit_id, const smac_probe_order *order)
{
    int32_t cost = smac_world_probe_cost(w, unit_id, order);
    return cost >= 0 && w->factions[w->active_faction].energy_credits >= cost;
}

static void kill_probe(smac_world *w, smac_sim_unit *u)
{
    int16_t hb = u->home_base_id;
    smac_sim_kill_unit(w, u);
    if (hb >= 0 && (size_t)hb < w->base_count && w->bases[hb].alive)
        smac_sim_recalc_base(w, (size_t)hb);
}

static int try_promote_probe(smac_world *w, smac_sim_unit *u, uint32_t odds)
{
    if (u->morale >= 6 || smac_rng_below(&w->rng, odds) != 0) return 0;
    ++u->morale;
    if (u->morale == 6 && w->protos[u->proto_id].speed > 0) {
        int32_t mv = smac_sim_unit_max_moves_thirds(w, u);
        u->max_moves_thirds = clamp_i32(mv, 0, INT16_MAX);
    }
    return 1;
}

static void apply_probe_effect(smac_world *w, smac_sim_unit *u, const smac_probe_order *order,
                               size_t ti, uint8_t def, int is_base, int32_t cost,
                               int32_t tx, int32_t ty, smac_probe_result *res)
{
    uint8_t fac = u->faction_id;
    smac_sim_base *b = is_base ? &w->bases[ti] : NULL;
    switch (order->mission) {
    case SMAC_PROBE_INFILTRATE:
        w->factions[fac].diplo_flags[def] |= SMAC_DIPLO_INFILTRATED;
        smac_sim_sync_tech_share(w, fac);
        break;
    case SMAC_PROBE_STEAL_TECH: {
        int16_t tech = order->target_tech >= 0 ? order->target_tech : first_stealable(w, fac, def, -1);
        smac_sim_grant_tech(w, fac, tech);
        res->stolen_tech = tech;
        break;
    }
    case SMAC_PROBE_SABOTAGE: {
        int16_t facility = order->target_facility;
        if (facility < 0) {
            if (b->minerals_stored > 0) b->minerals_stored = 0;
            else facility = first_sabotage_facility(w, b);
        }
        if (facility >= 0) {
            b->facilities_mask[facility / 64] &= ~(UINT64_C(1) << (facility % 64));
            smac_sim_recalc_network_backbone(w);
            res->destroyed_facility = facility;
        }
        if (!smac_sim_base_can_build(w, b, b->prod_is_facility, b->prod_id))
            smac_sim_set_default_production(w, b);
        smac_sim_recalc_faction_bases(w, def);
        break;
    }
    case SMAC_PROBE_DRAIN_ENERGY: {
        int32_t avail = w->factions[def].energy_credits;
        int64_t amt = clamp_i64(((int64_t)avail * (15 + 5 * (int64_t)u->morale) + 99) / 100,
                                1, avail);
        w->factions[def].energy_credits -= (int32_t)amt;
        w->factions[fac].energy_credits = clamp_i32((int64_t)w->factions[fac].energy_credits + amt,
                                                  INT32_MIN, INT32_MAX);
        res->energy_stolen = (int32_t)amt;
        break;
    }
    case SMAC_PROBE_INCITE_RIOTS: {
        int add = 2 + (u->morale >= 4);
        b->probe_riot_turns = (uint8_t)clamp_i32((int64_t)b->probe_riot_turns + add, 0, 255);
        smac_sim_recalc_base(w, ti);
        break;
    }
    case SMAC_PROBE_ASSASSINATE: {
        int32_t avail = w->factions[def].research_accum;
        int64_t loss = clamp_i64(((int64_t)avail * (25 + 10 * (int64_t)u->morale) + 99) / 100,
                                 1, avail);
        w->factions[def].research_accum -= (int32_t)loss;
        res->research_lost = (int32_t)loss;
        break;
    }
    case SMAC_PROBE_MIND_CONTROL:
        w->factions[fac].energy_credits -= cost;
        res->energy_spent = cost;
        res->subverted_id = b->id;
        b->probe_riot_turns = 0;
        smac_sim_transfer_base(w, ti, fac);
        for (size_t k = 0; k < w->unit_count; ++k) {
            smac_sim_unit *tu = &w->units[k];
            if (tu->alive && tu->x == tx && tu->y == ty && tu->faction_id == def) {
                tu->faction_id = fac;
                tu->home_base_id = (int16_t)ti;
                tu->order = SMAC_ORDER_NONE;
                tu->terraform_turns = 0;
            }
        }
        for (uint8_t of = 1; of < SMAC_SIM_MAX_FACTIONS; ++of)
            if (of != fac && of != def) smac_sim_evacuate_base_tile(w, ti, of);
        smac_sim_recalc_commerce_group(w, fac);
        smac_sim_recalc_commerce_group(w, def);
        smac_sim_update_contacts(w);
        smac_sim_check_corner_foil(w);
        smac_sim_check_eliminations_by(w, fac);
        break;
    case SMAC_PROBE_GENETIC_PLAGUE: {
        int32_t loss = (b->pop_size + 1) / 2;
        if (base_has_named(w, b, "Research Hospital")) loss /= 2;
        if (base_has_named(w, b, "Nanohospital")) loss /= 2;
        if (loss < 1 && b->pop_size > 1 &&
            !base_has_named(w, b, "Research Hospital") &&
            !base_has_named(w, b, "Nanohospital"))
            loss = 1;
        int32_t next_pop = (int32_t)b->pop_size - loss;
        b->pop_size = (uint8_t)(next_pop > 1 ? next_pop : 1);
        smac_sim_adjust_workers(w, ti);
        smac_sim_recalc_commerce_group(w, def);
        res->atrocity = 1;
        break;
    }
    case SMAC_PROBE_SUBVERT_UNIT: {
        w->factions[fac].energy_credits -= cost;
        res->energy_spent = cost;
        smac_sim_unit *tu = &w->units[ti];
        res->subverted_id = tu->id;
        int16_t old_hb = tu->home_base_id;
        tu->faction_id = fac;
        tu->home_base_id = -1;
        tu->order = SMAC_ORDER_NONE;
        tu->terraform_turns = 0;
        if (old_hb >= 0 && (size_t)old_hb < w->base_count && w->bases[old_hb].alive)
            smac_sim_recalc_base(w, (size_t)old_hb);
        int32_t radius = smac_sim_unit_sight_radius(w, tu);
        smac_sim_reveal_around(w, tu->x, tu->y, radius, fac);
        smac_sim_update_contacts_near(w, fac, tu->x, tu->y, radius);
        break;
    }
    case SMAC_PROBE_FREE_LEADER: {
        uint8_t lf = find_captured_leader(w, def, fac, order->target_faction);
        if (!lf) break;
        uint16_t cp;
        int32_t sx, sy;
        if (!find_liberation_colony_and_tile(w, lf, def, fac, u->x, u->y, &cp, &sx, &sy) ||
            smac_sim_add_unit(w, lf, cp, sx, sy, -1, NULL) != 0) {
            res->succeeded = 0;
            break;
        }
        w->factions[lf].eliminated = 0;
        w->factions[lf].captured_by = 0;
        if (w->factions[lf].energy_credits < 50) w->factions[lf].energy_credits = 50;
        smac_sim_reveal_around(w, sx, sy, 2, lf);
        smac_sim_on_faction_liberated(w, lf, fac, def);
        for (int32_t t = 0; t < 128 && (size_t)t < w->rules->tech_count; ++t) {
            if (smac_sim_faction_has_tech(w, lf, (int16_t)t) &&
                !smac_sim_faction_has_tech(w, fac, (int16_t)t))
                smac_sim_grant_tech(w, fac, t);
        }
        smac_sim_update_contacts(w);
        (void)smac_world_check_victory(w);
        res->liberated_faction = lf;
        break;
    }
    }
}

int smac_world_probe_action(smac_world *w, uint32_t unit_id, const smac_probe_order *order,
                            smac_probe_result *result_out)
{
    size_t ui, ti;
    uint8_t def;
    int is_base;
    int32_t cost;
    if (validate_and_cost(w, unit_id, order, &ui, &ti, &def, &is_base, &cost) ||
        w->factions[w->active_faction].energy_credits < cost) return -1;

    smac_probe_result res = {
        .executed = 1, .probe_survived = 1, .stolen_tech = -1, .destroyed_facility = -1
    };
    smac_sim_unit *u = &w->units[ui];
    uint8_t fac = u->faction_id;
    int32_t tx = smac_world_wrap_x(w, order->target_x), ty = order->target_y;
    u->moves_thirds = 0;
    u->state_flags |= SMAC_UNIT_FLAG_MOVED;
    u->order = SMAC_ORDER_NONE;
    u->terraform_turns = 0;
    smac_sim_establish_contact(w, fac, def);

    const smac_sim_base *b = is_base ? &w->bases[ti] : NULL;
    size_t dp_idx = find_defending_probe(w, tx, ty, def);
    if (dp_idx < w->unit_count) {
        smac_sim_unit *dp = &w->units[dp_idx];
        int32_t att_s = ((int32_t)u->morale + 1) * 2 + count_tech_flag(w, fac, 0x02u) +
                        (has_algorithmic(w, u) ? 2 : 0);
        int32_t def_s = ((int32_t)dp->morale + 1) * 2 + count_tech_flag(w, def, 0x02u) +
                        clamp_i32(effective_probe_soc(w, def, b), 0, 5);
        int att_won = smac_rng_below(&w->rng, (uint32_t)(att_s + def_s)) < (uint32_t)att_s;
        smac_sim_unit *winner = att_won ? u : dp;
        kill_probe(w, att_won ? dp : u);
        if (try_promote_probe(w, winner, 4) && winner == u) res.promoted = 1;
        res.intercepted = 1;
        res.interception_won = (uint8_t)att_won;
        res.succeeded = 0;
        res.probe_survived = (uint8_t)att_won;
        res.exposed = 1;
        smac_sim_on_hostile_act(w, fac, def);
        if (result_out) *result_out = res;
        return 0;
    }

    static const int base_pct[SMAC_PROBE_MISSION_COUNT] = {
        [SMAC_PROBE_INFILTRATE] = 90,
        [SMAC_PROBE_STEAL_TECH] = 75,
        [SMAC_PROBE_SABOTAGE] = 70,
        [SMAC_PROBE_DRAIN_ENERGY] = 75,
        [SMAC_PROBE_INCITE_RIOTS] = 70,
        [SMAC_PROBE_ASSASSINATE] = 60,
        [SMAC_PROBE_MIND_CONTROL] = 75,
        [SMAC_PROBE_GENETIC_PLAGUE] = 65,
        [SMAC_PROBE_SUBVERT_UNIT] = 80,
        [SMAC_PROBE_FREE_LEADER] = 65
    };
    int alg = has_algorithmic(w, u);
    int32_t att_soc = smac_world_faction_social(w, fac, SMAC_SOCIO_PROBE);
    int32_t def_soc = effective_probe_soc(w, def, b);
    int64_t raw_pct = base_pct[order->mission];
    if (order->mission == SMAC_PROBE_STEAL_TECH && order->target_tech >= 0) raw_pct = 60;
    if (order->mission == SMAC_PROBE_SABOTAGE && order->target_facility >= 0) raw_pct = 55;
    raw_pct += ((int32_t)u->morale - 2) * 8 +
               (count_tech_flag(w, fac, 0x02u) - count_tech_flag(w, def, 0x02u)) * 5 +
               ((int64_t)att_soc - def_soc) * 5 + (order->high_security ? 15 : 0);
    if (order->mission == SMAC_PROBE_GENETIC_PLAGUE)
        raw_pct -= count_tech_flag(w, def, 0x20u) * 15;
    if (smac_sim_faction_has_project(w, def, "Hunter-Seeker Algorithm") ||
        ((order->mission == SMAC_PROBE_MIND_CONTROL || order->mission == SMAC_PROBE_SUBVERT_UNIT) &&
         def_soc >= 3))
        raw_pct -= 40;
    int32_t pct = clamp_i32(raw_pct, 10, 95);
    int32_t fail = 100 - pct;
    if (alg) fail = (fail + 1) / 2;
    pct = 100 - clamp_i32(fail, 5, 90);
    res.succeeded = (uint8_t)(smac_rng_below(&w->rng, 100) < (uint32_t)pct);
    int32_t surv_pct = clamp_i32(55 + (int32_t)u->morale * 8 + (res.succeeded ? 15 : -20) -
                                (order->high_security ? 15 : 0) + (alg ? 10 : 0), 15, 95);
    int32_t exp_pct = clamp_i32(30 - (int32_t)u->morale * 5 + (order->high_security ? 25 : 0) +
                               (!res.succeeded ? 25 : 0) + (alg ? -10 : 0), 5, 95);

    if (res.succeeded) apply_probe_effect(w, u, order, ti, def, is_base, cost, tx, ty, &res);

    u = &w->units[ui];
    res.probe_survived = (uint8_t)(smac_rng_below(&w->rng, 100) < (uint32_t)surv_pct);
    if (res.probe_survived && res.succeeded)
        res.promoted = (uint8_t)try_promote_probe(w, u, 3);
    if (!res.probe_survived) kill_probe(w, u);

    res.exposed = (uint8_t)(smac_rng_below(&w->rng, 100) < (uint32_t)exp_pct);
    if (res.exposed && order->frame_faction) res.framed_faction = order->frame_faction;
    uint8_t culprit = res.framed_faction ? res.framed_faction : fac;
    if (res.exposed) {
        smac_sim_establish_contact(w, culprit, def);
        smac_sim_on_hostile_act(w, culprit, def);
    }
    if (res.atrocity) smac_sim_record_atrocity(w, culprit, def, 0);
    if (result_out) *result_out = res;
    return 0;
}
