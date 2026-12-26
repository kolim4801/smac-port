/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "sim/internal.h"
#include "fmt/txt.h"

#include <string.h>

static const char *const k_socio_names[SMAC_SOCIO_COUNT] = {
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

static const struct {
    const char *name;
    int32_t bonus;
} k_projects[SMAC_SOCIO_COUNT] = {
    [SMAC_SOCIO_POLICE] = {"Ascetic Virtues", 1},
    [SMAC_SOCIO_SUPPORT] = {"Living Refinery", 2},
    [SMAC_SOCIO_PROBE] = {"Telepathic Matrix", 2},
    [SMAC_SOCIO_PLANET] = {"Pholus Mutagen", 1}
};

static unsigned char ascii_fold(unsigned char c)
{
    return c >= 0x41 && c <= 0x5a ? c + 0x20 : c;
}

static const char *ascii_prefix_end(const char *text, const char *prefix)
{
    while (*prefix) {
        if (ascii_fold(*text) != ascii_fold(*prefix)) return NULL;
        ++text;
        ++prefix;
    }
    return text;
}

static int ascii_contains(const char *text, const char *needle)
{
    for (; *text; ++text)
        if (ascii_prefix_end(text, needle)) return 1;
    return 0;
}

int smac_sim_faction_has_tech(const smac_world *w, uint8_t faction_id, int16_t preq)
{
    if (preq == SMAC_PREQ_NONE) return 1;
    if (!w || faction_id >= SMAC_SIM_MAX_FACTIONS || preq < 0 || preq >= 128)
        return 0;
    return (w->factions[faction_id].tech_mask[preq / 64] &
            (UINT64_C(1) << (preq % 64))) != 0;
}

int smac_world_faction_has_tech(const smac_world *w, uint8_t faction_id, int16_t preq)
{
    return smac_sim_faction_has_tech(w, faction_id, preq);
}

static int has_model_table(const smac_rules *r)
{
    return r && r->socio_models && r->socio_model_count >= SMAC_RULES_SOCIO_MODELS;
}

int smac_sim_faction_has_project(const smac_world *w, uint8_t faction_id, const char *name_substr)
{
    if (!w || !name_substr || !*name_substr || faction_id >= SMAC_SIM_MAX_FACTIONS ||
        !w->rules || !w->rules->facilities) return 0;

    for (uint16_t fid = 0; fid < 128 && fid < w->rules->facility_count; ++fid) {
        const smac_facility *facility = &w->rules->facilities[fid];
        if (!facility->is_project || !ascii_contains(facility->name, name_substr)) continue;
        for (size_t i = 0; i < w->base_count; ++i) {
            const smac_sim_base *b = &w->bases[i];
            if (b->alive && b->faction_id == faction_id && smac_sim_base_has_facility(b, fid))
                return 1;
        }
    }
    return 0;
}

static int32_t project_bonus(const smac_world *w, uint8_t faction_id, smac_socio_stat stat)
{
    const char *name = k_projects[stat].name;
    if (!w || !name) return 0;
    return smac_sim_faction_has_project(w, faction_id, name) ? k_projects[stat].bonus : 0;
}

static int stat_has_mod(const smac_world *w, uint8_t faction_id, const char *kind,
                        smac_socio_stat stat)
{
    return smac_sim_faction_has_mod_value(w, faction_id, kind, k_socio_names[stat]) ||
        (stat == SMAC_SOCIO_ECONOMY && smac_sim_faction_has_mod_value(w, faction_id, kind, "ENERGY"));
}

static int faction_controls_nexus(const smac_world *w, uint8_t faction_id)
{
    if (!w || !w->tiles || !faction_id) return 0;
    for (size_t i = 0; i < w->tile_count; ++i) {
        if ((w->tiles[i].landmarks & SMAC_LM_NEXUS) &&
            w->tiles[i].owner == (int8_t)faction_id)
            return 1;
    }
    return 0;
}

int32_t smac_world_preview_social(const smac_world *w, uint8_t faction_id,
                                  const uint8_t choices[SMAC_RULES_SOCIO_CATEGORIES],
                                  smac_socio_stat stat)
{
    if (!w || faction_id >= SMAC_SIM_MAX_FACTIONS || (unsigned)stat >= SMAC_SOCIO_COUNT)
        return 0;
    int64_t rating = smac_sim_faction_intrinsic_social(w, faction_id, stat);
    if (has_model_table(w->rules)) {
        if (!choices) choices = w->factions[faction_id].socio;
        int64_t pos_sum = 0, neg_sum = 0;
        for (size_t cat = 0; cat < SMAC_RULES_SOCIO_CATEGORIES; ++cat) {
            uint8_t slot = choices[cat];
            if (slot >= 4) continue;
            const smac_socio_model *m = &w->rules->socio_models[cat * 4 + slot];
            int64_t d = m->deltas[stat];
            if (d < 0) {
                if (cat == 3 && smac_txt_ieq(m->name, "Cybernetic") &&
                    smac_sim_faction_has_project(w, faction_id, "Network Backbone"))
                    continue;
                if (((cat == 2 && smac_txt_ieq(m->name, "Power")) ||
                     (cat == 3 && smac_txt_ieq(m->name, "Thought Control"))) &&
                    smac_sim_faction_has_project(w, faction_id, "Cloning Vats"))
                    continue;
                if (smac_sim_faction_has_mod_value(w, faction_id, "IMPUNITY", m->name))
                    d = 0;
                else if (smac_sim_faction_has_mod_value(w, faction_id, "PENALTY", m->name))
                    d *= 2;
                neg_sum += d;
            } else {
                pos_sum += d;
            }
        }
        if (neg_sum < 0) {
            if (stat_has_mod(w, faction_id, "IMMUNITY", stat))
                neg_sum = 0;
            else if (stat_has_mod(w, faction_id, "ROBUST", stat))
                neg_sum /= 2;
        }
        rating += pos_sum + neg_sum;
    }
    rating += project_bonus(w, faction_id, stat);
    if (stat == SMAC_SOCIO_PLANET && faction_controls_nexus(w, faction_id))
        ++rating;
    else if (stat == SMAC_SOCIO_RESEARCH && smac_sim_faction_is_alien(w, faction_id) &&
             faction_controls_nexus(w, faction_id))
        ++rating;
    if (rating < INT32_MIN) rating = INT32_MIN;
    if (rating > INT32_MAX) rating = INT32_MAX;
    return (int32_t)rating;
}

int32_t smac_world_faction_social(const smac_world *w, uint8_t faction_id, smac_socio_stat stat)
{
    return smac_world_preview_social(w, faction_id, NULL, stat);
}

static int32_t row_mult_rating(const smac_world *w, size_t rule, int32_t rating)
{
    int32_t base = smac_sim_rule_i32(w ? w->rules : NULL, rule, 0, 10);
    if (base < 1) base = 1;
    if (rating < -3) rating = -3;
    if (rating > 5) rating = 5;
    int64_t rows = ((int64_t)base * (10 - rating) + 5) / 10;
    if (rows > INT32_MAX) return INT32_MAX;
    return rows < 1 ? 1 : (int32_t)rows;
}

int32_t smac_sim_growth_row_mult(const smac_world *w, int32_t growth_rating)
{
    return row_mult_rating(w, 5, growth_rating);
}

int32_t smac_sim_prod_row_mult(const smac_world *w, uint8_t faction_id)
{
    return row_mult_rating(w, 6, smac_world_faction_social(w, faction_id, SMAC_SOCIO_INDUSTRY));
}

int smac_sim_specialist_legal(const smac_world *w, uint8_t faction_id, uint8_t citizen_idx)
{
    if (!w || faction_id >= SMAC_SIM_MAX_FACTIONS) return 0;
    if (!w->rules || !w->rules->citizens || !w->rules->citizen_count)
        return citizen_idx == 0;
    if (citizen_idx >= w->rules->citizen_count) return 0;
    const smac_citizen *cz = &w->rules->citizens[citizen_idx];
    return cz->is_specialist &&
           smac_sim_faction_has_tech(w, faction_id, (int16_t)cz->preq_idx) &&
           (cz->obsolete_idx < 0 ||
            !smac_sim_faction_has_tech(w, faction_id, (int16_t)cz->obsolete_idx));
}

int smac_world_specialist_legal(const smac_world *w, uint8_t faction_id, uint8_t citizen_idx)
{
    return smac_sim_specialist_legal(w, faction_id, citizen_idx);
}

uint8_t smac_sim_default_specialist(const smac_world *w, uint8_t faction_id)
{
    if (!w || !w->rules || !w->rules->citizens) return 0;
    uint8_t best = 0;
    int64_t best_score = INT64_MIN;
    for (size_t i = 0; i < w->rules->citizen_count && i <= UINT8_MAX; ++i) {
        if (!smac_sim_specialist_legal(w, faction_id, (uint8_t)i)) continue;
        const smac_citizen *cz = &w->rules->citizens[i];
        int64_t score = (int64_t)cz->econ + cz->psych + cz->labs;
        if (score > best_score) {
            best_score = score;
            best = (uint8_t)i;
        }
    }
    return best;
}

void smac_sim_recalc_faction_bases(smac_world *w, uint8_t faction_id)
{
    for (size_t i = 0; i < w->base_count; ++i)
        if (w->bases[i].alive && w->bases[i].faction_id == faction_id)
            smac_sim_recalc_base(w, i);
}

int32_t smac_sim_alloc_cap(const smac_world *w, uint8_t faction_id)
{
    int32_t eff = smac_world_faction_social(w, faction_id, SMAC_SOCIO_EFFIC);
    return eff <= -3 ? 50 : eff >= 2 ? 100 : 80 + eff * 10;
}

int32_t smac_world_alloc_cap(const smac_world *w, uint8_t faction_id)
{
    if (!w || !faction_id || faction_id >= SMAC_SIM_MAX_FACTIONS ||
        !w->factions[faction_id].active) return -1;
    return smac_sim_alloc_cap(w, faction_id);
}

static void normalize_alloc(smac_sim_faction *f, uint8_t cap)
{
    uint8_t *slots[3] = {&f->alloc_labs, &f->alloc_econ, &f->alloc_psych};
    int32_t excess = 0;
    for (size_t i = 0; i < 3; ++i) {
        if (*slots[i] > cap) {
            excess += *slots[i] - cap;
            *slots[i] = cap;
        }
    }
    for (size_t i = 0; i < 3 && excess > 0; ++i) {
        int32_t room = (int32_t)cap - *slots[i];
        int32_t add = excess < room ? excess : room;
        *slots[i] = (uint8_t)(*slots[i] + add);
        excess -= add;
    }
}

int smac_world_socio_model_legal(const smac_world *w, uint8_t faction_id,
                                uint8_t category, uint8_t slot)
{
    if (!w || !faction_id || faction_id >= SMAC_SIM_MAX_FACTIONS ||
        !w->factions[faction_id].active || !has_model_table(w->rules) ||
        category >= SMAC_RULES_SOCIO_CATEGORIES || slot >= 4) return 0;

    const smac_socio_model *m = &w->rules->socio_models[category * 4 + slot];
    if (m->preq_idx < SMAC_PREQ_NONE || m->preq_idx >= 128 ||
        !smac_sim_faction_has_tech(w, faction_id, (int16_t)m->preq_idx)) return 0;
    const smac_faction *rules = smac_sim_faction_rules(w, faction_id);
    const char *end = rules && rules->aversion.model[0]
        ? ascii_prefix_end(m->name, rules->aversion.model) : NULL;
    return !end || *end != '\0';
}

int32_t smac_world_socio_change_cost(const smac_world *w, uint8_t faction_id,
                                     const uint8_t choices[SMAC_RULES_SOCIO_CATEGORIES])
{
    if (!w || !choices || !faction_id || faction_id >= SMAC_SIM_MAX_FACTIONS ||
        !w->factions[faction_id].active ||
        !has_model_table(w->rules)) return -1;

    const smac_sim_faction *f = &w->factions[faction_id];
    int32_t changed = 0;
    for (uint8_t cat = 0; cat < SMAC_RULES_SOCIO_CATEGORIES; ++cat) {
        uint8_t slot = choices[cat];
        if (slot >= 4) return -1;
        if (slot == f->socio[cat]) continue;
        if (!smac_world_socio_model_legal(w, faction_id, cat, slot)) return -1;
        ++changed;
    }
    return changed ? 10 * changed * (changed + 1) : 0;
}

int smac_world_set_socio(smac_world *w, uint8_t faction_id,
                        const uint8_t choices[SMAC_RULES_SOCIO_CATEGORIES])
{
    if (!w || w->active_faction != faction_id) return -1;
    int32_t cost = smac_world_socio_change_cost(w, faction_id, choices);
    if (cost < 0) return -1;
    smac_sim_faction *f = &w->factions[faction_id];
    if (f->energy_credits < cost) return -1;
    if (!cost) return 0;
    f->energy_credits -= cost;
    memmove(f->socio, choices, sizeof f->socio);
    normalize_alloc(f, (uint8_t)smac_sim_alloc_cap(w, faction_id));
    smac_sim_recalc_faction_bases(w, faction_id);
    return 0;
}

int smac_world_set_alloc(smac_world *w, uint8_t faction_id,
                        uint8_t econ, uint8_t psych, uint8_t labs)
{
    if (!w || faction_id >= SMAC_SIM_MAX_FACTIONS || w->active_faction != faction_id ||
        econ % 10 || psych % 10 || labs % 10 || econ + psych + labs != 100) return -1;
    int32_t cap = smac_sim_alloc_cap(w, faction_id);
    if (econ > cap || psych > cap || labs > cap) return -1;

    smac_sim_faction *f = &w->factions[faction_id];
    f->alloc_econ = econ;
    f->alloc_psych = psych;
    f->alloc_labs = labs;
    smac_sim_recalc_faction_bases(w, faction_id);
    return 0;
}

static int active_base_index(const smac_world *w, uint32_t base_id, size_t *idx)
{
    if (!w || w->active_faction >= SMAC_SIM_MAX_FACTIONS ||
        smac_sim_find_base_index(w, base_id, idx)) return -1;
    const smac_sim_base *b = &w->bases[*idx];
    return b->alive && b->faction_id == w->active_faction ? 0 : -1;
}

static int hurry_quote(const smac_world *w, const smac_sim_base *b,
                       int32_t *cost, int64_t *total)
{
    if ((b->state_flags & (SMAC_BASE_FLAG_HURRIED | SMAC_BASE_FLAG_RIOT)) ||
        !smac_sim_base_can_build(w, b, b->prod_is_facility, b->prod_id)) return -1;

    int32_t rate = 2;
    int32_t raw_cost;
    int orbital = 0;
    if (b->prod_is_facility) {
        const smac_facility *facility = &w->rules->facilities[b->prod_id];
        raw_cost = facility->cost;
        if (facility->is_project) rate = 4;
        orbital = strcmp(facility->name, "Sky Hydroponics Lab") == 0 ||
                  strcmp(facility->name, "Nessus Mining Station") == 0 ||
                  strcmp(facility->name, "Orbital Power Transmitter") == 0 ||
                  strcmp(facility->name, "Orbital Defense Pod") == 0;
        if (orbital && raw_cost < 1) raw_cost = 1;
    } else {
        raw_cost = smac_sim_base_unit_raw_cost(w, b, b->prod_id);
        if (raw_cost < 1) raw_cost = 1;
    }
    if (raw_cost <= 0) return -1;
    *total = (int64_t)raw_cost * smac_sim_prod_row_mult(w, b->faction_id);
    if (orbital && smac_sim_faction_has_project(w, b->faction_id, "Space Elevator"))
        *total = (*total + 1) / 2;
    if (*total > INT32_MAX) return -1;
    int64_t rem = *total - b->minerals_stored;
    if (rem <= 0 || rem > INT32_MAX / rate) return -1;
    int64_t ec = rem * rate;
    if (b->minerals_stored < 10) ec += (10 - (int64_t)b->minerals_stored) * rate;
    int32_t hurry_pct = smac_sim_faction_mod_i32(w, b->faction_id, "HURRY", 100);
    if (hurry_pct < 10) hurry_pct = 10;
    if (hurry_pct > 500) hurry_pct = 500;
    if (hurry_pct != 100) {
        ec = (ec * hurry_pct + 50) / 100;
        if (ec < 1) ec = 1;
    }
    if (ec > INT32_MAX) return -1;
    *cost = (int32_t)ec;
    return 0;
}

int smac_world_hurry_cost(const smac_world *w, uint32_t base_id, int32_t *out_cost)
{
    size_t idx;
    int64_t total;
    if (!out_cost || active_base_index(w, base_id, &idx)) return -1;
    return hurry_quote(w, &w->bases[idx], out_cost, &total);
}

int smac_world_hurry_prod(smac_world *w, uint32_t base_id)
{
    size_t idx;
    int32_t cost;
    int64_t total;
    if (active_base_index(w, base_id, &idx)) return -1;
    smac_sim_base *b = &w->bases[idx];
    smac_sim_faction *f = &w->factions[b->faction_id];
    if (hurry_quote(w, b, &cost, &total) || f->energy_credits < cost) return -1;
    f->energy_credits -= cost;
    b->minerals_stored = (int32_t)total;
    b->state_flags |= SMAC_BASE_FLAG_HURRIED;
    return 0;
}

int smac_world_set_specialist(smac_world *w, uint32_t base_id,
                             uint8_t spec_slot, uint8_t citizen_idx)
{
    size_t idx;
    if (active_base_index(w, base_id, &idx)) return -1;
    smac_sim_base *b = &w->bases[idx];
    if (spec_slot >= b->specialist_count || spec_slot >= sizeof b->specialist_types ||
        !smac_sim_specialist_legal(w, b->faction_id, citizen_idx)) return -1;
    b->specialist_types[spec_slot] = citizen_idx;
    smac_sim_recalc_base(w, idx);
    return 0;
}
