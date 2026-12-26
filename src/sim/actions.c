/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "sim/internal.h"

#include <stdio.h>
#include <string.h>

static int coords_is_coastal(const smac_world *w, int32_t x, int32_t y)
{
    const smac_sim_tile *tile = smac_world_tile_at_const(w, x, y);
    if (tile && tile->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX) return 1;
    for (smac_dir dir = SMAC_DIR_N; dir < SMAC_DIR_COUNT; ++dir) {
        int32_t nx, ny;
        if (smac_world_step(w, x, y, dir, &nx, &ny)) continue;
        tile = smac_world_tile_at_const(w, nx, ny);
        if (tile && tile->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX) return 1;
    }
    return 0;
}

int smac_sim_tile_passable_for_triad(const smac_world *w, int32_t x, int32_t y,
                                    const smac_sim_tile *t, uint8_t triad)
{
    if (triad == 2) return 1;
    if (triad == 0)
        return (t->items & SMAC_ITEM_BASE) || t->altitude_level > SMAC_MAP_SEA_LEVEL_MAX;
    if (triad == 1)
        return t->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX ||
               ((t->items & SMAC_ITEM_BASE) && coords_is_coastal(w, x, y));
    return 0;
}

static size_t base_index_at(const smac_world *w, int32_t x, int32_t y)
{
    uint32_t id;
    size_t i;
    if (!smac_world_find_base_at(w, x, y, &id) && !smac_sim_find_base_index(w, id, &i))
        return i;
    return w->base_count;
}

static size_t friendly_base_at_unit(const smac_world *w, const smac_sim_unit *u)
{
    size_t i = base_index_at(w, u->x, u->y);
    return i < w->base_count && w->bases[i].faction_id == u->faction_id ? i : w->base_count;
}

static int friendly_landing_site(const smac_world *w, int32_t x, int32_t y, uint8_t fac)
{
    size_t i = base_index_at(w, x, y);
    if (i < w->base_count) {
        uint8_t owner = w->bases[i].faction_id;
        return owner == fac || smac_sim_is_pact(w, fac, owner);
    }
    const smac_sim_tile *t = smac_world_tile_at_const(w, x, y);
    return t && (t->items & SMAC_ITEM_AIRBASE) &&
           (t->owner == (int8_t)fac ||
            (t->owner > 0 && smac_sim_is_pact(w, fac, (uint8_t)t->owner)));
}

static const smac_chassis *unit_chassis(const smac_world *w, const smac_sim_proto *p)
{
    return w->rules && w->rules->chassis && p->chassis_id < w->rules->chassis_count
        ? &w->rules->chassis[p->chassis_id] : NULL;
}

static int transport_has_room(const smac_world *w, const smac_sim_unit *transport,
                              const smac_sim_unit *passenger)
{
    return smac_sim_transport_can_carry(w, transport, passenger) &&
           smac_sim_transport_load_count(w, transport->id) <
           smac_sim_transport_capacity(w, transport);
}

static uint32_t transport_at(const smac_world *w, const smac_sim_unit *passenger,
                             int32_t x, int32_t y)
{
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *t = &w->units[i];
        if (t->x == x && t->y == y && transport_has_room(w, t, passenger)) return t->id;
    }
    return 0;
}

void smac_sim_kill_unit(smac_world *w, smac_sim_unit *u)
{
    if (!u->alive) return;
    u->alive = 0;
    int call_elim = u->faction_id > 0 && u->proto_id < w->proto_count &&
                    w->protos[u->proto_id].plan == 8;
    u->transport_id = 0;
    const smac_sim_tile *tile = smac_world_tile_at_const(w, u->x, u->y);
    int landing = friendly_landing_site(w, u->x, u->y, u->faction_id);
    int open_water = tile && !(tile->items & SMAC_ITEM_BASE) &&
                     tile->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX;
    for (size_t i = 0; i < w->unit_count; ++i) {
        smac_sim_unit *p = &w->units[i];
        if (!p->alive || p->transport_id != u->id) continue;
        p->transport_id = landing ? 0 : transport_at(w, p, u->x, u->y);
        if (p->transport_id || landing) p->air_turns_out = 0;
        else if (open_water) smac_sim_kill_unit(w, p);
    }
    smac_sim_refresh_unit_tile_flag(w, u->x, u->y);
    int16_t home = u->home_base_id;
    if (home >= 0 && (size_t)home < w->base_count && w->bases[home].alive)
        smac_sim_recalc_base(w, (size_t)home);
    uint32_t bid;
    size_t bi;
    if (!smac_world_find_base_at(w, u->x, u->y, &bid) &&
        !smac_sim_find_base_index(w, bid, &bi) &&
        (home < 0 || bi != (size_t)home))
        smac_sim_recalc_base(w, bi);
    if (call_elim) smac_sim_check_eliminations(w);
}

static int has_enemy_adjacent(const smac_world *w, int32_t x, int32_t y, uint8_t my_fac)
{
    for (smac_dir dir = SMAC_DIR_N; dir < SMAC_DIR_COUNT; ++dir) {
        int32_t nx, ny;
        if (smac_world_step(w, x, y, dir, &nx, &ny)) continue;
        const smac_sim_tile *tile = smac_world_tile_at_const(w, nx, ny);
        if (!tile || tile->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX) continue;
        for (size_t i = 0; i < w->unit_count; ++i) {
            const smac_sim_unit *u = &w->units[i];
            if (u->alive && !u->transport_id && u->faction_id != my_fac &&
                u->x == nx && u->y == ny && !smac_sim_is_pact(w, my_fac, u->faction_id) &&
                u->proto_id < w->proto_count && w->protos[u->proto_id].triad == 0 &&
                (w->protos[u->proto_id].offense > 0 ||
                 w->protos[u->proto_id].is_psi_weapon)) return 1;
        }
    }
    return 0;
}

void smac_sim_set_default_production(const smac_world *w, smac_sim_base *b);
static void open_supply_pod(smac_world *w, uint8_t fac, int32_t x, int32_t y, uint8_t *out_pod);
static const smac_sim_tile *worked_tile(const smac_world *w, const smac_sim_base *b,
                                        uint8_t slot);
static int32_t sat_add_i32(int32_t a, int32_t b);

static void clear_unit_order(smac_world *w, smac_sim_unit *u)
{
    int was_convoying = smac_sim_is_convoy_order(u->order);
    u->order = SMAC_ORDER_NONE;
    u->terraform_turns = 0;
    int16_t home = u->home_base_id;
    if (was_convoying && home >= 0 && (size_t)home < w->base_count && w->bases[home].alive)
        smac_sim_recalc_base(w, (size_t)home);
}

static void cancel_illegal_convoys(smac_world *w)
{
    for (size_t i = 0; i < w->unit_count; ++i) {
        smac_sim_unit *u = &w->units[i];
        if (u->alive && smac_sim_is_convoy_order(u->order) &&
            !smac_sim_convoy_tile_legal(w, u, u->order, NULL)) clear_unit_order(w, u);
    }
}

static void wake_sentries_around(smac_world *w, int32_t x, int32_t y, uint8_t moving_fac)
{
    for (size_t i = 0; i < w->unit_count; ++i) {
        smac_sim_unit *u = &w->units[i];
        if (u->alive && u->order == SMAC_ORDER_SENTRY && u->faction_id != moving_fac &&
            smac_sim_distance(w, u->x, u->y, x, y) <= 1 &&
            !smac_sim_is_pact(w, u->faction_id, moving_fac))
            clear_unit_order(w, u);
    }
}

static void recalc_base_at(smac_world *w, int32_t x, int32_t y)
{
    uint32_t bid;
    size_t bi;
    if (!smac_world_find_base_at(w, x, y, &bid) && !smac_sim_find_base_index(w, bid, &bi))
        smac_sim_recalc_base(w, bi);
}

static int land_zoc_applies(const smac_world *w, const smac_sim_unit *u,
                            const smac_sim_proto *p)
{
    if (p->triad != 0 || (smac_sim_unit_abilities(w, u) & SMAC_ABIL_CLOAKING)) return 0;
    if (p->offense != 0) return 1;
    return !smac_sim_is_probe(w, p);
}

void smac_sim_recalc_commerce_group(smac_world *w, uint8_t fac)
{
    if (!fac || fac >= SMAC_SIM_MAX_FACTIONS) return;
    smac_sim_recalc_faction_bases(w, fac);
    for (uint8_t other = 1; other < SMAC_SIM_MAX_FACTIONS; ++other) {
        if (other != fac && w->factions[other].active &&
            (smac_world_diplo_flags(w, fac, other) &
             (SMAC_DIPLO_TREATY | SMAC_DIPLO_PACT)))
            smac_sim_recalc_faction_bases(w, other);
    }
}

static void sync_datalinks_for_faction(smac_world *w, uint8_t fac);
static int faction_has_tech(const smac_world *w, uint8_t fac, int32_t preq);

void smac_sim_transfer_base(smac_world *w, size_t bi, uint8_t new_fac)
{
    smac_sim_base *base = &w->bases[bi];
    uint8_t old_fac = base->faction_id;
    int32_t x = base->x, y = base->y;
    base->faction_id = new_fac;
    for (uint8_t slot = 0; slot < SMAC_SIM_BASE_RADIUS_TILES; ++slot) {
        int32_t dx, dy;
        smac_sim_base_radius_offset(slot, &dx, &dy);
        smac_sim_tile *t = smac_world_tile_at(w, x + dx, y + dy);
        if (!t) continue;
        if (slot != 0 && t->owner != (int8_t)old_fac) continue;
        int shared = 0;
        for (size_t j = 0; slot != 0 && j < w->base_count && !shared; ++j) {
            const smac_sim_base *other = &w->bases[j];
            if (!other->alive || other->faction_id != old_fac) continue;
            for (uint8_t s = 0; s < SMAC_SIM_BASE_RADIUS_TILES; ++s) {
                if (t == worked_tile(w, other, s)) {
                    shared = 1;
                    break;
                }
            }
        }
        if (shared) continue;
        t->owner = (int8_t)new_fac;
        if (t->items & SMAC_ITEM_SENSOR)
            smac_sim_reveal_around(w, x + dx, y + dy, 2, new_fac);
        for (size_t j = 0; j < w->base_count; ++j) {
            smac_sim_base *other = &w->bases[j];
            if (!other->alive || other->faction_id == new_fac) continue;
            uint32_t previous_mask = other->worked_mask;
            for (uint8_t s = 0; s < SMAC_SIM_BASE_RADIUS_TILES; ++s) {
                uint32_t bit = UINT32_C(1) << s;
                if ((other->worked_mask & bit) && t == worked_tile(w, other, s))
                    other->worked_mask &= ~bit;
            }
            if (other->worked_mask != previous_mask) {
                smac_sim_adjust_workers(w, j);
                smac_sim_recalc_base(w, j);
            }
        }
    }
    for (size_t j = 0; j < w->unit_count; ++j) {
        smac_sim_unit *u = &w->units[j];
        if (u->home_base_id == (int16_t)bi && u->faction_id != new_fac) {
            u->home_base_id = -1;
            if (smac_sim_is_convoy_order(u->order)) clear_unit_order(w, u);
        }
    }
    if (!smac_sim_base_can_build(w, base, base->prod_is_facility, base->prod_id))
        smac_sim_set_default_production(w, base);
    smac_sim_auto_assign_workers(w, bi);
    cancel_illegal_convoys(w);
    sync_datalinks_for_faction(w, new_fac);
    smac_sim_recalc_commerce_group(w, new_fac);
    smac_sim_recalc_commerce_group(w, old_fac);
    smac_sim_reveal_around(w, x, y, 2, new_fac);
}

int smac_world_attack_unit(smac_world *w, uint32_t unit_id, smac_dir dir,
                           int use_nerve_gas, smac_combat_result *combat_out)
{
    size_t i, bi;
    if (smac_sim_find_unit_index(w, unit_id, &i)) return -1;
    smac_sim_unit *u = &w->units[i];
    uint8_t fac = u->faction_id;
    int32_t ox = u->x, oy = u->y, nx, ny;
    if (fac != w->active_faction || u->moves_thirds <= 0 ||
        u->proto_id >= w->proto_count || smac_sim_proto_is_fungal_tower(w, u->proto_id) ||
        smac_world_step(w, ox, oy, dir, &nx, &ny))
        return -1;
    if (nx == ox && ny == oy) return -1;
    if (nx > INT16_MAX || ny > INT16_MAX) return -1;
    const smac_sim_proto *ap = &w->protos[u->proto_id];
    const smac_sim_tile *src = smac_world_tile_at_const(w, ox, oy);
    smac_sim_tile *dst = smac_world_tile_at(w, nx, ny);
    if (!src || !dst) return -1;

    int has_any_enemy = 0, has_friendly_unit = 0;
    for (size_t j = 0; j < w->unit_count; ++j) {
        const smac_sim_unit *e = &w->units[j];
        if (!e->alive || e->x != nx || e->y != ny) continue;
        if (e->faction_id == fac || smac_sim_is_pact(w, fac, e->faction_id))
            has_friendly_unit = 1;
        else if (!e->transport_id)
            has_any_enemy = 1;
    }
    size_t defender = smac_sim_strongest_enemy(w, nx, ny, fac, u, use_nerve_gas);
    if (has_any_enemy && defender == w->unit_count) return -1;
    int attack = defender != w->unit_count;
    if (use_nerve_gas &&
        (!attack || !smac_sim_nerve_gas_allowed(ap, &w->units[defender], use_nerve_gas)))
        return -1;

    uint32_t base_id;
    smac_sim_base *base = NULL;
    if (!smac_world_find_base_at(w, nx, ny, &base_id) &&
        !smac_sim_find_base_index(w, base_id, &bi)) base = &w->bases[bi];
    int capture = base && base->faction_id != fac &&
                  !smac_sim_is_pact(w, fac, base->faction_id);
    uint8_t def_fac = attack ? w->units[defender].faction_id : 0;
    uint8_t old_base_fac = capture ? base->faction_id : 0;
    uint32_t att_abil = smac_sim_unit_abilities(w, u);
    if ((attack || capture) && ap->triad == 0 &&
        (att_abil & SMAC_ABIL_HEAVY_ARTILLERY)) return -1;
    if ((attack || capture) &&
        (smac_sim_is_planet_buster(w, ap) || smac_sim_is_special_payload_missile(w, ap)))
        return -1;
    int open_water = dst->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX &&
                     !(dst->items & SMAC_ITEM_BASE);
    int passable = smac_sim_tile_passable_for_triad(w, nx, ny, dst, ap->triad);
    uint32_t boarding = 0;
    if (!attack && !capture && !(dst->items & SMAC_ITEM_BASE) && (!passable || open_water))
        boarding = transport_at(w, u, nx, ny);
    if (!boarding && !passable) return -1;
    if (u->transport_id && ap->triad == 0 && (attack || capture) &&
        (!(att_abil & SMAC_ABIL_AMPHIBIOUS) || !coords_is_coastal(w, nx, ny)))
        return -1;
    if (capture && !attack && ap->triad == 2) return -1;
    int32_t rate = smac_sim_rule_i32(w->rules, 0, 0, 3);
    if (rate < 1) rate = 1;
    int64_t cost = rate;
    if (attack || capture) {
        if (ap->offense <= 0 && !ap->is_psi_weapon) return -1;
    } else {
        if (!u->transport_id && !boarding && land_zoc_applies(w, u, ap) &&
            !(src->items & SMAC_ITEM_BASE) && !(dst->items & SMAC_ITEM_BASE) &&
            src->altitude_level > SMAC_MAP_SEA_LEVEL_MAX && !open_water &&
            has_enemy_adjacent(w, ox, oy, fac) && has_enemy_adjacent(w, nx, ny, fac) &&
            !has_friendly_unit) return -1;
        uint32_t tube_end = SMAC_ITEM_MAGTUBE | SMAC_ITEM_BASE;
        int fungus = ap->triad < 2 && (dst->items & SMAC_ITEM_FUNGUS);
        int rocky = ap->triad == 0 && dst->rockiness >= 2 && ap->speed < 3 &&
                    !(att_abil & SMAC_ABIL_ANTIGRAV);
        if (boarding) cost = rate;
        else if (ap->triad == 0 && (src->items & tube_end) && (dst->items & tube_end) &&
            ((src->items | dst->items) & SMAC_ITEM_MAGTUBE)) cost = 0;
        else if (ap->triad == 0 && (src->items & dst->items & SMAC_ITEM_ROAD)) cost = 1;
        else if (fungus && smac_sim_faction_has_project(w, fac, "Xenoempathy Dome")) cost = 1;
        else if (rocky || (fungus &&
                 !smac_sim_faction_has_tech(w, fac, (int16_t)smac_sim_rule_tech_idx(w->rules, 50)))) {
            cost = 2LL * rate;
            if (u->moves_thirds < cost) {
                if (u->moves_thirds < u->max_moves_thirds) return -1;
                if (u->moves_thirds == u->max_moves_thirds) cost = u->moves_thirds;
            }
        }
    }
    smac_combat_result local_combat;
    smac_combat_result *cr = combat_out ? combat_out : &local_combat;
    *cr = (smac_combat_result){0};
    clear_unit_order(w, u);
    u->state_flags |= SMAC_UNIT_FLAG_MOVED;
    if (attack) {
        smac_sim_resolve_combat(w, i, defender, nx, ny, use_nerve_gas, cr);
        const smac_chassis *ch = unit_chassis(w, ap);
        if (ch && ch->missile) {
            smac_sim_kill_unit(w, u);
            cr->attacker_hp_left = 0;
        }
    }
    if (attack && def_fac && !(cr->captured_unit && !cr->rounds))
        smac_sim_on_hostile_act(w, fac, def_fac);
    if (attack && use_nerve_gas) smac_sim_record_atrocity(w, fac, def_fac, 0);
    u->moves_thirds -= (int16_t)(cost > u->moves_thirds ? u->moves_thirds : cost);
    if (attack && (!u->alive || (ap->triad == 2 && capture) ||
                   smac_sim_strongest_enemy(w, nx, ny, fac, NULL, 0) != w->unit_count)) {
        recalc_base_at(w, ox, oy);
        recalc_base_at(w, nx, ny);
        return 0;
    }
    u->x = (int16_t)nx;
    u->y = (int16_t)ny;
    u->transport_id = boarding;
    if (capture) {
        size_t old_bases = 1;
        for (size_t j = 0; j < w->base_count; ++j) {
            if (j != bi && w->bases[j].alive && w->bases[j].faction_id == old_base_fac)
                ++old_bases;
        }
        int32_t old_ec = w->factions[old_base_fac].energy_credits;
        int32_t loot = old_ec > 0 ? (int32_t)((int64_t)old_ec / (int64_t)old_bases) : 0;
        if (base->pop_size > 1) {
            if (attack && use_nerve_gas)
                base->pop_size = (uint8_t)(base->pop_size / 2 > 1 ? base->pop_size / 2 : 1);
            else
                --base->pop_size;
        }
        if (loot > 0) {
            w->factions[old_base_fac].energy_credits -= loot;
            w->factions[fac].energy_credits = sat_add_i32(w->factions[fac].energy_credits, loot);
            cr->energy_loot = sat_add_i32(cr->energy_loot, loot);
        }
        smac_sim_transfer_base(w, bi, fac);
        if (old_base_fac > 0 && smac_sim_faction_has_mod(w, fac, "TECHSTEAL") &&
            w->rules && w->rules->techs) {
            for (size_t t = 0; t < 128 && t < w->rules->tech_count; ++t) {
                if (faction_has_tech(w, old_base_fac, (int32_t)t) &&
                    !faction_has_tech(w, fac, (int32_t)t)) {
                    smac_sim_grant_tech(w, fac, (int32_t)t);
                    break;
                }
            }
        }
        cr->base_captured = 1;
    }
    if (capture && old_base_fac &&
        !(attack && old_base_fac == def_fac && !(cr->captured_unit && !cr->rounds)))
        smac_sim_on_hostile_act(w, fac, old_base_fac);
    if (capture && attack && use_nerve_gas && old_base_fac && old_base_fac != def_fac &&
        !w->council.charter_repealed) {
        w->factions[fac].diplo_flags[old_base_fac] |= SMAC_DIPLO_ATROCITY_VICTIM;
        w->factions[old_base_fac].diplo_flags[fac] |= SMAC_DIPLO_ATROCITY_VICTIM;
        w->factions[old_base_fac].attitude[fac] = -100;
    }
    if (capture) {
        smac_sim_check_corner_foil(w);
        smac_sim_check_eliminations_by(w, fac);
    }
    int landing = friendly_landing_site(w, nx, ny, fac);
    if (ap->triad == 2 && (landing || boarding)) u->air_turns_out = 0;
    if (smac_sim_transport_capacity(w, u)) {
        for (size_t j = 0; j < w->unit_count; ++j) {
            smac_sim_unit *p = &w->units[j];
            if (!p->alive || p->transport_id != u->id) continue;
            p->x = u->x;
            p->y = u->y;
            p->state_flags |= SMAC_UNIT_FLAG_MOVED;
            if (landing && p->proto_id < w->proto_count && w->protos[p->proto_id].triad == 2)
                p->air_turns_out = 0;
        }
    }
    smac_sim_refresh_unit_tile_flag(w, ox, oy);
    smac_sim_refresh_unit_tile_flag(w, nx, ny);
    smac_sim_reveal_around(w, nx, ny, smac_sim_unit_sight_radius(w, u), fac);
    wake_sentries_around(w, nx, ny, fac);
    if (!boarding && (dst->items & SMAC_ITEM_MONOLITH)) {
        if (!smac_sim_proto_is_ogre(w, u->proto_id)) u->hp = u->max_hp;
        if (!(u->state_flags & SMAC_UNIT_FLAG_MONOLITH) && u->morale < 6) {
            ++u->morale;
            if (u->morale == 6 && ap->speed > 0) {
                int32_t max_mv = smac_sim_unit_max_moves_thirds(w, u);
                if (max_mv < 0) max_mv = 0;
                u->max_moves_thirds = (int16_t)(max_mv > INT16_MAX ? INT16_MAX : max_mv);
            }
            u->state_flags |= SMAC_UNIT_FLAG_MONOLITH;
        }
    }
    if (fac >= 1 && (dst->items & SMAC_ITEM_SUPPLY_POD)) {
        uint8_t outcome;
        open_supply_pod(w, fac, nx, ny, &outcome);
        cr->pod_outcome = outcome;
    }
    recalc_base_at(w, ox, oy);
    recalc_base_at(w, nx, ny);
    if (capture && smac_sim_faction_has_project(w, fac, "Empath Guild"))
        smac_sim_update_contacts(w);
    else
        smac_sim_update_contacts_near(w, fac, nx, ny, smac_sim_unit_sight_radius(w, u));
    return 0;
}

int smac_world_move_unit(smac_world *w, uint32_t unit_id, smac_dir dir,
                         smac_combat_result *combat_out)
{
    return smac_world_attack_unit(w, unit_id, dir, 0, combat_out);
}

void smac_sim_set_default_production(const smac_world *w, smac_sim_base *b)
{
    b->prod_is_facility = 0;
    if (smac_sim_base_can_build(w, b, 0, 2)) {
        b->prod_id = 2;
        return;
    }
    if (smac_sim_base_can_build(w, b, 0, 0)) {
        b->prod_id = 0;
        return;
    }
    for (size_t id = 0; id < w->proto_count; ++id) {
        if (smac_sim_base_can_build(w, b, 0, (uint16_t)id)) {
            b->prod_id = (uint16_t)id;
            return;
        }
    }
    if (w->rules && w->rules->facilities) {
        for (uint16_t id = 0; id < 128 && id < w->rules->facility_count; ++id) {
            if (!w->rules->facilities[id].is_project && smac_sim_base_can_build(w, b, 1, id)) {
                b->prod_is_facility = 1;
                b->prod_id = id;
                return;
            }
        }
        for (uint16_t id = 0; id < 128 && id < w->rules->facility_count; ++id) {
            if (smac_sim_base_can_build(w, b, 1, id)) {
                b->prod_is_facility = 1;
                b->prod_id = id;
                return;
            }
        }
    }
    b->prod_id = 0;
}

static int pick_faction_base_name(const smac_world *w, uint8_t fac, int is_sea,
                                  char *out, size_t cap)
{
    const smac_faction *rf = smac_sim_faction_rules(w, fac);
    if (!rf) return 0;
    for (int water = is_sea; water >= 0; --water) {
        char (*candidates)[SMAC_RULES_MAX_NAME] =
            water ? rf->water_base_names : rf->base_names;
        size_t count = water ? rf->water_base_name_count : rf->base_name_count;
        if (!candidates) continue;
        for (size_t k = 0; k < count; ++k) {
            if (!candidates[k][0]) continue;
            snprintf(out, cap, "%s", candidates[k]);
            size_t j = 0;
            for (; j < w->base_count; ++j) {
                if (w->bases[j].alive && strcmp(out, w->bases[j].name) == 0)
                    break;
            }
            if (j == w->base_count) return 1;
        }
    }
    return 0;
}

int smac_world_found_base(smac_world *w, uint32_t unit_id, const char *name_opt,
                          uint32_t *out_base_id)
{
    size_t i;
    if (smac_sim_find_unit_index(w, unit_id, &i) || w->base_count >= SMAC_SIM_MAX_BASES)
        return -1;
    smac_sim_unit *u = &w->units[i];
    uint8_t fac = u->faction_id;
    if (!fac || fac >= SMAC_SIM_MAX_FACTIONS || fac != w->active_faction ||
        u->proto_id >= w->proto_count) return -1;
    const smac_sim_proto *p = &w->protos[u->proto_id];
    const smac_sim_tile *t = smac_world_tile_at_const(w, u->x, u->y);
    if (!t) return -1;
    int is_sea = t->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX;
    if (u->transport_id || u->moves_thirds <= 0 || p->plan != 8 ||
        p->triad > 1 || is_sea != p->triad)
        return -1;
    if (smac_sim_strongest_enemy(w, u->x, u->y, fac, NULL, 0) != w->unit_count) return -1;
    for (size_t j = 0; j < w->base_count; ++j) {
        const smac_sim_base *b = &w->bases[j];
        if (b->alive && smac_sim_distance(w, u->x, u->y, b->x, b->y) <= 1) return -1;
    }
    smac_sim_faction *f = &w->factions[fac];
    char name[SMAC_SIM_NAME_BYTES];
    if (!name_opt || !*name_opt) {
        if (!pick_faction_base_name(w, fac, is_sea, name, sizeof(name)))
            snprintf(name, sizeof(name), "%s Base %u", f->file_stem,
                     (unsigned)(f->bases_founded + 1));
        name_opt = name;
    }
    uint32_t id;
    uint8_t pop = smac_sim_faction_has_project(w, fac, "Planetary Transit System") ? 3 : 1;
    if (smac_sim_add_base(w, fac, u->x, u->y, name_opt, pop, &id)) return -1;
    smac_sim_cancel_illegal_terraforms(w, u->x, u->y);
    cancel_illegal_convoys(w);
    smac_sim_kill_unit(w, &w->units[i]);
    ++f->bases_founded;
    smac_sim_base *b = &w->bases[w->base_count - 1];
    smac_sim_set_default_production(w, b);
    smac_sim_update_contacts_near(w, fac, b->x, b->y, 2);
    smac_sim_recalc_commerce_group(w, fac);
    if (out_base_id) *out_base_id = id;
    return 0;
}

static int faction_has_tech(const smac_world *w, uint8_t fac, int32_t preq)
{
    if (preq == SMAC_PREQ_NONE) return 1;
    if (preq < 0 || preq >= 128 || fac >= SMAC_SIM_MAX_FACTIONS) return 0;
    return (w->factions[fac].tech_mask[preq / 64] & (UINT64_C(1) << (preq % 64))) != 0;
}

static int research_target_available(const smac_world *w, uint8_t fac, int32_t t)
{
    return t >= 0 && t < 128 && (size_t)t < w->rules->tech_count &&
           (!faction_has_tech(w, fac, t) || smac_sim_is_transcendent_thought(w, t)) &&
           faction_has_tech(w, fac, w->rules->techs[t].preq1_idx) &&
           faction_has_tech(w, fac, w->rules->techs[t].preq2_idx);
}

int smac_world_can_research(const smac_world *w, uint8_t faction_id, int32_t tech_idx)
{
    return w && w->rules && w->rules->techs && faction_id > 0 &&
           faction_id < SMAC_SIM_MAX_FACTIONS && w->factions[faction_id].active &&
           research_target_available(w, faction_id, tech_idx);
}

int smac_world_set_research(smac_world *w, uint8_t faction_id, int32_t tech_idx)
{
    if (!w || faction_id != w->active_faction ||
        !smac_world_can_research(w, faction_id, tech_idx)) return -1;
    w->factions[faction_id].research_target = tech_idx;
    return 0;
}

static int32_t pick_research_target(const smac_world *w, uint8_t fac)
{
    if (!w->rules || !w->rules->techs) return -1;
    for (int32_t t = 0; t < 128 && (size_t)t < w->rules->tech_count; ++t)
        if (!faction_has_tech(w, fac, t) && research_target_available(w, fac, t)) return t;
    for (int32_t t = 0; t < 128 && (size_t)t < w->rules->tech_count; ++t)
        if (research_target_available(w, fac, t)) return t;
    return -1;
}

static void grant_tech(smac_world *w, uint8_t fac, int32_t t)
{
    if (faction_has_tech(w, fac, t)) return;
    smac_sim_faction *f = &w->factions[fac];
    f->tech_mask[t / 64] |= UINT64_C(1) << (t % 64);
    if (w->rules && w->rules->techs && (size_t)t < w->rules->tech_count &&
        (w->rules->techs[t].flags & 0x008u) && w->tiles) {
        for (size_t i = 0; i < w->tile_count; ++i)
            w->tiles[i].visibility_mask |= (uint8_t)(1u << fac);
    }
    ++f->tech_count;
    if (f->research_target == t) f->research_target = pick_research_target(w, fac);

    uint8_t default_specialist = smac_sim_default_specialist(w, fac);
    for (size_t i = 0; i < w->base_count; ++i) {
        smac_sim_base *b = &w->bases[i];
        if (!b->alive || b->faction_id != fac) continue;
        (void)smac_sim_grant_faction_facilities(w, i, 1);
        for (uint8_t s = 0; s < b->specialist_count; ++s) {
            if (smac_sim_specialist_legal(w, fac, b->specialist_types[s])) continue;
            b->specialist_types[s] = default_specialist;
        }
        smac_sim_recalc_base(w, i);
        if (!smac_sim_base_can_build(w, b, b->prod_is_facility, b->prod_id))
            smac_sim_set_default_production(w, b);
    }
    if (smac_sim_faction_has_mod(w, fac, "FREEABIL")) {
        for (size_t i = 0; i < w->unit_count; ++i) {
            smac_sim_unit *u = &w->units[i];
            if (!u->alive || u->faction_id != fac) continue;
            int32_t mv = smac_sim_unit_max_moves_thirds(w, u);
            if (mv < 0) mv = 0;
            if (mv > INT16_MAX) mv = INT16_MAX;
            u->max_moves_thirds = (int16_t)mv;
            if (u->moves_thirds > u->max_moves_thirds) u->moves_thirds = u->max_moves_thirds;
        }
    }
}

static void sync_datalinks_tech(smac_world *w, int32_t tech)
{
    for (unsigned iter = 0; iter < SMAC_SIM_MAX_FACTIONS; ++iter) {
        unsigned holders = 0;
        int changed = 0;
        for (uint8_t other = 1; other < SMAC_SIM_MAX_FACTIONS; ++other)
            if (w->factions[other].active && faction_has_tech(w, other, tech))
                ++holders;
        for (uint8_t fac = 1; fac < SMAC_SIM_MAX_FACTIONS; ++fac) {
            if (!w->factions[fac].active || w->factions[fac].eliminated ||
                faction_has_tech(w, fac, tech)) continue;
            int qualified = holders >= 3 &&
                smac_sim_faction_has_project(w, fac, "Planetary Datalinks");
            if (!qualified) {
                int32_t share_need = smac_sim_faction_mod_i32(w, fac, "SHARETECH", 0);
                int32_t need = share_need;
                int require_infiltration = smac_sim_faction_has_mod(w, fac, "TECHSHARE");
                if (share_need <= 0) {
                    int32_t ts_need = smac_sim_faction_mod_i32(w, fac, "TECHSHARE", 0);
                    need = ts_need;
                    require_infiltration = 1;
                }
                if (need > 0) {
                    int32_t count = 0;
                    for (uint8_t other = 1; other < SMAC_SIM_MAX_FACTIONS; ++other)
                        if (other != fac && w->factions[other].active &&
                            !w->factions[other].eliminated && faction_has_tech(w, other, tech) &&
                            (!require_infiltration || smac_world_has_infiltration(w, fac, other)))
                            ++count;
                    qualified = count >= need;
                }
            }
            if (qualified) {
                grant_tech(w, fac, tech);
                changed = 1;
            }
        }
        if (!changed) break;
    }
}

void smac_sim_sync_tech_share(smac_world *w, uint8_t fac)
{
    if (!w || !w->rules || !w->rules->techs || !fac || fac >= SMAC_SIM_MAX_FACTIONS ||
        !w->factions[fac].active || w->factions[fac].eliminated) return;
    if (!smac_sim_faction_has_project(w, fac, "Planetary Datalinks") &&
        smac_sim_faction_mod_i32(w, fac, "SHARETECH", 0) <= 0 &&
        smac_sim_faction_mod_i32(w, fac, "TECHSHARE", 0) <= 0) return;
    for (int32_t t = 0; t < 128 && (size_t)t < w->rules->tech_count; ++t)
        if (!faction_has_tech(w, fac, t)) sync_datalinks_tech(w, t);
}

static void sync_datalinks_for_faction(smac_world *w, uint8_t fac)
{
    smac_sim_sync_tech_share(w, fac);
}

void smac_sim_grant_tech(smac_world *w, uint8_t fac, int32_t tech)
{
    if (fac >= SMAC_SIM_MAX_FACTIONS || tech < 0 || tech >= 128) return;
    grant_tech(w, fac, tech);
    sync_datalinks_tech(w, tech);
}

static int any_faction_has_tech(const smac_world *w, int32_t tech)
{
    for (uint8_t fac = 1; fac < SMAC_SIM_MAX_FACTIONS; ++fac)
        if (w->factions[fac].active && faction_has_tech(w, fac, tech)) return 1;
    return 0;
}

static void maybe_grant_secrets_bonus(smac_world *w, uint8_t fac, int32_t tech, int known_before)
{
    if (known_before || !w->rules || !w->rules->techs || tech < 0 ||
        (size_t)tech >= w->rules->tech_count || !(w->rules->techs[tech].flags & 0x001u)) return;

    int32_t saved_target = w->factions[fac].research_target;
    int32_t bonus = -1;
    if (smac_world_ai_choose_research(w, fac, &bonus) != 0 ||
        !research_target_available(w, fac, bonus) || faction_has_tech(w, fac, bonus))
        bonus = pick_research_target(w, fac);
    w->factions[fac].research_target = saved_target;
    if (bonus >= 0 && !faction_has_tech(w, fac, bonus)) {
        smac_sim_grant_tech(w, fac, bonus);
        if (!research_target_available(w, fac, w->factions[fac].research_target))
            w->factions[fac].research_target = pick_research_target(w, fac);
    }
}

static int64_t research_cost(const smac_sim_faction *f, int64_t rate)
{
    int64_t count = (int64_t)f->tech_count + 1;
    if (count > (100LL * INT32_MAX) / (10LL * rate) / count)
        return (int64_t)INT32_MAX + 1;
    int64_t cost = (10LL * count * count * rate + 99) / 100;
    return cost < 10 ? 10 : cost;
}

static int64_t scaled_research_cost(const smac_world *w, uint8_t fac, int64_t rate,
                                    int32_t res_rating)
{
    int64_t cost = research_cost(&w->factions[fac], rate);
    cost = (cost * (10 - res_rating) + 5) / 10;
    int32_t techcost_pct = smac_sim_faction_mod_i32(w, fac, "TECHCOST", 100);
    if (techcost_pct < 10) techcost_pct = 10;
    if (techcost_pct > 500) techcost_pct = 500;
    if (techcost_pct != 100) cost = (cost * techcost_pct + 50) / 100;
    return cost < 1 ? 1 : cost;
}

static int base_is_coastal(const smac_world *w, const smac_sim_base *b)
{
    return coords_is_coastal(w, b->x, b->y);
}

static void base_set_facility(smac_sim_base *b, uint16_t id)
{
    if (id < 128) b->facilities_mask[id / 64] |= UINT64_C(1) << (id % 64);
}

static unsigned char ascii_lower(unsigned char c)
{
    return c >= 'A' && c <= 'Z' ? (unsigned char)(c + ('a' - 'A')) : c;
}

static int ascii_contains(const char *hay, const char *needle)
{
    if (!hay || !needle) return 0;
    for (;; ++hay) {
        const char *h = hay;
        const char *n = needle;
        while (*h && *n && ascii_lower((unsigned char)*h) == ascii_lower((unsigned char)*n)) {
            ++h;
            ++n;
        }
        if (!*n) return 1;
        if (!*hay) return 0;
    }
}

static int is_stockpile_energy(const smac_rules *r, uint16_t id)
{
    return r && r->facilities && id < r->facility_count &&
           !r->facilities[id].is_project && r->facilities[id].cost == 0 &&
           ascii_contains(r->facilities[id].name, "Stockpile Energy");
}

enum { SATELLITE_LIMIT = 64 };

static size_t satellite_offset(const char *name)
{
    if (strcmp(name, "Sky Hydroponics Lab") == 0) return offsetof(smac_sim_faction, sat_hydro);
    if (strcmp(name, "Nessus Mining Station") == 0) return offsetof(smac_sim_faction, sat_nessus);
    if (strcmp(name, "Orbital Power Transmitter") == 0) return offsetof(smac_sim_faction, sat_power);
    if (strcmp(name, "Orbital Defense Pod") == 0) return offsetof(smac_sim_faction, sat_defense);
    return SIZE_MAX;
}

static uint8_t *satellite_count(smac_sim_faction *f, const char *name)
{
    size_t offset = satellite_offset(name);
    return offset == SIZE_MAX ? NULL : (uint8_t *)((unsigned char *)f + offset);
}

int smac_sim_base_can_build(const smac_world *w, const smac_sim_base *b,
                            uint8_t is_facility, uint16_t item_id)
{
    if (!w || !b || b->faction_id >= SMAC_SIM_MAX_FACTIONS) return 0;
    uint16_t id = item_id;
    /* SMAC/SMAX allows land and air units at any base (e.g. ocean Scout Patrol garrisons). Only sea units require a coastal or ocean base. */
    if (!is_facility) {
        if (id >= w->proto_count) return 0;
        const smac_sim_proto *p = &w->protos[id];
        return p->active && (id < 64 || id / 64 == b->faction_id) &&
               !(p->obsolete_mask & (1u << b->faction_id)) &&
               faction_has_tech(w, b->faction_id, p->preq_tech) &&
               (p->triad != 1 || base_is_coastal(w, b));
    }
    if (!w->rules || !w->rules->facilities || id >= 128 ||
        id >= w->rules->facility_count) return 0;
    if (!faction_has_tech(w, b->faction_id, w->rules->facilities[id].preq_idx)) return 0;
    size_t sat_offset = satellite_offset(w->rules->facilities[id].name);
    if (sat_offset != SIZE_MAX) {
        const unsigned char *f = (const unsigned char *)&w->factions[b->faction_id];
        return f[sat_offset] < SATELLITE_LIMIT &&
               (smac_sim_base_has_facility_named(w, b, "Aerospace Complex") ||
                smac_sim_faction_has_project(w, b->faction_id, "Space Elevator"));
    }
    if (smac_sim_base_has_facility(b, id)) return 0;
    if (ascii_contains(w->rules->facilities[id].name, "Subspace Generator")) {
        int32_t min_pop = smac_sim_rule_i32(w->rules, 70, 0, 10);
        if (min_pop < 1) min_pop = 1;
        if (!(w->game_rules & SMAC_RULE_VICTORY_TRANSCENDENCE) ||
            !smac_sim_faction_is_alien(w, b->faction_id) ||
            (int32_t)b->pop_size < min_pop)
            return 0;
    }
    if (w->rules->facilities[id].is_project) {
        if (smac_sim_faction_is_alien(w, b->faction_id) &&
            (ascii_contains(w->rules->facilities[id].name, "Voice of Planet") ||
             ascii_contains(w->rules->facilities[id].name, "Ascent to Transcendence")))
            return 0;
        if (ascii_contains(w->rules->facilities[id].name, "Ascent to Transcendence") &&
            (!(w->game_rules & SMAC_RULE_VICTORY_TRANSCENDENCE) ||
             !smac_sim_world_has_project(w, "Voice of Planet"))) return 0;
        for (size_t j = 0; j < w->base_count; ++j) {
            if (w->bases[j].alive && smac_sim_base_has_facility(&w->bases[j], id)) return 0;
        }
    }
    return 1;
}

int smac_world_base_can_build(const smac_world *w, uint32_t base_id,
                             uint8_t is_facility, uint16_t item_id)
{
    size_t i;
    if (smac_sim_find_base_index(w, base_id, &i)) return 0;
    return smac_sim_base_can_build(w, &w->bases[i], is_facility, item_id) != 0;
}

static int prod_category(const smac_world *w, uint8_t is_facility, uint16_t item_id)
{
    if (!is_facility) return 0;
    if (w->rules && w->rules->facilities && item_id < w->rules->facility_count &&
        w->rules->facilities[item_id].is_project)
        return 2;
    return 1;
}

int smac_world_set_base_prod(smac_world *w, uint32_t base_id,
                             uint8_t is_facility, uint16_t item_id)
{
    size_t i;
    if (smac_sim_find_base_index(w, base_id, &i)) return -1;
    smac_sim_base *b = &w->bases[i];
    uint8_t want_fac = !!is_facility;
    int changing = want_fac != b->prod_is_facility || item_id != b->prod_id;
    if (b->faction_id != w->active_faction || !smac_sim_base_can_build(w, b, want_fac, item_id))
        return -1;
    if (changing && (b->state_flags & SMAC_BASE_FLAG_HURRIED)) return -1;
    if (changing) {
        if (w->bugfix_rules && b->prod_is_facility && is_stockpile_energy(w->rules, b->prod_id))
            b->minerals_stored = 0;
        int32_t pct = smac_sim_rule_i32(w->rules, 42, 0, 50);
        int32_t strict = smac_sim_rule_i32(w->rules, 43, 0, 2);
        int32_t exempt = smac_sim_rule_i32(w->rules, 44, 0, 10);
        if (pct < 0) pct = 0;
        if (pct > 100) pct = 100;
        if (exempt < 0) exempt = 0;
        int old_cat = prod_category(w, b->prod_is_facility, b->prod_id);
        int new_cat = prod_category(w, want_fac, item_id);
        int free_switch = (strict <= 0) ||
                          (strict == 1 && old_cat == new_cat) ||
                          (strict == 2 && old_cat == 2 && new_cat == 2);
        if (!free_switch && pct > 0 && b->minerals_stored > exempt) {
            int64_t excess = (int64_t)b->minerals_stored - exempt;
            b->minerals_stored = (int32_t)(exempt + excess * (100 - pct) / 100);
        }
    }
    b->prod_is_facility = want_fac;
    b->prod_id = item_id;
    return 0;
}

static const smac_sim_tile *worked_tile(const smac_world *w, const smac_sim_base *b,
                                        uint8_t slot)
{
    int32_t dx, dy;
    smac_sim_base_radius_offset(slot, &dx, &dy);
    return smac_world_tile_at_const(w, b->x + dx, b->y + dy);
}

int smac_world_rename_base(smac_world *w, uint32_t base_id, const char *name)
{
    if (!w || !name || !w->active_faction ||
        w->active_faction >= SMAC_SIM_MAX_FACTIONS) return -1;

    size_t bi;
    if (smac_sim_find_base_index(w, base_id, &bi) || !w->bases[bi].alive ||
        w->bases[bi].faction_id != w->active_faction) return -1;

    while (*name == ' ') ++name;
    size_t len = strlen(name);
    while (len && name[len - 1] == ' ') --len;
    if (!len) return -1;

    for (size_t i = 0; i < len; ++i) {
        unsigned char ch = (unsigned char)name[i];
        if (ch < 0x20 || ch >= 0x7F) return -1;
    }

    if (len >= SMAC_SIM_NAME_BYTES) len = SMAC_SIM_NAME_BYTES - 1;
    memmove(w->bases[bi].name, name, len);
    w->bases[bi].name[len] = '\0';
    return 0;
}

int smac_world_toggle_worked(smac_world *w, uint32_t base_id, uint8_t radius_slot)
{
    size_t i;
    if (smac_sim_find_base_index(w, base_id, &i) || !radius_slot ||
        radius_slot >= SMAC_SIM_BASE_RADIUS_TILES) return -1;
    smac_sim_base *b = &w->bases[i];
    if (b->faction_id != w->active_faction) return -1;
    const smac_sim_tile *tile = worked_tile(w, b, radius_slot);
    if (!tile) return -1;
    uint32_t bit = UINT32_C(1) << radius_slot;
    int adding = !(b->worked_mask & bit);
    unsigned workers = 0;
    if (adding) {
        if (tile->owner > 0 && tile->owner != (int8_t)b->faction_id) return -1;
        for (uint8_t s = 0; s < SMAC_SIM_BASE_RADIUS_TILES; ++s) {
            if (!(b->worked_mask & (UINT32_C(1) << s))) continue;
            if (tile == worked_tile(w, b, s)) return -1;
            if (s != 0) ++workers;
        }
    }
    for (size_t j = 0; j < w->base_count; ++j) {
        const smac_sim_base *other = &w->bases[j];
        if (j == i || !other->alive) continue;
        if (tile == smac_world_tile_at_const(w, other->x, other->y)) return -1;
        if (!adding) continue;
        for (uint8_t s = 1; s < SMAC_SIM_BASE_RADIUS_TILES; ++s)
            if ((other->worked_mask & (UINT32_C(1) << s)) &&
                tile == worked_tile(w, other, s)) return -1;
    }
    if (adding && workers + b->specialist_count >= b->pop_size) {
        if (b->specialist_count > 0) --b->specialist_count;
        else return -1;
    }
    b->worked_mask ^= bit;
    if (!adding && b->specialist_count < SMAC_SIM_MAX_BASE_SPECS) {
        b->specialist_types[b->specialist_count++] = smac_sim_default_specialist(w, b->faction_id);
    }
    if (adding) cancel_illegal_convoys(w);
    smac_sim_recalc_base(w, i);
    return 0;
}

static int32_t sat_add_i32(int32_t a, int32_t b)
{
    int64_t sum = (int64_t)a + (int64_t)b;
    if (sum < INT32_MIN) return INT32_MIN;
    if (sum > INT32_MAX) return INT32_MAX;
    return (int32_t)sum;
}

static int active_unit_index(const smac_world *w, uint32_t id, size_t *i)
{
    if (smac_sim_find_unit_index(w, id, i)) return -1;
    const smac_sim_unit *u = &w->units[*i];
    return u->faction_id > 0 && u->faction_id < SMAC_SIM_MAX_FACTIONS &&
           u->faction_id == w->active_faction && u->proto_id < w->proto_count ? 0 : -1;
}

static int active_base_index(const smac_world *w, uint32_t id, size_t *i)
{
    return !smac_sim_find_base_index(w, id, i) &&
           w->active_faction > 0 && w->active_faction < SMAC_SIM_MAX_FACTIONS &&
           w->bases[*i].faction_id == w->active_faction;
}

static int can_board_transport(const smac_world *w, uint32_t unit_id,
                               uint32_t transport_id, size_t *i)
{
    size_t ti;
    if (active_unit_index(w, unit_id, i) || active_unit_index(w, transport_id, &ti))
        return 0;
    const smac_sim_unit *u = &w->units[*i];
    const smac_sim_unit *t = &w->units[ti];
    return u->x == t->x && u->y == t->y && u->transport_id != transport_id &&
           u->moves_thirds > 0 && transport_has_room(w, t, u);
}

int smac_world_can_board_transport(const smac_world *w, uint32_t unit_id, uint32_t transport_id)
{
    size_t i;
    return can_board_transport(w, unit_id, transport_id, &i);
}

int smac_world_board_transport(smac_world *w, uint32_t unit_id, uint32_t transport_id)
{
    size_t i;
    if (!can_board_transport(w, unit_id, transport_id, &i)) return -1;
    smac_sim_unit *u = &w->units[i];
    u->transport_id = transport_id;
    u->air_turns_out = 0;
    u->state_flags |= SMAC_UNIT_FLAG_MOVED;
    clear_unit_order(w, u);
    recalc_base_at(w, u->x, u->y);
    return 0;
}

int smac_world_unload_transport(smac_world *w, uint32_t transport_id)
{
    size_t i;
    if (active_unit_index(w, transport_id, &i)) return -1;
    const smac_sim_unit *t = &w->units[i];
    const smac_sim_tile *tile = smac_world_tile_at_const(w, t->x, t->y);
    if (!tile || !smac_sim_transport_capacity(w, t)) return -1;
    int landing = friendly_landing_site(w, t->x, t->y, t->faction_id);
    if (!landing && (tile->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX ||
        smac_sim_strongest_enemy(w, t->x, t->y, t->faction_id, NULL, 0) != w->unit_count))
        return -1;
    int unloaded = 0;
    for (size_t j = 0; j < w->unit_count; ++j) {
        smac_sim_unit *p = &w->units[j];
        if (!p->alive || p->transport_id != transport_id) continue;
        p->transport_id = 0;
        if (landing) p->air_turns_out = 0;
        p->state_flags |= SMAC_UNIT_FLAG_MOVED;
        clear_unit_order(w, p);
        unloaded = 1;
    }
    if (!unloaded) return -1;
    recalc_base_at(w, t->x, t->y);
    return 0;
}

int smac_world_set_home_base(smac_world *w, uint32_t unit_id)
{
    size_t i;
    if (active_unit_index(w, unit_id, &i)) return -1;
    smac_sim_unit *u = &w->units[i];
    size_t bi = base_index_at(w, u->x, u->y);
    if (bi >= w->base_count || bi > INT16_MAX || w->bases[bi].faction_id != u->faction_id)
        return -1;
    int16_t old_home = u->home_base_id;
    if (smac_sim_is_convoy_order(u->order)) {
        u->order = SMAC_ORDER_NONE;
        u->terraform_turns = 0;
    }
    u->home_base_id = (int16_t)bi;
    if (old_home >= 0 && (size_t)old_home < w->base_count && (size_t)old_home != bi &&
        w->bases[old_home].alive) smac_sim_recalc_base(w, (size_t)old_home);
    smac_sim_recalc_base(w, bi);
    return 0;
}

static int base_accepts_production_contribution(const smac_world *w, const smac_sim_base *b)
{
    if (!b->prod_is_facility)
        return smac_sim_proto_needs_prototyping(w, b->faction_id, b->prod_id);
    return w->rules && w->rules->facilities && b->prod_id < w->rules->facility_count &&
           w->rules->facilities[b->prod_id].is_project;
}

static int can_cash_crawler(const smac_world *w, const smac_sim_unit *u, const smac_sim_base *b)
{
    return w->protos[u->proto_id].plan == 10 && base_accepts_production_contribution(w, b);
}

static int32_t disband_minerals(const smac_world *w, const smac_sim_unit *u, const smac_sim_base *b)
{
    int32_t raw_cost = smac_sim_base_unit_raw_cost(w, b, u->proto_id);
    if (raw_cost <= 0) return 0;
    int64_t minerals = (int64_t)raw_cost * smac_sim_prod_row_mult(w, u->faction_id);
    if (!can_cash_crawler(w, u, b)) minerals /= 2;
    return minerals > INT32_MAX ? INT32_MAX : (int32_t)minerals;
}

int smac_world_can_cash_crawler(const smac_world *w, uint32_t unit_id, int32_t *out_minerals)
{
    size_t i;
    if (active_unit_index(w, unit_id, &i)) return 0;
    const smac_sim_unit *u = &w->units[i];
    size_t bi = friendly_base_at_unit(w, u);
    if (bi == w->base_count || !can_cash_crawler(w, u, &w->bases[bi])) return 0;
    if (out_minerals) *out_minerals = disband_minerals(w, u, &w->bases[bi]);
    return 1;
}

int smac_world_disband_unit(smac_world *w, uint32_t unit_id)
{
    size_t i;
    if (active_unit_index(w, unit_id, &i)) return -1;
    smac_sim_unit *u = &w->units[i];
    size_t bi = friendly_base_at_unit(w, u);
    if (bi < w->base_count) {
        smac_sim_base *b = &w->bases[bi];
        b->minerals_stored = sat_add_i32(b->minerals_stored, disband_minerals(w, u, b));
    }
    smac_sim_kill_unit(w, u);
    return 0;
}

static int artifact_at_friendly_base(const smac_world *w, uint32_t unit_id, size_t *i, size_t *bi)
{
    if (active_unit_index(w, unit_id, i)) return 0;
    const smac_sim_unit *u = &w->units[*i];
    if (w->protos[u->proto_id].plan != 12) return 0;
    *bi = friendly_base_at_unit(w, u);
    return *bi < w->base_count;
}

static int32_t legal_free_tech(const smac_world *w, uint8_t fac)
{
    int32_t target = w->factions[fac].research_target;
    if (smac_world_can_research(w, fac, target)) return target;
    if (!w->rules || !w->rules->techs) return -1;
    for (int32_t t = 0; t < 128 && (size_t)t < w->rules->tech_count; ++t)
        if (smac_world_can_research(w, fac, t)) return t;
    return -1;
}

static void grant_free_tech(smac_world *w, uint8_t fac, int32_t tech)
{
    smac_sim_grant_tech(w, fac, tech);
    if (smac_sim_is_transcendent_thought(w, tech) &&
        w->factions[fac].transcendent_thoughts < UINT16_MAX)
        ++w->factions[fac].transcendent_thoughts;
}

static int32_t artifact_link_tech(const smac_world *w, uint32_t unit_id, size_t *i, size_t *bi)
{
    if (!artifact_at_friendly_base(w, unit_id, i, bi)) return -1;
    const smac_sim_base *b = &w->bases[*bi];
    uint8_t fac = b->faction_id;
    if (!smac_sim_base_has_facility_named(w, b, "Universal Translator") &&
        (!smac_sim_base_has_facility_named(w, b, "Network Node") ||
         (b->state_flags & SMAC_BASE_FLAG_NODE_LINKED))) return -1;
    return legal_free_tech(w, fac);
}

int smac_world_can_link_artifact(const smac_world *w, uint32_t unit_id)
{
    size_t i, bi;
    return artifact_link_tech(w, unit_id, &i, &bi) >= 0;
}

int smac_world_link_artifact(smac_world *w, uint32_t unit_id)
{
    size_t i, bi;
    int32_t tech = artifact_link_tech(w, unit_id, &i, &bi);
    if (tech < 0) return -1;
    smac_sim_unit *u = &w->units[i];
    if (!smac_sim_base_has_facility_named(w, &w->bases[bi], "Universal Translator"))
        w->bases[bi].state_flags |= SMAC_BASE_FLAG_NODE_LINKED;
    grant_free_tech(w, u->faction_id, tech);
    smac_sim_kill_unit(w, u);
    return 0;
}

static int cash_artifact_base(const smac_world *w, uint32_t unit_id, size_t *i, size_t *bi)
{
    return artifact_at_friendly_base(w, unit_id, i, bi) &&
           base_accepts_production_contribution(w, &w->bases[*bi]);
}

enum { ARTIFACT_MINERALS = 50 };

int smac_world_can_cash_artifact(const smac_world *w, uint32_t unit_id, int32_t *out_minerals)
{
    size_t i, bi;
    if (!cash_artifact_base(w, unit_id, &i, &bi)) return 0;
    if (out_minerals) *out_minerals = ARTIFACT_MINERALS;
    return 1;
}

int smac_world_cash_artifact(smac_world *w, uint32_t unit_id)
{
    size_t i, bi;
    if (!cash_artifact_base(w, unit_id, &i, &bi)) return -1;
    smac_sim_base *b = &w->bases[bi];
    b->minerals_stored = sat_add_i32(b->minerals_stored, ARTIFACT_MINERALS);
    smac_sim_kill_unit(w, &w->units[i]);
    return 0;
}

static int sell_facility_base(const smac_world *w, uint32_t base_id, uint16_t facility_id,
                             size_t *bi, int32_t *out_refund)
{
    if (!active_base_index(w, base_id, bi) || !facility_id ||
        !w->rules || !w->rules->facilities || facility_id >= w->rules->facility_count)
        return 0;
    const smac_sim_base *b = &w->bases[*bi];
    const smac_facility *facility = &w->rules->facilities[facility_id];
    if ((b->state_flags & SMAC_BASE_FLAG_SOLD_FAC) || facility->is_project ||
        !smac_sim_base_has_facility(b, facility_id)) return 0;
    int64_t refund = (int64_t)facility->cost * 10;
    if (out_refund)
        *out_refund = refund < 0 ? 0 : refund > INT32_MAX ? INT32_MAX : (int32_t)refund;
    return 1;
}

int smac_world_can_sell_facility(const smac_world *w, uint32_t base_id, uint16_t facility_id,
                                int32_t *out_refund)
{
    size_t bi;
    return sell_facility_base(w, base_id, facility_id, &bi, out_refund);
}

int smac_world_sell_facility(smac_world *w, uint32_t base_id, uint16_t facility_id)
{
    size_t bi;
    int32_t refund;
    if (!sell_facility_base(w, base_id, facility_id, &bi, &refund)) return -1;
    smac_sim_base *b = &w->bases[bi];
    b->facilities_mask[facility_id / 64] &= ~(UINT64_C(1) << (facility_id % 64));
    b->state_flags |= SMAC_BASE_FLAG_SOLD_FAC;
    smac_sim_faction *f = &w->factions[b->faction_id];
    f->energy_credits = sat_add_i32(f->energy_credits, refund);
    smac_sim_recalc_faction_bases(w, b->faction_id);
    if (ascii_contains(w->rules->facilities[facility_id].name, "Network Node"))
        smac_sim_recalc_network_backbone(w);
    return 0;
}

static int faction_is_democratic(const smac_world *w, uint8_t fac)
{
    size_t model = w->factions[fac].socio[0];
    return w->rules && w->rules->socio_models &&
           model < SMAC_RULES_SOCIO_MODELS_PER_CAT && model < w->rules->socio_model_count &&
           strstr(w->rules->socio_models[model].name, "Democra") != NULL;
}

int smac_world_can_nerve_staple(const smac_world *w, uint32_t base_id)
{
    size_t bi;
    return active_base_index(w, base_id, &bi) && !faction_is_democratic(w, w->bases[bi].faction_id);
}

int smac_world_nerve_staple(smac_world *w, uint32_t base_id)
{
    size_t bi;
    if (!active_base_index(w, base_id, &bi)) return -1;
    smac_sim_base *b = &w->bases[bi];
    if (faction_is_democratic(w, b->faction_id)) return -1;
    b->nerve_staple_turns = 10;
    b->probe_riot_turns = 0;
    if (!w->council.charter_repealed && !smac_sim_faction_is_alien(w, b->faction_id))
        smac_sim_record_atrocity(w, b->faction_id, 0, 0);
    smac_sim_recalc_base(w, bi);
    return 0;
}

static int psi_gate_indices(const smac_world *w, uint32_t unit_id, uint32_t dst_base_id,
                            size_t *i, size_t *src, size_t *dst)
{
    if (active_unit_index(w, unit_id, i) || !active_base_index(w, dst_base_id, dst)) return 0;
    const smac_sim_unit *u = &w->units[*i];
    if (u->transport_id || u->moves_thirds <= 0) return 0;
    const smac_sim_base *destination = &w->bases[*dst];
    const smac_sim_tile *tile = smac_world_tile_at_const(w, destination->x, destination->y);
    uint8_t triad = w->protos[u->proto_id].triad;
    if (!tile || !smac_sim_tile_passable_for_triad(w, destination->x, destination->y, tile, triad))
        return 0;
    *src = friendly_base_at_unit(w, u);
    return *src < w->base_count && *src != *dst &&
           !(w->bases[*src].state_flags & SMAC_BASE_FLAG_GATED) &&
           smac_sim_base_has_facility_named(w, &w->bases[*src], "Psi Gate") &&
           smac_sim_base_has_facility_named(w, &w->bases[*dst], "Psi Gate");
}

int smac_world_can_psi_gate(const smac_world *w, uint32_t unit_id, uint32_t dst_base_id)
{
    size_t i, src, dst;
    return psi_gate_indices(w, unit_id, dst_base_id, &i, &src, &dst);
}

int smac_world_psi_gate_unit(smac_world *w, uint32_t unit_id, uint32_t dst_base_id)
{
    size_t i, src, dst;
    if (!psi_gate_indices(w, unit_id, dst_base_id, &i, &src, &dst)) return -1;
    w->bases[src].state_flags |= SMAC_BASE_FLAG_GATED;
    smac_sim_unit *u = &w->units[i];
    int32_t ox = u->x, oy = u->y;
    u->x = w->bases[dst].x;
    u->y = w->bases[dst].y;
    u->moves_thirds = 0;
    u->state_flags |= SMAC_UNIT_FLAG_MOVED;
    u->air_turns_out = 0;
    clear_unit_order(w, u);
    for (size_t j = 0; j < w->unit_count; ++j) {
        smac_sim_unit *p = &w->units[j];
        if (!p->alive || p->transport_id != u->id) continue;
        p->x = u->x;
        p->y = u->y;
        p->moves_thirds = 0;
        p->state_flags |= SMAC_UNIT_FLAG_MOVED;
        p->air_turns_out = 0;
    }
    smac_sim_refresh_unit_tile_flag(w, ox, oy);
    smac_sim_refresh_unit_tile_flag(w, u->x, u->y);
    int32_t radius = smac_sim_unit_sight_radius(w, u);
    smac_sim_reveal_around(w, u->x, u->y, radius, u->faction_id);
    wake_sentries_around(w, u->x, u->y, u->faction_id);
    smac_sim_recalc_base(w, src);
    smac_sim_recalc_base(w, dst);
    smac_sim_update_contacts_near(w, u->faction_id, u->x, u->y, radius);
    return 0;
}

int smac_sim_unit_is_submarine(const smac_world *w, const smac_sim_unit *u)
{
    return w && u && u->proto_id < w->proto_count && w->protos[u->proto_id].triad == 1 &&
           (smac_sim_unit_abilities(w, u) & SMAC_ABIL_SUBMARINE) != 0;
}

int smac_world_unit_visible_to(const smac_world *w, uint32_t unit_id, uint8_t viewer_faction)
{
    size_t i;
    if (smac_sim_find_unit_index(w, unit_id, &i)) return 0;
    const smac_sim_unit *u = &w->units[i];
    if (!viewer_faction || u->faction_id == viewer_faction) return 1;
    if (!smac_world_tile_in_sight(w, u->x, u->y, viewer_faction)) return 0;
    if (!smac_sim_unit_is_submarine(w, u)) return 1;
    const smac_sim_tile *tile = smac_world_tile_at_const(w, u->x, u->y);
    if (tile && (tile->items & SMAC_ITEM_SENSOR) && tile->owner == (int8_t)viewer_faction) return 1;

    for (size_t j = 0; j < w->unit_count; ++j) {
        const smac_sim_unit *v = &w->units[j];
        if (!v->alive || v->faction_id != viewer_faction || v->transport_id) continue;
        int32_t distance = smac_sim_distance(w, u->x, u->y, v->x, v->y);
        if (distance <= 1 ||
            (distance <= smac_sim_unit_sight_radius(w, v) &&
             (smac_sim_unit_abilities(w, v) &
              (SMAC_ABIL_DEEP_RADAR | SMAC_ABIL_SUBMARINE | SMAC_ABIL_CLOAKING)))) return 1;
    }
    for (size_t j = 0; j < w->base_count; ++j) {
        const smac_sim_base *b = &w->bases[j];
        if (!b->alive || b->faction_id != viewer_faction) continue;
        int32_t distance = smac_sim_distance(w, u->x, u->y, b->x, b->y);
        if (distance <= 1 || (distance <= 2 &&
            smac_sim_base_has_facility_named(w, b, "Geosynchronous Survey Pod"))) return 1;
    }
    return 0;
}

int smac_world_can_airdrop(const smac_world *w, uint32_t unit_id, int32_t dst_x, int32_t dst_y)
{
    size_t i;
    if (active_unit_index(w, unit_id, &i)) return 0;
    const smac_sim_unit *u = &w->units[i];
    const smac_sim_proto *p = &w->protos[u->proto_id];
    uint8_t fac = u->faction_id;
    dst_x = smac_world_wrap_x(w, dst_x);
    const smac_sim_tile *dst = smac_world_tile_at_const(w, dst_x, dst_y);
    if (!dst || dst_x > INT16_MAX || dst_y > INT16_MAX ||
        dst->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX ||
        (dst_x == u->x && dst_y == u->y) || p->triad != 0 ||
        !(smac_sim_unit_abilities(w, u) & SMAC_ABIL_DROP_PODS) || u->transport_id ||
        (u->state_flags & (SMAC_UNIT_FLAG_MOVED | SMAC_UNIT_FLAG_DROPPED)) ||
        u->moves_thirds <= 0 || u->moves_thirds != u->max_moves_thirds ||
        !friendly_landing_site(w, u->x, u->y, fac)) return 0;
    size_t bi = base_index_at(w, dst_x, dst_y);
    if (bi < w->base_count && w->bases[bi].faction_id != fac) return 0;
    if (bi == w->base_count && p->offense == 0 && land_zoc_applies(w, u, p) &&
        has_enemy_adjacent(w, dst_x, dst_y, fac)) return 0;
    int32_t range = smac_sim_rule_i32(w->rules, 4, 0, 8);
    if (smac_sim_distance(w, u->x, u->y, dst_x, dst_y) > range &&
        !smac_sim_faction_has_tech(w, fac, (int16_t)smac_sim_rule_tech_idx(w->rules, 56)) &&
        !smac_sim_faction_has_project(w, fac, "Space Elevator")) return 0;
    for (size_t j = 0; j < w->unit_count; ++j) {
        const smac_sim_unit *e = &w->units[j];
        if (!e->alive || e->faction_id == fac) continue;
        if (e->x == dst_x && e->y == dst_y) return 0;
        if (e->transport_id || e->proto_id >= w->proto_count ||
            w->protos[e->proto_id].triad != 2 ||
            !(smac_sim_unit_abilities(w, e) & SMAC_ABIL_AIR_SUPERIORITY) ||
            smac_sim_distance(w, e->x, e->y, dst_x, dst_y) > 2) continue;
        size_t enemy_base = base_index_at(w, e->x, e->y);
        if (enemy_base < w->base_count && w->bases[enemy_base].faction_id == e->faction_id)
            return 0;
    }
    return 1;
}

int smac_world_airdrop_unit(smac_world *w, uint32_t unit_id, int32_t dst_x, int32_t dst_y)
{
    size_t i;
    if (!smac_world_can_airdrop(w, unit_id, dst_x, dst_y) ||
        smac_sim_find_unit_index(w, unit_id, &i)) return -1;
    smac_sim_unit *u = &w->units[i];
    int32_t ox = u->x, oy = u->y;
    dst_x = smac_world_wrap_x(w, dst_x);
    const smac_sim_tile *dst = smac_world_tile_at_const(w, dst_x, dst_y);
    u->x = (int16_t)dst_x;
    u->y = (int16_t)dst_y;
    u->state_flags |= SMAC_UNIT_FLAG_MOVED | SMAC_UNIT_FLAG_DROPPED;
    clear_unit_order(w, u);
    if (!friendly_landing_site(w, dst_x, dst_y, u->faction_id)) {
        uint8_t reactor = w->protos[u->proto_id].reactor_id;
        int high_power = w->rules && w->rules->reactors && reactor < w->rules->reactor_count &&
                         w->rules->reactors[reactor].power >= 4;
        int enemy_land = dst->owner > 0 && dst->owner != (int8_t)u->faction_id;
        int32_t damage = (int32_t)u->max_hp * (high_power || enemy_land ? 26 : 20) / 100;
        u->hp = (int16_t)(u->hp > damage ? u->hp - damage : 1);
    }
    smac_sim_refresh_unit_tile_flag(w, ox, oy);
    smac_sim_refresh_unit_tile_flag(w, dst_x, dst_y);
    smac_sim_reveal_around(w, dst_x, dst_y, smac_sim_unit_sight_radius(w, u), u->faction_id);
    wake_sentries_around(w, dst_x, dst_y, u->faction_id);
    recalc_base_at(w, ox, oy);
    recalc_base_at(w, dst_x, dst_y);
    smac_sim_update_contacts_near(w, u->faction_id, u->x, u->y, smac_sim_unit_sight_radius(w, u));
    return 0;
}

static int16_t nearest_friendly_base(const smac_world *w, uint8_t fac, int32_t x, int32_t y)
{
    int16_t nearest = -1;
    int32_t best_dist = INT32_MAX;
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        if (!b->alive || b->faction_id != fac) continue;
        int32_t dist = smac_sim_distance(w, x, y, b->x, b->y);
        if (dist < best_dist) {
            nearest = (int16_t)i;
            best_dist = dist;
        }
    }
    return nearest;
}

static int spawn_pod_unit(smac_world *w, uint8_t fac, int32_t x, int32_t y, uint8_t triad)
{
    if (w->ruleset_is_expansion && w->proto_count) {
        uint16_t choices[SMAC_SIM_MAX_PROTOS];
        size_t count = 0;
        for (size_t i = 0; i < w->proto_count && count < SMAC_SIM_MAX_PROTOS; ++i) {
            const smac_sim_proto *p = &w->protos[i];
            if (p->active && p->preq_tech == SMAC_PREQ_DISABLE &&
                smac_sim_proto_icon(w, (uint16_t)i) == -1 && p->plan != 9 &&
                (p->offense > 0 || p->plan == 7) &&
                (triad ? p->triad == 1 : (p->triad == 0 || p->triad == 2)))
                choices[count++] = (uint16_t)i;
        }
        if (count) {
            uint16_t proto = choices[smac_rng_below(&w->rng, (uint32_t)count)];
            return smac_sim_add_unit(w, fac, proto, x, y, -1, NULL) == 0;
        }
    }
    for (size_t i = 0; i < w->proto_count; ++i) {
        const smac_sim_proto *p = &w->protos[i];
        if (!p->active || p->triad != triad || p->offense <= 0 ||
            !faction_has_tech(w, fac, p->preq_tech)) continue;
        if (smac_sim_add_unit(w, fac, (uint16_t)i, x, y, -1, NULL)) return 0;
        return 1;
    }
    return 0;
}

static int spawn_pod_worms(smac_world *w, int32_t x, int32_t y)
{
    if (!w->proto_count) return 0;
    uint16_t choices[SMAC_SIM_MAX_PROTOS];
    for (smac_dir dir = SMAC_DIR_N; dir < SMAC_DIR_COUNT; ++dir) {
        int32_t wx, wy;
        if (smac_world_step(w, x, y, dir, &wx, &wy) || (wx == x && wy == y)) continue;
        const smac_sim_tile *tile = smac_world_tile_at_const(w, wx, wy);
        if (!tile || (tile->items & SMAC_ITEM_BASE) ||
            smac_sim_tile_has_any_unit(w, wx, wy)) continue;
        uint8_t triad = tile->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX;
        size_t count = 0;
        for (size_t i = 0; i < w->proto_count && count < SMAC_SIM_MAX_PROTOS; ++i) {
            const smac_sim_proto *p = &w->protos[i];
            if (p->active && p->triad == triad && p->is_psi_weapon && p->speed > 0)
                choices[count++] = (uint16_t)i;
        }
        if (!count) continue;
        size_t pick = w->ruleset_is_expansion && count > 1
            ? smac_rng_below(&w->rng, (uint32_t)count) : 0;
        if (smac_sim_add_unit(w, 0, choices[pick], wx, wy, -1, NULL)) return 0;
        wake_sentries_around(w, wx, wy, 0);
        return 1;
    }
    return 0;
}

static int spawn_pod_artifact(smac_world *w, uint8_t fac, int32_t x, int32_t y)
{
    for (size_t i = 0; i < w->proto_count; ++i) {
        const smac_sim_proto *p = &w->protos[i];
        if (p->active && p->plan == 12 && p->triad == 0)
            return smac_sim_add_unit(w, fac, (uint16_t)i, x, y, -1, NULL) == 0;
    }
    return 0;
}

static int spawn_pod_ogre(smac_world *w, uint8_t fac, int32_t x, int32_t y)
{
    if (!w->proto_count) return 0;
    uint16_t choices[SMAC_SIM_MAX_PROTOS];
    size_t count = 0;
    for (size_t i = 0; i < w->proto_count && count < SMAC_SIM_MAX_PROTOS; ++i) {
        if (w->protos[i].active && smac_sim_proto_is_ogre(w, (uint16_t)i))
            choices[count++] = (uint16_t)i;
    }
    if (!count) return 0;
    size_t tier = w->turn >= 80 ? 2 : w->turn >= 40 ? 1 : 0;
    if (tier >= count) tier = count - 1;
    return smac_sim_add_unit(w, fac, choices[tier], x, y, -1, NULL) == 0;
}

static int spawn_pod_tower(smac_world *w, int32_t x, int32_t y)
{
    size_t proto = 0;
    for (; proto < w->proto_count; ++proto) {
        if (w->protos[proto].active && smac_sim_proto_is_fungal_tower(w, (uint16_t)proto))
            break;
    }
    if (proto == w->proto_count) return 0;
    for (smac_dir dir = SMAC_DIR_N; dir <= SMAC_DIR_NW; ++dir) {
        int32_t tx, ty;
        if (smac_world_step(w, x, y, dir, &tx, &ty) || (tx == x && ty == y)) continue;
        smac_sim_tile *tile = smac_world_tile_at(w, tx, ty);
        if (!tile || tile->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX ||
            (tile->items & (SMAC_ITEM_BASE | SMAC_ITEM_MONOLITH | SMAC_ITEM_BOREHOLE)) ||
            smac_sim_tile_has_any_unit(w, tx, ty)) continue;
        if (smac_sim_add_unit(w, 0, (uint16_t)proto, tx, ty, -1, NULL)) return 0;
        tile->items &= ~(SMAC_ITEM_FARM | SMAC_ITEM_ENRICHER | SMAC_ITEM_MINE |
                         SMAC_ITEM_SOLAR | SMAC_ITEM_FOREST | SMAC_ITEM_CONDENSER |
                         SMAC_ITEM_MIRROR);
        tile->items |= SMAC_ITEM_FUNGUS;
        smac_sim_cancel_illegal_terraforms(w, tx, ty);
        smac_sim_recalc_bases_near_tile(w, tx, ty);
        wake_sentries_around(w, tx, ty, 0);
        return 1;
    }
    return 0;
}

static void open_supply_pod(smac_world *w, uint8_t fac, int32_t x, int32_t y, uint8_t *out_pod)
{
    smac_sim_tile *dst = smac_world_tile_at(w, x, y);
    uint8_t sea = dst->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX;
    dst->items &= ~SMAC_ITEM_SUPPLY_POD;
    uint8_t outcome = SMAC_POD_ENERGY;
    switch (smac_rng_next(&w->rng) % (w->ruleset_is_expansion ? 9u : 6u)) {
    case 1: {
        int16_t home = nearest_friendly_base(w, fac, x, y);
        if (home >= 0) {
            smac_sim_base *b = &w->bases[home];
            b->minerals_stored = sat_add_i32(b->minerals_stored, 25);
            outcome = SMAC_POD_MINERALS;
        }
        break;
    }
    case 2: {
        int32_t t = pick_research_target(w, fac);
        if (t >= 0) {
            int was_owned = faction_has_tech(w, fac, t);
            int known_before = any_faction_has_tech(w, t);
            smac_sim_grant_tech(w, fac, t);
            if (!was_owned) maybe_grant_secrets_bonus(w, fac, t, known_before);
            outcome = SMAC_POD_TECH;
        }
        break;
    }
    case 3:
        if (!(dst->items & (SMAC_ITEM_BONUS_RES | SMAC_ITEM_MONOLITH | SMAC_ITEM_BOREHOLE)) &&
            (sea || !(dst->items & SMAC_ITEM_FUNGUS))) {
            dst->items |= SMAC_ITEM_NUTRIENT_RES << (smac_rng_next(&w->rng) % 3u);
            smac_sim_recalc_bases_near_tile(w, x, y);
            outcome = SMAC_POD_RESOURCE;
        }
        break;
    case 4:
        if (spawn_pod_unit(w, fac, x, y, sea))
            outcome = SMAC_POD_UNIT;
        break;
    case 5:
        if (spawn_pod_worms(w, x, y)) outcome = SMAC_POD_WORMS;
        break;
    case 6:
        if (!sea && spawn_pod_artifact(w, fac, x, y)) outcome = SMAC_POD_ARTIFACT;
        break;
    case 7:
        if (!sea && spawn_pod_ogre(w, fac, x, y)) outcome = SMAC_POD_OGRE;
        break;
    case 8:
        if (!sea && spawn_pod_tower(w, x, y)) outcome = SMAC_POD_TOWER;
        else if (spawn_pod_worms(w, x, y)) outcome = SMAC_POD_WORMS;
        break;
    default:
        break;
    }
    if (outcome == SMAC_POD_ENERGY)
        w->factions[fac].energy_credits = sat_add_i32(w->factions[fac].energy_credits, 25);
    *out_pod = outcome;
}

static void handle_starvation(smac_world *w, size_t base_idx, int64_t *food)
{
    if (*food >= 0) return;
    *food = 0;
    smac_sim_base *b = &w->bases[base_idx];
    if (b->pop_size > 1) {
        --b->pop_size;
        smac_sim_adjust_workers(w, base_idx);
        smac_sim_recalc_base(w, base_idx);
    }
}

static void handle_mineral_deficit(smac_world *w, size_t base_idx, uint8_t fac,
                                   int64_t *minerals)
{
    if (*minerals >= 0) return;
    int32_t supported = 0;
    for (size_t j = 0; j < w->unit_count; ++j) {
        const smac_sim_unit *u = &w->units[j];
        if (u->alive && u->home_base_id == (int16_t)base_idx && u->faction_id == fac &&
            smac_sim_unit_needs_support(w, u))
            ++supported;
    }
    int32_t free_support = smac_sim_base_free_support(w, fac);
    for (size_t j = w->unit_count;
         j > 0 && supported > free_support && *minerals < 0; --j) {
        smac_sim_unit *u = &w->units[j - 1];
        if (!u->alive || u->home_base_id != (int16_t)base_idx || u->faction_id != fac ||
            !smac_sim_unit_needs_support(w, u))
            continue;
        smac_sim_kill_unit(w, u);
        --supported;
        *minerals += 1;
    }
    if (*minerals < 0) *minerals = 0;
}

static int32_t base_effective_growth(const smac_world *w, uint8_t fac, const smac_sim_base *b)
{
    return smac_world_faction_social(w, fac, SMAC_SOCIO_GROWTH)
        + ((w->rules && 1 < w->rules->facility_count &&
            smac_sim_base_has_facility(b, 1)) ? 2 : 0)
        + ((b->state_flags & SMAC_BASE_FLAG_GOLDEN_AGE) ? 2 : 0);
}

static void heal_stationary_units(smac_world *w, uint8_t fac)
{
    int nano = smac_sim_faction_has_project(w, fac, "Nano Factory");
    for (size_t i = 0; i < w->unit_count; ++i) {
        smac_sim_unit *u = &w->units[i];
        if (!u->alive || u->faction_id != fac || u->hp >= u->max_hp ||
            smac_sim_proto_is_ogre(w, u->proto_id)) continue;
        if (u->transport_id != 0) {
            size_t ti;
            if (smac_sim_find_unit_index(w, u->transport_id, &ti)) continue;
            const smac_sim_unit *t = &w->units[ti];
            if (!t->alive || t->proto_id >= w->proto_count ||
                !(smac_sim_unit_abilities(w, t) & SMAC_ABIL_REPAIR_BAY)) continue;
        } else if (u->moves_thirds != u->max_moves_thirds ||
                   (u->state_flags & SMAC_UNIT_FLAG_MOVED) ||
                   u->order >= SMAC_ORDER_TERRAFORM_BASE) continue;
        if (nano) {
            u->hp = u->max_hp;
            continue;
        }
        int32_t divisor = 5;
        if (u->transport_id == 0) {
            const smac_sim_tile *tile = smac_world_tile_at_const(w, u->x, u->y);
            size_t bi = base_index_at(w, u->x, u->y);
            int friendly_base = bi < w->base_count &&
                                (w->bases[bi].faction_id == fac ||
                                 smac_sim_is_pact(w, fac, w->bases[bi].faction_id));
            int fast_heal = friendly_base ||
                            (tile && (tile->items & (SMAC_ITEM_AIRBASE | SMAC_ITEM_MONOLITH)));
            if (!fast_heal && u->proto_id < w->proto_count && w->protos[u->proto_id].triad == 2)
                continue;
            divisor = fast_heal ? 5 : 10;
        }
        int32_t heal = u->max_hp / divisor;
        int32_t hp = (int32_t)u->hp + (heal > 0 ? heal : 1);
        u->hp = hp < u->max_hp ? (int16_t)hp : u->max_hp;
    }
}

static void update_air_units(smac_world *w, uint8_t fac)
{
    for (size_t i = w->unit_count; i > 0; --i) {
        smac_sim_unit *u = &w->units[i - 1];
        if (!u->alive || u->faction_id != fac || u->proto_id >= w->proto_count) continue;
        const smac_sim_proto *p = &w->protos[u->proto_id];
        if (p->triad != 2) continue;
        if (friendly_landing_site(w, u->x, u->y, fac) || u->transport_id != 0) {
            u->air_turns_out = 0;
            continue;
        }
        const smac_chassis *ch = unit_chassis(w, p);
        if (ch && ch->missile) {
            smac_sim_kill_unit(w, u);
            continue;
        }
        int32_t max_range = smac_sim_air_max_range(w, u);
        if (max_range == 0) {
            u->air_turns_out = 0;
            continue;
        }
        if (ch && ch->range == 1) {
            if (u->air_turns_out + 1 < max_range) {
                ++u->air_turns_out;
            } else {
                int32_t dmg = ((int32_t)u->max_hp * 30 + 50) / 100;
                if (dmg < 1) dmg = 1;
                if (u->hp <= dmg) smac_sim_kill_unit(w, u);
                else u->hp -= (int16_t)dmg;
            }
        } else {
            if (u->air_turns_out < UINT8_MAX) ++u->air_turns_out;
            if (u->air_turns_out >= (uint8_t)max_range) smac_sim_kill_unit(w, u);
        }
    }
}

static void wake_faction_sentries(smac_world *w, uint8_t fac)
{
    for (size_t i = 0; i < w->unit_count; ++i) {
        smac_sim_unit *u = &w->units[i];
        if (!u->alive || u->faction_id != fac || u->order != SMAC_ORDER_SENTRY) continue;
        for (size_t j = 0; j < w->unit_count; ++j) {
            const smac_sim_unit *other = &w->units[j];
            if (other->alive && other->faction_id != fac &&
                !smac_sim_is_pact(w, fac, other->faction_id) &&
                smac_sim_distance(w, u->x, u->y, other->x, other->y) <= 1) {
                clear_unit_order(w, u);
                break;
            }
        }
    }
}

static int try_base_revolt(smac_world *w, size_t bi)
{
    if (!w || bi >= w->base_count) return 0;
    smac_sim_base *b = &w->bases[bi];
    uint8_t fac = b->faction_id;
    if (!b->alive || b->drones <= b->talents || smac_sim_base_has_facility(b, 0) ||
        smac_sim_faction_has_mod(w, fac, "MINDCONTROL")) return 0;

    size_t owned = 0;
    for (size_t i = 0; i < w->base_count; ++i)
        if (w->bases[i].alive && w->bases[i].faction_id == fac) ++owned;
    if (owned < 2) return 0;

    uint32_t distance_weight[SMAC_SIM_MAX_FACTIONS] = {0};
    uint32_t revolt_mod[SMAC_SIM_MAX_FACTIONS] = {0};
    uint32_t distance_sum = 0;
    uint64_t revolt_sum = 0;
    int32_t max_revolt = 0;
    int alien = smac_sim_faction_is_alien(w, fac);
    for (uint8_t cand = 1; cand < SMAC_SIM_MAX_FACTIONS; ++cand) {
        if (cand == fac || !w->factions[cand].active || w->factions[cand].eliminated ||
            (!alien && smac_sim_faction_is_alien(w, cand))) continue;
        int32_t min_dist = INT32_MAX;
        for (size_t i = 0; i < w->base_count; ++i) {
            const smac_sim_base *other = &w->bases[i];
            if (!other->alive || other->faction_id != cand) continue;
            int32_t dist = smac_sim_distance(w, b->x, b->y, other->x, other->y);
            if (dist < min_dist) min_dist = dist;
        }
        if (min_dist == INT32_MAX) continue;
        uint32_t weight = min_dist < 63 ? (uint32_t)(64 / (min_dist + 2)) : 1;
        distance_weight[cand] = weight;
        distance_sum += weight;
        int32_t mod = smac_sim_faction_mod_i32(w, cand, "REVOLT", 0);
        if (mod > 0) {
            revolt_mod[cand] = (uint32_t)mod;
            revolt_sum += revolt_mod[cand];
            if (mod > max_revolt) max_revolt = mod;
        }
    }
    if (!distance_sum) return 0;

    int garrisoned = 0;
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (!u->alive || u->transport_id || u->faction_id != fac ||
            u->x != b->x || u->y != b->y || u->proto_id >= w->proto_count) continue;
        const smac_sim_proto *p = &w->protos[u->proto_id];
        if (p->triad <= 1 && (p->offense > 0 || p->is_psi_weapon)) {
            garrisoned = 1;
            break;
        }
    }
    int32_t chance = 10 + ((int32_t)b->drones - (int32_t)b->talents - 1) * 8 + max_revolt / 4;
    if (garrisoned) chance /= 2;
    if (chance < 5) chance = 5;
    if (chance > 90) chance = 90;
    if (smac_rng_below(&w->rng, 100) >= (uint32_t)chance) return 0;

    int use_revolt_mod = revolt_sum > 0 &&
        smac_rng_below(&w->rng, 100) < (uint32_t)(revolt_sum > 95 ? 95 : revolt_sum);
    const uint32_t *weights = use_revolt_mod ? revolt_mod : distance_weight;
    uint64_t total = use_revolt_mod ? revolt_sum : distance_sum;
    uint64_t roll;
    if (total <= UINT32_MAX) {
        roll = smac_rng_below(&w->rng, (uint32_t)total);
    } else {
        /* Keep the weighted draw uniform when the sum exceeds a 32-bit RNG bound. */
        uint32_t high_bound = (uint32_t)((total - 1) >> 32) + 1;
        do {
            roll = (uint64_t)smac_rng_below(&w->rng, high_bound) << 32;
            roll |= (uint64_t)smac_rng_below(&w->rng, 65536) << 16;
            roll |= smac_rng_below(&w->rng, 65536);
        } while (roll >= total);
    }
    uint8_t winner;
    for (winner = 1; winner < SMAC_SIM_MAX_FACTIONS; ++winner) {
        if (roll < weights[winner]) break;
        roll -= weights[winner];
    }

    b->probe_riot_turns = 0;
    smac_sim_transfer_base(w, bi, winner);
    smac_sim_evacuate_base_tile(w, bi, fac);
    smac_sim_check_corner_foil(w);
    smac_sim_check_eliminations(w);
    return 1;
}

int smac_world_end_turn(smac_world *w)
{
    if (!w || !w->active_faction || w->active_faction >= SMAC_SIM_MAX_FACTIONS) return -1;
    uint8_t fac = w->active_faction;
    smac_sim_advance_terraforming(w, fac);
    int32_t mult = smac_sim_prod_row_mult(w, fac);
    int32_t limit = 7, limit_mid = 14;
    smac_sim_base_pop_limits(w, fac, &limit, &limit_mid);
    int fanatic_delay = smac_sim_faction_has_mod(w, fac, "FANATIC") && w->year < 2110;
    int pop_changed = 0;
    for (size_t i = 0; i < w->base_count; ++i) {
        smac_sim_base *b = &w->bases[i];
        if (!b->alive || b->faction_id != fac) continue;
        uint8_t prev_pop = b->pop_size;
        smac_sim_recalc_base(w, i);
        int rioting = (b->state_flags & SMAC_BASE_FLAG_RIOT) != 0;
        int32_t turn_nut = b->nutrients_net, turn_min = b->minerals_net,
                turn_econ = b->economy_out, turn_labs = b->labs_out;
        if (rioting) {
            turn_econ = 0;
            turn_labs = 0;
            if (turn_nut < 0) {
                int64_t food = (int64_t)b->nutrients_stored + turn_nut;
                handle_starvation(w, i, &food);
                b->nutrients_stored = food > INT32_MAX ? INT32_MAX : (int32_t)food;
            }
            if (turn_min < 0) {
                int64_t minerals = (int64_t)b->minerals_stored + turn_min;
                handle_mineral_deficit(w, i, fac, &minerals);
                b->minerals_stored = minerals > INT32_MAX ? INT32_MAX : (int32_t)minerals;
            }
            if (try_base_revolt(w, i)) {
                pop_changed = 1;
                continue;
            }
        } else {
            int64_t food = (int64_t)b->nutrients_stored + turn_nut;
            handle_starvation(w, i, &food);
            int32_t base_limit = limit;
            if (smac_sim_base_has_facility(b, 24)) base_limit = UINT8_MAX;
            else if (smac_sim_base_has_facility(b, 23)) base_limit = limit_mid;
            int32_t eff_growth = base_effective_growth(w, fac, b);
            if (turn_nut >= 2 && b->pop_size < base_limit && b->pop_size < UINT8_MAX &&
                (eff_growth >= 6 || smac_sim_faction_has_project(w, fac, "Cloning Vats"))) {
                ++b->pop_size;
                smac_sim_adjust_workers(w, i);
                smac_sim_recalc_base(w, i);
            } else {
                while (b->pop_size < base_limit && b->pop_size < UINT8_MAX) {
                    int32_t cur_growth = base_effective_growth(w, fac, b);
                    if (cur_growth <= -3) break;
                    int32_t base_growth = smac_sim_growth_row_mult(w, cur_growth);
                    int64_t threshold = (b->pop_size + 1LL) * base_growth;
                    if (food < threshold) break;
                    food -= threshold;
                    ++b->pop_size;
                    smac_sim_adjust_workers(w, i);
                    smac_sim_recalc_base(w, i);
                }
            }
            b->nutrients_stored = food > INT32_MAX ? INT32_MAX : (int32_t)food;
            int64_t minerals = (int64_t)b->minerals_stored + (int64_t)turn_min;
            handle_mineral_deficit(w, i, fac, &minerals);
            if (!smac_sim_base_can_build(w, b, b->prod_is_facility, b->prod_id))
                smac_sim_set_default_production(w, b);
            uint16_t id = b->prod_id;
            if (smac_sim_base_can_build(w, b, b->prod_is_facility, id)) {
                if (b->prod_is_facility && is_stockpile_energy(w->rules, id)) {
                    if (turn_min > 0) {
                        int64_t stock_ec = smac_sim_faction_has_project(w, fac, "Planetary Energy Grid")
                            ? (int64_t)turn_min * 5 / 8 : (int64_t)turn_min / 2;
                        int64_t sum_ec = (int64_t)turn_econ + stock_ec;
                        turn_econ = sum_ec > INT32_MAX ? INT32_MAX : (int32_t)sum_ec;
                    }
                    if (turn_min >= 0) minerals = b->minerals_stored;
                } else {
                    const smac_facility *facility = b->prod_is_facility ? &w->rules->facilities[id] : NULL;
                    uint8_t *sat = facility ? satellite_count(&w->factions[fac], facility->name) : NULL;
                    int32_t raw = facility ? facility->cost : smac_sim_base_unit_raw_cost(w, b, id);
                    int64_t cost = (int64_t)(raw < 1 ? 1 : raw) * mult;
                    if (sat && smac_sim_faction_has_project(w, fac, "Space Elevator"))
                        cost = cost > 1 ? (cost + 1) / 2 : 1;
                    if (minerals >= cost) {
                        if (facility) {
                            if (sat) ++*sat;
                            else base_set_facility(b, id);
                            if (ascii_contains(facility->name, "Geosynchronous Survey Pod"))
                                smac_sim_reveal_around(w, b->x, b->y, 3, fac);
                            if (!sat && id == 0) {
                                for (size_t j = 0; j < w->base_count; ++j) {
                                    smac_sim_base *other = &w->bases[j];
                                    if (j != i && other->alive && other->faction_id == fac)
                                        other->facilities_mask[0] &= ~UINT64_C(1);
                                }
                                smac_sim_recalc_network_backbone(w);
                            }
                            int is_project = !sat && facility->is_project;
                            if (is_project) {
                                for (size_t j = 0; j < w->base_count; ++j) {
                                    smac_sim_base *other = &w->bases[j];
                                    if (j == i || !other->alive || !other->prod_is_facility ||
                                        other->prod_id != id) continue;
                                    smac_sim_set_default_production(w, other);
                                }
                                sync_datalinks_for_faction(w, fac);
                                if (ascii_contains(facility->name, "Universal Translator")) {
                                    for (unsigned n = 0; n < 2; ++n) {
                                        int32_t tech = legal_free_tech(w, fac);
                                        if (tech < 0) break;
                                        grant_free_tech(w, fac, tech);
                                    }
                                }
                                smac_sim_on_project_completed(w, fac, id);
                            }
                            smac_sim_set_default_production(w, b);
                            minerals -= cost;
                            if (w->bugfix_rules && minerals > 10) minerals = 10;
                            if (sat || id == 0 || is_project ||
                                ascii_contains(facility->name, "Network Node"))
                                smac_sim_recalc_faction_bases(w, fac);
                            else {
                                smac_sim_recalc_base(w, i);
                                if (ascii_contains(facility->name, "Subspace Generator"))
                                    (void)smac_world_check_victory(w);
                            }
                            if (!sat && ascii_contains(facility->name, "Network Node"))
                                smac_sim_recalc_network_backbone(w);
                        } else {
                            int is_colony = w->protos[id].plan == 8;
                            int is_proto = (id >= 64 && smac_sim_proto_needs_prototyping(w, fac, id));
                            uint32_t uid;
                            if ((!is_colony || b->pop_size >= 2) &&
                                !smac_sim_add_unit(w, fac, id, b->x, b->y, (int16_t)i, &uid)) {
                                smac_sim_mark_proto_tried(w, fac, id);
                                size_t ui;
                                if (!smac_sim_find_unit_index(w, uid, &ui)) {
                                    smac_sim_unit *nu = &w->units[ui];
                                    smac_sim_apply_base_morale(w, b, nu);
                                    if (is_proto && nu->morale < 6) {
                                        ++nu->morale;
                                        if (nu->morale == 6 && w->protos[id].speed > 0) {
                                            int32_t max_mv = smac_sim_unit_max_moves_thirds(w, nu);
                                            if (max_mv < 0) max_mv = 0;
                                            nu->max_moves_thirds =
                                                (int16_t)(max_mv > INT16_MAX ? INT16_MAX : max_mv);
                                            nu->moves_thirds = nu->max_moves_thirds;
                                        }
                                    }
                                }
                                b = &w->bases[i];
                                minerals -= cost;
                                if (w->bugfix_rules && minerals > 10) minerals = 10;
                                if (is_colony) {
                                    --b->pop_size;
                                    smac_sim_adjust_workers(w, i);
                                }
                                smac_sim_recalc_base(w, i);
                            }
                        }
                    }
                }
            }
            b->minerals_stored = minerals > INT32_MAX ? INT32_MAX : (int32_t)minerals;
        }
        b->state_flags &= (uint8_t)~SMAC_BASE_FLAG_HURRIED;
        int64_t maint = 0;
        if (w->rules && w->rules->facilities) {
            for (size_t fid = 0; fid < 128 && fid < w->rules->facility_count; ++fid) {
                if (smac_sim_base_has_facility(b, (uint16_t)fid) &&
                    !w->rules->facilities[fid].is_project && w->rules->facilities[fid].maint > 0)
                    maint += w->rules->facilities[fid].maint;
            }
        }
        if (maint > 0 && smac_sim_faction_has_project(w, fac, "Self-Aware Colony")) maint /= 2;
        int64_t net_econ = (int64_t)turn_econ - maint;
        if (net_econ < INT32_MIN) net_econ = INT32_MIN;
        if (net_econ > INT32_MAX) net_econ = INT32_MAX;
        w->factions[fac].energy_credits =
            sat_add_i32(w->factions[fac].energy_credits, (int32_t)net_econ);
        if (!fanatic_delay)
            w->factions[fac].research_accum = sat_add_i32(w->factions[fac].research_accum, turn_labs);
        smac_sim_check_base_ecology(w, i);
        if (b->alive && b->probe_riot_turns > 0) {
            --b->probe_riot_turns;
            smac_sim_recalc_base(w, i);
        }
        if (!b->alive || b->pop_size != prev_pop) pop_changed = 1;
    }
    if (smac_sim_faction_has_mod(w, fac, "INTEREST")) {
        int32_t intr = smac_sim_faction_mod_i32(w, fac, "INTEREST", 0);
        int32_t credits = w->factions[fac].energy_credits;
        int64_t delta = 0;
        if (intr == 0) {
            for (size_t i = 0; i < w->base_count; ++i)
                if (w->bases[i].alive && w->bases[i].faction_id == fac) ++delta;
        } else if (credits > 0) {
            delta = (int64_t)credits * intr / 100;
        }
        if (delta < INT32_MIN) delta = INT32_MIN;
        if (delta > INT32_MAX) delta = INT32_MAX;
        w->factions[fac].energy_credits = sat_add_i32(credits, (int32_t)delta);
    }
    if (pop_changed) {
        smac_sim_recalc_commerce_group(w, fac);
        (void)smac_world_check_victory(w);
    }
    smac_sim_update_contacts(w);
    smac_sim_sync_tech_share(w, fac);
    if (w->rules && w->rules->tech_count > 0 && w->rules->techs) {
        smac_sim_faction *f = &w->factions[fac];
        if (!research_target_available(w, fac, f->research_target))
            f->research_target = pick_research_target(w, fac);
        int64_t rate = smac_sim_rule_i32(w->rules, 7, 0, 100);
        if (rate < 1) rate = 1;
        int32_t res_rating = smac_world_faction_social(w, fac, SMAC_SOCIO_RESEARCH);
        if (res_rating < -5) res_rating = -5;
        if (res_rating > 5) res_rating = 5;
        int64_t cost = scaled_research_cost(w, fac, rate, res_rating);
        while (f->research_target >= 0 && cost > 0 &&
               cost <= INT32_MAX && f->research_accum >= cost) {
            int32_t target = f->research_target;
            int is_trant = smac_sim_is_transcendent_thought(w, target);
            int was_owned = faction_has_tech(w, fac, target);
            int known_before = any_faction_has_tech(w, target);
            if (!was_owned) smac_sim_grant_tech(w, fac, target);
            if (is_trant && f->transcendent_thoughts < UINT16_MAX)
                ++f->transcendent_thoughts;
            f->research_accum -= (int32_t)cost;
            f->research_target = pick_research_target(w, fac);
            if (!was_owned) maybe_grant_secrets_bonus(w, fac, target, known_before);
            cost = scaled_research_cost(w, fac, rate, res_rating);
        }
    }
    heal_stationary_units(w, fac);
    update_air_units(w, fac);
    smac_sim_advance_diplomacy_turn(w, fac);
    uint8_t next = fac;
    uint8_t candidate = fac;
    for (unsigned i = 0; i < SMAC_SIM_MAX_FACTIONS - 1; ++i) {
        candidate = candidate % (SMAC_SIM_MAX_FACTIONS - 1) + 1;
        if (!w->factions[candidate].active || w->factions[candidate].eliminated) continue;
        next = candidate;
        break;
    }
    w->active_faction = next;
    if (next <= fac) {
        if (w->turn < UINT32_MAX) ++w->turn;
        if (w->year < UINT32_MAX) ++w->year;
        if (w->sunspot_turns > 0) --w->sunspot_turns;
        else if ((w->game_rules & SMAC_RULE_RANDOM_EVENTS) && w->turn >= 20u &&
                 smac_rng_below(&w->rng, 40u) == 0u)
            w->sunspot_turns = (uint8_t)(10u + smac_rng_below(&w->rng, 11u));
        smac_sim_advance_diplomacy_round(w);
        smac_sim_advance_victory_round(w);
        smac_sim_repair_active_faction(w);
        for (size_t i = 0; i < w->unit_count; ++i) {
            smac_sim_unit *u = &w->units[i];
            if (!u->alive) continue;
            if (u->proto_id < w->proto_count && w->protos[u->proto_id].speed > 0) {
                int32_t max_mv = smac_sim_unit_max_moves_thirds(w, u);
                u->max_moves_thirds = (int16_t)(max_mv > INT16_MAX ? INT16_MAX : max_mv);
            }
            u->moves_thirds = u->max_moves_thirds;
            u->state_flags &= (uint8_t)~(SMAC_UNIT_FLAG_MOVED | SMAC_UNIT_FLAG_DROPPED);
        }
    }
    for (size_t i = 0; i < w->base_count; ++i) {
        smac_sim_base *b = &w->bases[i];
        if (!b->alive || b->faction_id != w->active_faction) continue;
        b->state_flags &= (uint8_t)~(SMAC_BASE_FLAG_SOLD_FAC | SMAC_BASE_FLAG_GATED);
        if (b->nerve_staple_turns > 0 && --b->nerve_staple_turns == 0)
            smac_sim_recalc_base(w, i);
    }
    cancel_illegal_convoys(w);
    wake_faction_sentries(w, w->active_faction);
    smac_sim_sync_active_seat(w);
    return 0;
}
