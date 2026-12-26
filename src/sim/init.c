/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "sim/internal.h"
#include "fmt/txt.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int ascii_lower(unsigned char c)
{
    return c >= 0x41 && c <= 0x5a ? c + 0x20 : c;
}

static int ci_eq_n(const char *a, size_t a_cap, const char *b, size_t b_cap)
{
    for (size_t i = 0; ; ++i) {
        int ac = i < a_cap ? ascii_lower((unsigned char)a[i]) : 0;
        int bc = i < b_cap ? ascii_lower((unsigned char)b[i]) : 0;
        if (ac != bc) return 0;
        if (!ac) return 1;
    }
}

static uint8_t clamp_u8(int32_t value)
{
    return value < 0 ? 0 : value > UINT8_MAX ? UINT8_MAX : (uint8_t)value;
}

static void resolve_stats(smac_sim_proto *p, const smac_rules *r)
{
    if (p->chassis_id < r->chassis_count) {
        int32_t triad = r->chassis[p->chassis_id].triad;
        p->triad = triad < 0 || triad > 2 ? 0 : (uint8_t)triad;
        p->speed = clamp_u8(r->chassis[p->chassis_id].speed);
    }
    if (p->weapon_id < r->weapon_count) {
        int32_t offense = r->weapons[p->weapon_id].offense;
        p->is_psi_weapon = offense < 0;
        p->offense = offense < 0 ? 0 : offense > INT16_MAX ? INT16_MAX : (int16_t)offense;
    }
    if (p->armor_id < r->defense_count) {
        int32_t defense = r->defenses[p->armor_id].defense;
        p->is_psi_armor = defense < 0;
        p->defense = defense < 0 ? 0 : defense > INT16_MAX ? INT16_MAX : (int16_t)defense;
    }
}

static int alloc_protos(smac_world *w)
{
    w->protos = calloc(SMAC_SIM_MAX_PROTOS, sizeof(*w->protos));
    if (!w->protos) return -1;
    w->proto_count = SMAC_SIM_MAX_PROTOS;
    return 0;
}

int smac_sim_populate_protos_from_rules(smac_world *w, const smac_rules *r)
{
    if (alloc_protos(w)) return -1;
    uint8_t icon6_tier = 0;
    for (size_t i = 0; i < r->unit_count && i < w->proto_count; ++i) {
        const smac_unit_proto *u = &r->units[i];
        smac_sim_proto *p = &w->protos[i];
        p->active = u->name[0] != '\0';
        if (!p->active) continue;
        size_t j;
        for (j = 0; j < r->chassis_count && j <= UINT8_MAX; ++j)
            if (ci_eq_n(u->chassis_name, sizeof(u->chassis_name),
                        r->chassis[j].name, sizeof(r->chassis[j].name))) break;
        if (r->chassis_count && (j == r->chassis_count || j > UINT8_MAX)) return -1;
        p->chassis_id = (uint8_t)j;
        for (j = 0; j < r->weapon_count && j <= UINT8_MAX; ++j)
            if (ci_eq_n(u->weapon_name, sizeof(u->weapon_name),
                        r->weapons[j].name, sizeof(r->weapons[j].name)) ||
                ci_eq_n(u->weapon_name, sizeof(u->weapon_name),
                        r->weapons[j].short_name, sizeof(r->weapons[j].short_name))) break;
        if (r->weapon_count && (j == r->weapon_count || j > UINT8_MAX)) return -1;
        p->weapon_id = (uint8_t)j;
        for (j = 0; j < r->defense_count && j <= UINT8_MAX; ++j)
            if (ci_eq_n(u->defense_name, sizeof(u->defense_name),
                        r->defenses[j].name, sizeof(r->defenses[j].name)) ||
                ci_eq_n(u->defense_name, sizeof(u->defense_name),
                        r->defenses[j].short_name, sizeof(r->defenses[j].short_name))) break;
        if (r->defense_count && (j == r->defense_count || j > UINT8_MAX)) return -1;
        p->armor_id = (uint8_t)j;
        resolve_stats(p, r);
        if (u->icon == 6) {
            p->reactor_id = r->reactor_count
                ? (uint8_t)(icon6_tier < r->reactor_count ? icon6_tier : r->reactor_count - 1)
                : 0;
            ++icon6_tier;
        } else if (u->icon == 1) {
            p->speed = 0;
        }
        p->ability_flags = u->ability_bits;
        int64_t cost = smac_sim_calc_proto_cost(r, p->chassis_id, p->weapon_id,
                                               p->armor_id, p->reactor_id, p->ability_flags);
        if (cost < 1) cost = u->cost;
        if (cost <= 0) {
            int64_t wc = p->weapon_id < r->weapon_count ? r->weapons[p->weapon_id].cost : 1;
            int64_t ac = p->armor_id < r->defense_count ? r->defenses[p->armor_id].cost : 1;
            int64_t cc = p->chassis_id < r->chassis_count ? r->chassis[p->chassis_id].cost : 1;
            int64_t ceff = (p->triad > 0 && cc >= 2) ? (cc / 2) : cc;
            if (wc < 1) wc = 1;
            if (ac < 1) ac = 1;
            if (ceff < 1) ceff = 1;
            cost = ((wc + 2 * ac) * ceff + 2) / 4;
            if (cost < 1) cost = 1;
        }
        snprintf(p->name, sizeof(p->name), "%.32s", u->name);
        p->carry_capacity = smac_sim_calc_proto_carry(r, p->chassis_id, p->weapon_id,
                                                     p->reactor_id, p->ability_flags);
        if (!p->carry_capacity && u->carry > 0) p->carry_capacity = clamp_u8(u->carry);
        p->cost = (uint8_t)(cost > 255 ? 255 : cost);
        p->plan = clamp_u8(u->plan);
        p->preq_tech = u->preq_idx < INT16_MIN ? INT16_MIN : u->preq_idx > INT16_MAX ? INT16_MAX : (int16_t)u->preq_idx;
        if (i < 64) p->flags = SMAC_PROTO_FLAG_PROTOTYPED;
    }
    return 0;
}

static int validate_human_mask(uint8_t mask)
{
    if (mask & 1u) return 0;
    unsigned count = 0;
    for (; mask; mask &= (uint8_t)(mask - 1u)) ++count;
    return count <= SMAC_SIM_MAX_HUMANS;
}

static uint32_t rd_u32le(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int32_t floor_div3(int32_t v) { return v >= 0 ? v / 3 : (v - 2) / 3; }
static int32_t mod3(int32_t v) { int32_t m = v % 3; return m < 0 ? m + 3 : m; }

static uint32_t map_block_hash(int32_t bu, int32_t bv, uint32_t seed)
{
    uint32_t h = 2166136261u ^ seed ^ 133u;
    h = (h ^ (uint32_t)bu) * 16777619u;
    h = (h ^ (uint32_t)bv) * 16777619u;
    h ^= h >> 16;
    h *= 0x7feb352du;
    h ^= h >> 15;
    return h;
}

static uint32_t procedural_bonus_item(int32_t tx, int32_t ty, uint32_t seed)
{
    if (seed == 0u) return 0u;
    int32_t u = (tx + ty) / 2;
    int32_t v = (tx - ty) / 2;
    int32_t ua = u + (int32_t)(seed % 3u);
    int32_t vb = v + (int32_t)((seed >> 3u) % 3u);
    if (mod3(ua) != 0 || mod3(vb) != 0) return 0u;
    int32_t bu = floor_div3(ua), bv = floor_div3(vb);
    uint32_t h = map_block_hash(bu, bv, seed);
    if ((h & 3u) != 0) return 0u;
    unsigned kind = ((h >> 2) % 3u) + 1u;
    return kind == 1 ? SMAC_ITEM_NUTRIENT_RES
         : kind == 2 ? SMAC_ITEM_MINERAL_RES : SMAC_ITEM_ENERGY_RES;
}

static int copy_map_into_world(smac_world *dst, const smac_map *map)
{
    if (map->axis_x < 2 || map->axis_x > SMAC_MAP_MAX_AXIS || map->axis_x % 2 ||
        map->axis_y < 2 || map->axis_y > SMAC_MAP_MAX_AXIS ||
        map->tile_count != (size_t)(map->axis_x / 2u) * map->axis_y ||
        map->landmark_count > SMAC_MAP_MAX_LANDMARKS) return -1;
    dst->axis_x = map->axis_x;
    dst->axis_y = map->axis_y;
    dst->landmark_count = map->landmark_count;
    memcpy(dst->landmarks, map->landmarks, sizeof(dst->landmarks));
    for (size_t i = 0; i < dst->landmark_count; ++i)
        dst->landmarks[i].name[sizeof(dst->landmarks[i].name) - 1] = '\0';
    dst->tile_count = map->tile_count;
    dst->tiles = calloc(dst->tile_count, sizeof(*dst->tiles));
    if (!dst->tiles) return -1;
    const uint32_t clear_raw = SMAC_ITEM_BASE | SMAC_ITEM_UNIT | SMAC_ITEM_BASE_RADIUS |
        (map->seed != 0 ? (SMAC_ITEM_SUPPLY_POD | SMAC_ITEM_BONUS_RES) : 0u);
    for (size_t i = 0; i < dst->tile_count; ++i) {
        const smac_map_tile *t = &map->tiles[i];
        uint32_t raw_items = smac_tile_items(t);
        uint32_t items = raw_items & ~clear_raw;
        uint8_t alt = smac_tile_altitude_level(t);
        if (map->seed != 0) {
            if ((raw_items & 0x10000000u) && !(raw_items & 0x00100000u))
                items |= SMAC_ITEM_SUPPLY_POD;
            int32_t ty = (int32_t)(i / (dst->axis_x / 2u));
            int32_t tx = 2 * (int32_t)(i % (dst->axis_x / 2u)) + (ty & 1);
            if (alt >= 2u && /* Shelf or land; exclude deep ocean. */
                !(items & (SMAC_ITEM_FUNGUS | SMAC_ITEM_MONOLITH | SMAC_ITEM_BOREHOLE))) {
                items |= procedural_bonus_item(tx, ty, map->seed);
            }
            if (!(raw_items & 0x00100000u) && alt >= 2u &&
                !(raw_items & (SMAC_ITEM_BASE | SMAC_ITEM_UNIT)) &&
                !(items & (SMAC_ITEM_FUNGUS | SMAC_ITEM_MONOLITH | SMAC_ITEM_BOREHOLE |
                           SMAC_ITEM_BONUS_RES | SMAC_ITEM_SUPPLY_POD)) &&
                map_block_hash(tx, ty, map->seed ^ 0x9e3779b9u) % 42u == 0u)
                items |= SMAC_ITEM_SUPPLY_POD;
        }
        dst->tiles[i] = (smac_sim_tile){
            .altitude_level = alt, .contour = smac_tile_contour(t),
            .region = smac_tile_region(t), .rockiness = smac_tile_rockiness(t),
            .rainfall_raw = smac_tile_rainfall_raw(t), .visibility_mask = smac_tile_visibility_mask(t),
            .owner = smac_tile_owner(t), .landmarks = smac_tile_landmarks(t),
            .items = items,
        };
    }
    return 0;
}

static void init_common(smac_world *w, const smac_rules *r, uint64_t seed)
{
    w->rules = r;
    w->ruleset_is_expansion = r->is_expansion ? 1u : 0u;
    w->rules_fingerprint = smac_rules_fingerprint(r);
    w->next_unit_id = w->next_base_id = 1;
    w->next_offer_id = 1;
    w->game_rules = SMAC_RULE_DEFAULT_VICTORY;
    w->native_life_bias = 0;
    smac_rng_seed(&w->rng, seed);
}

static void activate(smac_world *w, unsigned f, uint8_t mask, uint8_t *seat,
                     const char *file, const char *name, int name_max,
                     const char *leader, int leader_max)
{
    smac_sim_faction *p = &w->factions[f];
    p->active = 1;
    p->integrity = 4;
    p->is_human = (mask >> f) & 1u;
    if (p->is_human) p->hotseat_seat = ++*seat;
    p->energy_credits = smac_sim_rule_i32(w->rules, 20, 0, 10);
    p->research_target = -1;
    p->alloc_econ = 50;
    p->alloc_psych = 0;
    p->alloc_labs = 50;
    p->difficulty = 2;
    snprintf(p->file_stem, sizeof(p->file_stem), "%.*s", (int)sizeof(p->file_stem) - 1, file);
    snprintf(p->formal_name, sizeof(p->formal_name), "%.*s", name_max, name);
    snprintf(p->leader_name, sizeof(p->leader_name), "%.*s", leader_max, leader);
}

static void grant_named_tech(smac_world *w, uint8_t f, const char *id)
{
    smac_sim_faction *p = &w->factions[f];
    size_t id_len = strlen(id);
    for (size_t t = 0; t < w->rules->tech_count && t < 128; ++t) {
        if (!ci_eq_n(id, id_len, w->rules->techs[t].id, sizeof(w->rules->techs[t].id)))
            continue;
        uint64_t bit = UINT64_C(1) << (t % 64);
        if (!(p->tech_mask[t / 64] & bit)) {
            p->tech_mask[t / 64] |= bit;
            ++p->tech_count;
        }
        break;
    }
}

static void grant_starting_techs(smac_world *w, uint8_t f, const smac_faction *rf)
{
    for (size_t m = 0; m < rf->mod_count && m < SMAC_RULES_MAX_MODS; ++m) {
        if (!ci_eq_n(rf->mods[m].kind, sizeof(rf->mods[m].kind), "TECH", 4))
            continue;
        char id[sizeof(rf->mods[m].value) + 1] = {0};
        memcpy(id, rf->mods[m].value, sizeof(rf->mods[m].value));
        grant_named_tech(w, f, id);
    }
    if (smac_sim_faction_is_alien(w, f)) {
        grant_named_tech(w, f, "PrPsych");
        grant_named_tech(w, f, "FldMod");
    }
}

static int32_t sat_add_i32(int32_t a, int32_t b)
{
    int64_t sum = (int64_t)a + b;
    if (sum < INT32_MIN) return INT32_MIN;
    if (sum > INT32_MAX) return INT32_MAX;
    return (int32_t)sum;
}

static void grant_bonus_starting_techs(smac_world *w, uint8_t f, const smac_faction *rf)
{
    smac_sim_faction *p = &w->factions[f];
    for (size_t m = 0; m < rf->mod_count && m < SMAC_RULES_MAX_MODS; ++m) {
        int32_t count;
        if (!smac_txt_ieq(rf->mods[m].kind, "TECH") ||
            smac_txt_parse_i32(rf->mods[m].value, &count) || count <= 0) continue;
        if (count > 128) count = 128;
        for (int32_t i = 0; i < count; ++i) {
            int32_t tech;
            if (smac_world_ai_choose_research(w, f, &tech) || tech < 0 || tech >= 128)
                break;
            uint64_t bit = UINT64_C(1) << (tech % 64);
            if (p->tech_mask[tech / 64] & bit) break;
            p->tech_mask[tech / 64] |= bit;
            ++p->tech_count;
        }
    }
    p->research_target = -1;
}

static int faction_has_tech_init(const smac_world *w, uint8_t f, int32_t preq)
{
    if (preq == SMAC_PREQ_NONE) return 1;
    if (preq < 0 || preq >= 128 || f >= SMAC_SIM_MAX_FACTIONS) return 0;
    return (w->factions[f].tech_mask[preq / 64] & (UINT64_C(1) << (preq % 64))) != 0;
}

static void seed_aquatic_protos(smac_world *w, uint8_t f)
{
    if (!w || !w->rules || !w->protos) return;
    const smac_rules *r = w->rules;
    if (!r->chassis || !r->weapons || !r->defenses ||
        !r->chassis_count || !r->weapon_count || !r->defense_count) return;

    size_t chassis = r->chassis_count;
    for (size_t i = 0; i < r->chassis_count && i <= UINT8_MAX; ++i) {
        const smac_chassis *c = &r->chassis[i];
        if (c->triad != 1 || c->missile) continue;
        if (chassis == r->chassis_count) chassis = i;
        if (faction_has_tech_init(w, f, c->preq_idx)) {
            chassis = i;
            break;
        }
    }
    if (chassis == r->chassis_count) return;

    size_t colony_wp = r->weapon_count, former_wp = r->weapon_count, combat_wp = r->weapon_count;
    size_t fallback_colony = r->weapon_count, fallback_former = r->weapon_count;
    size_t fallback_combat = r->weapon_count;
    for (size_t i = 0; i < r->weapon_count && i <= UINT8_MAX; ++i) {
        const smac_weapon *wp = &r->weapons[i];
        int legal = faction_has_tech_init(w, f, wp->preq_idx);
        if (wp->offense == 0 && wp->mode == 8) {
            if (fallback_colony == r->weapon_count) fallback_colony = i;
            if (legal && colony_wp == r->weapon_count) colony_wp = i;
        } else if (wp->offense == 0 && wp->mode == 9) {
            if (fallback_former == r->weapon_count) fallback_former = i;
            if (legal && former_wp == r->weapon_count) former_wp = i;
        } else if (wp->offense > 0 && wp->mode < 11) {
            if (fallback_combat == r->weapon_count) fallback_combat = i;
            if (legal && (combat_wp == r->weapon_count || wp->cost < r->weapons[combat_wp].cost))
                combat_wp = i;
        }
    }
    const size_t weapons[] = {
        colony_wp < r->weapon_count ? colony_wp : fallback_colony,
        former_wp < r->weapon_count ? former_wp : fallback_former,
        combat_wp < r->weapon_count ? combat_wp : fallback_combat,
    };
    const uint8_t plans[] = {8, 9, 6};
    size_t slot = (size_t)f * 64;
    for (size_t i = 0; i < sizeof(plans) / sizeof(plans[0]); ++i) {
        if (weapons[i] == r->weapon_count) continue;
        while (slot < w->proto_count && slot / 64 == f && w->protos[slot].active) ++slot;
        if (slot >= w->proto_count || slot / 64 != f) break;

        smac_sim_proto *p = &w->protos[slot++];
        *p = (smac_sim_proto){
            .active = 1, .chassis_id = (uint8_t)chassis, .weapon_id = (uint8_t)weapons[i],
            .armor_id = 0, .reactor_id = 0, .plan = plans[i],
            .flags = SMAC_PROTO_FLAG_PROTOTYPED, .preq_tech = SMAC_PREQ_NONE,
        };
        resolve_stats(p, r);
        int64_t cost = smac_sim_calc_proto_cost(r, p->chassis_id, p->weapon_id,
                                               p->armor_id, p->reactor_id, 0);
        p->cost = (uint8_t)(cost < 1 ? 1 : cost > UINT8_MAX ? UINT8_MAX : cost);
        p->carry_capacity = smac_sim_calc_proto_carry(r, p->chassis_id, p->weapon_id,
                                                     p->reactor_id, 0);
        const char *chassis_name = r->chassis[chassis].name;
        const char *weapon_name = r->weapons[weapons[i]].name;
        if (*weapon_name)
            snprintf(p->name, sizeof(p->name), "%.15s %.16s", chassis_name, weapon_name);
        else
            snprintf(p->name, sizeof(p->name), "%.32s", chassis_name);
    }
}

static int spawn_start(smac_world *w, uint8_t f)
{
    if (!w->tile_count || !w->protos) return -1;
    int is_aquatic = smac_sim_faction_is_aquatic(w, f);
    int is_alien = smac_sim_faction_is_alien(w, f);
    if (is_aquatic) seed_aquatic_protos(w, f);

    size_t colony, combat;
    size_t start = smac_rng_below(&w->rng, (uint32_t)w->tile_count);
    int best = -1, x = 0, y = 0;
    int want_sea;
    for (want_sea = is_aquatic ? 1 : 0; want_sea >= 0; --want_sea) {
        colony = combat = w->proto_count;
        for (size_t j = 0; j < w->proto_count; ++j) {
            const smac_sim_proto *p = &w->protos[j];
            if (!p->active || p->triad != want_sea ||
                (j < 64 ? !faction_has_tech_init(w, f, p->preq_tech) : j / 64 != f)) continue;
            if (p->plan == 8 && colony == w->proto_count) colony = j;
            if ((p->offense > 0 || p->is_psi_weapon) &&
                (combat == w->proto_count || (!want_sea && j == 2))) combat = j;
        }
        if (colony == w->proto_count) continue;

        size_t i = start;
        for (size_t n = 0; n < w->tile_count; ++n, i = (i + 1) % w->tile_count) {
            const smac_sim_tile *t = &w->tiles[i];
            if ((t->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX) != want_sea ||
                (t->items & (SMAC_ITEM_UNIT | SMAC_ITEM_BASE))) continue;
            int ty = (int)(i / (w->axis_x / 2u));
            int tx = 2 * (int)(i % (w->axis_x / 2u)) + (ty & 1);
            int distance = 4;
            for (size_t j = 0; j < w->unit_count; ++j) {
                if (!w->units[j].alive) continue;
                int32_t d = smac_sim_distance(w, tx, ty, w->units[j].x, w->units[j].y);
                if (d < distance) distance = (int)d;
            }
            int score = 2 * distance + !(t->items & SMAC_ITEM_FUNGUS);
            if (want_sea && t->altitude_level == SMAC_MAP_SEA_LEVEL_MAX) score += 10;
            if (score > best) { best = score; x = tx; y = ty; }
            if (score == (want_sea ? 19 : 9)) break;
        }
        if (best >= 0) break;
    }
    if (best < 0 || smac_sim_add_unit(w, f, (uint16_t)colony, x, y, -1, NULL)) return -1;
    if (is_alien) {
        for (size_t j = 0; j < w->rules->unit_count && j < w->proto_count; ++j) {
            const smac_sim_proto *p = &w->protos[j];
            if (p->active && p->triad == 0 && p->offense > 0 && w->rules->units[j].icon == 6) {
                combat = j;
                break;
            }
        }
        if (smac_sim_add_unit(w, f, (uint16_t)colony, x, y, -1, NULL)) return -1;
    }
    if (combat < w->proto_count &&
        smac_sim_add_unit(w, f, (uint16_t)combat, x, y, -1, NULL)) return -1;

    const smac_faction *rf = smac_sim_faction_rules(w, f);
    if (!rf) return 0;
    for (size_t m = 0; m < rf->mod_count && m < SMAC_RULES_MAX_MODS; ++m) {
        int32_t uidx;
        if (!smac_txt_ieq(rf->mods[m].kind, "UNIT") ||
            smac_txt_parse_i32(rf->mods[m].value, &uidx)) continue;
        if (uidx >= 0 && (size_t)uidx < w->proto_count &&
            w->protos[uidx].active &&
            (w->protos[uidx].triad == want_sea || w->protos[uidx].triad == 2)) {
            if (smac_sim_add_unit(w, f, (uint16_t)uidx, x, y, -1, NULL)) return -1;
        }
    }
    return 0;
}

static void seed_faction_tried_masks(smac_world *w)
{
    for (uint8_t fac = 1; fac < SMAC_SIM_MAX_FACTIONS; ++fac) {
        if (!w->factions[fac].active) continue;
        for (size_t i = 0; i < w->proto_count; ++i) {
            const smac_sim_proto *p = &w->protos[i];
            if (p->active && (i < 64 ? p->preq_tech == SMAC_PREQ_NONE :
                i / 64 == fac && (p->flags & SMAC_PROTO_FLAG_PROTOTYPED)))
                smac_sim_mark_proto_tried(w, fac, (uint16_t)i);
        }
        for (size_t i = 0; i < w->unit_count; ++i) {
            const smac_sim_unit *u = &w->units[i];
            if (u->alive && u->faction_id == fac)
                smac_sim_mark_proto_tried(w, fac, u->proto_id);
        }
    }
}

int smac_sim_init_from_map_roster(smac_world *w, const smac_rules *r, const smac_map *map, uint64_t seed, uint8_t mask, const uint8_t roster_opt[7])
{
    smac_world tmp = {0};
    uint8_t seat = 0;
    uint8_t active_mask = 0;
    const smac_faction *selected[7] = {0};
    if (!w || !smac_sim_valid_rules_ptrs(r) || !map || !map->tiles || !map->tile_count || !r->chassis_count ||
        !r->unit_count || !r->faction_count || !validate_human_mask(mask)) return -1;
    if (roster_opt) {
        for (size_t k = 0; k < 7 && k < r->faction_count; ++k) {
            if (roster_opt[k] >= r->faction_count) return -1;
            for (size_t j = 0; j < k; ++j)
                if (roster_opt[j] == roster_opt[k]) return -1;
            selected[k] = &r->factions[roster_opt[k]];
        }
    } else {
        size_t orig = r->base_roster_count ? r->base_roster_count : r->faction_count;
        size_t faction_offset = (r->is_expansion && orig > SMAC_SIM_MAX_FACTIONS - 1) ? orig - (SMAC_SIM_MAX_FACTIONS - 1) : 0;
        for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f) {
            if (faction_offset + f <= r->faction_count)
                selected[f - 1] = &r->factions[faction_offset + f - 1];
        }
    }
    init_common(&tmp, r, seed);
    tmp.turn = 1;
    tmp.year = 2101;
    if (copy_map_into_world(&tmp, map) || smac_sim_populate_protos_from_rules(&tmp, r)) goto fail;
    for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS && selected[f - 1]; ++f) {
        const smac_faction *p = selected[f - 1];
        activate(&tmp, f, mask, &seat, p->file_stem,
                 p->formal_name, (int)sizeof(p->formal_name) - 1,
                 p->leader_name, (int)sizeof(p->leader_name) - 1);
        tmp.factions[f].energy_credits = sat_add_i32(tmp.factions[f].energy_credits,
            smac_sim_faction_mod_sum_i32(&tmp, f, "ENERGY"));
        grant_starting_techs(&tmp, f, p);
        if (smac_sim_faction_is_alien(&tmp, f))
            for (size_t i = 0; i < tmp.tile_count; ++i)
                tmp.tiles[i].visibility_mask |= (uint8_t)(1u << f);
        active_mask |= (uint8_t)(1u << f);
    }
    if ((mask & ~active_mask) != 0) goto fail;
    for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS && selected[f - 1]; ++f) {
        const smac_faction *p = selected[f - 1];
        grant_bonus_starting_techs(&tmp, f, p);
        if (spawn_start(&tmp, f)) goto fail;
    }
    for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS && selected[f - 1]; ++f) {
        const smac_faction *p = selected[f - 1];
        uint8_t other = 1;
        for (size_t m = 0; m < p->mod_count && m < SMAC_RULES_MAX_MODS; ++m) {
            if (!ci_eq_n(p->mods[m].kind, sizeof(p->mods[m].kind), "COMMFREQ", 8))
                continue;
            while (other < SMAC_SIM_MAX_FACTIONS &&
                   (other == f || !tmp.factions[other].active ||
                    (tmp.factions[f].diplo_flags[other] & SMAC_DIPLO_COMMLINK)))
                ++other;
            if (other == SMAC_SIM_MAX_FACTIONS) break;
            tmp.factions[f].diplo_flags[other] |= SMAC_DIPLO_COMMLINK;
            tmp.factions[other].diplo_flags[f] |= SMAC_DIPLO_COMMLINK;
            ++other;
        }
    }
    smac_sim_reveal_owned_sensors(&tmp);
    tmp.active_faction = 1;
    smac_sim_update_contacts(&tmp);
    smac_sim_sync_active_seat(&tmp);
    seed_faction_tried_masks(&tmp);
    smac_world_free(w);
    *w = tmp;
    return 0;
fail:
    smac_world_free(&tmp);
    return -1;
}

int smac_world_init_from_map(smac_world *w, const smac_rules *r, const smac_map *map,
                             uint64_t seed, uint8_t mask)
{
    return smac_sim_init_from_map_roster(w, r, map, seed, mask, NULL);
}

static int imported_base_is_coastal(const smac_world *w, int32_t x, int32_t y)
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

static void grant_imported_tech(const smac_rules *r, smac_sim_faction *f,
                                uint64_t visited[2], int32_t tech)
{
    if (!r || !r->techs || tech < 0 || tech >= 128 || (size_t)tech >= r->tech_count) return;
    size_t word = (size_t)tech / 64;
    uint64_t bit = UINT64_C(1) << (tech % 64);
    if (visited[word] & bit) return;
    visited[word] |= bit;
    if (!(f->tech_mask[word] & bit)) {
        f->tech_mask[word] |= bit;
        ++f->tech_count;
    }
    grant_imported_tech(r, f, visited, r->techs[tech].preq1_idx);
    grant_imported_tech(r, f, visited, r->techs[tech].preq2_idx);
}

static void grant_imported_proto_techs(const smac_rules *r, smac_sim_faction *f,
                                       uint64_t visited[2], const smac_sim_proto *p)
{
    if (!r || !f || !p || !p->active) return;
    grant_imported_tech(r, f, visited, p->preq_tech);
    if (r->chassis && p->chassis_id < r->chassis_count)
        grant_imported_tech(r, f, visited, r->chassis[p->chassis_id].preq_idx);
    if (r->weapons && p->weapon_id < r->weapon_count)
        grant_imported_tech(r, f, visited, r->weapons[p->weapon_id].preq_idx);
    if (r->defenses && p->armor_id < r->defense_count)
        grant_imported_tech(r, f, visited, r->defenses[p->armor_id].preq_idx);
    if (r->reactors && p->reactor_id < r->reactor_count)
        grant_imported_tech(r, f, visited, r->reactors[p->reactor_id].preq_idx);
    if (r->abilities)
        for (size_t i = 0; i < r->ability_count && i < 32; ++i)
            if (p->ability_flags & (UINT32_C(1) << i))
                grant_imported_tech(r, f, visited, r->abilities[i].preq_idx);
}

static void init_imported_techs(smac_world *w)
{
    uint8_t owners = 0;
    uint64_t visited[SMAC_SIM_MAX_FACTIONS][2] = {{0}};
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        if (!b->alive || b->faction_id < 1 || b->faction_id >= SMAC_SIM_MAX_FACTIONS) continue;
        owners |= (uint8_t)(1u << b->faction_id);
    }
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (!u->alive || !u->faction_id || u->faction_id >= SMAC_SIM_MAX_FACTIONS) continue;
        uint8_t f = u->faction_id;
        owners |= (uint8_t)(1u << f);
        if (w->protos && u->proto_id < w->proto_count)
            grant_imported_proto_techs(w->rules, &w->factions[f], visited[f], &w->protos[u->proto_id]);
    }
    /* Slots 0..63 are shared. Each subsequent block belongs to one faction. */
    for (size_t i = 64; w->protos && i < w->proto_count && i / 64 < SMAC_SIM_MAX_FACTIONS; ++i) {
        size_t f = i / 64;
        if (owners & (1u << f))
            grant_imported_proto_techs(w->rules, &w->factions[f], visited[f], &w->protos[i]);
    }
}

int smac_world_init_from_sav(smac_world *w, const smac_rules *r, const smac_sav *sav,
                             uint64_t seed, uint8_t mask)
{
    smac_world tmp = {0};
    uint8_t seat = 0;
    uint8_t sav_active_mask = 0;
    uint8_t first_active = 0;
    if (!w || !smac_sim_valid_rules_ptrs(r) || !sav || !sav->map.tiles || !sav->map.tile_count ||
        sav->is_smax != (r->is_expansion ? 1u : 0u) ||
        sav->turn_current == UINT32_MAX || sav->year_current == UINT32_MAX ||
        sav->base_count > SMAC_SIM_MAX_BASES ||
        (sav->prototype_count && !sav->prototypes) || (sav->base_count && !sav->bases) ||
        (sav->vehicle_count && !sav->vehicles)) return -1;
    uint32_t init_turn = sav->turn_current ? sav->turn_current : 1u;
    uint32_t base_year = (sav->has_scenario_path && sav->scenario_start_year > 0u)
                       ? sav->scenario_start_year : 2100u;
    if (!sav->year_current && init_turn >= UINT32_MAX - base_year) return -1;
    for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f) {
        if (!sav->factions[f - 1].active) continue;
        if (!sav_active_mask) first_active = f;
        sav_active_mask |= (uint8_t)(1u << f);
    }
    if (!sav_active_mask) return -1;
    if (!mask) {
        mask = (uint8_t)(sav->human_players_mask & sav_active_mask);
        if (!mask) mask = (uint8_t)(1u << first_active);
    }
    if (!validate_human_mask(mask) || (mask & ~sav_active_mask)) return -1;
    init_common(&tmp, r, seed);
    tmp.turn = init_turn;
    tmp.year = sav->year_current ? sav->year_current : base_year + tmp.turn;
    if (sav->has_scenario_path) {
        tmp.scenario.active = 1u;
        tmp.scenario.flags = sav->scenario_flags;
        tmp.scenario.start_year = base_year;
        tmp.scenario.end_year = sav->scenario_end_year >= base_year ? sav->scenario_end_year : 0u;
        tmp.scenario.objective_victory_count =
            (sav->objective_victory_count < 0 || sav->objective_victory_count > SMAC_SCENARIO_OBJ_DISABLED)
            ? SMAC_SCENARIO_OBJ_DISABLED : sav->objective_victory_count;
        tmp.scenario.objective_instant_count =
            (sav->objective_instant_count < 0 || sav->objective_instant_count > SMAC_SCENARIO_OBJ_DISABLED)
            ? SMAC_SCENARIO_OBJ_DISABLED : sav->objective_instant_count;
        tmp.scenario.param_a = sav->scenario_param_a;
        tmp.scenario.param_b = sav->scenario_param_b;
    }
    if (copy_map_into_world(&tmp, &sav->map)) goto fail;
    if (sav->map.seed != 0) {
        for (size_t i = 0; i < tmp.tile_count; ++i) {
            uint8_t rc = (uint8_t)((sav->map.tiles[i].raw[0] >> 3) & 3u);
            if (rc > 0u || sav->map.tiles[i].raw[6] < 0x40u)
                tmp.tiles[i].sav_climate = (uint8_t)((rc > 2u ? 2u : rc) + 1u);
        }
    }
    if (alloc_protos(&tmp)) goto fail;
    if (sav->prototype_count > tmp.proto_count) goto fail;
    for (size_t i = 0; i < sav->prototype_count; ++i) {
        const smac_sav_prototype *s = &sav->prototypes[i];
        smac_sim_proto *p = &tmp.protos[i];
        uint8_t rid = s->reactor_id > 0 ? (uint8_t)(s->reactor_id - 1u) : 0u;
        int named = s->name[0] != '\0';
        int valid_comp = s->chassis_id < r->chassis_count && s->weapon_id < r->weapon_count &&
                         s->armor_id < r->defense_count &&
                         (!r->reactor_count ||
                          (rid < r->reactor_count && s->reactor_id <= r->reactor_count));
        if (named && !valid_comp) goto fail;
        int unnamed_active = !named && i >= 64u && s->reactor_id > 0u &&
                             s->cost > 0u && valid_comp;
        int active = named || unnamed_active;
        *p = (smac_sim_proto){
            .active = (uint8_t)active, .chassis_id = s->chassis_id,
            .weapon_id = s->weapon_id, .armor_id = s->armor_id, .reactor_id = rid,
            .carry_capacity = s->carry_capacity, .cost = s->cost, .plan = s->plan,
            .preq_tech = s->preq_tech, .ability_flags = s->ability_flags,
            .flags = (i < 64 || (s->raw[48] & 0x04u)) ? SMAC_PROTO_FLAG_PROTOTYPED : 0
        };
        if (named) {
            snprintf(p->name, sizeof(p->name), "%.32s", s->name);
        } else if (unnamed_active) {
            const char *wname = r->weapons[s->weapon_id].short_name[0]
                              ? r->weapons[s->weapon_id].short_name : r->weapons[s->weapon_id].name;
            const char *cname = r->chassis[s->chassis_id].name;
            snprintf(p->name, sizeof(p->name), "%.15s %.15s",
                     wname[0] ? wname : "Custom", cname[0] ? cname : "Unit");
        }
        resolve_stats(p, r);
        if (p->active && i < r->unit_count && r->units[i].icon == 1) p->speed = 0;
        if (p->active) {
            uint8_t carry = smac_sim_calc_proto_carry(r, p->chassis_id, p->weapon_id,
                                                     p->reactor_id, p->ability_flags);
            if (carry) p->carry_capacity = carry;
        }
    }
    for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f) {
        const smac_sav_faction_meta *p = &sav->factions[f - 1];
        if (!p->active) continue;
        activate(&tmp, f, mask, &seat, p->filename,
                 p->formal_name, (int)sizeof(p->formal_name) - 1,
                 p->leader_name, (int)sizeof(p->leader_name) - 1);
        smac_sim_faction *sf = &tmp.factions[f];
        const smac_faction *match = sf->file_stem[0] ? smac_sim_faction_rules(&tmp, f) : NULL;
        /* Legacy SAV filenames can differ from the installed faction stems. */
        if (!match && sf->formal_name[0] && r->factions) {
            for (size_t i = 0; i < r->faction_count; ++i) {
                const smac_faction *candidate = &r->factions[i];
                if (ci_eq_n(sf->formal_name, sizeof sf->formal_name,
                            candidate->formal_name, sizeof candidate->formal_name)) {
                    if (match) {
                        match = NULL;
                        break;
                    }
                    match = candidate;
                }
            }
        }
        if (match) {
            if (!ci_eq_n(sf->file_stem, sizeof sf->file_stem,
                         match->file_stem, sizeof match->file_stem))
                snprintf(sf->file_stem, sizeof sf->file_stem, "%.*s",
                         (int)sizeof sf->file_stem - 1, match->file_stem);
            grant_starting_techs(&tmp, f, match);
        }
        if (!tmp.active_faction) tmp.active_faction = f;
    }
    size_t prod_by_triad[] = {tmp.proto_count, tmp.proto_count, tmp.proto_count};
    for (size_t i = 0; i < sav->prototype_count; ++i) {
        const smac_sim_proto *p = &tmp.protos[i];
        if (!p->active || p->preq_tech != SMAC_PREQ_NONE) continue;
        if (prod_by_triad[p->triad] == tmp.proto_count || i == 2)
            prod_by_triad[p->triad] = i;
    }
    size_t land_prod = prod_by_triad[0];
    size_t sea_prod = prod_by_triad[1];
    size_t air_prod = prod_by_triad[2];
    size_t facility_prod = 0;
    for (; facility_prod < 128 && facility_prod < r->facility_count; ++facility_prod)
        if (!r->facilities[facility_prod].is_project &&
            r->facilities[facility_prod].preq_idx == SMAC_PREQ_NONE) break;
    for (size_t i = 0; i < sav->base_count; ++i) {
        const smac_sav_base *b = &sav->bases[i];
        size_t btile;
        if (b->faction_id < 1 || b->faction_id >= SMAC_SIM_MAX_FACTIONS ||
            !tmp.factions[b->faction_id].active ||
            smac_map_tile_index(&sav->map, b->x, b->y, &btile)) goto fail;
        size_t prod = 0;
        uint8_t prod_is_facility = 0;
        if (land_prod < tmp.proto_count)
            prod = land_prod;
        else if (air_prod < tmp.proto_count)
            prod = air_prod;
        else if (sea_prod < tmp.proto_count && imported_base_is_coastal(&tmp, b->x, b->y))
            prod = sea_prod;
        else if (facility_prod < 128 && facility_prod < r->facility_count) {
            prod = facility_prod;
            prod_is_facility = 1;
        }
        int32_t ns = 0, ms = 0;
        uint32_t fac0 = 0, fac1 = 0;
        if (b->raw_len >= 148) {
            ns = (int32_t)rd_u32le(b->raw + 60);
            ms = (int32_t)rd_u32le(b->raw + 64);
            int32_t q0 = (int32_t)rd_u32le(b->raw + 68);
            fac0 = rd_u32le(b->raw + 140);
            fac1 = rd_u32le(b->raw + 144);
            if (q0 >= 0 && (size_t)q0 < tmp.proto_count && tmp.protos[q0].active) {
                prod_is_facility = 0;
                prod = (size_t)q0;
            } else if (q0 < 0 && (uint32_t)(-(int64_t)q0 - 1) < r->facility_count) {
                prod_is_facility = 1;
                prod = (size_t)(-(int64_t)q0 - 1);
            }
        }
        char bname[SMAC_SAV_BASE_NAME_BYTES + 1];
        snprintf(bname, sizeof(bname), "%.*s", (int)SMAC_SAV_BASE_NAME_BYTES, b->name);
        if (smac_sim_add_base(&tmp, b->faction_id, b->x, b->y, bname,
                              b->pop_size ? b->pop_size : 1, NULL)) goto fail;
        tmp.factions[b->faction_id].bases_founded++;
        smac_sim_base *base = &tmp.bases[tmp.base_count - 1];
        base->prod_id = (uint16_t)prod;
        base->prod_is_facility = prod_is_facility;
        if (b->is_objective) base->state_flags |= SMAC_BASE_FLAG_OBJECTIVE;
        if (b->raw_len >= 148) {
            /* Legacy base records store an 8-byte 1-based bitmap at raw[140..147]
             * covering regular per-base facilities (slots 0..62); slots >= 64
             * (orbital items and Secret Projects) are tracked outside per-base
             * records and deferred to L4 save interchange. */
            uint64_t raw_mask = (((uint64_t)fac1 << 32) | (uint64_t)fac0) >> 1u;
            uint64_t fmask = 0;
            for (uint16_t fid = 0; fid < 63 && (size_t)fid < r->facility_count; ++fid) {
                uint64_t bit = UINT64_C(1) << fid;
                if ((raw_mask & bit) && !r->facilities[fid].is_project)
                    fmask |= bit;
            }
            base->nutrients_stored = ns > 0 ? ns : 0;
            base->minerals_stored = ms > 0 ? ms : 0;
            base->facilities_mask[0] = fmask;
            base->facilities_mask[1] = 0;
            smac_sim_recalc_base(&tmp, tmp.base_count - 1);
        }
    }
    for (size_t i = 0; i < sav->vehicle_count; ++i) {
        const smac_sav_vehicle *v = &sav->vehicles[i];
        size_t tile;
        int16_t vx = v->x, vy = v->y;
        if (vx == -1 && vy == -1) continue;
        if (vx >= 0 && (uint32_t)vx < sav->map.axis_x &&
            vy >= 0 && (uint32_t)vy < sav->map.axis_y && ((vx + vy) & 1) != 0)
            vx = (int16_t)((vx & ~1) | (vy & 1));
        if (smac_map_tile_index(&sav->map, vx, vy, &tile)) goto fail;
        if (v->faction_id >= SMAC_SIM_MAX_FACTIONS ||
            (v->faction_id != 0 && !tmp.factions[v->faction_id].active)) goto fail;
        int16_t home = v->home_base_id;
        if (home < 0 || (size_t)home >= tmp.base_count || !tmp.bases[home].alive ||
            tmp.bases[home].faction_id != v->faction_id) home = -1;
        if (v->unit_id < 0 || (size_t)v->unit_id >= sav->prototype_count) goto fail;
        if (smac_sim_add_unit(&tmp, v->faction_id, (uint16_t)v->unit_id,
                              vx, vy, home, NULL)) goto fail;
        smac_sim_unit *unit = &tmp.units[tmp.unit_count - 1];
        unit->morale = v->raw[36] <= 6u ? v->raw[36] : 6u;
        if (v->order == 1u) unit->order = SMAC_ORDER_SENTRY;
        else if (v->order == 2u) unit->order = SMAC_ORDER_HOLD;
    }
    for (size_t i = 0; i < tmp.tile_count; ++i) {
        tmp.tiles[i].visibility_mask = smac_tile_visibility_mask(&sav->map.tiles[i]);
        tmp.tiles[i].owner = smac_tile_owner(&sav->map.tiles[i]);
    }
    for (size_t i = 0; i < tmp.base_count; ++i) {
        if (!tmp.bases[i].alive) continue;
        smac_sim_reveal_base_radius(&tmp, tmp.bases[i].x, tmp.bases[i].y, tmp.bases[i].faction_id);
    }
    for (size_t i = 0; i < tmp.unit_count; ++i) {
        if (!tmp.units[i].alive || tmp.units[i].faction_id == 0) continue;
        smac_sim_reveal_around(&tmp, tmp.units[i].x, tmp.units[i].y,
                               smac_sim_unit_sight_radius(&tmp, &tmp.units[i]),
                               tmp.units[i].faction_id);
    }
    smac_sim_reveal_owned_sensors(&tmp);
    init_imported_techs(&tmp);
    smac_sim_update_contacts(&tmp);
    for (size_t i = 0; i < tmp.base_count; ++i) tmp.bases[i].worked_mask = 1u;
    for (size_t i = 0; i < tmp.base_count; ++i) {
        smac_sim_auto_assign_workers(&tmp, i);
        smac_sim_recalc_base(&tmp, i);
    }
    smac_sim_sync_active_seat(&tmp);
    seed_faction_tried_masks(&tmp);
    smac_world_free(w);
    *w = tmp;
    return 0;
fail:
    smac_world_free(&tmp);
    return -1;
}
