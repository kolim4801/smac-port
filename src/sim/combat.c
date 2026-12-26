/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "sim/internal.h"

#include "fmt/txt.h"

static int64_t clamp_combat_value(int64_t value, int64_t min, int64_t max)
{
    if (value < min) return min;
    return value > max ? max : value;
}

static int64_t with_morale(int64_t strength, int32_t morale)
{
    int32_t mul = 1000 + (morale - 2) * 125;
    return clamp_combat_value(strength * (mul < 500 ? 500 : mul) / 1000,
                              1, 1000000000LL);
}

static int ascii_lower(unsigned char c)
{
    return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c;
}

static int contains_name(const char *text, const char *name)
{
    for (; *text; ++text) {
        const char *a = text, *b = name;
        while (*a && *b && ascii_lower((unsigned char)*a) == ascii_lower((unsigned char)*b)) {
            ++a;
            ++b;
        }
        if (!*b) return 1;
    }
    return 0;
}

static int base_has_facility_named(const smac_world *w, const smac_sim_base *b,
                                   const char *name)
{
    return smac_sim_base_has_facility_named(w, b, name);
}

static const smac_sim_base *combat_base_at(const smac_world *w, int32_t x, int32_t y)
{
    uint32_t id;
    size_t i;
    if (!smac_world_find_base_at(w, x, y, &id) && !smac_sim_find_base_index(w, id, &i))
        return &w->bases[i];
    return NULL;
}

static int has_naval_yard(const smac_world *w, const smac_sim_base *b, uint8_t faction)
{
    return base_has_facility_named(w, b, "Naval Yard") ||
           base_has_facility_named(w, b, "Naval Base") ||
           smac_sim_faction_has_project(w, faction, "Maritime Control Center");
}

static void refresh_max_moves(smac_world *w, smac_sim_unit *u)
{
    u->max_moves_thirds = (int16_t)clamp_combat_value(smac_sim_unit_max_moves_thirds(w, u),
                                                      0, INT16_MAX);
}

static int is_airborne_unit(const smac_world *w, const smac_sim_unit *u,
                            const smac_sim_tile *tile)
{
    return u->proto_id < w->proto_count &&
           w->protos[u->proto_id].triad == 2 &&
           (!tile || !(tile->items & (SMAC_ITEM_BASE | SMAC_ITEM_AIRBASE)));
}

static int combat_is_missile(const smac_world *w, const smac_sim_proto *p);

int smac_sim_is_planet_buster(const smac_world *w, const smac_sim_proto *p)
{
    return w && p && combat_is_missile(w, p) &&
           (p->offense == 99 ||
            (w->rules && w->rules->weapons && p->weapon_id < w->rules->weapon_count &&
             w->rules->weapons[p->weapon_id].offense == 99));
}

static int proto_has_resonance_weapon(const smac_world *w, const smac_sim_proto *p)
{
    return w && p && w->rules && w->rules->weapons && p->weapon_id < w->rules->weapon_count &&
           w->rules->weapons[p->weapon_id].offense > 0 &&
           contains_name(w->rules->weapons[p->weapon_id].name, "Resonance");
}

static int proto_has_resonance_armor(const smac_world *w, const smac_sim_proto *p)
{
    return w && p && w->rules && w->rules->defenses && p->armor_id < w->rules->defense_count &&
           w->rules->defenses[p->armor_id].defense > 0 &&
           contains_name(w->rules->defenses[p->armor_id].name, "Resonance");
}

static int proto_has_pulse_armor(const smac_world *w, const smac_sim_proto *p)
{
    return w && p && w->rules && w->rules->defenses && p->armor_id < w->rules->defense_count &&
           w->rules->defenses[p->armor_id].defense > 0 &&
           contains_name(w->rules->defenses[p->armor_id].name, "Pulse");
}

static int proto_weapon_mode(const smac_world *w, const smac_sim_proto *p)
{
    if (w && w->rules && w->rules->weapons && p->weapon_id < w->rules->weapon_count)
        return w->rules->weapons[p->weapon_id].mode;
    return -1;
}

int smac_sim_is_tectonic_missile(const smac_world *w, const smac_sim_proto *p)
{
    return w && p && combat_is_missile(w, p) && p->offense == 0 &&
           (p->plan == 13 || proto_weapon_mode(w, p) == 13);
}

int smac_sim_is_fungal_missile(const smac_world *w, const smac_sim_proto *p)
{
    return w && p && combat_is_missile(w, p) && p->offense == 0 &&
           (p->plan == 14 || proto_weapon_mode(w, p) == 14);
}

int smac_sim_is_special_payload_missile(const smac_world *w, const smac_sim_proto *p)
{
    return smac_sim_is_tectonic_missile(w, p) || smac_sim_is_fungal_missile(w, p);
}

int smac_sim_can_attack_unit(const smac_world *w, const smac_sim_unit *att,
                             const smac_sim_unit *def, const smac_sim_tile *dst)
{
    if (!w || !att || !def || !dst || !att->alive || !def->alive || def->transport_id ||
        att->faction_id == def->faction_id ||
        smac_sim_is_pact(w, att->faction_id, def->faction_id) ||
        att->proto_id >= w->proto_count ||
        def->proto_id >= w->proto_count) return 0;
    if (smac_sim_unit_is_submarine(w, def) &&
        !smac_world_unit_visible_to(w, def->id, att->faction_id)) return 0;

    const smac_sim_proto *ap = &w->protos[att->proto_id];
    if (smac_sim_proto_is_fungal_tower(w, att->proto_id)) return 0;
    if (ap->offense <= 0 && !ap->is_psi_weapon) return 0;
    if (smac_sim_is_planet_buster(w, ap)) return 0;
    uint32_t abil = smac_sim_unit_abilities(w, att);
    if (ap->triad == 0 && (abil & SMAC_ABIL_HEAVY_ARTILLERY)) return 0;
    if (is_airborne_unit(w, def, dst))
        return (abil & SMAC_ABIL_AIR_SUPERIORITY) != 0;
    return 1;
}

int smac_sim_nerve_gas_allowed(const smac_sim_proto *ap, const smac_sim_unit *def,
                              int use_nerve_gas)
{
    return !use_nerve_gas ||
           (ap && def && (ap->ability_flags & SMAC_ABIL_NERVE_GAS) && def->faction_id != 0);
}

void smac_sim_apply_base_morale(smac_world *w, const smac_sim_base *b, smac_sim_unit *u)
{
    if (!w || !b || !u || !u->alive || u->proto_id >= w->proto_count ||
        !u->faction_id || u->faction_id >= SMAC_SIM_MAX_FACTIONS) return;

    const smac_sim_proto *p = &w->protos[u->proto_id];
    uint8_t fac = u->faction_id;
    int has_morale_mod = smac_sim_faction_has_mod(w, fac, "MORALE");
    int32_t morale_mod = has_morale_mod ? smac_sim_faction_mod_i32(w, fac, "MORALE", 0) : 0;
    int morale_exempt = has_morale_mod && morale_mod == 0;
    int32_t soc = smac_world_faction_social(w, fac, SMAC_SOCIO_MORALE);
    static const int8_t delta[] = {-3, -2, -1, -1, 0, 1, 1, 2, 3};
    int32_t soc_delta = delta[clamp_combat_value(soc, -4, 4) + 4];
    int32_t fac_bonus = 0;
    int bio = base_has_facility_named(w, b, "Bioenhancement Center") ||
              smac_sim_faction_has_project(w, fac, "Cyborg Factory");

    if (smac_sim_is_probe(w, p)) {
        int32_t probe_soc = smac_world_faction_social(w, fac, SMAC_SOCIO_PROBE);
        soc_delta = probe_soc > 0 ? clamp_combat_value(probe_soc, 0, 3) : 0;
        if (morale_exempt && soc_delta < 0) soc_delta = 0;
        fac_bonus = (base_has_facility_named(w, b, "Covert Ops Center") ? 2 : 0) +
                    (smac_sim_faction_has_project(w, fac, "Nethack Terminus") ? 1 : 0) +
                    (bio ? 2 : 0);
    } else if (!p->is_psi_weapon) {
        if (morale_exempt && soc_delta < 0) soc_delta = 0;
        if (p->triad == 0 && (base_has_facility_named(w, b, "Command Center") ||
            smac_sim_faction_has_project(w, fac, "Command Nexus"))) fac_bonus += 2;
        if (p->triad == 1 && has_naval_yard(w, b, fac)) fac_bonus += 2;
        if (p->triad == 2 && (base_has_facility_named(w, b, "Aerospace Complex") ||
            smac_sim_faction_has_project(w, fac, "Cloudbase Academy")))
            fac_bonus += 2;
        if (bio) fac_bonus += 2;
        if (!morale_exempt && soc <= -2) fac_bonus /= 2;
    } else {
        int32_t planet = smac_world_faction_social(w, fac, SMAC_SOCIO_PLANET);
        fac_bonus = bio + base_has_facility_named(w, b, "Biology Lab") +
                    base_has_facility_named(w, b, "Centauri Preserve") +
                    base_has_facility_named(w, b, "Temple of Planet") +
                    base_has_facility_named(w, b, "Brood Pit") +
                    smac_sim_faction_has_project(w, fac, "Pholus Mutagen");
        if (planet > 0) fac_bonus += planet;
    }

    u->morale = (uint8_t)clamp_combat_value((int64_t)u->morale + soc_delta + fac_bonus + morale_mod,
                                           0, 6);
    if (u->morale == 6 && p->speed > 0) {
        refresh_max_moves(w, u);
        u->moves_thirds = u->max_moves_thirds;
    }
}

static uint32_t combat_abilities(const smac_world *w, const smac_sim_unit *u,
                                 const smac_sim_unit *opponent)
{
    return (smac_sim_unit_abilities(w, opponent) & SMAC_ABIL_DISSOCIATIVE)
           ? 0 : smac_sim_unit_abilities(w, u);
}

static int64_t rule_percent(const smac_world *w, size_t index, int32_t fallback)
{
    return clamp_combat_value(smac_sim_rule_i32(w->rules, index, 0, fallback), 0, 1000);
}

static int64_t apply_bonus(int64_t strength, int64_t bonus)
{
    return strength * (100 + clamp_combat_value(bonus, -100, 1000)) / 100;
}

static int64_t base_defense_bonus(const smac_world *w, const smac_sim_base *b,
                                  const smac_sim_proto *dp, uint8_t fac, uint32_t att_abil)
{
    int64_t bonus = 0;
    if (b && b->faction_id == fac && !(att_abil & SMAC_ABIL_BLINK)) {
        if (dp->triad == 0 && (base_has_facility_named(w, b, "Perimeter Defense") ||
            smac_sim_faction_has_project(w, fac, "Citizens' Defense Force"))) bonus += 100;
        if (dp->triad == 1 && has_naval_yard(w, b, fac)) bonus += 100;
        if (dp->triad == 2 && (base_has_facility_named(w, b, "Aerospace Complex") ||
            smac_sim_faction_has_project(w, fac, "Cloudbase Academy"))) bonus += 100;
        if (base_has_facility_named(w, b, "Tachyon Field")) bonus += 100;
    }
    return bonus ? bonus : rule_percent(w, 21, 25);
}

static int has_faction_mod(const smac_faction *f, const char *kind)
{
    if (!f) return 0;
    for (size_t i = 0; i < f->mod_count && i < SMAC_RULES_MAX_MODS; ++i) {
        if (smac_txt_ieq(f->mods[i].kind, kind)) return 1;
    }
    return 0;
}

static int32_t faction_combat_scale(const smac_faction *f, const char *kind)
{
    if (!f) return 100;
    for (size_t i = 0; i < f->mod_count && i < SMAC_RULES_MAX_MODS; ++i) {
        int32_t value;
        if (smac_txt_ieq(f->mods[i].kind, kind) &&
            !smac_txt_parse_i32(f->mods[i].value, &value) && value > 0) return value;
    }
    return 100;
}

static int64_t scale_combat_strength(int64_t strength, int32_t scale)
{
    /* A 99% drop penalty and minimum morale still saturate above this cap. */
    const int64_t limit = 200000000000LL;
    if (strength > limit * 100 / scale) return limit;
    return strength * scale / 100;
}

static const char psi_attack_project[] = "Dream Twister";
static const char psi_defense_project[] = "Neural Amplifier";

static int count_nearby_flechette(const smac_world *w, int32_t x, int32_t y, uint8_t fac)
{
    if (!fac || fac >= SMAC_SIM_MAX_FACTIONS) return 0;
    int count = 0;
    for (size_t i = 0; i < w->base_count && count < 8; ++i) {
        const smac_sim_base *b = &w->bases[i];
        if (b->alive && b->faction_id == fac &&
            base_has_facility_named(w, b, "Flechette Defense System") &&
            smac_sim_distance(w, x, y, b->x, b->y) <= 2)
            ++count;
    }
    return count;
}

void smac_sim_compute_combat_strengths(const smac_world *w, const smac_sim_unit *att,
                                       const smac_sim_unit *def, const smac_sim_tile *dst,
                                       int use_nerve_gas, int64_t *out_atk, int64_t *out_dfs)
{
    const smac_sim_proto *ap = &w->protos[att->proto_id], *dp = &w->protos[def->proto_id];
    uint32_t att_abil = combat_abilities(w, att, def), def_abil = combat_abilities(w, def, att);
    const smac_sim_base *base = (dst->items & SMAC_ITEM_BASE)
        ? combat_base_at(w, def->x, def->y) : NULL;
    int psi = ap->is_psi_weapon || dp->is_psi_armor;
    int air_to_air = !psi && ap->triad == 2 && dp->triad == 2 &&
                     !(dst->items & (SMAC_ITEM_BASE | SMAC_ITEM_AIRBASE));
    int land = dst->altitude_level > SMAC_MAP_SEA_LEVEL_MAX;
    int64_t atk = 100LL * (ap->offense > 0 ? ap->offense : 1);
    int64_t dfs = 100LL * (dp->defense > 0 ? dp->defense : 1);

    if (psi) {
        uint8_t dt = dp->triad <= 2 ? dp->triad : 0;
        int64_t planet_bonus = rule_percent(w, 41, 10);
        int32_t planet = smac_world_faction_social(w, att->faction_id, SMAC_SOCIO_PLANET);
        atk = 100LL * clamp_combat_value(smac_sim_rule_i32(w->rules, 17 + dt, 0, dt ? 1 : 3),
                                         1, 1000);
        dfs = 100LL * clamp_combat_value(smac_sim_rule_i32(w->rules, 17 + dt, 1, dt ? 1 : 2),
                                         1, 1000);
        atk = apply_bonus(atk, planet * planet_bonus);
        if (dst->items & SMAC_ITEM_FUNGUS) {
            int32_t def_planet = smac_world_faction_social(w, def->faction_id, SMAC_SOCIO_PLANET);
            int64_t fungus = dp->is_psi_weapon || !def->faction_id ? 50 :
                clamp_combat_value(def_planet * planet_bonus, -50, 50);
            if (fungus < 0 && base && base->faction_id == def->faction_id &&
                base_has_facility_named(w, base, "Brood Pit"))
                fungus = 0;
            dfs = apply_bonus(dfs, fungus);
        }
        if (smac_sim_proto_is_fungal_tower(w, def->proto_id)) dfs = apply_bonus(dfs, 50);
        if (att_abil & SMAC_ABIL_EMPATH) atk = apply_bonus(atk, rule_percent(w, 33, 50));
        if (def_abil & SMAC_ABIL_TRANCE) dfs = apply_bonus(dfs, rule_percent(w, 32, 50));
        if (proto_has_resonance_weapon(w, ap)) atk = apply_bonus(atk, 25);
        if (proto_has_resonance_armor(w, dp)) dfs = apply_bonus(dfs, 25);
        if (smac_sim_faction_has_project(w, att->faction_id, psi_attack_project))
            atk = apply_bonus(atk, 50);
        if (smac_sim_faction_has_project(w, def->faction_id, psi_defense_project))
            dfs = apply_bonus(dfs, 50);
        int32_t att_psi = smac_sim_faction_mod_sum_i32(w, att->faction_id, "PSI");
        int32_t def_psi = smac_sim_faction_mod_sum_i32(w, def->faction_id, "PSI");
        if (att_psi != 0) atk = apply_bonus(atk, att_psi);
        if (def_psi != 0) dfs = apply_bonus(dfs, def_psi);
    } else if (air_to_air) {
        dfs = 100LL * (dp->offense > 0 ? dp->offense : 1);
        if (att_abil & SMAC_ABIL_AIR_SUPERIORITY)
            atk = apply_bonus(atk, rule_percent(w, 35, 100));
        if (def_abil & SMAC_ABIL_AIR_SUPERIORITY)
            dfs = apply_bonus(dfs, rule_percent(w, 35, 100));
    } else {
        if (dst->items & SMAC_ITEM_BASE) {
            dfs = apply_bonus(dfs, base_defense_bonus(w, base, dp, def->faction_id, att_abil));
            if (ap->speed == 1 && ap->triad == 0) atk = apply_bonus(atk, rule_percent(w, 27, 25));
            if (dp->triad == 1) atk = apply_bonus(atk, rule_percent(w, 38, 100));
        } else {
            if (dst->rockiness >= 2 || (dst->items & SMAC_ITEM_FUNGUS) ||
                (land && (dst->items & SMAC_ITEM_FOREST))) {
                dfs = apply_bonus(dfs, 50);
                if (land && ap->triad == 0 && ap->speed > 1 && dp->triad == 0) {
                    int32_t rough_vs_mobile = rule_percent(w, 26, 0);
                    if (rough_vs_mobile > 0) dfs = apply_bonus(dfs, rough_vs_mobile);
                }
            } else if (land && ap->triad == 0 && ap->speed > 1 && !(dst->items & SMAC_ITEM_BUNKER))
                atk = apply_bonus(atk, rule_percent(w, 25, 25));
            if (land && dp->triad == 0 && (dst->items & SMAC_ITEM_BUNKER))
                dfs = apply_bonus(dfs, 50);
        }

        const smac_sim_tile *src = smac_world_tile_at_const(w, att->x, att->y);
        if (src && land && src->altitude_level > SMAC_MAP_SEA_LEVEL_MAX && ap->triad == 0) {
            if (src->items & dst->items & SMAC_ITEM_ROAD)
                atk = apply_bonus(atk, rule_percent(w, 22, 0));
            if (src->altitude_level > dst->altitude_level)
                atk = apply_bonus(atk, rule_percent(w, 23, 0));
            else if (src->altitude_level < dst->altitude_level)
                atk = apply_bonus(atk, -rule_percent(w, 24, 0));
        }
        if ((att_abil & SMAC_ABIL_AIR_SUPERIORITY) && dp->triad != 2)
            atk = apply_bonus(atk, -rule_percent(w, 34, 50));
        if (dp->offense <= 0 && !dp->is_psi_weapon)
            dfs = apply_bonus(dfs, -rule_percent(w, 36, 50));
        if ((def_abil & SMAC_ABIL_COMM_JAMMER) && ap->triad == 0 && ap->speed > 1)
            dfs = apply_bonus(dfs, rule_percent(w, 37, 50));
        if (proto_has_pulse_armor(w, dp) && ap->triad == 0 && ap->speed > 1)
            dfs = apply_bonus(dfs, 25);
        if ((def_abil & SMAC_ABIL_AAA) && ap->triad == 2)
            dfs = apply_bonus(dfs, rule_percent(w, 39, 100));
        if (combat_is_missile(w, ap)) {
            int count = count_nearby_flechette(w, def->x, def->y, def->faction_id);
            for (int fi = 0; fi < count; ++fi)
                dfs = apply_bonus(dfs, 50);
        }
        if (use_nerve_gas && (att_abil & SMAC_ABIL_NERVE_GAS) && def->faction_id)
            atk = apply_bonus(atk, 50);
    }

    if ((psi || !air_to_air) && land && dp->triad == 0 &&
        (!w->bugfix_rules || !(dst->items & SMAC_ITEM_BASE)) &&
        smac_sim_tile_has_friendly_sensor(w, def->x, def->y, def->faction_id))
        dfs = apply_bonus(dfs, rule_percent(w, 40, 25));

    const smac_faction *att_faction = smac_sim_faction_rules(w, att->faction_id);
    const smac_faction *def_faction = smac_sim_faction_rules(w, def->faction_id);
    if (has_faction_mod(att_faction, "FANATIC"))
        atk = apply_bonus(atk, rule_percent(w, 29, 25));
    atk = scale_combat_strength(atk, faction_combat_scale(att_faction, "OFFENSE"));
    dfs = scale_combat_strength(dfs, faction_combat_scale(def_faction, "DEFENSE"));
    if (att->state_flags & SMAC_UNIT_FLAG_DROPPED)
        atk = apply_bonus(atk, -rule_percent(w, 28, 50));

    int32_t def_morale = def->morale;
    int32_t def_soc = smac_world_faction_social(w, def->faction_id, SMAC_SOCIO_MORALE);
    if (def_soc == 2 || def_soc == 3) ++def_morale;
    if (base && base->faction_id == def->faction_id &&
        base_has_facility_named(w, base, "Children's Creche")) ++def_morale;
    if (dp->is_psi_weapon && base && base->faction_id == def->faction_id &&
        base_has_facility_named(w, base, "Brood Pit") && def_morale < 2)
        def_morale = 2;
    if ((att_abil & SMAC_ABIL_SOPORIFIC) && def->faction_id && !dp->is_psi_weapon)
        def_morale -= 2;

    *out_atk = with_morale(atk, att->morale);
    def_morale = (int32_t)clamp_combat_value(def_morale, 0, 6);
    *out_dfs = with_morale(dfs, def_morale);
}
size_t smac_sim_strongest_enemy(const smac_world *w, int32_t x, int32_t y, uint8_t fac,
                                const smac_sim_unit *att, int use_nerve_gas)
{
    const smac_sim_tile *dst = att ? smac_world_tile_at_const(w, x, y) : NULL;
    size_t best = w->unit_count;
    uint64_t best_num = 0, best_den = 1;
    int best_hp = 0;
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (!u->alive || u->transport_id || u->faction_id == fac ||
            u->x != x || u->y != y || smac_sim_is_pact(w, fac, u->faction_id)) continue;
        if (!att) return i;
        if (!smac_sim_can_attack_unit(w, att, u, dst)) continue;
        int64_t atk, dfs;
        smac_sim_compute_combat_strengths(w, att, u, dst, use_nerve_gas, &atk, &dfs);
        int is_psi = w->protos[att->proto_id].is_psi_weapon ||
                     w->protos[u->proto_id].is_psi_armor;
        uint64_t rounds;
        if (is_psi && u->max_hp >= 10) {
            int64_t step = u->max_hp / 10;
            rounds = (uint64_t)((u->hp + step - 1) / step);
            if (rounds > 10u) rounds = 10u;
        } else {
            rounds = (uint64_t)(u->hp > 0 ? u->hp : 1);
        }
        uint64_t num = (uint64_t)dfs * rounds;
        uint64_t den = (uint64_t)atk;
        uint64_t q = num / den, r = num % den;
        uint64_t bq = best_num / best_den, br = best_num % best_den;
        /* Both remainder products are below 10^18. */
        uint64_t lhs = r * best_den, rhs = br * den;
        int better = q != bq ? q > bq :
                     lhs != rhs ? lhs > rhs :
                     num != best_num ? num > best_num : u->hp > best_hp;
        if (best == w->unit_count || better) {
            best = i;
            best_num = num;
            best_den = den;
            best_hp = u->hp;
        }
    }
    return best;
}

int smac_world_combat_odds(const smac_world *w, uint32_t attacker_id,
                          int32_t dst_x, int32_t dst_y, int use_nerve_gas,
                          smac_combat_result *out)
{
    size_t att_idx;
    if (!w || !out || smac_sim_find_unit_index(w, attacker_id, &att_idx)) return -1;

    const smac_sim_unit *att = &w->units[att_idx];
    if (!att->alive || !att->faction_id || att->faction_id >= SMAC_SIM_MAX_FACTIONS ||
        att->proto_id >= w->proto_count) return -1;

    const smac_sim_proto *ap = &w->protos[att->proto_id];
    if (ap->offense <= 0 && !ap->is_psi_weapon) return -1;

    dst_x = smac_world_wrap_x(w, dst_x);
    const smac_sim_tile *dst = smac_world_tile_at_const(w, dst_x, dst_y);
    if (!dst || smac_sim_distance(w, att->x, att->y, dst_x, dst_y) != 1) return -1;

    size_t def_idx = smac_sim_strongest_enemy(w, dst_x, dst_y, att->faction_id,
                                             att, use_nerve_gas);
    if (def_idx >= w->unit_count) return -1;

    const smac_sim_unit *def = &w->units[def_idx];
    if (!smac_sim_nerve_gas_allowed(ap, def, use_nerve_gas)) return -1;
    int64_t atk, dfs;
    smac_sim_compute_combat_strengths(w, att, def, dst, use_nerve_gas, &atk, &dfs);
    *out = (smac_combat_result){
        .attacker_id = att->id, .defender_id = def->id,
        .attacker_strength = (uint32_t)atk, .defender_strength = (uint32_t)dfs,
        .attacker_hp_left = att->hp, .defender_hp_left = def->hp
    };
    return 0;
}

static void transfer_unit_owner(smac_world *w, smac_sim_unit *u, uint8_t new_fac,
                                int16_t new_hp)
{
    int16_t home = u->home_base_id;
    u->home_base_id = -1;
    u->faction_id = new_fac;
    u->hp = new_hp;
    u->moves_thirds = 0;
    u->state_flags |= SMAC_UNIT_FLAG_MOVED;
    u->order = SMAC_ORDER_NONE;
    u->terraform_turns = 0;

    if (home >= 0 && (size_t)home < w->base_count && w->bases[home].alive)
        smac_sim_recalc_base(w, (size_t)home);
    smac_sim_reveal_around(w, u->x, u->y, smac_sim_unit_sight_radius(w, u), new_fac);

    uint32_t base_id;
    size_t base_idx;
    if (!smac_world_find_base_at(w, u->x, u->y, &base_id) &&
        !smac_sim_find_base_index(w, base_id, &base_idx) && base_idx != (size_t)home)
        smac_sim_recalc_base(w, base_idx);
}

static int combat_is_missile(const smac_world *w, const smac_sim_proto *p)
{
    return w->rules && w->rules->chassis && p->chassis_id < w->rules->chassis_count &&
           w->rules->chassis[p->chassis_id].missile;
}

static uint8_t try_promote_winner(smac_world *w, smac_sim_unit *u)
{
    const smac_sim_proto *p = &w->protos[u->proto_id];
    if (!u->alive || combat_is_missile(w, p) || u->morale >= 6 ||
        smac_rng_below(&w->rng, (uint32_t)u->morale + 1) != 0) return 0;

    if (++u->morale == 6 && p->speed > 0) refresh_max_moves(w, u);
    return 1;
}

static int try_withdraw(smac_world *w, smac_sim_unit *def)
{
    if (smac_sim_transport_load_count(w, def->id)) return 0;

    int32_t old_x = def->x, old_y = def->y;
    int32_t retreat_x = old_x, retreat_y = old_y;
    int found = 0;
    for (smac_dir dir = SMAC_DIR_N; dir < SMAC_DIR_COUNT; ++dir) {
        int32_t x, y;
        if (smac_world_step(w, old_x, old_y, dir, &x, &y)) continue;
        const smac_sim_tile *tile = smac_world_tile_at_const(w, x, y);
        if (!tile || (tile->items & SMAC_ITEM_BASE) ||
            tile->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX) continue;

        int occupied = 0, enemy_adjacent = 0;
        for (size_t i = 0; i < w->unit_count; ++i) {
            const smac_sim_unit *u = &w->units[i];
            if (!u->alive) continue;
            if (u->x == x && u->y == y) {
                occupied = 1;
                break;
            }
            if (!u->transport_id && u->faction_id != def->faction_id &&
                smac_sim_distance(w, x, y, u->x, u->y) == 1) enemy_adjacent = 1;
        }
        if (occupied || (found && enemy_adjacent)) continue;

        retreat_x = x;
        retreat_y = y;
        found = 1;
        if (!enemy_adjacent) break;
    }
    if (!found) return 0;

    def->x = (int16_t)retreat_x;
    def->y = (int16_t)retreat_y;
    def->order = SMAC_ORDER_NONE;
    def->terraform_turns = 0;
    smac_sim_refresh_unit_tile_flag(w, old_x, old_y);
    smac_sim_refresh_unit_tile_flag(w, retreat_x, retreat_y);
    smac_sim_reveal_around(w, retreat_x, retreat_y, smac_sim_unit_sight_radius(w, def),
                           def->faction_id);
    return 1;
}

static int is_lone_defender(const smac_world *w, const smac_sim_unit *def,
                            uint8_t att_fac, int32_t x, int32_t y)
{
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (u != def && u->alive && !u->transport_id && u->faction_id != att_fac &&
            u->x == x && u->y == y) return 0;
    }
    return 1;
}

static uint8_t apply_collateral_damage(smac_world *w, const smac_sim_unit *def,
                                      uint8_t def_fac, const smac_sim_tile *dst,
                                      int32_t x, int32_t y)
{
    uint8_t hits = 0;
    for (size_t i = 0; i < w->unit_count; ++i) {
        smac_sim_unit *other = &w->units[i];
        if (other == def || !other->alive || other->transport_id ||
            other->faction_id != def_fac || other->x != x || other->y != y) continue;
        if (is_airborne_unit(w, other, dst)) continue;

        int32_t dmg = other->max_hp >= 10 ? other->max_hp / 10 : 1;
        if (other->hp <= dmg) {
            other->hp = 0;
            smac_sim_kill_unit(w, other);
        } else {
            other->hp = (int16_t)(other->hp - dmg);
        }
        if (hits < UINT8_MAX) ++hits;
    }
    return hits;
}

void smac_sim_resolve_combat(smac_world *w, size_t att_idx, size_t def_idx,
                             int32_t dx, int32_t dy, int use_nerve_gas,
                             smac_combat_result *out)
{
    smac_sim_unit *att = &w->units[att_idx], *def = &w->units[def_idx];
    const smac_sim_proto *ap = &w->protos[att->proto_id], *dp = &w->protos[def->proto_id];
    uint8_t att_fac = att->faction_id, def_fac = def->faction_id;
    smac_combat_result result = {
        .happened = 1, .attacker_id = att->id, .defender_id = def->id,
        .attacker_hp_left = att->hp, .defender_hp_left = def->hp
    };

    const smac_sim_tile *dst = smac_world_tile_at_const(w, dx, dy);
    if (dp->plan == 12 && !combat_is_missile(w, ap) &&
        !((dst->items & SMAC_ITEM_BASE) && ap->triad == 2) &&
        is_lone_defender(w, def, att_fac, dx, dy)) {
        transfer_unit_owner(w, def, att_fac, def->hp);
        result.attacker_won = 1;
        result.captured_unit = 1;
        if (out) *out = result;
        return;
    }

    int sheltered = (dst->items & (SMAC_ITEM_BASE | SMAC_ITEM_BUNKER)) != 0;
    int psi = ap->is_psi_weapon || dp->is_psi_armor;
    int can_withdraw = !psi && ap->triad == 0 && dp->triad == 0 && ap->speed == 1 &&
                       dp->speed > 1 && dp->offense > 0 && !sheltered && !def->transport_id &&
                       !smac_sim_proto_is_fungal_tower(w, def->proto_id);
    int32_t att_step = psi && att->max_hp >= 10 ? att->max_hp / 10 : 1;
    int32_t def_step = psi && def->max_hp >= 10 ? def->max_hp / 10 : 1;
    int64_t atk, dfs;
    smac_sim_compute_combat_strengths(w, att, def, dst, use_nerve_gas, &atk, &dfs);
    result.attacker_strength = (uint32_t)atk;
    result.defender_strength = (uint32_t)dfs;

    while (att->hp > 0 && def->hp > 0) {
        ++result.rounds;
        uint32_t roll = smac_rng_below(&w->rng, (uint32_t)(atk + dfs));
        if (roll < (uint32_t)atk) {
            def->hp = def->hp > def_step ? (int16_t)(def->hp - def_step) : 0;
            if (can_withdraw && def->hp > 0 && def->hp <= def->max_hp / 2 &&
                try_withdraw(w, def)) {
                result.withdrew = 1;
                break;
            }
        } else {
            att->hp = att->hp > att_step ? (int16_t)(att->hp - att_step) : 0;
        }
    }

    result.attacker_won = att->hp > 0;
    if (result.withdrew) {
        result.promoted = try_promote_winner(w, att);
    } else if (result.attacker_won) {
        if (!def_fac && att_fac && !combat_is_missile(w, ap) &&
            is_lone_defender(w, def, att_fac, dx, dy)) {
            int32_t planet = smac_world_faction_social(w, att_fac, SMAC_SOCIO_PLANET);
            if (planet >= 1 && !smac_sim_proto_is_fungal_tower(w, def->proto_id) &&
                (int32_t)smac_rng_below(&w->rng, 100) <
                               (planet >= 3 ? 75 : planet * 25)) {
                transfer_unit_owner(w, def, att_fac, def->max_hp);
                result.captured_unit = 1;
            } else {
                result.energy_loot = 10 * ((int32_t)def->morale + 1);
                int32_t *credits = &w->factions[att_fac].energy_credits;
                *credits = (int32_t)clamp_combat_value((int64_t)*credits + result.energy_loot,
                                                       INT32_MIN, INT32_MAX);
                smac_sim_kill_unit(w, def);
            }
        } else if (ap->triad == 1 && dp->triad == 1 && def_fac &&
                   (combat_abilities(w, att, def) & SMAC_ABIL_MARINE) && !combat_is_missile(w, dp) &&
                   is_lone_defender(w, def, att_fac, dx, dy)) {
            for (size_t i = 0; i < w->unit_count; ++i) {
                smac_sim_unit *p = &w->units[i];
                if (p->transport_id != def->id) continue;
                p->transport_id = 0;
                smac_sim_kill_unit(w, p);
            }
            transfer_unit_owner(w, def, att_fac, def->max_hp >= 5 ? def->max_hp / 5 : 1);
            result.captured_unit = 1;
        } else {
            smac_sim_kill_unit(w, def);
        }

        if (!result.captured_unit && !sheltered)
            result.collateral_hits = apply_collateral_damage(w, def, def_fac, dst, dx, dy);
        result.promoted = try_promote_winner(w, att);
    } else {
        smac_sim_kill_unit(w, att);
        result.promoted = try_promote_winner(w, def);
    }

    result.attacker_hp_left = att->hp;
    result.defender_hp_left = def->hp;
    if (out) *out = result;
}

static const smac_sim_unit *ranged_attacker(const smac_world *w, uint32_t unit_id,
                                            size_t *idx)
{
    if (!w || !w->active_faction || w->active_faction >= SMAC_SIM_MAX_FACTIONS ||
        smac_sim_find_unit_index(w, unit_id, idx)) return NULL;
    const smac_sim_unit *u = &w->units[*idx];
    if (!u->alive || u->faction_id != w->active_faction || u->transport_id ||
        u->moves_thirds <= 0 || u->proto_id >= w->proto_count) return NULL;
    return u;
}

static int artillery_capable(const smac_world *w, const smac_sim_unit *u)
{
    const smac_sim_proto *p = &w->protos[u->proto_id];
    return smac_sim_proto_is_psi_artillery(w, u->proto_id) ||
           (p->triad == 0 && (smac_sim_unit_abilities(w, u) & SMAC_ABIL_HEAVY_ARTILLERY)) ||
           (p->triad == 1 && p->offense > 0 && !p->is_psi_weapon);
}

static int artillery_target(const smac_world *w, const smac_sim_unit *u, uint8_t faction,
                            const smac_sim_tile *dst, int32_t x, int32_t y)
{
    if (u->proto_id >= w->proto_count || is_airborne_unit(w, u, dst)) return 0;
    if (smac_sim_unit_is_submarine(w, u) &&
        !smac_world_unit_visible_to(w, u->id, faction)) return 0;
    return u->alive && !u->transport_id && u->faction_id != faction &&
           u->x == x && u->y == y && !smac_sim_is_pact(w, faction, u->faction_id);
}

static const uint32_t SPORE_DESTRUCTIBLE_ITEMS =
    SMAC_ITEM_FARM | SMAC_ITEM_ENRICHER | SMAC_ITEM_MINE | SMAC_ITEM_SOLAR |
    SMAC_ITEM_FOREST | SMAC_ITEM_ROAD | SMAC_ITEM_MAGTUBE | SMAC_ITEM_BUNKER |
    SMAC_ITEM_AIRBASE | SMAC_ITEM_SENSOR | SMAC_ITEM_CONDENSER |
    SMAC_ITEM_MIRROR | SMAC_ITEM_BOREHOLE;

static int spore_tile_protected(const smac_world *w, uint8_t fac,
                                const smac_sim_tile *dst, int32_t dst_x, int32_t dst_y)
{
    if (fac && dst->owner > 0 &&
        (dst->owner == (int8_t)fac || smac_sim_is_pact(w, fac, (uint8_t)dst->owner)))
        return 1;
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *e = &w->units[i];
        if (e->alive && !e->transport_id && e->x == dst_x && e->y == dst_y &&
            (e->faction_id == fac || smac_sim_is_pact(w, fac, e->faction_id)))
            return 1;
    }
    return 0;
}

static int spore_can_hit_improvements(const smac_world *w, const smac_sim_unit *u,
                                      const smac_sim_tile *dst, int32_t dst_x, int32_t dst_y)
{
    return smac_sim_proto_is_psi_artillery(w, u->proto_id) &&
           !(dst->items & SMAC_ITEM_BASE) && (dst->items & SPORE_DESTRUCTIBLE_ITEMS) &&
           !spore_tile_protected(w, u->faction_id, dst, dst_x, dst_y);
}

int smac_sim_can_bombard_idx(const smac_world *w, size_t idx, int32_t dst_x, int32_t dst_y)
{
    if (!w || !w->rules || idx >= w->unit_count) return 0;
    const smac_sim_unit *u = &w->units[idx];
    if (!u->alive || u->transport_id || u->moves_thirds <= 0 ||
        u->proto_id >= w->proto_count || !artillery_capable(w, u)) return 0;

    dst_x = smac_world_wrap_x(w, dst_x);
    const smac_sim_tile *dst = smac_world_tile_at_const(w, dst_x, dst_y);
    if (!dst) return 0;
    int32_t dist = smac_sim_distance(w, u->x, u->y, dst_x, dst_y);
    int32_t range = smac_sim_rule_i32(w->rules, 3, 0, 2);
    if (dist < 1 || dist > (range < 1 ? 1 : range)) return 0;

    for (size_t i = 0; i < w->unit_count; ++i)
        if (artillery_target(w, &w->units[i], u->faction_id, dst, dst_x, dst_y)) return 1;
    return spore_can_hit_improvements(w, u, dst, dst_x, dst_y);
}

int smac_world_can_bombard(const smac_world *w, uint32_t unit_id, int32_t dst_x, int32_t dst_y)
{
    size_t idx;
    return ranged_attacker(w, unit_id, &idx) && smac_sim_can_bombard_idx(w, idx, dst_x, dst_y);
}

static int64_t artillery_strength(const smac_world *w, const smac_sim_unit *shooter,
                                  const smac_sim_unit *opponent,
                                  const smac_sim_proto *target_proto,
                                  const smac_sim_tile *target_tile, int is_attacker, int is_duel)
{
    const smac_sim_proto *sp = &w->protos[shooter->proto_id];
    const smac_sim_tile *src = smac_world_tile_at_const(w, shooter->x, shooter->y);
    const smac_faction *f = smac_sim_faction_rules(w, shooter->faction_id);
    int64_t strength = (sp->offense > 0 ? sp->offense : 1) * 100LL;
    int64_t bonus = 0;
    int psi = sp->is_psi_weapon || target_proto->is_psi_armor ||
              (is_duel && (target_proto->is_psi_weapon || sp->is_psi_armor));
    if (psi) {
        uint8_t faction = shooter->faction_id;
        uint32_t abilities = opponent ? combat_abilities(w, shooter, opponent) :
                                       smac_sim_unit_abilities(w, shooter);
        uint8_t dt = is_attacker ? target_proto->triad : sp->triad;
        if (dt > 2) dt = 0;
        strength = 100LL * clamp_combat_value(
            smac_sim_rule_i32(w->rules, 17u + dt, is_attacker ? 0 : 1,
                              dt ? 1 : (is_attacker ? 3 : 2)), 1, 1000);
        if (is_attacker) {
            int32_t planet = smac_world_faction_social(w, faction, SMAC_SOCIO_PLANET);
            strength = apply_bonus(strength, planet * rule_percent(w, 41, 10));
            if (abilities & SMAC_ABIL_EMPATH)
                strength = apply_bonus(strength, rule_percent(w, 33, 50));
            if (proto_has_resonance_weapon(w, sp)) strength = apply_bonus(strength, 25);
            if (smac_sim_faction_has_project(w, faction, psi_attack_project))
                strength = apply_bonus(strength, 50);
        } else {
            if (abilities & SMAC_ABIL_TRANCE)
                strength = apply_bonus(strength, rule_percent(w, 32, 50));
            if (proto_has_resonance_armor(w, sp)) strength = apply_bonus(strength, 25);
            if (smac_sim_faction_has_project(w, faction, psi_defense_project))
                strength = apply_bonus(strength, 50);
        }
        strength = apply_bonus(strength, smac_sim_faction_mod_sum_i32(w, faction, "PSI"));
    } else if (sp->triad == 0 && target_proto->triad == 1) {
        bonus += rule_percent(w, 30, 50);
    }
    if ((!psi || is_attacker) && src && target_tile &&
        src->altitude_level > target_tile->altitude_level &&
        target_tile->altitude_level > SMAC_MAP_SEA_LEVEL_MAX)
        bonus += rule_percent(w, 31, 25) * (src->altitude_level - target_tile->altitude_level);
    strength = apply_bonus(strength, bonus);
    if (is_attacker) {
        if (has_faction_mod(f, "FANATIC"))
            strength = apply_bonus(strength, rule_percent(w, 29, 25));
        strength = scale_combat_strength(strength, faction_combat_scale(f, "OFFENSE"));
        return with_morale(strength, shooter->morale);
    }

    strength = scale_combat_strength(strength, faction_combat_scale(f, "DEFENSE"));
    int32_t m = shooter->morale;
    int32_t soc = smac_world_faction_social(w, shooter->faction_id, SMAC_SOCIO_MORALE);
    if (soc == 2 || soc == 3) ++m;
    const smac_sim_base *base = combat_base_at(w, shooter->x, shooter->y);
    if (base && base->faction_id == shooter->faction_id &&
        base_has_facility_named(w, base, "Children's Creche")) ++m;
    m = (int32_t)clamp_combat_value(m, 0, 6);
    return with_morale(strength, m);
}

static void bombard_stack(smac_world *w, const smac_sim_unit *att, int32_t x, int32_t y,
                          const smac_sim_tile *dst, smac_combat_result *result,
                          uint8_t *hit_factions)
{
    int64_t num = clamp_combat_value(smac_sim_rule_i32(w->rules, 2, 0, 3), 1, 20);
    int64_t den = clamp_combat_value(smac_sim_rule_i32(w->rules, 2, 1, 2), 1, 20);
    int64_t cap;
    if (dst->items & (SMAC_ITEM_BASE | SMAC_ITEM_BUNKER)) cap = rule_percent(w, 62, 50);
    else if (dst->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX) cap = rule_percent(w, 64, 100);
    else cap = rule_percent(w, 63, 99);

    const smac_sim_tile *src = smac_world_tile_at_const(w, att->x, att->y);
    for (size_t i = w->unit_count; i > 0; --i) {
        smac_sim_unit *t = &w->units[i - 1];
        if (!artillery_target(w, t, att->faction_id, dst, x, y)) continue;
        hit_factions[t->faction_id] = 1;
        int64_t psi_atk, dfs;
        smac_sim_compute_combat_strengths(w, att, t, dst, 0, &psi_atk, &dfs);
        int64_t atk;
        if (w->protos[att->proto_id].is_psi_weapon || w->protos[t->proto_id].is_psi_armor) {
            atk = psi_atk;
            if (src && src->altitude_level > dst->altitude_level &&
                dst->altitude_level > SMAC_MAP_SEA_LEVEL_MAX)
                atk = apply_bonus(atk, rule_percent(w, 31, 25) *
                                      (src->altitude_level - dst->altitude_level));
        } else {
            atk = artillery_strength(w, att, t, &w->protos[t->proto_id], dst, 1, 0);
        }
        int64_t floor_hp = cap >= 100 ? 0 : ((int64_t)t->max_hp * (100 - cap) + 99) / 100;
        if (cap < 100 && floor_hp < 1) floor_hp = 1;
        int64_t rolls = (t->max_hp * num) / den;
        if (rolls < 1) rolls = 1;

        int16_t old_hp = t->hp;
        for (int64_t r = 0; r < rolls; ++r) {
        int hit = 0;
        if (w->bugfix_rules) {
            int64_t a = atk > 0 ? atk : 1;
            int64_t d = dfs > 0 ? dfs : 1;
            while (a + d > (int64_t)UINT32_MAX / 2) {
                a >>= 1;
                d >>= 1;
                if (a < 1) a = 1;
                if (d < 1) d = 1;
            }
            hit = smac_rng_below(&w->rng, (uint32_t)(a + d)) < (uint32_t)a;
        } else {
            hit = smac_rng_below(&w->rng, (uint32_t)(atk + dfs)) < (uint32_t)atk;
        }
        if (hit && t->hp > floor_hp) --t->hp;
        }
        if (t->hp < old_hp && result->collateral_hits < UINT8_MAX)
            ++result->collateral_hits;
        if (!result->defender_id) {
            result->defender_id = t->id;
            result->attacker_strength = (uint32_t)atk;
            result->defender_strength = (uint32_t)dfs;
            result->defender_hp_left = t->hp;
            result->rounds = (uint32_t)rolls;
        }
        if (t->hp <= 0) smac_sim_kill_unit(w, t);
    }
    result->attacker_won = 1;
}

int smac_sim_bombard_idx(smac_world *w, size_t idx, int32_t dst_x, int32_t dst_y,
                         smac_combat_result *combat_out)
{
    if (!smac_sim_can_bombard_idx(w, idx, dst_x, dst_y)) return -1;
    smac_sim_unit *att = &w->units[idx];
    uint16_t att_proto = att->proto_id;
    uint8_t att_fac = att->faction_id;
    dst_x = smac_world_wrap_x(w, dst_x);
    const smac_sim_tile *dst = smac_world_tile_at_const(w, dst_x, dst_y);
    const smac_sim_tile *src = smac_world_tile_at_const(w, att->x, att->y);
    const smac_sim_proto *ap = &w->protos[att_proto];
    smac_combat_result result = {.happened = 1, .attacker_id = att->id};

    smac_sim_unit *def = NULL;
    int64_t dfs = 0;
    for (size_t i = 0; i < w->unit_count; ++i) {
        smac_sim_unit *e = &w->units[i];
        if (!artillery_target(w, e, att_fac, dst, dst_x, dst_y) ||
            !artillery_capable(w, e))
            continue;
        int64_t strength = artillery_strength(w, e, att, ap, src, 0, 1);
        strength = clamp_combat_value(strength, 1, 1000000000LL);
        if (strength > dfs) {
            def = e;
            dfs = strength;
        }
    }

    uint8_t hit_factions[SMAC_SIM_MAX_FACTIONS] = {0};
    if (def) {
        hit_factions[def->faction_id] = 1;
        int64_t atk = artillery_strength(w, att, def, &w->protos[def->proto_id], dst, 1, 1);
        result.artillery_duel = 1;
        result.defender_id = def->id;
        result.attacker_strength = (uint32_t)atk;
        result.defender_strength = (uint32_t)dfs;
        while (att->hp > 0 && def->hp > 0) {
            ++result.rounds;
            if (smac_rng_below(&w->rng, (uint32_t)(atk + dfs)) < (uint32_t)atk)
                --def->hp;
            else
                --att->hp;
        }
        result.attacker_won = att->hp > 0;
        smac_sim_kill_unit(w, result.attacker_won ? def : att);
        result.promoted = try_promote_winner(w, result.attacker_won ? att : def);
        result.defender_hp_left = def->hp;
    } else {
        bombard_stack(w, att, dst_x, dst_y, dst, &result, hit_factions);
    }
    if (smac_sim_proto_is_psi_artillery(w, att_proto) && (!def || result.attacker_won)) {
        smac_sim_tile *dst_mut = smac_world_tile_at(w, dst_x, dst_y);
        if (dst_mut && !(dst_mut->items & SMAC_ITEM_BASE) &&
            (dst_mut->items & SPORE_DESTRUCTIBLE_ITEMS) &&
            !spore_tile_protected(w, att_fac, dst_mut, dst_x, dst_y)) {
            dst_mut->items &= ~SPORE_DESTRUCTIBLE_ITEMS;
            if (att_fac > 0 && dst_mut->owner > 0 && dst_mut->owner != (int8_t)att_fac)
                hit_factions[dst_mut->owner] = 1;
            smac_sim_cancel_illegal_terraforms(w, dst_x, dst_y);
            smac_sim_recalc_bases_near_tile(w, dst_x, dst_y);
            result.attacker_won = 1;
        }
    }
    if (att_fac > 0) {
        for (uint8_t hit_fac = 1; hit_fac < SMAC_SIM_MAX_FACTIONS; ++hit_fac)
            if (hit_factions[hit_fac]) smac_sim_on_hostile_act(w, att_fac, hit_fac);
    }

    if (att->alive) {
        att->moves_thirds = 0;
        att->state_flags |= SMAC_UNIT_FLAG_MOVED;
        att->order = SMAC_ORDER_NONE;
        att->terraform_turns = 0;
    }
    const smac_sim_base *base = combat_base_at(w, dst_x, dst_y);
    if (base) smac_sim_recalc_base(w, (size_t)(base - w->bases));
    result.attacker_hp_left = att->hp;
    if (combat_out) *combat_out = result;
    return 0;
}

int smac_world_bombard(smac_world *w, uint32_t unit_id, int32_t dst_x, int32_t dst_y,
                       smac_combat_result *combat_out)
{
    size_t idx;
    if (!ranged_attacker(w, unit_id, &idx)) return -1;
    return smac_sim_bombard_idx(w, idx, dst_x, dst_y, combat_out);
}

int smac_world_can_launch_planet_buster(const smac_world *w, uint32_t unit_id,
                                        int32_t dst_x, int32_t dst_y)
{
    size_t idx;
    const smac_sim_unit *u = ranged_attacker(w, unit_id, &idx);
    if (!u) return 0;
    const smac_sim_proto *p = &w->protos[u->proto_id];
    if (!smac_sim_is_planet_buster(w, p)) return 0;

    int32_t rate = smac_sim_rule_i32(w->rules, 0, 0, 3);
    if (rate < 1) rate = 1;
    dst_x = smac_world_wrap_x(w, dst_x);
    return smac_world_tile_at_const(w, dst_x, dst_y) &&
           smac_sim_distance(w, u->x, u->y, dst_x, dst_y) <= u->moves_thirds / rate;
}

static int intercept_planet_buster_from_orbit(smac_world *w, smac_sim_unit *missile,
                                               int32_t x, int32_t y)
{
    const smac_sim_tile *dst = smac_world_tile_at_const(w, x, y);
    uint8_t owner = dst && dst->owner > 0 && dst->owner < SMAC_SIM_MAX_FACTIONS &&
                    dst->owner != missile->faction_id ? (uint8_t)dst->owner : 0;
    uint8_t def_fac = owner;
    uint8_t pods = owner ? w->factions[owner].sat_defense : 0;
    for (size_t i = 0; pods < 2 && i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        uint8_t fac = b->faction_id;
        if (!b->alive || !fac || fac >= SMAC_SIM_MAX_FACTIONS || fac == missile->faction_id ||
            w->factions[fac].sat_defense <= pods ||
            smac_sim_distance(w, x, y, b->x, b->y) > 2) continue;
        def_fac = fac;
        pods = w->factions[fac].sat_defense;
    }
    if (!pods || (pods == 1 && smac_rng_below(&w->rng, 2) != 0)) return 0;
    --w->factions[def_fac].sat_defense;
    smac_sim_kill_unit(w, missile);
    return 1;
}

static int intercept_special_missile(smac_world *w, smac_sim_unit *missile,
                                     int32_t x, int32_t y, int32_t blast,
                                     int include_tile_owner)
{
    const char *pod = "Orbital Defense Pod";
    uint8_t threatened[SMAC_SIM_MAX_FACTIONS] = {0};
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (u->alive && u->faction_id < SMAC_SIM_MAX_FACTIONS &&
            smac_sim_distance(w, x, y, u->x, u->y) <= blast)
            threatened[u->faction_id] = 1;
    }
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        if (b->alive && b->faction_id < SMAC_SIM_MAX_FACTIONS &&
            smac_sim_distance(w, x, y, b->x, b->y) <= blast)
            threatened[b->faction_id] = 1;
    }
    if (include_tile_owner) {
        const smac_sim_tile *dst = smac_world_tile_at_const(w, x, y);
        if (dst && dst->owner > 0 && dst->owner < SMAC_SIM_MAX_FACTIONS)
            threatened[dst->owner] = 1;
        for (smac_dir dir = SMAC_DIR_N; dir < SMAC_DIR_COUNT; ++dir) {
            int32_t nx, ny;
            if (smac_world_step(w, x, y, dir, &nx, &ny)) continue;
            const smac_sim_tile *nt = smac_world_tile_at_const(w, nx, ny);
            if (nt && nt->owner > 0 && nt->owner < SMAC_SIM_MAX_FACTIONS)
                threatened[nt->owner] = 1;
        }
    }
    for (size_t i = 0; i < w->base_count; ++i) {
        smac_sim_base *b = &w->bases[i];
        if (!b->alive || b->faction_id == missile->faction_id ||
            b->faction_id >= SMAC_SIM_MAX_FACTIONS || !threatened[b->faction_id] ||
            !base_has_facility_named(w, b, pod)) continue;
        for (uint16_t f = 0; f < w->rules->facility_count && f < 128; ++f) {
            if (!smac_sim_base_has_facility(b, f) ||
                !contains_name(w->rules->facilities[f].name, pod)) continue;
            b->facilities_mask[f / 64] &= ~(UINT64_C(1) << (f % 64));
            smac_sim_recalc_network_backbone(w);
            smac_sim_kill_unit(w, missile);
            smac_sim_recalc_base(w, i);
            return 1;
        }
    }
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        if (b->alive && b->faction_id > 0 && b->faction_id != missile->faction_id &&
            b->faction_id < SMAC_SIM_MAX_FACTIONS && threatened[b->faction_id] &&
            smac_sim_distance(w, x, y, b->x, b->y) <= 2 &&
            base_has_facility_named(w, b, "Flechette Defense System") &&
            smac_rng_below(&w->rng, 2) == 0) {
            smac_sim_kill_unit(w, missile);
            return 1;
        }
    }
    return 0;
}

static int base_covers_tile(const smac_world *w, const smac_sim_base *b, size_t target_idx)
{
    for (uint8_t slot = 0; slot < SMAC_SIM_BASE_RADIUS_TILES; ++slot) {
        int32_t dx, dy;
        size_t idx;
        smac_sim_base_radius_offset(slot, &dx, &dy);
        if (!smac_world_tile_index(w, b->x + dx, b->y + dy, &idx) && idx == target_idx)
            return 1;
    }
    return 0;
}

static void refresh_blast_territory(smac_world *w, int32_t dst_x, int32_t dst_y, int32_t blast,
                                    const uint8_t *fac_lost, const uint8_t *destroyed)
{
    size_t half_x = w->axis_x / 2u;
    if (!half_x) return;

    uint8_t fac_has_base[SMAC_SIM_MAX_FACTIONS] = {0};
    for (size_t idx = 0; idx < w->tile_count; ++idx)
        w->tiles[idx].items &= ~SMAC_ITEM_BASE_RADIUS;
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        if (!b->alive) continue;
        fac_has_base[b->faction_id] = 1;
        for (uint8_t slot = 0; slot < SMAC_SIM_BASE_RADIUS_TILES; ++slot) {
            int32_t dx, dy;
            size_t idx;
            smac_sim_base_radius_offset(slot, &dx, &dy);
            if (!smac_world_tile_index(w, b->x + dx, b->y + dy, &idx))
                w->tiles[idx].items |= SMAC_ITEM_BASE_RADIUS;
        }
    }

    for (size_t idx = 0; idx < w->tile_count; ++idx) {
        smac_sim_tile *t = &w->tiles[idx];
        if (t->owner <= 0 || t->owner >= SMAC_SIM_MAX_FACTIONS || !fac_lost[t->owner])
            continue;
        uint8_t old_owner = (uint8_t)t->owner, nearest_fac = 0;
        int32_t ty = (int32_t)(idx / half_x);
        int32_t tx = 2 * (int32_t)(idx % half_x) + (ty & 1);
        int32_t nearest_distance = 3;
        size_t j;
        for (j = 0; j < w->base_count; ++j) {
            const smac_sim_base *b = &w->bases[j];
            if (!b->alive) continue;
            int32_t d = smac_sim_distance(w, b->x, b->y, tx, ty);
            if (d > 2 || !base_covers_tile(w, b, idx)) continue;
            if (b->faction_id == old_owner) break;
            if (d < nearest_distance) {
                nearest_distance = d;
                nearest_fac = b->faction_id;
            }
        }
        if (j < w->base_count) continue;

        int8_t new_owner = t->owner;
        if (nearest_fac > 0) {
            new_owner = (int8_t)nearest_fac;
        } else if (blast >= 0 &&
                   (!fac_has_base[old_owner] ||
                    smac_sim_distance(w, dst_x, dst_y, tx, ty) <= blast)) {
            new_owner = -1;
        } else {
            for (j = 0; j < w->base_count && j < SMAC_SIM_MAX_BASES; ++j) {
                const smac_sim_base *b = &w->bases[j];
                if ((destroyed[j / 8] & (1u << (j % 8))) &&
                    smac_sim_distance(w, b->x, b->y, tx, ty) <= 2 && base_covers_tile(w, b, idx)) {
                    new_owner = -1;
                    break;
                }
            }
        }
        if (new_owner != t->owner) {
            t->owner = new_owner;
            if (new_owner > 0 && (t->items & SMAC_ITEM_SENSOR))
                smac_sim_reveal_around(w, tx, ty, 2, (uint8_t)new_owner);
        }
    }
}

static void repair_blast_workers(smac_world *w)
{
    uint8_t claimed[(SMAC_MAP_MAX_AXIS * SMAC_MAP_MAX_AXIS / 2 + 7) / 8] = {0};
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        size_t idx;
        if (b->alive && !smac_world_tile_index(w, b->x, b->y, &idx))
            claimed[idx / 8] |= (uint8_t)(1u << (idx % 8));
    }
    for (size_t i = 0; i < w->base_count; ++i) {
        smac_sim_base *b = &w->bases[i];
        if (!b->alive) continue;
        for (uint8_t slot = 1; slot < SMAC_SIM_BASE_RADIUS_TILES; ++slot) {
            uint32_t bit = UINT32_C(1) << slot;
            if (!(b->worked_mask & bit)) continue;
            int32_t dx, dy;
            size_t idx;
            smac_sim_base_radius_offset(slot, &dx, &dy);
            if (smac_world_tile_index(w, b->x + dx, b->y + dy, &idx) ||
                (claimed[idx / 8] & (1u << (idx % 8))) ||
                (w->tiles[idx].items & SMAC_ITEM_BASE) ||
                (w->tiles[idx].owner > 0 && w->tiles[idx].owner != (int8_t)b->faction_id)) {
                b->worked_mask &= ~bit;
            } else {
                claimed[idx / 8] |= (uint8_t)(1u << (idx % 8));
            }
        }
    }
    for (size_t i = 0; i < w->base_count; ++i)
        if (w->bases[i].alive) smac_sim_adjust_workers(w, i);
    for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f)
        if (w->factions[f].active) smac_sim_recalc_faction_bases(w, f);
}

void smac_sim_destroy_base_cleanup(smac_world *w, int32_t dst_x, int32_t dst_y,
                                   int32_t blast, const uint8_t *fac_lost,
                                   const uint8_t *destroyed)
{
    if (fac_lost && destroyed)
        refresh_blast_territory(w, dst_x, dst_y, blast, fac_lost, destroyed);
    repair_blast_workers(w);
    smac_sim_recalc_network_backbone(w);
    smac_sim_prune_stale_offers(w);
    smac_sim_check_corner_foil(w);
    smac_sim_check_eliminations(w);
}

int smac_world_launch_planet_buster(smac_world *w, uint32_t unit_id,
                                    int32_t dst_x, int32_t dst_y,
                                    smac_combat_result *combat_out)
{
    if (!smac_world_can_launch_planet_buster(w, unit_id, dst_x, dst_y)) return -1;
    size_t idx = 0;
    smac_sim_find_unit_index(w, unit_id, &idx);
    smac_sim_unit *u = &w->units[idx];
    const smac_sim_proto *p = &w->protos[u->proto_id];
    uint8_t att_fac = u->faction_id;
    const smac_rules *r = w->rules;
    int32_t blast = 1;
    if (r->reactors && p->reactor_id < r->reactor_count)
        blast = (int32_t)clamp_combat_value(r->reactors[p->reactor_id].power, 1, 8);

    smac_combat_result result = {.happened = 1, .attacker_id = u->id};
    dst_x = smac_world_wrap_x(w, dst_x);
    if (intercept_planet_buster_from_orbit(w, u, dst_x, dst_y) ||
        intercept_special_missile(w, u, dst_x, dst_y, blast, 0)) {
        if (combat_out) *combat_out = result;
        return 0;
    }

    uint8_t victim_fac = 0, nearby_fac = 0;
    for (size_t i = w->unit_count; i > 0; --i) {
        const smac_sim_unit *target = &w->units[i - 1];
        if (!target->alive || !target->faction_id || target->faction_id == att_fac)
            continue;
        if (target->x == dst_x && target->y == dst_y) {
            victim_fac = target->faction_id;
            break;
        }
        if (!nearby_fac && smac_sim_distance(w, dst_x, dst_y, target->x, target->y) <= blast)
            nearby_fac = target->faction_id;
    }
    const smac_sim_base *target_base = combat_base_at(w, dst_x, dst_y);
    if (!victim_fac && target_base && target_base->faction_id != att_fac)
        victim_fac = target_base->faction_id;
    if (!victim_fac) victim_fac = nearby_fac;

    uint8_t hit_factions[SMAC_SIM_MAX_FACTIONS] = {0};
    smac_sim_kill_unit(w, u);
    for (size_t i = w->unit_count; i > 0; --i) {
        smac_sim_unit *target = &w->units[i - 1];
        if (target->alive && smac_sim_distance(w, dst_x, dst_y, target->x, target->y) <= blast) {
            if (target->faction_id > 0 && target->faction_id < SMAC_SIM_MAX_FACTIONS &&
                target->faction_id != att_fac)
                hit_factions[target->faction_id] = 1;
            smac_sim_kill_unit(w, target);
        }
    }
    uint8_t destroyed[(SMAC_SIM_MAX_BASES + 7) / 8] = {0};
    uint8_t fac_lost[SMAC_SIM_MAX_FACTIONS] = {0};
    int any_base_destroyed = 0;
    for (size_t i = 0; i < w->base_count; ++i) {
        smac_sim_base *b = &w->bases[i];
        if (!b->alive || smac_sim_distance(w, dst_x, dst_y, b->x, b->y) > blast) continue;
        if (i < SMAC_SIM_MAX_BASES) destroyed[i / 8] |= (uint8_t)(1u << (i % 8));
        fac_lost[b->faction_id] = 1;
        if (b->faction_id > 0 && b->faction_id < SMAC_SIM_MAX_FACTIONS &&
            b->faction_id != att_fac)
            hit_factions[b->faction_id] = 1;
        if (!victim_fac && b->faction_id != att_fac) victim_fac = b->faction_id;
        any_base_destroyed = 1;
        b->alive = 0;
        smac_sim_tile *tile = smac_world_tile_at(w, b->x, b->y);
        if (tile) tile->items &= ~SMAC_ITEM_BASE;
    }
    for (size_t i = 0; i < w->unit_count; ++i) {
        smac_sim_unit *target = &w->units[i];
        if (target->alive && target->home_base_id >= 0 &&
            (size_t)target->home_base_id < w->base_count &&
            !w->bases[target->home_base_id].alive) target->home_base_id = -1;
    }

    const uint32_t improvements = SMAC_ITEM_FARM | SMAC_ITEM_ENRICHER | SMAC_ITEM_MINE |
        SMAC_ITEM_SOLAR | SMAC_ITEM_FOREST | SMAC_ITEM_ROAD | SMAC_ITEM_MAGTUBE |
        SMAC_ITEM_BUNKER | SMAC_ITEM_AIRBASE | SMAC_ITEM_SENSOR | SMAC_ITEM_CONDENSER |
        SMAC_ITEM_MIRROR | SMAC_ITEM_BOREHOLE;
    for (int32_t y = dst_y - 2 * blast; y <= dst_y + 2 * blast; ++y) {
        if (y < 0 || y >= (int32_t)w->axis_y) continue;
        for (int32_t x = y % 2; x < (int32_t)w->axis_x; x += 2) {
            if (smac_sim_distance(w, dst_x, dst_y, x, y) > blast) continue;
            smac_sim_tile *tile = smac_world_tile_at(w, x, y);
            if (!tile) continue;
            int32_t drop = x == dst_x && y == dst_y ? 2 : 1;
            tile->altitude_level = tile->altitude_level > drop
                ? (uint8_t)(tile->altitude_level - drop) : 0;
            tile->items &= ~improvements;
            smac_sim_cancel_illegal_terraforms(w, x, y);
            smac_sim_refresh_unit_tile_flag(w, x, y);
        }
    }

    if (any_base_destroyed)
        smac_sim_destroy_base_cleanup(w, dst_x, dst_y, blast, fac_lost, destroyed);
    else
        repair_blast_workers(w);
    for (uint8_t hit_fac = 1; hit_fac < SMAC_SIM_MAX_FACTIONS; ++hit_fac)
        if (hit_factions[hit_fac]) smac_sim_on_hostile_act(w, att_fac, hit_fac);
    smac_sim_record_atrocity(w, att_fac, victim_fac, 1);
    result.attacker_won = 1;
    if (combat_out) *combat_out = result;
    return 0;
}

static int tile_has_sea_unit(const smac_world *w, int32_t x, int32_t y)
{
    x = smac_world_wrap_x(w, x);
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (u->alive && !u->transport_id && u->x == x && u->y == y &&
            u->proto_id < w->proto_count && w->protos[u->proto_id].triad == 1)
            return 1;
    }
    return 0;
}

int smac_world_can_launch_payload(const smac_world *w, uint32_t unit_id,
                                  int32_t dst_x, int32_t dst_y)
{
    size_t idx;
    const smac_sim_unit *u = ranged_attacker(w, unit_id, &idx);
    if (!u || !smac_sim_is_special_payload_missile(w, &w->protos[u->proto_id]))
        return 0;

    int32_t rate = smac_sim_rule_i32(w->rules, 0, 0, 3);
    if (rate < 1) rate = 1;
    dst_x = smac_world_wrap_x(w, dst_x);
    const smac_sim_tile *dst = smac_world_tile_at_const(w, dst_x, dst_y);
    int32_t dist = smac_sim_distance(w, u->x, u->y, dst_x, dst_y);
    return dst && dist >= 1 && dist <= u->moves_thirds / rate &&
           !(dst->items & SMAC_ITEM_BASE) && !smac_sim_tile_has_any_unit(w, dst_x, dst_y);
}

int smac_world_launch_payload(smac_world *w, uint32_t unit_id, int32_t dst_x,
                              int32_t dst_y, smac_combat_result *combat_out)
{
    if (!smac_world_can_launch_payload(w, unit_id, dst_x, dst_y)) return -1;
    size_t idx = 0;
    smac_sim_find_unit_index(w, unit_id, &idx);
    smac_sim_unit *u = &w->units[idx];
    const smac_sim_proto *p = &w->protos[u->proto_id];
    uint8_t att_fac = u->faction_id;
    int is_tectonic = smac_sim_is_tectonic_missile(w, p);
    uint32_t uid = u->id;
    int32_t reactor = 1;
    const smac_rules *r = w->rules;
    if (r->reactors && p->reactor_id < r->reactor_count)
        reactor = (int32_t)clamp_combat_value(r->reactors[p->reactor_id].power, 1, 4);
    dst_x = smac_world_wrap_x(w, dst_x);

    smac_combat_result result = {.happened = 1, .attacker_id = uid};
    if (intercept_special_missile(w, u, dst_x, dst_y, 1, 1)) {
        if (combat_out) *combat_out = result;
        return 0;
    }

    smac_sim_kill_unit(w, u);
    uint8_t hit_factions[SMAC_SIM_MAX_FACTIONS] = {0};
    smac_sim_tile *dst = smac_world_tile_at(w, dst_x, dst_y);
    if (is_tectonic) {
        const uint32_t sea_clear = SMAC_ITEM_FARM | SMAC_ITEM_ENRICHER | SMAC_ITEM_MINE |
            SMAC_ITEM_SOLAR | SMAC_ITEM_CONDENSER | SMAC_ITEM_MIRROR | SMAC_ITEM_BOREHOLE;
        int was_sea = dst->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX;
        dst->altitude_level =
            (uint8_t)clamp_combat_value(dst->altitude_level + reactor, 1, 7);
        if (was_sea && dst->altitude_level > SMAC_MAP_SEA_LEVEL_MAX)
            dst->items &= ~sea_clear;
        if (dst->owner > 0 && dst->owner < SMAC_SIM_MAX_FACTIONS &&
            dst->owner != (int8_t)att_fac)
            hit_factions[dst->owner] = 1;
        smac_sim_cancel_illegal_terraforms(w, dst_x, dst_y);
        smac_sim_recalc_bases_near_tile(w, dst_x, dst_y);

        uint8_t min_neighbor = dst->altitude_level > 1 ? (uint8_t)(dst->altitude_level - 1) : 0;
        for (smac_dir dir = SMAC_DIR_N; dir < SMAC_DIR_COUNT; ++dir) {
            int32_t nx, ny;
            if (smac_world_step(w, dst_x, dst_y, dir, &nx, &ny) ||
                (nx == dst_x && ny == dst_y)) continue;
            smac_sim_tile *nt = smac_world_tile_at(w, nx, ny);
            if (!nt || nt->altitude_level >= min_neighbor) continue;
            uint8_t want = min_neighbor;
            int neighbor_was_sea = nt->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX;
            if (neighbor_was_sea && want > SMAC_MAP_SEA_LEVEL_MAX &&
                ((nt->items & SMAC_ITEM_BASE) || tile_has_sea_unit(w, nx, ny)))
                want = SMAC_MAP_SEA_LEVEL_MAX;
            if (nt->altitude_level < want) {
                nt->altitude_level = want;
                if (neighbor_was_sea && want > SMAC_MAP_SEA_LEVEL_MAX)
                    nt->items &= ~sea_clear;
                if (nt->owner > 0 && nt->owner < SMAC_SIM_MAX_FACTIONS &&
                    nt->owner != (int8_t)att_fac)
                    hit_factions[nt->owner] = 1;
                smac_sim_cancel_illegal_terraforms(w, nx, ny);
                smac_sim_recalc_bases_near_tile(w, nx, ny);
            }
        }
    } else {
        dst->items &= ~SPORE_DESTRUCTIBLE_ITEMS;
        if (!(dst->items & SMAC_ITEM_MONOLITH)) dst->items |= SMAC_ITEM_FUNGUS;
        if (dst->owner > 0 && dst->owner < SMAC_SIM_MAX_FACTIONS &&
            dst->owner != (int8_t)att_fac)
            hit_factions[dst->owner] = 1;
        smac_sim_cancel_illegal_terraforms(w, dst_x, dst_y);
        smac_sim_recalc_bases_near_tile(w, dst_x, dst_y);

        int32_t cx[SMAC_DIR_COUNT], cy[SMAC_DIR_COUNT];
        size_t cand_count = 0;
        for (smac_dir dir = SMAC_DIR_N; dir < SMAC_DIR_COUNT; ++dir) {
            int32_t nx, ny;
            if (smac_world_step(w, dst_x, dst_y, dir, &nx, &ny) ||
                (nx == dst_x && ny == dst_y)) continue;
            const smac_sim_tile *nt = smac_world_tile_at_const(w, nx, ny);
            if (!nt || (nt->items & (SMAC_ITEM_BASE | SMAC_ITEM_MONOLITH | SMAC_ITEM_FUNGUS)))
                continue;
            size_t i = 0;
            while (i < cand_count && (cx[i] != nx || cy[i] != ny)) ++i;
            if (i < cand_count) continue;
            cx[cand_count] = nx;
            cy[cand_count] = ny;
            ++cand_count;
        }
        for (int32_t spread = 1; spread < reactor && cand_count > 0; ++spread) {
            size_t pick = smac_rng_below(&w->rng, (uint32_t)cand_count);
            int32_t px = cx[pick], py = cy[pick];
            --cand_count;
            cx[pick] = cx[cand_count];
            cy[pick] = cy[cand_count];
            smac_sim_tile *nt = smac_world_tile_at(w, px, py);
            nt->items = (nt->items & ~SPORE_DESTRUCTIBLE_ITEMS) | SMAC_ITEM_FUNGUS;
            if (nt->owner > 0 && nt->owner < SMAC_SIM_MAX_FACTIONS &&
                nt->owner != (int8_t)att_fac)
                hit_factions[nt->owner] = 1;
            smac_sim_cancel_illegal_terraforms(w, px, py);
            smac_sim_recalc_bases_near_tile(w, px, py);
        }

        dst = smac_world_tile_at(w, dst_x, dst_y);
        if ((dst->items & SMAC_ITEM_FUNGUS) && !smac_sim_tile_has_any_unit(w, dst_x, dst_y) &&
            smac_rng_below(&w->rng, 100) < (uint32_t)(reactor * 25)) {
            uint8_t triad = dst->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX ? 1 : 0;
            size_t proto = smac_sim_pick_native_eco_proto(w, triad);
            if (proto < w->proto_count)
                smac_sim_add_unit(w, 0, (uint16_t)proto, dst_x, dst_y, -1, NULL);
        }
    }

    for (uint8_t hf = 1; hf < SMAC_SIM_MAX_FACTIONS; ++hf)
        if (hit_factions[hf]) smac_sim_on_hostile_act(w, att_fac, hf);
    result.attacker_won = 1;
    result.attacker_hp_left = 0;
    if (combat_out) *combat_out = result;
    return 0;
}
