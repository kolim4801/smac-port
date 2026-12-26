/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "sim/internal.h"
#include "fmt/txt.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

enum {
    STANCE = SMAC_DIPLO_TRUCE | SMAC_DIPLO_TREATY | SMAC_DIPLO_PACT | SMAC_DIPLO_VENDETTA,
    COMMERCE_STANCE = SMAC_DIPLO_TREATY | SMAC_DIPLO_PACT
};

static int active(const smac_world *w, uint8_t f)
{
    return w && f > 0 && f < SMAC_SIM_MAX_FACTIONS && w->factions[f].active;
}

static int live_fac(const smac_world *w, uint8_t f)
{
    return active(w, f) && !w->factions[f].eliminated;
}

static int is_surrendered_any(const smac_world *w, uint8_t f)
{
    for (uint8_t m = 1; m < SMAC_SIM_MAX_FACTIONS; ++m)
        if (m != f && live_fac(w, m) &&
            (w->factions[f].diplo_flags[m] & SMAC_DIPLO_SURRENDERED)) return 1;
    return 0;
}

static int withdrawal_demand_active(const smac_world *w, uint8_t from, uint8_t to);

static int pair(const smac_world *w, uint8_t a, uint8_t b)
{
    return a != b && active(w, a) && active(w, b);
}

static int alien_rivals(const smac_world *w, uint8_t a, uint8_t b)
{
    return pair(w, a, b) && smac_sim_faction_is_alien(w, a) && smac_sim_faction_is_alien(w, b);
}

static int any_alien_alive(const smac_world *w)
{
    for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f)
        if (live_fac(w, f) && smac_sim_faction_is_alien(w, f)) return 1;
    return 0;
}

static void scrub_inactive_diplomacy(smac_world *w)
{
    for (uint8_t a = 0; a < SMAC_SIM_MAX_FACTIONS; ++a) {
        smac_sim_faction *f = &w->factions[a];
        for (uint8_t b = 0; b < SMAC_SIM_MAX_FACTIONS; ++b) {
            if (pair(w, a, b)) continue;
            f->diplo_flags[b] = 0;
            f->truce_turns[b] = 0;
            f->loan_turns[b] = 0;
            f->loan_payment[b] = 0;
            f->attitude[b] = 0;
        }
    }
    if (!active(w, w->council.governor_faction)) w->council.governor_faction = 0;
    if (w->council.session_active) {
        for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS && w->council.session_active; ++f) {
            if (!active(w, f) && ((w->council.eligible_mask & (1u << f)) ||
                                  w->council.caller_faction == f))
                smac_sim_prune_council_faction(w, f);
        }
    }
    smac_sim_prune_stale_offers(w);
}

uint16_t smac_world_diplo_flags(const smac_world *w, uint8_t a, uint8_t b)
{
    return pair(w, a, b) ? w->factions[a].diplo_flags[b] : 0;
}

int smac_sim_is_pact(const smac_world *w, uint8_t a, uint8_t b)
{
    return (smac_world_diplo_flags(w, a, b) & SMAC_DIPLO_PACT) != 0;
}

static void contact(smac_world *w, uint8_t a, uint8_t b)
{
    w->factions[a].diplo_flags[b] |= SMAC_DIPLO_COMMLINK;
    w->factions[b].diplo_flags[a] |= SMAC_DIPLO_COMMLINK;
    if (alien_rivals(w, a, b)) {
        unsigned clear = STANCE | SMAC_DIPLO_SURRENDERED | SMAC_DIPLO_DEMAND_WITHDRAW;
        w->factions[a].diplo_flags[b] =
            (uint16_t)((w->factions[a].diplo_flags[b] & ~clear) | SMAC_DIPLO_VENDETTA);
        w->factions[b].diplo_flags[a] =
            (uint16_t)((w->factions[b].diplo_flags[a] & ~clear) | SMAC_DIPLO_VENDETTA);
        w->factions[a].truce_turns[b] = w->factions[b].truce_turns[a] = 0;
    }
}

static void set_stance(smac_world *w, uint8_t a, uint8_t b, uint16_t stance)
{
    unsigned clear = STANCE | SMAC_DIPLO_SURRENDERED | SMAC_DIPLO_DEMAND_WITHDRAW;
    if (alien_rivals(w, a, b)) stance = SMAC_DIPLO_VENDETTA;
    contact(w, a, b);
    w->factions[a].diplo_flags[b] = (uint16_t)((w->factions[a].diplo_flags[b] & ~clear) | stance);
    w->factions[b].diplo_flags[a] = (uint16_t)((w->factions[b].diplo_flags[a] & ~clear) | stance);
    w->factions[a].truce_turns[b] = w->factions[b].truce_turns[a] =
        stance == SMAC_DIPLO_TRUCE ? 15 : 0;
}

void smac_sim_on_faction_liberated(smac_world *w, uint8_t lf, uint8_t fac, uint8_t def)
{
    if (!w || !active(w, lf) || !active(w, fac) || !active(w, def) ||
        lf == fac || lf == def || alien_rivals(w, lf, fac))
        return;

    smac_sim_prune_stale_offers(w);
    w->factions[lf].council_expelled = 0;
    w->factions[lf].sanctions_turns = 0;
    if (smac_sim_faction_is_alien(w, lf) && w->council_supreme_leader) {
        w->council_supreme_leader = 0;
        w->council_defied_mask = 0;
    }

    for (uint8_t o = 1; o < SMAC_SIM_MAX_FACTIONS; ++o) {
        if (o == lf || !active(w, o)) continue;
        const unsigned clear = STANCE | SMAC_DIPLO_SURRENDERED | SMAC_DIPLO_DEMAND_WITHDRAW;
        w->factions[lf].diplo_flags[o] &= (uint16_t)~clear;
        w->factions[o].diplo_flags[lf] &= (uint16_t)~clear;
        w->factions[lf].truce_turns[o] = w->factions[o].truce_turns[lf] = 0;
        w->factions[lf].loan_turns[o] = w->factions[o].loan_turns[lf] = 0;
        w->factions[lf].loan_payment[o] = w->factions[o].loan_payment[lf] = 0;
        if (o != fac && o != def && alien_rivals(w, lf, o) &&
            (w->factions[lf].diplo_flags[o] & SMAC_DIPLO_COMMLINK))
            set_stance(w, lf, o, SMAC_DIPLO_VENDETTA);
    }

    w->factions[lf].diplo_flags[fac] &= (uint16_t)~SMAC_DIPLO_ATROCITY_VICTIM;
    w->factions[fac].diplo_flags[lf] &= (uint16_t)~SMAC_DIPLO_ATROCITY_VICTIM;
    set_stance(w, lf, fac, SMAC_DIPLO_PACT);
    w->factions[lf].diplo_flags[fac] |= SMAC_DIPLO_SURRENDERED;
    w->factions[lf].attitude[fac] = 100;
    if (w->factions[fac].attitude[lf] < 50)
        w->factions[fac].attitude[lf] = 50;

    set_stance(w, lf, def, SMAC_DIPLO_VENDETTA);
    w->factions[lf].attitude[def] = -100;
    smac_sim_recalc_commerce_group(w, lf);
    smac_sim_recalc_commerce_group(w, fac);
}

static int clamp_attitude(int v)
{
    return v < -100 ? -100 : v > 100 ? 100 : v;
}

static void change_attitude(smac_world *w, uint8_t a, uint8_t b, int delta)
{
    w->factions[a].attitude[b] = (int8_t)clamp_attitude(w->factions[a].attitude[b] + delta);
}

static int32_t clamp_i32(int64_t v)
{
    return v < INT32_MIN ? INT32_MIN : v > INT32_MAX ? INT32_MAX : (int32_t)v;
}

static int32_t nonnegative_i32(int64_t v)
{
    return v <= 0 ? 0 : v > INT32_MAX ? INT32_MAX : (int32_t)v;
}

static void lose_integrity(smac_sim_faction *f, int amount)
{
    f->integrity = (uint8_t)(f->integrity > amount ? f->integrity - amount : 0);
}

static const smac_faction_mod *faction_mod(const smac_world *w, uint8_t fac, const char *kind)
{
    const smac_faction *f = smac_sim_faction_rules(w, fac);
    for (size_t i = 0; f && i < f->mod_count && i < SMAC_RULES_MAX_MODS; ++i)
        if (smac_txt_ieq(f->mods[i].kind, kind)) return &f->mods[i];
    return NULL;
}

static int32_t mod_value(const smac_world *w, uint8_t fac, const char *kind, int32_t fallback)
{
    const smac_faction_mod *mod = faction_mod(w, fac, kind);
    int32_t value;
    return mod && !smac_txt_parse_i32(mod->value, &value) ? value : fallback;
}

static int ideology_matches(const smac_world *w, const smac_sim_faction *f,
                            const smac_faction_pref *pref)
{
    if (!pref->model[0] || !w->rules || !w->rules->socio_models) return 0;
    for (size_t i = 0; i < w->rules->socio_model_count; ++i) {
        const smac_socio_model *m = &w->rules->socio_models[i];
        if ((unsigned)m->category_idx < SMAC_RULES_SOCIO_CATEGORIES &&
            f->socio[m->category_idx] == m->slot_idx && smac_txt_ieq(pref->model, m->name))
            return 1;
    }
    return 0;
}

int32_t smac_world_faction_attitude(const smac_world *w, uint8_t from, uint8_t to)
{
    if (!pair(w, from, to)) return 0;
    const smac_sim_faction *f = &w->factions[to];
    const smac_faction *rules = smac_sim_faction_rules(w, from);
    int value = w->factions[from].attitude[to] + (f->integrity - 2) * 10
        - f->minor_atrocities * 15 - f->major_atrocities * 50;
    if (rules) {
        value += ideology_matches(w, f, &rules->favored) * 25;
        value -= ideology_matches(w, f, &rules->aversion) * 35;
    }
    return clamp_attitude(value);
}

int smac_world_has_infiltration(const smac_world *w, uint8_t viewer, uint8_t target)
{
    uint16_t flags = smac_world_diplo_flags(w, viewer, target);
    return pair(w, viewer, target) &&
        ((flags & (SMAC_DIPLO_INFILTRATED | SMAC_DIPLO_PACT)) ||
         ((flags & SMAC_DIPLO_COMMLINK) && w->council.governor_faction == viewer) ||
         smac_sim_faction_has_project(w, viewer, "Empath Guild"));
}

static int compare_bases(const void *lhs, const void *rhs)
{
    const smac_sim_base *a = *(const smac_sim_base *const *)lhs;
    const smac_sim_base *b = *(const smac_sim_base *const *)rhs;
    if (a->pop_size != b->pop_size) return (int)b->pop_size - a->pop_size;
    return (a->id > b->id) - (a->id < b->id);
}

static int64_t commerce_rating(const smac_world *w, uint8_t fac)
{
    int32_t economy = smac_world_faction_social(w, fac, SMAC_SOCIO_ECONOMY);
    int64_t rating = mod_value(w, fac, "COMMERCE", 0);
    if (economy >= 3) rating += economy >= 5 ? 3 : economy - 2;
    for (int16_t i = 0; w->rules && w->rules->techs && i < 128 &&
         (size_t)i < w->rules->tech_count; ++i)
        if ((w->rules->techs[i].flags & 0x04u) && smac_sim_faction_has_tech(w, fac, i))
            ++rating;
    return rating;
}

int32_t smac_sim_base_commerce(const smac_world *w, size_t index)
{
    if (!w || index >= w->base_count) return 0;
    const smac_sim_base *b = &w->bases[index];
    uint8_t fac = b->faction_id;
    if (smac_sim_faction_is_alien(w, fac)) return 0;
    if (!b->alive || !active(w, fac) || w->factions[fac].sanctions_turns) return 0;

    uint16_t partners[SMAC_SIM_MAX_FACTIONS] = {0};
    unsigned partner_count = 0;
    for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f) {
        if (w->factions[f].sanctions_turns || smac_sim_faction_is_alien(w, f)) continue;
        partners[f] = smac_world_diplo_flags(w, fac, f) & COMMERCE_STANCE;
        if (partners[f]) ++partner_count;
    }
    if (!partner_count) return 0;

    size_t rank = 0;
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *other = &w->bases[i];
        if (other->alive && other->faction_id == fac && compare_bases(&other, &b) < 0)
            ++rank;
    }

    int64_t rating = commerce_rating(w, fac);
    int64_t total = 0;
    for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f) {
        if (!partners[f]) continue;
        const smac_sim_base *bases[SMAC_SIM_MAX_BASES];
        size_t count = 0;
        for (size_t i = 0; i < w->base_count; ++i)
            if (w->bases[i].alive && w->bases[i].faction_id == f)
                bases[count++] = &w->bases[i];
        if (rank >= count) continue;
        qsort(bases, count, sizeof(*bases), compare_bases);
        int64_t trade = (b->pop_size + bases[rank]->pop_size + 3) / 4 + rating;
        if (trade > 0) total += trade * (partners[f] == SMAC_DIPLO_PACT ? 2 : 1);
    }
    if (w->council.global_trade_pact) total *= 2;
    return nonnegative_i32(total + (w->council.governor_faction == fac));
}

int32_t smac_world_base_commerce(const smac_world *w, uint32_t base_id)
{
    size_t i;
    return w && !smac_sim_find_base_index(w, base_id, &i) ? smac_sim_base_commerce(w, i) : 0;
}

static int needs_contact(const smac_world *w, uint8_t a, uint8_t b)
{
    return pair(w, a, b) && !(smac_world_diplo_flags(w, a, b) & SMAC_DIPLO_COMMLINK);
}

static void contact_from_sight(smac_world *w, uint8_t fac, int32_t x, int32_t y,
                               int radius, size_t first_unit, size_t first_base)
{
    for (size_t i = first_unit; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        int32_t d = smac_sim_distance(w, x, y, u->x, u->y);
        if (u->alive && needs_contact(w, fac, u->faction_id) &&
            (d <= radius || d <= smac_sim_unit_sight_radius(w, u)))
            contact(w, fac, u->faction_id);
    }
    for (size_t i = first_base; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        int32_t d = smac_sim_distance(w, x, y, b->x, b->y);
        if (b->alive && needs_contact(w, fac, b->faction_id) &&
            (d <= radius || d <= 2))
            contact(w, fac, b->faction_id);
    }
}

void smac_sim_update_contacts(smac_world *w)
{
    if (!w) return;
    scrub_inactive_diplomacy(w);
    int hotseat = smac_sim_rule_i32(w->rules, 61, 0, 1) != 0;
    int empath[SMAC_SIM_MAX_FACTIONS] = {0};
    for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f)
        if (active(w, f)) empath[f] = smac_sim_faction_has_project(w, f, "Empath Guild");

    for (uint8_t a = 1; a < SMAC_SIM_MAX_FACTIONS; ++a)
        for (uint8_t b = a + 1; b < SMAC_SIM_MAX_FACTIONS; ++b)
            if (pair(w, a, b) && (empath[a] || empath[b] ||
                (hotseat && w->factions[a].is_human && w->factions[b].is_human) ||
                (smac_world_diplo_flags(w, a, b) & SMAC_DIPLO_COMMLINK)))
                contact(w, a, b);

    uint8_t needs_any[SMAC_SIM_MAX_FACTIONS] = {0};
    int any_missing = 0;
    for (uint8_t a = 1; a < SMAC_SIM_MAX_FACTIONS; ++a)
        for (uint8_t b = a + 1; b < SMAC_SIM_MAX_FACTIONS; ++b)
            if (needs_contact(w, a, b)) {
                needs_any[a] = needs_any[b] = 1;
                any_missing = 1;
            }
    if (!any_missing) return;

    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (u->alive && active(w, u->faction_id) && needs_any[u->faction_id])
            contact_from_sight(w, u->faction_id, u->x, u->y,
                               smac_sim_unit_sight_radius(w, u), i + 1, 0);
    }
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        if (b->alive && active(w, b->faction_id) && needs_any[b->faction_id])
            contact_from_sight(w, b->faction_id, b->x, b->y, 2, w->unit_count, i + 1);
    }
}

void smac_sim_update_contacts_near(smac_world *w, uint8_t faction_id,
                                   int32_t x, int32_t y, int radius)
{
    if (!w || !active(w, faction_id)) return;
    int missing = 0;
    for (uint8_t other = 1; other < SMAC_SIM_MAX_FACTIONS; ++other)
        if (needs_contact(w, faction_id, other)) { missing = 1; break; }
    if (!missing) return;
    contact_from_sight(w, faction_id, x, y, radius, 0, 0);
}

static void recalc_bases(smac_world *w)
{
    for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f)
        if (active(w, f)) smac_sim_recalc_faction_bases(w, f);
}

static int base_owned_at(const smac_world *w, int32_t x, int32_t y, uint8_t fac)
{
    uint32_t id;
    size_t index;
    return !smac_world_find_base_at(w, x, y, &id) &&
           !smac_sim_find_base_index(w, id, &index) && w->bases[index].faction_id == fac;
}

static int blocked(const smac_world *w, int32_t x, int32_t y, uint8_t fac)
{
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (u->alive && u->x == x && u->y == y && u->faction_id != fac &&
            !smac_sim_is_pact(w, fac, u->faction_id)) return 1;
    }
    const smac_sim_tile *tile = smac_world_tile_at_const(w, x, y);
    if (tile && (tile->items & SMAC_ITEM_BASE)) {
        uint32_t id;
        size_t idx;
        if (smac_world_find_base_at(w, x, y, &id) ||
            smac_sim_find_base_index(w, id, &idx) ||
            (w->bases[idx].faction_id != fac &&
             !smac_sim_is_pact(w, fac, w->bases[idx].faction_id)))
            return 1;
    }
    return 0;
}

static void move_repatriated(smac_world *w, smac_sim_unit *u, int32_t x, int32_t y)
{
    const smac_sim_tile *tile = smac_world_tile_at_const(w, x, y);
    u->x = (int16_t)x;
    u->y = (int16_t)y;
    u->order = SMAC_ORDER_NONE;
    u->terraform_turns = 0;
    if (((tile->items & SMAC_ITEM_BASE) && base_owned_at(w, x, y, u->faction_id)) ||
        ((tile->items & SMAC_ITEM_AIRBASE) && tile->owner == (int8_t)u->faction_id))
        u->air_turns_out = 0;
    smac_sim_reveal_around(w, x, y, smac_sim_unit_sight_radius(w, u), u->faction_id);
}

static void relocate(smac_world *w, smac_sim_unit *u, int32_t x, int32_t y)
{
    int32_t old_x = u->x, old_y = u->y;
    move_repatriated(w, u, x, y);
    for (size_t i = 0; i < w->unit_count; ++i) {
        smac_sim_unit *p = &w->units[i];
        if (p->alive && p->transport_id == u->id) move_repatriated(w, p, x, y);
    }
    smac_sim_refresh_unit_tile_flag(w, old_x, old_y);
    smac_sim_refresh_unit_tile_flag(w, x, y);
}

static const smac_sim_base *return_base(const smac_world *w, const smac_sim_unit *u)
{
    const smac_sim_base *best = NULL;
    int32_t distance = INT32_MAX;
    uint8_t triad = w->protos[u->proto_id].triad;
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        if (!b->alive || b->faction_id != u->faction_id ||
            !smac_sim_tile_passable_for_triad(w, b->x, b->y,
                smac_world_tile_at_const(w, b->x, b->y), triad) ||
            blocked(w, b->x, b->y, u->faction_id)) continue;
        if (u->home_base_id == (int16_t)i) return b;
        int32_t d = smac_sim_distance(w, u->x, u->y, b->x, b->y);
        if (!best || d < distance || (d == distance && b->id < best->id)) {
            best = b;
            distance = d;
        }
    }
    return best;
}

static void return_to_tile(smac_world *w, smac_sim_unit *u, int owned_only)
{
    int32_t best_x = -1, best_y = -1, distance = INT32_MAX;
    uint8_t triad = w->protos[u->proto_id].triad;
    for (int32_t y = 0; y < (int32_t)w->axis_y; ++y) {
        for (int32_t x = y & 1; x < (int32_t)w->axis_x; x += 2) {
            const smac_sim_tile *t = smac_world_tile_at_const(w, x, y);
            if ((owned_only && t->owner != (int8_t)u->faction_id) ||
                (!owned_only && t->altitude_level > SMAC_MAP_SEA_LEVEL_MAX) ||
                !smac_sim_tile_passable_for_triad(w, x, y, t, triad)) continue;
            int32_t d = smac_sim_distance(w, u->x, u->y, x, y);
            if (d >= distance || blocked(w, x, y, u->faction_id)) continue;
            best_x = x;
            best_y = y;
            distance = d;
        }
    }
    if (best_x >= 0) relocate(w, u, best_x, best_y);
    else smac_sim_kill_unit(w, u);
}

static void repatriate_units(smac_world *w, uint8_t fac, uint8_t foreign_fac)
{
    for (size_t i = 0; i < w->unit_count; ++i) {
        smac_sim_unit *u = &w->units[i];
        if (!u->alive || u->faction_id != fac || u->transport_id) continue;
        const smac_sim_tile *t = smac_world_tile_at_const(w, u->x, u->y);
        uint32_t id;
        if ((!t || t->owner != (int8_t)foreign_fac) &&
            !base_owned_at(w, u->x, u->y, foreign_fac) &&
            smac_world_find_unit_at(w, u->x, u->y, foreign_fac, &id)) continue;
        const smac_sim_base *b = return_base(w, u);
        if (b) relocate(w, u, b->x, b->y);
        else return_to_tile(w, u, 1);
    }
}

static void evacuate_transferred_base(smac_world *w, size_t bi, uint8_t prev_owner)
{
    if (bi >= w->base_count || !w->bases[bi].alive ||
        smac_sim_is_pact(w, w->bases[bi].faction_id, prev_owner))
        return;
    int32_t bx = w->bases[bi].x, by = w->bases[bi].y;
    for (size_t i = 0; i < w->unit_count; ++i) {
        smac_sim_unit *u = &w->units[i];
        if (!u->alive || u->faction_id != prev_owner || u->transport_id ||
            u->x != bx || u->y != by)
            continue;
        const smac_sim_base *b = return_base(w, u);
        if (b) relocate(w, u, b->x, b->y);
        else return_to_tile(w, u, 1);
    }
}

void smac_sim_evacuate_base_tile(smac_world *w, size_t base_idx, uint8_t prev_owner)
{
    if (w && active(w, prev_owner)) evacuate_transferred_base(w, base_idx, prev_owner);
}

void smac_sim_establish_contact(smac_world *w, uint8_t faction_a, uint8_t faction_b)
{
    if (pair(w, faction_a, faction_b)) contact(w, faction_a, faction_b);
}

static void declare_war(smac_world *w, uint8_t a, uint8_t b)
{
    int pact = smac_sim_is_pact(w, a, b);
    set_stance(w, a, b, SMAC_DIPLO_VENDETTA);
    if (pact) {
        repatriate_units(w, a, b);
        repatriate_units(w, b, a);
    }
}

void smac_sim_on_hostile_act(smac_world *w, uint8_t attacker, uint8_t victim)
{
    if (!pair(w, attacker, victim)) return;
    uint16_t flags = smac_world_diplo_flags(w, attacker, victim);
    if (flags & COMMERCE_STANCE) lose_integrity(&w->factions[attacker], 2);
    else if (flags & SMAC_DIPLO_TRUCE) lose_integrity(&w->factions[attacker], 1);
    declare_war(w, attacker, victim);
    change_attitude(w, victim, attacker, -40);
    for (uint8_t ally = 1; ally < SMAC_SIM_MAX_FACTIONS; ++ally)
        if (pair(w, attacker, ally) && smac_sim_is_pact(w, victim, ally) &&
            !smac_sim_is_pact(w, attacker, ally))
            declare_war(w, ally, attacker);
    recalc_bases(w);
}

int smac_world_declare_vendetta(smac_world *w, uint8_t target)
{
    if (!w || !(smac_world_diplo_flags(w, w->active_faction, target) & SMAC_DIPLO_COMMLINK))
        return -1;
    smac_sim_on_hostile_act(w, w->active_faction, target);
    return 0;
}

int smac_world_cancel_pact(smac_world *w, uint8_t target)
{
    if (!w || !smac_sim_is_pact(w, w->active_faction, target)) return -1;
    uint8_t fac = w->active_faction;
    set_stance(w, fac, target, SMAC_DIPLO_TREATY);
    repatriate_units(w, fac, target);
    repatriate_units(w, target, fac);
    recalc_bases(w);
    return 0;
}

static int live_base_index(const smac_world *w, uint32_t id, size_t *index)
{
    return !smac_sim_find_base_index(w, id, index) && w->bases[*index].alive;
}

void smac_sim_prune_stale_offers(smac_world *w)
{
    if (!w) return;
    for (size_t i = 0; i < SMAC_SIM_MAX_OFFERS; ++i) {
        smac_diplo_offer *o = &w->offers[i];
        size_t index;
        if (o->active &&
            (o->from_faction >= SMAC_SIM_MAX_FACTIONS ||
             o->to_faction >= SMAC_SIM_MAX_FACTIONS ||
             w->factions[o->from_faction].eliminated || w->factions[o->to_faction].eliminated ||
             (alien_rivals(w, o->from_faction, o->to_faction) &&
              (o->kind == SMAC_OFFER_TRUCE || o->kind == SMAC_OFFER_TREATY ||
               o->kind == SMAC_OFFER_PACT || o->kind == SMAC_OFFER_SURRENDER)) ||
             !pair(w, o->from_faction, o->to_faction) ||
             !(smac_world_diplo_flags(w, o->from_faction, o->to_faction) & SMAC_DIPLO_COMMLINK) ||
             (o->kind == SMAC_OFFER_DEMAND_WITHDRAW &&
              !withdrawal_demand_active(w, o->from_faction, o->to_faction)) ||
             (o->give_base_id && !live_base_index(w, o->give_base_id, &index)) ||
             (o->want_base_id && !live_base_index(w, o->want_base_id, &index))))
            memset(o, 0, sizeof(*o));
    }
}

static void mark_atrocity_victim(smac_world *w, uint8_t offender, uint8_t victim)
{
    w->factions[offender].diplo_flags[victim] |= SMAC_DIPLO_ATROCITY_VICTIM;
    w->factions[victim].diplo_flags[offender] |= SMAC_DIPLO_ATROCITY_VICTIM;
}

void smac_sim_record_atrocity(smac_world *w, uint8_t offender, uint8_t victim, int major)
{
    if (!active(w, offender)) return;
    if (w->council.charter_repealed) {
        if (pair(w, offender, victim)) change_attitude(w, victim, offender, -30);
        return;
    }
    /* UN Charter minor-atrocity tracking and sanctions apply only to human-on-human acts. */
    if (!major && (smac_sim_faction_is_alien(w, offender) ||
                   (pair(w, offender, victim) && smac_sim_faction_is_alien(w, victim)))) {
        if (pair(w, offender, victim)) {
            declare_war(w, offender, victim);
            mark_atrocity_victim(w, offender, victim);
            w->factions[victim].attitude[offender] = -100;
            recalc_bases(w);
        }
        return;
    }
    smac_sim_faction *f = &w->factions[offender];
    uint8_t *count = major ? &f->major_atrocities : &f->minor_atrocities;
    if (*count < 255) ++*count;

    if (major) {
        f->council_expelled = 1;
        if (w->council.governor_faction == offender) w->council.governor_faction = 0;
        smac_sim_prune_council_faction(w, offender);
        if (f->sanctions_turns < 20) f->sanctions_turns = 20;
        for (uint8_t other = 1; other < SMAC_SIM_MAX_FACTIONS; ++other) {
            if (!pair(w, offender, other)) continue;
            declare_war(w, offender, other);
            w->factions[other].attitude[offender] = -100;
            if (other == victim) mark_atrocity_victim(w, offender, victim);
        }
    } else {
        int penalty = 10 + 5 * (f->minor_atrocities - 1);
        if (penalty > 255) penalty = 255;
        if (f->sanctions_turns < penalty) f->sanctions_turns = (uint8_t)penalty;
        if (pair(w, offender, victim)) {
            declare_war(w, offender, victim);
            mark_atrocity_victim(w, offender, victim);
            w->factions[victim].attitude[offender] = -100;
        }
        for (uint8_t other = 1; other < SMAC_SIM_MAX_FACTIONS; ++other)
            if (other != victim && pair(w, offender, other))
                change_attitude(w, other, offender, -20);
    }
    recalc_bases(w);
}

int smac_world_obliterate_base(smac_world *w, uint32_t base_id)
{
    size_t index;
    if (!w || !active(w, w->active_faction) || !live_base_index(w, base_id, &index))
        return -1;
    uint8_t fac = w->active_faction;
    smac_sim_base *b = &w->bases[index];
    if (b->faction_id != fac) return -1;

    b->alive = 0;
    smac_sim_tile *tile = smac_world_tile_at(w, b->x, b->y);
    if (tile) tile->items &= ~SMAC_ITEM_BASE;
    for (size_t i = 0; i < w->unit_count; ++i) {
        smac_sim_unit *u = &w->units[i];
        if (u->alive && u->home_base_id == (int16_t)index) u->home_base_id = -1;
    }
    uint8_t destroyed[(SMAC_SIM_MAX_BASES + 7) / 8] = {0};
    uint8_t fac_lost[SMAC_SIM_MAX_FACTIONS] = {0};
    destroyed[index / 8] |= (uint8_t)(1u << (index % 8));
    fac_lost[fac] = 1;
    smac_sim_destroy_base_cleanup(w, 0, 0, -1, fac_lost, destroyed);
    if (smac_sim_rule_i32(w->rules, 69, 0, 1) != 0)
        smac_sim_record_atrocity(w, fac, 0, 0);
    return 0;
}

static int valid_offer_tech(const smac_world *w, uint8_t from, uint8_t to, int16_t tech)
{
    return tech == -1 || (tech >= 0 && tech < 128 &&
           smac_sim_faction_has_tech(w, from, tech) && !smac_sim_faction_has_tech(w, to, tech));
}

static int valid_offer_commlink(const smac_world *w, uint8_t from, uint8_t to, uint8_t third)
{
    return !third || (third != from && third != to && active(w, third) &&
           (smac_world_diplo_flags(w, from, third) & SMAC_DIPLO_COMMLINK) &&
           !(smac_world_diplo_flags(w, to, third) & SMAC_DIPLO_COMMLINK));
}

static int valid_offer_base(const smac_world *w, uint8_t fac, uint32_t id)
{
    size_t index;
    return !id || (live_base_index(w, id, &index) && w->bases[index].faction_id == fac);
}

static int surrender_allowed(const smac_world *w, uint8_t from, uint8_t to)
{
    size_t bases[SMAC_SIM_MAX_FACTIONS] = {0};
    size_t units[SMAC_SIM_MAX_FACTIONS] = {0};
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        if (b->alive && (b->faction_id == from || b->faction_id == to)) ++bases[b->faction_id];
    }
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (u->alive && (u->faction_id == from || u->faction_id == to)) ++units[u->faction_id];
    }
    return bases[from] < bases[to] || units[from] < units[to];
}

static int withdrawal_allowed(const smac_world *w, uint8_t from, uint8_t to)
{
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (!u->alive || u->transport_id || u->faction_id != to) continue;
        const smac_sim_tile *tile = smac_world_tile_at_const(w, u->x, u->y);
        if ((tile && tile->owner == (int8_t)from) || base_owned_at(w, u->x, u->y, from))
            return 1;
    }
    return 0;
}

static int withdrawal_demand_active(const smac_world *w, uint8_t from, uint8_t to)
{
    return !(smac_world_diplo_flags(w, from, to) & SMAC_DIPLO_PACT) &&
           withdrawal_allowed(w, from, to);
}

static int gives_concessions(const smac_diplo_offer *o)
{
    return o->give_energy > 0 || o->give_loan_turns > 0 || o->give_maps ||
           o->give_commlink || o->give_base_id || o->give_tech >= 0;
}

static int wants_concessions(const smac_diplo_offer *o)
{
    return o->want_energy || o->want_maps || o->want_commlink ||
           o->want_base_id || o->want_tech != -1;
}

static int validate_offer_terms(const smac_world *w, const smac_diplo_offer *o)
{
    uint8_t from = o->from_faction, to = o->to_faction;
    uint16_t flags = smac_world_diplo_flags(w, from, to);
    if (!pair(w, from, to) || !live_fac(w, from) || !live_fac(w, to) ||
        !(flags & SMAC_DIPLO_COMMLINK) ||
        !o->kind || o->kind >= SMAC_OFFER_COUNT ||
        o->give_maps > 1 || o->want_maps > 1 ||
        o->give_energy < 0 || o->want_energy < 0 ||
        o->give_loan_payment < 0 || o->give_loan_turns > 50 ||
        (o->give_loan_turns == 0) != (o->give_loan_payment == 0) ||
        (o->give_loan_turns && w->factions[from].loan_turns[to] > 0) ||
        !valid_offer_tech(w, from, to, o->give_tech) ||
        !valid_offer_tech(w, to, from, o->want_tech) ||
        !valid_offer_commlink(w, from, to, o->give_commlink) ||
        !valid_offer_commlink(w, to, from, o->want_commlink) ||
        !valid_offer_base(w, from, o->give_base_id) ||
        !valid_offer_base(w, to, o->want_base_id) ||
        (o->give_base_id && o->give_base_id == o->want_base_id) ||
        (o->give_energy > 0 && w->factions[from].energy_credits < o->give_energy) ||
        (o->want_energy > 0 && w->factions[to].energy_credits < o->want_energy))
        return 0;

    if (alien_rivals(w, from, to) &&
        (o->kind == SMAC_OFFER_TRUCE || o->kind == SMAC_OFFER_TREATY ||
         o->kind == SMAC_OFFER_PACT || o->kind == SMAC_OFFER_SURRENDER))
        return 0;

    switch (o->kind) {
    case SMAC_OFFER_TRUCE: return !(flags & COMMERCE_STANCE);
    case SMAC_OFFER_TREATY: return !(flags & (SMAC_DIPLO_VENDETTA | COMMERCE_STANCE));
    case SMAC_OFFER_PACT: return !(flags & (SMAC_DIPLO_VENDETTA | SMAC_DIPLO_PACT));
    case SMAC_OFFER_SURRENDER: return (flags & SMAC_DIPLO_VENDETTA) || surrender_allowed(w, from, to);
    case SMAC_OFFER_DEMAND_WITHDRAW: return !(flags & SMAC_DIPLO_PACT) && withdrawal_allowed(w, from, to);
    case SMAC_OFFER_GIFT: return gives_concessions(o) && !wants_concessions(o);
    default: return 1;
    }
}

static int validate_offer(const smac_world *w, const smac_diplo_offer *o)
{
    return w && o && o->from_faction == w->active_faction && validate_offer_terms(w, o);
}

static int64_t faction_loan_surplus(const smac_world *w, uint8_t fac)
{
    int64_t net = 0;
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        if (!b->alive || b->faction_id != fac) continue;
        if (!(b->state_flags & SMAC_BASE_FLAG_RIOT)) net += b->economy_out;
        if (w->rules && w->rules->facilities) {
            for (uint16_t fid = 0; fid < 128 && fid < w->rules->facility_count; ++fid)
                if (smac_sim_base_has_facility(b, fid) &&
                    !w->rules->facilities[fid].is_project &&
                    w->rules->facilities[fid].maint > 0)
                    net -= w->rules->facilities[fid].maint;
        }
    }
    for (uint8_t c = 1; c < SMAC_SIM_MAX_FACTIONS; ++c)
        if (w->factions[fac].loan_turns[c] > 0)
            net -= w->factions[fac].loan_payment[c];
    return net > 0 ? net : 0;
}

static int64_t backed_loan_value(const smac_world *w, const smac_diplo_offer *o)
{
    if (!o->give_loan_turns) return 0;
    const smac_sim_faction *from = &w->factions[o->from_faction];
    if (from->integrity < 3 || from->minor_atrocities || from->major_atrocities) return 0;
    int64_t surplus = faction_loan_surplus(w, o->from_faction);
    if (o->give_loan_payment > surplus) return 0;
    return ((int64_t)o->give_loan_payment * o->give_loan_turns) / 2;
}

static int ai_accepts_offer(const smac_world *w, const smac_diplo_offer *o)
{
    int64_t loan_val = backed_loan_value(w, o);
    if (o->give_loan_turns && !loan_val) return 0;
    if (o->kind == SMAC_OFFER_GIFT && gives_concessions(o) && !wants_concessions(o)) return 1;

    const smac_sim_faction *from = &w->factions[o->from_faction];
    int64_t score = smac_world_faction_attitude(w, o->to_faction, o->from_faction)
        + 5 * from->integrity - 5 * from->minor_atrocities - 20 * from->major_atrocities;
    if (w->smart_ai && (o->kind == SMAC_OFFER_TRUCE || o->kind == SMAC_OFFER_TREATY ||
                        o->kind == SMAC_OFFER_PACT)) {
        int shared = 0;
        for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS && shared < 2; ++f)
            if (f != o->from_faction && f != o->to_faction && live_fac(w, f) &&
                (from->diplo_flags[f] & w->factions[o->to_faction].diplo_flags[f] & SMAC_DIPLO_VENDETTA))
                ++shared;
        score += 10 * shared;
    }
    score += (int64_t)o->give_energy - o->want_energy + loan_val;
    score += 15 * (o->give_maps - o->want_maps) +
             20 * (!!o->give_commlink - !!o->want_commlink) +
             40 * ((o->give_tech >= 0) - (o->want_tech >= 0)) +
             100 * (!!o->give_base_id - !!o->want_base_id);
    return score >= 0;
}

static void apply_accepted_offer(smac_world *w, const smac_diplo_offer *o)
{
    uint8_t from = o->from_faction, to = o->to_faction;
    smac_sim_faction *giver = &w->factions[from], *receiver = &w->factions[to];
    giver->energy_credits = clamp_i32((int64_t)giver->energy_credits - o->give_energy + o->want_energy);
    receiver->energy_credits = clamp_i32((int64_t)receiver->energy_credits - o->want_energy + o->give_energy);
    int64_t loan_val = backed_loan_value(w, o);
    if (o->give_loan_turns) {
        giver->loan_turns[to] = o->give_loan_turns;
        giver->loan_payment[to] = o->give_loan_payment;
    }
    if (o->give_tech >= 0) smac_sim_grant_tech(w, to, o->give_tech);
    if (o->want_tech >= 0) smac_sim_grant_tech(w, from, o->want_tech);

    if (o->give_maps || o->want_maps) {
        unsigned from_mask = 1u << from, to_mask = 1u << to;
        for (size_t i = 0; i < w->tile_count; ++i) {
            smac_sim_tile *tile = &w->tiles[i];
            unsigned visible = tile->visibility_mask;
            if (o->give_maps && (visible & from_mask)) tile->visibility_mask |= to_mask;
            if (o->want_maps && (visible & to_mask)) tile->visibility_mask |= from_mask;
        }
    }
    if (o->give_commlink) contact(w, to, o->give_commlink);
    if (o->want_commlink) contact(w, from, o->want_commlink);

    switch (o->kind) {
    case SMAC_OFFER_TRUCE: set_stance(w, from, to, SMAC_DIPLO_TRUCE); break;
    case SMAC_OFFER_TREATY: set_stance(w, from, to, SMAC_DIPLO_TREATY); break;
    case SMAC_OFFER_PACT: set_stance(w, from, to, SMAC_DIPLO_PACT); break;
    case SMAC_OFFER_SURRENDER:
        set_stance(w, from, to, SMAC_DIPLO_PACT);
        giver->diplo_flags[to] |= SMAC_DIPLO_SURRENDERED;
        break;
    default: break;
    }

    size_t give_bi = w->base_count, want_bi = w->base_count;
    if (o->give_base_id && live_base_index(w, o->give_base_id, &give_bi))
        smac_sim_transfer_base(w, give_bi, to);
    if (o->want_base_id && live_base_index(w, o->want_base_id, &want_bi))
        smac_sim_transfer_base(w, want_bi, from);
    evacuate_transferred_base(w, give_bi, from);
    evacuate_transferred_base(w, want_bi, to);

    switch (o->kind) {
    case SMAC_OFFER_DEMAND_WITHDRAW: repatriate_units(w, to, from); break;
    case SMAC_OFFER_GIFT:
        if (gives_concessions(o) && !wants_concessions(o)) {
            int64_t val = (int64_t)o->give_energy +
                          loan_val +
                          15 * o->give_maps + 20 * (!!o->give_commlink) +
                          40 * (o->give_tech >= 0) + 100 * (!!o->give_base_id);
            int boost = val >= 25 ? 15 : (int)(val * 15 / 25);
            if (boost > 0) change_attitude(w, to, from, boost);
        }
        break;
    default: break;
    }
    smac_sim_update_contacts(w);
    recalc_bases(w);
    smac_sim_check_corner_foil(w);
    smac_sim_check_eliminations(w);
    (void)smac_world_check_victory(w);
}

static void apply_offer_refusal(smac_world *w, const smac_diplo_offer *o)
{
    uint8_t from = o->from_faction, to = o->to_faction;
    if (o->kind == SMAC_OFFER_DEMAND) {
        change_attitude(w, from, to, -15);
    } else if (o->kind == SMAC_OFFER_DEMAND_WITHDRAW) {
        if (!withdrawal_demand_active(w, from, to)) return;
        if (smac_world_diplo_flags(w, to, from) & SMAC_DIPLO_TREATY) {
            smac_sim_on_hostile_act(w, to, from);
        } else {
            change_attitude(w, from, to, -20);
            w->factions[to].diplo_flags[from] |= SMAC_DIPLO_DEMAND_WITHDRAW;
        }
    }
}

int smac_world_propose_diplomacy(smac_world *w, const smac_diplo_offer *proposal,
                                 uint32_t *out_offer_id, int *out_accepted)
{
    if (!validate_offer(w, proposal) || w->sunspot_turns > 0) return -1;

    smac_diplo_offer copy = *proposal;
    if (w->factions[copy.to_faction].is_human) {
        for (size_t i = 0; i < SMAC_SIM_MAX_OFFERS; ++i) {
            if (w->offers[i].active) continue;
            if (!w->next_offer_id) w->next_offer_id = 1;
            copy.id = w->next_offer_id++;
            copy.active = 1;
            copy.created_turn = w->turn;
            w->offers[i] = copy;
            if (out_offer_id) *out_offer_id = copy.id;
            if (out_accepted) *out_accepted = 0;
            return 0;
        }
        return -1;
    }

    int accepted = ai_accepts_offer(w, &copy);
    if (accepted) apply_accepted_offer(w, &copy);
    else apply_offer_refusal(w, &copy);
    if (out_offer_id) *out_offer_id = 0;
    if (out_accepted) *out_accepted = accepted;
    return 0;
}

int smac_world_respond_offer(smac_world *w, uint32_t offer_id, int accept)
{
    if (!w || (accept && w->sunspot_turns > 0)) return -1;
    for (size_t i = 0; i < SMAC_SIM_MAX_OFFERS; ++i) {
        smac_diplo_offer *o = &w->offers[i];
        if (!o->active || o->id != offer_id || o->to_faction != w->active_faction) continue;

        smac_diplo_offer copy = *o;
        if (accept && !validate_offer_terms(w, &copy)) return -1;
        if (!accept && copy.kind == SMAC_OFFER_DEMAND_WITHDRAW &&
            !withdrawal_demand_active(w, copy.from_faction, copy.to_faction)) {
            memset(o, 0, sizeof(*o));
            return 0;
        }
        memset(o, 0, sizeof(*o));
        if (accept) apply_accepted_offer(w, &copy);
        else apply_offer_refusal(w, &copy);
        return 0;
    }
    return -1;
}

int smac_world_cancel_offer(smac_world *w, uint32_t offer_id)
{
    if (!w) return -1;
    for (size_t i = 0; i < SMAC_SIM_MAX_OFFERS; ++i) {
        smac_diplo_offer *o = &w->offers[i];
        if (o->active && o->id == offer_id && o->from_faction == w->active_faction) {
            memset(o, 0, sizeof(*o));
            return 0;
        }
    }
    return -1;
}

void smac_sim_advance_diplomacy_turn(smac_world *w, uint8_t fac)
{
    if (!w) return;
    scrub_inactive_diplomacy(w);
    if (!active(w, fac)) return;
    smac_sim_faction *debtor = &w->factions[fac];
    for (uint8_t cred = 0; cred < SMAC_SIM_MAX_FACTIONS; ++cred) {
        if (!debtor->loan_turns[cred]) continue;

        int32_t payment = debtor->loan_payment[cred];
        if (debtor->energy_credits < payment) {
            payment = nonnegative_i32(debtor->energy_credits);
            lose_integrity(debtor, 1);
            change_attitude(w, cred, fac, -20);
        }
        debtor->energy_credits -= payment;
        smac_sim_faction *creditor = &w->factions[cred];
        creditor->energy_credits = clamp_i32((int64_t)creditor->energy_credits + payment);
        if (!--debtor->loan_turns[cred]) debtor->loan_payment[cred] = 0;
    }
    if (debtor->sanctions_turns && !--debtor->sanctions_turns) recalc_bases(w);
}

void smac_sim_advance_diplomacy_round(smac_world *w)
{
    if (!w) return;
    for (uint8_t a = 1; a < SMAC_SIM_MAX_FACTIONS; ++a) {
        for (uint8_t b = a + 1; b < SMAC_SIM_MAX_FACTIONS; ++b) {
            smac_sim_faction *first = &w->factions[a], *second = &w->factions[b];
            if (!(first->diplo_flags[b] & SMAC_DIPLO_TRUCE)) continue;
            if (first->truce_turns[b]) --first->truce_turns[b];
            second->truce_turns[a] = first->truce_turns[b];
            if (!first->truce_turns[b]) {
                first->diplo_flags[b] &= ~SMAC_DIPLO_TRUCE;
                second->diplo_flags[a] &= ~SMAC_DIPLO_TRUCE;
            }
        }
    }
}

static int council_eligible(const smac_world *w, uint8_t fac)
{
    return live_fac(w, fac) && !w->factions[fac].council_expelled &&
           !faction_mod(w, fac, "ALIEN");
}

int32_t smac_world_council_votes(const smac_world *w, uint8_t fac)
{
    if (!council_eligible(w, fac)) return 0;

    int64_t pop_sum = 0;
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        if (b->alive && b->faction_id == fac) pop_sum += b->pop_size;
    }
    int32_t mult = mod_value(w, fac, "VOTES", 1);
    if (mult < 1) mult = 1;
    int64_t votes = pop_sum * mult;
    if (smac_sim_faction_has_project(w, fac, "Empath Guild")) votes = votes * 3 / 2;
    if (smac_sim_faction_has_project(w, fac, "Clinical Immortality")) votes *= 2;
    return nonnegative_i32(votes);
}

static int proposal_prereq_met(const smac_world *w, uint8_t fac, uint8_t prop)
{
    if (w->rules && w->rules->proposals && prop < w->rules->proposal_count) {
        int32_t preq = w->rules->proposals[prop].preq_idx;
        return preq != SMAC_PREQ_DISABLE && smac_sim_faction_has_tech(w, fac, (int16_t)preq);
    }
    return 1;
}

int smac_world_can_convene_council(const smac_world *w, uint8_t fac, uint8_t prop)
{
    if (!w || w->sunspot_turns > 0 || !council_eligible(w, fac) || w->council.session_active ||
        prop >= SMAC_PROPOSAL_COUNT || !proposal_prereq_met(w, fac, prop)) return 0;

    const smac_council_state *s = &w->council;
    int32_t cd = smac_sim_rule_i32(w->rules, 45, 0, 20);
    if (cd < 0) cd = 0;
    if (s->last_council_turn && w->turn < s->last_council_turn + (uint32_t)cd) return 0;

    int eligible_n = 1;
    for (uint8_t other = 1; other < SMAC_SIM_MAX_FACTIONS; ++other) {
        if (other == fac || !council_eligible(w, other)) continue;
        if (!(w->factions[fac].diplo_flags[other] & SMAC_DIPLO_COMMLINK)) return 0;
        ++eligible_n;
    }
    if (eligible_n < 2) return 0;

    switch (prop) {
    case SMAC_PROPOSAL_SUPREME_LEADER:
        return (w->game_rules & SMAC_RULE_VICTORY_DIPLOMATIC) != 0 &&
               !w->victory_type && !w->game_continued && !any_alien_alive(w);
    case SMAC_PROPOSAL_SALVAGE_CORE: return !s->core_salvaged;
    case SMAC_PROPOSAL_GLOBAL_TRADE_PACT: return !s->global_trade_pact;
    case SMAC_PROPOSAL_REPEAL_TRADE_PACT: return s->global_trade_pact;
    case SMAC_PROPOSAL_LAUNCH_SOLAR_SHADE: return s->solar_shade_level == 0;
    case SMAC_PROPOSAL_INCREASE_SOLAR_SHADE: return s->solar_shade_level >= 1 && s->solar_shade_level < 3;
    case SMAC_PROPOSAL_MELT_POLAR_CAPS: return !s->polar_caps_melted;
    case SMAC_PROPOSAL_REPEAL_CHARTER: return !s->charter_repealed;
    case SMAC_PROPOSAL_REINSTATE_CHARTER: return s->charter_repealed;
    default: return 1;
    }
}

static int base_has_pressure_dome(const smac_world *w, const smac_sim_base *b)
{
    if (!w->rules || !w->rules->facilities) return 0;
    for (uint16_t i = 0; i < 128 && i < w->rules->facility_count; ++i)
        if (smac_sim_base_has_facility(b, i) &&
            smac_txt_ieq(w->rules->facilities[i].name, "Pressure Dome")) return 1;
    return 0;
}

static void cancel_council_terraforms(smac_world *w)
{
    for (int32_t y = 0; y < (int32_t)w->axis_y; ++y)
        for (int32_t x = y & 1; x < (int32_t)w->axis_x; x += 2)
            smac_sim_cancel_illegal_terraforms(w, x, y);
}

static void raise_land_for_solar_shade(smac_world *w)
{
    ++w->council.solar_shade_level;
    for (size_t i = 0; i < w->tile_count; ++i) {
        smac_sim_tile *t = &w->tiles[i];
        if (t->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX && (t->items & SMAC_ITEM_BASE))
            t->altitude_level = SMAC_MAP_SEA_LEVEL_MAX;
        else if (t->altitude_level < 7)
            ++t->altitude_level;
    }
    cancel_council_terraforms(w);
    for (size_t i = 0; i < w->unit_count; ++i) {
        smac_sim_unit *u = &w->units[i];
        if (!u->alive || u->transport_id || w->protos[u->proto_id].triad != 1) continue;
        const smac_sim_tile *t = smac_world_tile_at_const(w, u->x, u->y);
        if (!smac_sim_tile_passable_for_triad(w, u->x, u->y, t, 1))
            return_to_tile(w, u, 0);
    }
}

static void melt_polar_caps(smac_world *w)
{
    const uint32_t improvements = SMAC_ITEM_FARM | SMAC_ITEM_ENRICHER | SMAC_ITEM_MINE |
        SMAC_ITEM_SOLAR | SMAC_ITEM_FOREST | SMAC_ITEM_ROAD | SMAC_ITEM_MAGTUBE |
        SMAC_ITEM_BUNKER | SMAC_ITEM_AIRBASE | SMAC_ITEM_SENSOR | SMAC_ITEM_CONDENSER |
        SMAC_ITEM_MIRROR | SMAC_ITEM_BOREHOLE;
    uint8_t destroyed[(SMAC_SIM_MAX_BASES + 7) / 8] = {0};
    uint8_t fac_lost[SMAC_SIM_MAX_FACTIONS] = {0};
    int any_destroyed = 0;
    w->council.polar_caps_melted = 1;

    for (size_t i = 0; i < w->base_count; ++i) {
        smac_sim_base *b = &w->bases[i];
        if (!b->alive) continue;
        smac_sim_tile *t = smac_world_tile_at(w, b->x, b->y);
        if (!t || t->altitude_level != SMAC_MAP_SEA_LEVEL_MAX + 1 ||
            base_has_pressure_dome(w, b)) continue;
        b->alive = 0;
        t->items &= ~SMAC_ITEM_BASE;
        destroyed[i / 8] |= (uint8_t)(1u << (i % 8));
        fac_lost[b->faction_id] = 1;
        any_destroyed = 1;
    }
    for (size_t i = 0; i < w->tile_count; ++i) {
        smac_sim_tile *t = &w->tiles[i];
        if (t->altitude_level == SMAC_MAP_SEA_LEVEL_MAX + 1) t->items &= ~improvements;
        if (t->altitude_level > 0) --t->altitude_level;
    }
    for (size_t i = 0; i < w->unit_count; ++i) {
        smac_sim_unit *u = &w->units[i];
        if (!u->alive) continue;
        if (u->home_base_id >= 0 && (size_t)u->home_base_id < w->base_count &&
            (destroyed[u->home_base_id / 8] & (1u << (u->home_base_id % 8))))
            u->home_base_id = -1;
        if (u->transport_id || w->protos[u->proto_id].triad != 0) continue;
        const smac_sim_tile *t = smac_world_tile_at_const(w, u->x, u->y);
        if (t && t->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX && !(t->items & SMAC_ITEM_BASE))
            smac_sim_kill_unit(w, u);
    }
    cancel_council_terraforms(w);
    if (any_destroyed) smac_sim_destroy_base_cleanup(w, 0, 0, -1, fac_lost, destroyed);
}

static void apply_council_policy(smac_world *w, uint8_t proposal_idx, uint8_t eligible_mask)
{
    smac_council_state *s = &w->council;
    switch (proposal_idx) {
    case SMAC_PROPOSAL_SALVAGE_CORE:
        s->core_salvaged = 1;
        for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f)
            if (eligible_mask & (1u << f))
                w->factions[f].energy_credits =
                    clamp_i32((int64_t)w->factions[f].energy_credits + 500);
        break;
    case SMAC_PROPOSAL_GLOBAL_TRADE_PACT: s->global_trade_pact = 1; break;
    case SMAC_PROPOSAL_REPEAL_TRADE_PACT: s->global_trade_pact = 0; break;
    case SMAC_PROPOSAL_LAUNCH_SOLAR_SHADE:
    case SMAC_PROPOSAL_INCREASE_SOLAR_SHADE: raise_land_for_solar_shade(w); break;
    case SMAC_PROPOSAL_MELT_POLAR_CAPS: melt_polar_caps(w); break;
    case SMAC_PROPOSAL_REPEAL_CHARTER:
        s->charter_repealed = 1;
        for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f) {
            if (!active(w, f)) continue;
            w->factions[f].sanctions_turns = 0;
            w->factions[f].council_expelled = 0;
        }
        break;
    case SMAC_PROPOSAL_REINSTATE_CHARTER: s->charter_repealed = 0; break;
    default: break;
    }
}

static void clear_council_session(smac_council_state *s)
{
    s->session_active = 0;
    s->caller_faction = 0;
    s->proposal_idx = 0;
    s->candidate_a = 0;
    s->candidate_b = 0;
    s->eligible_mask = 0;
    s->voted_mask = 0;
    memset(s->votes, 0, sizeof(s->votes));
}

static void record_council_session(smac_world *w)
{
    w->council.last_proposal_idx = w->council.proposal_idx;
    w->council.last_council_turn = w->turn;
    w->council.last_passed = 0;
}

static void finish_council_session(smac_world *w)
{
    smac_council_state snap = w->council;
    record_council_session(w);
    clear_council_session(&w->council);
    if (w->bugfix_rules) {
        /* Several factions can be eliminated before their session entries are pruned. */
        int remaining = 0;
        for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f) {
            if (!council_eligible(w, f)) snap.eligible_mask &= ~(1u << f);
            remaining += (snap.eligible_mask & (1u << f)) != 0;
        }
        if (remaining < 2 || !(snap.eligible_mask & (1u << snap.caller_faction)) ||
            (snap.proposal_idx <= SMAC_PROPOSAL_SUPREME_LEADER &&
             (!(snap.eligible_mask & (1u << snap.candidate_a)) ||
              !(snap.eligible_mask & (1u << snap.candidate_b))))) return;
    }
    if (snap.proposal_idx <= SMAC_PROPOSAL_SUPREME_LEADER) {
        int64_t va = 0, vb = 0, total = 0;
        for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f) {
            if (!(snap.eligible_mask & (1u << f))) continue;
            int32_t weight = smac_world_council_votes(w, f);
            total += weight;
            if (snap.votes[f] == snap.candidate_a) va += weight;
            else if (snap.votes[f] == snap.candidate_b) vb += weight;
        }
        if (va != vb) {
            uint8_t winner = va > vb ? snap.candidate_a : snap.candidate_b;
            if (snap.proposal_idx == SMAC_PROPOSAL_ELECT_GOVERNOR) {
                w->council.governor_faction = winner;
                w->council.last_passed = 1;
                smac_sim_update_contacts(w);
            } else if (!w->victory_type && !w->game_continued && !any_alien_alive(w) &&
                       (w->game_rules & SMAC_RULE_VICTORY_DIPLOMATIC) &&
                       total > 0 && (va > vb ? va : vb) * 4 >= total * 3) {
                uint8_t defiant_mask = 0;
                for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f) {
                    if (f == winner || !live_fac(w, f) ||
                        is_surrendered_any(w, f) ||
                        smac_sim_is_pact(w, winner, f)) continue;
                    if ((w->factions[f].diplo_flags[winner] & SMAC_DIPLO_ATROCITY_VICTIM) ||
                        smac_world_faction_attitude(w, f, winner) <= -60)
                        defiant_mask |= (uint8_t)(1u << f);
                }
                w->council.last_passed = 1;
                if (defiant_mask) {
                    w->council_supreme_leader = winner;
                    w->council_defied_mask = defiant_mask;
                    for (uint8_t d = 1; d < SMAC_SIM_MAX_FACTIONS; ++d) {
                        if (!(defiant_mask & (1u << d))) continue;
                        for (uint8_t l = 1; l < SMAC_SIM_MAX_FACTIONS; ++l) {
                            if (!(defiant_mask & (1u << l)) && live_fac(w, l) &&
                                !(w->factions[l].diplo_flags[d] & SMAC_DIPLO_SURRENDERED))
                                set_stance(w, l, d, SMAC_DIPLO_VENDETTA);
                        }
                    }
                } else {
                    w->council_supreme_leader = 0;
                    w->council_defied_mask = 0;
                    smac_sim_on_diplomatic_victory(w, winner);
                }
            }
        }
    } else {
        int eligible_n = 0, yea = 0, nay = 0;
        for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f) {
            if (!(snap.eligible_mask & (1u << f))) continue;
            ++eligible_n;
            yea += snap.votes[f] == 1;
            nay += snap.votes[f] == 2;
        }
        uint8_t governor = snap.governor_faction;
        int vetoed = governor && (snap.eligible_mask & (1u << governor)) && snap.votes[governor] == 3;
        if (vetoed ? eligible_n > 1 && yea == eligible_n - 1 : yea > nay) {
            w->council.last_passed = 1;
            apply_council_policy(w, snap.proposal_idx, snap.eligible_mask);
        }
    }
    recalc_bases(w);
}

void smac_sim_prune_council_faction(smac_world *w, uint8_t offender)
{
    smac_council_state *s = &w->council;
    if (!s->session_active) return;
    s->eligible_mask &= ~(1u << offender);
    s->voted_mask &= ~(1u << offender);
    s->votes[offender] = 0;

    int remaining = 0;
    for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f)
        remaining += (s->eligible_mask & (1u << f)) != 0;
    if (remaining < 2 || offender == s->caller_faction ||
        (s->proposal_idx <= SMAC_PROPOSAL_SUPREME_LEADER &&
         (offender == s->candidate_a || offender == s->candidate_b))) {
        record_council_session(w);
        clear_council_session(s);
    } else if (s->voted_mask == s->eligible_mask) {
        finish_council_session(w);
    }
}

static uint8_t council_ai_vote(const smac_world *w, uint8_t fac)
{
    const smac_council_state *s = &w->council;
    if (s->proposal_idx <= SMAC_PROPOSAL_SUPREME_LEADER) {
        uint8_t a = s->candidate_a, b = s->candidate_b;
        if (fac == a || fac == b) return fac;
        int32_t aa = smac_world_faction_attitude(w, fac, a);
        int32_t ab = smac_world_faction_attitude(w, fac, b);
        if (aa == ab) return a < b ? a : b;
        return aa > ab ? a : b;
    }
    if (s->proposal_idx == SMAC_PROPOSAL_GLOBAL_TRADE_PACT ||
        s->proposal_idx == SMAC_PROPOSAL_SALVAGE_CORE) return 1;
    return w->factions[s->caller_faction].sanctions_turns ||
           smac_world_faction_attitude(w, fac, s->caller_faction) < 0 ? 2 : 1;
}

int smac_world_convene_council(smac_world *w, uint8_t prop)
{
    if (!w || !smac_world_can_convene_council(w, w->active_faction, prop)) return -1;

    smac_council_state *s = &w->council;
    clear_council_session(s);
    s->session_active = 1;
    s->caller_faction = w->active_faction;
    s->proposal_idx = prop;
    int32_t best = -1, second = -1;
    for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f) {
        if (!council_eligible(w, f)) continue;
        s->eligible_mask |= 1u << f;
        if (prop > SMAC_PROPOSAL_SUPREME_LEADER) continue;
        int32_t weight = smac_world_council_votes(w, f);
        if (weight > best) {
            second = best;
            s->candidate_b = s->candidate_a;
            best = weight;
            s->candidate_a = f;
        } else if (weight > second) {
            second = weight;
            s->candidate_b = f;
        }
    }
    for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f) {
        if (!(s->eligible_mask & (1u << f)) || w->factions[f].is_human) continue;
        s->votes[f] = council_ai_vote(w, f);
        s->voted_mask |= 1u << f;
    }
    if (s->voted_mask == s->eligible_mask) finish_council_session(w);
    return 0;
}

int smac_world_cast_council_vote(smac_world *w, uint8_t vote)
{
    if (!w || !live_fac(w, w->active_faction)) return -1;
    uint8_t fac = w->active_faction;
    unsigned bit = 1u << fac;
    smac_council_state *s = &w->council;
    if (!s->session_active || !(s->eligible_mask & bit) || (s->voted_mask & bit)) return -1;
    if (s->proposal_idx <= SMAC_PROPOSAL_SUPREME_LEADER) {
        if (vote && vote != s->candidate_a && vote != s->candidate_b) return -1;
    } else if (vote > 2 && (vote != 3 || fac != s->governor_faction)) {
        return -1;
    }
    s->votes[fac] = vote;
    s->voted_mask |= bit;
    if (s->voted_mask == s->eligible_mask) finish_council_session(w);
    return 0;
}
