/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "sim/internal.h"
#include "core/replay.h"
#include "fmt/txt.h"

#include <string.h>

static smac_tile_yield resource(const smac_rules *r, size_t i, smac_tile_yield fallback)
{
    if (!r || !r->resources || i >= r->resource_count) return fallback;
    const smac_resource_info *v = &r->resources[i];
    return (smac_tile_yield){v->nutrients, v->minerals, v->energy};
}

int smac_world_is_perihelion(const smac_world *w)
{
    return w && w->year >= 2100u && ((w->year - 2100u) % 80u) >= 60u;
}

int smac_world_tile_yield(const smac_world *w, int32_t x, int32_t y,
                          uint8_t faction_id, smac_tile_yield *out)
{
    if (!w || !out) return -1;
    const smac_sim_tile *t = smac_world_tile_at_const(w, x, y);
    if (!t) return -1;

    uint32_t items = t->items;
    int sea = t->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX;
    smac_tile_yield v = {0};
    int64_t nutrients = 0, minerals = 0, energy = 0;
    int condenser = 0;
    if (items & SMAC_ITEM_BASE)
        v = resource(w->rules, 1, (smac_tile_yield){2, 1, 1});
    else if (items & SMAC_ITEM_MONOLITH)
        v = resource(w->rules, 7, (smac_tile_yield){2, 2, 2});
    else if (items & SMAC_ITEM_BOREHOLE)
        v = resource(w->rules, 8, (smac_tile_yield){0, 6, 6});
    else if (!sea && (items & SMAC_ITEM_FUNGUS))
        v = (smac_tile_yield){0, 0, 0};
    else if (!sea && (items & SMAC_ITEM_FOREST))
        v = resource(w->rules, 3, (smac_tile_yield){1, 2, 1});
    else {
        v = sea ? resource(w->rules, 0, (smac_tile_yield){1, 0, 0}) :
            (smac_tile_yield){t->rainfall_raw >= 0x80u ? 2 : t->rainfall_raw >= 0x40u,
                              t->rockiness >= 2u ? 2 : t->rockiness == 1u,
                              0};
        if (items & SMAC_ITEM_FARM)
            nutrients += sea ? 2 : INT64_C(1) + !!(items & SMAC_ITEM_ENRICHER);
        if (items & SMAC_ITEM_MINE) {
            minerals += !sea && t->rockiness >= 2u ? 2 : 1;
            if (!sea && t->rockiness >= 2u && (items & SMAC_ITEM_ROAD)) ++minerals;
            if ((items & SMAC_ITEM_BONUS_RES) && (items & SMAC_ITEM_MINERAL_RES))
                ++minerals;
            if (!sea) nutrients += smac_sim_rule_i32(w->rules, 9, 0, -1);
            if (sea && faction_id > 0 && w->rules && w->rules->techs) {
                int32_t eco2 = smac_sim_rule_tech_idx(w->rules, 57);
                if (eco2 >= 0 && smac_sim_faction_has_tech(w, faction_id, (int16_t)eco2))
                    ++minerals;
            }
        }
        if (items & SMAC_ITEM_SOLAR)
            energy += sea ? 3 :
                1 + (t->altitude_level > 3u ?
                     (t->altitude_level > 6u ? 3 : (int64_t)(t->altitude_level - 3u)) : 0);
        if (!sea && (items & SMAC_ITEM_RIVER)) ++energy;
        if (!sea) {
            condenser = (items & SMAC_ITEM_CONDENSER) != 0;
            if (items & SMAC_ITEM_MIRROR) ++energy;
            if (items & SMAC_ITEM_SOLAR) {
                const smac_sim_tile *mirrors[SMAC_DIR_COUNT];
                size_t mirror_count = 0;
                for (smac_dir dir = SMAC_DIR_N; dir < SMAC_DIR_COUNT; ++dir) {
                    int32_t nx, ny;
                    if (smac_world_step(w, x, y, dir, &nx, &ny)) continue;
                    const smac_sim_tile *nt = smac_world_tile_at_const(w, nx, ny);
                    if (!nt || nt == t || nt->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX ||
                        !(nt->items & SMAC_ITEM_MIRROR)) continue;

                    size_t i = 0;
                    while (i < mirror_count && mirrors[i] != nt) ++i;
                    if (i == mirror_count) {
                        mirrors[mirror_count++] = nt;
                        ++energy;
                    }
                }
            }
        }
    }
    if (faction_id > 0 && w->rules && w->rules->rules &&
        w->rules->rule_count > 55 && w->rules->techs &&
        !(items & (SMAC_ITEM_BASE | SMAC_ITEM_MONOLITH))) {
        int32_t t_nut = smac_sim_rule_tech_idx(w->rules, 53);
        int32_t t_min = smac_sim_rule_tech_idx(w->rules, 54);
        int32_t t_eng = smac_sim_rule_tech_idx(w->rules, 55);
        if (t_nut >= 0 && !smac_sim_faction_has_tech(w, faction_id, (int16_t)t_nut) &&
            !((items & SMAC_ITEM_BONUS_RES) && (items & SMAC_ITEM_NUTRIENT_RES)) &&
            v.nutrients + nutrients > 2) nutrients = 2 - (int64_t)v.nutrients;
        if (t_min >= 0 && !smac_sim_faction_has_tech(w, faction_id, (int16_t)t_min) &&
            !((items & SMAC_ITEM_BONUS_RES) && (items & SMAC_ITEM_MINERAL_RES)) &&
            v.minerals + minerals > 2) minerals = 2 - (int64_t)v.minerals;
        if (t_eng >= 0 && !smac_sim_faction_has_tech(w, faction_id, (int16_t)t_eng) &&
            !((items & SMAC_ITEM_BONUS_RES) && (items & SMAC_ITEM_ENERGY_RES)) &&
            v.energy + energy > 2) energy = 2 - (int64_t)v.energy;
    }
    if ((items & SMAC_ITEM_BONUS_RES) &&
        !(items & (SMAC_ITEM_BASE | SMAC_ITEM_MONOLITH | SMAC_ITEM_BOREHOLE)) &&
        (sea || !(items & SMAC_ITEM_FUNGUS))) {
        smac_tile_yield bonus = resource(w->rules, 2, (smac_tile_yield){2, 2, 2});
        if (items & SMAC_ITEM_NUTRIENT_RES) nutrients += bonus.nutrients;
        if (items & SMAC_ITEM_MINERAL_RES) minerals += bonus.minerals;
        if (items & SMAC_ITEM_ENERGY_RES) energy += bonus.energy;
    }
    if (condenser) {
        int64_t total_nut = nutrients + v.nutrients;
        if (total_nut > 0) nutrients += total_nut / 2;
    }
    if (faction_id > 0 && (items & SMAC_ITEM_FUNGUS) &&
        !(items & (SMAC_ITEM_BASE | SMAC_ITEM_MONOLITH | SMAC_ITEM_BOREHOLE))) {
        nutrients += smac_sim_faction_mod_sum_i32(w, faction_id, "FUNGNUTRIENT");
        minerals += smac_sim_faction_mod_sum_i32(w, faction_id, "FUNGMINERALS");
        energy += smac_sim_faction_mod_sum_i32(w, faction_id, "FUNGENERGY");
        if (w->rules && w->rules->techs) {
            for (size_t tech = 0; tech < 128 && tech < w->rules->tech_count; ++tech) {
                if (!smac_sim_faction_has_tech(w, faction_id, (int16_t)tech)) continue;
                if (w->rules->techs[tech].flags & 0x100u) ++nutrients;
                if (w->rules->techs[tech].flags & 0x080u) ++minerals;
                if (w->rules->techs[tech].flags & 0x040u) ++energy;
            }
        }
    }
    if (faction_id > 0 && (items & (SMAC_ITEM_FUNGUS | SMAC_ITEM_MONOLITH)) &&
        !(items & (SMAC_ITEM_BASE | SMAC_ITEM_BOREHOLE)) &&
        smac_sim_faction_has_project(w, faction_id, "Manifold Harmonics")) {
        int32_t pl = smac_world_faction_social(w, faction_id, SMAC_SOCIO_PLANET);
        if (pl >= 0) ++energy;
        if (pl >= 1) ++nutrients;
        if (pl >= 2) ++minerals;
        if (pl >= 3) ++energy;
    }
    if (t->landmarks && !(items & (SMAC_ITEM_MONOLITH | SMAC_ITEM_BOREHOLE)) &&
        (sea || !(items & SMAC_ITEM_FUNGUS))) {
        if (!sea) {
            if (t->landmarks & SMAC_LM_CRATER) ++minerals;
            if (t->landmarks & SMAC_LM_VOLCANO) {
                ++minerals;
                ++energy;
            }
            if (t->landmarks & SMAC_LM_JUNGLE) ++nutrients;
            if (t->landmarks & (SMAC_LM_URANIUM | SMAC_LM_RIDGE)) ++energy;
        } else {
            if (t->landmarks & SMAC_LM_FRESH) ++nutrients;
            if (t->landmarks & SMAC_LM_GEOTHERMAL) ++energy;
            if (t->landmarks & SMAC_LM_FOSSIL) ++minerals;
        }
    }
    if (faction_id > 0 && sea && t->altitude_level == SMAC_MAP_SEA_LEVEL_MAX &&
        !(items & (SMAC_ITEM_BASE | SMAC_ITEM_MONOLITH | SMAC_ITEM_BOREHOLE)) &&
        smac_sim_faction_is_aquatic(w, faction_id)) ++minerals;
    nutrients += v.nutrients;
    minerals += v.minerals;
    energy += v.energy;
    out->nutrients = nutrients < 0 ? 0 : nutrients > INT32_MAX ? INT32_MAX : (int32_t)nutrients;
    out->minerals = minerals < 0 ? 0 : minerals > INT32_MAX ? INT32_MAX : (int32_t)minerals;
    out->energy = energy < 0 ? 0 : energy > INT32_MAX ? INT32_MAX : (int32_t)energy;
    return 0;
}

int smac_sim_unit_needs_support(const smac_world *w, const smac_sim_unit *u)
{
    return w && u && !(smac_sim_unit_abilities(w, u) & SMAC_ABIL_CLEAN_REACTOR);
}

static void slot_coordinates(const smac_sim_base *b, uint8_t slot, int32_t *x, int32_t *y)
{
    smac_sim_base_radius_offset(slot, x, y);
    *x += b->x;
    *y += b->y;
}

static int tile_claimed(const smac_world *w, size_t base_idx, const smac_sim_tile *tile)
{
    if (tile->owner > 0 && tile->owner != (int8_t)w->bases[base_idx].faction_id)
        return 1;

    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *other = &w->bases[i];
        if (i == base_idx || !other->alive) continue;
        if (tile == smac_world_tile_at_const(w, other->x, other->y)) return 1;
        for (uint8_t slot = 1; slot < SMAC_SIM_BASE_RADIUS_TILES; ++slot) {
            if (!(other->worked_mask & (1u << slot))) continue;
            int32_t x, y;
            slot_coordinates(other, slot, &x, &y);
            if (tile == smac_world_tile_at_const(w, x, y)) return 1;
        }
    }
    return 0;
}

static void apply_sea_facility_yield(int has_aqua, int has_trunk, int has_thermo,
                                     const smac_sim_tile *tile, int64_t *n,
                                     int64_t *m, int64_t *e)
{
    if (tile->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX &&
        !(tile->items & (SMAC_ITEM_BASE | SMAC_ITEM_MONOLITH | SMAC_ITEM_BOREHOLE))) {
        if (has_aqua && (tile->items & SMAC_ITEM_FARM)) ++(*n);
        if (has_trunk && (tile->items & SMAC_ITEM_MINE)) ++(*m);
        if (has_thermo && (tile->items & SMAC_ITEM_SOLAR)) ++(*e);
    }
}

void smac_sim_adjust_workers(smac_world *w, size_t base_idx)
{
    if (!w || base_idx >= w->base_count) return;
    smac_sim_base *b = &w->bases[base_idx];
    if (b->specialist_count > b->pop_size)
        b->specialist_count = b->pop_size;
    uint8_t max_workers = (uint8_t)(b->pop_size - b->specialist_count);
    uint8_t workers = 0;
    int64_t scores[SMAC_SIM_BASE_RADIUS_TILES];
    const smac_sim_tile *tiles[SMAC_SIM_BASE_RADIUS_TILES];
    tiles[0] = smac_world_tile_at_const(w, b->x, b->y);
    b->worked_mask |= 1u;
    int has_aqua = smac_sim_base_has_facility_named(w, b, "Aquafarm");
    int has_trunk = smac_sim_base_has_facility_named(w, b, "Subsea Trunkline");
    int has_thermo = smac_sim_base_has_facility_named(w, b, "Thermocline Transducer");
    for (uint8_t slot = 1; slot < SMAC_SIM_BASE_RADIUS_TILES; ++slot) {
        int32_t x, y;
        slot_coordinates(b, slot, &x, &y);
        tiles[slot] = smac_world_tile_at_const(w, x, y);
        if (b->worked_mask & (1u << slot)) ++workers;
        smac_tile_yield v;
        scores[slot] = 0;
        if (tiles[slot] && smac_world_tile_yield(w, x, y, b->faction_id, &v) == 0) {
            int64_t sn = v.nutrients, sm = v.minerals, se = v.energy;
            apply_sea_facility_yield(has_aqua, has_trunk, has_thermo, tiles[slot], &sn, &sm, &se);
            scores[slot] = 3LL * sn + 2LL * sm + 2LL * se;
        }
    }

    while (workers > max_workers) {
        uint8_t worst = 0;
        for (uint8_t slot = 1; slot < SMAC_SIM_BASE_RADIUS_TILES; ++slot) {
            if ((b->worked_mask & (1u << slot)) &&
                (!worst || scores[slot] < scores[worst]))
                worst = slot;
        }
        b->worked_mask &= ~(1u << worst);
        --workers;
    }

    while (workers < max_workers) {
        uint8_t best = 0;
        for (uint8_t slot = 1; slot < SMAC_SIM_BASE_RADIUS_TILES; ++slot) {
            if ((b->worked_mask & (1u << slot)) || !tiles[slot] ||
                tiles[slot] == tiles[0] || tile_claimed(w, base_idx, tiles[slot]))
                continue;
            uint8_t chosen;
            for (chosen = 0; chosen < SMAC_SIM_BASE_RADIUS_TILES; ++chosen) {
                if ((b->worked_mask & (1u << chosen)) &&
                    tiles[slot] == tiles[chosen]) break;
            }
            if (chosen < SMAC_SIM_BASE_RADIUS_TILES) continue;
            if (!best || scores[slot] > scores[best])
                best = slot;
        }
        if (!best) break;
        b->worked_mask |= 1u << best;
        ++workers;
    }
    if (workers < max_workers) {
        uint8_t def_spec = smac_sim_default_specialist(w, b->faction_id);
        while (workers < max_workers && b->specialist_count < SMAC_SIM_MAX_BASE_SPECS) {
            b->specialist_types[b->specialist_count++] = def_spec;
            --max_workers;
        }
    }
}

void smac_sim_auto_assign_workers(smac_world *w, size_t base_idx)
{
    if (!w || base_idx >= w->base_count) return;
    w->bases[base_idx].worked_mask = 1u;
    w->bases[base_idx].specialist_count = 0;
    smac_sim_adjust_workers(w, base_idx);
}

static int32_t clamp_i32(int64_t v)
{
    if (v < INT32_MIN) return INT32_MIN;
    if (v > INT32_MAX) return INT32_MAX;
    return (int32_t)v;
}

int smac_sim_base_has_facility(const smac_sim_base *b, uint16_t id)
{
    return b && id < 128 &&
           (b->facilities_mask[id / 64] & (UINT64_C(1) << (id % 64))) != 0;
}

static int ascii_lower(unsigned char c)
{
    return c >= 0x41 && c <= 0x5a ? c + 0x20 : c;
}

static int contains_ci(const char *hay, const char *needle)
{
    if (!hay || !needle) return 0;
    if (!*needle) return 1;
    for (; *hay; ++hay) {
        size_t i = 0;
        while (hay[i] && needle[i] &&
               ascii_lower((unsigned char)hay[i]) == ascii_lower((unsigned char)needle[i]))
            ++i;
        if (!needle[i]) return 1;
    }
    return 0;
}

int smac_sim_base_has_facility_named(const smac_world *w, const smac_sim_base *b,
                                     const char *name_substr)
{
    if (!w || !b || !name_substr || !w->rules || !w->rules->facilities) return 0;
    for (uint16_t fid = 0; fid < 128 && fid < w->rules->facility_count; ++fid) {
        if (smac_sim_base_has_facility(b, fid) &&
            contains_ci(w->rules->facilities[fid].name, name_substr))
            return 1;
    }
    return 0;
}

static int ci_equal(const char *a, const char *b, size_t limit)
{
    for (size_t i = 0; i < limit; ++i) {
        if (ascii_lower((unsigned char)a[i]) != ascii_lower((unsigned char)b[i])) return 0;
        if (!a[i]) return 1;
    }
    return 1;
}

const smac_faction *smac_sim_faction_rules(const smac_world *w, uint8_t faction_id)
{
    if (!w || !faction_id || faction_id >= SMAC_SIM_MAX_FACTIONS) return NULL;
    if (w->custom_factions[faction_id]) return w->custom_factions[faction_id];
    if (!w->rules || !w->rules->factions) return NULL;
    const smac_sim_faction *sf = &w->factions[faction_id];
    const smac_faction *match = NULL;
    for (size_t i = 0; i < w->rules->faction_count; ++i) {
        const smac_faction *f = &w->rules->factions[i];
        if (sf->file_stem[0] && ci_equal(f->file_stem, sf->file_stem, sizeof f->file_stem))
            return f;
        if (!sf->file_stem[0] && sf->formal_name[0] &&
            ci_equal(f->formal_name, sf->formal_name, sizeof f->formal_name)) {
            if (match) return NULL;
            match = f;
        }
    }
    return match;
}

const smac_faction *smac_world_faction_rules(const smac_world *w, uint8_t faction_id)
{
    return smac_sim_faction_rules(w, faction_id);
}

int smac_sim_faction_has_mod(const smac_world *w, uint8_t faction_id, const char *kind)
{
    const smac_faction *f = smac_sim_faction_rules(w, faction_id);
    if (!f || !kind) return 0;
    for (size_t i = 0; i < f->mod_count && i < SMAC_RULES_MAX_MODS; ++i) {
        if (smac_txt_ieq(f->mods[i].kind, kind)) return 1;
    }
    return 0;
}

int smac_sim_faction_is_alien(const smac_world *w, uint8_t faction_id)
{
    return smac_sim_faction_has_mod(w, faction_id, "ALIEN");
}

int smac_sim_faction_is_aquatic(const smac_world *w, uint8_t faction_id)
{
    return smac_sim_faction_has_mod(w, faction_id, "AQUATIC");
}

int smac_sim_faction_has_mod_value(const smac_world *w, uint8_t faction_id, const char *kind,
                                   const char *value)
{
    const smac_faction *f = smac_sim_faction_rules(w, faction_id);
    if (!f || !kind || !value) return 0;
    for (size_t i = 0; i < f->mod_count && i < SMAC_RULES_MAX_MODS; ++i) {
        const smac_faction_mod *mod = &f->mods[i];
        if (smac_txt_ieq(mod->kind, kind) && smac_txt_ieq(mod->value, value)) return 1;
    }
    return 0;
}

int32_t smac_sim_faction_mod_i32(const smac_world *w, uint8_t faction_id, const char *kind,
                                 int32_t fallback)
{
    const smac_faction *f = smac_sim_faction_rules(w, faction_id);
    if (!f || !kind) return fallback;
    for (size_t i = 0; i < f->mod_count && i < SMAC_RULES_MAX_MODS; ++i) {
        const smac_faction_mod *mod = &f->mods[i];
        int32_t val;
        if (smac_txt_ieq(mod->kind, kind) && !smac_txt_parse_i32(mod->value, &val)) return val;
    }
    return fallback;
}

int32_t smac_sim_faction_mod_sum_i32(const smac_world *w, uint8_t faction_id, const char *kind)
{
    const smac_faction *f = smac_sim_faction_rules(w, faction_id);
    if (!f || !kind) return 0;
    int64_t sum = 0;
    for (size_t i = 0; i < f->mod_count && i < SMAC_RULES_MAX_MODS; ++i) {
        const smac_faction_mod *mod = &f->mods[i];
        int32_t val;
        if (smac_txt_ieq(mod->kind, kind) && !smac_txt_parse_i32(mod->value, &val)) sum += val;
    }
    return clamp_i32(sum);
}

void smac_sim_base_pop_limits(const smac_world *w, uint8_t faction_id, int32_t *out_limit,
                              int32_t *out_limit_mid)
{
    int64_t limit = smac_sim_rule_i32(w ? w->rules : NULL, 12, 0, 7);
    int64_t limit_mid = smac_sim_rule_i32(w ? w->rules : NULL, 13, 0, 14);
    int64_t pop_mod = smac_sim_faction_mod_sum_i32(w, faction_id, "POPULATION");
    limit -= pop_mod;
    limit_mid -= pop_mod;
    if (limit < 1) limit = 1;
    if (limit_mid < limit) limit_mid = limit;
    if (smac_sim_faction_has_project(w, faction_id, "Ascetic Virtues")) {
        limit += 2;
        limit_mid += 2;
    }
    if (out_limit) *out_limit = clamp_i32(limit);
    if (out_limit_mid) *out_limit_mid = clamp_i32(limit_mid);
}

static const char *const k_stat_names[SMAC_SOCIO_COUNT] = {
    [SMAC_SOCIO_ECONOMY] = "ECONOMY",
    [SMAC_SOCIO_EFFIC] = "EFFIC",
    [SMAC_SOCIO_SUPPORT] = "SUPPORT",
    [SMAC_SOCIO_TALENT] = "TALENT",
    [SMAC_SOCIO_MORALE] = "MORALE",
    [SMAC_SOCIO_POLICE] = "POLICE",
    [SMAC_SOCIO_GROWTH] = "GROWTH",
    [SMAC_SOCIO_PLANET] = "PLANET",
    [SMAC_SOCIO_PROBE] = "PROBE",
    [SMAC_SOCIO_INDUSTRY] = "INDUSTRY",
    [SMAC_SOCIO_RESEARCH] = "RESEARCH"
};

int32_t smac_sim_faction_intrinsic_social(const smac_world *w, uint8_t faction_id,
                                         smac_socio_stat stat)
{
    const smac_faction *f = smac_sim_faction_rules(w, faction_id);
    if (!f) return 0;
    const char *stat_name = k_stat_names[stat];
    size_t stat_size = strlen(stat_name) + 1;
    int32_t rating = 0;
    for (size_t m = 0; m < f->mod_count && m < SMAC_RULES_MAX_MODS; ++m) {
        const smac_faction_mod *mod = &f->mods[m];
        if (!ci_equal(mod->kind, "SOCIAL", sizeof "SOCIAL")) continue;
        char sign = mod->value[0];
        if (sign != '+' && sign != '-') continue;
        int32_t count = 1;
        while (count < 5 && mod->value[count] == sign) ++count;
        if (stat_size <= sizeof mod->value - (size_t)count &&
            ci_equal(mod->value + count, stat_name, stat_size))
            rating += sign == '+' ? count : -count;
    }
    return rating;
}

int32_t smac_sim_faction_social_rating(const smac_world *w, uint8_t faction_id, const char *stat_name)
{
    if (!stat_name) return 0;
    for (smac_socio_stat stat = SMAC_SOCIO_ECONOMY; stat < SMAC_SOCIO_COUNT; ++stat) {
        const char *name = k_stat_names[stat];
        if (ci_equal(stat_name, name, strlen(name) + 1))
            return smac_world_faction_social(w, faction_id, stat);
    }
    return 0;
}

int32_t smac_sim_base_free_support(const smac_world *w, uint8_t faction_id)
{
    int32_t free_units = 2 + smac_sim_faction_social_rating(w, faction_id, "SUPPORT");
    if (free_units < 0) return 0;
    if (free_units > 4) return 4;
    return free_units;
}

void smac_sim_recalc_base(smac_world *w, size_t base_idx)
{
    if (!w || base_idx >= w->base_count) return;
    smac_sim_base *b = &w->bases[base_idx];
    const smac_sim_faction *f = b->faction_id < SMAC_SIM_MAX_FACTIONS
                                ? &w->factions[b->faction_id] : NULL;
    int64_t commerce = smac_sim_base_commerce(w, base_idx);
    int64_t total_n = 0, total_m = 0, total_e = 0;
    int32_t eco_tiles = 0;
    size_t facility_count = w->rules ? w->rules->facility_count : 0;
    int has_tree_farm = (12 < facility_count && smac_sim_base_has_facility(b, 12)) ||
                        smac_sim_base_has_facility_named(w, b, "Tree Farm");
    int has_hybrid_forest = (13 < facility_count && smac_sim_base_has_facility(b, 13)) ||
                            smac_sim_base_has_facility_named(w, b, "Hybrid Forest");
    const smac_sim_tile *seen[SMAC_SIM_BASE_RADIUS_TILES];
    size_t seen_count = 0;
    int has_aqua = smac_sim_base_has_facility_named(w, b, "Aquafarm");
    int has_trunk = smac_sim_base_has_facility_named(w, b, "Subsea Trunkline");
    int has_thermo = smac_sim_base_has_facility_named(w, b, "Thermocline Transducer");
    for (uint8_t slot = 0; slot < SMAC_SIM_BASE_RADIUS_TILES; ++slot) {
        if (!(b->worked_mask & (1u << slot))) continue;
        int32_t x, y;
        slot_coordinates(b, slot, &x, &y);
        const smac_sim_tile *tile = smac_world_tile_at_const(w, x, y);
        if (!tile) continue;
        size_t i = 0;
        while (i < seen_count && seen[i] != tile) ++i;
        if (i < seen_count) continue;
        seen[seen_count++] = tile;
        if (tile->items & (SMAC_ITEM_MINE | SMAC_ITEM_BOREHOLE |
                           SMAC_ITEM_CONDENSER | SMAC_ITEM_ENRICHER))
            ++eco_tiles;
        smac_tile_yield v;
        if (smac_world_tile_yield(w, x, y, b->faction_id, &v) != 0) continue;
        total_n += v.nutrients;
        total_m += v.minerals;
        total_e += v.energy;
        if (tile->altitude_level > SMAC_MAP_SEA_LEVEL_MAX && (tile->items & SMAC_ITEM_FOREST) &&
            !(tile->items & (SMAC_ITEM_BASE | SMAC_ITEM_MONOLITH | SMAC_ITEM_BOREHOLE))) {
            if (has_tree_farm) ++total_n;
            if (has_hybrid_forest) { ++total_n; ++total_e; }
        }
        apply_sea_facility_yield(has_aqua, has_trunk, has_thermo, tile, &total_n, &total_m, &total_e);
    }
    if (smac_sim_base_has_facility_named(w, b, "Merchant Exchange"))
        total_e += (int64_t)seen_count;

    if (2 < facility_count && smac_sim_base_has_facility(b, 2)) {
        smac_tile_yield v = resource(w->rules, 4, (smac_tile_yield){1, 1, 1});
        total_n += v.nutrients;
        total_m += v.minerals;
        total_e += v.energy;
    }
    if (smac_sim_faction_has_project(w, b->faction_id, "Bulk Matter Transmitter"))
        total_m += 2;
    if (f && (f->sat_hydro || f->sat_nessus || f->sat_power)) {
        /* SMAC/SMAX rule: without Aerospace Complex or Space Elevator, halve faction
         * satellite counts (rounded up) before capping at base population size. */
        int32_t sat_cap = b->pop_size;
        int has_aero = smac_sim_base_has_facility_named(w, b, "Aerospace Complex") ||
                       smac_sim_faction_has_project(w, b->faction_id, "Space Elevator");
        int32_t n = has_aero ? f->sat_hydro : (f->sat_hydro + 1) / 2;
        int32_t m = has_aero ? f->sat_nessus : (f->sat_nessus + 1) / 2;
        int32_t e = has_aero ? f->sat_power : (f->sat_power + 1) / 2;
        total_n += n < sat_cap ? n : sat_cap;
        total_m += m < sat_cap ? m : sat_cap;
        total_e += e < sat_cap ? e : sat_cap;
    }

    if (smac_sim_faction_is_alien(w, b->faction_id) && w->rules && w->rules->facilities) {
        int64_t fac_n = 0, proj_n = 0;
        for (uint16_t fid = 0; fid < 128 && fid < facility_count; ++fid) {
            if (!smac_sim_base_has_facility(b, fid)) continue;
            if (w->rules->facilities[fid].is_project) ++proj_n;
            else ++fac_n;
        }
        total_e += (fac_n + 1) / 2 + (proj_n / 2) * 5;
    }

    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (!u->alive || u->home_base_id != (int16_t)base_idx || u->faction_id != b->faction_id ||
            !smac_sim_is_convoy_order(u->order)) continue;
        int32_t amt = 0;
        if (!smac_sim_convoy_tile_legal(w, u, u->order, &amt)) continue;
        if (u->order == SMAC_ORDER_CONVOY_NUTRIENTS) total_n += amt;
        else if (u->order == SMAC_ORDER_CONVOY_MINERALS) total_m += amt;
        else total_e += amt;
    }

    int64_t raw_e = total_e;
    int is_hq = facility_count > 0 && smac_sim_base_has_facility(b, 0);
    int32_t faction_econ = smac_world_faction_social(w, b->faction_id, SMAC_SOCIO_ECONOMY);
    int32_t ae = 50, ap = 0, al = 50;
    int32_t diff = 2;
    if (f) {
        if (f->alloc_econ + f->alloc_psych + f->alloc_labs == 100) {
            ae = f->alloc_econ;
            ap = f->alloc_psych;
            al = f->alloc_labs;
        }
        if (f->difficulty < SMAC_RULES_DIFF_LEVELS) diff = f->difficulty;
    }
    int32_t el_sum = ae + al;
    int64_t spec_econ = 0, spec_psych = 0, spec_labs = 0;
    for (size_t s = 0; s < b->specialist_count && s < SMAC_SIM_MAX_BASE_SPECS; ++s) {
        uint8_t type = b->specialist_types[s];
        if (w->rules && w->rules->citizens && type < w->rules->citizen_count) {
            const smac_citizen *c = &w->rules->citizens[type];
            spec_econ += c->econ;
            spec_psych += c->psych;
            spec_labs += c->labs;
        } else {
            spec_psych += 2;
        }
    }

    int64_t bio_labs = 0;
    int64_t min_pct = 100, econ_pct = 100, labs_pct = 100, psych_pct = 100;
    int has_converter = smac_sim_base_has_facility_named(w, b, "Quantum Converter");
    int converter_effect = has_converter ||
                           smac_sim_faction_has_project(w, b->faction_id, "Singularity Inductor");
    if (converter_effect) min_pct += 50;
    for (uint16_t slot = 0; slot <= 32 && slot < facility_count; ++slot) {
        if (!smac_sim_base_has_facility(b, slot)) continue;
        if (slot >= 18 && slot <= 21 &&
            !(has_converter && contains_ci(w->rules->facilities[slot].name, "Quantum Converter")))
            min_pct += 50;
        if (slot == 6 || (slot >= 12 && slot <= 15)) econ_pct += 50;
        if (slot == 7 || (slot >= 14 && slot <= 17)) labs_pct += 50;
        if (slot == 10 || slot == 12 || slot == 13) psych_pct += 50;
        if (slot == 16 || slot == 17) psych_pct += 25;
        if (slot == 8) bio_labs = 2;
        if (slot == 22) labs_pct -= 50;
    }
    int has_holo = (10 < facility_count && smac_sim_base_has_facility(b, 10)) ||
                   smac_sim_base_has_facility_named(w, b, "Hologram Theatre");
    int virtual_holo = !has_holo &&
                       smac_sim_base_has_facility_named(w, b, "Network Node") &&
                       smac_sim_faction_has_project(w, b->faction_id, "Virtual World");
    if (virtual_holo) psych_pct += 50;
    if (smac_sim_base_has_facility_named(w, b, "Space Elevator")) econ_pct += 100;
    if (!((6 < facility_count && smac_sim_base_has_facility(b, 6)) ||
          smac_sim_base_has_facility_named(w, b, "Energy Bank")) &&
        smac_sim_faction_has_project(w, b->faction_id, "Planetary Energy Grid"))
        econ_pct += 50;
    if (smac_sim_base_has_facility_named(w, b, "Supercollider")) labs_pct += 100;
    if (smac_sim_base_has_facility_named(w, b, "Theory of Everything")) labs_pct += 100;
    if (labs_pct < 0) labs_pct = 0;
    total_m = total_m * min_pct / 100;

    int32_t workers_pop = b->pop_size > b->specialist_count ? b->pop_size - b->specialist_count : 0;
    int32_t free_cit = 6 - diff;
    int64_t base_drones = workers_pop > free_cit ? workers_pop - free_cit : 0;
    int64_t base_talents = 0;
    int32_t drone_per = smac_sim_faction_mod_i32(w, b->faction_id, "DRONE", 0);
    if (drone_per > 0) base_drones += (int32_t)b->pop_size / drone_per;
    int32_t talent_per = smac_sim_faction_mod_i32(w, b->faction_id, "TALENT", 0);
    if (talent_per > 0) base_talents += ((int64_t)b->pop_size + talent_per - 1) / talent_per;
    int32_t nodrone = smac_sim_faction_mod_sum_i32(w, b->faction_id, "NODRONE");
    if (nodrone > 0) base_drones -= nodrone;
    if (21 < facility_count && smac_sim_base_has_facility(b, 21))
        base_drones += smac_sim_rule_i32(w->rules, 11, 0, 1);
    if (16 < facility_count && smac_sim_base_has_facility(b, 16)) --base_drones;
    if (17 < facility_count && smac_sim_base_has_facility(b, 17)) --base_drones;
    int32_t talent_r = smac_world_faction_social(w, b->faction_id, SMAC_SOCIO_TALENT);
    if (talent_r > 0) base_talents += talent_r;
    else if (talent_r < 0) base_drones -= talent_r;
    if (11 < facility_count && smac_sim_base_has_facility(b, 11)) base_talents += 2;
    if (5 < facility_count && smac_sim_base_has_facility(b, 5)) base_drones -= 2;
    if (has_holo || virtual_holo) base_drones -= 2;
    if (smac_sim_faction_has_project(w, b->faction_id, "Human Genome Project")) ++base_talents;
    if (smac_sim_faction_has_project(w, b->faction_id, "Clinical Immortality")) ++base_talents;
    if (b->pop_size <= 3 &&
        smac_sim_faction_has_project(w, b->faction_id, "Planetary Transit System"))
        --base_drones;
    if (f && smac_sim_faction_has_project(w, b->faction_id, "Longevity Vaccine")) {
        if (f->socio[1] == 2) base_drones -= 2;
        else if (f->socio[1] == 0 || f->socio[1] == 3) --base_drones;
        else if (f->socio[1] == 1) econ_pct += 50;
    }

    int32_t police = smac_world_faction_social(w, b->faction_id, SMAC_SOCIO_POLICE) +
                     (smac_sim_base_has_facility_named(w, b, "Brood Pit") ? 2 : 0);
    int32_t police_cap = police <= -2 ? 0 : police <= 0 ? 1 : police == 1 ? 2 : 3;
    int32_t normal_police = 0, nonlethal_police = 0;
    if (smac_sim_faction_has_project(w, b->faction_id, "Self-Aware Colony")) {
        ++police_cap;
        ++normal_police;
    }
    int32_t supported = 0;
    int worm_police = smac_sim_faction_has_mod(w, b->faction_id, "WORMPOLICE");
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (!u->alive) continue;
        if (u->home_base_id == (int16_t)base_idx && smac_sim_unit_needs_support(w, u))
            ++supported;
        if (u->transport_id || u->faction_id != b->faction_id ||
            u->x != b->x || u->y != b->y || u->proto_id >= w->proto_count) continue;
        const smac_sim_proto *p = &w->protos[u->proto_id];
        if (p->triad == 0 && (p->offense > 0 || p->is_psi_weapon)) {
            if ((smac_sim_unit_abilities(w, u) & SMAC_ABIL_NON_LETHAL) != 0 ||
                (p->is_psi_weapon && worm_police)) ++nonlethal_police;
            else ++normal_police;
        }
    }
    int32_t use_nl = nonlethal_police < police_cap ? nonlethal_police : police_cap;
    int32_t rem = police_cap - use_nl;
    int32_t use_norm = normal_police < rem ? normal_police : rem;
    int32_t police_power = use_nl * 2 + use_norm;
    base_drones -= police_power * (police >= 3 ? 2 : 1);
    if (base_drones < 0) base_drones = 0;

    int mood_override = 22 < facility_count && smac_sim_base_has_facility(b, 22);
    int64_t ineff = 0, econ = 0, labs = 0, psych = 0;
    int64_t drones = 0, talents = 0;
    uint8_t flags = 0;
    int no_riots = smac_sim_faction_has_project(w, b->faction_id, "Telepathic Matrix");
    int64_t fac_labs = smac_sim_faction_mod_sum_i32(w, b->faction_id, "RESEARCH");
    int64_t backbone_labs = 0;
    if (smac_sim_base_has_facility_named(w, b, "Network Backbone")) {
        for (size_t i = 0; i < w->base_count; ++i) {
            const smac_sim_base *other = &w->bases[i];
            if (other->alive &&
                smac_sim_base_has_facility_named(w, other, "Network Node"))
                ++backbone_labs;
        }
    }
    for (int pass = 0; pass < 2; ++pass) {
        int32_t econ_rating = faction_econ + pass;
        total_e = raw_e;
        drones = base_drones;
        talents = base_talents;
        if (econ_rating <= -3)
            total_e = total_e > 2 ? total_e - 2 : 0;
        else if (econ_rating == -2 || (econ_rating == -1 && is_hq))
            total_e = total_e > 1 ? total_e - 1 : 0;
        else if (econ_rating == 1)
            ++total_e;
        else if (econ_rating >= 2) {
            total_e += (int64_t)seen_count;
            if (econ_rating == 4) total_e += 2;
            else if (econ_rating >= 5) total_e += 4;
        }

        ineff = 0;
        if (smac_sim_rules_has_hq(w->rules) && total_e > 0) {
            const smac_sim_base *hq = NULL;
            for (size_t i = 0; i < w->base_count; ++i) {
                const smac_sim_base *cand = &w->bases[i];
                if (cand->alive && cand->faction_id == b->faction_id &&
                    smac_sim_base_has_facility(cand, 0)) {
                    hq = cand;
                    break;
                }
            }
            if (hq != b) {
                int64_t eff_local = smac_world_faction_social(w, b->faction_id, SMAC_SOCIO_EFFIC);
                if (1 < facility_count && smac_sim_base_has_facility(b, 1)) eff_local += 2;
                if (eff_local < -4) eff_local = -4;
                if (eff_local > 4) eff_local = 4;
                if (eff_local < 4) {
                    int32_t dist = hq ? smac_sim_distance(w, b->x, b->y, hq->x, hq->y) : 16;
                    int64_t div = 64 - (4 - eff_local) * 8;
                    if (div <= 0) {
                        ineff = total_e;
                    } else {
                        ineff = total_e * dist / div;
                        if (ineff < 0) ineff = 0;
                        if (ineff > total_e) ineff = total_e;
                    }
                }
            }
        }
        int64_t usable_e = total_e - ineff + commerce;
        psych = (usable_e * ap + 50) / 100;
        int64_t rem = usable_e - psych;
        labs = el_sum > 0 ? (rem * al + el_sum / 2) / el_sum : 0;
        econ = rem - labs;

        econ += spec_econ;
        psych += spec_psych;
        labs += spec_labs + bio_labs + fac_labs + backbone_labs;
        if (labs < 0) labs = 0;
        econ = econ * econ_pct / 100;
        labs = labs * labs_pct / 100;
        psych = psych * psych_pct / 100;

        int64_t psych_pts = psych / 2;
        if (psych_pts > 0) {
            int64_t suppressed = psych_pts < drones ? psych_pts : drones;
            drones -= suppressed;
            talents += psych_pts - suppressed;
        }
        if (mood_override) {
            drones = 0;
            talents = 0;
        }
        if (b->nerve_staple_turns > 0) drones = 0;
        if (drones > workers_pop) drones = workers_pop;
        if (talents > workers_pop - drones) talents = workers_pop - drones;
        flags = b->state_flags & (SMAC_BASE_FLAG_HURRIED | SMAC_BASE_FLAG_OBJECTIVE |
                                  SMAC_BASE_FLAG_SOLD_FAC | SMAC_BASE_FLAG_NODE_LINKED |
                                  SMAC_BASE_FLAG_GATED);
        if (!no_riots && !b->nerve_staple_turns && (drones > talents || b->probe_riot_turns > 0))
            flags |= SMAC_BASE_FLAG_RIOT;
        if (!mood_override && !b->nerve_staple_turns && !drones && b->pop_size >= 3 && talents >= (b->pop_size + 1) / 2)
            flags |= SMAC_BASE_FLAG_GOLDEN_AGE;
        if (pass == 0 && !(flags & SMAC_BASE_FLAG_GOLDEN_AGE)) break;
    }

    int32_t clean_min = 16;
    if (12 < facility_count && smac_sim_base_has_facility(b, 12)) clean_min += 8;
    if (13 < facility_count && smac_sim_base_has_facility(b, 13)) clean_min += 8;
    if (30 < facility_count && smac_sim_base_has_facility(b, 30)) clean_min += 8;
    if (31 < facility_count && smac_sim_base_has_facility(b, 31)) clean_min += 8;
    if (converter_effect) clean_min += 8;
    int32_t planet_r = smac_world_faction_social(w, b->faction_id, SMAC_SOCIO_PLANET);
    int32_t eff_eco_tiles = has_tree_farm && has_hybrid_forest ? 0 :
                            (has_tree_farm || has_hybrid_forest ? eco_tiles / 2 : eco_tiles);
    int64_t raw_eco = eff_eco_tiles + (total_m > clean_min ? total_m - clean_min : 0) -
                      (int64_t)planet_r * 2;
    if (raw_eco > 0) {
        if (w->native_life_bias < 0) raw_eco = (raw_eco + 1) / 2;
        else if (w->native_life_bias > 0) raw_eco = raw_eco * 3 / 2;
        if (smac_world_is_perihelion(w)) raw_eco *= 2;
    }

    int32_t nutrient_intake = smac_sim_rule_i32(w->rules, 1, 0, 2);
    int32_t free_support = smac_sim_base_free_support(w, b->faction_id);
    int32_t support_cost = supported > free_support ? supported - free_support : 0;
    int64_t net_n = total_n - (int64_t)b->pop_size * (int64_t)nutrient_intake;
    int64_t net_m = total_m - (int64_t)support_cost;
    b->nutrients_net = clamp_i32(net_n);
    b->minerals_net = clamp_i32(net_m);
    b->energy_net = clamp_i32(total_e + commerce);
    b->economy_out = clamp_i32(econ);
    b->labs_out = clamp_i32(labs);
    b->psych_out = clamp_i32(psych);
    b->drones = (uint8_t)drones;
    b->talents = (uint8_t)talents;
    b->state_flags = flags;
    b->energy_ineff = clamp_i32(ineff);
    b->eco_damage = raw_eco > 0 ? clamp_i32(raw_eco) : 0;
}

void smac_sim_recalc_bases_near_tile(smac_world *w, int32_t x, int32_t y)
{
    if (!w) return;
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        if (b->alive && smac_sim_distance(w, b->x, b->y, x, y) <= 4)
            smac_sim_recalc_base(w, i);
    }
}

static void mix_text(struct smac_replay *h, const char *s, size_t capacity)
{
    size_t n = 0;
    while (n < capacity && s[n]) ++n;
    smac_replay_mix_u64(h, 's', n);
    smac_replay_mix_mem(h, s, n);
}

uint64_t smac_world_hash(const smac_world *w)
{
    if (!w) return 0;
    struct smac_replay h;
    smac_replay_init(&h);
#define MIX(v) smac_replay_mix_u32(&h, 'i', (uint32_t)(v))
#define WIDE(v) smac_replay_mix_u64(&h, 'l', (uint64_t)(v))
#define TEXT(v) mix_text(&h, (v), sizeof(v))
    MIX(w->ruleset_is_expansion); WIDE(w->rules_fingerprint); MIX(w->turn);
    MIX(w->year); MIX(w->active_faction); MIX(w->active_seat_player);
    smac_replay_mix_rng(&h, &w->rng);
    MIX(w->axis_x); MIX(w->axis_y); MIX(w->landmark_count);
    for (size_t i = 0; i < w->landmark_count; ++i) {
        const smac_map_landmark *l = &w->landmarks[i];
        MIX(l->x); MIX(l->y); TEXT(l->name);
    }
    WIDE(w->tile_count);
    for (size_t i = 0; i < w->tile_count; ++i) {
        const smac_sim_tile *t = &w->tiles[i];
        MIX(t->altitude_level); MIX(t->contour); MIX(t->region); MIX(t->rockiness);
        MIX(t->rainfall_raw); MIX(t->visibility_mask); MIX(t->owner); MIX(t->landmarks); MIX(t->items);
    }
    for (size_t i = 0; i < SMAC_SIM_MAX_FACTIONS; ++i) {
        const smac_sim_faction *f = &w->factions[i];
        MIX(f->active); MIX(f->is_human); MIX(f->hotseat_seat);
        TEXT(f->file_stem); TEXT(f->formal_name); TEXT(f->leader_name);
        MIX(f->energy_credits); MIX(f->research_accum); MIX(f->bases_founded);
        MIX(f->tech_count); WIDE(f->tech_mask[0]); WIDE(f->tech_mask[1]); MIX(f->research_target);
        for (size_t j = 0; j < SMAC_RULES_SOCIO_CATEGORIES; ++j) MIX(f->socio[j]);
        MIX(f->alloc_econ); MIX(f->alloc_psych); MIX(f->alloc_labs); MIX(f->difficulty);
        MIX(f->tried_chassis_mask); WIDE(f->tried_weapon_mask); MIX(f->tried_armor_mask);
        for (size_t j = 0; j < SMAC_SIM_MAX_FACTIONS; ++j) {
            MIX(f->diplo_flags[j]); MIX(f->truce_turns[j]); MIX(f->loan_turns[j]);
            MIX(f->loan_payment[j]); MIX(f->attitude[j]);
        }
        MIX(f->integrity); MIX(f->minor_atrocities); MIX(f->major_atrocities);
        MIX(f->sanctions_turns); MIX(f->council_expelled);
        MIX(f->transcendent_thoughts); MIX(f->eliminated); MIX(f->captured_by);
        uint32_t satellites = (uint32_t)f->sat_hydro | ((uint32_t)f->sat_nessus << 8) |
                              ((uint32_t)f->sat_power << 16) | ((uint32_t)f->sat_defense << 24);
        if (satellites) { uint8_t tag = 0x51u; MIX(tag); MIX(satellites); }
    }
    WIDE(w->proto_count);
    for (size_t i = 0; i < w->proto_count; ++i) {
        const smac_sim_proto *p = &w->protos[i];
        if (!p->active) continue;
        WIDE(i); MIX(p->active); MIX(p->chassis_id); MIX(p->weapon_id); MIX(p->armor_id);
        MIX(p->reactor_id); MIX(p->triad); MIX(p->speed); MIX(p->carry_capacity); MIX(p->cost);
        MIX(p->plan); MIX(p->is_psi_weapon); MIX(p->is_psi_armor); MIX(p->offense);
        MIX(p->defense); MIX(p->preq_tech); MIX(p->ability_flags); TEXT(p->name);
        MIX(p->flags); MIX(p->obsolete_mask);
    }
    WIDE(w->unit_count);
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        MIX(u->id); MIX(u->alive); MIX(u->faction_id); MIX(u->morale); MIX(u->order);
        MIX(u->state_flags); MIX(u->terraform_turns);
        MIX(u->proto_id); MIX(u->x); MIX(u->y); MIX(u->hp); MIX(u->max_hp);
        MIX(u->moves_thirds); MIX(u->max_moves_thirds); MIX(u->home_base_id);
        MIX(u->transport_id); MIX(u->air_turns_out);
    }
    WIDE(w->base_count);
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        MIX(b->id); MIX(b->alive); MIX(b->faction_id); MIX(b->pop_size); MIX(b->prod_is_facility);
        MIX(b->prod_id); MIX(b->x); MIX(b->y); MIX(b->nutrients_stored); MIX(b->minerals_stored);
        MIX(b->worked_mask);
        WIDE(b->facilities_mask[0]); WIDE(b->facilities_mask[1]);
        MIX(b->nutrients_net);
        MIX(b->minerals_net); MIX(b->energy_net); MIX(b->economy_out); MIX(b->labs_out);
        MIX(b->psych_out); TEXT(b->name);
        MIX(b->specialist_count);
        for (size_t j = 0; j < SMAC_SIM_MAX_BASE_SPECS; ++j) MIX(b->specialist_types[j]);
        /* Keep the pre-v12 hash encoding for objective bases. */
        uint8_t flags = b->state_flags & (uint8_t)~(SMAC_BASE_FLAG_OBJECTIVE |
                                                    SMAC_BASE_FLAG_SOLD_FAC |
                                                    SMAC_BASE_FLAG_NODE_LINKED |
                                                    SMAC_BASE_FLAG_GATED);
        if (b->state_flags & SMAC_BASE_FLAG_OBJECTIVE) flags |= SMAC_BASE_FLAG_OBJECTIVE_LEGACY;
        MIX(b->drones); MIX(b->talents); MIX(flags);
        MIX(b->energy_ineff); MIX(b->eco_damage);
        MIX(b->probe_riot_turns);
        if (b->nerve_staple_turns) { uint8_t tag = 0x52u; MIX(tag); MIX(b->nerve_staple_turns); }
        if (b->state_flags & SMAC_BASE_FLAG_SOLD_FAC) { uint8_t tag = 0x53u; MIX(tag); }
        if (b->state_flags & SMAC_BASE_FLAG_NODE_LINKED) { uint8_t tag = 0x54u; MIX(tag); }
        if (b->state_flags & SMAC_BASE_FLAG_GATED) { uint8_t tag = 0x55u; MIX(tag); }
    }
    MIX(w->next_unit_id); MIX(w->next_base_id);
    MIX(w->next_offer_id);
    for (size_t i = 0; i < SMAC_SIM_MAX_OFFERS; ++i) {
        const smac_diplo_offer *o = &w->offers[i];
        MIX(o->id); MIX(o->active); MIX(o->kind); MIX(o->from_faction); MIX(o->to_faction);
        MIX(o->give_maps); MIX(o->want_maps); MIX(o->give_commlink); MIX(o->want_commlink);
        MIX(o->give_tech); MIX(o->want_tech); MIX(o->give_energy); MIX(o->want_energy);
        MIX(o->give_loan_payment); MIX(o->give_loan_turns);
        MIX(o->give_base_id); MIX(o->want_base_id); MIX(o->created_turn);
    }
    const smac_council_state *c = &w->council;
    MIX(c->governor_faction); MIX(c->global_trade_pact); MIX(c->charter_repealed);
    MIX(c->core_salvaged); MIX(c->solar_shade_level); MIX(c->polar_caps_melted);
    MIX(c->last_council_turn); MIX(c->session_active); MIX(c->caller_faction);
    MIX(c->proposal_idx); MIX(c->candidate_a); MIX(c->candidate_b);
    MIX(c->eligible_mask); MIX(c->voted_mask);
    for (size_t i = 0; i < SMAC_SIM_MAX_FACTIONS; ++i) MIX(c->votes[i]);
    MIX(c->last_passed); MIX(c->last_proposal_idx);
    MIX(w->victory_type); MIX(w->victory_faction);
    MIX(w->game_rules); MIX(w->victory_turn); MIX(w->victory_winners_mask);
    MIX(w->game_continued); MIX(w->corner_market_faction);
    MIX(w->corner_market_turn); MIX(w->council_defied_mask);
    MIX(w->council_supreme_leader);
    MIX(w->sunspot_turns); MIX(w->native_life_bias);
    uint8_t custom_mask = 0;
    for (size_t i = 1; i < SMAC_SIM_MAX_FACTIONS; ++i)
        if (w->custom_factions[i])
            custom_mask |= (uint8_t)(1u << i);
    if (custom_mask) {
        MIX(custom_mask);
        for (size_t i = 1; i < SMAC_SIM_MAX_FACTIONS; ++i) {
            const smac_faction *cf = w->custom_factions[i];
            if (!cf) continue;

            MIX(i);
            TEXT(cf->file_stem); TEXT(cf->section_key);
            TEXT(cf->formal_name); TEXT(cf->noun); TEXT(cf->plural_name);
            TEXT(cf->gender); MIX(cf->is_plural);
            TEXT(cf->leader_name); TEXT(cf->leader_gender);
            for (size_t k = 0; k < 5; ++k) MIX(cf->ai[k]);
            WIDE(cf->mod_count);
            for (size_t k = 0; k < cf->mod_count && k < SMAC_RULES_MAX_MODS; ++k) {
                TEXT(cf->mods[k].kind); TEXT(cf->mods[k].value);
            }
            TEXT(cf->favored.category); TEXT(cf->favored.model); TEXT(cf->favored.emphasis);
            TEXT(cf->aversion.category); TEXT(cf->aversion.model); TEXT(cf->aversion.emphasis);
            WIDE(cf->base_name_count);
            for (size_t k = 0; k < cf->base_name_count; ++k)
                mix_text(&h, cf->base_names[k], sizeof cf->base_names[k]);
            WIDE(cf->water_base_name_count);
            for (size_t k = 0; k < cf->water_base_name_count; ++k)
                mix_text(&h, cf->water_base_names[k], sizeof cf->water_base_names[k]);
        }
    }
    if (w->scenario.active) {
        MIX(w->scenario.active); MIX(w->scenario.flags);
        MIX(w->scenario.start_year); MIX(w->scenario.end_year);
        MIX(w->scenario.objective_victory_count); MIX(w->scenario.objective_instant_count);
        MIX(w->scenario.param_a); MIX(w->scenario.param_b);
    }
    if (w->smart_ai || w->bugfix_rules) {
        MIX(w->smart_ai);
        MIX(w->bugfix_rules);
    }
#undef TEXT
#undef WIDE
#undef MIX
    return smac_replay_digest(&h);
}
