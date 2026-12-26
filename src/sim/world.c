/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "sim/internal.h"
#include "core/replay.h"
#include "rules/rules.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MIX(v) smac_replay_mix_u32(hash, 'i', (uint32_t)(v))
#define WIDE(v) smac_replay_mix_u64(hash, 'l', (uint64_t)(v))
#define ROWS(count, table) WIDE(r->count); for (size_t i = 0; i < r->count; ++i)

int smac_sim_valid_rules_ptrs(const smac_rules *r)
{
    return r && (!r->chassis_count || r->chassis) &&
           (!r->weapon_count || r->weapons) &&
           (!r->defense_count || r->defenses) &&
           (!r->reactor_count || r->reactors) &&
           (!r->unit_count || r->units) &&
           (!r->faction_count || r->factions) &&
           (!r->facility_count || r->facilities) &&
           (!r->rule_count || r->rules) &&
           (!r->resource_count || r->resources) &&
           (!r->proposal_count || r->proposals) &&
           (!r->tech_count || r->techs);
}

int smac_sim_proto_icon(const smac_world *w, uint16_t proto_id)
{
    if (!w || !w->rules || !w->rules->units || proto_id >= w->rules->unit_count)
        return -1;
    return w->rules->units[proto_id].icon;
}

int smac_sim_proto_is_ogre(const smac_world *w, uint16_t proto_id)
{
    return smac_sim_proto_icon(w, proto_id) == 6;
}

int smac_sim_proto_is_fungal_tower(const smac_world *w, uint16_t proto_id)
{
    return smac_sim_proto_icon(w, proto_id) == 1;
}

int smac_sim_proto_is_psi_artillery(const smac_world *w, uint16_t proto_id)
{
    return w && proto_id < w->proto_count && w->protos[proto_id].active &&
           w->protos[proto_id].triad == 0 && w->protos[proto_id].is_psi_weapon &&
           (w->protos[proto_id].ability_flags & SMAC_ABIL_HEAVY_ARTILLERY) != 0;
}

int smac_sim_proto_is_native_transport(const smac_world *w, uint16_t proto_id)
{
    return w && proto_id < w->proto_count && w->protos[proto_id].active &&
           w->protos[proto_id].triad == 1 && w->protos[proto_id].is_psi_weapon &&
           w->protos[proto_id].plan == 7;
}

static void mix_cstr(struct smac_replay *h, const char *s, size_t cap)
{
    size_t n = 0;
    while (n < cap && s[n]) ++n;
    smac_replay_mix_u64(h, 's', n);
    smac_replay_mix_mem(h, s, n);
}

static void rules_fingerprint_v4_into(const smac_rules *r, struct smac_replay *hash)
{
    MIX(r->is_expansion);
    ROWS(rule_count, rules) {
        MIX(r->rules[i].col_count);
        for (size_t j = 0; j < r->rules[i].col_count && j < 5; ++j) {
            MIX(r->rules[i].values[j]);
            MIX(r->rules[i].is_num[j]);
            if (!r->rules[i].is_num[j])
                mix_cstr(hash, r->rules[i].raw[j], sizeof(r->rules[i].raw[j]));
        }
    }
    ROWS(tech_count, techs) {
        mix_cstr(hash, r->techs[i].id, sizeof(r->techs[i].id));
        MIX(r->techs[i].preq1_idx); MIX(r->techs[i].preq2_idx);
    }
    ROWS(chassis_count, chassis) {
        mix_cstr(hash, r->chassis[i].name, sizeof(r->chassis[i].name));
        MIX(r->chassis[i].speed); MIX(r->chassis[i].triad); MIX(r->chassis[i].cost);
    }
    ROWS(reactor_count, reactors) MIX(r->reactors[i].power);
    ROWS(weapon_count, weapons) {
        mix_cstr(hash, r->weapons[i].name, sizeof(r->weapons[i].name));
        mix_cstr(hash, r->weapons[i].short_name, sizeof(r->weapons[i].short_name));
        MIX(r->weapons[i].offense); MIX(r->weapons[i].mode); MIX(r->weapons[i].cost);
    }
    ROWS(defense_count, defenses) {
        mix_cstr(hash, r->defenses[i].name, sizeof(r->defenses[i].name));
        mix_cstr(hash, r->defenses[i].short_name, sizeof(r->defenses[i].short_name));
        MIX(r->defenses[i].defense); MIX(r->defenses[i].mode); MIX(r->defenses[i].cost);
    }
    ROWS(unit_count, units) {
        mix_cstr(hash, r->units[i].name, sizeof(r->units[i].name));
        MIX(r->units[i].plan); MIX(r->units[i].cost);
        mix_cstr(hash, r->units[i].chassis_name, sizeof(r->units[i].chassis_name));
        mix_cstr(hash, r->units[i].weapon_name, sizeof(r->units[i].weapon_name));
        mix_cstr(hash, r->units[i].defense_name, sizeof(r->units[i].defense_name));
        MIX(r->units[i].carry);
        MIX(r->units[i].preq_idx); MIX(r->units[i].ability_bits);
    }
    ROWS(facility_count, facilities) {
        MIX(r->facilities[i].cost); MIX(r->facilities[i].maint); MIX(r->facilities[i].is_project);
        MIX(r->facilities[i].preq_idx); MIX(r->facilities[i].free_tech_idx);
        mix_cstr(hash, r->facilities[i].name, sizeof(r->facilities[i].name));
    }
    ROWS(faction_count, factions) {
        mix_cstr(hash, r->factions[i].file_stem, sizeof(r->factions[i].file_stem));
        MIX(r->factions[i].mod_count);
        for (size_t j = 0; j < r->factions[i].mod_count && j < SMAC_RULES_MAX_MODS; ++j) {
            mix_cstr(hash, r->factions[i].mods[j].kind, sizeof(r->factions[i].mods[j].kind));
            mix_cstr(hash, r->factions[i].mods[j].value, sizeof(r->factions[i].mods[j].value));
        }
    }
    ROWS(resource_count, resources) {
        MIX(r->resources[i].nutrients); MIX(r->resources[i].minerals); MIX(r->resources[i].energy);
    }
}

uint64_t smac_sim_rules_fingerprint_v4(const smac_rules *r)
{
    if (!smac_sim_valid_rules_ptrs(r)) return 0;
    struct smac_replay hash;
    smac_replay_init(&hash);
    rules_fingerprint_v4_into(r, &hash);
    return smac_replay_digest(&hash);
}

uint64_t smac_rules_fingerprint(const smac_rules *r)
{
    if (!smac_sim_valid_rules_ptrs(r)) return 0;
    struct smac_replay state;
    struct smac_replay *hash = &state;
    smac_replay_init(hash);
    rules_fingerprint_v4_into(r, hash);
    ROWS(proposal_count, proposals) {
        const smac_proposal *p = &r->proposals[i];
        mix_cstr(hash, p->name, sizeof(p->name));
        MIX(p->preq_idx);
        mix_cstr(hash, p->desc, sizeof(p->desc));
    }
    ROWS(tech_count, techs) { MIX(r->techs[i].flags); }
    ROWS(faction_count, factions) {
        mix_cstr(hash, r->factions[i].favored.category, sizeof(r->factions[i].favored.category));
        mix_cstr(hash, r->factions[i].favored.model, sizeof(r->factions[i].favored.model));
        mix_cstr(hash, r->factions[i].favored.emphasis, sizeof(r->factions[i].favored.emphasis));
        mix_cstr(hash, r->factions[i].aversion.category, sizeof(r->factions[i].aversion.category));
        mix_cstr(hash, r->factions[i].aversion.model, sizeof(r->factions[i].aversion.model));
        mix_cstr(hash, r->factions[i].aversion.emphasis, sizeof(r->factions[i].aversion.emphasis));
    }
    return smac_replay_digest(hash);
}
#undef ROWS

int32_t smac_sim_rule_i32(const smac_rules *r, size_t idx, size_t col, int32_t fallback)
{
    return r && idx < r->rule_count && col < 5 && col < r->rules[idx].col_count &&
           r->rules[idx].is_num[col] ? r->rules[idx].values[col] : fallback;
}

void smac_world_free(smac_world *w)
{
    if (!w) return;
    free(w->tiles); free(w->protos); free(w->units); free(w->bases);
    for (size_t i = 0; i < SMAC_SIM_MAX_FACTIONS; ++i) {
        smac_faction_free(w->custom_factions[i]);
        free(w->custom_factions[i]);
    }
    memset(w, 0, sizeof(*w));
}

static const int8_t radius_offsets[SMAC_SIM_BASE_RADIUS_TILES][2] = {
    {0,0}, {0,-2}, {1,-1}, {2,0}, {1,1}, {0,2}, {-1,1}, {-2,0}, {-1,-1},
    {1,-3}, {2,-2}, {3,-1}, {3,1}, {2,2}, {1,3}, {-1,3}, {-2,2}, {-3,1},
    {-3,-1}, {-2,-2}, {-1,-3}
};

int32_t smac_world_wrap_x(const smac_world *w, int32_t x)
{
    if (!w || !w->axis_x) return 0;
    int64_t m = (int64_t)x % (int64_t)w->axis_x;
    return (int32_t)(m < 0 ? m + w->axis_x : m);
}

int smac_world_tile_index(const smac_world *w, int32_t x, int32_t y, size_t *out_idx)
{
    if (!w || !out_idx || w->axis_x < 2 || w->axis_x % 2 || y < 0 ||
        (uint32_t)y >= w->axis_y) return -1;
    int32_t wx = smac_world_wrap_x(w, x);
    if (((uint32_t)wx + (uint32_t)y) & 1u) return -1;
    uint64_t idx = (uint64_t)y * (w->axis_x / 2u) + (uint32_t)wx / 2u;
    if (idx >= w->tile_count) return -1;
    *out_idx = (size_t)idx;
    return 0;
}

smac_sim_tile *smac_world_tile_at(smac_world *w, int32_t x, int32_t y)
{
    size_t i;
    return smac_world_tile_index(w, x, y, &i) == 0 && w->tiles ? &w->tiles[i] : NULL;
}

const smac_sim_tile *smac_world_tile_at_const(const smac_world *w, int32_t x, int32_t y)
{
    size_t i;
    return smac_world_tile_index(w, x, y, &i) == 0 && w->tiles ? &w->tiles[i] : NULL;
}

int smac_world_step(const smac_world *w, int32_t x, int32_t y, smac_dir dir,
                    int32_t *out_x, int32_t *out_y)
{
    size_t i;
    if (!out_x || !out_y || (unsigned)dir >= SMAC_DIR_COUNT ||
        smac_world_tile_index(w, x, y, &i)) return -1;
    int64_t ny = (int64_t)y + radius_offsets[dir + 1][1];
    if (ny < 0 || ny > INT32_MAX || ny >= w->axis_y) return -1;
    int64_t nx = (int64_t)smac_world_wrap_x(w, x) + radius_offsets[dir + 1][0];
    *out_x = (int32_t)((nx + w->axis_x) % w->axis_x);
    *out_y = (int32_t)ny;
    return 0;
}

/* On the staggered (x+y even) grid, rotated coords u=(x+y)/2, v=(x-y)/2 turn all 8 legal steps into
   king moves (du,dv in {-1,0,1}), so exact shortest-path distance max(|du|,|dv|) equals (dx+dy)/2. */
int32_t smac_sim_distance(const smac_world *w, int32_t x1, int32_t y1, int32_t x2, int32_t y2)
{
    int64_t dx = llabs((int64_t)smac_world_wrap_x(w, x1) - smac_world_wrap_x(w, x2));
    if (w && dx > w->axis_x / 2u) dx = w->axis_x - dx;
    int64_t distance = (dx + llabs((int64_t)y1 - y2)) / 2;
    return distance > INT32_MAX ? INT32_MAX : (int32_t)distance;
}

int smac_sim_base_radius_offset(uint8_t slot, int32_t *out_dx, int32_t *out_dy)
{
    if (slot >= SMAC_SIM_BASE_RADIUS_TILES || !out_dx || !out_dy) return -1;
    *out_dx = radius_offsets[slot][0];
    *out_dy = radius_offsets[slot][1];
    return 0;
}

int smac_world_base_radius_offset(uint8_t slot, int32_t *out_dx, int32_t *out_dy)
{
    return smac_sim_base_radius_offset(slot, out_dx, out_dy);
}

int smac_world_tile_visible(const smac_world *w, int32_t x, int32_t y, uint8_t faction_id)
{
    const smac_sim_tile *t = smac_world_tile_at_const(w, x, y);
    return t && faction_id > 0 && faction_id < SMAC_SIM_MAX_FACTIONS &&
           (t->visibility_mask & (1u << faction_id)) != 0;
}

int32_t smac_sim_unit_sight_radius(const smac_world *w, const smac_sim_unit *u)
{
    return (w && u && u->proto_id < w->proto_count &&
            ((smac_sim_unit_abilities(w, u) & SMAC_ABIL_DEEP_RADAR) ||
             (smac_sim_faction_is_alien(w, u->faction_id) &&
              (w->protos[u->proto_id].offense > 0 || w->protos[u->proto_id].is_psi_weapon)))) ? 2 : 1;
}

int smac_sim_tile_has_friendly_sensor(const smac_world *w, int32_t x, int32_t y, uint8_t faction_id)
{
    if (!w || !w->axis_x || !faction_id || faction_id >= SMAC_SIM_MAX_FACTIONS) return 0;
    x = smac_world_wrap_x(w, x);
    for (int32_t dy = -4; dy <= 4; ++dy) {
        int64_t ny = (int64_t)y + dy;
        if (ny < 0 || ny >= w->axis_y || ny > INT32_MAX) continue;
        for (int32_t dx = -4; dx <= 4; ++dx) {
            int64_t wx = ((int64_t)x + dx) % w->axis_x;
            int32_t nx = (int32_t)(wx < 0 ? wx + w->axis_x : wx);
            const smac_sim_tile *nt = smac_world_tile_at_const(w, nx, (int32_t)ny);
            if (nt && (nt->items & SMAC_ITEM_SENSOR) && nt->owner == (int8_t)faction_id &&
                smac_sim_distance(w, x, y, nx, (int32_t)ny) <= 2) return 1;
        }
    }
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        if (b->alive && b->faction_id == faction_id &&
            smac_sim_base_has_facility_named(w, b, "Geosynchronous Survey Pod") &&
            smac_sim_distance(w, x, y, b->x, b->y) <= 2)
            return 1;
    }
    return 0;
}

int smac_world_tile_in_sight(const smac_world *w, int32_t x, int32_t y, uint8_t faction_id)
{
    const smac_sim_tile *t = smac_world_tile_at_const(w, x, y);
    if (!t || !faction_id || faction_id >= SMAC_SIM_MAX_FACTIONS) return 0;

    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (u->alive && u->faction_id == faction_id &&
            smac_sim_distance(w, x, y, u->x, u->y) <= smac_sim_unit_sight_radius(w, u)) return 1;
    }
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        if (!b->alive || b->faction_id != faction_id) continue;
        if (smac_sim_base_has_facility_named(w, b, "Geosynchronous Survey Pod") &&
            smac_sim_distance(w, x, y, b->x, b->y) <= 3)
            return 1;
        for (uint8_t slot = 0; slot < SMAC_SIM_BASE_RADIUS_TILES; ++slot) {
            int32_t dx, dy;
            smac_sim_base_radius_offset(slot, &dx, &dy);
            if (t == smac_world_tile_at_const(w, b->x + dx, b->y + dy)) return 1;
        }
    }
    return smac_sim_tile_has_friendly_sensor(w, x, y, faction_id);
}

void smac_sim_reveal_base_radius(smac_world *w, int32_t x, int32_t y, uint8_t faction_id)
{
    if (!smac_world_tile_at_const(w, x, y) || !faction_id ||
        faction_id >= SMAC_SIM_MAX_FACTIONS) return;
    x = smac_world_wrap_x(w, x);
    for (uint8_t slot = 0; slot < SMAC_SIM_BASE_RADIUS_TILES; ++slot) {
        int32_t dx, dy;
        smac_sim_base_radius_offset(slot, &dx, &dy);
        smac_sim_tile *t = smac_world_tile_at(w, x + dx, y + dy);
        if (t) t->visibility_mask |= (uint8_t)(1u << faction_id);
    }
}

void smac_sim_reveal_around(smac_world *w, int32_t x, int32_t y, int32_t radius, uint8_t faction_id)
{
    if (!w || !w->axis_x || radius < 0 || !faction_id || faction_id >= SMAC_SIM_MAX_FACTIONS)
        return;
    int64_t reach = (int64_t)radius * 2;
    int64_t span = reach < w->axis_x / 2u ? reach : w->axis_x / 2u;
    int32_t wx = smac_world_wrap_x(w, x);
    for (int64_t ny = (int64_t)y - reach < 0 ? 0 : (int64_t)y - reach;
         ny <= (int64_t)y + reach && ny < w->axis_y && ny <= INT32_MAX; ++ny) {
        for (int64_t dx = -span; dx <= span; ++dx) {
            int32_t nx = (int32_t)((wx + dx + w->axis_x) % w->axis_x);
            smac_sim_tile *t = smac_world_tile_at(w, nx, (int32_t)ny);
            if (t && smac_sim_distance(w, wx, y, nx, (int32_t)ny) <= radius)
                t->visibility_mask |= (uint8_t)(1u << faction_id);
        }
    }
}

void smac_sim_reveal_owned_sensors(smac_world *w)
{
    if (!w || !w->axis_x) return;
    size_t half_x = w->axis_x / 2u;
    if (!half_x) return;
    for (size_t i = 0; i < w->tile_count; ++i) {
        const smac_sim_tile *t = &w->tiles[i];
        if (!(t->items & SMAC_ITEM_SENSOR) || t->owner <= 0 ||
            t->owner >= SMAC_SIM_MAX_FACTIONS || !w->factions[t->owner].active)
            continue;
        int32_t ty = (int32_t)(i / half_x);
        int32_t tx = 2 * (int32_t)(i % half_x) + (ty & 1);
        smac_sim_reveal_around(w, tx, ty, 2, (uint8_t)t->owner);
    }
}

int smac_world_find_unit_at(const smac_world *w, int32_t x, int32_t y,
                            uint8_t filter_faction, uint32_t *out_unit_id)
{
    if (!w || !out_unit_id) return -1;
    x = smac_world_wrap_x(w, x);
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (u->alive && u->x == x && u->y == y &&
            (!filter_faction || u->faction_id == filter_faction)) {
            *out_unit_id = u->id;
            return 0;
        }
    }
    return -1;
}

int smac_sim_tile_has_any_unit(const smac_world *w, int32_t x, int32_t y)
{
    if (!w) return 0;
    x = smac_world_wrap_x(w, x);
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (u->alive && u->x == x && u->y == y) return 1;
    }
    return 0;
}

int smac_world_find_base_at(const smac_world *w, int32_t x, int32_t y, uint32_t *out_base_id)
{
    if (!w || !out_base_id) return -1;
    x = smac_world_wrap_x(w, x);
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        if (b->alive && b->x == x && b->y == y) {
            *out_base_id = b->id;
            return 0;
        }
    }
    return -1;
}

void smac_sim_refresh_unit_tile_flag(smac_world *w, int32_t x, int32_t y)
{
    smac_sim_tile *t = smac_world_tile_at(w, x, y);
    uint32_t id;
    if (!t) return;
    if (smac_world_find_unit_at(w, x, y, 0, &id) == 0) t->items |= SMAC_ITEM_UNIT;
    else t->items &= ~SMAC_ITEM_UNIT;
}

#define FIND_INDEX(kind, array) \
int smac_sim_find_##kind##_index(const smac_world *w, uint32_t id, size_t *out_idx) \
{ \
    if (!w || !out_idx) return -1; \
    for (size_t i = 0; i < w->kind##_count; ++i) { \
        if (w->array[i].alive && w->array[i].id == id) { \
            *out_idx = i; \
            return 0; \
        } \
    } \
    return -1; \
}
FIND_INDEX(unit, units)
FIND_INDEX(base, bases)
#undef FIND_INDEX

void smac_sim_sync_active_seat(smac_world *w)
{
    if (!w) return;
    const smac_sim_faction *f = w->active_faction < SMAC_SIM_MAX_FACTIONS
        ? &w->factions[w->active_faction] : NULL;
    w->active_seat_player = (f && f->active && !f->eliminated && f->is_human)
        ? f->hotseat_seat : 0;
}

static void *grow(void *items, size_t count, size_t *cap, size_t limit, size_t elem)
{
    if (count >= limit) return NULL;
    if (count < *cap) return items;
    size_t next = *cap ? *cap * 2 : 8;
    if (next > limit) next = limit;
    void *p = realloc(items, next * elem);
    if (p) *cap = next;
    return p;
}

int smac_sim_add_unit(smac_world *w, uint8_t faction_id, uint16_t proto_id,
                      int32_t x, int32_t y, int16_t home_base_id, uint32_t *out_id)
{
    smac_sim_tile *t = smac_world_tile_at(w, x, y);
    if (!t || faction_id >= SMAC_SIM_MAX_FACTIONS || proto_id >= w->proto_count ||
        !w->protos[proto_id].active || y > INT16_MAX || smac_world_wrap_x(w, x) > INT16_MAX ||
        w->next_unit_id == UINT32_MAX) return -1;
    const smac_sim_proto *p = &w->protos[proto_id];
    int32_t power = w->rules && p->reactor_id < w->rules->reactor_count
        ? w->rules->reactors[p->reactor_id].power : 1;
    int64_t hp = (int64_t)power * 10;
    if (hp <= 0 || hp > INT16_MAX) return -1;
    size_t slot = 0;
    while (slot < w->unit_count && w->units[slot].alive) ++slot;
    if (slot == w->unit_count) {
        smac_sim_unit *units = grow(w->units, w->unit_count, &w->unit_cap,
                                    SMAC_SIM_MAX_UNITS, sizeof(*units));
        if (!units) return -1;
        w->units = units;
        ++w->unit_count;
    }
    uint32_t id = w->next_unit_id++;
    smac_sim_unit *u = &w->units[slot];
    *u = (smac_sim_unit){
        .id = id, .alive = 1, .faction_id = faction_id, .proto_id = proto_id,
        .x = (int16_t)smac_world_wrap_x(w, x), .y = (int16_t)y,
        .hp = (int16_t)hp, .max_hp = (int16_t)hp, .home_base_id = home_base_id,
        .transport_id = 0, .air_turns_out = 0
    };
    if ((p->ability_flags & SMAC_ABIL_HIGH_MORALE) && u->morale < 6) ++u->morale;
    int32_t mv = smac_sim_unit_max_moves_thirds(w, u);
    if (mv < 0) mv = 0;
    if (mv > INT16_MAX) mv = INT16_MAX;
    u->max_moves_thirds = (int16_t)mv;
    u->moves_thirds = u->max_moves_thirds;
    t->items |= SMAC_ITEM_UNIT;
    smac_sim_reveal_around(w, x, y, smac_sim_unit_sight_radius(w, u), faction_id);
    if (out_id) *out_id = id;
    return 0;
}

static int mod_kind_equal(const char *kind, const char *expected)
{
    while (*expected) {
        if (toupper((unsigned char)*kind) != *expected) return 0;
        ++kind;
        ++expected;
    }
    return *kind == '\0';
}

static int faction_has_preq(const smac_world *w, uint8_t faction_id, int16_t preq)
{
    if (preq == SMAC_PREQ_NONE) return 1;
    if (preq < 0 || preq >= 128 || faction_id >= SMAC_SIM_MAX_FACTIONS) return 0;
    return (w->factions[faction_id].tech_mask[preq / 64] & (UINT64_C(1) << (preq % 64))) != 0;
}

void smac_sim_recalc_network_backbone(smac_world *w)
{
    for (size_t i = 0; i < w->base_count; ++i)
        if (w->bases[i].alive && smac_sim_base_has_facility_named(w, &w->bases[i], "Network Backbone"))
            smac_sim_recalc_base(w, i);
}

int smac_sim_grant_faction_facilities(smac_world *w, size_t base_idx, int only_freefac)
{
    if (!w || !w->rules || !w->rules->facilities ||
        base_idx >= w->base_count || !w->bases[base_idx].alive)
        return 0;

    smac_sim_base *b = &w->bases[base_idx];
    const smac_faction *f = smac_sim_faction_rules(w, b->faction_id);
    int had_network_node = smac_sim_base_has_facility_named(w, b, "Network Node");
    int added = 0;
    for (size_t m = 0; f && m < f->mod_count && m < SMAC_RULES_MAX_MODS; ++m) {
        const smac_faction_mod *mod = &f->mods[m];
        int is_freefac = mod_kind_equal(mod->kind, "FREEFAC");
        if (only_freefac ? !is_freefac : (!is_freefac && !mod_kind_equal(mod->kind, "FACILITY")))
            continue;
        int raw_fid = atoi(mod->value);
        if (raw_fid >= 1 && raw_fid <= 128) {
            uint16_t fid = (uint16_t)(raw_fid - 1);
            if (fid < 128 && (size_t)fid < w->rules->facility_count &&
                !w->rules->facilities[fid].is_project &&
                (!is_freefac || faction_has_preq(w, b->faction_id, w->rules->facilities[fid].preq_idx))) {
                uint64_t bit = UINT64_C(1) << (fid % 64);
                if (!(b->facilities_mask[fid / 64] & bit)) {
                    b->facilities_mask[fid / 64] |= bit;
                    added = 1;
                }
            }
        }
    }
    if (added && !had_network_node && smac_sim_base_has_facility_named(w, b, "Network Node")) {
        smac_sim_recalc_faction_bases(w, b->faction_id);
        smac_sim_recalc_network_backbone(w);
    }
    return added;
}

int smac_sim_rules_has_hq(const smac_rules *r)
{
    return r && r->facilities && r->facility_count > 0 &&
           !r->facilities[0].is_project &&
           r->facilities[0].preq_idx == SMAC_PREQ_NONE &&
           r->facilities[0].maint == 0 &&
           r->facilities[0].cost == 5;
}

int smac_sim_add_base(smac_world *w, uint8_t faction_id, int32_t x, int32_t y,
                      const char *name, uint8_t pop_size, uint32_t *out_id)
{
    smac_sim_tile *t = smac_world_tile_at(w, x, y);
    if (!t || (t->items & SMAC_ITEM_BASE) || !faction_id || faction_id >= SMAC_SIM_MAX_FACTIONS ||
        y > INT16_MAX || smac_world_wrap_x(w, x) > INT16_MAX || w->next_base_id == UINT32_MAX)
        return -1;
    x = smac_world_wrap_x(w, x);
    smac_sim_base base = {
        .id = w->next_base_id, .alive = 1, .faction_id = faction_id, .pop_size = pop_size,
        .x = (int16_t)x, .y = (int16_t)y
    };
    if (name) snprintf(base.name, sizeof(base.name), "%s", name);
    smac_sim_base *bases = grow(w->bases, w->base_count, &w->base_cap,
                                SMAC_SIM_MAX_BASES, sizeof(*bases));
    if (!bases) return -1;
    w->bases = bases;
    size_t i = w->base_count++;
    w->bases[i] = base;
    w->factions[faction_id].eliminated = 0;
    w->factions[faction_id].captured_by = 0;
    ++w->next_base_id;
    t->items |= SMAC_ITEM_BASE;
    const smac_sim_tile *center = t;
    const smac_sim_tile *claimed[SMAC_SIM_BASE_RADIUS_TILES];
    size_t claimed_count = 0;
    int claimed_nexus = 0;
    int prev_nexus_owner = 0;
    for (size_t slot = 0; slot < SMAC_SIM_BASE_RADIUS_TILES; ++slot) {
        t = smac_world_tile_at(w, x + radius_offsets[slot][0], y + radius_offsets[slot][1]);
        if (!t) continue;
        t->items |= SMAC_ITEM_BASE_RADIUS;
        if (slot == 0 || t->owner < 0) {
            if (t->landmarks & SMAC_LM_NEXUS) {
                claimed_nexus = 1;
                if (slot == 0 && t->owner > 0 && t->owner != (int8_t)faction_id)
                    prev_nexus_owner = t->owner;
            }
            t->owner = (int8_t)faction_id;
            if (t->items & SMAC_ITEM_SENSOR)
                smac_sim_reveal_around(w, x + radius_offsets[slot][0], y + radius_offsets[slot][1],
                                       2, faction_id);
            claimed[claimed_count++] = t;
        }
    }
    int grant_hq = smac_sim_rules_has_hq(w->rules);
    for (size_t other_idx = 0; other_idx < i; ++other_idx) {
        smac_sim_base *other = &w->bases[other_idx];
        if (!other->alive) continue;
        if (grant_hq && other->faction_id == faction_id && smac_sim_base_has_facility(other, 0))
            grant_hq = 0;
        uint32_t previous_mask = other->worked_mask;
        for (size_t slot = 1; slot < SMAC_SIM_BASE_RADIUS_TILES; ++slot) {
            if (!(previous_mask & (1u << slot))) continue;
            const smac_sim_tile *worked =
                smac_world_tile_at_const(w, other->x + radius_offsets[slot][0],
                                        other->y + radius_offsets[slot][1]);
            if (worked == center) {
                other->worked_mask &= ~(1u << slot);
            } else if (other->faction_id != faction_id && worked &&
                       worked->owner == (int8_t)faction_id) {
                for (size_t claim = 0; claim < claimed_count; ++claim) {
                    if (worked == claimed[claim]) {
                        other->worked_mask &= ~(1u << slot);
                        break;
                    }
                }
            }
        }
        if (other->worked_mask != previous_mask) {
            smac_sim_adjust_workers(w, other_idx);
            smac_sim_recalc_base(w, other_idx);
        }
    }
    smac_sim_base *b = &w->bases[i];
    if (grant_hq) b->facilities_mask[0] |= UINT64_C(1);
    smac_sim_grant_faction_facilities(w, i, 0);
    smac_sim_reveal_base_radius(w, x, y, faction_id);
    smac_sim_auto_assign_workers(w, i);
    smac_sim_recalc_base(w, i);
    if (claimed_nexus) smac_sim_recalc_faction_bases(w, faction_id);
    if (prev_nexus_owner > 0) smac_sim_recalc_faction_bases(w, (uint8_t)prev_nexus_owner);
    if (out_id) *out_id = base.id;
    return 0;
}
