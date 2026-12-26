/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "sim/internal.h"
#include <stdlib.h>
#include <string.h>

static void wr_u16le(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void wr_i16le(uint8_t *p, int16_t v)
{
    wr_u16le(p, (uint16_t)v);
}

static void wr_u32le(uint8_t *p, uint32_t v)
{
    wr_u16le(p, (uint16_t)v);
    wr_u16le(p + 2, (uint16_t)(v >> 16));
}

static void wr_i32le(uint8_t *p, int32_t v)
{
    wr_u32le(p, (uint32_t)v);
}

static void wr_u64le(uint8_t *p, uint64_t v)
{
    wr_u32le(p, (uint32_t)v);
    wr_u32le(p + 4, (uint32_t)(v >> 32));
}

static size_t str_len_cap(const char *s, size_t cap)
{
    size_t n = 0;
    while (n < cap && s[n] != '\0') ++n;
    return n;
}

static void copy_str_cap(char *dst, size_t cap, const char *src)
{
    if (cap == 0) return;
    size_t n = str_len_cap(src, cap - 1);
    memset(dst, 0, cap);
    memcpy(dst, src, n);
}

static uint8_t sim_order_to_legacy(uint8_t order)
{
    if (order == SMAC_ORDER_HOLD) return 2u;
    if (order == SMAC_ORDER_SENTRY) return 1u;
    return 0u;
}

int smac_world_export_sav(const smac_world *w, const smac_sav *template_sav,
                          smac_sav *out_sav, uint32_t *out_loss_flags)
{
    if (out_loss_flags) *out_loss_flags = 0;
    if (!w || !template_sav || !out_sav) {
        if (out_loss_flags) *out_loss_flags = SMAC_SAV_LOSS_VARIANT;
        return -1;
    }
    uint32_t loss = 0;
    size_t live_bases = 0, live_units = 0;
    if (template_sav->version != SMAC_SAV_VERSION ||
        template_sav->is_smax != (w->ruleset_is_expansion ? 1u : 0u) ||
        !template_sav->pre_map || !template_sav->post_map_fixed ||
        !template_sav->proto_tail || !template_sav->tail_raw ||
        !smac_sim_valid_rules_ptrs(w->rules) ||
        w->turn == UINT32_MAX || w->year == UINT32_MAX)
        loss |= SMAC_SAV_LOSS_VARIANT;
    if (!w->tiles || w->axis_x != template_sav->map.axis_x ||
        w->axis_y != template_sav->map.axis_y ||
        w->tile_count != template_sav->map.tile_count ||
        w->landmark_count > SMAC_MAP_MAX_LANDMARKS ||
        w->tile_count != template_sav->map.area_tiles)
        loss |= SMAC_SAV_LOSS_MAP_DIMENSIONS;
    size_t active_count = 0, human_count = 0;
    for (size_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f) {
        const smac_sim_faction *sf = &w->factions[f];
        if (sf->active) ++active_count;
        if (sf->sat_hydro || sf->sat_nessus || sf->sat_power || sf->sat_defense)
            loss |= SMAC_SAV_LOSS_PROJECT_OR_ORBITAL;
        if (sf->is_human) ++human_count;
        if (!sf->active && sf->is_human) loss |= SMAC_SAV_LOSS_FACTIONS;
        if (w->custom_factions[f]) loss |= SMAC_SAV_LOSS_CUSTOM_FACTIONS;
        if ((sf->active != 0) != (template_sav->factions[f - 1].active != 0))
            loss |= SMAC_SAV_LOSS_FACTIONS;
        if (sf->active &&
            (str_len_cap(sf->file_stem, sizeof(sf->file_stem)) > SMAC_SAV_FACTION_NAME_BYTES ||
             str_len_cap(sf->leader_name, sizeof(sf->leader_name)) > SMAC_SAV_FACTION_NAME_BYTES ||
             str_len_cap(sf->formal_name, sizeof(sf->formal_name)) > SMAC_SAV_FACTION_FORMAL_BYTES))
            loss |= SMAC_SAV_LOSS_FACTIONS;
    }
    if (active_count == 0u || human_count > SMAC_SIM_MAX_HUMANS)
        loss |= SMAC_SAV_LOSS_FACTIONS;
    if (!w->protos || w->proto_count != SMAC_SAV_PROTOTYPE_COUNT)
        loss |= SMAC_SAV_LOSS_PROTOTYPE;
    if (w->protos) {
        for (size_t i = 0; i < w->proto_count; ++i) {
            const smac_sim_proto *p = &w->protos[i];
            if (p->obsolete_mask != 0 || (p->active && p->reactor_id >= 255u) ||
                str_len_cap(p->name, sizeof(p->name)) > 32u ||
                (w->rules && p->active &&
                 (p->chassis_id >= w->rules->chassis_count ||
                  p->weapon_id >= w->rules->weapon_count ||
                  p->armor_id >= w->rules->defense_count ||
                  (w->rules->reactor_count && p->reactor_id >= w->rules->reactor_count))))
                loss |= SMAC_SAV_LOSS_PROTOTYPE;
        }
    }
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        if (!b->alive) continue;
        ++live_bases;
        if (str_len_cap(b->name, sizeof(b->name)) > SMAC_SAV_BASE_NAME_BYTES ||
            b->probe_riot_turns > 0u || b->nerve_staple_turns > 0u ||
            (b->state_flags & (SMAC_BASE_FLAG_HURRIED | SMAC_BASE_FLAG_SOLD_FAC |
                               SMAC_BASE_FLAG_NODE_LINKED | SMAC_BASE_FLAG_GATED)) != 0u ||
            b->faction_id < 1 || b->faction_id > SMAC_SAV_MAX_FACTIONS ||
            !w->factions[b->faction_id].active)
            loss |= SMAC_SAV_LOSS_BASE_RECORDS;
        if (b->facilities_mask[1] != 0u ||
            (b->facilities_mask[0] & (UINT64_C(1) << 63)) != 0u)
            loss |= SMAC_SAV_LOSS_PROJECT_OR_ORBITAL;
        for (uint16_t fid = 0; fid < 63; ++fid) {
            if (smac_sim_base_has_facility(b, fid) && w->rules && w->rules->facilities &&
                (fid >= w->rules->facility_count || w->rules->facilities[fid].is_project))
                loss |= SMAC_SAV_LOSS_PROJECT_OR_ORBITAL;
        }
        if (b->prod_is_facility) {
            if (w->rules && w->rules->facilities &&
                (b->prod_id >= w->rules->facility_count ||
                 w->rules->facilities[b->prod_id].is_project))
                loss |= SMAC_SAV_LOSS_PROJECT_OR_ORBITAL;
        } else if (!w->protos || b->prod_id >= w->proto_count ||
                   !w->protos[b->prod_id].active) {
            loss |= SMAC_SAV_LOSS_PROTOTYPE;
        }
    }
    if (live_bases > SMAC_SAV_MAX_BASES) loss |= SMAC_SAV_LOSS_BASE_RECORDS;
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (!u->alive) continue;
        ++live_units;
        if (u->transport_id != 0u || u->air_turns_out != 0u ||
            u->order > SMAC_ORDER_SENTRY || u->terraform_turns != 0u ||
            (u->state_flags & (SMAC_UNIT_FLAG_MONOLITH | SMAC_UNIT_FLAG_DROPPED)) != 0u ||
            u->hp != u->max_hp || u->morale > 6u || u->faction_id > SMAC_SAV_MAX_FACTIONS ||
            (u->faction_id != 0u && !w->factions[u->faction_id].active) ||
            u->moves_thirds != u->max_moves_thirds ||
            (u->state_flags & SMAC_UNIT_FLAG_MOVED) != 0u)
            loss |= SMAC_SAV_LOSS_UNIT_STATE;
        if (u->proto_id >= w->proto_count) loss |= SMAC_SAV_LOSS_PROTOTYPE;
    }
    if (live_units > SMAC_SAV_MAX_VEHICLES) loss |= SMAC_SAV_LOSS_UNIT_STATE;
    for (size_t i = 0; i < SMAC_SIM_MAX_OFFERS; ++i)
        if (w->offers[i].active) loss |= SMAC_SAV_LOSS_DIPLO_OR_COUNCIL;
    if (w->council.governor_faction || w->council.global_trade_pact ||
        w->council.charter_repealed || w->council.core_salvaged ||
        w->council.solar_shade_level || w->council.polar_caps_melted ||
        w->council.session_active || w->council_supreme_leader || w->council_defied_mask)
        loss |= SMAC_SAV_LOSS_DIPLO_OR_COUNCIL;
    if (w->victory_type != SMAC_VICTORY_NONE || w->game_continued != 0 ||
        w->corner_market_faction != 0 || w->sunspot_turns != 0 || w->native_life_bias != 0)
        loss |= SMAC_SAV_LOSS_VICTORY_OR_EVENTS;
    for (size_t f = 0; f < SMAC_SIM_MAX_FACTIONS; ++f)
        if (w->factions[f].eliminated || w->factions[f].captured_by ||
            w->factions[f].transcendent_thoughts)
            loss |= SMAC_SAV_LOSS_VICTORY_OR_EVENTS;
    if ((w->scenario.active != 0) != (template_sav->has_scenario_path != 0))
        loss |= SMAC_SAV_LOSS_SCENARIO;
    if (loss != 0) {
        if (out_loss_flags) *out_loss_flags = loss;
        return -1;
    }

    smac_sav tmp = {0};
    smac_world check = {0};
    int32_t *base_map = NULL;
    uint8_t *used_tpl_base = NULL, *used_tpl_unit = NULL;
    smac_sav_base *new_bases = NULL;
    smac_sav_vehicle *new_units = NULL;
    uint8_t *probe = NULL;
    size_t probe_len = 0;
    if (smac_sav_clone(template_sav, &tmp) != 0) return -1;
    if (!tmp.map.tiles || !tmp.prototypes ||
        tmp.prototype_count != SMAC_SAV_PROTOTYPE_COUNT ||
        (tmp.base_count && !tmp.bases) ||
        (tmp.vehicle_count && !tmp.vehicles)) goto fail;
    tmp.turn_current = w->turn;
    tmp.year_current = w->year;
    tmp.human_players_mask = 0;
    for (size_t f = 1; f <= SMAC_SAV_MAX_FACTIONS; ++f) {
        const smac_sim_faction *sf = &w->factions[f];
        if (!sf->active) continue;
        if (sf->is_human) tmp.human_players_mask |= (uint8_t)(1u << f);
        copy_str_cap(tmp.factions[f - 1].filename, sizeof(tmp.factions[f - 1].filename), sf->file_stem);
        copy_str_cap(tmp.factions[f - 1].leader_name, sizeof(tmp.factions[f - 1].leader_name), sf->leader_name);
        copy_str_cap(tmp.factions[f - 1].formal_name, sizeof(tmp.factions[f - 1].formal_name), sf->formal_name);
    }
    tmp.map.landmark_count = w->landmark_count;
    memset(tmp.map.landmarks, 0, sizeof(tmp.map.landmarks));
    memcpy(tmp.map.landmarks, w->landmarks, w->landmark_count * sizeof(w->landmarks[0]));
    for (size_t i = 0; i < w->tile_count; ++i) {
        uint8_t *raw = tmp.map.tiles[i].raw;
        const smac_sim_tile *t = &w->tiles[i];
        raw[0] = (uint8_t)((t->altitude_level << 5) | (raw[0] & 0x1fu));
        raw[1] = t->contour;
        raw[3] = t->region;
        raw[4] = t->visibility_mask;
        raw[5] = (uint8_t)((t->rockiness << 6) | (raw[5] & 0x3fu));
        raw[6] = t->rainfall_raw;
        raw[7] = (uint8_t)t->owner;
        wr_u32le(raw + 8, t->items);
        wr_u16le(raw + 12, t->landmarks);
    }
    for (size_t i = 0; i < SMAC_SAV_PROTOTYPE_COUNT; ++i) {
        const smac_sim_proto *p = &w->protos[i];
        smac_sav_prototype *q = &tmp.prototypes[i];
        copy_str_cap(q->name, sizeof(q->name), p->name);
        q->ability_flags = p->ability_flags;
        q->chassis_id = p->chassis_id;
        q->weapon_id = p->weapon_id;
        q->armor_id = p->armor_id;
        q->reactor_id = p->active ? (uint8_t)(p->reactor_id + 1u) : 0u;
        q->carry_capacity = p->carry_capacity;
        q->cost = p->cost;
        q->plan = p->plan;
        q->preq_tech = p->preq_tech;
        q->raw[48] = (uint8_t)((q->raw[48] & ~0x04u) |
            ((p->flags & SMAC_PROTO_FLAG_PROTOTYPED) ? 0x04u : 0u));
    }
    if (w->base_count > SIZE_MAX / sizeof(*base_map)) goto fail;
    if (w->base_count) {
        base_map = malloc(w->base_count * sizeof(*base_map));
        if (!base_map) goto fail;
    }
    if (live_bases) {
        new_bases = calloc(live_bases, sizeof(*new_bases));
        if (!new_bases) goto fail;
    }
    if (tmp.base_count) {
        used_tpl_base = calloc(tmp.base_count, 1);
        if (!used_tpl_base) goto fail;
    }
    const size_t base_sz = tmp.is_smax ? SMAC_SAV_BASE_BYTES_SMAX : SMAC_SAV_BASE_BYTES_SMAC;
    size_t ni = 0;
    for (size_t bi = 0; bi < w->base_count; ++bi) {
        const smac_sim_base *b = &w->bases[bi];
        base_map[bi] = -1;
        if (!b->alive) continue;
        base_map[bi] = (int32_t)ni;
        smac_sav_base *dst = &new_bases[ni++];
        size_t match = tmp.base_count;
        if (bi < tmp.base_count && !used_tpl_base[bi] &&
            tmp.bases[bi].x == b->x && tmp.bases[bi].y == b->y) {
            match = bi;
        } else {
            for (size_t j = 0; j < tmp.base_count; ++j) {
                if (!used_tpl_base[j] && tmp.bases[j].x == b->x && tmp.bases[j].y == b->y) {
                    match = j;
                    break;
                }
            }
        }
        if (match < tmp.base_count) {
            *dst = tmp.bases[match];
            used_tpl_base[match] = 1;
        } else {
            dst->faction_id_former = b->faction_id;
        }
        dst->x = b->x;
        dst->y = b->y;
        dst->faction_id = b->faction_id;
        dst->pop_size = b->pop_size;
        copy_str_cap(dst->name, sizeof(dst->name), b->name);
        dst->raw_len = base_sz;
        dst->is_objective = (b->state_flags & SMAC_BASE_FLAG_OBJECTIVE) != 0;
        dst->event_flags &= ~(uint32_t)SMAC_SAV_BASE_OBJECTIVE_FLAG;
        if (dst->is_objective) dst->event_flags |= SMAC_SAV_BASE_OBJECTIVE_FLAG;
        wr_i32le(dst->raw + 60, b->nutrients_stored);
        wr_i32le(dst->raw + 64, b->minerals_stored);
        wr_i32le(dst->raw + 68, b->prod_is_facility ?
                 -(int32_t)(b->prod_id + 1u) : (int32_t)b->prod_id);
        wr_u64le(dst->raw + 140, (dst->raw[140] & 1u) | (b->facilities_mask[0] << 1u));
    }
    free(tmp.bases);
    tmp.bases = new_bases;
    new_bases = NULL;
    tmp.base_count = live_bases;
    tmp.declared_bases = (uint32_t)live_bases;
    if (live_units) {
        new_units = calloc(live_units, sizeof(*new_units));
        if (!new_units) goto fail;
    }
    if (tmp.vehicle_count) {
        used_tpl_unit = calloc(tmp.vehicle_count, 1);
        if (!used_tpl_unit) goto fail;
    }
    ni = 0;
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (!u->alive) continue;
        smac_sav_vehicle *dst = &new_units[ni++];
        size_t match = tmp.vehicle_count;
        for (size_t j = 0; j < tmp.vehicle_count; ++j) {
            const smac_sav_vehicle *v = &tmp.vehicles[j];
            if (used_tpl_unit[j] || v->faction_id != u->faction_id || v->unit_id != (int16_t)u->proto_id)
                continue;
            if (match == tmp.vehicle_count) match = j;
            if (v->x == u->x && v->y == u->y) {
                match = j;
                break;
            }
        }
        uint8_t prev_order = (match < tmp.vehicle_count) ? tmp.vehicles[match].order : 0u;
        if (match < tmp.vehicle_count) {
            *dst = tmp.vehicles[match];
            used_tpl_unit[match] = 1;
        } else {
            memset(dst->raw + 20, 0xff, 16);
        }
        dst->x = u->x;
        dst->y = u->y;
        dst->unit_id = (int16_t)u->proto_id;
        dst->faction_id = u->faction_id;
        dst->order = sim_order_to_legacy(u->order);
        if (dst->order == 0u && prev_order != 0u) memset(dst->raw + 20, 0xff, 16);
        dst->home_base_id = (u->home_base_id >= 0 && (size_t)u->home_base_id < w->base_count) ?
            (int16_t)base_map[u->home_base_id] : -1;
        dst->raw[36] = u->morale;
    }
    for (size_t i = 0; i < live_units; ++i) {
        int16_t prev = -1, next = -1;
        for (size_t j = i; j > 0; --j) {
            if (new_units[j - 1].x == new_units[i].x && new_units[j - 1].y == new_units[i].y) {
                prev = (int16_t)(j - 1);
                break;
            }
        }
        for (size_t j = i + 1; j < live_units; ++j) {
            if (new_units[j].x == new_units[i].x && new_units[j].y == new_units[i].y) {
                next = (int16_t)j;
                break;
            }
        }
        wr_i16le(new_units[i].raw + 48, prev);
        wr_i16le(new_units[i].raw + 50, next);
    }
    free(tmp.vehicles);
    tmp.vehicles = new_units;
    new_units = NULL;
    tmp.vehicle_count = live_units;
    tmp.declared_vehicles = (uint32_t)live_units;
    if (w->scenario.active) {
        tmp.objective_victory_count = w->scenario.objective_victory_count;
        tmp.objective_instant_count = w->scenario.objective_instant_count;
        tmp.scenario_param_a = w->scenario.param_a;
        tmp.scenario_param_b = w->scenario.param_b;
        tmp.scenario_start_year = w->scenario.start_year;
        tmp.scenario_end_year = w->scenario.end_year;
        tmp.scenario_flags = (w->scenario.flags | SMAC_SAV_SCENARIO_PATH_FLAG) &
            ~(uint32_t)SMAC_SAV_MP_OBFUSCATED_FLAG;
        tmp.scenario_flags |= (template_sav->scenario_flags & SMAC_SAV_MP_OBFUSCATED_FLAG);
    }
    if (smac_sav_encode(&tmp, &probe, &probe_len) != 0) goto fail;
    free(probe);
    probe = NULL;
    if (smac_world_init_from_sav(&check, w->rules, &tmp, 0, 0) != 0) {
        loss |= SMAC_SAV_LOSS_VARIANT;
        goto fail;
    }
    for (size_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f) {
        if (!w->factions[f].active) continue;
        const smac_sim_faction *sf = &w->factions[f], *cf = &check.factions[f];
        if (sf->energy_credits != cf->energy_credits ||
            sf->research_accum != cf->research_accum || sf->tech_count != cf->tech_count ||
            sf->tech_mask[0] != cf->tech_mask[0] || sf->tech_mask[1] != cf->tech_mask[1] ||
            sf->research_target != cf->research_target ||
            memcmp(sf->socio, cf->socio, sizeof(sf->socio)) != 0 ||
            sf->alloc_econ != cf->alloc_econ || sf->alloc_psych != cf->alloc_psych ||
            sf->alloc_labs != cf->alloc_labs || sf->difficulty != cf->difficulty)
            loss |= SMAC_SAV_LOSS_FACTIONS;
        if (memcmp(sf->diplo_flags, cf->diplo_flags, sizeof(sf->diplo_flags)) != 0 ||
            memcmp(sf->truce_turns, cf->truce_turns, sizeof(sf->truce_turns)) != 0 ||
            memcmp(sf->loan_turns, cf->loan_turns, sizeof(sf->loan_turns)) != 0 ||
            memcmp(sf->loan_payment, cf->loan_payment, sizeof(sf->loan_payment)) != 0 ||
            memcmp(sf->attitude, cf->attitude, sizeof(sf->attitude)) != 0 ||
            sf->integrity != cf->integrity || sf->minor_atrocities != cf->minor_atrocities ||
            sf->major_atrocities != cf->major_atrocities ||
            sf->sanctions_turns != cf->sanctions_turns || sf->council_expelled != cf->council_expelled)
            loss |= SMAC_SAV_LOSS_DIPLO_OR_COUNCIL;
    }
    smac_world_free(&check);
    if (loss != 0u) goto fail;
    free(base_map);
    free(used_tpl_base);
    free(used_tpl_unit);
    smac_sav_free(out_sav);
    *out_sav = tmp;
    if (out_loss_flags) *out_loss_flags = 0;
    return 0;

fail:
    if (out_loss_flags && loss != 0u) *out_loss_flags = loss;
    smac_world_free(&check);
    free(probe);
    free(base_map);
    free(used_tpl_base);
    free(used_tpl_unit);
    free(new_bases);
    free(new_units);
    smac_sav_free(&tmp);
    return -1;
}
