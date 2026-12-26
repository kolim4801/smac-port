/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "sim/internal.h"
#include "fmt/txt.h"

#include <stdio.h>
#include <string.h>

static int ascii_fold(unsigned char c)
{
    return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c;
}

static const char *ascii_prefix_ci(const char *text, const char *prefix)
{
    while (*prefix) {
        if (ascii_fold(*text) != ascii_fold(*prefix++)) return NULL;
        ++text;
    }
    return text;
}

static int ascii_equal_ci(const char *text, const char *word)
{
    const char *end = ascii_prefix_ci(text, word);
    return end && !*end;
}

int32_t smac_sim_rule_tech_idx(const smac_rules *r, size_t row_idx)
{
    if (!r || !r->rules || row_idx >= r->rule_count) return SMAC_PREQ_DISABLE;
    const char *id = r->rules[row_idx].raw[0];
    if (ascii_equal_ci(id, "None")) return SMAC_PREQ_NONE;
    if (!*id || ascii_equal_ci(id, "Disable") || !r->techs) return SMAC_PREQ_DISABLE;
    for (size_t t = 0; t < r->tech_count && t < 128; ++t) {
        if (ascii_equal_ci(r->techs[t].id, id)) return (int32_t)t;
    }
    return SMAC_PREQ_DISABLE;
}

static int64_t clamp(int64_t value, int64_t low, int64_t high)
{
    if (value < low) return low;
    return value > high ? high : value;
}

static int valid_components(const smac_rules *r, uint8_t chassis, uint8_t weapon,
                            uint8_t armor, uint8_t reactor)
{
    return r && r->chassis && chassis < r->chassis_count &&
           r->weapons && weapon < r->weapon_count &&
           r->defenses && armor < r->defense_count &&
           (!r->reactors || reactor < r->reactor_count);
}

static int32_t reactor_power(const smac_rules *r, uint8_t id)
{
    if (r && r->reactors && id < r->reactor_count && r->reactors[id].power > 0)
        return r->reactors[id].power;
    return 1;
}

static int64_t ability_add(const smac_ability *ability, int32_t triad,
                           int64_t w, int64_t a, int64_t s)
{
    if (ability->cost > 0) return ability->cost;
    switch (ability->cost) {
    case 0: return (ability->flags & (1u << 10)) && triad == 0;
    case -1: return a > 0 ? clamp(w / a, 0, 2) : 2;
    case -2: return w;
    case -3: return a;
    case -4: return s;
    case -5: return w + a;
    case -6: return w + s;
    case -7: return a + s > 2 ? a + s - 2 : 0;
    default: return 0;
    }
}

int32_t smac_sim_calc_proto_cost(const smac_rules *r, uint8_t chassis_id, uint8_t weapon_id,
                                 uint8_t armor_id, uint8_t reactor_id, uint32_t ability_flags)
{
    if (!valid_components(r, chassis_id, weapon_id, armor_id, reactor_id) ||
        (ability_flags && r->ability_count && !r->abilities)) return -1;

    const smac_chassis *ch = &r->chassis[chassis_id];
    const smac_weapon *wp = &r->weapons[weapon_id];
    const smac_defense *df = &r->defenses[armor_id];
    int32_t reactor = (int32_t)clamp(reactor_power(r, reactor_id), 1, 4);
    int64_t w = wp->cost > 0 ? wp->cost : 0;
    int64_t a = df->cost > 0 ? df->cost : 0;
    int64_t s = ch->cost > 0 ? ch->cost : 0;
    if (ch->missile) {
        if (wp->offense == 99) return (int32_t)clamp(w, 1, 255);
        if (wp->mode == 13 || wp->mode == 14)
            return (int32_t)clamp((w * reactor + 1) / 2, 1, 255);
        return (int32_t)clamp(w / (1 << reactor), 1, 255);
    }

    int32_t triad = ch->triad;
    int64_t weff = w < (a + 1) / 2 ? (a + 1) / 2 : w;
    int64_t aeff = a;
    if (triad == 1) aeff = a / 2 < 1 ? 1 : a / 2;
    if (triad == 2) aeff = a * 2;

    int64_t abil_cost = 0;
    unsigned paid = 0;
    for (size_t i = 0; i < r->ability_count && i < 32; ++i) {
        if (!(ability_flags & (UINT32_C(1) << i))) continue;
        int64_t add = ability_add(&r->abilities[i], triad, w, a, s);
        abil_cost += add;
        paid += add > 0;
    }
    abil_cost += paid >= 2;

    /* Air component costs can push the product past INT64_MAX. */
    uint64_t num = (uint64_t)weff * (uint64_t)(aeff + s);
    uint64_t div = UINT64_C(1) << (reactor + 1);
    int64_t cost;
    if (ch->speed == 1 || triad == 1) cost = (int64_t)((num / div) / 2) + 1;
    else if (triad == 2 && wp->offense != 0) cost = (int64_t)((num / div) / 4) + 1;
    else cost = (int64_t)((num + div / 2) / div);
    if (wp->offense != 0 && w > 1 && a > 1) {
        ++cost;
        cost += triad == 0 && s > 1;
    }

    int64_t min_cost = w == 1 && a == 1 && s == 1 && abil_cost == 0
        ? 1 : reactor * 2 - reactor / 2;
    cost = clamp(cost, min_cost, 255);
    if (abil_cost > 0) cost = (cost * (4 + abil_cost) + 2) / 4;
    return (int32_t)clamp(cost, 1, 255);
}

uint8_t smac_sim_calc_proto_carry(const smac_rules *r, uint8_t chassis_id, uint8_t weapon_id,
                                 uint8_t reactor_id, uint32_t ability_flags)
{
    if (!r || !r->chassis || chassis_id >= r->chassis_count ||
        !r->weapons || weapon_id >= r->weapon_count ||
        (r->reactors && reactor_id >= r->reactor_count)) return 0;

    const smac_weapon *wp = &r->weapons[weapon_id];
    if (!(wp->offense == 0 && wp->mode == 7) && !(ability_flags & SMAC_ABIL_CARRIER_DECK))
        return 0;
    int64_t cargo = r->chassis[chassis_id].cargo;
    int64_t base = (cargo > 0 ? cargo : 1) * reactor_power(r, reactor_id);
    if (base >= 255) return 255;
    if (ability_flags & SMAC_ABIL_HEAVY_TRANSPORT) base = (base * 3 + 1) / 2;
    return (uint8_t)clamp(base, 0, 255);
}

static int active_faction(const smac_world *w, uint8_t fac)
{
    return w && fac > 0 && fac < SMAC_SIM_MAX_FACTIONS && w->factions[fac].active;
}

static int has_prereq(const smac_world *w, uint8_t fac, int32_t preq)
{
    return preq >= SMAC_PREQ_NONE && preq <= INT16_MAX &&
           smac_sim_faction_has_tech(w, fac, (int16_t)preq);
}

static int legal_ability(const smac_ability *ability, const smac_chassis *ch,
                         const smac_weapon *wp, const smac_defense *df)
{
    uint32_t flags = ability->flags;
    int combat = wp->offense != 0;
    int probe = !combat && wp->mode == 11;
    uint32_t unit_class = combat ? 0x008u : wp->mode == 9 ? 0x010u : 0x020u;
    return (flags & (1u << ch->triad)) && (flags & unit_class) &&
           !(flags & (probe ? 0x040u : 0x800u)) &&
           (!(flags & 0x080u) || (wp->offense >= 0 && df->defense >= 0)) &&
           (!(flags & 0x100u) || (!combat && wp->mode == 7)) &&
           (!(flags & 0x200u) || ch->speed <= 1);
}

int smac_world_proto_legal(const smac_world *w, uint8_t faction_id, const smac_proto_spec *spec)
{
    if (!active_faction(w, faction_id) || !spec ||
        !valid_components(w->rules, spec->chassis_id, spec->weapon_id,
                          spec->armor_id, spec->reactor_id)) return 0;
    const smac_rules *r = w->rules;
    const smac_chassis *ch = &r->chassis[spec->chassis_id];
    const smac_weapon *wp = &r->weapons[spec->weapon_id];
    const smac_defense *df = &r->defenses[spec->armor_id];
    if (ch->triad < 0 || ch->triad > 2 ||
        !has_prereq(w, faction_id, ch->preq_idx) ||
        !has_prereq(w, faction_id, wp->preq_idx) ||
        !has_prereq(w, faction_id, df->preq_idx) ||
        (r->reactors && !has_prereq(w, faction_id, r->reactors[spec->reactor_id].preq_idx)))
        return 0;

    int payload = wp->offense == 99 || wp->mode == 13 || wp->mode == 14 ||
                  (wp->offense > 0 && ascii_prefix_ci(wp->name, "Conventional"));
    if (ch->missile) {
        if (!payload || spec->armor_id || spec->ability_flags) return 0;
    } else if (payload) return 0;

    if (wp->offense == 0) {
        switch (wp->mode) {
        case 7: if (ch->triad != 1) return 0; break;
        case 8: case 9: case 10: if (ch->triad > 1) return 0; break;
        case 11: if (ch->missile) return 0; break;
        case 13: case 14: if (!ch->missile) return 0; break;
        default: return 0;
        }
    }

    if (!spec->ability_flags) return 1;
    if (!r->abilities) return 0;
    uint32_t free_mask = smac_sim_faction_free_abilities(w, faction_id, spec->chassis_id,
                                                        spec->weapon_id, spec->armor_id);
    unsigned limit = has_prereq(w, faction_id, smac_sim_rule_tech_idx(r, 52)) ? 2 : 1;
    unsigned count = 0;
    for (unsigned i = 0; i < 32; ++i) {
        if (!(spec->ability_flags & (UINT32_C(1) << i))) continue;
        if (i >= r->ability_count ||
            !has_prereq(w, faction_id, r->abilities[i].preq_idx) ||
            !legal_ability(&r->abilities[i], ch, wp, df)) return 0;
        if (!(free_mask & (UINT32_C(1) << i)) && ++count > limit) return 0;
    }
    return 1;
}

int32_t smac_world_proto_cost(const smac_world *w, const smac_proto_spec *spec)
{
    if (!w || !w->rules || !spec) return -1;
    return smac_sim_calc_proto_cost(w->rules, spec->chassis_id, spec->weapon_id,
                                   spec->armor_id, spec->reactor_id, spec->ability_flags);
}

static const smac_sim_proto *active_proto(const smac_world *w, uint16_t id)
{
    if (!w || !w->protos || id >= SMAC_SIM_MAX_PROTOS ||
        id >= w->proto_count || !w->protos[id].active) return NULL;
    return &w->protos[id];
}

static int owns_proto(uint8_t fac, uint16_t id)
{
    return id < 64 || id / 64 == fac;
}

int smac_sim_faction_has_freeproto(const smac_world *w, uint8_t faction_id)
{
    if (!active_faction(w, faction_id)) return 0;
    const smac_faction *f = smac_sim_faction_rules(w, faction_id);
    if (!f) return 0;
    for (size_t i = 0; i < f->mod_count && i < SMAC_RULES_MAX_MODS; ++i) {
        if (ascii_equal_ci(f->mods[i].kind, "FREEPROTO")) return 1;
    }
    return 0;
}

uint32_t smac_sim_faction_free_abilities(const smac_world *w, uint8_t faction_id,
                                         uint8_t chassis_id, uint8_t weapon_id,
                                         uint8_t armor_id)
{
    if (!active_faction(w, faction_id) || !w->rules || !w->rules->abilities ||
        !valid_components(w->rules, chassis_id, weapon_id, armor_id, 0))
        return 0;
    const smac_rules *r = w->rules;
    const smac_faction *f = smac_sim_faction_rules(w, faction_id);
    if (!f) return 0;
    const smac_chassis *ch = &r->chassis[chassis_id];
    const smac_weapon *wp = &r->weapons[weapon_id];
    const smac_defense *df = &r->defenses[armor_id];
    uint32_t mask = 0;
    for (size_t i = 0; i < f->mod_count && i < SMAC_RULES_MAX_MODS; ++i) {
        int32_t idx;
        if (!smac_txt_ieq(f->mods[i].kind, "FREEABIL") ||
            smac_txt_parse_i32(f->mods[i].value, &idx) ||
            idx < 0 || idx >= 32 || (size_t)idx >= r->ability_count)
            continue;
        if (has_prereq(w, faction_id, r->abilities[idx].preq_idx) &&
            legal_ability(&r->abilities[idx], ch, wp, df))
            mask |= UINT32_C(1) << (unsigned)idx;
    }
    return mask;
}

uint32_t smac_sim_unit_abilities(const smac_world *w, const smac_sim_unit *u)
{
    const smac_sim_proto *p = u ? active_proto(w, u->proto_id) : NULL;
    if (!p) return 0;
    return p->ability_flags |
           smac_sim_faction_free_abilities(w, u->faction_id, p->chassis_id,
                                           p->weapon_id, p->armor_id);
}

static int tried_components(const smac_sim_faction *f, const smac_sim_proto *p)
{
    return p->chassis_id < 32 && p->weapon_id < 64 && p->armor_id < 32 &&
           (f->tried_chassis_mask & (UINT32_C(1) << p->chassis_id)) &&
           (f->tried_weapon_mask & (UINT64_C(1) << p->weapon_id)) &&
           (f->tried_armor_mask & (UINT32_C(1) << p->armor_id));
}

int smac_sim_proto_needs_prototyping(const smac_world *w, uint8_t faction_id, uint16_t proto_id)
{
    const smac_sim_proto *p = active_proto(w, proto_id);
    return proto_id >= 64 && p && active_faction(w, faction_id) &&
           !(p->flags & SMAC_PROTO_FLAG_PROTOTYPED) &&
           !smac_sim_faction_has_freeproto(w, faction_id) &&
           !tried_components(&w->factions[faction_id], p);
}

void smac_sim_mark_proto_tried(smac_world *w, uint8_t faction_id, uint16_t proto_id)
{
    const smac_sim_proto *p = active_proto(w, proto_id);
    if (!p || !active_faction(w, faction_id)) return;
    smac_sim_faction *f = &w->factions[faction_id];
    if (p->chassis_id < 32) f->tried_chassis_mask |= UINT32_C(1) << p->chassis_id;
    if (p->weapon_id < 64) f->tried_weapon_mask |= UINT64_C(1) << p->weapon_id;
    if (p->armor_id < 32) f->tried_armor_mask |= UINT32_C(1) << p->armor_id;
    if (proto_id >= 64 && owns_proto(faction_id, proto_id))
        w->protos[proto_id].flags |= SMAC_PROTO_FLAG_PROTOTYPED;
}

static int has_skunkworks(const smac_rules *r, const smac_sim_base *b)
{
    if (!r || !r->facilities) return 0;
    for (uint16_t i = 0; i < r->facility_count && i < 128; ++i) {
        if (smac_sim_base_has_facility(b, i) &&
            ascii_equal_ci(r->facilities[i].name, "Skunkworks")) return 1;
    }
    return 0;
}

int32_t smac_sim_base_unit_raw_cost(const smac_world *w, const smac_sim_base *b, uint16_t proto_id)
{
    const smac_sim_proto *p = active_proto(w, proto_id);
    if (!p || !b) return -1;
    int64_t cost = p->cost < 1 ? 1 : p->cost;
    if (p->triad <= 2 && smac_sim_proto_needs_prototyping(w, b->faction_id, proto_id) &&
        !has_skunkworks(w->rules, b)) {
        int32_t pct = smac_sim_rule_i32(w->rules, 14u + p->triad, 0, 50);
        if (pct > 0) cost += (cost * pct + 50) / 100;
    }
    if (p->is_psi_weapon && smac_sim_base_has_facility_named(w, b, "Brood Pit")) {
        cost = cost * 3 / 4;
        if (cost < 1) cost = 1;
    }
    return (int32_t)cost;
}

int32_t smac_world_proto_build_cost(const smac_world *w, uint32_t base_id, uint16_t proto_id)
{
    size_t i;
    const smac_sim_proto *p = active_proto(w, proto_id);
    if (!p || smac_sim_find_base_index(w, base_id, &i)) return -1;
    const smac_sim_base *b = &w->bases[i];
    if (!active_faction(w, b->faction_id) || !owns_proto(b->faction_id, proto_id) ||
        (p->obsolete_mask & (1u << b->faction_id)) ||
        !smac_sim_base_can_build(w, b, 0, proto_id)) return -1;
    int64_t cost = (int64_t)smac_sim_base_unit_raw_cost(w, b, proto_id) *
                   smac_sim_prod_row_mult(w, b->faction_id);
    return cost > INT32_MAX ? -1 : (int32_t)cost;
}

static uint8_t design_plan(const smac_chassis *ch, const smac_weapon *wp,
                            const smac_defense *df, uint32_t ability_flags)
{
    if (wp->offense == 0) return (uint8_t)wp->mode;
    if (wp->offense == 99) return 5;
    if (ch->missile || wp->offense < 0) return 0;
    if (ch->triad == 2) return (ability_flags & SMAC_ABIL_AIR_SUPERIORITY) ? 4 : 0;
    if (ch->triad == 1) return 6;
    if (df->defense > wp->offense) return 2;
    if (wp->offense > df->defense) return 0;
    return (wp->offense == 1 && df->defense == 1) ? 3 : 1;
}

int smac_world_design_proto(smac_world *w, uint8_t faction_id, const smac_proto_spec *spec,
                            uint16_t *out_proto_id)
{
    size_t first = (size_t)faction_id * 64;
    if (!w || faction_id != w->active_faction || !w->protos ||
        first + 64 > w->proto_count || !smac_world_proto_legal(w, faction_id, spec)) return -1;

    size_t slot = first + 64;
    smac_sim_proto *match = NULL;
    for (size_t i = first; i < first + 64; ++i) {
        smac_sim_proto *p = &w->protos[i];
        if (!p->active && slot == first + 64) slot = i;
        if ((p->active || p->name[0]) &&
            p->chassis_id == spec->chassis_id && p->weapon_id == spec->weapon_id &&
            p->armor_id == spec->armor_id && p->reactor_id == spec->reactor_id &&
            p->ability_flags == spec->ability_flags) {
            if (!match || p->active) match = p;
            if (p->active) break;
        }
    }
    if (match) {
        match->active = 1;
        match->obsolete_mask &= (uint8_t)~(1u << faction_id);
        if (spec->name[0]) snprintf(match->name, sizeof(match->name), "%.32s", spec->name);
        if (out_proto_id) *out_proto_id = (uint16_t)(match - w->protos);
        return 0;
    }
    if (slot == first + 64) return -1;

    const smac_rules *r = w->rules;
    const smac_chassis *ch = &r->chassis[spec->chassis_id];
    const smac_weapon *wp = &r->weapons[spec->weapon_id];
    const smac_defense *df = &r->defenses[spec->armor_id];
    uint32_t free_mask = smac_sim_faction_free_abilities(w, faction_id, spec->chassis_id,
                                                        spec->weapon_id, spec->armor_id);
    smac_sim_proto p = {
        .active = 1, .chassis_id = spec->chassis_id, .weapon_id = spec->weapon_id,
        .armor_id = spec->armor_id, .reactor_id = spec->reactor_id,
        .triad = (uint8_t)ch->triad, .speed = (uint8_t)clamp(ch->speed, 0, 255),
        .carry_capacity = smac_sim_calc_proto_carry(r, spec->chassis_id, spec->weapon_id,
                                                   spec->reactor_id, spec->ability_flags),
        .cost = (uint8_t)smac_sim_calc_proto_cost(r, spec->chassis_id, spec->weapon_id,
                                                 spec->armor_id, spec->reactor_id,
                                                 spec->ability_flags & ~free_mask),
        .plan = design_plan(ch, wp, df, spec->ability_flags), .preq_tech = SMAC_PREQ_NONE,
        .offense = (int16_t)clamp(wp->offense, 0, INT16_MAX),
        .defense = (int16_t)clamp(df->defense, 0, INT16_MAX),
        .is_psi_weapon = wp->offense < 0, .is_psi_armor = df->defense < 0,
        .ability_flags = spec->ability_flags
    };
    if (spec->name[0]) snprintf(p.name, sizeof(p.name), "%.32s", spec->name);
    else if (wp->short_name[0] && ch->name[0])
        snprintf(p.name, sizeof(p.name), "%.15s %.16s", wp->short_name, ch->name);
    else if (ch->name[0]) snprintf(p.name, sizeof(p.name), "%.32s", ch->name);
    else snprintf(p.name, sizeof(p.name), "Design %u", (unsigned)slot);

    w->protos[slot] = p;
    if (!smac_sim_proto_needs_prototyping(w, faction_id, (uint16_t)slot))
        w->protos[slot].flags = SMAC_PROTO_FLAG_PROTOTYPED;
    if (out_proto_id) *out_proto_id = (uint16_t)slot;
    return 0;
}

int smac_world_set_proto_obsolete(smac_world *w, uint8_t faction_id, uint16_t proto_id,
                                  int obsolete)
{
    if (!w || faction_id != w->active_faction) return -1;
    if (!active_faction(w, faction_id) || !active_proto(w, proto_id) ||
        !owns_proto(faction_id, proto_id)) return -1;

    uint8_t mask = (uint8_t)(1u << faction_id);
    smac_sim_proto *p = &w->protos[proto_id];
    if (obsolete) p->obsolete_mask |= mask;
    else p->obsolete_mask &= (uint8_t)~mask;
    return 0;
}

int smac_world_retire_proto(smac_world *w, uint8_t faction_id, uint16_t proto_id)
{
    if (!w || faction_id != w->active_faction) return -1;
    if (!active_faction(w, faction_id) || proto_id < 64 ||
        !active_proto(w, proto_id) || !owns_proto(faction_id, proto_id)) return -1;

    for (size_t i = 0; i < w->unit_count; ++i) {
        if (w->units[i].alive && w->units[i].proto_id == proto_id) return -1;
    }

    smac_sim_proto *p = &w->protos[proto_id];
    p->active = 0;
    p->obsolete_mask = 0;
    for (size_t i = 0; i < w->base_count; ++i) {
        smac_sim_base *b = &w->bases[i];
        if (b->alive && b->faction_id == faction_id &&
            !b->prod_is_facility && b->prod_id == proto_id)
            smac_sim_set_default_production(w, b);
    }
    return 0;
}

int smac_world_rename_proto(smac_world *w, uint8_t faction_id, uint16_t proto_id,
                            const char *name)
{
    if (!active_faction(w, faction_id) || proto_id < 64 || !owns_proto(faction_id, proto_id) ||
        !active_proto(w, proto_id) || !name || !*name) return -1;
    smac_sim_proto *p = &w->protos[proto_id];
    size_t len = 0;
    while (len < sizeof(p->name) && name[len]) ++len;
    if (len == sizeof(p->name)) return -1;
    memmove(p->name, name, len);
    memset(p->name + len, 0, sizeof(p->name) - len);
    return 0;
}

static const smac_chassis *proto_chassis(const smac_world *w, const smac_sim_proto *p)
{
    const smac_rules *r = w->rules;
    return r && r->chassis && p->chassis_id < r->chassis_count
        ? &r->chassis[p->chassis_id] : NULL;
}

static int proto_is_missile(const smac_world *w, const smac_sim_proto *p)
{
    const smac_chassis *ch = proto_chassis(w, p);
    return ch && ch->missile;
}

int32_t smac_sim_unit_max_moves_thirds(const smac_world *w, const smac_sim_unit *u)
{
    const smac_sim_proto *p = u ? active_proto(w, u->proto_id) : NULL;
    if (!p || !p->speed || smac_sim_proto_is_fungal_tower(w, u->proto_id)) return 0;

    int32_t speed = p->speed;
    int32_t rate = smac_sim_rule_i32(w->rules, 0, 0, 3);
    int missile = proto_is_missile(w, p);
    uint32_t abil = smac_sim_unit_abilities(w, u);
    if (abil & SMAC_ABIL_ANTIGRAV) speed += p->triad == 2 ? 2 : 1;
    if (abil & SMAC_ABIL_SLOW_UNIT) --speed;
    if (u->morale == 6 && !missile) ++speed;
    if (p->triad == 1 && smac_sim_faction_has_project(w, u->faction_id, "Maritime Control Center"))
        speed += 2;
    if (p->triad == 2 && !missile &&
        smac_sim_faction_has_project(w, u->faction_id, "Cloudbase Academy"))
        speed += 2;

    return (int32_t)clamp(clamp(speed, 1, INT32_MAX) * clamp(rate, 1, INT32_MAX),
                          0, INT32_MAX);
}

int32_t smac_sim_air_max_range(const smac_world *w, const smac_sim_unit *u)
{
    const smac_sim_proto *p = u ? active_proto(w, u->proto_id) : NULL;
    if (!p || p->triad != 2) return 0;

    const smac_chassis *ch = proto_chassis(w, p);
    int32_t range = ch ? ch->range : 1;
    if (range <= 0) return 0;
    if ((!ch || !ch->missile) && (smac_sim_unit_abilities(w, u) & SMAC_ABIL_FUEL_NANOCELLS) &&
        range < INT32_MAX) ++range;
    return range;
}

uint8_t smac_sim_transport_capacity(const smac_world *w, const smac_sim_unit *transport)
{
    const smac_sim_proto *p = transport ? active_proto(w, transport->proto_id) : NULL;
    if (!p) return 0;
    uint32_t abil = smac_sim_unit_abilities(w, transport);
    if (smac_sim_proto_is_native_transport(w, transport->proto_id)) {
        uint8_t cap = (uint8_t)(transport->morale + 1u);
        if (abil & SMAC_ABIL_HEAVY_TRANSPORT) cap = (uint8_t)((cap * 3u + 1u) / 2u);
        return cap;
    }
    uint8_t calc = smac_sim_calc_proto_carry(w->rules, p->chassis_id, p->weapon_id,
                                             p->reactor_id, abil);
    if (calc > 0) return calc;
    return p->carry_capacity;
}

size_t smac_sim_transport_load_count(const smac_world *w, uint32_t transport_id)
{
    if (!w || !transport_id) return 0;
    size_t count = 0;
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (u->alive && u->transport_id == transport_id) ++count;
    }
    return count;
}

int smac_sim_transport_can_carry(const smac_world *w, const smac_sim_unit *transport,
                                 const smac_sim_unit *passenger)
{
    if (!transport || !passenger || !transport->alive || !passenger->alive ||
        transport->id == passenger->id || transport->faction_id != passenger->faction_id ||
        transport->transport_id || !smac_sim_transport_capacity(w, transport) ||
        smac_sim_transport_capacity(w, passenger) ||
        smac_sim_transport_load_count(w, passenger->id)) return 0;

    const smac_sim_proto *t = active_proto(w, transport->proto_id);
    const smac_sim_proto *p = active_proto(w, passenger->proto_id);
    if (!p || proto_is_missile(w, p)) return 0;
    if (t->triad == 1 && (smac_sim_unit_abilities(w, transport) & SMAC_ABIL_CARRIER_DECK)) {
        if (p->triad == 2) return 1;
        if (t->plan != 7) return 0;
    }
    return t->triad <= 2 && smac_sim_transport_capacity(w, transport) && p->triad == 0;
}

static int64_t upgrade_component_delta(int32_t old_cost, int32_t new_cost)
{
    int64_t delta = (int64_t)new_cost - (old_cost > 0 ? old_cost : 0);
    return delta > 0 ? delta : 0;
}

static int target_tech_legal(const smac_world *w, uint8_t fac, uint16_t id,
                             const smac_sim_proto *p)
{
    if (!has_prereq(w, fac, p->preq_tech)) return 0;
    if (id < 64) return 1;
    const smac_rules *r = w->rules;
    if (!has_prereq(w, fac, r->chassis[p->chassis_id].preq_idx) ||
        !has_prereq(w, fac, r->weapons[p->weapon_id].preq_idx) ||
        !has_prereq(w, fac, r->defenses[p->armor_id].preq_idx) ||
        (r->reactors && !has_prereq(w, fac, r->reactors[p->reactor_id].preq_idx)))
        return 0;
    if (!p->ability_flags) return 1;
    if (!r->abilities) return 0;
    for (unsigned i = 0; i < 32; ++i) {
        if (!(p->ability_flags & (UINT32_C(1) << i))) continue;
        if (i >= r->ability_count || !has_prereq(w, fac, r->abilities[i].preq_idx))
            return 0;
    }
    return 1;
}

static int32_t upgrade_cost(const smac_world *w, uint8_t faction_id, uint16_t old_id,
                            uint16_t new_id)
{
    if (!active_faction(w, faction_id) || old_id == new_id ||
        !owns_proto(faction_id, old_id) || !owns_proto(faction_id, new_id)) return -1;
    if (smac_sim_proto_is_ogre(w, old_id) || smac_sim_proto_is_fungal_tower(w, old_id) ||
        smac_sim_proto_is_ogre(w, new_id) || smac_sim_proto_is_fungal_tower(w, new_id))
        return -1;

    const smac_sim_proto *old = active_proto(w, old_id);
    const smac_sim_proto *new = active_proto(w, new_id);
    const smac_rules *r = w->rules;
    if (!old || !new || old->triad != new->triad ||
        proto_is_missile(w, old) != proto_is_missile(w, new) ||
        smac_sim_proto_needs_prototyping(w, faction_id, new_id) ||
        !valid_components(r, old->chassis_id, old->weapon_id, old->armor_id, old->reactor_id) ||
        !valid_components(r, new->chassis_id, new->weapon_id, new->armor_id, new->reactor_id))
        return -1;
    if (!target_tech_legal(w, faction_id, new_id, new)) return -1;

    const smac_weapon *old_w = &r->weapons[old->weapon_id];
    const smac_weapon *new_w = &r->weapons[new->weapon_id];
    if ((old_w->offense == 0) != (new_w->offense == 0) ||
        (old_w->offense == 0 && old_w->mode != new_w->mode)) return -1;

    int64_t rows = (new->cost > 0 ? new->cost : 1) +
        upgrade_component_delta(old_w->cost, new_w->cost) +
        upgrade_component_delta(r->defenses[old->armor_id].cost, r->defenses[new->armor_id].cost);
    if (w->bugfix_rules && r->reactors) {
        rows += upgrade_component_delta(reactor_power(r, old->reactor_id),
                                        reactor_power(r, new->reactor_id));
    }
    if (smac_sim_faction_has_project(w, faction_id, "Nano Factory"))
        rows = rows > 1 ? rows / 2 : 1;
    if (w->bugfix_rules && rows < 1)
        rows = 1;
    return rows > INT32_MAX / 10 ? -1 : (int32_t)(rows * 10);
}

int32_t smac_world_upgrade_cost(const smac_world *w, uint32_t unit_id, uint16_t target_proto_id)
{
    size_t i;
    if (!w || smac_sim_find_unit_index(w, unit_id, &i)) return -1;
    const smac_sim_unit *u = &w->units[i];
    return upgrade_cost(w, u->faction_id, u->proto_id, target_proto_id);
}

static int can_upgrade_at(const smac_world *w, const smac_sim_unit *u)
{
    if (smac_sim_faction_has_project(w, u->faction_id, "Nano Factory")) return 1;
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        if (b->alive && b->faction_id == u->faction_id && b->x == u->x && b->y == u->y)
            return 1;
    }
    return 0;
}

static int prepare_unit_upgrade(const smac_world *w, const smac_sim_unit *u,
                                uint16_t target_proto_id, smac_sim_unit *out)
{
    if (!can_upgrade_at(w, u) || u->max_hp <= 0) return -1;

    smac_sim_unit upgraded = *u;
    upgraded.proto_id = target_proto_id;
    if (upgraded.transport_id) {
        size_t ti;
        if (smac_sim_find_unit_index(w, upgraded.transport_id, &ti) ||
            !smac_sim_transport_can_carry(w, &w->units[ti], &upgraded)) return -1;
    }
    size_t load = smac_sim_transport_load_count(w, u->id);
    if (load > smac_sim_transport_capacity(w, &upgraded)) return -1;
    if (load) {
        for (size_t j = 0; j < w->unit_count; ++j) {
            const smac_sim_unit *p = &w->units[j];
            if (p->alive && p->transport_id == u->id &&
                !smac_sim_transport_can_carry(w, &upgraded, p)) return -1;
        }
    }

    const smac_sim_proto *target = &w->protos[target_proto_id];
    int64_t new_hp = (int64_t)reactor_power(w->rules, target->reactor_id) * 10;
    if (new_hp > INT16_MAX) return -1;
    upgraded.max_hp = (int16_t)new_hp;
    upgraded.hp = (int16_t)clamp(u->hp * new_hp / u->max_hp, 1, new_hp);

    int32_t max_moves = smac_sim_unit_max_moves_thirds(w, &upgraded);
    if (max_moves > INT16_MAX) return -1;
    int32_t spent = u->max_moves_thirds - u->moves_thirds;
    upgraded.max_moves_thirds = (int16_t)max_moves;
    upgraded.moves_thirds = (int16_t)clamp(max_moves - spent, 0, max_moves);
    if (spent > 0) upgraded.state_flags |= SMAC_UNIT_FLAG_MOVED;

    int32_t range = smac_sim_air_max_range(w, &upgraded);
    if (range <= 0) upgraded.air_turns_out = 0;
    else if (upgraded.air_turns_out >= range) return -1;
    *out = upgraded;
    return 0;
}

int smac_world_upgrade_unit(smac_world *w, uint32_t unit_id, uint16_t target_proto_id)
{
    size_t i;
    if (!w || smac_sim_find_unit_index(w, unit_id, &i)) return -1;
    smac_sim_unit *u = &w->units[i];
    if (u->faction_id != w->active_faction) return -1;
    int32_t cost = upgrade_cost(w, u->faction_id, u->proto_id, target_proto_id);
    smac_sim_faction *f = &w->factions[u->faction_id];
    smac_sim_unit upgraded;
    if (cost < 0 || f->energy_credits < cost ||
        prepare_unit_upgrade(w, u, target_proto_id, &upgraded)) return -1;

    f->energy_credits -= cost;
    *u = upgraded;
    if (u->home_base_id >= 0 && (size_t)u->home_base_id < w->base_count &&
        w->bases[u->home_base_id].alive)
        smac_sim_recalc_base(w, (size_t)u->home_base_id);
    uint32_t bid;
    size_t bi;
    if (!smac_world_find_base_at(w, u->x, u->y, &bid) &&
        !smac_sim_find_base_index(w, bid, &bi) &&
        (u->home_base_id < 0 || bi != (size_t)u->home_base_id))
        smac_sim_recalc_base(w, bi);
    smac_sim_reveal_around(w, u->x, u->y, smac_sim_unit_sight_radius(w, u), u->faction_id);
    return 0;
}

int smac_world_upgrade_proto_preview(const smac_world *w, uint8_t faction_id,
                                    uint16_t old_proto_id, uint16_t target_proto_id,
                                    uint32_t *out_unit_count, int32_t *out_total_cost)
{
    int32_t cost = upgrade_cost(w, faction_id, old_proto_id, target_proto_id);
    if (cost < 0) return -1;
    uint32_t count = 0;
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        smac_sim_unit upgraded;
        if (u->alive && u->faction_id == faction_id && u->proto_id == old_proto_id &&
            !prepare_unit_upgrade(w, u, target_proto_id, &upgraded)) ++count;
    }
    int64_t total = (int64_t)count * cost;
    if (total < 0 || total > INT32_MAX) return -1;
    if (out_unit_count) *out_unit_count = count;
    if (out_total_cost) *out_total_cost = (int32_t)total;
    return 0;
}

int smac_world_upgrade_proto(smac_world *w, uint8_t faction_id, uint16_t old_proto_id,
                             uint16_t target_proto_id)
{
    if (!w || faction_id != w->active_faction) return -1;
    int32_t cost = upgrade_cost(w, faction_id, old_proto_id, target_proto_id);
    if (cost < 0) return -1;

    for (size_t i = 0; i < w->unit_count && w->factions[faction_id].energy_credits >= cost; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (u->alive && u->faction_id == faction_id && u->proto_id == old_proto_id)
            smac_world_upgrade_unit(w, u->id, target_proto_id);
    }
    for (size_t i = 0; i < w->base_count; ++i) {
        smac_sim_base *b = &w->bases[i];
        if (b->alive && b->faction_id == faction_id && !b->prod_is_facility &&
            b->prod_id == old_proto_id && smac_sim_base_can_build(w, b, 0, target_proto_id))
            b->prod_id = target_proto_id;
    }
    return 0;
}
