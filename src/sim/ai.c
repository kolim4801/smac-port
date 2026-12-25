/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "sim/internal.h"
#include "fmt/txt.h"

#include <stdlib.h>
#include <string.h>

static int active_fac(const smac_world *w, uint8_t fac)
{
    return fac > 0 && fac < SMAC_SIM_MAX_FACTIONS &&
           w->factions[fac].active && !w->factions[fac].eliminated;
}

static void ai_weights(const smac_world *w, uint8_t fac, int32_t out[5])
{
    const smac_faction *f = smac_sim_faction_rules(w, fac);
    for (size_t i = 0; i < 5; ++i) out[i] = f ? f->ai[i] : i != 0;
}

int32_t smac_sim_ai_faction_power(const smac_world *w, uint8_t fac)
{
    if (!w || fac >= SMAC_SIM_MAX_FACTIONS) return 0;
    int64_t power = 0;
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (!u->alive || u->faction_id != fac || u->proto_id >= w->proto_count) continue;
        const smac_sim_proto *p = &w->protos[u->proto_id];
        int32_t reactor = 1;
        if (w->rules && w->rules->reactors && p->reactor_id < w->rules->reactor_count &&
            w->rules->reactors[p->reactor_id].power > 0)
            reactor = w->rules->reactors[p->reactor_id].power;
        power += ((int64_t)p->offense + p->defense) * reactor * (u->morale + 2);
    }
    for (size_t i = 0; i < w->base_count; ++i)
        if (w->bases[i].alive && w->bases[i].faction_id == fac)
            power += 20 + 4 * w->bases[i].pop_size;
    return power > INT32_MAX ? INT32_MAX : power < INT32_MIN ? INT32_MIN : (int32_t)power;
}

static unsigned char ascii_lower(unsigned char c)
{
    return c >= 'A' && c <= 'Z' ? (unsigned char)(c + ('a' - 'A')) : c;
}

static int name_contains(const char *hay, const char *needle)
{
    if (!*needle) return 1;
    for (; *hay; ++hay) {
        const char *h = hay, *n = needle;
        while (*h && *n && ascii_lower((unsigned char)*h) == ascii_lower((unsigned char)*n)) {
            ++h;
            ++n;
        }
        if (!*n) return 1;
    }
    return 0;
}

static int tech_available(const smac_world *w, uint8_t fac, int32_t t)
{
    if (t < 0 || t >= 128 || (size_t)t >= w->rules->tech_count ||
        (smac_sim_faction_has_tech(w, fac, (int16_t)t) &&
         !smac_sim_is_transcendent_thought(w, t))) return 0;
    const smac_tech *tech = &w->rules->techs[t];
    return smac_sim_faction_has_tech(w, fac, (int16_t)tech->preq1_idx) &&
           smac_sim_faction_has_tech(w, fac, (int16_t)tech->preq2_idx);
}

int smac_world_ai_choose_research(smac_world *w, uint8_t faction_id, int32_t *out_tech)
{
    if (!w || !w->rules || !w->rules->techs || !active_fac(w, faction_id)) return -1;
    const smac_rules *r = w->rules;
    const smac_faction *f = smac_sim_faction_rules(w, faction_id);
    int32_t wt[5], best = -1;
    int best_owned = 0;
    long double best_score = 0;
    ai_weights(w, faction_id, wt);
    for (int32_t t = 0; t < 128 && (size_t)t < r->tech_count; ++t) {
        if (!tech_available(w, faction_id, t)) continue;
        const smac_tech *tech = &r->techs[t];
        long double score = tech->ai[0] * (1 + 2.0L * wt[1] + (wt[0] > 0)) +
                            tech->ai[1] * (1 + 2.0L * wt[2]) +
                            tech->ai[2] * (1 + 2.0L * wt[3]) +
                            tech->ai[3] * (1 + 2.0L * wt[4]);
        if (f && f->favored.model[0] && r->socio_models) {
            for (size_t i = 0; i < r->socio_model_count; ++i) {
                const smac_socio_model *m = &r->socio_models[i];
                if (m->preq_idx == t && smac_txt_ieq(m->name, f->favored.model)) {
                    score += 12;
                    break;
                }
            }
        }
        if (tech->flags & 0x01u) {
            uint8_t other;
            for (other = 1; other < SMAC_SIM_MAX_FACTIONS; ++other)
                if (other != faction_id && active_fac(w, other) &&
                    smac_sim_faction_has_tech(w, other, (int16_t)t)) break;
            if (other == SMAC_SIM_MAX_FACTIONS) score += 3;
        }
        int owned = smac_sim_faction_has_tech(w, faction_id, (int16_t)t);
        if (best < 0 || owned < best_owned || (owned == best_owned && score > best_score)) {
            best = t;
            best_owned = owned;
            best_score = score;
        }
    }
    if (best < 0) return -1;
    w->factions[faction_id].research_target = best;
    if (out_tech) *out_tech = best;
    return 0;
}

static int64_t socio_config_score(const smac_world *w, uint8_t fac,
                                  const uint8_t choices[SMAC_RULES_SOCIO_CATEGORIES],
                                  const smac_faction *f, const int32_t wt[5])
{
    const uint8_t emphasis[SMAC_SOCIO_COUNT] = {3, 3, 1, 3, 1, 1, 3, 4, 2, 3, 2};
    const smac_socio_model *models = w->rules->socio_models;
    int64_t score = 0;
    if (f) {
        for (size_t cat = 0; cat < SMAC_RULES_SOCIO_CATEGORIES; ++cat) {
            size_t idx = cat * SMAC_RULES_SOCIO_MODELS_PER_CAT + choices[cat];
            if (smac_txt_ieq(models[idx].name, f->favored.model)) score += 12;
        }
    }
    for (size_t i = 0; i < SMAC_SOCIO_COUNT; ++i)
        score += smac_world_preview_social(w, fac, choices, (smac_socio_stat)i) *
                 (1 + (int64_t)wt[emphasis[i]]);
    int64_t morale = smac_world_preview_social(w, fac, choices, SMAC_SOCIO_MORALE);
    int64_t support = smac_world_preview_social(w, fac, choices, SMAC_SOCIO_SUPPORT);
    return score + (morale + support) * wt[0];
}

/* Turn orchestration uses these helpers in Part 2. */
static inline void ai_manage_socio(smac_world *w, uint8_t fac, smac_ai_turn_stats *stats)
{
    const smac_socio_model *models = w->rules->socio_models;
    if (!models || w->rules->socio_model_count < SMAC_RULES_SOCIO_MODELS) return;
    const smac_faction *f = smac_sim_faction_rules(w, fac);
    const smac_sim_faction *state = &w->factions[fac];
    uint8_t choices[SMAC_RULES_SOCIO_CATEGORIES];
    int32_t wt[5], changed = 0;
    ai_weights(w, fac, wt);
    memcpy(choices, state->socio, sizeof(choices));
    for (size_t cat = 0; cat < SMAC_RULES_SOCIO_CATEGORIES; ++cat)
        if (choices[cat] >= SMAC_RULES_SOCIO_MODELS_PER_CAT) return;
    int64_t base_score = socio_config_score(w, fac, choices, f, wt);
    int64_t best = base_score;
    for (size_t cat = 0; cat < SMAC_RULES_SOCIO_CATEGORIES; ++cat) {
        for (uint8_t slot = 0; slot < SMAC_RULES_SOCIO_MODELS_PER_CAT; ++slot) {
            if (!smac_world_socio_model_legal(w, fac, (uint8_t)cat, slot)) continue;
            uint8_t cand[SMAC_RULES_SOCIO_CATEGORIES];
            memcpy(cand, choices, sizeof(cand));
            cand[cat] = slot;
            int64_t score = socio_config_score(w, fac, cand, f, wt);
            if (score > best) {
                best = score;
                choices[cat] = slot;
            }
        }
        changed += choices[cat] != state->socio[cat];
    }
    int64_t gain = best - base_score;
    if (gain >= 4 && state->energy_credits >= 10 * changed * (changed + 1) + 20 &&
        !smac_world_set_socio(w, fac, choices) && stats)
        ++stats->socio_changes;
}

static inline void ai_manage_alloc(smac_world *w, uint8_t fac)
{
    const smac_sim_faction *f = &w->factions[fac];
    int32_t wt[5], psych = 0, cap = smac_sim_alloc_cap(w, fac);
    ai_weights(w, fac, wt);
    for (size_t i = 0; i < w->base_count && psych < 30; ++i) {
        const smac_sim_base *b = &w->bases[i];
        if (!b->alive || b->faction_id != fac) continue;
        psych += (b->state_flags & SMAC_BASE_FLAG_RIOT) ? 20 : b->drones > b->talents ? 10 : 0;
    }
    if (psych > 30) psych = 30;
    if (psych > cap) psych = cap;
    int32_t rest = 100 - psych;
    int32_t econ = (rest / 20) * 10;
    if (f->energy_credits < 50) econ += 20;
    else if (wt[2] >= wt[3]) econ -= 20;
    if (smac_sim_faction_has_mod(w, fac, "FANATIC") && w->year < 2110)
        econ = rest < cap ? rest : cap;
    if (econ < 0) econ = 0;
    if (econ > rest) econ = rest;
    if (econ > cap) econ = cap;
    if (rest - econ > cap) econ = rest - cap;
    int32_t labs = rest - econ;
    if (w->smart_ai) {
        if (f->energy_credits < 25) econ += 30;
        else if (f->energy_credits >= 100 && psych == 0 && econ >= 20) econ -= 10;
        if (econ < 0) econ = 0;
        if (econ > rest) econ = rest;
        if (econ > cap) econ = cap;
        if (rest - econ > cap) econ = rest - cap;
        labs = rest - econ;
    }
    if (econ != f->alloc_econ || psych != f->alloc_psych || labs != f->alloc_labs)
        smac_world_set_alloc(w, fac, (uint8_t)econ, (uint8_t)psych, (uint8_t)labs);
}

static inline void ai_maybe_design_proto(smac_world *w, uint8_t fac, smac_ai_turn_stats *stats)
{
    const smac_rules *r = w->rules;
    if (!r->chassis || !r->weapons || !r->defenses || !r->reactors) return;
    int best_ch = -1, inf_ch = -1, best_w = -1, cheap_w = -1;
    int best_a = -1, cheap_a = -1, best_r = -1;
    for (size_t i = 0; i < r->chassis_count; ++i) {
        const smac_chassis *c = &r->chassis[i];
        if (c->missile || c->triad || !smac_sim_faction_has_tech(w, fac, (int16_t)c->preq_idx)) continue;
        if (best_ch < 0 || c->speed > r->chassis[best_ch].speed) best_ch = (int)i;
        if (inf_ch < 0 || c->cost < r->chassis[inf_ch].cost) inf_ch = (int)i;
    }
    for (size_t i = 0; i < r->weapon_count; ++i) {
        const smac_weapon *wp = &r->weapons[i];
        if (wp->offense <= 0 || wp->mode >= 11 ||
            !smac_sim_faction_has_tech(w, fac, (int16_t)wp->preq_idx)) continue;
        if (best_w < 0 || wp->offense > r->weapons[best_w].offense) best_w = (int)i;
        if (cheap_w < 0 || wp->cost < r->weapons[cheap_w].cost) cheap_w = (int)i;
    }
    for (size_t i = 0; i < r->defense_count; ++i) {
        const smac_defense *a = &r->defenses[i];
        if (a->defense <= 0 || !smac_sim_faction_has_tech(w, fac, (int16_t)a->preq_idx)) continue;
        if (best_a < 0 || a->defense > r->defenses[best_a].defense) best_a = (int)i;
        if (cheap_a < 0 || a->cost < r->defenses[cheap_a].cost) cheap_a = (int)i;
    }
    for (size_t i = 0; i < r->reactor_count; ++i) {
        const smac_reactor *re = &r->reactors[i];
        if (re->power < 1 || !smac_sim_faction_has_tech(w, fac, (int16_t)re->preq_idx)) continue;
        if (best_r < 0 || re->power > r->reactors[best_r].power) best_r = (int)i;
    }
    if (best_ch < 0 || best_w < 0 || best_a < 0 || best_r < 0 ||
        (r->weapons[best_w].offense <= 1 && r->defenses[best_a].defense <= 1 &&
         r->reactors[best_r].power <= 1)) return;
    const smac_proto_spec specs[] = {
        {.chassis_id = (uint8_t)best_ch, .weapon_id = (uint8_t)best_w,
         .armor_id = (uint8_t)cheap_a, .reactor_id = (uint8_t)best_r},
        {.chassis_id = (uint8_t)inf_ch, .weapon_id = (uint8_t)cheap_w,
         .armor_id = (uint8_t)best_a, .reactor_id = (uint8_t)best_r}
    };
    int exists[2] = {0, 0};
    for (size_t i = (size_t)fac * 64; i < w->proto_count && i / 64 == fac; ++i) {
        const smac_sim_proto *p = &w->protos[i];
        if (!p->active || p->triad || (p->obsolete_mask & (1u << fac))) continue;
        for (size_t j = 0; j < 2; ++j)
            if (p->chassis_id == specs[j].chassis_id && p->weapon_id == specs[j].weapon_id &&
                p->armor_id == specs[j].armor_id && p->reactor_id == specs[j].reactor_id)
                exists[j] = 1;
    }
    size_t pick = r->weapons[best_w].offense <= 1 && r->defenses[best_a].defense > 1;
    if (!exists[pick] && !smac_world_design_proto(w, fac, &specs[pick], NULL)) {
        if (stats) ++stats->designs_created;
    } else if (!exists[1 - pick] && !smac_world_design_proto(w, fac, &specs[1 - pick], NULL)) {
        if (stats) ++stats->designs_created;
    }
    if (w->smart_ai && best_w >= 0 && cheap_a >= 0 && best_r >= 0) {
        int sea_base = 0;
        for (size_t i = 0; i < w->base_count && !sea_base; ++i)
            if (w->bases[i].alive && w->bases[i].faction_id == fac) {
                const smac_sim_tile *t = smac_world_tile_at_const(w, w->bases[i].x, w->bases[i].y);
                if (t && t->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX) sea_base = 1;
                for (smac_dir d = SMAC_DIR_N; d < SMAC_DIR_COUNT && !sea_base; ++d) {
                    int32_t sx = 0, sy = 0;
                    if (!smac_world_step(w, w->bases[i].x, w->bases[i].y, d, &sx, &sy) &&
                        (sx != w->bases[i].x || sy != w->bases[i].y)) {
                        const smac_sim_tile *st = smac_world_tile_at_const(w, sx, sy);
                        if (st && st->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX) sea_base = 1;
                    }
                }
            }
        int created = 0;
        for (size_t i = 0; i < r->chassis_count && created < 1; ++i) {
            const smac_chassis *c = &r->chassis[i];
            if (c->missile || !smac_sim_faction_has_tech(w, fac, (int16_t)c->preq_idx)) continue;
            if (!((c->triad == 1 && sea_base) || c->triad == 2)) continue;
            smac_proto_spec spec = {.chassis_id = (uint8_t)i, .weapon_id = (uint8_t)best_w, .armor_id = (uint8_t)cheap_a, .reactor_id = (uint8_t)best_r};
            if (smac_world_proto_legal(w, fac, &spec)) {
                int exists_nav = 0;
                for (size_t j = (size_t)fac * 64; j < w->proto_count && j / 64 == fac; ++j) {
                    const smac_sim_proto *p = &w->protos[j];
                    if (p->active && p->triad == c->triad && !(p->obsolete_mask & (1u << fac)) &&
                        p->chassis_id == spec.chassis_id && p->weapon_id == spec.weapon_id &&
                        p->armor_id == spec.armor_id && p->reactor_id == spec.reactor_id) {
                        exists_nav = 1;
                        break;
                    }
                }
                if (!exists_nav && !smac_world_design_proto(w, fac, &spec, NULL)) {
                    if (stats) ++stats->designs_created;
                    created++;
                }
            }
        }
    }
}

static void ai_govern_citizens(smac_world *w, size_t bi)
{
    smac_sim_base *b = &w->bases[bi];
    smac_sim_auto_assign_workers(w, bi);
    smac_sim_recalc_base(w, bi);
    if (!(b->state_flags & SMAC_BASE_FLAG_RIOT)) return;

    int specialist = -1;
    for (size_t i = 0; i < w->rules->citizen_count && i <= UINT8_MAX; ++i)
        if (smac_sim_specialist_legal(w, b->faction_id, (uint8_t)i) &&
            (specialist < 0 || w->rules->citizens[i].psych > w->rules->citizens[specialist].psych))
            specialist = (int)i;

    uint32_t rejected = 0;
    while ((b->state_flags & SMAC_BASE_FLAG_RIOT) && specialist >= 0) {
        uint8_t worst = 0;
        int64_t lowest = INT64_MAX;
        for (uint8_t s = 1; s < SMAC_SIM_BASE_RADIUS_TILES; ++s) {
            if (!(b->worked_mask & ~rejected & (UINT32_C(1) << s))) continue;
            int32_t dx, dy;
            smac_tile_yield y;
            if (smac_sim_base_radius_offset(s, &dx, &dy) ||
                smac_world_tile_yield(w, b->x + dx, b->y + dy, b->faction_id, &y)) continue;
            int64_t score = (int64_t)y.nutrients + y.minerals + y.energy;
            if (score < lowest) {
                lowest = score;
                worst = s;
            }
        }
        if (!worst) break;
        uint8_t slot = b->specialist_count;
        if (smac_world_toggle_worked(w, b->id, worst)) {
            rejected |= UINT32_C(1) << worst;
        } else if (slot < b->specialist_count) {
            smac_world_set_specialist(w, b->id, slot, (uint8_t)specialist);
        }
    }
}

static int ai_riot_facility(const smac_facility *f)
{
    return !f->is_project &&
           (name_contains(f->name, "recreation commons") || name_contains(f->name, "hologram theatre") ||
            name_contains(f->name, "punishment sphere") || name_contains(f->name, "research hospital") ||
            name_contains(f->name, "nanohospital") || name_contains(f->desc, "reduces drones") ||
            name_contains(f->desc, "eliminates drones"));
}

static int ai_garrison(const smac_sim_proto *p)
{
    return p->triad == 0 && p->plan <= 2 && (p->offense > 0 || p->is_psi_weapon) &&
           (p->defense > 0 || p->is_psi_armor);
}

static int ai_base_garrison(const smac_sim_proto *p, int sea)
{
    if (!sea) return ai_garrison(p);
    return p->triad == 1 && (p->plan <= 2 || p->plan == 6) &&
           (p->offense > 0 || p->is_psi_weapon) && (p->defense > 0 || p->is_psi_armor);
}

static int ai_base_defended(const smac_world *w, const smac_sim_base *b)
{
    const smac_sim_tile *t = smac_world_tile_at_const(w, b->x, b->y);
    int sea = t && t->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX;
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (u->alive && !u->transport_id && u->faction_id == b->faction_id &&
            u->x == b->x && u->y == b->y && u->proto_id < w->proto_count &&
            ai_base_garrison(&w->protos[u->proto_id], sea)) return 1;
    }
    return 0;
}

static int ai_prod_emergency(const smac_world *w, const smac_sim_base *b,
                             uint8_t facility, uint16_t id, int defended)
{
    if (!facility) {
        const smac_sim_tile *t = smac_world_tile_at_const(w, b->x, b->y);
        int sea = t && t->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX;
        return !defended && id < w->proto_count && ai_base_garrison(&w->protos[id], sea);
    }
    return (b->state_flags & SMAC_BASE_FLAG_RIOT) && w->rules->facilities &&
           id < w->rules->facility_count && ai_riot_facility(&w->rules->facilities[id]);
}

static int ai_base_count(const smac_world *w, uint8_t fac)
{
    int count = 0;
    for (size_t i = 0; i < w->base_count; ++i)
        if (w->bases[i].alive && w->bases[i].faction_id == fac) ++count;
    return count;
}

static int ai_count_faction_plan(const smac_world *w, uint8_t fac, uint8_t plan)
{
    int count = 0;
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (u->alive && u->faction_id == fac && u->proto_id < w->proto_count &&
            w->protos[u->proto_id].plan == plan) ++count;
    }
    return count;
}

static int ai_facility_matches(const smac_facility *f, const char *term)
{
    return name_contains(f->name, term) || name_contains(f->desc, term);
}

static int32_t ai_prod_score(const smac_world *w, const smac_sim_base *b,
                             uint8_t facility, uint16_t id, int defended,
                             uint32_t gov_flags)
{
    if (!smac_sim_base_can_build(w, b, facility, id)) return -1;
    int emergency = ai_prod_emergency(w, b, facility, id, defended);
    uint8_t fac = b->faction_id;
    int32_t wt[5];
    ai_weights(w, fac, wt);
    if (!facility) {
        const smac_sim_proto *p = &w->protos[id];
        switch (p->plan) {
        case 8: {
            int explore = (gov_flags & SMAC_GOV_EXPLORE) != 0;
            int limit = 4 + wt[4] * 3 + 2 * explore + w->factions[fac].difficulty;
            return b->pop_size >= 2 &&
                   ai_base_count(w, fac) + ai_count_faction_plan(w, fac, 8) < limit
                   ? 110 + 20 * explore : 0;
        }
        case 9: {
            int build = (gov_flags & SMAC_GOV_BUILD) != 0;
            int score = ai_count_faction_plan(w, fac, 9) < ai_base_count(w, fac) + 1 + build
                        ? 90 + 15 * build : 0;
            if (w->smart_ai && score > 0 && ai_count_faction_plan(w, fac, 9) < ai_base_count(w, fac) + 2)
                score += 25;
            return score;
        }
        case 10: return w->smart_ai ? (ai_count_faction_plan(w, fac, 10) < ai_base_count(w, fac) ? 85 : 0) : 0;
        case 11: return ai_count_faction_plan(w, fac, 11) < 1 + ai_base_count(w, fac) / 2 ? 55 : 0;
        case 7: return p->triad == 1 && ai_count_faction_plan(w, fac, 7) == 0 ? 35 : 0;
        default:
            if (p->plan > 2 && p->plan != 6) return 0;
            int32_t score = 25 + (p->offense > 40 ? 40 : p->offense) +
                             (p->defense > 40 ? 40 : p->defense) + (emergency ? 500 : 0) +
                             wt[1] * 10 + (wt[0] > 0 ? 10 : 0) + (gov_flags & SMAC_GOV_CONQUER ? 15 : 0);
            if (w->smart_ai) score += (defended ? 0 : 120) + (p->speed > 1 ? 15 : 0);
            return score;
        }
    }
    const smac_facility *f = &w->rules->facilities[id];
    if (f->is_project) {
        if (b->minerals_net < 4) return 0;
        for (size_t i = 0; i < w->base_count; ++i) {
            const smac_sim_base *other = &w->bases[i];
            if (other != b && other->alive && other->faction_id == b->faction_id &&
                other->prod_is_facility && other->prod_id == id) return 0;
        }
        int32_t score = 50 + f->ai[0] * wt[0] * 4;
        for (size_t i = 1; i < 5; ++i) score += f->ai[i] * wt[i] * 5;
        if (name_contains(f->name, "Voice of Planet")) score += 40;
        if (name_contains(f->name, "Ascent to Transcendence")) score += 80;
        return score < 15 ? 15 : score;
    }
    if (f->cost <= 0) return 5;
    int build = gov_flags & SMAC_GOV_BUILD ? 15 : 0;
    int discover = gov_flags & SMAC_GOV_DISCOVER ? 15 : 0;
    int conquer = gov_flags & SMAC_GOV_CONQUER ? 15 : 0;
    int riot_risk = w->smart_ai && b->pop_size >= 2 && b->drones > b->talents;
    int paradise_garden = riot_risk && name_contains(f->name, "paradise garden");
    if (ai_riot_facility(f) || ai_facility_matches(f, "recreation commons") || paradise_garden) {
        int32_t score = (emergency ? 350 : 85) + build;
        if (w->smart_ai && (b->drones >= b->talents || b->pop_size >= 3)) score += 40;
        if (riot_risk && (paradise_garden || name_contains(f->name, "recreation commons") ||
                          name_contains(f->name, "hologram theatre")))
            score += 30;
        return score;
    }
    int32_t pop_limit = 7, pop_limit_mid = 14;
    smac_sim_base_pop_limits(w, fac, &pop_limit, &pop_limit_mid);
    if (ai_facility_matches(f, "hab complex"))
        return (b->pop_size >= pop_limit ? 130 : b->pop_size + 1 >= pop_limit ? 95 : 45) + build;
    if (ai_facility_matches(f, "habitation dome")) {
        if (!smac_sim_base_has_facility(b, 23)) return 45 + build;
        return (b->pop_size >= pop_limit_mid ? 130 : b->pop_size + 1 >= pop_limit_mid ? 95 : 45) + build;
    }
    if (ai_facility_matches(f, "children's creche") || ai_facility_matches(f, "recycling tanks") ||
        ai_facility_matches(f, "tree farm") || ai_facility_matches(f, "hybrid forest")) {
        int32_t score = 80 + build;
        if (w->smart_ai && (ai_facility_matches(f, "children's creche") || ai_facility_matches(f, "recycling tanks")))
            score += 35;
        return score;
    }
    if (ai_facility_matches(f, "tachyon field") || ai_facility_matches(f, "command center") ||
        ai_facility_matches(f, "naval yard") || ai_facility_matches(f, "defense") ||
        ai_facility_matches(f, "defence")) return 75 + conquer;
    if (ai_facility_matches(f, "network node") || ai_facility_matches(f, "labs") ||
        ai_facility_matches(f, "research")) {
        int32_t score = 70 + discover;
        if (w->smart_ai && ai_facility_matches(f, "network node") && b->labs_out >= 4)
            score += 25;
        return score;
    }
    if (ai_facility_matches(f, "energy bank") || ai_facility_matches(f, "economy") ||
        ai_facility_matches(f, "energy")) return 68 + build;
    if (ai_facility_matches(f, "centauri preserve") || ai_facility_matches(f, "temple of planet") ||
        ai_facility_matches(f, "ecological") || ai_facility_matches(f, "eco-damage"))
        return (b->eco_damage > 0 ? 85 : 60) + build;
    if (ai_facility_matches(f, "growth") || ai_facility_matches(f, "nutrient")) return 80 + build;
    return 10;
}

static void ai_govern_production(smac_world *w, smac_sim_base *b, int defended,
                                 uint32_t gov_flags, smac_ai_turn_stats *stats)
{
    int32_t current = ai_prod_score(w, b, b->prod_is_facility, b->prod_id, defended, gov_flags);
    int32_t best = current;
    uint8_t kind = b->prod_is_facility;
    uint16_t id = b->prod_id;
    for (uint8_t facility = 0; facility <= 1; ++facility) {
        size_t count = facility ? w->rules->facility_count : w->proto_count;
        for (size_t i = 0; i < count; ++i) {
            int32_t score = ai_prod_score(w, b, facility, (uint16_t)i, defended, gov_flags);
            if (score > best) {
                best = score;
                kind = facility;
                id = (uint16_t)i;
            }
        }
    }
    if (best > current && (current < 0 || ai_prod_emergency(w, b, kind, id, defended) ||
                           (b->minerals_stored <= 10 && best > current * 13 / 10)) &&
        !smac_world_set_base_prod(w, b->id, kind, id) && stats)
        ++stats->prod_changes;
}

int smac_sim_ai_govern_base_stats(smac_world *w, uint32_t base_id, uint32_t governor_flags,
                                  smac_ai_turn_stats *stats)
{
    size_t bi;
    if (!w || !w->rules || smac_sim_find_base_index(w, base_id, &bi) ||
        w->bases[bi].faction_id != w->active_faction || w->active_faction >= SMAC_SIM_MAX_FACTIONS)
        return -1;
    smac_sim_base *b = &w->bases[bi];
    if (governor_flags & SMAC_GOV_CITIZENS) ai_govern_citizens(w, bi);
    if (governor_flags & (SMAC_GOV_PROD | SMAC_GOV_HURRY)) {
        int defended = ai_base_defended(w, b);
        if (governor_flags & SMAC_GOV_PROD) ai_govern_production(w, b, defended, governor_flags, stats);
        if (governor_flags & SMAC_GOV_HURRY) {
            const smac_sim_faction *f = &w->factions[b->faction_id];
            int32_t cost, reserve = 60 - f->difficulty * 8;
            if (reserve < 15) reserve = 15;
            if (!smac_world_hurry_cost(w, base_id, &cost) &&
                (!defended || ai_prod_emergency(w, b, b->prod_is_facility, b->prod_id, defended) ||
                 cost <= f->energy_credits / 3) &&
                f->energy_credits >= (int64_t)cost + reserve &&
                !smac_world_hurry_prod(w, base_id) && stats)
                ++stats->hurries;
        }
    }
    return 0;
}

int smac_world_ai_govern_base(smac_world *w, uint32_t base_id, uint32_t governor_flags)
{
    return smac_sim_ai_govern_base_stats(w, base_id, governor_flags, NULL);
}

static int has_active_offer(const smac_world *w, uint8_t a, uint8_t b)
{
    for (size_t i = 0; i < SMAC_SIM_MAX_OFFERS; ++i) {
        const smac_diplo_offer *o = &w->offers[i];
        if (o->active && ((o->from_faction == a && o->to_faction == b) ||
                          (o->from_faction == b && o->to_faction == a))) return 1;
    }
    return 0;
}

static int32_t ai_candidate_score(const smac_world *w, uint8_t fac, uint8_t candidate)
{
    return (smac_sim_is_pact(w, fac, candidate) ? 100 : 0) +
           smac_world_faction_attitude(w, fac, candidate) -
           (smac_world_diplo_flags(w, fac, candidate) & SMAC_DIPLO_VENDETTA ? 100 : 0);
}

static uint8_t ai_pick_council_vote(const smac_world *w, uint8_t fac)
{
    const smac_council_state *c = &w->council;
    if (c->proposal_idx <= SMAC_PROPOSAL_SUPREME_LEADER) {
        if (fac == c->candidate_a || fac == c->candidate_b) return fac;
        int32_t a = ai_candidate_score(w, fac, c->candidate_a);
        int32_t b = ai_candidate_score(w, fac, c->candidate_b);
        if (a < -20 && b < -20) return 0;
        return a >= b ? c->candidate_a : c->candidate_b;
    }

    const smac_sim_faction *f = &w->factions[fac];
    int32_t wt[5];
    ai_weights(w, fac, wt);
    switch (c->proposal_idx) {
    case SMAC_PROPOSAL_GLOBAL_TRADE_PACT:
        return wt[3] > 0 || f->energy_credits < 200 ? 1 : 2;
    case SMAC_PROPOSAL_REPEAL_TRADE_PACT:
        for (uint8_t other = 1; wt[0] > 0 && other < SMAC_SIM_MAX_FACTIONS; ++other)
            if (active_fac(w, other) &&
                (smac_world_diplo_flags(w, fac, other) & SMAC_DIPLO_VENDETTA)) return 1;
        return 2;
    case SMAC_PROPOSAL_REPEAL_CHARTER: return wt[0] > 0 && f->minor_atrocities > 0 ? 1 : 2;
    case SMAC_PROPOSAL_REINSTATE_CHARTER: return !f->minor_atrocities ? 1 : 2;
    case SMAC_PROPOSAL_SALVAGE_CORE: return f->energy_credits < 150 ? 1 : 2;
    case SMAC_PROPOSAL_LAUNCH_SOLAR_SHADE:
    case SMAC_PROPOSAL_INCREASE_SOLAR_SHADE: return wt[2] > 0 ? 1 : 2;
    default: return 2;
    }
}

static void ai_manage_council(smac_world *w, uint8_t fac, smac_ai_turn_stats *stats)
{
    const smac_council_state *c = &w->council;
    if (c->session_active) {
        unsigned mask = 1u << fac;
        if ((c->eligible_mask & mask) && !(c->voted_mask & mask) &&
            !smac_world_cast_council_vote(w, ai_pick_council_vote(w, fac)))
            ++stats->council_votes;
        return;
    }

    if (smac_world_can_convene_council(w, fac, SMAC_PROPOSAL_SUPREME_LEADER)) {
        int64_t friendly = 0, total = 0;
        for (uint8_t other = 1; other < SMAC_SIM_MAX_FACTIONS; ++other) {
            if (!active_fac(w, other)) continue;
            int32_t votes = smac_world_council_votes(w, other);
            total += votes;
            if (other == fac || smac_sim_is_pact(w, fac, other)) friendly += votes;
        }
        if (total > 0 && friendly * 4 >= total * 3 &&
            !smac_world_convene_council(w, SMAC_PROPOSAL_SUPREME_LEADER)) {
            ++stats->council_votes;
            return;
        }
    }
    if (!c->governor_faction && w->turn >= 15 &&
        smac_world_can_convene_council(w, fac, SMAC_PROPOSAL_ELECT_GOVERNOR) &&
        !smac_world_convene_council(w, SMAC_PROPOSAL_ELECT_GOVERNOR))
        ++stats->council_votes;
}

static int ai_trade_fair(const smac_world *w, uint8_t fac, const smac_diplo_offer *o, int32_t att)
{
    if (!active_fac(w, o->from_faction) || o->from_faction == fac) return 0;
    const smac_sim_faction *f = &w->factions[fac];
    const smac_sim_faction *from = &w->factions[o->from_faction];
    if (o->want_base_id || o->want_energy < 0 || o->want_energy > f->energy_credits / 2 || att < -10)
        return 0;

    int64_t loan_val = 0;
    if (o->give_loan_payment > 0 && o->give_loan_turns > 0 &&
        from->integrity >= 3 && !from->minor_atrocities && !from->major_atrocities)
        loan_val = ((int64_t)o->give_loan_payment * (int64_t)o->give_loan_turns) / 2;

    int new_link = o->give_commlink > 0 && o->give_commlink < SMAC_SIM_MAX_FACTIONS &&
                   o->give_commlink != fac && active_fac(w, o->give_commlink) &&
                   !(smac_world_diplo_flags(w, fac, o->give_commlink) & SMAC_DIPLO_COMMLINK);
    size_t bi = 0;
    int valid_give_base = o->give_base_id != 0 && !smac_sim_find_base_index(w, o->give_base_id, &bi) &&
                          w->bases[bi].faction_id == o->from_faction;
    int new_tech = o->give_tech >= 0 && !smac_sim_faction_has_tech(w, fac, o->give_tech);

    int64_t offered_val = (o->give_energy > 0 ? (int64_t)o->give_energy : 0) + loan_val +
                          (o->give_maps ? 15 : 0) + (new_link ? 20 : 0) +
                          (new_tech ? 60 : 0) + (valid_give_base ? 150 : 0);
    int64_t requested_val = (o->want_energy > 0 ? (int64_t)o->want_energy : 0) +
                            (o->want_maps ? 15 : 0) + (o->want_commlink ? 20 : 0) +
                            (o->want_tech >= 0 ? 60 : 0);

    if (o->want_tech >= 0)
        return offered_val >= 40 && offered_val + (att > 0 ? att / 2 : att) >= requested_val;
    if (requested_val == 0) return 1;
    return offered_val > 0 && offered_val + (att > 0 ? att / 4 : att) >= requested_val;
}

static void ai_manage_diplomacy(smac_world *w, uint8_t fac, smac_ai_turn_stats *stats)
{
    const smac_sim_faction *f = &w->factions[fac];
    int32_t wt[5];
    ai_weights(w, fac, wt);
    int64_t my_pow = smac_sim_ai_faction_power(w, fac);
    for (size_t i = 0; i < SMAC_SIM_MAX_OFFERS; ++i) {
        const smac_diplo_offer *o = &w->offers[i];
        if (!o->active || o->to_faction != fac) continue;
        int64_t their_pow = smac_sim_ai_faction_power(w, o->from_faction);
        int32_t att = smac_world_faction_attitude(w, fac, o->from_faction);
        int accept = 0;
        switch (o->kind) {
        case SMAC_OFFER_GIFT:
        case SMAC_OFFER_SURRENDER: accept = 1; break;
        case SMAC_OFFER_TRUCE:
        case SMAC_OFFER_TREATY: accept = !(wt[0] > 0 && my_pow > their_pow * 2 && att < -30); break;
        case SMAC_OFFER_PACT: accept = att >= 20; break;
        case SMAC_OFFER_TRADE:
            accept = ai_trade_fair(w, fac, o, att); break;
        case SMAC_OFFER_DEMAND:
            accept = !o->want_base_id && my_pow * 2 < their_pow && o->want_energy <= f->energy_credits / 2 && (o->want_tech < 0 || my_pow * 3 < their_pow); break;
        case SMAC_OFFER_DEMAND_WITHDRAW: accept = my_pow * 2 < their_pow || wt[0] < 0; break;
        }
        if (!smac_world_respond_offer(w, o->id, accept)) ++stats->diplo_actions;
    }

    uint8_t corner = w->corner_market_faction;
    if (corner && corner != fac && active_fac(w, corner) &&
        !smac_sim_is_pact(w, fac, corner) &&
        !(smac_world_diplo_flags(w, fac, corner) & SMAC_DIPLO_VENDETTA) &&
        !smac_world_declare_vendetta(w, corner))
        ++stats->diplo_actions;

    my_pow = smac_sim_ai_faction_power(w, fac);
    int is_alien = smac_sim_faction_is_alien(w, fac);
    int sent_offer = 0, declared_war = 0;
    for (uint8_t other = 1; other < SMAC_SIM_MAX_FACTIONS && !(sent_offer && declared_war); ++other) {
        if (other == fac || !active_fac(w, other)) continue;
        uint16_t flags = smac_world_diplo_flags(w, fac, other);
        if (!(flags & SMAC_DIPLO_COMMLINK) || has_active_offer(w, fac, other)) continue;
        int32_t att = smac_world_faction_attitude(w, fac, other);
        int64_t their_pow = smac_sim_ai_faction_power(w, other);
        int offer_available = 0;
        if (!sent_offer && !(is_alien && smac_sim_faction_is_alien(w, other))) {
            smac_diplo_offer offer = {
                .from_faction = fac, .to_faction = other, .give_tech = -1, .want_tech = -1
            };
            if ((flags & SMAC_DIPLO_VENDETTA) &&
                (my_pow * 4 < their_pow * 3 || (wt[0] <= 0 && att > -45))) {
                offer.kind = SMAC_OFFER_TRUCE;
            } else if (!(flags & (SMAC_DIPLO_VENDETTA | SMAC_DIPLO_TREATY | SMAC_DIPLO_PACT)) &&
                       att >= 20 + wt[0] * 10) {
                offer.kind = SMAC_OFFER_TREATY;
            } else if ((flags & SMAC_DIPLO_TREATY) &&
                       !(flags & (SMAC_DIPLO_VENDETTA | SMAC_DIPLO_PACT)) && att >= 45) {
                offer.kind = SMAC_OFFER_PACT;
            } else if (flags & (SMAC_DIPLO_TREATY | SMAC_DIPLO_PACT)) {
                for (int16_t t = 0; t < 128 && (size_t)t < w->rules->tech_count; ++t) {
                    int mine = smac_sim_faction_has_tech(w, fac, t);
                    int theirs = smac_sim_faction_has_tech(w, other, t);
                    if (mine && !theirs && offer.give_tech < 0) offer.give_tech = t;
                    if (theirs && !mine && offer.want_tech < 0) offer.want_tech = t;
                    if (offer.give_tech >= 0 && offer.want_tech >= 0) {
                        offer.kind = SMAC_OFFER_TRADE;
                        break;
                    }
                }
            }
            offer_available = offer.kind != SMAC_OFFER_NONE;
            if (offer_available && !smac_world_propose_diplomacy(w, &offer, NULL, NULL)) {
                ++stats->diplo_actions;
                sent_offer = 1;
            }
        }
        if (!offer_available && !declared_war &&
            !(flags & (SMAC_DIPLO_VENDETTA | SMAC_DIPLO_PACT | SMAC_DIPLO_TRUCE)) &&
            wt[0] > 0 && att < 0 && my_pow * 100 >= their_pow * (160 - f->difficulty * 8) &&
            !smac_world_declare_vendetta(w, other)) {
            ++stats->diplo_actions;
            declared_war = 1;
        }
    }
}

static void ai_turn_admin(smac_world *w, uint8_t fac, uint32_t *out_gov,
                          smac_ai_turn_stats *stats)
{
    smac_sim_faction *f = &w->factions[fac];
    ai_manage_council(w, fac, stats);
    ai_manage_diplomacy(w, fac, stats);
    ai_manage_socio(w, fac, stats);
    ai_manage_alloc(w, fac);
    if (smac_world_can_corner_market(w, fac) &&
        f->energy_credits >= smac_world_corner_market_cost(w, fac))
        (void)smac_world_corner_market(w);
    if (w->rules->techs && (!f->research_accum || !tech_available(w, fac, f->research_target))) {
        int32_t old_t = f->research_target;
        if (!smac_world_ai_choose_research(w, fac, NULL) && f->research_target != old_t)
            ++stats->research_picks;
    }
    ai_maybe_design_proto(w, fac, stats);

    int32_t wt[5];
    ai_weights(w, fac, wt);
    uint32_t gov = SMAC_GOV_CITIZENS | SMAC_GOV_PROD | SMAC_GOV_HURRY;
    if (wt[1] > 0) gov |= SMAC_GOV_CONQUER;
    if (wt[2] > 0) gov |= SMAC_GOV_DISCOVER;
    if (wt[3] > 0) gov |= SMAC_GOV_BUILD;
    if (wt[4] > 0) gov |= SMAC_GOV_EXPLORE;
    *out_gov = gov;
}

int smac_world_ai_take_turn(smac_world *w, smac_ai_turn_stats *stats_out)
{
    if (!w || !w->rules || !active_fac(w, w->active_faction) ||
        w->factions[w->active_faction].is_human) return -1;

    uint8_t fac = w->active_faction;
    smac_ai_turn_stats stats = {0};
    uint32_t gov;
    ai_turn_admin(w, fac, &gov, &stats);
    for (size_t i = 0; i < w->base_count; ++i)
        if (w->bases[i].alive && w->bases[i].faction_id == fac)
            smac_sim_ai_govern_base_stats(w, w->bases[i].id, gov, &stats);

    uint32_t ids[SMAC_SIM_MAX_UNITS];
    size_t count = 0;
    for (size_t i = 0; i < w->unit_count; ++i)
        if (w->units[i].alive && w->units[i].faction_id == fac && count < SMAC_SIM_MAX_UNITS)
            ids[count++] = w->units[i].id;
    for (size_t i = 0; i < count; ++i)
        smac_sim_ai_automate_unit_stats(w, ids[i], &stats);

    if (stats_out) *stats_out = stats;
    return 0;
}

void smac_ai_turn_slice_reset(smac_ai_turn_slice *slice)
{
    if (!slice) return;
    uint32_t *ids = slice->unit_ids;
    size_t cap = slice->unit_cap;
    memset(slice, 0, sizeof *slice);
    slice->unit_ids = ids;
    slice->unit_cap = cap;
}

void smac_ai_turn_slice_free(smac_ai_turn_slice *slice)
{
    if (!slice) return;
    free(slice->unit_ids);
    memset(slice, 0, sizeof *slice);
}

static int ensure_unit_cap(smac_ai_turn_slice *slice, size_t need)
{
    if (need <= slice->unit_cap) return 0;
    if (need > SIZE_MAX / sizeof *slice->unit_ids) return -1;
    uint32_t *ids = realloc(slice->unit_ids, need * sizeof *ids);
    if (!ids) return -1;
    slice->unit_ids = ids;
    slice->unit_cap = need;
    return 0;
}

static int ai_slice_finish(smac_ai_turn_slice *slice, smac_ai_turn_stats *stats_out)
{
    if (stats_out) *stats_out = slice->stats;
    smac_ai_turn_slice_reset(slice);
    return 0;
}

int smac_world_ai_step_slice(smac_world *w, smac_ai_turn_slice *slice,
                             int is_native, unsigned work_budget,
                             smac_ai_unit_move_cb move_cb, void *move_user,
                             smac_ai_turn_stats *stats_out)
{
    if (!w || !w->rules || !slice) return -1;
    if (!is_native && (!active_fac(w, w->active_faction) ||
                       w->factions[w->active_faction].is_human)) return -1;
    if (!work_budget) work_budget = 8u;
    uint8_t native = (uint8_t)(is_native != 0);
    uint8_t fac = native ? 0 : w->active_faction;
    if (!slice->active) {
        smac_ai_turn_slice_reset(slice);
        slice->is_native = native;
        slice->faction_id = fac;
        slice->active = 1;
    } else if (slice->is_native != native || slice->faction_id != fac) {
        smac_ai_turn_slice_reset(slice);
        return -1;
    }

    while (work_budget > 0) {
        if (slice->stage == 0) {
            --work_budget;
            if (slice->is_native) {
                if (ensure_unit_cap(slice, SMAC_SIM_MAX_UNITS)) return -1;
                slice->unit_count = smac_sim_ai_native_prepare(w, slice->unit_ids,
                                                               SMAC_SIM_MAX_UNITS);
                slice->unit_idx = 0;
                slice->stage = 2;
            } else {
                ai_turn_admin(w, slice->faction_id, &slice->gov_flags, &slice->stats);
                slice->base_idx = 0;
                slice->stage = 1;
            }
        } else if (slice->stage == 1) {
            while (slice->base_idx < w->base_count &&
                   (!w->bases[slice->base_idx].alive ||
                    w->bases[slice->base_idx].faction_id != slice->faction_id))
                ++slice->base_idx;
            if (slice->base_idx < w->base_count) {
                --work_budget;
                size_t i = slice->base_idx;
                smac_sim_ai_govern_base_stats(w, w->bases[i].id, slice->gov_flags,
                                              &slice->stats);
                ++slice->base_idx;
            }
            if (slice->base_idx >= w->base_count) {
                if (ensure_unit_cap(slice, SMAC_SIM_MAX_UNITS)) return -1;
                slice->unit_count = 0;
                for (size_t i = 0; i < w->unit_count; ++i)
                    if (w->units[i].alive && w->units[i].faction_id == slice->faction_id &&
                        slice->unit_count < SMAC_SIM_MAX_UNITS)
                        slice->unit_ids[slice->unit_count++] = w->units[i].id;
                slice->unit_idx = 0;
                slice->stage = 2;
            }
        } else if (slice->stage == 2) {
            if (slice->unit_idx >= slice->unit_count) return ai_slice_finish(slice, stats_out);
            --work_budget;
            uint32_t uid = slice->unit_ids[slice->unit_idx++];
            size_t ui;
            int had_unit = move_cb && !smac_sim_find_unit_index(w, uid, &ui);
            int32_t old_x = 0, old_y = 0;
            if (had_unit) {
                old_x = w->units[ui].x;
                old_y = w->units[ui].y;
            }
            if (slice->is_native)
                smac_sim_ai_native_step_unit(w, uid, &slice->stats);
            else
                smac_sim_ai_automate_unit_stats(w, uid, &slice->stats);
            if (move_cb && had_unit && !smac_sim_find_unit_index(w, uid, &ui) &&
                w->units[ui].alive && (w->units[ui].x != old_x || w->units[ui].y != old_y) &&
                move_cb(move_user, uid, old_x, old_y, w->units[ui].x, w->units[ui].y)) {
                return 1;
            }
        } else {
            smac_ai_turn_slice_reset(slice);
            return -1;
        }
    }
    if (slice->stage == 2 && slice->unit_idx >= slice->unit_count)
        return ai_slice_finish(slice, stats_out);
    return 1;
}
